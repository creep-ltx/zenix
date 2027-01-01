#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The FPU for processes in the emulator (DESIGN D105, docs/d105-fpu.md 10): /tests/fputorture's checks (user/fputorture.c)
# on a 68020 with a 68881 and no MMU (lazy saving: fsuae/fpu/a1200-020-881.fs-uae) and on a 68030 with a 68882 and its
# MMU (protection on: the owner saved at every switch away, decision 1: fsuae/matrix/a1200-030.fs-uae); the kernel's
# boot line naming the FPU; the divide-by-zero fault's line; no panic. A machine without an FPU: fputorture says so.
# 040: FS-UAE's 68040, which runs FSIN itself: the kernel takes it as Emu68's FPU, and saves with protection on too.
# sp40, sp60: a 68040 and a 68060 as the real ones, without FSIN and its kind (fsuae/fpu/*-real.fs-uae), in Amiberry:
# the packages need the FPU's 80 bits, and FS-UAE 3.2.35 has 53 of them, or wrong answers (fpu_softfloat). Motorola's
# packages as kernel parts loaded by the first FPU program (step 2): their answers, an operand outside the program's
# memory, signals and the CPU's share inside them; an AmigaOS program in window mode with 38 of them (zfpux).
# sp40z, sp60z: the same checks with the kernel for a ZenixFS root (kernel-zfs, the PiStorm card's), whose symbols lie
# elsewhere: the same files must fit it (tools/mkkmod.py --also).
#   tools/fpu-test.sh [881|030|040|sp40|sp60|sp40z|sp60z|none]... (default: all)
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all $BD/zenix-zfs.adf >/dev/null 2>&1 || { echo "build failed"; exit 1; }
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1
OUT=${ZENIX_OUT:-/tmp/zenix-fpu}; mkdir -p "$OUT"
pass=1; EMU=fs-uae
run() {     # NAME CONFIG CHECKS...
    local n=$1 c=$2; shift 2
    printf 'wait zenix:/# 120\nsleep 1\nsend /tests/fputorture %s; echo fpu-end-$((40+2))\\r\nwait fpu-end-42 400\nsleep 1\nstop\n' "$*" > "$OUT/$n.txt"
    ZENIX_EMU=$EMU tools/run-test.sh "$c" 520 "$OUT/$n.txt" 2>&1 | sed 's/\x1b\[[0-9;:]*[mK]//g' | tr -d '\r' > "$OUT/$n.log"
}
chk() {     # NAME LOG CHECK
    local l; l=$(grep -a "^fputorture $3: " "$2" | head -1)
    case "$l" in *": PASS"*) echo "PASS $1: ${l#fputorture }" ;; *": INFO"*) echo "INFO $1: ${l#fputorture }" ;;
                 *) echo "FAIL $1: fputorture $3: ${l:-no result}"; pass=0 ;; esac
}
rx() { if grep -aqE -- "$3" "$2"; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
for m in ${@:-881 030 040 sp40 sp60 sp40z sp60z none}; do
    EMU=fs-uae
    case $m in
    881) run 881 fsuae/fpu/a1200-020-881.fs-uae keep exit exc sig stray; L=$OUT/881.log
         rx "68881: the kernel finds it" "$L" "^fpu: 68881 FPU$"
         for t in info keep exit exc sig stray; do chk "68881" "$L" $t; done ;;
    030) run 030 fsuae/matrix/a1200-030.fs-uae keep exit exc sig stray-protected; L=$OUT/030.log
         rx "68030 + 68882 with protection: the kernel finds it and saves at every switch away" "$L" \
            "^fpu: 68882 FPU, saved at every switch away \(protection on\)$"
         for t in info keep exit exc sig stray; do chk "68882, protected" "$L" $t; done ;;
    040) run 040 fsuae/matrix/a1200-040.fs-uae keep exit exc sig stray-protected; L=$OUT/040.log
         rx "68040 of Emu68's kind with protection: saved at every switch away" "$L" \
            "^fpu: Emu68's FPU, saved at every switch away \(protection on\)$"
         for t in info keep exit exc sig stray; do chk "Emu68's kind, protected" "$L" $t; done ;;
    sp40|sp60|sp40z|sp60z) command -v "${ZENIX_AMIBERRY:-amiberry}" >/dev/null || { echo "SKIP $m: Amiberry is not installed"; continue; }
         EMU=amiberry; K=${m#sp}; K=0${K%z}; C=fsuae/fpu/a1200-${K}-real.fs-uae
         case $m in *z) C=$OUT/$m.fs-uae; sed "s#\.\./\.\./build/zenix\.adf#$(realpath $BD)/zenix-zfs.adf#;s#\.\./\.\./build/#$(realpath $BD)/#" fsuae/fpu/a1200-${K}-real.fs-uae > $C
             grep -q 'zenix-zfs\.adf' $C || { echo "FAIL $m: no floppy line to change"; pass=0; continue; } ;; esac
         run $m $C keep exit exc sig stray-protected sp spnull spmem spsig '; zine -g /tests/zine/zfpux'; L=$OUT/$m.log
         rx "68$K: the kernel finds it" "$L" "^fpu: 68$K FPU"
         rx "68$K: its package loaded, once" "$L" "^fpu: Motorola's FPU package loaded \([0-9]+ bytes\)$"
         [ "$(grep -ac "^fpu: Motorola's" "$L")" = 1 ] || { echo "FAIL 68$K: the package loaded again"; pass=0; }
         for t in info keep exit exc sig stray sp spnull spmem spsig; do chk "68$K" "$L" $t; done
         rx "68$K: an operand outside is named" "$L" "\(fputorture\): an FPU operand outside its memory"
         # (Amiberry 8.5.0's 68040 leaves FSAVE's FPTEMP empty when a store underflows, where the manual's table 9-16
         # has the number: the package then stores 0. Right from its commit 090416855, 2026-12-25)
         if [ $K = 040 ] && grep -aq "^zfpux: wrong: DENORMAL" "$L" && [ "$(grep -ac "^zfpux: wrong" "$L")" = 1 ] &&
            "${ZENIX_AMIBERRY:-amiberry}" --help 2>&1 | grep -q "Amiberry v8\.5\.0 (2026-10"; then
             echo "INFO 68$K: an AmigaOS program in window mode: 37 of 38 right; the denormal store is this Amiberry's fault"
         else
             rx "68$K: an AmigaOS program in window mode: FSIN and 37 others right" "$L" "^zfpux: all 38 answers right"
         fi ;;
    none) run none fsuae/a1200-020-fast.fs-uae keep; L=$OUT/none.log
         rx "no FPU: fputorture says so" "$L" "^fputorture info: INFO: no usable FPU"
         grep -aq "^fpu: " "$L" && { echo "FAIL no FPU: the kernel named one"; pass=0; } ;;
    *) echo "fpu-test: $m: no such machine"; exit 2 ;;
    esac
    if [ "$m" != none ] && grep -aq "^fputorture exc: PASS" "$L"; then   # (only where the emulator raised it)
        rx "$m: the divide-by-zero fault is named" "$L" "^\[kernel\] pid [0-9]+ \(fputorture\): an FPU exception: divide by zero"
    fi
    grep -aq "kernel panic\|exception in the kernel" "$L" && { echo "FAIL $m: a kernel panic"; pass=0; }
done
exit $((1 - pass))
