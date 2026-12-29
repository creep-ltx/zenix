#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/transfer-test.sh's scripts and checks (DESIGN D79, docs/d79-transfer.md 8). Made-up names and passwords only.

    transfer-check.py serial SSHPORT FTPPORT PCUSER     the serial console's script (tools/serial-tap.py's format)
    transfer-check.py script SSHPORT FTPPORT PCUSER     ztgallery's script (the desktop part)
    transfer-check.py batches DIR                       the batch files for sftp and ftp, into DIR
    transfer-check.py check OUT SERIAL SRVDIR           the checks
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT = 0x63, 0x60
LOGIN_PW, FTP_PW = "test-pass-1", "made-up-pw-7"
W, H = 1024, 640
# the tables' rows, inside the window (zenith-transfer -v says where its tables are: "tables at X Y W H and ...")
LROW0 = (150, 130)                      # (D108: tables at y 102, a header and rows of 18)
RROW0 = (600, 130)
ROWH = 18
AT = (20, 40)                           # the window's frame asked for (-at), given to ztgallery (frameat)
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
        elif ch == "@":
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


RET, DOWN, ESC, DEL, F2 = 0x44, 0x4D, 0x45, 0x46, 0x51


def dump(name):
    return ["dump /home/user/zt-%s.raw" % name]


def batches(d):
    os.chdir(d)
    open("s1.txt", "w").write("pwd\nmkdir zdir\ncd zdir\nput up.bin\nls -l\nget up.bin back.bin\nrename up.bin moved.bin\n"
                              "ls\n-rm nothing-here\ncd ..\nls -l zdir\n")
    open("f1.txt", "w").write("mkdir fdir\ncd fdir\nput up.bin\nls -l\nget up.bin fback.bin\nrename up.bin f.bin\npwd\n"
                              "get missing.bin\nls\n")
    open("f2.txt", "w").write("cd fdir\nls -l\nget f.bin tls.bin\nput up.bin tlsup.bin\n")
    open("f3.txt", "w").write("cd fdir\nls\n")
    # (ztgallery's run takes at most 9 words: the second start at 800 pixels wide through a script)
    open("zt800.sh", "w").write("/bin/zenith-transfer -v -at %d %d -size 800 520\n" % AT)


UPLEN = 300000                           # up.bin's bytes (tools/transfer-test.sh)


def script(sp, fp, pcuser):
    zt = "/bin/zenith-transfer"
    s = ["session", "sleep 1500", "sessionuid 1000", "frameat %d %d" % AT]
    at = "-at %d %d" % AT
    # FTP: the password asked (not in the keyring), typed, Remember ticked (the default): kept
    s += ["run /bin/sudo -u user %s -v %s ftp://tester@10.0.2.2:%s/" % (zt, at, fp), "sleep 2500"]
    s += typ(FTP_PW) + key(RET, 1500)
    s += dump("ftp")
    # into fdir (the server's first row), f.bin downloaded with Ctrl+D
    s += ["clickin %d %d" % RROW0, "sleep 300"] + key(RET, 1200)   # (a double click is too quick to make on a slow machine)
    s += ctrl("d") + ["waitfile 120 /home/user/gui/f.bin %d" % UPLEN, "sleep 1000"]
    s += dump("download")
    # g.bin (the local side's second row after f.bin came) dragged onto the server's table: uploaded
    s += ["dragin %d %d %d %d" % (LROW0[0], LROW0[1] + ROWH, RROW0[0], RROW0[1] + 2 * ROWH), "sleep 1500"]
    s += dump("dragged")
    # a remote rename (F2) and delete (Del, Return answers Delete) of the server's first row
    s += ["clickin %d %d" % RROW0, "sleep 300"] + key(F2, 300)
    s += ctrl("u", 100) + typ("renamed.bin\n") + ["sleep 800"]
    s += key(DEL, 300) + key(RET, 1000)    # (the renamed row is the one chosen)
    # a local folder (Ctrl+N on the local side)
    s += ["clickin %d %d" % LROW0, "sleep 300"] + ctrl("n", 300) + typ("newdir\n") + ["sleep 500"]
    s += ctrl("q", 1500)
    # again: the last server filled in, the password from the keyring (nothing asked)
    s += ["run /bin/sudo -u user /bin/sh /home/user/tt/zt800.sh", "sleep 1500"] + key(RET, 2500)   # (Return in the password field)
    s += dump("again")
    s += ctrl("q", 1500)
    # SFTP by its key: rsa.test is a new name for the host, so its key is asked; Esc cancels the first try
    s += ["run /bin/sudo -u user %s -v %s sftp://%s@rsa.test:%s" % (zt, at, pcuser, sp), "sleep 600"]
    s += key(ESC, 1200)
    s += key(RET, 3500)                  # (the password field has the focus after a failed connect: Return tries again)
    s += dump("hostkey")
    s += key(RET, 4000)
    s += dump("sftp")
    s += ["clickin %d %d" % RROW0, "sleep 300"] + key(RET, 1500)
    s += ctrl("d") + ["waitfile 120 /home/user/gui/moved.bin %d" % UPLEN, "sleep 1000"]
    s += dump("sftpget")
    s += ctrl("q", 2000)
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def serial(sp, fp, pcuser):
    def send(t):
        return ["send %s\\r" % t]

    def mark(n, cmd, secs=120):
        return send("%s; echo k%d-$((40+2))-x" % (cmd, n)) + ["wait k%d-42-x %d" % (n, secs)]
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("sh /root/tt/setup.sh") + ["wait setup-done 120"]
    s += send("passwd user") + ["wait New password: 30"] + send(LOGIN_PW) + ["wait Again: 30"] + send(LOGIN_PW)
    s += ["wait changed 30", "sleep 1"]
    s += send("login user") + ["wait Password: 60", "sleep 1"] + send(LOGIN_PW) + ["sleep 4"]
    s += mark(1, "keyring; cd /home/user")
    # sftp: the host key asked on the terminal (yes), the key logs in, a batch of commands
    s += send("sftp -b tt/s1.txt -P %s %s@10.0.2.2; echo st-$?-x" % (sp, pcuser)) + ["wait continue connecting 900"]
    s += send("yes") + ["wait st-[0-9]*-x 900"]
    s += mark(2, "cmp up.bin back.bin && echo same-$((1+40))")
    # ftp: the password asked on the terminal; the batch stops at the get of a missing file (status 1)
    s += send("ftp -b tt/f1.txt -P %s -u tester 10.0.2.2; echo st-$?-x" % fp) + ["wait password: 600"]
    s += send(FTP_PW) + ["wait st-[0-9]*-x 900"]
    s += mark(3, "cmp up.bin fback.bin && echo same-$((2+40))")
    # ftps: AUTH TLS and PROT P (the data connections in TLS through the helper too)
    s += send("ftp -s -b tt/f2.txt -P %s -u tester rsa.test; echo st-$?-x" % fp) + ["wait password: 900"]
    s += send(FTP_PW) + ["wait st-[0-9]*-x 1800"]
    s += mark(4, "cmp up.bin tls.bin && echo same-$((3+40))")
    # the desktop: zenith-transfer (FTP, then SFTP)
    s += send("sudo /bin/ztgallery -fb %dx%dx4 -s /root/tt/s.txt" % (W, H)) + ["wait password for user 60", "sleep 1"]
    s += send(LOGIN_PW) + ["wait zenith: leaving 9000", "sleep 8"]
    # the terminal's ftp takes the password zenith-transfer saved
    s += mark(5, "ftp -b tt/f3.txt -P %s -u tester 10.0.2.2 < /dev/null; echo st-$?-x" % fp, 600)
    s += mark(6, "ls -l gui gui/newdir; keyring list; cat .config/zenith-transfer/settings; cmp gui/moved.bin up.bin && echo same-$((4+40))")
    s += ["sleep 2", "shot end"]
    print("\n".join(s))


def after(log, n):
    m = re.search(r"^k%d-42-x" % n, log, re.M)
    if not m:
        return ""
    prev = [p.end() for p in re.finditer(r"^k\d+-42-x", log[:m.start()], re.M)]
    return log[prev[-1] if prev else 0:m.start()]


def checks(out, serial_path, srv):
    log = open(serial_path, errors="replace").read()
    zt = "\n".join(l for l in log.split("\n") if l.startswith("zenith-transfer: "))
    up = open(os.path.join(out, "up.bin"), "rb").read()
    g = open(os.path.join(out, "g.bin"), "rb").read()

    def rd(*p):
        f = os.path.join(srv, *p)
        return open(f, "rb").read() if os.path.exists(f) else None
    st = re.findall(r"^st-(\d+)-x", log, re.M)
    check("keyring: open" in after(log, 1), "login unlocked the keyring")
    a2 = after(log, 2)
    check(len(st) >= 1 and st[0] == "0", "sftp's batch ended with status 0 (%s)" % st[:1])
    check("ED25519 key fingerprint is SHA256:" in log, "sftp: the unknown host's key asked on the terminal")
    check(rd("sftproot", "zdir", "moved.bin") == up, "sftp: put, rename: the file on the server byte for byte")
    check("same-41" in a2, "sftp: get: the file back byte for byte")
    check(re.search(r"^-rw-r--r-- +%d .* moved\.bin" % len(up), log, re.M) is not None, "sftp: ls -l (mode, size, name)")
    check(re.search(r"sftp: nothing-here: [Nn]o such file", log) is not None, "sftp: -rm of a missing file said, the batch went on")
    a3 = after(log, 3)
    check(len(st) >= 2 and st[1] == "1", "ftp's batch stopped at the failing get: status 1 (%s)" % st[1:2])
    flog = open(os.path.join(srv, "ftp.log"), errors="replace").read() if os.path.exists(os.path.join(srv, "ftp.log")) else ""
    check("same-42" in a3 and "> RNFR up.bin" in flog and "> RNTO f.bin" in flog, "ftp: put, get byte for byte, rename "
          "(f.bin is fetched by ftps below, then renamed and deleted by zenith-transfer)")
    check(re.search(r"^ftp: missing\.bin: 550 ", log, re.M) is not None, "ftp: the server's refusal said")
    a4 = after(log, 4)
    check(len(st) >= 3 and st[2] == "0" and "same-43" in a4 and rd("ftproot", "fdir", "tlsup.bin") == up,
          "ftps: AUTH TLS, PROT P: a get and a put byte for byte")
    check("> PROT P (TLS)" in flog and "> RETR f.bin (TLS)" in flog, "ftps: the commands went over TLS")
    check("PASS made-up" not in flog and FTP_PW not in log, "the FTP password never on the console or in the log")
    # zenith-transfer
    check("zenith-transfer: password: not in the keyring, asked" in zt, "zenith-transfer: FTP's password asked")
    check("zenith-transfer: bar the password is kept in the keyring" in zt, "zenith-transfer: the password kept (Remember)")
    check(re.search(r"zenith-transfer: connected to 10\.0\.2\.2 in /\n", zt + "\n") is not None, "zenith-transfer: FTP connected")
    check(re.search(r"zenith-transfer: downloaded f\.bin: %d bytes" % len(up), zt) is not None, "zenith-transfer: Ctrl+D downloaded")
    check("zenith-transfer: dragged g.bin to the server's side" in zt and rd("ftproot", "fdir", "g.bin") == g,
          "zenith-transfer: a row dragged onto the server's table: uploaded byte for byte")
    check("zenith-transfer: remote rename f.bin renamed.bin" in zt and "zenith-transfer: remote delete renamed.bin" in zt and
          rd("ftproot", "fdir", "renamed.bin") is None, "zenith-transfer: rename (F2) and delete (Del, Return) on the server")
    check("zenith-transfer: local mkdir newdir" in zt, "zenith-transfer: a local folder made")
    shown = re.findall(r"window shown \((\d+) x \d+, its parts (\d+) wide\); tables at (\d+) \d+ (\d+) \d+ and (\d+) \d+ (\d+)", zt)
    check(any(w == "800" for w, *_ in shown) and shown and all(int(p) <= int(w) and int(rx) + int(rw) <= int(w) and
          abs(int(lw) - int(rw)) <= 2 for w, p, lx, lw, rx, rw in shown),
          "zenith-transfer: the parts fit the window, the panes equal, at 960 and at 800 pixels (%s)" % shown)
    second = zt[zt.find("window shown", zt.find("closed")):] if "closed" in zt else ""
    check("connected to 10.0.2.2" in second.split("closed")[0] and "asked" not in second.split("closed")[0],
          "zenith-transfer started again: the last server filled in, the password from the keyring")
    check("zenith-transfer: connect failed: cancelled" in zt, "zenith-transfer: Esc cancelled the SFTP connect")
    check("zenith-transfer: hostkey asked: new SHA256:" in zt and "zenith-transfer: hostkey trusted" in zt,
          "zenith-transfer: the new host key asked in the bar, Return trusted it")
    check(re.search(r"zenith-transfer: downloaded moved\.bin: %d bytes" % len(up), zt) is not None, "zenith-transfer: SFTP download")
    a5 = after(log, 5)
    a5 = a5[a5.find("zenith: leaving"):]
    check("st-0-x" in a5 and "password:" not in a5, "the terminal's ftp took the password zenith-transfer saved")
    a6 = after(log, 6)
    check(re.search(r"ftp\s+tester\s+10\.0\.2\.2", a6) is not None, "keyring list: the ftp entry")
    check("same-44" in a6, "the SFTP download byte for byte")
    check(re.search(r"^last sftp://\S+@rsa\.test:\d+", a6, re.M) is not None and FTP_PW not in a6,
          "the settings: the last server, no password")
    for f in ("ftp", "download", "dragged", "again", "hostkey", "sftp", "sftpget"):
        p = os.path.join(out, "zt-%s.raw" % f)
        check(os.path.exists(p) and os.path.getsize(p) == W * H * 4, "a screenshot: %s" % f)
    print("transfer-test: %s" % ("ok" if not fails else "%d failed" % fails))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1:2] == ["script"] and len(sys.argv) == 5:
        script(*sys.argv[2:5])
    elif sys.argv[1:2] == ["serial"] and len(sys.argv) == 5:
        serial(*sys.argv[2:5])
    elif sys.argv[1:2] == ["batches"] and len(sys.argv) == 3:
        batches(sys.argv[2])
    elif sys.argv[1:2] == ["check"] and len(sys.argv) == 5:
        sys.exit(checks(*sys.argv[2:5]))
    else:
        sys.exit(__doc__)
