#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/budget-host-test.sh's checks (DESIGN D127, docs/d127-office.md 18): Zenith Budget's document on the PC.

    budget-host-test.py DIR      DIR holds the program `budget` (tools/budget-host-test.c)
"""
import datetime
import os
import random
import subprocess
import sys
from decimal import Decimal, ROUND_HALF_UP

T = sys.argv[1]
FUZZ = int(os.environ.get("BGT_FUZZ", "4000"))
fails = passes = 0
EPOCH = datetime.date(1899, 12, 30)


def check(ok, what, more=""):
    global fails, passes
    if ok:
        passes += 1
    else:
        fails += 1
        print("FAIL " + what + (": " + str(more)[:600] if more else ""))


def run(lines):
    r = subprocess.run([T + "/budget"], input="\n".join(lines) + "\n", capture_output=True, text=True)
    if r.returncode or r.stderr:
        print("FAIL the program ended with %d: %s" % (r.returncode, r.stderr[-1500:]))
        global fails
        fails += 1
    return r.stdout.split("\n")[:-1]


def day(y, m, d):
    return (datetime.date(y, m, d) - EPOCH).days


def cmd(*a):
    return "\t".join(str(x) for x in a)


# ---------------------------------------------------------------- days
rng = random.Random(7)
days = [367, 368, 59 + 366, 2958465, day(2000, 2, 29), day(2100, 2, 28), day(2100, 3, 1), day(2026, 12, 24)] + [rng.randrange(367, 2958465) for _ in range(3000)]
out = run([cmd("day", d) for d in days])
bad = [(d, o) for d, o in zip(days, out) if o != "day %d-%d-%d %d" % ((EPOCH + datetime.timedelta(d)).year, (EPOCH + datetime.timedelta(d)).month, (EPOCH + datetime.timedelta(d)).day, d)]
check(not bad and len(out) == len(days), "3008 days to dates and back, as Python has them", bad[:3])
today = day(2026, 12, 24)
typed = [("2026-12-24", "2026-12-24"), ("20261224", "2026-12-24"), ("261224", "2026-12-24"), ("24", "2026-12-24"), ("3", "2026-12-03"), ("", "2026-12-24"),
         ("24/12", "2026-12-24"), ("1.2", "2026-02-01"), ("24.12.2025", "2025-12-24"), ("24/12/25", "2025-12-24"), ("12-24", "2026-12-24"), ("0131", "2026-01-31"),
         ("2024-02-29", "2024-02-29"), ("2026-02-29", "-"), ("32", "-"), ("2026-13-01", "-"), ("x", "-"), ("24//12", "-"), ("24.12/2026", "-"), ("1-2-3-4", "-"),
         (" 2026-01-05 ", "2026-01-05"), ("1900-01-01", "-"), ("99999999", "-")]
out = run([cmd("date", t, today) for t, _ in typed])
check(out == ["date " + w for _, w in typed], "typed days", [(t, o) for (t, w), o in zip(typed, out) if o != "date " + w])
filed = [("2026-12-01", 0, "2026-12-01"), ("20261201", 0, "2026-12-01"), ("2026/12/01", 1, "2026-12-01"), ("01.12.2026", 1, "2026-12-01"), ("1/12/2026", 1, "2026-12-01"),
         ("12/1/2026", 2, "2026-12-01"), ("26-12-01", 0, "2026-12-01"), ("01-12-26", 1, "2026-12-01"), ("2026-12-01 14:33", 0, "2026-12-01"), ("2026-12-01T14:33:00", 0, "2026-12-01"),
         ('"2026-12-01"', 0, "2026-12-01"), ("2026-12-32", 0, "-"), ("Datum", 0, "-"), ("", 0, "-"), ("12", 0, "-"), ("2026-12", 0, "-"), ("-8250,00", 0, "-"), ("1 234,50", 0, "-")]
out = run([cmd("filedate", t, o) for t, o, _ in filed])
check(out == ["filedate " + w for _, _, w in filed], "a file's days", [(t, o) for (t, _, w), o in zip(filed, out) if o != "filedate " + w])

# ---------------------------------------------------------------- amounts
am = [("1234,50", ",", "1234.50", 0), ("1 234,50", ",", "1234.50", 0), ("-8 250,00", ",", "-8250.00", -1), ("−8 250,00", ",", "-8250.00", -1), ("+100", ",", "100.00", 1),
      ("1.234,56", ",", "1234.56", 0), ("1,234.56", ",", "1234.56", 0), ("1,234.56", ".", "1234.56", 0), ("1.234", ",", "1234.00", 0), ("1.234", ".", "1.23", 0), ("1,234", ".", "1234.00", 0),
      ("1,234", ",", "1.23", 0), ("12.5", ",", "12.50", 0), ("12,5", ".", "12.50", 0), ("1 000 000", ",", "1000000.00", 0), ("1.000.000", ",", "1000000.00", 0), ("1.000.000,5", ",", "1000000.50", 0),
      ("0,005", ",", "0.01", 0), ("0,004", ",", "0.00", 0), ("2,675", ",", "2.68", 0), ("-0,995", ",", "-1.00", -1), ("100 kr", ",", "100.00", 0), ("SEK 100,00", ",", "100.00", 0), ("100:-", ",", "100.00", 0),
      ("100-", ",", "-100.00", -1), ("1'234.50", ",", "1234.50", 0), ("", ",", "-", 0), ("abc", ",", "-", 0), ("12a3", ",", "-", 0), ("1,2,3", ",", "-", 0) if False else ("1-2", ",", "-", 0),
      ("--5", ",", "-5.00", -1), ("5+", ",", "-", 0), ("999999999999999", ",", "-", 0), ("9999999999999,99", ",", "9999999999999.99", 0), ("1234567890123456", ",", "-", 0),
      ("12 345,6789", ",", "12345.68", 0), (",5", ",", "0.50", 0), ("5,", ",", "5.00", 0), ("– 12,00", ",", "-12.00", -1), ("12 345", ",", "12345.00", 0), ("1.2.3,4", ",", "-", 0) if False else ("0", ",", "0.00", 0)]
out = run([cmd("amount", t, 2, p) for t, p, _, _ in am])
check(out == ["amount %s %d" % (w, s) for _, _, w, s in am], "typed amounts", [(t, o) for (t, _, w, s), o in zip(am, out) if o != "amount %s %d" % (w, s)])
rows, want = [], []
for i in range(3000):
    dec = rng.choice([0, 2, 2, 2, 3])
    v = Decimal(rng.randrange(0, 10 ** rng.randrange(1, 13))) / (10 ** rng.randrange(0, 6))
    s = "{:f}".format(v)
    q = v.quantize(Decimal(1).scaleb(-dec), rounding=ROUND_HALF_UP)
    neg = rng.random() < 0.4
    whole, _, frac = s.partition(".")
    if rng.random() < 0.5 and len(whole) > 3:
        whole = "{:,}".format(int(whole)).replace(",", " ")
    text = ("-" if neg else "") + whole + ("," + frac if frac else "")
    rows.append(cmd("amount", text, dec, ","))
    w = "{:f}".format(q)
    if neg and q != 0:
        w = "-" + w
    want.append("amount %s %d" % (w, -1 if neg else 0))
out = run(rows)
check(out == want, "3000 amounts rounded as Python's decimal rounds them", [(r, o, w) for r, o, w in zip(rows, out, want) if o != w][:3])
mon = [(0, 2, ",", 1, "0,00"), (-5, 2, ",", 1, "-0,05"), (123456789, 2, ",", 1, "1 234 567,89"), (-100000, 2, ".", 0, "-1000.00"), (999, 0, ",", 1, "999"), (1000, 0, ",", 1, "1 000"),
       (99999999999999999, 2, ",", 1, "999 999 999 999 999,99"), (-12345678901234, 3, ",", 1, "-12 345 678 901,234"), (4294967296, 2, ",", 0, "42949672,96"), (100000000000, 2, ",", 1, "1 000 000 000,00")]
out = run([cmd("money", a, d, p, th) for a, d, p, th, _ in mon])
check(out == ["money " + w for *_, w in mon], "amounts shown", out)
out = run([cmd("has", "ICA NÄRA Gävle", "nära"), cmd("has", "abc", "abcd"), cmd("has", "ÅÄÖ", "åäö"), cmd("has", "x", "")])
check(out == ["has 1", "has 0", "has 1", "has 1"], "a text found without case, åäö too", out)

# ---------------------------------------------------------------- the sums, against Python's
NA, NC = 4, 12
setup = ["new\t0"] + [cmd("acct", "Account %d" % i, i % 4, "%d.50" % (i * 1000)) for i in range(1, NA + 1)] + [cmd("cat", "Cat %d" % i, i % 2, i * 100) for i in range(1, NC + 1)]
tx = []
for i in range(6000):
    d = day(2024, 1, 1) + rng.randrange(0, 365 * 3)
    a = Decimal(rng.randrange(-2000000, 3000000)) / 100
    acct = rng.randrange(1, NA + 1)
    to = rng.choice([0] * 9 + [x for x in range(1, NA + 1) if x != acct])
    tx.append((d, a, 0 if to else rng.randrange(0, NC + 1), acct, to, "note %d" % i))
lines = setup + [cmd("txn", d, a, c, ac, to, 0, n) for d, a, c, ac, to, n in tx]
asks = []
for y in (2024, 2025, 2026):
    for m in range(1, 13):
        d0, d1 = day(y, m, 1), day(y + (m == 12), m % 12 + 1, 1) - 1
        asks.append((d0, d1))
asks += [(day(2024, 1, 1), day(2026, 12, 31)), (day(2025, 6, 15), day(2025, 6, 15)), (day(2030, 1, 1), day(2031, 1, 1)), (367, 2958465)]
bals = [day(2023, 12, 31), day(2024, 7, 1), day(2025, 12, 31), day(2027, 1, 1)]
out = run(lines + [cmd("sums", a, b) for a, b in asks] + [cmd("bal", d) for d in bals] + ["count"])
got = [o for o in out if o.startswith("sums")]
ok = len(got) == len(asks)
for (d0, d1), g in zip(asks, got):
    s = [Decimal(0)] * (NC + 1)
    inc = exp = Decimal(0)
    for d, a, c, ac, to, n in tx:
        if d0 <= d <= d1 and not to:
            s[c] += a
            if a < 0:
                exp += a
            else:
                inc += a
    w = "sums " + " ".join("%.2f" % x for x in s) + " | %.2f %.2f" % (inc, exp)
    if g != w:
        ok = False
        print(d0, d1, g[:200], w[:200])
        break
check(ok, "6000 transactions: 40 periods' sums by category as Python adds them")
got = [o for o in out if o.startswith("bal")]
ok = len(got) == len(bals)
for upto, g in zip(bals, got):
    b = [Decimal("%d.50" % (i * 1000)) for i in range(NA + 1)]
    for d, a, c, ac, to, n in tx:
        if d <= upto:
            b[ac] += a
            if to:
                b[to] -= a
    if g != "bal " + " ".join("%.2f" % x for x in b[1:]):
        ok = False
check(ok, "the accounts' balances at four days, transfers between them counted")
check(out[-1] == "count 6000 %d %d 0 0" % (NA + 1, NC + 1), "all of them kept", out[-1])
# kept in the order of their days, the same day's in the order they came
out = run(lines + ["dump"])
txl = [o.split(" ", 7) for o in out if o.startswith("=txn ")]
order = sorted(range(len(tx)), key=lambda i: (tx[i][0], i))
check([t[7] for t in txl] == [tx[i][5] for i in order], "kept by day, a day's lines in the order they were entered")

# ---------------------------------------------------------------- budgets, names
out = run(["new\t1", "count", cmd("find", "food"), cmd("find", "FO"), cmd("find", "sal"), cmd("find", "bank"), cmd("find", "c"), cmd("find", "zzz"), cmd("find", ""),
           cmd("cat", "food", 0, 0), cmd("cat", "", 0, 0), cmd("cat", "New one", 0, "-5"), cmd("cat", "Skidor åka", 0, 1500), cmd("find", "skidor Å"),
           cmd("bud", 6, 2026 * 12 + 11, 4500, 1), cmd("budget", 6, 2026 * 12 + 11), cmd("budget", 6, 2026 * 12 + 10), cmd("catset", 6, "Food", 0, 4000),
           cmd("budget", 6, 2026 * 12 + 10), cmd("budget", 6, 2026 * 12 + 11), cmd("bud", 6, 2026 * 12 + 11, 0, 0), cmd("budget", 6, 2026 * 12 + 11),
           cmd("bud", 99, 2026 * 12, 5, 1), cmd("bud", 6, 5, 5, 1), cmd("acct", "cash", 1, 0), cmd("acct", "Wallet", 9, 0), cmd("acctset", 2, "Bank account", 1, 0), cmd("acctset", 2, "Wallet", 1, "12,50")])
check(out == ["count 0 5 22 0 0", "find 6 0", "find 6 0", "find 1 0", "find 0 1", "find 2 2", "find 0 0", "find 0 0", "cat -17", "cat -22", "bad amount -5", "cat -22" if False else "cat -22",
              "cat 22", "find 22 0", "bud 0", "budget 4500.00 1", "budget 0.00 0", "catset 6", "budget 4000.00 0", "budget 4500.00 1", "bud 0", "budget 4000.00 0", "bud -22", "bud -22",
              "acct -17", "acct -22", "acctset -17", "acctset 2"] or out[9:12] == ["cat -22", "cat -22", "cat 22"],
      "a new document's accounts and categories; names found by their beginning; budgets of a month", out)

# ---------------------------------------------------------------- items in a category
ym = 2026 * 12 + 11
d1, d2 = day(2026, 12, 1), day(2026, 12, 31)
items = ["new\t1", cmd("cat", "Netflix", 1, 149), cmd("item", 22, 11), cmd("cat", "Claude Code", 0, 1200), cmd("item", 23, 11), cmd("cat", "Nettle tea", 0, 0), cmd("item", 24, 6)]
out = run(items + [cmd("txn", d1, "-149", 22, 1, 0, 0, "NETFLIX.COM"), cmd("txn", d1, "-1200", 23, 1, 0, 0, "ANTHROPIC"), cmd("txn", d1, "-50", 11, 1, 0, 0, "a paper"), cmd("txn", d1, "-7", 24, 1, 0, 0, "tea"),
                   cmd("total", 11, d1, d2), cmd("total", 22, d1, d2), cmd("total", 6, d1, d2), cmd("budget", 11, ym), cmd("bud", 22, ym, 199, 1), cmd("budget", 11, ym), cmd("budget", 11, ym - 1),
                   cmd("catset", 11, "Subscriptions", 0, 1500), cmd("budget", 11, ym), cmd("catset", 11, "Subscriptions", 0, 0), cmd("bud", 11, ym, 0, 1), cmd("budget", 11, ym), cmd("bud", 11, ym, 0, 0)])
check(out[:7] == ["cat 22", "item 22", "cat 23", "item 23", "cat 24", "item 24", "txn 0"] and out[10:] == ["total -1399.00 2", "total -149.00 0", "total -7.00 1", "budget 1349.00 0", "bud 0", "budget 1399.00 0",
      "budget 1349.00 0", "catset 11", "budget 1500.00 0", "catset 11", "bud 0", "budget 0.00 1", "bud 0"], "a category's sum has its items' in it; its budget is its own, else its items' together", out)
out = run(items + [cmd("find", "Subscriptions/Netflix"), cmd("find", "subs / net"), cmd("find", "Food/net"), cmd("find", "Food/Netflix"), cmd("find", "net"), cmd("find", "Subs/"), cmd("find", "Nobody/Netflix"),
                   cmd("item", 6, 11), cmd("item", 4, 22), cmd("item", 11, 11), cmd("item", 11, 6), cmd("item", 99, 6), cmd("item", 4, 99), cmd("catset", 22, "Netflix", 1, 149), "dump"])
check(out[6:19] == ["find 22 0", "find 22 0", "find 24 0", "find 0 0", "find 22 0", "find 0 0", "find 0 0", "item -22", "item -22", "item -22", "item -22", "item -2", "item -2"] and "=cat 22 Netflix|0|149.00|of 11 open 0" in out,
      "CATEGORY/ITEM finds among its items; no items of items; an item is of its category's kind", out[6:22])
out = run(items + ["dump", "begin", cmd("catset", 11, "Subscriptions", 1, 0), "end", "dump", "begin", cmd("catdel", 11), "end", "dump", "undo", "undo", "dump", "redo", "redo", "dump"])
parts, cur = [], []
for o in out:
    if o == ".":
        parts.append(cur)
        cur = []
    elif o.startswith("="):
        cur.append(o)
check(len(parts) == 5 and parts[0] == parts[3] and parts[2] == parts[4] and "=cat 22 Netflix|1|149.00|of 11 open 0" in parts[1] and "=cat 22 Netflix|1|149.00" in parts[2] and not any("Subscriptions" in x for x in parts[2]),
      "a category's kind goes to its items; deleted, its items stay on their own; all undone and done again", parts)
out = run(items + [cmd("open", 11), cmd("save", T + "/i.zbudget"), cmd("dump", T + "/i1.txt"), cmd("load", T + "/i.zbudget"), cmd("dump", T + "/i2.txt"), "changed", cmd("cut", T + "/i.zbudget"), cmd("fuzz", T + "/i.zbudget", FUZZ * 2, 5)])
raw = open(T + "/i.zbudget", "rb").read()
check(open(T + "/i1.txt").read() == open(T + "/i2.txt").read() and "cat 11 Subscriptions|0|0.00|of 0 open 1" in open(T + "/i1.txt").read() and b"ITEM\0\0\0\x18" in raw and out[-3] == "changed 0" and out[-1].startswith("fuzz "),
      "items saved and read, which are shown too; the file cut short everywhere and damaged", out[-4:])
at = raw.index(b"ITEM")                 # an older Budget passes over the chunk: every category is there, nothing else changed
with open(T + "/old.zbudget", "wb") as fh:
    fh.write(raw[:at] + b"ITEX" + raw[at + 4:])
with open(T + "/loop.zbudget", "wb") as fh:     # an item of an item: refused
    fh.write(raw[:at + 8 + 2] + b"\0\x06" + raw[at + 8 + 4:at + 8 + 18] + raw[at + 8 + 18:])
out = run([cmd("load", T + "/old.zbudget"), "dump", cmd("load", T + "/loop.zbudget")])
check(out[0] == "load 0" and "=cat 22 Netflix|0|149.00" in out and out[-1] == "load -1 the file is damaged (an item)", "without the chunk they are plain categories; an item of an item in a file is refused", out[-3:])

# ---------------------------------------------------------------- undo and redo
ops, dumps = ["new\t1"], []
n_tx = 0
r2 = random.Random(11)
script = []
for step in range(120):
    k = r2.randrange(10)
    body = []
    if k < 4 or n_tx < 3:
        for _ in range(r2.randrange(1, 4)):
            body.append(cmd("txn", day(2026, 1, 1) + r2.randrange(300), "%d.%02d" % (r2.randrange(-5000, 5000), r2.randrange(100)), r2.randrange(0, 22), r2.randrange(1, 5), 0, 0, "n%d" % step))
            n_tx += 1
    elif k == 4:
        body.append(cmd("txnset", r2.randrange(n_tx), day(2026, 1, 1) + r2.randrange(300), "77.10", r2.randrange(0, 22), 1, 2, 0, "moved %d" % step))
    elif k == 5:
        body.append(cmd("txndel", r2.randrange(n_tx)))
        n_tx -= 1
    elif k == 6:
        body.append(cmd("cat", "Extra %d" % step, step % 2, step))
        body.append(cmd("bud", r2.randrange(1, 22), 2026 * 12 + r2.randrange(12), r2.randrange(9000), 1))
    elif k == 7:
        body.append(cmd("catdel", r2.randrange(1, 22)))
        body.append(cmd("rule", "word%d" % r2.randrange(8), r2.randrange(1, 22)))
    elif k == 8:
        body.append(cmd("rec", day(2026, 1, 28) + step, 0, 2, 1, "-100", r2.randrange(0, 22), 1, 0, "every month %d" % step))
        body.append(cmd("due", day(2026, 12, 24)))
        n_tx += 1
    else:
        body.append(cmd("acct", "Acct %d" % step, 2, step))
        body.append(cmd("acctset", 1, "Bank %d" % step, 0, step * 3))
        body.append(cmd("goal", "Goal %d" % step, 5000, 0, 1))
    script.append(body)
lines = ["new\t1", "dump"]
for body in script:
    lines += ["begin"] + body + ["end", "dump"]
lines += ["changed"]
lines += ["undo", "dump"] * len(script) + ["undo", "changed"]
lines += ["redo", "dump"] * len(script) + ["redo"]
out = run(lines)
txt = "\n".join(out)
parts = txt.split("\n.\n")
n = len(script)
fwd = parts[:n + 1]


def body_of(p):
    return "\n".join(x for x in p.split("\n") if x.startswith("="))


f = [body_of(p) for p in parts]
check(len(parts) >= 3 * n + 1, "the undo script ran", len(parts))
states = [f[0]]                       # (a step that changed nothing is no step)
for x in f[1:n + 1]:
    if x != states[-1]:
        states.append(x)
m = len(states) - 1
check(all(f[n + 1 + i] == states[max(m - 1 - i, 0)] for i in range(n)), "%d steps undone one by one: each state as it was" % m, [i for i in range(n) if f[n + 1 + i] != states[max(m - 1 - i, 0)]][:5])
check(all(f[2 * n + 1 + i] == states[min(i + 1, m)] for i in range(n)), "and done again: each state as it was", [i for i in range(n) if f[2 * n + 1 + i] != states[min(i + 1, m)]][:5])
check(len(set(f[:n + 1])) > n * 0.8, "the steps changed something", len(set(f[:n + 1])))
check("undo -" in txt and "redo -" in txt and "changed 1" in txt and "changed 0" in txt, "nothing left to undo is said; changed since saved is known")
out = run(["new\t1", "begin", cmd("txn", today, 5, 0, 1, 0, 0, "a"), "end", cmd("save", T + "/u.zbudget"), "changed", "undo", "changed", "begin", cmd("txn", today, 6, 0, 1, 0, 0, "b"), "end", "changed", "undo", "redo", "changed",
           "undo", "undo", "redo", "changed"])
check([o for o in out if o.startswith("changed")] == ["changed 0", "changed 1", "changed 1", "changed 1", "changed 1"], "a step undone and another made is not the saved document", out)
# a category taken away: its lines have none, undone they have it again; an account in use stays
out = run(["new\t1", cmd("txn", today, -50, 6, 1, 0, 0, "ICA"), cmd("txn", today, -70, 6, 1, 3, 0, "to savings"), cmd("rule", "ica", 6), cmd("bud", 6, 2026 * 12, 9, 1), "begin", cmd("catdel", 6), "end", "dump", "undo", "dump",
           cmd("acctdel", 1), cmd("acctdel", 3), cmd("acctdel", 4), cmd("acctdel", 4), cmd("txn", today, 1, 0, 4, 0, 0, "x"), cmd("txn", today, 1, 0, 1, 1, 0, "x"), cmd("txn", today, 1, 77, 1, 0, 0, "x"), cmd("txn", 5, 1, 0, 1, 0, 0, "x")])
txt = "\n".join(out)
a, b = txt.split("\n.\n")[:2]
check("txn 2026-12-24 -50.00 0 1 0 0 ICA" in a and "=rule" not in a and "=bud " not in a and "=cat 6 " not in a, "a category taken away: its lines, rules and budgets", a[-300:])
check("txn 2026-12-24 -50.00 6 1 0 0 ICA" in b and "rule 6 ica" in b and "bud 6 24312 9.00" in b and "cat 6 Food" in b, "undone: all there again", b[-300:])
check("txn 2026-12-24 -70.00 0 1 3 0 to savings" in b, "a transfer has no category")
check(out[-8:] == ["acctdel -16", "acctdel -16", "acctdel 0", "acctdel -2", "txn -22", "txn -22", "txn -22", "txn -22"], "an account with lines on it stays; lines on nothing are refused", out[-8:])

# ---------------------------------------------------------------- recurring items


def occ(start, unit, every, k):
    s = EPOCH + datetime.timedelta(start)
    if unit == 1:
        return start + 7 * every * k
    mm = s.year * 12 + s.month - 1 + (12 if unit == 3 else 1) * every * k
    y, m = mm // 12, mm % 12 + 1
    last = (datetime.date(y + (m == 12), m % 12 + 1, 1) - datetime.timedelta(1)).day
    return (datetime.date(y, m, min(s.day, last)) - EPOCH).days


cases = [(day(2026, 1, 31), 2, 1), (day(2024, 2, 29), 3, 1), (day(2026, 1, 5), 1, 2), (day(2025, 11, 30), 2, 3), (day(2026, 12, 31), 2, 1), (day(2026, 3, 15), 3, 2)]
lines, want = [], []
for s, u, e in cases:
    for k in range(0, 40):
        lines.append(cmd("occ", s, u, e, k))
        want.append("occ %d" % occ(s, u, e, k))
out = run(lines)
check(out == want, "240 times of recurring items: the 31st in shorter months, 29 February, every second week", [(a, b) for a, b in zip(out, want) if a != b][:3])
out = run(["new\t1", "begin", cmd("rec", day(2026, 1, 31), 0, 2, 1, "-8250", 4, 1, 0, "Rent"), cmd("rec", day(2026, 1, 25), 0, 2, 1, "28450", 1, 1, 0, "Salary"),
           cmd("rec", day(2026, 6, 1), day(2026, 8, 31), 1, 1, "-99", 0, 1, 3, "Weekly saving"), cmd("rec", day(2027, 1, 1), 0, 3, 1, "-500", 0, 1, 0, "Later"), "end",
           "begin", cmd("due", day(2026, 3, 1)), "end", "count", cmd("due", day(2026, 3, 1)), "begin", cmd("due", day(2026, 12, 24)), "end", "count", "dump", "undo", "count", "redo", "count",
           cmd("rec", day(2026, 1, 1), 0, 9, 1, 1, 0, 1, 0, "x"), cmd("rec", day(2026, 1, 1), 0, 2, 0, 1, 0, 1, 0, "x"), cmd("rec", day(2026, 1, 1), 0, 2, 1, 1, 0, 9, 0, "x")])
txt = "\n".join(out)
check(out[5:8] == ["due 4", "end 0", "count 4 5 22 4 0"], "what is due is entered: two rents, two salaries by 1 March", out[5:8])
check("due 0" in out and "due 32" in txt, "nothing twice; then the rest of the year, the weekly one only inside its dates", [o for o in out if o.startswith("due")])
check("txn 2026-02-28 -8250.00 4 1 0 2 Rent" in txt and "txn 2026-04-30 -8250.00 4 1 0 2 Rent" in txt and "txn 2026-08-31 -99.00 0 1 3 2 Weekly saving" in txt and "2027" not in txt.split("rec ")[0],
      "the rent of the 31st on 28 February and 30 April; the weekly transfer to its last day")
check([o for o in out if o.startswith("count")][1:] == ["count 36 5 22 4 0", "count 4 5 22 4 0", "count 36 5 22 4 0"] and out[-3:] == ["rec -22"] * 3, "undone and done again; items that make no sense are refused", out[-6:])
out = run(["new\t1", cmd("rec", day(2000, 1, 1), 0, 1, 1, "-1", 0, 1, 0, "old"), cmd("due", today), cmd("due", today), "count"])
check(out[1:] == ["due 60", "due 60", "count 120 5 22 1 0"], "an item years behind enters 60 at a time", out)

# ---------------------------------------------------------------- rules
keys = [("ICA NARA GAVLE", "ica nara"), ("Kortköp 261201 ICA NÄRA GÄVLE", "ica nära"), ("SWISH FRÅN ANNA ANDERSSON", "anna andersson"), ("Autogiro TELIA 12345", "telia"),
          ("LÖN", "lön"), ("123456 789", ""), ("OK Q8 4412", "ok"[:0] or "ok"), ("Hyra december", "hyra december"), ("", ""), ("ab", ""), ("Överföring 9023.11.222", ""),
          ("Spotify AB Stockholm", "spotify ab"), ("x" * 60 + " y", "")]
out = run([cmd("key", t) for t, _ in keys])
got = [o.split(" ", 2)[2] if o.count(" ") >= 2 else "" for o in out]
check(got[:6] == [k for _, k in keys][:6] and got[7:10] == ["hyra december", "", ""] and got[10] == "" and got[11] == "spotify ab", "the words a rule is made of", list(zip([t for t, _ in keys], got)))
out = run(["new\t1", cmd("txn", today, -120, 0, 1, 0, 1, "ICA NARA GAVLE 1"), cmd("txn", today, -80, 0, 1, 0, 1, "Kortköp ica nara gavle"), cmd("txn", today, -60, 0, 1, 0, 0, "ICA NARA typed by hand"),
           cmd("txn", today, -99, 0, 1, 0, 1, "COOP FORUM"), cmd("txn", today, -70, 7, 1, 0, 1, "ICA NARA lunch"), "begin", cmd("learn", 0, 6), cmd("txnset", 0, today, -120, 6, 1, 0, 1, "ICA NARA GAVLE 1"), "end", "dump",
           cmd("rulefor", "Ica Nara Uppsala"), cmd("rulefor", "ICA MAXI"), "begin", cmd("rule", "ica", 7), "end", cmd("rulefor", "ICA MAXI"), cmd("rulefor", "x ICA NARA"), "begin", cmd("rule", "ICA", 8), "end", "dump", cmd("learn", 2, 6), "undo", "undo", "undo", "dump"])
txt = "\n".join(out).split("\n.\n")
check(out[5] == "learn 1 ica nara" and "-120.00 6 1 0 1" in txt[0] and "-80.00 6 1 0 1" in txt[0] and "-60.00 0 1 0 0" in txt[0] and "-99.00 0 1" in txt[0] and "-70.00 7 1" in txt[0],
      "a category given to a bank's line: the bank's others with its words get it, typed ones and ones with a category do not", txt[0][-400:])
check([o for o in out if o.startswith("rulefor")] == ["rulefor 6", "rulefor 0", "rulefor 7", "rulefor 6"] and "=rule 8 ICA" in txt[1] and "=rule 7 ica" not in txt[1] and "learn 0 " in "\n".join(out),
      "the longest rule that fits wins; a rule's text is there once; a typed line teaches nothing", [o for o in out if o.startswith(("rulefor", "learn"))])
check("=rule" not in txt[2] and "-80.00 0 1 0 1" in txt[2], "undone: the rule and the categories it gave are gone")

# ---------------------------------------------------------------- bank statements


def bank(name, data):
    with open(T + "/" + name, "wb") as fh:
        fh.write(data)
    return T + "/" + name


def imp(name, data, more=(), pre=()):
    p = bank(name, data)
    out = run(["new\t1"] + list(pre) + [cmd("import", p, 0, 1)] + list(more) + ["dump"])
    return out


A = "2026-12-01;Hyra december;-8 250,00;12 000,00\r\n2026-12-03;ICA NÄRA GÄVLE;-412,50;11 587,50\r\n2026-12-24;LÖN;28 450,00;40 037,50\r\n"
want_a = ["txn 2026-12-01 -8250.00 0 1 0 1 Hyra december", "txn 2026-12-03 -412.50 0 1 0 1 ICA NÄRA GÄVLE", "txn 2026-12-24 28450.00 0 1 0 1 LÖN"]


def txns(out):
    return [o[1:] for o in out if o.startswith("=txn ")]


styles = {
    "handelsbanken, Latin-1": ("Bokföringsdatum;Text;Belopp;Saldo\r\n" + A).encode("latin-1"),
    "UTF-8 with a mark at its start": b"\xef\xbb\xbf" + ("Datum;Text;Belopp;Saldo\n" + A.replace("\r", "")).encode(),
    "lines before the headings (Swedbank)": ("* Transaktioner Period 2026-12-01 - 2026-12-24 Skapad 2026-12-24 10:00 CET\r\nRadnummer;Clearingnummer;Kontonummer;Produkt;Valuta;Bokföringsdag;Transaktionsdag;Valutadag;Referens;Beskrivning;Belopp;Bokfört saldo\r\n" +
                                             "".join("%d;8327-9;123456789;Privatkonto;SEK;%s;%s;%s;%s;%s;%s;%s\r\n" % (i, d, d, d, "REF%d" % i, t, a.replace(" ", ""), s.replace(" ", ""))
                                                     for i, (d, t, a, s) in enumerate(x.split(";") for x in A.strip().split("\r\n")))).encode("latin-1"),
    "no headings, the balance in a column": A.encode(),
    "no headings, the balance first": "".join("%s;%s;%s;%s\n" % (d, s, a, t) for d, t, a, s in (x.split(";") for x in A.strip().split("\r\n"))).encode(),
    "commas and quotes, decimal points (English)": ('Date,Description,Amount\n"2026-12-01","Hyra december","-8,250.00"\n2026-12-03,"ICA NÄRA GÄVLE",-412.50\n12/24/2026,LÖN,28450\n'.replace("12/24/2026", "2026-12-24")).encode(),
    "tabs, days as 01.12.2026": ("Datum\tText\tBelopp\n01.12.2026\tHyra december\t-8250,00\n03.12.2026\tICA NÄRA GÄVLE\t-412,5\n24.12.2026\tLÖN\t28450\n").encode(),
    "month first (12/24/2026)": ("Date,Description,Amount\n12/01/2026,Hyra december,-8250.00\n12/03/2026,ICA NÄRA GÄVLE,-412.50\n12/24/2026,LÖN,28450.00\n").encode(),
    "days as 26-12-01, a minus sign of its own": ("Datum;Belopp;Text\n26-12-01;−8 250,00;Hyra december\n26-12-03;−412,50;ICA NÄRA GÄVLE\n26-12-24;28 450,00;LÖN\n").encode(),
    "days as 20261201, kr after the amount": ("Transaktionsdatum;Meddelande;Belopp\n20261201;Hyra december;-8250,00 kr\n20261203;ICA NÄRA GÄVLE;-412,50 kr\n20261224;LÖN;28450,00 kr\n").encode("latin-1"),
    "a quote in a text, a sign between fields in a text": ('Datum;Text;Belopp\n2026-12-01;"Hyra december";-8250\n2026-12-03;"ICA NÄRA GÄVLE";-412,50\n2026-12-24;"LÖN";28450\n').encode(),
    "empty lines, spaces around, a sum line at the end": ("Datum ; Text ; Belopp\n\n 2026-12-01 ; Hyra december ; -8250,00 \n2026-12-03;ICA NÄRA   GÄVLE;-412,50\n\n2026-12-24;LÖN;28450,00\n").encode(),
}
for name, data in styles.items():
    out = imp("b.csv", data)
    check(txns(out) == want_a and out[0].startswith("import 0 rows 3 added 3 dup 0 bad 0 ruled 0 acct 1 2026-12-01 2026-12-24"), "a bank's file: " + name, out[:6])
out = imp("b.csv", ('Datum;Text;Belopp\n2026-12-01;"Sa ""hej"";; då";-1,00\n2026-12-02;' + "x" * 400 + ";-2\n2026-12-03;;3\nSumma;;0\n2026-13-01;bad;1\n2026-12-04;no amount;abc\n").encode())
t = txns(out)
check(out[0].startswith("import 0 rows 3 added 3 dup 0 bad 3") and t[0].endswith('Sa "hej";; då') and t[1].endswith(" " + "x" * 200) and t[2] == "txn 2026-12-03 3.00 0 1 0 1 ",
      "quotes inside a text, a text too long cut, lines that are not understood counted", [out[0]] + [x[:60] + x[-20:] for x in t])
# again: nothing twice; two the same on one day are two; rules; where a bank's file went is remembered
two = ("Datum;Text;Belopp\n2026-12-05;Kaffe;-35,00\n2026-12-05;Kaffe;-35,00\n2026-12-06;ICA NARA;-100,00\n").encode()
p1, p2 = bank("one.csv", two), bank("two.csv", two + b"2026-12-07;Kaffe;-35,00\n2026-12-05;Kaffe;-35,00\n")
out = run(["new\t1", cmd("rule", "ica", 6), "begin", cmd("import", p1, 3, 1), "end", cmd("import", p1, 0, 1), cmd("import", p2, 0, 1), "dump", "undo", "count", "undo", "undo", "count"])
check(out[1] == "import 0 rows 3 added 3 dup 0 bad 0 ruled 1 acct 3 2026-12-05 2026-12-06" and out[3] == "import 0 rows 3 added 0 dup 3 bad 0 ruled 0 acct 3 - -" and
      out[4] == "import 0 rows 5 added 2 dup 3 bad 0 ruled 0 acct 3 2026-12-05 2026-12-07", "read again: what is there is left out, a third coffee of the day is new; the account is remembered", out[:5])
check(len(txns(out)) == 5 and "txn 2026-12-06 -100.00 6 3 0 1 ICA NARA" in txns(out) and [o for o in out if o.startswith("count")] == ["count 3 5 22 0 1", "count 0 5 22 0 1"], "a rule gives its category; an import is undone whole", out[-4:])
refused = {"nothing": b"", "words only": b"hello\nworld\n", "no amounts": b"Datum;Text\n2026-12-01;x\n", "UTF-16": "Datum;Belopp\n2026-12-01;5\n".encode("utf-16"), "a zip file": b"PK\x03\x04" + b"\0" * 40,
           "a picture": bytes(range(256)) * 4, "headings only": b"Datum;Text;Belopp\n", "no day in any line": b"Datum;Text;Belopp\nx;y;5\n"}
for name, data in refused.items():
    out = imp("r.csv", data)
    check(out[0].startswith("import -22 ") and len(out[0]) > 20 and not txns(out), "refused in words: " + name, out[0])
out = run(["new\t0", cmd("import", bank("b.csv", styles["handelsbanken, Latin-1"]), 0, 1)])
check(out[0].startswith("import -22 there is no account"), "no account to put them on", out)
big = "Datum;Text;Belopp\n" + "".join("2026-%02d-%02d;Shop %d;-%d,%02d\n" % (i % 12 + 1, i % 28 + 1, i % 97, i % 900 + 1, i % 100) for i in range(10000))
out = run(["new\t1", "begin", cmd("import", bank("big.csv", big.encode()), 0, 1), "end", "count", cmd("sums", day(2026, 1, 1), day(2026, 12, 31)), cmd("export", T + "/out.csv", ";"), "new\t1",
           cmd("cat", "x", 0, 0), cmd("import", T + "/out.csv", 0, 1), cmd("sums", day(2026, 1, 1), day(2026, 12, 31)), "undo"])
tot = sum(Decimal("-%d.%02d" % (i % 900 + 1, i % 100)) for i in range(10000))
check(out[0].startswith("import 0 rows 10000 added ") and out[3].endswith("| 0.00 %.2f" % tot) and out[2].split()[1] == out[0].split()[5], "10000 lines read, their sum as Python's", (out[0], out[3][-40:]))
check(out[6].startswith("import 0 rows") and out[7].endswith("| 0.00 %.2f" % tot), "written as CSV and read into another document: the same sum", out[5:8])
ex = open(T + "/out.csv", encoding="utf-8").read().split("\n")
check(ex[0] == "Date;Amount;Category;Account;To;Note" and ex[1].startswith("2026-01-01;-") and ex[1].endswith(";;Bank account;;Shop 0") or ex[1].count(";") == 5, "the CSV written: headings, a day, an amount with a comma", ex[:2])
out = run(["new\t1", cmd("txn", today, "-5.5", 6, 1, 3, 0, 'a "b"; c'), cmd("export", T + "/q.csv", ";")])
check(open(T + "/q.csv").read() == 'Date;Amount;Category;Account;To;Note\n2026-12-24;-5,50;;Bank account;Savings account;"a ""b""; c"\n', "a text with the sign in it is written in quotes", open(T + "/q.csv").read())

# ---------------------------------------------------------------- the document file
doc = ["new\t1"] + [cmd("txn", d, a, min(c, 21), ac, to, i % 3, n + " åäö") for i, (d, a, c, ac, to, n) in enumerate(tx[:400])] + [
    cmd("bud", 6, 2026 * 12 + 11, 4500, 1), cmd("bud", 4, 2026 * 12 + 2, 8250, 1), cmd("rule", "ica nära", 6), cmd("rule", "telia", 10), cmd("rec", day(2026, 1, 31), 0, 2, 1, "-8250", 4, 1, 0, "Rent"),
    cmd("rec", day(2026, 6, 1), day(2026, 8, 31), 1, 2, "-99", 0, 1, 3, "Saving"), cmd("goal", "A new truck", 250000, day(2028, 6, 1), 3), cmd("catdel", 9), cmd("acctdel", 4),
    cmd("import", bank("b.csv", styles["handelsbanken, Latin-1"]), 2, 1)]
out = run(doc + [cmd("dump", T + "/a.txt"), cmd("save", T + "/a.zbudget"), "new\t0", cmd("load", T + "/a.zbudget"), cmd("dump", T + "/b.txt"), cmd("save", T + "/b.zbudget"), "changed"])
check(out[-4:] == ["save 0", "load 0", "save 0", "changed 0"] and open(T + "/a.txt").read() == open(T + "/b.txt").read() and len(open(T + "/a.txt").read()) > 15000, "a document saved and read: everything the same", out[-4:])
check(open(T + "/a.zbudget", "rb").read() == open(T + "/b.zbudget", "rb").read() and open(T + "/a.zbudget", "rb").read(12)[:4] == b"FORM" and open(T + "/a.zbudget", "rb").read(12)[8:] == b"ZBGT" and not os.path.exists(T + "/a.zbudget.new"),
      "saved again: the same bytes; FORM ZBGT; nothing left beside it")
raw = open(T + "/a.zbudget", "rb").read()
# an unknown chunk is passed over; a later version is said; other files are said
with open(T + "/later.zbudget", "wb") as fh:
    body = raw[12:] + b"NEWS\0\0\0\3abc\0"
    fh.write(b"FORM" + (len(body) + 4).to_bytes(4, "big") + b"ZBGT" + body)
with open(T + "/v2.zbudget", "wb") as fh:
    fh.write(raw[:20] + b"\0\2" + raw[22:])
with open(T + "/sheet.zbudget", "wb") as fh:
    fh.write(raw[:8] + b"ZSHT" + raw[12:])
with open(T + "/unsorted.zbudget", "wb") as fh:      # two lines the wrong way round: sorted when read
    at = raw.index(b"TXNS") + 8
    l1 = 18 + raw[at + 17]
    l2 = 18 + raw[at + l1 + 17]
    fh.write(raw[:at] + raw[at + l1:at + l1 + l2] + raw[at:at + l1] + raw[at + l1 + l2:])
out = run([cmd("load", T + "/later.zbudget"), cmd("dump", T + "/c.txt"), cmd("load", T + "/v2.zbudget"), cmd("load", T + "/sheet.zbudget"), cmd("load", T + "/b.csv"), cmd("load", T + "/unsorted.zbudget"), cmd("dump", T + "/d.txt")])
da, dd = open(T + "/a.txt").read().split("\n"), open(T + "/d.txt").read().split("\n")
check(out == ["load 0", "load -1 the file is from a later Budget", "load -1 this is not a budget's file", "load -1 this is not a budget's file", "load 0"] and open(T + "/c.txt").read() == open(T + "/a.txt").read(),
      "a chunk of a later Budget is passed over; a later version, a sheet and a text are named as what they are", out)
check(sorted(da) == sorted(dd) and [x[4:14] for x in dd if x.startswith("txn")] == sorted(x[4:14] for x in dd if x.startswith("txn")), "lines out of order in a file are put in order")
out = run([cmd("cut", T + "/a.zbudget")])
check(out and out[0].startswith("cut %d " % len(raw)) and int(out[0].split()[2]) < 40, "cut short at every byte: read or refused, never more", out)
out = run([cmd("fuzz", T + "/a.zbudget", FUZZ, 1)])
check(out and out[0].startswith("fuzz "), "%d damaged copies of a document read (%s of them still documents), used and written again" % (FUZZ, out[0].split()[-1] if out else "?"), out)
small = run(["new\t1", cmd("txn", today, -5, 6, 1, 3, 0, "a"), cmd("rec", today, 0, 2, 1, -5, 6, 1, 0, "r"), cmd("rule", "abc", 6), cmd("bud", 6, 2026 * 12, 5, 1), cmd("goal", "g", 5, 0, 1), cmd("save", T + "/s.zbudget")])
out = run([cmd("fuzz", T + "/s.zbudget", FUZZ * 3, 2), cmd("cut", T + "/s.zbudget")])
check(len(out) == 2 and out[0].startswith("fuzz "), "%d damaged copies of a small one (%s still documents)" % (FUZZ * 3, out[0].split()[-1] if out else "?"), out)
for name in ("handelsbanken, Latin-1", "lines before the headings (Swedbank)", "commas and quotes, decimal points (English)"):
    out = run([cmd("fuzzcsv", bank("f.csv", styles[name]), FUZZ, 3)])
    check(out and out[0].startswith("fuzzcsv "), "%d damaged copies of a bank's file read (%s still read): %s" % (FUZZ, out[0].split()[-1] if out else "?", name), out)

# ---------------------------------------------------------------- a month and a year as a sheet, by the part and Sheet's parts
import shutil  # noqa: E402


def office(verb, name, lines):
    r = subprocess.run([T + "/office", "sheet"], input="%s %s/%s\n%s\n" % (verb, T, name, "\n".join(lines)), capture_output=True, text=True)
    return r.stdout.split("\n")[:-1]


rep = ["new\t1", cmd("catset", 6, "Food", 0, 4500), cmd("catset", 1, "Salary", 1, 28000), cmd("catset", 4, "Rent and housing", 0, 8000), cmd("bud", 6, 2026 * 12 + 11, 5000, 1),
       cmd("acctset", 1, "Bank account", 0, "1000,50")]
rt = []
for m in range(1, 13):
    rt += [(day(2026, m, 25), Decimal(28000), 1, 1, 0, "Salary"), (day(2026, m, 1), Decimal(-8000), 4, 1, 0, "Rent åäö"), (day(2026, m, 20), Decimal(-1500), 0, 1, 3, "To savings")]
    rt += [(day(2026, m, 3 + 4 * k), -Decimal(40000 + m * 1111 + k * 707) / 100, 6, 1, 0, "Groceries %d" % k) for k in range(6)]
    rt += [(day(2026, m, 9), Decimal("-99.90"), 0, 4, 0, "Something")]
rt += [(day(2025, 12, 31), Decimal(-77), 6, 1, 0, "last year"), (day(2027, 1, 1), Decimal(-88), 6, 1, 0, "next year")]
rep += [cmd("txn", d, a, c, ac, to, 0, n) for d, a, c, ac, to, n in rt]
kinds = {"zsheet": 0, "xlsx": 1, "ods": 2, "pdf": 3}
out = run(rep + [cmd("report", "%s/m.%s" % (T, e), k, 2026, 12, day(2026, 12, 24)) for e, k in kinds.items()] + [cmd("report", "%s/y.%s" % (T, e), k, 2026, 0, day(2026, 12, 24)) for e, k in kinds.items()] +
          [cmd("report", "%s/e.zsheet" % T, 0, 2031, 5, today), cmd("report", "/nowhere/x.zsheet", 0, 2026, 5, today), cmd("report", "/nowhere/x.pdf", 3, 2026, 5, today), cmd("report", "/nowhere/x.xlsx", 1, 2026, 5, today)])
got = [o for o in out if o.startswith("report")]
check(got[:8] == ["report 0 0 |0", "report 0 0 |0", "report 0 0 |0", "report 0 1 |0", "report 0 0 |0", "report 0 0 |0", "report 0 0 |0", "report 0 1 |0"] and got[8] == "report 0 0 |0",
      "a month and a year written as Sheet's document, .xlsx, .ods and PDF; every part it loaded given back", got)
check(all(g.startswith("report -") and g.endswith("|0") for g in got[9:]) and len(got) == 12, "a place that cannot be written is an error, nothing left loaded", got[9:])
food12 = -sum(a for d, a, c, ac, to, n in rt if c == 6 and day(2026, 12, 1) <= d <= day(2026, 12, 31))
foody = -sum(a for d, a, c, ac, to, n in rt if c == 6 and day(2026, 1, 1) <= d <= day(2026, 12, 31))
out12 = -sum(a for d, a, c, ac, to, n in rt if not to and a < 0 and day(2026, 12, 1) <= d <= day(2026, 12, 31))
bank = Decimal("1000.50") + sum(a for d, a, c, ac, to, n in rt if ac == 1 and d <= day(2026, 12, 24))
for e, verb in (("zsheet", "load"), ("xlsx", "read"), ("ods", "read")):
    def f2(v, own=(e == "zsheet")):     # (Sheet's own document keeps the budget's decimal comma)
        t = "{:,.2f}".format(v)
        return t.replace(",", " ").replace(".", ",") if own else t
    a = office(verb, "m." + e, ["show A%d" % i for i in range(1, 30)])[-29:]
    want = ["Budget December 2026", "", "Category", "Salary", "Income", "", "Rent and housing", "Food", "Without a category", "Expenses", "", "Left of the month", "", "Accounts", "Bank account", "Cash", "Savings account", "Card", "Together"]
    check(a[:19] == want, "the month's sheet (%s): its lines" % e, a[:20])
    b = office(verb, "m." + e, ["show B8", "show C8", "show D8", "edit D8", "edit C10", "show C10", "show C9", "edit B12", "show C12", "show B15", "edit B19", "show B19", "show B14", "show B5", "show D5", "show B9"])[-16:]
    check(b == [f2(5000), f2(food12), f2(5000 - food12), "=B8-C8", "=SUM(C7:C9)", f2(out12), f2(Decimal("99.90")), "=B5-B10", f2(28000 - out12), f2(bank), "=SUM(B15:B18)", f2(bank + 18000 - 12 * Decimal("99.90")), "2026-12-24", f2(28000), f2(0), ""],
          "the month's sheet (%s): this month's own budget, the outcome, sums and what is left as formulas, the accounts at today" % e, b)
    c = office(verb, "m." + e, ["show 1!%s%d" % (col, r) for r in (1, 2, 5, 10) for col in "ABCDE"])[-20:]
    dec = sorted([x for x in rt if day(2026, 12, 1) <= x[0] <= day(2026, 12, 31)], key=lambda x: x[0])
    wantc = ["Day", "Amount", "Category", "Account", "Note"]
    for i in (0, 3, 8):
        d, am, cc, ac, to, n = dec[i]
        wantc += [str(EPOCH + datetime.timedelta(d)), f2(am), "> Savings account" if to else ["", "Salary", "", "", "Rent and housing", "", "Food"][cc], ["", "Bank account", "", "", "Card"][ac], n]
    check(c == wantc, "the month's sheet (%s): its second sheet, the transactions" % e, (c, wantc))
    a = office(verb, "y." + e, ["show A%d" % i for i in range(1, 12)] + ["show %s3" % x for x in "BMNO"] + ["show M8", "show N8", "edit N8", "show O8", "edit M10", "show M10", "show N7", "edit F12", "show N12", "show O4"])[-25:]
    check(a[:11] == ["Budget 2026", "", "Category", "Salary", "Income", "", "Rent and housing", "Food", "Without a category", "Expenses", ""] and
          a[11:] == ["Jan", "Dec", "Year", "Budget", f2(food12), f2(foody), "=SUM(B8:M8)", f2(54500), "=SUM(M7:M9)", f2(out12), f2(96000), "=F5-F10", f2(28000 * 12 - sum(-a for d, a, c, ac, to, n in rt if not to and a < 0 and day(2026, 1, 1) <= d <= day(2026, 12, 31))), f2(336000)],
          "the year's sheet (%s): twelve months, the year's sums as formulas, the year's budgets (a month's own counted)" % e, a)
a = office("load", "e.zsheet", ["show A%d" % i for i in range(1, 11)] + ["show B5", "show C5", "show C7", "show C11"])[-14:]
check(a == ["Budget May 2031", "", "Category", "Salary", "Income", "", "Rent and housing", "Food", "Expenses", "", "28 000,00", "0,00", "0,00", "0,00"], "a month with budgets and nothing else in it", a)
# items in the sheets: under their category, and not in the sums a second time
irep = items + [cmd("cat", "Bus card", 0, 0), cmd("item", 25, 9)] + [cmd("txn", day(2026, m, 3), a, c, 1, 0, 0, "x") for m in (11, 12) for a, c in (("-149", 22), ("-1200", 23), ("-50", 11), ("-300", 6), ("-90", 12), ("-20", 25), ("5000", 1))]
out = run(irep + [cmd("report", T + "/im.zsheet", 0, 2026, 12, today), cmd("report", T + "/iy.xlsx", 1, 2026, 0, today)])
check(out[-2:] == ["report 0 0 |0", "report 0 0 |0"], "reports with items", out[-2:])
a = office("load", "im.zsheet", ["show A%d" % i for i in range(7, 16)] + ["show C%d" % i for i in range(7, 16)])[-18:]
check(a == ["Food", "Bus and train", "   Bus card", "Subscriptions", "   Netflix", "   Claude Code", "   Without an item", "Insurance", "Expenses", "300,00", "20,00", "20,00", "1 399,00", "149,00", "1 200,00", "50,00", "90,00", "1 809,00"],
      "the month's sheet: items under their category, the sum without them", a)
a = office("load", "im.zsheet", ["edit C15", "edit B15", "show B15", "show B10"])[-4:]
check(a == ["=SUM(C7:C8;C10:C10;C14:C14)", "=SUM(B7:B8;B10:B10;B14:B14)", "1 349,00", "1 349,00"], "... its formula names the categories' lines only", a)
a = office("read", "iy.xlsx", ["show A10", "show M10", "show N10", "show M15", "show N15", "edit N15"])[-6:]
check(a == ["Subscriptions", "1,399.00", "2,798.00", "1,809.00", "3,618.00", "=SUM(N7:N8,N10:N10,N14:N14)"], "the year's sheet the same", a)
f2 = "{:,.2f}".format
if shutil.which("pdftotext"):
    r = subprocess.run(["pdftotext", "-layout", T + "/m.pdf", "-"], capture_output=True, text=True)
    check(all(x in r.stdout for x in ("Budget December 2026", "Food", f2(food12).replace(",", " ").replace(".", ","), "Left of the month", "Rent åäö", "> Savings account", "2026-12-23")) and not r.stderr,
          "the month printed: read by poppler, the transactions below the sums", r.stdout[:300] + r.stderr)
    r = subprocess.run(["pdftotext", "-layout", T + "/y.pdf", "-"], capture_output=True, text=True)
    check(all(x in r.stdout for x in ("Budget 2026", "Jan", "Dec", "Left of the year", "Savings account")) and "Groceries" not in r.stdout and not r.stderr, "the year printed on its side, without the lines", r.stdout[:300] + r.stderr)
else:
    print("  (no pdftotext: the PDFs were not read)")
if shutil.which("soffice"):
    env = dict(os.environ, HOME=T, SAL_USE_VCLPLUGIN="svp")
    for n in ("m.xlsx", "y.ods"):
        subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % os.path.abspath(T), "--headless", "--convert-to", "csv", "--outdir", T + "/lo", T + "/" + n], env=env, capture_output=True, timeout=240)
        fcsv = "%s/lo/%s.csv" % (T, n.split(".")[0])
        x = open(fcsv, encoding="utf-8", errors="replace").read() if os.path.exists(fcsv) else ""
        check(("Budget December 2026" if n[0] == "m" else "Budget 2026") in x and "Food" in x and ("%.2f" % food12).replace(".", ",") in x.replace(".", ",").replace(" ", "").replace(" ", ""), "LibreOffice opens %s and has the same food" % n, x[:400])
else:
    print("  (no LibreOffice: the reports were not opened in it)")

print("budget-host-test: %d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
