# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

import hashlib
import json
import sys
import tomllib
import zipfile
from pathlib import Path

platform, filename = sys.argv[1:]
package = Path(filename)
lip = tomllib.loads(Path("lip.toml").read_text(encoding="utf-8"))
pins = json.loads(Path("upstream.json").read_bytes())
variant, = (v for v in lip["variants"][""] if v["platform"] == platform and v["side"] == "client")
asset, = variant["assets"]
assert asset["urls"][0].endswith("/" + package.name)
key = {"win-x64": "windows", "android-arm64": "android"}[platform]
with zipfile.ZipFile(package) as archive:
    assert archive.testzip() is None
    manifest = json.loads(archive.read("manifest.json"))
    assert manifest["version"] == lip["version"]
    assert manifest["name"] == lip["info"]["name"]
    assert manifest["entry"] in archive.namelist()
    if platform == "android-arm64":
        assert manifest["minecraft_versions"] == ["1.26.7*", "26.7*"]
    for name in ("LICENSE", "NOTICE", "THIRD_PARTY_NOTICES.md"):
        assert archive.read(name) == Path(name).read_bytes()
    wheel, = (n for n in archive.namelist() if n.endswith(".whl"))
    assert wheel == "plugins/" + pins[f"{key}_wheel"]
    assert hashlib.sha256(archive.read(wheel)).hexdigest() == pins[f"{key}_wheel_sha256"]
    print(package.name, manifest["version"], wheel)
