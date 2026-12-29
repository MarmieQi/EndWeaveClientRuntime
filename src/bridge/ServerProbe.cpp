// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "ServerProbe.h"
#include "ProbeProtocol.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace verspan::bridge {
namespace {

constexpr int kHttpTimeoutMs = 500;

} // namespace

struct ServerProbe::State {
    std::mutex              mutex;
    std::condition_variable cv;
    ProbeTransport          transport;
    std::uint64_t           generation{0};
    bool                    active{false};
    bool                    done{false};
    int                     result{0};

    void finish(std::uint64_t gen, int protocol) {
        std::lock_guard lock(mutex);
        if (gen != generation || !active) return;
        result = protocol > 0 ? protocol : 0;
        done   = true;
        cv.notify_all();
    }

    bool isCurrent(std::uint64_t gen) {
        std::lock_guard lock(mutex);
        return gen == generation && active;
    }
};

ServerProbe::ServerProbe(ProbeTransport transport) : state(std::make_shared<State>()) {
    state->transport = transport;
}

ServerProbe::~ServerProbe() { cancel(); }

void ServerProbe::start(std::string_view rawHost, int port) {
    const std::string host = probe::normalizeHost(rawHost);
    if (host.empty() || port <= 0 || port > 65535) {
        cancel();
        return;
    }

    ProbeTransport tx;
    std::uint64_t  gen = 0;
    {
        std::lock_guard lock(state->mutex);
        ++state->generation;
        state->active = false;
        state->done   = false;
        state->result = 0;

        tx = state->transport;
        if (!tx.httpGet) {
            state->cv.notify_all();
            return;
        }
        gen           = state->generation;
        state->active = true;
    }

    auto st = state;
    std::thread([st, tx, gen, host, port] {
        int found = 0;
        const auto urls = probe::buildHttpProbeUrls(host, port);
        for (const auto& url : urls) {
            if (!st->isCurrent(gen)) break;
            const std::string body = tx.httpGet(url, kHttpTimeoutMs);
            if (!body.empty()) {
                found = probe::parseHttpJoinProtocol(body);
                if (found > 0) break;
            }
        }
        st->finish(gen, found);
    }).detach();
}

int ServerProbe::resolve(int timeoutMs) {
    std::unique_lock lock(state->mutex);
    if (!state->active) return 0;
    const auto gen = state->generation;
    if (!state->done && timeoutMs > 0) {
        state->cv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
            return state->generation != gen || !state->active || state->done;
        });
    }
    if (state->generation != gen || !state->active) return 0;
    const int protocol = state->result;
    ++state->generation;
    state->active = false;
    state->done   = false;
    state->result = 0;
    return protocol;
}

void ServerProbe::cancel() {
    std::lock_guard lock(state->mutex);
    ++state->generation;
    state->active = false;
    state->done   = false;
    state->result = 0;
    state->cv.notify_all();
}

} // namespace verspan::bridge
