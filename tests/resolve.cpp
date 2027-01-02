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
        std::cerr << "Join URL setter=" << std::hex << c.requestBuilderUrl << "\n";
        if ((c.protocol == 2259 && !c.requestBuilderUrl) ||
            (c.requestBuilderUrl && moved.requestBuilderUrl != c.requestBuilderUrl + slide)) return 16;
        if (!menu.screenChanged || movedMenu.screenChanged != menu.screenChanged + slide) return 9;
        if (!c.sendPacket || !c.receivePacket || !c.destroyPeer) return 12;
        if (!c.clientJoinFlowStep1 || !c.joinContextOffset || !c.gameInfoSlot || !c.gameInfoProtocolOffset) return 13;
        if (!c.realmsSend || !c.requestBuilderHeader || !c.realmsUrlOffset) return 14;
        if (!c.joinWorld || !c.externalServer || !c.remoteServer ||
            moved.joinWorld != c.joinWorld + slide ||
            moved.externalServer != c.externalServer || moved.remoteServer != c.remoteServer) return 6;
        std::cerr << std::hex << c.joinWorld << " world members " << c.externalServer << " " << c.remoteServer << " ";
        if (moved.version != c.version || moved.protocol != c.protocol ||
            moved.tickWorld != c.tickWorld + slide) return 3;
        if (moved.sendPacket != c.sendPacket + slide || moved.receivePacket != c.receivePacket + slide ||
            moved.destroyPeer != c.destroyPeer + slide) return 4;
        std::cerr << std::hex << c.destroyPeer << " " << c.sendPacket << " " << c.receivePacket << "\n";
        if (moved.clientJoinFlowStep1 != c.clientJoinFlowStep1 + slide ||
            moved.joinContextOffset != c.joinContextOffset || moved.gameInfoSlot != c.gameInfoSlot ||
            moved.gameInfoProtocolOffset != c.gameInfoProtocolOffset) return 7;
        std::cerr << std::hex << "joinFlow=" << c.clientJoinFlowStep1
                  << " slot=" << c.gameInfoSlot << " ctx=" << c.joinContextOffset << " proto=" << c.gameInfoProtocolOffset << "\n";
        if (moved.realmsSend != c.realmsSend + slide ||
            moved.requestBuilderHeader != c.requestBuilderHeader + slide ||
            moved.realmsUrlOffset != c.realmsUrlOffset) return 8;
        std::cerr << std::hex << "realmsSend=" << c.realmsSend
                  << " header=" << c.requestBuilderHeader
                  << " url=" << c.realmsUrlOffset << "\n";
        // Raw ELF data lacks relocated pointers. Replay the peer slots at the new base
        // and require the primary lookup to agree with the text-only scan.
        std::uintptr_t slots[10]{};
        slots[0] = moved.destroyPeer;
        slots[1] = moved.destroyPeer; // Only executable membership is checked for the deleting destructor.
        slots[2] = moved.sendPacket;
        slots[9] = moved.receivePacket;
        segments.push_back({slide, {reinterpret_cast<const char*>(slots), sizeof slots}, false});
        auto live = verspan::resolve(segments);
        int hits = 0;
        for (const auto& line : live.ledger)
            if (line.find("vtable-ptrref") != std::string::npos) ++hits;
        if (hits != 2 || live.sendPacket != moved.sendPacket || live.receivePacket != moved.receivePacket)
            return 15;
        std::cout << c.version << " " << c.protocol << " " << std::hex << c.tickWorld << "\n";
    } catch (std::exception const& ex) {
        std::cerr << ex.what() << "\n";
        return 1;
    }
}
