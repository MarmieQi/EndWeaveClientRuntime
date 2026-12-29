// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "pl/c/Hook.h"
#include <cstdint>
#include <dlfcn.h>

namespace verspan::bridge {
struct Hook {
    void* target{};
    void* original{};
    void* replacement{};
    decltype(&pl_unhook) remove{};

    bool install(std::uintptr_t address, void* handler) {
        if (target || !address) return false;
        void* preloader = dlopen("libpreloader.so", RTLD_NOW | RTLD_NOLOAD);
        if (!preloader) return false;
        auto add = reinterpret_cast<decltype(&pl_hook)>(dlsym(preloader, "pl_hook"));
        remove = reinterpret_cast<decltype(&pl_unhook)>(dlsym(preloader, "pl_unhook"));
        dlclose(preloader);
        auto entry = reinterpret_cast<void*>(address);
        if (!add || !remove || add(entry, handler, &original, PL_HOOK_PRIORITY_NORMAL) < 0) return false;
        target = entry;
        replacement = handler;
        return true;
    }

    bool detach() {
        if (target && !remove(target, replacement)) return false;
        target = nullptr;
        return true;
    }
};
}
