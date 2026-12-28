// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
// Android UI platform bridge: loads embedded classes.dex via InMemoryDexClassLoader,
// registers JNI native callbacks to Python PackageManager (ew_ui_query / ew_ui_command),
// and drives main-menu-only overlay visibility. Zero game-engine or business logic.

#include <functional>
#include <jni.h>
#include <string>
#include <string_view>

#include "Embed.h"

namespace ew::android::ui {

using ToggleSyncCallback = std::function<void(bool external, bool xboxFriend, bool realms, int fallbackProtocol)>;

struct BridgeCallbacks {
    decltype(&ew_ui_query) query{};
    decltype(&ew_ui_command) command{};
    ToggleSyncCallback onTogglesChanged;
};

bool install(JavaVM* vm, const std::string& cacheDir, BridgeCallbacks callbacks);
void uninstall();
void screenChanged(std::string_view screen);

}  // namespace ew::android::ui
