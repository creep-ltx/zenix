#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/budget-test.sh's documents, scripts and checks (DESIGN D127 6.2, docs/d127-office.md 18).

    budget-check.py data BUDGET DIR          the documents, made by tools/budget-host-test.c's program BUDGET
    budget-check.py script rtg|small|items|kept|speed|chip|floor    ztgallery's script for a run on a card, serial-tap's for the chipset
    budget-check.py check OUT SERIAL PART... the checks of the serial output, the saved files and the pictures
"""
import datetime
import os
import re
import shutil
import subprocess
import sys
from decimal import Decimal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT, ALT = 0x63, 0x60, 0x64
UP, DOWN, RIGHT, LEFT, ESC, RET, DEL, TAB = 0x4C, 0x4D, 0x4E, 0x4F, 0x45, 0x44, 0x46, 0x42
F = [0x50 + i for i in range(10)]       # F[3] is F4
fails = passes = 0
EPOCH = datetime.date(1899, 12, 30)
TODAY = "2026-12-24"
CATS = ["", "Salary", "Child allowance", "Other income", "Rent and housing", "Electricity and heating", "Food", "Eating out", "Car and fuel", "Bus and train",
        "Phone and internet", "Subscriptions", "Insurance", "Loans and interest", "Health and pharmacy", "Children", "Clothes", "Home and garden", "Leisure", "Travel", "Gifts", "Other"]
BUDGETS = {1: 28450, 4: 8250, 5: 1200, 6: 4500, 7: 600, 8: 2500, 10: 449, 11: 300, 12: 420, 18: 800, 20: 500}
BANK = [("2026-12-01", "Rent", "-8 250,00"), ("2026-12-10", "ICA NÄRA GÄVLE", "-345,60"), ("2026-12-14", "ICA NÄRA GÄVLE", "-212,00"),
        ("2026-12-19", "Kortköp 261218 ICA NÄRA GÄVLE", "-99,90"), ("2026-12-12", "Kortköp 261211 CIRCLE K", "-610,00"), ("2026-12-22", "Autogiro TELIA", "-449,00"),
        ("2026-12-23", "Swish från Anna", "300,00")]


def check(ok, what):
    global fails, passes
    print(("PASS " if ok else "FAIL ") + what)
    if ok:
        passes += 1
    else:
        fails += 1


def day(y, m, d):
    return (datetime.date(y, m, d) - EPOCH).days


def cmd(*a):
    return "\t".join(str(x) for x in a)


def home():
    """a household's 2026: (day, amount, category, account, to, note)"""
    t = []
    for m in range(1, 13):
        t.append((day(2026, m, 23), Decimal(28450), 1, 1, 0, "Salary"))
        t.append((day(2026, m, 1), Decimal(-8250), 4, 1, 0, "Rent"))
        t.append((day(2026, m, 15), -Decimal(600 + abs(m * 2 - 13) * 90), 5, 1, 0, "Electricity"))
        for k, d in enumerate((2, 5, 9, 13, 17, 21, 22)):
            t.append((day(2026, m, d), -Decimal(48000 + (m * 3700 + k * 9100) % 40000 + m * k * 7 % 100) / 100, 6, 4 if k % 2 else 1, 0, "Groceries"))
        t.append((day(2026, m, 6), -Decimal(180 + m * 13 % 90), 7, 4, 0, "Lunch"))
        t.append((day(2026, m, 20), -Decimal(240 + m * 29 % 120), 7, 4, 0, "Pizza"))
        t.append((day(2026, m, 4), -Decimal(1100 + m * 53 % 300), 8, 4, 0, "Fuel"))
        t.append((day(2026, m, 18), -Decimal(1150 + m * 71 % 400), 8, 4, 0, "Fuel"))
        t.append((day(2026, m, 20), Decimal(-449), 10, 1, 0, "Phone"))
        t.append((day(2026, m, 3), Decimal(-420), 12, 1, 0, "Home insurance"))
        t.append((day(2026, m, 11), -Decimal(300 + m * 41 % 700), 18, 4, 0, "Cinema" if m % 2 else "Bowling"))
        if m < 12:
            t.append((day(2026, m, 23), Decimal(-2000), 0, 1, 3, "To savings"))
            t.append((day(2026, m, 25), sum(a for dd, a, c, ac, to, n in t if ac == 4 and dd >= day(2026, m, 1)), 0, 1, 4, "Card bill"))
    t.append((day(2026, 12, 16), Decimal(-1900), 20, 4, 0, "Christmas presents"))
    t.append((day(2026, 7, 8), Decimal(-5400), 19, 4, 0, "Ferry to Gotland"))
    return t


def data(budget, d):
    def make(name, lines):
        r = subprocess.run([budget], input="\n".join(lines + [cmd("save", "%s/%s" % (d, name))]) + "\n", capture_output=True, text=True)
        if r.returncode or not r.stdout.endswith("save 0\n") or "-22" in r.stdout or "bad" in r.stdout:
            sys.exit("budget-check: %s: %s %s" % (name, r.stdout[-300:], r.stderr[-300:]))
    lines = ["new\t1"] + [cmd("catset", i, CATS[i], 1 if i < 4 else 0, b) for i, b in BUDGETS.items()]
    lines += [cmd("acctset", 1, "Bank account", 0, 12000), cmd("acctset", 3, "Savings account", 2, 40000), cmd("bud", 20, 2026 * 12 + 11, 2500, 1)]
    lines += [cmd("txn", dd, a, c, ac, to, 0, n) for dd, a, c, ac, to, n in home()]
    lines += [cmd("rec", day(2026, 12, 5), 0, 2, 1, "-299", 18, 1, 0, "Gym"), cmd("rule", "telia", 10)]
    make("home.zbudget", lines)
    make("home2.zbudget", lines)
    make("home3.zbudget", lines)
    lines = ["new\t1"]
    for i in range(10000):              # four years, 208 lines a month
        lines.append(cmd("txn", day(2023, 1, 1) + i * 1461 // 10000, "%s%d.%02d" % ("-" if i % 9 else "", i * 37 % 1900 + 5, i % 100), i % 21 + 1, i % 4 + 1, 0, i % 2, "Shop number %d in town" % (i * 7 % 311)))
    make("ten.zbudget", lines)
    with open(d + "/bank.csv", "wb") as f:
        f.write(("Bokföringsdatum;Text;Belopp;Saldo\r\n" + "".join("%s;%s;%s;1,00\r\n" % x for x in BANK)).encode("latin-1"))


def typ(text, wait=30):
    normal, shifted = keycodes.keymap("sv")
    out = []
    for ch in text:
        if ch in "\n ":
            out.append("key 0x44" if ch == "\n" else "key 0x40")
        elif ch == "\t":
            out.append("key 0x42")
        elif ord(ch) in normal:
            out.append("key 0x%02x" % normal.index(ord(ch)))
        else:
            out.append("key 0x%02x 0x%02x" % (shifted.index(ord(ch)), SHIFT))
        out.append("sleep %d" % wait)
    return out


def key(code, mod=None, pause=80):
    return ["key 0x%02x%s" % (code, " 0x%02x" % mod if mod else ""), "sleep %d" % pause]


def letter(ch, mod, pause=150):
    normal, _ = keycodes.keymap("sv")
    return key(normal.index(ord(ch)), mod, pause)


def dump(name, w, h):
    return ["moveto %d %d" % (w - 6, h - 6), "sleep 60", "dump /root/zb/%s.raw" % name]


CHART_NOV = (680, 215)                  # the year's chart, November's bars


def script(part):
    s = ["session", "sleep 1500"]
    run = "run /bin/zenith-budget -v -d %s -at 30 40 -size 730 480 /root/zb/" % TODAY
    if part == "rtg":
        w, h = 800, 600
        # a first start: nothing but the usual accounts and categories
        s += [run + "new.zbudget", "sleep 3000"] + dump("rtg-empty", w, h)
        s += typ("a") + ["sleep 300"] + typ("412,50\tFood\t\tICA\n") + ["sleep 200"] + typ("28450\tSal\t\tDecember\n") + ["sleep 200"] + typ("75\tBowling shoes\t\t\n") + ["sleep 300"] + dump("rtg-added", w, h) + key(ESC)
        s += key(F[3], None, 400) + key(DOWN) * 7 + key(RET, None, 400) + typ("300\t4500\n") + ["sleep 300"] + dump("rtg-over", w, h)
        s += letter("z", CTRL, 300) + letter("y", CTRL, 300) + letter("s", CTRL, 500) + letter("w", CTRL, 800)
        # a year of a household, and its bank's file
        s += [run + "home.zbudget /root/zb/bank.csv", "sleep 4000"] + dump("rtg-imported", w, h)
        s += letter("f", CTRL, 300) + typ("ica\n") + ["sleep 400"] + key(RET, None, 400) + typ("\t\tFood\n") + ["sleep 500"] + dump("rtg-learnt", w, h) + key(ESC, None, 300)
        s += typ("t") + ["sleep 300"] + typ("2000\tSav\t\tTo savings\n") + ["sleep 300"] + key(ESC, None, 200)
        s += key(F[3], None, 500) + dump("rtg-month", w, h) + key(DOWN) * 9 + key(F[4], None, 700) + dump("rtg-year", w, h) + key(DOWN) * 6 + ["sleep 300"] + dump("rtg-year-food", w, h) + ["moveto %d %d" % CHART_NOV, "sleep 60", "left 1", "sleep 60", "left 0", "sleep 700"] + dump("rtg-year-click", w, h) + key(RIGHT, None, 400)
        s += key(F[5], None, 500) + key(F[2], None, 400) + key(DOWN) * 3 + dump("rtg-transactions", w, h) + key(F[6], None, 500) + dump("rtg-accounts", w, h)
        s += key(F[7], None, 400) + typ("a") + ["sleep 300"] + typ("2026-12-20\t129\tSubs\t\tSpotify\tmonth\n") + ["sleep 500"] + dump("rtg-recurring", w, h)
        s += key(F[8], None, 400) + dump("rtg-categories", w, h) + key(F[9], None, 400) + dump("rtg-rules", w, h)
        s += letter("s", CTRL, 600)
        s += letter("s", ALT, 700) + key(RET, None, 5000) + letter("s", ALT, 700) + letter("a", CTRL) + typ("month.xlsx\n") + ["sleep 7000"]
        s += letter("y", ALT, 700) + key(RET, None, 7000) + letter("p", CTRL, 700) + key(RET, None, 8000) + letter("p", ALT, 700) + key(RET, None, 8000)
        s += letter("e", CTRL, 700) + key(RET, None, 2000)
        s += key(F[3], None, 400) + key(LEFT, None, 400) + dump("rtg-november", w, h) + letter("w", CTRL, 800)
    elif part == "items":               # Subscriptions: Netflix and Claude Code in it, one paid by CATEGORY/ITEM, a third made so
        w, h = 800, 600
        s += [run + "items.zbudget", "sleep 3000"] + key(F[3], None, 400) + key(DOWN) * 12
        s += typ("i") + ["sleep 300"] + typ("Netflix\t149\n") + ["sleep 300"] + typ("Claude Code\t1200\n") + ["sleep 300"] + typ("Netflix\t1\n") + ["sleep 300"] + key(ESC, None, 300)
        s += typ("a") + ["sleep 300"] + typ("149\tNetf\t\tDecember\n") + ["sleep 200"] + typ("1250\tSubs/Cl\t\t\n") + ["sleep 200"] + typ("59\tSubs/Spotify\t\t\n") + ["sleep 200"] + typ("20\tSubs\t\ta paper\n") + ["sleep 200"] + key(ESC, None, 300)
        s += key(F[3], None, 500) + dump("items-open", w, h) + key(0x40, None, 500) + dump("items-closed", w, h) + key(0x40, None, 500)
        s += key(F[4], None, 500) + dump("items-year", w, h) + key(F[8], None, 400) + dump("items-categories", w, h) + letter("f", CTRL, 300) + typ("subscr\n") + ["sleep 400"] + key(ESC, None, 300)
        s += letter("s", CTRL, 600) + letter("w", CTRL, 800)
    elif part == "small":
        w, h = 640, 256
        s += ["run /bin/zenith-budget -v -d %s /root/zb/home2.zbudget" % TODAY, "sleep 3500"] + dump("small-month", w, h)
        s += key(DOWN) * 12 + dump("small-scrolled", w, h) + key(F[4], None, 500) + dump("small-year", w, h)
        s += key(F[5], None, 500) + dump("small-transactions", w, h) + typ("a") + ["sleep 300"] + typ("99\tFood") + dump("small-form", w, h) + key(ESC, None, 300)
        s += key(F[6], None, 400) + dump("small-accounts", w, h)
        s += letter("s", CTRL, 900) + letter("w", CTRL, 600)       # (saved first: a log out waits for unsaved work)
    elif part == "kept":
        w, h = 800, 600
        s += [run + "kept.zbudget", "sleep 3000"] + typ("a") + ["sleep 300"] + typ("77,50\tFood\t\tnever saved\n") + ["sleep 200"] + key(ESC, None, 900)
        s += ["run /bin/sh /root/zb/kill9.sh zenith-budget", "sleep 800", run + "kept.zbudget", "sleep 3000"] + dump("kept-asked", w, h)
        s += key(LEFT, None, 200) * 2 + key(RET, None, 1200) + dump("kept-back", w, h) + letter("s", CTRL, 900) + letter("w", CTRL, 800)
    elif part == "speed":
        s += [run + "ten.zbudget", "sleep 6000"]
        s += key(DOWN, None, 150) * 8 + key(LEFT, None, 400) * 3 + key(RIGHT, None, 400) * 3 + key(F[4], None, 1500) + key(F[5], None, 800) + key(DOWN, None, 150) * 25 + key(DOWN, SHIFT, 300) * 6
        s += key(F[2], None, 1500) + key(DOWN, None, 150) * 10 + key(F[2], None, 3000) + key(DOWN, None, 150) * 25 + key(DOWN, SHIFT, 300) * 8 + key(DOWN, CTRL, 500) + key(UP, None, 150) * 10
        s += letter("f", CTRL, 300) + typ("number 7 \n") + ["sleep 3000"] + key(ESC, None, 3000)
        s += typ("a") + ["sleep 300"] + typ("12,50\tFood\t\tmilk\n") + ["sleep 3000"] + key(ESC) + letter("z", CTRL, 2000)
        s += key(F[6], None, 1500) + key(F[3], None, 800) + letter("s", CTRL, 9000) + letter("w", CTRL, 800)
    else:
        s = []

        def keys(t):
            return ["send gcontest keys %s\\r" % line for line in keycodes.codes(t, "sv", 40).split("\n") if line]

        def fkey(code, mod=None, wait=6):
            return ["send gcontest keys %s%02x %02x%s\\r" % ("%02x " % mod if mod else "", code, code | 0x80, " %02x" % (mod | 0x80) if mod else ""), "sleep %d" % wait]
        if part == "floor":             # zdesk, 8 colours, 4 MB: 10000 transactions, moved about in, one added, saved
            s += ["send echo desktop-depth 3 > /etc/screen; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zdf.log 2>&1 &\\r", "sleep 14", "send free\\r", "sleep 3",
                  "send zenith-budget -v -d %s /root/zb/ten.zbudget > /tmp/zf.log 2>&1 &\\r" % TODAY, "sleep 40", "send free\\r", "sleep 3"]
            s += fkey(F[5], None, 12) + fkey(F[2], None, 10) + fkey(F[2], None, 25) + fkey(DOWN, None, 3) * 6 + fkey(DOWN, 0x60, 4) * 3 + ["shot floor", "send free\\r", "sleep 3"]
            s += keys("a") + ["sleep 4"] + [x for line in keys("12,50\n") for x in (line, "sleep 8")] + fkey(ESC, None, 4) + fkey(keycodes.keymap("sv")[0].index(ord("s")), 0x63, 30)
            s += ["send free\\r", "sleep 3", "send cat /tmp/zf.log\\r", "sleep 5"]
            return "\n".join(s)
        font = "; echo desktop-font %s >> /etc/screen" % os.environ["BGT_FONT"] if os.environ.get("BGT_FONT") else ""
        for depth, n in ((2, "4"), (3, "8"), (4, "16")):
            s += ["send echo desktop-depth %d > /etc/screen%s; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zd%s.log 2>&1 &\\r" % (depth, font, n), "sleep 14",
                  "send zenith-budget -v -d %s /root/zb/home3.zbudget > /tmp/zb%s.log 2>&1 &\\r" % (TODAY, n), "sleep 25", "shot chip%s" % n]
            s += fkey(DOWN, None, 3) * 9 + ["shot chip%s-chosen" % n] + fkey(F[4], None, 8) + ["shot chip%s-year" % n] + fkey(F[5], None, 8) + keys("a") + ["sleep 5"]
            s += [x for line in keys("99") for x in (line, "sleep 5")] + fkey(TAB, None, 3) + [x for line in keys("Food") for x in (line, "sleep 5")] + ["shot chip%s-form" % n] + fkey(ESC, None, 4) + fkey(F[6], None, 8) + ["shot chip%s-accounts" % n]
            s += ["send cat /tmp/zd%s.log /tmp/zb%s.log\\r" % (n, n), "sleep 5"]
        return "\n".join(s)
    s += ["sleep 200", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 9000", "endall", "sleep 600", "quit"]        # (endall: a session that waits for an unsaved window would wait for ever; the check says so)
    return "\n".join(s)


def host(out, lines):
    r = subprocess.run([out + "/budget"], input="\n".join(lines) + "\n", capture_output=True, text=True)
    return r.stdout.split("\n")[:-1]


def sheet(out, verb, name, lines):
    r = subprocess.run([out + "/office", "sheet"], input="%s %s/%s\n%s\n" % (verb, out, name, "\n".join(lines)), capture_output=True, text=True)
    return r.stdout.split("\n")[:-1]


def pixels(out, name, w, h):
    try:
        d = open("%s/%s.raw" % (out, name), "rb").read()
    except OSError:
        return None
    return [d[i + 1:i + 4] for i in range(0, w * h * 4, 4)] if len(d) >= w * h * 4 else None


def money(v):
    s = "{:,.2f}".format(v).replace(",", " ").replace(".", ",")
    return s


def run_check(out, serial, parts):
    log = open(serial, encoding="utf-8", errors="replace").read()
    check("windows have not closed" not in log, "Log out: every window had closed")
    say = [m.group(1) for m in re.finditer(r"zenith-budget: (.*)", log)]
    for x in say:
        if not x.startswith("key to"):
            print("  " + x)
    keys = sorted(int(m.group(1)) for m in (re.match(r"key to screen (\d+) us", x) for x in say) if m)
    if keys:
        print("  a key to the screen: median %.1f ms, 90%% under %.1f ms, the slowest %.1f ms (%d keys; an emulator's figure)" % (keys[len(keys) // 2] / 1000, keys[len(keys) * 9 // 10] / 1000, keys[-1] / 1000, len(keys)))
    has = lambda x: any(x in y for y in say)
    t = home()
    dec = lambda c: -sum(a for d, a, cat, ac, to, n in t if cat == c and d >= day(2026, 12, 1))
    if "rtg" in parts:
        check(has("today 2026-12-24") and has("bar A new budget."), "rtg: a first start: a new budget, the day given")
        check(has("txn added at 0: -412,50 cat 6 to 0") and has("28 450,00 cat 1 to 0"), "rtg: what was spent is typed without a sign, a salary is income by its category")
        check(has("bar A new category: Bowling shoes") and has("-75,00 cat 22"), "rtg: a category nobody has is made")
        check(has("month 2026-12: In 28 450,00   Out 487,50   Left 27 962,50 kr"), "rtg: the month's sums")
        check(has("budget of 6 in 24323: 300,00, every month 4 500,00") and has("bar Undone: Change a budget") and has("bar Done again: Change a budget"), "rtg: a month's own budget and the usual one, undone, done again")
        d = host(out, [cmd("load", out + "/new.zbudget"), "dump"])
        check("=txn 2026-12-24 -412.50 6 1 0 0 ICA" in d and "=txn 2026-12-24 28450.00 1 1 0 0 December" in d and "=bud 6 24323 300.00" in d and "=cat 6 Food|0|4500.00" in d and "=cat 22 Bowling shoes|0|0.00" in d,
              "rtg: the new document saved on the Amiga, read on the PC")
        check(has("opened home.zbudget: %d transactions" % (len(t) + 1)) and has("due 1"), "rtg: a year's document opened, the recurring item that was due entered")
        check(has("imported bank.csv: 7 rows, 6 added, 1 there, 0 bad, 1 ruled, account 1") and has("bar bank.csv: 6 lines to Bank account, 2026-12-10 to 2026-12-23; 1 got a category by the rules; 1 were there already"),
              "rtg: a bank's file read: six new lines, one there already, one given its category by a rule")
        check(has("transactions: 3 shown, sum -657,50, find 'ica', period 2"), "rtg: a text found among all transactions")
        check(has("cat 6 to 0 learnt 2") and has('bar Remembered: "ica nära" is Food, and the other lines with it (Rules)'), "rtg: a category given to a bank's line is remembered, the others get it")
        check(has("-2 000,00 cat 0 to 3"), "rtg: a transfer to the savings account")
        check(has("recurring added: 1 entered") and has("bar 1 of it entered up to today"), "rtg: a recurring item, its first time entered at once")
        food = dec(6) + Decimal("657.50")
        allout = -sum(a for d, a, cat, ac, to, n in t if not to and a < 0 and d >= day(2026, 12, 1)) + Decimal("657.50") + 610 + 449 + 129 + 299 - 300      # (a Swish without a category counts against what went out)
        m = [x for x in say if x.startswith("month 2026-12: In 28 450,00")]
        check(any(("Out %s " % money(allout)) in x for x in m), "rtg: the month after all of it: out %s" % money(allout))
        d = host(out, [cmd("load", out + "/home.zbudget"), "dump", "count"])
        ica = [x for x in d if "ICA N" in x]
        check(len(ica) == 3 and all(" 6 1 0 1 " in x for x in ica) and "=rule 6 ica nära" in d and "=txn 2026-12-24 -2000.00 0 1 3 0 To savings" in d and
              "=txn 2026-12-20 -129.00 11 1 0 2 Spotify" in d and ("=rec %d 0 1 -129.00 11 1 0 2 1 Spotify" % day(2026, 12, 20)) in d and "=txn 2026-12-05 -299.00 18 1 0 2 Gym" in d and "=txn 2026-12-22 -449.00 10 1 0 1 Autogiro TELIA" in d,
              "rtg: the document saved on the Amiga, read on the PC: categories learnt, the rule, the transfer, the recurring item")
        for name, verb in (("budget-2026-12.zsheet", "load"), ("month.xlsx", "read")):
            a = sheet(out, verb, name, ["show A%d" % i for i in range(1, 40)])
            names = a[-39:]
            r = names.index("Food") + 1 if "Food" in names else 0
            e = names.index("Expenses") + 1 if "Expenses" in names else 0
            b = sheet(out, verb, name, ["show B%d" % r, "show C%d" % r, "show D%d" % r, "edit D%d" % r, "edit C%d" % e, "show C%d" % e, "show A1"])[-7:]
            f2 = (lambda v: money(v)) if verb == "load" else "{:,.2f}".format     # (Sheet's own document keeps the budget's comma)
            check(r > 0 and e > r and b[:4] == [f2(4500), f2(food), f2(4500 - food), "=B%d-C%d" % (r, r)] and b[4].startswith("=SUM(C") and b[5] == f2(allout) and b[6] == "Budget December 2026",
                  "rtg: the month as %s, read on the PC: Food %s of 4,500.00, sums as formulas %s" % (name.split(".")[-1], "{:,.2f}".format(food), b))
        a = sheet(out, "load", "budget-2026.zsheet", ["show A%d" % i for i in range(1, 40)])[-39:]
        r = a.index("Food") + 1 if "Food" in a else 0
        b = sheet(out, "load", "budget-2026.zsheet", ["show M%d" % r, "edit N%d" % r, "show O%d" % r, "show B3", "show N3"])[-5:]
        check(r > 0 and b == [money(food), "=SUM(B%d:M%d)" % (r, r), "54 000,00", "Jan", "Year"], "rtg: the year as a sheet: December's food, the year's sum a formula, the year's budget %s" % b)
        for name, want in (("budget-2026-12.pdf", ("Budget December 2026", "Food", money(food), "Left of the month", "Savings account", "Swish från Anna")), ("budget-2026.pdf", ("Budget 2026", "Food", "Left of the year", "Dec"))):
            ok = os.path.exists(out + "/" + name) and has("report %s: 0" % name)
            if ok and shutil.which("pdftotext"):
                r = subprocess.run(["pdftotext", "-layout", out + "/" + name, "-"], capture_output=True, text=True)
                ok = all(x in r.stdout for x in want) and not r.stderr
            check(ok, "rtg: %s printed by Sheet's part, read by poppler" % name)
        c = open(out + "/transactions.csv", encoding="utf-8").read().split("\n") if os.path.exists(out + "/transactions.csv") else []
        check(c[:1] == ["Date;Amount;Category;Account;To;Note"] and len(c) == len([x for x in t if x[0] >= day(2026, 12, 1)]) + 11 and "2026-12-10;-345,60;Food;Bank account;;ICA NÄRA GÄVLE" in c, "rtg: the transactions as CSV (%d lines)" % len(c))
        check(any(x.startswith("month 2026-11: In 28 450,00") for x in say), "rtg: the month before")
        c = [x for x in say if x.startswith("chart of ")]
        check(c[:1] and c[0].startswith("chart of income and expenses, highest ") and any(x.startswith("chart of Food, highest ") for x in c), "rtg: the year's chart: the whole, then the chosen category: %s" % c[:9])
        i = say.index(c[-1]) if c else len(say)
        check(any(x.startswith("month 2026-11:") for x in say[i:]), "rtg: a click on a month's bars shows it")
        for n in ("empty", "added", "over", "imported", "learnt", "month", "year", "year-food", "year-click", "transactions", "accounts", "recurring", "categories", "rules", "november"):
            check(pixels(out, "rtg-" + n, 800, 600) is not None, "rtg: a picture, " + n)
        p = pixels(out, "rtg-month", 800, 600)
        red = sum(1 for x in p if x[2] > 170 and x[1] < 110 and x[0] < 110) if p else 0     # (B G R)
        check(p is not None and red > 200 and len(set(p)) > 8, "rtg: bars in the month's picture, over-spent ones in red (%d pixels)" % red)
    if "items" in parts:
        check(has("item added: 22 of 11, 149,00") and has("item added: 23 of 11, 1 200,00") and has("bar Another category or item has that name"), "items: two put into Subscriptions, a name twice refused")
        check(has("-149,00 cat 22") and has("-1 250,00 cat 23") and has("bar A new item of Subscriptions: Spotify") and has("-59,00 cat 24") and has("-20,00 cat 11"), "items: a line on an item by its name, as CATEGORY/ITEM, a new item made so")
        check(has("Out 1 478,00") and has("items of 11 hidden") and has("items of 11 shown"), "items: the month's sum counts them once; hidden and shown")
        rows = [int(m.group(1)) for m in (re.match(r"view Month 2026-12: (\d+) rows", x) for x in say) if m]
        check(any(a - b == 4 for a, b in zip(rows, rows[1:])) and any(b - a == 4 for a, b in zip(rows, rows[1:])), "items: four lines go and come back: three items and what is on none (%s)" % rows)
        check(has("transactions: 4 shown, sum -1 478,00, find 'subscr'"), "items: their lines are found by the category's name")
        d = host(out, [cmd("load", out + "/items.zbudget"), "dump", cmd("total", 11, day(2026, 12, 1), day(2026, 12, 31)), cmd("budget", 11, 2026 * 12 + 11)])
        check("=cat 11 Subscriptions|0|0.00|of 0 open 1" in d and "=cat 22 Netflix|0|149.00|of 11 open 0" in d and "=cat 24 Spotify|0|0.00|of 11 open 0" in d and d[-2:] == ["total -1478.00 3", "budget 1349.00 0"], "items: the document saved on the Amiga, read on the PC %s" % d[-2:])
        p = [pixels(out, "items-" + n, 800, 600) for n in ("open", "closed", "year", "categories")]
        check(None not in p and len(set(map(str, map(hash, map(tuple, p))))) == 4, "items: four pictures, each another")
    if "small" in parts:
        for n in ("month", "scrolled", "year", "transactions", "form", "accounts"):
            check(pixels(out, "small-" + n, 640, 256) is not None, "small: a picture at 640 x 256, " + n)
        check(has("opened home2.zbudget"), "small: the document opened")
    if "kept" in parts:
        i = say.index("kept") if "kept" in say else len(say)
        check(i < len(say) and "closed" not in say[:i] and any(x.startswith("kept work back: ") for x in say[i:]) and any(x.startswith("saved kept.zbudget") for x in say[i:]), "kept: a line kept, Budget killed, the work taken back and saved")
        d = host(out, [cmd("load", out + "/kept.zbudget"), "dump"])
        check(sum("never saved" in x for x in d) == 1, "kept: the line is in the document, once: %s" % [x for x in d if "never" in x])
        u = open(out + "/unsaved.txt").read()
        check("not found" not in u and "zenith-budget-" not in u, "kept: no copy is left after it: %s" % u[-200:])
        p = [pixels(out, "kept-" + n, 800, 600) for n in ("asked", "back")]
        check(None not in p and p[0] != p[1], "kept: pictures of the question and of the work back")
    if "speed" in parts:
        for x in say:
            if x.startswith(("opened", "saved", "view", "shown")):
                pass
        check(has("opened ten.zbudget: 10000 transactions") and has("transactions: 10000 shown"), "speed: 10000 transactions opened and shown")
        check(has("saved ten.zbudget"), "speed: saved")
    if "floor" in parts:
        check(has("opened ten.zbudget: 10000 transactions") and has("transactions: 10000 shown") and has("saved ten.zbudget"), "floor: 10000 transactions opened, shown, one added, saved on 4 MB")
        for m in re.finditer(r"(?m)^(?:Mem|Fast|Chip|fast|chip|total|free).*$", log):
            print("  " + m.group(0))
        check(os.path.exists(out + "/zb-floor.png"), "floor: a photograph of the screen")
    if "rtg" in parts:
        check(any(re.match(r"year 2026: quarters", x) for x in say), "rtg: the year as quarters in a window too narrow for 28450 a month (never a number cut short)")
    if "chip" in parts:
        check(sum("opened home3.zbudget" in x for x in say) >= 3, "chip: the document opened under zdesk at 4, 8 and 16 colours")
        check(sum("transactions: " in x for x in say) >= 3, "chip: the transactions and the form")
        if not os.environ.get("BGT_FONT"):
            check("font microknight7 7: 7 lines, fixed width" in log, "chip: MicroKnight is the font when none is chosen")
        for n in [a + b for a in ("chip4", "chip8", "chip16") for b in ("", "-chosen", "-year", "-form", "-accounts")]:
            f = "%s/zb-%s.png" % (out, n)
            check(os.path.exists(f) and os.path.getsize(f) > 8000, "chip: a photograph of the screen that is not empty, %s" % n[4:])
    check("displayd: refused" not in log and "refused a drawing order" not in log, "no drawing order refused")


def main():
    if sys.argv[1] == "data":
        data(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "script":
        print(script(sys.argv[2]))
    else:
        run_check(sys.argv[2], sys.argv[3], sys.argv[4:])
        print("budget-test: %d passed, %d failed" % (passes, fails))
        sys.exit(1 if fails else 0)


if __name__ == "__main__":       # (tools/pixel-check.py uses its keys and pictures)
    main()
