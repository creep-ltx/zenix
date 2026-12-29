#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-edit, Zenith's text editor (DESIGN D70 stage 13, docs/d70-zenith.md 30), in FS-UAE through the cage rig: an
# A1200 (68020) with 24 MB of fast RAM (Zenith's minimum is 16, D70 12), a pretend card of 800 x 600 at 32 bits, Zenith installed as its package gives
# it (tools/zenith-install.sh: the editor and its syntax files). ztgallery -s starts the session and drives the editor
# by keys (text typed through tools/keycodes.py):
#  - a C file opened: its colours (the theme's keyword, comment and string colours on the screen), in Daylight,
#    Heritage and Undercity (the session reads its settings again), screenshots
#  - typed text, undone and redone; an incremental find; find and replace; go to line; saved: the file on the disk
#    compared byte for byte
#  - one cursor move: the pixels pushed (DPY_STAT bit 3) only the two rows'
#  - a 2 MB file opened (the time said, an emulator's figure) and paged through
#  - a line of 2,977 bytes: the window drawn whole, at the line's start and scrolled to its end
#  - Build and Run: a C file with an error built by tcc, F8 to the error's line, the line taken out, built again,
#    run: its output in the pane
# usage: tools/zedit-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests; ZT_SHOTS a folder for the PNGs)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-ze-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zedit.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-edit.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
rm -rf "$OUT/data"; mkdir -p "$OUT/data"
D=$OUT/data
cat > "$D/demo.c" <<'EOF'
/* A demo for zenith-edit: hello world */
#include <stdio.h>

int main(void)
{
    const char *who = "world";
    for (int i = 0; i < 3; i++)
        printf("hello, %s %d\n", who, i);   // world again
    return 0;
}
EOF
cat > "$D/hello.c" <<'EOF'
#include <stdio.h>

int main(void)
{
    int x = 1 +;
    printf("hello from zenith-edit\n");
    return 0;
}
EOF
python3 - "$D/big.txt" <<'EOF'
import sys
with open(sys.argv[1], "w") as f:
    i = 0
    while f.tell() < 2 * 1024 * 1024:
        f.write("line %06d: the quick brown fox jumps over the lazy dog, again and again\n" % i)
        i += 1
EOF
python3 -c 'print("<p>" + "lorem ipsum dolor sit amet " * 110 + "</p>", end="")' > "$D/long.txt"   # one 2,977-byte line
printf '#!/bin/sh\nmkdir -p /.config/zenith\necho theme %s > /.config/zenith/settings\npkill -HUP -x zenith\n' heritage > "$D/t-her.sh"
printf '#!/bin/sh\nmkdir -p /.config/zenith\necho theme %s > /.config/zenith/settings\npkill -HUP -x zenith\n' undercity > "$D/t-und.sh"
# raw keys: arrows Up 0x4C Down 0x4D Right 0x4E Left 0x4F, Return 0x44, Esc 0x45, Tab 0x42, BS 0x41; F3 0x52, F5 0x54,
# F7 0x56, F8 0x57; qualifiers: Shift 0x60, Alt 0x64, Ctrl 0x63. Letters: s 0x21, z 0x31, y 0x15, r 0x13, f 0x23,
# g 0x24 (the Swedish keymap)
K() { printf 'key %s %s\nsleep %s\n' "$1" "${3:-}" "${2:-150}"; }
T() { python3 tools/keycodes.py -c 8 "$1" | while read -r l; do echo "raw $l"; echo "sleep 40"; done; }
if [ -n "$ZE_SCRIPT" ]; then cp "$ZE_SCRIPT" "$D/s1.txt"; else
{
    printf 'session\nsleep 1500\nrun /bin/zenith-edit -v -n /root/ze/demo.c\nsleep 4000\n'
    printf 'moveto 790 590\nsleep 300\ndump /root/ze/day.raw\n'
    K 0x4D 300 0x63                             # Ctrl-Down: the end of the file
    T '// typed by the test'; T $'\n'
    printf 'sleep 300\n'
    K 0x31 400 0x63                             # Ctrl-Z: undone
    K 0x15 400 0x63                             # Ctrl-Y: redone
    K 0x23 300 0x63                             # Ctrl-F: find, typed "main" (incremental)
    T 'main'
    printf 'sleep 300\n'
    K 0x45 300                                  # Esc: the bar closed
    K 0x13 300 0x63                             # Ctrl-R: find and replace world by Zenix
    T 'world'; K 0x42 200; T 'Zenix'
    K 0x44 300; K 0x44 300; K 0x44 300; K 0x44 300; K 0x44 300
    K 0x45 300
    K 0x24 300 0x63; T '3'; K 0x44 300           # Ctrl-G 3: go to line 3
    K 0x21 600 0x63                             # Ctrl-S: saved
    printf 'stat start\n'
    K 0x4D 40                                   # one cursor move (a row down): what is pushed (before a blink)
    printf 'stat move\n'
    printf 'arm\nrun /bin/sh /root/ze/t-her.sh\nawait\nsleep 1500\nmoveto 790 590\nsleep 300\ndump /root/ze/her.raw\n'
    printf 'arm\nrun /bin/sh /root/ze/t-und.sh\nawait\nsleep 1500\nmoveto 790 590\nsleep 300\ndump /root/ze/und.raw\n'
    K 0x10 300 0x63                             # Ctrl-Q: closed
    # the large file
    printf 'run /bin/zenith-edit -v -n /root/ze/big.txt\nsleep 5000\n'
    K 0x4D 1000 0x64; K 0x4D 1000 0x64; K 0x4D 1000 0x63
    printf 'sleep 2000\nmoveto 790 590\nsleep 300\ndump /root/ze/big.raw\n'
    printf 'moveto 400 300\nwheel -2\nsleep 300\nwheel 1\nsleep 300\n'       # (D135)
    K 0x10 300 0x63
    # a line far wider than the window (found on the PiStorm 2026-12-22: its text past the server's range made the
    # server refuse the rest of the batch, and the window below the line stayed undrawn)
    printf 'run /bin/zenith-edit -v -n /root/ze/long.txt\nsleep 4000\nmoveto 790 590\nsleep 300\ndump /root/ze/long.raw\n'
    K 0x4E 1000 0x64                            # Alt-Right: the line's end (scrolled sideways)
    printf 'moveto 790 590\nsleep 300\ndump /root/ze/longend.raw\n'
    K 0x10 300 0x63
    # Build and Run
    printf 'run /bin/zenith-edit -v -n /root/ze/hello.c\nsleep 4000\n'
    K 0x56 2500                                 # F7: build (an error)
    K 0x57 600                                  # F8: to the error's line
    printf 'moveto 790 590\nsleep 300\ndump /root/ze/err.raw\n'
    K 0x4D 300 0x60; K 0x41 300                 # Shift-Down, BS: the line taken out
    K 0x56 2500                                 # F7: built
    K 0x54 1500                                 # F5: run
    printf 'moveto 790 590\nsleep 300\ndump /root/ze/run.raw\n'
    K 0x10 300 0x63
    printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n'
} > "$D/s1.txt"
fi
{
    echo "mkdir /root/ze"
    for f in "$D"/*; do echo "write $f /root/ze/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
cat >"$OUT/ze-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send ztgallery -fb 800x600x4 -s /root/ze/s1.txt\r
wait zenith: leaving 6000
sleep 8
send sync; echo ze-a-$((40+2))\r
wait ze-a-42 60
shot end
EOS
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/ze.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/ze.fs-uae" "$OUT/ze-script.txt" "$OUT/ze" \
    >"$OUT/shot.log" 2>&1
L=$OUT/ze-serial-all.txt; tr -d '\r' < "$OUT/ze.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
for f in day her und big long longend err run; do
    debugfs -R "dump /root/ze/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    python3 tools/ztmodel.py png "$OUT/$f.raw" 800 600 4 "$OUT/$f.png" >/dev/null 2>&1
done
debugfs -R "dump /root/ze/demo.c $OUT/demo-saved.c" "$B/zenix.hdf" >/dev/null 2>&1
grep -a 'zenith-edit: \|ztgallery: bench' "$L" | sed 's/^/  /' | head -80
python3 tools/zedit-check.py "$OUT" "$L"
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in day:daylight-c her:heritage-c und:undercity-c big:undercity-2mb err:undercity-error run:undercity-build-run; do
        [ -s "$OUT/${f%%:*}.png" ] && cp "$OUT/${f%%:*}.png" "$ZT_SHOTS/edit-${f#*:}.png"
    done
fi
exit $r
