#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The panel's clock and its calendar pop-up (DESIGN D73, docs/d73-zenith-clock.md 8) in FS-UAE through the cage rig, as
# tools/zsession-test.sh runs Zenith's session (an A1200, 68EC020, 8 MB fast RAM, a pretend card at 32 bits):
#  - the clock set by `date -u -s` to 2026-12-15 13:04:50 UTC; the settings name Europe/Stockholm, the long date, the week
#    number and seconds: the session says the text it drew ("Tuesday 15 December 2026  Week 51  14:04:5x")
#  - two dumps a second and a half apart: the seconds changed, and every changed pixel is inside the clock's own area
#  - a click on the clock opens the calendar (2026-12, today the 15th, week 51); the store (~/.local/share/calendar: a
#    calendar folder and a file in the store's root) is read; the 15th lists its three events; Right, Right (the 17th:
#    one event), Down (the 24th: two), Shift+Right (2027-01), t (back to today), Esc closes it
#  - a click on the clock opens it again and a click on the desktop closes it
#  - screenshots with it open in Daylight, Heritage (the Theme menu) and Undercity; then a second run at 640 x 256
# Screenshots: OUT/zc-THEME-800x600.png, OUT/zc-daylight-640x256.png (copied to ZT_SHOTS when set).
# usage: tools/zclock-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENITH_THEMES="daylight heritage undercity"     # (these only: their places in the menu stay)
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zc-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zc.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/calday.zx" >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }

# the raw keys: Space 0x40, Return 0x44, Esc 0x45, Up 0x4C, Down 0x4D, Right 0x4E, t 0x14; Shift 0x60 and the left Amiga
# key 0x66 held around a key. A theme by the Zenith menu: Amiga+Space, Down x3 (Theme), Right, Down N, Return.
theme() {   # N: 0 daylight, 1 heritage, 2 undercity
    printf 'key 0x40 0x66\nsleep 200\nkey 0x4D\nkey 0x4D\nkey 0x4D\nsleep 100\nkey 0x4E\n'
    for _ in $(seq 1 "$1"); do echo "key 0x4D"; done
    printf 'arm\nkey 0x44\nawait\nsleep 300\n'
}
opencal() { printf 'moveto %s 12\nleft 1\nleft 0\nsleep 300\nmoveto %s\nsleep 50\n' "$1" "$2"; }
{
    echo session; echo "moveto 300 590"; echo "sleep 1500"
    echo "dump /root/zc/c0.raw"; echo "sleep 150"; echo "dump /root/zc/c1.raw"
    opencal 780 "300 590"; echo "dump /root/zc/c2.raw"
    printf 'key 0x4E\nkey 0x4E\nsleep 60\nkey 0x4D\nsleep 60\nkey 0x4E 0x60\nsleep 60\nkey 0x14\nsleep 60\nmoveto 700 120\nwheel -1\nsleep 60\nkey 0x14\nsleep 60\nkey 0x45\nsleep 100\n'
    opencal 780 "400 590"; printf 'left 1\nleft 0\nsleep 100\n'
    theme 1; opencal 780 "300 590"; echo "dump /root/zc/c3.raw"; printf 'key 0x45\nsleep 100\n'
    theme 2; opencal 780 "300 590"; echo "dump /root/zc/c4.raw"; printf 'key 0x45\nsleep 100\n'
    theme 0
    printf 'key 0x40 0x66\nsleep 300\nkey 0x4C\nsleep 100\nkey 0x44\nsleep 600\nquit\n'
} >"$OUT/s.txt"
{
    echo session; echo "sleep 1000"
    opencal 620 "300 250"; echo "dump /root/zc/c5.raw"; printf 'key 0x45\nsleep 100\n'
    printf 'key 0x40 0x66\nsleep 300\nkey 0x4C\nsleep 100\nkey 0x44\nsleep 600\nquit\n'
} >"$OUT/s2.txt"
printf 'theme daylight\ntime-zone Europe/Stockholm\nclock-date long\nclock-week yes\nclock-seconds yes\n' >"$OUT/settings.in"
cat >"$OUT/release.ics" <<'EOF'
BEGIN:VCALENDAR
VERSION:2.0
PRODID:-//Zenix//zclock-test//EN
BEGIN:VTIMEZONE
TZID:Europe/Stockholm
BEGIN:STANDARD
DTSTART:19701025T030000
RRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU
TZOFFSETFROM:+0200
TZOFFSETTO:+0100
END:STANDARD
BEGIN:DAYLIGHT
DTSTART:19700329T020000
RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU
TZOFFSETFROM:+0100
TZOFFSETTO:+0200
END:DAYLIGHT
END:VTIMEZONE
BEGIN:VEVENT
UID:release@zenix.test
DTSTART;TZID=Europe/Stockholm:20261215T150000
DTEND;TZID=Europe/Stockholm:20261215T160000
SUMMARY:Zenith release
END:VEVENT
BEGIN:VEVENT
UID:standup@zenix.test
DTSTART:20261201T080000Z
DURATION:PT15M
RRULE:FREQ=WEEKLY;BYDAY=TU,TH
SUMMARY:Stand-up
END:VEVENT
END:VCALENDAR
EOF
cat >"$OUT/holidays.ics" <<'EOF'
BEGIN:VCALENDAR
VERSION:2.0
BEGIN:VEVENT
UID:lucia@zenix.test
DTSTART;VALUE=DATE:20261215
SUMMARY:Lucia week
END:VEVENT
BEGIN:VEVENT
UID:eve@zenix.test
DTSTART;VALUE=DATE:20261224
DTEND;VALUE=DATE:20261225
SUMMARY:Christmas Eve
END:VEVENT
END:VCALENDAR
EOF
{
    echo "mkdir /.config"; echo "mkdir /.config/zenith"; echo "write $OUT/settings.in /.config/zenith/settings"
    echo "mkdir /.local"; echo "mkdir /.local/share"; echo "mkdir /.local/share/calendar"
    echo "mkdir /.local/share/calendar/personal"
    echo "write $OUT/release.ics /.local/share/calendar/personal/release.ics"
    echo "write $OUT/holidays.ics /.local/share/calendar/holidays.ics"
    echo "mkdir /root/zc"
    echo "write $OUT/s.txt /root/zc/s.txt"; echo "write $OUT/s2.txt /root/zc/s2.txt"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} | debugfs -w -f - "$B/zenix.hdf" >/dev/null 2>&1

cat >"$OUT/zc-script.txt" <<EOS
wait zenix:/# 150
sleep 2
send date -u -s "2026-12-15 13:04:50"; date "+zc-date %H:%M"\r
sleep 1
send ztgallery -fb 800x600x4 -s /root/zc/s.txt\r
wait zenith: leaving 2400
sleep 8
send sync; echo zc-a-\$((40+2))\r
wait zc-a-42 60
send ztgallery -fb 640x256x4 -s /root/zc/s2.txt\r
wait zenith: leaving 1200
sleep 8
send sync; echo zc-end-\$((40+2))\r
wait zc-end-42 60
shot end
EOS
# (24 MB: with less than 14 MB free the session leaves the theme's art out of the wallpaper, desk.c desk_art, and the model draws it)
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/zc.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=4800 timeout -k 20 4900 python3 tools/shot.py "$OUT/zc.fs-uae" "$OUT/zc-script.txt" "$OUT/zc" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zc-serial-all.txt; tr -d '\r' < "$OUT/zc.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
L=$OUT/zc-serial.txt; sed '/zc-a-42/q' "$LA" > "$L"
L2=$OUT/zc-serial-640.txt; sed -n '/zc-a-42/,$p' "$LA" > "$L2"
for f in c0 c1 c2 c3 c4 c5; do debugfs -R "dump /root/zc/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1; done

grep -aq 'zenith: running, theme daylight' "$L"
check "the session started" $?
CL=$(grep -a 'zenith: clock "' "$L" | head -1)
echo "  $CL"
echo "$CL" | grep -q '"Tuesday 15 December 2026  Week 51  14:[01][0-9]:[0-9][0-9]" at [0-9]* [0-9]*, zone Europe/Stockholm'
check "the clock: the long date, the ISO week and seconds in Stockholm's time (13:04 UTC is 14:04 CET)" $?
DT=$(grep -a '^zc-date ' "$L" | head -1 | cut -d' ' -f2)
[ "$DT" = 14:04 ]; check "date(1) says the panel's local time (D128: $DT)" $?
CX=$(echo "$CL" | sed -n 's/.*" at \([0-9]*\) \([0-9]*\),.*/\1/p'); CW=$(echo "$CL" | sed -n 's/.*" at \([0-9]*\) \([0-9]*\),.*/\2/p')
r=$(python3 - "$OUT/c0.raw" "$OUT/c1.raw" 800 "${CX:-0}" "${CW:-0}" <<'EOF'
import sys
a = open(sys.argv[1], 'rb').read(); b = open(sys.argv[2], 'rb').read()
W, cx, cw = int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5])
if len(a) != len(b) or not a:
    print('no dumps'); sys.exit()
xs = []; ys = []
for i in range(0, len(a), 4):
    if a[i:i + 4] != b[i:i + 4]:
        p = i // 4; xs.append(p % W); ys.append(p // W)
if not xs:
    print('nothing changed'); sys.exit()
out = [(x, y) for x, y in zip(xs, ys) if not (cx <= x < cx + cw and y < 40)]
print('ok %d pixels changed in x %d..%d y %d..%d, %d outside the clock' % (len(xs), min(xs), max(xs), min(ys), max(ys), len(out)))
EOF
)
echo "  $r"
case "$r" in "ok "*", 0 outside the clock") true;; *) false;; esac
check "a second later only the clock's own area changed on the screen (one area drawn, nothing else)" $?
grep -aq 'zenith: calendar open at [0-9]* [0-9]* [0-9]* [0-9]*, 2026-12-15, week 51' "$L"
check "a click on the clock opened the calendar under the panel: 2026-12-15, week 51" $?
grep -aq 'zenith: calendar read 2 files, 4 events, 0 not read' "$L"
check "the store was read: a calendar's folder and a file in its root, 4 events" $?
grep -aq 'zenith: calendar 2026-12 shown, day 2026-12-15 chosen, 3 events' "$L"
check "today lists its three events (all day, the weekly stand-up from UTC, the release in a VTIMEZONE)" $?
grep -aq 'day 2026-12-17 chosen, 1 events' "$L" && grep -aq 'day 2026-12-24 chosen, 2 events' "$L" &&
    grep -aq 'zenith: calendar 2027-01 shown, day 2027-01-24 chosen' "$L" &&
    [ "$(grep -ac 'zenith: calendar 2026-12 shown, day 2026-12-15 chosen, 3 events' "$L")" -ge 2 ]
check "Right, Right (the 17th), Down (the 24th: Christmas Eve and the stand-up), Shift+Right (January 2027), t (back to today)" $?
grep -aq 'zenith: calendar 2026-11 shown' "$L"; check "the mouse's wheel over it: a month back (2026-11)" $?
[ "$(grep -ac 'zenith: calendar closed' "$L")" -ge 4 ] && [ "$(grep -ac 'zenith: calendar open at' "$L")" -ge 4 ]
check "Esc, a click on the desktop and the theme menus closed it each time" $?
for d in c2:daylight c3:heritage c4:undercity; do
    f=${d%%:*} t=${d#*:}
    python3 tools/ztmodel.py png "$OUT/$f.raw" 800 600 4 "$OUT/zc-$t-800x600.png" >/dev/null 2>&1
    [ -s "$OUT/zc-$t-800x600.png" ]
    check "a screenshot with the calendar open in $t (zc-$t-800x600.png)" $?
done
grep -aq 'zenith: calendar open at [0-9]* [0-9]* [0-9]* [0-9]*, 2026-12-15' "$L2" && grep -aq 'zenith: calendar closed' "$L2"
check "at 640 x 256 the calendar opens and closes" $?
H=$(grep -a 'zenith: calendar open at' "$L2" | head -1 | sed -n 's/.* at [0-9]* \([0-9]*\) [0-9]* \([0-9]*\),.*/\1 \2/p')
[ -n "$H" ] && [ $(( ${H% *} + ${H#* } )) -le 256 ]
check "it fits under the panel on the 256-line screen ($H)" $?
python3 tools/ztmodel.py png "$OUT/c5.raw" 640 256 4 "$OUT/zc-daylight-640x256.png" >/dev/null 2>&1
[ -s "$OUT/zc-daylight-640x256.png" ]
check "a screenshot at 640 x 256 (zc-daylight-640x256.png)" $?
grep -aq 'zenith: pick zenith 7 -1' "$L" && grep -aq 'zenith: leaving' "$L"
check "Log out ended the session" $?
grep -a 'zenith: calendar read\|zenith: calendar open' "$LA" | sed 's/^/  /'
if [ -n "$ZT_SHOTS" ]; then mkdir -p "$ZT_SHOTS" && cp "$OUT"/zc-*.png "$ZT_SHOTS/"; fi
exit $((1 - pass))
