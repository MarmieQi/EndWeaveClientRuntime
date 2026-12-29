// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "../Embed.h"
#include <string>
#include <cstdint>
#include <string_view>

namespace verspan::bridge {
struct PlayerUuid {
    std::uint64_t high, low;
};

class PacketSession {
public:
    // A new join supersedes any attempt cancelled before its handshake.
    void selectServer(int protocol, bool enabled = true) {
        selectedProtocol = enabled ? protocol : 0;
    }
    int selectExternal(int protocol, int fallbackProtocol, bool enabled);
    bool selectFriend(int protocol, int local, bool enabled, decltype(&verspan_can_translate) canTranslate);
    void bind(decltype(&verspan_packet) callback, int handshakeId) {
        exchange = callback;
        requestNetworkSettings = handshakeId;
    }
    bool isHandshakeFrame(std::string_view frame) const;
    bool needsIdentity() const { return active && !failed && !identityBound; }
    void bindIdentity(PlayerUuid uuid);
    PacketResult handle(void* peer, bool outbound, std::string_view frame, std::string& replacement);
    PacketResult poll(void* peer, std::string& frame);
    void close(void* peer);
    void reset();
private:
    bool identityBound{};
    int requestNetworkSettings{};
    int selectedProtocol{};
    decltype(&verspan_packet) exchange{};
    void* active{};
    bool failed{};
};
}
