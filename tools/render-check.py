#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/render-test.sh's scripts and checks (DESIGN D119, docs/d119-remote-render.md 10): Zenith Web with external
rendering in FS-UAE (68020), the render server on the PC.

    render-check.py script HP           ztgallery's script (the desktop part); HP the test pages' port on the PC
    render-check.py serial              the serial console's script
    render-check.py sitescript URL      (RT_SITE) a big site externally, then natively; siteserial its console
    render-check.py filesscript HP      (D124) downloads, a file field, the clipboard, keys, the demo at 1x and 2x;
    render-check.py filesserial         its console
    render-check.py check OUT SERIAL SERVERLOG   the checks and the figures (an emulator's)
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT = 0x63, 0x60
CPU = os.environ.get("RT_CPU", "68020")
W, H = 1024, 640
FRAME = (39, 48)                        # the first window's frame (browser-check.py's: the same window manager)
PAGE = (6, 30)                          # the page's top left in the window: the toolbar as zenith-web's
IN = (FRAME[0] + 1 + PAGE[0], FRAME[1] + 30 + PAGE[1])   # on the screen (Daylight's frame 1, 30)
FIELD = (PAGE[0] + 170, PAGE[1] + 130)  # remote/testdata/index.html's text field (Firefox's layout, 100 %)
LINK = (PAGE[0] + 100, PAGE[1] + 88)    # its first link
BG1 = (IN[0] + 500, IN[1] + 300)        # a place of the first page's background (fdfdf8), the second's dialog (white)
DIM2 = (IN[0] + 20, IN[1] + 420)        # the second page dimmed behind its dialog when the fade has ended (777784)
fails = 0


def ticks(lines):
    """ztgallery's sleep counts 100 Hz ticks: the scripts here are written in ms"""
    return [("sleep %d" % max(1, int(l.split()[1]) // 10)) if l.startswith("sleep ") else l for l in lines]


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def key(code, qual=None, pause=100):
    return ["key 0x%02x%s" % (code, " 0x%02x" % qual if qual is not None else ""), "sleep %d" % pause]


def typ(text):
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
        out.append("sleep 60")
    return out


def dump(name):
    return ["moveto %d %d" % (W - 10, H - 10), "dump /root/rt/rt-%s.raw" % name]


def until(secs, where, rgb):
    return ["waitpixel %d %d %d %s" % (secs, where[0], where[1], rgb)]


def script(hp):
    page = "http://127.0.0.1:%s/index.html" % hp
    s = ["session", "sleep 1500"]
    # render every: zenith-web hands the page to zenith-web-remote at once
    s += ["run /bin/zenith-web -v -at %d %d %s" % (FRAME + (page,))] + until(600, BG1, "fdfdf8") + ["sleep 5000"]
    s += dump("first")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % FIELD, "sleep 3000"]
    s += typ("hello amiga") + ["sleep 1500"] + dump("typing") + typ("\n") + ["sleep 15000"] + dump("typed")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % (PAGE[0] + 560, PAGE[1] + 60), "sleep 4000"]   # (the field left)
    s += ["frameat %d %d" % FRAME, "movein %d %d" % LINK, "sleep 3000"] + dump("hover")
    s += key(0x40, None, 15000) + dump("scrolled")           # Space: a page down
    s += key(0x40, None, 15000)
    s += key(0x4C, CTRL, 15000) + dump("top")                # Ctrl+Up: the top
    # the second page fades a dialog in over a dimmed page (its white at BG1): every frame of the fade must land
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % LINK] + until(300, DIM2, "777784") + ["sleep 8000"]
    s += dump("second")
    s += key(0x56, None, 60000)                              # F7: the page handed back to zenith-web (its -v lines
    #                                                          are checked: a dump while NetSurf starts never settled)
    normal, _ = keycodes.keymap("sv")
    s += key(normal.index(ord("q")), CTRL, 4000)
    s += ["endall", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
    print("\n".join(ticks(s)))


def sitescript(url):
    """RT_SITE: a big site externally, then the same page natively (F7), for the side-by-side pictures"""
    s = ["session", "sleep 1500"]
    s += ["run /bin/zenith-web-remote -v -at %d %d %s" % (FRAME + (url,)), "sleep 240000"] + dump("site-external")
    normal, _ = keycodes.keymap("sv")
    s += key(normal.index(ord("q")), CTRL, 5000)            # (Ctrl+Q: endall would end the session too)
    s += ["run /bin/zenith-web -v -R -at %d %d %s" % (FRAME + (url,)), "sleep 900000"] + dump("site-native")
    s += key(normal.index(ord("q")), CTRL, 4000)
    s += ["endall", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
    print("\n".join(ticks(s)))


def siteserial():
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("export HOME=/root") + send("sh /root/rt/setup.sh") + ["wait setup-done 120"]
    s += send("/bin/ztgallery -fb %dx%dx4 -s /root/rt/site.txt" % (W, H)) + ["wait zenith: leaving 6000", "sleep 8"]
    s += mark(2, "sync")
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def chipscript(hp):
    """RT_CHIP: the chipset's screen (no card): the viewer in mode 1, the screen's own pens"""
    page = "http://127.0.0.1:%s/index.html" % hp
    s = ["session", "sleep 1500", "run /bin/zenith-web-remote -v %s" % page, "sleep 400000"]
    s += ["endall", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
    print("\n".join(ticks(s)))


def chipserial():
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("export HOME=/root") + send("sh /root/rt/setup.sh") + ["wait setup-done 120"]
    s += send("/bin/ztgallery -s /root/rt/c.txt &") + ["wait shown.in 1500", "sleep 30", "shot chip"]
    s += ["wait ztgallery: end 1500", "sleep 8"] + mark(3, "sync") + ["sleep 2", "shot end"]
    print("\n".join(s))


# (D124) remote/testdata/files.html's places (fixed by its style), in the page's pixels
F_BIG = (30, 70)                        # the link big.bin
F_FILE = (40, 122)                      # the file field's button
F_TA = (100, 320)                       # the text area
F_EMPTY = (500, 200)                    # the page where nothing takes the keys
F_BG = (IN[0] + 500, IN[1] + 300)       # its background (fdfdf8)


def filesscript(hp):
    """(D124) the files page: the selection copied and pasted, keys to the page, a download, a file sent to the
    page's field; then the demo page 40 s at scale 1 and 40 s at scale 2 (the frames a second, the sound)"""
    url = "http://127.0.0.1:%s/files.html" % hp
    demo = "http://127.0.0.1:%s/demo.html" % hp
    normal, _ = keycodes.keymap("sv")
    k = lambda ch: normal.index(ord(ch))
    pg = lambda p: (PAGE[0] + p[0], PAGE[1] + p[1])
    s = ["session", "sleep 1500"]
    s += ["run /bin/zenith-web-remote -v -at %d %d %s" % (FRAME + (url,))] + until(900, F_BG, "fdfdf8") + ["sleep 6000"]
    s += key(k("c"), CTRL, 6000)                            # Ctrl+C: the sentence the page selected, to the clipboard
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % pg(F_TA), "sleep 4000"]
    s += key(k("v"), CTRL, 8000)                            # Ctrl+V: into the page's text area
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % pg(F_EMPTY), "sleep 4000"]
    s += key(k("a"), None, 2000) + key(k("b"), None, 6000)   # keys no action has: the page's
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % pg(F_BIG), "sleep 60000"]     # the download
    s += key(0x45, None, 4000) + key(0x45, None, 4000)      # Esc: the bar's "Saved" goes (the page back in its place;
    #                                                          twice: the download may end just after the first)
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % pg(F_FILE), "sleep 6000"]     # the chooser
    s += typ("/root/rt/up.txt\n") + ["sleep 15000"] + dump("file")
    s += key(k("q"), CTRL, 5000)
    s += ["run /bin/zenith-web-remote -v -at %d %d %s" % (FRAME + (demo,)), "sleep 45000"] + dump("demo1")
    s += key(k("q"), CTRL, 5000)
    s += ["run /bin/sh /root/rt/scale2.sh", "sleep 45000"] + dump("demo2")
    s += key(k("q"), CTRL, 5000)
    s += ["run /bin/sh /root/rt/adpcm.sh", "sleep 45000"]   # (scale 2 and the sound in ADPCM: a quarter of its bytes)
    s += key(k("q"), CTRL, 5000)
    s += ["endall", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
    print("\n".join(ticks(s)))


def filesserial():
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("export HOME=/root") + send("sh /root/rt/setup.sh") + ["wait setup-done 120"]
    s += send("cp /root/rt/settings-f /root/.config/zenith-web/settings")
    s += send("/bin/ztgallery -fb %dx%dx4 -s /root/rt/f.txt" % (W, H)) + ["wait zenith: leaving 6000", "sleep 8"]
    s += mark(4, "sha256sum /root/Downloads/big.bin; ls -l /root/Downloads")
    s += mark(5, "sync")
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def files_checks(out, log, srv, sha):
    """(D124) the files boot's checks and figures"""
    m = re.search(r"zenith-web-remote: welcome: session \d+, D124 1, sealed (\d)", log)
    check(bool(m) and m.group(1) in ("1", "2"), "D124's messages on, the link sealed (%s)" %
          ({"1": "private: the pictures and sound in the clear", "2": "all"}.get(m.group(1), "?") if m else "?"))
    m = re.search(r"the seal runs at (\d+) KB/s here", log)
    if m:
        print("FIGURES the seal (ChaCha20-Poly1305) on the emulated %s: %s KB/s" % (CPU, m.group(1)))
    check(re.search(r"session \d+: .*sealed [12]", srv) is not None, "the server sealed the session")
    check("clipboard: 32 bytes from the page" in log, "Ctrl+C: the page's selection on the Amiga's clipboard")
    check('"pasted:Copy this sentence to the Amiga."' in log, "Ctrl+V: the clipboard pasted into the page")
    check('"keys:a b"' in log, "keys no action has reached the page (a, b)")
    check(re.search(r"download done /root/Downloads/big\.bin: 524288 bytes", log) is not None,
          "the download written to /root/Downloads (512 KB)")
    check(sha in log, "the download's bytes are the PC's (sha256)")
    check("upload: done" in log and re.search(r'"file:up\.txt:\d+:\d+"', log) is not None,
          "a file chosen on the Amiga reached the page's file field")
    # the files page against Firefox's own last picture: the background and the text exact (D124: a palette of more
    # than 256 colours once made whole tiles a shade off; a few anti-aliased edges may stay)
    try:
        from PIL import Image
        ses = int(re.search(r"zenith-web-remote: welcome: session (\d+)", log).group(1))
        m = re.search(r"ztgallery: click inside (\d+) (\d+)", log)
        ix, iy = int(m.group(1)) + PAGE[0], int(m.group(2)) + PAGE[1]
        ff = Image.open(os.path.join(out, "ff", "session%d-last.png" % ses)).convert("RGB")
        a = Image.open(os.path.join(out, "rt-file.png")).convert("RGB").crop((ix, iy, ix + ff.size[0], iy + ff.size[1]))
        pa, pb = a.load(), ff.load()
        off = sum(1 for y in range(ff.size[1]) for x in range(ff.size[0])
                  if max(abs(pa[x, y][i] - pb[x, y][i]) for i in range(3)) > 2)
        check(off < 1000, "the files page is Firefox's own picture but for a few edges (%d pixels off by more than 2)" % off)
    except Exception as e:
        check(False, "the files page against Firefox's picture: %s" % e)
    runs = re.findall(r"zenith-web-remote: received (\d+) bytes; shown (\d+) frames in (\d+) ms", log)
    snd = re.findall(r"zenith-web-remote: sound: (\d+) pieces, (\d+) bytes dropped late, (\d+) waits", log)
    sessions = [int(x) for x in re.findall(r"zenith-web-remote: welcome: session (\d+)", log)]
    if len(runs) >= 3:
        for k, (name, (b, n, ms)) in enumerate(zip(("demo at scale 1", "demo at scale 2",
                                                    "demo at scale 2, ADPCM sound"), runs[1:4])):
            # the pace from the server's log: frames from 5 s to 35 s after the first (the screen dump at 45 s and the
            # quit stall the viewer; the emulator runs at the PC's pace at stock speed)
            fps = "?"
            if len(sessions) > k + 1:
                ts = [sum(int(v) * m for v, m in zip(t.split(":"), (3600, 60, 1))) for t in
                      re.findall(r"(\d\d:\d\d:\d\d) session %d: frame \d+:" % sessions[k + 1], srv)]
                if ts:
                    w = [t for t in ts if ts[0] + 5 <= t < ts[0] + 35]
                    fps = "%.2f" % (len(w) / 30.0)
            print("FIGURES %s: %s pictures a second while it runs (frames 5-35 s), %s frames and %s bytes in all "
                  "(FS-UAE, %s at stock speed, an emulator's)" % (name, fps, n, b, CPU))
        check(int(runs[1][1]) >= 10 and int(runs[2][1]) >= 10, "the demo's pictures kept coming at both scales")
    else:
        check(False, "the demo's runs: %d" % len(runs))
    check(len(snd) >= 3 and all(int(p) > 50 for p, _, _ in snd[-3:]), "the demo's sound reached sndd (%s)" %
          ", ".join("%s pieces, %s bytes dropped" % (p, d) for p, d, _ in snd))
    for m in re.findall(r"zenith-web-remote: sound after 30 s: (\d+) pieces, (\d+) bytes dropped late, (\d+) gaps", log):
        print("FIGURES the sound's first 30 s (before the test's screen dump stalls the viewer): %s pieces, %s bytes "
              "dropped, %s gaps in sndd" % m)


def send(t):
    return ["send %s\\r" % t]


def mark(n, cmd, secs=120):
    return send("%s; echo r%d-$((40+2))-x" % (cmd, n)) + ["wait r%d-42-x %d" % (n, secs)]


def serial():
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("export HOME=/root") + send("sh /root/rt/setup.sh") + ["wait setup-done 120"]
    s += send("/bin/ztgallery -fb %dx%dx4 -s /root/rt/s.txt" % (W, H)) + ["wait zenith: leaving 4000", "sleep 8"]
    s += mark(1, "sync")
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def pixel(out, name, x, y):
    try:
        from PIL import Image
        im = Image.open(os.path.join(out, "rt-%s.png" % name)).convert("RGB")
        return im.getpixel((x, y))
    except Exception:
        return None


def near(c, want, tol=12):
    return c is not None and all(abs(a - b) <= tol for a, b in zip(c, want))


def stale_check(out, log, least=5):
    """every dump (but the one while a field is typed here: the viewer's own drawing) against what the server says
    the client shows after the last frame shown before it (ZWR_DUMP's sessionN-frameM-shown.png): exactly, on the
    32-bit card; a 16 x 16 tile with any pixel off is a stale tile"""
    from PIL import Image
    m = re.search(r"hello to pc: view (\d+)x(\d+)", log)
    if not m:
        check(False, "no view size said")
        return
    vw, vh = int(m.group(1)), int(m.group(2))
    events = [(mm.start(), "frame", int(mm.group(1))) for mm in re.finditer(r"zenith-web-remote: frame (\d+) shown", log)]
    events += [(mm.start(), "dump", mm.group(1)) for mm in re.finditer(r"ztgallery: dump /root/rt/rt-([a-z-]+)\.raw", log)]
    events.sort()
    ses = re.search(r"zenith-web-remote: welcome: session (\d+)", log)
    ses = int(ses.group(1)) if ses else 1
    # the page's place on the screen: the window's inside as ztgallery's clickin found it (D112: the title bar's height
    # follows the session's look, 22 or 30 pixels high: a fixed IN put every tile 7 pixels off, 2026-12-22), else IN
    m = re.search(r"ztgallery: click inside (\d+) (\d+)", log)
    ix, iy = (int(m.group(1)) + PAGE[0], int(m.group(2)) + PAGE[1]) if m else IN
    last, done = 0, 0
    for _, kind, v in events:
        if kind == "frame":
            last = v
            continue
        if v in ("typing",) or not last:
            continue
        shown = os.path.join(out, "ff", "session%d-frame%d-shown.png" % (ses, last))
        png = os.path.join(out, "rt-%s.png" % v)
        if not os.path.exists(shown) or not os.path.exists(png):
            check(False, "stale tiles: %s or %s missing" % (shown, png))
            continue
        a = Image.open(png).convert("RGB").crop((ix, iy, ix + vw, iy + vh))
        b = Image.open(shown).convert("RGB")
        pa, pb = a.load(), b.load()
        tiles, bad = set(), 0
        for y in range(vh):
            for x in range(vw):
                p, q = pa[x, y], pb[x, y]
                if max(abs(p[0] - q[0]), abs(p[1] - q[1]), abs(p[2] - q[2])) > 2:
                    bad += 1
                    tiles.add((x // 16, y // 16))
        check(not tiles, "the %s picture is exactly the server's frame %d (%d pixels in %d tiles off)" % (v, last, bad, len(tiles)))
        done += 1
    check(done >= least, "the dumps compared with the server's frames: %d" % done)


def checks(out, serial_path, server_log):
    log = open(serial_path, errors="replace").read()
    srv = open(server_log, errors="replace").read() if os.path.exists(server_log) else ""
    check("zenith-web-remote: hello to pc" in log, "zenith-web handed the page to zenith-web-remote (render every)")
    m = re.search(r"zenith-web-remote: server pc \([^)]*\): round trip ([\d.]+) ms", log)
    check(bool(m), "the server pinged (%s ms round trip, an emulator's)" % (m.group(1) if m else "?"))
    check("zenith-web-remote: welcome: session" in log, "the server took the token")
    check(near(pixel(out, "first", *BG1), (0xfd, 0xfd, 0xf8)), "the first page shown (its background)")
    check(re.search(r'zenith-web-remote: page: http://127\.0\.0\.1:\d+/index\.html "typed: hello amiga"', log) is not None,
          "typing reached the page's field (its script set the title)")
    check("zenith-web-remote: field" in log and "typed here" in log, "the field was typed here (local)")
    check(re.search(r'zenith-web-remote: page: http://127\.0\.0\.1:\d+/second\.html "Second page"', log) is not None,
          "a click followed the link")
    check(near(pixel(out, "second", *BG1), (0xff, 0xff, 0xff)) and near(pixel(out, "second", *DIM2), (0x77, 0x77, 0x84)),
          "the second page shown, its dialog faded in over the dimmed page")
    stale_check(out, log)
    check(re.search(r"zenith-web-remote: handing http://127\.0\.0\.1:\d+/second\.html to /bin/zenith-web", log) is not None,
          "F7 handed the page back to zenith-web")
    check(re.search(r"zenith-web: url http://127\.0\.0\.1:\d+/second\.html", log) is not None,
          "zenith-web showed it natively (-R)")
    times = [int(t) for t in re.findall(r"zenith-web-remote: frame \d+ shown in (\d+) ms", log)]
    check(bool(times), "frames shown: %d" % len(times))
    frames = [(int(a), int(b)) for a, b in re.findall(r"session \d+: frame (\d+): \d+ messages, (\d+) bytes", srv)]
    if times:
        print("FIGURES frames shown (FS-UAE 68020, an emulator's): first %d ms, median %d ms, most %d ms" %
              (times[0], sorted(times)[len(times) // 2], max(times)))
    if frames:
        print("FIGURES bytes a frame: first %d, all %d in %d frames" % (frames[0][1], sum(b for _, b in frames), len(frames)))
    site = os.path.join(out, "rs-serial-all.txt")
    if os.path.exists(site):                     # (RT_SITE: the live site's picture, exactly the server's frame)
        stale_check(out, open(site, errors="replace").read(), 1)
    chip = os.path.join(out, "rc-serial-all.txt")
    if os.path.exists(chip):                     # (RT_CHIP: the chipset's screen, mode 1)
        cl = open(chip, errors="replace").read()
        check("hello to pc: view" in cl and "mode 1 (16 pens)" in cl, "the chipset's screen: mode 1 with its 16 pens")
        ct = re.findall(r"zenith-web-remote: frame \d+ shown in (\d+) ms", cl)
        check(bool(ct), "the chipset's screen: the page shown (%s ms, an emulator's, 4 MB of fast RAM)" % ",".join(ct))
    rx = re.search(r"zenith-web-remote: received (\d+) bytes", log)
    if rx:
        print("FIGURES the viewer received %s bytes in all" % rx.group(1))
    return fails


def checks_main(out, serial_path, server_log):
    """the D119 boot's checks, then (D124) the files boot's when it ran"""
    if os.path.exists(serial_path):
        checks(out, serial_path, server_log)
    fl = os.path.join(out, "rf-serial-all.txt")
    if os.path.exists(fl):
        sha = open(os.path.join(out, "big.sha")).read().split()[0]
        srv = open(server_log, errors="replace").read() if os.path.exists(server_log) else ""
        files_checks(out, open(fl, errors="replace").read(), srv, sha)
    return fails


if __name__ == "__main__":
    if sys.argv[1] == "script":
        script(sys.argv[2])
    elif sys.argv[1] == "serial":
        serial()
    elif sys.argv[1] == "chipscript":
        chipscript(sys.argv[2])
    elif sys.argv[1] == "chipserial":
        chipserial()
    elif sys.argv[1] == "sitescript":
        sitescript(sys.argv[2])
    elif sys.argv[1] == "siteserial":
        siteserial()
    elif sys.argv[1] == "filesscript":
        filesscript(sys.argv[2])
    elif sys.argv[1] == "filesserial":
        filesserial()
    elif sys.argv[1] == "check":
        sys.exit(1 if checks_main(sys.argv[2], sys.argv[3], sys.argv[4]) else 0)
