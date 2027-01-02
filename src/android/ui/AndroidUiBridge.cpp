// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "android/ui/AndroidUiBridge.h"

#include <android/log.h>
#include "bridge/MenuVisibility.h"
#include "i18n/Translator.h"
#include <utility>
#include <mutex>
#include <string>
#include <vector>

#define VERSPAN_UI_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VerSpan", __VA_ARGS__)
#define VERSPAN_UI_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VerSpan", __VA_ARGS__)

extern "C" {
extern unsigned const char verspan_ui_dex[];
extern unsigned int const verspan_ui_dex_len;
}

namespace verspan::android::ui {
namespace {

std::mutex gMutex;
JavaVM* gVm = nullptr;
BridgeCallbacks gCallbacks;
std::string gCacheDir;
jclass gEntryClass = nullptr;
jclass gBridgeClass = nullptr;
jmethodID gUninstallMethod = nullptr;
jmethodID gSetMainMenuMethod = nullptr;
bool gMainMenu = false;

bool extractBoolField(const std::string& json, const char* key, bool fallback) {
    std::string needle = std::string("\"") + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (json.compare(pos, 4, "true") == 0) return true;
    if (json.compare(pos, 5, "false") == 0) return false;
    return fallback;
}

int extractIntField(const std::string& json, const char* key, int fallback) {
    std::string needle = std::string("\"") + key + "\"";
    auto pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return fallback;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (pos >= json.size() || json[pos] < '0' || json[pos] > '9') return fallback;
    int value = 0;
    while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
        value = value * 10 + (json[pos] - '0');
        ++pos;
    }
    return value;
}

void syncTogglesFromJson(const std::string& json, const BridgeCallbacks& callbacks) {
    if (!callbacks.onTogglesChanged) return;
    auto sPos = json.find("\"settings\"");
    if (sPos == std::string::npos) return;
    std::string sub = json.substr(sPos);
    bool ext = extractBoolField(sub, "external_server", true);
    bool xbox = extractBoolField(sub, "xbox_friend", true);
    bool realms = extractBoolField(sub, "realms", true);
    int fallback = extractIntField(sub, "fallback_protocol", 0);
    callbacks.onTogglesChanged(ext, xbox, realms, fallback);
}

JNIEnv* getEnv(bool& didAttach) {
    didAttach = false;
    if (!gVm) return nullptr;
    JNIEnv* env = nullptr;
    jint res = gVm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (res == JNI_OK) return env;
    if (res == JNI_EDETACHED) {
        if (gVm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
            didAttach = true;
            return env;
        }
    }
    return nullptr;
}

void pushMainMenuToJava(bool mainMenu) {
    if (!gEntryClass) return;
    bool attached = false;
    JNIEnv* env = getEnv(attached);
    if (!env) return;
    env->CallStaticVoidMethod(gEntryClass, gSetMainMenuMethod, static_cast<jboolean>(mainMenu));
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (attached && gVm) gVm->DetachCurrentThread();
}

// Keep Python callbacks inside the lock so uninstall drains them before finalization.
jstring JNICALL jniQuery(JNIEnv* env, jclass caller) {
    std::lock_guard lock(gMutex);
    if (!env->IsSameObject(caller, gBridgeClass)) return env->NewStringUTF("{}");
    std::vector<char> buf(65536, '\0');
    if (!gCallbacks.query(buf.data(), buf.size())) return env->NewStringUTF("{}");
    return env->NewStringUTF(buf.data());
}

jboolean JNICALL jniCommand(JNIEnv* env, jclass caller, jstring jCmd, jstring jArg) {
    if (!jCmd) return JNI_FALSE;
    const char* cmdChars = env->GetStringUTFChars(jCmd, nullptr);
    const char* argChars = jArg ? env->GetStringUTFChars(jArg, nullptr) : nullptr;
    std::string cmd = cmdChars ? cmdChars : "";
    std::string arg = argChars ? argChars : "";
    if (cmdChars) env->ReleaseStringUTFChars(jCmd, cmdChars);
    if (argChars) env->ReleaseStringUTFChars(jArg, argChars);

    std::lock_guard lock(gMutex);
    if (!env->IsSameObject(caller, gBridgeClass)) return JNI_FALSE;
    bool ok = gCallbacks.command(cmd.c_str(), arg.c_str());
    if (ok && cmd == "set_settings") syncSettings(gCallbacks);
    return ok ? JNI_TRUE : JNI_FALSE;
}

jobjectArray JNICALL jniCatalog(JNIEnv* env, jclass, jstring preference) {
    const char* code = env->GetStringUTFChars(preference, nullptr);
    std::vector<const char*> strings;
    verspan::i18n::visit([](const char* key, const char* value, void* ctx) {
        auto& out = *static_cast<std::vector<const char*>*>(ctx);
        out.push_back(key);
        out.push_back(value);
    }, &strings, false, code);
    env->ReleaseStringUTFChars(preference, code);
    auto result = env->NewObjectArray(strings.size(), env->FindClass("java/lang/String"), nullptr);
    for (size_t i = 0; i < strings.size(); ++i) {
        auto item = env->NewStringUTF(strings[i]);
        env->SetObjectArrayElement(result, i, item);
        env->DeleteLocalRef(item);
    }
    return result;
}

jstring JNICALL jniGetCacheDir(JNIEnv* env, jclass) {
    std::lock_guard lock(gMutex);
    return env->NewStringUTF(gCacheDir.c_str());
}

}  // namespace

void syncSettings(const BridgeCallbacks& callbacks) {
    std::vector<char> buf(65536, '\0');
    if (callbacks.query(buf.data(), buf.size())) syncTogglesFromJson(buf.data(), callbacks);
}

bool install(JavaVM* vm, const std::string& cacheDir, BridgeCallbacks callbacks) {
    gVm = vm;
    bool attached = false;
    JNIEnv* env = getEnv(attached);
    if (!env) return false;

    auto fail = [&]() {
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
        if (attached) vm->DetachCurrentThread();
        return false;
    };

    jbyteArray dexBytes = env->NewByteArray(static_cast<jsize>(verspan_ui_dex_len));
    if (!dexBytes) return fail();
    env->SetByteArrayRegion(dexBytes, 0, static_cast<jsize>(verspan_ui_dex_len),
                            reinterpret_cast<const jbyte*>(verspan_ui_dex));

    jclass byteBufferCls = env->FindClass("java/nio/ByteBuffer");
    jmethodID wrapMid = env->GetStaticMethodID(byteBufferCls, "wrap", "([B)Ljava/nio/ByteBuffer;");
    jobject byteBuffer = env->CallStaticObjectMethod(byteBufferCls, wrapMid, dexBytes);
    if (env->ExceptionCheck() || !byteBuffer) return fail();

    jclass classLoaderCls = env->FindClass("java/lang/ClassLoader");
    jmethodID sysLoaderMid =
        env->GetStaticMethodID(classLoaderCls, "getSystemClassLoader", "()Ljava/lang/ClassLoader;");
    jobject parentLoader = env->CallStaticObjectMethod(classLoaderCls, sysLoaderMid);

    jclass dexLoaderCls = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    jmethodID dexCtor =
        env->GetMethodID(dexLoaderCls, "<init>", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
    jobject loader = env->NewObject(dexLoaderCls, dexCtor, byteBuffer, parentLoader);
    if (env->ExceptionCheck() || !loader) return fail();

    jmethodID loadClassMid =
        env->GetMethodID(classLoaderCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    auto loadCls = [&](const char* name) -> jclass {
        jstring jname = env->NewStringUTF(name);
        jobject clsObj = env->CallObjectMethod(loader, loadClassMid, jname);
        env->DeleteLocalRef(jname);
        if (env->ExceptionCheck() || !clsObj) {
            env->ExceptionClear();
            return nullptr;
        }
        return static_cast<jclass>(clsObj);
    };

    auto bridge = loadCls("verspan.ui.VerSpanNativeBridge");
    auto entry = loadCls("verspan.ui.VerSpanUiEntry");
    if (!bridge || !entry) {
        VERSPAN_UI_LOGE("Android UI: failed to load embedded DEX classes");
        return fail();
    }

    static const JNINativeMethod kMethods[] = {
        {"nativeCatalog", "(Ljava/lang/String;)[Ljava/lang/String;", reinterpret_cast<void*>(&jniCatalog)},
        {"nativeQuery", "()Ljava/lang/String;", reinterpret_cast<void*>(&jniQuery)},
        {"nativeCommand", "(Ljava/lang/String;Ljava/lang/String;)Z", reinterpret_cast<void*>(&jniCommand)},
        {"nativeGetCacheDir", "()Ljava/lang/String;", reinterpret_cast<void*>(&jniGetCacheDir)},
    };
    if (env->RegisterNatives(bridge, kMethods, sizeof(kMethods) / sizeof(kMethods[0])) != JNI_OK) {
        VERSPAN_UI_LOGE("Android UI: RegisterNatives failed");
        return fail();
    }

    auto installMethod = env->GetStaticMethodID(entry, "install", "()Z");
    auto uninstallMethod = env->GetStaticMethodID(entry, "uninstall", "()V");
    auto setMenuMethod = env->GetStaticMethodID(entry, "setMainMenu", "(Z)V");
    if (!installMethod || !uninstallMethod || !setMenuMethod) {
        VERSPAN_UI_LOGE("Android UI: missing VerSpanUiEntry static methods");
        return fail();
    }

    // Java install posts to the main looper. Publish the bridge and replay the latest
    // screen under one lock, before queued Java callbacks can use the runtime.
    std::lock_guard lock(gMutex);
    auto entryRef = static_cast<jclass>(env->NewGlobalRef(entry));
    auto bridgeRef = entryRef ? static_cast<jclass>(env->NewGlobalRef(bridge)) : nullptr;
    if (!bridgeRef || !env->CallStaticBooleanMethod(entry, installMethod) || env->ExceptionCheck()) {
        if (entryRef) env->DeleteGlobalRef(entryRef);
        if (bridgeRef) env->DeleteGlobalRef(bridgeRef);
        return fail();
    }
    gEntryClass = entryRef;
    gBridgeClass = bridgeRef;
    gUninstallMethod = uninstallMethod;
    gSetMainMenuMethod = setMenuMethod;
    gCacheDir = cacheDir;
    gCallbacks = std::move(callbacks);
    if (gMainMenu) pushMainMenuToJava(true);
    VERSPAN_UI_LOGI("Android UI shell installed (%u bytes dex)", verspan_ui_dex_len);
    if (attached) vm->DetachCurrentThread();
    return true;
}

void uninstall() {
    std::lock_guard lock(gMutex);
    gMainMenu = false;
    if (!gEntryClass) return;
    bool attached = false;
    if (JNIEnv* env = getEnv(attached)) {
        env->CallStaticVoidMethod(gEntryClass, gUninstallMethod);
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteGlobalRef(gEntryClass);
        env->DeleteGlobalRef(gBridgeClass);
        if (attached) gVm->DetachCurrentThread();
    }
    gEntryClass = nullptr;
    gBridgeClass = nullptr;
    gCallbacks = {};
}

void screenChanged(std::string_view screen) {
    const bool show = verspan::bridge::isMainMenu(screen);
    std::lock_guard lock(gMutex);
    if (show == gMainMenu) return;
    gMainMenu = show;
    pushMainMenuToJava(show);
}

}  // namespace verspan::android::ui
