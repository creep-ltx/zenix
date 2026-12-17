#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/browser-test.sh's scripts, pictures and checks (DESIGN D82, docs/d82-browser.md section 9).

    browser-check.py pics DIR                 the test pages' pictures (PNG, JPEG, GIF: made here, one colour each)
    browser-check.py script HTTPPORT HTTPSPORT  ztgallery's script (the desktop part) on stdout
    browser-check.py serial                   the serial console's script (tools/serial-tap.py's format) on stdout
    browser-check.py check OUT SERIAL HTTPLOG  the checks
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT, ALT = 0x63, 0x60, 0x64
W, H = 1024, 640
SHOTS = ["local", "index", "page2", "back", "scrolled", "tls"]
fails = 0
# the pictures' colours (pics), and the pages' own (style.css, the pages): (name, RGB, the least pixels expected, shots)
PIC = {"png": (200, 40, 200), "jpg": (40, 200, 200), "gif": (250, 250, 40)}
EXPECT = [
    ("local's background", (0xa0, 0xd0, 0xa0), 20000, ["local"]),
    ("the link block", (0x2a, 0x6e, 0x2a), 8000, ["index", "back"]),
    ("the float", (0xc0, 0x30, 0x30), 5000, ["index", "back"]),
    ("flex item one", (0x30, 0x70, 0xc0), 3000, ["index", "back"]),
    ("flex item two", (0x30, 0xa0, 0x50), 3000, ["index", "back"]),
    ("flex item three", (0xe0, 0x80, 0x20), 3000, ["index", "back"]),
    ("the table cell", (0xf0, 0xe0, 0x40), 300, ["index", "back"]),
    ("the PNG picture", PIC["png"], 1500, ["index"]),
    ("the GIF picture", PIC["gif"], 1500, ["index"]),
    ("page two's background", (0x20, 0x40, 0x60), 20000, ["page2"]),
    ("the bottom block, scrolled to", (0x60, 0x40, 0xa0), 8000, ["scrolled"]),
    ("the HTTPS page's background", (0x80, 0x60, 0x20), 20000, ["tls"]),
]


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def pics(d):
    from PIL import Image
    for k, c in PIC.items():
        im = Image.new("RGB", (48, 48), c)
        im.save(os.path.join(d, "pic." + k), quality=95) if k == "jpg" else im.save(os.path.join(d, "pic." + k))


def typ(text):
    normal, shifted = keycodes.keymap("sv")
    out = []
    for ch in text:
        if ch == "\n":
            out.append("key 0x44")
        elif ord(ch) in normal:
            out.append("key 0x%02x" % normal.index(ord(ch)))
        else:
            out.append("key 0x%02x 0x%02x" % (shifted.index(ord(ch)), SHIFT))
        out.append("sleep 30")
    return out


def ctrl(letter, pause=100):
    normal, _ = keycodes.keymap("sv")
    return ["key 0x%02x 0x%02x" % (normal.index(ord(letter)), CTRL), "sleep %d" % pause]


def dump(name):
    return ["moveto %d %d" % (W - 10, H - 10), "dump /home/user/zw-%s.raw" % name]


# the window's places (zenith-web -v's "window" line; the daylight theme at 1x)
FRAME = (39, 48)                        # (where the window manager puts the first window: ztgallery's clickin)
BACK = (56, 28)
LINK = (200, 80)


def script(hp, sp):
    run = "run /bin/sudo -u user /bin/zenith-web -v"
    s = ["session", "sleep 1500", "sessionuid 1000", run + " file:///home/user/local.html", "sleep 6000"]
    s += dump("local")
    s += ctrl("l") + ctrl("u") + typ("http://rsa.test:%s/index.html\n" % hp) + ["sleep 6000"]
    s += dump("index")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % LINK, "sleep 3000"]
    s += dump("page2")
    s += ["clickin %d %d" % BACK, "sleep 3000"]
    s += dump("back")
    s += ["key 0x4d 0x%02x" % CTRL, "sleep 600"]           # Ctrl-Down: the end of the page
    s += dump("scrolled")
    s += ctrl("l") + ctrl("u") + typ("https://rsa.test:%s/tls.html\n" % sp) + ["sleep 12000"]
    s += dump("tls")
    s += ctrl("q", 1500)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def serial():
    def send(t):
        return ["send %s\\r" % t]
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("sh /root/zw/setup.sh") + ["wait setup-done 120"]
    s += send("/bin/ztgallery -fb %dx%dx4 -s /root/zw/s.txt" % (W, H)) + ["wait zenith: leaving 9000", "sleep 8"]
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def count(raw, rgb, tol=6):
    """pixels of the dump within tol of rgb in each channel (the dump: 32-bit pixels, X R G B)"""
    import numpy as np
    a = np.frombuffer(open(raw, "rb").read(), np.uint8)
    a = a[:a.size // 4 * 4].reshape(-1, 4).astype(np.int16)
    m = (abs(a[:, 1] - rgb[0]) <= tol) & (abs(a[:, 2] - rgb[1]) <= tol) & (abs(a[:, 3] - rgb[2]) <= tol)
    return int(m.sum())


def checks(out, serial_log, http_log):
    log = open(serial_log, errors="replace").read()
    v = [l for l in log.splitlines() if "zenith-web: " in l]
    titles = [re.sub(r".*zenith-web: title ", "", l) for l in v if "zenith-web: title " in l]
    for t in ["Local page", "Zenix browser test", "Second page", "Secure page"]:
        check(t in titles, "the title %r shown" % t)
    check(titles.count("Zenix browser test") >= 2, "the first page again after Back")
    done = [l for l in v if "zenith-web: done " in l]
    check(len(done) >= 5, "%d pages done (5 expected: local, index, page two, back, HTTPS)" % len(done))
    check(not any("fetch " in l for l in v), "no fetch failed" + "".join("\n  " + l for l in v if "fetch " in l))
    mem = [l for l in v if "zenith-web: memory " in l]
    for l in mem:
        print("  " + l.strip())
    for l in done:
        print("  " + l.strip())
    req = open(http_log).read().split("\n") if os.path.exists(http_log) else []
    for path in ["/index.html", "/style.css", "/pic.png", "/pic.jpg", "/pic.gif", "/page2.html"]:
        check(any(r.startswith("http GET %s 200" % path) for r in req), "HTTP GET %s answered" % path)
    check(any(r.startswith("https GET /tls.html 200") for r in req), "HTTPS GET /tls.html answered")
    for what, rgb, least, shots in EXPECT:
        for sh in shots:
            raw = os.path.join(out, "zw-%s.raw" % sh)
            if not os.path.exists(raw):
                check(False, "%s: the screenshot %s was taken" % (what, sh))
                continue
            n = count(raw, rgb)
            check(n >= least, "%s in %s: %d pixels (at least %d)" % (what, sh, n, least))
    return fails


if __name__ == "__main__":
    if sys.argv[1] == "pics":
        pics(sys.argv[2])
    elif sys.argv[1] == "script":
        script(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "serial":
        serial()
    elif sys.argv[1] == "check":
        sys.exit(1 if checks(sys.argv[2], sys.argv[3], sys.argv[4]) else 0)
