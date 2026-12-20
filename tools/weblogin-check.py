#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/weblogin-test.sh's scripts and checks (DESIGN D110, docs/d110-web-options.md 10): saved logins in zenith-web
on Zenix, with the real keyring. Made-up names and passwords only.

    weblogin-check.py script HTTPPORT HTTPSPORT   ztgallery's script (the desktop part) on stdout
    weblogin-check.py serial HTTPSPORT            the serial console's script on stdout
    weblogin-check.py check OUT SERIAL HTTPLOG    the checks
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT = 0x63, 0x60
W, H = 1024, 640
LOGIN_PW = "test-pass-1"                # the user's login password (it opens the keyring)
SITE_PW = "site-pass-9"                 # the saved login's, put in the keyring by keyring(1) before the session
NEW_PW = "made-up-pw-2"                 # typed into the http page's form
PAGE = (6, 30)                          # the page's top left in the window (browser-check.py's, D108's kit)
USERF = (PAGE[0] + 60, PAGE[1] + 72)    # tools/tests/browser/login.html: the user field (top 60), the password (100),
PWF = (PAGE[0] + 60, PAGE[1] + 112)     # the button (140)
BUTTON = (PAGE[0] + 40, PAGE[1] + 150)
SAVE = (435, 42)                        # the bar's Save at 1024 x 640 (measured on wl-asked.png: the bar's buttons are
                                        # mouse-only, the kit's infobar takes no focus)
fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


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
        out.append("sleep 40")
    return out


def ctrl(letter, pause=300):
    normal, _ = keycodes.keymap("sv")
    return ["key 0x%02x 0x%02x" % (normal.index(ord(letter)), CTRL), "sleep %d" % pause]


def dump(name):
    return ["moveto %d %d" % (W - 10, H - 10), "dump /home/user/wl-%s.raw" % name]


def script(hp, sp):
    s = ["session", "sleep 1500", "sessionuid 1000"]
    s += ["run /bin/sudo -u user /bin/zenith-web -v https://rsa.test:%s/login.html" % sp, "sleep 90000"]
    s += dump("filled")                                 # filled in by itself: https, one saved login
    s += ["frameat 39 48", "clickin %d %d" % BUTTON, "sleep 30000"]
    s += dump("posted")
    s += ctrl("l") + ctrl("u") + typ("http://rsa.test:%s/login.html\n" % hp) + ["sleep 20000"]
    s += ["clickin %d %d" % USERF, "sleep 1000"] + typ("bob")
    s += ["clickin %d %d" % PWF, "sleep 1000"] + typ(NEW_PW + "\n") + ["sleep 20000"]
    s += dump("asked")                                  # the bar: Save the password for bob at rsa.test?
    s += ["clickin %d %d" % SAVE, "sleep 5000"]
    s += ctrl("q", 4000)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def send(t):
    return ["send %s\\r" % t]


def mark(n, cmd, secs=120):
    return send("%s; echo l%d-$((40+2))-x" % (cmd, n)) + ["wait l%d-42-x %d" % (n, secs)]


def serial(sp):
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("passwd user") + ["wait New password: 30"] + send(LOGIN_PW) + ["wait Again: 30"] + send(LOGIN_PW)
    s += ["wait changed 30", "sleep 1"]
    s += send("login user") + ["wait Password: 60", "sleep 1"] + send(LOGIN_PW) + ["sleep 4"]
    s += mark(1, "keyring", 300)
    s += send("sudo /bin/sh /root/wl/setup.sh") + ["wait password for user 60", "sleep 1"] + send(LOGIN_PW)
    s += ["wait setup-done 200", "sleep 1"]
    s += send("keyring add web-form alice rsa.test:%s" % sp) + ["wait save: 300", "sleep 1"] + send(SITE_PW)
    s += ["wait Again: 60", "sleep 1"] + send(SITE_PW) + ["wait keyring: saved 300", "sleep 1"]
    s += send("sudo /bin/ztgallery -fb %dx%dx4 -s /root/wl/s.txt" % (W, H)) + ["wait zenith: leaving 6000", "sleep 8"]
    s += mark(2, "keyring list")
    # (the patterns written so that the command's own echo holds neither password)
    s += mark(3, "echo dm-$(dmesg | grep -c -e %s[%s] -e %s[%s])-x; sync" % (SITE_PW[:-1], SITE_PW[-1], NEW_PW[:-1],
                                                                         NEW_PW[-1]))
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def after(log, n):
    m = re.search(r"^l%d-42-x" % n, log, re.M)
    if not m:
        return ""
    prev = [p.end() for p in re.finditer(r"^l\d+-42-x", log[:m.start()], re.M)]
    return log[prev[-1] if prev else 0:m.start()]


def checks(out, serial_path, http_path):
    log = open(serial_path, errors="replace").read()
    http = open(http_path, errors="replace").read() if os.path.exists(http_path) else ""
    check("keyring: open" in after(log, 1), "the login opened the keyring")
    check("keyring: saved web-form for alice@rsa.test:" in log, "keyring(1) saved the site's login (web-form)")
    check(re.search(r"zenith-web: login form at rsa\.test:\d+: filled", log) is not None,
          "the https page's form filled in by itself (one saved login)")
    posts = [l for l in http.split("\n") if " POST " in l or l.startswith("https POST") or "post=" in l]
    check(any(l.startswith("https") and "post=name=alice&pw=" + SITE_PW in l for l in posts),
          "the filled form sent the keyring's user and password over https %s" % [p[:60] for p in posts])
    check(re.search(r"zenith-web: login form at rsa\.test:\d+: save asked", log) is not None,
          "the http page's new login: Save asked")
    check(any(l.startswith("http ") and "post=name=bob&pw=" + NEW_PW in l for l in posts),
          "the http form sent as typed")
    check(re.search(r"zenith-web: login form at rsa\.test:\d+: saved", log) is not None, "Save pressed: saved")
    a2 = after(log, 2)
    check("web-form\talice\trsa.test:" in a2 and "web-form-http\tbob\trsa.test:" in a2,
          "keyring list: both logins (web-form, web-form-http), no password")
    check(SITE_PW not in log and NEW_PW not in log and "dm-0-x" in after(log, 3),
          "no password in the serial log (the -v lines) or the kernel's log")
    check(not re.search(r"zenith-web: login form.*(alice|bob)", log), "the login lines name no user")
    for f in ("filled", "posted", "asked"):
        p = os.path.join(out, "wl-%s.raw" % f)
        check(os.path.exists(p) and os.path.getsize(p) == W * H * 4, "a screenshot: %s" % f)
    print("weblogin-test: %s" % ("ok" if not fails else "%d failed" % fails))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1:2] == ["script"] and len(sys.argv) == 4:
        script(sys.argv[2], sys.argv[3])
    elif sys.argv[1:2] == ["serial"] and len(sys.argv) == 3:
        serial(sys.argv[2])
    elif sys.argv[1:2] == ["check"] and len(sys.argv) == 5:
        sys.exit(checks(sys.argv[2], sys.argv[3], sys.argv[4]))
    else:
        sys.exit(__doc__)
