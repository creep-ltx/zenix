#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""zld's 68k decoder against objdump (DESIGN D74 3.2): for every object named, each function's "names a5" as zld
--a5-list says it and as objdump's disassembly says it (tools/mkzexe.py's rule: "%a5" on a line, or a movem range
over a5). Prints the differences and a count; exit status 1 on any difference.

  tools/a5-compare.py ZLD OBJDUMP FILE.o...
"""
import re
import subprocess
import sys

zld, objdump, files = sys.argv[1], sys.argv[2], sys.argv[3:]
regno = lambda r: 14 if r == "fp" else 15 if r == "sp" else (8 if r[0] == "a" else 0) + int(r[1])
bad = n = yes = 0
for i in range(0, len(files), 200):
    chunk = files[i:i + 200]
    mine = {}
    for line in subprocess.run([zld, "--a5-list"] + chunk, capture_output=True, text=True, check=True).stdout.splitlines():
        f, name, v = line.rsplit(" ", 2)
        mine.setdefault((f, name), []).append(v == "1")
    for f in chunk:
        theirs = {}
        fn = None
        for line in subprocess.run([objdump, "-d", "--no-show-raw-insn", f], capture_output=True, text=True,
                                   check=True).stdout.splitlines():
            if line.endswith(">:"):
                fn = line.split("<", 1)[1][:-2]
                theirs.setdefault(fn, []).append(False)
                continue
            if fn is None or ":" not in line:
                continue
            ranges = re.findall(r"%([ad][0-7]|fp|sp)-%([ad][0-7]|fp|sp)", line)
            if "%a5" in line or any(regno(a) <= 13 <= regno(b) for a, b in ranges):
                theirs[fn][-1] = True
        for name, vs in theirs.items():
            ms = mine.get((f, name))
            n += len(vs)
            yes += sum(vs)
            if ms is None or len(ms) != len(vs) or ms != vs:
                bad += 1
                if bad <= 30:
                    print(f"differs: {f} {name}: objdump {vs}, zld {ms}")
print(f"a5-compare: {n} functions ({yes} with a5), {bad} differ")
sys.exit(1 if bad else 0)
