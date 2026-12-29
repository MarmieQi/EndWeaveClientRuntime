// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "src/resolve/Client.h"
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
        auto c = verspan::resolve(segments);
        // A rebased image must change only the function address.
        constexpr std::uintptr_t slide = 0x7300000000;
        for (auto& segment : segments) segment.address += slide;
        auto moved = verspan::resolve(segments);
        if (c.requestNetworkSettings != moved.requestNetworkSettings ||
            moved.playerIdentity != c.playerIdentity + slide || moved.clientUuid != c.clientUuid + slide) return 11;
        std::cerr << "RequestNetworkSettings=" << c.requestNetworkSettings << " identity=" << std::hex
                  << c.playerIdentity << "/" << c.clientUuid << "\n";
        if (!c.language.current || !c.language.singleton || !c.language.copy ||
            moved.language.current != c.language.current + slide ||
            moved.language.singleton != c.language.singleton + slide ||
            moved.language.copy != c.language.copy + slide || moved.language.slot != c.language.slot) return 10;
        std::cerr << "Language=" << std::hex << c.language.singleton << "/" << c.language.current << "/" << c.language.copy << "\n";
        std::cerr << "ScreenChanged=" << std::hex << c.screenChanged << "\n";
        if (c.screenChanged && moved.screenChanged != c.screenChanged + slide) return 9;
        if (c.sendPacket && c.receivePacket && c.destroyPeer) {
            if (!c.joinWorld || !c.externalServer || !c.remoteServer ||
                moved.joinWorld != c.joinWorld + slide ||
                moved.externalServer != c.externalServer || moved.remoteServer != c.remoteServer) return 6;
            std::cerr << std::hex << c.joinWorld << " world members " << c.externalServer << " " << c.remoteServer << " ";
        }
        if (moved.version != c.version || moved.protocol != c.protocol ||
            moved.tickWorld != c.tickWorld + slide) return 3;
        if (c.sendPacket && c.receivePacket && c.destroyPeer) {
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
