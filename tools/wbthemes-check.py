#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/wbthemes-test.sh's data, scripts and checks (DESIGN D122, docs/d122-workbench-themes.md 4).

    wbthemes-check.py data DIR                    the files the runs use (a text to open, the terminal's script)
    wbthemes-check.py script THEME gallery|desk W H   ztgallery's script for one run on stdout
    wbthemes-check.py check OUT SERIAL THEME...   the checks of the serial output (and that the dumps came)
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, AMIGA = 0x63, 0x66
fails = 0

# each theme's gadgets as the theme file places them: name (RM_GADGETS' NAME), x from the frame's left (negative:
# from its right), y from its top (negative: from its bottom), w, h
GADGETS = {
    'wb13': [('close', 1, 1, 20, 9), ('front', -38, 1, 19, 9), ('back', -19, 1, 19, 9), ('size', -16, -9, 16, 9)],
    'wb3': [('close', 1, 1, 20, 9), ('maximize', -46, 1, 23, 9), ('depth', -23, 1, 23, 9), ('size', -18, -10, 18, 10)],
    'wb4': [('close', 6, 3, 18, 18), ('iconify', -62, 3, 18, 18), ('maximize', -42, 3, 18, 18),
            ('depth', -22, 3, 18, 18), ('size', -12, -12, 12, 12)],
    'w2k': [('close', -22, 5, 16, 14), ('maximize', -40, 5, 16, 14), ('minimize', -56, 5, 16, 14),
            ('size', -12, -12, 12, 12)],
    'platinum': [('close', 6, 4, 17, 13), ('maximize', -40, 4, 17, 13), ('minimize', -23, 4, 17, 13),
                 ('size', -12, -12, 12, 12)],
    'nextstep': [('minimize', 4, 4, 15, 15), ('maximize', -38, 4, 15, 15), ('close', -19, 4, 15, 15),
                 ('size', -12, -12, 12, 12)],
    'cde': [('close', 6, 6, 20, 20), ('minimize', -46, 6, 20, 20), ('maximize', -26, 6, 20, 20),
            ('size', -12, -12, 12, 12)],
    'gem': [('close', 1, 1, 19, 17), ('minimize', -37, 1, 19, 17), ('maximize', -19, 1, 19, 17),
            ('size', -12, -12, 12, 12)],
    'beos': [('close', 4, 3, 13, 13), ('maximize', -17, 3, 13, 13), ('size', -12, -12, 12, 12)],
    'warp': [('minimize', -64, 4, 20, 20), ('maximize', -44, 4, 20, 20), ('close', -24, 4, 20, 20),
             ('size', -12, -12, 12, 12)],
}
MENUS = ('w2k', 'platinum')      # (the themes run with panel-menus window too)
ICON_CLICK = (765, 45)          # (the first iconified window's icon at 800 x 600 in WB 4.x: the checks say if it moved)


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def data(d):
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "readme.txt"), "w") as f:
        f.write("Zenith in the look of the Workbench.\n\nThree themes: WB 1.3, WB 3.x and WB 4.x.\n")
    with open(os.path.join(d, "t.sh"), "w") as f:
        f.write("uname -a\nls /usr/share/themes\necho\necho 'Ready.'\nexec /bin/sh\n")
    with open(os.path.join(d, "settings-d123"), "w") as f:     # (D123: an older file, its fonts without a theme)
        f.write("# set under Daylight before D123\ntheme daylight\nfont-ui go 18\nfont-mono go-mono 18\naccent #CC0000\n")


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
            out.append("key 0x%02x 0x60" % shifted.index(ord(ch)))
        out.append("sleep 20")
    return out


def logout():
    return ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]


def script(theme, what, w, h):
    s = ["session", "sleep 1500"]
    if what == "fonts":                 # D123: Go 18 set under Daylight; WB 1.3 chosen and Daylight again (as Settings)
        s += ["gallery", "shown 4", "sleep 300", "look daylight-1", "moveto %d %d" % (w - 10, h - 10),
              "dump /root/wb/d123-daylight-1.raw"]
        for i, th in enumerate(("wb13", "daylight")):
            s += ["setline theme %s" % th, "hupsession", "sleep 2500", "look %s-%d" % (th, i + 2),
                  "moveto %d %d" % (w - 10, h - 10), "dump /root/wb/d123-%s-%d.raw" % (th, i + 2)]
    elif what == "menus":               # panel-menus window: the row of titles in the frames (d122 3.9)
        s += ["setline panel-menus window", "hupsession", "sleep 3500", "gallery", "shown 4", "sleep 300",
              "front Controls", "sleep 300", "info",
              "clickin 12 -8", "sleep 400", "dump /root/wb/%s-menus-open.raw" % theme,     # (stays open: let go on it)
              "movein 66 -8", "sleep 400", "dump /root/wb/%s-menus.raw" % theme,           # (the next title)
              "clickin 76 48", "sleep 300",                                                # (its third item)
              "clickin 12 -8", "sleep 300", "clickin 12 -8", "sleep 300",                  # (open, closed)
              "key 0x40 0x66", "sleep 300", "key 0x4E", "sleep 100", "key 0x4E", "sleep 100", "key 0x4D", "sleep 100",
              "key 0x44", "sleep 300",                                                     # (the keyboard)
              "movein 60 100", "right 1", "sleep 200", "movein 12 -8", "sleep 200", "movein 12 32", "sleep 100",
              "right 0", "sleep 300",                                                      # (the Amiga's way)
              "gadclick Controls maximize", "sleep 600", "info", "gadclick Controls maximize", "sleep 600",
              "setline panel-menus always", "hupsession", "sleep 3500", "info"]
    elif what == "gallery":
        s += ["gallery", "icons", "shown 4", "sleep 300", "gadgets Controls", "info",
              "moveto %d %d" % (w - 10, h - 10), "dump /root/wb/%s-gallery.raw" % theme]
        if theme == "wb13":             # the to-back gadget, then the to-front one
            s += ["front Controls", "sleep 200", "order", "gadclick Controls back", "sleep 300", "order",
                  "gadclick Controls front", "sleep 300", "order"]
        if theme == "wb4":
            s += ["front Controls", "sleep 200", "order", "gadclick Controls depth", "sleep 300", "order",
                  "key 0x22 0x66", "sleep 300", "order",       # (Amiga+D: the focused window's depth: to the front)
                  "gadclick Settings iconify", "sleep 500", "order",
                  "moveto %d %d" % (w - 10, h - 10), "dump /root/wb/wb4-iconified.raw",
                  "click %d %d 2" % ICON_CLICK, "sleep 500", "order",
                  "setline window-gadgets |close,depth", "hupsession", "sleep 1800", "gadgets Controls",
                  "setline window-gadgets theme", "setline panel-menus held", "setline panel-title Test Screen",
                  "hupsession", "sleep 1800",
                  "moveto 400 300", "right 1", "sleep 200", "moveto 400 302", "sleep 100", "right 0", "sleep 400",
                  "setline panel-menus always", "hupsession", "sleep 1200"]
    else:
        small = h < 400
        if small:                       # ("run": at most 12 arguments)
            s += ["run /bin/zenith-settings", "sleep 3500",
                  "run /bin/zenith-files -at 4 120 -size 300 130 /usr/share/themes", "sleep 3000",
                  "run /bin/zenith-term -v -p 330,14 -c 36 -r 7", "sleep 3000"] + typ("uname; ls /usr/share/themes\n") + [
                  "run /bin/zenith-archive -at 320 130 -size 300 110", "sleep 3500"]
        else:
            s += ["run /bin/zenith-settings", "sleep 3500",
                  "run /bin/zenith-files -at 16 300 -size 380 260 /usr/share/themes", "sleep 3000",
                  "run /bin/zenith-term -v -p 420,40 -c 44 -r 14", "sleep 3000"] + typ("uname; ls /usr/share/themes\n") + [
                  "run /bin/zenith-archive -at 420 330 -size 360 220", "sleep 3500"]
        s += ["front zenith-files", "sleep 300", "front zenith-term", "sleep 300", "front zenith-archive", "sleep 300",   # (Settings came last)
              "key 0x18 0x%02x" % CTRL, "sleep 2500",     # (Ctrl+O: the archiver's Open dialog)
              "moveto %d %d" % (w - 10, h - 10), "dump /root/wb/%s-desk-%dx%d.raw" % (theme, w, h),
              "key 0x45", "sleep 300", "endall", "sleep 300"]
    s += logout()
    return "\n".join(s)


def runs(log):
    """the serial log cut into runs: (theme, what, text)"""
    out = []
    parts = re.split(r"wb-run-42 (\S+) (\S+)", log)
    for i in range(1, len(parts) - 2, 3):
        out.append((parts[i], parts[i + 1], parts[i + 2]))
    return out


def gadgets_of(text, title="Controls"):
    """the first 'gadgets' answer: {name: (x, y, w, h)} relative to the frame, and the frame's w, h"""
    g, frame = {}, None
    for m in re.finditer(r"ztgallery: gadget %s (\S+) (-?\d+) (-?\d+) (\d+) (\d+)" % title, text):
        g.setdefault(m.group(1), tuple(int(v) for v in m.groups()[1:]))
    m = re.search(r"ztgallery: frame %s (-?\d+) (-?\d+) (\d+) (\d+)" % title, text)
    if m:
        frame = tuple(int(v) for v in m.groups())
    return g, frame


def frames_of(text):
    """each 'info' answer: {title: (frame x, y, inside x, y, w, h)}"""
    out, seen = [], {}
    for m in re.finditer(r'ztgallery: (?:win "([^"]*)" frame (-?\d+) (-?\d+) inside (-?\d+) (-?\d+) (\d+) (\d+)|pointer )', text):
        if m.group(1) is None:
            out.append(seen)
            seen = {}
        else:
            seen[m.group(1)] = tuple(int(v) for v in m.groups()[1:])
    return out


def menus_checks(tag, text):
    """panel-menus window (d122 3.9)"""
    F = [f for f in frames_of(text) if f]
    ok = len(F) >= 3 and all("Controls" in f and len(f) >= 3 for f in (F[0], F[-1]))
    check(ok, "%s: the frames said (%d times)" % (tag, len(F)))
    if not ok:
        return
    a, z, b = F[0], max(F, key=lambda f: f["Controls"][4]), F[-1]     # (z: maximised)
    top = b["Controls"][3] - b["Controls"][1]
    row = a["Controls"][3] - a["Controls"][1] - top
    plain = [t for t in a if t != "Controls" and a[t][3] - a[t][1] == top]
    check(14 <= row <= 40 and len(plain) == len(a) - 1,
          "%s: the window with menus has a row of %d lines under its title bar, the %d without have none" %
          (tag, row, len(plain)))
    check(a["Controls"][4:] == b["Controls"][4:], "%s: its inside kept its size (%s, %s)" %
          (tag, a["Controls"][4:], b["Controls"][4:]))
    x, y = a["Controls"][2:4]
    M = [(int(m.group(1)), int(m.group(2)), int(m.group(3))) for m in
         re.finditer(r"zenith: menu (-?\d+) at (-?\d+) (-?\d+) ", text)]
    check(len(M) >= 2 and M[0] == (0, x, y) and M[1][0] == 1 and M[1][1] > x and M[1][2] == y,
          "%s: a click on the row's first title opened its menu under it, the pointer over the next one that menu (%s)" %
          (tag, M[:2]))
    P = re.findall(r"zenith: pick \d+: menu (\d+) item (\d+)", text)
    check(P == [("1", "2"), ("1", "1"), ("0", "1")],
          "%s: picks by the mouse, by the keyboard and by the right button held (%s)" % (tag, P))
    check([m[0] for m in M] == [0, 1, 0, -1, 0, 1, 0, -1],
          "%s: a second click on the open title closed its menu (%s)" % (tag, [m[0] for m in M]))
    zy, zh = z["Controls"][1], z["Controls"][3] + z["Controls"][5]
    check(zh <= 600 and zh > 560 and z["Controls"][3] - zy == top + row,
          "%s: maximised, the frame with its row ends on the screen (inside to line %d)" % (tag, zh))


def checks(out, serial, themes):
    log = open(serial, errors="replace").read()
    R = runs(log)
    F = [r for r in R if r[1] == "fonts"]
    R = [r for r in R if r[1] != "fonts"]
    want = 3 * len(themes) + len([t for t in themes if t in MENUS])
    check(len(R) == want, "every run started (%d of %d)" % (len(R), want))
    if os.environ.get("WB_D123", "1") != "0":
        fonts_checks(out, F)
    for th, what, text in R:
        tag = "%s %s" % (th, what)
        check(re.search(r"zenith: running, theme %s," % th, text) is not None, "%s: the session runs in the theme" % tag)
        check("zenith: leaving" in text, "%s: the session ended (Log out)" % tag)
        check("is damaged" not in text and "pack.1x is for another" not in text, "%s: the theme's pack read" % tag)
        if what == "menus":
            menus_checks(tag, text)
        if what == "gallery":
            check("ztgallery: icons 43 of 43 found" in text, "%s: every icon found at 16 and 32" % tag)
            g, fr = gadgets_of(text)
            ok = fr is not None
            if th == "beos" and ok:     # (title-tab: the title bar a tab as wide as its title and gadgets)
                tw = g.get("title", (0, 0, 0, 0))[2]
                check(60 <= tw < fr[2] - 20, "%s: the title bar is a tab, %d wide on a frame of %d" % (tag, tw, fr[2]))
            for name, x, y, w, h in GADGETS[th]:
                if not ok:
                    break
                ex = fr[0] + (x if x >= 0 else (g["title"][2] if th == "beos" and name != "size" else fr[2]) + x)
                ey = fr[1] + (y if y >= 0 else fr[3] + y)
                got = g.get(name)
                ok = got == (ex, ey, w, h)
                if not ok:
                    print("  %s: %s at %s, expected %s" % (tag, name, got, (ex, ey, w, h)))
            check(ok and len([n for n in g if n not in ("title",)]) == len(GADGETS[th]),
                  "%s: the frame's gadgets where the theme puts them (%s)" % (tag, ", ".join(sorted(g))))
            orders = re.findall(r"ztgallery: order (.*)", text)
            if th == "wb13":
                check(len(orders) >= 3 and orders[0].startswith("Controls") and orders[1].endswith("Controls") and
                      orders[2].startswith("Controls"),
                      "%s: to back sent Controls behind the others, to front brought it back (%s)" % (tag, orders[:3]))
            if th == "wb4":
                check(len(orders) >= 3 and orders[0].startswith("Controls") and orders[1].endswith("Controls") and
                      orders[2].startswith("Controls"),
                      "%s: the depth gadget sent the front window back, Amiga+D (depth, the focus kept) brought it to the front (%s)" % (tag, orders[:3]))
                m = re.search(r'zenith: icon (\d+) "(\S+)" at (\d+) (\d+) (\d+) (\d+)', text)
                inside = m is not None and int(m.group(3)) <= ICON_CLICK[0] < int(m.group(3)) + int(m.group(5)) and \
                    int(m.group(4)) <= ICON_CLICK[1] < int(m.group(4)) + int(m.group(6))
                check(re.search(r"zenith: window \d+ iconified", text) is not None and len(orders) >= 4 and
                      "Settings" not in orders[3].split("|") and m is not None,
                      "%s: iconify hid Settings and put its icon on the desktop (%s)" % (tag, m.group(0) if m else "?"))
                check(inside and len(orders) >= 5 and "Settings" in orders[4].split("|"),
                      "%s: a double click on the icon brought Settings back (%s)" % (tag, orders[4] if len(orders) > 4
                                                                                   else "?"))
                parts = text.split("ztgallery: frame Controls")
                g2, fr2 = gadgets_of("ztgallery: frame Controls".join(parts[1:])) if len(parts) > 2 else ({}, None)
                ok2 = fr2 is not None and set(n for n in g2 if n != "title") == {"close", "depth", "size"} and \
                    g2["depth"][0] == fr2[0] + fr2[2] - 22 and g2["close"][0] == fr2[0] + fr2[2] - 42
                check(ok2, "%s: window-gadgets |close,depth: close and depth at the right, iconify and zoom hidden (%s)"
                      % (tag, g2))
                sh = re.findall(r"zenith: panel menus (shown|hidden)", text)
                check("hidden" in sh and sh.index("hidden") + 2 <= len(sh) and
                      sh[sh.index("hidden") + 1:sh.index("hidden") + 3] == ["shown", "hidden"],
                      "%s: panel-menus held: the title, the menus while the right button was held, the title again "
                      "(%s)" % (tag, " ".join(sh)))
                check(os.path.getsize(os.path.join(out, "wb4-iconified.raw")) > 0
                      if os.path.exists(os.path.join(out, "wb4-iconified.raw")) else False,
                      "%s: a screenshot with the icon on the desktop" % tag)
        p = os.path.join(out, "%s-%s.raw" % (th, what))
        check(os.path.exists(p) and os.path.getsize(p) > 0, "%s: its screenshot (%s)" % (tag, os.path.basename(p)))
    return fails


def fonts_checks(out, F):
    """D123: the fonts and the accent of each theme in the 'fonts' run, and the settings file it left"""
    check(len(F) == 1, "D123: the fonts run started (%d)" % len(F))
    if not F:
        return
    text = F[0][2]
    looks = {}
    for m in re.finditer(r"ztgallery: look .*? fonts((?: \S+/\d+)+) sum \S+ colours text \S+ window \S+ accent (\S+) "
                         r"accent-text \S+ (\S+)", text):
        looks[m.group(3)] = (m.group(1).split(), m.group(2))
    go = ["go/18", "go-medium/18", "go-medium/18", "go-mono/18"]
    for tag in ("daylight-1", "daylight-3"):
        f, acc = looks.get(tag, ([], ""))
        check(f[:4] == go and acc.lower() == "cc0000",
              "D123 %s: Daylight with the user's Go 18, Go Mono 18 and red accent (%s, accent %s)" % (tag, " ".join(f), acc))
    f, acc = looks.get("wb13-2", ([], ""))
    check(len(f) == 7 and all(x.startswith("classic/") for x in f) and acc.lower() != "cc0000",
          "D123 wb13-2: WB 1.3 with its own Classic face and accent, not Daylight's (%s, accent %s)" % (" ".join(f), acc))
    for tag in ("daylight-1", "wb13-2", "daylight-3"):
        p = os.path.join(out, "d123-%s.raw" % tag)
        check(os.path.exists(p) and os.path.getsize(p) > 0, "D123 %s: its screenshot" % tag)
    p = os.path.join(out, "d123-settings")
    st = open(p).read() if os.path.exists(p) else ""
    lines = [x.strip() for x in st.splitlines()]
    check("[daylight] font-ui go 18" in lines and "[daylight] font-mono go-mono 18" in lines and
          "[daylight] accent #CC0000" in lines and "theme daylight" in lines and
          not any(x.startswith(("font-", "accent")) for x in lines),
          "D123: the settings file's fonts and accent filed under daylight (%s)" % " | ".join(lines))


def main():
    a = sys.argv[1:]
    if a[0] == "data":
        data(a[1])
    elif a[0] == "script":
        print(script(a[1], a[2], int(a[3]), int(a[4])))
    elif a[0] == "check":
        sys.exit(1 if checks(a[1], a[2], a[3:]) else 0)


if __name__ == "__main__":
    main()
