// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

namespace verspan::bridge {

// Platform-provided HTTP/HTTPS GET primitive for ServerProbe (dependency inversion).
// Implemented separately under src/windows/net/ and src/android/net/.
struct ProbeTransport {
    // Perform HTTP/HTTPS GET and return response body on 2xx; empty string on error/non-2xx.
    std::string (*httpGet)(const std::string& url, int timeoutMs){nullptr};
    // Optional HTTP-only check for legacy join endpoints.
    bool (*rejectsJoinQuery)(const std::string& url, int timeoutMs){nullptr};
};

// Platform-specific default transport factory (linked from windows/net or android/net).
ProbeTransport defaultProbeTransport();

} // namespace verspan::bridge
