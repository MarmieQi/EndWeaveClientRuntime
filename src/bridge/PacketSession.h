// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "../Embed.h"
#include <string>
#include <cstdint>
#include <string_view>

namespace ew::bridge {
struct PlayerUuid {
    std::uint64_t high, low;
};

class PacketSession {
public:
    void selectServer(int protocol) { selectedProtocol = protocol; }
    void bind(decltype(&ew_packet) callback, int handshakeId) {
        exchange = callback;
        requestNetworkSettings = handshakeId;
    }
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
    decltype(&ew_packet) exchange{};
    void* active{};
    bool failed{};
};
}
