// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <cstdio>
#include <sstream>
#include <juice/juice.h>
#include "common/logging/log.h"
#include "common/thread.h"
#include "network/online/tunnel.h"

namespace Network {

// The signals are a letter followed by text in the format of the library.
constexpr char SignalDescription = 'd';
constexpr char SignalCandidate = 'c';
constexpr char SignalGatheringDone = 'e';

void from_json(const nlohmann::json& json, IceServers& servers) {
    json.at("stun").at("host").get_to(servers.stun_host);
    json.at("stun").at("port").get_to(servers.stun_port);
    for (const auto& turn : json.at("turn")) {
        servers.turn.push_back({
            .host = turn.at("host"),
            .port = turn.at("port"),
            .username = turn.at("username"),
            .password = turn.at("password"),
        });
    }
    json.at("hideAddresses").get_to(servers.hide_addresses);
}

std::unique_ptr<Tunnel> Tunnel::ToRoom(const IceServers& servers,
                                       std::function<void(std::string)> send_signal,
                                       u16 room_port) {
    // The other side starts, so wait for its description.
    return std::unique_ptr<Tunnel>{new Tunnel{servers, std::move(send_signal), room_port}};
}

std::unique_ptr<Tunnel> Tunnel::ToMember(const IceServers& servers,
                                         std::function<void(std::string)> send_signal) {
    std::unique_ptr<Tunnel> tunnel{new Tunnel{servers, std::move(send_signal), 0}};
    tunnel->SendDescription();
    return tunnel;
}

static void LogFromLibrary(juice_log_level_t level, const char* message) {
    std::printf("[juice] %s\n", message);
    if (level >= JUICE_LOG_LEVEL_ERROR) {
        LOG_ERROR(Network, "{}", message);
    } else {
        // Many of these are expected, such as a relay that first asks for a password.
        LOG_DEBUG(Network, "{}", message);
    }
}

Tunnel::Tunnel(const IceServers& servers, std::function<void(std::string)> send_signal_,
               u16 room_port)
    : send_signal{std::move(send_signal_)}, hide_addresses{servers.hide_addresses},
      local_port{room_port} {
    juice_set_log_level(JUICE_LOG_LEVEL_VERBOSE);
    juice_set_log_handler(LogFromLibrary);

    socket = Socket{::socket(AF_INET, SOCK_DGRAM, 0)};
    sockaddr_in address = Socket::GetLoopback(0);
    socklen_t size = sizeof(address);
    if (::bind(socket.Get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
        ::getsockname(socket.Get(), reinterpret_cast<sockaddr*>(&address), &size) != 0) {
        LOG_ERROR(Network, "Could not create a local socket");
        state = State::Closed;
        return;
    }
    port = ntohs(address.sin_port);
    socket.SetNonBlocking();

    std::vector<juice_turn_server_t> turn_servers;
    for (const auto& turn : servers.turn) {
        turn_servers.push_back({
            .host = turn.host.c_str(),
            .username = turn.username.c_str(),
            .password = turn.password.c_str(),
            .port = turn.port,
        });
    }

    juice_config_t config{};
    config.stun_server_host = servers.stun_host.c_str();
    config.stun_server_port = servers.stun_port;
    config.turn_servers = turn_servers.data();
    config.turn_servers_count = static_cast<int>(turn_servers.size());
    config.user_ptr = this;
    // These are called from a thread of the library.
    config.cb_state_changed = [](juice_agent_t*, juice_state_t new_state, void* user_ptr) {
        auto& tunnel = *static_cast<Tunnel*>(user_ptr);
        LOG_DEBUG(Network, "Tunnel: {}", juice_state_to_string(new_state));
        switch (new_state) {
        case JUICE_STATE_CONNECTED:
            tunnel.state = State::Connected;
            break;
        case JUICE_STATE_COMPLETED:
            tunnel.state = State::Completed;
            break;
        case JUICE_STATE_FAILED:
            tunnel.state = State::Closed;
            break;
        default:
            break;
        }
    };
    config.cb_candidate = [](juice_agent_t*, const char* candidate, void* user_ptr) {
        auto& tunnel = *static_cast<Tunnel*>(user_ptr);
        if (tunnel.IsUsable(candidate)) {
            tunnel.send_signal(SignalCandidate + std::string{candidate});
        }
    };
    config.cb_gathering_done = [](juice_agent_t*, void* user_ptr) {
        static_cast<Tunnel*>(user_ptr)->send_signal({SignalGatheringDone});
    };
    config.cb_recv = [](juice_agent_t*, const char* data, std::size_t length, void* user_ptr) {
        auto& tunnel = *static_cast<Tunnel*>(user_ptr);
        if (tunnel.local_port != 0) {
            const sockaddr_in destination = Socket::GetLoopback(tunnel.local_port);
            ::sendto(tunnel.socket.Get(), data, static_cast<int>(length), 0,
                     reinterpret_cast<const sockaddr*>(&destination), sizeof(destination));
        }
    };
    agent = juice_create(&config);
    thread = std::thread([this] { ReadLocalSocket(); });
}

Tunnel::~Tunnel() {
    is_stopping = true;
    if (thread.joinable()) {
        // Wakes the thread up.
        const sockaddr_in address = Socket::GetLoopback(port);
        ::sendto(socket.Get(), "", 0, 0, reinterpret_cast<const sockaddr*>(&address),
                 sizeof(address));
        thread.join();
    }
    if (agent) {
        juice_destroy(agent);
    }
}

/// The address of a player is in all candidates but those of the relay.
bool Tunnel::IsUsable(const std::string& candidate) const {
    return !hide_addresses || candidate.find(" typ relay") != std::string::npos;
}

void Tunnel::SendDescription() {
    std::array<char, JUICE_MAX_SDP_STRING_LEN> description;
    if (!agent || juice_get_local_description(agent, description.data(), description.size()) < 0) {
        state = State::Closed;
        return;
    }
    // It has no candidates yet: they are only searched for now, and sent one by one.
    send_signal(SignalDescription + std::string{description.data()});
    juice_gather_candidates(agent);
}

void Tunnel::HandleSignal(const std::string& signal) {
    std::printf("[signal] %s\n", signal.c_str());
    if (!agent || signal.empty()) {
        return;
    }
    const std::string text = signal.substr(1);
    switch (signal[0]) {
    case SignalDescription: {
        // Another version of Z Emu could put candidates there.
        std::istringstream lines{text};
        std::string line, description;
        while (std::getline(lines, line)) {
            if (!line.starts_with("a=candidate") || IsUsable(line)) {
                description += line + '\n';
            }
        }
        juice_set_remote_description(agent, description.c_str());
        if (juice_get_state(agent) == JUICE_STATE_DISCONNECTED) {
            SendDescription();
        }
        break;
    }
    case SignalCandidate:
        if (IsUsable(text)) {
            juice_add_remote_candidate(agent, text.c_str());
        }
        break;
    case SignalGatheringDone:
        juice_set_remote_gathering_done(agent);
        break;
    }
}

bool Tunnel::IsRelayed() const {
    std::array<char, JUICE_MAX_CANDIDATE_SDP_STRING_LEN> local{}, remote{};
    juice_get_selected_candidates(agent, local.data(), local.size(), remote.data(), remote.size());
    return std::string_view{local.data()}.find(" typ relay") != std::string_view::npos ||
           std::string_view{remote.data()}.find(" typ relay") != std::string_view::npos;
}

void Tunnel::ReadLocalSocket() {
    Common::SetCurrentThreadName("Online tunnel");
    std::array<char, 4096> buffer;
    while (true) {
        // Before stopping, pass on the last datagrams, which say that the player leaves.
        const bool is_last = is_stopping;
        if (!socket.Wait(Socket::Event::Read, std::chrono::milliseconds{is_last ? 0 : 100})) {
            if (is_last) {
                return;
            }
            continue;
        }
        sockaddr_in sender{};
        socklen_t size = sizeof(sender);
        const auto length = ::recvfrom(socket.Get(), buffer.data(), static_cast<int>(buffer.size()),
                                       0, reinterpret_cast<sockaddr*>(&sender), &size);
        if (length <= 0) {
            // On Windows, there are errors after writing to a port that is closed.
            continue;
        }
        const u16 sender_port = ntohs(sender.sin_port);
        u16 expected = 0;
        local_port.compare_exchange_strong(expected, sender_port);
        if (sender.sin_addr.s_addr == htonl(INADDR_LOOPBACK) && sender_port == local_port) {
            juice_send(agent, buffer.data(), static_cast<std::size_t>(length));
        }
    }
}

} // namespace Network
