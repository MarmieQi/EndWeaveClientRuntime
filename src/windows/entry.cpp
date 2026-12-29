// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "bridge/MenuVisibility.h"
#include "i18n/Translator.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

#include <fmt/format.h>
#include <ll/api/Versions.h>
#include <ll/api/memory/Hook.h>
#include <ll/api/mod/NativeMod.h>
#include <ll/api/mod/RegisterHelper.h>
#include <ll/api/service/TargetedBedrock.h>

#include "mc/client/game/ClientInstance.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/game/ExternalServer.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/client/social/MultiplayerGameInfo.h"
#include "mc/client/world/NetworkWorldInfo.h"
#include "mc/client/world/NetworkWorldJoiner.h"
#include "mc/client/world/lists/ExternalServerWorldList.h"
#include "mc/deps/input/MouseDevice.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/world/level/Tick.h"

#include "src/Embed.h"
#include "src/bridge/PacketSession.h"
#include "src/bridge/ServerProbe.h"
#include "src/windows/ui/VerSpanOverlay.h"
#include "src/windows/ui/OverlayRenderer.h"

namespace verspan::win {
namespace {

namespace fs = std::filesystem;

std::string pathToUtf8(const fs::path& path) {
    auto u8 = path.u8string();
    return {reinterpret_cast<const char*>(u8.data()), u8.size()};
}

HMODULE loadRuntimeDll(const fs::path& path, bool required) {
    if (!fs::is_regular_file(path)) {
        if (required) {
            throw std::runtime_error(fmt::format("Required runtime DLL not found: {}", pathToUtf8(path)));
        }
        return nullptr;
    }
    HMODULE mod = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod && required) {
        throw std::runtime_error(
            fmt::format("Failed to load '{}' (Win32 error {})", pathToUtf8(path), GetLastError()));
    }
    return mod;
}

class VerSpanMod {
public:
    static VerSpanMod& getInstance() {
        static VerSpanMod instance;
        return instance;
    }

    VerSpanMod() : mSelf(*ll::mod::NativeMod::current()) {}

    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }

    bool load();
    bool enable();
    bool disable();

private:
    ll::mod::NativeMod& mSelf;
    bool mEnabled{false};
};

// Runtime bridge state
decltype(&verspan_set_log_sink)  gSetLogSink{nullptr};
decltype(&verspan_start)         gStart{nullptr};
decltype(&verspan_can_translate) gCanTranslate{nullptr};
decltype(&verspan_max_supported) gMaxSupported{nullptr};
decltype(&verspan_ui_query)      gUiQuery{nullptr};
decltype(&verspan_ui_command)    gUiCommand{nullptr};
decltype(&verspan_tick)          gTick{nullptr};
decltype(&verspan_packet)        gPacket{nullptr};
decltype(&verspan_stop)          gStop{nullptr};

std::mutex                gTickGate;
bool                      gTickActive{false};
std::mutex                gNetGate;
verspan::bridge::PacketSession gSession;
verspan::bridge::ServerProbe   gProbe;
int                       gLocalProtocol{0};
int                       gMaxRealmsProtocol{0};
std::string               gMaxRealmsVersion;
std::string               gMaxRealmsProtocolStr;

std::atomic<bool> gEnableExternal{true};
std::atomic<bool> gEnableXboxFriend{true};
std::atomic<bool> gEnableRealms{true};
std::atomic<int>  gFallbackProtocol{0};

verspan::win::ui::VerSpanOverlay gOverlay;

LL_TYPE_INSTANCE_HOOK(
    MouseDeviceFeedHook,
    ll::memory::HookPriority::Normal,
    MouseDevice,
    &MouseDevice::feed,
    void,
    char  actionButtonId,
    schar buttonData,
    short x,
    short y,
    short dx,
    short dy,
    bool  forceMotionlessPointer
) {
    if (verspan::win::ui::OverlayRenderer::wantsCaptureMouse()) {
        // Always let button-release events pass through so the game never gets stuck holding a button.
        const bool isButtonRelease = (actionButtonId != 0 && buttonData == 0);
        if (!isButtonRelease) {
            return;
        }
    }
    origin(actionButtonId, buttonData, x, y, dx, dy, forceMotionlessPointer);
}

bool isOnMainMenu() {
    if (ll::service::getMultiPlayerLevel().has_value()) {
        return false;
    }
    auto client = ll::service::getClientInstance();
    if (!client.has_value()) {
        return false;
    }
    const std::string screen = client->getScreenName();
    if (!verspan::bridge::isMainMenu(screen)) return false;
    verspan::i18n::setLocale(client->getOptions().getLanguage());
    return true;
}

// Dynamic Social::ClientJoinFlow Step 1 hook (protocol version gate before WebRTC/NetherNet join)
std::mutex   gClientJoinFlowHookGate;
void*        gClientJoinFlowTarget{nullptr};
void*        gClientJoinFlowDetour{nullptr};
void*        gClientJoinFlowOriginal{nullptr};
std::int32_t gClientJoinFlowContextOffset{0};

std::int64_t detourClientJoinFlowStep1(void* flow) {
    auto orig = reinterpret_cast<std::int64_t (*)(void*)>(gClientJoinFlowOriginal);
    if (!flow || gClientJoinFlowContextOffset <= 0) {
        return orig(flow);
    }
    void* context = *reinterpret_cast<void**>(static_cast<char*>(flow) + gClientJoinFlowContextOffset);
    if (!context) {
        return orig(flow);
    }
    void** vtable = *reinterpret_cast<void***>(context);
    if (!vtable || !vtable[2]) {
        return orig(flow);
    }
    auto* gameInfo = reinterpret_cast<Social::MultiplayerGameInfo* (*)(void*)>(vtable[2])(context);
    if (!gameInfo || static_cast<int>(gameInfo->serviceProvider) == -1) {
        return orig(flow);
    }
    const int realProtocol = gameInfo->protocol;
    bool      shouldBypass = false;
    gProbe.cancel();
    {
        std::lock_guard lock(gNetGate);
        shouldBypass = gSession.selectFriend(
            realProtocol, gLocalProtocol, gEnableXboxFriend.load(std::memory_order_relaxed), gCanTranslate
        );
    }
    if (!shouldBypass) {
        return orig(flow);
    }
    struct ProtocolGuard {
        int& target;
        int  original;
        ~ProtocolGuard() { target = original; }
    } guard{gameInfo->protocol, realProtocol};
    gameInfo->protocol = gLocalProtocol;
    VerSpanMod::getInstance().getSelf().getLogger().info(
        "ClientJoinFlow protocol bypass: remote={} -> local={}",
        realProtocol,
        gLocalProtocol
    );
    return orig(flow);
}

void* findClientJoinFlowStep1(int localProtocol, std::int32_t& outContextOffset) {
    HMODULE exe = GetModuleHandleW(nullptr);
    if (!exe) return nullptr;
    auto* base = reinterpret_cast<const std::uint8_t*>(exe);
    auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;

    // Pattern inside Social::ClientJoinFlow Step 1:
    //   mov rcx, [rcx + contextOffset]
    //   mov rax, [rcx]
    //   mov rax, [rax + 10h]
    //   call cs:__guard_dispatch_icall_fptr
    //   cmp dword ptr [rax + serviceProviderOffset], -1
    //   jz ...
    //   mov rdi, rax
    //   mov eax, [rax + protocolOffset]
    //   cmp eax, localProtocol - 1
    //   jg short ...
    static constexpr int kPattern[] = {
        0x48, 0x8B, 0x89, -1,   -1,   -1,   -1,
        0x48, 0x8B, 0x01,
        0x48, 0x8B, 0x40, 0x10,
        0xFF, 0x15, -1,   -1,   -1,   -1,
        0x83, 0xB8, -1,   -1,   -1,   -1,   0xFF,
        0x0F, 0x84, -1,   -1,   -1,   -1,
        0x48, 0x89, 0xC7,
        0x8B, 0x80, -1,   -1,   -1,   -1,
        0x3D, -1,   -1,   -1,   -1,
        0x7F
    };
    constexpr std::size_t kPatternLen = sizeof(kPattern) / sizeof(kPattern[0]);
    constexpr auto        kExpectedProtoOff = static_cast<std::int32_t>(offsetof(Social::MultiplayerGameInfo, protocol));

    const IMAGE_SECTION_HEADER* sections = IMAGE_FIRST_SECTION(nt);
    const std::uint8_t*         found    = nullptr;
    std::int32_t                foundCtx = 0;

    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s) {
        if ((sections[s].Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) continue;
        const std::uint8_t* start = base + sections[s].VirtualAddress;
        const std::size_t   size  = sections[s].Misc.VirtualSize;
        if (size < kPatternLen) continue;
        for (std::size_t i = 0; i <= size - kPatternLen; ++i) {
            if (start[i] != 0x48 || start[i + 1] != 0x8B || start[i + 2] != 0x89) continue;
            bool match = true;
            for (std::size_t j = 3; j < kPatternLen; ++j) {
                if (kPattern[j] >= 0 && start[i + j] != static_cast<std::uint8_t>(kPattern[j])) {
                    match = false;
                    break;
                }
            }
            if (!match) continue;
            std::int32_t protoOff = 0;
            std::int32_t cmpImm   = 0;
            std::memcpy(&protoOff, start + i + 38, sizeof(protoOff));
            std::memcpy(&cmpImm, start + i + 43, sizeof(cmpImm));
            if (protoOff != kExpectedProtoOff || cmpImm != localProtocol - 1) continue;
            if (found) return nullptr;  // Ambiguous match; refuse to hook.
            found = start + i;
            std::memcpy(&foundCtx, start + i + 3, sizeof(foundCtx));
        }
    }
    if (!found) return nullptr;

    DWORD64           imageBase = 0;
    PRUNTIME_FUNCTION rf        = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(found), &imageBase, nullptr);
    if (!rf) return nullptr;
    outContextOffset = foundCtx;
    return reinterpret_cast<void*>(imageBase + rf->BeginAddress);
}

bool installClientJoinFlowHook(int localProtocol) {
    std::lock_guard lock(gClientJoinFlowHookGate);
    if (gClientJoinFlowTarget) return true;
    std::int32_t ctxOffset = 0;
    void*        target    = findClientJoinFlowStep1(localProtocol, ctxOffset);
    if (!target) {
        VerSpanMod::getInstance().getSelf().getLogger().warn(
            "Social::ClientJoinFlow Step 1 signature not found; Xbox Live friend cross-version bypass disabled"
        );
        return false;
    }
    void* detour = reinterpret_cast<void*>(&detourClientJoinFlowStep1);
    if (ll::memory::hook(target, detour, &gClientJoinFlowOriginal, ll::memory::HookPriority::Normal, false) != 0) {
        VerSpanMod::getInstance().getSelf().getLogger().warn(
            "Failed to hook Social::ClientJoinFlow Step 1"
        );
        return false;
    }
    gClientJoinFlowTarget        = target;
    gClientJoinFlowDetour        = detour;
    gClientJoinFlowContextOffset = ctxOffset;
    VerSpanMod::getInstance().getSelf().getLogger().info(
        "Social::ClientJoinFlow Step 1 hooked (ctxOffset={:#x})",
        ctxOffset
    );
    return true;
}

void uninstallClientJoinFlowHook() {
    std::lock_guard lock(gClientJoinFlowHookGate);
    if (gClientJoinFlowTarget && gClientJoinFlowDetour) {
        ll::memory::unhook(gClientJoinFlowTarget, gClientJoinFlowDetour, false);
        gClientJoinFlowTarget        = nullptr;
        gClientJoinFlowDetour        = nullptr;
        gClientJoinFlowOriginal      = nullptr;
        gClientJoinFlowContextOffset = 0;
    }
}

// Dynamic RealmsRequest::send + RequestBuilder::header hooks (active only when localProtocol < maxSupported)
std::mutex        gRealmsHookGate;
void*             gRealmsSendTarget{nullptr};
void*             gRealmsSendDetour{nullptr};
void*             gRealmsSendOriginal{nullptr};
void*             gHttpHeaderTarget{nullptr};
void*             gHttpHeaderDetour{nullptr};
void*             gHttpHeaderOriginal{nullptr};
thread_local bool gInRealmsRequest{false};

void* detourRealmsRequestSend(void* self, void* ret, void* auth) {
    auto orig = reinterpret_cast<void* (*)(void*, void*, void*)>(gRealmsSendOriginal);
    if (gMaxRealmsProtocol <= gLocalProtocol || !self) {
        return orig(self, ret, auth);
    }
    const bool enabled = gEnableRealms.load(std::memory_order_relaxed);
    const auto& path = *reinterpret_cast<const std::string*>(static_cast<const char*>(self) + 120);
    if (path.find("/join") != std::string::npos) {
        gProbe.cancel();
        {
            std::lock_guard lock(gNetGate);
            gSession.selectServer(gMaxRealmsProtocol, enabled);
        }
        if (enabled) {
            VerSpanMod::getInstance().getSelf().getLogger().info(
                "Realms join request ({}): target protocol={} ({})",
                path,
                gMaxRealmsProtocol,
                gMaxRealmsVersion
            );
        }
    }
    if (!enabled) return orig(self, ret, auth);
    struct ScopeGuard {
        bool prev;
        ScopeGuard() : prev(gInRealmsRequest) { gInRealmsRequest = true; }
        ~ScopeGuard() { gInRealmsRequest = prev; }
    } scope;
    return orig(self, ret, auth);
}

void* detourHttpHeader(void* builder, std::string const& key, std::string const& value) {
    auto orig = reinterpret_cast<void* (*)(void*, std::string const&, std::string const&)>(gHttpHeaderOriginal);
    if (gInRealmsRequest && gMaxRealmsProtocol > gLocalProtocol) {
        if (key == "Client-Version" && !gMaxRealmsVersion.empty()) {
            std::string targetVersion = value.starts_with("1.") ? ("1." + gMaxRealmsVersion) : gMaxRealmsVersion;
            return orig(builder, key, targetVersion);
        }
        if (key == "X-NetworkProtocolVersion" && !gMaxRealmsProtocolStr.empty()) {
            return orig(builder, key, gMaxRealmsProtocolStr);
        }
    }
    return orig(builder, key, value);
}

bool findRealmsRequestHooks(void*& outSendEntry, void*& outHeaderFn) {
    outSendEntry = nullptr;
    outHeaderFn  = nullptr;
    HMODULE exe  = GetModuleHandleW(nullptr);
    if (!exe) return false;
    auto* base = reinterpret_cast<const std::uint8_t*>(exe);
    auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    // Pattern inside RealmsRequest::send:
    //   mov rcx, rbx
    //   mov rdx, r14
    //   mov r8, r12
    //   call RequestBuilder::header ("Charset")
    //   nop
    //   mov qword ptr [rbp+...], 0   ("Authorization" SSO init)
    //   mov qword ptr [rbp+...], 0Dh (len = 13)
    //   mov qword ptr [rbp+...], 0Fh (cap = 15)
    static constexpr int kPattern[] = {
        0x48, 0x89, 0xD9,
        0x4C, 0x89, 0xF2,
        0x4D, 0x89, 0xE0,
        0xE8, -1,   -1,   -1,   -1,
        0x90,
        0x48, 0xC7, 0x85, -1,   -1,   -1,   -1,   0x00, 0x00, 0x00, 0x00,
        0x48, 0xC7, 0x85, -1,   -1,   -1,   -1,   0x0D, 0x00, 0x00, 0x00,
        0x48, 0xC7, 0x85, -1,   -1,   -1,   -1,   0x0F, 0x00, 0x00, 0x00
    };
    constexpr std::size_t kPatternLen = sizeof(kPattern) / sizeof(kPattern[0]);

    const IMAGE_SECTION_HEADER* sections = IMAGE_FIRST_SECTION(nt);
    const std::uint8_t*         found    = nullptr;

    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s) {
        if ((sections[s].Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) continue;
        const std::uint8_t* start = base + sections[s].VirtualAddress;
        const std::size_t   size  = sections[s].Misc.VirtualSize;
        if (size < kPatternLen) continue;
        for (std::size_t i = 0; i <= size - kPatternLen; ++i) {
            if (start[i] != 0x48 || start[i + 1] != 0x89 || start[i + 2] != 0xD9) continue;
            bool match = true;
            for (std::size_t j = 3; j < kPatternLen; ++j) {
                if (kPattern[j] >= 0 && start[i + j] != static_cast<std::uint8_t>(kPattern[j])) {
                    match = false;
                    break;
                }
            }
            if (!match) continue;
            if (found) return false;  // Ambiguous match; refuse to hook.
            found = start + i;
        }
    }
    if (!found) return false;

    DWORD64           imageBase = 0;
    PRUNTIME_FUNCTION rf        = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(found), &imageBase, nullptr);
    if (!rf) return false;

    std::int32_t rel = 0;
    std::memcpy(&rel, found + 10, sizeof(rel));
    outSendEntry = reinterpret_cast<void*>(imageBase + rf->BeginAddress);
    outHeaderFn  = const_cast<std::uint8_t*>(found + 14 + rel);
    return true;
}

bool installRealmsHooks() {
    std::lock_guard lock(gRealmsHookGate);
    if (gRealmsSendTarget) return true;
    void* sendTarget   = nullptr;
    void* headerTarget = nullptr;
    if (!findRealmsRequestHooks(sendTarget, headerTarget)) {
        VerSpanMod::getInstance().getSelf().getLogger().warn(
            "RealmsRequest::send signature not found; Realms cross-version disabled"
        );
        return false;
    }
    void* sendDetour   = reinterpret_cast<void*>(&detourRealmsRequestSend);
    void* headerDetour = reinterpret_cast<void*>(&detourHttpHeader);
    if (ll::memory::hook(sendTarget, sendDetour, &gRealmsSendOriginal, ll::memory::HookPriority::Normal, false) != 0) {
        VerSpanMod::getInstance().getSelf().getLogger().warn("Failed to hook RealmsRequest::send");
        return false;
    }
    if (ll::memory::hook(headerTarget, headerDetour, &gHttpHeaderOriginal, ll::memory::HookPriority::Normal, false) != 0) {
        ll::memory::unhook(sendTarget, sendDetour, false);
        gRealmsSendOriginal = nullptr;
        VerSpanMod::getInstance().getSelf().getLogger().warn("Failed to hook RequestBuilder::header");
        return false;
    }
    gRealmsSendTarget = sendTarget;
    gRealmsSendDetour = sendDetour;
    gHttpHeaderTarget = headerTarget;
    gHttpHeaderDetour = headerDetour;
    VerSpanMod::getInstance().getSelf().getLogger().info(
        "Realms hooks attached: client={} -> maxSupported={} ({})",
        gLocalProtocol,
        gMaxRealmsProtocol,
        gMaxRealmsVersion
    );
    return true;
}

void uninstallRealmsHooks() {
    std::lock_guard lock(gRealmsHookGate);
    if (gHttpHeaderTarget && gHttpHeaderDetour) {
        ll::memory::unhook(gHttpHeaderTarget, gHttpHeaderDetour, false);
        gHttpHeaderTarget   = nullptr;
        gHttpHeaderDetour   = nullptr;
        gHttpHeaderOriginal = nullptr;
    }
    if (gRealmsSendTarget && gRealmsSendDetour) {
        ll::memory::unhook(gRealmsSendTarget, gRealmsSendDetour, false);
        gRealmsSendTarget   = nullptr;
        gRealmsSendDetour   = nullptr;
        gRealmsSendOriginal = nullptr;
    }
}

// Dynamic BatchedNetworkPeer destructor hook via vtable[0] (MSVC deleting destructor)
std::mutex gDtorHookGate;
void*      gDtorTarget{nullptr};
void*      gDtorDetour{nullptr};
void*      gDtorOriginal{nullptr};

void* detourDtorDeleting(void* peer, unsigned int flags) {
    {
        std::lock_guard lock(gNetGate);
        gSession.close(peer);
    }
    return reinterpret_cast<void* (*)(void*, unsigned int)>(gDtorOriginal)(peer, flags);
}

void ensureDestructorHookFromVtable(BatchedNetworkPeer* peer) {
    if (gDtorTarget || !peer) return;
    std::lock_guard lock(gDtorHookGate);
    if (gDtorTarget) return;
    void** vtable = *reinterpret_cast<void***>(peer);
    if (!vtable || !vtable[0]) return;
    void* target = vtable[0];
    void* detour = reinterpret_cast<void*>(&detourDtorDeleting);
    if (ll::memory::hook(target, detour, &gDtorOriginal, ll::memory::HookPriority::Normal, false) == 0) {
        gDtorTarget = target;
        gDtorDetour = detour;
        VerSpanMod::getInstance().getSelf().getLogger().info(
            "BatchedNetworkPeer destructor hooked via vtable[0]");
    }
}

void uninstallDestructorHook() {
    std::lock_guard lock(gDtorHookGate);
    if (gDtorTarget && gDtorDetour) {
        ll::memory::unhook(gDtorTarget, gDtorDetour, false);
        gDtorTarget = nullptr;
        gDtorDetour = nullptr;
        gDtorOriginal = nullptr;
    }
}

void logSink(int level, const char* text) {
    auto& logger = VerSpanMod::getInstance().getSelf().getLogger();
    if (level >= 6) logger.error("{}", text);
    else if (level == 5) logger.warn("{}", text);
    else if (level <= 3) logger.debug("{}", text);
    else logger.info("{}", text);
}

// Hook 1: LocalPlayer::tickWorld
LL_TYPE_INSTANCE_HOOK(
    TickWorldHook,
    ll::memory::HookPriority::Normal,
    LocalPlayer,
    &LocalPlayer::$tickWorld,
    void,
    ::Tick const& currentTick
) {
    origin(currentTick);
    std::lock_guard lock(gTickGate);
    if (gTickActive && gTick) {
        {
            std::lock_guard netLock(gNetGate);
            if (gSession.needsIdentity()) {
                if (auto component = getEntityContext().tryGetComponent<UserEntityIdentifierComponent>()) {
                    const mce::UUID& uuid = component->mClientUUID;
                    gSession.bindIdentity({uuid.a, uuid.b});
                }
            }
        }
        gTick();
    }
}

// Hook 2: World::NetworkWorldJoiner::joinExternalNetworkWorld
LL_TYPE_INSTANCE_HOOK(
    JoinExternalWorldHook,
    ll::memory::HookPriority::Normal,
    World::NetworkWorldJoiner,
    &World::NetworkWorldJoiner::joinExternalNetworkWorld,
    void,
    ::std::string const&                                                            id,
    ::std::function<void(::std::deque<::std::unique_ptr<::ProgressHandler>>, bool)> onJoinServerCompleted,
    ::std::function<void(::World::JoinServerWorldResult)>                           onErrorCallback
) {
    auto world = this->mExternalServerWorldList.getWorld(id);
    const bool enabled  = gEnableExternal.load(std::memory_order_relaxed);
    const int  reported = world ? (*world->mExternalServer).protocol : 0;
    const int  fallback = gFallbackProtocol.load(std::memory_order_relaxed);
    if (enabled && reported <= 0 && world) {
        gProbe.start(*world->mExternalServer->address, world->mExternalServer->port);
    } else {
        gProbe.cancel();
    }
    {
        std::lock_guard lock(gNetGate);
        const int selected = gSession.selectExternal(reported, fallback, enabled);
        if (enabled && reported <= 0 && world) {
            VerSpanMod::getInstance().getSelf().getLogger().info(
                "External server reported protocol=0 ({}:{}); probing async (fallback={})",
                *world->mExternalServer->address, world->mExternalServer->port, selected
            );
        }
    }
    origin(id, std::move(onJoinServerCompleted), std::move(onErrorCallback));
}

// Hook 3: BatchedNetworkPeer::sendPacket
LL_TYPE_INSTANCE_HOOK(
    SendPacketHook,
    ll::memory::HookPriority::Normal,
    BatchedNetworkPeer,
    &BatchedNetworkPeer::$sendPacket,
    void,
    ::std::string const&       data,
    ::NetworkPeer::Reliability reliability,
    ::Compressibility          compressible
) {
    ensureDestructorHookFromVtable(this);
    bool isHandshake = false;
    {
        std::lock_guard lock(gNetGate);
        isHandshake = gSession.isHandshakeFrame(data);
    }
    if (isHandshake) {
        if (const int probed = gProbe.resolve(1200); probed > 0) {
            std::lock_guard lock(gNetGate);
            gSession.selectExternal(probed, 0, gEnableExternal.load(std::memory_order_relaxed));
            VerSpanMod::getInstance().getSelf().getLogger().info(
                "External server probed: protocol={}", probed
            );
        }
    }
    std::string  translated;
    PacketResult result;
    {
        std::lock_guard lock(gNetGate);
        result = gSession.handle(this, true, data, translated);
    }
    if (result == PacketResult::Cancel || result == PacketResult::Error) {
        return;
    }
    origin(result == PacketResult::Replace ? translated : data, reliability, compressible);
}

// Hook 4: BatchedNetworkPeer::_receivePacket
LL_TYPE_INSTANCE_HOOK(
    ReceivePacketHook,
    ll::memory::HookPriority::Normal,
    BatchedNetworkPeer,
    &BatchedNetworkPeer::$_receivePacket,
    ::NetworkPeer::DataStatus,
    ::std::string&                                                    outData,
    ::std::shared_ptr<::std::chrono::steady_clock::time_point> const& timepointPtr
) {
    ensureDestructorHookFromVtable(this);
    {
        std::lock_guard lock(gNetGate);
        auto queued = gSession.poll(this, outData);
        if (queued == PacketResult::Replace) return ::NetworkPeer::DataStatus::HasData;
        if (queued == PacketResult::Error) return ::NetworkPeer::DataStatus::BrokenData;
    }
    for (;;) {
        auto status = origin(outData, timepointPtr);
        if (status != ::NetworkPeer::DataStatus::HasData) {
            return status;
        }
        std::string     translated;
        std::lock_guard lock(gNetGate);
        auto            result = gSession.handle(this, false, outData, translated);
        if (result == PacketResult::Cancel) continue;
        if (result == PacketResult::Error) return ::NetworkPeer::DataStatus::BrokenData;
        if (result == PacketResult::Replace) outData.assign(translated);
        return status;
    }
}

bool VerSpanMod::load() {
    auto& logger = getSelf().getLogger();
    try {
        const auto modDir     = getSelf().getModDir();
        const auto runtimeDir = modDir / "runtime";

        // Load bundled CPython DLLs before verspan_embed.dll so system PATH Python cannot interfere.
        loadRuntimeDll(runtimeDir / "python314.dll", true);
        loadRuntimeDll(runtimeDir / "python3.dll", false);
        HMODULE embedMod = loadRuntimeDll(runtimeDir / "verspan_embed.dll", true);

        gSetLogSink   = reinterpret_cast<decltype(&verspan_set_log_sink)>(GetProcAddress(embedMod, "verspan_set_log_sink"));
        gStart        = reinterpret_cast<decltype(&verspan_start)>(GetProcAddress(embedMod, "verspan_start"));
        gCanTranslate = reinterpret_cast<decltype(&verspan_can_translate)>(GetProcAddress(embedMod, "verspan_can_translate"));
        gMaxSupported = reinterpret_cast<decltype(&verspan_max_supported)>(GetProcAddress(embedMod, "verspan_max_supported"));
        gUiQuery      = reinterpret_cast<decltype(&verspan_ui_query)>(GetProcAddress(embedMod, "verspan_ui_query"));
        gUiCommand    = reinterpret_cast<decltype(&verspan_ui_command)>(GetProcAddress(embedMod, "verspan_ui_command"));
        gTick         = reinterpret_cast<decltype(&verspan_tick)>(GetProcAddress(embedMod, "verspan_tick"));
        gPacket       = reinterpret_cast<decltype(&verspan_packet)>(GetProcAddress(embedMod, "verspan_packet"));
        gStop         = reinterpret_cast<decltype(&verspan_stop)>(GetProcAddress(embedMod, "verspan_stop"));

        if (!gSetLogSink || !gStart || !gCanTranslate || !gMaxSupported || !gUiQuery || !gUiCommand || !gTick ||
            !gPacket || !gStop) {
            throw std::runtime_error("verspan_embed.dll is missing required exports");
        }
        gSetLogSink(&logSink);
        return true;
    } catch (const std::exception& e) {
        logger.error("Load failed: {}", e.what());
        return false;
    }
}

bool VerSpanMod::enable() {
    if (mEnabled) return true;
    auto& logger = getSelf().getLogger();
    try {
        const auto modDir    = getSelf().getModDir();
        const auto nativeDir = modDir / "runtime" / "native";

        const auto        gv       = ll::getGameVersion();
        const int         protocol = ll::getNetworkProtocolVersion();
        const std::string version  = fmt::format("{}.{}.{}", gv.major, gv.minor, gv.patch);
        gLocalProtocol             = protocol;

        logger.info("MC {} protocol={}", version, protocol);
        if (!gStart(pathToUtf8(modDir).c_str(), pathToUtf8(nativeDir).c_str(), version.c_str(), protocol)) {
            throw std::runtime_error("Failed to start embedded Python host");
        }

        {
            std::lock_guard lock(gNetGate);
            gSession.bind(gPacket, static_cast<int>(MinecraftPacketIds::RequestNetworkSettings));
        }
        {
            std::lock_guard lock(gTickGate);
            gTickActive = true;
        }

        TickWorldHook::hook();
        JoinExternalWorldHook::hook();
        SendPacketHook::hook();
        ReceivePacketHook::hook();
        const bool friendHooked = installClientJoinFlowHook(protocol);

        char verBuf[64]{};
        bool realmsHooked = false;
        gMaxRealmsProtocol = gMaxSupported(verBuf, sizeof(verBuf));
        if (gMaxRealmsProtocol > protocol && verBuf[0] != '\0') {
            gMaxRealmsVersion     = verBuf;
            gMaxRealmsProtocolStr = std::to_string(gMaxRealmsProtocol);
            realmsHooked          = installRealmsHooks();
        } else {
            gMaxRealmsProtocol = 0;
            gMaxRealmsVersion.clear();
            gMaxRealmsProtocolStr.clear();
        }

        verspan::win::ui::OverlayBridge uiBridge;
        uiBridge.queryState = [](std::string& outJson) -> bool {
            if (!gUiQuery) return false;
            std::string buf(65536, '\0');
            if (!gUiQuery(buf.data(), buf.size())) return false;
            buf.resize(std::strlen(buf.c_str()));
            outJson = std::move(buf);
            return true;
        };
        uiBridge.sendCommand = [](const char* cmd, const char* arg) -> bool {
            return gUiCommand && gUiCommand(cmd, arg);
        };
        uiBridge.onSettingsUpdated = [](const verspan::win::ui::RuntimeFeatureSettings& s) {
            gEnableExternal.store(s.externalServer, std::memory_order_relaxed);
            gEnableXboxFriend.store(s.xboxFriend, std::memory_order_relaxed);
            gEnableRealms.store(s.realms, std::memory_order_relaxed);
            gFallbackProtocol.store(s.fallbackProtocol, std::memory_order_relaxed);
        };
        gOverlay.bind(std::move(uiBridge));

        verspan::win::ui::OverlayCallbacks renderCb;
        renderCb.shouldRender = &isOnMainMenu;
        renderCb.onRender     = []() { gOverlay.render(); };
        renderCb.onLog        = &logSink;
        renderCb.hookFn       = [](void* target, void* detour, void** orig) -> bool {
            return ll::memory::hook(target, detour, orig, ll::memory::HookPriority::Normal, false) == 0;
        };
        renderCb.unhookFn = [](void* target, void* detour) {
            ll::memory::unhook(target, detour, false);
        };
        const bool uiHooked = verspan::win::ui::OverlayRenderer::install(std::move(renderCb));
        if (uiHooked) {
            MouseDeviceFeedHook::hook();
        }

        mEnabled = true;
        logger.info(
            "Windows client hooks attached (ExternalServer{}{}{})",
            friendHooked ? " + XboxLiveFriend" : "",
            realmsHooked ? " + Realms" : "",
            uiHooked ? " + MainMenuOverlay" : ""
        );
        return true;
    } catch (const std::exception& e) {
        logger.error("Enable failed: {}", e.what());
        disable();
        return false;
    }
}

bool VerSpanMod::disable() {
    MouseDeviceFeedHook::unhook();
    verspan::win::ui::OverlayRenderer::uninstall();
    gOverlay.reset();
    uninstallRealmsHooks();
    uninstallClientJoinFlowHook();
    TickWorldHook::unhook();
    JoinExternalWorldHook::unhook();
    SendPacketHook::unhook();
    ReceivePacketHook::unhook();
    uninstallDestructorHook();

    {
        std::lock_guard lock(gTickGate);
        gTickActive = false;
    }
    gProbe.cancel();
    {
        std::lock_guard lock(gNetGate);
        gSession.reset();
    }
    gMaxRealmsProtocol = 0;
    gMaxRealmsVersion.clear();
    gMaxRealmsProtocolStr.clear();

    bool ok = gStop ? gStop() : true;
    mEnabled = false;
    return ok;
}

}  // namespace
}  // namespace verspan::win

LL_REGISTER_MOD(verspan::win::VerSpanMod, verspan::win::VerSpanMod::getInstance());
