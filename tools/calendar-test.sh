#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith Calendar and calsync (DESIGN D80, docs/d80-calendar.md 12) in FS-UAE through the cage rig: an A1200 (68EC020)
# with 8 MB of fast RAM and FS-UAE's A2065 (slirp), Zenith installed as its package gives it (tools/zenith-install.sh),
# zenith-calendar and calsync, a pretend card of 1024 x 640; tools/calendar-servers.py runs tools/host/caldav-fake.py
# over TLS on a free port of the PC with a test CA made at this run (its anchors the image's /etc/ssl/anchors, rsa.test
# in /etc/hosts as 10.0.2.2). On the serial console a user logs in (the keyring opens) and starts Zenith's session
# (ztgallery -s); zenith-calendar -v makes its local calendar, an account is added in its form (discovery, the first
# sync), an event is made and sent, the server's changes come in at Sync, an event is deleted, the week and day views,
# a subscription; started again 780 pixels wide it syncs with the keyring's password; then calsync in the terminal,
# calsync export, and the clock pop-up's reader on today. tools/calendar-check.py checks the program's -v lines, the
# fake server's log and events, the files on the image. Screenshots: OUT/zcal-*.png, copied to ZT_SHOTS when set.
# Made-up names and passwords only.
# usage: tools/calendar-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
# In tools/check.sh's STOCK list (the fake servers on the PC, the program's time limits in emulated seconds): run by
# itself with ZENIX_FAST=1 it keeps stock speed too, as check.sh runs it (as player-test and zpkg-emu-test do)
why=$(tools/check.sh --stock-reason calendar-test)
if [ "${ZENIX_FAST:-0}" != 0 ] && [ -n "$why" ]; then echo "calendar-test: at stock speed, not in warp mode: $why"; export ZENIX_FAST=0; fi
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zcal-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zcal.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
python3 -c 'import cryptography' 2>/dev/null || { echo "FAIL Python's cryptography module is missing"; exit 1; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-calendar.zx" "$B/calsync.zx" "$B/calday.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
cat > "$OUT/inner.sh" <<'EOS'
#!/usr/bin/env bash
# with the fake server running: its port into the scripts, the files onto the image, the run
T=$1 OUT=$2 B=$3
read -r PORT < "$T/port"
DAY=$(python3 -c 'import datetime, sys; print((datetime.date.fromisoformat(sys.argv[1]) - datetime.date(1970, 1, 1)).days)' "$CAL_TODAY")
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/calendar-check.py script "$PORT" > "$D/s.txt" || exit 1
python3 tools/calendar-check.py serial "$DAY" > "$OUT/zc-script.txt" || exit 1
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf '127.0.0.1\tlocalhost\n10.0.2.2\trsa.test\n' > "$D/hosts"
head -c 64 /dev/urandom > "$D/seed"
cat > "$D/setup.sh" <<'EOF2'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
cat /root/zc/seed > /dev/random
EOF2
echo "date -u -s \"$CAL_TODAY 12:00:00\"" >> "$D/setup.sh"
echo "echo setup-done" >> "$D/setup.sh"
{
    echo "mkdir /root/zc"; echo "mkdir /etc/network"; echo "mkdir /etc/ssl"
    for f in s.txt setup.sh seed; do echo "rm /root/zc/$f"; echo "write $D/$f /root/zc/$f"; done
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /etc/hosts"; echo "write $D/hosts /etc/hosts"; echo "sif /etc/hosts mode 0100644"
    echo "rm /etc/ssl/anchors"; echo "write $T/tls/test.anchors /etc/ssl/anchors"; echo "sif /etc/ssl/anchors mode 0100644"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-calendar"; echo "write $B/zenith-calendar.zx /bin/zenith-calendar"; echo "sif /bin/zenith-calendar mode 0100755"
    echo "rm /bin/calsync"; echo "write $B/calsync.zx /bin/calsync"; echo "sif /bin/calsync mode 0100755"
    echo "mkdir /lib/zenith"; echo "rm /lib/zenith/calday"; echo "write $B/calday.zx /lib/zenith/calday"; echo "sif /lib/zenith/calday mode 0100755"
    echo "mkdir /usr/share/zenith"; echo "mkdir /usr/share/zenith/apps"
    echo "rm /usr/share/zenith/apps/calendar.app"; echo "write display/zcal/calendar.app /usr/share/zenith/apps/calendar.app"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020-fast.fs-uae > "$OUT/a2065.fs-uae"
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/zc.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=5400 timeout -k 20 5500 python3 tools/shot.py "$OUT/zc.fs-uae" "$OUT/zc-script.txt" "$OUT/zc" \
    >"$OUT/shot.log" 2>&1
exit 0
EOS
chmod +x "$OUT/inner.sh"
# The day of the test, fixed once: the fake server's events lie around it, the emulated machine's clock is set to its
# noon (UTC) in setup.sh, as a user without a battery clock would, and the checks expect it. The machine's own clock
# is not used: FS-UAE's battery clock gives the PC's local time, and in warp mode (ZENIX_FAST) the kernel's 1.2 s look
# for its ticking seconds is often shorter than one of the PC's seconds, so it is found in some runs only; and the
# time of the day stays far from midnight in Stockholm's and UTC's dates both
export CAL_TODAY=${CAL_TODAY:-$(python3 -c 'import datetime; print(datetime.datetime.now(datetime.timezone.utc).date())')}
T=$OUT/srv; rm -rf "$T"; mkdir -p "$T"
python3 -I tools/calendar-servers.py "$T" -- "$OUT/inner.sh" "$T" "$OUT" "$B" > "$OUT/servers.log" 2>&1 ||
    { echo "FAIL the run:"; tail -5 "$OUT/servers.log"; exit 1; }
LA=$OUT/zc-serial-all.txt; tr -d '\r' < "$OUT/zc.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in empty form month editor month2 week day subform month800 week800 day800 cals; do
    debugfs -R "dump /home/user/zcal-$f.raw $OUT/zcal-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/zcal-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/zcal-$f.raw" 1024 640 4 "$OUT/zcal-$f.png" >/dev/null 2>&1
done
debugfs -R "dump /home/user/out.ics $OUT/out.ics" "$B/zenix.hdf" >/dev/null 2>&1
grep -a 'zenith-calendar: \|calsync: \|k[0-9]*-42-x\|st-[0-9]*-x\|ex-[0-9]*-x\|^e [01] ' "$LA" | grep -v '^send\|echo k' | sed 's/^/  /' | head -150
python3 tools/calendar-check.py check "$OUT" "$LA" "$T"
r=$?
e2fsck -fn "$B/zenix.hdf" > "$OUT/e2fsck.log" 2>&1 && echo "PASS the host's e2fsck finds the root clean" || { echo "FAIL e2fsck"; r=1; }
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/zcal-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/$(basename "$f")"; done
fi
exit $r
