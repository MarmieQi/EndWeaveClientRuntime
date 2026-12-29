// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <functional>

namespace verspan::win::ui {

struct OverlayCallbacks {
    std::function<bool()>                             shouldRender;
    std::function<void()>                             onRender;
    std::function<void(int level, const char* msg)>   onLog;
    std::function<bool(void* target, void* detour, void** orig)> hookFn;
    std::function<void(void* target, void* detour)>              unhookFn;
};

class OverlayRenderer {
public:
    static bool install(OverlayCallbacks callbacks);
    static void uninstall();
    static bool wantsCaptureMouse();
    static bool wantsCaptureKeyboard();
};

}  // namespace verspan::win::ui
