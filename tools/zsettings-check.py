#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/zsettings-test.sh's checks (DESIGN D70 stage 12): the files zenith-settings wrote, the session's and the
program's lines, the pretend card's pixels after each change.

    zsettings-check.py OUT SERIAL
"""
import os
import sys

fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def text(name):
    p = os.path.join(out, name)
    return open(p, errors="replace").read() if os.path.exists(p) else ""


def card(name, w, h):
    """the dump: rows of w pixels, 4 bytes each (0x00RRGGBB, big-endian)"""
    p = os.path.join(out, name + ".raw")
    if not os.path.exists(p) or os.path.getsize(p) < w * h * 4:
        return None
    d = open(p, "rb").read()
    return [int.from_bytes(d[i:i + 4], "big") & 0xFFFFFF for i in range(0, w * h * 4, 4)]


def count(px, rgb):
    return sum(1 for v in px if v == rgb) if px else 0


if sys.argv[1] == "--card":                # the display's sizes on the emulated Picasso II+
    log = open(sys.argv[2], errors="replace").read()
    import re
    sizes = re.findall(r"the card's desktop (\d+x\d+), (\d+) bits", log)
    chosen = re.findall(r"zenith-settings: set \d+ to \d+ \((\d+) x (\d+), (\d+) bits", log)
    check(len(chosen) >= 1, "the Display pane listed the card's sizes (screenprefs -l) and a new one was chosen")
    new = "%sx%s" % chosen[0][:2] if chosen else "?"
    seq = [s[0] for s in sizes]
    check("The new size. Keep it?" in log and "The size before is back" in log,
          "a new size asked to be kept and, unanswered, the size before came back by itself")
    first = seq[0] if seq else "?"
    check(len(seq) >= 4 and seq[1] == new and seq[2] == first and seq[3] == new,
          "the server's desktop: %s, then %s, back to %s, then %s kept" % (first, new, first, new))
    check("Kept, and saved in /etc/screen" in log and re.search(r"^desktop-card %s" % re.escape(new), log, re.M) is not None,
          "kept: root's /etc/screen says desktop-card %s" % new)
    sys.exit(1 if fails else 0)
if sys.argv[1] == "--big":                 # 1600 x 1200 with the desktop's scale auto
    out = sys.argv[2]
    log = open(sys.argv[3], errors="replace").read()
    check("zenith: the desktop's scale 4/2 set to 1x: 1600x1200" in log,
          "the session undid the classic desktop's doubling (D66 auto: 800 x 600): Zenith at 1600 x 1200")
    check("on 1600x1200 at scale 3/2" in log, "the kit's automatic scale at 1600 x 1200 is 1.5x (crisp, not doubled)")
    px = card("big", 1600, 1200)
    check(px is not None and len(set(px[::131])) > 12, "big: a screen with the settings window on it")
    sys.exit(1 if fails else 0)
if sys.argv[1] == "--pi":                  # the pretend Pi: the HDMI's own size by default
    sz = sys.argv[2]
    log = open(sys.argv[3], errors="replace").read()
    check("displayd: the card's desktop %s, 32 bits" % sz in log or "displayd: the card's desktop %s, 16 bits" % sz in log,
          "pi %s: displayd-zenith took the HDMI's own size by default (no stretching)" % sz)
    w, h = sz.split("x")
    check("zenith-settings: size %s x %s, " % (w, h) in log and ", sharpest" in log,
          "pi %s: the Display pane marks the HDMI's own size the sharpest" % sz)
    sys.exit(1 if fails else 0)
if sys.argv[1] == "--flicker":             # D70 29: one change pushes what changed, never the whole window
    import re
    log = open(sys.argv[2], errors="replace").read()
    m = re.search(r"zenith-settings: window \d+ at -?\d+,-?\d+ inside (\d+)x(\d+)", log)
    area = int(m.group(1)) * int(m.group(2)) if m else 0
    got = {k: (int(p), int(n), int(b)) for k, b, p, n in
           re.findall(r"ztgallery: bench (\w+): .*?batches (\d+), paints \d+, pushed (\d+) in (\d+)", log)}
    check(area > 0 and "away" in got, "the settings window (%d pixels inside) and the counts were said" % area)
    for k in ("focus", "down", "down2", "change", "back", "hover1", "hover2", "away"):
        if k not in got:
            check(False, "%s: no count" % k)
            continue
        px, rects, batches = got[k]
        print("  %-7s pushed %7d pixels in %3d rectangles, %3d batches (%.1f%% of the window)" %
              (k, px, rects, batches, 100.0 * px / area if area else 0))
        check(px < area // 4, "%s: less than a quarter of the window pushed (%d of %d)" % (k, px, area))
    sys.exit(1 if fails else 0)
out, serial = sys.argv[1], sys.argv[2]
log = open(serial, errors="replace").read()
s1 = text("settings-s1.txt")
lines = [l.split() for l in s1.splitlines() if l.strip() and not l.startswith("#")]
check(["theme", "undercity"] in lines, "the theme chosen by its card is in ~/.config/zenith/settings (theme undercity)")
check(["[heritage]", "accent", "#2F6FDB"] in lines,
      "the accent colour is in the settings, Heritage's (D123: [heritage] accent #2F6FDB)")
check(["[heritage]", "wallpaper", "colour", "#22324A"] in lines,
      "the wallpaper's colour is in the settings, Heritage's (D123: [heritage] wallpaper colour #22324A)")
check(log.count("zenith: settings read again") >= 4, "the session read its settings again on each change (SIGHUP)")
check("zenith-settings: theme heritage" in log and "zenith-settings: theme undercity" in log,
      "the settings program drew itself again in each new theme (DPYS_THEME)")
check("accent #2F6FDB" in log, "the program's own theme has the new accent")
her, acc = card("a-her", 800, 600), card("a-acc", 800, 600)
check(her is not None and count(acc, 0x2F6FDB) > count(her, 0x2F6FDB) + 500,
      "the accent on the screen: %d #2F6FDB pixels before (its swatch), %d after" % (count(her, 0x2F6FDB),
                                                                                    count(acc, 0x2F6FDB)))
wall = card("a-wall", 800, 600)
check(wall is not None and wall[595 * 800 + 10] == 0x22324A and wall[300 * 800 + 780] == 0x22324A,
      "the desktop is the wallpaper's colour #22324A (live)")
km = [l.split() for l in text("keymap.txt").splitlines() if l.strip() and not l.startswith("#")]
check(["keymap", "de"] in km, "/etc/keymap says keymap de (written through /bin/keymap -s)")
check("keymap de (German)" in log, "the kernel's keymap is German (keymap: CON_KEYMAP's answer)")
check("Typed: z" in log, "the key of y on a Swedish keyboard typed z into the field with the German keymap (after \"ac\" "
      "and Ctrl-A, which chose the text: the z replaced it, as in the kit's fields)")
ms = [l.split() for l in text("mouse.txt").splitlines() if l.strip() and not l.startswith("#")]
check(["speed", "125"] in ms, "/etc/zdesk/mouse says speed 125 (mouseprefs' file, root's)")
check("zenith-settings: search \"ac\"" in log, "typed letters searched the panes")
check(["time-zone", "Europe/Stockholm"] in lines and ["clock-date", "long"] in lines and ["clock-hours", "12"] in lines
      and ["clock-week", "yes"] in lines, "D73: the clock's zone, date, hours and week are in the settings")
ck = [l.split() for l in text("clock.txt").splitlines() if l.strip() and not l.startswith("#")]
check(["daylight-saving", "off"] in lines and ["time-zone", "Europe/Stockholm"] in ck and ["daylight-saving", "off"] in ck,
      "D121: daylight saving Off in the settings; root's zone and daylight saving the machine's too (/etc/clock): %s" % ck)
import re
check(re.search(r'zenith: clock \w+ \d+ \w+ \d+  Week \d+  \d+:\d\d [AP]M \(zone Europe/Stockholm\)', log) is not None
      and "zenith: settings read again, the theme's unchanged" in log,
      "D73: the panel's clock followed (long date, week, 12 hours, Stockholm) without the theme published again")
pic, before = card("pic-day", 800, 600), card("about-day", 800, 600)
diff = sum(1 for y in range(550, 600, 2) for x in range(0, 760, 3) if pic and before and
           pic[y * 800 + x] != before[y * 800 + x])
check("zenith: wallpaper /usr/share/themes/daylight/art.png: 800 x 600 shown" in log and diff > 2000,
      "a picture as the wallpaper, filling the screen (%d of 6,350 pixels of the desktop's bottom rows changed)" % diff)
for name, w, h in (("a-day", 800, 600), ("a-und", 800, 600), ("k-und", 800, 600), ("t-und", 800, 600), ("a-640", 640, 256),
                   ("m-640", 640, 256)):
    px = card(name, w, h)
    check(px is not None and len(set(px[::97])) > 8, "%s: a screen with the settings window on it" % name)
sys.exit(1 if fails else 0)
