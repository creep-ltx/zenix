#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# A file written right after another reads back as written (fix-ext2, 2026-12-20), in FS-UAE on the ext2 root: the
# stock A1200 with 4 MB of fast RAM. The D112 helper saw a screen dump read back with an older dump's first rows; this
# test does what ztgallery's dump does to the filesystem - files of 480,000 bytes written in rows of 800 and 3200
# bytes, one after another - and the rest of the pattern: a delete, a rename over a file, an O_TRUNC rewrite, pieces
# of 777, 1601 and 1 bytes. Each file is compared with its source on the Amiga (cmp) straight after it is written, and
# again on the PC from the image (debugfs) after the run; e2fsck finds the root clean.
# usage: tools/rewrite-test.sh   (ZENIX_SERIAL, ZENIX_BUILD, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "FAIL build"; exit 1; }
OUT=${ZENIX_OUT:-/tmp/zenix-rewrite}; mkdir -p "$OUT"
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-rewrite-serial}
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
python3 - "$OUT" <<'PY'
import sys
for k, n in ((1, 480000), (2, 480000), (3, 300001), (4, 480000)):
    open(f"{sys.argv[1]}/src{k}", "wb").write(bytes(((i * 7 + k * 13 + i // 251) & 255) for i in range(n)))
PY
cat > "$OUT/rw.sh" <<'EOS'
cd /root/rw
mkdir zs
dd if=src1 of=zs/q1.raw bs=3200 2>/dev/null; cmp src1 zs/q1.raw; echo c1=$?
dd if=src2 of=zs/q2.raw bs=800 2>/dev/null; cmp src2 zs/q2.raw; echo c2=$?
cmp src1 zs/q1.raw; echo c1b=$?
dd if=src3 of=zs/q2.raw bs=777 2>/dev/null; cmp src3 zs/q2.raw; echo c3=$?
rm zs/q1.raw
dd if=src4 of=zs/q3.raw bs=1601 2>/dev/null; cmp src4 zs/q3.raw; echo c4=$?
mv zs/q3.raw zs/q2.raw
dd if=src1 of=zs/q4.raw bs=3200 2>/dev/null; cmp src1 zs/q4.raw; echo c5=$?
cmp src4 zs/q2.raw; echo c6=$?
head -c 5000 src2 > zs/q5.part; dd if=zs/q5.part of=zs/q5.raw bs=1 2>/dev/null; cmp zs/q5.part zs/q5.raw; echo c7=$?
sync
EOS
printf 'if [ ! -e /tmp/rw-ran ]; then\n  touch /tmp/rw-ran\n  sh /root/rw/rw.sh > /root/rw/out.txt 2>&1\n  sync\n  echo rewrite-""done\nfi\n' > "$OUT/profile"
cp $BD/zenix.hdf "$OUT/rw.hdf"
# the files need 2.7 MB, more than the test image has free: a bigger root
e2fsck -fy "$OUT/rw.hdf" >/dev/null 2>&1; resize2fs "$OUT/rw.hdf" 32M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
{
    echo "mkdir /root/rw"
    for f in src1 src2 src3 src4 rw.sh; do echo "write $OUT/$f /root/rw/$f"; done
    echo "rm /etc/profile"; echo "write $OUT/profile /etc/profile"; echo "sif /etc/profile mode 0100644"
} | debugfs -w -f - "$OUT/rw.hdf" >/dev/null 2>&1
sed "s#^hard_drive_0 = .*#hard_drive_0 = $OUT/rw.hdf#" fsuae/a1200-020-fast.fs-uae > "$OUT/rw.fs-uae"
printf 'wait rewrite-done 900\nsleep 3\nstop\n' > "$OUT/rw-script.txt"
ZENIX_BUILD=$BD tools/run-test.sh "$OUT/rw.fs-uae" 960 "$OUT/rw-script.txt" > "$OUT/run.log" 2>&1
debugfs -R "dump /root/rw/out.txt $OUT/out.txt" "$OUT/rw.hdf" >/dev/null 2>&1
tr -d '\r' < "$OUT/out.txt" 2>/dev/null | tr '\n' ' '; echo
for c in c1 c2 c1b c3 c4 c5 c6 c7; do
    grep -qx "$c=0" "$OUT/out.txt" 2>/dev/null
    check "on the Amiga: $c read back as written (cmp)" $?
done
ok=0
for p in "q2.raw src4" "q4.raw src1"; do
    set -- $p
    debugfs -R "dump /root/rw/zs/$1 $OUT/$1" "$OUT/rw.hdf" >/dev/null 2>&1
    cmp -s "$OUT/$1" "$OUT/$2" || ok=1
done
check "on the PC: the files on the image are their sources (debugfs)" $ok
e2fsck -fn "$OUT/rw.hdf" > "$OUT/e2fsck.log" 2>&1
check "the host's e2fsck finds the root clean" $?
exit $((1 - pass))
