#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/zmail-test.sh's scripts and checks (DESIGN D77, docs/d77-zenith-mail.md 7). Made-up names and passwords only.

    zmail-check.py script IMAPPORT SMTPPORT   ztgallery's script (the desktop part) on stdout
    zmail-check.py serial                     the serial console's script (tools/serial-tap.py's format) on stdout
    zmail-check.py check OUT SERIAL SMTPDIR IMAPLOG   the checks
"""
import base64
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT = 0x63, 0x60
LOGIN_PW, MAIL_PW = "test-pass-1", "fake-pass-1"     # (the fake server's made-up password: tools/host/mail-fake.py)
W, H = 1024, 640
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
        elif ch == " ":
            out.append("key 0x40")
        elif ch == "@":                 # (Shift+Alt+2 on the Swedish keymap)
            out.append("raw 60 64 02 82 e4 e0")
        elif ord(ch) in normal:
            out.append("key 0x%02x" % normal.index(ord(ch)))
        else:
            out.append("key 0x%02x 0x%02x" % (shifted.index(ord(ch)), SHIFT))
        out.append("sleep 40")
    return out


def ctrl(letter, pause=100):
    normal, _ = keycodes.keymap("sv")
    return ["key 0x%02x 0x%02x" % (normal.index(ord(letter)), CTRL), "sleep %d" % pause]


def key(code, pause=100):
    return ["key 0x%02x" % code, "sleep %d" % pause]


TAB, RET, DOWN = 0x42, 0x44, 0x4D


def dump(name):
    return ["moveto %d %d" % (W - 10, H - 10), "dump /home/user/zm-%s.raw" % name]


def script(iport, sport):
    run = "run /bin/sudo -u user /bin/zenith-mail -v"   # (ztgallery: at most 8 words; the window 960 x 600 by default)
    s = ["session", "sleep 1500", "sessionuid 1000", run, "sleep 3000"]   # (sleep: ztgallery's ticks, 100 a second)
    # the first start: the account form (the servers guessed from the address, then typed with their test ports)
    s += typ("Amiga Tester") + key(TAB) + typ("amiga@example.org") + key(TAB) + typ(MAIL_PW)
    s += key(TAB) + key(TAB)                                # (the tick box, ticked: Remember)
    s += ctrl("u") + typ("rsa.test:%s" % iport) + key(TAB) + ctrl("u") + typ("rsa.test:%s" % sport)
    s += dump("form")
    s += key(RET, 12000)                                    # Save: the folders and the index (TLS on a 68020)
    s += dump("main")
    s += key(DOWN, 10) * 5 + ["sleep 3000"]               # the fifth message (attachments) read
    s += dump("read")
    s += ctrl("d", 600) + ctrl("u") + typ("/home/user/saved.pdf\n") + ["sleep 400"]
    # a reply with a file attached, sent
    s += ctrl("r", 600) + typ("Thanks from Zenith Mail.") + ["sleep 100"]
    s += ctrl("o", 600) + ctrl("u") + typ("/home/user/note.txt\n") + ["sleep 300"]
    s += dump("compose")
    s += ctrl("s", 9000)
    # a new message
    s += ctrl("n", 600) + typ("Bob <bob@example.org>") + key(TAB) + key(TAB) + typ("Zenith says hello")
    s += key(TAB) + typ("Line one.\nLine two, a little longer than the first.") + ["sleep 100"]
    s += ctrl("s", 9000)
    s += key(DOWN, 100) + key(0x46, 2500)                  # the sixth message deleted (no trash: removed at the end)
    s += dump("deleted")
    s += ctrl("q", 3000)
    # the second start: the password from the keyring, no question
    # (a window under 800 pixels: one pane at a time, Return reads, Esc goes back)
    s += [run + " -size 700 460", "sleep 9000"]
    s += dump("again")
    s += key(DOWN, 10) + key(RET, 3000)
    s += dump("narrow")
    s += key(0x45, 300)
    s += ctrl("q", 2000)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def serial():
    def send(t):
        return ["send %s\\r" % t]

    def mark(n, cmd, secs=120):
        return send("%s; echo k%d-$((40+2))-x" % (cmd, n)) + ["wait k%d-42-x %d" % (n, secs)]
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("sh /root/zm/setup.sh") + ["wait setup-done 120"]
    s += send("passwd user") + ["wait New password: 30"] + send(LOGIN_PW) + ["wait Again: 30"] + send(LOGIN_PW)
    s += ["wait changed 30", "sleep 1"]
    s += send("login user") + ["wait Password: 60", "sleep 1"] + send(LOGIN_PW) + ["sleep 4"]
    s += mark(1, "keyring; printf 'a note for Bob\\\\n' > note.txt", 300)
    s += send("sudo /bin/ztgallery -fb %dx%dx4 -s /root/zm/s.txt" % (W, H)) + ["wait password for user 60", "sleep 1"]
    s += send(LOGIN_PW) + ["wait zenith: leaving 7000", "sleep 8"]
    # the terminal's mail: the same account, the password from the keyring
    s += mark(2, "printf 'From the terminal\\\\n' | mail -s 'Terminal test' carol@example.org; echo st-$?-x", 900)
    s += mark(3, "ls -l .config/mail; cat .config/mail/config; ls -l saved.pdf; keyring list")
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def after(log, n):
    m = re.search(r"^k%d-42-x" % n, log, re.M)
    if not m:
        return ""
    prev = [p.end() for p in re.finditer(r"^k\d+-42-x", log[:m.start()], re.M)]
    return log[prev[-1] if prev else 0:m.start()]


def checks(out, serial_path, smtp, imaplog):
    log = open(serial_path, errors="replace").read()
    srv = open(imaplog, errors="replace").read() if os.path.exists(imaplog) else ""
    zm = [l for l in log.split("\n") if l.startswith("zenith-mail: ")]
    z = "\n".join(zm)
    check("keyring: open" in after(log, 1), "login unlocked the keyring")
    check("zenith-mail: no account yet: the form" in z and "zenith-mail: account form shown" in z, "first start: the account form")
    check(re.search(r"zenith-mail: account saved: imap rsa\.test:\d+, smtp rsa\.test:\d+, user amiga@example\.org", z) is not None,
          "the form: the servers typed, the user name guessed from the address")
    check("zenith-mail: logged in to rsa.test as amiga@example.org" in z, "logged in over TLS with the password typed in the form")
    check("zenith-mail: keyring: the password saved" in z, "the password kept in the keyring (Remember ticked)")
    check(re.search(r"zenith-mail: folder INBOX: 6 messages, 4 unread", z) is not None, "the list: INBOX, 6 messages, 4 unread")
    check(re.search(r"zenith-mail: read 101: räksmörgås, 2 attachments", z) is not None,
          "the fifth message read: its subject decoded, two attachments")
    pdf = open(os.path.join(out, "saved.pdf"), "rb").read() if os.path.exists(os.path.join(out, "saved.pdf")) else b""
    check(pdf == b"%PDF-1.4 fake pdf\n" + bytes(range(256)), "an attachment saved byte for byte (%d bytes)" % len(pdf))
    check("UID STORE 101 +FLAGS.SILENT (\\Seen)" in srv, "the message read marked \\Seen on the server")
    sent = re.findall(r"zenith-mail: sent to (\d+) recipient", z)
    check(len(sent) == 2, "two messages sent (%s)" % sent)
    msgs = []
    for i in range(1, 6):
        p = os.path.join(smtp, "smtp-%d.eml" % i)
        if os.path.exists(p):
            msgs.append((open(p, "rb").read(), open(os.path.join(smtp, "smtp-%d.env" % i)).read()
                         if os.path.exists(os.path.join(smtp, "smtp-%d.env" % i)) else ""))
    r1 = msgs[0][0] if msgs else b""
    check(b"Subject: =?UTF-8?B?" + base64.b64encode("Re: räksmörgås".encode()) + b"?=" in r1 and b"In-Reply-To: <m2@example.org>" in r1 and b"Thanks from Zenith Mail." in r1 and
          b"Content-Type: multipart/mixed" in r1 and b'filename="note.txt"' in r1 and b"YSBub3RlIGZvciBCb2IK" in r1,
          "the reply: Re:, In-Reply-To, the text, note.txt attached (base64)")
    check(msgs and msgs[0][1].startswith("amiga@example.org\nbjorn@example.org"), "the reply's envelope: to Björn")
    r2 = msgs[1][0] if len(msgs) > 1 else b""
    check(b"To: Bob <bob@example.org>" in r2 and b"Subject: Zenith says hello" in r2 and
          b"Line one.\r\nLine two, a little longer than the first.\r\n" in r2 and b"multipart" not in r2,
          "the new message: To, Subject, its two lines, no attachment part")
    check(srv.count('APPEND "Sent" (\\Seen)') == 2, "a copy of each in the server's Sent folder (found by its name)")
    check("UID STORE 101 +FLAGS.SILENT (\\Answered)" in srv, "the message answered marked \\Answered")
    check("zenith-mail: deleted 100" in z and re.search(r"UID STORE 100 \+FLAGS\.SILENT \(\\Deleted\)\n(.*\n)*.*EXPUNGE", srv) is not None,
          "a message deleted, removed from the server when the window closed")
    check(z.count("zenith-mail: password from the keyring") >= 1 and z.count("zenith-mail: logged in to rsa.test") == 2 and
          "password asked" not in z, "the second start: the password from the keyring, nothing asked")
    a2 = after(log, 2)
    check("st-0-x" in a2 and len(msgs) >= 3 and b"Subject: Terminal test" in msgs[2][0],
          "the terminal's mail: the same account, the password from the keyring, sent")
    a3 = after(log, 3)
    check(re.search(r"^-rw------- .* config$", a3, re.M) is not None and MAIL_PW not in a3 and
          "imap rsa.test" in a3 and "from \"Amiga Tester\" <amiga@example.org>" in a3,
          "mail's settings written by the form: mode 600, no password in them")
    check(re.search(r"mail\s+amiga@example\.org\s+rsa\.test", a3) is not None, "keyring list: the mail entry")
    check("zenith-mail: view: three panes (960 pixels wide)" in z and "zenith-mail: view: the list (700 pixels wide)" in z and
          "zenith-mail: view: the message (700 pixels wide)" in z and z.count("zenith-mail: view: the list (700") >= 2,
          "one pane below 800 pixels: the list, Return reads the message, Esc back to the list")
    for f in ("form", "main", "read", "compose", "deleted", "again", "narrow"):
        p = os.path.join(out, "zm-%s.raw" % f)
        check(os.path.exists(p) and os.path.getsize(p) == W * H * 4, "a screenshot: %s" % f)
    check(MAIL_PW not in log, "the mail password never on the console")
    print("zmail-test: %s" % ("ok" if not fails else "%d failed" % fails))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1:2] == ["script"] and len(sys.argv) == 4:
        script(sys.argv[2], sys.argv[3])
    elif sys.argv[1:2] == ["serial"]:
        serial()
    elif sys.argv[1:2] == ["check"] and len(sys.argv) == 6:
        sys.exit(checks(*sys.argv[2:6]))
    else:
        sys.exit(__doc__)
