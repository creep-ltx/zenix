#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/office-test.sh's documents, scripts and checks (DESIGN D127, docs/d127-office.md 10).

    office-check.py data OFFICE DIR          the documents, made by tools/office-host-test.c's program OFFICE
    office-check.py script rtg|small|files|filter|chart|kept|speed|chip|floor    ztgallery's script for a run on a card, serial-tap's for the chipset
    office-check.py check OUT SERIAL PART... the checks of the serial output, the saved files and the pictures
"""
import os
import re
import shutil
import subprocess
import sys
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT, ALT = 0x63, 0x60, 0x64
UP, DOWN, RIGHT, LEFT, ESC, F2, F5, F9, RET, DEL, TAB = 0x4C, 0x4D, 0x4E, 0x4F, 0x45, 0x51, 0x54, 0x58, 0x44, 0x46, 0x42
fails = passes = 0


def check(ok, what):
    global fails, passes
    print(("PASS " if ok else "FAIL ") + what)
    if ok:
        passes += 1
    else:
        fails += 1


BUDGET = """set A1 Household budget 2026
set A3 Item
set B3 January
set C3 February
set D3 March
set E3 Quarter
set F3 Share
set A4 Salary
set B4 28450
set C4 28450
set D4 29100.50
set A5 Rent
set B5 -8250
set A6 Food
set B6 -4312.75
set C6 -3980.40
set D6 -4120
set A7 Electricity
set B7 -1240
set C7 -1105.25
set D7 -890
set A8 Internet and telephone
set B8 -449
set A9 Amiga parts
set B9 -1500
set C9 0
set D9 -2350
set A11 Left over
set B11 =SUM(B4:B9)
set A13 Best month
set B13 =INDEX(B3:D3,MATCH(MAX(B11:D11),B11:D11,0))
set A14 Paid on
set B14 2026-01-25
set C14 =B14+31
set A15 Saving?
set B15 =IF(E11>50000,"Yes, all going well","No")
set A16 A note that is much longer than its own column and goes on over the empty cells
copy B5:B5 C5:D5
copy B8:B8 C8:D8
copy B11:B11 C11:D11
set E4 =SUM(B4:D4)
copy E4:E4 E5:E9
copy E4:E4 E11:E11
set F5 =E5/$E$4
copy F5:F5 F6:F9
look A1:A1 1 0 0 0 General
look A3:F3 1 2 0 1D7E3F7 General
look B4:E9 0 0 0 0 #,##0.00;[Red]-#,##0.00
look A11:A11 17 0 0 0 General
look B11:E11 17 0 0 1E8F3DC #,##0.00;[Red]-#,##0.00
look F5:F9 0 0 0 0 0.0%
look B14:C14 0 0 0 0 yyyy-mm-dd
width 0 96"""


def data(office, d):
    def make(name, lines, says=0):
        r = subprocess.run([office, "sheet"], input=lines + "\nsave %s/%s\n" % (d, name), capture_output=True, text=True)
        if r.stdout.count("\n") != says or r.returncode:
            sys.exit("office-check: %s: %s %s" % (name, r.stdout[:300], r.stderr[-300:]))
    make("budget.zsheet", BUDGET)
    make("kept.zsheet", BUDGET)
    make("budget2.zsheet", BUDGET)
    # the reference sheets of docs/d127-office.md 8: 1000 cells of =A1*B1+C1, and 1000 sums each reading the last
    t = []
    for i in range(1, 1001):
        t += ["set A%d %d.%02d" % (i, i * 7 % 997, i % 100), "set B%d %d.5" % (i, i % 89), "set C%d %d" % (i, i * 13)]
    make("mul.zsheet", "\n".join(t + ["set D1 =A1*B1+C1", "copy D1:D1 D2:D1000"]))
    make("chain.zsheet", "\n".join(t + ["set D1 =SUM(A1:C1)", "set D2 =SUM(A2:C2,D1)", "copy D2:D2 D3:D1000"]))
    costs = [("", "January", "February", "March", "April", "May", "June"), ("Rent", 8250, 8250, 8250, 8400, 8400, 8400), ("Food", 4312.75, 3980.4, 4120, 5210, 3900, 4600),
             ("Electricity", 1240, 1105, 890, 640, 410, 300), ("Travel", 600, -450, 1200, 900, 2300, 3100)]
    c = ["set %s%d %s" % ("ABCDE"[k], r + 1, costs[k][r]) for r in range(7) for k in range(5) if costs[k][r] != ""] + ["look B2:E7 0 0 0 0 #,##0.00", "look B1:E1 1 3 0 0 General"]
    make("costs.zsheet", "\n".join(c))
    r = subprocess.run([office, "sheet"], input="\n".join(c + ["width %d 72" % k for k in range(12)] + ["chart A1:E7 A9:F22 %d 1 -1 %s" % (k, t) for k, t in ((1, "Columns"),)] + ["chart A1:E7 G1:L11 3 1 -1 Lines", "chart A1:B7 G12:L22 4 1 -1 Rent", "chart A1:E7 A24:F37 2 1 -1 Bars",
                       "save %s/four.zsheet" % d]) + "\n", capture_output=True, text=True)
    # one chart a page of a 640 x 256 window
    make("pages.zsheet", "\n".join(c + ["width %d 72" % k for k in range(8)] + ["chart A1:E7 A%d:F%d %d 1 -1 %s" % (10 + 9 * i, 18 + 9 * i, i + 1, t) if i < 3 else "chart A1:B7 A37:F45 4 1 -1 Rent" for i, t in enumerate(("Columns", "Bars", "Lines", ""))]), 4)
    if r.stderr:
        sys.exit("office-check: four: %s" % r.stderr[-300:])
    towns, items = ["Umea", "Lund", "Kiruna", "Malmo", "Visby"], ["Lamp", "Table", "Chair", "Lamp shade", "Bed"]
    s = ["set A1 Sales 2026", "set A3 Town", "set B3 Item", "set C3 Pieces", "set D3 Price", "set E3 Sum", "set F3 Day"]
    for i in range(60):
        n = i + 4
        s += ["set A%d %s" % (n, towns[i * 7 % 5]), "set B%d %s" % (n, items[(i * i + i // 5) % 5]), "set C%d %d" % (n, i * 37 % 41 + 1), "set D%d %d.50" % (n, 90 + i * 53 % 400),
              "set E%d =C%d*D%d" % (n, n, n), "set F%d 2026-%02d-%02d" % (n, i // 5 + 1, i * 11 % 27 + 1)]
    s += ["set A65 All", "set C65 =SUBTOTAL(9,C4:C63)", "set E65 =SUBTOTAL(9,E4:E63)", "look A1:A1 1 0 0 0 General", "look A3:F3 1 0 0 1D7E3F7 General", "look C3:F3 1 3 0 1D7E3F7 General",
          "look D4:E65 0 0 0 0 #,##0.00", "look F4:F63 0 0 0 0 yyyy-mm-dd", "freeze 3 0"]
    make("sales.zsheet", "\n".join(s))
    with open(d + "/bank.csv", "wb") as f:
        f.write("Datum;Text;Belopp\r\n2026-12-01;Hyra;-8 250,00\r\n2026-12-03;Matköp;-412,50\r\n2026-12-24;Lön;28 450,00\r\n".encode("latin-1"))


    # other programs' files: 10000 cells, a quarter of them formulas; one with things Sheet does not keep; a zip bomb
    r = subprocess.run([office, "sheet"], input="\n".join(t[:0] + ["set %s%d %d.%02d" % (c, i, i * 7 % 997, i % 100) for i in range(1, 2501) for c in "ABC"] +
                       ["set D1 =A1*B1+C1", "copy D1:D1 D2:D2500", "look D1:D2500 1 0 0 0 #,##0.00", "save %s/ten.zsheet" % d, "write %s/ten.xlsx" % d, "write %s/ten.ods" % d]) + "\n",
                       capture_output=True, text=True)
    if r.stdout != "write 0 ||0 0\n" * 2:
        sys.exit("office-check: ten: %s %s" % (r.stdout[:300], r.stderr[-300:]))
    subprocess.run([office, "sheet"], input=BUDGET + "\nwrite %s/plain.xlsx\n" % d, capture_output=True, text=True)
    with zipfile.ZipFile(d + "/plain.xlsx") as i, zipfile.ZipFile(d + "/other.xlsx", "w", zipfile.ZIP_DEFLATED) as o:
        for n in i.namelist():
            x = i.read(n)
            if n.endswith("sheet1.xml"):
                x = x.replace(b"</sheetData>", b'</sheetData><autoFilter ref="A3:F9"/><mergeCells><mergeCell ref="A16:F16"/></mergeCells><conditionalFormatting/>')
            o.writestr(n, x)
        for n in ("xl/charts/chart1.xml", "xl/media/image1.png", "xl/comments1.xml"):
            o.writestr(n, "x")
    with zipfile.ZipFile(d + "/plain.xlsx") as i, zipfile.ZipFile(d + "/bomb.xlsx", "w", zipfile.ZIP_DEFLATED) as o:
        for n in i.namelist():
            o.writestr(n, b" " * (17 << 20) if n.endswith("sheet1.xml") else i.read(n))
    with zipfile.ZipFile(d + "/plain.xlsx") as i, zipfile.ZipFile(d + "/huge.xlsx", "w", zipfile.ZIP_DEFLATED) as o:     # 300000 cells: more than 4 MB hold
        for n in i.namelist():
            o.writestr(n, "<worksheet><sheetData>" + ("<row>" + "<c><v>%d</v></c>" * 10 + "</row>") * 30000 % tuple(k % 1000 for k in range(300000)) + "</sheetData></worksheet>"
                       if n.endswith("sheet1.xml") else i.read(n))
    os.remove(d + "/plain.xlsx")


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


def key(code, mod=None, pause=60):
    return ["key 0x%02x%s" % (code, " 0x%02x" % mod if mod else ""), "sleep %d" % pause]


def ctrl(letter, pause=120):
    normal, _ = keycodes.keymap("sv")
    return key(normal.index(ord(letter)), CTRL, pause)


def dump(name, w, h):
    return ["moveto %d %d" % (w - 6, h - 6), "sleep 60", "dump /root/zo/%s.raw" % name]


# the cells' places in the 800 x 600 run's window (-at 30 40, Daylight): the middle of a cell of the first screen
def cell(col, row):
    return "%d %d" % (118 + 85 * col, 147 + 22 * (row - 1))


def where(what):
    return {"pieces": "%d %d" % (118 + 85 * 2 + 34, 147 + 44), "condition": "175 101"}[what]


def drag(c0, r0, c1, r1):
    return ["moveto %s" % cell(c0, r0), "sleep 20", "left 1", "sleep 20", "moveto %s" % cell(c1, r1), "sleep 40", "left 0", "sleep 60"]


def script(part):
    s = ["session", "sleep 1500"]
    if part == "rtg":
        w, h = 800, 600
        run = "run /bin/zenith-sheet -v -at 30 40 -size 730 480"
        s += [run, "sleep 3000"]
        s += typ("12\n30.5\n=SUM(A1:A2)*2\n")
        s += key(UP) * 3 + key(RIGHT) + typ("=A1+")            # the arrows pick a cell
        s += key(DOWN) + key(DOWN) + typ("*10\n")
        s += typ("=SUM(") + drag(0, 1, 0, 3) + dump("rtg-pick", w, h) + typ(")\n")      # so does the pointer
        s += dump("rtg-typed", w, h)
        s += typ("=1+") + key(RET) + dump("rtg-wrong", w, h) + key(ESC)
        s += key(UP) * 2 + key(LEFT) + typ("100\n")            # A1: everything after it
        s += ctrl("z") + ctrl("z") + ctrl("y") + ctrl("y")
        s += drag(0, 1, 1, 3) + ctrl("c", 300) + drag(3, 1, 3, 1) + ctrl("v", 300)      # A1:B3 to D1
        s += drag(3, 5, 3, 5) + typ("=D3") + key(TAB) + typ("=E1") + key(RET)
        s += drag(3, 1, 3, 1) + typ("1000\n") + dump("rtg-pasted", w, h)
        s += drag(0, 1, 0, 1) + ctrl("w", 300) + key(LEFT) + key(RET, pause=600)        # (the question: Do not save)
        s += [run + " /root/zo/budget.zsheet", "sleep 3000"] + dump("rtg-budget", w, h)
        s += key(DOWN) * 3 + key(RIGHT) + key(DOWN, SHIFT) * 5 + key(RIGHT, SHIFT) * 2 + ["sleep 100"]
        s += dump("rtg-chosen", w, h)
        s += key(LEFT) + key(RIGHT) + typ("30000\n") + key(DOWN) * 12 + key(RIGHT) * 9 + dump("rtg-scrolled", w, h)
        s += ctrl("s", 400) + ctrl("p", 500) + key(RET, pause=3000) + ["sleep 1000"] + ctrl("w", 800)
        for d in ("mul", "chain"):
            s += [run + " /root/zo/%s.zsheet" % d, "sleep 3500"]
            s += key(F9, pause=800) + key(F9, pause=800) + typ("55\n") + key(DOWN) * 25 + key(DOWN, ALT) * 3
            s += dump("rtg-%s" % d, w, h) + ctrl("z", 300) + ctrl("w", 800)
        s += [run + " /root/zo/bank.csv", "sleep 3000"] + dump("rtg-bank", w, h)
        s += key(DOWN) * 4 + key(RIGHT) + typ("Summa\t=SUM(C2:C4)\n") + ctrl("s", 400) + ctrl("w", 500)
    elif part == "files":
        w, h = 800, 600
        run = "run /bin/zenith-sheet -v -at 30 40 -size 730 480"
        s += [run + " /root/zo/other.xlsx", "sleep 4000"] + dump("files-left", w, h)
        s += key(DOWN) * 3 + key(RIGHT) + typ("30000\n") + ctrl("s", 400) + dump("files-ask", w, h) + key(LEFT) * 2 + key(RET, pause=3000) + dump("files-saved", w, h)
        s += typ("7\n") + key(0x18, ALT, 600) + dump("files-as", w, h) + key(RET, pause=3500) + ctrl("w", 800)      # Alt+O: LibreOffice's
        s += [run + " /root/zo/bomb.xlsx", "sleep 3500"] + dump("files-bomb", w, h) + ctrl("w", 800)
        for k in ("zsheet", "xlsx", "ods"):
            s += [run + " /root/zo/ten.%s" % k, "sleep %d" % (2500 if k == "zsheet" else 7000)] + typ("5\n") + ctrl("s", 6000) + ctrl("w", 800)
    elif part == "filter":
        w, h = 800, 600
        run = "run /bin/zenith-sheet -v -at 30 40 -size 730 480"
        s += [run + " /root/zo/sales.zsheet", "sleep 3000"]
        s += key(DOWN) * 5 + ctrl("l", 400) + dump("filter-on", w, h)
        s += key(0x20, ALT, 900) + dump("filter-values", w, h)            # Alt+A: the cursor's column
        s += key(0x40) + key(DOWN) + key(DOWN) + key(0x40) + key(DOWN) + key(DOWN) + key(0x40) + dump("filter-chosen", w, h) + key(RET, pause=900) + dump("filter-towns", w, h)
        s += ["moveto %s" % where("pieces"), "sleep 60", "left 1", "sleep 30", "left 0", "sleep 900"]          # the button of the third column
        s += ["moveto %s" % where("condition"), "sleep 60", "left 1", "sleep 30", "left 0", "sleep 300"] + key(DOWN) * 6 + key(TAB) + typ("20") + dump("filter-condition", w, h) + key(RET, pause=900)
        s += key(DOWN) * 3 + dump("filter-both", w, h) + ctrl("z", 400) + ctrl("z", 400) + ctrl("y", 400) + ctrl("y", 400)
        s += key(DOWN, SHIFT) * 3 + ctrl("c", 300) + key(ESC) + key(RIGHT) * 6 + ctrl("v", 400) + dump("filter-copied", w, h)
        s += key(0x35, ALT, 600) + dump("filter-column", w, h) + key(0x34, ALT, 500) + key(LEFT) * 2 + key(0x35, ALT, 600)       # Alt+B: the cursor's column not shown; Alt+V: all shown again; another
        s += ctrl("s", 600) + ctrl("l", 500) + key(DOWN, SHIFT) * 2 + key(0x09, CTRL, 300) + dump("filter-hidden", w, h) + ctrl("z", 300) + ctrl("z", 300) + ctrl("w", 700) + key(LEFT) + key(RET, pause=600)      # (undone past what was saved: Do not save)
    elif part == "chart":
        w, h = 800, 600
        run = "run /bin/zenith-sheet -v -at 30 40 -size 730 480"
        s += [run + " /root/zo/costs.zsheet", "sleep 3000"] + key(DOWN) + key(0x27, ALT, 1200) + dump("chart-ask", w, h)          # Alt+K
        s += typ("What it costs\n", 40) + ["sleep 900"] + dump("chart-new", w, h) + key(ESC) + key(RIGHT) + typ("9900\n") + ["sleep 300"] + dump("chart-live", w, h)
        s += key(0x56, None, 300) + key(DOWN, None, 300) * 2 + key(LEFT, None, 300) * 5 + key(RIGHT, SHIFT, 300) + dump("chart-moved", w, h)                # F7, the arrows
        s += key(RET, None, 900) + ["moveto 300 106", "sleep 30"] + key(TAB) * 4 + dump("chart-change", w, h) + key(ESC, None, 300)
        s += key(RET, None, 900) + key(TAB, None, 300) * 4 + typ(" ") + ["sleep 300"] + dump("chart-ask-piled", w, h) + key(RET, None, 1500) + dump("chart-piled", w, h)      # (title, cells, series, names, piled up)
        s += key(RET, None, 900) + key(TAB, None, 300) * 5 + typ(" ") + ["sleep 300"] + dump("chart-ask-axis", w, h) + key(RET, None, 1500) + dump("chart-axis", w, h)
        s += ["moveto 300 420", "sleep 60", "left 1", "sleep 60", "moveto 345 440", "sleep 60", "moveto 390 468", "sleep 150"] + dump("chart-drag", w, h) + ["moveto 390 468", "left 0", "sleep 600"] + dump("chart-dropped", w, h)
        s += ctrl("s", 700)
        s += key(RET, None, 3000) + key(TAB, SHIFT, 500) + key(RIGHT, None, 300) * 4 + dump("chart-kinds", w, h) + key(RET, None, 3000) + dump("chart-points", w, h) + ctrl("z", 500) + ctrl("w", 800)      # its kind by the keys: points
        s += [run + " /root/zo/four.zsheet", "sleep 4500"] + dump("chart-four", w, h) + key(DOWN, ALT, 600) * 2 + dump("chart-bars", w, h) + ctrl("p", 500) + key(RET, pause=4000) + ctrl("w", 800)
    elif part == "kept":
        w, h = 800, 600
        run = "run /bin/zenith-sheet -v -at 30 40 -size 730 480 /root/zo/kept.zsheet"
        s += [run, "sleep 3000"] + typ("4711\n") + ["sleep 900", "run /bin/sh /root/zo/kill9.sh zenith-sheet", "sleep 800", run, "sleep 3000"] + dump("kept-asked", w, h)
        s += key(LEFT, pause=200) * 2 + key(RET, pause=1200) + dump("kept-back", w, h)
        # the Colours menu (the sixth of the bar) by its keys: red text, a yellow fill, a box around B4:C6
        s += key(F5) + typ("B4:C6\n")
        for n in (1, 6, 11):         # (a menu opened by keys has its first line chosen)
            s += ["key 0x40 0x66", "sleep 150"] + key(RIGHT, pause=120) * 5 + key(DOWN, pause=80) * n + (dump("kept-menu", w, h) if n == 6 else []) + key(RET, pause=500)
        for n in (0, 3, 7):         # the Page menu (the eighth): only these cells, on its side, wider margins
            s += ["key 0x40 0x66", "sleep 150"] + key(RIGHT, pause=120) * 7 + key(DOWN, pause=80) * n + key(RET, pause=500) + (dump("kept-page", w, h) if n == 7 else [])
        # Insert, Name these cells (its last line): a name, used in a formula, gone to
        s += key(F5) + typ("B4:B6\n") + ["key 0x40 0x66", "sleep 150"] + key(RIGHT, pause=120) * 3 + key(DOWN, pause=80) * 9 + key(RET, pause=500) + typ("First\n")
        s += key(F5) + typ("F14\n") + typ("=sum(first)\n") + key(UP) + dump("kept-name", w, h) + key(F5) + typ("first\n") + dump("kept-named", w, h)
        # Colours, Red when: the numbers under -1000 of C5:D9
        s += key(F5) + typ("C5:D9\n") + ["key 0x40 0x66", "sleep 150"] + key(RIGHT, pause=120) * 5 + key(DOWN, pause=80) * 14 + key(RET, pause=500) + typ("<-1000\n")
        s += key(F5) + typ("F14\n") + dump("kept-colours", w, h)
        # Format, Wrap the text (its last line) on the long note, a longer one typed: its row gets as high as it needs
        s += key(F5) + typ("A8\n") + ["key 0x40 0x66", "sleep 150"] + key(RIGHT, pause=120) * 4 + key(DOWN, pause=80) * 16 + key(RET, pause=600) + dump("kept-wrap", w, h)
        s += typ("one two three four five six seven eight nine\n") + dump("kept-wrap2", w, h)
        # Alt+J: a weekday typed in H1 goes on down to H4
        s += key(F5) + typ("H1\n") + typ("Mon\n") + key(F5) + typ("H1:H4\n") + key(0x26, 0x64, pause=600)
        # Format, Merge the cells (its last line) on E1:F2, a text typed in them, Down out of them and a word there
        s += key(F5) + typ("E1:F2\n") + ["key 0x40 0x66", "sleep 150"] + key(RIGHT, pause=120) * 4 + key(DOWN, pause=80) * 17 + key(RET, pause=600)
        s += typ("Both years\n") + typ("below\n") + key(F5) + typ("E1\n") + dump("kept-merged", w, h) + key(F5) + typ("H30\n") + typ("=pmt(1%,12,-1000)\n") + typ('=sumproduct((h2:h4="tue")*7)\n') + key(UP) * 2 + dump("kept-functions", w, h) + ctrl("s", 1500)
        # File, Recent: its first, which is this document again
        s += ["key 0x40 0x66", "sleep 300"] + key(RIGHT, pause=300) + key(DOWN, pause=200) * 2 + key(RIGHT, pause=300) + dump("kept-recent", w, h) + key(RET, pause=3000) + ctrl("w", 800)
    elif part == "speed":
        for d in ("mul", "chain"):
            s += ["run /bin/zenith-sheet -v -v -at 30 40 -size 730 480 /root/zo/%s.zsheet" % d, "sleep 3000"]
            s += key(F9, pause=800) + key(F9, pause=800) + typ("55\n") + typ("12345") + key(ESC) + typ("12345") + key(ESC) + key(DOWN) * 6 + key(RIGHT) * 3 + key(UP) * 4
            s += ctrl("z", 300) + ctrl("w", 800)
    elif part == "small":
        w, h = 640, 256
        s += ["run /bin/zenith-sheet -v /root/zo/budget2.zsheet", "sleep 3000"] + dump("small-budget", w, h)
        s += key(DOWN) * 14 + dump("small-scrolled", w, h)
        s += ctrl("f") + typ("electr\n") + key(DOWN, 0x63) + ctrl("f") + typ("food\n") + key(RIGHT) * 4      # E6, in the block of rows
        s += key(0x21, ALT) + dump("small-sorted", w, h) + key(F5) + typ("B4:B6\n") + ctrl("c") + ctrl("z")
        # replaced: a formula's reference in one cell after Skip, a text in all; the area only
        s += key(F5) + typ("B4:B8\n") + ctrl("h") + typ("0\n") + typ("1\n") + ["sleep 300"] + dump("small-replace", w, h) + key(RET, pause=300) + key(LEFT) * 2 + key(RET, pause=300) + key(LEFT) + key(RET, pause=600) + ctrl("z", 300) + ctrl("z", 300)
        s += key(LEFT) + ctrl("w", 500)
    else:
        s = []

        def keys(t):
            return ["send gcontest keys %s\\r" % line for line in keycodes.codes(t, "sv", 40).split("\n") if line]
        if part == "floor":             # zdesk, 8 colours: 10000 cells of another program's, one changed, saved; then more than there is room for
            s += ["send echo desktop-depth 3 > /etc/screen; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zdf.log 2>&1 &\\r", "sleep 14", "send free\\r", "sleep 3",
                  "send zenith-sheet -v /root/zo/ten.xlsx > /tmp/zf.log 2>&1 &\\r", "sleep 90", "send free\\r", "sleep 3"]
            s += [x for line in keys("41\n") for x in (line, "sleep 5")] + ["shot floor", "send gcontest keys 63 21 a1 e3\\r", "sleep 75"]
            s += ["send zenith-sheet -v /root/zo/huge.xlsx > /tmp/zh.log 2>&1 &\\r", "sleep 240", "shot floor-huge", "send free\\r", "sleep 3",
                  "send cat /tmp/zf.log /tmp/zh.log\\r", "sleep 4"]
            return "\n".join(s)
        for depth, n in ((2, "4"), (3, "8"), (4, "16")):
            s += ["send echo desktop-depth %d > /etc/screen; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zd%s.log 2>&1 &\\r" % (depth, n), "sleep 14",
                  "send zenith-sheet -v /root/zo/budget2.zsheet > /tmp/zs%s.log 2>&1 &\\r" % n, "sleep 25", "shot chip%s" % n]
            for t in ("99.5\n", "=B4*2\n"):
                s += [x for line in keys(t) for x in (line, "sleep 4")]
            s += ["send gcontest keys 4c cc 4c cc 4e ce\\r", "sleep 4"]
            s += [x for line in keys("=A1&B4") for x in (line, "sleep 4")]
            s += ["shot chip%s-typed" % n, "send gcontest keys 45 c5\\r", "sleep 2", "send cat /tmp/zs%s.log\\r" % n, "sleep 3",
                  "send zenith-sheet -v /root/zo/pages.zsheet > /tmp/zc%s.log 2>&1 &\\r" % n, "sleep 25"]
            for t in ("columns", "bars", "lines", "pie"):
                s += ["send gcontest keys 64 4d cd e4\\r", "sleep 6", "shot chip%s-%s" % (n, t)]
            s += ["send zenith-sheet -v /root/zo/sales.zsheet >> /tmp/zc%s.log 2>&1 &\\r" % n, "sleep 25"]
            s += ["send gcontest keys %02x %02x\\r" % (DOWN, DOWN | 0x80), "sleep 2"] * 4 + ["send gcontest keys 63 28 a8 e3\\r", "sleep 5", "send gcontest keys 64 20 a0 e4\\r", "sleep 8", "shot chip%s-filter" % n,
                  "send cat /tmp/zc%s.log\\r" % n, "sleep 3"]
        return "\n".join(s)
    s += ["sleep 200", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 9000", "endall", "sleep 600", "quit"]        # (endall: a session that waits for an unsaved window would wait for ever; the check says so)
    return "\n".join(s)


def ask(out, name, lines):
    """what the host's program finds in a file the Amiga saved"""
    r = subprocess.run([out + "/office", "sheet"], input="load %s/%s\n%s\n" % (out, name, lines), capture_output=True, text=True)
    return r.stdout.split("\n")[:-1]


def pixels(out, name, w, h):
    try:
        d = open("%s/%s.raw" % (out, name), "rb").read()
    except OSError:
        return None
    return [d[i + 1:i + 4] for i in range(0, w * h * 4, 4)] if len(d) >= w * h * 4 else None


def run_check(out, serial, parts):
    log = open(serial, encoding="utf-8", errors="replace").read()
    check("windows have not closed" not in log, "Log out: every window had closed")
    say = [m.group(1) for m in re.finditer(r"zenith-sheet: (.*)", log)]
    t = [x for x in say if not x.startswith("key to")]
    for x in t:
        print("  " + x)
    typing = sorted(int(m.group(1)) for m in (re.match(r"key to screen (\d+) us \(typing\)", x) for x in say) if m)
    move = sorted(int(m.group(1)) for m in (re.match(r"key to screen (\d+) us$", x) for x in say) if m)
    for n, v in (("typed into a cell", typing), ("another key", move)):
        if v:
            print("  a key %s to the screen: median %.1f ms, 90%% under %.1f ms (%d keys; an emulator's figure)" %
                  (n, v[len(v) // 2] / 1000, v[len(v) * 9 // 10] / 1000, len(v)))
    has = lambda x: any(x in y for y in say)
    if "rtg" in parts:
        check(has("A3 '=SUM(A1:A2)*2' shows '85'"), "rtg: numbers and a sum typed")
        check(has("B1 '=A1+B3*10' shows '12'"), "rtg: the arrows put a cell's name into a formula")
        check(has("B2 '=SUM(A1:A3)' shows '127.5'"), "rtg: a drag puts an area's name into a formula")
        check(has("bar The formula is not complete"), "rtg: a wrong formula is said and stays open")
        check(any(re.match(r"computed 3 formulas", x) for x in say) and has("A1 '100' shows '100'"), "rtg: a change computes what reads it")
        check(has("bar Undone: Typing") and has("bar Done again: Typing"), "rtg: undo and redo")
        check(has("bar Copied") and has("D5 '=D3' shows '261'") and has("E5 '=E1' shows '100'"), "rtg: an area pasted with its references moved")
        check(has("D1 '1000' shows '1000'"), "rtg: the pasted sum's cell typed over")
        check(sum(x == "closed" for x in say) >= 5, "rtg: the five windows closed (one after its question)")
        a = ask(out, "budget.zsheet", "edit B4\nshow B11\nshow E11\nedit E11\nshow B13\nshow C14")
        check(a == ["30000", "14,248.25", "41,955.10", "=SUM(B11:D11)", "February", "2026-02-25"], "rtg: the document saved on the Amiga read on the PC %s" % a)
        for d, w in (("mul", "=A1*B1+C1"), ("chain", "=SUM(A1:C1)")):
            m = [int(re.search(r"in (\d+) us", x).group(1)) for x in say if x.startswith("computed all 1000")]
            check(len(m) >= 4, "rtg: 1000 formulas computed (%s)" % ", ".join("%.0f ms" % (v / 1000) for v in m))
            break
        check(any(re.match(r"pdf budget.pdf in \d+ ms", x) for x in say), "rtg: a PDF made, by the part loaded for it")
        if shutil.which("pdftotext"):
            r = subprocess.run(["pdftotext", "-layout", out + "/budget.pdf", "-"], capture_output=True, text=True)
            check("Household budget 2026" in r.stdout and "41,955.10" in r.stdout and not r.stderr, "rtg: poppler reads the Amiga's PDF %s" % r.stderr[:100])
        c = open(out + "/bank.csv", "rb").read().decode("utf-8", "replace") if os.path.exists(out + "/bank.csv") else ""
        check(c.replace("\r", "").split("\n")[-2:-1] == [";Summa;19787,5"] and "Lön;28450" in c, "rtg: a bank's CSV read, summed, saved %r" % c[-60:])
        p = pixels(out, "rtg-budget", 800, 600)
        check(p is not None and len({p[i] for i in range(135 * 800 + 76, 135 * 800 + 700)}) >= 2, "rtg: the grid is drawn")
    if "files" in parts:
        left = "colours by conditions"
        check(has("bar Not shown here: charts of other kinds, pictures, comments, " + left), "files: an Excel file opened, what is not shown said")
        check(has("bar other.xlsx loses what Sheet does not keep: charts"), "files: asked before it is written over")
        check(has("bar Saved other.xlsx, without: charts of other kinds, pictures, comments, " + left) and has("saved other.xlsx in"), "files: saved, and said again")
        check(has("bar Saved other.ods") and has("saved other.ods in"), "files: saved for LibreOffice")
        check(has("bomb.xlsx: a small file that unpacks to an enormous one"), "files: a zip bomb refused")
        check(sum(bool(re.match(r"opened ten\.\w+: 1 sheets, 2500 rows, 4 columns", x)) for x in say) == 3, "files: 10000 cells opened from each format")
        check(sum(bool(re.match(r"saved ten\.\w+", x)) for x in say) == 3, "files: ... and saved")
        for n, lines, want in (("other.xlsx", "edit B4\nshow B11\nshow E11\nedit E11\nshow B14", ["30000", "14,248.25", "41,955.10", "=SUM(B11:D11)", "2026-01-25"]),
                               ("other.ods", "edit B5\nshow B11\nedit E11", ["7", "22,505.25", "=SUM(B11:D11)"]),
                               ("ten.xlsx", "edit A1\nedit D2500\nshow D2500", None), ("ten.ods", "edit A1\nedit D2500\nshow D2500", None)):
            r = subprocess.run([out + "/office", "sheet"], input="read %s/%s\n%s\n" % (out, n, lines), capture_output=True, text=True)
            a = r.stdout.split("\n")[:-1]
            check(a[:1] == ["read 0 ||0 0"] and (a[1:] == want if want else a[1:3] == ["5", "=A2500*B2500+C2500"]), "files: the Amiga's %s read on the PC %s" % (n, a))
            if shutil.which("soffice"):
                e = dict(os.environ, HOME=out, SAL_USE_VCLPLUGIN="svp")
                subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % os.path.abspath(out), "--headless", "--convert-to", "csv", "--outdir", out + "/lo-" + n, out + "/" + n],
                               env=e, capture_output=True, timeout=180)
                f = "%s/lo-%s/%s.csv" % (out, n, n.split(".")[0])
                x = open(f, encoding="utf-8", errors="replace").read() if os.path.exists(f) else ""
                check(("Household budget 2026" if want else "\n") in x and len(x) > 200, "files: LibreOffice opens the Amiga's %s" % n)
    if "filter" in parts:
        check(has("filter on A3:F63"), "filter: the list around the cursor, without its line of sums")
        check(has("filter: 24 of 60 rows shown"), "filter: two values chosen by the keys")
        check(has("filter: 12 of 60 rows shown"), "filter: and a condition, from the heading's button")
        a = ask(out, "sales.zsheet", "view 0")[-1].split()
        gone = [i for i, x in enumerate(a[4:]) if x.startswith("-")]
        check(len(gone) == 1 and int(a[3]) == gone[0] + 1, "filter: a column hidden by the keys, the cursor beside it, saved: %s" % gone)
    if "chart" in parts:
        check(has("the charts' part loaded") and has("chart 0: kind 1, 4 series"), "chart: made from the list around the cursor")
        a = ask(out, "costs.zsheet", "charts\nedit B2")
        check(a[-1:] == ["9900"] and a[0].startswith("0!0 1 7 'What it costs' "), "chart: moved, its series piled up and the last one's axis to the right by the keys, saved %s" % a[:1])
        check(has("chart 0: kind 5, 3 series"), "chart: made points by the keys: the first column of numbers is their x")
        check(any(re.match(r"pdf four.pdf in \d+ ms", x) for x in say), "chart: four kinds printed")
    if "kept" in parts:
        i = say.index("kept") if "kept" in say else len(say)
        check(i < len(say) and "closed" not in say[:i] and any(x.startswith("kept work back: ") for x in say[i:]) and any(x.startswith("saved kept.zsheet") for x in say[i:]), "kept: a cell kept while Sheet slept, Sheet killed, the work taken back and saved")
        a = ask(out, "kept.zsheet", "edit A1")
        check(a == ["4711"], "kept: the cell is in the document: %s" % a)
        a = ask(out, "kept.zsheet", "looks B4\nlooks C5\nlooks B6\nlooks D4")
        check([x.split(" ")[0::1][:4] for x in a] == [["80", "0", "1b00020", "1fff2c4"], ["128", "0", "1b00020", "1fff2c4"], ["96", "0", "1b00020", "1fff2c4"], ["0", "0", "0", "0"]],
              "kept: red text, a yellow fill and a box from the Colours menu, in the saved document: %s" % a)
        a = ask(out, "kept.zsheet", "pages 0")
        check(a == ["B4:C6 1-0 20 1"] and "Prints B4:C6; A4 on its side, 20 mm margins, fitted to the width" in say, "kept: the print area, the side and the margins from the Page menu: %s" % a)
        a = ask(out, "kept.zsheet", "names\nedit F14\nshow F14")
        check(a == ["First 0!B4:B6", "=SUM(First)", "15887.25"], "kept: cells named from the menu, the name in a formula: %s" % a)
        a = ask(out, "kept.zsheet", "rules 0\nseen C6\nseen D6\nseen C8")
        check(a == ["C5:D9 <-1000 0 1f8d4d0", "1b00020 1f8d4d0", "0 1f8d4d0", "0 0"], "kept: a colour by a condition from the menu: %s" % a)
        p = pixels(out, "kept-colours", 800, 600)
        n = sum(q == b"\xf8\xd4\xd0" for q in p) if p else 0
        check(n > 5000, "kept: ... and on the screen (%d pixels)" % n)
        a = ask(out, "kept.zsheet", "looks A8\nedit A8\nheights 0")
        check(a[0].startswith("8 ") and a[1:] == ["one two three four five six seven eight nine", "none"], "kept: a text broken into lines from the Format menu: %s" % a)
        p = [pixels(out, "kept-" + n, 800, 600) for n in ("colours", "wrap", "wrap2")]
        check(None not in p and p[0] != p[1] and p[1] != p[2], "kept: pictures of its row growing")
        a = ask(out, "kept.zsheet", "merged 0\nshow E1\nlooks E1\nshow E3")
        check(a[0] == "E1:F2" and a[1] == "Both years" and a[2].split()[1] == "2" and a[3] == "below", "kept: cells made one from the Format menu, Return leaves them below: %s" % a)
        a = ask(out, "kept.zsheet", "show H2\nshow H4\nshow H5")
        check(a == ["Tue", "Thu", ""] and "series: 3" in say, "kept: a series by Alt+J: %s" % a)
        p = [pixels(out, "kept-" + n, 800, 600) for n in ("wrap2", "merged")]
        check(None not in p and p[0] != p[1], "kept: ... a picture of them")
        a = ask(out, "kept.zsheet", "edit H30\nshow H30")
        check(a[:1] == ["=PMT(1%,12,-1000)"] and a[1].startswith("88.8487") and "the functions' part loaded" in say, "kept: a function of the part loaded for it: %s" % a)
        a = ask(out, "kept.zsheet", "edit H31\nshow H31")
        check(a == ['=SUMPRODUCT((H2:H4="tue")*7)', "7"], "kept: SUMPRODUCT with a condition: %s" % a)
        i = max([0] + [i for i, x in enumerate(say) if x.startswith("saved kept.zsheet")])
        check(any(x.startswith("opened kept.zsheet") for x in say[i:]), "kept: File, Recent opens it again")
        u = open(out + "/recent.txt").read()
        check(u.startswith("/root/zo/kept.zsheet\n") and u.count("/kept.zsheet") == 1 and ("chart" in parts or u.count("\n") == 1), "kept: the file of recent documents, the newest first, once: %r" % u)     # (the parts before it in the same boot opened some too)
        u = open(out + "/unsaved.txt").read()
        check("not found" not in u and "zenith-sheet-" not in u, "kept: no copy is left after it: %s" % u[-200:])
        p = [pixels(out, "kept-" + n, 800, 600) for n in ("asked", "back")]
        check(None not in p and p[0] != p[1], "kept: pictures of the question and of the work back")
    if "small" in parts:
        check(pixels(out, "small-budget", 640, 256) is not None, "small: a picture at 640 x 256")
        check(has("found A7") and has("found A6"), "small: a text found, with and without capitals")
        check(has("bar Undone: Sort up"), "small: the block sorted by the cursor's column, and undone")
        i = say.index("found A6") if "found A6" in say else len(say)
        check("bar Copied" in say[i:], "small: an area gone to by its name, copied")
        q = [x for x in say if x.startswith("replace in ")]
        check(len(q) >= 3 and any(x.startswith("replaced '0' by '1' in ") and x.endswith(" 0 refused") for x in say) and has("bar Undone: Replace all"), "small: replaced in the chosen cells: one passed over, one, all; undone: %s" % q)
    if "floor" in parts:
        check(any(re.match(r"opened ten.xlsx: 1 sheets, 2500 rows, 4 columns", x) for x in say) and has("A1 '41' shows '41'") and has("saved ten.xlsx in"),
              "floor: 10000 cells of an .xlsx opened, one changed, saved")
        check(has("huge.xlsx: not enough memory for this document"), "floor: a document too large for the machine: said, nothing else harmed")
        for m in re.finditer(r"(?m)^(?:Mem|Fast|Chip|fast|chip|total|free).*$", log):
            print("  " + m.group(0))
    if "chip" in parts:
        check(sum("A1 '99.5' shows '99.5'" in x for x in say) >= 3 and sum("A2 '=B4*2' shows '56900'" in x for x in say) >= 3, "chip: a cell typed under zdesk at 4, 8 and 16 colours")
        check(sum("the charts' part loaded" in x for x in say) >= 3, "chip: charts drawn at 4, 8 and 16 colours")
        for n in [a + b for a in ("chip4", "chip8", "chip16") for b in ("", "-columns", "-bars", "-lines", "-pie", "-filter")]:
            check(os.path.exists("%s/zo-%s.png" % (out, n)), "chip: a photograph of the screen, %s" % n[4:])
    check("displayd: refused" not in log and "refused a drawing order" not in log, "no drawing order refused")


def main():
    if sys.argv[1] == "data":
        data(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "script":
        print(script(sys.argv[2]))
    else:
        run_check(sys.argv[2], sys.argv[3], sys.argv[4:])
        print("office-test: %d passed, %d failed" % (passes, fails))
        sys.exit(1 if fails else 0)


main()
