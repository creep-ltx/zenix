#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The display server's pixel paths timed (dpy-speed, docs/dpy-speed.md) in FS-UAE through the cage rig: an A1200
# (68EC020) with 8 MB of fast RAM. zenproof's pbench draws each operation 10 times, each in its own batch and so its
# own push, and says pixels a second; bench times its lines of text:
#   32:     displayd-zenith on a pretend card of 800 x 600 at 32 bits (A8R8G8B8, in fast RAM, dpytest -fb's way)
#   16:     the same at 16 bits (R5G6B5: the push converts each pixel)
#   card:   displayd-zenith on an emulated Picasso II+ (Zenix's own driver) at 800 x 600 x 16: the push crosses Zorro II
#   planar: the base displayd on the chipset's screen (bitplanes in chip RAM: fills and copies by the blitter)
# Every figure is an emulator's (FS-UAE's cycle-exact 68EC020), never a hardware claim. The test checks that every
# timing ran; the pictures' correctness is zenith-test's, dpy-test's and zdesk-test's.
# usage: tools/dpyspeed-test.sh [32] [16] [card] [planar]   (ZENIX_SERIAL, ZENIX_OUT as the other tests;
#        DPY_PROF=1: displayd-zenith built with UDIAG=-DZT_PROFILE, its profile said at each pbench step)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-dpyspeed-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-dpyspeed.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B" "$B.p"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
[ $# = 0 ] && set -- 32 16 card planar
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/zenproof.zx" \
    >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
if [ -n "$DPY_PROF" ]; then
    tools/seed-make.sh -s BUILD="$B.p" UDIAG=-DZT_PROFILE "$B.p/displayd-zenith.zx" >"$OUT/buildp.log" 2>&1 ||
        { echo "FAIL the profile build"; exit 1; }
    cp "$B.p/displayd-zenith.zx" "$B/displayd-zenith.zx"
fi
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
printf 'caps\npbench 10\nbench 10\n' >"$OUT/pb.txt"
{
    echo "mkdir /root/zp"; echo "write $OUT/pb.txt /root/zp/pb.txt"
    echo "rm /bin/zenproof"; echo "write $B/zenproof.zx /bin/zenproof"; echo "sif /bin/zenproof mode 0100755"
} | debugfs -w -f - "$B/zenix.hdf" >/dev/null 2>&1
CARD="graphics_card=picasso-ii+;graphics_card_memory=2048;window_width=800;window_height=600;zoom=auto"

run() {         # run NAME COUNT FSUAE-SETTINGS SCRIPT-LINES...: one boot, the serial log cleaned into $OUT/NAME.txt; at
    local n=$1 want=$2 set=$3; shift 3        # least COUNT pixel timings wanted
    { echo "wait zenix:/# 150"; echo "sleep 2"; for l in "$@"; do echo "$l"; done
      echo "send sync; echo dp-end-\$((40+2))\\r"; echo "wait dp-end-42 120"; echo "shot end"; } >"$OUT/$n-script.txt"
    ZENIX_FSUAE_SET="$set" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/$n.fs-uae" ||
        exit 1
    ZOOMOUT=0 SHOT_LIMIT=1800 timeout -k 20 3000 python3 tools/shot.py "$OUT/$n.fs-uae" "$OUT/$n-script.txt" "$OUT/$n" \
        >"$OUT/$n-shot.log" 2>&1
    tr -d '\r' < "$OUT/$n.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$OUT/$n.txt"
    grep -a 'zenproof: p\?bench \|displayd: prof' "$OUT/$n.txt" | sed "s/^.*\(zenproof\|displayd\): /  $n: /"
    local k
    k=$(grep -ac 'zenproof: pbench .* kpixels/s' "$OUT/$n.txt")
    [ "$k" -ge "$want" ]
    check "$n: the pixel timings ran ($k of them; an emulator's figures)" $?
}
for p in "$@"; do
    case $p in
    32|16) b=$([ $p = 32 ] && echo 4 || echo 2)
        run $p 5 "fast_memory=8192" "send zenproof -fb 800x600x$b /root/zp/pb.txt\\r" "wait zenproof: end 1500" ;;
    card) run card 5 "$CARD;fast_memory=4096" "send screenprefs -s -y desktop-card 800x600x16\\r" "sleep 2" \
        "send zenproof /root/zp/pb.txt\\r" "wait zenproof: end 1500" ;;
    planar) run planar 2 "fast_memory=8192" \
        "send svctest reg display -5 /sbin/displayd; zenproof /root/zp/pb.txt\\r" "wait zenproof: end 1500" ;;
    *) echo "dpyspeed-test: unknown part $p"; exit 2 ;;
    esac
done
exit $((1 - pass))
