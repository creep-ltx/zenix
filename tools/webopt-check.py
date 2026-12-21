#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/webopt-test.sh's scripts and checks (DESIGN D110, docs/d110-web-options.md 10): zenith-web-options at
640 x 256, opened from zenith-web (Ctrl+O), changed by keys as a person would, Undo, the browser told through its pipe.

    webopt-check.py script             ztgallery's script (the desktop part) on stdout
    webopt-check.py serial             the serial console's script on stdout
    webopt-check.py check OUT SERIAL   the checks
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT, ALT = 0x63, 0x60, 0x64
TAB, SPACE, ESC, RIGHT = 0x42, 0x40, 0x45, 0x4E
W, H = 640, 256
PAGE = "file:///root/wo/local.html"
fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def key(code, qual=None, pause=700):
    return ["key 0x%02x%s" % (code, " 0x%02x" % qual if qual is not None else ""), "sleep %d" % pause]


def letter(ch, qual, pause=700):
    normal, _ = keycodes.keymap("sv")
    return key(normal.index(ord(ch)), qual, pause)


def dump(name):
    return ["dump /root/wo/wo-%s.raw" % name]


def script():
    s = ["session", "sleep 1500"]
    s += ["run /bin/zenith-web -v %s" % PAGE, "sleep 40000"]
    s += letter("o", CTRL, 8000)                      # Ctrl+O: the options window (focused)
    s += dump("general")
    s += key(TAB, CTRL, 1500) + dump("pages")         # Ctrl+Tab: Pages, its "-" has the keys
    s += key(TAB) + key(SPACE, None, 1500) + key(SPACE, None, 1500)     # "+" twice: 14 pt
    s += key(TAB) + key(SPACE, None, 1500)            # the text font: the next face (go-mono)
    s += key(TAB) + key(TAB) + key(TAB) + key(RIGHT, None, 1500)     # past serif and fixed: the smallest text, 7
    s += key(TAB) + key(RIGHT, None, 1500)            # zoom: 150 %
    s += key(TAB) + key(SPACE, None, 20000)           # Pictures off (the page laid out again)
    s += dump("changed")
    s += key(TAB) + key(TAB) + key(TAB) + key(SPACE, None, 20000)       # past Animations, Hide adverts: Undo
    s += dump("undone")
    s += key(TAB, CTRL, 1500) + dump("scripts")       # Scripts
    s += key(TAB, CTRL, 1500) + dump("privacy")       # Privacy
    s += key(TAB, CTRL, 1500) + dump("logins")        # Logins
    s += key(TAB, CTRL, 1500) + dump("rendering")     # (D119) Rendering
    s += key(TAB, CTRL, 1500)                         # General: the home field has the keys
    s += key(TAB) + key(SPACE, None, 1500)            # "This page": the home page is the page shown
    s += key(ESC, None, 3000)                         # closed
    s += letter("q", CTRL, 4000)                      # the browser ends
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def send(t):
    return ["send %s\\r" % t]


def mark(n, cmd, secs=120):
    return send("%s; echo w%d-$((40+2))-x" % (cmd, n)) + ["wait w%d-42-x %d" % (n, secs)]


def serial():
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("/bin/ztgallery -fb %dx%dx4 -s /root/wo/s.txt" % (W, H)) + ["wait zenith: leaving 3000", "sleep 8"]
    s += mark(1, "cat /root/.config/zenith-web/settings")
    s += mark(2, "sync")
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def after(log, n):
    m = re.search(r"^w%d-42-x" % n, log, re.M)
    if not m:
        return ""
    prev = [p.end() for p in re.finditer(r"^w\d+-42-x", log[:m.start()], re.M)]
    return log[prev[-1] if prev else 0:m.start()]


def checks(out, serial_path):
    log = open(serial_path, errors="replace").read()
    check("zenith-web: options: started" in log, "Ctrl+O started zenith-web-options with the pipe")
    wins = [(int(a), int(b), int(t)) for a, b, t in re.findall(r"zenith-web-options: window (\d+)x(\d+), tab (\d)", log)]
    check(bool(wins), "the options window's size said (%s)" % wins[:1])
    if wins:
        ww, wh = max(w[0] for w in wins), max(w[1] for w in wins)     # (the window grows for its tallest tab)
        # the window manager puts its frame at y 33 (under the panel, beside the browser's) and the inside 25 lines
        # lower: at most 198 lines of a 256-line screen (the first runs cut Undo and Close off at the bottom)
        check(ww <= W - 8 and wh <= H - 58, "the window fits 640 x 256 where it opens: %dx%d" % (ww, wh))
        bad = []
        for name, x, y, w, h in re.findall(r"zenith-web-options: at (\S+) (-?\d+) (-?\d+) (\d+) (\d+)", log):
            x, y, w, h = int(x), int(y), int(w), int(h)
            if x < 0 or y < 0 or x + w > ww or y + h > wh:
                bad.append((name, x, y, w, h))
        check(not bad, "every control inside the window on every tab (outside: %s)" % bad[:4])
    sets = re.findall(r"zenith-web-options: set (\S+) (\S+)", log)
    want = [("font-size", "13"), ("font-size", "14"), ("font-sans", "go-mono"), ("font-min-size", "7"), ("zoom", "150"),
            ("pictures", "no")]
    check(sets[:6] == want, "the keys changed size, the text font, smallest text, zoom and pictures: %s" % sets[:6])
    undo = dict(sets[6:11])
    check(undo == {"font-size": "12", "font-sans": "go", "font-min-size": "0", "zoom": "100", "pictures": "yes"},
          "Undo put the Pages tab back: %s" % sets[6:11])
    check("zenith-web-options: 2 TrueType faces" in log, "the faces installed listed (go, go-mono)")
    check(("home", PAGE) in sets, "This page made the shown page the home page")
    n = log.count("zenith-web: options: settings")
    check(n >= len(sets) and n > 0, "the browser was told of each change (%d of %d)" % (n, len(sets)))
    check("zenith-web: settings read again: the pages laid out again" in log, "the browser laid its page out again")
    check("zenith-web: options: closed" in log and "zenith-web-options: closed" in log, "Esc closed the window")
    a1 = after(log, 1)
    check("home %s" % PAGE in a1 and "font-size 12" in a1 and "zoom 100" in a1 and "pictures yes" in a1,
          "the settings file holds the end state")
    tabs = sorted(set(int(t) for t in re.findall(r"zenith-web-options: window \d+x\d+, tab (\d)", log)))
    check(tabs == [0, 1, 2, 3, 4, 5], "every tab was shown and measured: %s" % tabs)
    check("zenith-web-options: logins 0, keyring 0 entries" in log, "Logins: root's keyring is locked, nothing listed")
    for f in ("general", "pages", "changed", "undone", "scripts", "privacy", "logins", "rendering"):
        p = os.path.join(out, "wo-%s.raw" % f)
        check(os.path.exists(p) and os.path.getsize(p) == W * H * 4, "a screenshot: %s" % f)
    print("webopt-test: %s" % ("ok" if not fails else "%d failed" % fails))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1:2] == ["script"]:
        script()
    elif sys.argv[1:2] == ["serial"]:
        serial()
    elif sys.argv[1:2] == ["check"] and len(sys.argv) == 4:
        sys.exit(checks(sys.argv[2], sys.argv[3]))
    else:
        sys.exit(__doc__)
