// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "Translator.h"
#include "VerSpanCatalog.inc"
#include <algorithm>
#include <atomic>
#include <iterator>

namespace verspan::i18n {
static constexpr size_t kAutoPreference = ~size_t{0};
static std::atomic<size_t> gameLocale{};
static std::atomic<size_t> preferenceOverride{kAutoPreference};

static size_t activeIndex() {
    const size_t pref = preferenceOverride.load(std::memory_order_relaxed);
    return pref == kAutoPreference ? gameLocale.load(std::memory_order_relaxed) : pref;
}

static size_t languageIndex(std::string_view code) {
    const auto lang = code.substr(0, code.find_first_of("-_"));
    if (lang == "zh") {
        code = (code.ends_with("TW") || code.ends_with("HK") || code.find("Hant") != code.npos)
            ? "zh_TW" : "zh_CN";
    }
    size_t index = 0; // en_US for languages outside the six catalogs
    for (size_t i = 0; i < std::size(locales); ++i) {
        if (code == locales[i] || (lang != "zh" && lang == std::string_view(locales[i]).substr(0, 2))) {
            index = i;
            break;
        }
    }
    return index;
}
void setLocale(std::string_view code) {
    gameLocale.store(languageIndex(code), std::memory_order_relaxed);
}
void setPreference(std::string_view preference) {
    if (preference.empty() || preference == "auto") {
        preferenceOverride.store(kAutoPreference, std::memory_order_relaxed);
    } else {
        preferenceOverride.store(languageIndex(preference), std::memory_order_relaxed);
    }
}
const char* tr(std::string_view key) {
    auto it = std::lower_bound(std::begin(entries), std::end(entries), key,
        [](const Entry& item, std::string_view name){ return item.key < name; });
    return it != std::end(entries) && it->key == key ? it->text[activeIndex()] : "";
}
std::string format(std::string_view key, std::string_view version) {
    std::string text(tr(key));
    auto pos = text.find("{version}");
    if (pos != std::string::npos) text.replace(pos, 9, version);
    return text;
}
void visit(Visitor callback, void* context, bool allLanguages, std::string_view preference) {
    auto index = preference == "auto" ? gameLocale.load(std::memory_order_relaxed) : languageIndex(preference);
    for (auto& entry : entries) {
        if (allLanguages) {
            for (auto value : entry.text) callback(entry.key, value, context);
        } else callback(entry.key, entry.text[index], context);
    }
}
}
