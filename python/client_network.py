# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

"""Bridge one outgoing client connection to EndWeave's server-side events."""
from collections import deque
from uuid import UUID

from endstone import Player, Server, write_log
from endstone.event import PacketReceiveEvent, PacketSendEvent


class ClientEndpoint(Player):
    def __init__(self):
        super().__init__(None)
        self.pending = deque()
        self.disconnect_reason = None

    def send_packet(self, packet_id, payload):
        self.pending.append((packet_id, payload))

    def kick(self, reason):
        self.disconnect_reason = reason


class PacketAdapter:
    def __init__(self, client_protocol, activate, scheduler):
        self.client_protocol = client_protocol
        self.activate = activate
        self.scheduler = scheduler
        self.plugin = None
        self.peer = None
        self._can_translate_cache = {}

    def close(self):
        if self.peer is not None:
            self.manager.on_disconnect(self.peer)
            self.peer = None
            self.plugin.server.player = None

    def dispatch(self, outbound, packet_id, payload):
        # Endstone names directions from the server's point of view.
        event_type = PacketReceiveEvent if outbound else PacketSendEvent
        event = event_type(packet_id, payload, self.address)
        handler, _, _ = self.plugin.listeners[event_type]
        handler(event)
        reason = self.plugin.server.player.disconnect_reason
        if reason is not None:
            raise ConnectionError(reason)
        if event.is_cancelled:
            return False
        if event.payload is not payload:
            return event.payload
        return None

    def can_translate(self, protocol):
        if self.activate is None or protocol <= 0 or protocol == self.client_protocol:
            return False
        cached = self._can_translate_cache.get(protocol)
        if cached is not None:
            return cached
        from endweave._pipeline import Translator
        try:
            Translator(self.client_protocol, protocol)
            ok = True
        except ValueError:
            ok = False
        self._can_translate_cache[protocol] = ok
        return ok

    def max_supported(self):
        if self.activate is None:
            return None
        from endweave.protocol.version import get_protocols
        carried = [v for v in get_protocols() if v.version > self.client_protocol and self.can_translate(v.version)]
        if not carried:
            return None
        highest = max(carried, key=lambda v: v.version)
        return (highest.version, highest.name.split("-", 1)[0])

    def begin(self, protocol, packet_id, payload):
        self.close()
        if self.activate is None:
            return None
        from endweave.protocol.version import get_protocol
        # Only a translated handshake creates an EndWeave connection.
        if not self.can_translate(protocol):
            write_log(4, f"Native connection: client={self.client_protocol} target={protocol}")
            return None
        if self.plugin is None or self.plugin.server.protocol_version != protocol:
            remote = get_protocol(protocol)
            self.plugin = self.activate(Server(remote.name, protocol, self.scheduler()))
            self.manager = self.plugin._connection_manager
        endpoint = ClientEndpoint()
        self.plugin.server.player = endpoint
        # The local connection id is only a lookup key. No server discovery.
        self.address = "client:local"
        result = self.dispatch(True, packet_id, payload)
        self.peer = self.manager.get_connection(self.address)
        if self.peer is None or self.peer.serverbound is None or self.peer.clientbound is None:
            raise ConnectionError("EndWeave did not initialize both translators")
        write_log(4, f"EndWeave session {self.peer.protocol_version.version} -> "
                     f"{self.peer.server_protocol_version.version}")
        return result

    def bind_identity(self, value):
        identity = UUID(value)
        self.plugin.server.player.unique_id = identity
        self.peer.unique_id = identity
        write_log(4, "Local player UUID bound from LocalPlayer")

    def poll(self):
        pending = self.plugin.server.player.pending
        return pending.popleft() if pending else None
