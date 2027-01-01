// Copyright 2027 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include "core/core.h"
#include "core/hle/service/cfg/cfg.h"
#include "ios/multiplayer.h"
#include "network/network.h"
#include "network/online/online.h"

namespace IOSFrontend {

namespace {

using State = Network::RoomMember::State;
using Error = Network::RoomMember::Error;

RoomResult GetResult(Error error) {
    switch (error) {
    case Error::RoomNotFound:
        return RoomResult::RoomNotFound;
    case Error::ServiceUnavailable:
        return RoomResult::ServiceUnavailable;
    case Error::HostUnreachable:
    case Error::CouldNotConnect:
        return RoomResult::HostUnreachable;
    case Error::NetworkBlocked:
        return RoomResult::NetworkBlocked;
    case Error::WrongPassword:
        return RoomResult::WrongPassword;
    case Error::WrongVersion:
        return RoomResult::WrongVersion;
    case Error::RoomIsFull:
        return RoomResult::RoomIsFull;
    case Error::HostKicked:
    case Error::HostBanned:
        return RoomResult::Removed;
    case Error::LostConnection:
        return RoomResult::ConnectionLost;
    default:
        return RoomResult::Failed;
    }
}

} // Anonymous namespace

Multiplayer& Multiplayer::GetInstance() {
    static Multiplayer instance;
    return instance;
}

void Multiplayer::Initialize(std::function<void()> on_change,
                             std::function<void(RoomResult)> on_lost_) {
    on_lost = std::move(on_lost_);
    const auto member = Network::GetRoomMember().lock();
    if (!member) {
        return;
    }
    // These run on the thread of the member. It is the one that changes the list of players.
    member->BindOnStateChanged([this, on_change](const State&) {
        {
            std::scoped_lock lock{mutex};
            cv.notify_all();
        }
        on_change();
    });
    member->BindOnError([this](const Error& error) { OnError(error); });
    member->BindOnRoomInformationChanged(
        [this, on_change, room_member = member.get()](const Network::RoomInformation&) {
            {
                std::scoped_lock lock{mutex};
                players.clear();
                for (const auto& player : room_member->GetMemberInformation()) {
                    players.push_back({player.nickname, player.game_info.name});
                }
            }
            on_change();
        });
}

void Multiplayer::OnError(Error error) {
    if (error == Error::PermissionDenied || error == Error::NoSuchUser) {
        return;
    }
    const RoomResult result = GetResult(error);
    {
        std::scoped_lock lock{mutex};
        if (is_joining) {
            failure = result;
            cv.notify_all();
            return;
        }
    }
    CloseRoom();
    on_lost(result);
}

RoomResult Multiplayer::Invite(const std::string& room_name, const std::string& nickname) {
    std::scoped_lock join_lock{join_mutex};
    auto& system = Core::System::GetInstance();
    {
        std::scoped_lock lock{mutex};
        is_joining = true;
        failure.reset();
    }
    RoomResult result = RoomResult::Failed;
    switch (Network::InviteFriends(room_name, Network::MakeNickname(nickname),
                                   Service::CFG::GetConsoleIdHash(system),
                                   Service::CFG::GetConsoleMacAddress(system))) {
    case Network::OnlineError::None:
        result = WaitUntilJoined();
        break;
    case Network::OnlineError::ServiceUnavailable:
    case Network::OnlineError::NoRelay:
        result = RoomResult::ServiceUnavailable;
        break;
    case Network::OnlineError::TooManyRooms:
        result = RoomResult::TooManyRooms;
        break;
    case Network::OnlineError::WrongVersion:
        result = RoomResult::WrongVersion;
        break;
    case Network::OnlineError::RoomNotCreated:
        break;
    }
    if (result != RoomResult::Success) {
        Leave();
    }
    return result;
}

RoomResult Multiplayer::Join(const std::string& code, const std::string& password,
                             const std::string& nickname) {
    const auto member = Network::GetRoomMember().lock();
    if (!member) {
        return RoomResult::Failed;
    }
    // If the player has just cancelled, this waits until it is over.
    std::scoped_lock join_lock{join_mutex};
    auto& system = Core::System::GetInstance();
    {
        std::scoped_lock lock{mutex};
        is_joining = true;
        failure.reset();
    }
    member->Join(Network::MakeNickname(nickname), Service::CFG::GetConsoleIdHash(system),
                 Network::GetOnlineRoomAddress(code).c_str(), 0, 0,
                 Service::CFG::GetConsoleMacAddress(system), password);
    const RoomResult result = WaitUntilJoined();
    if (result != RoomResult::Success) {
        Leave();
    }
    return result;
}

RoomResult Multiplayer::WaitUntilJoined() {
    std::unique_lock lock{mutex};
    cv.wait_for(lock, std::chrono::seconds{10}, [this] { return failure || IsInRoom(); });
    is_joining = false;
    if (failure) {
        return *failure;
    }
    return IsInRoom() ? RoomResult::Success : RoomResult::HostUnreachable;
}

void Multiplayer::Leave() {
    {
        std::scoped_lock lock{mutex};
        if (is_joining && !failure) {
            failure = RoomResult::Cancelled;
            cv.notify_all();
        }
    }
    if (const auto member = Network::GetRoomMember().lock()) {
        member->Leave();
    }
    CloseRoom();
}

void Multiplayer::CloseRoom() {
    std::scoped_lock lock{close_mutex};
    if (const auto room = Network::GetRoom().lock();
        room && room->GetState() == Network::Room::State::Open) {
        room->Destroy();
    }
}

bool Multiplayer::IsInRoom() const {
    const auto member = Network::GetRoomMember().lock();
    return member &&
           (member->GetState() == State::Joined || member->GetState() == State::Moderator);
}

bool Multiplayer::IsHost() const {
    const auto room = Network::GetRoom().lock();
    return room && room->GetState() == Network::Room::State::Open;
}

std::string Multiplayer::GetCode() const {
    return Network::GetCurrentRoomCode();
}

std::vector<Player> Multiplayer::GetPlayers() const {
    std::scoped_lock lock{mutex};
    return players;
}

} // namespace IOSFrontend
