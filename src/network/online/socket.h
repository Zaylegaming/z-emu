// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <chrono>
#include <utility>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "common/common_types.h"

// Writing to a closed connection must not end the program.
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace Network {

/// Owns a socket of the system, and hides what differs on Windows.
class Socket {
public:
#ifdef _WIN32
    using Handle = SOCKET;
    static constexpr Handle Invalid = INVALID_SOCKET;
#else
    using Handle = int;
    static constexpr Handle Invalid = -1;
#endif
    enum class Event { Read, Write };

    Socket() = default;
    explicit Socket(Handle handle_) : handle{handle_} {
#ifdef SO_NOSIGPIPE
        const int yes = 1;
        setsockopt(handle, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    }
    Socket(Socket&& other) noexcept : handle{std::exchange(other.handle, Invalid)} {}
    Socket& operator=(Socket&& other) noexcept {
        std::swap(handle, other.handle);
        return *this;
    }
    ~Socket() {
        if (!IsValid()) {
            return;
        }
#ifdef _WIN32
        ::closesocket(handle);
#else
        ::close(handle);
#endif
    }

    bool IsValid() const {
        return handle != Invalid;
    }

    Handle Get() const {
        return handle;
    }

    void SetNonBlocking() {
#ifdef _WIN32
        u_long yes = 1;
        ::ioctlsocket(handle, FIONBIO, &yes);
#else
        ::fcntl(handle, F_SETFL, ::fcntl(handle, F_GETFL, 0) | O_NONBLOCK);
#endif
    }

    /// Returns false if nothing happened before the timeout.
    bool Wait(Event event, std::chrono::nanoseconds timeout) const {
        const auto ms = std::chrono::ceil<std::chrono::milliseconds>(timeout).count();
        const int wait = static_cast<int>(ms > 0 ? ms : 0);
#ifdef _WIN32
        WSAPOLLFD descriptor{};
#else
        pollfd descriptor{};
#endif
        descriptor.fd = handle;
        descriptor.events = event == Event::Read ? POLLIN : POLLOUT;
#ifdef _WIN32
        return ::WSAPoll(&descriptor, 1, wait) > 0;
#else
        return ::poll(&descriptor, 1, wait) > 0;
#endif
    }

    /// Whether the last call failed only because it would have to wait.
    static bool WouldBlock() {
#ifdef _WIN32
        return WSAGetLastError() == WSAEWOULDBLOCK;
#else
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
    }

    /// Whether the last call to connect() goes on in the background.
    static bool IsInProgress() {
#ifdef _WIN32
        return WSAGetLastError() == WSAEWOULDBLOCK;
#else
        return errno == EINPROGRESS;
#endif
    }

    /// The address 127.0.0.1, which only programs on this device can reach.
    static sockaddr_in GetLoopback(u16 port) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(port);
        return address;
    }

private:
    Handle handle = Invalid;
};

} // namespace Network
