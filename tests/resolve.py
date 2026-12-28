# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

from pathlib import Path
from struct import unpack_from
import subprocess
import sys

exe = Path("build/tests/resolve/resolve-test.exe")
exe.parent.mkdir(parents=True, exist_ok=True)
subprocess.run(["clang++", "-std=c++20", "-O2", "-I.", "src/resolve/Client.cpp",
                "tests/resolve.cpp", "-o", exe], check=True)

for file in sys.argv[1:]:
    with open(file, "rb") as so:
        header = so.read(64)
        assert header[:6] == b"\x7fELF\x02\x01"
        so.seek(unpack_from("<Q", header, 32)[0])
        args = []
        for i in range(unpack_from("<H", header, 56)[0]):
            kind, flags, offset, addr, _, size, _, _ = unpack_from("<II6Q", so.read(56))
            if kind == 1 and flags == 5:
                args.extend(map(str, (addr, offset, size)))
        run = subprocess.run([exe, file, *args], capture_output=True, text=True)
        if run.stderr:
            print("peer methods:", run.stderr.strip(), file=sys.stderr)
        print(file, run.stdout.strip() or run.stderr.strip())
        run.check_returncode()
