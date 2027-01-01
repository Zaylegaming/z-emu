// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// A player without a screen, to check the apps with somebody else in the room.
// The address of the service, in online-server/, is in Z_EMU_ONLINE_SERVICE.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include "common/settings.h"
#include "network/network.h"
#include "network/online/online.h"

using namespace Network;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {

bool WaitUntilJoined(const RoomMember& member) {
    for (int i = 0; i < 1000 && member.GetState() == RoomMember::State::Joining; ++i) {
        std::this_thread::sleep_for(10ms);
    }
    return member.IsConnected();
}

void Watch(const RoomMember& member, std::chrono::seconds duration) {
    const auto end = Clock::now() + duration;
    while (Clock::now() < end && member.IsConnected()) {
        std::this_thread::sleep_for(100ms);
    }
    std::printf(member.IsConnected() ? "time is up\n" : "the room is closed\n");
}

} // Anonymous namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const char* service = std::getenv("Z_EMU_ONLINE_SERVICE");
    const std::string mode = argc > 1 ? argv[1] : "";
    const bool is_host = mode == "host" && argc == 4;
    if (!service || !(is_host || (mode == "join" && argc == 5))) {
        std::printf("Usage: network_player host <name> <seconds>\n"
                    "       network_player join <name> <seconds> <code>\n");
        return 2;
    }
    Settings::values.web_api_url = service;
    const std::string name = MakeNickname(argv[2]);
    const std::chrono::seconds duration{std::atoi(argv[3])};

    Init();
    int status = 1;
    {
        const auto room = GetRoom().lock();
        const auto member = GetRoomMember().lock();
        member->BindOnError(
            [](const RoomMember::Error& error) { std::printf("error: %s\n", GetErrorStr(error)); });
        member->BindOnRoomInformationChanged([&member](const RoomInformation&) {
            std::string names;
            for (const auto& player : member->GetMemberInformation()) {
                names += (names.empty() ? "" : ", ") + player.nickname;
            }
            std::printf("players: %s\n", names.c_str());
        });
        if (is_host) {
            const OnlineError error =
                InviteFriends("Room of " + name, name, "console of " + name, NoPreferredMac);
            if (error != OnlineError::None) {
                std::printf("error: %d\n", static_cast<int>(error));
            }
        } else {
            member->Join(name, "console of " + name, GetOnlineRoomAddress(argv[4]).c_str());
        }
        if (WaitUntilJoined(*member)) {
            std::printf("code: %s\n", GetCurrentRoomCode().c_str());
            Watch(*member, duration);
            status = 0;
        }
        member->Leave();
        if (room->GetState() == Room::State::Open) {
            room->Destroy();
        }
    }
    Shutdown();
    return status;
}
