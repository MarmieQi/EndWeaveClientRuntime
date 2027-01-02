// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "Client.h"
#include "Arm64Decode.h"
#include "specs/Client.h"

#include <charconv>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace verspan {
namespace {
using View = std::string_view;
using arm64::Word;

bool digit(char c) { return c >= '0' && c <= '9'; }

const Segment* findExecutableSegment(std::span<const Segment> segments, std::uintptr_t addr) {
    for (const auto& s : segments) {
        if (!s.executable) continue;
        if (addr >= s.address && addr < s.address + s.bytes.size()) return &s;
    }
    return nullptr;
}

std::string formatHex(const char* name, std::uintptr_t addr, const char* tag) {
    char buf[128];
    if (addr) {
        std::snprintf(buf, sizeof buf, "resolve: %s -> 0x%llx (%s)",
                      name, static_cast<unsigned long long>(addr), tag);
    } else {
        std::snprintf(buf, sizeof buf, "resolve: %s FAILED (%s)", name, tag);
    }
    return buf;
}

void readVersion(View data, Client& result) {
    for (auto pos = data.find(spec::release); pos != View::npos;
         pos = data.find(spec::release, pos + 1)) {
        auto end = pos + spec::release.size();
        if (end == data.size() || !digit(data[end])) continue;
        while (end < data.size() && digit(data[end])) ++end;
        if (end == data.size() || data[end] != '\0') continue;
        auto begin = data.rfind('\0', pos);
        auto value = data.substr(begin + 1, pos - (begin + 1));
        std::string version;
        for (int i = 0; i < 4; ++i) {
            unsigned number{};
            auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (ec != std::errc{}) break;
            value.remove_prefix(ptr - value.data());
            if (i) version += '.';
            version += std::to_string(number);
            if (i == 3 && value.empty()) {
                if (!result.version.empty() && result.version != version)
                    throw std::runtime_error("ambiguous game build strings");
                result.version = version;
            }
            if (!value.starts_with('.')) break;
            value.remove_prefix(1);
        }
    }
}

void readProtocolAndRealms(const Segment& segment, std::size_t offset, Client& result) {
    Word op[std::size(spec::protocol)];
    std::memcpy(op, segment.bytes.data() + offset, sizeof op);
    for (std::size_t n = 0; n < std::size(op); ++n) {
        auto [bits, mask] = spec::protocol[n];
        if ((op[n] & mask) != bits) return;
    }
    const std::uintptr_t strAddr = arm64::decodeAdrpAddPair(segment.address + offset, op[0], op[1]);
    if (strAddr < segment.address || strAddr >= segment.address + segment.bytes.size()) return;
    const auto header = segment.bytes.substr(strAddr - segment.address);
    if (header.size() <= spec::protocolHeader.size() ||
        header[spec::protocolHeader.size()] != '\0' || !header.starts_with(spec::protocolHeader)) {
        return;
    }
    int number = 0;
    for (auto word : {op[5], op[6]}) {
        for (auto shift : {5, 13}) {
            char c = static_cast<char>((word >> shift) & 255);
            if (!digit(c)) throw std::runtime_error("invalid protocol digits");
            number = number * 10 + (c - '0');
        }
    }
    if (result.protocol && result.protocol != number)
        throw std::runtime_error("conflicting protocol constants");
    result.protocol = number;

    // Semantic Realms::GenericRequestHandler::send + RequestBuilder::header + mUrl offset decoder.
    if (offset < 0x40) return;
    std::uintptr_t headerAddr = 0;
    if (!arm64::decodeBranchLinkTarget(arm64::readWord(segment.bytes, offset - 4),
                                       segment.address + offset - 4, headerAddr)) {
        return;
    }
    if (headerAddr < segment.address || headerAddr - segment.address + 0x18 > segment.bytes.size()) return;
    // The linker may route BL through a single B veneer.
    const Word first = arm64::readWord(segment.bytes, headerAddr - segment.address);
    arm64::decodeDirectBranch(first, headerAddr, headerAddr, false);
    if (headerAddr < segment.address || headerAddr - segment.address + 0x18 > segment.bytes.size()) return;
    // Validate RequestBuilder::header: TBZ W3, #0, ... at +0x14
    if ((arm64::readWord(segment.bytes, headerAddr - segment.address + 0x14) & 0xFFF8001Fu) != 0x36000003u) {
        return;
    }

    const std::size_t scanStart = offset > 0x400 ? offset - 0x400 : 0;
    for (std::size_t p = offset - sizeof(spec::realmsSendAuthCheck); p >= scanStart; p -= 4) {
        if (std::memcmp(segment.bytes.data() + p, spec::realmsSendAuthCheck.data(),
                        sizeof(spec::realmsSendAuthCheck)) == 0) {
            const std::size_t entryOff = arm64::findPrologueBackward(segment.bytes, p, 20);
            if (entryOff == SIZE_MAX) break;
            // Decode mUrl offset from ADD X0, X20, #base; ADD X1, X20, #url; BL buildUrl
            std::size_t urlOff = 0;
            for (std::size_t q = p + sizeof(spec::realmsSendAuthCheck); q + 12 <= offset; q += 4) {
                std::size_t baseOff = 0, candidateUrl = 0;
                std::uintptr_t dummyTarget = 0;
                if (arm64::decodeAddXImm(arm64::readWord(segment.bytes, q), 20, 0, baseOff) &&
                    arm64::decodeAddXImm(arm64::readWord(segment.bytes, q + 4), 20, 1, candidateUrl) &&
                    arm64::decodeBranchLinkTarget(arm64::readWord(segment.bytes, q + 8),
                                                  segment.address + q + 8, dummyTarget)) {
                    urlOff = candidateUrl;
                    break;
                }
            }
            if (urlOff) {
                const std::uintptr_t sendAddr = segment.address + entryOff;
                if (result.realmsSend && result.realmsSend != sendAddr)
                    throw std::runtime_error("ambiguous Realms::GenericRequestHandler::send");
                result.realmsSend = sendAddr;
                result.requestBuilderHeader = headerAddr;
                result.realmsUrlOffset = urlOff;
            }
            break;
        }
        if (p < 4) break;
    }
}

template <std::size_t N>
bool matchOpsAt(View data, std::size_t offset, const spec::Op (&ops)[N]) {
    if (offset + N * 4 > data.size()) return false;
    Word code[N];
    std::memcpy(code, data.data() + offset, sizeof code);
    for (std::size_t n = 0; n < N; ++n) {
        if ((code[n] & ops[n].mask) != ops[n].bits) return false;
    }
    return true;
}

void readClientJoinFlow(const Segment& seg, std::size_t offset, Client& result, int& protoMinus1) {
    if (offset < 4 || offset + 32 > seg.bytes.size()) return;
    if (!matchOpsAt(seg.bytes, offset, spec::clientJoinFlowBody)) return;
    std::size_t slotBytes{};
    if (!arm64::decodeLdrXImm(arm64::readWord(seg.bytes, offset + 4), 8, 8, slotBytes) ||
        slotBytes < 2 * sizeof(std::uintptr_t)) return;
    std::size_t ctxOff = 0, protoOff = 0;
    int cmpImm = 0;
    if (!arm64::decodeLdrXImm(arm64::readWord(seg.bytes, offset - 4), 0, 0, ctxOff)) return;
    if (!arm64::decodeLdrWImm(arm64::readWord(seg.bytes, offset + 24), 20, 8, protoOff)) return;
    if (!arm64::decodeCmpWImm(arm64::readWord(seg.bytes, offset + 28), 8, cmpImm)) return;
    const std::size_t entryOff = arm64::findPrologueBackward(seg.bytes, offset - 4, 20);
    if (entryOff == SIZE_MAX) return;
    if (result.clientJoinFlowStep1) throw std::runtime_error("ambiguous Social::ClientJoinFlow Step 1");
    result.clientJoinFlowStep1 = seg.address + entryOff;
    result.joinContextOffset = ctxOff;
    result.gameInfoSlot = slotBytes / sizeof(std::uintptr_t);
    result.gameInfoProtocolOffset = protoOff;
    protoMinus1 = cmpImm;
}

void readWorldMembers(const char* data, Client& result) {
    Word code[std::size(spec::worldMembers)];
    std::memcpy(code, data, sizeof code);
    for (std::size_t n = 0; n < std::size(code); ++n) {
        auto [bits, mask] = spec::worldMembers[n];
        if ((code[n] & mask) != bits) return;
    }
    auto displacement = [&](int index) { return (code[index] >> 10) & 4095; };
    if (displacement(3) != displacement(4) || displacement(6) != displacement(7)) return;
    if (result.externalServer) throw std::runtime_error("ambiguous NetworkWorldInfo members");
    result.externalServer = displacement(3);
    result.remoteServer = displacement(6);
}

void readJoinBuilder(const Segment& seg, std::size_t offset, Client& client, bool& ambiguous) {
    const auto code = seg.bytes;
    if (ambiguous || !matchOpsAt(code, offset, spec::joinPath)) return;
    const auto end = std::min(code.size(), offset + 0x380);
    std::uintptr_t candidate{};
    for (auto i = offset; i + 8 <= end; i += 4) {
        if (matchOpsAt(code, i, spec::joinBuilder)) {
            const auto call = i + 4 * sizeof(Word);
            std::uintptr_t target{};
            if (!arm64::decodeBranchLinkTarget(arm64::readWord(code, call), seg.address + call, target) ||
                target < seg.address || target - seg.address >= code.size() ||
                !matchOpsAt(code, target - seg.address + 0x20, spec::urlStringCopy)) return;
            if (candidate && target != candidate) return;
            candidate = target;
        }
        if (!candidate) continue;
        const auto literal = arm64::decodeAdrpAddPair(seg.address + i, arm64::readWord(code, i),
                                                    arm64::readWord(code, i + 4));
        if (literal < seg.address || literal - seg.address >= code.size() ||
            !code.substr(literal - seg.address).starts_with("NetherNetHttpClient::getTimeout")) continue;
        ambiguous = client.requestBuilderUrl && client.requestBuilderUrl != candidate;
        client.requestBuilderUrl = ambiguous ? 0 : candidate;
        return;
    }
}

void readIdentityCalls(const Segment& seg, std::size_t offset, Client& client) {
    const auto code = seg.bytes;
    if (!matchOpsAt(code, offset, spec::identityCalls)) return;
    auto target = [&](std::size_t pos) {
        std::uintptr_t address{};
        arm64::decodeBranchLinkTarget(arm64::readWord(code, pos), seg.address + pos, address);
        return address;
    };
    const auto lookup = target(offset);
    const auto getter = target(offset + 3 * sizeof(Word));
    if (lookup < seg.address || getter < seg.address ||
        !matchOpsAt(code, lookup - seg.address, spec::identityLookup) ||
        !matchOpsAt(code, getter - seg.address, spec::uuidGetter)) return;
    if (client.playerIdentity && (lookup != client.playerIdentity || getter != client.clientUuid))
        throw std::runtime_error("ambiguous local player identity accessors");
    client.playerIdentity = lookup;
    client.clientUuid = getter;
}

void readHandshakeId(const Segment& seg, std::size_t offset, Client& client) {
    const auto code = seg.bytes;
    if (!matchOpsAt(code, offset, spec::packetAccessors)) return;
    const auto pos = offset + 2 * sizeof(Word);
    const auto name = arm64::decodeAdrpAddPair(seg.address + pos, arm64::readWord(code, pos),
                                               arm64::readWord(code, pos + sizeof(Word)));
    if (name < seg.address || name - seg.address >= code.size() ||
        code.substr(name - seg.address, spec::requestName.size()) != spec::requestName) return;
    const int id = (arm64::readWord(code, offset) >> 5) & 0xffff;
    if (client.requestNetworkSettings && client.requestNetworkSettings != id)
        throw std::runtime_error("ambiguous RequestNetworkSettings packet ID");
    client.requestNetworkSettings = id;
}

bool validateReceivePacketShape(const Segment& seg, std::uintptr_t fnAddr) {
    const std::size_t base = fnAddr - seg.address;
    const std::size_t end = std::min(base + 32 * 4, seg.bytes.size());
    for (std::size_t p = base; p + sizeof(spec::receivePacket) <= end; p += 4) {
        if (matchOpsAt(seg.bytes, p, spec::receivePacket)) return true;
    }
    return false;
}

bool validateSendPacketShape(const Segment& seg, std::uintptr_t fnAddr) {
    // Any BatchedNetworkPeer::sendPacket inspects libc++ std::string SSO flag:
    // LSR Xm, Xn, #1 and ANDS Wd, Wn, #1 (TST when Wd is WZR).
    const std::size_t base = fnAddr - seg.address;
    const std::size_t end = std::min(base + 32 * 4, seg.bytes.size());
    std::uint32_t flags = 0, lengths = 0;
    for (std::size_t p = base; p + 4 <= end; p += 4) {
        const Word w = arm64::readWord(seg.bytes, p);
        const auto source = 1u << ((w >> 5) & 31u);
        if ((w & 0xFFFFFC00u) == 0x72000000u) flags |= source;
        if ((w & 0xFFFFFC00u) == 0xD341FC00u) lengths |= source;
        if (flags & lengths) return true;
    }
    return false;
}

// Tier 1 (Zero-RTTI): locate BatchedNetworkPeer vtable in readable data segments via
// pointer-reference scan for destroyPeer (vtable[0]), then validate & extract vtable[2]
// (sendPacket) and vtable[9] (receivePacket).
bool resolvePeerFromVtable(std::span<const Segment> segments, std::uintptr_t destroyPeer,
                           std::uintptr_t& sendOut, std::uintptr_t& recvOut) {
    if (!destroyPeer) return false;
    std::uintptr_t foundSend = 0, foundRecv = 0;
    int hits = 0;
    for (const auto& seg : segments) {
        if (seg.executable || seg.bytes.size() < 10 * sizeof(std::uintptr_t)) continue;
        const std::size_t alignOff = (8 - (seg.address & 7u)) & 7u;
        for (std::size_t off = alignOff; off + 10 * sizeof(std::uintptr_t) <= seg.bytes.size();
             off += sizeof(std::uintptr_t)) {
            std::uintptr_t slot0{};
            std::memcpy(&slot0, seg.bytes.data() + off, sizeof slot0);
            if (arm64::stripTaggedAddress(slot0) != destroyPeer) continue;
            std::uintptr_t slot1{}, slot2{}, slot9{};
            std::memcpy(&slot1, seg.bytes.data() + off + 1 * sizeof(std::uintptr_t), sizeof slot1);
            std::memcpy(&slot2, seg.bytes.data() + off + 2 * sizeof(std::uintptr_t), sizeof slot2);
            std::memcpy(&slot9, seg.bytes.data() + off + 9 * sizeof(std::uintptr_t), sizeof slot9);
            slot1 = arm64::stripTaggedAddress(slot1);
            slot2 = arm64::stripTaggedAddress(slot2);
            slot9 = arm64::stripTaggedAddress(slot9);
            const auto* s1 = findExecutableSegment(segments, slot1);
            const auto* s2 = findExecutableSegment(segments, slot2);
            const auto* s9 = findExecutableSegment(segments, slot9);
            if (!s1 || !s2 || !s9) continue;
            if (!validateReceivePacketShape(*s9, slot9)) continue;
            if (!validateSendPacketShape(*s2, slot2)) continue;
            foundSend = slot2;
            foundRecv = slot9;
            if (++hits > 1) return false;
        }
    }
    if (hits == 1) {
        sendOut = foundSend;
        recvOut = foundRecv;
        return true;
    }
    return false;
}

}  // namespace

// Only the screen observer and its locale reader must be ready before gameplay.
MenuInterfaces resolveMenu(std::span<const Segment> segments) {
    MenuInterfaces result;
    for (const auto& segment : segments) {
        if (!segment.executable) continue;
        const auto data = segment.bytes;
        // Filter four instructions at once. Every candidate needs at least four words.
        using Words = Word __attribute__((vector_size(16)));
        for (std::size_t i = 0; i + sizeof(Words) <= data.size(); i += sizeof(Word)) {
            Words words;
            std::memcpy(&words, data.data() + i, sizeof words);
            auto matches = (words == spec::currentLanguage[0].bits) |
                           (words == spec::localeRead[0].bits) | (words == spec::screenBody.front());
            if (!__builtin_reduce_or(matches)) {
                i += sizeof words - sizeof(Word);
                continue;
            }
            const Word w = words[0];
            auto& lang = result.language;
            if (w == spec::currentLanguage[0].bits && matchOpsAt(data, i, spec::currentLanguage))
                lang.current = segment.address + i;
            if (w == spec::localeRead[0].bits && matchOpsAt(data, i, spec::localeRead)) {
                arm64::decodeBranchLinkTarget(arm64::readWord(data,i+16), segment.address+i+16, lang.singleton);
                arm64::decodeBranchLinkTarget(arm64::readWord(data,i+44), segment.address+i+44, lang.copy);
                lang.slot = (arm64::readWord(data,i+24) >> 10) & 0xfff;
            }
            if (w == spec::screenBody.front() && i + sizeof(spec::screenBody) <= data.size()) {
                const auto matches = [&](const auto& body) {
                    return std::memcmp(data.data() + i, body.data(), sizeof(body)) == 0;
                };
                const unsigned prefix = matches(spec::screenBody) ? 9 : matches(spec::screenBody2670) ? 8 : 0;
                if (!prefix || i < prefix * sizeof(Word)) continue;
                for (auto j = i; j + 8 <= data.size() && j < i + 1024; j += 4) {
                    auto a = arm64::readWord(data, j);
                    auto b = arm64::readWord(data, j + 4);
                    if ((a & 0x9f00001f) != 0x90000001 || (b & 0xffc003ff) != 0x91000021) continue;
                    auto addr = arm64::decodeAdrpAddPair(segment.address + j, a, b);
                    if (addr < segment.address || addr - segment.address >= data.size() ||
                        !data.substr(addr - segment.address).starts_with("ScreenChanged")) continue;
                    if (result.screenChanged) throw std::runtime_error("ambiguous ScreenChanged");
                    result.screenChanged = segment.address + i - prefix * sizeof(Word);
                    break;
                }
            }
        }
    }
    return result;
}

Client resolve(std::span<const Segment> segments) {
    Client result;
    bool ambiguousJoinBuilder = false;
    int joinFlowProtoMinus1 = 0;
    std::uintptr_t fallbackSend = 0, fallbackRecv = 0;

    for (const auto& segment : segments) {
        readVersion(segment.bytes, result);
        if (!segment.executable) continue;
        const auto data = segment.bytes;
        for (std::size_t i = 0; i + sizeof(Word) <= data.size(); i += sizeof(Word)) {
            const Word w = arm64::readWord(data, i);

            if (i >= 4 * sizeof(Word)) {
                if (w == spec::identityCalls[4].bits) readIdentityCalls(segment, i - 4 * sizeof(Word), result);
                if (w == spec::packetAccessors[4].bits) readHandshakeId(segment, i - 4 * sizeof(Word), result);
            }
            if ((w & spec::joinWorld[0].mask) == spec::joinWorld[0].bits &&
                matchOpsAt(data, i, spec::joinWorld)) {
                const std::size_t entry = arm64::findPrologueBackward(data, i, 20);
                if (entry != SIZE_MAX) {
                    if (result.joinWorld) throw std::runtime_error("ambiguous ServerWorldJoiner::_joinNetworkWorld");
                    result.joinWorld = segment.address + entry;
                }
            }
            if (w == spec::joinPath[0].bits) readJoinBuilder(segment, i, result, ambiguousJoinBuilder);
            if (w == spec::worldMembers[0].bits && i + sizeof(spec::worldMembers) <= data.size()) {
                readWorldMembers(data.data() + i, result);
            }
            if (w == spec::destroyPeerBody.front() && i + sizeof(spec::destroyPeerBody) <= data.size() &&
                std::memcmp(data.data() + i, spec::destroyPeerBody.data(), sizeof(spec::destroyPeerBody)) == 0) {
                const std::size_t entry = arm64::findPrologueBackward(data, i, 44);
                if (entry != SIZE_MAX) {
                    if (result.destroyPeer) throw std::runtime_error("ambiguous BatchedNetworkPeer::~BatchedNetworkPeer");
                    result.destroyPeer = segment.address + entry;
                }
            }
            if (w == spec::sendPacketBody.front() && i >= spec::sendPacketPrefixWords * 4 &&
                i + sizeof(spec::sendPacketBody) <= data.size() &&
                std::memcmp(data.data() + i, spec::sendPacketBody.data(), sizeof(spec::sendPacketBody)) == 0) {
                const std::size_t entry = arm64::findPrologueBackward(data, i, 20);
                if (entry != SIZE_MAX) fallbackSend = fallbackSend ? ~std::uintptr_t{0} : segment.address + entry;
            }
            if (w == spec::sendPacket2660Body.front() && i >= spec::sendPacket2660PrefixWords * 4 &&
                i + sizeof(spec::sendPacket2660Body) <= data.size() &&
                std::memcmp(data.data() + i, spec::sendPacket2660Body.data(), sizeof(spec::sendPacket2660Body)) == 0) {
                const std::size_t entry = arm64::findPrologueBackward(data, i, 20);
                if (entry != SIZE_MAX) fallbackSend = fallbackSend ? ~std::uintptr_t{0} : segment.address + entry;
            }
            if ((w & spec::receivePacket[0].mask) == spec::receivePacket[0].bits &&
                matchOpsAt(data, i, spec::receivePacket)) {
                const std::size_t entry = arm64::findPrologueBackward(data, i, 20);
                if (entry != SIZE_MAX) fallbackRecv = fallbackRecv ? ~std::uintptr_t{0} : segment.address + entry;
            }
            if (w == spec::tickBody.front() && i >= spec::tickPrefixWords * 4 &&
                i + sizeof(spec::tickBody) <= data.size() &&
                std::memcmp(data.data() + i, spec::tickBody.data(), sizeof(spec::tickBody)) == 0) {
                if (result.tickWorld) throw std::runtime_error("ambiguous LocalPlayer::tickWorld");
                result.tickWorld = segment.address + i - spec::tickPrefixWords * 4;
            }
            if (w == spec::clientJoinFlowBody[0].bits) {
                readClientJoinFlow(segment, i, result, joinFlowProtoMinus1);
            }
            if ((w & spec::protocol[0].mask) == spec::protocol[0].bits &&
                i + sizeof(spec::protocol) <= data.size()) {
                readProtocolAndRealms(segment, i, result);
            }
        }
    }

    if (result.version.empty()) throw std::runtime_error("game build string unresolved");
    if (!result.protocol) throw std::runtime_error("network protocol unresolved");
    if (!result.requestNetworkSettings) throw std::runtime_error("RequestNetworkSettings ID unresolved");
    if (!result.playerIdentity) throw std::runtime_error("local player identity accessors unresolved");
    if (!result.tickWorld) throw std::runtime_error("LocalPlayer::tickWorld unresolved");

    if (result.clientJoinFlowStep1 && joinFlowProtoMinus1 != result.protocol - 1) {
        result.clientJoinFlowStep1 = 0;
        result.joinContextOffset = 0;
        result.gameInfoSlot = 0;
        result.gameInfoProtocolOffset = 0;
    }

    const char* peerTier = "text-fallback";
    if (resolvePeerFromVtable(segments, result.destroyPeer, result.sendPacket, result.receivePacket)) {
        peerTier = "vtable-ptrref";
    } else {
        if (fallbackSend != ~std::uintptr_t{0}) result.sendPacket = fallbackSend;
        if (fallbackRecv != ~std::uintptr_t{0}) result.receivePacket = fallbackRecv;
    }

    result.ledger.push_back(formatHex("LocalPlayer::tickWorld", result.tickWorld, "text"));
    result.ledger.push_back(formatHex("ServerWorldJoiner::_joinNetworkWorld", result.joinWorld, "text+prologue"));
    result.ledger.push_back(formatHex("BatchedNetworkPeer::~dtor", result.destroyPeer, "text+prologue"));
    result.ledger.push_back(formatHex("BatchedNetworkPeer::sendPacket", result.sendPacket, peerTier));
    result.ledger.push_back(formatHex("BatchedNetworkPeer::receivePacket", result.receivePacket, peerTier));
    {
        char buf[128];
        if (result.clientJoinFlowStep1) {
            std::snprintf(buf, sizeof buf, "resolve: Social::ClientJoinFlow -> 0x%llx (ctx=0x%zx, slot=%zu, proto=0x%zx)",
                          static_cast<unsigned long long>(result.clientJoinFlowStep1),
                          result.joinContextOffset, result.gameInfoSlot, result.gameInfoProtocolOffset);
        } else {
            std::snprintf(buf, sizeof buf, "resolve: Social::ClientJoinFlow FAILED (degraded: XboxFriend off)");
        }
        result.ledger.emplace_back(buf);
    }
    {
        char buf[160];
        if (result.realmsSend && result.requestBuilderHeader && result.realmsUrlOffset) {
            std::snprintf(buf, sizeof buf, "resolve: Realms::GenericRequestHandler -> 0x%llx (header=0x%llx, url=0x%zx)",
                          static_cast<unsigned long long>(result.realmsSend),
                          static_cast<unsigned long long>(result.requestBuilderHeader),
                          result.realmsUrlOffset);
        } else {
            std::snprintf(buf, sizeof buf, "resolve: Realms::GenericRequestHandler FAILED (degraded: Realms off)");
        }
        result.ledger.emplace_back(buf);
    }
    result.ledger.push_back(formatHex("NetherNet::RequestBuilder::url", result.requestBuilderUrl, "join+builder"));
    return result;
}

}  // namespace verspan
