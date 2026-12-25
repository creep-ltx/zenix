#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The ZenixFS server (user/zenixfsd.c) on the PC: tools/host/fsd-host.c built with -DZFSD drives it on an image made by
# zenixfs-tool. Checks DESIGN D26's FS_LINKED answer (docs/d26-links-across-mounts.md 4, 10): every request of the
# table with UMSG_LINKS, TEXT and the bits, S and E of a parent walk, absolute and relative targets, a TEXT too long,
# a 256-byte target, nothing changed before the answer, FS_SYMLINK never rewrites a0, permissions before the link,
# and today's answers without the bit or for a relative path. (The empty and NUL targets are fsl_text's, the same
# code as the ext2 server's: tools/ext2-host-test.sh.)
# usage: bash tests/zfsd-test.sh build/zenixfs-tool    (from zenixfs/, as `make test` runs it)
TOOL=$(realpath "${1:-build/zenixfs-tool}")
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zfsdt.XXXXXX")
trap 'rm -rf $T' EXIT
gcc -m32 -DZHOST -DZFSD -std=gnu11 -O1 -g -Wall -Wno-format-truncation -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o $T/zfsd tools/host/fsd-host.c tools/host/hostdisk.c user/zenixfs_disk.c zenixfs/zenixfs.c || { echo "FAIL build zfsd-host"; exit 1; }
pass=0; fail=0
check() { if [ "$2" = ok ]; then echo "PASS $1"; pass=$((pass+1)); else echo "FAIL $1"; fail=$((fail+1)); fi; }
run() { HOSTDISK=$1 $T/zfsd < $2 > $3 2>&1; }

"$TOOL" mkfs $T/z.img 8 > /dev/null || { echo "FAIL mkfs"; exit 1; }
L150=$(printf 'p%.0s' $(seq 1 150)); L254=$(printf 'q%.0s' $(seq 1 254)); L256=$(printf 'r%.0s' $(seq 1 255))
"$TOOL" ln $T/z.img "/$L256" /l256 > /dev/null 2>&1 || { echo "FAIL a 256-byte target"; exit 1; }
cat > $T/s.txt <<EOF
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
mkdir /nox
symlink /d /nox/in
chmod /nox 700
sync
EOF
run $T/z.img $T/s.txt $T/out
grep -q ' -> -' $T/out && { check "setting up the image" bad; cat $T/out; }
cp $T/z.img $T/base.img
cat > $T/t.txt <<EOF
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
stat /l256/x
stat d/abs/x
dirty
ls /d/sub
open /d/abs wcx
links off
stat /d/abs/x
stat /d/s2/f
readlink /l256
EOF
run $T/z.img $T/t.txt $T/out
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
EOF
)
got=$(grep -v '^mount\|^dirty\|^ls ->\|^links -> 0' $T/out | sed 's/^\(lstat -> 0 ino\).*/\1/' | head -27)
[ "$got" = "$want" ] && check "D26 zfsd: FS_LINKED for every request of the table: TEXT, the bits, S and E of a parent walk, absolute and relative targets, a TEXT too long, a 256-byte target, a relative path answered as today" ok ||
    { check "D26 zfsd: the FS_LINKED answers" bad; diff <(echo "$want") <(echo "$got"); }
grep -q '^dirty -> 0$' $T/out && grep -q '^ls -> . .. f (3, 0)$' $T/out && grep -q '^open -> -17$' $T/out &&
    check "D26 zfsd: the bounced requests changed nothing (no change waits for a commit); O_CREAT|O_EXCL on a link is -EEXIST" ok ||
    { check "D26 zfsd: bounced requests change nothing" bad; grep '^dirty\|^ls\|^open -> -17' $T/out; }
tail -3 $T/out | tr '\n' '|' | grep -q '^stat -> -2|stat -> 0 ino [0-9]* mode 100644.*|readlink -> 255 /rrr' &&
    check "D26 zfsd: without the bit, links are followed inside the volume as before" ok ||
    { check "D26 zfsd: without the bit, today's answers" bad; tail -3 $T/out; }
cp $T/base.img $T/p.img
printf 'mount\nlinks on\nas 1000 100\nstat /nox/in/sub\nrename /nox/in/a /d/s2/b\nas 0 0\nstat /nox/in/sub\n' > $T/p.txt
run $T/p.img $T/p.txt $T/out
[ "$(grep -v '^mount\|^links\|^as' $T/out | tr '\n' '|')" = "stat -> -13|rename -> -13|stat -> -1024 a0 /d/sub|" ] &&
    check "D26 zfsd: a user cannot read a link in a directory without x (-EACCES); root gets the FS_LINKED answer" ok ||
    { check "D26 zfsd: permissions before FS_LINKED" bad; cat $T/out; }
# supplementary groups (UMSG_GROUPS, 2026-10-31): each group the caller is in counts, as its gid does
cp $T/base.img $T/g.img
cat > $T/g.txt <<EOF
mount
mkdir /g
chmod /g 777
open /g/a wc
chown /g/a 0 10
chmod /g/a 640
open /g/b wc
chown /g/b 0 20
chmod /g/b 660
mkdir /g/d
chown /g/d 0 20
chmod /g/d 770
as 1000 100
groups 10,20
open /g/a r
open /g/a w
open /g/b rw
open /g/d/new wc
groups
open /g/a r
open /g/b rw
open /g/d/new2 wc
sync
EOF
run $T/g.img $T/g.txt $T/out
o=$(grep '^open -> ' $T/out | sed -n '3,$p' | awk '{print ($3 > 0) ? "ok" : $3}' | tr '\n' ' ')
[ "$o" = "ok -13 ok ok -13 -13 -13 " ] && check "zfsd: supplementary groups read a 640 file, write a 660 one, create in a 770 directory; not without them" ok ||
    { check "zfsd: supplementary groups ($o)" bad; cat $T/out; }
"$TOOL" fsck $T/g.img > $T/fsck.log 2>&1 && check "zfsd: zenixfs-tool fsck clean after the groups test" ok || { check "zfsd: fsck after the groups test" bad; cat $T/fsck.log; }
"$TOOL" fsck $T/z.img > $T/fsck.log 2>&1 && check "D26 zfsd: zenixfs-tool fsck clean afterwards" ok || { check "D26 zfsd: fsck afterwards" bad; cat $T/fsck.log; }

# DESIGN D49: FS_READDIRS against FS_READDIR and FS_LSTAT (fsd-host's rdx) on 250 files, links, a folder without x for
# a user; the types are ext2's numbers (1 file, 2 directory, 7 link), not the library's
"$TOOL" mkfs $T/r.img 8 > /dev/null || { echo "FAIL mkfs"; exit 1; }
{ echo mount; echo mkdir /big; for i in $(seq 1 250); do echo "open /big/f$i wc"; echo "close %$i"; done
  echo "symlink f1 /big/lnk"; echo "mkdir /big/sub"; echo "mkdir /nox"; echo "open /nox/a wc"; echo "close %251"; echo "chmod /nox 744"; echo sync
  echo "rdx / 2048"; echo "rdx / 0"; echo "as 1000 1000"; echo "rdx /nox 2048"; echo "lsat /big 0"; echo "lsat /big 2"; } > $T/r.txt
run $T/r.img $T/r.txt $T/rout
t1=$(grep '^rdx-total' $T/rout | sed -n 1p); t2=$(grep '^rdx-total' $T/rout | sed -n 2p)
! grep -q '^rdx-bad' $T/rout && [ "$t1" = "$t2" ] && echo "$t1" | grep -q ' 0 bad$' && [ "$(echo "$t1" | awk '{print $3}')" -ge 258 ] &&
    check "D49 zfsd: the batch lists what one by one lists, every stat is lstat's, sizes 104-300 ($t1)" ok ||
    { check "D49 zfsd: batch against one by one" bad; grep -m5 'rdx-bad\|rdx-total' $T/rout; }
[ "$(grep '^rdx /nox ' $T/rout | tail -1)" = "rdx /nox -> 3 0" ] && check "D49 zfsd: a folder the user may not search: names, no stats" ok ||
    { check "D49 zfsd: no stats without x" bad; grep 'nox' $T/rout; }
grep -q '^rdx-bad.*t[0-9]* *$' $T/rout; ! grep -q 'rdx-bad' $T/rout && check "D49 zfsd: types agree between the two forms" ok || check "D49 zfsd: types" bad

# fix-ext2 (2026-12-20): a file written right after another reads back as written, never with an older file's bytes
# (a delete, a rename over a file, an O_TRUNC rewrite, pieces of 800, 3200, 777, 1601 and 1 bytes)
"$TOOL" mkfs $T/rw.img 16 > /dev/null || { echo "FAIL mkfs"; exit 1; }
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
run $T/rw.img $T/rw.txt $T/rwout
[ "$(grep -c '^fill[wc] -> ok' $T/rwout)" = 13 ] && ! grep -q 'differs' $T/rwout && "$TOOL" fsck $T/rw.img > /dev/null 2>&1 &&
    check "fix-ext2 zfsd: files written after a delete, a rename over one and a rewrite read back as written" ok ||
    { check "fix-ext2 zfsd: a file read back wrong" bad; grep 'fill\|unlink\|rename' $T/rwout | head; }

# ---- audit 2026-12-24 FS-08: names of more than 63 bytes (zenixfs-tool put on a PC) ----
# They were not listed at all, so `rm -r` of their directory ended "directory not empty" with nothing to see. Now
# listed as START~INODE (hexadecimal); that name opens, renames and removes them
"$TOOL" mkfs $T/ln.img 8 > /dev/null
L1=a-very-long-file-name-of-seventy-two-bytes-0123456789-0123456789-0123456.txt
L2=$(printf 'r\303\244ksm\303\266rg\303\245s-%.0s' 1 2 3 4 5 6)and-more
mkdir -p $T/ln/dir/$L2; echo long-one > $T/ln/dir/$L1; echo inner > $T/ln/dir/$L2/inner; echo short > $T/ln/dir/short
"$TOOL" put $T/ln.img -r $T/ln/dir /dir > /dev/null || { echo "FAIL put long names"; exit 1; }
printf 'mount\nls /dir\n' > $T/ln.txt; run $T/ln.img $T/ln.txt $T/out
A1=$(tr ' ' '\n' < $T/out | grep '^a-very-long.*~[0-9a-f]*$'); A2=$(tr ' ' '\n' < $T/out | grep '^r.*~[0-9a-f]*$')
printf 'mount\nopen /dir/%s r\nread %%1 0 20\nstat /dir/%s\nopen /dir/%s r\nopen /dir/%s/inner r\nread %%3 0 20\nrename /dir/%s /dir/renamed\nunlink /dir/%s/inner\nrmdir /dir/%s\nunlink /dir/%s\nunlink /dir/renamed\nls /dir\nunlink /dir/short\nrmdir /dir\nsync\n' \
    "$A1" "$A1" "$L1" "$A2" "$A1" "$A2" "$A2" "$A1" > $T/ln.txt
run $T/ln.img $T/ln.txt $T/out2
[ ${#A1} -le 63 ] && [ -n "$A1" ] && [ -n "$A2" ] && [ "$(printf %s "$A2" | wc -c)" -le 63 ] && printf %s "$A2" | iconv -f UTF-8 -t UTF-8 >/dev/null 2>&1 &&
    grep -q '^read -> 9 long-one' $T/out2 && grep -q '^read -> 6 inner' $T/out2 && [ "$(grep -c '^open -> [0-9]' $T/out2)" = 3 ] &&
    grep -q '^rename -> 0' $T/out2 && [ "$(grep -c '^unlink -> 0' $T/out2)" = 3 ] && grep -q '^unlink -> -2' $T/out2 &&
    [ "$(grep -c '^rmdir -> 0' $T/out2)" = 2 ] && grep -q '^ls -> \. \.\. short (' $T/out2 && "$TOOL" fsck $T/ln.img > /dev/null 2>&1 &&
    check "FS-08 zfsd: names of 72 and 96 bytes are listed as START~INODE (whole UTF-8 characters); that name and the full name open them; rename, rm, rmdir work; fsck clean" ok ||
    { check "FS-08 zfsd: names over 63 bytes" bad; cat $T/out $T/out2; }

# ---- audit 2026-12-24 FS-04: a commit that fails is said, by the server and to umount ----
# (the disk refuses every write after "cut 0": the timer's commit loses the change; it was dropped without a word and
# umount answered 0)
"$TOOL" mkfs $T/fc.img 8 > /dev/null
printf 'mount\nopen /a wc\nwrite %%1 0 hello\ncut 0\ncommit\nhealth\nopen /b wc\numount\n' > $T/fc.txt; run $T/fc.img $T/fc.txt $T/out
grep -q '^commit -> -5' $T/out && [ "$(grep -c 'saving failed' $T/out)" = 1 ] && grep -q '^health -> 1' $T/out && grep -q '^open -> -' $T/out && grep -q '^umount -> -5' $T/out &&
    check "FS-04 zfsd: a failed commit is said once in the log, the volume then only reads (FS_HEALTH 1), umount answers -EIO" ok ||
    { check "FS-04 zfsd: a failed commit" bad; cat $T/out; }
printf 'mount\nopen /a wc\nwrite %%1 0 hello\ncommit\nhealth\numount\n' > $T/fc.txt; run $T/fc.img $T/fc.txt $T/out
grep -q '^commit -> 0' $T/out && grep -q '^health -> 0' $T/out && grep -q '^umount -> 0' $T/out && ! grep -q 'saving failed' $T/out &&
    check "FS-04 zfsd: ... and a commit that works says nothing" ok || { check "FS-04 zfsd: a commit that works" bad; cat $T/out; }

echo "zfsd-test: $pass passed, $fail failed"
[ $fail = 0 ]
