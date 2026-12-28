# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

class Metrics:
    """Keep the plugin registration local. No bStats transport."""
    def __init__(self, plugin, service_id):
        self._plugin = plugin
        self.service_id = service_id

    def shutdown(self):
        self._plugin = None
