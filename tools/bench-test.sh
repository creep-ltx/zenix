#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# bench in the emulator (DESIGN D136, docs/d136-bench.md 6): on a stock A1200 (chip memory only, no FPU), a 68020 with a
# 68881 and a 68030 with a 68882 and protection: every test timed, none wrong, the machine named; the options, a
# comparison with its own figures, and what is refused.   tools/bench-test.sh [stock|881|030]...
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
OUT=${ZENIX_OUT:-/tmp/zenix-bench}; mkdir -p "$OUT"
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1
pass=1
check() { if [ "$2" = ok ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
one() {     # NAME CONFIG CPU FPU TESTS
    local n=$1 L=$OUT/$1.log
    cat > "$OUT/$n.txt" <<K
wait zenix:/# 150
sleep 1
send bench -r -n 3 > /tmp/r; echo raw=\$?; cat /tmp/r\\r
wait bench: sys.start 240
sleep 1
send bench -c /tmp/r -n 3 cpu.sort cpu.crc; echo cmp=\$?\\r
wait cmp=[0-9] 60
send bench nosuch; echo no=\$?; bench -n 99; echo num=\$?; bench -c /nosuch; echo file=\$?; bench files x; echo old=\$?\\r
wait old=[0-9] 30
send bench -l | wc -l; bench cpu.alu soft; echo b-end-\$((40+2))\\r
wait b-end-42 90
sleep 1
stop
K
    tools/run-test.sh "$2" 620 "$OUT/$n.txt" 2>&1 | sed 's/\x1b\[[0-9;:]*[mK]//g' | tr -d '\r' > "$L"
    local k; k=$(grep -a -m1 "^bench: # " "$L")
    check "$n: every test timed ($5), none wrong, status 0" \
        "$([ "$(grep -acE '^bench: [a-z]+\.[a-z0-9-]+ [0-9.]+ (1/s|B/s|ns) [0-9.]+$' "$L")" = "$5" ] && grep -aq '^raw=0$' "$L" && ! grep -aq 'WRONG' "$L" && echo ok)"
    check "$n: the machine: ${k#bench: # }" "$(echo "$k" | grep -qE "$3, 1[34][0-9]{3} kHz by ADD.L, FPU $4," && echo ok)"
    check "$n: compared with its own figures: 0.95 to 1.05 times" \
        "$([ "$(grep -aE '^  cpu\.(sort|crc) .* (0\.9[5-9]|1\.0[0-5]) x' "$L" | wc -l)" = 2 ] && grep -aq '^cmp=0$' "$L" && echo ok)"
    check "$n: an unknown test, a wrong number, extra words: 2; a missing file: 1" \
        "$(for w in no=2 num=2 file=1 old=2; do grep -aqx $w "$L" || echo $w; done | grep -q . || echo ok)"
    check "$n: a group ends with its mean, against the built-in A1200" "$(grep -aqE 'together \(geometric mean\) +[0-9.]+ x' "$L" && echo ok)"
    grep -aq "kernel panic\|exception in the kernel" "$L" && { echo "FAIL $n: a kernel panic"; pass=0; }
}
for m in ${@:-stock 881 030}; do
    case $m in
    stock) one stock fsuae/a1200-020.fs-uae 68020 none 40 ;;
    881)   one 881 fsuae/fpu/a1200-020-881.fs-uae 68020 68881 47 ;;
    030)   one 030 fsuae/matrix/a1200-030.fs-uae 68030 68882 47 ;;
    *) echo "bench-test: $m: no such machine"; exit 2 ;;
    esac
done
exit $((1 - pass))
