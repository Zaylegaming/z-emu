// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <json.hpp>
#include "common/common_types.h"
#include "network/online/socket.h"

typedef struct juice_agent juice_agent_t;

namespace Network {

/// The servers that help two players to reach each other. See online-server/src/ice.js.
struct IceServers {
    struct Turn {
        std::string host;
        u16 port;
        std::string username;
        std::string password;
    };
    std::string stun_host;
    u16 stun_port = 0;
    std::vector<Turn> turn;
    /// Only use the relay, so that the players do not learn the address of each other.
    bool hide_addresses = false;
};

void from_json(const nlohmann::json& json, IceServers& servers);

/**
 * A connection to another player, that crosses the routers of both.
 *
 * ENet does not know about it: it exchanges datagrams with a port of this device, and the tunnel
 * carries them to the same kind of port on the device of the other player.
 *
 * To get connected, both sides have to exchange a few messages, called signals, by other means.
 */
class Tunnel {
public:
    enum class State {
        Connecting,
        Connected, ///< A way was found, but there may be a better one.
        Completed, ///< The best way was found.
        Closed,
    };

    /**
     * Creates the end of the tunnel that is next to the room.
     * @param room_port Port of this device on which the room is.
     */
    static std::unique_ptr<Tunnel> ToRoom(const IceServers& servers,
                                          std::function<void(std::string)> send_signal,
                                          u16 room_port);

    /// Creates the end that is next to the member. The member has to connect to GetPort().
    static std::unique_ptr<Tunnel> ToMember(const IceServers& servers,
                                            std::function<void(std::string)> send_signal);
    ~Tunnel();

    void HandleSignal(const std::string& signal);

    State GetState() const {
        return state;
    }

    bool IsConnected() const {
        return state == State::Connected || state == State::Completed;
    }

    /// The port of this device that the tunnel uses.
    u16 GetPort() const {
        return port;
    }

    /// Whether the data goes through the relay. Only known once connected.
    bool IsRelayed() const;

private:
    Tunnel(const IceServers& servers, std::function<void(std::string)> send_signal, u16 room_port);

    bool IsUsable(const std::string& candidate) const;
    void SendDescription();
    void ReadLocalSocket();

    juice_agent_t* agent = nullptr;
    std::function<void(std::string)> send_signal;
    bool hide_addresses;
    std::atomic<State> state = State::Connecting;

    Socket socket;
    u16 port = 0;
    std::atomic<u16> local_port; ///< Port of ENet: the room, or the member once it has written.
    std::atomic_bool is_stopping = false;
    std::thread thread;
};

} // namespace Network
