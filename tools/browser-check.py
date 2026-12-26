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
keyring without a question, the history window. The second run: a machine with too little memory says so.

Step 3 (section 14), a third and a fourth start in the first run: the script page without JavaScript (<noscript>),
F6 turns scripts on (D120: the JavaScript part loaded once, mid-session; document.write, textContent, innerHTML
drawn; the timer and a click seen in the title),
a form checked by its script (a short name refused, a good one sent), the script-heavy page (the memory), the
"Always use JavaScript" mark from the menu, a runaway loop stopped by the time limit, one stopped by Esc, F6 off for
the site; the fourth start follows the setting (its welcome page with scripts), Shift+F6 turns it off. (The old name
zenith-web-js, which runs zenith-web -j, starts the 1.5x run, the sites and the small machine's second start.)
ONLY=pages, js, sites, low or scale (tools/browser-test.sh's ZWEB_ONLY): that part alone, its checks alone."""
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
LOWSHOTS = ["low", "lowjs", "lowjs2"]
JSSHOTS = ["nojs", "js", "click", "short", "sent", "heavy", "tls-js", "modern-dom", "modern-spa", "canvas", "typed", "report", "report-tab",
           "report-saved", "audio", "loop", "esc", "back",
           "setting", "off"]
ONLY = os.environ.get("ONLY", "")
SITES = os.environ.get("ZWEB_SITES", "") == "1"      # (the sites' copies were fetched: tools/browser-sites.py)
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
    # (patches 0047, 0051) the deepest the box limit lets through, of the kinds that take the most stack
    for how in ("grid", "flex", "grid;grid-template-columns:1fr 1fr"):
        deep += ['<div style="display:%s">' % how] * 130 + ["</div>"] * 130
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
PAGE = (6, 30)                          # the page's top left in the window (the tab bar hidden): D108's kit, a margin of
                                        # 6, the toolbar's 20-pixel buttons, a gap of 4 (16, 48 before)
BACK = (PAGE[0] + 24, 16)               # the Back button (48 wide, 20 high, at the margin)
LINK = (PAGE[0] + 184, PAGE[1] + 32)
FIELD = (PAGE[0] + 100, PAGE[1] + 52)   # form.html's text field, and its GET button
GETBTN = (PAGE[0] + 260, PAGE[1] + 115)
TAB, CTAB, STAB = "key 0x42", "key 0x42 0x%02x" % CTRL, "key 0x42 0x%02x" % SHIFT
ESC = "key 0x45"


def go(url, wait):
    return ctrl("l") + ctrl("u") + typ(url + "\n") + ["sleep %d" % wait]


def jsdump(name):
    return ["moveto %d %d" % (W - 10, H - 10), "dump /home/user/zwjs-%s.raw" % name]


# the script pages' places in the window (zenith-web with JavaScript at 1x, the daylight theme; found from the first run's dumps)
# places on the screen (the window's frame at FRAME): the page's background, js.html's timer block and its block
# turned by the click (from a run's dumps)
IN = (FRAME[0] + 1 + PAGE[0], FRAME[1] + 30 + PAGE[1])     # the page's top left on the screen (Daylight's frame 1, 30)
PAGEBG = (IN[0] + 433, IN[1] + 182)
TIMERBLOCK = (IN[0] + 143, IN[1] + 216)
CLICKBLOCK = (IN[0] + 143, IN[1] + 260)
JSBTN = (PAGE[0] + 168, PAGE[1] + 307)  # js.html's button (its first run's dump; D94: 16-pixel text)
JSSEND = (PAGE[0] + 258, PAGE[1] + 81)  # jsform.html's Skicka (D107: its middle; Firefox's narrower padding)
JSNAME = (PAGE[0] + 190, PAGE[1] + 81)  # its name field (after "ab")
SVGICON = (IN[0] + 53, IN[1] + 152)     # jssvg.html's icon, its line's left side (from a run's dump)
F6, SF6 = "key 0x55", "key 0x55 0x%02x" % SHIFT
PRSAVE = (558, 66)                      # the bar's Save when print() asks (measured on report-tab)
REPBTN = (PAGE[0] + 52, PAGE[1] + 53)   # jsreport.html's PDF button (the header's left; D94: from a run's dump)


def jspart(hp, sp):
    """the third and fourth starts (section 14): the window at FRAME (-at; a hand-over keeps the place). A 68020's
    times vary (the first page with JavaScript compiles runtime.js): the steps wait for what the pages draw
    (ztgallery waitpixel: the page's own colours at known places of the screen)"""
    run = "run /bin/sudo -u user /bin/zenith-web -v -at %d %d" % FRAME
    h = "http://rsa.test:%s/" % hp
    def until(secs, where, rgb):
        return ["waitpixel %d %d %d %s" % (secs, where[0], where[1], rgb)]
    s = [run + " " + h + "js.html"] + until(300, PAGEBG, "f0f0d0") + ["sleep 3000"] + jsdump("nojs")
    s += [F6, "sleep 5000"] + until(900, TIMERBLOCK, "e07010") + ["sleep 3000"] + jsdump("js")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % JSBTN] + until(120, CLICKBLOCK, "c02080") + ["sleep 2000"]
    s += jsdump("click")
    s += go(h + "jsform.html", 1000) + until(300, PAGEBG, "e0d0f0") + ["sleep 10000"]
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % JSSEND, "sleep 8000"] + jsdump("short")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % JSNAME, "sleep 1500"] + typ("ra")    # (the caret after "ab")
    s += ["sleep 3000", "frameat %d %d" % FRAME, "clickin %d %d" % JSSEND] + until(300, PAGEBG, "c0c080")
    s += ["sleep 3000"] + jsdump("sent")
    s += go(h + "jsheavy.html", 1000) + until(600, PAGEBG, "c8e8c8") + ["sleep 5000"] + jsdump("heavy")
    # (D117) an HTTPS page with the JavaScript part loaded: the name looked up without blocking, the TLS helper's
    # pipe read without blocking (the 68020's stall on prisjakt.nu, d94-render.md section 24)
    # (a 68020's TLS handshake: ~50 s in FS-UAE)
    s += go("https://rsa.test:%s/tls.html" % sp, 1000) + until(300, PAGEBG, "806020") + ["sleep 2000"] + jsdump("tls-js")
    # D90: two pages of the modern-web corpus (tools/tests/browser/modern: each checks itself, its title says
    # "PASS name P/N" and its background turns green); ?slow=60 stretches their time limits for the 68020
    # (each its own green, spa.html's data-ok: the spa page's wait for dom-basics' green ended at once, and the next
    # address was typed while spa still loaded: D116; ?ok= too, though the 68k's run showed location.search empty)
    for name, pg, ok in (("modern-dom", "dom-basics", "30c030"), ("modern-spa", "spa", "20a050")):
        s += go(h + "modern/%s.html?slow=60&trace&ok=%s" % (pg, ok), 1000) + until(900, PAGEBG, ok) + ["sleep 1000"] + jsdump(name)
    # D90 step 4: canvas 2D (the page checks its pixels and turns green) and Web Audio (a square wave through a
    # ScriptProcessorNode; sndd's state taken while it plays: /root/zw/snd.sh runs play -S into /home/user/snd.txt)
    # (each page its own colour when it passes: a wait for a colour the page before also had ends at once)
    s += go(h + "canvas.html", 1000) + until(600, PAGEBG, "20a0a0") + ["sleep 1000"] + jsdump("canvas")
    s += go(h + "typedarrays.html", 1000) + until(600, PAGEBG, "a020a0") + ["sleep 500"] + jsdump("typed")
    # section 18: a month summary's patterns (a grid of label-over-number stats, a badge, a small button), its button
    # (window.open('', '_blank'), document.write, close, print): the written page in a new tab, the page saved
    s += go(h + "jsreport.html", 1000) + until(600, PAGEBG, "c8b8e0") + ["sleep 1000"] + jsdump("report")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % REPBTN] + until(300, PAGEBG, "b0e0c0") + ["sleep 1000"]
    s += jsdump("report-tab") + ["clickin %d %d" % PRSAVE, "sleep 3000"] + ctrl("w") + until(120, PAGEBG, "c8b8e0") + ["sleep 1000"] + jsdump("report-saved")
    s += go(h + "audio.html", 1000) + until(900, PAGEBG, "2060e0") + ["sleep 500", "run /bin/sh /root/zw/snd.sh",
                                                                        "sleep 1000"] + jsdump("audio")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % (PAGE[0] + 300, PAGE[1] + 200), "sleep 1000"]   # (a click stops it)
    s += [SF6, "sleep 3000"]                                # Always use JavaScript (Shift+F6: saved, stays here)
    # the runaway loop (the page is drawn once the time limit stopped it), and a loop stopped by Esc
    s += go(h + "jsloop.html", 1000) + until(600, PAGEBG, "d0e0f0") + ["sleep 3000"] + jsdump("loop")
    # (ztgallery's sleep is in ticks, 1/100 s: Esc 4 s after the page is drawn, its loop started a second after its
    # load, before the time limit's 10 s; until 2026-12-17 it came 50 s later, after the limit had stopped the loop)
    s += go(h + "jsesc.html", 1000) + until(600, PAGEBG, "f0d0a0") + ["sleep 400", ESC, "sleep 1500"] + jsdump("esc")
    s += go(h + "js.html", 1000) + until(600, TIMERBLOCK, "e07010") + ["sleep 2000", F6, "sleep 90000"]
    s += jsdump("back")
    s += ctrl("q", 3000)
    s += [run, "sleep 240000"] + jsdump("setting")         # (the setting: scripts on, welcome.html; D120: the part loaded)
    s += [SF6, "sleep 90000"] + jsdump("off")               # (the setting off: the page again without its scripts)
    # D113: zenith-web's SVG part, loaded on demand (d94-render.md section 21): no page before this one had an SVG
    s += go(h + "jssvg.html", 1000) + until(600, PAGEBG, "e8f0e0") + ["sleep 3000"] + jsdump("svg-web")
    # (scripts are off there: the icon its script makes is not in the page; F6: the page again with them, the icon drawn)
    s += [F6] + until(600, SVGICON, "b030c0") + ["sleep 500"] + jsdump("svg-js")
    s += ctrl("q", 3000)
    return s


# section 19 (D93): the desktop at 1.5x (the user's settings "scale 1.5", written onto the image by browser-test.sh):
# the page drawn at 1.5x as a whole; places inside the window (clickin), read from the first 1.5x run's screenshots
S15NAME, S15SEND, S15PDF = (164, 155), (364, 155), (52, 104)    # jsform's field (right of "ab"), Skicka (D107: its middle); the PDF button (D94: the page's 16-pixel text; clickin adds 40, 78 here; D108: -16, -31)


def scalepart(hp):
    run = "run /bin/sudo -u user /bin/zenith-web-js -v -at %d %d" % FRAME
    h = "http://rsa.test:%s/" % hp
    s = [run + " " + h + "jsform.html", "sleep 30000"] + jsdump("s15-form")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % S15NAME, "sleep 1500"] + typ("ra")
    s += ["sleep 3000", "frameat %d %d" % FRAME, "clickin %d %d" % S15SEND, "sleep 9000"]
    s += jsdump("s15-sent")
    s += go(h + "index.html", 1000) + ["sleep 9000"] + jsdump("s15-index")
    s += go(h + "jsreport.html", 1000) + ["sleep 12000"] + jsdump("s15-report")
    s += ["frameat %d %d" % FRAME, "clickin %d %d" % S15PDF, "sleep 12000"] + jsdump("s15-tab")
    s += ctrl("q", 3000)
    return s


def scalechecks(out, lines, req):
    j = [l[l.index("zenith-web: "):] for l in lines if "zenith-web: " in l]
    for l in j:
        if "window " in l or "done " in l or "title " in l or "bar " in l or "print" in l:
            print("  " + l.strip())
    check(any(l.startswith("zenith-web: window 1008x") for l in j),
          "1.5x: the window made at 1.5x (1008 pixels wide: 672 at 1x)")
    check(any(r.startswith("http GET /get.html?js=abra 200") for r in req) and has(j, "zenith-web: title Search page"),
          "1.5x: the form's field clicked at its drawn place, typed into, its button clicked, sent ('abra')")
    check(has(j, "zenith-web: title Printed") and has(j, "zenith-web: title Report - March / m3"),
          "1.5x: the report's PDF button hit at its drawn place, the written page in a new tab")
    for name, rgb, least in [("s15-report", (0xe6, 0x7e, 0x22), 1000), ("s15-report", (0xe7, 0x4c, 0x3c), 700),
                             ("s15-index", (0xc0, 0x30, 0x30), 180 * 120 - 3000),
                             ("s15-tab", (0xb0, 0xe0, 0xc0), 100000)]:
        raw = os.path.join(out, "zwjs-%s.raw" % name)
        n = count(raw, rgb) if os.path.exists(raw) else -1
        check(n >= least, "zwjs-%s: %s %d pixels (at least %d)" % (name, rgb, n, least))


def script(hp, sp):
    run = "run /bin/sudo -u user /bin/zenith-web -v"
    if ONLY == "scale":
        s = ["session", "sleep 1500", "sessionuid 1000"] + scalepart(hp)
        s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
        print("\n".join(s))
        return
    if ONLY == "js":
        s = ["session", "sleep 1500", "sessionuid 1000"] + jspart(hp, sp)
        s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
        print("\n".join(s))
        return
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
    if SITES:                               # Aminet (a copy): the front page, a search, a readme
        a = "http://aminet.test:%s/" % hp
        s += go(a, 1200000) + dump("aminet")         # (235 KB and ~350 pictures: minutes on a 68020)
        s += go(a + "search?query=lha", 240000) + dump("aminet-search")
        s += go(a + "package/util/arc/lha", 120000) + dump("aminet-readme")
    s += ctrl("q", 2500)
    # the second start: the bookmark from the list (the cookie again), the completion, the login from the keyring
    s += [run, "sleep 5000"]
    s += ctrl("b", 1500) + dump("bookmarks") + ["key 0x44", "sleep 4000"] + dump("bmopen")
    s += ctrl("l") + ctrl("u") + typ("rsa.test:%s/gz" % hp) + ["sleep 500", TAB, "sleep 300", "key 0x44", "sleep 4000"]
    s += dump("completed")
    s += go(h + "secret.html", 6000) + dump("secret2")
    s += ctrl("h", 1500) + dump("history") + [ESC, "sleep 500"]
    s += ctrl("q", 2500)
    if ONLY != "pages":
        s += jspart(hp, sp)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def lowscript(hp):
    """the second run: a machine with too little memory (8 MB of fast RAM, the pretend card's 2.5 MB in it)"""
    run = "run /bin/sudo -u user /bin/zenith-web -v http://rsa.test:%s/index.html" % hp
    s = ["session", "sleep 1500", "sessionuid 1000", run, "sleep 15000"] + dump("low")
    s += [F6, "sleep 2000"] + dump("lowjs")                  # step 3: the part refused for its memory, said in the bar
    s += ctrl("q", 2500)
    s += ["run /bin/sudo -u user /bin/zenith-web-js -v -at %d %d http://rsa.test:%s/js.html" % (FRAME + (hp,)),
          "sleep 20000"] + dump("lowjs2")
    s += ctrl("q", 2500)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
    print("\n".join(s))


def sitescript(hp):
    """the third boot: 64 MB on Zorro III. Aminet's front page in zenith-web (235 KB, ~1,000 table rows: it failed on
    a machine with plenty of memory until 2026-12-17, the allocator's regions full), then (step 3, section 14) the
    partner's sites (copies on the PC's server) in zenith-web-js with root's script-time 600 s (a stock 68020's
    times are measured). As root (no keyring needed)."""
    s = ["session", "sleep 1500"]
    s += ["run /bin/zenith-web -v -at %d %d http://aminet.test:%s/" % (FRAME + (hp,)), "sleep 1500000"]
    s += jsdump("aminet64") + ctrl("q", 3000)
    run = "run /bin/zenith-web-js -v -at %d %d http://bytebandit.test:%s/lastguide/" % (FRAME + (hp,))
    s += [run, "sleep 900000"] + jsdump("lastguide")
    s += go("http://bytebandit.test:%s/salary/" % hp, 240000) + jsdump("salary")
    s += go("http://droppoint.test:%s/login.php" % hp, 240000) + jsdump("droppoint")
    s += ctrl("q", 3000)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
    print("\n".join(s))


def siteserial():
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("sh /root/zw/setup.sh") + ["wait setup-done 120"]
    s += send("/bin/ztgallery -fb %dx%dx4 -s /root/zw/sites.txt" % (W, H)) + ["wait zenith: leaving 6000", "sleep 8"]
    s += mark(7, "sync")
    s += ["sleep 2", "shot end"]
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
    s += mark(6, "cat .config/zenith-web/settings")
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


def count(raw, rgb, tol=6, box=None):
    """pixels of the dump within tol of rgb in each channel (the dump: 32-bit pixels, X R G B); box (x0, y0, x1, y1):
    only there"""
    import numpy as np
    a = np.frombuffer(open(raw, "rb").read(), np.uint8)
    a = a[:a.size // 4 * 4].reshape(-1, 4).astype(np.int16)
    if box:
        if a.shape[0] < W * H:
            return 0
        a = a[:W * H].reshape(H, W, 4)[box[1]:box[3], box[0]:box[2]].reshape(-1, 4)
    m = (abs(a[:, 1] - rgb[0]) <= tol) & (abs(a[:, 2] - rgb[1]) <= tol) & (abs(a[:, 3] - rgb[2]) <= tol)
    return int(m.sum())


def checks(out, serial_log, http_log, low_log, site_log=None):
    log = open(serial_log, errors="replace").read()
    req = open(http_log).read().split("\n") if os.path.exists(http_log) else []
    if ONLY in ("", "sites"):               # (the other parts alone: no boot with the sites)
        sitechecks(out, site_log, req)
    if ONLY == "sites":
        return fails
    if ONLY == "scale":
        scalechecks(out, log.splitlines(), req)
        return fails
    if ONLY == "js":
        jschecks(out, log.splitlines(), req, log)
        return fails
    if ONLY == "low":
        lowmem(out, low_log)
        return fails
    # (step 3's starts follow step 2's two: the third start of zenith-web begins them)
    allv = [l for l in log.splitlines() if "zenith-web: " in l]
    third = [i for i, l in enumerate(allv) if "zenith-web: memory at start" in l]
    js_lines = allv[third[2]:] if len(third) > 2 else []
    v = [l for l in (allv[:third[2]] if len(third) > 2 else allv) if "zenith-web: " in l]
    starts = [i for i, l in enumerate(v) if "zenith-web: memory at start" in l]
    v1 = v[:starts[1]] if len(starts) > 1 else v
    v2 = v[starts[1]:] if len(starts) > 1 else []
    check(len(starts) == 2, "two starts of zenith-web in the first run before the JavaScript part (%d)" % len(starts))
    titles = [re.sub(r".*zenith-web: title ", "", l) for l in v if "zenith-web: title " in l]
    for t in ["Local page", "Zenix browser test", "Second page", "Secure page"]:
        check(t in titles, "the title %r shown" % t)
    check(titles.count("Zenix browser test") >= 2, "the first page again after Back")
    done = [l for l in v if "zenith-web: done " in l]
    check(len(done) >= 5, "%d pages done (5 expected: local, index, page two, back, HTTPS)" % len(done))
    # (D117: -v also says each fetch's start, end and state; a failure is any other fetch line)
    # (round 14: tlspipe -r's session and verified intermediate, said with -v, are not failures either)
    ff = [l for l in v if "fetch " in l and not re.search(r": (started|done, \d+ bytes in \d+ ms|\w[\w ]* for \d+ s)$|"
                                                           r"fetches waiting to start: |: TLS session (new \(kept\)|resumed|"
                                                           r"none \(the server keeps none\))$|: TLS: an intermediate "
                                                           r"certificate verified \(kept for later chains\)$", l.strip())]
    check(not ff, "no fetch failed" + "".join("\n  " + l for l in ff))
    mem = [l for l in v if "zenith-web: memory " in l]
    for l in mem:
        print("  " + l.strip())
    for l in done:
        print("  " + l.strip())
    for path in ["/index.html", "/style.css", "/pic.png", "/pic.jpg", "/pic.gif", "/page2.html"]:
        check(any(r.startswith("http GET %s 200" % path) for r in req), "HTTP GET %s answered" % path)
    check(any(r.startswith("https GET /tls.html 200") for r in req), "HTTPS GET /tls.html answered")
    steptwo(out, v1, v2, req, log)
    if ONLY != "pages":
        jschecks(out, js_lines, req, log)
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
    size = os.path.getsize(os.path.join(os.path.dirname(os.path.abspath(__file__)), "tests", "browser", "gzip.html"))
    said = [m.group(1) for m in (re.search(r"fetch http://rsa\.test:\d+/gzip\.html: done, (\d+) bytes in ", l) for l in v1) if m]
    check(said and set(said) == {str(size)}, "a gzip page's fetch says its unpacked size (%s of %d bytes)" % (said, size))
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
    check(has(v1, "zenith-web: login asked: rsa.test:") and has(v1, "zenith-web: keyring: the password for rsa.test:")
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
    # Aminet's copy (step 3's requirement on step 2's path): the front page, a search, a readme
    if SITES:
        # (the front page needs about 11 MB in use, 17 MB held: on this 24 MB machine with the desktop it may run out;
        # then the low-memory bar must say so with a reason. Laid out whole: the 64 MB boot, below)
        dn = [l for l in v1 if "zenith-web: done http://aminet.test:" in l]
        for l in dn:
            print("  " + l.strip())
        whole = any(re.search(r"aminet.test:\d+/: \d+x(\d+)", l) and int(re.search(r"x(\d+),", l).group(1)) > 3000
                    for l in dn)
        low = any("zenith-web: memory low" in l and "failed first" in l for l in v1) and has(v1, "zenith-web: bar Memory ran low")
        for t, path in [("Aminet - Latest packages", "/"), ("Aminet - ", "/search?query=lha"),
                        ("Aminet - util/arc/lha", "/package/util/arc/lha")]:
            check(any(l.startswith("site aminet.test GET %s 200" % path) for l in req) and
                  (has(v1, "zenith-web: title " + t) or path == "/" and low), "Aminet: %s shown (%r)" % (path, t))
        check(whole or low, "Aminet's front page laid out whole (taller than 3000 pixels), or memory ran low and the bar "
              "said so (24 MB): %s" % ("whole" if whole else "memory ran low"))
    else:
        print("SKIP Aminet (no copy: the PC had no internet)")
    # the stack
    st = [l for l in v1 + v2 if "zenith-web: stack: " in l]
    for l in st:
        print("  " + l.strip())
    check(len(st) == 2, "the stack's deepest use said at both ends")


def jschecks(out, lines, req, serial_text):
    """step 3 (section 14; D120: one program, JavaScript its part): the third and fourth starts, from their -v lines,
    the server's log and the screenshots zwjs-*.raw"""
    v = [l[l.index("zenith-web: "):] for l in lines if "zenith-web: " in l]
    starts = [i for i, l in enumerate(v) if "memory at start" in l]
    loads = [i for i, l in enumerate(v) if "zenith-web: part /lib/zenith-web/js loaded at " in l]
    first = starts[0] if starts else 0
    before = v[first:loads[0]] if loads else v[first:]
    # j: what the page's scripts did (from the part's load on); w: every line
    j = v[loads[0]:] if loads else []
    w = v
    for l in v:
        if "memory " in l or "done " in l or "js: " in l or "part " in l or "settings" in l or "bar " in l:
            print("  " + l.strip())
    # (D120, docs/d120-js-module.md 10) JavaScript off: the script page shown, its scripts not run, the part never
    # read, the memory without it; F6 mid-session: the part loaded once, the page again with its scripts
    check(has(before, "zenith-web: title Script page") and not any(" part /lib/zenith-web/js" in l for l in before) and
          not any("JavaScript " in l for l in before if " done " in " " + l or "memory " in l),
          "JavaScript off: the script page shown without its scripts, the JavaScript part never loaded")
    use = lambda l: int(re.search(r"in use (\d+) KB", l).group(1)) if re.search(r"in use (\d+) KB", l) else None
    u0 = [use(l) for l in before if l.startswith("zenith-web: done ") and use(l) is not None]
    u1 = [use(l) for l in j if l.startswith("zenith-web: done ") and use(l) is not None]
    check(len(loads) >= 1 and has(j, "zenith-web: js: the standard part loaded") and has(j, "zenith-web: title Script page")
          and u0 and u1 and u1[0] >= u0[-1] + 800,
          "F6: the JavaScript part loaded mid-session and the page shown again with it (in use %s KB -> %s KB)" %
          (u0[-1:] , u1[:1]))
    one = [i for i in loads if (not [s0 for s0 in starts if s0 > loads[0] and s0 < i])]
    check(len(one) == 1, "the part loaded once in that start, kept for the later pages (%d loads)" % len(one))
    # (D116) the symbols font: read at the first character the Go fonts lack (the heading's check and menu bar), each
    # glyph drawn at its size when first shown
    sy = [l.strip() for l in w if "symbols: " in l]
    for l in sy[:4]:
        print("  " + l)
    check(has(w, "zenith-web: symbols: zenix-symbols.ttf read") and has(w, "zenith-web: symbols: U+2713 at ") and
          has(w, "zenith-web: symbols: U+2630 at "), "the symbols font read for the script page's heading, its two glyphs drawn")
    check(has(j, "zenith-web: title Timer ran"), "the page's timer ran (its title changed by setTimeout)")
    check(has(j, "zenith-web: title Clicked"), "the button's click handler ran (the title)")
    check(has(j, "zenith-web: title Name too short"), "the form's script refused the short name")
    sent = [r for r in req if r.startswith("http GET /get.html?js=")]
    check(any(r.startswith("http GET /get.html?js=abra 200") for r in sent) and has(j, "zenith-web: title Search page"),
          "the form's script sent the good name (location.href) %s" % sent)
    check(not any(r.startswith("http GET /get.html?js=ab ") for r in req), "the short name never reached the server")
    check(has(j, "zenith-web: done http://rsa.test:") and any("/jsheavy.html: " in l and " done " in " " + l for l in j),
          "the script-heavy page done")
    check(any(l.startswith("zenith-web: fetch https://rsa.test:") and l.rstrip().endswith("/tls.html: started") for l in j)
          and any(l.startswith("zenith-web: fetch https://rsa.test:") and "/tls.html: done, " in l for l in j)
          and has(j, "zenith-web: title Secure page"),
          "the HTTPS page with the JavaScript part loaded: fetched (name lookup and TLS) and shown")
    check(any(l.startswith("zenith-web: fetch https://rsa.test:") and "TLS session new (kept)" in l for l in j),
          "(round 14) tlspipe -r handed its new TLS session back to the browser for the next connection")
    for pg, n in (("dom-basics", 22), ("spa", 10)):         # (D90: the modern-web corpus's sample)
        check(any(l.startswith("zenith-web: title PASS %s %d/%d" % (pg, n, n)) for l in j),
              "the modern-web page %s: all %d of its checks passed (its title)" % (pg, n))
    check(has(j, "zenith-web: title Canvas PASS"), "canvas 2D: the page's drawing read back right (its title)")
    check(has(j, "zenith-web: title Typed PASS"), "typed arrays little-endian on the 68k: values and byte layout (its title)")
    # section 18: the report page's button: the written page in a new tab (its title), saved for print, the bar
    check(has(j, "zenith-web: title Printed") and not has(j, "zenith-web: title Header clicked") and
          has(j, "zenith-web: title Report - March / m3"),
          "window.open('', '_blank'): the written page shown in a new tab, the click not passed to the header")
    check(any("zenith-web: print: " in l and " saved as /home/user/" in l and "Report-March-m3" in l for l in j) and
          any(re.match("zenith-web: bar No printing here: save .* page as ~/", l) for l in j) and
          has(j, "zenith-web: bar The page is saved as ~/"),
          "print(): the bar asks; Save: the page in the home folder, the bar says where")
    au = [l for l in j if "audio: " in l or "title Audio" in l]
    check(any(l.startswith("zenith-web: audio: a stream at ") for l in j) and has(j, "zenith-web: title Audio playing"),
          "Web Audio: a sound stream opened and the context running %s" % au[:3])
    snd = open(os.path.join(out, "snd.txt"), errors="replace").read() if os.path.exists(os.path.join(out, "snd.txt")) else ""
    print("  " + snd.strip().replace("\n", "\n  "))
    # (sndd's stream on channels 0 and 1 at period 322, 11 kHz since D103, and halves played from it: the page's samples
    # reached Paula. On an emulated 68020 the page cannot render its sound in time in JavaScript, so at the moment play -S looks the
    # channels may be stopped for want of sound, docs/d90-modern-web.md section 9)
    reqs = [int(x) for x in re.findall(r"(?m)^ch[01]: \w+ +per 32\d vol \d+ len \d+ reqs (\d+) stream 1", snd)]
    check(re.search(r"1 stream\(s\)", snd) is not None and len(reqs) == 2 and reqs[0] > 0,
          "the page's samples reached sndd: one stream on channels 0 and 1 at about 11 kHz, halves played (play -S)")
    check(any(l.startswith("zenith-web: audio: closed after ") or l.startswith("zenith-web: audio: the page went after ")
              for l in j), "the stream closed when the page stopped it (a click: AudioContext.close)")
    check(any("js: a script stopped after" in l and "the time limit" in l for l in j) and
          has(j, "zenith-web: bar A script ran over 10 s"), "the runaway loop stopped by the time limit, the bar said so")
    check(any("js: a script stopped after" in l and "(Esc)" in l for l in j), "a runaway loop stopped by Esc")
    check(has(j, "zenith-web: settings: javascript yes"), "Always use JavaScript turned on (Shift+F6, saved)")
    check(has(v, "zenith-web: js: scripts on for this site") and has(j, "zenith-web: js: scripts off for this site"),
          "F6: scripts on, later off, for the test site (script-sites), the page again each time")
    check(len(starts) >= 2 and any(" part /lib/zenith-web/js loaded at " in l for l in v[starts[1]:]) and
          any(l.startswith("zenith-web: done file:///usr/share/zenith-web/welcome.html: ") and "JavaScript " in l
              for l in v[starts[1]:]),
          "the next start followed the setting: the part loaded for its welcome page, which ran with scripts")
    check(has(j, "zenith-web: settings: javascript no"), "Shift+F6 turned the setting off")
    # (D110: the tick writes only its own line, zset.c; the other lines are the file's, the defaults when absent)
    check("javascript no" in serial_text and "# zenith-web's settings" in serial_text,
          "the settings file kept (javascript no)")
    # D113: the SVG part read only by the page with SVG (the last start's), once, and its pictures drawn
    part = [i for i, l in enumerate(w) if "svg: the SVG part /lib/zenith-web/svg loaded at " in l]
    svgt = [i for i, l in enumerate(w) if l.startswith("zenith-web: title SVG page")]
    check(len(part) == 1 and svgt and part[0] > max(starts) and
          not has(w, "SVG pictures are not shown"),
          "zenith-web read its SVG part once, in the start that showed the SVG page (%s)" % [w[i] for i in part])
    jst = [l for l in j if "zenith-web: stack: " in l]
    for l in jst:
        print("  " + l.strip())
    for name, rgb, least in [("nojs", (0x40, 0xa0, 0x40), -1), ("js", (0x40, 0xa0, 0x40), 8000),
                             ("js", (0x20, 0x50, 0xc0), 8000), ("js", (0xe0, 0x70, 0x10), 8000),
                             ("click", (0xc0, 0x20, 0x80), 8000),
                             ("short", (0xe0, 0xd0, 0xf0), 20000), ("sent", (0xc0, 0xc0, 0x80), 20000),
                             ("heavy", (0xc8, 0xe8, 0xc8), 20000), ("tls-js", (0x80, 0x60, 0x20), 20000), ("modern-dom", (0x30, 0xc0, 0x30), 20000),
                             ("modern-spa", (0x20, 0xa0, 0x50), 20000), ("canvas", (0xe0, 0x80, 0x20), 6000),
                             ("canvas", (0x20, 0xa0, 0xa0), 20000), ("typed", (0xa0, 0x20, 0xa0), 20000),
                             ("report", (0xe6, 0x7e, 0x22), 450), ("report", (0xe7, 0x4c, 0x3c), 300),
                             ("report-tab", (0xb0, 0xe0, 0xc0), 20000), ("report-saved", (0xc8, 0xb8, 0xe0), 20000),
                             ("audio", (0x20, 0x60, 0xe0), 20000),
                             ("loop", (0x20, 0x80, 0x80), 8000),
                             ("loop", (0xd0, 0xe0, 0xf0), 20000), ("back", (0xf0, 0xf0, 0xd0), 20000),
                             ("back", (0x40, 0xa0, 0x40), -1),
                             ("svg-web", (0x30, 0xa0, 0x50), 1200), ("svg-web", (0xc0, 0x20, 0x20), 150),
                             # (the icon's own colour, only its script gives it: none without scripts, F6's page with)
                             ("svg-web", (0xb0, 0x30, 0xc0), -1), ("svg-js", (0xb0, 0x30, 0xc0), 50),
                             ("svg-js", (0x30, 0xa0, 0x50), 1200)]:
        raw = os.path.join(out, "zwjs-%s.raw" % name)
        if not os.path.exists(raw):
            check(False, "the screenshot zwjs-%s was taken" % name)
            continue
        n = count(raw, rgb)
        if least < 0:
            check(n < (20 if name == "svg-web" else 500), "zwjs-%s: no %s (%d pixels): no script ran" % (name, rgb, n))
        else:
            check(n >= least, "zwjs-%s: %s %d pixels (at least %d)" % (name, rgb, n, least))


def sitechecks(out, site_log, req):
    """the third boot: the partner's sites in zenith-web with JavaScript (the old name zenith-web-js) on the 68060"""
    if not SITES:
        print("SKIP the partner's sites (no copy: the PC had no internet)")
        return
    log = open(site_log, errors="replace").read() if site_log and os.path.exists(site_log) else ""
    j = [l[l.index("zenith-web: "):] for l in log.splitlines() if "zenith-web: " in l]
    for l in j:
        if "memory" in l or "done " in l or "js: " in l or "bar " in l:
            print("  " + l.strip())
    rq = [r for r in req if r.startswith("site ")]
    check(any(r.startswith("site bytebandit.test GET /lastguide/assets/") and r.endswith(".js 200") for r in rq) and
          has(j, "zenith-web: title Lastguide") and any("/lastguide/: " in l for l in j if l.startswith("zenith-web: done")),
          "lastguide: the page and its 525 KB module fetched, the page done")
    check(not any(("bar " in l or "js: a script stopped" in l) for l in j[:[k for k, l in enumerate(j) if "/salary/" in l][0]]
                  if any("/salary/" in l for l in j)), "lastguide: no script stopped, no memory word in the bar")
    check(has(j, "zenith-web: title Salary Tracker Pro") and
          any(r.startswith("site bytebandit.test GET /salary/script.js 200") for r in rq), "salary: shown, its script fetched")
    w = [l[l.index("zenith-web: "):] for l in log.splitlines() if "zenith-web: " in l]
    am = [l for l in w if "zenith-web: done http://aminet.test:" in l]
    for l in am + [l for l in w if "memory" in l]:
        print("  " + l.strip())
    check(any(re.search(r"/: \d+x(\d+),", l) and int(re.search(r"/: \d+x(\d+),", l).group(1)) > 3000 for l in am)
          and not has(w, "zenith-web: title Error occurred"), "Aminet's front page laid out whole with 64 MB")
    check(not has(w, "zenith-web: memory low") and not has(w, "zenith-web: bar Memory ran"),
          "Aminet's front page with 64 MB: no low-memory bar")
    check(has(j, "zenith-web: title DropPoint") and
          sum(1 for r in rq if r.startswith("site droppoint.test GET /assets/js/")) >= 8, "droppoint.se: shown, its 8 scripts fetched")
    # the page's part of the window (FRAME, the title bar, the toolbar, the bar if shown): its text (dark pixels)
    page = (FRAME[0] + PAGE[0], FRAME[1] + 29 + PAGE[1] + 40, FRAME[0] + PAGE[0] + 620, FRAME[1] + 29 + PAGE[1] + 390)
    for name, rgb, tol, least in [("lastguide", (0, 0, 0), 80, 300), ("salary", (0x27, 0xae, 0x60), 8, 5000),
                                  ("droppoint", (0, 0, 0), 80, 300)]:
        raw = os.path.join(out, "zwjs-%s.raw" % name)
        n = count(raw, rgb, tol, page) if os.path.exists(raw) else 0
        check(n >= least, "zwjs-%s: the page drawn (%s: %d pixels in the page, at least %d)" % (name, rgb, n, least))


def lowmem(out, low_log):
    log = open(low_log, errors="replace").read() if os.path.exists(low_log) else ""
    v = [l for l in log.splitlines() if "zenith-web: " in l]
    for l in v:
        if "memory" in l or "bar " in l:
            print("  " + l.strip())
    check(has(v, "zenith-web: bar Little memory is free"), "too little memory: the warning at the start")
    check(has(v, "zenith-web: memory low") and has(v, "zenith-web: bar Memory ran"),
          "too little memory: the low-memory path ran and the bar said so")
    # step 3 (section 14): JavaScript on the small machine fails cleanly
    check(has(v, "zenith-web: bar JavaScript needs about"), "too little memory: F6 refused, the bar says how much JavaScript needs")
    # (D120: zenith-web-js is the old name: zenith-web -j; the lines after that start)
    ls = log.splitlines()
    # (ztgallery says only the program it runs, "ztgallery: run /bin/sudo: PID": the second sudo is zenith-web-js's;
    # round 14: the check looked for the whole command line, which is never said, so it could not pass)
    at = [i for i, l in enumerate(ls) if "ztgallery: run /bin/sudo:" in l][1:]
    js = [l for l in ls[at[-1]:] if "zenith-web: " in l] if at else []
    for l in js:
        print("  " + l.strip())
    check(at and (not js or has(js, "zenith-web: bar JavaScript needs about") or has(js, "zenith-web: bar Too little memory")
                  or has(js, "zenith-web: bar Memory ran") or has(js, "zenith-web: memory at the end")),
          "too little memory: zenith-web-js (zenith-web -j) started directly ends cleanly or says why (%d lines)" % len(js))
    check("panic" not in log and "guru" not in log.lower(), "too little memory: no crash on the serial console")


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
    elif sys.argv[1] == "sitescript":
        sitescript(sys.argv[2])
    elif sys.argv[1] == "siteserial":
        siteserial()
    elif sys.argv[1] == "check":
        sys.exit(1 if checks(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5], sys.argv[6] if len(sys.argv) > 6 else None)
                 else 0)
