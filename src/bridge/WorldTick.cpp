// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "WorldTick.h"
#include "Hook.h"
#include <mutex>

namespace verspan::bridge {
namespace {
using TickWorld = void (*)(void*, const void*);
Hook hook;
std::mutex callbackLock;
Observer onTick;

void afterWorldTick(void* player, const void* tick) {
    reinterpret_cast<TickWorld>(hook.original)(player, tick);
    std::lock_guard lock(callbackLock);
    if (onTick) onTick(player);
}
}

bool attach(std::uintptr_t tickWorld, Observer observer) {
    if (!hook.install(tickWorld, reinterpret_cast<void*>(&afterWorldTick))) return false;
    std::lock_guard lock(callbackLock);
    onTick = observer;
    return true;
}

bool detach() {
    {
        // Drain the last Python callback before interpreter finalization.
        std::lock_guard lock(callbackLock);
        onTick = nullptr;
    }
    return hook.detach();
}
}
