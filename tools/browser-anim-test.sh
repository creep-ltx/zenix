#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# A canvas animation with sound in zenith-web-js (DESIGN D118, docs/d118-cracktro.md): the sound must never stop for
# the pictures, and the pictures must keep coming. FS-UAE, an A1200 with a 68020 and 8 MB fast + 16 MB Zorro III
# (fast mode, as tools/browser-test.sh), the page tools/tests/browser/animaudio.html with BUSY set (frames made of what
# a cracktro's scripts do: small arrays and destructuring, Math.round/min/max, a for-of; each also spinning BUSY ms of
# script, default 2500: longer than sndd's two halves of 800 ms, so only the ring fed from the scripts' interrupt
# keeps the sound going under it; its sound a ready table copied into a ScriptProcessorNode) shown for SECS (default
# 200) seconds of the machine's time. Checked:
#   - the page's first frame drawn by this QuickJS has node's checksum (the fast paths of Zenix patch 0040 compute
#     what the language says), from the title ("sum ok");
#   - the browser never waited in snd_write ("audio: ... 0 writes waited" in every -v figure: sndd's SND_INFO
#     answers what fits, D118);
#   - the sound server's gaps (play -S's underruns) from 30 s after the start to the end, and the page's late
#     sound: a FAIL only with GAPS=1 (a machine fast enough for the page's sound and pictures: on the emulated
#     68020 the browser's Web Audio path alone needs more than half the machine at 11 kHz and a frame takes seconds,
#     so the sound breaks there and the test says how often: a NOTE; on the PiStorm the same page with 2.5 s frames
#     had none, docs/d118-cracktro.md 3);
#   - at least FLOOR (default 5) frames drawn after the start, from the title's count.
# usage: tools/browser-anim-test.sh   (ZENIX_SERIAL, ZENIX_OUT, ZENIX_FAST as the other tests; SECS, FLOOR, BUSY, GAPS)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zanim-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zanim.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B" "$OUT/zenix.hdf"' EXIT
SECS=${SECS:-200}
FLOOR=${FLOOR:-5}
BUSY=${BUSY:-2500}
rm -f "$B/zenix.hdf"
make -s -j4 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-web-js.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data; rm -rf "$D"; mkdir -p "$D"
python3 - "$SECS" "$BUSY" > "$D/s.txt" <<'EOP'
import importlib.util, sys
secs, busy = int(sys.argv[1]), int(sys.argv[2])
spec = importlib.util.spec_from_file_location("bc", "tools/browser-check.py"); bc = importlib.util.module_from_spec(spec)
sys.argv = ["browser-check.py"]; spec.loader.exec_module(bc)
s = ["session", "sleep 1500", "run /bin/zenith-web-js -v file:///root/zw/animaudio.html", "sleep 3000",
     "run /bin/sh /root/zw/snd1.sh", "sleep %d" % ((secs - 30) * 100), "run /bin/sh /root/zw/snd2.sh", "sleep 500"]
s += bc.ctrl("q", 2500) + ["sleep 600", "endall", "quit"]
print("\n".join(s))
EOP
printf 'date -s "2026-12-20 12:00:00"\nfree\necho setup-done\n' > "$D/setup.sh"
printf 'play -S > /home/user/snd1.txt 2>&1\n' > "$D/snd1.sh"
printf 'play -S > /home/user/snd2.txt 2>&1\n' > "$D/snd2.sh"
R=ports/netsurf/upstream/netsurf/resources
{
    echo "mkdir /root/zw"
    for f in s.txt setup.sh snd1.sh snd2.sh; do echo "rm /root/zw/$f"; echo "write $D/$f /root/zw/$f"; done
    sed "s/^var BUSY = 0;/var BUSY = $BUSY;/" tools/tests/browser/animaudio.html > "$D/animaudio.html"
    echo "rm /root/zw/animaudio.html"; echo "write $D/animaudio.html /root/zw/animaudio.html"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-web-js"; echo "write $B/zenith-web-js.zx /bin/zenith-web-js"
    echo "sif /bin/zenith-web-js mode 0100755"
    echo "mkdir /usr/share/zenith-web"
    for f in default.css adblock.css quirks.css internal.css welcome.html credits.html licence.html; do
        echo "rm /usr/share/zenith-web/$f"; echo "write $R/$f /usr/share/zenith-web/$f"
        echo "sif /usr/share/zenith-web/$f mode 0100644"
    done
    echo "rm /usr/share/zenith-web/Messages"; echo "write ports/netsurf/gen/Messages /usr/share/zenith-web/Messages"
    echo "sif /usr/share/zenith-web/Messages mode 0100644"
} > "$OUT/debugfs.cmd"
cp "$B/zenix.hdf" "$OUT/zenix.hdf"
debugfs -w -f "$OUT/debugfs.cmd" "$OUT/zenix.hdf" >"$OUT/debugfs.log" 2>&1
python3 - "$SECS" > "$OUT/script.txt" <<'EOP'
import importlib.util, sys
secs = int(sys.argv[1])
spec = importlib.util.spec_from_file_location("bc", "tools/browser-check.py"); bc = importlib.util.module_from_spec(spec)
sys.argv = ["browser-check.py"]; spec.loader.exec_module(bc)
s = ["wait zenix:/# 150", "sleep 2"] + bc.send("sh /root/zw/setup.sh") + ["wait setup-done 120"]
s += bc.send("ZWEB_ANIMLOG=1 /bin/ztgallery -fb %dx%dx4 -s /root/zw/s.txt" % (bc.W, bc.H)) + ["wait zenith: leaving %d" % (secs * 3 + 2000), "sleep 8"]
s += ["shot end"]
print("\n".join(s))
EOP
SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384"
ZENIX_FSUAE_SET="$SET" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/za.fs-uae" || exit 1
sed -i "s|^hard_drive_0 = .*|hard_drive_0 = $OUT/zenix.hdf|" "$OUT/za.fs-uae"
ZOOMOUT=0 SHOT_LIMIT=$((SECS * 3 + 2200)) timeout -k 20 $((SECS * 3 + 2400)) python3 tools/shot.py "$OUT/za.fs-uae" \
    "$OUT/script.txt" "$OUT/za" >"$OUT/shot.log" 2>&1
L=$OUT/za-serial-all.txt; tr -d '\r' < "$OUT/za.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
for f in snd1 snd2; do debugfs -R "dump /home/user/$f.txt $OUT/$f.txt" "$OUT/zenix.hdf" >/dev/null 2>&1; done
fail=0
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2"; fail=1; fi; }
grep -a -E 'zenith-web-js: (audio|title)' "$L" | sed 's/^/  /' | tail -12
title=$(grep -a 'zenith-web-js: title animaudio' "$L" | tail -1)
case "$title" in *"sum ok"*) r=0 ;; *) r=1 ;; esac
check $r "the first frame's checksum is node's (${title#*title })"
frames=$(echo "$title" | sed -n 's/.*frames \([0-9]*\).*/\1/p')
[ "${frames:-0}" -ge "$FLOOR" ]; check $? "at least $FLOOR frames drawn (${frames:-0} in about $SECS s, an emulated 68020)"
u1=$(sed -n 's/.* \([0-9]*\) underrun(s).*/\1/p' "$OUT/snd1.txt" 2>/dev/null)
u2=$(sed -n 's/.* \([0-9]*\) underrun(s).*/\1/p' "$OUT/snd2.txt" 2>/dev/null)
note() { if [ "$1" = 0 ]; then echo "PASS $2"; elif [ -n "$GAPS" ]; then echo "FAIL $2"; fail=1; else echo "NOTE (not held, GAPS=1 holds it) $2"; fi; }
[ -n "$u1" ] && [ -n "$u2" ] && [ "$u1" = "$u2" ]
note $? "no gap in the sound from 30 s on (sndd's underruns ${u1:-?} then ${u2:-?})"
waits=$(grep -a -o '[0-9]* writes waited' "$L" | awk '{ s += $1; n++ } END { print n + 0, s + 0 }')
[ "${waits%% *}" -ge 1 ] && [ "${waits##* }" = 0 ]
check $? "the browser never waited for sndd (${waits%% *} figures, ${waits##* } writes held over 80 ms)"
late=$(awk '/zenith-web-js: audio: a stream/ { on = 1 } on && /ztgallery: run \/bin\/sh:/ { after = 1 }
    after && /the page was late/ { n++ } END { print n + 0 }' "$L")
[ "$late" = 0 ]; note $? "the page was never late after the first 30 s ($late times)"
exit $fail
