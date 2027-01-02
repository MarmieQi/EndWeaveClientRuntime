// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "src/Embed.h"
#include <Python.h>
#include "src/bridge/PacketSession.h"
#include <cassert>
#include <string>

static bool check(const char* code) {
    auto gil = PyGILState_Ensure();
    bool ok = PyRun_SimpleString(code) == 0;
    PyGILState_Release(gil);
    return ok;
}

using namespace std::string_view_literals;
using namespace verspan::bridge;
int main(int argc, char** argv) {
    if (argc != 5 || !verspan_start(argv[1], argv[2], argv[3], std::stoi(argv[4]))) return 1;
    verspan_tick();
    assert(check("import client_host; assert client_host.instance is None"));
    PacketSession session;
    using enum PacketResult;
    int peer, other;
    std::string output;
    auto request = "\xc1\x01\0\0\x08\xd3"sv;
    // Derive the request ID from the recorded handshake fixture.
    const int handshake = (request[0] & 127) | ((request[1] & 7) << 7);
    session.bind(verspan_packet, handshake);
    assert(check(("handshake_id = " + std::to_string(handshake)).c_str()));
    assert(!session.needsIdentity());
    const int client = std::stoi(argv[4]);
    auto expectNative = [&] {
        output = "untouched";
        assert(session.handle(&other, true, request, output) == Pass);
        assert(session.handle(&other, true, "\x01login"sv, output) == Pass);
        assert(session.handle(&other, false, "\xa6\x01"sv, output) == Pass);
        assert(session.poll(&other, output) == Pass);
        assert(!session.needsIdentity());
        assert(output == "untouched");
        assert(check("assert client_host.network.peer is None"));
        session.close(&other);
    };
    auto native = [&](int target) {
        session.selectServer(target);
        expectNative();
    };
    for (int target : {0, -1, client, 999999}) native(target);
    const int remote = client == 2225 ? 2259 : 2225;
    for (int target : {0, -1, client, 999999, remote}) {
        assert(session.selectFriend(remote, client, true, verspan_can_translate));
        // Cancel before handshake, then start a native or disabled friend join.
        assert(!session.selectFriend(target, client, target != remote, verspan_can_translate));
        expectNative();
    }
    assert(!session.selectFriend(remote, client, true, nullptr));
    assert(verspan_can_translate(2169));
    assert(session.selectFriend(2169, client, true, verspan_can_translate));
    assert(session.selectExternal(remote, 2169, true) == remote);
    assert(session.selectExternal(0, 2169, true) == 2169);
    assert(session.selectExternal(0, 2169, false) == 0);
    expectNative();
    session.selectServer(remote);
    session.selectServer(remote, false);
    expectNative();
    puts("Cancelled join: native friend and disabled joins cleared the pending protocol");
    assert(check("assert client_host.instance is None"));
    puts("Native: missing, negative, same and unsupported targets passed unchanged");
    if (client == 2225) {
        session.selectServer(2259);
        assert(session.handle(&peer, true, "\xc1\x01\0\0\x08\xb1"sv, output) == Replace);
        assert(output == request);
        native(-1);
        session.close(&peer);
        puts("Windows: 2225 -> 2259 -> native passed");
        return !verspan_stop();
    }
    if (client != 2259) return !verspan_stop();
    for (int i = 0; i < 2; ++i) {
        session.selectServer(2225);
        assert(session.handle(&peer, true, request, output) == Replace);
        assert(output == "\xc1\x01\0\0\x08\xb1"sv);
        auto login = "\x81\x08\0\0\x08\xd3" "tail"sv;
        assert(session.handle(&other, true, login, output) == Pass);
        assert(session.handle(&peer, true, login, output) == Replace);
        assert(output == "\x81\x08\0\0\x08\xb1" "tail"sv);
        assert(session.handle(&peer, false, "\xa6\x01"sv, output) == Cancel);
        assert(session.handle(&peer, false, "\x02\0\0\0\0"sv, output) == Pass);
        verspan_tick();
        assert(check("client_host.instance.server.player.send_packet(handshake_id, b'abc')"));
        assert(session.poll(&other, output) == Pass);
        assert(session.poll(&peer, output) == Replace);
        assert(output == "\xc1\x01" "abc"sv);
        assert(session.poll(&peer, output) == Pass);
        session.close(&peer);
        assert(session.handle(&peer, true, login, output) == Pass);
    }
    session.selectServer(2225);
    assert(session.handle(&other, true, request, output) == Replace);
    assert(session.needsIdentity());
    session.bindIdentity({});
    assert(session.needsIdentity());
    assert(check("assert client_host.instance.server.player.unique_id is None"));
    session.bindIdentity({0x0123456789abcdefULL, 0xfedcba9876543210ULL});
    assert(!session.needsIdentity());
    session.bindIdentity({1, 2});
    assert(check("from uuid import UUID\n"
                 "uid = UUID('01234567-89ab-cdef-fedc-ba9876543210')\n"
                 "assert client_host.network.peer.unique_id == uid\n"
                 "assert client_host.instance.server.get_player(uid) is client_host.instance.server.player"));

    assert(check("client_host.instance.server.player.send_packet(handshake_id, b'old')"));
    assert(session.handle(&peer, true, request, output) == Pass);
    assert(session.poll(&peer, output) == Pass);
    assert(check("assert client_host.instance.server.get_player(uid) is None"));
    session.selectServer(2225);
    assert(session.handle(&peer, true, request, output) == Replace);
    session.close(&other);
    assert(session.needsIdentity());
    assert(session.poll(&peer, output) == Pass);
    assert(check("assert client_host.network.peer.unique_id is None"));
    session.close(&peer);
    puts("UUID: local player bound once, reconnect cleared");

    bool ok = check("from client_host import instance\n"
                    "from endweave._pipeline import Translator, supported_versions\n"
                    "assert 2259 in supported_versions()\n"
                    "assert Translator(2225, 2259).from_version == 2225\n"
                    "assert Translator(2259, 2225).from_version == 2259\n"
                    "print('supported protocols:', supported_versions())\n"
                    "scheduler = instance.server.scheduler\n"
                    "initial = scheduler.clock\n"
                    "assert len(scheduler.tasks) == 1\n"
                    "seen = []\n"
                    "scheduler.run_task(instance, lambda: seen.append(scheduler.clock), delay=1, period=2)");
    for (int n = 0; n < 5; ++n) verspan_tick();
    ok &= check("assert scheduler.clock == initial + 5 and seen == [initial+i for i in (1,3,5)]\n"
                "print('ticks:', scheduler.clock, 'callbacks:', seen)");
    return !(verspan_stop() && ok);
}
