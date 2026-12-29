// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <cstdint>

namespace verspan::bridge {
using Observer = void (*)(void* player);
bool attach(std::uintptr_t tickWorld, Observer observer);
bool detach();
}
