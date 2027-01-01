// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "common/common_types.h"

namespace Network {

/**
 * A small client for WebSockets (RFC 6455) that exchanges text messages.
 * It must be used by one thread at a time.
 */
class WebSocket {
public:
    using Headers = std::vector<std::pair<std::string, std::string>>;

    struct Result {
        std::unique_ptr<WebSocket> socket; ///< Null if there is no connection.
        int http_status = 0;               ///< What the server answered, or 0 without an answer.
    };

    /// Connects to an address that starts with ws:// or wss://.
    static Result Connect(const std::string& url, const Headers& headers = {});
    ~WebSocket();

    bool IsOpen() const;
    void Send(std::string_view text);

    /// Waits for a message, for as long as the timeout at most.
    std::optional<std::string> Receive(std::chrono::milliseconds timeout);

private:
    class Impl;
    explicit WebSocket(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl;
};

} // namespace Network
