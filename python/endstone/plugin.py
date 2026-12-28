# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

from . import Logger
from .command import Command


class Plugin:
    def __init__(self, server, data_folder):
        self.server = server
        self.data_folder = data_folder
        self.logger = Logger()
        self._command = Command("endweave")
        self.listeners = {}

    def get_command(self, name):
        if name != self._command.name:
            raise KeyError(name)
        return self._command

    def register_events(self, listener):
        for name, fn in vars(type(listener)).items():
            if hasattr(fn, "event_spec"):
                event, priority, ignore_cancelled = fn.event_spec
                self.listeners[event] = (getattr(listener, name), priority, ignore_cancelled)
