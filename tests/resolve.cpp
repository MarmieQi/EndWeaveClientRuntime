// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "src/resolve/Client.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 5 || (argc-2)%3) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    input.exceptions(std::ios::failbit | std::ios::badbit);
    std::vector<std::string> backing;
    std::vector<verspan::Segment> segments;
    backing.reserve((argc-2)/3);
    for (int i=2; i<argc; i+=3) {
        auto address = std::stoull(argv[i]);
        auto& bytes = backing.emplace_back(std::stoull(argv[i+2]), '\0');
        input.seekg(std::stoull(argv[i+1]));
        input.read(bytes.data(), bytes.size());
        segments.push_back({address,bytes,true});
    }
    try {
        const auto begin = std::chrono::steady_clock::now();
        auto menu = verspan::resolveMenu(segments);
        std::cerr << "Menu resolve (ms)=" << std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - begin).count() << "\n";
        auto c = verspan::resolve(segments);
        // A rebased image must change only the function address.
        constexpr std::uintptr_t slide = 0x7300000000;
        for (auto& segment : segments) segment.address += slide;
        auto movedMenu = verspan::resolveMenu(segments);
        auto moved = verspan::resolve(segments);
        if (c.requestNetworkSettings != moved.requestNetworkSettings ||
            moved.playerIdentity != c.playerIdentity + slide || moved.clientUuid != c.clientUuid + slide) return 11;
        std::cerr << "RequestNetworkSettings=" << c.requestNetworkSettings << " identity=" << std::hex
                  << c.playerIdentity << "/" << c.clientUuid << "\n";
        if (!menu.language.current || !menu.language.singleton || !menu.language.copy ||
            movedMenu.language.current != menu.language.current + slide ||
            movedMenu.language.singleton != menu.language.singleton + slide ||
            movedMenu.language.copy != menu.language.copy + slide || movedMenu.language.slot != menu.language.slot) return 10;
        std::cerr << "Language=" << std::hex << menu.language.singleton << "/" << menu.language.current << "/" << menu.language.copy << "\n";
        std::cerr << "ScreenChanged=" << std::hex << menu.screenChanged << "\n";
        if (!menu.screenChanged || movedMenu.screenChanged != menu.screenChanged + slide) return 9;
        const bool hasPeer = c.sendPacket && c.receivePacket && c.destroyPeer;
        // The offline file lacks runtime relocations. Supported 26.6x builds also
        // have text signatures for all three required methods.
        if (c.version.starts_with("1.26.6") && !hasPeer) return 12;
        if (hasPeer) {
            if (!c.joinWorld || !c.externalServer || !c.remoteServer ||
                moved.joinWorld != c.joinWorld + slide ||
                moved.externalServer != c.externalServer || moved.remoteServer != c.remoteServer) return 6;
            std::cerr << std::hex << c.joinWorld << " world members " << c.externalServer << " " << c.remoteServer << " ";
        }
        if (moved.version != c.version || moved.protocol != c.protocol ||
            moved.tickWorld != c.tickWorld + slide) return 3;
        if (hasPeer) {
            if (moved.sendPacket != c.sendPacket + slide || moved.receivePacket != c.receivePacket + slide ||
                moved.destroyPeer != c.destroyPeer + slide) return 4;
            std::cerr << std::hex << c.destroyPeer << " " << c.sendPacket << " " << c.receivePacket << "\n";
        }
        if (c.clientJoinFlowStep1) {
            if (moved.clientJoinFlowStep1 != c.clientJoinFlowStep1 + slide ||
                moved.joinContextOffset != c.joinContextOffset ||
                moved.gameInfoProtocolOffset != c.gameInfoProtocolOffset) return 7;
            std::cerr << std::hex << "joinFlow=" << c.clientJoinFlowStep1
                      << " ctx=" << c.joinContextOffset << " proto=" << c.gameInfoProtocolOffset << "\n";
        }
        if (c.realmsSend || c.requestBuilderHeader || c.realmsUrlOffset) {
            if (!c.realmsSend || !c.requestBuilderHeader || !c.realmsUrlOffset ||
                moved.realmsSend != c.realmsSend + slide ||
                moved.requestBuilderHeader != c.requestBuilderHeader + slide ||
                moved.realmsUrlOffset != c.realmsUrlOffset) return 8;
            std::cerr << std::hex << "realmsSend=" << c.realmsSend
                      << " header=" << c.requestBuilderHeader
                      << " url=" << c.realmsUrlOffset << "\n";
        }
        std::cout << c.version << " " << c.protocol << " " << std::hex << c.tickWorld << "\n";
    } catch (std::exception const& ex) {
        std::cerr << ex.what() << "\n";
        return 1;
    }
}
