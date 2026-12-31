#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ZINE from the desktop (DESIGN D88, docs/d88-zine-desktop.md 6) in FS-UAE through the cage rig: an A1200 with a 68020
# and 8 + 16 MB of fast RAM (ZINE refuses while Zenix holds more than half of it: the desktop takes over 4 MB),
# Zenith installed as its package gives it (tools/zenith-install.sh), a pretend card of 800 x 600 at 32 bits. ztgallery -s starts the session on console 1 (standard input the console, as dlogin's
# session has it) and drives Amiga Programs (zenith-amiga -v) by keys over a catalogue of three lines: a program that
# takes the whole machine (/tests/zine/zhello), a guest (/tests/zine/ghello) and a plain command. Checked:
#  - the catalogue read, each line's kind; the question asked before the hand-over (cancelled once with Esc, then
#    answered with Return), Ctrl+T on the guest asking with zine -t and its program
#  - the kernel: the display server let go (no forced switch), the filesystems synced, the machine handed over and
#    back with status 0; zine's lines (zhello's own, its end) through Amiga Programs; the desktop's pixels as before
#  - the guest started in a window, no question, ended 0
#  - a guest that changes its window's title all the time: Zenith paints nothing of its own frame over the window (two
#    dumps, only the guest's few colours in it)
#  - hardware sprites on a program's own screen in a window (d57 23.23): gsmore's yellow one shown, moved, gone;
#    a VSprite (23.24)
#  - Settings (d57 27): a stack and an assign for the guest, in the prefix's file programs
#  - Add disks... (d138 8.9): two images added, started and back
#  - zine with /dev/null as standard input (not the console) refused with the plain message
# The screenshots are kept as OUT/amiga-*.png (and copied to ZD_SHOTS when it is set).
# usage: tools/zine-desk-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zd-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zdesk.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZD_KEEP" ] || trap 'rm -rf "$B"' EXIT
pass=1
ok() { echo "PASS $1"; }
no() { echo "FAIL $1"; pass=0; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-amiga.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
cat > "$D/amiga" <<'EOF'
# the Amiga menu file (zine install's, docs/man/zine.txt): LABEL = COMMAND
Hello = zine '/tests/zine/zhello'
Guest hello = zine -g '/tests/zine/ghello'
Say hi = echo hi
EOF
printf '#!/bin/sh\n/bin/zine /tests/zine/zhello < /dev/null > /root/zx/nocon.txt 2>&1\necho status $? >> /root/zx/nocon.txt\n' > "$D/r-nocon.sh"
# (the guest itself is killed when the third dump begins, which only says that the two before it are on the disk: the
# log out waits for its window)
cat > "$D/r-title.sh" <<'EOF'
#!/bin/sh
ZINE_GDEBUG=1 /bin/zine -g /tests/zine/gplay hang > /root/zx/title.txt 2>&1 &
until [ -s /root/zx/title3.raw ]; do sleep 1; done
kill -9 $(ps | awk '/guest/ { print $1 }')
EOF
printf '#!/bin/sh\nZINE_GDEBUG=1 /bin/zine -w /tests/zine/gsmore > /root/zx/spr.txt 2>&1\n' > "$D/r-spr.sh"
# (d57 24) gneed asks for nosuch.library and closes at once: its window, a wrong file, then the right one (a library of
# ours under that name), the program again; its error output is no terminal, as when the desktop starts it
cat > "$D/r-need.sh" <<'EOF'
#!/bin/sh
/bin/zine -w /tests/zine/gneed < /dev/null > /root/zx/need.txt 2>&1
echo status $? >> /root/zx/need.txt
/bin/zine list >> /root/zx/need.txt
/bin/zine uninstall added >> /root/zx/need.txt
ls /.zine/default/SYS/Libs/nosuch.library >> /root/zx/need.txt 2>&1
/bin/zine -w /tests/zine/gneed /tests/zine/gold13 < /dev/null > /root/zx/need-as.txt 2>&1
echo status $? >> /root/zx/need-as.txt
/bin/zine assign >> /root/zx/need-as.txt
cd /tests/zine
for f in "gold13" "gold13 gold13"; do
    /bin/zine -w /tests/zine/gneed gold13 $f < /dev/null 2>&1
done > /root/zx/need-old.txt
echo done > /root/zx/need-done
EOF
# (docs/d138-adf.md 8.9) two disks of one game: the second is opened, the first found beside it
mkdir -p "$D/k1/S" "$D/k2"; echo 'Echo "saga: the first disk"
Type Saga2:page
zhello' > "$D/k1/S/startup-sequence"; echo 'saga: page two' > "$D/k2/page"; cp "$B/zinetests/zhello" "$D/k1/"
python3 tools/mkdosadf.py "$D/Saga-Disk1.adf" Saga1 "$D/k1" && python3 tools/mkdosadf.py "$D/Saga-Disk2.adf" Saga2 "$D/k2" ||
    { echo "FAIL the disks could not be made"; exit 1; }
cat > "$D/r-disks.sh" <<'EOF'
#!/bin/sh
/bin/zenith-amiga -v /root/zx/Saga-Disk2.adf
echo done > /root/zx/disks-done
EOF
# ztgallery's script: the launcher listed, the question cancelled and answered, the guest, Ctrl+T on it, the refusal
cat > "$D/s.txt" <<'EOF'
session
sleep 1500
run /bin/zenith-amiga -v
sleep 4000
moveto 790 590
dump /root/zx/amiga-list.raw
key 0x4D
key 0x21 0x63
waitwin 30 Guest
moveto 262 178
left 1
left 0
type 100\n
type 65536
moveto 323 278
left 1
left 0
type Mine
moveto 494 278
left 1
left 0
waitwin 30 The
type /etc\n
key 0x44
waitwin 30 !The
waitfile 30 /.zine/default/programs 51
dump /root/zx/settings.raw
key 0x45
waitwin 30 !Guest
key 0x4C
key 0x44
sleep 2000
dump /root/zx/amiga-ask.raw
key 0x45
sleep 1000
key 0x44
sleep 2000
key 0x44
sleep 9000
dump /root/zx/amiga-back.raw
key 0x4D
sleep 300
key 0x14 0x63
sleep 1500
key 0x45
sleep 800
key 0x44
sleep 6000
run /bin/sh /root/zx/r-nocon.sh
sleep 3000
key 0x45
sleep 800
run /bin/sh /root/zx/r-spr.sh
waitpixel 120 470 280 000000 2
key 0x21
waitpixel 30 470 280 FFFF00 2
dump /root/zx/spr1.raw
key 0x21
waitpixel 30 470 360 FFFF00 2
dump /root/zx/spr2.raw
key 0x21
waitpixel 30 470 360 000000 2
dump /root/zx/spr3.raw
key 0x34
waitpixel 30 470 440 00FFFF 2
key 0x34
waitpixel 30 470 440 000000 2
key 0x10
run /bin/sh /root/zx/r-title.sh
waitpixel 120 200 80 778899 2
dump /root/zx/title1.raw
dump /root/zx/title2.raw
dump /root/zx/title3.raw
waitwin 30 !gplay
run /bin/sh /root/zx/r-need.sh
waitwin 60 ZINE
dump /root/zx/need1.raw
key 0x44
waitwin 30 Choose
type /other.library\n
waitwin 30 !Choose
dump /root/zx/need2.raw
key 0x44
waitwin 30 Choose
type /nosuch.library\n
waitwin 60 !ZINE
waitwin 60 ZINE
dump /root/zx/need3.raw
key 0x44
waitwin 30 The
dump /root/zx/need4.raw
type /etc\n
key 0x44
waitwin 60 !ZINE
waitwin 60 ZINE
dump /root/zx/need5.raw
key 0x45
waitwin 30 !ZINE
waitwin 60 ZINE
dump /root/zx/need6.raw
key 0x45
waitfile 60 /root/zx/need-done 1
run /bin/sh /root/zx/r-disks.sh
waitwin 60 Add
dump /root/zx/disks.raw
key 0x44
waitwin 120 !Add
dump /root/zx/disks2.raw
key 0x44
waitpixel 60 408 192 3875DF 2
dump /root/zx/disks3.raw
key 0x44
waitpixel 60 408 192 1E2329 2
key 0x45
waitfile 120 /root/zx/disks-done 1
key 0x40 0x66
sleep 100
key 0x4C
key 0x44
sleep 600
quit
EOF
while IFS= read -r l; do                # "type TEXT": its raw keys
    case $l in "type "*) python3 tools/keycodes.py -c 8 "${l#type }" | while read -r k; do echo "raw $k"; echo "sleep 40"; done ;;
    *) printf '%s\n' "$l" ;; esac
done < "$D/s.txt" > "$D/s2.txt" && mv "$D/s2.txt" "$D/s.txt"
{
    echo "mkdir /root/zx"; echo "mkdir /.config"; echo "mkdir /.config/zdesk"
    echo "write $D/amiga /.config/zdesk/amiga"
    for f in s.txt r-nocon.sh r-title.sh r-spr.sh r-need.sh r-disks.sh; do echo "write $D/$f /root/zx/$f"; done
    echo "write $D/Saga-Disk1.adf /root/zx/Saga-Disk1.adf"; echo "write $D/Saga-Disk2.adf /root/zx/Saga-Disk2.adf"
    echo "write $B/zlibs/locale.library /nosuch.library"; echo "write $B/zlibs/icon.library /other.library"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
cat > "$OUT/zd-script.txt" <<'EOF'
wait zenix:/# 150
sleep 2
send mkdir -p /.config/zenith; echo theme daylight > /.config/zenith/settings\r
sleep 2
send ztgallery -fb 800x600x4 -s /root/zx/s.txt\r
wait zenith: leaving 1500
sleep 8
send sync; echo zd-end-$((40+2))\r
wait zd-end-42 60
shot end
EOF
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zd.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=1600 timeout -k 20 1700 python3 tools/shot.py "$OUT/zd.fs-uae" "$OUT/zd-script.txt" "$OUT/zd" \
    >"$OUT/shot.log" 2>&1
L=$OUT/zd-serial.txt; tr -d '\r' < "$OUT/zd.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
for f in settings amiga-list amiga-ask amiga-back title1 title2 spr1 spr2 spr3 need1 need2 need3 need4 need5 need6 disks disks2 disks3; do
    debugfs -R "dump /root/zx/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/$f.raw" ] && python3 tools/ztmodel.py png "$OUT/$f.raw" 800 600 4 "$OUT/$f.png" >/dev/null 2>&1
done
debugfs -R "dump /.zine/default/programs $OUT/programs" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /.zine/default/Work/Saga/disks $OUT/saga" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /.config/zdesk/amiga $OUT/menu" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /root/zx/title.txt $OUT/title.txt" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /root/zx/need.txt $OUT/need.txt" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /root/zx/need-as.txt $OUT/need-as.txt" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /root/zx/need-old.txt $OUT/need-old.txt" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /root/zx/spr.txt $OUT/spr.txt" "$B/zenix.hdf" >/dev/null 2>&1
debugfs -R "dump /root/zx/nocon.txt $OUT/nocon.txt" "$B/zenix.hdf" >/dev/null 2>&1
grep -a 'zenith-amiga: \|^zine: \|display: ' "$L" | sed 's/^/  /' | head -60

has() { grep -aqF -- "$1" "$L"; }
has "zenith-amiga: 3 programs (/.config/zdesk/amiga)" && ok "Amiga Programs read the catalogue (three lines)" ||
    no "the catalogue: $(grep -a 'programs (' "$L" | head -1)"
n=$(grep -acF "zenith-amiga: asked: Hand the machine to Hello? (/bin/zine /tests/zine/zhello)" "$L")
[ "$n" = 2 ] && has "zenith-amiga: cancelled Hello" && has "zenith-amiga: handed over: Hello" &&
    ok "the question before the hand-over: Esc cancelled it, Return answered it (asked $n times)" ||
    no "the question: asked $n times, $(grep -a 'cancelled\|handed over' "$L" | head -2)"
has "zenith-amiga: start Hello (the whole machine): /bin/zine /tests/zine/zhello" && ok "zine started for the whole machine" ||
    no "zine not started: $(grep -a 'zenith-amiga: start' "$L" | head -2)"
grep -aq 'did not let go of console' "$L" && no "the display server did not answer the release" ||
    ok "the display server let go of the screen when asked (no forced switch)"
has "zine: filesystems synced; handing the machine to an Amiga program" && grep -aqE '^zine: back after [0-9]+ s \(0\)' "$L" &&
    ok "the kernel handed the machine over and had it back (status 0)" ||
    no "the hand-over: $(grep -a '^zine: ' "$L" | tail -3)"
has "zenith-amiga: Hello ended, status 0: ZINE: zhello ended (return code 0)" && has "hello from an AmigaOS program" &&
    ok "zine's lines came back through Amiga Programs' pipe (zhello's own line, its end shown in the bar)" ||
    no "zhello's end: $(grep -a 'Hello ended' "$L" | head -1)"
if [ -s "$OUT/amiga-list.raw" ] && [ -s "$OUT/amiga-back.raw" ]; then
    r=$(python3 - "$OUT/amiga-list.raw" "$OUT/amiga-back.raw" <<'EOF'
import sys
a = open(sys.argv[1], "rb").read(); b = open(sys.argv[2], "rb").read()
n = min(len(a), len(b)) // 4
same = sum(1 for i in range(0, n * 4, 4) if a[i + 1:i + 4] == b[i + 1:i + 4])
print("%d %d" % (same * 100 // max(n, 1), n))
EOF
)
    pct=${r%% *}
    [ "$pct" -ge 90 ] && ok "the desktop came back as it was ($pct% of the screen's pixels as before the hand-over)" ||
        no "the desktop after the hand-over: $pct% of the pixels as before"
else
    no "the screen dumps are missing"
fi
has "zenith-amiga: start Guest hello (a window): /bin/sh -c zine -g '/tests/zine/ghello'" &&
    has "zenith-amiga: Guest hello ended, status 0" && ! has "Hand the machine to Guest hello? (/bin/sh" &&
    ok "the guest started at once in a window (no question) and ended 0" ||
    no "the guest: $(grep -a 'Guest hello' "$L" | head -3)"
has "zenith-amiga: asked: Hand the machine to Guest hello? (/bin/zine -t /tests/zine/ghello)" &&
    ok "Ctrl+T asks to run the guest on the whole machine (zine -t)" || no "Ctrl+T: $(grep -a 'Guest hello?' "$L" | head -1)"
r=$(python3 - "$OUT/title.txt" "$OUT"/title[12].raw 2>&1 <<'EOF'
import re, sys
from collections import Counter
m = re.search(rb"window \d+ at (\d+),(\d+) size (\d+) x (\d+)", open(sys.argv[1], "rb").read())
if not m or len(sys.argv) != 4:
    sys.exit("no window or no dumps")
x, y, w, h = map(int, m.groups())
worst = 0
for f in sys.argv[2:]:
    d = open(f, "rb").read()
    c = Counter(d[(j * 800 + i) * 4 + 1:(j * 800 + i) * 4 + 4] for j in range(y, y + h) for i in range(x, x + w))
    if len(c) < 3:
        sys.exit("the window is not on the screen")
    worst = max(worst, len(c))
print("%s: at most %d colours in it" % ("clean" if worst <= 8 else "painted over", worst))
EOF
)
case $r in clean*) ok "a guest changing its title: nothing of Zenith's frame over its window ($r)" ;;
*) no "a guest changing its title: ${r:-no answer}" ;; esac
r=$(python3 - "$OUT"/spr[123].raw 2>&1 <<'EOF'
import sys
got = []
for f in sys.argv[1:]:
    d = open(f, "rb").read()
    p = [(i // 4 % 800, i // 4 // 800) for i in range(0, len(d) - 3, 4) if d[i + 1:i + 4] == b"\xff\xff\x00"]
    got.append((min(p)[0], min(y for _, y in p), max(p)[0] + 1, max(y for _, y in p) + 1, len(p)) if p else None)
if len(got) != 3 or not got[0] or not got[1] or got[2]:
    sys.exit("yellow at %s" % got)
a, b = got[:2]
w, h = a[2] - a[0], a[3] - a[1]
full = a[4] == w * h and b[4] == a[4]
print("%s: %d x %d at %d,%d, then %d,%d" % ("shown" if full and h >= 20 and w >= 16 and b[0] == a[0] and b[1] - a[1] == 2 * h
      else "wrong", w, h, a[0], a[1], b[0], b[1]))
EOF
)
case $r in shown*) ok "a hardware sprite over a program's screen in a window, moved, gone when freed ($r)" ;;
*) no "a hardware sprite in a window: ${r:-no answer}" ;; esac
has "waitpixel 470 440 00ffff: shown" && has "waitpixel 470 440 000000: shown" &&
    ok "a VSprite (zgels.library) in its own colour there, gone when it is off the list" ||
    no "a VSprite: $(grep -a 'waitpixel 470 440' "$L" | head -2)"
grep -q "zine: not allowed here (only at the Amiga's own console, or from the desktop's Amiga Programs)" "$OUT/nocon.txt" &&
    grep -q 'status 1' "$OUT/nocon.txt" && ok "zine without the console as standard input is refused, status 1" ||
    no "the refusal: $(cat "$OUT/nocon.txt" 2>/dev/null | head -2)"
tr -d '\r' < "$OUT/need.txt" > "$OUT/need-t.txt" 2>/dev/null
if [ "$(cat "$OUT/need-t.txt")" = "zine: gneed: closed without a window; not found: nosuch.library (if you have it: zine add FILE)
zine: nosuch.library: added, gneed started again
status 0
added
    nosuch.library
added: uninstalled (1 files removed)
ls: /.zine/default/SYS/Libs/nosuch.library: not found" ]; then
    ok "a missing library asked for in a window, a wrong file refused, the right one kept, the program started again"
else no "the missing file's window: $(cat "$OUT/need-t.txt" | head -8)"; fi
if [ "$(tr -d '\r' < "$OUT/need-old.txt")" = "zine: gneed: closed without a window; not found: iffparse.library 99 (if you have it: zine add FILE)
zine: gneed: closed its window at once; not found: nosuch.library (if you have it: zine add FILE)" ]; then
    ok "asked too when the library there is too old, and when the program opened a window and gave up"
else no "too old, a window first: $(cat "$OUT/need-old.txt" | head -4)"; fi
if [ "$(tr -d '\r' < "$OUT/need-as.txt")" = "zine: gneed: closed without a window; not found: the volume or assign NoAssign: (zine assign NoAssign: FOLDER makes it)
zine: NoAssign: kept, gneed started again
status 0
NoAssign: /etc" ]; then
    ok "a missing assign asked for in a window, its folder kept, the program started again"
else no "the missing assign's window: $(head -8 "$OUT/need-as.txt")"; fi
[ "$(cat "$OUT/programs" 2>/dev/null)" = "[/tests/zine/ghello]
stack 65536
assign Mine: /etc" ] && ok "Settings: a stack too small refused, one taken when its field is left, an assign added" ||
    no "Settings: $(head -4 "$OUT/programs" 2>/dev/null)"
[ "$(grep '^disk' "$OUT/saga" 2>/dev/null)" = "disk 1 files Saga1
disk 2 files Saga2" ] && grep -q "^Saga = zine -t .*/Work/Saga" "$OUT/menu" && has "zenith-amiga: added Saga" &&
    ok "Add disks: one opened, the other found, in their order, named and installed" ||
    no "Add disks: $(cat "$OUT/saga" "$OUT/menu" 2>/dev/null | tail -4)"
has "zenith-amiga: handed over: Saga" && has "saga: the first disk" && has "saga: page two" && has "zenith-amiga: Saga ended, status 0" &&
    ok "the set started from its line, both disks there, and back" || no "the set: $(grep -a 'Saga\|saga' "$L" | tail -5)"
if [ -n "$ZD_SHOTS" ]; then mkdir -p "$ZD_SHOTS" && cp "$OUT"/amiga-*.png "$OUT"/settings.png "$OUT"/need*.png "$ZD_SHOTS/" 2>/dev/null; fi
exit $((1 - pass))
