// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <string_view>

namespace verspan::bridge {
inline bool isMainMenu(std::string_view screen) {
    return screen.find("start_screen") != std::string_view::npos;
}
}
