#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/write-test.sh's documents, scripts and checks (DESIGN D127 6.4, docs/d127-office.md 20-21).

    write-check.py data WRITE DIR           the documents, made by tools/write-host-test.c's program WRITE
    write-check.py script rtg|small|files|spell|speed|chip|floor    ztgallery's script for a run on a card, serial-tap's for the chipset
    write-check.py check OUT SERIAL PART... the checks of the serial output, the saved files and the pictures
"""
import os
import random
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT, ALT = 0x63, 0x60, 0x64
UP, DOWN, RIGHT, LEFT, ESC, F1, F3, F4, F5, F6, F7, F8, F9, RET, DEL, BS, TAB = 0x4C, 0x4D, 0x4E, 0x4F, 0x45, 0x50, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x44, 0x46, 0x41, 0x42
fails = passes = 0


def check(ok, what):
    global fails, passes
    print(("PASS " if ok else "FAIL ") + what)
    if ok:
        passes += 1
    else:
        fails += 1


LETTER = """type Midsummer at the lake\\nAn invitation\\nDear friends, this year we meet at the lake again. Bring something to eat, a towel and good shoes; the path from the road is long and the last part of it goes over the rocks.\\nWhat to bring\\nFood for the table\\nA towel and dry clothes\\nSomething to sit on\\nHow to find us\\nTake the road north from the village and turn left at the red barn. The gate is open from noon. If it rains we are in the boat house, where there is room for everybody and a stove that works most of the time.\\nWelcome!
at 0 0
style Title
at 1 0
style Heading 1
at 3 0
style Heading 2
sel 4 0 6 0
style List
at 7 0
style Heading 2
sel 2 5 2 12
look 4 1 0 0
sel 8 9 8 19
look 8 2 0 0
sel 8 51 8 59
look 80 4 0 1c0392b
at 9 0
para 1 2 0 0 0 0 0 0 0 100 0
at 8 0
para 1 3 0 0 0 0 0 0 0 100 0
hf 4 &P
"""
WORDS = ("the lake is still in the morning and the boats lie upside down on the grass while somebody makes coffee over a fire "
         "that smokes because the wood was left out in the rain and nobody minds very much since the summer is short").split()


def long_doc(pages=100):
    rng = random.Random(3)
    s = []
    n = 0
    while n < pages * 640:             # (about 640 words a page of body text)
        if rng.random() < 0.12:
            s.append("type Chapter %d: %s\\n" % (len(s), " ".join(rng.choice(WORDS) for _ in range(4))))
            s.append("H")
        k = rng.randint(30, 140)
        n += k
        s.append("type %s.\\n" % " ".join(rng.choice(WORDS) for _ in range(k)))
    out, i = [], 0
    heads = []
    for x in s:
        if x == "H":
            heads.append(i - 1)
        else:
            out.append(x)
            i += 1
    return "\n".join(out) + "\n" + "".join("at %d 0\nstyle Heading 1\n" % h for h in heads)


def make(write, d, name, lines):
    r = subprocess.run([write], input=(lines + "\nsave %s/%s\n" % (d, name)).encode(), capture_output=True)
    if r.returncode or r.stdout.strip() or r.stderr.strip():
        sys.exit("write-check: %s: %s %s" % (name, r.stdout[:300], r.stderr[-300:]))


def data(write, d):
    make(write, d, "letter.zwrite", LETTER)
    make(write, d, "letter2.zwrite", LETTER)
    make(write, d, "spell.zwrite", LETTER)
    make(write, d, "long.zwrite", long_doc())
    make(write, d, "ten.zwrite", long_doc(10))
    open(d + "/notes.md", "w").write("# Notes\n\nA **bold** start and an *italic* end.\n\n- one\n- two\n\nDone.\n")
    # a picture: 160 x 100, a slope of colours with a dark frame
    import struct
    import zlib
    rows = b""
    for y in range(100):
        rows += b"\0" + b"".join(bytes((20, 20, 20)) if x < 4 or x > 155 or y < 4 or y > 95 else bytes((x * 255 // 160, 120, 255 - y * 2)) for x in range(160))
    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
    open(d + "/pic.png", "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 160, 100, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    rich = LETTER + "at 2 0\npicture %s/pic.png 2400 1500\nat 9 8\ntable 2 3\ntype first cell\nat 11 0\ntype second\nat 14 0\ntype below it\n" % d
    r = subprocess.run([write], input=(rich + "write %s/rich.docx\nwrite %s/rich.odt\nsave %s/rich.zwrite\n" % (d, d, d)).encode(), capture_output=True)
    if r.returncode or r.stdout.strip() or r.stderr.strip():
        sys.exit("write-check: rich: %s %s" % (r.stdout[:300], r.stderr[-300:]))
    import zipfile
    W = 'xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"'
    body = ('<w:p><w:r><w:t>A document from elsewhere</w:t></w:r><w:r><w:footnoteReference w:id="2"/></w:r></w:p>'
            '<w:p><w:r><w:t>With a comment</w:t></w:r><w:r><w:commentReference w:id="0"/></w:r><w:ins w:id="1"><w:r><w:t> and a change.</w:t></w:r></w:ins></w:p>')
    with zipfile.ZipFile(d + "/hand.docx", "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", "<Types/>")
        z.writestr("word/document.xml", '<?xml version="1.0"?><w:document %s><w:body>%s<w:sectPr><w:pgSz w:w="11906" w:h="16838"/></w:sectPr></w:body></w:document>' % (W, body))
    make(write, d, "svenska.zwrite", "lang sv\ntype En svensk text\\nDet h\u00e4r \u00e4r en text om en j\u00e4rnv\u00e4gsstation och ett sjukhus, med ett felstavat ordd och ett till: hjelp.\nat 0 0\nstyle Heading 1")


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


def alt(letter, pause=120):
    normal, _ = keycodes.keymap("sv")
    return key(normal.index(ord(letter)), ALT, pause)


def dump(name, w, h):
    return ["moveto %d %d" % (w - 6, h - 6), "sleep 60", "dump /root/zw/%s.raw" % name]


def script(part):
    s = ["session", "sleep 1500"]
    run = "run /bin/zenith-write -v -at 30 40 -size 730 500"
    w, h = 800, 600
    if part == "rtg":
        s += [run, "sleep 3000"]
        s += typ("A letter\n") + typ("Dear all, this is typed in Write. ") + ctrl("b") + typ("Bold words") + ctrl("b") + typ(" and plain ones again.\n")
        s += typ("one\ntwo\nthree") + key(UP) * 4 + key(F5, pause=300)            # the first line a heading
        s += key(DOWN) * 2 + alt("l", 300) + key(DOWN) + alt("l", 300) + key(DOWN) + alt("l", 300)       # three list items
        s += dump("rtg-typed", w, h)
        s += ctrl("z", 300) + ctrl("z", 300) + ctrl("y", 300) + ctrl("y", 300)
        s += key(DOWN, CTRL) + typ("\n") + typ("\n") + typ("The end.") + key(LEFT, SHIFT) * 4 + alt("i", 300) + key(RIGHT)
        s += ctrl("s", 600) + typ("/root/zw/typed") + key(RET, pause=1500)                # the chooser: a name
        s += ctrl("p", 600) + key(RET, pause=3000) + ["sleep 600"]
        s += dump("rtg-saved", w, h) + ctrl("w", 600)
        s += [run + " /root/zw/letter.zwrite", "sleep 3500"] + dump("rtg-letter", w, h)
        s += key(DOWN) * 2 + key(LEFT, ALT) + key(RIGHT, CTRL) + key(RIGHT, SHIFT) * 7 + ["sleep 100"] + dump("rtg-chosen", w, h)
        s += typ("everybody") + ["moveto 330 318", "sleep 30", "left 1", "sleep 20", "left 0", "sleep 60"] + typ("XYZ") + dump("rtg-click", w, h)
        s += ctrl("f", 300) + typ("barn") + key(RET, pause=400) + typ("house") + dump("rtg-found", w, h)
        s += ctrl("e", 300) + key(F9, pause=400) + key(F9, pause=400)
        s += key(DOWN, ALT, 500) + key(DOWN, ALT, 500) + key(UP, CTRL, 500)
        s += ctrl("a", 300) + ctrl("c", 300) + key(DOWN, CTRL) + ctrl("v", 600) + key(DOWN, CTRL, 400) + dump("rtg-pasted", w, h)
        s += ctrl("s", 800) + ctrl("w", 600)
        s += [run + " /root/zw/notes.md", "sleep 3000"] + dump("rtg-md", w, h) + key(DOWN, CTRL) + typ("More.") + ctrl("s", 600) + ctrl("w", 600)
        s += [run + " /root/zw/long.zwrite", "sleep 9000"] + dump("rtg-long", w, h) + key(DOWN, CTRL, 3000) + typ("The very end.") + dump("rtg-long-end", w, h) + ctrl("w", 600) + key(LEFT) + key(RET, pause=600)      # (Do not save)
    elif part == "small":
        w, h = 640, 256
        s += ["run /bin/zenith-write -v -at 0 12 -size 620 200 /root/zw/letter.zwrite", "sleep 3500"] + dump("small-letter", w, h)
        s += key(DOWN) * 6 + typ("Hi ") + key(DOWN, ALT, 400) + dump("small-moved", w, h) + ctrl("w", 300) + key(LEFT) + key(RET, pause=600)
    elif part == "speed":
        s += [run + " /root/zw/long.zwrite", "sleep 14000"]
        s += typ("quick brown fox ", 40) * 3 + key(DOWN) * 10 + key(RIGHT) * 20
        s += key(DOWN, ALT, 600) * 3 + typ("typing in the middle of a paragraph ", 40) + key(RET, pause=600) + key(BS, pause=600)
        s += key(DOWN, CTRL, 6000) + typ("the end ", 40) + ctrl("s", 9000) + ctrl("p", 600) + key(RET, pause=20000) + ["sleep 3000"] + ctrl("w", 800)
        s += [run + " /root/zw/ten.zwrite", "sleep 5000"] + typ("ten pages ", 40) + ctrl("w", 300) + key(LEFT) + key(RET, pause=600)
    elif part == "files":
        s += [run + " /root/zw/rich.docx", "sleep 9000"] + dump("files-docx", w, h)
        s += key(DOWN, CTRL, 600) + typ(" Added on the Amiga.") + dump("files-docx-end", w, h) + ctrl("s", 6000) + alt("q", 800) + key(RET, pause=6000) + ctrl("w", 600)
        s += [run + " /root/zw/hand.docx", "sleep 7000"] + dump("files-hand", w, h) + typ("X") + ctrl("s", 1200) + dump("files-ask", w, h) + key(LEFT) + key(LEFT) + key(RET, pause=5000) + ctrl("w", 600)
        s += [run + " /root/zw/rich.zwrite", "sleep 5000"] + dump("files-picture", w, h)
        s += key(DOWN, CTRL, 600) + alt("y", 600) + typ("2 2") + key(RET, pause=1200) + typ("one") + key(TAB, pause=300) + typ("two") + key(TAB, pause=300) + typ("three") + key(TAB, pause=300) + typ("four") + key(TAB, pause=600) + typ("a new row")
        s += dump("files-table", w, h) + ctrl("s", 3000) + ctrl("p", 800) + key(RET, pause=9000) + ["sleep 2000"] + ctrl("w", 600)
    elif part == "spell":
        s += [run + " /root/zw/spell.zwrite", "sleep 4000"] + key(F7, pause=2500) + key(DOWN, CTRL, 600) + typ(" Thiss is a smal tezt.", 40) + ["sleep 1500"] + dump("spell-marks", w, h)
        s += key(UP, CTRL, 600) + key(F8, pause=1500) + key(F7, SHIFT, 4000) + dump("spell-suggest", w, h) + typ("1") + ["sleep 600"]
        s += key(F8, pause=1500) + alt("a", 1500) + key(F8, pause=1500) + dump("spell-next", w, h) + ctrl("s", 2000) + ctrl("w", 600)
        s += [run + " /root/zw/svenska.zwrite", "sleep 6000"] + dump("spell-sv", w, h) + key(F8, pause=2500) + key(F7, SHIFT, 6000) + dump("spell-sv-suggest", w, h) + typ("1") + ["sleep 600"] + ctrl("s", 2000) + ctrl("w", 600)
    else:
        if True:
            s = []

            def keys(t):
                return ["send gcontest keys %s\\r" % line for line in keycodes.codes(t, "sv", 40).split("\n") if line]
            if part == "floor":         # zdesk, 8 colours, 4 MB: a letter, then 100 pages
                s += ["send echo desktop-depth 3 > /etc/screen; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zdf.log 2>&1 &\\r", "sleep 14", "send free\\r", "sleep 3",
                      "send zenith-write -v /root/zw/letter.zwrite > /tmp/zf.log 2>&1 &\\r", "sleep 40", "send free\\r", "sleep 3"]
                s += [x for line in keys("On four megabytes. ") for x in (line, "sleep 5")] + ["shot floor", "send gcontest keys 63 21 a1 e3\\r", "sleep 20", "send gcontest keys 63 11 91 e3\\r", "sleep 8"]
                s += ["send zenith-write -v /root/zw/long.zwrite > /tmp/zh.log 2>&1 &\\r", "sleep 120", "send free\\r", "sleep 3", "shot floor-long",
                      "send gcontest keys 63 4d cd e3\\r", "sleep 60", "send free\\r", "sleep 3", "shot floor-long-end", "send cat /tmp/zf.log /tmp/zh.log\\r", "sleep 4"]
                return "\n".join(s)
            for depth, n in ((2, "4"), (3, "8"), (4, "16")):
                s += ["send echo desktop-depth %d > /etc/screen; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zd%s.log 2>&1 &\\r" % (depth, n), "sleep 14",
                      "send zenith-write -v /root/zw/letter2.zwrite > /tmp/zs%s.log 2>&1 &\\r" % n, "sleep 45", "shot chip%s" % n]
                s += [x for line in keys("Hello ") for x in (line, "sleep 5")]
                s += ["send gcontest keys %02x %02x\\r" % (DOWN, DOWN | 0x80), "sleep 3"] * 2 + ["send gcontest keys 60 4e ce 4e ce 4e ce 4e ce 4e ce e0\\r", "sleep 5", "shot chip%s-typed" % n]
                s += ["send gcontest keys 63 4d cd e3\\r", "sleep 8"] + [x for line in keys(" Bye.") for x in (line, "sleep 5")] + ["shot chip%s-end" % n]
                s += ["send gcontest keys 63 21 a1 e3\\r", "sleep 10", "send gcontest keys 63 11 91 e3\\r", "sleep 6", "send cat /tmp/zs%s.log\\r" % n, "sleep 3"]
            return "\n".join(s)
    s += ["sleep 200", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 9000", "endall", "sleep 600", "quit"]        # (endall: a session that waits for an unsaved window would wait for ever; the check says so)
    return "\n".join(s)


def ask(out, name, lines):
    """what the host's program finds in a file the Amiga saved"""
    r = subprocess.run([out + "/write"], input=("load %s/%s\n%s\n" % (out, name, lines)).encode(), capture_output=True)
    return r.stdout.decode(errors="replace").split("\n")[:-1]


def pixels(out, name, w, h):
    try:
        d = open("%s/%s.raw" % (out, name), "rb").read()
    except OSError:
        return None
    return [d[i + 1:i + 4] for i in range(0, w * h * 4, 4)] if len(d) >= w * h * 4 else None


def ink(px, w, x0, y0, x1, y1):
    """how many dark pixels a part of a picture has"""
    return sum(1 for y in range(y0, y1) for x in range(x0, x1) if sum(px[y * w + x]) < 300)


def title_rows(png):
    """rows of the photograph with the title's ink ("Midsummer" at the paper's top; the desktop's font gives about 18)"""
    if not os.path.exists(png):
        return 0
    from PIL import Image
    p = Image.open(png).convert("L").crop((500, 260, 700, 335))
    return sum(min(p.crop((0, y, 200, y + 1)).getdata()) < 90 for y in range(p.height))


def run_check(out, serial, parts):
    log = open(serial, encoding="utf-8", errors="replace").read()
    check("windows have not closed" not in log, "Log out: every window had closed")
    say = [m.group(1) for m in re.finditer(r"zenith-write: (.*)", log)]
    for x in say:
        if not x.startswith("key to"):
            print("  " + x)
    keys = sorted(int(m.group(1)) for m in (re.match(r"key to screen (\d+) us", x) for x in say) if m)
    if keys:
        print("  a key to the screen: median %.1f ms, 90%% under %.1f ms, slowest %.1f ms (%d keys; an emulator's figure)" %
              (keys[len(keys) // 2] / 1000, keys[len(keys) * 9 // 10] / 1000, keys[-1] / 1000, len(keys)))
    has = lambda x: any(x in y for y in say)
    if "rtg" in parts:
        t = ask(out, "typed.zwrite", "text\ndump")
        check(t[:6] == ["A letter", "Dear all, this is typed in Write. Bold words and plain ones again.", "one", "two", "three", "The end."], "rtg: a letter typed and saved; Return in an empty list item ends the list: %s" % t[:6])
        d = [x for x in t if "|" in x]
        check(len(d) >= 6 and d[0].startswith("Heading 1|") and "[Go 22 1 0 0]Bold words[Go 22 0 0 0] and plain" in d[1] and all(" l1.0 " in x for x in d[2:5]) and " l0.0 " in d[5] and "[Go 22 2 0 0]end." in d[5],
              "rtg: its heading, bold words, list and italic end are in the file: %s" % [x[:60] for x in d[:7]])
        check(has("bar Saved typed.zwrite") and has("bar typed.pdf: 1 page"), "rtg: saved through the chooser, and as a PDF")
        pdf = out + "/typed.pdf"
        if os.path.exists(pdf):
            r = subprocess.run(["pdftotext", "-layout", pdf, "-"], capture_output=True, text=True)
            check("Dear all, this is typed in Write. Bold words and plain ones again." in r.stdout and "A letter" in r.stdout, "rtg: the PDF made on the Amiga has the text (poppler reads it)")
        else:
            check(False, "rtg: typed.pdf is not there")
        t = ask(out, "letter.zwrite", "text")
        check(len(t) >= 19 and "Dear everybody" in t[2] and "XYZ" in "".join(t) and "red house" in "".join(t), "rtg: a word chosen and typed over, a click and typing, a word found and typed over: %s" % t[2][:50])
        check("\n".join(t).count("Midsummer at the lake") == 2, "rtg: everything copied and pasted at the end: %s" % [x[:24] for x in t if x.startswith("Mid")])
        check(has("bar Saved notes.md") or has("bar Saved as Markdown"), "rtg: a Markdown file opened, changed, saved")
        try:
            md = open(out + "/notes.md").read()
        except OSError:
            md = ""
        check(md.startswith("# Notes\n\nA **bold** start and an *italic* end.\n\n- one\n- two\n\nDone.More.\n"), "rtg: the Markdown file is as it was, with what was typed: %r" % md[:90])
        check(any(re.match(r"opened long.zwrite: \d+ paragraphs", x) for x in say) and any(re.match(r"pages (9\d|1\d\d)$", x) for x in say), "rtg: 100 pages opened, their pages counted while waiting")
        for n in ("rtg-typed", "rtg-saved", "rtg-letter", "rtg-chosen", "rtg-click", "rtg-found", "rtg-pasted", "rtg-md", "rtg-long", "rtg-long-end"):
            px = pixels(out, n, 800, 600)
            check(px is not None and ink(px, 800, 60, 160, 760, 520) > 300, "rtg: the picture %s has text on its paper" % n)
        check(sum(x == "closed" for x in say) >= 4, "rtg: the windows closed")
    if "small" in parts:
        for n in ("small-letter", "small-moved"):
            px = pixels(out, n, 640, 256)
            check(px is not None and ink(px, 640, 20, 60, 600, 200) > 200, "small: the picture %s has text" % n)
    if "speed" in parts:
        for x in say:
            if x.startswith("opened") or x.startswith("shown") or x.startswith("saved") or x.startswith("pdf") or x.startswith("pages"):
                print("  speed: " + x)
        check(len(keys) > 50, "speed: keys timed (%d)" % len(keys))
    if "chip" in parts:
        check(sum(x.startswith("opened letter2.zwrite") for x in say) >= 3, "chip: the document opened under zdesk at 4, 8 and 16 colours")
        check(sum("Bye.\"" in x or x.startswith("saved letter2.zwrite") for x in say) >= 3, "chip: typed in and saved at each")
        for n in [a + b for a in ("chip4", "chip8", "chip16") for b in ("", "-typed", "-end")]:
            check(os.path.exists("%s/zw-%s.png" % (out, n)), "chip: a photograph of the screen, %s" % n[4:])
        for n in ("chip4", "chip8", "chip16"):
            t = title_rows("%s/zw-%s.png" % (out, n))
            check(t >= 28, "chip: the title in its own font, not the desktop's (%s colours: %d rows of ink)" % (n[4:], t))
    if "floor" in parts:
        check(has("opened long.zwrite") and has("saved letter.zwrite"), "floor: a letter changed and saved, 100 pages opened on 4 MB")
        for m in re.finditer(r"(?m)^(?:Mem|Fast|Chip|fast|chip|total|free).*$", log):
            print("  floor: " + m.group(0))
    if "files" in parts:
        t = ask(out, "rich.zwrite", "open %s/rich.docx\ntext\ndump\nopen %s/rich.odt\ntext" % (out, out))
        k = t.index("--") if "--" in t else 0
        check(k > 8 and t[0] == "Midsummer at the lake" and any(x.endswith("Welcome! Added on the Amiga.") or "Added on the Amiga." in x for x in t[:k]) and "first cell" in t[:k] and "below it" in t[:k],
              "files: a .docx opened, typed in and saved on the Amiga is read here: %s" % t[k - 3:k])
        d = [x for x in t if "|" in x]
        check(any("[obj 2400x1500 " in x for x in d) and sum(" t1.0." in x for x in d) == 3 and any(x.startswith("Title|") for x in d), "files: its picture, its table and its styles are in the saved file")
        t2 = t[t.index("--") + 1:] if "--" in t else []
        t2 = t2[len([x for x in t2 if "|" in x or x.startswith("paper") or x.startswith("hf")]):]
        check("Added on the Amiga." in " ".join(t2) and "first cell" in t2, "files: saved for LibreOffice from the same window: %s" % [x for x in t2 if "Amiga" in x][:1])
        check(any("Not shown here: footnotes, comments, tracked changes" in x for x in say) and any("hand.docx loses what Write does not keep: footnotes" in x for x in say) and any("Saved hand.docx" in x for x in say),
              "files: what a file has that Write does not keep is said at opening, asked about before saving over it")
        t = ask(out, "rich.zwrite", "open %s/hand.docx\ntext" % out)
        check(t[:2] == ["XA document from elsewhere", "With a comment and a change."], "files: that file saved over: %s" % t[:2])
        if shutil.which("soffice"):
            r = subprocess.run(["soffice", "--headless", "-env:UserInstallation=file://%s/lo-profile" % out, "--convert-to", "txt:Text", "--outdir", out + "/lo", out + "/rich.docx"], capture_output=True, timeout=300)
            try:
                lt = open(out + "/lo/rich.txt", encoding="utf-8-sig").read()
            except OSError:
                lt = ""
            check("Midsummer at the lake" in lt and "Added on the Amiga." in lt and "first cell" in lt, "files: LibreOffice reads the .docx the Amiga saved")
        for n in ("files-docx-end", "files-table"):     # (scrolled by a copy: the focus frame's round corner stayed in the margin)
            px = pixels(out, n, 800, 600)
            check(px is not None and len({bytes(px[y * 800 + x]) for y in range(135, 515) for x in range(37, 47)}) == 1, "files: nothing left in the margin after scrolling (%s)" % n)
        t = ask(out, "rich.zwrite", "text\ndump")
        d = [x for x in t if "|" in x]
        cells = [x.split("|")[-1].split("]")[-1] for x in d if " t2." in x]
        check(cells == ["one", "two", "three", "four", "a new row", ""], "files: a table made on the Amiga, Tab from cell to cell, a row added after the last: %s" % cells)
        pdf = out + "/rich.pdf"
        if os.path.exists(pdf):
            r = subprocess.run(["pdftotext", "-layout", pdf, "-"], capture_output=True, text=True)
            r2 = subprocess.run(["pdfimages", "-list", pdf], capture_output=True, text=True)
            check("Midsummer at the lake" in r.stdout and "a new row" in r.stdout and " image " in r2.stdout, "files: the PDF has the text, the table's words and the picture")
        else:
            check(False, "files: rich.pdf is not there")
        px = pixels(out, "files-picture", 800, 600)
        col = sum(1 for p in px if p[1] == 120 and p[0] != p[2]) if px else 0
        check(col > 3000, "files: the picture is on the screen (%d of its pixels)" % col)
        for n in ("files-docx", "files-docx-end", "files-hand", "files-ask", "files-table"):
            px = pixels(out, n, 800, 600)
            check(px is not None and ink(px, 800, 60, 160, 760, 520) > 300, "files: the picture %s has text" % n)
    if "spell" in parts:
        check(has("bar Spelling is checked in English") and any(re.match(r"spelling en: \d+ bytes in \d+ ms", x) for x in say), "spell: turned on, the English dictionary opened")
        px = pixels(out, "spell-marks", 800, 600)
        if px:                          # the title's line: the first ink on the paper is as tall as 26 points are (2026-12-26: drawn in the
            rows = [any(sum(px[y * 800 + x]) < 200 for x in range(140, 640)) for y in range(118, 260)]      # italic 11 loaded after its font)
            a = rows.index(True) if True in rows else 0
            tall = (rows[a:] + [False]).index(False)
            check(tall >= 15, "spell: the title is drawn in its own font, %d lines tall" % tall)
        red = sum(1 for p in px if p[0] > 180 and p[1] < 80 and p[2] < 80) if px else 0
        check(red > 40, "spell: wrong words have a wavy red line (%d red pixels)" % red)
        check(any(re.match(r"suggest Thiss: [1-9]\d* in \d+ ms", x) for x in say) and has("bar This"), "spell: the next wrong word found, suggestions shown, the first taken")
        check(has("is in your own word list now"), "spell: a word added to the user's list")
        t = ask(out, "spell.zwrite", "text")
        check(any("This is a smal" in x for x in t), "spell: the corrected text is in the saved file: %s" % [x[-40:] for x in t if "smal" in x])
        check(any(re.match(r"spelling sv: \d+ bytes in \d+ ms", x) for x in say), "spell: a Swedish document opens the Swedish dictionary")
        px = pixels(out, "spell-sv", 800, 600)
        red = sum(1 for p in px if p[0] > 180 and p[1] < 80 and p[2] < 80) if px else 0
        check(red > 20, "spell: its two wrong words are marked (%d red pixels)" % red)
        t = ask(out, "svenska.zwrite", "text")
        check(any("ett felstavat ord och" in x or "ett felstavat ordet och" in x or ("ordd" not in x and "felstavat" in x) for x in t), "spell: a Swedish suggestion taken: %s" % [x[40:110] for x in t if "felstavat" in x])
        for x in say:
            if x.startswith("spelling") or x.startswith("suggest"):
                print("  spell: " + x)
    print("write-check: %d passed, %d failed" % (passes, fails))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1] == "data":
        data(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "script":
        print(script(sys.argv[2]))
    else:
        sys.exit(run_check(sys.argv[2], sys.argv[3], sys.argv[4:]))
