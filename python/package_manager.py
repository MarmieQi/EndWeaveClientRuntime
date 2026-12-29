# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

"""Cross-version wheel management, release fetching, and runtime UI settings."""
from __future__ import annotations

import json
from pathlib import Path
from shutil import copyfile, rmtree
import ssl
import sys
import sysconfig
import threading
import urllib.parse
import urllib.request
from zipfile import ZipFile

from packaging.tags import sys_tags
from packaging.utils import parse_wheel_filename
from packaging.version import Version

from endstone import write_log


IS_ANDROID = sys.platform == "android" or "android" in sysconfig.get_platform().lower()
RELEASES_REPO = "MarmieQi/endweave" if IS_ANDROID else "EndstoneMC/endweave"
RELEASES_API = f"https://api.github.com/repos/{RELEASES_REPO}/releases?per_page=15"
PENDING_META = ".pending_action.json"


_CACHED_SSL_CTX: ssl.SSLContext | None = None


def _ssl_context() -> ssl.SSLContext:
    global _CACHED_SSL_CTX
    if _CACHED_SSL_CTX is not None:
        return _CACHED_SSL_CTX
    ctx = ssl.create_default_context()
    # Android names CA files by legacy MD5 subject_hash_old, whereas OpenSSL 3.x
    # capath lookup uses SHA-1 subject_hash. Load PEM blocks via cadata instead.
    for ca_dir in ("/apex/com.android.conscrypt/cacerts", "/system/etc/security/cacerts"):
        d = Path(ca_dir)
        if not d.is_dir():
            continue
        pems: list[str] = []
        for cert_file in d.iterdir():
            if not cert_file.is_file():
                continue
            try:
                text = cert_file.read_text(encoding="ascii", errors="ignore")
                start = text.find("-----BEGIN CERTIFICATE-----")
                end = text.find("-----END CERTIFICATE-----")
                if start != -1 and end != -1:
                    pems.append(text[start : end + len("-----END CERTIFICATE-----")])
            except Exception:
                continue
        if pems:
            ctx.load_verify_locations(cadata="\n".join(pems))
            break
    _CACHED_SSL_CTX = ctx
    return ctx
PENDING_DIR = ".pending"
SETTINGS_FILE = "runtime_ui.json"

MIRROR_PRESETS = (
    "gh.bibk.top",
    "gh-proxy.org",
    "v4.gh-proxy.org",
    "v6.gh-proxy.org",
    "cdn.gh-proxy.org",
    "axisnow.gh-proxy.org",
    "ghproxy.vip",
    "gh.jjj.gv.uy",
    "mousegithubproxy.cc.cd",
)

DEFAULT_SETTINGS = {
    "external_server": True,
    "xbox_friend": True,
    "realms": True,
    "fallback_protocol": 0,
    "mirror_enabled": False,
    "mirror_preset": MIRROR_PRESETS[0],
    "mirror_prefix": "",
    "language": "auto",
}


def _download_url(url: str, settings: dict) -> str:
    if not settings["mirror_enabled"]:
        return url
    prefix = (settings["mirror_preset"] or settings["mirror_prefix"]).strip()
    if not prefix:
        return url
    if "://" not in prefix:
        prefix = "https://" + prefix
    parts = urllib.parse.urlsplit(prefix)
    if (parts.scheme not in ("http", "https") or not parts.hostname or parts.username is not None
            or parts.query or parts.fragment or any(c.isspace() for c in prefix)):
        raise ValueError("Invalid GitHub proxy URL")
    return prefix.rstrip("/") + "/" + url


def _validate_wheel_file(path: Path, filename: str | None = None) -> tuple[str, str]:
    if not path.is_file():
        raise ValueError(f"Wheel file not found: {path}")
    check_name = filename or path.name
    name, version, _, tags = parse_wheel_filename(check_name)
    if name != "endstone-endweave":
        raise ValueError(f"Not an EndWeave wheel: {check_name}")
    if tags.isdisjoint(sys_tags()):
        raise ValueError(f"Incompatible platform/Python wheel: {check_name}")
    with ZipFile(path, "r") as zf:
        if zf.testzip() is not None:
            raise ValueError(f"Corrupted wheel archive: {check_name}")
    return str(version), check_name


def apply_pending_changes(plugins: Path) -> None:
    """Apply staged wheel install/delete before any native .pyd is imported."""
    meta_path = plugins / PENDING_META
    pending_dir = plugins / PENDING_DIR
    if not meta_path.is_file():
        return
    try:
        meta = json.loads(meta_path.read_text(encoding="utf-8"))
        action = meta.get("action")
        if action == "delete":
            for whl in plugins.glob("endstone_endweave-*.whl"):
                whl.unlink(missing_ok=True)
            local_cache = plugins / ".local"
            if local_cache.exists():
                rmtree(local_cache, ignore_errors=True)
            write_log(4, "Applied pending wheel deletion")
        elif action == "install":
            filename = meta.get("filename", "")
            staged = pending_dir / filename
            if staged.is_file():
                _validate_wheel_file(staged)
                for whl in plugins.glob("endstone_endweave-*.whl"):
                    whl.unlink(missing_ok=True)
                local_cache = plugins / ".local"
                if local_cache.exists():
                    rmtree(local_cache, ignore_errors=True)
                staged.replace(plugins / filename)
                write_log(4, f"Applied pending wheel installation: {filename}")
    except Exception as exc:
        write_log(6, f"Failed to apply pending wheel action: {exc}")
    finally:
        meta_path.unlink(missing_ok=True)
        if pending_dir.exists():
            rmtree(pending_dir, ignore_errors=True)


class PackageManager:
    def __init__(
        self,
        root: Path,
        mc_version: str,
        client_protocol: int,
        installed_wheel: Path | None,
        installed_version: str | None,
    ):
        self.root = root
        self.plugins_dir = root / "plugins"
        self.data_dir = root / "data"
        self.plugins_dir.mkdir(exist_ok=True)
        self.data_dir.mkdir(exist_ok=True)

        self.mc_version = mc_version
        self.client_protocol = client_protocol
        self.installed_wheel = installed_wheel
        self.installed_version = installed_version
        self.supported_protocols = self._collect_protocols()

        self._lock = threading.Lock()
        self.settings = self._load_settings()
        self.releases: list[dict] = []
        self.task = {
            "busy": False,
            "progress": 0.0,
            "message": "status.ready",
            "error": "",
        }
        self._pending = self._read_pending()
        self._latest_version = ""
        self._start_silent_update_check()

    def _is_update_available(self) -> bool:
        if not self._latest_version or not self.installed_version:
            return False
        try:
            return Version(self._latest_version) > Version(self.installed_version)
        except Exception:
            return False

    def _start_silent_update_check(self) -> None:
        thread = threading.Thread(target=self._do_silent_check, daemon=True)
        thread.start()

    def _fetch_compatible_releases(self, timeout: int) -> list[dict]:
        req = urllib.request.Request(
            RELEASES_API,
            headers={
                "Accept": "application/vnd.github+json",
                "User-Agent": "VerSpan",
            },
        )
        with urllib.request.urlopen(req, timeout=timeout, context=_ssl_context()) as resp:
            raw = json.loads(resp.read().decode("utf-8"))

        host_tags = set(sys_tags())
        found: list[dict] = []
        for rel in raw:
            if rel.get("draft") or rel.get("prerelease"):
                continue
            for asset in rel.get("assets", []):
                fname = asset.get("name", "")
                if not fname.startswith("endstone_endweave-") or not fname.endswith(".whl"):
                    continue
                try:
                    pkg_name, ver, _, tags = parse_wheel_filename(fname)
                except Exception:
                    continue
                if pkg_name != "endstone-endweave" or tags.isdisjoint(host_tags):
                    continue
                found.append(
                    {
                        "version": str(ver),
                        "filename": fname,
                        "size": int(asset.get("size", 0)),
                        "url": asset.get("browser_download_url", ""),
                        "published_at": str(rel.get("published_at", ""))[:10],
                        "latest": len(found) == 0,
                    }
                )
                break
        return found

    def _do_silent_check(self) -> None:
        try:
            found = self._fetch_compatible_releases(timeout=8)
            with self._lock:
                if not self.releases:
                    self.releases = found
                if found:
                    self._latest_version = found[0]["version"]
        except Exception:
            # Silent startup check: ignore offline / timeout / rate-limit errors.
            pass

    def _collect_protocols(self) -> list[dict]:
        if self.installed_wheel is None:
            return []
        try:
            from endweave._pipeline import Translator
            from endweave.protocol.version import get_protocols

            out = []
            for pv in get_protocols():
                try:
                    Translator(pv.version, pv.version)
                except ValueError:
                    continue
                out.append({"protocol": int(pv.version), "name": pv.name})
            return out
        except Exception:
            return []

    def _load_settings(self) -> dict:
        cfg = dict(DEFAULT_SETTINGS)
        path = self.data_dir / SETTINGS_FILE
        if path.is_file():
            try:
                loaded = json.loads(path.read_text(encoding="utf-8"))
                if isinstance(loaded, dict):
                    for key in DEFAULT_SETTINGS:
                        if key in loaded:
                            cfg[key] = loaded[key]
            except Exception as exc:
                write_log(5, f"Failed to read {SETTINGS_FILE}: {exc}")
        return cfg

    def _save_settings(self) -> None:
        path = self.data_dir / SETTINGS_FILE
        path.write_text(json.dumps(self.settings, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    def _read_pending(self) -> dict | None:
        meta_path = self.plugins_dir / PENDING_META
        if not meta_path.is_file():
            return None
        try:
            data = json.loads(meta_path.read_text(encoding="utf-8"))
            if isinstance(data, dict) and data.get("action") in ("install", "delete"):
                return data
        except Exception:
            pass
        return None

    def _write_pending(self, data: dict) -> None:
        meta_path = self.plugins_dir / PENDING_META
        meta_path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        self._pending = data

    def get_state_json(self) -> str:
        with self._lock:
            installed = None
            if self.installed_wheel is not None:
                size = self.installed_wheel.stat().st_size if self.installed_wheel.is_file() else 0
                installed = {
                    "version": self.installed_version or "",
                    "filename": self.installed_wheel.name,
                    "size": size,
                    "protocols": self.supported_protocols,
                }
            payload = {
                "mc_version": self.mc_version,
                "client_protocol": self.client_protocol,
                "repo": RELEASES_REPO,
                "plugins_dir": str(self.plugins_dir),
                "installed": installed,
                "pending": self._pending,
                "settings": dict(self.settings),
                "mirror_presets": MIRROR_PRESETS,
                "releases": list(self.releases),
                "task": dict(self.task),
                "latest_version": self._latest_version,
                "update_available": self._is_update_available(),
            }
        return json.dumps(payload, ensure_ascii=False)

    def handle_command(self, cmd: str, arg: str) -> bool:
        if cmd == "refresh":
            return self._start_thread(self._do_refresh)
        if cmd == "download":
            return self._start_thread(lambda: self._do_download(arg))
        if cmd == "import":
            return self._do_import(arg)
        if cmd == "delete":
            return self._do_delete()
        if cmd == "clear_pending":
            return self._do_clear_pending()
        if cmd == "set_settings":
            return self._do_set_settings(arg)
        return False

    def _start_thread(self, target) -> bool:
        with self._lock:
            if self.task["busy"]:
                return False
            self.task["busy"] = True
            self.task["progress"] = 0.0
            self.task["error"] = ""
        thread = threading.Thread(target=target, daemon=True)
        thread.start()
        return True

    def _do_refresh(self) -> None:
        try:
            with self._lock:
                self.task["message"] = "status.refresh"
            found = self._fetch_compatible_releases(timeout=15)

            with self._lock:
                self.releases = found
                if found:
                    self._latest_version = found[0]["version"]
                self.task["busy"] = False
                self.task["progress"] = 1.0
                self.task["message"] = "status.ready"
                self.task["error"] = ""
        except Exception as exc:
            with self._lock:
                self.task["busy"] = False
                self.task["progress"] = 0.0
                self.task["error"] = str(exc)
                self.task["message"] = "error.refresh"
            write_log(5, f"Release refresh failed: {exc}")

    def _do_download(self, version: str) -> None:
        tmp_path: Path | None = None
        try:
            with self._lock:
                match = next((r for r in self.releases if r["version"] == version), None)
                settings = dict(self.settings)
            if match is None:
                with self._lock:
                    self.task.update(busy=False, message="error.version", version=version, error="")
                return

            url = _download_url(match["url"], settings)
            fname = match["filename"]
            pending_dir = self.plugins_dir / PENDING_DIR
            pending_dir.mkdir(exist_ok=True)
            tmp_path = pending_dir / (fname + ".tmp")
            dst_path = pending_dir / fname

            with self._lock:
                self.task.update(message="status.download", version=version)
                self.task["progress"] = 0.0

            req = urllib.request.Request(url, headers={"User-Agent": "VerSpan"})
            with urllib.request.urlopen(req, timeout=30, context=_ssl_context()) as resp:
                total = int(resp.headers.get("Content-Length") or match.get("size") or 0)
                downloaded = 0
                with tmp_path.open("wb") as out:
                    while True:
                        chunk = resp.read(65536)
                        if not chunk:
                            break
                        out.write(chunk)
                        downloaded += len(chunk)
                        if total > 0:
                            with self._lock:
                                self.task["progress"] = min(1.0, downloaded / total)

            with self._lock:
                self.task["message"] = "status.verify"
            _validate_wheel_file(tmp_path, filename=fname)
            for old in pending_dir.iterdir():
                if old != tmp_path:
                    if old.is_dir():
                        rmtree(old, ignore_errors=True)
                    else:
                        old.unlink(missing_ok=True)
            tmp_path.replace(dst_path)

            with self._lock:
                self._write_pending({"action": "install", "version": version, "filename": fname})
                self.task["busy"] = False
                self.task["progress"] = 1.0
                self.task["message"] = "status.downloaded"
                self.task["error"] = ""
            write_log(4, f"Staged downloaded wheel {fname}")
        except Exception as exc:
            with self._lock:
                self.task["busy"] = False
                self.task["progress"] = 0.0
                self.task["error"] = str(exc)
                self.task["message"] = "error.download"
            write_log(6, f"Wheel download failed: {exc}")
        finally:
            if tmp_path is not None:
                tmp_path.unlink(missing_ok=True)

    def _do_import(self, filepath: str) -> bool:
        try:
            src = Path(filepath)
            version, fname = _validate_wheel_file(src)
            pending_dir = self.plugins_dir / PENDING_DIR
            pending_dir.mkdir(exist_ok=True)
            dst = pending_dir / fname
            for old in pending_dir.iterdir():
                if old.resolve() != src.resolve():
                    if old.is_dir():
                        rmtree(old, ignore_errors=True)
                    else:
                        old.unlink(missing_ok=True)
            if src.resolve() != dst.resolve():
                copyfile(src, dst)
            with self._lock:
                self._write_pending({"action": "install", "version": version, "filename": fname})
                self.task["error"] = ""
                self.task["message"] = "status.imported"
            write_log(4, f"Staged imported wheel {fname}")
            return True
        except Exception as exc:
            with self._lock:
                self.task["error"] = str(exc)
                self.task["message"] = "error.import"
            return False

    def _do_delete(self) -> bool:
        with self._lock:
            if self.installed_wheel is None:
                return False
            pending_dir = self.plugins_dir / PENDING_DIR
            if pending_dir.exists():
                rmtree(pending_dir, ignore_errors=True)
            self._write_pending(
                {
                    "action": "delete",
                    "version": self.installed_version or "",
                    "filename": self.installed_wheel.name,
                }
            )
            self.task["error"] = ""
            self.task["message"] = "pending.delete"
        write_log(4, f"Scheduled wheel deletion: {self.installed_wheel.name}")
        return True

    def _do_clear_pending(self) -> bool:
        with self._lock:
            meta_path = self.plugins_dir / PENDING_META
            pending_dir = self.plugins_dir / PENDING_DIR
            meta_path.unlink(missing_ok=True)
            if pending_dir.exists():
                rmtree(pending_dir, ignore_errors=True)
            self._pending = None
            self.task["error"] = ""
            self.task["message"] = "status.undone"
        return True

    def _do_set_settings(self, arg: str) -> bool:
        try:
            patch = json.loads(arg)
            if not isinstance(patch, dict):
                return False
            with self._lock:
                for key, default_val in DEFAULT_SETTINGS.items():
                    if key in patch:
                        if isinstance(default_val, bool):
                            self.settings[key] = bool(patch[key])
                        elif isinstance(default_val, int):
                            self.settings[key] = max(0, int(patch[key]))
                        elif isinstance(default_val, str):
                            self.settings[key] = str(patch[key]).strip()
                self._save_settings()
                self.task["error"] = ""
                self.task["message"] = "status.saved"
            return True
        except Exception as exc:
            with self._lock:
                self.task["message"] = "error.save"
                self.task["error"] = str(exc)
            return False
