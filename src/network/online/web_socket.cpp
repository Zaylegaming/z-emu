// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cstring>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509_vfy.h>
#include "common/logging/log.h"
#include "common/web_util.h"
#include "network/online/certificates.h"
#include "network/online/socket.h"
#include "network/online/web_socket.h"

namespace Network {

namespace {

using Clock = std::chrono::steady_clock;

constexpr auto ConnectTimeout = std::chrono::seconds{5};
constexpr auto AnswerTimeout = std::chrono::seconds{15};
constexpr auto SendTimeout = std::chrono::seconds{10};
constexpr std::size_t MaxMessageSize = 64 * 1024;
constexpr std::size_t MaxHeaderSize = 16 * 1024;

enum Opcode : u8 {
    OpContinuation = 0x0,
    OpText = 0x1,
    OpBinary = 0x2,
    OpClose = 0x8,
    OpPing = 0x9,
    OpPong = 0xA,
};

std::string ToBase64(const u8* data, std::size_t size) {
    std::string text(4 * ((size + 2) / 3) + 1, '\0');
    text.resize(EVP_EncodeBlock(reinterpret_cast<u8*>(text.data()), data, static_cast<int>(size)));
    return text;
}

SSL_CTX* GetSslContext() {
    static SSL_CTX* const context = [] {
        SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
        SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
        SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
        SSL_CTX_set_cert_store(ctx, CreateCertificateStore());
        SSL_CTX_set_mode(ctx, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
        return ctx;
    }();
    return context;
}

Socket ConnectTcp(const std::string& host, int port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* addresses = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &addresses) != 0) {
        LOG_ERROR(Network, "Could not find the address of {}", host);
        return {};
    }
    Socket connected;
    for (const addrinfo* it = addresses; it && !connected.IsValid(); it = it->ai_next) {
        Socket socket{::socket(it->ai_family, it->ai_socktype, it->ai_protocol)};
        if (!socket.IsValid()) {
            continue;
        }
        socket.SetNonBlocking();
        if (::connect(socket.Get(), it->ai_addr, static_cast<int>(it->ai_addrlen)) != 0 &&
            (!Socket::IsInProgress() || !socket.Wait(Socket::Event::Write, ConnectTimeout))) {
            continue;
        }
        int error = 0;
        socklen_t size = sizeof(error);
        getsockopt(socket.Get(), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size);
        if (error == 0) {
            connected = std::move(socket);
        }
    }
    freeaddrinfo(addresses);
    return connected;
}

} // Anonymous namespace

class WebSocket::Impl {
public:
    Impl(Socket socket_) : socket{std::move(socket_)} {}

    ~Impl() {
        if (ssl) {
            SSL_free(ssl);
        }
    }

    bool StartTls(const std::string& host) {
        ssl = SSL_new(GetSslContext());
        SSL_set_fd(ssl, static_cast<int>(socket.Get()));
        SSL_set_tlsext_host_name(ssl, host.c_str());
        X509_VERIFY_PARAM_set1_host(SSL_get0_param(ssl), host.c_str(), host.size());
        const auto deadline = Clock::now() + AnswerTimeout;
        while (true) {
            const int result = SSL_connect(ssl);
            if (result == 1) {
                return true;
            }
            if (!WaitForSsl(result, deadline)) {
                LOG_ERROR(Network, "No secure connection to {} (certificate: {})", host,
                          X509_verify_cert_error_string(SSL_get_verify_result(ssl)));
                return false;
            }
        }
    }

    /// Returns the status that the server answered, or 0 without a valid answer.
    int Upgrade(const Common::URLInfo& url, const Headers& headers) {
        std::array<u8, 16> nonce;
        RAND_bytes(nonce.data(), static_cast<int>(nonce.size()));
        const std::string key = ToBase64(nonce.data(), nonce.size());

        std::string request = fmt::format("GET {} HTTP/1.1\r\n"
                                          "Host: {}:{}\r\n"
                                          "Connection: Upgrade\r\n"
                                          "Upgrade: websocket\r\n"
                                          "Sec-WebSocket-Version: 13\r\n"
                                          "Sec-WebSocket-Key: {}\r\n"
                                          "User-Agent: Z-Emu\r\n",
                                          url.path, url.host, url.port, key);
        for (const auto& [name, value] : headers) {
            request += fmt::format("{}: {}\r\n", name, value);
        }
        request += "\r\n";
        if (!Write(request)) {
            return 0;
        }

        const auto deadline = Clock::now() + AnswerTimeout;
        std::size_t end;
        while ((end = input.find("\r\n\r\n")) == std::string::npos) {
            if (input.size() > MaxHeaderSize || !Read(deadline)) {
                return 0;
            }
        }
        std::string answer = input.substr(0, end + 2);
        input.erase(0, end + 4);

        int status = 0;
        if (std::sscanf(answer.c_str(), "HTTP/1.1 %d", &status) != 1) {
            return 0;
        }
        if (status == 101) {
            const std::string text = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
            std::array<u8, SHA_DIGEST_LENGTH> digest;
            SHA1(reinterpret_cast<const u8*>(text.data()), text.size(), digest.data());
            if (answer.find(ToBase64(digest.data(), digest.size())) == std::string::npos) {
                return 0;
            }
            open = true;
        }
        return status;
    }

    void SendFrame(Opcode opcode, std::string_view payload) {
        std::string frame;
        frame.push_back(static_cast<char>(0x80 | opcode));
        // Clients have to mask what they send.
        if (payload.size() < 126) {
            frame.push_back(static_cast<char>(0x80 | payload.size()));
        } else {
            frame.push_back(static_cast<char>(0x80 | 126));
            frame.push_back(static_cast<char>(payload.size() >> 8));
            frame.push_back(static_cast<char>(payload.size()));
        }
        std::array<u8, 4> mask;
        RAND_bytes(mask.data(), static_cast<int>(mask.size()));
        frame.append(reinterpret_cast<const char*>(mask.data()), mask.size());
        for (std::size_t i = 0; i < payload.size(); ++i) {
            frame.push_back(static_cast<char>(payload[i] ^ mask[i % 4]));
        }
        Write(frame);
    }

    std::optional<std::string> Receive(Clock::time_point deadline) {
        while (open) {
            if (auto message = TakeMessage()) {
                return message;
            }
            if (!open || !Read(deadline)) {
                break;
            }
        }
        return std::nullopt;
    }

    bool open = false;

private:
    /// Waits until the last operation can go on. Returns false if it failed or took too long.
    bool WaitForSsl(int result, Clock::time_point deadline) {
        const int error = SSL_get_error(ssl, result);
        if (error != SSL_ERROR_WANT_READ && error != SSL_ERROR_WANT_WRITE) {
            open = false;
            return false;
        }
        return socket.Wait(error == SSL_ERROR_WANT_READ ? Socket::Event::Read
                                                        : Socket::Event::Write,
                           deadline - Clock::now());
    }

    bool Write(std::string_view data) {
        const auto deadline = Clock::now() + SendTimeout;
        while (!data.empty()) {
            int sent;
            if (ssl) {
                sent = SSL_write(ssl, data.data(), static_cast<int>(data.size()));
                if (sent <= 0 && WaitForSsl(sent, deadline)) {
                    continue;
                }
            } else {
                sent = static_cast<int>(
                    ::send(socket.Get(), data.data(), static_cast<int>(data.size()), MSG_NOSIGNAL));
                if (sent < 0 && Socket::WouldBlock() &&
                    socket.Wait(Socket::Event::Write, deadline - Clock::now())) {
                    continue;
                }
            }
            if (sent <= 0) {
                open = false;
                return false;
            }
            data.remove_prefix(sent);
        }
        return true;
    }

    /// Adds what has arrived to the input. Returns false if nothing did before the deadline.
    bool Read(Clock::time_point deadline) {
        std::array<char, 4096> buffer;
        while (true) {
            int size;
            if (ssl) {
                size = SSL_read(ssl, buffer.data(), static_cast<int>(buffer.size()));
                if (size <= 0) {
                    if (WaitForSsl(size, deadline)) {
                        continue;
                    }
                    return false;
                }
            } else {
                size = static_cast<int>(
                    ::recv(socket.Get(), buffer.data(), static_cast<int>(buffer.size()), 0));
                if (size < 0 && Socket::WouldBlock()) {
                    if (socket.Wait(Socket::Event::Read, deadline - Clock::now())) {
                        continue;
                    }
                    return false;
                }
                if (size <= 0) {
                    open = false;
                    return false;
                }
            }
            input.append(buffer.data(), size);
            return true;
        }
    }

    /// Takes the next whole message out of the input.
    std::optional<std::string> TakeMessage() {
        while (input.size() >= 2) {
            const auto byte = [this](std::size_t i) { return static_cast<u8>(input[i]); };
            const bool is_last = (byte(0) & 0x80) != 0;
            const u8 opcode = byte(0) & 0x0F;
            const bool is_masked = (byte(1) & 0x80) != 0;
            u64 size = byte(1) & 0x7F;
            std::size_t start = 2;
            if (size >= 126) {
                const std::size_t length = size == 126 ? 2 : 8;
                if (input.size() < start + length) {
                    return std::nullopt;
                }
                size = 0;
                for (std::size_t i = 0; i < length; ++i) {
                    size = (size << 8) | byte(start + i);
                }
                start += length;
            }
            if (is_masked || size > MaxMessageSize || message.size() + size > MaxMessageSize) {
                open = false;
                return std::nullopt;
            }
            if (input.size() < start + size) {
                return std::nullopt;
            }
            const std::string payload = input.substr(start, size);
            input.erase(0, start + size);

            switch (opcode) {
            case OpContinuation:
            case OpText:
            case OpBinary:
                message += payload;
                if (is_last) {
                    return std::exchange(message, {});
                }
                break;
            case OpPing:
                SendFrame(OpPong, payload);
                break;
            case OpClose:
                SendFrame(OpClose, payload.substr(0, 2));
                open = false;
                return std::nullopt;
            default:
                break;
            }
        }
        return std::nullopt;
    }

    Socket socket;
    SSL* ssl = nullptr;
    std::string input;   ///< What was received and not read yet.
    std::string message; ///< Beginning of a message that is split into several frames.
};

WebSocket::WebSocket(std::unique_ptr<Impl> impl_) : impl{std::move(impl_)} {}

WebSocket::~WebSocket() {
    if (impl->open) {
        impl->SendFrame(OpClose, std::string_view{"\x03\xE8", 2});
    }
}

WebSocket::Result WebSocket::Connect(const std::string& address, const Headers& headers) {
    const bool is_secure = address.starts_with("wss://");
    if (!is_secure && !address.starts_with("ws://")) {
        return {};
    }
    // The rest of the code knows these addresses as http and https.
    const Common::URLInfo url = Common::SplitUrl("http" + address.substr(2));
    Socket socket = ConnectTcp(url.host, url.port);
    if (!socket.IsValid()) {
        LOG_ERROR(Network, "Could not connect to {}:{}", url.host, url.port);
        return {};
    }
    auto impl = std::make_unique<Impl>(std::move(socket));
    if (is_secure && !impl->StartTls(url.host)) {
        return {};
    }
    const int status = impl->Upgrade(url, headers);
    if (!impl->open) {
        LOG_ERROR(Network, "{}:{} answered with status {}", url.host, url.port, status);
        return {nullptr, status};
    }
    return {std::unique_ptr<WebSocket>{new WebSocket{std::move(impl)}}, status};
}

bool WebSocket::IsOpen() const {
    return impl->open;
}

void WebSocket::Send(std::string_view text) {
    if (impl->open && text.size() <= MaxMessageSize - 1) {
        impl->SendFrame(OpText, text);
    }
}

std::optional<std::string> WebSocket::Receive(std::chrono::milliseconds timeout) {
    return impl->Receive(Clock::now() + timeout);
}

} // namespace Network
