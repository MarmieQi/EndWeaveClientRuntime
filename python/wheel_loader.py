# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

"""Load the one EndWeave distribution supplied by the user."""
from hashlib import file_digest
from importlib import invalidate_caches
from importlib.metadata import Distribution
from pathlib import Path
from shutil import rmtree
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from packaging.tags import sys_tags
from packaging.utils import canonicalize_name, parse_wheel_filename
from packaging.version import Version


def _entry(site, version):
    distributions = list(Distribution.discover(path=[str(site)]))
    if len(distributions) != 1:
        raise ValueError("Expected one EndWeave distribution")
    dist = distributions[0]
    if canonicalize_name(dist.name) != "endstone-endweave" or Version(dist.version) != version:
        raise ValueError("EndWeave wheel metadata does not match filename")
    entries = dist.entry_points.select(group="endstone", name="endweave", value="endweave:EndweavePlugin")
    if len(entries) != 1:
        raise ValueError("Missing or ambiguous EndWeave entry point")
    return next(iter(entries))


def installed(plugins: Path):
    wheels = list(plugins.glob("endstone_endweave-*.whl"))
    if not wheels:
        return None
    if len(wheels) != 1:
        raise ValueError(f"Expected one EndWeave wheel in {plugins}, found {len(wheels)}")
    return wheels[0]


def prepare_wheel(wheel: Path, cache: Path):
    name, version, _, tags = parse_wheel_filename(wheel.name)
    if name != "endstone-endweave" or tags.isdisjoint(sys_tags()):
        raise ValueError(f"Incompatible EndWeave wheel: {wheel.name}")

    site = cache / "site-packages"
    stamp = site / ".wheel_stamp"
    with wheel.open("rb") as stream:
        digest = file_digest(stream, "sha256").hexdigest()
        if stamp.is_file() and stamp.read_text(encoding="ascii") == digest:
            return site, _entry(site, version), "cached"

        cache.mkdir(exist_ok=True)
        with TemporaryDirectory(dir=cache) as tmp:
            stage = Path(tmp) / "site-packages"
            stage.mkdir()
            with ZipFile(stream) as archive:
                for member in archive.infolist():
                    target = (stage / member.filename).resolve()
                    if not target.is_relative_to(stage.resolve()):
                        raise ValueError(f"Invalid wheel path: {member.filename}")
                    archive.extract(member, stage)
                    if member.filename.endswith(".so"):
                        target.chmod(0o500)
            _entry(stage, version)
            (stage / stamp.name).write_text(digest, encoding="ascii")
            if site.exists():
                rmtree(site)
            stage.replace(site)
    invalidate_caches()
    return site, _entry(site, version), "extracted"


def load_endweave(wheel: Path, cache: Path):
    site, entry, state = prepare_wheel(wheel, cache)
    sys.path.append(str(site))
    return entry.load(), entry.dist.version, state
