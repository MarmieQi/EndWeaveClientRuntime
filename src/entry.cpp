// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "Mod.h"
#include "i18n/Translator.h"
#include "bridge/MenuVisibility.h"
#include "Embed.h"
#include "android/net/ProbeTransport.h"
#include "android/ui/AndroidUiBridge.h"
#include "bridge/WorldTick.h"
#include "bridge/Hook.h"
#include "bridge/Network.h"
#include "resolve/Client.h"
#include <android/log.h>
#include <atomic>
#include <chrono>
#include <dlfcn.h>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
JavaVM* jvm{};
decltype(&verspan_start) start;
decltype(&verspan_tick) tick;
decltype(&verspan_packet) packet;
decltype(&verspan_can_translate) canTranslate;
decltype(&verspan_max_supported) maxSupported;
decltype(&verspan_ui_query) uiQuery;
decltype(&verspan_ui_command) uiCommand;
decltype(&verspan_stop) stop;
fs::path root, cache;

verspan::GameLanguage language;
std::string readGameLocale() {
    if (!language.singleton || !language.current || !language.copy) return {};
    auto* service = reinterpret_cast<void* (*)()>(language.singleton)();
    if (!service) return {};
    auto method = (*reinterpret_cast<std::uintptr_t**>(service))[language.slot];
    if (method != language.current) return {};
    // LHolo 26.60: getCurrentLanguage returns an owning wrapper via X8.
    struct Current { std::shared_ptr<const void> localization; };
    auto owner = reinterpret_cast<Current (*)(void*)>(method)(service);
    if (!owner.localization) return {};
    return reinterpret_cast<std::string (*)(const void*)>(language.copy)(owner.localization.get());
}
verspan::bridge::Hook screenHook;
void onScreenChanged(void* self, const void* user, const std::string& name, void* context) {
    if (verspan::bridge::isMainMenu(name)) verspan::i18n::setLocale(readGameLocale());
    verspan::android::ui::screenChanged(name);
    reinterpret_cast<decltype(&onScreenChanged)>(screenHook.original)(self, user, name, context);
}

fs::path codeCache(JavaVM* vm) {
    JNIEnv* env{};
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK)
        throw std::runtime_error("Preloader thread not attached to JVM");
    auto thread = env->FindClass("android/app/ActivityThread");
    auto getApp = env->GetStaticMethodID(thread, "currentApplication", "()Landroid/app/Application;");
    auto app = env->CallStaticObjectMethod(thread, getApp);
    auto getCache = env->GetMethodID(env->GetObjectClass(app), "getCodeCacheDir", "()Ljava/io/File;");
    auto file = env->CallObjectMethod(app, getCache);
    auto getPath = env->GetMethodID(env->GetObjectClass(file), "getAbsolutePath", "()Ljava/lang/String;");
    auto value = static_cast<jstring>(env->CallObjectMethod(file, getPath));
    auto chars = env->GetStringUTFChars(value, nullptr);
    fs::path result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result / "VerSpan";
}

void* openLibrary(const char* name) {
    void* handle = dlopen((cache / name).c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!handle) throw std::runtime_error(dlerror());
    return handle;
}
}

#define EXPORT extern "C" __attribute__((visibility("default")))
EXPORT bool PLMod_Load(JavaVM* vm, const PLModInfo* info) {
    try {
        jvm = vm;
        verspan::android::net::setJavaVm(vm);
        root = info->mod_root_path;
        cache = codeCache(vm);
        return true;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR, "VerSpan", "Load failed: %s", e.what());
        return false;
    }
}
namespace {
// Disable joins the worker before tearing down its hooks and Python runtime.
std::atomic<bool> cancelStartup{};
std::thread startup;

void loadRuntime() {
    // Libraries remain mapped across disable/enable cycles.
    static bool loaded = false;
    if (loaded) return;
    fs::create_directories(cache);
    for (auto& entry : fs::directory_iterator(root / "native")) {
        if (cancelStartup) return;
        auto dst = cache / entry.path().filename();
        auto tmp = dst.string() + ".tmp";
        fs::copy_file(entry.path(), tmp, fs::copy_options::overwrite_existing);
        chmod(tmp.c_str(), 0500);
        fs::rename(tmp, dst);
    }
    for (auto name : {"libpython3.14.so", "libcrypto_python.so", "libssl_python.so", "libsqlite3_python.so"})
        openLibrary(name);
    auto runtime = openLibrary("libembed.so");
    start = reinterpret_cast<decltype(start)>(dlsym(runtime, "verspan_start"));
    tick = reinterpret_cast<decltype(tick)>(dlsym(runtime, "verspan_tick"));
    stop = reinterpret_cast<decltype(stop)>(dlsym(runtime, "verspan_stop"));
    packet = reinterpret_cast<decltype(packet)>(dlsym(runtime, "verspan_packet"));
    canTranslate = reinterpret_cast<decltype(canTranslate)>(dlsym(runtime, "verspan_can_translate"));
    maxSupported = reinterpret_cast<decltype(maxSupported)>(dlsym(runtime, "verspan_max_supported"));
    uiQuery = reinterpret_cast<decltype(uiQuery)>(dlsym(runtime, "verspan_ui_query"));
    uiCommand = reinterpret_cast<decltype(uiCommand)>(dlsym(runtime, "verspan_ui_command"));
    if (!start || !tick || !stop || !packet || !canTranslate || !maxSupported)
        throw std::runtime_error("Missing libembed entry point");
    loaded = true;
}

bool shutdownClient() {
    bool removed = screenHook.detach();
    verspan::android::ui::uninstall();
    removed = verspan::bridge::detach() && removed;
    removed = verspan::bridge::detachNetwork() && removed;
    return (!stop || stop()) && removed;
}

void enableClient(std::vector<verspan::Segment> segments) {
    using Clock = std::chrono::steady_clock;
    const auto begin = Clock::now();
    try {
        if (cancelStartup) return;
        auto client = verspan::resolve(segments);
        const auto resolved = Clock::now();
        __android_log_print(ANDROID_LOG_INFO, "VerSpan", "MC %s protocol=%d",
                            client.version.c_str(), client.protocol);
        for (const auto& entry : client.ledger) {
            __android_log_write(ANDROID_LOG_INFO, "VerSpan", entry.c_str());
        }
        if (!client.sendPacket || !client.receivePacket || !client.destroyPeer)
            throw std::runtime_error("BatchedNetworkPeer interfaces unresolved");
        if (cancelStartup) return;

        loadRuntime();
        if (cancelStartup) return;
        const auto starting = Clock::now();
        if (!start(root.c_str(), cache.c_str(), client.version.c_str(), client.protocol))
            throw std::runtime_error("Python startup failed");
        const auto ready = Clock::now();
        if (cancelStartup) return;
        verspan::android::ui::BridgeCallbacks callbacks{uiQuery, uiCommand, verspan::bridge::setFeatureToggles};
        if (uiQuery) verspan::android::ui::syncSettings(callbacks);
        if (cancelStartup) return;
        if (!verspan::bridge::attach(client.tickWorld, [](void* player) {
            verspan::bridge::bindLocalPlayer(player);
            tick();
        })) {
            throw std::runtime_error("LocalPlayer::tickWorld hook failed");
        }
        __android_log_write(ANDROID_LOG_INFO, "VerSpan", "World tick attached");
        if (cancelStartup) return;
        if (!verspan::bridge::attachNetwork(client, packet, canTranslate, maxSupported)) {
            throw std::runtime_error("BatchedNetworkPeer hook failed");
        }
        __android_log_write(ANDROID_LOG_INFO, "VerSpan", "Network peer attached");
        if (cancelStartup) return;
        if (!screenHook.target || !uiQuery || !uiCommand ||
            !verspan::android::ui::install(jvm, cache.string(), std::move(callbacks))) {
            __android_log_write(ANDROID_LOG_ERROR, "VerSpan", "Menu overlay unavailable");
        }
        using Ms = std::chrono::milliseconds;
        __android_log_print(ANDROID_LOG_INFO, "VerSpan", "Startup (ms): resolve=%lld native=%lld python=%lld worker=%lld",
                            std::chrono::duration_cast<Ms>(resolved - begin).count(),
                            std::chrono::duration_cast<Ms>(starting - resolved).count(),
                            std::chrono::duration_cast<Ms>(ready - starting).count(),
                            std::chrono::duration_cast<Ms>(Clock::now() - begin).count());
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR, "VerSpan", "Enable failed: %s", e.what());
        shutdownClient();
    }
}
}

EXPORT bool PLMod_Enable() {
    if (startup.joinable()) return false;
    cancelStartup = false;
    try {
        // Capture the first screen change even if the runtime is still loading.
        const auto begin = std::chrono::steady_clock::now();
        auto segments = verspan::loadedSegments();
        const auto menu = verspan::resolveMenu(segments);
        language = menu.language;
        screenHook.install(menu.screenChanged, reinterpret_cast<void*>(&onScreenChanged));
        startup = std::thread(enableClient, std::move(segments));
        const auto elapsed = std::chrono::steady_clock::now() - begin;
        __android_log_print(ANDROID_LOG_INFO, "VerSpan", "Enable (ms): %lld",
                            std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
        return true;
    } catch (const std::exception& e) {
        screenHook.detach();
        verspan::android::ui::uninstall();
        __android_log_print(ANDROID_LOG_ERROR, "VerSpan", "Startup failed: %s", e.what());
        return false;
    }
}

EXPORT bool PLMod_Disable() {
    if (!startup.joinable()) return true;
    cancelStartup = true;
    startup.join();
    return shutdownClient();
}
EXPORT bool PLMod_Unload() { return PLMod_Disable(); }
