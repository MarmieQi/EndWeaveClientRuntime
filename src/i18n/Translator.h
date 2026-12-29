// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <string>
#include <string_view>

namespace verspan::i18n {
void setLocale(std::string_view locale);
void setPreference(std::string_view preference);
const char* tr(std::string_view key);
std::string format(std::string_view key, std::string_view version);
using Visitor = void(*)(const char*, const char*, void*);
void visit(Visitor callback, void* context, bool allLanguages = false, std::string_view preference = "auto");
}
