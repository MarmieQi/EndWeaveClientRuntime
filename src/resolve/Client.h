// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace verspan {
struct Segment {
    std::uintptr_t address;
    std::string_view bytes;
    bool executable;
};
struct GameLanguage {
    std::uintptr_t singleton{}, current{}, copy{};
    std::size_t slot{};
};
struct MenuInterfaces {
    GameLanguage language;
    std::uintptr_t screenChanged{};
};
struct Client {
    std::string version;
    int protocol{};
    int requestNetworkSettings{};
    std::uintptr_t playerIdentity{}, clientUuid{};
    std::uintptr_t tickWorld{}, joinWorld{};
    std::size_t externalServer{}, remoteServer{};
    std::uintptr_t sendPacket{}, receivePacket{}, destroyPeer{};
    std::uintptr_t clientJoinFlowStep1{};
    std::size_t joinContextOffset{}, gameInfoSlot{}, gameInfoProtocolOffset{};
    std::uintptr_t requestBuilderUrl{};
    std::uintptr_t realmsSend{}, requestBuilderHeader{};
    std::size_t realmsUrlOffset{};
    std::vector<std::string> ledger;
};
Client resolve(std::span<const Segment> segments);
MenuInterfaces resolveMenu(std::span<const Segment> segments);
std::vector<Segment> loadedSegments();
}
