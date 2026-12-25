#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# An idle machine is idle, and the System Monitor says so (fix-idle-slip, docs/d71-zenith-tools.md 4.2), in FS-UAE
# through the cage rig: an A1200 (68EC020) with 4 MB of fast RAM (the minimum Zenix is made for) and an emulated
# Picasso II+ (Zenix's own driver, as tools/card-test.sh), Zenith installed as its package gives it. A script on the
# image (run once at the autologin) measures with /tests/zltest top (the 100 Hz ticks each process ran, from the
# kernel's own count, struct uproc's cpu):
#   text:    the text console after the boot, nothing started: the idle count is most of the ticks
#   zenith:  Zenith's session on the card (800 x 600 x 16), nothing open
#   monitor: the same with zenith-monitor open on its overview (30 s after it is shown): at least 70% idle (it was 9%
#            when the overview was drawn whole each second), and the monitor's own figure (its -v line "cpu N%")
#            within 20 points of the kernel's count
# The results are files on the image, read with debugfs afterwards.
# usage: tools/idle-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-idle-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-idle.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
CARD="graphics_card=picasso-ii+;graphics_card_memory=2048;window_width=800;window_height=600;zoom=auto;fast_memory=4096"
tools/seed-make.sh -s BUILD="$B" "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/zenith.zx" "$B/zenith-monitor.zx" \
    "$B/zltest.zx" >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 320M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
cat > "$OUT/it.sh" <<'EOS'
sleep 5
/tests/zltest top 10 > /root/it-text.txt 2>&1
screenprefs -s -y desktop-card 800x600x16 > /root/it-prefs.txt 2>&1
zenith -v > /root/it-zenith.log 2>&1 &
n=0; while [ $n -lt 240 ] && ! grep -q 'zenith: running' /root/it-zenith.log; do sleep 1; n=$((n+1)); done
sleep 15
/tests/zltest top 10 > /root/it-zenith.txt 2>&1
zenith-monitor -v > /root/it-monitor.log 2>&1 &
n=0; while [ $n -lt 240 ] && ! grep -q 'processes:' /root/it-monitor.log; do sleep 1; n=$((n+1)); done
sleep 30
/tests/zltest top 10 > /root/it-monitor.txt 2>&1
ps > /root/it-ps.txt 2>&1
dmesg > /root/it-dmesg.txt 2>&1
sync
echo idle-test-""done > /dev/ttyS0
EOS
printf 'if [ ! -e /tmp/it-ran ]; then\n  touch /tmp/it-ran\n  sh /root/it.sh > /root/it.out 2>&1 &\nfi\n' > "$OUT/profile"
{
    echo "rm /etc/profile"; echo "write $OUT/profile /etc/profile"; echo "sif /etc/profile mode 0100644"
    echo "write $OUT/it.sh /root/it.sh"; echo "sif /root/it.sh mode 0100755"
    echo "rm /tests/zltest"; echo "write $B/zltest.zx /tests/zltest"; echo "sif /tests/zltest mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
printf 'wait idle-test-done 900\nsleep 2\nshot end\n' > "$OUT/it-script.txt"
ZENIX_FSUAE_SET="$CARD" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/it.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=1000 timeout -k 20 3000 python3 tools/shot.py "$OUT/it.fs-uae" "$OUT/it-script.txt" "$OUT/it" \
    >"$OUT/shot.log" 2>&1
for f in it-text.txt it-zenith.txt it-monitor.txt it-monitor.log it-zenith.log it-ps.txt it-dmesg.txt it-prefs.txt it.out; do
    debugfs -R "dump /root/$f $OUT/$f" "$B/zenix.hdf" >/dev/null 2>&1
done
for f in text zenith monitor; do echo "idle-test: $f: $(grep -a '^zltest: top: ' "$OUT/it-$f.txt" 2>/dev/null | sed 's/^zltest: top: //' | tr '\n' ';')"; done
# idle FILE: the idle count's share of the ticks in percent (-1: no line)
idle() { awk '/^zltest: top: idle [0-9]+ of [0-9]+/ { if ($6 > 0) { print int($4 * 100 / $6); f = 1 } } END { if (!f) print -1 }' "$1" 2>/dev/null || echo -1; }
t=$(idle "$OUT/it-text.txt"); z=$(idle "$OUT/it-zenith.txt"); m=$(idle "$OUT/it-monitor.txt")
[ "$t" -ge 95 ]
check "the text console after the boot: idle $t% of the ticks (at least 95)" $?
grep -aq 'zenith: running' "$OUT/it-zenith.log" && [ "$z" -ge 90 ]
check "Zenith's session with nothing open: idle $z% of the ticks (at least 90)" $?
# the monitor watching costs little: before fix-idle-slip its overview was drawn whole each second and the display
# server pushed it to the card 90% of the time (idle 9%)
grep -aq 'zenith-monitor: [0-9]* processes:' "$OUT/it-monitor.log" && [ "$m" -ge 70 ]
check "zenith-monitor open on its overview: idle $m% of the ticks (at least 70)" $?
c=$(grep -ao 'zenith-monitor: cpu [0-9]*%' "$OUT/it-monitor.log" | tail -1 | grep -o '[0-9]*')
[ -n "$c" ] && [ "$m" -ge 0 ] && [ $((c + m)) -ge 80 ] && [ $((c + m)) -le 120 ]
check "the monitor's own figure agrees with the kernel's idle count: it said ${c:-nothing}% busy last, the count $((100 - m))%" $?
exit $((1 - pass))
