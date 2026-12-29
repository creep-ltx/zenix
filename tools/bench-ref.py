#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""user/bench/ref.h from `bench -r` on the machine bench compares with (docs/d136-bench.md 4):
    tools/bench-ref.py SERIAL-LOG "what it was measured on" > user/bench/ref.h"""
import re, sys
v = {}
for l in open(sys.argv[1], errors="replace"):
    m = re.match(r"bench: ([a-z]+\.[a-z0-9-]+) (\d+)\.(\d{3}) (1/s|B/s|ns) ([\d.]+)\s*$", l)
    if m: v[m[1]] = (int(m[2] + m[3]), float(m[5]))
bad = [n for n, (_, s) in v.items() if s > 5]
if len(v) < 35 or bad: sys.exit("bench-ref: %d tests, unsteady: %s" % (len(v), bad))
print("""// SPDX-License-Identifier: GPL-2.0-only
/* what bench compares with when no file is given: a stock A1200, 68EC020 at 14.18 MHz, 2 MB of chip memory and nothing
 * else (thousandths of the unit; without a group: floating point in software, which an FPU is compared with too).
 * Made by tools/bench-ref.py. Measured on: %s. */
#define REF_NAME "a stock A1200"
#define REF_FROM "%s"
static const struct { const char *name; bu64 v; } ref[] = {""" % (sys.argv[2], sys.argv[2]))
for n, (x, _) in v.items():
    if not n.startswith("fpu."): print('    { "%s", %dull },' % (n[5:] if n.startswith("soft.") else n, x))
print("};")
