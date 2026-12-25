#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Floppy drives in the emulator, checked against the disk images on the host:
#   df0 is the Zenix boot disk (build/zenix.adf), df1 a 880 KB image of random data.
#   1. `fdisk list` shows df0 and, once it has been used (drives past df0 are probed on first use), df1.
#   2. the first 200 sectors of df0 read through the MFM driver have the same SHA-256 as the host's bytes.
#   3. the whole of df1 reads back identical (1760 sectors).
#   4. 100 sectors written to df1 at sector 500 read back identically, and a whole-disk read afterwards is the
#      original with exactly those sectors replaced (nothing else on tracks 45-54, which the write touched, changed).
#   5. after the emulator has stopped, the image file on the host is the same.
#   6. (audit 2026-12-24 DRV-05) while 660 sectors of df1 are read, another program (tools/tests/kern/resptest.c,
#      built here and put on the disk) that sleeps a tick at a time is never kept waiting more than 8 ticks: the
#      floppy's waits no longer stop the machine (they were busy loops: a track's 200 ms with nothing else running).
# FS-UAE can keep floppy writes in an overlay file (Save States/<config>/df1.sdf; the config is always "test" here)
# and, once one exists, it applies it to the next run's image of the same name and keeps writing there instead of
# the image: that is what made a whole-disk read of df1 "come back wrong" on 2026-10-22 (an older run's writes).
# So every run gets a save-state directory of its own.
# usage: tools/floppy-test.sh   (private serial port; waits for other FS-UAE runs)
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}       # the build directory (make check gives every test a copy of its own)
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-floppy-serial}
OUT=${ZENIX_OUT:-/tmp/zenix-floppy}; mkdir -p $OUT
python3 - <<PY
import os
open("$OUT/df1.adf", "wb").write(os.urandom(901120))
PY
# resptest, built as the Makefile builds a program, onto the disk (its own file each run)
PFX=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null 2>&1 && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
"${PFX}gcc" -m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -O2 -Wall -fno-strict-aliasing -fno-common \
    -ffunction-sections -fdata-sections -Iuser -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
    $BD/crt0.o tools/tests/kern/resptest.c $BD/libz.uo "$("${PFX}gcc" -mcpu=68060 -msoft-float -print-libgcc-file-name)" \
    -o $OUT/resptest.uelf 2>$OUT/resptest.log && TOOLPREFIX=$PFX tools/mkzexe.py $OUT/resptest.uelf $OUT/resptest.zx 16384 >>$OUT/resptest.log 2>&1 ||
    { echo "FAIL building resptest ($OUT/resptest.log)"; exit 1; }
printf 'rm /tests/resptest\nwrite %s /tests/resptest\nsif /tests/resptest mode 0100755\n' "$OUT/resptest.zx" | debugfs -w -f - $BD/zenix.hdf >/dev/null 2>&1
cp $BD/zenix.adf $OUT/df0.adf
cp $OUT/df1.adf $OUT/df1.orig
rm -rf $OUT/states; mkdir -p $OUT/states
sed -e "s#floppy_drive_0 = .*#floppy_drive_0 = $OUT/df0.adf\nfloppy_drive_1 = $OUT/df1.adf\nfloppy_drive_count = 2\nwritable_floppy_images = 1\nsave_states_dir = $OUT/states#" fsuae/a1200-020-fast.fs-uae > $OUT/floppy-test.fs-uae
tools/run-test.sh $OUT/floppy-test.fs-uae ${FLOPPY_SECS:-300} tools/tests/floppy-test.txt > $OUT/log 2>&1
rm -f $OUT/floppy-test.fs-uae
pass=1
check() { if [ "$2" = ok ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
grep -qE '^df0 +' $OUT/log && grep -qE '^df1 +1760' $OUT/log && check "fdisk list shows df0 and df1" ok || check "fdisk list shows df0 and df1" bad
grep -qE '^df1 +1760 +880 KB' $OUT/log && check "fdisk list gives a floppy's size in KB (not 0 MB)" ok || check "fdisk list gives a floppy's size in KB (not 0 MB)" bad
want0=$(head -c $((200*512)) $BD/zenix.adf | sha256sum | cut -d' ' -f1)
grep -q "$want0  /tmp/a" $OUT/log && check "df0: first 200 sectors identical to the host's" ok || check "df0: first 200 sectors identical to the host's" bad
want1=$(sha256sum < $OUT/df1.orig | cut -d' ' -f1)
grep -q "$want1  /tmp/b" $OUT/log && check "df1: all 1760 sectors read back identical" ok || check "df1: all 1760 sectors read back identical" bad
wantc=$(head -c $((100*512)) $BD/zenix.adf | sha256sum | cut -d' ' -f1)
grep -q "$wantc  /tmp/c" $OUT/log && check "df1: 100 sectors written at sector 500 read back identical" ok || check "df1: 100 sectors written at sector 500 read back identical" bad
want4=$( { head -c $((500*512)) $OUT/df1.orig; head -c $((100*512)) $BD/zenix.adf; tail -c +$((600*512+1)) $OUT/df1.orig; } | sha256sum | cut -d' ' -f1)
grep -q "$want4  /tmp/d" $OUT/log && check "df1 after the write: the original with exactly sectors 500-599 replaced" ok ||
    check "df1 after the write: the original with exactly sectors 500-599 replaced" bad
got=$(sha256sum < $OUT/df1.adf | cut -d' ' -f1)
[ "$got" = "$want4" ] && check "the image file on the host is the original with exactly those sectors replaced" ok ||
    check "the image file on the host is the original with exactly those sectors replaced" bad
worst=$(sed -n 's/.*resptest: ran [0-9]* times in [0-9]* ticks, the longest wait \([0-9]*\) ticks.*/\1/p' $OUT/log | head -1)
[ -n "$worst" ] && [ "$worst" -le 8 ] && check "while a floppy is read another program is never kept waiting long (the longest wait: $worst ticks)" ok ||
    check "while a floppy is read another program waits at most 8 ticks (it waited ${worst:-?}: the floppy stops the machine)" bad
grep -q 'serial-tap: wait timed out' $OUT/log && { grep 'serial-tap: wait timed out' $OUT/log; check "every step finished in time" bad; }
grep -aq 'floppy: .*cannot read\|verify after write failed' $OUT/log && check "no read or verify errors on the log" bad || check "no read or verify errors on the log" ok
exit $((1 - pass))
