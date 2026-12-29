// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace verspan::bridge::probe {

// Normalize host string (trim whitespace, strip surrounding IPv6 brackets).
std::string normalizeHost(std::string_view raw);

// Build bare GET /v1/join candidate URLs (no query string) matching Bedrock's probe order.
std::vector<std::string> buildHttpProbeUrls(const std::string& host, int port);

// Extract positive integer "protocol" from /v1/join JSON body; returns 0 on failure.
int parseHttpJoinProtocol(std::string_view json);

} // namespace verspan::bridge::probe
