#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""regs_check.py LOG [RUN [short]]: gregs's lines in LOG (the RUNth run of it, from 1) against tools/tests/zine/gregs.txt, AmigaOS 3.2.1's:
every register AmigaOS keeps (k) must be kept, and one it leaves the answer in (d) must have it (Phoenix takes AllocMem's from a1;
AddHead and Insert give no answer and are left out of that). Prints what is lost; status 1 then, or when lines are missing (D57 29.5)."""
import os
import re
import sys

here = os.path.dirname(os.path.abspath(__file__))
line = re.compile(r"^(.{14}) ([-k0d]{4})$")


def lines(path):
    with open(path, encoding="latin1") as f:
        return [m.groups() for m in (line.match(x.rstrip("\r\n")) for x in f) if m]


want = lines(os.path.join(here, "tests/zine/gregs.txt"))
if len(sys.argv) > 3:  # `gregs short`
    want = want[:[n for n, _ in want].index("WaitTOF       ") + 1]
run = int(sys.argv[2]) if len(sys.argv) > 2 else 1
got = lines(sys.argv[1])[(run - 1) * len(want):run * len(want)]
bad = [g[0] for g, w in zip(got, want) if g[0] != w[0]]
if len(got) != len(want) or bad:
    sys.exit(f"gregs: {len(got)} of {len(want)} lines {bad}")
lost = 0
for (name, w), (_, g) in zip(want, got):
    r = [n for n, a, b in zip(("d0", "d1", "a0", "a1"), w, g) if a == "k" and b != "k" or a == "d" and b != "d" and name.strip() not in ("AddHead", "Insert")]
    if r:
        lost += 1
        print(f"{name.strip()}: not as AmigaOS: {' '.join(r)}")
sys.exit(1 if lost else 0)
