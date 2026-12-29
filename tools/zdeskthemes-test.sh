#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenix Desktop's themes (docs/man/zdesk.txt "THEMES"; docs/decisions.md 2026-12-23):
#  - on the PC: the classic ones are what tools/mkzdeskthemes.py writes, and every theme's text can be read on what it
#    stands on with 16, 8 and 4 colours (tools/zdeskthemes-check.py)
#  - in FS-UAE through the cage rig, on the stock A1200 with 4 MB of fast RAM: a session in each classic theme with 16
#    and with 4 colours, a file window, a terminal and the open menu: no line of the theme refused, the desktop and the
#    active title in their colours (the screenshots zt-NAME-DEPTH.png stay in ZENIX_OUT)
# Usage: tools/zdeskthemes-test.sh [host|NAME...]     (default: host and every classic theme)
cd "$(dirname "$0")/.." || exit 1
ALL="wb13 w2k system7 nextstep cde gem warp beos"
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
OUT=${ZENIX_OUT:-$(mktemp -d /tmp/zenix-zdt.XXXXXX)}; mkdir -p "$OUT"
[ $# = 0 ] && set -- host $ALL
if [ "$1" = host ]; then
    shift
    python3 tools/mkzdeskthemes.py "$OUT/made"
    for t in $ALL; do cmp -s "$OUT/made/$t.theme" "rootfs/etc/zdesk/themes/$t.theme"; check "$t.theme is what tools/mkzdeskthemes.py writes" $?; done
    python3 tools/zdeskthemes-check.py > "$OUT/check.out"; rc=$?; grep FAIL "$OUT/check.out"
    check "$(tail -1 "$OUT/check.out")" $rc
fi
[ $# = 0 ] && exit $((1 - pass))
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zdt-serial}
B=$OUT/build
trap 'rm -rf "$B"' EXIT
{
cat <<'EOS'
wait zenix:/# 120
send screenprefs -y console font zenix-8x8; echo pin""ned\r
wait pinned 30
send termtest columns\r
sleep 5
shot columns
send q
send mkdir -p $HOME/.config/screen; echo dir""ok\r
wait dirok 30
EOS
for t in "$@"; do for d in 4 2; do
cat <<EOS
send printf 'desktop-depth $d\\ndesktop-font builtin\\n' > \$HOME/.config/screen/screen; zdesk -theme $t &\\r
wait zdesk: running, theme $t 60
send files /etc & term &\\r
sleep 9
send gcontest keys 66 40 c0 e6\\r
sleep 3
shot $t-$d
send gcontest keys 4c cc 44 c4\\r
wait zdesk: leaving 60
send echo $t-$d-end-\$((40+2))\\r
wait $t-$d-end-42 60
EOS
done; done
} > "$OUT/script.txt"
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/run.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=$((120 + 70 * $#)) timeout -k 20 1200 python3 tools/shot.py "$OUT/run.fs-uae" "$OUT/script.txt" "$OUT/zt" >/dev/null 2>&1
L=$OUT/serial.txt; tr -d '\r' < "$OUT/zt.serial.log" > "$L"
python3 tools/colour-test.py columns "$OUT/zt-columns.png" > "$OUT/geom"; got=$?; check "the text console's geometry ($(head -1 "$OUT/geom"))" $got
for t in "$@"; do for d in 4 2; do
    [ -f "$OUT/zt-$t-$d.png" ]; check "$t, $((1 << d)) colours: a session, its screenshot" $? || continue
    awk -v e="$t-$d-end-42" '{ b = b $0 "\n" } /^[a-z0-9]*-[24]-end-42/ { if ($0 ~ "^" e) printf "%s", b; b = "" }' "$L" > "$OUT/log-$t-$d"      # since the last session
    grep -q "zdesk: running, theme $t" "$OUT/log-$t-$d" && ! grep -q "not used\|refused" "$OUT/log-$t-$d"; check "... every line of the theme taken" $?
    read -r desk title line < <(python3 tools/zdeskthemes-check.py colours "$t" "$d")
    # (the active title right of its text, two lines of it: a lined one has the other colour every second line)
    px() { python3 tools/dpy-test.py px "$OUT/zt-$t-$d.png" "$OUT/geom" "$@"; }
    { px "600,240,$desk" "450,36,$title" "450,37,$line" || px "600,240,$desk" "450,36,$line" "450,37,$title"; } > "$OUT/px-$t-$d"
    check "... the desktop $desk, the active title $title, its lines $line" $?
done; done
exit $((1 - pass))
