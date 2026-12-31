#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Regression test for fdisk, mkfs.ext2 and fsck.ext2 in the emulator, verified with the host's e2fsck.
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}       # the build directory (make check gives every test a copy of its own)
make -s BUILD=$BD all $BD/zenix-ram.adf >/dev/null 2>&1 || { echo "build failed"; exit 1; }
OUT=${ZENIX_OUT:-/tmp/zenix-disktools}; mkdir -p $OUT
pass=1
check() { if [ "$2" = ok ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }

# 1. fdisk + mkfs.ext2 on a blank disk
dd if=/dev/zero of=$BD/scratch.hdf bs=1M count=16 status=none
tools/run-test.sh fsuae/tools/disktools.fs-uae 80 tools/tests/disktools-test.txt > $OUT/mkfs.log 2>&1
grep -q 'ide0p2   data' $OUT/mkfs.log && check "fdisk creates partitions" ok || check "fdisk creates partitions" bad
grep -q 'cannot open ram0' $OUT/mkfs.log && check "mkfs refuses a mounted device" ok || check "mkfs refuses a mounted device" bad
grep -aqE '^ram0 .* ext2 .* /[[:space:]]*$' $OUT/mkfs.log && grep -aqE '(\|-|├─)ide0p1 +6 MB +ext2 +root' $OUT/mkfs.log && grep -aqE '(`-|└─)ide0p2 +[0-9]+ MB +ext2 +data' $OUT/mkfs.log && check "lsblk shows the disks as a tree, types, labels, the mount" ok || check "lsblk shows the disks as a tree" bad
grep -aqE '^ide0p2 +[0-9]+ MB' $OUT/mkfs.log && grep -aq 'lsblk: nodisk: no such device' $OUT/mkfs.log && grep -aq '^rc=1' $OUT/mkfs.log && check "lsblk DEVICE" ok || check "lsblk DEVICE" bad
for spec in "1 13104" "14 18144"; do
  set -- $spec
  dd if=$BD/scratch.hdf of=$OUT/p$1.img bs=512 skip=$(( $1 * 1008 )) count=$2 status=none
  e2fsck -fn $OUT/p$1.img >$OUT/e2fsck$1.log 2>&1 && check "mkfs.ext2 result clean (partition at cylinder $1)" ok || check "mkfs.ext2 result clean (partition at cylinder $1)" bad
done

# 2. fsck.ext2 on a damaged filesystem
tools/mkbadfs.sh
tools/run-test.sh fsuae/tools/disktools.fs-uae 90 tools/tests/fsck-test.txt > $OUT/fsck.log 2>&1
grep -q 'problem(s) found' $OUT/fsck.log && check "fsck finds the damage" ok || check "fsck finds the damage" bad
grep -q 'fsck.ext2: clean' $OUT/fsck.log && check "fsck repairs it (clean on the last run)" ok || check "fsck repairs it" bad
dd if=$BD/scratch.hdf of=$OUT/fixed.img bs=512 skip=1008 count=8192 status=none
e2fsck -fn $OUT/fixed.img >$OUT/e2fsck-fixed.log 2>&1 && check "host e2fsck agrees the repaired disk is clean" ok || check "host e2fsck agrees" bad

# 3. fdisk on an RDB that HDToolBox could have written (other geometries, a FileSysHeader + LSEG chain): it changes
#    only what it must (tools/mkrdb-hdtb.py check compares every block)
python3 tools/mkrdb-hdtb.py make $BD/scratch.hdf; cp $BD/scratch.hdf $OUT/rdb-before.hdf
tools/run-test.sh fsuae/tools/disktools.fs-uae 50 tools/tests/rdb-keep-test.txt > $OUT/rdb.log 2>&1
grep -qE "ide0p2 +DH1 +6400 " $OUT/rdb.log && check "fdisk lists partitions in their own geometry" ok || check "fdisk lists partitions in their own geometry" bad
python3 tools/mkrdb-hdtb.py check $OUT/rdb-before.hdf $BD/scratch.hdf > $OUT/rdb-check.log 2>&1 && check "fdisk add/del/boot keep every other partition, the FileSysHeader/LSEG chain, the RDB" ok || { check "fdisk keeps an HDToolBox RDB" bad; cat $OUT/rdb-check.log; }
grep -q "ZX2@9:30336+2432" $OUT/rdb-check.log && check "the new partition went into free space (in sectors)" ok || check "the new partition went into free space" bad
exit $((1 - pass))
