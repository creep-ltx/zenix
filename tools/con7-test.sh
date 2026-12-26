#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The consoles in 7 x 7 cells (DESIGN D133: console-font microknight7) in FS-UAE. `termtest cells` compares every
# character on the screen with the font file, through the console's grid and the display's own pixels:
#   pal   the A1200 with fast RAM: changed to the font while it runs (screenprefs), then text scrolled, coloured, on 2,
#         4, 8 and 16 colours; a program's 8 x 8 font (80 columns) and back; a switch to another console and back; back
#         to zenix-8x8 (80 x 32)
#   chip  the stock A1200, 2 MB of chip RAM only: the font from /etc/screen at the boot, at once
#   lace  NTSC interlaced from /etc/screen: 91 x 56
#   shot  through the cage rig: the picture on the screen is the kernel's (CON_LINE), pixel by pixel, after 2,000
#         lines, and the 4 lines under the last row are black
# usage: tools/con7-test.sh [pal|chip|lace|shot ...]   (default all)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-con7-serial}
BD=${ZENIX_BUILD:-build}
OUT=${ZENIX_OUT:-$(mktemp -d /tmp/zenix-con7.XXXXXX)}; mkdir -p "$OUT"
RUNS=${*:-pal chip lace shot}
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
put() {     # IMAGE FILE PATH: root's
    debugfs -w -R "rm $3" "$1" >/dev/null 2>&1; debugfs -w -R "write $2 $3" "$1" >/dev/null 2>&1
    debugfs -w -R "sif $3 uid 0" "$1" >/dev/null 2>&1; debugfs -w -R "sif $3 gid 0" "$1" >/dev/null 2>&1
}
cells() { printf '%s\n' "send termtest cells microknight7 $1\\r" 'wait (?m)^cells: [0-9]+ failed 120'; }
size() { printf '%s\n' "send $1; termtest size\\r" 'wait (?m)^termtest size: .*\n 60'; }
ending() { printf '%s\n' 'send echo con7-""done\r' 'wait (?m)^con7-done 30' 'stop'; }
{
    echo 'wait zenix:/# 120'
    size 'screenprefs -y console font microknight7'
    printf '%s\n' 'send clear; seq 1 300\r' 'wait (?m)^300 60'; cells
    printf '%s\n' 'send termtest scroll; echo sc""done\r' 'wait scdone 60'; cells
    for d in 2 4 8 16; do
        printf '%s\n' "send termtest depth $d; ls -la /etc; echo ls""\"\"""-$d\\r" "wait (?m)^ls-$d 60"; cells
    done
    cells pc
    printf '%s\n' 'send \x1d2' 'sleep 3' 'send \x1d1' 'sleep 2'; cells
    size 'screenprefs -y console font zenix-8x8'
    ending
} > "$OUT/pal.txt"
{
    echo 'wait zenix:/# 120'
    size 'seq 1 100; ls -la /etc'; cells; cells pc
    ending
} > "$OUT/boot.txt"
case " $RUNS " in *' pal '*|*' chip '*|*' lace '*)
    make -s BUILD="$BD" all >/dev/null 2>&1 || { echo "FAIL the build"; exit 1; }
    rm -f "$BD/zenix.hdf"; make -s BUILD="$BD" "$BD/zenix.hdf" >/dev/null 2>&1 ;;
esac
for r in $RUNS; do
    script=boot want=2 size='rows 36 columns 91' set='console-font microknight7' conf=fsuae/a1200-020-fast.fs-uae
    case $r in
    pal) script=pal want=8 set= ;;
    chip) conf=fsuae/a1200-020.fs-uae ;;
    lace) size='rows 56 columns 91' set=$'console-font microknight7\nvideo ntsc\nconsole hires-lace' ;;
    shot) continue ;;
    *) echo "unknown run $r"; exit 2 ;;
    esac
    cp "$BD/zenix.hdf" "$OUT/$r.hdf"
    if [ -n "$set" ]; then printf '%s\n' "$set" > "$OUT/$r.screen"; put "$OUT/$r.hdf" "$OUT/$r.screen" /etc/screen; fi
    sed "s#^hard_drive_0 = .*#hard_drive_0 = $OUT/$r.hdf#" "$conf" > "$OUT/$r.fs-uae"
    ZENIX_BUILD="$BD" tools/run-test.sh "$OUT/$r.fs-uae" 900 "$OUT/$script.txt" > "$OUT/$r.raw" 2>&1
    L=$OUT/$r.log; tr -d '\r' < "$OUT/$r.raw" > "$L"
    grep -a '^FAIL' "$L" | head -12
    ! grep -aqi '^FAIL\|panic:' "$L"; check "$r: no failed check, no panic" $?
    grep -aq "^termtest size: $size" "$L"; check "$r: $size" $?
    k=$(grep -ac '^cells: 0 failed' "$L"); m=$(grep -ac '^cells: 91 x [0-9]*, .* 0 wrong' "$L")
    ink=$(grep -a '^cells: 91 x ' "$L" | sed 's/.*compared, \([0-9]*\) with ink.*/\1/' | sort -n | head -1)
    [ "$k" = "$want" ] && [ "$m" = "$want" ] && [ "${ink:-0}" -gt 60 ]
    check "$r: $want screens, every character as the font has it ($k and $m; at least ${ink:-0} with ink)" $?
    grep -aq '^cells: 80 x .* 0 wrong' "$L"; check "$r: a program's 8 x 8 font on 80 columns" $?
    if [ $r = pal ]; then
        d=$(grep -ao '^cells: 91 x 36, [1-4] planes' "$L" | sort -u | wc -l)
        [ "$d" = 4 ]; check "pal: compared on 1, 2, 3 and 4 planes ($d)" $?
        [ "$(grep -a '^termtest size: ' "$L" | tail -1)" = 'termtest size: rows 32 columns 80' ]
        check "pal: zenix-8x8 again: 80 x 32" $?
    fi
    grep -aq '^con7-done' "$L"; check "$r: the script reached its end" $?
done
case " $RUNS " in *' shot '*)
    B=$OUT/build; trap 'rm -rf "$B"' EXIT
    tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" >"$OUT/build.log" 2>&1 ||
        { echo "FAIL the build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
    cat > "$OUT/shot.txt" <<'EOF'
wait zenix:/# 120
send screenprefs -y console font zenix-8x8; echo pin""ned\r
wait pinned 30
send termtest columns\r
sleep 5
shot columns
send q
sleep 2
send screenprefs -y console font microknight7; clear; seq 1 2000; ls -la /bin; termtest grab /tmp/g1.zg; echo g1""ok > /dev/ttyS0; read x; echo one""done\r
wait g1ok 300
sleep 1
shot text
sleep 1
send \r
wait onedone 60
send sync; echo all""done\r
wait alldone 60
sleep 2
EOF
    ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/shot.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=600 timeout -k 20 900 python3 tools/shot.py "$OUT/shot.fs-uae" "$OUT/shot.txt" "$OUT/shot" >/dev/null 2>&1
    python3 tools/colour-test.py columns "$OUT/shot-columns.png" > "$OUT/geom"; check "shot: the geometry from termtest columns" $?
    debugfs -R "cat /tmp/g1.zg" "$B/zenix.hdf" > "$OUT/g1.zg" 2>/dev/null
    python3 tools/colour-test.py grab "$OUT/shot-text.png" "$OUT/geom" "$OUT/g1.zg" > "$OUT/grab.log" 2>&1; g=$?
    cat "$OUT/grab.log"
    [ $g = 0 ] && grep -q ' 252 lines' "$OUT/grab.log"
    check "shot: after 2,000 lines the screen is the kernel's picture, 252 lines, black under them" $? ;;
esac
[ $pass = 1 ] && echo "con7-test: all passed" || { echo "con7-test: FAILED (see $OUT)"; exit 1; }
