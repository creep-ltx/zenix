#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Log out never throws away unsaved work (audit 2026-12-24, desktop-05; display/zenith/leave.c), in FS-UAE through the
# cage rig: an A1200 (68020) with 24 MB, a pretend card of 800 x 600 at 32 bits, Zenith installed as its package gives
# it. ztgallery -s starts the session, zenith-edit opens a file and text is typed into it; then, three sessions:
#  a  the Zenith menu's Log out: the editor asks ("Unsaved changes"), the session stays and lists what has not closed;
#     Return (Save) in the editor's question: the editor saves and closes and the session ends by itself; the typed
#     text is in the file on the disk
#  b  Log out, Esc in the editor's question (Cancel): the session's list stays; a click on its "Stay": nothing ends;
#     Log out again, a click on "Log out anyway": the session says which windows did not close and ends them; the
#     file on the disk is as it was
#  c  the editor with nothing typed and the calculator: Log out ends the session at once, nothing asked
#  d  twenty calculators, then Log out: every window's end is noticed though the events overflow (found on the A1200)
# Screenshots: OUT/leave-ask.png (the editor's question and the session's list), copied to ZT_SHOTS when set.
# usage: tools/leave-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-lv-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-leave.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-edit.zx" "$B/zenith-calc.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
rm -rf "$OUT/data"; mkdir -p "$OUT/data"
D=$OUT/data
printf 'first line\n' > "$D/a.txt"; cp "$D/a.txt" "$D/b.txt"; cp "$D/a.txt" "$D/c.txt"
# raw keys: Return 0x44, Esc 0x45, Up 0x4C, Space 0x40; the left Amiga key 0x66 held around a key
T() { python3 tools/keycodes.py -c 8 "$1" | while read -r l; do echo "raw $l"; echo "sleep 40"; done; }
LOGOUT='key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\n'
{
    printf 'session\nsleep 1500\nrun /bin/zenith-edit -v -n /root/lv/a.txt\nsleep 4000\n'
    T 'kept by the test'
    printf 'sleep 300\n'"$LOGOUT"'sleep 4000\nmoveto 400 590\nsleep 300\ndump /root/lv/ask.raw\n'
    printf 'key 0x44\nsleep 3000\nquit\n'       # Return: the question's Save
} > "$D/sa.txt"
{
    printf 'session\nsleep 1500\nrun /bin/zenith-edit -v -n /root/lv/b.txt\nsleep 4000\n'
    T 'lost by the test'
    printf 'sleep 300\n'"$LOGOUT"'sleep 4000\n'
    printf 'key 0x45\nsleep 1000\n'             # Esc: the question's Cancel
    printf 'moveto @STAY@\nsleep 200\ndump /root/lv/stay0.raw\nleft 1\nsleep 50\nleft 0\nsleep 2500\ndump /root/lv/stay1.raw\n'
    printf "$LOGOUT"'sleep 4000\nkey 0x45\nsleep 1000\n'
    printf 'moveto @ANYWAY@\nsleep 200\nleft 1\nsleep 50\nleft 0\nsleep 3000\nquit\n'
} > "$D/sb.txt"
{
    printf 'session\nsleep 1500\nrun /bin/zenith-edit -v -n /root/lv/c.txt\nsleep 3000\nrun /bin/zenith-calc\nsleep 4000\n'
    printf "$LOGOUT"'sleep 3000\nquit\n'
} > "$D/sc.txt"
{
    printf 'session\nsleep 1500\n'
    for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do printf 'run /bin/zenith-calc\nsleep 500\n'; done
    printf 'sleep 800\norder\n'"$LOGOUT"'sleep 6000\nquit\n'
} > "$D/sd.txt"
# the list's buttons (800 x 600, Daylight): OUT/leave-ask.png shows them
sed -i -e "s/@STAY@/${LV_STAY:-630 168}/" -e "s/@ANYWAY@/${LV_ANYWAY:-710 168}/" "$D/sb.txt"
{
    echo "mkdir /root/lv"
    for f in "$D"/*; do echo "write $f /root/lv/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
cat >"$OUT/lv-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send echo lv-go-a-$((40+2))\r
wait lv-go-a-42 60
send ztgallery -fb 800x600x4 -s /root/lv/sa.txt\r
wait zenith: leaving 600
sleep 8
send sync; echo lv-a-$((40+2))\r
wait lv-a-42 60
send echo lv-go-b-$((40+2))\r
wait lv-go-b-42 60
send ztgallery -fb 800x600x4 -s /root/lv/sb.txt\r
wait zenith: leaving 600
sleep 8
send sync; echo lv-b-$((40+2))\r
wait lv-b-42 60
send echo lv-go-c-$((40+2))\r
wait lv-go-c-42 60
send ztgallery -fb 800x600x4 -s /root/lv/sc.txt\r
wait zenith: leaving 600
sleep 8
send ps; sync; echo lv-c-$((40+2))\r
wait lv-c-42 60
send echo lv-go-d-$((40+2))\r
wait lv-go-d-42 60
send ztgallery -fb 800x600x4 -s /root/lv/sd.txt\r
wait zenith: leaving 900
sleep 8
send ps; sync; echo lv-d-$((40+2))\r
wait lv-d-42 60
shot end
EOS
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/lv.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=2400 python3 tools/shot.py "$OUT/lv.fs-uae" "$OUT/lv-script.txt" "$OUT/lv" \
    >"$OUT/shot.log" 2>&1
L=$OUT/lv-serial-all.txt; tr -d '\r' < "$OUT/lv.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
debugfs -R "dump /root/lv/ask.raw $OUT/ask.raw" "$B/zenix.hdf" >/dev/null 2>&1
for f in stay0 stay1; do
    debugfs -R "dump /root/lv/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    python3 tools/ztmodel.py png "$OUT/$f.raw" 800 600 4 "$OUT/$f.png" >/dev/null 2>&1
done
python3 tools/ztmodel.py png "$OUT/ask.raw" 800 600 4 "$OUT/leave-ask.png" >/dev/null 2>&1
for f in a b c; do debugfs -R "dump /root/lv/$f.txt $OUT/$f-after.txt" "$B/zenix.hdf" >/dev/null 2>&1; done
grep -a 'zenith: \(logging\|staying\|log out\|leaving\)\|zenith-edit: \(asked\|saved\)' "$L" | sed 's/^/  /' | head -40
part() { awk -v a="$1" -v b="$2" '$0 ~ a { on = 1 } on { print } $0 ~ b { on = 0 }' "$L"; }
part '^lv-go-a-42' '^lv-a-42' > "$OUT/pa.txt"; part '^lv-go-b-42' '^lv-b-42' > "$OUT/pb.txt"; part '^lv-go-c-42' '^lv-c-42' > "$OUT/pc.txt"
grep -aq 'zenith-edit: asked' "$OUT/pa.txt" && grep -aq 'zenith: logging out: [0-9]* windows have not closed' "$OUT/pa.txt"
check "a: Log out with unsaved text: the editor asks, the session waits and lists what has not closed" $?
grep -q 'kept by the test' "$OUT/a-after.txt" && grep -aq 'zenith: leaving' "$OUT/pa.txt" && ! grep -aq 'log out anyway' "$OUT/pa.txt"
check "a: Save in the editor's question: the text is on the disk and the session ended by itself" $?
[ -s "$OUT/leave-ask.png" ]; check "a: the screenshot of the question and the list (leave-ask.png)" $?
grep -aq 'zenith: staying: [1-9]' "$OUT/pb.txt"; check "b: Stay: the session goes on, nothing ended" $?
n1=$(grep -an 'zenith: staying' "$OUT/pb.txt" | head -1 | cut -d: -f1); n2=$(grep -an 'zenith: log out anyway: [1-9]' "$OUT/pb.txt" | head -1 | cut -d: -f1)
n3=$(grep -an 'zenith: leaving' "$OUT/pb.txt" | head -1 | cut -d: -f1)
[ -n "$n1" ] && [ -n "$n2" ] && [ -n "$n3" ] && [ "$n1" -lt "$n2" ] && [ "$n2" -lt "$n3" ]
check "b: Log out anyway: said, then the session ended" $?
cmp -s "$D/b.txt" "$OUT/b-after.txt"; check "b: the file not saved is as it was" $?
grep -aq 'zenith: leaving' "$OUT/pc.txt" && ! grep -aq 'have not closed\|zenith-edit: asked' "$OUT/pc.txt"
check "c: nothing unsaved: Log out ends the session at once, nothing asked" $?
! part 'echo lv-c-' '^lv-c-42' | grep -aq 'zenith-edit\|zenith-calc'; check "c: no program of the sessions is left running" $?
part '^lv-go-d-42' '^lv-d-42' > "$OUT/pd.txt"
nd=$(grep -a '^ztgallery: order ' "$OUT/pd.txt" | head -1 | grep -o 'Calculator' | wc -l)
[ "$nd" -ge 20 ] && grep -aq 'zenith: leaving' "$OUT/pd.txt" && ! grep -aq 'have not closed' "$OUT/pd.txt" && ! grep -aq 'zenith-calc$' "$OUT/pd.txt"
check "d: twenty windows closed at once ($nd): none is remembered after it went, the session ends by itself" $?
if [ -n "$ZT_SHOTS" ]; then mkdir -p "$ZT_SHOTS"; [ -s "$OUT/leave-ask.png" ] && cp "$OUT/leave-ask.png" "$ZT_SHOTS/"; fi
exit $((1 - pass))
