#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Host tests of the ext2 code (kernel/ext2.c + user/fsd.c, fsck.ext2, mkfs.ext2 built for the PC with tools/host/):
#   - what is mounted: modern mke2fs ext2 (1 KB and 4 KB blocks) read-write, ext3 read-only, ext4 refused, errors
#     read-only, unknown read-only feature read-only; the root rule refuses all but plain writable ext2;
#   - a workload on revision 0 and modern ext2 (fast/slow symlinks removed, hard links, an htree directory changed,
#     a big file) and host e2fsck -fn clean afterwards; the same with the small block cache of a machine without fast
#     RAM (DESIGN D18): the same answers;
#   - an open file that is unlinked keeps its data until the close, and its number is not reused meanwhile;
#   - the permission rules of audit D: set-group-id directories, a non-owner write clears set-user-id, utimes, chmod
#     and set-group-id, O_EXCL, and that raw messages from a user (not from the kernel) are refused;
#   - a rename cut by a power cut after every block write leaves at worst a leak (e2fsck -fn);
#   - fsck.ext2 against host e2fsck on damaged images; mkfs.ext2 results checked by e2fsck;
#   - a 1 MB copy in 1 KB pieces read back the same, FS_BMAP's runs read off the image (holes as zeros), a copy that
#     does not fit ends with ENOSPC (d29 16.23);
#   - audit 2026-12-24 FS-01: a damaged bitmap, block pointer or name never reaches the volume's own tables;
#   - the names the server remembers against a model of the tree (tools/ext2-names.py);
#   - a bounded fuzz loop: randomly damaged images must never crash the server (AddressSanitizer build).
# usage: tools/ext2-host-test.sh [fuzz-rounds]     (default 150; memory: one small image at a time)
cd "$(dirname "$0")/.." || exit 1
ROUNDS=${1:-150}
T=$(mktemp -d "${TMPDIR:-/tmp}/zext2.XXXXXX")
trap 'rm -rf $T' EXIT
CF="-m32 -D_FILE_OFFSET_BITS=64 -DZHOST -DFSD -std=gnu11 -O1 -g -Wall -Wno-format-truncation"
SAN="-fsanitize=address,undefined -fno-omit-frame-pointer"
gcc $CF -o $T/fsd tools/host/fsd-host.c tools/host/hostdisk.c kernel/ext2.c || { echo "FAIL build fsd-host"; exit 1; }
gcc $CF $SAN -o $T/fsd-asan tools/host/fsd-host.c tools/host/hostdisk.c kernel/ext2.c || { echo "FAIL build fsd-host (asan)"; exit 1; }
gcc $CF $SAN -o $T/fsck user/fsck_ext2.c tools/host/hostdisk.c kernel/ext2.c || { echo "FAIL build fsck"; exit 1; }
gcc $CF -o $T/mkfs user/mkfs_ext2.c tools/host/hostdisk.c || { echo "FAIL build mkfs"; exit 1; }
pass=0; fail=0
check() { if [ "$2" = ok ]; then echo "PASS $1"; pass=$((pass+1)); else echo "FAIL $1"; fail=$((fail+1)); fi; }
fsd() { HOSTDISK=$1 $T/fsd < $2 > $3 2>&1; grep '^unmarked-writes' $3 | sed "s#^#$(basename $2): #" >> $T/unmarked; }   # (D17: never)
clean() { e2fsck -fn "$1" > $T/e2fsck.log 2>&1; }

# ---- 1. what is mounted ----
mk() { rm -f $T/$1.img; mke2fs -q -F "${@:3}" $T/$1.img $2 || exit 1; }
mk plain 8M -t ext2
mk plain4k 32M -t ext2 -b 4096
mk rev0 8M -t ext2 -E revision=0 -b 1024
mk ext3 8M -t ext3
mk ext4 8M -t ext4
mk errors 8M -t ext2; debugfs -w -R "ssv state 3" $T/errors.img >/dev/null 2>&1
mk nlink 8M -t ext2 -O dir_nlink
printf 'mount\n' > $T/m.txt; printf 'mount root\n' > $T/mr.txt
for v in plain:"mount -> 0$" plain4k:"mount -> 0$" rev0:"mount -> 0$" ext3:"mount -> 0 readonly" ext4:"mount -> -1" \
         errors:"mount -> 0 readonly" nlink:"mount -> 0 readonly"; do
    img=${v%%:*}; want=${v#*:}
    fsd $T/$img.img $T/m.txt $T/out; grep -q "$want" $T/out && check "mount $img: '$want'" ok || { check "mount $img: '$want'" bad; cat $T/out; }
done
grep -q "extent 64bit flex_bg" <(HOSTDISK=$T/ext4.img $T/fsd < $T/m.txt 2>&1) && check "ext4 refusal names the features" ok || check "ext4 refusal names the features" bad
grep -q "journal" <(HOSTDISK=$T/ext3.img $T/fsd < $T/m.txt 2>&1) && check "ext3 read-only says why (journal)" ok || check "ext3 read-only says why" bad
for img in ext3 errors nlink ext4; do
    fsd $T/$img.img $T/mr.txt $T/out; grep -q "mount -> -1" $T/out && check "root rule refuses $img" ok || check "root rule refuses $img" bad
done
fsd $T/plain.img $T/mr.txt $T/out; grep -q "mount -> 0$" $T/out && check "root rule accepts modern ext2" ok || check "root rule accepts modern ext2" bad
# a read-only mount writes nothing
cp $T/ext3.img $T/ro.img; sum1=$(sha256sum < $T/ro.img)
printf 'mount\nopen /x wc\nmkdir /d\nopen /lost+found r\nls /\n' > $T/w.txt
fsd $T/ro.img $T/w.txt $T/out
[ "$sum1" = "$(sha256sum < $T/ro.img)" ] && grep -q "open -> -30" $T/out && grep -q "mkdir -> -30" $T/out && check "read-only mount: writes refused (EROFS), image unchanged" ok || { check "read-only mount: writes refused, image unchanged" bad; cat $T/out; }

# the "needs a check" mark of a restart after a crash mid-request (D11 5.4, audit A14: errno values, not -1)
cp $T/plain.img $T/uc.img; printf 'mount\nunclean\n' > $T/uc.txt; fsd $T/uc.img $T/uc.txt $T/out
grep -q "unclean -> 0" $T/out && dumpe2fs -h $T/uc.img 2>/dev/null | grep -q '^Filesystem state: *not clean' && check "the needs-a-check mark: 0, and the host sees the volume not clean" ok || { check "the needs-a-check mark: 0, and the host sees the volume not clean" bad; cat $T/out; }
cp $T/ext3.img $T/uc.img; fsd $T/uc.img $T/uc.txt $T/out
grep -q "unclean -> -30" $T/out && check "... on a read-only mount it is refused with -EROFS" ok || { check "... on a read-only mount it is refused with -EROFS" bad; cat $T/out; }
# FS_MARK (DESIGN D15: zup marks the root "needs a check" while it installs): the state before is answered ("needed no
# check": 1); FS_MARK 0 takes the mark back and the volume is clean again at once (DESIGN D17 5)
cp $T/plain.img $T/uc.img; printf 'mount\nmark 1\nmark 1\nstate\nmark 0\nstate\n' > $T/mk.txt; fsd $T/uc.img $T/mk.txt $T/out
grep -q "^mark -> 1$" $T/out && [ "$(grep -c '^mark -> 0$' $T/out)" = 2 ] && grep -q '^state -> 0 ' $T/out && grep -q '^state -> 1 ' $T/out &&
    dumpe2fs -h $T/uc.img 2>/dev/null | grep -q '^Filesystem state: *clean' && clean $T/uc.img &&
    check "FS_MARK 1: the state before (clean, then not), marked on the disk; FS_MARK 0: clean again (e2fsck -fn agrees)" ok || { check "FS_MARK 1 / 0" bad; cat $T/out; }
# a volume that was not clean when it was mounted needs a check: FS_MARK 0 does not clear that (D17 5)
printf 'mount\nmark 1\n' > $T/mk.txt; fsd $T/uc.img $T/mk.txt $T/out
printf 'mount\nmark 0\nsync\n' > $T/mk.txt; fsd $T/uc.img $T/mk.txt $T/out
grep -q "^mark -> 0$" $T/out && dumpe2fs -h $T/uc.img 2>/dev/null | grep -q '^Filesystem state: *not clean' &&
    check "FS_MARK 0 on a volume mounted not clean: it answers 0 and the volume stays marked" ok || { check "FS_MARK 0 on a volume mounted not clean" bad; cat $T/out; }
rm -f $T/uc.img

# ---- 2. a workload, then host e2fsck ----
cat > $T/work.txt <<'EOF'
mount
mkdir /d
open /d/f wc
write %1 0 hello
symlink /etc/motd /d/fast
symlink /a/very/long/target/that/does/not/fit/in/the/sixty/bytes/of/an/inode/xxxxxxxx /d/slow
readlink /d/fast
readlink /d/slow
link /d/f /d/hard
unlink /d/fast
unlink /d/slow
unlink /d/hard
mkdir /d/sub
rmdir /d/sub
open /big wc
write %2 0 @300000
read %2 299990 20
rename /big /d/big2
stat /d/big2
ls /idx
unlink /idx/n17
unlink /idx/n99
open /idx/new1 wc
mkdir /idx/newdir
rename /idx/n5 /idx/renamed
ls /d
EOF
mkdir -p $T/src/idx; for i in $(seq 1 400); do echo $i > $T/src/idx/n$i; done
for img in rev0 plain plain4k; do
    rm -f $T/w-$img.img
    case $img in rev0) o="-E revision=0 -b 1024";; plain) o="";; plain4k) o="-b 4096";; esac
    mke2fs -q -F -t ext2 $o -d $T/src $T/w-$img.img 16M || exit 1
    [ $img = rev0 ] || e2fsck -fyD $T/w-$img.img >/dev/null 2>&1    # index the big directory (htree)
    [ $img = plain ] && { debugfs -R "stat /idx" $T/w-$img.img 2>/dev/null | grep -q "Flags: 0x1000" && check "the test directory is an htree (dir_index) directory" ok || check "the test directory is an htree directory" bad; }
    cp $T/w-$img.img $T/s-$img.img                    # (the same image for the small cache's run below)
    fsd $T/w-$img.img $T/work.txt $T/out
    sed -i "/^ls -> /s/^\(.\{60\}\).*/\1.../" $T/out
    ok=ok
    grep -q "readlink -> 9 /etc/motd" $T/out || ok=bad
    grep -q "readlink -> 77 /a/very" $T/out || ok=bad
    grep -q "read -> 10 bcdefghijk" $T/out || ok=bad
    grep -q "size 300000" $T/out || ok=bad
    grep -q "damaged" $T/out && ok=bad
    grep -E "^(unlink|rmdir|rename|link|mkdir|symlink) -> -" $T/out && ok=bad
    check "workload on $img ext2 (symlinks, links, big file, htree directory)" $ok
    [ $ok = ok ] || cat $T/out
    clean $T/w-$img.img && check "host e2fsck -fn clean after the workload ($img)" ok || { check "host e2fsck -fn clean after the workload ($img)" bad; cat $T/e2fsck.log; }
    cp $T/out $T/out-$img
done
# the small block cache of a machine without fast RAM (DESIGN D18: 24 KB, at least 12 blocks): the same answers, the
# same image
for img in plain plain4k; do
    HOSTDISK_NOFAST=1 fsd $T/s-$img.img $T/work.txt $T/out
    sed -i "/^ls -> /s/^\(.\{60\}\).*/\1.../" $T/out
    cmp -s $T/out $T/out-$img && clean $T/s-$img.img && check "the small cache (no fast RAM): the workload's answers the same, e2fsck -fn clean ($img)" ok ||
        { check "the small cache (no fast RAM): the workload's answers the same, e2fsck -fn clean ($img)" bad; diff $T/out-$img $T/out | head; }
done
debugfs -R "stat /idx" $T/w-plain.img 2>/dev/null | grep -q "Flags: 0x0" && check "a changed htree directory lost its index flag" ok || check "a changed htree directory lost its index flag" bad

# ---- fix-ext2 (2026-12-20): a file written right after another is read back as written, never with the older
# file's bytes - after a delete, a rename over a file and an O_TRUNC rewrite, in pieces that cross 1 KB and 4 KB blocks
# (800, 3200 as a screen dump's rows; 777, 1601, 1), with the large and the small block cache; e2fsck clean after
cat > $T/rw.txt <<'EOS'
mount
mkdir /zs
fillw /zs/q1.raw 480000+3200+1
fillw /zs/q2.raw 480000+800+2
fillc /zs/q2.raw 480000+800+2
fillc /zs/q1.raw 480000+3200+1
fillw /zs/q2.raw 300001+777+3
fillc /zs/q2.raw 300001+777+3
unlink /zs/q1.raw
fillw /zs/q3.raw 480000+1601+4
fillc /zs/q3.raw 480000+1601+4
rename /zs/q3.raw /zs/q2.raw
fillw /zs/q4.raw 200000+3200+5
fillc /zs/q4.raw 200000+3200+5
fillc /zs/q2.raw 480000+1601+4
fillw /zs/q5.raw 5000+1+6
fillc /zs/q5.raw 5000+1+6
sync
EOS
for img in plain plain4k; do
    case $img in plain) o="-b 1024";; plain4k) o="-b 4096";; esac
    for nf in "" 1; do
        rm -f $T/rw.img; mke2fs -q -F -t ext2 $o $T/rw.img 16M || exit 1
        HOSTDISK_NOFAST=$nf fsd $T/rw.img $T/rw.txt $T/rw.out
        if [ "$(grep -c '^fill[wc] -> ok' $T/rw.out)" = 13 ] && ! grep -q 'differs\|fill[wc] -> -' $T/rw.out && clean $T/rw.img; then
            check "fix-ext2 ($img${nf:+, the small cache}): files written after a delete, a rename over one and a rewrite read back as written" ok
        else
            check "fix-ext2 ($img${nf:+, the small cache}): a file read back wrong: $(grep 'differs\|fill[wc] -> -' $T/rw.out | head -3 | tr '\n' ' ')" bad
        fi
    done
done

# ---- audit 2026-12-24 FS-01: a block or inode number from a damaged disk never reaches the volume's own tables ----
# One wrong bitmap bit or block pointer named a block of the inode table: the next write zero-filled it, an rm freed it,
# and every answer was "done". Now nothing is written there, the request fails with EIO, and the server serves the
# volume read-only from then on (EROFS) until fsck.ext2 has seen it. Each case: the tables' bytes before and after.
m01() { rm -f $T/m.img; mke2fs -q -F -t ext2 -b 1024 -N 256 $T/m.img 4M || exit 1
        for i in 1 2 3 4 5 6 7 8; do echo "data$i" > $T/m$i.txt; debugfs -w -R "write $T/m$i.txt f$i" $T/m.img >/dev/null 2>&1; done
        head -c 40000 /dev/urandom > $T/mbig; debugfs -w -R "write $T/mbig big" $T/m.img >/dev/null 2>&1
        IT=$(dumpe2fs $T/m.img 2>/dev/null | sed -n 's/^ *Inode table at \([0-9]*\)-.*/\1/p' | head -1); TB=$((IT + 1)); }
files01() { for i in 2 3 4 5 6 7 8; do [ "$(debugfs -R "cat f$i" $T/m.img 2>/dev/null)" = "data$i" ] || return 1; done; }
t01() {     # t01 NAME SCRIPT WANT-IN-OUTPUT...: the inode-table block the damage names unchanged, the other files whole
    local name=$1; printf "$2" > $T/m.txt; shift 2
    local t0; t0=$(dd if=$T/m.img bs=1024 skip=$TB count=1 2>/dev/null | sha256sum)
    fsd $T/m.img $T/m.txt $T/out
    local ok=ok w
    [ "$t0" = "$(dd if=$T/m.img bs=1024 skip=$TB count=1 2>/dev/null | sha256sum)" ] || ok=bad
    files01 || ok=bad
    for w in "$@"; do grep -q -- "$w" $T/out || ok=bad; done
    check "FS-01: $name" $ok; [ $ok = ok ] || cat $T/out
}
m01; debugfs -w -R "freeb $TB" $T/m.img >/dev/null 2>&1
t01 "a bitmap bit cleared over the inode table: the next write gets none of it (EIO), then the volume is read-only" \
    'mount\nopen /new wc\nwrite %%1 0 @3000\nclose %%1\nopen /x wc\nmkdir /d\n' "tables is free: $TB" '^write -> -5' '^open -> -30' '^mkdir -> -30'
e2fsck -fn $T/m.img > $T/e2fsck.log 2>&1; python3 -I tools/e2safe.py $T/e2fsck.log > $T/e2safe.out
[ "$(cat $T/e2safe.out)" = "in use but marked free: Block bitmap differences:  +$TB" ] && check "FS-01: ... and e2fsck finds the bit that was wrong before, and besides it at worst leaks" ok || { check "FS-01: e2fsck after the bitmap case" bad; cat $T/e2safe.out; }
m01; debugfs -w -R "sif f1 block[0] $TB" $T/m.img >/dev/null 2>&1
t01 "a file's first block set to an inode-table block: a write to it is EIO, nothing reaches the table" \
    'mount\nopen /f1 w\nwrite %%1 0 @1024\nclose %%1\n' "outside the data area: $TB" '^write -> -5'
m01; debugfs -w -R "sif f1 block[0] $TB" $T/m.img >/dev/null 2>&1
t01 "... and removing that file does not free the table's block" 'mount\nunlink /f1\nopen /n1 wc\nwrite %%1 0 @9000\n' "outside the data area: $TB"
debugfs -R "testb $TB" $T/m.img 2>/dev/null | grep -q "marked in use" && check "FS-01: ... its bitmap bit is still set" ok || check "FS-01: the table block's bitmap bit after the rm" bad
m01; debugfs -w -R "sif big block[IND] $TB" $T/m.img >/dev/null 2>&1
t01 "a file's indirect block set to an inode-table block: reading through it is EIO" \
    'mount\nopen /big rw\nread %%1 20000 16\n' "outside the data area: $TB" '^read -> -5'
m01; debugfs -w -R "sif big block[IND] $TB" $T/m.img >/dev/null 2>&1
t01 "... a write through it is EIO and leaves the table alone" \
    'mount\nopen /big rw\nwrite %%1 20000 @2000\nclose %%1\nunlink /big\n' "outside the data area: $TB" '^write -> -5'
m01; debugfs -w -R "sif big block[IND] $TB" $T/m.img >/dev/null 2>&1
t01 "... the rm alone: the table is not read as a list of blocks to free" 'mount\nunlink /big\n' "outside the data area: $TB"
m01; debugfs -w -R "sif f1 block[0] 1" $T/m.img >/dev/null 2>&1; s0=$(dd if=$T/m.img bs=1024 skip=2 count=1 2>/dev/null | sha256sum)
t01 "a file's block set to the superblock's: write and rm are refused" 'mount\nopen /f1 w\nwrite %%1 0 @1024\nclose %%1\nunlink /f1\n' '^write -> -5'
[ "$s0" = "$(dd if=$T/m.img bs=1024 skip=2 count=1 2>/dev/null | sha256sum)" ] && dumpe2fs -h $T/m.img 2>/dev/null | grep -q '^Block count: *4096' &&
    check "FS-01: ... the superblock still reads, the group table is unchanged" ok || check "FS-01: superblock and group table after a write to a file that names them" bad
m01; debugfs -w -R "ln <7> /resize" $T/m.img >/dev/null 2>&1; r0=$(debugfs -R "stat <7>" $T/m.img 2>/dev/null | sha256sum)
t01 "a name for a reserved inode (the resize inode): it cannot be opened or removed" 'mount\nopen /resize w\nunlink /resize\n' 'directory entry' '^open -> -5'
[ "$r0" = "$(debugfs -R "stat <7>" $T/m.img 2>/dev/null | sha256sum)" ] && check "FS-01: ... the resize inode unchanged" ok || check "FS-01: the resize inode unchanged" bad
m01; debugfs -w -R "freei f3" $T/m.img >/dev/null 2>&1
t01 "an inode bitmap bit cleared over a file in use: a new file does not take its inode" 'mount\nopen /new wc\nwrite %%1 0 fresh\n' 'inode in use is free'
# a superblock or group table that does not add up is refused at the mount
m01; printf 'mount\n' > $T/m.txt
cp $T/m.img $T/m2.img; debugfs -w -R "ssv blocks_count 8192" $T/m2.img >/dev/null 2>&1
fsd $T/m2.img $T/m.txt $T/out; grep -q "mount -> -1" $T/out && grep -q "larger than its partition" $T/out && check "FS-01: a superblock that says the volume is larger than its device is refused" ok || { check "FS-01: a volume larger than its device" bad; cat $T/out; }
cp $T/m.img $T/m2.img; debugfs -w -R "set_bg 0 block_bitmap $TB" $T/m2.img >/dev/null 2>&1
fsd $T/m2.img $T/m.txt $T/out; grep -q "mount -> -1" $T/out && grep -q "damaged group table" $T/out && check "FS-01: a group whose bitmap lies inside its inode table is refused" ok || { check "FS-01: a bitmap inside the inode table" bad; cat $T/out; }
cp $T/m.img $T/m2.img; debugfs -w -R "set_bg 0 inode_bitmap 2" $T/m2.img >/dev/null 2>&1
fsd $T/m2.img $T/m.txt $T/out; grep -q "mount -> -1" $T/out && grep -q "damaged group table" $T/out && check "FS-01: a group whose bitmap lies inside the group table is refused" ok || { check "FS-01: a bitmap inside the group table" bad; cat $T/out; }
rm -f $T/m.img $T/m2.img

# ---- a 1 MB copy compared, FS_BMAP's runs read off the image, a copy that does not fit (d29 16.23; 2026-11-14:
# tools/ide-speed-test.sh's 1 MB copy on the ext2 root failed with the disk full, which showed only as a wrong SHA-256)
mkdir -p $T/bsrc
python3 -c "
import struct, sys
open(sys.argv[1], 'wb').write(b''.join(struct.pack('>I', 0x6D000000 ^ (i * 2654435761 & 0xFFFFFFFF)) for i in range(262144)))
f = open(sys.argv[2], 'wb'); f.write(b'head' * 1024); f.seek(200000); f.write(b'tail' * 1024); f.close()
" $T/bsrc/big1m $T/bsrc/sparse
for img in plain plain4k; do
    case $img in plain) o="-b 1024";; plain4k) o="-b 4096";; esac
    rm -f $T/b-$img.img
    mke2fs -q -F -t ext2 $o -d $T/bsrc $T/b-$img.img 8M || exit 1
    printf 'mount\ncopy /big1m /c1m\nbmap /big1m %s\nbmap /sparse %s\nbmap /c1m %s\nsync\n' \
        $T/runs1 $T/runs2 $T/runs3 > $T/b.txt
    fsd $T/b-$img.img $T/b.txt $T/bout
    rm -f $T/c1m.out; debugfs -R "dump /c1m $T/c1m.out" $T/b-$img.img >/dev/null 2>&1   # the host reads the copy
    grep -q '^copy -> 0 1048576$' $T/bout && cmp -s $T/c1m.out $T/bsrc/big1m && check "a 1 MB copy in 1 KB pieces reads back the same ($img)" ok ||
        { check "a 1 MB copy in 1 KB pieces reads back the same ($img)" bad; cat $T/bout; }
    clean $T/b-$img.img && check "host e2fsck -fn clean after the copy ($img)" ok || { check "host e2fsck -fn clean after the copy ($img)" bad; cat $T/e2fsck.log; }
    # the runs, read straight off the image, give each file's bytes (holes as zeros)
    python3 - $T/b-$img.img $T/runs1 $T/bsrc/big1m $T/runs2 $T/bsrc/sparse $T/runs3 $T/bsrc/big1m > $T/rcheck <<'PY'
import sys
img = open(sys.argv[1], 'rb')
for rf, want in zip(sys.argv[2::2], sys.argv[3::2]):
    w = open(want, 'rb').read(); got = b''; holes = 0
    for line in open(rf):
        lba, n = map(int, line.split())
        if lba == 0xFFFFFFFF: got += bytes(512 * n); holes += 1
        else: img.seek(lba * 512); got += img.read(512 * n)
    print(rf.split('/')[-1], 'same' if got[:len(w)] == w and len(got) == (len(w) + 511) // 512 * 512 else 'DIFFERENT', 'holes', holes)
PY
    grep -q '^runs1 same' $T/rcheck && grep -q '^runs2 same holes [1-9]' $T/rcheck && grep -q '^runs3 same' $T/rcheck &&
        grep -q '^bmap -> 0 [0-9]* 2048$' $T/bout &&
        check "FS_BMAP's runs read off the image give the file, a hole as zeros, the copy's too ($img)" ok ||
        { check "FS_BMAP's runs read off the image give the file, a hole as zeros, the copy's too ($img)" bad; cat $T/rcheck; grep bmap $T/bout; }
done
# audit 2026-12-24 FS-06: every data block cost six block writes (bitmap, zero-fill, two counts, its number, the data).
# Now: the data, and once a request the bitmap, the block of block numbers and the inode; the counts at the umount
for img in plain plain4k; do
    case $img in plain) o="-b 1024"; one=2200; pieces=8600;; plain4k) o="-b 4096"; one=2300; pieces=21000;; esac
    rm -f $T/w6.img; mke2fs -q -F -t ext2 $o -d $T/bsrc $T/w6.img 8M || exit 1
    printf 'mount\nwrites\nopen /new wc\nwrite %%1 0 @1048576\nclose %%1\nquit\nwrites\n' > $T/w6.txt; fsd $T/w6.img $T/w6.txt $T/out
    w=($(grep '^writes -> ' $T/out | awk '{print $3}')); n1=$((w[1] - w[0]))
    rm -f $T/w6.img; mke2fs -q -F -t ext2 $o -d $T/bsrc $T/w6.img 8M || exit 1
    printf 'mount\nwrites\ncopy /big1m /c1m\nquit\nwrites\n' > $T/w6.txt; fsd $T/w6.img $T/w6.txt $T/out
    w=($(grep '^writes -> ' $T/out | awk '{print $3}')); n2=$((w[1] - w[0]))
    [ $n1 -le $one ] && [ $n2 -le $pieces ] && clean $T/w6.img && check "FS-06 ($img): 1 MB written in one request costs $n1 sectors (2048 of data), copied in 1 KB pieces $n2; e2fsck clean" ok ||
        { check "FS-06 ($img): 1 MB in one request $n1 sectors (at most $one), in 1 KB pieces $n2 (at most $pieces)" bad; cat $T/e2fsck.log | head -5; }
done

# a copy that does not fit (the first fits): refused with ENOSPC (-28) part way, never answered as done; the volume clean after
python3 -c "import sys; open(sys.argv[1], 'wb').write(b'fill' * (384 * 1024))" $T/bsrc/fill   # (not zeros: no holes)
rm -f $T/f.img; mke2fs -q -F -t ext2 -b 1024 -d $T/bsrc $T/f.img 4M || exit 1
printf 'mount\ncopy /big1m /c1m\ncopy /big1m /c2m\nsync\n' > $T/b.txt
fsd $T/f.img $T/b.txt $T/bout
grep -q '^copy -> 0 1048576$' $T/bout && grep -q '^copy -> -28 ' $T/bout && clean $T/f.img && check "a copy the volume has no room for ends with ENOSPC, the volume clean" ok ||
    { check "a copy the volume has no room for ends with ENOSPC, the volume clean" bad; cat $T/bout; }

# ---- bench's create/delete: every request is on the disk when it is answered (write-through, no sync) ----
# (the PiStorm bench showed 25 us per create on the SD card, too fast for that: this checks the server's side)
{ echo mount; echo mkdir /bench; echo writes
  for i in $(seq 10 59); do echo "open /bench/f$i wc"; echo "write %$((i-9)) 0 hello"; echo "close %$((i-9))"; done; echo writes
  for i in $(seq 10 59); do echo "unlink /bench/f$i"; done; echo writes; echo "open /bench/last wc"; echo "write %51 0 kept"; echo crash; } > $T/wt.txt
cp $T/plain.img $T/wt.img
fsd $T/wt.img $T/wt.txt $T/out                  # ends without sync or quit: the power goes ("crash")
w=($(grep '^writes -> ' $T/out | awk '{print $3}'))
cs=$(( (w[1] - w[0]) / 50 )); ds=$(( (w[2] - w[1]) / 50 ))
# (audit 2026-12-24 FS-06: the free counts wait for the quiet second, so e2fsck may find them - and only them - behind)
e2fsck -fn $T/wt.img > $T/e2fsck.log 2>&1
[ "$(debugfs -R 'cat /bench/last' $T/wt.img 2>/dev/null)" = kept ] && ! debugfs -R 'ls /bench' $T/wt.img 2>/dev/null | grep -q f10 \
    && ! grep -vE '^(Pass |e2fsck |$|Fix\? no|Free (blocks|inodes) count wrong|Directories count wrong|.*WARNING: Filesystem still has errors|.* files \()' $T/e2fsck.log | grep -q . \
    && ! grep -qE ' -> -[0-9]' $T/out \
    && check "50 creates and deletes are on the image when answered, no sync: only the free counts may be behind ($cs sectors per create, $ds per delete)" ok \
    || { check "creates and deletes written through" bad; cat $T/e2fsck.log; }
[ $cs -le 12 ] && [ $ds -le 8 ] && check "FS-06: a file created and 5 bytes written costs at most 6 block writes (two bitmaps, the inode twice, the directory, the data), its delete 4 ($cs, $ds sectors)" ok || check "FS-06: $cs sectors per create, $ds per delete" bad

# ---- audit 2026-12-24 FS-09: a directory place that is not the start of an entry (a program's lseek) is refused ----
# (12 is "..": an entry; 20 is inside its name's padding, 1028 inside the second block's first name)
printf 'mount\nlsat /idx 12\nlsat /idx 20\nlsat /idx 1028\nlsat /idx 1024\nls /idx\n' > $T/ra.txt
fsd $T/w-plain.img $T/ra.txt $T/out
[ "$(grep -c '^lsat -> 1 ' $T/out)" = 2 ] && [ "$(grep -c '^lsat -> -22' $T/out)" = 2 ] && ! grep -q damaged $T/out && grep -q '^ls -> .* n400' $T/out &&
    check "FS-09: readdir at a place inside an entry is -EINVAL (no damage said, the volume stays writable), at an entry's start it reads" ok || { check "FS-09: readdir at a place inside an entry" bad; cut -c1-200 $T/out; }

# ---- audit 2026-12-24 FS-08: names of more than 63 bytes (a volume written on a PC) ----
# They were listed cut to 63 bytes: a name that opened nothing, so rm -r of their directory could not finish. Now
# listed as START~INODE (hexadecimal), and that name opens, renames and removes them
L1=a-very-long-file-name-of-seventy-two-bytes-0123456789-0123456789-0123456.txt
L2=$(printf 'r\303\244ksm\303\266rg\303\245s-%.0s' 1 2 3 4 5 6)and-more        # UTF-8: the cut may not split a character
mkdir -p $T/ln/dir/$L2; echo long-one > $T/ln/dir/$L1; echo inner > $T/ln/dir/$L2/inner; echo short > $T/ln/dir/short
rm -f $T/ln.img; mke2fs -q -F -t ext2 -b 1024 -d $T/ln $T/ln.img 4M || exit 1
i1=$(printf '%x' $(debugfs -R "stat /dir/$L1" $T/ln.img 2>/dev/null | sed -n 's/^Inode: \([0-9]*\).*/\1/p'))
i2=$(printf '%x' $(debugfs -R "stat /dir/$L2" $T/ln.img 2>/dev/null | sed -n 's/^Inode: \([0-9]*\).*/\1/p'))
A1="${L1:0:$((62 - ${#i1}))}~$i1"
A2=$(python3 -c "import sys; b = sys.argv[1].encode()[:62 - len(sys.argv[2])]; print(b.decode(errors='ignore') + '~' + sys.argv[2])" "$L2" $i2)
printf 'mount\nls /dir\nopen /dir/%s r\nread %%1 0 20\nstat /dir/%s\nopen /dir/%s r\nopen /dir/%s/inner r\nread %%3 0 20\nrename /dir/%s /dir/renamed\nunlink /dir/%s/inner\nrmdir /dir/%s\nunlink /dir/%s\nunlink /dir/renamed\nls /dir\nunlink /dir/short\nrmdir /dir\nquit\n' \
    "$A1" "$A1" "$L1" "$A2" "$A1" "$A2" "$A2" "$A1" > $T/ln.txt
fsd $T/ln.img $T/ln.txt $T/out
grep -q "^ls -> .* $A1 " $T/out && grep -q "^ls -> .* $A2 " $T/out && grep -q '^read -> 9 long-one' $T/out && grep -q '^read -> 6 inner' $T/out &&
    [ "$(grep -c '^open -> [0-9]' $T/out)" = 3 ] && grep -q '^rename -> 0' $T/out && [ "$(grep -c '^unlink -> 0' $T/out)" = 3 ] && grep -q '^unlink -> -2' $T/out &&
    [ "$(grep -c '^rmdir -> 0' $T/out)" = 2 ] && grep -q '^ls -> \. \.\. short (' $T/out && clean $T/ln.img &&
    check "FS-08: names of 72 and 96 bytes are listed as START~INODE (whole UTF-8 characters); that name and the full name open them; rename, rm and rmdir work; e2fsck clean" ok ||
    { check "FS-08: names over 63 bytes" bad; cat $T/out; echo "$A1 $A2"; }

# ---- audit 2026-12-24 FS-04: umount learns that the last save failed (FS_QUIT's answer) ----
cp $T/plain.img $T/q.img; printf 'mount\nopen /a wc\nwrite %%1 0 hello\ncut 0\nquit\n' > $T/q.txt; fsd $T/q.img $T/q.txt $T/out
grep -q '^quit -> -5' $T/out && check "FS-04: FS_QUIT answers -EIO when the counts held back could not be written" ok || { check "FS-04: FS_QUIT after a failed write" bad; cat $T/out; }
cp $T/plain.img $T/q.img; printf 'mount\nopen /a wc\nwrite %%1 0 hello\nquit\n' > $T/q.txt; fsd $T/q.img $T/q.txt $T/out
grep -q '^quit -> 0' $T/out && clean $T/q.img && dumpe2fs -h $T/q.img 2>/dev/null | grep -q '^Filesystem state: *clean' && check "FS-04: ... and 0 when everything is on the disk (the volume clean)" ok || { check "FS-04: FS_QUIT when all is well" bad; cat $T/out; }

# ---- C1: removing fast symlinks frees nothing ----
cp $T/rev0.img $T/sym.img
free0=$(dumpe2fs -h $T/sym.img 2>/dev/null | awk '/^Free blocks/ {print $3}')
{ echo mount; for i in $(seq 1 30); do echo "symlink /etc/x$i-abcdefgh /s$i"; done; for i in $(seq 1 30); do echo "unlink /s$i"; done; } > $T/sym.txt
fsd $T/sym.img $T/sym.txt $T/out
free1=$(dumpe2fs -h $T/sym.img 2>/dev/null | awk '/^Free blocks/ {print $3}')
! grep -q damaged $T/out && [ "$free0" = "$free1" ] && clean $T/sym.img && check "rm of 30 fast symlinks: no block freed, e2fsck clean" ok || { check "rm of fast symlinks" bad; cat $T/e2fsck.log; }

# ---- a folder's date: every new, removed or moved name sets it ----
cp $T/plain.img $T/date.img
{ printf 'mount\nmkdir /d\nopen /t wc\nclose %%1\n'
  for op in 'open /d/a wc\nclose %%2' 'link /t /d/b' 'symlink x /d/s' 'mkdir /d/m' 'rename /d/a /d/c' 'unlink /d/c' 'rmdir /d/m'; do printf "utimes /d 1000\\n$op\\nstat /d\\n"; done; } > $T/date.txt
fsd $T/date.img $T/date.txt $T/out
[ "$(grep -c '^stat -> 0 .* mtime 1761190000$' $T/out)" = 7 ] && clean $T/date.img && check "a folder's date is set by create, link, symlink, mkdir, rename, unlink and rmdir" ok \
    || { check "a folder's date" bad; cat $T/out; }

# ---- C5: an open file that is unlinked ----
cp $T/plain.img $T/open.img
cat > $T/o2.txt <<EOF
mount
open /f wc
write %1 0 old-data
unlink /f
fstat %1
open /g wc
write %1 0 OLD
read %1 0 8
stat /g
close %1
close %2
open /h wc
EOF
fsd $T/open.img $T/o2.txt $T/out
f=$(grep '^open -> ' $T/out | sed -n 1p | awk '{print $3}'); g=$(grep '^open -> ' $T/out | sed -n 2p | awk '{print $3}')
grep -q "fstat -> 0 ino $f .* links 0" $T/out && [ "$g" != "$f" ] && grep -q "read -> 8 OLD-data" $T/out && grep -q "stat -> 0 ino $g .* size 0 " $T/out \
    && check "unlinked open file: still readable/writable, number not reused, new file untouched" ok || { check "unlinked open file" bad; cat $T/out; }
h=$(grep '^open -> ' $T/out | sed -n 3p | awk '{print $3}')
[ "$h" = "$f" ] && clean $T/open.img && check "unlinked open file freed at the last close, e2fsck clean" ok || { check "freed at the last close" bad; cat $T/e2fsck.log; }
cp $T/plain.img $T/open2.img
printf "mount\nopen /f wc\nwrite %%1 0 x\nunlink /f\n" > $T/o3.txt
fsd $T/open2.img $T/o3.txt $T/out
e2fsck -fn $T/open2.img > $T/e2fsck.log 2>&1; grep -q "Inode bitmap differences: *-$f" $T/e2fsck.log && check "a crash while an unlinked file is open leaves an inode e2fsck reclaims" ok || { check "crash with an unlinked open file" bad; cat $T/e2fsck.log; }

# ---- D: permission rules of the server (kernel/fsperm.h) and who may talk to it ----
cp $T/plain.img $T/perm.img
cat > $T/perm.txt <<'EOF'
mount
mkdir /sg
chmod /sg 2777
as 1000 100
open /sg/f wc
mkdir /sg/d
stat /sg/f
stat /sg/d
as 0 0
mkdir /pub
chmod /pub 777
open /pub/prog wc
chmod /pub/prog 6777
as 1000 100
open /pub/prog w
write %3 0 changed
stat /pub/prog
utimes /pub/prog 12345
utimes /pub/prog now
as 0 0
utimes /pub/prog 12345
stat /pub/prog
as 1001 200
open /pub/own wc
as 0 0
chown /pub/own 1001 0
as 1001 200
chmod /pub/own 2755
stat /pub/own
as 0 0
open /x1 wcx
open /x1 wcx
symlink /nowhere /dangling
open /dangling wcx
lstat /dangling
as 1000 100
raw on
open /x1 r
read 12 0 4
quit
raw off
as 0 0
raw on
stat /x1
raw off
EOF
fsd $T/perm.img $T/perm.txt $T/out
st() { grep '^stat -> ' $T/out | sed -n ${1}p; }
st 1 | grep -q "gid 0 " && st 2 | grep -q "mode 42755 .* gid 0 " && check "set-group-id directory: new file and directory get its group, the directory keeps the bit" ok || { check "set-group-id directory" bad; cat $T/out; }
st 3 | grep -q "mode 100777 " && check "a write by a non-owner clears set-user-id and set-group-id" ok || { check "a write by a non-owner clears set-user-id" bad; cat $T/out; }
ut=$(grep '^utimes -> ' $T/out | tr '\n' ' ')
[ "$ut" = "utimes -> -13 utimes -> 0 utimes -> 0 " ] && st 4 | grep -q "mtime 12345$" && check "utimes: a given time only for the owner and root, now also for a writer" ok || { check "utimes rules ($ut)" bad; cat $T/out; }
st 5 | grep -q "mode 100755 " && check "chmod by a non-root owner drops set-group-id for a group not theirs" ok || { check "chmod set-group-id rule" bad; cat $T/out; }
o=$(grep '^open -> ' $T/out | sed -n '5,7p' | awk '{print $3}' | tr '\n' ' ')
case "$o" in [0-9]*" -17 -17 ") check "O_EXCL: creates once, then -17; a dangling symbolic link counts as existing" ok;; *) check "O_EXCL ($o)" bad; cat $T/out;; esac
grep -q "^lstat -> 0 .* mode 120777" $T/out && check "O_EXCL left the dangling link alone" ok || check "O_EXCL left the dangling link alone" bad
[ "$(grep '^open -> ' $T/out | sed -n 8p)" = "open -> -13" ] && grep -q "^read -> -13" $T/out && grep -q "^quit -> -13" $T/out \
    && check "raw messages from a user (not from the kernel) are refused: FS_OPEN, FS_READ by inode, FS_QUIT" ok || { check "raw messages from a user refused" bad; cat $T/out; }
tail -3 $T/out | grep -q "^stat -> 0 ino" && check "raw messages from root are served" ok || { check "raw messages from root are served" bad; cat $T/out; }
clean $T/perm.img && check "host e2fsck -fn clean after the permission test" ok || { check "e2fsck after the permission test" bad; cat $T/e2fsck.log; }

# ---- supplementary groups (UMSG_GROUPS, 2026-10-31): every group the caller is in counts, as its gid does ----
cp $T/plain.img $T/grp.img
cat > $T/grp.txt <<'EOF'
mount
mkdir /g
chmod /g 777
open /g/a wc
chown /g/a 0 10
chmod /g/a 640
open /g/b wc
chown /g/b 0 20
chmod /g/b 660
open /g/c wc
chown /g/c 0 30
chmod /g/c 640
mkdir /g/d
chown /g/d 0 20
chmod /g/d 770
open /g/own wc
chown /g/own 1000 20
as 1000 100
groups 10,20
open /g/a r
open /g/a w
open /g/b rw
open /g/c r
open /g/d/new wc
chmod /g/own 2755
stat /g/own
groups
open /g/a r
open /g/b rw
open /g/d/new2 wc
EOF
fsd $T/grp.img $T/grp.txt $T/out
o=$(grep '^open -> ' $T/out | sed -n '5,$p' | awk '{print ($3 > 0) ? "ok" : $3}' | tr '\n' ' ')
[ "$o" = "ok -13 ok -13 ok -13 -13 -13 " ] && check "supplementary groups: read a 640 file of one group, write a 660 file of another, create in a 770 directory of one; none of it without them" ok || { check "supplementary groups ($o)" bad; cat $T/out; }
grep -q '^stat -> 0 .* mode 102755 ' $T/out && check "chmod keeps set-group-id for a file of one of the caller's supplementary groups" ok || { check "chmod set-group-id with a supplementary group" bad; cat $T/out; }
clean $T/grp.img && check "host e2fsck -fn clean after the groups test" ok || { check "e2fsck after the groups test" bad; cat $T/e2fsck.log; }

# ---- C7: fsck.ext2 against host e2fsck ----
# repair: fsck.ext2 -y until it says clean (at most 3 runs), then e2fsck -fn must agree
repair() {
    local img=$1 n=0 rc
    while [ $n -lt 3 ]; do
        HOSTDISK=$img $T/fsck -y hd0 > $T/fsck$n.log 2>&1; rc=$?
        [ $rc = 0 ] && break
        [ $rc = 1 ] || { echo "  fsck exit $rc"; tail -3 $T/fsck$n.log; return 1; }
        n=$((n+1))
    done
    [ $rc = 0 ] && clean $img
}
mkdir -p $T/bad/bin $T/bad/etc $T/bad/home $T/bad/many
head -c 30000 /dev/urandom > $T/bad/bin/ls; echo hello > $T/bad/etc/motd; echo readme > $T/bad/home/readme.txt
head -c 20000 /dev/urandom > $T/bad/home/big.bin
for i in $(seq 1 1100); do : > $T/bad/many/file-number-$i; done
damage() {
    debugfs -w $1 -f - >/dev/null 2>&1 <<CMDS
sif /etc/motd links_count 5
unlink /home/readme.txt
freei /bin/ls
sif /home/big.bin blocks 7
freeb 300
freei /many/file-number-700
CMDS
}
for kind in rev0 plain plain4k; do
    case $kind in rev0) o="-E revision=0 -b 1024";; plain) o="";; plain4k) o="-b 4096";; esac
    rm -f $T/f.img; mke2fs -q -F -t ext2 $o -N 2048 -d $T/bad $T/f.img 24M || exit 1
    HOSTDISK=$T/f.img $T/fsck hd0 > $T/fsck.log 2>&1 && grep -q "fsck.ext2: clean" $T/fsck.log && check "fsck.ext2: a fresh $kind volume is clean (resize inode, big directory)" ok || { check "fsck.ext2: a fresh $kind volume is clean" bad; tail -5 $T/fsck.log; }
    damage $T/f.img
    e2fsck -fn $T/f.img >/dev/null 2>&1 && { check "damage applied ($kind)" bad; continue; }
    HOSTDISK=$T/f.img $T/fsck hd0 > $T/fsck.log 2>&1; grep -q "problem(s) found" $T/fsck.log && check "fsck.ext2 finds the damage ($kind)" ok || check "fsck.ext2 finds the damage ($kind)" bad
    repair $T/f.img && check "fsck.ext2 -y repairs it, host e2fsck agrees ($kind)" ok || { check "fsck.ext2 -y repairs it ($kind)" bad; cat $T/e2fsck.log | head; }
    debugfs -R "cat /bin/ls" $T/f.img 2>/dev/null | cmp -s - $T/bad/bin/ls && check "the file whose bitmap bit was lost is kept ($kind)" ok || check "the file whose bitmap bit was lost is kept ($kind)" bad
done
# a volume with the resize inode's block and no reserved group-table blocks (mke2fs -b 4096 on 12 MB): fsck.ext2 called
# that a damaged resize inode, so it repaired nothing on such a volume (found by tools/ext2-cut-test.py, 2026-12-24)
rm -f $T/rs.img; mke2fs -q -F -t ext2 -b 4096 -N 256 -d $T/bad/home $T/rs.img 12M
HOSTDISK=$T/rs.img $T/fsck hd0 > $T/fsck.log 2>&1 && grep -q "fsck.ext2: clean" $T/fsck.log && check "fsck.ext2: a fresh 12 MB volume of 4 KB blocks (resize inode, no reserved blocks) is clean" ok || { check "fsck.ext2: a fresh 12 MB volume of 4 KB blocks is clean" bad; tail -5 $T/fsck.log; }
debugfs -w -R "sif readme.txt links_count 3" $T/rs.img >/dev/null 2>&1
repair $T/rs.img && check "fsck.ext2 -y repairs a link count on it, host e2fsck agrees" ok || { check "fsck.ext2 -y on the 12 MB volume of 4 KB blocks" bad; tail -5 $T/fsck0.log; }
# a crash while an unlinked file was open (from the C5 test above)
repair $T/open2.img && check "fsck.ext2 -y reclaims the inode of an unlinked open file after a crash" ok || check "fsck.ext2 reclaims an unlinked open file" bad
# more than 255 links (300 subdirectories)
mkdir -p $T/links; for i in $(seq 1 300); do mkdir -p $T/links/d/s$i; done
rm -f $T/l.img; mke2fs -q -F -t ext2 -E revision=0 -b 1024 -N 1024 -d $T/links $T/l.img 8M
HOSTDISK=$T/l.img $T/fsck hd0 > $T/fsck.log 2>&1 && check "fsck.ext2: a directory with 302 links is clean (16-bit counts)" ok || { check "fsck.ext2: 302 links" bad; tail -3 $T/fsck.log; }
# damage it cannot repair: two files share a block -> exit 4 and nothing written
rm -f $T/u.img; mke2fs -q -F -t ext2 -d $T/bad -N 2048 $T/u.img 24M
b=$(debugfs -R "bmap /home/big.bin 0" $T/u.img 2>/dev/null)
debugfs -w -R "sif /bin/ls block[0] $b" $T/u.img >/dev/null 2>&1; debugfs -w -R "unlink /home/readme.txt" $T/u.img >/dev/null 2>&1
sum1=$(sha256sum < $T/u.img)
HOSTDISK=$T/u.img $T/fsck -y hd0 > $T/fsck.log 2>&1; rc=$?
[ $rc = 4 ] && grep -q "nothing was changed" $T/fsck.log && [ "$sum1" = "$(sha256sum < $T/u.img)" ] && check "fsck.ext2 -y refuses a duplicate block and writes nothing" ok || { check "fsck.ext2 refuses unrepairable damage" bad; tail -3 $T/fsck.log; }
# audit 2026-12-24 FS-03: a superblock that claims 0xFFFFFFFF inodes (196611 groups of 21845, 4 KB blocks, 768 GB) made
# every per-inode array 0 or 1 bytes long and pass 1 wrote past them, also without -y. Refused now: on a device smaller
# than the superblock says (16 MB), and on one as large as it says (a sparse file) for the count alone
python3 -I - $T/nin.img <<'PY'
import struct, sys
bs = 4096; ipg = 21845; ng = 196611; bpg = 1024
img = bytearray(16 << 20); sb = bytearray(1024)
struct.pack_into("<IIIII", sb, 0, ipg * ng, ng * bpg, 0, 0, ipg * ng - 20)
struct.pack_into("<IIIIII", sb, 20, 0, 2, 2, bpg, bpg, ipg)
struct.pack_into("<HH", sb, 56, 0xEF53, 1); struct.pack_into("<I", sb, 76, 1); struct.pack_into("<IH", sb, 84, 11, 128)
img[1024:2048] = sb
for g in range(ng):
    off = bs + g * 32
    if off + 32 > len(img): img.extend(bytes(off + 32 - len(img)))
    struct.pack_into("<III", img, off, g * bpg + 1, g * bpg + 2, g * bpg + 3)
open(sys.argv[1], "wb").write(img)
PY
HOSTDISK=$T/nin.img $T/fsck -n hd0 > $T/fsck.log 2>&1; rc=$?
[ $rc = 8 ] && grep -q "more than hd0 holds" $T/fsck.log && check "FS-03: fsck.ext2 refuses a superblock that says more blocks than the device has" ok || { check "FS-03: a superblock larger than its device (exit $rc)" bad; grep -m3 -E "ERROR|fsck" $T/fsck.log; }
if truncate -s $((196611 * 1024 * 4096)) $T/nin.img 2>/dev/null; then
    HOSTDISK=$T/nin.img $T/fsck -n hd0 > $T/fsck.log 2>&1; rc=$?
    [ $rc = 8 ] && grep -q "more than fsck.ext2 can check" $T/fsck.log && check "FS-03: ... and one that says 0xFFFFFFFF inodes on a device that large" ok || { check "FS-03: 0xFFFFFFFF inodes (exit $rc)" bad; grep -m3 -E "ERROR|fsck" $T/fsck.log; }
    printf 'mount\n' > $T/m.txt; fsd $T/nin.img $T/m.txt $T/out; grep -q "mount -> -1" $T/out && check "FS-03: ... the server refuses that volume too" ok || { check "FS-03: the server and 0xFFFFFFFF inodes" bad; cat $T/out; }
else
    echo "SKIP FS-03: no 768 GB sparse file here"
fi
rm -f $T/nin.img
# a group whose block bitmap is said to lie inside its inode table (found by tools/ext2-fuzz.py, 2026-12-24): fsck.ext2 -y
# "repaired" such a volume by writing the bitmap there. Refused now (exit 8), nothing written
rm -f $T/gt.img; mke2fs -q -F -t ext2 -b 1024 -N 512 -d $T/bad/home $T/gt.img 4M
it=$(dumpe2fs $T/gt.img 2>/dev/null | sed -n 's/^ *Inode table at \([0-9]*\)-.*/\1/p' | head -1)
debugfs -w -R "set_bg 0 block_bitmap $((it + 3))" $T/gt.img >/dev/null 2>&1; sum1=$(sha256sum < $T/gt.img)
HOSTDISK=$T/gt.img $T/fsck -y hd0 > $T/fsck.log 2>&1; rc=$?
[ $rc = 8 ] && grep -q "lie on each other" $T/fsck.log && [ "$sum1" = "$(sha256sum < $T/gt.img)" ] && check "fsck.ext2 -y refuses a group whose bitmap lies inside its inode table, and writes nothing" ok || { check "fsck.ext2 and a bitmap inside the inode table (exit $rc)" bad; tail -3 $T/fsck.log; }
# the resize_inode feature bit lost, its reserved blocks still there (found by tools/ext2-fuzz.py): fsck.ext2 -y marked
# those blocks free. It repairs nothing now (exit 4)
rm -f $T/rz.img; mke2fs -q -F -t ext2 -b 1024 -N 512 -d $T/bad/home $T/rz.img 8M
python3 -I - $T/rz.img <<'PY'
import struct, sys
d = bytearray(open(sys.argv[1], 'rb').read())
struct.pack_into('<I', d, 1024 + 92, struct.unpack_from('<I', d, 1024 + 92)[0] & ~0x10)    # COMPAT_RESIZE_INODE
open(sys.argv[1], 'wb').write(d)
PY
sum1=$(sha256sum < $T/rz.img)
HOSTDISK=$T/rz.img $T/fsck -y hd0 > $T/fsck.log 2>&1; rc=$?
[ $rc = 4 ] && grep -q "nothing was changed" $T/fsck.log && [ "$sum1" = "$(sha256sum < $T/rz.img)" ] && check "fsck.ext2 -y: the resize feature bit lost but its blocks there: nothing changed" ok || { check "fsck.ext2 and a lost resize feature bit (exit $rc)" bad; tail -3 $T/fsck.log; }
# refuses ext3 / ext4
HOSTDISK=$T/ext3.img $T/fsck hd0 > $T/fsck.log 2>&1; [ $? = 8 ] && grep -q "journal" $T/fsck.log && check "fsck.ext2 refuses ext3 (journal)" ok || check "fsck.ext2 refuses ext3" bad
# mkfs.ext2 on a device full of old data: e2fsck clean (the inode tables are zeroed)
for bs in 1024 4096; do
    head -c $((40 * 1024 * 1024)) /dev/urandom > $T/mk.img
    HOSTDISK=$T/mk.img $T/mkfs -b $bs hd0 > $T/mkfs.log 2>&1 && clean $T/mk.img && HOSTDISK=$T/mk.img $T/fsck hd0 >/dev/null 2>&1 \
        && check "mkfs.ext2 -b $bs over old data: e2fsck and fsck.ext2 clean" ok || { check "mkfs.ext2 -b $bs over old data" bad; head -5 $T/e2fsck.log; }
done
rm -f $T/mk.img
# random damage: fsck.ext2 -y never crashes (ASan), refuses without writing, or repairs to what e2fsck calls clean
fz_crash=0; fz_disagree=0; fz_worse=0; fz_refused=0; fz_fixed=0; fz_changed=0
FR=$((ROUNDS / 3))
rm -f $T/fk-base.img; mke2fs -q -F -t ext2 -N 512 -d $T/src $T/fk-base.img 4M
for i in $(seq 1 $FR); do
    python3 -I - $T/fk-base.img $T/fk.img $((i + 5000)) <<'PY'
import random, sys
src, dst, seed = sys.argv[1], sys.argv[2], int(sys.argv[3])
d = bytearray(open(src, 'rb').read()); r = random.Random(seed)
for _ in range(r.randint(1, 12)):
    at = r.randrange(3072, 200 * 1024)                       # group table, bitmaps, inode tables, directories
    d[at] = r.randrange(256) if r.random() < 0.5 else d[at] ^ (1 << r.randrange(8))
open(dst, 'wb').write(d)
PY
    s0=$(sha256sum < $T/fk.img); n=0
    before=$(e2fsck -fn $T/fk.img 2>&1 | grep -ciE "\? no|ignored")
    while [ $n -lt 3 ]; do
        HOSTDISK=$T/fk.img timeout 20 $T/fsck -y hd0 > $T/fk.log 2>&1; rc=$?
        [ $rc = 1 ] || break
        n=$((n+1))
    done
    case $rc in
    0) fz_fixed=$((fz_fixed+1)); e2fsck -fn $T/fk.img > $T/fk-e2.log 2>&1 || {
         fz_disagree=$((fz_disagree+1)); after=$(grep -ciE "\? no|ignored" $T/fk-e2.log)
         [ "$after" -gt "$before" ] && { fz_worse=$((fz_worse+1)); echo "  fsck round $i: e2fsck problems $before -> $after"; cp $T/fk.img ${TMPDIR:-/tmp}/zext2-fsck-worse-$i.img; }; } ;;
    4) fz_refused=$((fz_refused+1)); [ $n = 0 ] && grep -q 'nothing was changed' $T/fk.log && [ "$s0" != "$(sha256sum < $T/fk.img)" ] && fz_changed=$((fz_changed+1)) ;;
    8|1) ;;
    *) fz_crash=$((fz_crash+1)); echo "  fsck round $i: exit $rc"; grep -m3 -E "ERROR|runtime error" $T/fk.log; cp $T/fk.img ${TMPDIR:-/tmp}/zext2-fsck-crash-$i.img ;;
    esac
done
echo "  fsck fuzz: $FR images: $fz_fixed repaired or clean, $fz_refused refused, $fz_disagree where e2fsck still found errors"
[ $fz_crash = 0 ] && [ $fz_changed = 0 ] && check "fsck fuzz: no crash, a refusal writes nothing" ok || check "fsck fuzz: $fz_crash crashes, $fz_changed refusals that wrote" bad
[ $fz_worse = 0 ] && check "fsck fuzz: a repair never leaves more for e2fsck to fix than before" ok || check "fsck fuzz: $fz_worse repairs left more problems for e2fsck" bad

# ---- a power cut in the middle of a rename (D15 step 0): stop the disk after N sectors, for every N, then e2fsck ----
# At worst a link count one too high or a leaked (nameless) inode; never a missing target, a moving file without a
# name, a count below its names, or a wrong file-type byte. Files and directories, replacing a name and a new name.
cat > $T/rc-setup.txt <<'EOF2'
mount
mkdir /d
mkdir /e
open /d/a wc
write %1 0 AAAA
open /d/b wc
write %2 0 BBBB
open /d/c wc
write %3 0 CCCC
link /d/c /e/c2
mkdir /d/sub
open /d/sub/x wc
write %4 0 XXXX
EOF2
rm -f $T/rc-base.img; mke2fs -q -F -t ext2 -b 1024 $T/rc-base.img 4M || exit 1
fsd $T/rc-base.img $T/rc-setup.txt $T/out
clean $T/rc-base.img || { check "rename power-cut test image" bad; cat $T/out $T/e2fsck.log; }
ino_of() { debugfs -R "stat $2" "$1" 2>/dev/null | sed -n 's/^Inode: \([0-9]*\).*/\1/p'; }
rc_bad=0; rc_runs=0
for cs in "file replaces a file:/d/a:/d/b" "file replaces a file in another directory:/d/a:/e/b" \
          "file replaces a file with two links:/d/a:/d/c" "file to a new name in another directory:/d/a:/e/new" \
          "directory to a new name:/d/sub:/d/sub2" "directory replaces a file:/d/sub:/d/b"; do
    what=${cs%%:*}; rest=${cs#*:}; src=${rest%%:*}; dst=${rest#*:}
    sino=$(ino_of $T/rc-base.img $src); tino=$(ino_of $T/rc-base.img $dst)
    n=0; done_=0
    while [ $done_ = 0 ] && [ $n -le 40 ]; do
        cp $T/rc-base.img $T/rc.img
        printf 'mount\ncut %s\nrename %s %s\nwrites\n' $n $src $dst > $T/rc.txt
        fsd $T/rc.img $T/rc.txt $T/rc.out          # finished: the rename said 0 and no write was refused
        lim=$(sed -n 's/^cut -> //p' $T/rc.out); wr=$(sed -n 's/^writes -> //p' $T/rc.out)
        grep -q "^rename -> 0" $T/rc.out && [ "$wr" -lt "$lim" ] && done_=1
        rc_runs=$((rc_runs+1))
        e2fsck -fn $T/rc.img > $T/rc-e2.log 2>&1; e2rc=$?
        s_now=$(ino_of $T/rc.img $src); d_now=$(ino_of $T/rc.img $dst)
        why=$(python3 -I - $T/rc-e2.log "$sino" "$tino" "$s_now" "$d_now" $done_ $e2rc <<'PY'
import re, sys
log, sino, tino, s_now, d_now, done, e2rc = open(sys.argv[1]).read(), *sys.argv[2:]
bad = []
for i, have, want in re.findall(r"Inode (\d+) ref count is (\d+), should be (\d+)", log):
    if int(have) < int(want): bad.append("inode %s count %s below its %s names" % (i, have, want))
for pat in ("deleted/unused inode", "Multiply-claimed", "incorrect filetype", "bad inode", "Unconnected directory"):
    if pat in log: bad.append("e2fsck: " + pat)
if sino not in (s_now, d_now): bad.append("the moving inode has no name")
if tino and d_now not in (sino, tino): bad.append("the target name is missing or wrong")
if done == "1" and (e2rc != "0" or d_now != sino or s_now): bad.append("the finished rename is not clean")
print("; ".join(bad))
PY
)
        [ -n "$why" ] && { rc_bad=$((rc_bad+1)); echo "  $what, cut after $n sectors: $why"; grep -E "count|Entry|Unattached|filetype" $T/rc-e2.log | head -5; }
        n=$((n+2))
    done
    [ $done_ = 1 ] || { rc_bad=$((rc_bad+1)); echo "  $what: never finished"; cat $T/rc.out; }
done
[ $rc_bad = 0 ] && check "rename cut by a power cut after every block write ($rc_runs runs, 6 cases): e2fsck finds at worst a leak" ok || check "rename power cuts: $rc_bad bad states" bad

# ---- C10: randomly damaged images never crash the server, hang it, or make it write outside (AddressSanitizer) ----
rm -f $T/fz-base.img; mke2fs -q -F -t ext2 -E revision=0 -b 1024 -N 512 -d $T/src $T/fz-base.img 4M
rm -f $T/fz-base2.img; mke2fs -q -F -t ext2 -N 512 -d $T/src $T/fz-base2.img 4M
cat > $T/fz.txt <<'EOF2'
mount
ls /
ls /idx
stat /idx/n7
open /idx/n9 r
read %1 0 100
open /new wc
write %2 0 @5000
mkdir /nd
symlink /x/y /nd/s
unlink /nd/s
rmdir /nd
unlink /idx/n3
rename /idx/n4 /idx/m4
open /idx/n10 wt
write %3 0 @70000
close %3
unlink /idx/n10
ls /idx
EOF2
crash=0; hang=0; mounted=0; noticed=0
for i in $(seq 1 $ROUNDS); do
    base=$T/fz-base.img; [ $((i % 2)) = 0 ] && base=$T/fz-base2.img
    python3 -I - "$base" $T/fz.img $i <<'PY'
import random, sys
src, dst, seed = sys.argv[1], sys.argv[2], int(sys.argv[3])
d = bytearray(open(src, 'rb').read())
r = random.Random(seed)
mode = seed % 4
for _ in range(r.randint(1, 40)):
    if mode == 0:   at = 1024 + r.randrange(1024)            # the superblock
    elif mode == 1: at = 2048 + r.randrange(2048)            # group table
    elif mode == 2: at = r.randrange(4096, 160 * 1024)       # bitmaps, inode tables, first directories
    else:           at = r.randrange(len(d))
    d[at] = r.randrange(256) if r.random() < 0.7 else d[at] ^ (1 << r.randrange(8))
open(dst, 'wb').write(d)
PY
    HOSTDISK=$T/fz.img timeout 20 $T/fsd-asan < $T/fz.txt > $T/fz.out 2>&1
    rc=$?
    grep -q "^mount -> 0" $T/fz.out && mounted=$((mounted+1))
    grep -q "damaged" $T/fz.out && noticed=$((noticed+1))
    if [ $rc = 124 ]; then hang=$((hang+1)); echo "  round $i: hang"; cp $T/fz.img ${TMPDIR:-/tmp}/zext2-hang-$i.img
    elif [ $rc != 0 ]; then crash=$((crash+1)); echo "  round $i: exit $rc"; grep -m3 -E "ERROR|runtime error" $T/fz.out; cp $T/fz.img ${TMPDIR:-/tmp}/zext2-crash-$i.img; fi
done
echo "  fuzz: $mounted of $ROUNDS damaged images mounted, damage reported in $noticed"
[ $crash = 0 ] && [ $hang = 0 ] && check "fuzz: $ROUNDS damaged images, no crash, no hang, no out-of-bounds access (ASan+UBSan)" ok || check "fuzz: $crash crashes, $hang hangs in $ROUNDS rounds" bad

# ---- the clean mark (DESIGN D17, audit 2026-10-26 F6) ----
# st IMG: the state word's bit 0 on the image (1 clean)
st() { dumpe2fs -h "$1" 2>/dev/null | grep -q '^Filesystem state: *clean' && echo 1 || echo 0; }
bits() { sed -n 's/^state -> \([0-9]\).*/\1/p' "$1" | tr -d '\n'; }
cp $T/plain.img $T/cm.img
printf 'mount\nstate\nopen /a r\nstat /\nls /\nstate\nopen /f wc\nstate\nwrite %%1 0 hello\nsync\nstate\n' > $T/cm.txt
fsd $T/cm.img $T/cm.txt $T/out
[ "$(bits $T/out)" = "1101" ] && [ "$(st $T/cm.img)" = 1 ] && clean $T/cm.img &&
    check "the mark: reads leave the volume clean, the first change marks it on the disk, sync makes it clean again" ok || { check "the mark: reads, a change, sync" bad; cat $T/out; }
printf 'mount\nopen /g wc\nwrite %%1 0 data\nstate\nidle\nstate\n' > $T/cm.txt; fsd $T/cm.img $T/cm.txt $T/out
[ "$(bits $T/out)" = "01" ] && [ "$(st $T/cm.img)" = 1 ] &&
    check "the mark: the quiet moment after a change makes it clean again" ok || { check "the mark: the quiet moment" bad; cat $T/out; }
printf 'mount\nopen /o wc\nwrite %%1 0 orphan\nunlink /o\nsync\nidle\nstate\nclose %%1\nsync\nstate\n' > $T/cm.txt; fsd $T/cm.img $T/cm.txt $T/out
[ "$(sed -n 's/^state -> \([0-9]\) .* orphans \([0-9]\).*/\1\2/p' $T/out | tr -d '\n')" = "0110" ] && [ "$(st $T/cm.img)" = 1 ] && clean $T/cm.img &&
    check "the mark: an open file whose last name went keeps the volume marked through sync, until its close" ok || { check "the mark: an open orphan" bad; cat $T/out; }
cp $T/cm.img $T/cm-o.img; printf 'mount\nopen /o2 wc\nwrite %%1 0 orphan\nunlink /o2\nsync\n' > $T/cm.txt; fsd $T/cm-o.img $T/cm.txt $T/out
[ "$(st $T/cm-o.img)" = 0 ] && ! e2fsck -fn $T/cm-o.img >/dev/null 2>&1 &&
    check "... a cut with the orphan open: e2fsck finds it, and the volume says not clean" ok || { check "... a cut with the orphan open" bad; cat $T/out; }
cp $T/cm.img $T/cm-e.img; printf 'mount\ncut 0\nopen /h wc\nsync\nstate\n' > $T/cm.txt; fsd $T/cm-e.img $T/cm.txt $T/out
grep -q '^open -> -5$' $T/out && grep -q '^state -> 1 marked 0 need 1' $T/out && [ "$(st $T/cm-e.img)" = 1 ] && clean $T/cm-e.img &&
    check "the mark: when the mark cannot be written the request changes nothing (-EIO), and fsd keeps a need for a check" ok || { check "the mark: a mark that cannot be written" bad; cat $T/out; }
cp $T/cm.img $T/cm-f.img; printf 'mount\nmkdir /n\nsync\ncut 2\nopen /n/x wc\nwrite %%1 0 @5000\nsync\nidle\nstate\n' > $T/cm.txt; fsd $T/cm-f.img $T/cm.txt $T/out
[ "$(st $T/cm-f.img)" = 0 ] && grep -q '^state -> 0 marked 1 need 1' $T/out &&
    check "the mark: a block write that fails in the middle of a request: the volume stays marked, sync and the quiet moment do not clean it" ok || { check "the mark: a failed write mid-request" bad; cat $T/out; }
cp $T/cm.img $T/cm-m.img; printf 'mount\nmark 1\ncut 0\nopen /z wc\nmark 0\nsync\nidle\nstate\n' > $T/cm.txt; fsd $T/cm-m.img $T/cm.txt $T/out
[ "$(st $T/cm-m.img)" = 0 ] && grep -q '^mark -> 1$' $T/out &&
    check "FS_MARK 0 does not clean a volume that needs a check for another reason (marked by a crash during the install)" ok || { check "FS_MARK 0 after a crash mark" bad; cat $T/out; }

# a workload cut by a power cut after every block write: wherever e2fsck finds anything, the volume says not clean
# (D17's invariant, with quiet moments and syncs inside the workload). On the old code the volume always said clean.
cat > $T/wl.txt <<'EOF'
mount
mkdir /w
open /w/a wc
write %1 0 @3000
close %1
idle
open /w/b wc
write %2 0 @20000
link /w/b /w/c
rename /w/a /w/d
sync
symlink /w/d /w/s
open /w/d rw
unlink /w/d
write %3 0 more
close %3
idle
open /w/b wt
write %4 0 short
unlink /w/c
mkdir /w2
rename /w/b /w2/b
unlink /w/s
rmdir /w
idle
writes
EOF
mke2fs -q -F -t ext2 -b 1024 -N 128 $T/wl-base.img 2M
cp $T/wl-base.img $T/wl.img; HOSTDISK=$T/wl.img $T/fsd < $T/wl.txt > $T/wl.out 2>&1
total=$(sed -n 's/^writes -> //p' $T/wl.out); wl_bad=0; wl_cuts=0; wl_leaks=0
clean $T/wl.img && [ "$(st $T/wl.img)" = 1 ] || { check "the workload without a cut: e2fsck clean, the state clean" bad; cat $T/wl.out; }
fk_bad=0; fk_runs=0; fk_cut_bad=0; fk_cut_runs=0
for n in $(seq 0 2 $((total + 2))); do
    cp $T/wl-base.img $T/wl.img
    { echo mount; echo "cut $n"; sed 1d $T/wl.txt; } > $T/wlc.txt
    HOSTDISK=$T/wl.img $T/fsd < $T/wlc.txt > $T/wlc.out 2>&1
    grep -h '^unmarked-writes' $T/wlc.out >> $T/unmarked
    wl_cuts=$((wl_cuts + 1))
    e2fsck -fn $T/wl.img > $T/wl-e2.log 2>&1 && continue
    wl_leaks=$((wl_leaks + 1))
    [ "$(st $T/wl.img)" = 0 ] || { wl_bad=$((wl_bad + 1)); echo "  cut after $n sectors: e2fsck finds something on a volume that says clean"; }
    # fsck.ext2 -y repairs it in one run and marks it clean (D17 4)
    cp $T/wl.img $T/wl-cut.img
    fk_runs=$((fk_runs + 1))
    HOSTDISK=$T/wl.img $T/fsck -y hd0 > $T/fk1.log 2>&1; rc=$?
    { [ $rc -le 1 ] && e2fsck -fn $T/wl.img > $T/fk-e2.log 2>&1 && [ "$(st $T/wl.img)" = 1 ]; } ||
        { fk_bad=$((fk_bad + 1)); echo "  workload cut after $n: fsck.ext2 -y status $rc, state $(st $T/wl.img)"; }
    # a cut inside fsck.ext2's own repair, after each of its writes (the first few leaky images): never marked clean
    # early, and the next run finishes it
    [ $fk_runs -le 5 ] || continue
    fw=$(HOSTDISK_COUNT=1 HOSTDISK=$T/wl-cut.img $T/fsck -y hd0 2>&1 | sed -n 's/^hostdisk-writes //p'); cp $T/wl-cut.img $T/wl.img
    for k in $(seq 0 2 $((fw + 2))); do
        cp $T/wl-cut.img $T/wl.img
        HOSTDISK=$T/wl.img HOSTDISK_CUT=$k $T/fsck -y hd0 > /dev/null 2>&1
        fk_cut_runs=$((fk_cut_runs + 1))
        if [ "$(st $T/wl.img)" = 1 ] && ! e2fsck -fn $T/wl.img >/dev/null 2>&1; then fk_cut_bad=$((fk_cut_bad + 1)); echo "  fsck cut after $k sectors: marked clean, but not clean"; fi
        HOSTDISK=$T/wl.img $T/fsck -y hd0 > $T/fk2.log 2>&1; rc=$?
        { [ $rc -le 1 ] && e2fsck -fn $T/wl.img >/dev/null 2>&1 && [ "$(st $T/wl.img)" = 1 ]; } || { fk_cut_bad=$((fk_cut_bad + 1)); echo "  fsck cut after $k sectors: the next run did not finish it (status $rc)"; }
    done
done
[ -n "$total" ] && [ $wl_cuts -gt 20 ] && [ $wl_leaks -gt 3 ] && [ $wl_bad = 0 ] &&
    check "a workload cut after each of its $total sectors written ($wl_cuts cuts, $wl_leaks left something): never on a volume that says clean" ok ||
    check "workload cuts: $wl_bad left something on a volume that says clean ($wl_cuts cuts, $wl_leaks leaky)" bad
[ $fk_runs -gt 3 ] && [ $fk_bad = 0 ] &&
    check "fsck.ext2 -y repairs each of the $fk_runs leaky cuts in one run: e2fsck -fn clean, the state clean" ok || check "fsck.ext2 -y after workload cuts: $fk_bad of $fk_runs not repaired in one run" bad
[ $fk_cut_runs -gt 10 ] && [ $fk_cut_bad = 0 ] &&
    check "fsck.ext2 cut after each of its repair writes ($fk_cut_runs cuts): never marked clean early, the next run finishes" ok || check "fsck.ext2 cut inside its repair: $fk_cut_bad bad of $fk_cut_runs" bad
# ---- D26: the FS_LINKED answer (symbolic links across mounts, docs/d26-links-across-mounts.md 4) ----
mke2fs -q -F -t ext2 -b 1024 $T/ln.img 8M
L150=$(printf 'p%.0s' $(seq 1 150)); L254=$(printf 'q%.0s' $(seq 1 254))
cat > $T/ln0.txt <<EOF
mount
mkdir /d
mkdir /d/sub
open /d/sub/f wc
close %1
symlink /etc/motd /d/abs
symlink ../x/y /d/rel
symlink sub /d/s2
symlink /$L150 /d/l150
symlink /$L254 /d/l254
symlink /tmp /d/fast
mkdir /nox
symlink /d /nox/in
chmod /nox 700
sync
EOF
fsd $T/ln.img $T/ln0.txt $T/out
debugfs -w -R "symlink /d/l256 /$(printf 'r%.0s' $(seq 1 255))" $T/ln.img >/dev/null 2>&1
debugfs -w -R "sif /d/fast size 0" $T/ln.img >/dev/null 2>&1                 # an empty target
debugfs -w -R "symlink /d/nul /ab" $T/ln.img >/dev/null 2>&1
debugfs -w -R "sif /d/nul size 6" $T/ln.img >/dev/null 2>&1                  # "/ab" and three NULs from the inode
cp $T/ln.img $T/ln-base.img
cat > $T/ln1.txt <<EOF
mount
links on
stat /d/abs/x
stat /d/abs
lstat /d/abs
readlink /d/abs
open /d/abs r
open /d/abs/m/n r
open /d/abs wc
open /d/abs/q wcx
stat /d/rel/z
chdir /d/s2
mkdir /d/s2/new
unlink /d/s2/f
rmdir /d/s2/x
rename /d/sub/f /d/s2/g
rename /d/s2/f /d/sub/g
link /d/abs /d/sub/h
link /d/sub/f /d/s2/h
symlink some/target /d/s2/l
chmod /d/abs 600
chown /d/abs 5 5
utimes /d/abs 1000
stat /d/l150
stat /d/l150/x
stat /d/l254/x
stat /d/l256/x
stat /d/fast/x
stat /d/nul/x
stat d/abs/x
writes
state
ls /d/sub
open /d/abs wcx
links off
stat /d/abs/x
stat /d/s2/f
readlink /d/l256
EOF
fsd $T/ln.img $T/ln1.txt $T/out
want=$(cat <<EOF
links -> 1
stat -> -1024 a0 /etc/motd/x
stat -> -1024 a0 /etc/motd
lstat -> 0 ino
readlink -> 9 /etc/motd
open -> -1026 a0 /etc/motd
open -> -1024 a0 /etc/motd/m/n
open -> -1026 a0 /etc/motd
open -> -1024 a0 /etc/motd/q
stat -> -1024 a0 d/../x/y/z
chdir -> -1024 a0 d/sub
mkdir -> -1024 a0 d/sub/new
unlink -> -1024 a0 d/sub/f
rmdir -> -1024 a0 d/sub/x
rename -> -1025 a1 d/sub/g
rename -> -1024 a0 d/sub/f
link -> -1024 a0 /etc/motd
link -> -1025 a1 d/sub/h
symlink -> -1025 a1 d/sub/l
chmod -> -1024 a0 /etc/motd
chown -> -1024 a0 /etc/motd
utimes -> -1024 a0 /etc/motd
stat -> -1024 a0 /$L150
stat -> -1024 a0 /$L150/x
stat -> -36
stat -> -36
stat -> -2
stat -> -5
stat -> -2
EOF
)
got=$(grep -v '^ext2:\|^mount\|^writes\|^state\|^ls ->\|^links -> 0' $T/out | sed 's/^\(lstat -> 0 ino\).*/\1/' | head -29)
[ "$got" = "$want" ] && check "D26: FS_LINKED for every request of the table: TEXT, the bits, S and E of a parent walk, absolute and relative targets, 150/254/256-byte and empty and NUL targets, a relative path answered as today" ok ||
    { check "D26: the FS_LINKED answers" bad; diff <(echo "$want") <(echo "$got"); }
grep -q '^writes -> 0$' $T/out && grep -q '^state -> 1 marked 0' $T/out && grep -q '^ls -> . .. f (3, 0)$' $T/out && grep -q '^open -> -17$' $T/out &&
    check "D26: the bounced requests (mkdir, unlink, rename, link, symlink, chmod, chown, utimes, O_CREAT) wrote nothing, not even the mark; O_CREAT|O_EXCL on a link is -EEXIST" ok ||
    { check "D26: bounced requests write nothing" bad; grep '^writes\|^state\|^ls' $T/out; }
tail -3 $T/out | tr '\n' '|' | grep -q '^stat -> -2|stat -> 0 ino [0-9]* mode 100644.*|readlink -> 255 /rrr' &&
    check "D26: without the bit, links are followed inside the volume as before (and a 255-byte target reads whole)" ok ||
    { check "D26: without the bit, today's answers" bad; tail -3 $T/out; }
# the read-only volume: the answer comes before EROFS, and nothing is written
cp $T/ln-base.img $T/lnro.img; debugfs -w -R "ssv state 3" $T/lnro.img >/dev/null 2>&1; sum1=$(sha256sum < $T/lnro.img)
printf 'mount\nlinks on\nchmod /d/abs 600\nmkdir /d/s2/q\nopen /d/abs/x wc\nmkdir /d/q\nchmod /d/sub 700\n' > $T/ln2.txt
fsd $T/lnro.img $T/ln2.txt $T/out
[ "$(grep -v '^ext2:' $T/out | sed -n 3,7p | tr '\n' '|')" = "chmod -> -1024 a0 /etc/motd|mkdir -> -1024 a0 d/sub/q|open -> -1024 a0 /etc/motd/x|mkdir -> -30|chmod -> -30|" ] &&
    grep -q '^mount -> 0 readonly' $T/out && [ "$sum1" = "$(sha256sum < $T/lnro.img)" ] &&
    check "D26: on a read-only volume FS_LINKED comes before EROFS (chmod, mkdir, O_CREAT), the rest is EROFS, the image unchanged" ok ||
    { check "D26: read-only volume and FS_LINKED" bad; cat $T/out; }
# permissions: a link in a directory without x is not read (-EACCES, not mapped onto FS_LINKED or the other way)
cp $T/ln-base.img $T/lnp.img
printf 'mount\nlinks on\nas 1000 100\nstat /nox/in/sub\nrename /nox/in/a /d/s2/b\nas 0 0\nstat /nox/in/sub\n' > $T/ln3.txt
fsd $T/lnp.img $T/ln3.txt $T/out
[ "$(grep -v '^ext2:\|^mount\|^links\|^as' $T/out | tr '\n' '|')" = "stat -> -13|rename -> -13|stat -> -1024 a0 /d/sub|" ] &&
    check "D26: a user cannot read a link in a directory without x (-EACCES); root gets the FS_LINKED answer" ok ||
    { check "D26: permissions before FS_LINKED" bad; cat $T/out; }
for f in fast nul; do debugfs -w -R "rm /d/$f" $T/ln.img >/dev/null 2>&1; debugfs -w -R "rm /d/$f" $T/lnp.img >/dev/null 2>&1; done   # the two made invalid on purpose
clean $T/ln.img && clean $T/lnp.img && check "D26: e2fsck -fn clean after the FS_LINKED tests" ok || { check "D26: e2fsck after the FS_LINKED tests" bad; cat $T/e2fsck.log; }

# ---- DESIGN D49: FS_READDIRS against FS_READDIR and FS_LSTAT (tools/host/fsd-host.c rdx), on a volume with file types
# and one of revision 0 (none): 300 files, a folder, a link, a hard link, a name of 70 bytes (cut to 63 in a record:
# no stat), a folder a user may read but not search (no stats for that user), every buffer size 104-300 in turn ----
rm -rf $T/rdsrc; mkdir -p $T/rdsrc/sub/deep $T/rdsrc/nox
for i in $(seq 1 300); do echo $i > $T/rdsrc/f$i; done
ln -s f1 $T/rdsrc/lnk; ln $T/rdsrc/f2 $T/rdsrc/hard; echo x > "$T/rdsrc/$(printf 'L%.0s' $(seq 1 70))"; echo d > $T/rdsrc/sub/deep/z
echo in > $T/rdsrc/nox/a; chmod 744 $T/rdsrc/nox
for kind in types rev0; do
    rm -f $T/rd-$kind.img
    if [ $kind = rev0 ]; then mke2fs -q -F -t ext2 -E revision=0 -b 1024 -d $T/rdsrc $T/rd-$kind.img 8M; else mke2fs -q -F -t ext2 -d $T/rdsrc $T/rd-$kind.img 8M; fi
    printf 'mount\nrdx / 2048\nrdx / 0\nas 2000 2000\nrdx /nox 2048\n' > $T/rd.txt
    fsd $T/rd-$kind.img $T/rd.txt $T/rd-$kind.out
    t1=$(grep -m1 '^rdx-total' $T/rd-$kind.out); t2=$(grep '^rdx-total' $T/rd-$kind.out | sed -n 2p); t3=$(grep '^rdx-total' $T/rd-$kind.out | sed -n 3p)
    ! grep -q '^rdx-bad' $T/rd-$kind.out && [ "$t1" = "$t2" ] && echo "$t1" | grep -q ' 0 bad$' &&
        [ "$(echo "$t1" | awk '{print $3}')" -ge 312 ] && [ "$(echo "$t1" | awk '{print $5}')" -ge 307 ] &&
        check "D49 ($kind): the batch lists what one by one lists, every stat is lstat's, sizes 104-300 too ($t1)" ok ||
        { check "D49 ($kind): batch against one by one" bad; grep -m5 'rdx-bad\|rdx-total' $T/rd-$kind.out; }
    [ "$(grep '^rdx /nox ' $T/rd-$kind.out | tail -1)" = "rdx /nox -> 3 0" ] && echo "$t3" | grep -q ' 0 bad$' &&
        check "D49 ($kind): a folder the user may not search: its names, no stats" ok ||
        { check "D49 ($kind): no stats without x" bad; grep 'nox\|rdx-total' $T/rd-$kind.out | tail -3; }
    grep "^rdx / " $T/rd-$kind.out | head -1 > $T/rd-root
    stat_long=$(grep -c "^rdx-bad.*LLLL" $T/rd-$kind.out)
    [ "$stat_long" = 0 ] && check "D49 ($kind): the 70-byte name is listed cut, without a stat" ok || check "D49 ($kind): the cut name" bad
done

# ---- the names the server remembers (kernel/ext2.c nc) against a model of the tree ----
for v in "1 1024" "2 1024" "3 4096"; do
    rm -f $T/nc.img; mke2fs -q -F -t ext2 -b ${v#* } $T/nc.img 16M
    r=$(HOSTDISK=$T/nc.img tools/ext2-names.py $T/fsd-asan ${v% *} 6000) && clean $T/nc.img &&
        check "names remembered: made, removed, renamed, a folder's number used again (${r#*: })" ok || { check "names remembered (seed ${v% *})" bad; echo "$r"; }
done

# every block write fsd made in all of these tests was inside the mark (fs_blk_write counts the others)
[ ! -s $T/unmarked ] && check "every block write fsd made in these tests came after the mark (a host-build count)" ok || { check "block writes outside the mark" bad; sort $T/unmarked | uniq -c | head; }

echo "ext2-host-test: $pass passed, $fail failed"
[ $fail = 0 ] || exit 1
exit 0
