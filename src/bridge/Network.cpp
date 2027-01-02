// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "Network.h"
#include "Hook.h"
#include "PacketSession.h"
#include "ServerProbe.h"
#include <atomic>
#include <mutex>
#include <cstring>
#include <string>
#include <android/log.h>

namespace verspan::bridge {
namespace {
// NetworkPeer ABI from LeviLamina's Android headers. The timestamp shared_ptr
// reference is opaque and forwarded to the original function unchanged.
enum class Status : int { HasData, NoData, BrokenData };
using Send = void (*)(void*, const std::string&, int, int);
using Receive = Status (*)(void*, std::string&, const void*);
using Destroy = void (*)(void*);
// Android ABI prefixes from NetworkWorldInfo and ServerWorldJoiner.h.
enum class ServerType : int { ThirdParty, ExternalServer, ExperienceServer };
struct ExternalPrefix {
    int id, port, protocol, players, maxPlayers;
    std::string name, title, version, address;
};
struct RemotePrefix { std::string name, worldName; int gameType, protocol; };
using JoinWorld = void (*)(void*, const char*, ServerType, void*, void*, void*, void*);
using JoinFlowStep1 = void (*)(void*);
// Non-trivial destructor forces ARM64 AAPCS64 indirect return via X8, matching
// Realms::GenericRequestHandler::send without running a destructor on prvalue return.
struct RealmsSendRet {
    std::uintptr_t opaque[2];
    ~RealmsSendRet() {}
};
using RealmsSend = RealmsSendRet (*)(void*, const std::string&);
using RequestHeader = void* (*)(void*, const std::string&, const std::string&, bool);

Hook joinUrlHook;
Hook sender, receiver, destructor, joiner, joinFlowHook, realmsSendHook, requestHeaderHook;
PacketSession session;
ServerProbe probe;
const void* (*playerIdentity)(const void*);
PlayerUuid (*clientUuid)(const void*);
std::mutex gate;
std::size_t externalPort, externalProtocol, externalAddress, remoteProtocol;
std::size_t joinContextOffset, gameInfoSlot, gameInfoProtocolOffset, realmsUrlOffset;
int localProtocol{};
decltype(&verspan_can_translate) canTranslate{};
int maxRealmsProtocol{};
std::string maxRealmsVersion;
std::string maxRealmsProtocolStr;
thread_local bool inRealmsRequest = false;
std::atomic<bool> enableExternal{true};
std::atomic<bool> enableXboxFriend{true};
std::atomic<bool> enableRealms{true};
std::atomic<int> fallbackExternalProtocol{0};

void joinFlowStep1(void* self) {
    int* protoPtr = nullptr;
    int savedProto = 0;
    if (self && joinContextOffset && gameInfoProtocolOffset) {
        void* joinCtx = nullptr;
        std::memcpy(&joinCtx, static_cast<const char*>(self) + joinContextOffset, sizeof joinCtx);
        if (joinCtx) {
            using GetGameInfo = void* (*)(void*);
            auto vtable = *reinterpret_cast<void***>(joinCtx);
            void* gameInfo = reinterpret_cast<GetGameInfo>(vtable[gameInfoSlot])(joinCtx);
            if (gameInfo) {
                auto* ptr = reinterpret_cast<int*>(static_cast<char*>(gameInfo) + gameInfoProtocolOffset);
                int realProto = *ptr;
                bool translate;
                probe.cancel();
                {
                    std::lock_guard lock(gate);
                    translate = session.selectFriend(realProto, localProtocol,
                        enableXboxFriend.load(std::memory_order_relaxed), canTranslate);
                }
                if (translate) {
                    __android_log_print(ANDROID_LOG_INFO, "VerSpan",
                                        "Xbox friend join: target protocol=%d", realProto);
                    protoPtr = ptr;
                    savedProto = realProto;
                    *protoPtr = localProtocol;
                }
            }
        }
    }
    struct RestoreGuard {
        int* ptr;
        int val;
        ~RestoreGuard() { if (ptr) *ptr = val; }
    } guard{protoPtr, savedProto};
    reinterpret_cast<JoinFlowStep1>(joinFlowHook.original)(self);
}

RealmsSendRet realmsSend(void* self, const std::string& auth) {
    const bool active = enableRealms.load(std::memory_order_relaxed) &&
                        self && realmsUrlOffset && maxRealmsProtocol > localProtocol;
    if (self && realmsUrlOffset) {
        const auto& url = *reinterpret_cast<const std::string*>(
            static_cast<const char*>(self) + realmsUrlOffset);
        if (url.find("/join") != std::string::npos) {
            probe.cancel();
            {
                std::lock_guard lock(gate);
                session.selectServer(maxRealmsProtocol, active);
            }
            if (active) {
                __android_log_print(ANDROID_LOG_INFO, "VerSpan",
                                    "Realms join request (%s): target protocol=%d (%s)",
                                    url.c_str(), maxRealmsProtocol, maxRealmsVersion.c_str());
            }
        }
    }
    struct ScopeGuard {
        bool prev;
        ScopeGuard(bool on) : prev(inRealmsRequest) { inRealmsRequest = on; }
        ~ScopeGuard() { inRealmsRequest = prev; }
    } guard(active);
    return reinterpret_cast<RealmsSend>(realmsSendHook.original)(self, auth);
}

void* requestHeader(void* builder, const std::string& key, const std::string& value, bool replace) {
    if (inRealmsRequest && maxRealmsProtocol > localProtocol) {
        if (key == "Client-Version" && !maxRealmsVersion.empty()) {
            std::string patched =
                (value.starts_with("1.") && !maxRealmsVersion.starts_with("1."))
                    ? ("1." + maxRealmsVersion)
                    : maxRealmsVersion;
            return reinterpret_cast<RequestHeader>(requestHeaderHook.original)(builder, key, patched, replace);
        }
        if (key == "X-NetworkProtocolVersion" && !maxRealmsProtocolStr.empty()) {
            return reinterpret_cast<RequestHeader>(requestHeaderHook.original)(
                builder, key, maxRealmsProtocolStr, replace);
        }
    }
    return reinterpret_cast<RequestHeader>(requestHeaderHook.original)(builder, key, value, replace);
}

void* setRequestUrl(void* builder, const std::string& url) {
    using SetUrl = void* (*)(void*, const std::string&);
    auto original = reinterpret_cast<SetUrl>(joinUrlHook.original);
    if (enableExternal.load(std::memory_order_relaxed) && url.starts_with("http://") &&
        probe.requiresBareJoin(url, 1100)) {
        __android_log_write(ANDROID_LOG_INFO, "VerSpan", "Legacy join: removing query after HTTP 404");
        return original(builder, url.substr(0, url.find('?')));
    }
    return original(builder, url);
}

void joinWorld(void* self, const char* world, ServerType type, void* target,
               void* completed, void* cancelled, void* error) {
    const bool enabled = enableExternal.load(std::memory_order_relaxed);
    int protocol{};
    int extPort{};
    std::string extAddr;
    if (enabled) {
        switch (type) {
        case ServerType::ExternalServer: {
            std::memcpy(&protocol, world + externalProtocol, sizeof protocol);
            if (protocol <= 0) {
                std::memcpy(&extPort, world + externalPort, sizeof extPort);
                const auto& address = *reinterpret_cast<const std::string*>(world + externalAddress);
                if (extPort > 0 && extPort <= 65535 && !address.empty() && address.size() <= 253) {
                    extAddr = address;
                    probe.start(extAddr, extPort);
                } else {
                    probe.cancel();
                }
            } else {
                probe.cancel();
            }
            break;
        }
        case ServerType::ThirdParty:
        case ServerType::ExperienceServer:
            probe.cancel();
            std::memcpy(&protocol, world + remoteProtocol, sizeof protocol);
            break;
        }
    } else {
        probe.cancel();
    }
    int selected{};
    {
        std::lock_guard lock(gate);
        const int fallback = (type == ServerType::ExternalServer)
            ? fallbackExternalProtocol.load(std::memory_order_relaxed) : 0;
        selected = session.selectExternal(protocol, fallback, enabled);
    }
    if (enabled) {
        if (protocol <= 0 && !extAddr.empty()) {
            __android_log_print(ANDROID_LOG_INFO, "VerSpan",
                                "NetworkWorldInfo type=%d protocol=0 (%s:%d) -> probing async (fallback=%d)",
                                static_cast<int>(type), extAddr.c_str(), extPort, selected);
        } else {
            __android_log_print(ANDROID_LOG_INFO, "VerSpan", "NetworkWorldInfo type=%d protocol=%d",
                                static_cast<int>(type), protocol);
        }
    }
    reinterpret_cast<JoinWorld>(joiner.original)(self, world, type, target, completed, cancelled, error);
}

void send(void* peer, const std::string& frame, int reliability, int compression) {
    bool isHandshake = false;
    {
        std::lock_guard lock(gate);
        isHandshake = session.isHandshakeFrame(frame);
    }
    if (isHandshake) {
        if (const int probed = probe.resolve(1200); probed > 0) {
            std::lock_guard lock(gate);
            session.selectExternal(probed, 0, enableExternal.load(std::memory_order_relaxed));
            __android_log_print(ANDROID_LOG_INFO, "VerSpan",
                                "External server probed: protocol=%d", probed);
        }
    }
    std::string translated;
    PacketResult result;
    {
        std::lock_guard lock(gate);
        result = session.handle(peer, true, frame, translated);
    }
    if (result == PacketResult::Cancel || result == PacketResult::Error) return;
    reinterpret_cast<Send>(sender.original)(peer,
        result == PacketResult::Replace ? translated : frame, reliability, compression);
}

Status receive(void* peer, std::string& frame, const void* timepoint) {
    {
        std::lock_guard lock(gate);
        auto queued = session.poll(peer, frame);
        if (queued == PacketResult::Replace) return Status::HasData;
        if (queued == PacketResult::Error) return Status::BrokenData;
    }
    for (;;) {
        auto status = reinterpret_cast<Receive>(receiver.original)(peer, frame, timepoint);
        if (status != Status::HasData) return status;
        std::string translated;
        std::lock_guard lock(gate);
        auto result = session.handle(peer, false, frame, translated);
        if (result == PacketResult::Cancel) continue;
        if (result == PacketResult::Error) return Status::BrokenData;
        if (result == PacketResult::Replace) frame.assign(translated);
        return status;
    }
}

void destroy(void* peer) {
    {
        std::lock_guard lock(gate);
        session.close(peer);
    }
    reinterpret_cast<Destroy>(destructor.original)(peer);
}
}

void bindLocalPlayer(void* player) {
    std::lock_guard lock(gate);
    if (!session.needsIdentity()) return;
    if (auto component = playerIdentity(player)) session.bindIdentity(clientUuid(component));
}

void setFeatureToggles(bool external, bool xboxFriend, bool realms, int fallbackProtocol) {
    enableExternal.store(external, std::memory_order_relaxed);
    enableXboxFriend.store(xboxFriend, std::memory_order_relaxed);
    enableRealms.store(realms, std::memory_order_relaxed);
    fallbackExternalProtocol.store(fallbackProtocol > 0 ? fallbackProtocol : 0, std::memory_order_relaxed);
}

bool attachNetwork(const Client& client, decltype(&verspan_packet) callback,
                   decltype(&verspan_can_translate) canTranslateFn,
                   decltype(&verspan_max_supported) maxSupportedFn) {
    if (!client.externalServer || !client.remoteServer) return false;
    externalPort = client.externalServer + offsetof(ExternalPrefix, port);
    externalProtocol = client.externalServer + offsetof(ExternalPrefix, protocol);
    externalAddress = client.externalServer + offsetof(ExternalPrefix, address);
    remoteProtocol = client.remoteServer + offsetof(RemotePrefix, protocol);
    joinContextOffset = client.joinContextOffset;
    gameInfoSlot = client.gameInfoSlot;
    gameInfoProtocolOffset = client.gameInfoProtocolOffset;
    realmsUrlOffset = client.realmsUrlOffset;
    localProtocol = client.protocol;
    // Hooks may run immediately after installation, even during background startup.
    {
        std::lock_guard lock(gate);
        playerIdentity = reinterpret_cast<decltype(playerIdentity)>(client.playerIdentity);
        clientUuid = reinterpret_cast<decltype(clientUuid)>(client.clientUuid);
        session.bind(callback, client.requestNetworkSettings);
        canTranslate = canTranslateFn;
    }
    maxRealmsProtocol = 0;
    maxRealmsVersion.clear();
    maxRealmsProtocolStr.clear();

    if (!destructor.install(client.destroyPeer, reinterpret_cast<void*>(&destroy)) ||
        !receiver.install(client.receivePacket, reinterpret_cast<void*>(&receive)) ||
        !sender.install(client.sendPacket, reinterpret_cast<void*>(&send)) ||
        !joiner.install(client.joinWorld, reinterpret_cast<void*>(&joinWorld))) {
        detachNetwork();
        return false;
    }

    std::string attached = "ServerWorldJoiner";
    if (client.requestBuilderUrl && joinUrlHook.install(client.requestBuilderUrl, reinterpret_cast<void*>(&setRequestUrl)))
        attached += ", JoinURL";
    else
        __android_log_write(ANDROID_LOG_WARN, "VerSpan", "Legacy join URL hook unavailable");
    if (client.clientJoinFlowStep1 && client.joinContextOffset && client.gameInfoSlot && client.gameInfoProtocolOffset) {
        if (joinFlowHook.install(client.clientJoinFlowStep1, reinterpret_cast<void*>(&joinFlowStep1))) {
            attached += ", XboxFriend";
        } else {
            __android_log_write(ANDROID_LOG_WARN, "VerSpan", "Social::ClientJoinFlow hook failed");
        }
    }
    if (client.realmsSend && client.requestBuilderHeader && client.realmsUrlOffset && maxSupportedFn) {
        char verBuf[64]{};
        int highest = maxSupportedFn(verBuf, sizeof verBuf);
        if (highest > localProtocol) {
            maxRealmsProtocol = highest;
            maxRealmsVersion = verBuf;
            maxRealmsProtocolStr = std::to_string(highest);
            if (requestHeaderHook.install(client.requestBuilderHeader, reinterpret_cast<void*>(&requestHeader)) &&
                realmsSendHook.install(client.realmsSend, reinterpret_cast<void*>(&realmsSend))) {
                attached += ", Realms->" + maxRealmsVersion + "(" + maxRealmsProtocolStr + ")";
            } else {
                realmsSendHook.detach();
                requestHeaderHook.detach();
                maxRealmsProtocol = 0;
                __android_log_write(ANDROID_LOG_WARN, "VerSpan", "Realms hook failed");
            }
        }
    }
    __android_log_print(ANDROID_LOG_INFO, "VerSpan", "Android hooks attached (%s)", attached.c_str());
    return true;
}

bool detachNetwork() {
    probe.cancel();
    {
        std::lock_guard lock(gate);
        canTranslate = nullptr;
        session.reset();
    }
    bool ok = realmsSendHook.detach();
    ok = requestHeaderHook.detach() && ok;
    ok = joinFlowHook.detach() && ok;
    ok = joinUrlHook.detach() && ok;
    ok = joiner.detach() && ok;
    ok = sender.detach() && ok;
    ok = receiver.detach() && ok;
    return destructor.detach() && ok;
}
}
