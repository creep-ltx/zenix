#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/office-host-test.sh's checks (DESIGN D127): office-host-test.py DIR-WITH-THE-BINARY [PART...]"""
import random
import subprocess
import sys
from decimal import (ROUND_CEILING, ROUND_DOWN, ROUND_FLOOR, ROUND_HALF_UP, ROUND_UP, Decimal, getcontext)

T = sys.argv[1]
PARTS = sys.argv[2:]
fails = passes = 0
getcontext().prec = 60
getcontext().Emax = 99999
getcontext().Emin = -99999
random.seed(127)


def check(ok, what):
    global fails, passes
    print(("PASS " if ok else "FAIL ") + what)
    if ok:
        passes += 1
    else:
        fails += 1


def run(mode, text, *args):
    r = subprocess.run([T + "/office", mode, *args], input=text, capture_output=True, text=True, timeout=600)
    if r.returncode or r.stderr:
        check(False, "%s: exit %d %s" % (mode, r.returncode, r.stderr[-1500:]))
    return r.stdout.split("\n")[:-1]


def sig(d, n=18):
    """d rounded to n significant digits, half away from zero"""
    if d == 0:
        return Decimal(0)
    return d.quantize(Decimal(1).scaleb(d.adjusted() - n + 1), ROUND_HALF_UP)


PI = Decimal("3.14159265358979323846264338327950288419716939937510582097494459")


def taylor(x, n0):
    s = t = x if n0 else Decimal(1)
    n = n0
    while abs(t) > Decimal("1e-55"):
        t = -t * x * x / ((n + 1) * (n + 2))
        n += 2
        s += t
    return s


def atan(x):
    k = 0
    while abs(x) > Decimal("0.05"):
        x = x / (1 + (1 + x * x).sqrt())
        k += 1
    s = t = x
    n = 1
    while abs(t) > Decimal("1e-55"):
        t = -t * x * x
        n += 2
        s += t / n
    return s * 2 ** k


def part_dec():
    def rnd():
        nd = random.choice([1, 2, 3, 5, 9, 10, 15, 17, 18])
        m = random.randrange(10 ** (nd - 1), 10 ** nd)
        if random.random() < 0.15:
            m = 10 ** nd - 1
        return Decimal(random.choice([1, -1]) * m).scaleb(random.choice([0, 0, -2, -2, -5, 3, -17, 8, random.randrange(-40, 40)]))
    ops, want = [], []
    for _ in range(6000):
        a, b = rnd(), rnd()
        op = random.choice(["add", "sub", "mul", "div", "cmp"])
        if op == "cmp":
            if random.random() < .3:
                b = a * 1
            w = str((a > b) - (a < b))
        else:
            w = {"add": a + b, "sub": a - b, "mul": a * b, "div": a / b}[op]
        ops.append("%s %s %s" % (op, a, b))
        want.append(w)
    got = run("dec", "\n".join(ops) + "\n")
    bad = []
    for o, w, g in zip(ops, want, got):
        if isinstance(w, str):
            ok = w == g
        elif o[:3] in ("add", "sub"):
            # one addend may be rounded to the other's place first: within one of the 18th digit
            a, b = Decimal(o.split()[1]), Decimal(o.split()[2])
            ok = abs(Decimal(g) - w) <= max(Decimal(1).scaleb(max(a.adjusted(), b.adjusted()) - 17),
                                               Decimal(1).scaleb(w.adjusted() - 17) if w else 0)
        else:
            ok = Decimal(g) == sig(w)
        if not ok:
            bad.append((o, str(w), g))
    check(len(got) == len(ops) and not bad, "dec: 6000 random +, -, *, /, comparisons against Python's decimal %s" % bad[:3])
    ops, want = [], []
    modes = {"round": ROUND_HALF_UP, "down": ROUND_DOWN, "up": ROUND_UP, "floor": ROUND_FLOOR, "ceil": ROUND_CEILING}
    for _ in range(2000):
        a, p = rnd(), random.randrange(-6, 12)
        op = random.choice(list(modes))
        ops.append("%s %s %d" % (op, a, p))
        want.append(sig(a.quantize(Decimal(1).scaleb(-p), modes[op])) if a.adjusted() + p < 58 else a)
    got = run("dec", "\n".join(ops) + "\n")
    bad = [(o, str(w), g) for o, w, g in zip(ops, want, got) if Decimal(g) != w]
    check(not bad, "dec: 2000 roundings, five ways %s" % bad[:3])
    ops, want = [], []
    for _ in range(400):
        x = abs(rnd())
        ops.append("sqrt %s" % x)
        want.append(x.sqrt())
        ops.append("ln %s" % x)
        want.append(x.ln())
        y = Decimal(random.randrange(-10 ** 8, 10 ** 8)).scaleb(-random.randrange(5, 10))
        ops.append("exp %s" % y)
        want.append(y.exp())
        ops.append("atan %s" % y)
        want.append(atan(y))
        ops.append("sin %s" % y)
        r = y % (2 * PI)
        want.append(taylor(r, 1))
        ops.append("cos %s" % y)
        want.append(taylor(r, 0))
        p = abs(y) + Decimal("0.001")
        q = Decimal(random.randrange(-500, 500)).scaleb(-2)
        ops.append("pow %s %s" % (p, q))
        want.append(p ** q)
    got = run("dec", "\n".join(ops) + "\n")
    worst = {}
    for o, w, g in zip(ops, want, got):
        op = o.split()[0]
        if g.startswith("err"):
            worst[op] = (Decimal(9), o, g)
            continue
        e = abs((Decimal(g) - w) / w) if w else abs(Decimal(g))
        if op in ("sin", "cos"):
            e = abs(Decimal(g) - w)
        if op not in worst or e > worst[op][0]:
            worst[op] = (e, o, g)
    for op, (e, o, g) in sorted(worst.items()):
        lim = Decimal("1e-17") if op == "sqrt" else Decimal("6e-16")
        check(e <= lim, "dec: 400 %s, the largest error %.1e (%s)" % (op, e, o))
    for o, w in (("sqrt 144", "12"), ("sqrt 0.0001", "0.01"), ("sqrt 2", "1.41421356237309505"), ("pow 8 0.333333333333333333", "2"),
                 ("pow 1.1 2", "1.21"), ("pow 2 -2", "0.25"), ("pow 0 -1", "err 2"), ("pow -8 0.5", "err 4"),
                 ("div 1 0", "err 2"), ("sin 3.14159265358979324", "0"), ("exp 100000", "err 3"), ("exp -100000", "0"),
                 ("mul 9e9998 9e9", "err 3"), ("add 0.1 0.2", "0.3"), ("sqrt -1", "err 4"), ("ln 0", "err 4"),
                 ("add 999999999999999999 1", "1E18"), ("pow 9 999999", "err 3")):
        g = run("dec", o + "\n")[0]
        check(g == w, "dec: %s = %s (%s)" % (o, w, g))


ALL = {"dec": part_dec}
for name, fn in ALL.items():
    if not PARTS or name in PARTS:
        fn()
print("office-host-test: %d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
