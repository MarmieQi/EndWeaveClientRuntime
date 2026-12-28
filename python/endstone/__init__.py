# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

import sys
from uuid import UUID
from dataclasses import dataclass

__path__.append(sys.path[1])
from ._python import write_log


class Logger:
    def info(self, message):
        write_log(4, message)

    def warning(self, message):
        write_log(5, message)

    def error(self, message):
        write_log(6, message)


@dataclass
class Server:
    minecraft_version: str
    protocol_version: int
    scheduler: object
    player: object = None

    def get_player(self, unique_id):
        if unique_id is not None and self.player is not None and self.player.unique_id == unique_id:
            return self.player


@dataclass
class Player:
    unique_id: UUID | None


class ColorFormat:
    BLACK, DARK_BLUE, DARK_GREEN, DARK_AQUA, DARK_RED, DARK_PURPLE, GOLD, GRAY, DARK_GRAY, BLUE, GREEN, AQUA, RED, LIGHT_PURPLE, YELLOW, WHITE = (
        "§" + c for c in "0123456789abcdef"
    )
    OBFUSCATED, BOLD, ITALIC, RESET = ("§" + c for c in "klor")
