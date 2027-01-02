// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "Mod.h"
#include "i18n/Translator.h"
#include "bridge/MenuVisibility.h"
#include <memory>
#include "Embed.h"
#include "android/net/ProbeTransport.h"
#include "android/ui/AndroidUiBridge.h"
#include "bridge/WorldTick.h"
#include "bridge/Hook.h"
#include "bridge/Network.h"
#include "resolve/Client.h"
#include <android/log.h>
#include <dlfcn.h>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <sys/stat.h>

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
        fs::create_directories(cache);
        for (auto& entry : fs::directory_iterator(root / "native")) {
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
        return start && tick && stop && packet && canTranslate && maxSupported;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR, "VerSpan", "Load failed: %s", e.what());
        return false;
    }
}
EXPORT bool PLMod_Enable() {
    try {
        auto client = verspan::loadedClient();
        language = client.language;
        __android_log_print(ANDROID_LOG_INFO, "VerSpan", "MC %s protocol=%d",
                            client.version.c_str(), client.protocol);
        for (const auto& entry : client.ledger) {
            __android_log_write(ANDROID_LOG_INFO, "VerSpan", entry.c_str());
        }
        if (!client.sendPacket || !client.receivePacket || !client.destroyPeer)
            throw std::runtime_error("BatchedNetworkPeer interfaces unresolved");
        if (!start(root.c_str(), cache.c_str(), client.version.c_str(), client.protocol)) return false;
        if (!verspan::bridge::attach(client.tickWorld, [](void* player) {
            verspan::bridge::bindLocalPlayer(player);
            tick();
        })) {
            stop();
            throw std::runtime_error("LocalPlayer::tickWorld hook failed");
        }
        __android_log_write(ANDROID_LOG_INFO, "VerSpan", "World tick attached");
        if (!verspan::bridge::attachNetwork(client, packet, canTranslate, maxSupported)) {
            verspan::bridge::detach();
            stop();
            throw std::runtime_error("BatchedNetworkPeer hook failed");
        }
        __android_log_write(ANDROID_LOG_INFO, "VerSpan", "Network peer attached");
        if (uiQuery && uiCommand && screenHook.install(client.screenChanged, reinterpret_cast<void*>(&onScreenChanged))) {
            verspan::android::ui::install(jvm, cache.string(), {
                uiQuery,
                uiCommand,
                [](bool ext, bool xbox, bool realms, int fallback) {
                    verspan::bridge::setFeatureToggles(ext, xbox, realms, fallback);
                },
            });
        } else {
            __android_log_write(ANDROID_LOG_ERROR, "VerSpan", "Menu overlay disabled: ScreenChanged or UI unavailable");
        }
        return true;
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR, "VerSpan", "Enable failed: %s", e.what());
        return false;
    }
}
EXPORT bool PLMod_Disable() {
    bool removed = screenHook.detach();
    verspan::android::ui::uninstall();
    removed = verspan::bridge::detach() && removed;
    removed = verspan::bridge::detachNetwork() && removed;
    return stop() && removed;
}
EXPORT bool PLMod_Unload() { return PLMod_Disable(); }
