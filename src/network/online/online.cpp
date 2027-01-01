// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <regex>
#include <thread>
#include <fmt/format.h>
#include <json.hpp>
#include <queue>
#include "common/logging/log.h"
#include "common/settings.h"
#include "common/thread.h"
#include "common/web_util.h"
#include "network/network.h"
#include "network/online/online.h"
#include "network/online/tunnel.h"
#include "network/online/web_socket.h"

#ifdef ENABLE_WEB_SERVICE
#include "web_service/web_backend.h"
#endif

namespace Network {

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;

/// Name that the console has at first: see src/core/hle/service/cfg/cfg_defaults.cpp.
constexpr std::string_view DefaultUsername = "Z EMU";
/// How long a guest looks for a way to the host.
constexpr auto ConnectTimeout = 30s;
/// How long it then waits for a direct way, if the first one goes through the relay.
constexpr auto ImproveTimeout = 1500ms;
constexpr auto PingInterval = 25s;
constexpr auto SilenceLimit = 60s;
constexpr auto PlayersInterval = 3s;
/// Players in a room for friends. No game on the console has more.
constexpr u32 FriendSlots = 16;

/// Hands over text from the threads of the tunnels to the one of the WebSocket.
class Outbox {
public:
    void Push(Json message) {
        std::scoped_lock lock{mutex};
        messages.push(std::move(message));
    }

    void SendTo(WebSocket& socket) {
        std::scoped_lock lock{mutex};
        for (; !messages.empty(); messages.pop()) {
            socket.Send(Serialize(messages.front()));
        }
    }

    static std::string Serialize(const Json& message) {
        // Names can hold text that is not valid, which must not be fatal.
        return message.dump(-1, ' ', false, Json::error_handler_t::replace);
    }

private:
    std::mutex mutex;
    std::queue<Json> messages;
};

std::string GetSocketUrl(const std::string& path) {
    // http becomes ws, and https becomes wss.
    const std::string url = GetOnlineServiceUrl();
    return url.empty() ? "" : "ws" + url.substr(4) + path;
}

Json ParseMessage(const std::string& text) {
    Json message = Json::parse(text, nullptr, false);
    return message.is_object() ? message : Json::object();
}

std::string GetType(const Json& message) {
    return message.value("type", "");
}

} // Anonymous namespace

std::string GetOnlineServiceUrl() {
    std::string url = Settings::values.web_api_url.GetValue();
    if (url.empty()) {
        url = ONLINE_SERVICE_URL;
    }
    while (url.ends_with('/')) {
        url.pop_back();
    }
    return url.starts_with("http://") || url.starts_with("https://") ? url : "";
}

std::string ParseRoomCode(const std::string& text) {
    static const std::regex code_only{R"(\s*([A-Za-z0-9]{6})\s*)"};
    // People can paste the whole message that they received.
    static const std::regex link{
        R"((?:https?://[^/\s]+/i|zemu://join|wss?://[^/\s]+/rooms)/([A-Za-z0-9]{6})(?![A-Za-z0-9]))"};
    std::smatch match;
    if (!std::regex_match(text, match, code_only) && !std::regex_search(text, match, link)) {
        return {};
    }
    std::string code = match[1];
    std::transform(code.begin(), code.end(), code.begin(),
                   [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
    return code;
}

std::string GetOnlineRoomAddress(const std::string& code) {
    return GetSocketUrl("/rooms/" + code);
}

bool IsOnlineRoomAddress(const std::string& address) {
    return address.starts_with("ws://") || address.starts_with("wss://");
}

std::string GetInvitationLink(const std::string& code) {
    return GetOnlineServiceUrl() + "/i/" + code;
}

std::string GetCurrentRoomCode() {
    if (const auto room = GetRoom().lock(); room && room->GetState() == Room::State::Open) {
        return room->GetOnlineCode();
    }
    if (const auto member = GetRoomMember().lock(); member && member->IsConnected()) {
        return member->GetOnlineCode();
    }
    return {};
}

std::string MakeNickname(const std::string& username) {
    // The same rule as Room::RoomImpl::IsValidNickname.
    std::string nickname;
    for (const char c : username) {
        const bool is_letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (is_letter || (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '_' || c == '-') {
            nickname += c;
        }
    }
    nickname = nickname.substr(0, 20);
    if (nickname.size() < 4 || nickname == DefaultUsername) {
        static const u32 number = std::random_device{}() % 9000 + 1000;
        nickname = fmt::format("{} {}", nickname.empty() ? "Player" : nickname, number);
    }
    return nickname;
}

bool CanHideAddresses() {
#ifdef ENABLE_WEB_SERVICE
    const std::string url = GetOnlineServiceUrl();
    if (url.empty()) {
        return false;
    }
    const auto reply = WebService::Client{url, "", ""}.GetJson("/status", true);
    const Json status = ParseMessage(reply.returned_data);
    return status.contains("relay") && status["relay"] == true;
#else
    return false;
#endif
}

OnlineError InviteFriends(const std::string& room_name, const std::string& nickname,
                          const std::string& console_id_hash, const MacAddress& mac_address) {
    const auto room = GetRoom().lock();
    const auto member = GetRoomMember().lock();
    if (!room || !member) {
        return OnlineError::RoomNotCreated;
    }
    if (room->GetState() == Room::State::Open) {
        return room->GoOnline(false, false);
    }
    // Only this device can reach the port: the others come through the internet.
    if (!room->Create(room_name, "", "127.0.0.1", 0, "", FriendSlots, nickname, "%none%",
                      std::numeric_limits<u64>::max())) {
        return OnlineError::RoomNotCreated;
    }
    const OnlineError error = room->GoOnline(false, false);
    if (error != OnlineError::None) {
        room->Destroy();
        return error;
    }
    member->Join(nickname, console_id_hash, "127.0.0.1", room->GetRoomInformation().port, 0,
                 mac_address);
    return OnlineError::None;
}

// OnlineHost

class OnlineHost::Impl {
public:
    explicit Impl(Options options_) : options{std::move(options_)} {}

    ~Impl() {
        is_stopping = true;
        if (thread.joinable()) {
            thread.join();
        }
    }

    OnlineError Create() {
        auto [socket, status] = WebSocket::Connect(GetSocketUrl("/rooms/create"));
        if (!socket) {
            return status == 429 || status == 503 ? OnlineError::TooManyRooms
                                                  : OnlineError::ServiceUnavailable;
        }
        // IDs that are not those of a game are not sent: JSON would change them.
        const u64 game_id = options.room.preferred_game_id;
        socket->Send(Outbox::Serialize({
            {"type", "create"},
            {"version", network_version},
            {"name", options.room.name},
            {"description", options.room.description},
            {"owner", options.room.host_username},
            {"maxPlayers", options.room.member_slots},
            {"preferredGameName", options.room.preferred_game},
            {"preferredGameId", game_id < (1ULL << 53) ? game_id : 0},
            {"password", options.password},
            {"listed", options.is_listed},
            {"hideAddresses", options.hide_addresses},
        }));
        const Json answer = ParseMessage(socket->Receive(15s).value_or(""));
        if (GetType(answer) == "refused") {
            const std::string reason = answer.value("reason", "");
            LOG_ERROR(Network, "The online service refused the room: {}", reason);
            return reason == "version"    ? OnlineError::WrongVersion
                   : reason == "no-relay" ? OnlineError::NoRelay
                                          : OnlineError::ServiceUnavailable;
        }
        if (GetType(answer) != "created") {
            return OnlineError::ServiceUnavailable;
        }
        code = answer.value("code", "");
        token = answer.value("token", "");
        // From now on, the service waits for the host.
        if (!Connect()) {
            return OnlineError::ServiceUnavailable;
        }
        LOG_INFO(Network, "The room is online with the code {}", code);
        thread = std::thread([this] { Run(); });
        return OnlineError::None;
    }

    std::string GetAddressName(u16 port) const {
        std::scoped_lock lock{guests_mutex};
        for (const auto& [id, guest] : guests) {
            if (guest.tunnel->GetPort() == port) {
                return guest.address;
            }
        }
        return {};
    }

    std::string code;

private:
    struct Guest {
        std::unique_ptr<Tunnel> tunnel;
        std::string address;
        Clock::time_point since = Clock::now();
        bool was_connected = false;
    };

    bool Connect() {
        auto result = WebSocket::Connect(GetSocketUrl(fmt::format("/rooms/{}/host", code)),
                                         {{"Authorization", "Bearer " + token}});
        socket = std::move(result.socket);
        last_heard = last_ping = Clock::now();
        sent_players = nullptr;
        return socket != nullptr;
    }

    void Run() {
        Common::SetCurrentThreadName("Online host");
        auto retry_delay = 1s;
        auto next_try = Clock::now();
        while (!is_stopping) {
            RemoveLostGuests();
            if (socket && socket->IsOpen()) {
                retry_delay = 1s;
                Exchange();
                continue;
            }
            // The players who are already there stay connected.
            if (socket) {
                LOG_WARNING(Network, "Lost the online service");
                socket.reset();
                next_try = Clock::now();
            }
            if (Clock::now() >= next_try) {
                if (!Connect()) {
                    retry_delay = std::min(retry_delay * 2, 30s);
                    next_try = Clock::now() + retry_delay;
                }
                continue;
            }
            std::this_thread::sleep_for(100ms);
        }
        if (socket) {
            outbox.Push({{"type", "close"}});
            outbox.SendTo(*socket);
        }
        std::scoped_lock lock{guests_mutex};
        guests.clear();
    }

    void Exchange() {
        const auto text = socket->Receive(50ms);
        const auto now = Clock::now();
        if (text) {
            last_heard = now;
            try {
                Handle(ParseMessage(*text));
            } catch (const Json::exception& e) {
                LOG_ERROR(Network, "Unexpected message from the online service: {}", e.what());
            }
        }
        if (now - last_ping > PingInterval) {
            last_ping = now;
            socket->Send("ping");
        }
        if (now - last_heard > SilenceLimit) {
            socket.reset();
            return;
        }
        if (now - last_players > PlayersInterval) {
            last_players = now;
            SendPlayers();
        }
        outbox.SendTo(*socket);
    }

    void Handle(const Json& message) {
        const std::string type = GetType(message);
        if (type == "guest") {
            const std::string id = message.at("guest");
            auto tunnel = Tunnel::ToRoom(
                message.at("ice").get<IceServers>(),
                [this, id](std::string signal) {
                    outbox.Push({{"type", "signal"}, {"guest", id}, {"data", std::move(signal)}});
                },
                options.room_port);
            std::scoped_lock lock{guests_mutex};
            guests[id] = Guest{std::move(tunnel), message.at("address")};
        } else if (type == "signal") {
            const auto guest = guests.find(message.at("guest"));
            if (guest != guests.end()) {
                guest->second.tunnel->HandleSignal(message.at("data"));
            }
        }
    }

    void RemoveLostGuests() {
        const auto now = Clock::now();
        for (auto it = guests.begin(); it != guests.end();) {
            Guest& guest = it->second;
            if (guest.tunnel->IsConnected() && !guest.was_connected) {
                guest.was_connected = true;
                LOG_INFO(Network, "A player is connected {}",
                         guest.tunnel->IsRelayed() ? "through the relay" : "directly");
            }
            if (guest.tunnel->GetState() == Tunnel::State::Closed ||
                (!guest.tunnel->IsConnected() && now - guest.since > 2 * ConnectTimeout)) {
                // Destroyed without the lock, as it can take a moment.
                const auto tunnel = std::move(guest.tunnel);
                std::scoped_lock lock{guests_mutex};
                it = guests.erase(it);
            } else {
                ++it;
            }
        }
    }

    void SendPlayers() {
        Json players = Json::array();
        for (const auto& member : options.get_members()) {
            players.push_back({
                {"nickname", member.nickname},
                {"gameName", member.game_info.name},
                {"gameId", member.game_info.id < (1ULL << 53) ? member.game_info.id : 0},
            });
        }
        if (players != sent_players) {
            outbox.Push({{"type", "players"}, {"players", players}});
            sent_players = std::move(players);
        }
    }

    const Options options;
    std::string token;

    std::unique_ptr<WebSocket> socket;
    Outbox outbox;
    Clock::time_point last_heard, last_ping, last_players;
    Json sent_players;

    mutable std::mutex guests_mutex; ///< Only the thread below changes the guests.
    std::map<std::string, Guest> guests;

    std::atomic_bool is_stopping = false;
    std::thread thread;
};

OnlineHost::OnlineHost(std::unique_ptr<Impl> impl_) : impl{std::move(impl_)} {}

OnlineHost::~OnlineHost() = default;

std::unique_ptr<OnlineHost> OnlineHost::Create(Options options, OnlineError& error) {
    auto impl = std::make_unique<Impl>(std::move(options));
    error = impl->Create();
    if (error != OnlineError::None) {
        return nullptr;
    }
    return std::unique_ptr<OnlineHost>{new OnlineHost{std::move(impl)}};
}

const std::string& OnlineHost::GetCode() const {
    return impl->code;
}

std::string OnlineHost::GetAddressName(u16 port) const {
    return impl->GetAddressName(port);
}

// OnlineGuest

class OnlineGuest::Impl {
public:
    /// Returns what went wrong, if anything. There is no tunnel if it was cancelled.
    std::optional<RoomMember::Error> Connect(const std::string& address,
                                             const std::string& password,
                                             const std::atomic_bool& is_cancelled) {
        auto [socket, status] = WebSocket::Connect(address + "/join");
        if (!socket) {
            return status == 404 ? RoomMember::Error::RoomNotFound
                                 : RoomMember::Error::ServiceUnavailable;
        }
        socket->Send(Outbox::Serialize({
            {"type", "join"},
            {"version", network_version},
            {"password", password},
        }));

        auto deadline = Clock::now() + ConnectTimeout;
        bool is_connected = false;
        bool can_improve = true;
        bool has_answer = false;
        while (socket->IsOpen() && Clock::now() < deadline) {
            if (is_cancelled) {
                tunnel.reset();
                return std::nullopt;
            }
            if (const auto text = socket->Receive(20ms)) {
                const Json message = ParseMessage(*text);
                const std::string type = GetType(message);
                try {
                    if (type == "refused") {
                        return GetError(message.at("reason"));
                    } else if (type == "welcome" && !tunnel) {
                        const auto servers = message.at("ice").get<IceServers>();
                        can_improve = !servers.hide_addresses;
                        tunnel = Tunnel::ToMember(servers, [this](std::string signal) {
                            outbox.Push({{"type", "signal"}, {"data", std::move(signal)}});
                        });
                    } else if (type == "signal" && tunnel) {
                        has_answer = true;
                        tunnel->HandleSignal(message.at("data"));
                    }
                } catch (const Json::exception& e) {
                    LOG_ERROR(Network, "Unexpected message from the online service: {}", e.what());
                    return RoomMember::Error::ServiceUnavailable;
                }
            }
            outbox.SendTo(*socket);
            const auto state = tunnel ? tunnel->GetState() : Tunnel::State::Connecting;
            if (state == Tunnel::State::Connected && !is_connected) {
                is_connected = true;
                if (!can_improve || !tunnel->IsRelayed()) {
                    break;
                }
                deadline = Clock::now() + ImproveTimeout;
            }
            if (state == Tunnel::State::Completed || state == Tunnel::State::Closed) {
                break;
            }
        }
        if (tunnel && tunnel->IsConnected()) {
            LOG_INFO(Network, "Connected to the host {}",
                     tunnel->IsRelayed() ? "through the relay" : "directly");
            return std::nullopt;
        }
        tunnel.reset();
        // The host can answer through the service, and still be out of reach for a game.
        return has_answer ? RoomMember::Error::NetworkBlocked : RoomMember::Error::HostUnreachable;
    }

    static RoomMember::Error GetError(const std::string& reason) {
        LOG_ERROR(Network, "The online service refused to join the room: {}", reason);
        return reason == "password"    ? RoomMember::Error::WrongPassword
               : reason == "full"      ? RoomMember::Error::RoomIsFull
               : reason == "version"   ? RoomMember::Error::WrongVersion
               : reason == "host-away" ? RoomMember::Error::HostUnreachable
                                       : RoomMember::Error::ServiceUnavailable;
    }

    Outbox outbox;
    std::unique_ptr<Tunnel> tunnel;
};

OnlineGuest::OnlineGuest(std::unique_ptr<Impl> impl_) : impl{std::move(impl_)} {}

OnlineGuest::~OnlineGuest() = default;

std::unique_ptr<OnlineGuest> OnlineGuest::Connect(const std::string& address,
                                                  const std::string& password,
                                                  const std::atomic_bool& is_cancelled,
                                                  std::optional<RoomMember::Error>& error) {
    auto impl = std::make_unique<Impl>();
    error = impl->Connect(address, password, is_cancelled);
    if (error || !impl->tunnel) {
        return nullptr;
    }
    return std::unique_ptr<OnlineGuest>{new OnlineGuest{std::move(impl)}};
}

u16 OnlineGuest::GetPort() const {
    return impl->tunnel->GetPort();
}

} // namespace Network
