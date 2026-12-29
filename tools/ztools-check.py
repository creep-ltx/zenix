#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/ztools-test.sh's scripts and checks (DESIGN D71, docs/d71-zenith-tools.md 9).

    ztools-check.py script THEME W H TOOL...   ztgallery's script for one run (a theme, the tools in turn) on stdout
    ztools-check.py check OUT SERIAL TOOL...   the checks of the serial output and the dumps
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT, AMIGA = 0x63, 0x60, 0x66
fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def typ(text):
    """the text as ztgallery's key lines (Shift where the Swedish keymap needs it)"""
    normal, shifted = keycodes.keymap("sv")
    out = []
    for ch in text:
        if ch == "\n":
            out.append("key 0x44")
        elif ch == " ":
            out.append("key 0x40")
        elif ord(ch) in normal:
            out.append("key 0x%02x" % normal.index(ord(ch)))
        else:
            out.append("key 0x%02x 0x%02x" % (shifted.index(ord(ch)), SHIFT))
        out.append("sleep 40")
    return out


def ctrl(letter):
    normal, _ = keycodes.keymap("sv")
    return ["key 0x%02x 0x%02x" % (normal.index(ord(letter)), CTRL), "sleep 300"]


def dump(name, w, h):
    return ["moveto %d %d" % (w - 10, h - 10), "dump /root/zx/%s.raw" % name]


def calc(theme, w, h):
    s = ["run /bin/zenith-calc -v -at 40 50 -size %d %d" % (min(600, w - 80), min(440, h - 90)), "sleep 3500"]
    s += typ("12*(3+4)-5/2\n") + ["sleep 400"]
    s += typ("0.1+0.2\n") + ["sleep 400"]
    s += typ("2/3\n") + ["sleep 600"]
    s += dump("calc-%s-std" % theme, w, h)
    s += ctrl("p") + typ("0xFF & 0x0F << 4\n") + ["sleep 400"]
    s += ctrl("c") + ["sleep 300"]
    s += dump("calc-%s-prog" % theme, w, h)
    s += ctrl("p") + ctrl("q") + ["sleep 800"]
    return s


def key(code, mod=None, pause=300):
    return ["key 0x%02x%s" % (code, " 0x%02x" % mod if mod else ""), "sleep %d" % pause]


def monitor(theme, w, h):
    s = ["run /bin/sleep 999", "sleep 300",
         "run /bin/zenith-monitor -v -at 40 50 -size %d %d overview" % (min(680, w - 80), min(470, h - 90)), "sleep 4500"]
    s += dump("monitor-%s-over" % theme, w, h)
    s += key(0x52, None, 1500)                  # F3: processes
    s += typ("sleep") + ["sleep 600"]
    s += key(0x4D) + key(0x4D)                  # Down: out of the search; Down: the first row
    s += dump("monitor-%s-proc" % theme, w, h)
    s += key(0x46, None, 600)                   # Del: end it? (asked in the bar)
    s += dump("monitor-%s-ask" % theme, w, h)
    s += key(0x44, None, 3000)                  # Return: End process
    s += key(0x45, None, 300) + key(0x45, None, 300)   # Esc: the search cleared
    s += key(0x53, None, 1500)                  # F4: disks
    s += dump("monitor-%s-disk" % theme, w, h)
    s += key(0x51, None, 300) + ctrl("q") + ["sleep 800"]   # F2: overview (kept for the next start), quit
    return s


def shot(theme, w, h):
    s = ["run /bin/zenith-shot -v -s", "sleep 2500"]
    s += dump("shot-%s-toast" % theme, w, h)
    s += ["sleep 5000"] + dump("shot-%s-after" % theme, w, h)
    s += ["run /bin/sh /root/zx/r-grab-user.sh", "sleep 2500"]
    s += ["run /bin/zenith-shot -v", "sleep 3500"]
    s += dump("shot-%s-start" % theme, w, h)
    s += key(0x53, None, 300)                   # F4: a region
    s += key(0x44, None, 4000)                  # Return: take (the window goes, the screen is shown dimmed)
    s += ["drag 120 160 %d %d" % (w // 2 + 20, h // 2 + 40), "sleep 4000"]
    s += dump("shot-%s-taken" % theme, w, h)
    s += ctrl("s") + ["sleep 1500"] + ctrl("c") + ["sleep 1500"]
    s += dump("shot-%s-saved" % theme, w, h)
    s += ctrl("q") + ["sleep 800"]
    return s


def software(theme, w, h):
    s = ["run /bin/zenith-software -v -at 30 45 -size %d %d installed" % (min(720, w - 60), min(480, h - 80)), "sleep 12000"]
    s += dump("software-%s-inst" % theme, w, h)
    s += typ("zen") + ["sleep 1500"]
    s += dump("software-%s-search" % theme, w, h)
    s += key(0x45) + key(0x45)
    s += key(0x52, None, 2500)                  # F3: available
    s += dump("software-%s-avail" % theme, w, h)
    s += ctrl("u") + ["sleep 12000"]            # Check for updates: zpkg -Sy
    s += dump("software-%s-check" % theme, w, h)
    s += key(0x51, None, 500) + ctrl("q") + ["sleep 800"]
    return s


README = """# Test document

Some *italic* and **bold** text with `code` and a [link to the second](second.md) and <https://example.com>.
A second line of the same paragraph, alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu.

## Lists and tasks

- one
- two **beta**
  - nested under two
1. first
2. second
- [ ] an open task
- [x] a done task

> A quote, with *emphasis* in it,
> and a second line.

```c
int main(void)
{
	return 0;   /* a tab before it */
}
```

| Name | Size | Kind |
|:-----|-----:|:----:|
| alpha | 1 | text |
| beta gamma | 22 | picture |

---

![a small picture](pic.png)

The end, beta.
"""
SECOND = """# The second document

Back to [the first](readme.md#lists-and-tasks).
"""


def data(d):
    open(os.path.join(d, "readme.md"), "w").write(README)
    open(os.path.join(d, "second.md"), "w").write(SECOND)
    from PIL import Image
    im = Image.new("RGB", (160, 90))
    for y in range(90):
        for x in range(160):
            im.putpixel((x, y), (x * 255 // 160, y * 255 // 90, 128))
    im.save(os.path.join(d, "pic.png"))


def batch2_data(d):
    """batch 2's (D71 12): a zip and a tar.gz made here, files to add, a PDF of two pages (written here: Helvetica, a
    path, an inline picture; the word needle on page 2), and with pycairo one with embedded TrueType text"""
    import io, tarfile, zipfile, zlib
    files = {"docs/readme.txt": b"the archive's readme\n" * 20, "docs/notes/todo.txt": b"one\ntwo\n",
             "pic.bin": bytes(range(256)) * 40, "empty.txt": b""}
    with zipfile.ZipFile(os.path.join(d, "test.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        for n, b in files.items():
            z.writestr(n, b)
    with tarfile.open(os.path.join(d, "test.tar.gz"), "w:gz") as t:
        for n, b in files.items():
            ti = tarfile.TarInfo(n); ti.size = len(b); ti.mtime = 1765000000
            t.addfile(ti, io.BytesIO(b))
    open(os.path.join(d, "addme.txt"), "w").write("added from the window\n")
    pages = [b"BT /F1 28 Tf 72 700 Td (Zenith PDF page one) Tj ET BT /F1 12 Tf 72 660 Td (" +
             b"The quick brown fox jumps over the lazy dog, line after line.) Tj ET 0.2 0.4 0.8 rg 72 400 m 300 400 l "
             b"186 560 l h f 1 0 0 RG 4 w 72 360 m 520 380 l S",
             b"BT /F1 20 Tf 72 700 Td (Page two has the needle in it) Tj ET q 200 0 0 100 72 400 cm BI /W 2 /H 2 "
             b"/CS /RGB /BPC 8 ID \xff\x00\x00\x00\xff\x00\x00\x00\xff\xff\xff\x00 EI Q"]
    objs = [b"<< /Type /Catalog /Pages 2 0 R >>", b"<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>"]
    for i in range(2):
        objs.append(b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents %d 0 R "
                    b"/Resources << /Font << /F1 7 0 R >> >> >>" % (5 + i))
    for c in pages:
        z = zlib.compress(c)
        objs.append(b"<< /Length %d /Filter /FlateDecode >>\nstream\n" % len(z) + z + b"\nendstream")
    objs.append(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    out, offs = b"%PDF-1.4\n", []
    for i, o in enumerate(objs):
        offs.append(len(out))
        out += b"%d 0 obj\n" % (i + 1) + o + b"\nendobj\n"
    x = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objs) + 1) + b"".join(b"%010d 00000 n \n" % o for o in offs)
    out += b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objs) + 1, x)
    open(os.path.join(d, "test.pdf"), "wb").write(out)
    try:
        import cairo
        sf = cairo.PDFSurface(os.path.join(d, "tt.pdf"), 595, 842)
        c = cairo.Context(sf)
        c.select_font_face("sans"); c.set_font_size(26); c.move_to(60, 90); c.show_text("Embedded TrueType text")
        c.set_font_size(12)
        for i in range(24):
            c.move_to(60, 130 + i * 18); c.show_text("Line %d: smooth glyphs from the document's own font" % i)
        c.set_source_rgb(0.1, 0.6, 0.2); c.arc(300, 650, 70, 0, 6.2832); c.fill()
        c.show_page(); sf.finish()
    except ImportError:
        pass


def archive(theme, w, h):
    # (two dumps a tool: a dump writes 1.9 MB to the emulated disk, about two minutes each)
    s = ["run /bin/zenith-archive -v -at 30 45 -size %d %d /root/zx/test.zip" % (min(680, w - 60), min(460, h - 80)),
         "sleep 6000"]
    s += dump("archive-%s-top" % theme, w, h)
    s += key(0x44, None, 1500)                  # Return: into the folder docs (folders first: the first row, chosen)
    s += key(0x41, None, 1000)                  # Backspace: up again
    s += ctrl("e") + key(0x44, None, 9000)      # Ctrl+E, Return: extract everything where it says
    s += ctrl("d") + typ("/root/zx/addme.txt\n") + ["sleep 9000"]   # add a file (the window's child writes it)
    s += dump("archive-%s-added" % theme, w, h)
    s += ctrl("q") + ["sleep 800"]
    s += ["run /bin/zenith-archive -v -at 30 45 -size %d %d /root/zx/test.tar.gz" % (min(680, w - 60), min(460, h - 80)),
          "sleep 7000"]
    s += ctrl("q") + ["sleep 800"]
    return s


def connect(theme, w, h):
    s = ["run /bin/zenith-connect -v -at 40 50 -size %d %d" % (min(600, w - 80), min(320, h - 90)), "sleep 4000"]
    s += ctrl("n") + typ("nas.local:/export/music\n") + ["sleep 1500"]
    s += ctrl("n") + typ("nas.local:/export/photos\n") + ["sleep 1500"]
    s += dump("connect-%s-added" % theme, w, h)
    s += key(0x4C, None, 400)                   # Up: music
    s += key(0x44, None, 14000)                 # Return: connect (no NAS in the test: mount's error in the bar)
    s += dump("connect-%s-failed" % theme, w, h)
    s += key(0x45, None, 400)
    s += key(0x46, None, 600) + key(0x44, None, 1500)   # Del, Return: the place forgotten
    s += ctrl("q") + ["sleep 800"]
    return s


def pdf(theme, w, h):
    s = ["run /bin/zenith-pdf -v -at 20 40 -size %d %d /root/zx/test.pdf" % (min(720, w - 40), min(520, h - 70)),
         "sleep 9000"]
    s += dump("pdf-%s-page1" % theme, w, h)
    s += ["moveto %d %d" % (w // 2 + 60, h // 2)] + ["wheel 8", "sleep 1500"] * 8     # (D135) the wheel: past page 1's end
    s += ctrl("f") + typ("needle\n") + ["sleep 6000"]
    s += key(0x44, None, 6000)                  # Return again: no other page has it, this page's match once more
    s += dump("pdf-%s-find" % theme, w, h)
    s += key(0x45, None, 300) + key(0x45, None, 300)
    s += typ("+") + ["sleep 4000"]              # zoom in
    s += key(0x4F, None, 4000)                  # Left: page one
    s += ctrl("q") + ["sleep 800"]
    s += ["run /bin/zenith-pdf -v -at 20 40 -size %d %d /root/zx/tt.pdf" % (min(720, w - 40), min(520, h - 70)),
          "sleep 12000"]
    s += dump("pdf-%s-truetype" % theme, w, h)
    s += ctrl("q") + ["sleep 800"]
    return s


def mdview(theme, w, h):
    s = ["run /bin/zenith-mdview -v -at 30 45 -size %d %d /root/zx/readme.md" % (min(700, w - 60), min(500, h - 80)),
         "sleep 7000"]
    s += dump("mdview-%s-top" % theme, w, h)
    s += key(0x40, None, 1500)                  # Space: a page down
    s += dump("mdview-%s-page2" % theme, w, h)
    s += ctrl("f") + typ("beta") + ["sleep 1500"]
    s += dump("mdview-%s-find" % theme, w, h)
    s += key(0x45, None, 500) + key(0x45, None, 300)    # Esc: the find closed (a second Esc would end: not sent twice)
    s = s[:-2]
    s += ["key 0x4c 0x63", "sleep 600"]         # Ctrl+Up: the top
    s += key(0x42, None, 600)                   # Tab: the first link (the second document)
    s += key(0x44, None, 3000)                  # Return: followed
    s += dump("mdview-%s-second" % theme, w, h)
    s += key(0x41, None, 3000)                  # Backspace: back
    s += ctrl("q") + ["sleep 800"]
    return s


def help_(theme, w, h):
    s = ["run /bin/zenith-help -v -at 20 40 -size %d %d sudo" % (min(760, w - 40), min(520, h - 70)), "sleep 8000"]
    s += dump("help-%s-man" % theme, w, h)
    s += typ("zpk") + ["sleep 3000"]            # the search (the summaries read)
    s += dump("help-%s-search" % theme, w, h)
    s += key(0x45, None, 500)                   # Esc: the search cleared
    s += key(0x42, None, 600) + key(0x44, None, 4000)   # Tab, Return: the page's first link (su(1))
    s += key(0x54, None, 6000)                  # F5: fonts
    s += dump("help-%s-fonts" % theme, w, h)
    s += ctrl("o") + typ("/root/zx/testfont.ttf\n") + ["sleep 6000"]
    s += dump("help-%s-installed" % theme, w, h)
    s += ctrl("q") + ["sleep 800"]
    return s


def look(theme, w, h):
    # D112 4.7: a font for every program (Tab: from the categories to the first row's field), undone; then one
    # program's own font and Defaults for it (its lines only)
    s = ["run /bin/zenith-look -v -at 40 50 -size %d %d" % (min(620, w - 80), min(400, h - 90)), "sleep 3500"]
    s += key(0x42, None, 400) + typ("Go 12\n") + ["sleep 3000"]
    s += dump("look-%s-font" % theme, w, h)
    s += ctrl("z") + ["sleep 2500"] + ctrl("q") + ["sleep 800"]
    s += ["run /bin/zenith-look -v -at 40 50 -size %d %d zenith-edit" % (min(620, w - 80), min(400, h - 90)), "sleep 3500"]
    s += key(0x42, None, 400) + typ("Go 12\n") + ["sleep 1500"]
    s += ctrl("d") + ["sleep 1500"] + ctrl("q") + ["sleep 800"]
    # the window gadgets chosen as a user does: the category Windows (the eighth: Down from
    # none), Tab to its third row (Gadgets:
    # Theme's | Right | Left), Right twice; the gadgets' places as the server has them each time, then back
    s += ["run /bin/zenith-look -v -at 40 50 -size %d %d" % (min(620, w - 80), min(400, h - 90)), "sleep 3500", "gadgets Look"]
    s += key(0x4D, None, 200) * 8 + key(0x42, None, 200) * 3 + (key(0x4E, None, 3000) + ["gadgets Look"]) * 2
    s += dump("look-%s-left" % theme, w, h)
    s += key(0x4F, None, 3000) * 2 + ["gadgets Look"] + ctrl("q") + ["sleep 800"]
    return s


TOOLS = {"calc": calc, "look": look, "monitor": monitor, "shot": shot, "software": software, "mdview": mdview, "help": help_,
         "archive": archive, "connect": connect, "pdf": pdf}


def script(theme, w, h, tools):
    s = ["session", "sleep 1500"]
    for t in tools:
        s += TOOLS[t](theme, w, h)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
    print("\n".join(s))


def checks(out, serial, tools):
    log = open(serial, errors="replace").read()
    if "look" in tools:
        check("zenith-look: set font-ui Go 12" in log, "look: a font for every program written (font-ui Go 12)")
        check("zenith-look: undo: the settings as they were" in log, "look: Undo put the settings file back")
        check("zenith-look: set @zenith-edit font-ui Go 12" in log, "look: one program's own font (@zenith-edit font-ui)")
        check("zenith-look: the look now: text 12 lines, zenith-edit" in log,
              "look: the window drawn in that program's look (zt_look_as: its 12-line text)")
        check("zenith-look: defaults: 48 keys removed for zenith-edit" in log,
              "look: Defaults removed that program's look lines only (48 keys: 26 rows, D122's scroll-arrows among them, and 22 colours)")
        # (a run a theme: the gadgets as the server has them at the start, with Left chosen, with the theme's again)
        runs, cur = [], None
        for ln in log.replace("\r", "").split("\n"):
            m = re.search(r"ztgallery: (gadget|frame) Look (.*)$", ln)
            if not m:
                continue
            if m.group(1) == "gadget":
                cur = cur or []
                if m.group(2).split()[0] in ("title", "size"):
                    continue
                cur.append((m.group(2).split()[0], int(m.group(2).split()[1]), int(m.group(2).split()[3])))
            elif cur:
                x, _, fw, _ = (int(v) for v in m.group(2).split()[-4:])
                runs.append({n: (gx - x, x + fw - gx - gw) for n, gx, gw in cur})
                cur = None
        n = log.count("zenith-look: set gadgets left, the theme ")
        check(n >= 1 and len(runs) == 4 * n, "look: Gadgets set to Left by keys on the Windows page (%d runs, %d lists)" % (n, len(runs)))
        for k in range(n if len(runs) == 4 * n else 0):
            # each gadget as (at the left?, how far from that edge); the window may grow with the page shown
            a, d, b, c = ({g: (l < r, min(l, r)) for g, (l, r) in v.items()} for v in runs[4 * k:4 * k + 4])
            edge = min(v for _, v in a.values())            # (the outermost's distance)
            for want, now in ((True, b), (False, d)):
                kept = [g for g in a if a[g][0] == want]    # (there by the theme already: Heritage's close, at the left)
                at = sorted(v for _, v in now.values())
                check(len(now) == 3 and all(w == want for w, _ in now.values()) and at[0] == edge and
                      all(q - p >= 18 for p, q in zip(at, at[1:])) and all(now[g] == a[g] for g in kept) and
                      (kept or all(now[g][1] == a[g][1] for g in a)),
                      "look: %s: every window gadget there, mirrored, none on another or past the edge (%s)" %
                      ("Left" if want else "Right", ", ".join("%s %d" % (g, v) for g, (_, v) in now.items())))
            check(c == a, "look: Theme's: the gadgets at the theme's places again")
    if "calc" in tools:
        n = log.count("zenith-calc: = 12*(3+4)-5/2 -> 81.5")
        check(n >= 1, "calc: 12*(3+4)-5/2 = 81.5 (%d runs)" % n)
        check("zenith-calc: = 0.1+0.2 -> 0.3\n" in log, "calc: 0.1+0.2 = 0.3 (decimal, not binary)")
        check("zenith-calc: = 2/3 -> 0.6666666666666667" in log, "calc: 2/3 rounded to 16 digits")
        check("zenith-calc: = 0xFF & 0x0F << 4 -> 240 (0xF0)" in log, "calc: programmer 0xFF & 0x0F << 4 = 240 (0xF0)")
        check("zenith-calc: bar Copied 240" in log, "calc: Ctrl+C copied the result to the clipboard")
        for t in ("daylight", "heritage", "undercity"):
            p = os.path.join(out, "calc-%s-std.raw" % t)
            if os.path.exists(p):
                check(os.path.getsize(p) > 0, "calc: a screenshot in %s" % t)
    if "monitor" in tools:
        m = re.search(r"zenith-monitor: (\d+) processes:(.*)", log)
        check(m is not None and "zenith" in m.group(2).split() and "ztgallery" in m.group(2).split(),
              "monitor: the processes listed (zenith, ztgallery among %s)" % (m.group(1) if m else "?"))
        m = re.search(r"zenith-monitor: chip (\d+) of (\d+) KB free, fast (\d+) of (\d+) KB free", log)
        check(m is not None and int(m.group(2)) >= 1500 and int(m.group(4)) >= 6000 and 0 < int(m.group(3)) < int(m.group(4)),
              "monitor: chip and fast memory with their totals from the kernel (%s)" % (str(m.groups()) if m else "?"))
        e = re.search(r"zenith-monitor: ended sleep \(PID (\d+)\) with SIGTERM", log)
        check(e is not None and ("zenith-monitor: gone %s" % e.group(1)) in log,
              "monitor: sleep found by the search, ended from the window after the question, gone")
    if "software" in tools:
        m = re.search(r"zenith-software: lists read in (\d+) ms: (\d+) installed, (\d+) in the list \(([^)]*)\), (\d+) updates", log)
        check(m is not None and int(m.group(2)) >= 10, "software: the installed packages read through zpkg -Q (%s)" % (str(m.groups()) if m else "?"))
        check(re.search(r"zenith-software: details \w+: read", log) is not None, "software: a package's details (zpkg -Qi)")
        n = re.findall(r"zenith-software: view Installed: (\d+) packages", log)
        check("zenith-software: view Available: 0 packages" in log, "software: no stored list: the Available view empty (its reason shown)")
        check("zenith-software: job Checking for updates" in log and
              re.search(r"zenith-software: job Checking for updates ended: status [1-9]", log) is not None and
              re.search(r"zenith-software: bar Checking for updates did not finish \(Ctrl\+L shows why\)", log) is not None,
              "software: Check for updates ran zpkg -Sy (root: itself) and its error is shown in the window")
    if "mdview" in tools:
        m = re.search(r"zenith-mdview: opened /root/zx/readme.md: (\d+) bytes, laid out (\d+)x(\d+) in (\d+) ms", log)
        check(m is not None, "mdview: the test document laid out (%s)" % (str(m.groups()) if m else "?"))
        check("zenith-mdview: text: Test document |Some italic and bold text with code and a link" in log,
              "mdview: the heading and the paragraph's emphasis and code as text")
        check(re.search(r'zenith-mdview: find "beta": [2-9] lines', log) is not None, "mdview: find marks the matches")
        check("zenith-mdview: link second.md" in log and "zenith-mdview: opened /root/zx/second.md" in log,
              "mdview: Tab and Return followed the link to the second document")
        check(log.count("zenith-mdview: opened /root/zx/readme.md") >= 2, "mdview: Backspace went back to the first")
    if "help" in tools:
        m = re.search(r"zenith-help: (\d+) manual pages, (\d+) documents, (\d+) fonts", log)
        check(m is not None and int(m.group(1)) > 100 and int(m.group(3)) >= 3,
              "help: the manual pages and fonts listed (%s)" % (str(m.groups()) if m else "?"))
        check(re.search(r"zenith-help: opened sudo in \d+ ms: NAME \|sudo - run a command as root", log) is not None,
              "help: sudo's manual page laid out (its NAME section as a heading)")
        check("zenith-help: link man:su" in log and re.search(r"zenith-help: opened su in", log) is not None,
              "help: the reference su(1) followed as a link")
        check(re.search(r"zenith-help: font go(-medium|-mono)? \(TrueType\)", log) is not None and
              re.search(r"zenith-help: font \S+: [1-9] sizes loaded", log) is not None, "help: the fonts view's samples")
        check("zenith-help: install ended: status 0" in log, "help: a .ttf installed (root: cp itself)")
    if "archive" in tools:
        check(re.search(r"zenith-archive: opened /root/zx/test.zip \(zip\): 4 members", log) is not None,
              "archive: the zip listed (4 members)")
        check(re.search(r'zenith-archive: folder "docs": 2 items', log) is not None, "archive: into the folder docs (2 items)")
        check(re.search(r"zenith-archive: job Extracting everything ended: status 0, 0 failed", log) is not None,
              "archive: everything extracted (the window's child, its progress read)")
        check(re.search(r"zenith-archive: job Adding 1 item ended: status 0", log) is not None and
              re.search(r"zenith-archive: opened /root/zx/test.zip \(zip\): 5 members", log) is not None,
              "archive: a file added (the zip read again: 5 members)")
        check(re.search(r"zenith-archive: opened /root/zx/test.tar.gz \(tar.gz\): \d+ members", log) is not None,
              "archive: the tar.gz listed")
        p = os.path.join(out, "test.zip")
        if os.path.exists(p):
            import zipfile
            with zipfile.ZipFile(p) as z:
                ok = z.testzip() is None and z.read("addme.txt") == b"added from the window\n" and \
                     z.read("docs/notes/todo.txt") == b"one\ntwo\n"
            check(ok, "archive: the changed zip read by Python: its old members as they were, the new one in it")
        p = os.path.join(out, "extracted-todo.txt")
        check(os.path.exists(p) and open(p, "rb").read() == b"one\ntwo\n", "archive: an extracted file the same as packed")
    if "connect" in tools:
        check("zenith-connect: added music nas.local:/export/music" in log and
              "zenith-connect: added photos nas.local:/export/photos" in log, "connect: two places added")
        check(re.search(r"zenith-connect: job Connecting to music: mount -t nfs nas.local:/export/music /Network/music", log)
              is not None, "connect: Connect ran mount -t nfs into ~/Network/NAME (root: itself)")
        check(re.search(r"zenith-connect: job Connecting to music ended: status [1-9]", log) is not None,
              "connect: no NAS in the test: mount's failure shown in the window")
        check(re.search(r"zenith-connect: removed music: 0", log) is not None, "connect: a place forgotten")
        p = os.path.join(out, "places")
        pl = open(p).read() if os.path.exists(p) else ""
        check("nfs photos nas.local:/export/photos" in pl and "nfs music" not in pl,
              "connect: the places file keeps photos, not music (%s)" % pl.strip().replace("\n", " | ")[:120])
    if "pdf" in tools:
        check(re.search(r"zenith-pdf: opened /root/zx/test.pdf: 2 pages", log) is not None, "pdf: the test PDF opened (2 pages)")
        check(re.search(r"zenith-pdf: page 1 read in \d+ ms: \d+ items, \d+ characters", log) is not None, "pdf: page 1 read")
        check(re.search(r"zenith-pdf: drawn rows \d+-\d+ of page 1 in \d+ ms", log) is not None, "pdf: page 1 drawn")
        check("zenith-pdf: page 2 of 2 at" in log.split('zenith-pdf: find "needle"')[0],
              "pdf: the mouse's wheel scrolled past page 1's end, on to page 2")
        check(re.search(r'zenith-pdf: find "needle": page 2, 1 matches', log) is not None, "pdf: find showed page 2's match")
        check('zenith-pdf: find "needle": none' not in log, "pdf: find again with the one match in front: not said to be missing")
        check(re.search(r"zenith-pdf: zoom \d+ % \(set\)", log) is not None, "pdf: zoomed in")
        if os.path.exists(os.path.join(out, "..", "tt.pdf")) or "tt.pdf" in log:
            check(re.search(r"zenith-pdf: page 1 read in \d+ ms: \d+ items, [1-9]\d+ characters", log) is not None,
                  "pdf: the embedded TrueType document read")
    if "shot" in tools:
        m = re.findall(r"zenith-shot: saved (/Pictures/Screenshot [-0-9 .]+\.png) \((\d+) bytes, (\d+)x(\d+)\)", log)
        check(len(m) >= 2, "shot: saved as PNG in ~/Pictures (%d)" % len(m))
        big = "-fb 800x600" in log or "took the screen 800x600" in log    # (the 640 x 256 run alone, check.sh's fourth part: no 800 x 600 screen)
        check(not big or "zenith-shot: took the screen 800x600" in log, "shot: the whole screen through the server's reads for the desktop's user")
        check(big or "zenith-shot: took the screen 640x256" in log, "shot: the whole 640 x 256 screen through the server's reads")
        check(re.search(r"zenith-shot: region \d+x\d+ at", log) is not None, "shot: a region dragged out")
        check("zenith-shot: copied the path" in log or "zenith-shot: copied png" in log, "shot: copied (the picture or its path)")
        g = open(os.path.join(out, "grab-user.txt"), errors="replace").read() if os.path.exists(os.path.join(out, "grab-user.txt")) else ""
        check("status 1" in g and "zenith-shot" in g and "/tmp/u.png" not in g.split("\n"), "shot: a shot as another user than the desktop's refused, no file (%s)" % g.strip().replace("\n", " | "))
        try:
            from PIL import Image
            pngs = sorted(f for f in os.listdir(out) if f.startswith("Screenshot") and f.endswith(".png"))
            ok = False
            for f in pngs:
                try:
                    im = Image.open(os.path.join(out, f)).convert("RGB")
                except OSError as e:
                    check(False, "shot: %s read by PIL (%s)" % (f, e))
                    continue
                if im.size != (800, 600):
                    continue
                for t in ("daylight", "heritage", "undercity"):
                    d = os.path.join(out, "shot-%s-after.raw" % t)
                    if not os.path.exists(d):
                        continue
                    raw = open(d, "rb").read()
                    if len(raw) < 800 * 600 * 4:
                        continue
                    bad = 0
                    for y in range(40, 540, 3):
                        for x in range(0, 740, 3):
                            o = (y * 800 + x) * 4
                            if im.getpixel((x, y)) != (raw[o + 1], raw[o + 2], raw[o + 3]):
                                bad += 1
                    if bad == 0:
                        ok = True
            check(ok or not big, "shot: a saved PNG equals the card's pixels (below the panel, the pointer's corner left out)")
        except ImportError:
            print("SKIP shot: no PIL to read the PNG")


if __name__ == "__main__":
    if sys.argv[1] == "data":
        data(sys.argv[2])
        batch2_data(sys.argv[2])
        sys.exit(0)
    if sys.argv[1] == "script":
        script(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5:])
    else:
        checks(sys.argv[2], sys.argv[3], sys.argv[4:])
        sys.exit(1 if fails else 0)
