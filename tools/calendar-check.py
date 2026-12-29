#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/calendar-test.sh's scripts and checks (DESIGN D80, docs/d80-calendar.md 12). Made-up names and passwords only.

    calendar-check.py script PORT          ztgallery's script (the desktop part) on stdout
    calendar-check.py serial DAY           the serial console's script (tools/serial-tap.py's format; DAY today's
                                           day count, for calday) on stdout
    calendar-check.py check OUT SERIAL SRVDIR   the checks
"""
import datetime
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import keycodes  # noqa: E402

CTRL, SHIFT = 0x63, 0x60
LOGIN_PW, CAL_PW = "test-pass-1", "fake-cal-pass-1"     # (tools/host/caldav-fake.py's made-up password)
W, H = 1024, 640
TAB, RET, ESC, DEL, LEFT, RIGHT, F5 = 0x42, 0x44, 0x45, 0x46, 0x4F, 0x4E, 0x54
SHOTS = ("empty", "form", "month", "editor", "month2", "week", "day", "subform", "month800", "week800", "day800", "cals")
fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1


def typ(text):
    normal, shifted = keycodes.keymap("sv")
    out = []
    for ch in text:
        if ch == " ":
            out.append("key 0x40")
        elif ch == "@":
            out.append("raw 60 64 02 82 e4 e0")
        elif ord(ch) in normal:
            out.append("key 0x%02x" % normal.index(ord(ch)))
        else:
            out.append("key 0x%02x 0x%02x" % (shifted.index(ord(ch)), SHIFT))
        out.append("sleep 30")
    return out


def ctrl(letter, pause=100):
    normal, _ = keycodes.keymap("sv")
    return ["key 0x%02x 0x%02x" % (normal.index(ord(letter)), CTRL), "sleep %d" % pause]


def key(code, pause=100):
    return ["key 0x%02x" % code, "sleep %d" % pause]


def dump(name):
    # CAL_MEM=1: ztgallery's memory line (and with a DIAG=-DMEM_MAP kernel the heap's map) after each picture
    return ["moveto %d %d" % (W - 10, H - 10), "dump /home/user/zcal-%s.raw" % name] + (["mem all"] if os.environ.get("CAL_MEM") else [])


def script(port):
    run = "run /bin/sudo -u user /bin/zenith-calendar -v"
    url = "https://rsa.test:%s/" % port
    mem = ["mem all"] if os.environ.get("CAL_MEM") else []
    s = ["session", "sleep 1500", "sessionuid 1000"] + mem + [run, "sleep 2500"]
    s += dump("empty")
    # an account: the Calendars window (c), Add account (a): name, server, user, password (Remember ticked)
    s += typ("c") + ["sleep 300"] + typ("a") + ["sleep 300"]
    s += typ("cloud") + key(TAB) + typ(url) + key(TAB) + typ("alice") + key(TAB) + typ(CAL_PW)
    s += dump("form")
    s += key(RET, 15000) if not mem else key(RET, 6000) + mem + ["sleep 3000"] + mem + ["sleep 6000"]   # Add: discovery
    #                                                       and the first sync (TLS on a 68020)
    s += dump("month")
    # a new event (n): title, 18:00-20:00, weekly, a place; saved into cloud-personal (the settings' calendar)
    s += typ("n") + ["sleep 400"]
    s += typ("Zenix meetup") + key(TAB) + key(TAB) + key(TAB) + ctrl("u") + typ("18:00") + key(TAB) + key(TAB)
    s += ctrl("u") + typ("20:00") + key(TAB) + key(RIGHT, 60) + key(RIGHT, 60) + key(TAB) + typ("Amiga Club")
    s += dump("editor")
    s += key(RET, 12000)                                  # saved, then that calendar synced (the server changes then)
    s += key(F5, 12000)                                   # Sync: the server's changes come in
    s += dump("month2")
    s += key(LEFT, 100) + key(DEL, 400) + key(DEL, 10000)  # yesterday's first event (the dentist) deleted
    s += typ("w") + ["sleep 300"] + dump("week")
    s += typ("d") + ["sleep 300"] + dump("day")
    s += typ("m") + ["sleep 300", "moveto %d %d" % (W // 2, H // 2), "wheel -1", "sleep 500", "wheel 1", "sleep 500"]    # (D135)
    s += typ("t") + ["sleep 300"]
    # a subscription (c, s): a name and its address
    s += typ("c") + ["sleep 300"] + dump("cals") + typ("s") + ["sleep 300"]
    s += typ("Holidays") + key(TAB) + typ(url + "feeds/holidays.ics")
    s += dump("subform")
    s += key(RET, 12000)
    s += ctrl("q", 3000) + mem
    # the second start, 780 pixels wide: the sync at the start takes the password from the keyring (nothing asked)
    s += [run + " -size 780 560", "sleep 12000"]
    s += dump("month800")
    s += typ("w") + ["sleep 300"] + dump("week800")
    s += typ("d") + ["sleep 300"] + dump("day800")
    s += ctrl("q", 2000) + mem
    s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]     # the Zenith menu: Log out
    print("\n".join(s))


def serial(day):
    def send(t):
        return ["send %s\\r" % t]

    def mark(n, cmd, secs=120):
        return send("%s; echo k%d-$((40+2))-x" % (cmd, n)) + ["wait k%d-42-x %d" % (n, secs)]
    s = ["wait zenix:/# 150", "sleep 2"]
    s += send("sh /root/zc/setup.sh") + ["wait setup-done 120"]
    s += send("passwd user") + ["wait New password: 30"] + send(LOGIN_PW) + ["wait Again: 30"] + send(LOGIN_PW)
    s += ["wait changed 30", "sleep 1"]
    s += send("login user") + ["wait Password: 60", "sleep 1"] + send(LOGIN_PW) + ["sleep 4"]
    s += mark(1, "keyring; mkdir .config; mkdir .config/zenith; mkdir .config/zenith-calendar; "
                 "printf 'time-zone Europe/Stockholm\\\\nclock-week yes\\\\n' > .config/zenith/settings; "
                 "printf 'calendar cloud-personal\\\\nsync 0\\\\n' > .config/zenith-calendar/settings", 300)
    s += send("sudo /bin/ztgallery -fb %dx%dx4 -s /root/zc/s.txt" % (W, H)) + ["wait password for user 60", "sleep 1"]
    s += send(LOGIN_PW) + ["wait zenith: leaving 9000", "sleep 8"]
    # the terminal: calsync with the keyring's password, an export, the pop-up's reader on today
    s += mark(2, "calsync -v; echo st-$?-x", 900)
    s += mark(3, "calsync export cloud-personal /home/user/out.ics; echo ex-$?-x; cat .config/calendar/accounts; "
                 "ls -l .config/calendar; ls .local/share/calendar; cat .local/share/calendar/cloud-personal/.caldav; keyring list")
    s += mark(4, "printf 'd %d 8\\\\n' | /lib/zenith/calday Europe/Stockholm" % day)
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
    slog = open(os.path.join(srv, "caldav.log"), errors="replace").read() if os.path.exists(os.path.join(srv, "caldav.log")) else ""
    zc = "\n".join(l for l in log.split("\n") if l.startswith("zenith-calendar: "))
    runs = zc.split("zenith-calendar: window shown")
    first, second = (runs[1] if len(runs) > 1 else ""), (runs[2] if len(runs) > 2 else "")
    check("keyring: open" in after(log, 1), "login unlocked the keyring")
    check("zenith-calendar: made the calendar personal" in zc and re.search(r"window shown: 9\d\d x \d+", zc) is not None,
          "first start: a local calendar made, the window shown")
    check(len(re.findall(r"zenith-calendar: showing [A-Z][a-z]+ \d{4}$", first, re.M)) >= 2, "the mouse's wheel over the month: a month back and on")
    check("zenith-calendar: account form shown" in first and
          re.search(r"account added: cloud, https://rsa\.test:\d+/, user alice", first) is not None,
          "the account form: the server and the user name written")
    check("helper: password asked for cloud" in first and "password given from the form" in first,
          "the helper's password question answered with the form's password")
    check(re.search(r"GET /\.well-known/caldav|PROPFIND /\.well-known/caldav 301", slog) is not None and
          "PROPFIND /dav/principals/alice/ 207" in slog, "discovery over TLS: the well-known address, the principal")
    check(re.search(r"store read: \d+ calendars, [5-9]\d* files", first) is not None and "cloud-personal" in after(log, 3) and
          "cloud-work" in after(log, 3) and "cloud-chores" not in after(log, 3), "the calendars fetched (tasks left out)")
    m = re.search(r"event saved: (\S+\.ics) in cloud-personal \(new, times, repeat, place\)", first)
    check(m is not None, "a new event saved into cloud-personal")
    sp = os.path.join(srv, "cal", "personal")
    mine = [open(os.path.join(sp, f), newline="").read() for f in os.listdir(sp) if f.endswith("@zenix.ics")] if os.path.isdir(sp) else []
    t = mine[0] if mine else ""
    today = (datetime.date.fromisoformat(os.environ["CAL_TODAY"]) if os.environ.get("CAL_TODAY") else
             datetime.datetime.now(datetime.timezone.utc).date()).strftime("%Y%m%d")
    check(len(mine) == 1 and "SUMMARY:Zenix meetup\r\n" in t and "LOCATION:Amiga Club\r\n" in t and "RRULE:FREQ=WEEKLY\r\n" in t and
          re.search(r"DTSTART;TZID=Europe/Stockholm:%sT180000\r\n" % today, t) and
          re.search(r"DTEND;TZID=Europe/Stockholm:%sT200000\r\n" % today, t) and "BEGIN:VTIMEZONE\r\nTZID:Europe/Stockholm" in t,
          "the server has it: the title, the place, weekly, 18:00-20:00 in Europe/Stockholm with its VTIMEZONE")
    check(re.search(r"PUT /dav/calendars/alice/personal/\S+@zenix\.ics 201 If-None-Match \*", slog) is not None,
          "sent with PUT If-None-Match: *")
    check("Dentist (moved)" in zc or re.search(r"sync done: [1-9]\d* in", first) is not None, "the server's changes fetched at Sync")
    check(re.search(r"event deleted: dentist\.ics", first) is not None and
          re.search(r'DELETE /dav/calendars/alice/personal/dentist\.ics 204 If-Match "[0-9a-f]{16}"', slog) is not None,
          "an event deleted in the window: DELETE with If-Match")
    check("view week" in first and "view day" in first, "the week and the day views")
    check(re.search(r"subscription added: holidays, https://rsa\.test:\d+/feeds/holidays\.ics", first) is not None and
          "GET /feeds/holidays.ics 200" in slog, "a subscription added and fetched")
    check(second and re.search(r"window shown: 7\d\d x", "zenith-calendar: window shown" + second) is not None and
          "password asked" not in second and "helper: done cloud" in second, "the second start: synced with the keyring's password")
    a2 = after(log, 2)
    check("st-0-x" in a2, "calsync in the terminal: the keyring's password, exit 0")
    a3 = after(log, 3)
    check("ex-0-x" in a3 and re.search(r"^-rw------- .* accounts$", a3, re.M) is not None and CAL_PW not in a3 and
          re.search(r"caldav\s+alice\s+rsa\.test", a3) is not None, "accounts file mode 600 without a password; keyring list: caldav")
    exp = os.path.join(out, "out.ics")
    e = open(exp, newline="").read() if os.path.exists(exp) else ""
    check(e.startswith("BEGIN:VCALENDAR\r\n") and "SUMMARY:Zenix meetup" in e and "SUMMARY:Party" in e and "Dentist" not in e,
          "calsync export: the calendar in one file")
    a4 = after(log, 4)
    check(re.search(r"^e 0 64800 72000 Zenix meetup", a4, re.M) is not None, "the clock's pop-up reader (calday) sees the new event")
    for f in SHOTS:
        p = os.path.join(out, "zcal-%s.raw" % f)
        check(os.path.exists(p) and os.path.getsize(p) == W * H * 4, "a screenshot: %s" % f)
    check(CAL_PW not in log, "the calendar password never on the console")
    print("calendar-test: %s" % ("ok" if not fails else "%d failed" % fails))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1:2] == ["script"] and len(sys.argv) == 3:
        script(sys.argv[2])
    elif sys.argv[1:2] == ["serial"] and len(sys.argv) == 3:
        serial(int(sys.argv[2]))
    elif sys.argv[1:2] == ["check"] and len(sys.argv) == 5:
        sys.exit(checks(*sys.argv[2:5]))
    else:
        sys.exit(__doc__)
