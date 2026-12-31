#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The blitter for ordinary programs (DESIGN D139, docs/d139-chips-for-programs.md section 9) in FS-UAE. The test program,
# tools/tests/kern/blittest.c, is built here and put on a copy of the disk; it compares the blitter's memory with the CPU's
# own version of the same record, word for word. A second one, chipdata.c, has its .data and .bss in chip RAM (mkzexe.py --chipdata).
#   020      the A1200 with fast RAM, no protection: blittest check on the text console; then the desktop, whose server
#            writes the registers itself: check again, and three programs blitting while its windows are raised and moved;
#            the server stopped (SIGSTOP) while a program blits; how late a sleeper wakes beside the largest records;
#            one killed in the middle, its chip RAM back; a guest of ZINE's running: the CPU does the work
#   040      the same with memory protection on (the kernel's checked grab), without ZINE's part
#   030      as 040 on a 68030
# usage: tools/blit-test.sh [020 | 040 | 030 ...]     (default: 020 040)
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-blit-test.XXXXXX")}; mkdir -p "$OUT"
PFX=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null 2>&1 && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
export TOOLPREFIX=$PFX
CC=${PFX}gcc
LIBGCC=$("$CC" -mcpu=68060 -msoft-float -print-libgcc-file-name)
UC=(-m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -O2 -Wall -Wextra -fno-strict-aliasing -fno-common
    -ffunction-sections -fdata-sections -Iuser)
fail=0
"$CC" "${UC[@]}" -c tools/tests/kern/blittest.c -o "$OUT/blittest.uo" &&
"$CC" "${UC[@]}" -c display/lib/dblit.c -o "$OUT/dblit.uo" &&
"$CC" "${UC[@]}" -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
    "$BD/crt0.o" "$OUT/blittest.uo" "$OUT/dblit.uo" "$BD/libz.uo" "$LIBGCC" -o "$OUT/blittest.uelf" 2>"$OUT/ld.log" &&
tools/mkzexe.py --split "$OUT/blittest.uelf" "$OUT/blittest.zx" 16384 >"$OUT/mk.log" &&
"$CC" "${UC[@]}" -c tools/tests/kern/chipdata.c -o "$OUT/chipdata.uo" &&
"$CC" "${UC[@]}" -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
    "$BD/crt0.o" "$OUT/chipdata.uo" "$BD/libdisplay.no" "$BD/libz.uo" "$LIBGCC" -o "$OUT/chipdata.uelf" 2>>"$OUT/ld.log" &&
tools/mkzexe.py --chipdata "$OUT/chipdata.uelf" "$OUT/chipdata.zx" >>"$OUT/mk.log" || { echo "FAIL: building blittest"; exit 1; }

part() {    # part NAME CONFIG WANT
    local D="$OUT/$1" p f
    mkdir -p "$D"
    cp "$BD/zenix.adf" "$BD/zenix.hdf" "$D/" || exit 1
    printf 'rm /bin/blittest\nwrite %s /bin/blittest\nsif /bin/blittest mode 0100755\nwrite %s /bin/chipdata\nsif /bin/chipdata mode 0100755\n' "$OUT/blittest.zx" "$OUT/chipdata.zx" > "$D/put.cmd"
    debugfs -w -f "$D/put.cmd" "$D/zenix.hdf" >"$D/put.log" 2>&1
    {
        cat <<'EOS'
wait zenix:/# 200
send blittest check > /tmp/r1; chipdata >> /tmp/r1; echo one""ok\r
wait oneok 200
send : > /tmp/c; dpytest -f /tmp/c > /tmp/dt 2>&1 & sleep 8; echo win A 200 80 4 >> /tmp/c; echo win B 200 80 5 >> /tmp/c; sleep 3; echo two""ok\r
wait twook 90
send blittest check > /tmp/r2; echo three""ok\r
wait threeok 200
send blittest mem > /tmp/m1; blittest loop 1500 > /tmp/r3 & blittest loop 1500 big > /tmp/r4 & blittest loop 1500 > /tmp/r5 & echo time A 40 >> /tmp/c; echo time B 40 >> /tmp/c; sleep 25; echo four""ok\r
wait fourok 200
send for i in 1 2 3; do chipdata screen > /tmp/s$i & sleep 3; pkill -9 chipdata; sleep 1; done; echo screens""ok\r
wait screensok 60
send blittest spin > /tmp/sp & sleep 2; blittest lag 60 > /tmp/r6; pkill -9 blittest; sleep 1; blittest mem > /tmp/m2; echo five""ok\r
wait fiveok 120
send pkill -STOP displayd; blittest loop 200 > /tmp/r7; pkill -CONT displayd; echo six""ok\r
wait sixok 90
EOS
        [ "$1" = 020 ] && cat <<'EOS'
send blittest guest 1500 > /dev/null & sleep 1; blittest cpu > /tmp/r8; sleep 16; blittest check 20 > /tmp/r9; echo seven""ok\r
wait sevenok 60
EOS
        cat <<'EOS'
send for i in 1 2 3 4 5 6 7 8 9; do cat /tmp/r$i 2> /dev/null; done; cat /tmp/s1 /tmp/s2 /tmp/s3 /tmp/m1 /tmp/m2; cat /tmp/dt | grep each; dmesg | grep -i 'blitter\\|refused\\|protection on'; echo all""done\r
wait alldone 60
stop
EOS
    } > "$D/script.txt"
    ZENIX_BUILD="$D" ZENIX_SERIAL="${ZENIX_SERIAL:-/tmp/zenix-blit}-$1" tools/run-test.sh "$2" 900 "$D/script.txt" > "$D/run.log" 2>&1
    p=$(grep -c '^blittest .*: PASS' "$D/run.log"); f=$(grep -c 'FAIL' "$D/run.log")
    if [ "$p" -eq "$3" ] && [ "$f" -eq 0 ]; then echo "PASS: $1: $p of $3 checks"; else
        echo "FAIL: $1: $p of $3 checks, $f failed"; grep 'FAIL\|blittest: word' "$D/run.log" | head -n 12; fail=1; fi
    grep -q 'did not finish in 500 ms\|the kernel refused' "$D/run.log" && { echo "FAIL: $1: the blitter stuck, or a blit of the desktop's refused"; fail=1; }
    [ "$(grep -c 'time [AB] raise [0-9]* us move' "$D/run.log")" -eq 2 ] || { echo "FAIL: $1: the desktop did not go on"; fail=1; }
    python3 - "$D/run.log" <<'PY' || { echo "FAIL: $1: the killed program's chip RAM is not back"; fail=1; }
import re, sys
m = [int(x) for x in re.findall(r'^blittest mem: chip (\d+) KB', open(sys.argv[1], errors='replace').read(), re.M)]
sys.exit(not (len(m) == 2 and abs(m[0] - m[1]) <= 16))
PY
}
[ $# = 0 ] && set -- 020 040
for c in "$@"; do
    case $c in
    020) part 020 fsuae/a1200-020-fast.fs-uae 85 ;;
    040|030) part "$c" "fsuae/matrix/a1200-$c.fs-uae" 65
        grep -q 'mmu: memory protection on' "$OUT/$c/run.log" || { echo "FAIL: $c: memory protection is not on"; fail=1; } ;;
    *) echo "blit-test: no part $c"; exit 2 ;;
    esac
done
[ $fail = 0 ] && echo "PASS: blit-test $*" || { echo "FAIL: blit-test (logs: $OUT)"; exit 1; }
