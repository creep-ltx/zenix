#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The userland audit of 2026-12-24 in the emulator (fixed-userland.md's findings 12, 13, 15, 16, 17, 21 and the review
# of the commands that walk a tree as root): rootfs/tests/batch-u.sh run as root, its output (read from the disk with
# debugfs) compared with tools/tests/batch-u.expected line for line; before it, on the console: a file name with
# escape sequences as ls, ls -l, find and tar t show it on a terminal (each control character a '?') and as a pipe
# gets it (the bytes), and a shell loop of 500 tests timed in /bin (203 names: every `[` listed them, 24 ms a round;
# the loop must end within 8 s of the guest's own time).
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}       # the build directory (make check gives every test a copy of its own)
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1
OUT=${ZENIX_OUT:-/tmp/zenix-batchu}; mkdir -p $OUT
tools/run-test.sh fsuae/a1200-020-fast.fs-uae ${BATCHU_SECS:-1200} tools/tests/batchu-test.txt 2>&1 | sed 's/\x1b\[[0-9;:]*[mK]//g' > $OUT/run.log
pass=1
want() { if grep -aqF -- "$2" $OUT/run.log; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
wantnot() { if grep -aqF -- "$2" $OUT/run.log; then echo "FAIL $1"; pass=0; else echo "PASS $1"; fi; }
L=$OUT/run.txt; tr -d '\r' < $OUT/run.log > $L
line() { if grep -aqxE -- "$2" $L; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
line "ls on a terminal: every control character of a name is a ? (ESC, BEL, the lone 0x9B, U+009B)" 'a\?\[2Jb\?c\?d\?ef +plain'
line "... in ls -l too" '-rw.* a\?\[2Jb\?c\?d\?ef'
line "... and find" '/tmp/bn/a\?\[2Jb\?c\?d\?ef'
want "into a pipe the name's own bytes (ESC, BEL, 9b, c2 9b)" "61 1b 5b 32 4a 62 07 63  9b 64 c2 9b 65 66"
line "tar t on a terminal: the same rule" 'T\?x'
t=$(sed -n 's/^real[[:space:]]*0m\([0-9]*\)\.[0-9]*s.*/\1/p' $L | head -1)
if grep -aq '^loop=500' $L && [ -n "$t" ] && [ "$t" -lt 8 ]; then echo "PASS a shell loop of 500 tests in /bin: under 8 s of the guest's time ($(grep -a '^real' $L | head -1 | tr '\t' ' '))"
else echo "FAIL a shell loop of 500 tests in /bin took ${t:-?} s or more (the [ lists the directory again?)"; pass=0; fi
debugfs -R "cat /tmp/bu.out" $BD/zenix.hdf 2>/dev/null | tr -d '\r' > $OUT/batch-u.txt
if diff tools/tests/batch-u.expected $OUT/batch-u.txt > $OUT/batch-u.diff; then echo "PASS batch U script: $(wc -l < tools/tests/batch-u.expected) lines as expected"
else echo "FAIL batch U script (expected, then got):"; head -60 $OUT/batch-u.diff; pass=0; fi
if e2fsck -fn $BD/zenix.hdf > $OUT/e2fsck.log 2>&1; then echo "PASS host e2fsck -fn clean after the run"; else echo "FAIL e2fsck finds errors (see $OUT/e2fsck.log)"; pass=0; fi
exit $((1 - pass))
