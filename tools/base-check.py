#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/base-test.sh's databases, scripts and checks (DESIGN D127 19, docs/d127-office.md).

    base-check.py data BASE DIR PART...      the databases, made by tools/base-host-test.c's program BASE
    base-check.py script rtg|big|small|speed|chip|floor   ztgallery's script for a run on a card, serial-tap's for the chipset
    base-check.py check OUT SERIAL PART...   the checks of the serial output, the files written and the pictures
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
UP, DOWN, RIGHT, LEFT, ESC, F2, F3, F4, F5, F6, F7, RET, DEL, TAB, SPACE = 0x4C, 0x4D, 0x4E, 0x4F, 0x45, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x44, 0x46, 0x42, 0x40
fails = passes = 0
RUN = "run /bin/zenith-base -v -at 30 40 -size 730 480"


def check(ok, what):
    global fails, passes
    print(("PASS " if ok else "FAIL ") + what)
    if ok:
        passes += 1
    else:
        fails += 1


def base(prog, lines):
    r = subprocess.run([prog, "base"], input="\n".join("\t".join(str(x) for x in line) for line in lines) + "\n", capture_output=True, text=True)
    if r.returncode or r.stderr:
        sys.exit("base-check: %s" % r.stderr[-300:])
    return r.stdout.split("\n")[:-1]


COLL = [("template", 1), ("add", "Artists", "Kraftwerk|Germany"), ("add", "Artists", "abba|Sweden"), ("add", "Artists", "Åsa Öst|Sweden"),
        ("add", "Records", "Autobahn|Kraftwerk|1974|LP|Electronic|5|1999-03-04|120,50|yes|"),
        ("add", "Records", "Arrival|abba|1976|LP|Pop|4|24/12/2001|45|no|Bought in Umeå"),
        ("add", "Records", "Computer World|Kraft|1981|CD|Electronic|5||99.9||"),
        ("add", "Records", "Ångest|Åsa|2001|Cassette|Other||2002-02-28|0,5|x|"),
        ("add", "Records", "The Man-Machine|Kraftwerk|1978|LP|Electronic|5|2003-05-17|150|no|")]


def data(prog, d, parts):
    base(prog, [("new", d + "/coll.zbase")] + COLL + [("show", "Records", "Title", 0)])
    for f in os.listdir(d):
        if f.endswith("-j"):
            os.remove(d + "/" + f)
    open(d + "/coll.zbase-l", "w").write("1\n")       # (a lock left by a power cut: its number is another program's now)
    open(d + "/towns.csv", "w").write("Town;People;Founded;Seen\nUmeå;91916;1622-06-22;yes\nMalmö;357377;1275-01-01;no\nKiruna;17002;1900-04-27;yes\n")
    if {"big", "speed", "floor"} & set(parts):
        o = base(prog, [("new", d + "/big.zbase", 256), ("template", 1), ("fill", "Artists", 20, 1), ("fill", "Records", 100000, 2), ("index", "Records", "Title", 1), ("tables",), ("check",)])
        if o[-1] != "check sound":
            sys.exit("base-check: the big database: %s" % o[-3:])
        os.remove(d + "/big.zbase-j")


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
        out.append("sleep %d" % (wait * 6 if ch in "\n\t" else wait))
    return out


def key(code, mod=None, pause=60):
    return ["key 0x%02x%s" % (code, " 0x%02x" % mod if mod else ""), "sleep %d" % pause]


def ctrl(letter, pause=120):
    normal, _ = keycodes.keymap("sv")
    return key(normal.index(ord(letter)), CTRL, pause)


def alt(letter, pause=300):
    normal, _ = keycodes.keymap("sv")
    return key(normal.index(ord(letter)), ALT, pause)


def dump(name, w, h):
    return ["moveto %d %d" % (w - 6, h - 6), "sleep 60", "dump /root/zb/%s.raw" % name]


def click(x, y, pause=300):
    return ["moveto %d %d" % (x, y), "sleep 60", "left 1", "sleep 30", "left 0", "sleep %d" % pause]


def script(part):
    s = ["session", "sleep 1500"]
    w, h = 800, 600
    if part == "rtg":
        s += [RUN, "sleep 3500"] + dump("rtg-start", w, h)
        s += key(LEFT) * 2 + key(RET, pause=1200) + key(DOWN) + dump("rtg-template", w, h) + key(RET, pause=1500) + key(RET, pause=3500)      # the bar: From a template; the collection; the file's name as offered
        s += key(F6, pause=600) + typ("Kraftwerk\tGermany\t\t") + typ("abba\tSweden\t\t") + typ("Åsa Öst\tSweden\t\t") + key(F6, pause=600)
        s += typ("Autobahn\tkraft\t1974\tLP\tElectronic\t5\t1999-03-04\t120,50\t") + key(SPACE, pause=300) + key(TAB) * 2
        s += typ("Arrival\tabba\t1976\tLP\tPop\t4\t24/12/2001\t45\t") + key(TAB) * 2
        s += typ("Computer World\tKraftwerk\t1981\tCD\tSynth\t5\t\t99.9\t") + key(TAB) * 2
        s += typ("Bad\tnobody") + key(RET, pause=400) + dump("rtg-refused", w, h) + key(ESC, pause=200)
        s += ctrl("d", 500) + ctrl("z", 500) + ctrl("y", 500) + dump("rtg-table", w, h)
        s += key(UP) * 2 + key(RIGHT) * 2 + key(F4, pause=900) + dump("rtg-choose", w, h) + key(DOWN) * 2 + key(RET, pause=600)      # Format of the second record: Single
        s += ctrl("z", 500) + key(LEFT) * 3 + alt("s", 800) + key(RIGHT) * 3 + ctrl("l", 800) + dump("rtg-query", w, h)
        s += ctrl("s", 300) + typ("The LPs\n") + alt("a", 600) + alt("t", 900) + dump("rtg-totals", w, h) + key(ESC, pause=500)
        s += key(F7, pause=600) + dump("rtg-form", w, h) + key(DOWN, ALT, 400) + key(DOWN) * 7 + typ("50\n") + key(F7, pause=600)
        s += ctrl("f", 300) + typ("WORLD\n") + ["sleep 500"]
        s += alt("f", 300) + typ("Label\n") + ["sleep 900"] + dump("rtg-kind", w, h) + key(RET, pause=900) + typ("Kling Klang\n") + ["sleep 300"] + dump("rtg-field", w, h)
        s += alt("q", 900) + key(RET, pause=900) + dump("rtg-saved", w, h) + alt("a", 600)
        s += click(430, 190) + typ("1982\n") + click(61, 79, 900) + click(61, 79, 900)      # the pointer: the third row's year; the tool Form, twice
        s += key(F7, pause=700) + ctrl("p", 900) + key(RET, pause=6000) + key(F7, pause=700)      # one record's form as PDF
        for k in (ctrl("e", 900), alt("e", 900), alt("x", 900), alt("o", 900), ctrl("p", 900)):
            s += k + key(RET, pause=6000)
        s += ctrl("w", 1200)
        s += [RUN + " /collection.zbase /root/zb/towns.csv", "sleep 5000"] + dump("rtg-read", w, h) + key(RIGHT) + alt("z", 800) + ctrl("w", 1200)
        for n in ("zsheet", "xlsx", "ods"):       # what was written for the other programs read back into new tables
            s += [RUN + " /collection.zbase /Records." + n, "sleep 9000"] + ctrl("w", 1200)
        s += [RUN, "sleep 4000"] + key(F6, pause=600) + dump("rtg-again", w, h) + ctrl("w", 1200)
    elif part in ("big", "speed"):
        v = " -v" if part == "speed" else ""
        ks = keycodes.keymap("sv")[0]
        s += [RUN + v + " /root/zb/big.zbase", "sleep 6000"] + key(F6, pause=4000) + key(DOWN, CTRL, 4000) + dump("big-end", w, h)
        s += key(UP, CTRL, 2500) + key(DOWN) * 8 + key(DOWN, ALT, 1500) * 3 + key(UP) * 4
        s += alt("s", 8000) + key(DOWN, CTRL, 4000) + dump("big-title", w, h) + key(UP, CTRL, 3000)       # by Title: its index is there
        s += key(RIGHT) * 2 + typ("12345\n") + ["sleep 9000"] + key(UP) + typ("77\n") + ["sleep 5000"] + ctrl("z", 6000) + dump("big-typed", w, h)
        if part == "speed":             # what reads all 100,000: sleeps as long as a 14 MHz 68EC020 needs
            s += ["key 0x%02x 0x%02x" % (ks.index(ord("s")), ALT), "sleep 2400000"] + dump("big-year", w, h)       # by Year: its index is made
            s += ctrl("f", 300) + typ("zorro copper 9\n") + ["sleep 500000"] + key(F3, pause=5000) + dump("big-found", w, h)
            s += key(RIGHT) + ["key 0x%02x 0x%02x" % (ks.index(ord("l")), CTRL), "sleep 200000"] + dump("big-query", w, h)
            s += ["key 0x%02x 0x%02x" % (ks.index(ord("t")), ALT), "sleep 300000"] + dump("big-totals", w, h)
        s += ctrl("w", 2500)
    elif part == "small":
        w, h = 640, 256
        s += ["run /bin/zenith-base -v /root/zb/coll.zbase", "sleep 4000"] + key(F6, pause=800) + dump("small-table", w, h)
        s += ["run /bin/zenith-base -v /root/zb/coll.zbase", "sleep 4000"] + dump("small-second", w, h) + ctrl("w", 1500)       # a second window on it: refused
        s += key(F7, pause=800) + dump("small-form", w, h) + key(DOWN, ALT, 500) + key(F7, pause=800)
        s += key(RIGHT) * 3 + ctrl("l", 900) + dump("small-query", w, h) + alt("t", 900) + dump("small-totals", w, h) + ctrl("w", 1200)
    else:
        s = []

        def keys(t):
            return ["send gcontest keys %s\\r" % line for line in keycodes.codes(t, "sv", 40).split("\n") if line]
        if part == "floor":
            s += ["send echo desktop-depth 3 > /etc/screen; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zdf.log 2>&1 &\\r", "sleep 14", "send free\\r", "sleep 3",
                  "send zenith-base -v /root/zb/big.zbase > /tmp/zf.log 2>&1 &\\r", "sleep 40", "send gcontest keys 55 d5\\r", "sleep 20", "send free\\r", "sleep 3",
                  "send gcontest keys 63 4d cd e3\\r", "sleep 15", "shot floor-end", "send gcontest keys 4e ce 4e ce\\r", "sleep 5", "send gcontest keys 64 21 a1 e4\\r", "sleep 600",
                  "shot floor-year", "send free\\r", "sleep 3", "send gcontest keys 63 11 91 e3\\r", "sleep 20", "send cat /tmp/zf.log\\r", "sleep 4"]
            return "\n".join(s)
        for depth, n in ((2, "4"), (3, "8"), (4, "16")):
            s += ["send echo desktop-depth %d > /etc/screen; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zd%s.log 2>&1 &\\r" % (depth, n), "sleep 14",
                  "send cp /root/zb/coll.zbase /root/c%s.zbase; zenith-base -v /root/c%s.zbase > /tmp/zb%s.log 2>&1 &\\r" % (n, n, n), "sleep 25",
                  "send gcontest keys 55 d5\\r", "sleep 6", "shot chip%s" % n, "send gcontest keys 63 4d cd e3\\r", "sleep 5"]         # F6: Records; Ctrl+Down: the last row
            s += ["send gcontest keys 4d cd\\r", "sleep 4"] + [x for line in keys("Tago Mago\t\t1971\tLP\n") for x in (line, "sleep 5")]
            s += ["shot chip%s-typed" % n, "send gcontest keys 56 d6\\r", "sleep 8", "shot chip%s-form" % n, "send gcontest keys 56 d6\\r", "sleep 6",
                  "send gcontest keys 4c cc 4c cc\\r", "sleep 3", "send gcontest keys 63 28 a8 e3\\r", "sleep 8", "send gcontest keys 64 14 94 e4\\r", "sleep 8", "shot chip%s-totals" % n,
                  "send gcontest keys 63 11 91 e3\\r", "sleep 6", "send cat /tmp/zb%s.log\\r" % n, "sleep 3"]
        return "\n".join(s)
    s += ["sleep 200", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 9000", "endall", "sleep 600", "quit"]        # (endall: a session that waits for an unsaved window would wait for ever; the check says so)
    return "\n".join(s)


def pixels(out, name, w, h):
    try:
        d = open("%s/%s.raw" % (out, name), "rb").read()
    except OSError:
        return None
    return [d[i + 1:i + 4] for i in range(0, w * h * 4, 4)] if len(d) >= w * h * 4 else None


def drawn(out, name, w=800, h=600, least=3):
    p = pixels(out, name, w, h)
    return p is not None and len(set(p[(h // 2) * w + 40:(h // 2) * w + w - 40]) | set(p[(h // 3) * w + 40:(h // 3) * w + w - 40])) >= least


def run_check(out, serial, parts):
    log = open(serial, encoding="utf-8", errors="replace").read()
    check("windows have not closed" not in log, "Log out: every window had closed")
    say = [m.group(1) for m in re.finditer(r"zenith-base: (.*)", log)]
    for x in say:
        if not x.startswith("key to"):
            print("  " + x)
    typing = sorted(int(m.group(1)) for m in (re.match(r"key to screen (\d+) us \(typing\)", x) for x in say) if m)
    move = sorted(int(m.group(1)) for m in (re.match(r"key to screen (\d+) us$", x) for x in say) if m)
    for n, v in (("typed into a field", typing), ("another key", move)):
        if v:
            print("  a key %s to the screen: median %.1f ms, 90%% under %.1f ms (%d keys; an emulator's figure)" % (n, v[len(v) // 2] / 1000, v[len(v) * 9 // 10] / 1000, len(v)))
    has = lambda x: any(x in y for y in say)
    rx = lambda x: [m for m in (re.search(x, y) for y in say) if m]
    prog = out + "/base"
    if "rtg" in parts:
        check(has("pick A new database from a template: 3") and has("opened collection.zbase: 0 tables") and has("table Records: 0 records, 10 fields"), "rtg: an empty start offers the templates; the collection's tables made in a new file")
        check(has("record 1 Name 'Kraftwerk' shows 'Kraftwerk'") and has("record 3 Country 'Sweden' shows 'Sweden'"), "rtg: records typed into a table, Tab from field to field and on to the next row")
        check(has("record 1 Artist 'Kraftwerk' shows 'Kraftwerk'") and has("record 1 Price '120.50' shows '120.50'") and has("record 1 Bought '1999-03-04' shows '1999-03-04'") and
              has("record 1 Lent out 'Yes' shows 'Yes'") and has("record 2 Bought '2001-12-24' shows '2001-12-24'"), "rtg: a link by its name's beginning, a price, dates, yes by the space bar")
        check(has("record 3 Genre 'Synth' shows 'Synth'") and has("bar No record of Artists is called that"), "rtg: a choice that is new is kept; a link to nobody is refused in words and stays open")
        check(has("deleted 1 record") and has("undid 1 record") and has("did again 1 record"), "rtg: a record deleted, brought back, deleted again")
        check(has("pick Format: 5") and has("record 2 Format 'Single' shows 'Single'"), "rtg: a choice taken from its list")
        check(has("sorted by Title in") and has("query: 2 of 3 records") and has("bar The query The LPs is kept"), "rtg: sorted by a field; only this value: a query, kept under a name")
        check(has("totals: 3 of 3 records") and has("view form") and has("record 1 Price '50.00' shows '50.00'"), "rtg: totals; one record as a form, the next record, a field typed there")
        check(has("find 'WORLD': 1 records") and has("found row 3"), "rtg: find, without case")
        check(has("pick The field's kind: 7") and has("field Label (Text) added") and has("shows 'Kling Klang'"), "rtg: a field added and filled")
        check(has("pick Saved queries: 1") and has("query The LPs"), "rtg: the kept query opened from the list")
        check(has("record 3 Year '1982' shows '1982'") and sum(x == "view form" for x in say) >= 2, "rtg: a cell chosen with the pointer and typed into; a tool pressed")
        o = base(prog, [("open", out + "/collection.zbase"), ("show", "Records", "", 0), ("show", "Artists", "", 0), ("runquery", "Records", "The LPs"), ("tables",), ("check",)]) if os.path.exists(out + "/collection.zbase") else ["no file"]
        want = ["1|Autobahn|Kraftwerk|1974|LP|Electronic|5|1999-03-04|50.00|Yes||", "2|Arrival|abba|1976|LP|Pop|4|2001-12-24|45.00|||", "3|Computer World|Kraftwerk|1982|CD|Synth|5||99.90|||Kling Klang"]
        check(o[2:5] == want and o[-1] == "check sound" and "rows 2" in o, "rtg: the database written on the Amiga read on the PC, sound: %s" % o[2:5])
        check(not os.path.exists(out + "/collection.zbase-j"), "rtg: no journal is left beside a database that was closed")
        c = open(out + "/Records.csv").read() if os.path.exists(out + "/Records.csv") else ""
        check(c.split("\n")[:2] == ["Title,Artist,Year,Format,Genre,Rating,Bought,Price,Lent out,Notes,Label", "Arrival,abba,1976,LP,Pop,4,2001-12-24,45.00,,,"] and has("csv Records.csv: 3 records"), "rtg: written as CSV %r" % c[:160])
        z = open(out + "/Records.zsheet", "rb").read() if os.path.exists(out + "/Records.zsheet") else b""
        check(z[:4] == b"FORM" and b"ZSHT" in z[:16] and b"Computer World" in z and b"Kraftwerk" in z and has("sheet Records.zsheet: 3 rows"), "rtg: written as Sheet's document (%d bytes)" % len(z))
        for n, inner in (("Records.xlsx", "xl/worksheets/sheet1.xml"), ("Records.ods", "content.xml")):
            try:
                with zipfile.ZipFile(out + "/" + n) as f:
                    x = b"".join(f.read(k) for k in f.namelist() if k.endswith(".xml")).decode("utf-8", "replace")
            except (OSError, zipfile.BadZipFile) as e:
                x = str(e)
            check("Computer World" in x and "Kling Klang" in x and ("99.9" in x) and inner in x + inner, "rtg: written for %s" % ("Excel" if n.endswith("x") else "LibreOffice"))
        check(any(re.match(r"pdf Records.pdf: 3 rows in \d+ ms$", x) for x in say), "rtg: a PDF made, by the parts loaded for it")
        if shutil.which("pdftotext") and os.path.exists(out + "/Records.pdf"):
            r = subprocess.run(["pdftotext", "-layout", out + "/Records.pdf", "-"], capture_output=True, text=True)
            check("Computer World" in r.stdout and "Kling Klang" in r.stdout and "99.90" in r.stdout and not r.stderr, "rtg: poppler reads the Amiga's PDF %s" % r.stderr[:100])
        check(has("read towns.csv: 3 records, 4 fields") and has("sorted by People down"), "rtg: a CSV read into a new table of the database, sorted")
        check(has("pdf Records.pdf: 11 rows"), "rtg: one record's form as a PDF")
        check(all(has("read Records.%s: 3 records, 11 fields" % n) for n in ("zsheet", "xlsx", "ods")), "rtg: Sheet's document, an .xlsx and an .ods read into new tables")
        check(sum(x.startswith("opened collection.zbase: 6 tables") for x in say) >= 1 and sum(x == "closed" for x in say) >= 6, "rtg: started without a name, the database used last is opened")
        o = base(prog, [("open", out + "/collection.zbase"), ("tables",), ("show", "Records 2", "", 0), ("show", "Records 3", "", 0), ("show", "Records 4", "", 0)]) if os.path.exists(out + "/collection.zbase") else []
        k = [x for x in o if x.startswith("Records 2:")]
        check(bool(k) and k[0].startswith("Records 2: Title(Text) Artist(Text) Year(Number) Format(Text) Genre(Text) Rating(Number) Bought(Date) Price(Number) Lent out(Yes or no) Notes(Text) Label(Text) [3]") and
              o.count("1|Arrival|abba|1976|LP|Pop|4|2001-12-24|45|||") == 3 and o.count("3|Computer World|Kraftwerk|1982|CD|Synth|5||99.9|||Kling Klang") == 3, "rtg: the three tables read back hold what was written, their kinds found: %s" % (k[:1] + [x for x in o if x.startswith("1|")]))
        o = base(prog, [("open", out + "/collection.zbase"), ("show", "towns", "People", 1)]) if os.path.exists(out + "/collection.zbase") else []
        check(o[2:5] == ["2|Malmö|357377|1275-01-01|No", "1|Umeå|91916|1622-06-22|Yes", "3|Kiruna|17002|1900-04-27|Yes"], "rtg: the table read from the CSV, its kinds found: %s" % o[2:5])
        for n in ("rtg-table", "rtg-form", "rtg-totals", "rtg-query", "rtg-choose"):
            check(drawn(out, n), "rtg: the picture %s is drawn" % n)
    if "big" in parts or "speed" in parts:
        m = rx(r"opened big.zbase: 2 tables, (\d+) pages in (\d+) ms")
        check(bool(m) and has("table Records: 100000 records"), "big: 100,000 records opened%s" % (" in %s ms (%s pages; an emulator's figure)" % (m[0].group(2), m[0].group(1)) if m else ""))
        heavy = ("sorted by Year", "find 'zorro copper 9': \\d+ records", "query: \\d+ of 100000 records", "totals: \\d+ of 100000 records") if "speed" in parts else ()
        for k in ("sorted by Title", "record \\d+ Year '12345' shows '12345'") + heavy:
            v = rx(r"%s.* in (\d+) ms" % k)
            check(bool(v), "big: %s%s" % (k.replace("\\d+", "N"), ": %s ms (an emulator's figure)" % v[0].group(1) if v else ""))
        check(has("undid 1 record") and drawn(out, "big-end") and drawn(out, "big-typed"), "big: a record changed and the change undone; the pictures are drawn")
    if "small" in parts:
        check(has("table Records: 5 records, 10 fields") and has("query: 3 of 5 records") and has("totals: 3 of 5 records"), "small: a database made on the PC opened on 640 x 256, a query, its totals")
        check(has("bar coll.zbase is open in another Base window") and sum(x.startswith("opened coll.zbase") for x in say) == 1, "small: a second Base on an open database is refused; a lock left by a power cut is taken")
        check(sum(x == "closed" for x in say) == 2 and say.index("closed") < next((i for i, x in enumerate(say) if x == "view form"), 0), "small: Ctrl+W closes the window that has no database")
        check(not os.path.exists(out + "/coll.zbase-l") and not os.path.exists(out + "/coll.zbase-j"), "small: no lock and no journal left beside the closed database")
        for n in ("small-table", "small-form", "small-totals"):
            check(drawn(out, n, 640, 256), "small: the picture %s is drawn" % n)
    if "chip" in parts:
        for n in ("4", "8", "16"):
            k = sum("record 6 Format 'LP' shows 'LP'" in x for x in say)
            check(k >= 1 and has("record 6 Title 'Tago Mago' shows 'Tago Mago'"), "chip, %s colours: a record typed into the last row" % n)
        check(sum(x.startswith("query: 1 of 6 records") for x in say) >= 3 and sum(x.startswith("totals: 1 of 6 records") for x in say) >= 3 and sum(x == "view form" for x in say) >= 3, "chip: the form, a query and its totals at 4, 8 and 16 colours")
    if "floor" in parts:
        check(has("table Records: 100000 records") and has("sorted by Year"), "floor: 100,000 records opened and sorted by a new index on 4 MB")
    print("base-test: %d passed, %d failed" % (passes, fails))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1] == "data":
        data(sys.argv[2], sys.argv[3], sys.argv[4:])
    elif sys.argv[1] == "script":
        print(script(sys.argv[2]))
    else:
        sys.exit(run_check(sys.argv[2], sys.argv[3], sys.argv[4:]))
