// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/settings.h"
#include "network/network.h"
#include "network/online/online.h"
#include "network/online/tunnel.h"

using namespace Network;
using namespace std::chrono_literals;

TEST_CASE("ParseRoomCode", "[network]") {
    REQUIRE(ParseRoomCode("ABC234") == "ABC234");
    REQUIRE(ParseRoomCode("  abc234\n") == "ABC234");
    REQUIRE(ParseRoomCode("https://example.com/i/abc234") == "ABC234");
    REQUIRE(ParseRoomCode("zemu://join/ABC234") == "ABC234");
    REQUIRE(ParseRoomCode("zemu://join/ABC234/") == "ABC234");
    REQUIRE(ParseRoomCode("wss://example.com/rooms/ABC234") == "ABC234");
    REQUIRE(ParseRoomCode("Play with me: ABC234\nhttps://example.com/i/ABC234 :)") == "ABC234");
    REQUIRE(ParseRoomCode("") == "");
    REQUIRE(ParseRoomCode("ABC23") == "");
    REQUIRE(ParseRoomCode("192.168.1.10") == "");
    REQUIRE(ParseRoomCode("https://example.com/i/ABC2345") == "");
    REQUIRE(ParseRoomCode("https://example.com/other/ABC234") == "");
}

TEST_CASE("MakeNickname", "[network]") {
    REQUIRE(MakeNickname("Zayle") == "Zayle");
    REQUIRE(MakeNickname("Zaylé99") == "Zayl99");
    // Short names, and the one that every console has at first, get a number.
    REQUIRE(MakeNickname("Zoé").starts_with("Zo "));
    REQUIRE(MakeNickname("Zoé") == MakeNickname("Zoé"));
    REQUIRE(MakeNickname("Z EMU").starts_with("Z EMU "));
    REQUIRE(MakeNickname("ゼイル").starts_with("Player "));
    for (const std::string name : {"", "a", "Z EMU", "ゼイル", "abcdefghijklmnopqrstuvwxyz"}) {
        const std::string nickname = MakeNickname(name);
        REQUIRE(nickname.size() >= 4);
        REQUIRE(nickname.size() <= 20);
    }
}

TEST_CASE("GetOnlineServiceUrl", "[network]") {
    Settings::values.web_api_url = "https://example.com/";
    REQUIRE(GetOnlineServiceUrl() == "https://example.com");
    REQUIRE(GetOnlineRoomAddress("ABC234") == "wss://example.com/rooms/ABC234");
    REQUIRE(GetInvitationLink("ABC234") == "https://example.com/i/ABC234");
    REQUIRE(ParseRoomCode(GetInvitationLink("ABC234")) == "ABC234");
    Settings::values.web_api_url = "not an address";
    REQUIRE(GetOnlineServiceUrl() == "");
    REQUIRE(GetOnlineRoomAddress("ABC234") == "");
    Settings::values.web_api_url = "";
}

namespace {

/// Takes the signals of one tunnel to the other, like the service on the internet.
class Mailbox {
public:
    void Push(std::string signal) {
        std::scoped_lock lock{mutex};
        signals.push_back(std::move(signal));
    }

    void DeliverTo(Tunnel& tunnel) {
        std::vector<std::string> batch;
        {
            std::scoped_lock lock{mutex};
            batch.swap(signals);
        }
        for (const auto& signal : batch) {
            tunnel.HandleSignal(signal);
        }
    }

private:
    std::mutex mutex;
    std::vector<std::string> signals;
};

} // Anonymous namespace

TEST_CASE("A member joins a room through a tunnel", "[network]") {
    REQUIRE(Init());
    const auto room = GetRoom().lock();
    REQUIRE(room->Create("Room", "", "127.0.0.1", 0, "password", 4));
    REQUIRE(room->GetRoomInformation().port != 0);

    Mailbox to_host, to_guest;
    // Nobody answers at this address: a local network does not need these servers.
    const IceServers servers{.stun_host = "127.0.0.1", .stun_port = 9};
    const auto host_end = Tunnel::ToRoom(
        servers, [&](std::string signal) { to_guest.Push(std::move(signal)); },
        room->GetRoomInformation().port);
    const auto guest_end =
        Tunnel::ToMember(servers, [&](std::string signal) { to_host.Push(std::move(signal)); });

    for (int i = 0; i < 500 && !(host_end->IsConnected() && guest_end->IsConnected()); ++i) {
        to_host.DeliverTo(*host_end);
        to_guest.DeliverTo(*guest_end);
        std::this_thread::sleep_for(10ms);
    }
    REQUIRE(host_end->IsConnected());
    REQUIRE(guest_end->IsConnected());
    REQUIRE(!guest_end->IsRelayed());

    const auto member = GetRoomMember().lock();
    member->Join("Guest", "console", "127.0.0.1", guest_end->GetPort(), 0, NoPreferredMac,
                 "password");
    for (int i = 0; i < 300 && member->GetState() != RoomMember::State::Joined; ++i) {
        std::this_thread::sleep_for(10ms);
    }
    REQUIRE(member->GetState() == RoomMember::State::Joined);
    REQUIRE(room->GetRoomMemberList().size() == 1);
    REQUIRE(room->GetRoomMemberList()[0].nickname == "Guest");

    member->Leave();
    for (int i = 0; i < 300 && !room->GetRoomMemberList().empty(); ++i) {
        std::this_thread::sleep_for(10ms);
    }
    REQUIRE(room->GetRoomMemberList().empty());
    Shutdown();
}

// This one needs the service on the internet. See online-server/with-service.js.
TEST_CASE("A member joins a room with its code", "[network]") {
    const char* service = std::getenv("Z_EMU_ONLINE_SERVICE");
    if (!service) {
        SKIP("Z_EMU_ONLINE_SERVICE has no address");
    }
    Settings::values.web_api_url = service;
    REQUIRE(Init());
    const auto room = GetRoom().lock();
    REQUIRE(room->Create("Room", "", "127.0.0.1", 0, "password", 4, "Host"));
    REQUIRE(room->GoOnline(false, false) == OnlineError::None);
    const std::string code = room->GetOnlineCode();
    REQUIRE(ParseRoomCode(code) == code);

    const auto member = GetRoomMember().lock();
    std::optional<RoomMember::Error> error;
    member->BindOnError([&error](const RoomMember::Error& value) { error = value; });
    const auto join = [&member](const std::string& room_code, const std::string& password) {
        member->Join("Guest", "console", GetOnlineRoomAddress(room_code).c_str(), 0, 0,
                     NoPreferredMac, password);
        for (int i = 0; i < 500 && member->GetState() == RoomMember::State::Joining; ++i) {
            std::this_thread::sleep_for(10ms);
        }
        // The error comes right after the state.
        std::this_thread::sleep_for(50ms);
        return member->GetState();
    };
    REQUIRE(join(code == "ABC234" ? "ABC235" : "ABC234", "") == RoomMember::State::Idle);
    REQUIRE(error == RoomMember::Error::RoomNotFound);
    REQUIRE(join(code, "wrong") == RoomMember::State::Idle);
    REQUIRE(error == RoomMember::Error::WrongPassword);
    error.reset();
    REQUIRE(join(code, "password") == RoomMember::State::Joined);
    REQUIRE(!error);
    REQUIRE(GetCurrentRoomCode() == code);
    REQUIRE(room->GetRoomMemberList().size() == 1);

    // The guest learns that the host closes the room.
    room->Destroy();
    for (int i = 0; i < 1000 && member->IsConnected(); ++i) {
        std::this_thread::sleep_for(10ms);
    }
    std::this_thread::sleep_for(50ms);
    REQUIRE(!member->IsConnected());
    REQUIRE(error == RoomMember::Error::LostConnection);
    Shutdown();
    Settings::values.web_api_url = "";
}
