// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "ProbeProtocol.h"

#include <cctype>

namespace verspan::bridge::probe {
namespace {

constexpr int kMaxProtocol = 100000;

std::string formatUrlHost(const std::string& host) {
    if (host.find(':') != std::string::npos && !host.empty() && host.front() != '[') {
        return "[" + host + "]";
    }
    return host;
}

} // namespace

std::string normalizeHost(std::string_view raw) {
    std::size_t begin = 0;
    std::size_t end   = raw.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(raw[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(raw[end - 1]))) --end;
    std::string out(raw.substr(begin, end - begin));
    if (out.size() >= 2 && out.front() == '[' && out.back() == ']') {
        out = out.substr(1, out.size() - 2);
    }
    return out;
}

std::vector<std::string> buildHttpProbeUrls(const std::string& host, int port) {
    const std::string h = formatUrlHost(host);
    std::vector<std::string> urls;
    if (port != 0 && port != 19132) {
        urls.push_back("http://" + h + ":" + std::to_string(port) + "/v1/join");
        urls.push_back("https://" + h + ":" + std::to_string(port) + "/v1/join");
    } else {
        urls.push_back("http://" + h + ":19132/v1/join");
        urls.push_back("https://" + h + ":19132/v1/join");
        urls.push_back("https://" + h + "/v1/join");
        urls.push_back("http://" + h + "/v1/join");
    }
    return urls;
}

int parseHttpJoinProtocol(std::string_view json) {
    constexpr std::string_view kKey = "\"protocol\"";
    std::size_t pos = 0;
    while ((pos = json.find(kKey, pos)) != std::string_view::npos) {
        pos += kKey.size();
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
        if (pos >= json.size() || json[pos] != ':') continue;
        ++pos;
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
        if (pos >= json.size() || json[pos] < '0' || json[pos] > '9') continue;
        int value = 0;
        while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
            value = value * 10 + (json[pos] - '0');
            if (value >= kMaxProtocol) return 0;
            ++pos;
        }
        if (value > 0) return value;
    }
    return 0;
}

} // namespace verspan::bridge::probe
