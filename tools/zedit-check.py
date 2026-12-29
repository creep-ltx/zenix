#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/zedit-test.sh's checks (DESIGN D70 stage 13, docs/d70-zenith.md 30): the editor's lines on the serial log, the
file it saved, the pretend card's pixels (the theme's syntax colours on the screen).

    zedit-check.py OUT SERIAL
"""
import os
import re
import sys

fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def card(name, w=800, h=600):
    p = os.path.join(out, name + ".raw")
    if not os.path.exists(p) or os.path.getsize(p) < w * h * 4:
        return None
    d = open(p, "rb").read()
    return [int.from_bytes(d[i:i + 4], "big") & 0xFFFFFF for i in range(0, w * h * 4, 4)]


def theme_cols(name):
    cols = {}
    for l in open(os.path.join("display/zt/themes", name, "theme")):
        w = l.split()
        if len(w) == 2 and w[0].startswith("syntax-"):
            cols[w[0][7:]] = int(w[1][1:], 16)
    return cols


out, serial = sys.argv[1], sys.argv[2]
log = open(serial, errors="replace").read()
m = re.search(r"zenith-edit: opened /root/ze/demo.c: (\d+) bytes, (\d+) lines, UTF-8, c, in (\d+) ms", log)
check(m is not None, "demo.c opened as C (its syntax file picked by the index): %s" % (m.group(0) if m else "-"))
m = re.search(r"zenith-edit: window \d+ at -?\d+,-?\d+ inside (\d+)x(\d+), \d+ rows, \d+ files, shown in (\d+) ms", log)
check(m is not None, "the window shown (%s ms from start to its first drawing, an emulator's figure)" %
      (m.group(3) if m else "?"))
check("zenith-edit: undo" in log and "zenith-edit: redo" in log, "typed text undone and redone")
check('zenith-edit: found "main" at line 4' in log, "the incremental find found main on line 4")
check("zenith-edit: line 3" in log, "go to line 3")
saved = open(os.path.join(out, "demo-saved.c"), errors="replace").read() if os.path.exists(
    os.path.join(out, "demo-saved.c")) else ""
want = open(os.path.join(out, "data", "demo.c")).read().replace("world", "Zenix") + "// typed by the test\n"
check(saved == want, "the saved file: world replaced by Zenix everywhere, the typed line kept (%d bytes, %d wanted)" %
      (len(saved), len(want)))
st = dict((k, (int(p), int(n))) for k, p, n in re.findall(r"ztgallery: bench (\w+): .*?pushed (\d+) in (\d+)", log))
win = re.search(r"zenith-edit: window \d+ at -?\d+,-?\d+ inside (\d+)x(\d+)", log)
area = int(win.group(1)) * int(win.group(2)) if win else 0
mv = st.get("move", (10 ** 9, 0))
check(area and mv[0] < area // 6, "a cursor move pushed %d pixels (the window %d): its rows only" % (mv[0], area))
for shot, theme in (("day", "daylight"), ("her", "heritage"), ("und", "undercity")):
    px = card(shot)
    cols = theme_cols(theme)
    if px is None:
        check(False, "%s: the screenshot" % theme)
        continue
    got = {k: sum(1 for v in px if v == c) for k, c in cols.items() if k in ("keyword", "type", "comment", "string")}
    check(all(n >= 8 for n in got.values()), "%s: the syntax colours on the screen %s" % (theme, got))
m = re.search(r"zenith-edit: opened /root/ze/big.txt: (\d+) bytes, (\d+) lines, UTF-8, text, in (\d+) ms", log)
check(m is not None and int(m.group(1)) > 2000000, "a 2 MB file opened: %s" % (m.group(0) if m else "-"))
w = [int(x) for x in re.findall(r"zenith-edit: wheel: line (\d+) on top", log)]
check(len(w) == 3 and w[0] - w[1] == 3 and w[2] == w[0], "the mouse's wheel: the text goes 3 lines a step, up twice and down once: %s" % w)
field = int([l.split()[1] for l in open("display/zt/themes/undercity/theme") if l.split()[:1] == ["field"]][0][1:], 16)
for shot in ("long", "longend"):
    px = card(shot)
    n = sum(1 for v in px if v == field) if px else 0
    check(px is not None and n > area // 2, "%s: a 2,977-byte line, the window drawn whole: %d pixels of the field's "
          "colour (the window %d)" % (shot, n, area))
check(re.search(r"zenith-edit: output: .*hello\.c:5:", log) is not None, "Build: tcc's error on line 5 in the output")
check("zenith-edit: error: hello.c line 5" in log, "F8 went to the error's line")
check(re.search(r"zenith-edit: output: \[build: ok", log) is not None, "built again after the line was taken out")
check("zenith-edit: output: hello from zenith-edit" in log, "Run: the program's output in the pane")
sys.exit(1 if fails else 0)
