# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

from pathlib import Path
import sys
import traceback
from endstone import write_log


def report_error(*exc):
    for line in traceback.format_exception(*exc):
        write_log(6, line.rstrip())


sys.excepthook = report_error


class Scheduler:
    def __init__(self):
        self.tasks = []
        self.clock = 0

    def run_task(self, owner, callback, *, delay, period):
        self.tasks.append((callback, self.clock + delay, period))

    def tick(self):
        self.clock += 1
        for callback, first, period in self.tasks:
            if self.clock >= first and (self.clock - first) % period == 0:
                callback()


def enable(root, version, protocol):
    global instance, network, manager
    from client_network import PacketAdapter
    from package_manager import PackageManager, apply_pending_changes
    instance = None
    manager = None
    root = Path(root)
    from wheel_loader import load_endweave, installed
    plugins = root / "plugins"
    plugins.mkdir(exist_ok=True)
    apply_pending_changes(plugins)
    wheel = installed(plugins)
    if wheel is None:
        network = PacketAdapter(protocol, None, Scheduler)
        manager = PackageManager(root, version, protocol, None, None)
        write_log(4, "EndWeave not installed")
        return
    if sys.platform == "android":
        from endstone import _python
        cache = Path(_python.__file__).parent / "plugins"
    else:
        cache = plugins / ".local"
    plugin_type, plugin_version, source = load_endweave(wheel, cache)
    from endweave import _pipeline
    write_log(4, f"CPython {sys.version.split()[0]} EndWeave {plugin_version} pipeline={_pipeline.__file__} ({source})")
    folder = root / "data"
    folder.mkdir(exist_ok=True)
    network = PacketAdapter(protocol, lambda server: activate(plugin_type, folder, server), Scheduler)
    manager = PackageManager(root, version, protocol, wheel, plugin_version)
    write_log(4, f"Waiting for server protocol, client={version} ({protocol})")


def activate(plugin_type, folder, server):
    global instance
    if instance is not None:
        instance.server.scheduler.tasks.clear()
        instance.listeners.clear()
        instance.on_disable()
    # Preserve the existing client default without patching upstream resources.
    config = folder / "config.toml"
    if not config.exists():
        config.write_text("check-for-updates = false\n", encoding="utf-8")
    instance = plugin_type(server, folder)
    instance.on_enable()
    write_log(4, f"ENABLED {type(instance).__name__} listeners={len(instance.listeners)} "
                 f"tasks={len(server.scheduler.tasks)} command={type(instance.get_command('endweave').executor).__name__}")
    return instance


def tick():
    if instance is None:
        return
    scheduler = instance.server.scheduler
    scheduler.tick()
    if scheduler.clock == 1:
        write_log(4, "First world tick dispatched")


def disable():
    global instance, network, manager
    manager = None
    if network is not None:
        network.close()
        network = None
    if instance is not None:
        instance.server.scheduler.tasks.clear()
        instance.listeners.clear()
        instance.on_disable()
        instance = None
        write_log(4, "DISABLED EndweavePlugin")
