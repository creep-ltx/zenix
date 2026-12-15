#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The Zenith programs' load figures (DESIGN D72, docs/d72-zenith-kit.md 10): in FS-UAE's A1200 (68EC020, 8 MB fast;
# an emulator's figures), each program's `--version` timed three times (the loader's work: reading the file,
# relocating, binding; libz's option parser answers before any window), `free` and `ps` with every program's file
# installed, and - for a build with /lib/libzt.1 - the same with a small program holding the library (as the session
# holds it), so the figures are a Zenith start's within a session. Not a check (nothing compared): a measurement.
#   tools/zlib-measure.sh [BUILD]       (prints the table; the log in ZENIX_OUT)
cd "$(dirname "$0")/.." || exit 1
B=$(cd "${1:-build}" && pwd)
OUT=${ZENIX_OUT:-/tmp/zenix-zlib-measure}; mkdir -p "$OUT"
SER=${ZENIX_SERIAL:-/tmp/zenix-zlib-measure-serial}
P="zenith zenith-files zenith-view zenith-term zenith-settings zenith-edit zenith-calc zenith-monitor zenith-shot
   zenith-software zenith-mdview zenith-help"
cp "$B/zenix.hdf" "$OUT/m.hdf" || exit 1
{
    [ -f "$B/libzt.1" ] && { echo "rm /lib/libzt.1"; echo "write $B/libzt.1 /lib/libzt.1"; echo "sif /lib/libzt.1 mode 0100755"; }
    [ -f "$B/zltest.zx" ] && { echo "rm /bin/zltest"; echo "write $B/zltest.zx /bin/zltest"; echo "sif /bin/zltest mode 0100755"; }
    for p in $P; do echo "rm /bin/$p"; echo "write $B/$p.zx /bin/$p"; echo "sif /bin/$p mode 0100755"; done
} | debugfs -w -f - "$OUT/m.hdf" >/dev/null 2>&1
{
    echo 'wait zenix:/# 90'
    echo 'sleep 1'
    [ -f "$B/libzt.1" ] && echo 'send zltest sleep 900 > /dev/null &\r' && echo 'sleep 3'
    echo 'send echo ==free; free; ps\r'
    echo 'wait (?m)^==free 20'
    for p in $P; do
        echo "send echo ==$p; for i in 1 2 3; do time /bin/$p --version > /dev/null; done\\r"
        echo "wait (?m)^==$p 20"
        echo 'sleep 12'
    done
    echo 'send echo ==end\r'
    echo 'wait (?m)^==end 30'
} > "$OUT/script.txt"
mkdir -p "$OUT/b"; ln -sf "$OUT/m.hdf" "$OUT/b/zenix.hdf"
for f in zenix.adf; do [ -f "$B/$f" ] && ln -sf "$B/$f" "$OUT/b/$f"; done
ZENIX_BUILD="$OUT/b" ZENIX_SERIAL=$SER ZENIX_FSUAE_SET="fast_memory=8192" tools/run-test.sh fsuae/a1200-020-fast.fs-uae 600 \
    "$OUT/script.txt" 2>&1 | tr -d '\r' | sed 's/\x1b\[[0-9;:]*[mKD]//g' > "$OUT/m.log"
grep -a -E '^(chip|fast|shared)' "$OUT/m.log" | head -4
for p in $P; do
    t=$(awk -v m="==$p" '$0 == m { f = 1; next } f && /^==/ { exit } f && /^real/ { print $2 }' "$OUT/m.log" | tr '\n' ' ')
    printf '%-16s %s\n' "$p" "$t"
done
