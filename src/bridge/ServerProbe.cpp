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
#include <utility>

namespace verspan::bridge {
namespace {

constexpr int kHttpTimeoutMs = 500;
constexpr int kProtocol26_50 = 2193;

} // namespace

struct ServerProbe::State {
    std::mutex              mutex;
    std::condition_variable cv;
    ProbeTransport          transport;
    std::uint64_t           generation{0};
    bool                    active{false};
    bool                    done{false};
    int                     result{0};

    std::string             endpoint;
    bool                    bareOnly{false};

    void reset() {
        ++generation;
        active = done = bareOnly = false;
        result = 0;
        endpoint.clear();
        cv.notify_all();
    }

    bool wait(std::unique_lock<std::mutex>& lock, int timeoutMs) {
        if (!active) return false;
        const auto gen = generation;
        if (!done && timeoutMs > 0) {
            cv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
                return generation != gen || !active || done;
            });
        }
        return generation == gen && active;
    }

    void finish(std::uint64_t gen, int protocol, bool legacy) {
        std::lock_guard lock(mutex);
        if (gen != generation || !active) return;
        bareOnly = legacy;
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

    auto urls = probe::buildHttpProbeUrls(host, port);
    ProbeTransport tx;
    std::uint64_t  gen = 0;
    {
        std::lock_guard lock(state->mutex);
        state->reset();
        state->endpoint = urls.front();
        tx = state->transport;
        if (!tx.httpGet) return;
        gen           = state->generation;
        state->active = true;
    }

    auto st = state;
    std::thread([st, tx, gen, urls = std::move(urls)] {
        int found = 0;
        bool legacy = false;
        for (const auto& url : urls) {
            if (!st->isCurrent(gen)) break;
            const std::string body = tx.httpGet(url, kHttpTimeoutMs);
            if (!body.empty()) {
                found = probe::parseHttpJoinProtocol(body);
                if (found > 0) {
                    // 26.50 BDS matches the entire HTTP request target, including the query.
                    if (found == kProtocol26_50 && url == urls.front() && tx.rejectsJoinQuery && st->isCurrent(gen))
                        legacy = tx.rejectsJoinQuery(url, kHttpTimeoutMs);
                    break;
                }
            }
        }
        st->finish(gen, found, legacy);
    }).detach();
}

bool ServerProbe::requiresBareJoin(std::string_view url, int timeoutMs) {
    const auto query = url.find('?');
    if (query == url.npos || !url.substr(query).starts_with("?version=") ||
        url.find("&protocol=", query) == url.npos) return false;
    std::unique_lock lock(state->mutex);
    if (!state->active || url.substr(0, query) != state->endpoint) return false;
    return state->wait(lock, timeoutMs) && state->done && state->bareOnly;
}

int ServerProbe::resolve(int timeoutMs) {
    std::unique_lock lock(state->mutex);
    if (!state->wait(lock, timeoutMs)) return 0;
    const int protocol = state->result;
    state->reset();
    return protocol;
}

void ServerProbe::cancel() {
    std::lock_guard lock(state->mutex);
    state->reset();
}

} // namespace verspan::bridge
