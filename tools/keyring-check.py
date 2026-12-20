#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/keyring-test.sh's scripts and checks (DESIGN D75, docs/d75-keyring.md 8). Made-up passwords only.

    keyring-check.py script            ztgallery's script (the desktop part) on stdout
    keyring-check.py serial            the serial console's script (tools/serial-tap.py's format) on stdout
    keyring-check.py check OUT SERIAL  the checks
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT = 0x63, 0x60
P1, P2, P3 = "test-pass-1", "test-pass-2", "test-pass-3"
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


def ctrl(letter):
    normal, _ = keycodes.keymap("sv")
    return ["key 0x%02x 0x%02x" % (normal.index(ord(letter)), CTRL), "sleep 300"]


def dump(name):
    return ["moveto 790 590", "dump /root/zk/kr-%s.raw" % name]


def script():
    s = ["session", "sleep 1500", "sessionuid 1000"]
    # (ztgallery's run takes at most 8 words: the windows where they open)
    # the first connect: sudo asks, nothing saved yet; the tick box ticked, the password typed
    s += ["run /bin/sudo -u user /bin/zenith-connect -v", "sleep 4000"]
    s += ctrl("n") + typ("nas.local:/volume1/music\n") + ["sleep 1500"]
    s += ["key 0x44", "sleep 6000"]
    s += dump("ask")
    s += ctrl("k") + ["sleep 600"]
    s += dump("tick")
    s += typ(P1 + "\n") + ["sleep 14000"]
    s += ctrl("q") + ["sleep 1000"]
    # the second: answered from the keyring (/bin/mount is the test's stand-in that succeeds: there is no NAS)
    s += ["run /bin/sudo -u user /bin/zenith-connect -v -c music", "sleep 16000"]     # (it ends when connected)
    # Settings, Passwords: the entry listed, then removed (Return: into the rows, Return: Remove)
    s += ["run /bin/sudo -u user /bin/zenith-settings -v passwords", "sleep 5000"]
    s += dump("list")
    s += ["key 0x44", "sleep 500", "key 0x44", "sleep 3000"]
    s += dump("removed")
    s += ctrl("q") + ["sleep 800"]
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def serial():
    def send(t):
        return ["send %s\\r" % t]

    def mark(n, cmd, secs=120):
        return send("%s; echo k%d-$((40+2))-x" % (cmd, n)) + ["wait k%d-42-x %d" % (n, secs)]

    def login(pw):
        return send("login user") + ["wait Password: 60", "sleep 1"] + send(pw) + ["sleep 4"]
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("passwd user") + ["wait New password: 30"] + send(P1) + ["wait Again: 30"] + send(P1)
    s += ["wait changed 30", "sleep 1"]
    s += login(P1)
    s += mark(1, "keyring", 300)
    # a fresh image's random pool fills only with typing: the keyring opened anyway (its key made at the first save);
    # root's write to /dev/random credits it, as a machine in use has its seed file
    s += send("sudo /bin/sh -c 'head -c 64 /dev/urandom > /dev/random'") + ["wait password for user 60", "sleep 1"]
    s += send(P1) + ["sleep 3"]
    # the desktop part, as user (sudo asks user's own password: the session stays this login's)
    s += send("sudo /bin/ztgallery -fb 800x600x4 -s /root/zk/s.txt")     # (sudo's 5 minutes: not asked again)
    s += ["wait zenith: leaving 4500", "sleep 8"]
    s += mark(2, "echo kl-$(keyring list | grep -c sudo)-x")
    # guest (no password: su asks nothing; sudo's 5 minutes may have passed during the desktop part)
    s += send("su guest") + ["sleep 3"]
    s += mark(3, "keyring list")
    s += mark(4, "HOME=/home/user keyring list; cat /home/user/.local/share/keyring/store")
    s += send("exit") + ["sleep 3"]
    # passwd: the keyring follows the new password
    s += send("passwd") + ["wait Current password: 30"] + send(P1) + ["wait New password: 30"] + send(P2)
    s += ["wait Again: 30"] + send(P2) + ["wait passwd: password for user 300", "sleep 2"]
    s += mark(5, "echo after-passwd", 300)
    s += send("exit") + ["sleep 6"]
    s += mark(6, "keyring -u user")
    s += login(P2)
    s += mark(7, "keyring", 300)
    s += send("exit") + ["sleep 6"]
    # root changes it: stale; repaired with the old password
    s += send("passwd user") + ["wait New password: 30"] + send(P3) + ["wait Again: 30"] + send(P3)
    s += ["wait changed 30", "sleep 1"]
    s += login(P3)
    s += mark(8, "keyring", 300)
    s += send("keyring unlock") + ["wait old password: 300", "sleep 1"] + send(P2)
    s += mark(9, "echo after-unlock", 300)
    s += send("exit") + ["sleep 6"]
    s += login(P3)
    s += mark(10, "keyring", 300)
    s += send("exit") + ["sleep 6"]
    s += mark(11, "keyring -u user")
    # (D110) a store of version 1 with 64 entries (written on the PC for P3): opened, its 65th entry taken once it is
    # written as version 2 (the version 1 file kept as store.v1)
    kd = "/home/user/.local/share/keyring"
    s += mark(14, "cp /root/zk/v1store %s/store; chown user %s/store; chmod 600 %s/store; rm -f %s/store.v1" % (kd, kd, kd, kd))
    s += login(P3)
    s += mark(15, "echo kn-$(keyring list | wc -l)-x", 300)
    s += send("keyring add web new example.org:443") + ["wait save: 300", "sleep 1"] + send("made-up-65th")
    s += ["wait Again: 30", "sleep 1"] + send("made-up-65th") + ["sleep 4"]
    s += mark(16, "echo kn-$(keyring list | wc -l)-x; hexdump %s/store | head -1; hexdump %s/store.v1 | head -1" % (kd, kd), 300)
    s += send("exit") + ["sleep 6"]
    s += mark(12, "sleep 40; echo kd-$(ps | grep -c keyringd)-x", 300)
    s += mark(13, "dmesg | grep keyringd; echo dm-$(dmesg | grep -c test-pass)-x; sync")
    s += ["sleep 3", "shot end"]
    print("\n".join(s))


def after(log, n):
    """the output of mark n: from the marker line before it to its own (the shell redraws the typed line as it goes,
    so the command's echo is not a reliable start)"""
    m = re.search(r"^k%d-42-x" % n, log, re.M)     # (the next command's first letter may follow on the line)
    if not m:
        return ""
    prev = [p.end() for p in re.finditer(r"^k\d+-42-x", log[:m.start()], re.M)]
    return log[prev[-1] if prev else 0:m.start()]


def checks(out, serial_path):
    log = open(serial_path, errors="replace").read()
    check("keyring: open" in after(log, 1), "login unlocked a new keyring (keyring: open)")
    check("zenith-connect: keyring: no saved password" in log, "connect: the keyring asked first, nothing saved")
    asks = log.count("needs your password (sudo)")
    check("zenith-connect: remember on" in log, "connect: the question's tick box ticked (Ctrl+K)")
    check("zenith-connect: keyring: sudo's password saved" in log and "Connected: music" in log,
          "connect: the password saved once sudo's mount succeeded")
    check("zenith-connect: sudo's password answered from the keyring" in log and asks == 1,
          "connect: the second connect answered from the keyring, no question (%d questions)" % asks)
    check("zenith-settings: keyring open, 1 saved" in log, "Settings, Passwords: the entry listed (the screenshot shows it)")
    check("zenith-settings: Removed the saved password" in log and "zenith-settings: keyring open, 0 saved" in log,
          "Settings: the entry removed")
    check("sudo/user" not in log and "user@zenix" not in log, "Settings' and connect's output name no service or user")
    check("kl-0-x" in after(log, 2), "keyring list: nothing left after the removal")
    check("keyring: list: the keyring is locked" in after(log, 3), "guest: its own keyring is locked")
    a4 = after(log, 4)
    check("keyring: list: the keyring is locked" in a4 and "permission denied" in a4,
          "guest: user's store neither used by the client nor readable")
    check("passwd: your keyring is locked with the new password" in log, "passwd: the keyring follows the new password")
    check("user's keyring: locked" in after(log, 6), "logout: the keyring locked (asked by root)")
    check("keyring: open" in after(log, 7), "the next login opens it with the new password")
    check("passwd: a keyring of user stays locked with the old password" in log, "root's passwd: said stale")
    check("login: your keyring is locked with an older password" in log, "login: the stale keyring said")
    check("made with an older password" in after(log, 8), "keyring: stale")
    check("keyring: open, and locked with your login password from now on" in log, "keyring unlock with the old password")
    check("keyring: open" in after(log, 10), "the login after the repair opens it")
    check("user's keyring: locked" in after(log, 11), "locked again after logout")
    check("kn-64-x" in after(log, 15), "(D110) a version 1 store of 64 entries opened and listed")
    a16 = after(log, 16)
    check("keyring: saved web for new@example.org:443" in log and "kn-65-x" in a16,
          "(D110) its 65th entry saved: written as version 2")
    v = re.findall(r"00000000  5a 4b 52 31 (\w\w)", a16)
    check(v == ["02", "01"], "(D110) the store is version 2, store.v1 the version 1 file (%s)" % v)
    check("kd-0-x" in after(log, 12), "keyringd ended 30 s after the last keyring was locked")
    check("dm-0-x" in after(log, 13), "no password in the kernel log")
    check("keyringd: the random pool is not seeded yet" in log and "a new keyring open" in log,
          "a fresh machine's unseeded pool: the login did not wait, the keyring opened")
    times = [int(t) for t in re.findall(r"keyringd: uid 1000: (?:a new keyring )?open \((\d+) ms\)", log)]
    check(len(times) >= 3, "keyringd's unlock times (FS-UAE, an emulator's: %s ms)" % times)
    st = os.path.join(out, "store")
    data = open(st, "rb").read() if os.path.exists(st) else b""
    check(data[:4] == b"ZKR1" and b"test-pass" not in data and b"sudo" not in data,
          "the store on the disk: ZKR1, %d bytes, no password or name in plain text" % len(data))
    stat = open(os.path.join(out, "store-stat.txt"), errors="replace").read() if os.path.exists(os.path.join(out, "store-stat.txt")) else ""
    check("Mode:  0600" in stat and "User:  1000" in stat, "the store is user's, mode 0600")
    for f in ("ask", "tick", "list", "removed"):
        p = os.path.join(out, "kr-%s.raw" % f)
        check(os.path.exists(p) and os.path.getsize(p) == 800 * 600 * 4, "a screenshot: %s" % f)
    print("keyring-test: %s" % ("ok" if not fails else "%d failed" % fails))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1:2] == ["script"]:
        script()
    elif sys.argv[1:2] == ["p3"]:
        print(P3)
    elif sys.argv[1:2] == ["serial"]:
        serial()
    elif sys.argv[1:2] == ["check"] and len(sys.argv) == 4:
        sys.exit(checks(sys.argv[2], sys.argv[3]))
    else:
        sys.exit(__doc__)
