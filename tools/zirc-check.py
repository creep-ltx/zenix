#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/zirc-test.sh's scripts and checks (DESIGN D77, docs/d77-zenith-irc.md 8). Made-up nicks and passwords only.

    zirc-check.py script            ztgallery's script (the desktop part) on stdout
    zirc-check.py serial            the serial console's script (tools/serial-tap.py's format) on stdout
    zirc-check.py check SERIAL IRCLOG  the checks
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT, ALT = 0x63, 0x60, 0x64
LOGIN_PW = "test-pass-1"                # the user's login password (the keyring's)
SASL_USER, SASL_PW = "zenix-tester", "test-pass-irc"
fails = 0


def check(ok, what, got=None):
    global fails
    print(("PASS " if ok else "FAIL ") + what + ("" if ok or got is None else "   (got: %r)" % (str(got)[-600:],)))
    fails += 0 if ok else 1


def typ(text):
    normal, shifted = keycodes.keymap("sv")
    out = []
    for ch in text:
        if ch == "\n":
            out.append("key 0x44")
        elif ch == " ":
            out.append("key 0x40")
        elif ch == "#":                 # (Shift+Alt+3 on the Swedish keymap)
            out.append("raw 60 64 03 83 e4 e0")
        elif ord(ch) in normal:
            out.append("key 0x%02x" % normal.index(ord(ch)))
        else:
            out.append("key 0x%02x 0x%02x" % (shifted.index(ord(ch)), SHIFT))
        out.append("sleep 30")
    return out


def ctrl(letter):
    normal, _ = keycodes.keymap("sv")
    return ["key 0x%02x 0x%02x" % (normal.index(ord(letter)), CTRL), "sleep 200"]


TAB = ["key 0x42", "sleep 100"]
SPACE = ["key 0x40", "sleep 100"]


def clear():                            # the field's text gone: Ctrl+E (its end), Ctrl+U (all before the cursor)
    return ctrl("e") + ctrl("u")


def dump(name):
    return ["moveto 790 590", "dump /root/zi/zi-%s.raw" % name]


def script():
    s = ["session", "sleep 1500", "sessionuid 1000"]
    run = "run /bin/sudo -u user /bin/zenith-irc -v -size 760 500"     # (ztgallery's run: at most 8 words)
    # the first start: no settings, the form; focus on Server (the order: server, port, TLS, nick, the three login
    # buttons, account, password, the tick box, channels)
    s += [run, "sleep 4000"] + dump("form")
    s += clear() + typ("rsa.test") + TAB + TAB + TAB + clear() + typ("amiga")
    s += TAB + TAB + SPACE + TAB + TAB + typ(SASL_USER) + TAB + typ(SASL_PW) + ctrl("k")
    s += TAB + TAB + typ("#zenix #amiga")
    s += dump("filled") + ["key 0x44", "sleep 12000"]          # Return: connect (TLS, SASL, two channels)
    s += dump("joined")
    s += typ("hello from zenith\n") + ["sleep 800"]
    s += typ("/msg bob hello bob\n") + ["sleep 1500"]          # bob answers in private: a new window, counted
    s += typ("/me waves\n") + ["sleep 800"]
    s += dump("chat")
    s += ctrl("p") + ["sleep 600"] + dump("prev")               # #zenix (the window above)
    s += ctrl("n") + ["sleep 600"]
    s += ["key 0x04 0x%02x" % ALT, "sleep 600"]                 # Alt+4: the fourth row (bob's talk)
    s += dump("query")
    s += typ("am") + TAB + typ("hi\n") + ["sleep 600"]          # (no amiga in a talk with bob: Tab does nothing)
    s += ctrl("p") + ["sleep 600", "mem"]
    s += ctrl("q") + ["sleep 1500"]
    # the second start: the network from its file, the password from the keyring: no form
    s += [run, "sleep 12000", "mem"] + dump("again")
    s += ctrl("q") + ["sleep 1500"]
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def serial():
    def send(t):
        return ["send %s\\r" % t]

    def mark(n, cmd, secs=120):
        return send("%s; echo z%d-$((40+2))-x" % (cmd, n)) + ["wait z%d-42-x %d" % (n, secs)]
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("passwd user") + ["wait New password: 30"] + send(LOGIN_PW) + ["wait Again: 30"] + send(LOGIN_PW)
    s += ["wait changed 30", "sleep 1"]
    s += send("login user") + ["wait Password: 60", "sleep 1"] + send(LOGIN_PW) + ["sleep 4"]
    s += mark(1, "keyring", 300)
    s += send("sudo /bin/sh /tests/setup.sh") + ["wait password for user 60", "sleep 1"] + send(LOGIN_PW)
    s += ["wait setup-done 200", "sleep 1"]
    s += send("sudo /bin/ztgallery -fb 800x600x4 -s /tests/s.txt")
    s += ["wait zenith: leaving 6000", "sleep 8"]
    s += mark(2, "keyring list; ls -l .config/zenith-irc; cat .config/zenith-irc/networks")
    s += mark(3, "sync")
    s += ["stop"]
    print("\n".join(s))


def checks(serial_path, irclog):
    log = open(serial_path, errors="replace").read()
    srv = open(irclog, errors="replace").read() if os.path.exists(irclog) else ""
    z = "\n".join(l for l in log.split("\n") if "zenith-irc: " in l)
    check("zenith-irc: first run: no networks" in z and "zenith-irc: form open: new network" in z,
          "the first start: the network form", z[:400])
    check(re.search(r"zenith-irc: form: rsa\.test rsa\.test:6697 tls nick amiga login 1 remember 1 channels #zenix #amiga", z)
          is not None, "the form filled: a custom server (TLS), a nick, SASL, Remember ticked, two channels", z)
    check("zenith-irc: remember on" in z, "Ctrl+K ticked Remember", z)
    check("1 > AUTHENTICATE PLAIN" in srv and re.search(r"^1 < .* 903 ", srv, re.M) is not None,
          "SASL on the first connection: taken (903)", srv[:1500])
    check("1 > JOIN #zenix" in srv and "1 > JOIN #amiga" in srv, "the channels joined", srv[-2000:])
    check(re.search(r"zenith-irc: registered rsa\.test as amiga", z) is not None, "registered as amiga", z)
    check("zenith-irc: keyring: the password of rsa.test saved" in z, "the password saved in the keyring after SASL took it", z)
    check(re.search(r"zenith-irc: line rsa\.test #amiga k\d+: <bob> hello amiga, welcome \(connection 1\)", z) is not None,
          "a line received in #amiga", z)
    check(re.search(r"zenith-irc: line rsa\.test #\w+ k3: <bob> hello amiga", z) is not None,
          "bob's greeting with our nick is a highlight (kind 3)", z)
    check("1 > PRIVMSG #amiga :hello from zenith" in srv and "1 > PRIVMSG #amiga :\x01ACTION waves\x01" in srv,
          "a line and /me sent", srv[-1500:])
    check(re.search(r"zenith-irc: line rsa\.test bob k\d+: <bob> hi back", z) is not None,
          "bob's private answer in its own window", z)
    check(re.search(r"zenith-irc: line rsa\.test #\w+ k7: .*has joined", z) is not None, "a join is the quiet kind (7)", z)
    check(re.search(r"zenith-irc: drawn: 1 new line, \d+ pixels of the chat", z) is not None,
          "a new line: only its rows drawn (the chat moved with the server's copy)", z)
    w = re.findall(r"zenith-irc: window rsa\.test (\S+)", z)
    check(w[:3] == ["#zenix", "#amiga", "bob"], "Ctrl+P, Ctrl+N and Alt+4 switched windows (#zenix, #amiga, bob)", w)
    check("1 > PRIVMSG bob :amhi" in srv or "1 > PRIVMSG bob :am hi" in srv, "a line in the private talk", srv[-800:])
    check(z.count("zenith-irc: leaving") == 2, "Ctrl+Q ended it twice", z.count("zenith-irc: leaving"))
    second = z.split("zenith-irc: leaving", 1)[1] if "zenith-irc: leaving" in z else ""
    check("zenith-irc: keyring: the password of rsa.test from the keyring" in second and "form open" not in second,
          "the second start: the password from the keyring, no form", second[:800])
    check(re.search(r"^2 < .* 903 ", srv, re.M) is not None and "2 > JOIN #zenix" in srv,
          "the second connection: SASL taken again, the channels joined", srv[-1500:])
    ks = re.search(r"z1-42-x(.*?)z2-42-x", log, re.S)
    out2 = ks.group(1) if ks else ""
    check(re.search(r"irc\s+zenix-tester\s+rsa\.test", out2) is not None, "keyring list: the entry irc, zenix-tester, rsa.test", out2)
    check(SASL_PW not in out2 and "-rw-------" in out2 and "login sasl" in out2,
          "the networks file: mode 600, the login kept, never the password", out2)
    check(SASL_PW not in log, "the password never in the program's output", "")


if __name__ == "__main__":
    if sys.argv[1] == "script":
        script()
    elif sys.argv[1] == "serial":
        serial()
    else:
        checks(sys.argv[2], sys.argv[3])
        print("zirc-check: %s" % ("all checks passed" if not fails else "%d checks failed" % fails))
        sys.exit(1 if fails else 0)
