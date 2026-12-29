// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "PacketSession.h"
#include <utility>
#include <cinttypes>
#include <cstdio>

namespace verspan::bridge {
namespace {
struct Frame {
    std::string_view header;
    std::string& output;
};

void replace(void* ctx, int id, const char* payload, std::size_t size) {
    auto& [header, output] = *static_cast<Frame*>(ctx);
    if (!header.empty()) {
        output.assign(header);
    } else {
        // The local recipient of an upstream scheduled packet is the primary client.
        output.clear();
        while (id >= 128) {
            output.push_back(static_cast<char>((id & 127) | 128));
            id >>= 7;
        }
        output.push_back(static_cast<char>(id));
    }
    output.append(payload, size);
}
}

int PacketSession::selectExternal(int protocol, int fallbackProtocol, bool enabled) {
    if (!enabled) {
        selectServer(0);
        return 0;
    }
    const int target = protocol > 0 ? protocol : (fallbackProtocol > 0 ? fallbackProtocol : 0);
    selectServer(target);
    return target;
}

bool PacketSession::selectFriend(int protocol, int local, bool enabled, decltype(&verspan_can_translate) canTranslate) {
    const bool translate = enabled && protocol > 0 && protocol != local && canTranslate && canTranslate(protocol);
    selectServer(protocol, translate);
    return translate;
}

bool PacketSession::isHandshakeFrame(std::string_view frame) const {
    if (requestNetworkSettings <= 0 || frame.empty()) return false;
    const auto first = static_cast<unsigned char>(frame.front());
    const std::size_t prefix = (first & 128) ? 2 : 1;
    if (frame.size() < prefix || (prefix == 2 && (frame[1] & 128))) return false;
    const int id = (first & 127) | (prefix == 2 ? (frame[1] & 7) << 7 : 0);
    return id == requestNetworkSettings;
}

PacketResult PacketSession::handle(void* peer, bool outbound, std::string_view frame, std::string& replacement) {
    if (!exchange || frame.empty() || (!outbound && active != peer)) return PacketResult::Pass;
    // The Bedrock packet header has a 10-bit id and two 2-bit subclient fields.
    auto first = static_cast<unsigned char>(frame.front());
    std::size_t prefix = (first & 128) ? 2 : 1;
    if (frame.size() < prefix || (prefix == 2 && (frame[1] & 128)))
        return active == peer ? PacketResult::Error : PacketResult::Pass;
    int id = (first & 127) | (prefix == 2 ? (frame[1] & 7) << 7 : 0);
    int protocol = 0;
    auto op = outbound ? PacketOp::Send : PacketOp::Receive;
    if (outbound && id == requestNetworkSettings) {
        protocol = std::exchange(selectedProtocol, 0);
        identityBound = false;
        active = peer;
        failed = false;
        op = PacketOp::Begin;
    }
    if (active != peer) return PacketResult::Pass;
    if (failed) return PacketResult::Error;
    Frame out{frame.substr(0, prefix), replacement};
    frame.remove_prefix(prefix);
    auto result = exchange(op, protocol, id, frame.data(), frame.size(), replace, &out);
    // A native handshake leaves the peer outside all packet and poll callbacks.
    if (op == PacketOp::Begin && result == PacketResult::Pass) {
        active = nullptr;
        return PacketResult::Pass;
    }
    failed = result == PacketResult::Error;
    return result;
}

void PacketSession::bindIdentity(PlayerUuid uuid) {
    if (!needsIdentity() || !(uuid.high | uuid.low)) return;
    // mce::UUID holds the two numeric halves in display order. Python accepts compact hex.
    char hex[33];
    std::snprintf(hex, sizeof hex, "%016" PRIx64 "%016" PRIx64, uuid.high, uuid.low);
    failed = exchange(PacketOp::Identity, 0, 0, hex, sizeof hex - 1, nullptr, nullptr) == PacketResult::Error;
    identityBound = !failed;
}

PacketResult PacketSession::poll(void* peer, std::string& frame) {
    if (peer != active) return PacketResult::Pass;
    if (failed) return PacketResult::Error;
    Frame out{{}, frame};
    return exchange(PacketOp::Poll, 0, 0, nullptr, 0, replace, &out);
}

void PacketSession::close(void* peer) {
    if (!active || active != peer) return;
    exchange(PacketOp::Close, 0, 0, nullptr, 0, nullptr, nullptr);
    identityBound = false;
    active = nullptr;
}

void PacketSession::reset() {
    close(active);
    selectedProtocol = 0;
    exchange = nullptr;
}
}
