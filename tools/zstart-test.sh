#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# How long a Zenith program takes to show, and how busy the machine is while nothing happens (audit 2026-12-24,
# desktop-18 and desktop-16; docs/d70-zenith.md 14: "a new window shown under 300 ms", "idle is idle"), in FS-UAE
# through the cage rig: the audit's machine, an A1200 (68EC020 at 14 MHz) with 8 MB of fast RAM and a pretend card of
# 800 x 600 at 32 bits, far below Zenith's minimum (a 68030 with 16 MB), so every figure here is an emulator's and
# 6 to 8 times a 68030/50's. ztgallery -s starts the session, then, one at a time, by "timerun" (from the program's
# start to its window shown, and to the last drawing before 0.8 s of none) and "cpu" (the idle process's share of
# ten seconds, each process's ticks):
#  - the session alone, idle
#  - zenith-calc, -connect, -monitor, -files, -term, -settings, -edit with a 90 KB file, -mdview, -help: each timed;
#    the editor (its cursor blinking), mdview, help, calc and settings each left alone for ten seconds: idle
#  - edit, mdview, help, calc and files open together: idle
# The limits checked are in the script's end (ZS_LIMITS=0: figures only). ZS_PROF=1: built with UDIAG=-DZT_PROFILE,
# the kit's and the server's profiles said at each start (figures then include the profile's cost).
# usage: tools/zstart-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zq-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zstart.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
PROGS="calc connect monitor edit files term settings mdview help"
T=""; for p in $PROGS; do T="$T $B/zenith-$p.zx"; done
# shellcheck disable=SC2086
make -s -j8 BUILD="$B" DIWV=0x38 ${ZS_PROF:+UDIAG=-DZT_PROFILE} "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" $T >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
rm -rf "$OUT/data"; mkdir -p "$OUT/data"
D=$OUT/data
head -c 90000 display/zt/zt.c > "$D/big.c"; head -c 20000 docs/README.md > "$D/readme.md"
CLOSE='key 0x10 0x66\nsleep 600\n'        # Amiga+Q: the focused window closed
{
    printf 'session\nsleep 3000\ncpu 10 session\n'
    for p in calc connect monitor term; do printf 'timerun /bin/zenith-%s -v\nsleep 300\n' $p; [ $p = calc ] && printf 'cpu 10 calc\n'; printf "$CLOSE"; done
    printf 'timerun /bin/zenith-files -v /usr/share\nsleep 300\n'"$CLOSE"
    printf 'timerun /bin/zenith-settings -v\nsleep 300\ncpu 10 settings\n'"$CLOSE"
    printf 'timerun /bin/zenith-edit -v -n /root/zq/big.c\nsleep 300\ncpu 10 edit\n'"$CLOSE"
    printf 'timerun /bin/zenith-mdview -v /root/zq/readme.md\nsleep 300\ncpu 10 mdview\n'"$CLOSE"
    printf 'timerun /bin/zenith-help -v\nsleep 300\ncpu 10 help\n'"$CLOSE"
    printf 'run /bin/zenith-edit -n /root/zq/big.c\nsleep 800\nrun /bin/zenith-mdview /root/zq/readme.md\nsleep 1000\nrun /bin/zenith-help\nsleep 900\n'
    printf 'run /bin/zenith-calc\nsleep 700\nrun /bin/zenith-files /usr/share\nsleep 1200\ncpu 20 five\n'
    printf "$CLOSE$CLOSE$CLOSE$CLOSE$CLOSE"'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 800\nquit\n'
} > "$D/s.txt"
{
    echo "mkdir /root/zq"
    for f in "$D"/*; do echo "write $f /root/zq/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
cat >"$OUT/zq-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send mkdir -p /.config/zenith; echo theme daylight > /.config/zenith/settings\r
sleep 2
send ztgallery -fb 800x600x4 -s /root/zq/s.txt\r
wait zenith: leaving 3000
sleep 8
send sync; echo zq-end-$((40+2))\r
wait zq-end-42 60
shot end
EOS
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/zq.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=3200 python3 tools/shot.py "$OUT/zq.fs-uae" "$OUT/zq-script.txt" "$OUT/zq" >"$OUT/shot.log" 2>&1
L=$OUT/zq-serial-all.txt; tr -d '\r' < "$OUT/zq.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
grep -a 'ztgallery: \(timerun\|cpu\)\|shown in\|drawn in\|zenith: connected\|zenith: running\|kit prof\|displayd: prof\|start:$' "$L" | sed 's/^/  /' | head -150
python3 - "$L" "${ZS_LIMITS:-1}" <<'PYEOF'
import re, sys
log = open(sys.argv[1], errors="replace").read()
limits = sys.argv[2] != "0"
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1
runs = re.findall(r"ztgallery: timerun /bin/zenith-(\S+): (-?\d+), window after (\d+) ms, drawn after (\d+) ms; pixels (\d+), pushed (\d+)", log)
cpus = dict((t, (int(b), r)) for t, b, r in re.findall(r"ztgallery: cpu (\S+): busy (\d+)% of \d+ ticks; ran:(.*?) \(an emu", log))
check(len(runs) == 9 and all(int(r[1]) > 0 and int(r[2]) > 0 for r in runs), "nine programs started and shown (%d)" % len(runs))
check(all(k in cpus for k in ("session", "calc", "settings", "edit", "mdview", "help", "five")), "seven idle samples (%s)" % " ".join(sorted(cpus)))
print("  program    window after  drawn after  pixels drawn  pushed   (FS-UAE, a 14 MHz 68EC020)")
for p, pid, a, b, px, pu in runs:
    print("  %-10s %9d ms %9d ms %12d %8d" % (p, int(a), int(b), int(px), int(pu)))
for k in ("session", "calc", "settings", "edit", "mdview", "help", "five"):
    if k in cpus:
        print("  idle %-9s busy %3d%%  ran:%s" % (k, cpus[k][0], cpus[k][1]))
if limits:
    # the limits: from the figures of 2026-12-25 (three runs of the finished fixes: calc 2351-2391, connect 2038-2058,
    # monitor 2398-2427, term 2312-2628, files 2163-2178, settings 4685-4728, edit 1846-1912, mdview 2656-2669, help
    # 2566-2596 ms; the desktop released before them: 2972, 2329, 2360, 2268, 2171, 4989, 1872, 1921, 2578), with
    # room for the emulator's spread; a figure past them is a regression to look at
    lim = {"calc": 2700, "connect": 2350, "monitor": 2800, "term": 2900, "files": 2600, "settings": 5200, "edit": 2300, "mdview": 3100, "help": 3000}
    for p, pid, a, b, px, pu in runs:
        check(int(a) <= lim.get(p, 9999), "zenith-%s: its window after %d ms (at most %d)" % (p, int(a), lim.get(p, 9999)))
    base = cpus.get("session", (100, ""))[0]
    for k, most in (("calc", 4), ("settings", 4), ("edit", 6), ("mdview", 4), ("help", 4), ("five", 8)):
        if k in cpus:
            check(cpus[k][0] <= base + most, "idle with %s: %d %% busy, the session alone %d %% (at most %d more)" % (k, cpus[k][0], base, most))
sys.exit(1 if fails else 0)
PYEOF
r=$?
[ $pass = 1 ] || r=1
exit $r
