#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# bench on the PC (DESIGN D136, docs/d136-bench.md 6). The answers its tests must give (user/bench/want-*.h) made again by
# the same C, at two optimisation levels; the software square root against the PC's; then, where the Python package
# machine68k is installed, the built 68k program itself in Musashi: every test right, the clock found, nothing skipped by
# the compiler. -w writes the answers (after a test was changed).
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-bench-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
pass=1
check() { if [ "$2" = ok ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
head='// SPDX-License-Identifier: GPL-2.0-only
/* the right answers, made on a PC (tools/bench-host-test.sh -w) */'
for o in "-O1" "-O3"; do
    cc $o -ffp-contract=off -fno-strict-aliasing -Wall -Wextra -DBENCH_HOST -o "$T/h" user/bench/{cpu,flt,host}.c 2>"$T/cc.log" ||
        { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
    grep -q warning "$T/cc.log" && { echo "FAIL warnings:"; cat "$T/cc.log"; pass=0; }
    { echo "$head"; "$T/h"; } >"$T/want-cpu.h"; { echo "$head"; "$T/h" f; } >"$T/want-flt.h"
    [ "$1" = -w ] && cp "$T"/want-*.h user/bench/
    check "the answers made at $o are the ones built in" \
        "$(cmp -s "$T/want-cpu.h" user/bench/want-cpu.h && cmp -s "$T/want-flt.h" user/bench/want-flt.h && echo ok)"
done
cat >"$T/root.c" <<'C'
#define BENCH_HOST
#include "flt.c"
#include <math.h>
#include <stdio.h>
int main(void)
{
    unsigned bad = 0, n = 0;
    unsigned long long r = 88172645463325252ull;
    for (int i = 0; i < 2000000; i++) {
        r ^= r << 13; r ^= r >> 7; r ^= r << 17;
        double x = ldexp(1 + (double)(r >> 12) / 4503599627370496.0, (int)(r & 31));
        n++; bad += fs_root(x) != sqrt(x);
    }
    printf("%u of %u\n", bad, n);
    return bad != 0;
}
C
cc -O1 -ffp-contract=off -Iuser/bench -o "$T/root" "$T/root.c" -lm && w=$("$T/root"); check "the software square root is the PC's (wrong: $w)" "$([ "${w%% *}" = 0 ] && echo ok)"
make -s BUILD="$BD" "$BD/bench.uelf" >"$T/make.log" 2>&1 || { echo "FAIL the build"; tail -5 "$T/make.log"; exit 1; }
for g in cpu soft mem; do tools/bench-sim.py "$BD/bench.uelf" -r -n 1 -t 40 $g >"$T/$g.txt" 2>&1; echo $? >"$T/$g.st"; done
if [ "$(cat "$T/cpu.st")" = 77 ]; then echo "SKIP the 68k program in Musashi: machine68k is not installed"
else
    for g in cpu:12 soft:7 mem:12; do
        n=${g#*:}; g=${g%:*}
        check "Musashi: $g: status 0, $n tests timed, none wrong" \
            "$([ "$(cat "$T/$g.st")" = 0 ] && [ "$(grep -cE '^bench: [a-z]+\.[a-z0-9-]+ [0-9.]+ (1/s|B/s|ns) [0-9.]+$' "$T/$g.txt")" = $n ] && ! grep -q WRONG "$T/$g.txt" && echo ok)"
    done
    k=$(sed -n 's/^bench: # .* \([0-9]*\) kHz.*/\1/p' "$T/cpu.txt")
    check "Musashi: the clock is found (14188 kHz; bench says $k)" "$([ "${k:-0}" -ge 14117 ] && [ "$k" -le 14258 ] && echo ok)"
fi
exit $((1 - pass))
