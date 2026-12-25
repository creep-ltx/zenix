#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The screenshot's PNG on a 68020 (DESIGN D71 12, docs/d71-zenith-tools.md): pngbench (display/ztools/pngbench.c) writes
# two 800 x 600 screens made on the PC (tools/png68k-test.py: Daylight's plain desktop with windows of text, Undercity's
# tiled wallpaper and art under them) with zdefl at its three levels and with batch 1's tdefl (runs only, as zenith-shot
# had it). Each is timed twice: with nothing written (-n: the PNG's own time) and with its file written (the time a
# user waits; the emulated disk is slow); the program's own making of the rows from the file is timed alone (-c).
# Every PNG made by zdefl is read back on the PC (PIL) and must be the screen, pixel for pixel; batch 1's stream is
# inflated by Python's zlib and must be the filtered rows. The times and sizes are said (FS-UAE's A1200, 68EC020
# 14 MHz, cycle exact: an emulator's figures).
# usage: tools/png68k-test.sh            (ZENIX_SERIAL, ZENIX_OUT, ZENIX_BUILD as the other tests; PNG_OLD=0 skips tdefl)
cd "$(dirname "$0")/.." || exit 1
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-png68k.XXXXXX")}; mkdir -p "$OUT"
BD=${ZENIX_BUILD:-build}
tools/seed-make.sh -s BUILD=$BD "$BD/zenix.adf" "$BD/zenix.hdf" "$BD/pngbench.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL the build"; grep -v 'RWX permissions' "$OUT/build.log" | tail -5; exit 1; }
D=$OUT/data; rm -rf "$D"; mkdir -p "$D"
python3 tools/png68k-test.py make "$D" || { echo "FAIL the test screens"; exit 1; }
cp "$BD/zenix.hdf" "$OUT/zenix.hdf.orig" 2>/dev/null
{
    echo "mkdir /root/pt"
    for f in "$D"/*.rgb; do gzip -c "$f" > "$f.gz"; echo "write $f.gz /root/pt/$(basename "$f").gz"; done
    echo "write $BD/pngbench.zx /root/pt/pngbench"; echo "sif /root/pt/pngbench mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$BD/zenix.hdf" >"$OUT/debugfs.log" 2>&1
MODES=${PNG_MODES:-"-l0 -l1 -l2"}
[ "${PNG_OLD:-1}" = 1 ] && MODES="$MODES -t"
S=$OUT/script.txt
echo 'wait zenix:/# 120' > "$S"
echo 'send cd /root/pt; echo ==s""tart\r' >> "$S"
echo 'wait ==start\n 30' >> "$S"
# (the test disk has about 3 MB free: one screen unpacked at a time, the stored PNG's size taken and the file removed)
for s in daylight undercity; do
    echo "send gzip -d $s.rgb.gz; echo ==g""z-$s\\r" >> "$S"
    echo "wait ==gz-$s\\n 300" >> "$S"
    echo "send ./pngbench -p 800 600 $s.rgb x; echo ==p""arts-$s\\r" >> "$S"   # the pieces' times, said only
    echo "wait ==parts-$s\\n 600" >> "$S"
    # the PNG's own time (nothing written: -n), the rows' share alone (-c), then the files for the check (with the
    # disk's time: FS-UAE's IDE is slow, an emulator's figure)
    echo "send ./pngbench -c 800 600 $s.rgb x; echo ==e""nd-$s-c\\r" >> "$S"
    echo "wait ==end-$s-c\\n 900" >> "$S"
    for m in $MODES; do
        echo "send ./pngbench -n $m 800 600 $s.rgb x; echo ==e""nd-$s-n$m\\r" >> "$S"
        echo "wait ==end-$s-n$m\\n 900" >> "$S"
        [ "$m" = -l0 ] && continue
        echo "send ./pngbench $m 800 600 $s.rgb $s$m.png; ls -l $s$m.png; echo ==e""nd-$s$m\\r" >> "$S"
        echo "wait ==end-$s$m\\n 900" >> "$S"
    done
    echo "send rm $s.rgb; echo ==r""m-$s\\r" >> "$S"
    echo "wait ==rm-$s\\n 60" >> "$S"
done
echo 'send sync; echo ==a""ll\r' >> "$S"
echo 'wait ==all\n 30' >> "$S"
echo 'stop' >> "$S"
ZENIX_BUILD=$BD tools/run-test.sh fsuae/a1200-020-fast.fs-uae 3600 "$S" 2>&1 | tr -d '\r' > "$OUT/run.log"
mkdir -p "$OUT/png"
for s in daylight undercity; do for m in $MODES; do
    debugfs -R "dump /root/pt/$s$m.png $OUT/png/$s$m.png" "$BD/zenix.hdf" >/dev/null 2>&1
done; done
cp "$OUT/zenix.hdf.orig" "$BD/zenix.hdf" 2>/dev/null; rm -f "$OUT/zenix.hdf.orig"
python3 tools/png68k-test.py check "$OUT/run.log" "$D" "$OUT/png" $MODES
