// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "network/room.h"
#include "network/room_member.h"

namespace Network {

// Rooms that people join from anywhere with a code of six characters. The room runs in the Z Emu of
// its host. A small service on the internet, in online-server/, only helps the others to find it.

/// Address of the service, which starts with http:// or https://. Can be empty.
std::string GetOnlineServiceUrl();

/// Turns what somebody typed, or an invitation, into a code. Returns nothing if it is neither.
std::string ParseRoomCode(const std::string& text);

/// Address that RoomMember::Join accepts.
std::string GetOnlineRoomAddress(const std::string& code);

/// Whether the address is the one of a room that is found with the service.
bool IsOnlineRoomAddress(const std::string& address);

/// Link that explains how to join the room.
std::string GetInvitationLink(const std::string& code);

/// Code of the room in which the player is, or nothing if it has none.
std::string GetCurrentRoomCode();

/// Turns the name of a console into one that rooms accept. They refuse accents, and two players
/// with the same name, which is common with the name that the console has at first.
std::string MakeNickname(const std::string& username);

/// Asks the service whether it has a relay, which OnlineHost needs to hide the addresses. Can take
/// a few seconds.
bool CanHideAddresses();

/**
 * Creates a room that people can only join with its code, and joins it. If a room of this device is
 * already open, only makes it reachable from the internet. Can take a few seconds.
 */
OnlineError InviteFriends(const std::string& room_name, const std::string& nickname,
                          const std::string& console_id_hash, const MacAddress& mac_address);

/// Makes a room of this device reachable from the internet, as long as the object exists.
class OnlineHost {
public:
    struct Options {
        RoomInformation room;
        std::string password;
        u16 room_port;
        bool is_listed;      ///< Whether anybody can see the room in the list of public rooms.
        bool hide_addresses; ///< Use the relay, to keep the addresses of the players secret.
        std::function<std::vector<Room::Member>()> get_members;
    };

    static std::unique_ptr<OnlineHost> Create(Options options, OnlineError& error);
    ~OnlineHost();

    const std::string& GetCode() const;

    /// Returns a name that stands for the address of a member, whose port is on this device.
    std::string GetAddressName(u16 port) const;

private:
    class Impl;
    explicit OnlineHost(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl;
};

/// Connection of a member to a room that is somewhere on the internet.
class OnlineGuest {
public:
    /**
     * Waits until the host is reached, which can take a few seconds.
     * @param is_cancelled Can be set by another thread to stop.
     * @param error What went wrong, if the result is null and it was not cancelled.
     */
    static std::unique_ptr<OnlineGuest> Connect(const std::string& address,
                                                const std::string& password,
                                                const std::atomic_bool& is_cancelled,
                                                std::optional<RoomMember::Error>& error);
    ~OnlineGuest();

    /// Port of this device that leads to the room.
    u16 GetPort() const;

private:
    class Impl;
    explicit OnlineGuest(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl;
};

} // namespace Network
