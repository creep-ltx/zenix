#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/browser-test.sh's scripts, pictures and checks (DESIGN D82, docs/d82-browser.md section 9).

    browser-check.py pics DIR                 the test pages' pictures (PNG, JPEG, GIF: made here, one colour each),
                                              the download (file.bin) and the deep page (deep.html)
    browser-check.py script HTTPPORT HTTPSPORT  ztgallery's script (the desktop part) on stdout
    browser-check.py serial                   the serial console's script (tools/serial-tap.py's format) on stdout
    browser-check.py lowscript HTTPPORT       the second run's (too little memory): ztgallery's script
    browser-check.py lowserial                its serial console's script
    browser-check.py check OUT SERIAL HTTPLOG LOWSERIAL  the checks

Step 2 (docs/d82-browser.md section 12; made-up names and passwords only): a cookie set, the page bookmarked, a
second tab (a gzip page), Ctrl+Tab, Ctrl+W, a form sent with GET and one typed into (Swedish letters) and sent with
POST, a download, a Basic login with Remember (the keyring), a deep page (the stack measured); the second start: the
bookmark opened from the list (the cookie sent again), the address completed from the history, the login from the
keyring without a question, the history window. The second run: a machine with too little memory says so."""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT, ALT = 0x63, 0x60, 0x64
W, H = 1024, 640
SHOTS = ["local", "index", "page2", "back", "scrolled", "tls", "cookie", "tab2", "tab1", "closed", "form", "get",
         "typed", "posted", "download", "login", "secret", "deep", "bookmarks", "bmopen", "completed", "secret2",
         "history"]
LOWSHOTS = ["low"]
LOGIN_PW = "test-pass-1"                # the user's login password (the keyring's); the site's: web-pass-1
TYPED = "Räksmörgås åäö"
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
    ("the cookie page", (0xe0, 0xa0, 0xc0), 20000, ["cookie", "tab1", "bmopen"]),
    ("the gzip page", (0xa0, 0xc0, 0xe0), 20000, ["tab2", "closed", "completed"]),
    ("the form page", (0xd0, 0xc0, 0xe0), 20000, ["form", "typed"]),
    ("the GET form's answer", (0xc0, 0xc0, 0x80), 20000, ["get"]),
    ("the POST form's answer", (0xc0, 0xe0, 0xc0), 20000, ["posted"]),
    ("the secret page", (0xe0, 0xc0, 0x80), 20000, ["secret", "secret2"]),
    ("the deep page", (0x80, 0xa0, 0xa0), 5000, ["deep"]),
]


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def pics(d):
    from PIL import Image
    import random
    for k, c in PIC.items():
        im = Image.new("RGB", (48, 48), c)
        im.save(os.path.join(d, "pic." + k), quality=95) if k == "jpg" else im.save(os.path.join(d, "pic." + k))
    open(os.path.join(d, "file.bin"), "wb").write(random.Random(82).randbytes(100000))
    deep = ['<!DOCTYPE html><html><head><meta charset="utf-8"><title>Deep page</title>'
            '<style>body { background: #80a0a0; } div { margin-left: 1px; border-left: 1px solid #608080; }</style>'
            '</head><body>']
    deep += ["<div>"] * 100 + ["djup"] + ["</div>"] * 100
    deep += ["<table><tr><td>"] * 20 + ["tabell"] + ["</td></tr></table>"] * 20
    deep += ["<ul><li>"] * 30 + ["lista"] + ["</li></ul>"] * 30
    deep.append("</body></html>")
    open(os.path.join(d, "deep.html"), "w").write("\n".join(deep))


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
PAGE = (16, 48)                         # the page's top left in the window (the tab bar and the bars hidden)
FIELD = (PAGE[0] + 100, PAGE[1] + 52)   # form.html's text field, and its GET button
GETBTN = (PAGE[0] + 260, PAGE[1] + 115)
TAB, CTAB, STAB = "key 0x42", "key 0x42 0x%02x" % CTRL, "key 0x42 0x%02x" % SHIFT
ESC = "key 0x45"


def go(url, wait):
    return ctrl("l") + ctrl("u") + typ(url + "\n") + ["sleep %d" % wait]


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
    # step 2: a cookie, a bookmark; tabs; forms; a download; a login; a deep page
    h = "http://rsa.test:%s/" % hp
    s += go(h + "cookie.html", 4000) + dump("cookie")
    s += ctrl("d", 600)
    s += ctrl("t", 3000) + ctrl("u") + typ(h + "gzip.html\n") + ["sleep 5000"] + dump("tab2")
    s += [CTAB, "sleep 1500"] + dump("tab1")
    s += ctrl("w", 1500) + dump("closed")
    s += go(h + "form.html", 4000) + [ESC, "sleep 300"] + dump("form")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % GETBTN, "sleep 3000"] + dump("get")
    s += ["key 0x4f 0x%02x" % ALT, "sleep 3000"]           # Alt+Left: back to the form
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % FIELD, "sleep 800"] + typ(TYPED) + ["sleep 500"] + dump("typed")
    s += ["key 0x44", "sleep 4000"] + dump("posted")       # Return sends it (POST)
    s += go(h + "file.bin", 6000) + dump("download")
    s += go(h + "secret.html", 5000) + dump("login")
    s += typ("webuser\n") + typ("web-pass-1\n") + ["sleep 5000"] + dump("secret")
    s += go(h + "deep.html", 10000) + dump("deep")
    s += ctrl("q", 2500)
    # the second start: the bookmark from the list (the cookie again), the completion, the login from the keyring
    s += [run, "sleep 5000"]
    s += ctrl("b", 1500) + dump("bookmarks") + ["key 0x44", "sleep 4000"] + dump("bmopen")
    s += ctrl("l") + ctrl("u") + typ("rsa.test:%s/gz" % hp) + ["sleep 500", TAB, "sleep 300", "key 0x44", "sleep 4000"]
    s += dump("completed")
    s += go(h + "secret.html", 6000) + dump("secret2")
    s += ctrl("h", 1500) + dump("history") + [ESC, "sleep 500"]
    s += ctrl("q", 2500)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def lowscript(hp):
    """the second run: a machine with too little memory (8 MB of fast RAM, the pretend card's 2.5 MB in it)"""
    run = "run /bin/sudo -u user /bin/zenith-web -v http://rsa.test:%s/index.html" % hp
    s = ["session", "sleep 1500", "sessionuid 1000", run, "sleep 15000"] + dump("low")
    s += ctrl("q", 2500)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
    print("\n".join(s))


def send(t):
    return ["send %s\\r" % t]


def mark(n, cmd, secs=120):
    return send("%s; echo z%d-$((40+2))-x" % (cmd, n)) + ["wait z%d-42-x %d" % (n, secs)]


def serial():
    """user logs in on the serial console (the keyring opens), then the session through sudo (as tools/zirc-test.sh)"""
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("passwd user") + ["wait New password: 30"] + send(LOGIN_PW) + ["wait Again: 30"] + send(LOGIN_PW)
    s += ["wait changed 30", "sleep 1"]
    s += send("login user") + ["wait Password: 60", "sleep 1"] + send(LOGIN_PW) + ["sleep 4"]
    s += mark(1, "keyring", 300)
    s += send("sudo /bin/sh /root/zw/setup.sh") + ["wait password for user 60", "sleep 1"] + send(LOGIN_PW)
    s += ["wait setup-done 200", "sleep 1"]
    s += send("sudo /bin/ztgallery -fb %dx%dx4 -s /root/zw/s.txt" % (W, H)) + ["wait zenith: leaving 9000", "sleep 8"]
    s += mark(2, "ls -l .config/zenith-web Downloads; cat .config/zenith-web/bookmarks; keyring list")
    s += mark(5, "cat .config/zenith-web/history")
    s += mark(3, "sync")
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def lowserial():
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("sh /root/zw/setup.sh") + ["wait setup-done 120"]
    s += send("/bin/ztgallery -fb %dx%dx4 -s /root/zw/low.txt" % (W, H)) + ["wait zenith: leaving 3000", "sleep 8"]
    s += mark(4, "sync")
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def count(raw, rgb, tol=6):
    """pixels of the dump within tol of rgb in each channel (the dump: 32-bit pixels, X R G B)"""
    import numpy as np
    a = np.frombuffer(open(raw, "rb").read(), np.uint8)
    a = a[:a.size // 4 * 4].reshape(-1, 4).astype(np.int16)
    m = (abs(a[:, 1] - rgb[0]) <= tol) & (abs(a[:, 2] - rgb[1]) <= tol) & (abs(a[:, 3] - rgb[2]) <= tol)
    return int(m.sum())


def checks(out, serial_log, http_log, low_log):
    log = open(serial_log, errors="replace").read()
    v = [l for l in log.splitlines() if "zenith-web: " in l]
    starts = [i for i, l in enumerate(v) if "zenith-web: memory at start" in l]
    v1 = v[:starts[1]] if len(starts) > 1 else v
    v2 = v[starts[1]:] if len(starts) > 1 else []
    check(len(starts) == 2, "two starts of zenith-web in the first run (%d)" % len(starts))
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
    steptwo(out, v1, v2, req, log)
    lowmem(out, low_log)
    for what, rgb, least, shots in EXPECT:
        for sh in shots:
            raw = os.path.join(out, "zw-%s.raw" % sh)
            if not os.path.exists(raw):
                check(False, "%s: the screenshot %s was taken" % (what, sh))
                continue
            n = count(raw, rgb)
            check(n >= least, "%s in %s: %d pixels (at least %d)" % (what, sh, n, least))
    return fails


def has(lines, text):
    return any(text in l for l in lines)


def steptwo(out, v1, v2, req, serial_text):
    import filecmp
    j1, j2 = "\n".join(v1), "\n".join(v2)
    # the cookie: set by cookie.html; the second start's first request (the bookmark) carries it
    ck = [r for r in req if r.startswith("http GET /cookie.html 200")]
    check(len(ck) >= 2 and "cookie=" not in ck[0] and "cookie=zweb=keks42" in ck[-1],
          "the cookie set at the first start and sent after the restart %s" % ck)
    check(has(v1, "zenith-web: cookies saved"), "the cookies saved at the end")
    # the bookmark, opened from the list at the second start
    check(has(v1, "zenith-web: bookmark http://rsa.test:") and has(v1, "cookie.html: saved"), "the page bookmarked (Ctrl+D)")
    check(has(v2, "zenith-web: store: 1 bookmarks"), "the bookmark read at the second start")
    check(has(v2, "zenith-web: list bookmarks: 1 rows") and has(v2, "zenith-web: open http://rsa.test:") and
          has(v2, "cookie.html from the bookmarks"), "the bookmark opened from the list window")
    # tabs
    check(has(v1, "zenith-web: tabs 2") and has(v1, "zenith-web: tab 1 of 2: http://rsa.test:"),
          "a second tab opened (Ctrl+T) and the first chosen again (Ctrl+Tab)")
    tb = [re.search(r"tab bar (\d+)x(\d+), page \d+ \d+ \d+x(\d+)", l) for l in v1 if "zenith-web: tab bar " in l]
    check(bool(tb) and tb[0] and int(tb[0].group(2)) <= 32 and int(tb[0].group(3)) >= 340,
          "the tab bar one slim row, the page keeps its height %s" % [m.groups() for m in tb if m])
    i2 = [i for i, l in enumerate(v1) if "zenith-web: tabs 2" in l]
    check(bool(i2) and any("zenith-web: tabs 1" in l for l in v1[i2[0]:]), "a tab closed (Ctrl+W)")
    # gzip
    check(any(r.startswith("http GET /gzip.html 200") and "enc=gzip" in r for r in req), "the gzip page sent gzip-coded")
    check(has(v1, "zenith-web: title Packed page"), "the gzip page inflated and shown (its title)")
    # forms
    check(any(r.startswith("http GET /get.html?q=s%C3%B6k 200") for r in req), "the GET form sent (q=sök)")
    want = "namn=R%C3%A4ksm%C3%B6rg%C3%A5s+%C3%A5%C3%A4%C3%B6&dold=1"
    posts = [r for r in req if r.startswith("http POST /post 200")]
    check(any(r.endswith("post=" + want) for r in posts), "the POST form sent with the typed Swedish text %s" % posts)
    # the download, byte for byte
    dl = os.path.join(out, "file.bin")
    check(has(v1, "zenith-web: download done /home/user/Downloads/file.bin: 100000 bytes"), "the download done (100000 bytes)")
    check(os.path.exists(dl) and filecmp.cmp(dl, os.path.join(out, "pages", "file.bin"), shallow=False),
          "the downloaded file is the server's, byte for byte")
    # the login: asked and remembered at the first start, from the keyring at the second
    au = [r for r in req if r.startswith("http GET /secret.html")]
    check(has(v1, "zenith-web: login asked: rsa.test:") and has(v1, "zenith-web: keyring: the password of webuser for rsa.test:")
          and has(v1, " saved"), "the login asked in the bar and the password saved in the keyring")
    check(sum(1 for r in au if "auth=ok" in r) >= 2, "the secret page answered with the login twice %s" % au)
    check(has(v2, "from the keyring") and not has(v2, "zenith-web: login asked"),
          "the second start: the password from the keyring, nothing asked")
    # the history: the completion and the window
    check(has(v2, "zenith-web: url http://rsa.test:") and any(l.endswith("/gzip.html") and "zenith-web: url " in l for l in v2),
          "the address completed from the history (Tab) and opened")
    check(has(v2, "zenith-web: list history: "), "the history window")
    hist = [l for l in serial_text.split("\n") if re.match(r"^\d+\t(http|file)", l)]
    wrong = [l for l in hist if "/secret.html\t" in l and not l.endswith("\t") and not l.endswith("\tSecret page")]
    check(len(hist) >= 5 and not wrong, "the history file: every page with its own title (or none) %s" % wrong)
    sec = [l for l in v1 if "zenith-web: login asked" in l]
    check(bool(sec) and has(v1, "zenith-web: page hidden behind the login bar"),
          "NetSurf's own login page not drawn while the login bar is up")
    # the stack
    st = [l for l in v1 + v2 if "zenith-web: stack: " in l]
    for l in st:
        print("  " + l.strip())
    check(len(st) == 2, "the stack's deepest use said at both ends")


def lowmem(out, low_log):
    log = open(low_log, errors="replace").read() if os.path.exists(low_log) else ""
    v = [l for l in log.splitlines() if "zenith-web: " in l]
    for l in v:
        if "memory" in l or "bar " in l:
            print("  " + l.strip())
    check(has(v, "zenith-web: bar Little memory is free"), "too little memory: the warning at the start")
    check(has(v, "zenith-web: memory low") and has(v, "zenith-web: bar Memory ran"),
          "too little memory: the low-memory path ran and the bar said so")


if __name__ == "__main__":
    if sys.argv[1] == "pics":
        pics(sys.argv[2])
    elif sys.argv[1] == "script":
        script(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "serial":
        serial()
    elif sys.argv[1] == "lowscript":
        lowscript(sys.argv[2])
    elif sys.argv[1] == "lowserial":
        lowserial()
    elif sys.argv[1] == "check":
        sys.exit(1 if checks(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5]) else 0)
