// Copyright 2027 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "network/room_member.h"

namespace IOSFrontend {

enum class RoomResult {
    Success,
    Cancelled,
    RoomNotFound,
    ServiceUnavailable,
    HostUnreachable,
    /// The host answers, but the networks allow no connection to it.
    NetworkBlocked,
    WrongPassword,
    WrongVersion,
    RoomIsFull,
    TooManyRooms,
    /// The host removed the player from the room.
    Removed,
    /// The host closed the room, or the connection stopped.
    ConnectionLost,
    Failed,
};

struct Player {
    std::string nickname;
    std::string game; ///< Empty if no game is running.
};

/// Plays with others over the internet. See src/network/online/online.h.
class Multiplayer {
public:
    static Multiplayer& GetInstance();

    /**
     * Call once, after Emulation::Initialize. Both functions run on any thread.
     * @param on_change The room or its players changed.
     * @param on_lost The player is no longer in the room, without having asked for it.
     */
    void Initialize(std::function<void()> on_change, std::function<void(RoomResult)> on_lost);

    /// Creates a room that others join with GetCode(). Takes up to a few seconds.
    RoomResult Invite(const std::string& room_name, const std::string& nickname);

    /// Takes up to half a minute. Leave() stops it.
    RoomResult Join(const std::string& code, const std::string& password,
                    const std::string& nickname);

    /// Leaves the room, and closes it if it is ours.
    void Leave();

    bool IsInRoom() const;
    bool IsHost() const;
    std::string GetCode() const;
    std::vector<Player> GetPlayers() const;

private:
    Multiplayer() = default;

    void OnError(Network::RoomMember::Error error);
    RoomResult WaitUntilJoined();
    void CloseRoom();

    std::function<void(RoomResult)> on_lost;

    mutable std::mutex mutex;
    std::condition_variable cv;
    std::vector<Player> players;
    std::optional<RoomResult> failure;
    bool is_joining{};

    std::mutex join_mutex;
    std::mutex close_mutex;
};

} // namespace IOSFrontend
