#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Local time on the PC (DESIGN D128, docs/d128-local-time.md 7): user/ztz.c under the sanitizers (tools/ztz-host-test.c)
# against the PC's own zone data (Python's zoneinfo): Stockholm, New York, Kolkata, Lord Howe and UTC, every quarter of
# an hour round each change and a stride between, daylight saving auto, on and off, both ways; then the lookup's order.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-ztz.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -DHOST -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/ztz" tools/ztz-host-test.c user/ztz.c ||
    { echo "FAIL the host build"; exit 1; }
unset TZ
exec python3 - "$T" <<'PY'
import datetime, os, subprocess, sys, zoneinfo
T = sys.argv[1]
bad = 0
def run(name, cmds, **files):
    global bad
    env = dict(os.environ, ZTZ_ROOT=T, HOME="/home/u")
    r = subprocess.run([T + "/ztz"], input="\n".join(cmds) + "\n", capture_output=True, text=True, env=env)
    print(r.stdout.rstrip().replace("PASS", "PASS " + name + ":").replace("FAIL ", "FAIL " + name + ": "), r.stderr[-800:])
    bad += r.returncode != 0
def put(path, text):
    p = T + path
    os.makedirs(os.path.dirname(p), exist_ok=True)
    if text is None:
        if os.path.exists(p): os.remove(p)
    else: open(p, "w").write(text)
E = datetime.datetime(1970, 1, 1, tzinfo=datetime.timezone.utc)
def at(z, t):
    d = (E + datetime.timedelta(seconds=t)).astimezone(z)
    return int(d.utcoffset().total_seconds()), d.tzname(), int(d.dst().total_seconds())
# the first year from which the zone has today's rule
for zone, first in (("Europe/Stockholm", 1997), ("America/New_York", 2007), ("Asia/Kolkata", 1971), ("Australia/Lord_Howe", 2009), ("UTC", 1971)):
    z = zoneinfo.ZoneInfo(zone)
    t0 = int((datetime.datetime(first, 1, 1, tzinfo=datetime.timezone.utc) - E).total_seconds())
    t1 = int((datetime.datetime(2037, 12, 31, tzinfo=datetime.timezone.utc) - E).total_seconds())
    ts, prev = [], at(z, t0)[0]
    for t in range(t0, t1, 3600):
        o = at(z, t)[0]
        if o != prev:       # a change: every quarter of an hour, and the seconds at the edge, 4 hours either side
            c = next(x for x in range(t - 3600, t + 1, 1800) if at(z, x)[0] == o)
            ts += list(range(c - 14400, c + 14400, 900)) + [c - 1, c + 1]
        prev = o
        if t % (86400 * 9) < 3600: ts.append(t + 1234)
    std = {at(z, t)[:2] for t in ts if not at(z, t)[2]}
    dst = {at(z, t)[:2] for t in ts if at(z, t)[2]}
    assert len(std) == 1 and len(dst) <= 1, (zone, std, dst)
    std = std.pop(); dst = dst.pop() if dst else None
    for mode in ("auto", "on", "off"):
        put("/etc/clock", "# the test\ntime-zone %s\ndaylight-saving %s   # this\n" % (zone, mode))
        cmds = ["w 3"]
        for t in ts:
            if mode == "auto": o, n = at(z, t)[:2]
            elif mode == "off": o, n = std
            else: o, n = dst or (std[0] + 3600, "%+03d%02d" % divmod((std[0] + 3600) // 60, 60))
            cmds.append("t %d %d %s" % (t, o, n))
            l = t + o       # the typed time back: the first of an hour that comes twice
            e = min((x for x in (l - std[0], l - (dst or std)[0]) if at(z, x)[0] == l - x), default=t) if mode == "auto" else t
            cmds.append("u %d %d" % (l, e))
        if mode == "auto" and dst:      # a time that spring skips: forward by the difference
            for y in range(first, 2037):
                a = int((datetime.datetime(y, 1, 1, tzinfo=datetime.timezone.utc) - E).total_seconds())
                c = next(x for x in range(a, a + 366 * 86400, 1800) if at(z, x)[0] == dst[0] and at(z, x - 1800)[0] == std[0])
                l = c + std[0] + 600
                cmds.append("u %d %d" % (l, l - std[0]))
        run("%s, daylight saving %s" % (zone, mode), cmds)
# the ends of the range, west and east
put("/etc/clock", "time-zone America/New_York\n")
run("the ends of the 32 bits, New York", ["w 3", "t 18000 -18000 EST", "u 0 18000", "t 4294967295 -18000 EST", "t 4291833600 -18000 EST"])
put("/etc/clock", "time-zone Europe/Stockholm\n")
run("the ends of the 32 bits, Stockholm", ["w 3", "t 0 3600 CET", "t 4294960000 3600 CET", "t 4291830000 3600 CET"])
# the lookup's order: TZ, the user's, /etc/zenith, /etc/clock; daylight saving goes with its zone
W, S = 1767225600, 1783000000   # a winter's and a summer's second
S_ = "/home/u/.config/zenith/settings"
put("/etc/clock", "time-zone Asia/Kolkata\ndaylight-saving on\n")
put("/etc/zenith", "time-zone America/New_York\ndaylight-saving off\n")
put(S_, "theme daylight\ntime-zone Europe/Stockholm\n")
run("the lookup's order", ["w 0", "n Europe/Stockholm", "t %d 7200 CEST" % S, "w 2", "n America/New_York", "t %d -18000 EST" % S, "w 3",
    "n Asia/Kolkata", "t %d 23400 +0630" % S, "e TZ :America/New_York", "w 0", "t %d -14400 EDT" % S, "n America/New_York", "w 1",
    "n Europe/Stockholm", "w 3", "n Asia/Kolkata", "w 0", "e TZ CET-1CEST,M3.5.0,M10.5.0/3", "t %d 7200 CEST" % S, "t %d 3600 CET" % W,
    "e TZ Nowhere/Atlantis", "n UTC", "t %d 0 UTC" % S, "e TZ -", "n Europe/Stockholm"])
put(S_, "daylight-saving off\n")
run("a user's daylight saving with the system's zone", ["w 0", "n America/New_York", "t %d -18000 EST" % S])
put(S_, "time-zone Nowhere/Atlantis\nclock-hours 24\n" + "# " + "x" * 3000 + "\ntime-zone europe/stockholm\n")
run("an unknown name passed over, any case, a line longer than the buffer", ["w 0", "n europe/stockholm", "t %d 3600 CET" % W])
put(S_, None); put("/etc/zenith", None); put("/etc/clock", None)
run("no file: UTC", ["w 0", "n UTC", "t %d 0 UTC" % S, "g 1", "g 0"])
# a change is seen by a running program
p = subprocess.Popen([T + "/ztz"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, env=dict(os.environ, ZTZ_ROOT=T, HOME="/home/u"))
p.stdin.write("w 0\nn UTC\ng 1\ng 0\ns 2\n"); p.stdin.flush()
import time; time.sleep(1)
put(S_, "time-zone Europe/Stockholm\n")
p.stdin.write("s 5\ng 1\nn Europe/Stockholm\nt %d 7200 CEST\ng 0\n" % S); p.stdin.close()
o = p.stdout.read(); bad += p.wait() != 0
print(o.rstrip().replace("PASS", "PASS the zone changed while it runs: seen after 5 s, once:"))
sys.exit(1 if bad else 0)
PY
