# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

from dataclasses import dataclass
from enum import IntEnum


class EventPriority(IntEnum):
    LOWEST = 0
    NORMAL = 2
    HIGHEST = 4


@dataclass
class PacketReceiveEvent:
    packet_id: int
    payload: bytes
    address: str
    is_cancelled: bool = False

    def cancel(self):
        self.is_cancelled = True


class PacketSendEvent(PacketReceiveEvent):
    """Outgoing packet event type."""


@dataclass
class PlayerLoginEvent:
    player: object


class PlayerJoinEvent(PlayerLoginEvent):
    """Join event type."""


class PlayerQuitEvent(PlayerLoginEvent):
    """Quit event type."""


def event_handler(method=None, *, priority=EventPriority.NORMAL, ignore_cancelled=False):
    def decorate(fn):
        fn.event_spec = (fn.__annotations__["event"], priority, ignore_cancelled)
        return fn
    return decorate(method) if method else decorate
