# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

from dataclasses import dataclass
from typing import Protocol


class CommandSender(Protocol):
    def send_message(self, message: str) -> None: ...


class CommandExecutor(Protocol):
    def on_command(self, sender, command, args) -> bool: ...


@dataclass
class Command:
    name: str
    executor: CommandExecutor | None = None
