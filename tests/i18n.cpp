// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "i18n/Translator.h"
#include <cassert>
#include <string>
using namespace verspan::i18n;
int main(){
    setLocale("ja_JP");
    std::string manual;
    visit([](const char* key, const char* value, void* out) {
        if (std::string_view(key) == "nav.language") *static_cast<std::string*>(out) = value;
    }, &manual, false, "zh_CN");
    assert(manual == "语言");
    assert(std::string(tr("nav.language")) == "言語");
    for (auto [locale, label] : {std::pair{"zh_CN","下载"}, {"zh-TW","下載"}, {"ja_JP","ダウンロード"},
         {"ru_RU","Загрузки"}, {"pt_BR","Baixar"}, {"en_US","Download"}, {"de_DE","Download"}, {"","Download"}, {"unknown","Download"}}) {
        setLocale(locale);
        assert(std::string(tr("nav.download")) == label);
        assert(format("pending.install", "0.7.0").find("0.7.0") != std::string::npos);
        assert(format("status.download", "0.7.0").find("{version}") == std::string::npos);
    }
}
