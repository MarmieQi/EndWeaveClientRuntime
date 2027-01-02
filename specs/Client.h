#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace verspan::spec {
inline constexpr std::string_view module = "libminecraftpe.so";
inline constexpr std::string_view release = "_RC";
inline constexpr std::string_view protocolHeader = "X-NetworkProtocolVersion";

struct Op { std::uint32_t bits, mask; };
inline constexpr std::string_view requestName = "RequestNetworkSettingsPacket";
// NetherNetHttpClient materializes "/v1/join" inline, then builds the GET request.
inline constexpr Op joinPath[] = {
    {0xd28ec5e9, ~0u}, {0x8b190348, ~0u}, {0xf2a5e629, ~0u}, {0x3900211f, ~0u},
    {0xf2cded49, ~0u}, {0xf2edcd29, ~0u}, {0xf9000109, ~0u}
};
inline constexpr Op joinBuilder[] = {
    {0x910003e0, 0xffc003ff}, {0x94000000, 0xfc000000},
    {0x910003e0, 0xffc003ff}, {0x910003e1, 0xffc003ff}, {0x94000000, 0xfc000000},
    {0x910003e0, 0xffc003ff}, {0x94000000, 0xfc000000},
    {0x910003e0, 0xffc003ff}, {0x52800141, ~0u}
};
inline constexpr Op urlStringCopy[] = {
    {0x39400028, ~0u}, {0x37000008, 0xfff8001f}, {0x3dc00020, ~0u}, {0xf9400828, ~0u}
};
// Adjacent getId and getName leaf functions. Decode the ID and resolve the literal.
inline constexpr Op packetAccessors[] = {
    {0x52800000, 0xffe0001f}, {0xd65f03c0, ~0u},
    {0x90000000, 0x9f00001f}, {0x91000000, 0xffc003ff},
    {0x52800001 | (requestName.size() << 5), ~0u}, {0xd65f03c0, ~0u}
};

// Player -> UserEntityIdentifierComponent -> mce::UUID. The lookup returns a pointer; the UUID returns in X0/X1.
inline constexpr Op identityCalls[] = {
    {0x94000000, 0xfc000000}, {0xb4000000, 0xff000000},
    {0xb4000000, 0xff00001f}, {0x94000000, 0xfc000000},
    {0x1e380103, ~0u}, {0xaa0003e2, ~0u}, {0xaa0103e4, ~0u}
};
inline constexpr auto identityType = [] {
    std::uint32_t hash = 2166136261u;
    for (char ch : std::string_view("UserEntityIdentifierComponent")) hash = (hash ^ ch) * 16777619u;
    return hash;
}();
inline constexpr Op identityLookup[] = {
    {0xf9400009, 0xffc003ff},
    {0x5280000a | ((identityType & 0xffff) << 5), ~0u},
    {0x72a0000a | ((identityType >> 16) << 5), ~0u}
};
inline constexpr Op uuidGetter[] = {
    {0xa9400408, 0xffc07fff}, {0xaa0803e0, ~0u}, {0xd65f03c0, ~0u}
};

// ARM64 string construction: ADRP/ADD x1, ADD x0,sp, MOV w2,len, BL,
// MOVZ/MOVK w8 containing the ASCII protocol number, low half first.
inline constexpr Op protocol[] = {
    {0x90000001, 0x9f00001f}, {0x91000021, 0xffc003ff},
    {0x910003e0, 0xffc003ff}, {0x52800002 | (protocolHeader.size() << 5), 0xffffffff},
    {0x94000000, 0xfc000000}, {0x52800008, 0xffe0001f}, {0x72a00008, 0xffe0001f}
};

// LHolo backport/26.60 F60 and F26. Decode both BL targets and the LDR slot.
inline constexpr Op localeRead[] = {
    {0xd53bd055,~0u},{0xaa0003f3,~0u},{0xf94016a8,~0u},{0xf81f83a8,~0u},
    {0x94000000,0xfc000000},{0xf9400008,~0u},{0xf9400109,0xffc003ff},
    {0x910003e8,~0u},{0xd63f0120,~0u},{0xf94003e0,~0u},{0x910043e8,~0u},
    {0x94000000,0xfc000000},{0xf94007f4,~0u}
};
inline constexpr Op currentLanguage[] = {
    {0xa9bc7bfd,~0u},{0xf9000bf7,~0u},{0xa90257f6,~0u},{0xa9034ff4,~0u},
    {0x910003fd,~0u},{0xaa0003f5,~0u},{0x91006000,~0u},{0xaa0803f4,~0u},
    {0x94000000,0xfc000000},{0xa94aceb6,~0u},{0xb4000093,~0u},{0x91002261,~0u}
};

// ScreenChanged: retain the four event arguments after the hookable prologue.
inline constexpr std::array<std::uint32_t, 7> screenBody = {
    0xd53bd059, 0xaa0303f7, 0xaa0203f3, 0xf9401728, 0xaa0003f5, 0xaa0103f6, 0xf81e03a8
};
inline constexpr std::array<std::uint32_t, 7> screenBody2670 = {
    0xd53bd059, 0xaa0303f4, 0xaa0203f3, 0xf9401728, 0xaa0003f6, 0xaa0103f7, 0xf81f03a8
};

// LocalPlayer::tickWorld(Tick const&). Match inside the function so a
// pre-existing Preloader hook at its entry does not change the match.
inline constexpr std::size_t tickPrefixWords = 6;
inline constexpr std::array<std::uint32_t, 8> tickBody = {
    0xa90d4ff4, 0x910203fd, 0xd53bd057, 0xaa0003f3,
    0x91002000, 0xf94016e8, 0xaa0103f4, 0xf81f83a8
};

// BatchedNetworkPeer on ARM64. Match after the replaceable entry instructions.
// ServerWorldJoiner::_joinNetworkWorld: x1 = NetworkWorldInfo&, w2 = ServerType.
inline constexpr Op joinWorld[] = {
    {0xaa0603e0, 0xffffffe0}, {0xaa0403e0, 0xffffffe0}, {0xf9401788, 0xffffffff},
    {0xaa0103f8, 0xffffffff}, {0xaa0003f6, 0xffffffff}, {0x7100085f, 0xffffffff}
};
// NetworkWorldInfo copy constructor: adjacent ExternalServer and
// PingedCompatibleServer copy calls, with matching source/destination offsets.
inline constexpr Op worldMembers[] = {
    {0x52800029, 0xffffffff}, {0x79000269, 0xffc003ff}, {0x79000268, 0xffc003ff},
    {0x91000260, 0xffc003ff}, {0x910002a1, 0xffc003ff}, {0x94000000, 0xfc000000},
    {0x91000260, 0xffc003ff}, {0x910002a1, 0xffc003ff}, {0x94000000, 0xfc000000}
};
// Confirmed against the send/receive pair in the same vtable on 26.70 and 26.71.
inline constexpr std::size_t sendPacketPrefixWords = 12;
inline constexpr std::array<std::uint32_t, 6> sendPacketBody = {
    0x3940002a, 0xf9400428, 0xf940200d, 0xf940340c, 0xd341fd49, 0x7200014a
};
// BatchedNetworkPeer::sendPacket on 26.60-26.66 (telemetry "Data" trace before batching).
inline constexpr std::size_t sendPacket2660PrefixWords = 12;
inline constexpr std::array<std::uint32_t, 9> sendPacket2660Body = {
    0x91006000, 0xaa1f03e4, 0xf81f83a8, 0x39400028, 0xa940a42a,
    0xd341fd0b, 0x7200011f, 0x9a811521, 0x9a8a0162
};
// BatchedNetworkPeer::receivePacket (masked ADD X1,X19,#imm to cover 26.60-26.71+).
inline constexpr Op receivePacket[] = {
    {0xf9400660, 0xffffffff}, {0xaa0103f6, 0xffffffff}, {0x91000261, 0xffc003ff},
    {0xf9400008, 0xffffffff}, {0xf9402508, 0xffffffff}, {0xd63f0100, 0xffffffff}
};
inline constexpr std::array<std::uint32_t, 6> destroyPeerBody = {
    0x52800408, 0x910003e0, 0xf9400009, 0xf8686928, 0xd63f0100, 0xd5033bbf
};
// Social::ClientJoinFlow Step 1 (tail-called from ClientJoinFlow::update):
// LDR X8,[X0]; LDR X8,[X8,#slot]; BLR X8; MOV X20,X0 (preceded by LDR X0,[X0,#ctx]).
inline constexpr Op clientJoinFlowBody[] = {
    {0xf9400008, ~0u}, {0xf9400108, 0xffc003ff}, {0xd63f0100, ~0u}, {0xaa0003f4, ~0u}
};
// Realms::GenericRequestHandler::send: libc++ std::string auth.empty() check at +0x2c.
inline constexpr std::array<std::uint32_t, 5> realmsSendAuthCheck = {
    0x39400029, 0xf940042a, 0xd341fd2b, 0x7200013f, 0x9a8a0169
};
}
