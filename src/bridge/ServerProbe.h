// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ProbeTransport.h"

#include <memory>
#include <string_view>

namespace verspan::bridge {

// Out-of-band NetherNet external server protocol prober (bare GET /v1/join).
// Thread-safe, stateless across joins, non-blocking start/cancel, generation-based cancellation.
class ServerProbe {
public:
    explicit ServerProbe(ProbeTransport transport = defaultProbeTransport());
    ~ServerProbe();

    ServerProbe(const ServerProbe&)            = delete;
    ServerProbe& operator=(const ServerProbe&) = delete;

    // Launch background bare GET /v1/join probe for (host, port).
    void start(std::string_view host, int port);

    // Only match a pending external join with a verified query-incompatible endpoint.
    bool requiresBareJoin(std::string_view url, int timeoutMs);

    // Wait up to timeoutMs for the current in-flight probe (if any) and consume its result.
    // Returns discovered protocol (>0) or 0 if unavailable / cancelled / timed out.
    int resolve(int timeoutMs = 1200);

    // Cancel any in-flight probe so stale results cannot affect a subsequent join.
    void cancel();

private:
    struct State;
    std::shared_ptr<State> state;
};

} // namespace verspan::bridge
