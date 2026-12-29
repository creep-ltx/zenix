#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenix updating itself, in the emulator (DESIGN D15, docs/d15-self-updates.md section 11). A1200, Kickstart 3.1,
# 2 MB chip + 8 MB fast, an IDE disk with the FFS boot partition (zenixboot, Zenix/zenix = this build's kernel,
# version V1) and the ext2 root of this build, on which "the owner" added a line to /etc/passwd. The bundle (version
# V2) has a kernel built with ZVNUM=V2 and this build's packages zup, base and zenix-tests (the D15 path itself takes
# any; the build's own bundle carries the base group only, DESIGN D22 3.1), with a new /etc/passwd and /etc/motd and a /bin/hello
# that says HELLO. Each setup is one disk and one or more FS-UAE runs; the boot partition is read back on the PC
# (tools/ffsread.py) and the root checked with e2fsck -fn after each.
#   install      the kernel replaced (zenix.old kept), the FFS steps in their order with flushes, the bundle in memory
#                for zup, the root half (the owner's passwd kept, passwd.new written, motd and hello replaced), the
#                bundle's memory back in the pool (free), shells on two consoles keep working while /bin/sh is renamed
#                over; a reboot: the update note read, the bundle renamed .done; then the same bundle offered again:
#                retired at once, the real previous kernel still zenix.old
#   cold         a trial kernel that never confirms, the emulator switched off, a cold start: no evidence, no
#                rollback, a message instead
#   panic, hang  a trial kernel that panics (or resets without confirming) where it would confirm: the warm reset's
#                log is evidence, the 10 s question defaults to the previous version, both halves go back
#   previous     "Zenix (previous)" after a cut right after its first step (the bundle renamed .rejected): the old
#                kernel the default again, the root rolled back
#   powercut     the emulator killed while zup installs: the root has at worst leaks (tools/e2safe.py), marked
#                "needs a check"; the next start checks and repairs it (DESIGN D17), then finishes the install or rolls
#                it back and installs; the root is then e2fsck clean
#   bad          a damaged bundle and a .part: both renamed .bad, the installed system starts
#   refused      a bundle zup refuses (it needs a newer base than any): the kernel comes up and confirms, but the
#                bundle is kept (not .done) and handed over again at the next start, where zup refuses it again
#   nozup        a root without /sbin/zup: boot says so and leaves the note FAILED; the bundle is kept the same way
#   zfsroot      a machine that runs the test-only kernel for a ZenixFS root (kernel-zfs, DESIGN D19 step 1): a bundle
#                whose kernel has no ZenixFS server is refused (renamed .bad, the installed kernel starts); one whose
#                kernel has it (a kernel-zfs of the new version) is installed. The installed kernel is padded to a whole
#                number of 512-byte blocks: the first boot's IDE probe then follows a multi-sector READ (kernel/ide.c)
#   slowzup      a test build (UDIAG=-DDIAG_SLOWZUP: boot's limit 4 min, the bundle's zup hangs as stage 2): boot stops
#                both zups and gives the bundle's memory back only after that (audit3 B4); no zup runs at the prompt
#   sig          the signatures (DESIGN D21 6.4): a release build of zenixboot (RELEASE=1 with a release key made for
#                the test) refuses a bundle without a .sig, with a damaged one, with a test-key signature on a release
#                bundle (which zsign.py itself refuses to make), a test bundle, and UNSIGNED_OK; a test build refuses
#                an unsigned bundle and takes one with UNSIGNED_OK; each renamed .bad with its .sig; then the release
#                build installs a bundle signed by the release key. Every bundle of the other setups is signed with
#                the TEST key (as make bundle does); cold, refused and nozup check that a trial's later starts do not
#                verify again (sigdigest)
# usage: tools/update-test.sh [setup...]     (ZENIX_SERIAL, ZENIX_OUT, ZENIX_BUILD as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZSIGN_TEST_DIR=${ZSIGN_TEST_DIR:-$PWD/build/sign-test}   # one TEST key for every build this test makes (the Makefile's default is each build's own)
BD=${ZENIX_BUILD:-build}
OUT=${ZENIX_OUT:-$(mktemp -d /tmp/zenix-update.XXXXXX)}; mkdir -p "$OUT"
SER=${ZENIX_SERIAL:-/tmp/zenix-update-serial}
SETUPS="${*:-install cold panic hang previous powercut bad refused nozup slowzup zfsroot zfsreal zfscut sig}"
BG=; [ $# = 0 ] && BG=1                 # all of them: side by side (each takes an emulator slot); named ones: in turn
V1=$(sed -n 's/^#define ZENIX_VNUM \([0-9]*\)u$/\1/p' kernel/version.h); V2=$((V1 + 101))
make -s BUILD=$BD $BD/zenixboot $BD/kernel.bin $BD/kernel-zfs.bin $BD/zenix.hdf $BD/pkg/list >"$OUT/make.log" 2>&1 || { tail "$OUT/make.log"; echo "FAIL build"; exit 1; }
B=$(cd "$BD" && pwd)
# the new version, and the trial kernels of the test builds (kernel/syscall.c DIAG_TRIAL: 1 panics, 2 resets, 3 never
# confirms where login would confirm)
make -s BUILD=$OUT/b2 ZVNUM=$V2 $OUT/b2/kernel.bin $OUT/b2/kernel-zfs.bin $OUT/b2/pkg/list >>"$OUT/make.log" 2>&1 || { echo "FAIL build V2"; exit 1; }
for t in 1 2 3; do
    make -s BUILD=$OUT/b2t$t ZVNUM=$V2 DIAG=-DDIAG_TRIAL=$t $OUT/b2t$t/kernel.bin >>"$OUT/make.log" 2>&1 || { echo "FAIL build trial $t"; exit 1; }
done
P=$OUT/pkg; rm -rf $P; mkdir -p $P; cp $OUT/b2/pkg/* $P/
cp rootfs/etc/passwd $OUT/passwd2; echo 'news::9:9::/var/news:/bin/sh' >>$OUT/passwd2
echo ' Zenix updated (update-test)' >$OUT/motd2
python3 -c 'import sys; d = open(sys.argv[1], "rb").read(); assert d.count(b"hello from pid") == 1
open(sys.argv[2], "wb").write(d.replace(b"hello from pid", b"HELLO from pid"))' $OUT/b2/hello.zx $OUT/hello2
python3 tools/mkzup.py repack $P base /etc/passwd=$OUT/passwd2 /etc/motd=$OUT/motd2 >/dev/null &&
python3 tools/mkzup.py repack $P zenix-tests /bin/hello=$OUT/hello2 >/dev/null || { echo "FAIL repack"; exit 1; }
# every bundle signed with the TEST key, as make bundle signs (DESIGN D21 6.3; the key made when missing, never committed)
TKEY=$(python3 tools/zsign.py testkey | cut -d' ' -f1) || { echo "FAIL the test key"; exit 1; }
sign() { python3 tools/zsign.py sign --key ${2:-$TKEY} $1 >/dev/null; }
for k in b2 b2t1 b2t2 b2t3; do
    python3 tools/mkzup.py bundle $OUT/$k.zup --kernel $OUT/$k/kernel.bin $P zup base zenix-tests bench >/dev/null && sign $OUT/$k.zup ||
        { echo "FAIL bundle $k"; exit 1; }
done
make -s BUILD=$OUT/b2s ZVNUM=$V2 UDIAG=-DDIAG_SLOWZUP $OUT/b2s/kernel.bin $OUT/b2s/pkg/list >>$OUT/make.log 2>&1 ||
    { echo "FAIL build slowzup"; exit 1; }
rm -rf $OUT/pkgs; mkdir -p $OUT/pkgs; cp $P/* $OUT/pkgs/; cp $OUT/b2s/pkg/zup.* $OUT/pkgs/
python3 tools/mkzup.py bundle $OUT/b2s.zup --kernel $OUT/b2s/kernel.bin $OUT/pkgs zup base zenix-tests bench >/dev/null &&
    sign $OUT/b2s.zup || { echo "FAIL bundle b2s"; exit 1; }
python3 tools/mkzup.py bundle $OUT/b2z.zup --kernel $OUT/b2/kernel-zfs.bin $P zup base zenix-tests bench >/dev/null &&
    sign $OUT/b2z.zup || { echo "FAIL bundle b2z"; exit 1; }
python3 tools/mkzup.py bundle $OUT/b2min.zup --kernel $OUT/b2/kernel.bin --min 4000000000 $P zup base zenix-tests bench >/dev/null &&
    sign $OUT/b2min.zup || { echo "FAIL bundle b2min"; exit 1; }
# the owner's root: this build's, with a line added to /etc/passwd
cp $B/zenix.hdf $OUT/root.img
cp rootfs/etc/passwd $OUT/passwd1; echo 'owner::1002:100::/home/owner:/bin/sh' >>$OUT/passwd1
printf 'rm /etc/passwd\nwrite %s /etc/passwd\nsif /etc/passwd uid 0\nsif /etc/passwd gid 0\nsif /etc/passwd mode 0100644\n' \
    $OUT/passwd1 >$OUT/dbg
debugfs -w -f $OUT/dbg $OUT/root.img >/dev/null 2>&1
cp $OUT/root.img $OUT/root-nozup.img; debugfs -w -R 'rm /sbin/zup' $OUT/root-nozup.img >/dev/null 2>&1   # setup nozup

# disk NAME BUNDLE [STARTUP]: the setup's disk (its own directory $OUT/NAME)
disk() {
    local d=$OUT/$1; rm -rf $d; mkdir -p $d/boot/S $d/boot/Zenix
    printf '%s\n' "${3:-SYS:zenixboot}" >$d/boot/S/Startup-Sequence
    cp $B/zenixboot $d/boot/zenixboot; cp ${KERNEL1:-$B/kernel.bin} $d/boot/Zenix/zenix
    if [ -n "$2" ]; then cp $2 $d/boot/Zenix/zenix-update.zup; [ -f $2.sig ] && cp $2.sig $d/boot/Zenix/zenix-update.zup.sig; fi
    ffs_put $1 || return 1
}
# the root on ZenixFS (DESIGN D34, the setups zfsreal and zfscut): the same files as $OUT/root.img would hold
zroot_img() {
    [ -f $OUT/zroot.img ] && return 0
    PKGDB=1 RAWIMG=1 tools/mkroot-zenixfs.sh $OUT/zroot.img $BD "$(make -s BUILD=$BD -f Makefile --eval 'pa:;@echo $(UAPPS) $(SBINAPPS) $(NETDRVS:%=drv-%)' pa 2>/dev/null)" 48 >/dev/null || return 1
    zenixfs/build/zenixfs-tool rm $OUT/zroot.img /etc/passwd && zenixfs/build/zenixfs-tool put $OUT/zroot.img $OUT/passwd1 /etc/passwd &&
        zenixfs/build/zenixfs-tool fsck $OUT/zroot.img >/dev/null
}
# ffs_put NAME: the boot partition made again from $OUT/NAME/boot (the files; what the owner would copy in AmigaOS)
ffs_put() {
    local d=$OUT/$1 args=()
    while IFS= read -r f; do args+=("$d/boot/$f=$f"); done < <(cd $d/boot && find . -type f | sed 's#^\./##' | sort)
    python3 tools/mkffs.py $d/ffs.img 16632K ZenixBoot "${args[@]}" >/dev/null || return 1
    if [ -f $d/disk.hdf ]; then python3 tools/ffsread.py $d/disk.hdf --part ZB0 load $d/ffs.img
    else python3 tools/mkcard.py ide $d/disk.hdf $d/ffs.img ${ROOTIMG:-$OUT/root.img} >/dev/null; fi
}
ffs_get() { rm -rf $OUT/$1/boot; mkdir -p $OUT/$1/boot; python3 tools/ffsread.py $OUT/$1/disk.hdf --part ZB0 extract $OUT/$1/boot; }
run() {     # NAME RUN SECONDS SCRIPT
    local d=$OUT/$1
    cat >$d/conf.fs-uae <<EOF
[fs-uae]
accuracy = 1
amiga_model = A1200
kickstart_file = \$ZENIX_KICKSTART_DIR/kicka1200.rom
chip_memory = 2048
fast_memory = 8192
floppy_drive_speed = 0
serial_port = /tmp/zenix-serial
uae_serial_direct = true
hard_drive_0 = $d/disk.hdf
hard_drive_0_controller = ide0
joystick_port_0 = none
joystick_port_1 = none
EOF
    ZENIX_SERIAL=$SER-$1 tools/run-test.sh $d/conf.fs-uae $3 $4 >$d/$2.log 2>&1
    tr -d '\r' <$d/$2.log | sed 's/\x1b\[[0-9;:]*[mK]//g' >$d/$2.txt
    ffs_get $1
    python3 tools/ffsread.py $d/disk.hdf --part ZR0 dump $d/root-$2.img
}
R=""                                    # the results, in order
check() { if [ "$3" = ok ]; then echo "PASS $1: $2"; else echo "FAIL $1: $2"; fi >>$OUT/$1.res; }
has() { grep -aqE -- "$3" $OUT/$1/$2.txt && echo ok || echo bad; }
same() { cmp -s "$1" "$2" && echo ok || echo bad; }
rootok() { e2fsck -fn $OUT/$1/root-$2.img >$OUT/$1/e2fsck-$2.log 2>&1 && echo ok || echo bad; }
rootleak() {  # NAME RUN: e2fsck -fn clean, or it finds only leaks and the volume is marked not clean
    e2fsck -fn $OUT/$1/root-$2.img >$OUT/$1/e2fsck-$2.log 2>&1 && { echo ok; return; }
    python3 -I tools/e2safe.py $OUT/$1/e2fsck-$2.log >$OUT/$1/e2safe-$2.log &&
        dumpe2fs -h $OUT/$1/root-$2.img 2>/dev/null | grep -q '^Filesystem state: *not clean' && echo ok || echo bad
}
rfile() { debugfs -R "cat $3" $OUT/$1/root-$2.img 2>/dev/null; }
rhas() { debugfs -R "stat $3" $OUT/$1/root-$2.img 2>/dev/null | grep -q '^Inode:' && echo yes || echo no; }
inorder() {   # NAME RUN REGEX...: the lines appear in this order
    local f=$OUT/$1/$2.txt n=0 l; shift 2
    for re in "$@"; do l=$(grep -anE -- "$re" $f | awk -F: -v n=$n '$1 > n { print $1; exit }'); [ -n "$l" ] || { echo bad; return; }; n=$l; done
    echo ok
}

S_PROMPT='wait zenix:/# 600'
setup_install() {
    local n=install
    disk $n $OUT/b2.zup || { check $n "the disk" bad; return; }
    cat >$OUT/$n/s1.txt <<EOF
$S_PROMPT
sleep 2
send uname; grep -c owner /etc/passwd; cat /etc/passwd.new | grep -c news; hello | head -1; free\r
sleep 5
send \x1d2
wait zenix login: 30
send root\r
wait zenix:/# 30
send echo c2-\$((1+1))\r
sleep 2
send \x1d1
sleep 1
send cp /bin/sh /tmp/sh.new && chmod 755 /tmp/sh.new && mv /tmp/sh.new /bin/sh && echo renamed-\$((2+2))\r
wait (?m)^renamed-4 60
send \x1d2
sleep 1
send echo c2-\$((2+3)); ls /etc/motd\r
sleep 3
send \x1d1
sleep 1
send reboot\r
wait (?m)^klog: boot [0-9]+, 300
$S_PROMPT
sleep 2
send uname; free; echo zb\x6fk\r
sleep 4
stop
EOF
    run $n 1 900 $OUT/$n/s1.txt
    local b=$OUT/$n/boot/Zenix
    check $n "the order on the boot partition: state, zenix.new written and flushed, zenix -> zenix.old, flushed, zenix.new -> zenix, flushed, state trial" \
        "$(inorder $n 1 'update: installing version '$V2 'state installing' 'writing zenix.new' 'update: flushed' 'renamed zenix to zenix.old' 'update: flushed' 'renamed zenix.new to zenix' 'update: flushed' 'state trial')"
    check $n "the kernel reserved the bundle and gave it back after zup" "$(inorder $n 1 'update: a bundle of [0-9]+ bytes at 0x[0-9a-f]+, kept for zup' '^zup: installing zup '$V2' first' '^zup: installed Zenix .*\('$V2'\)' "update: the bundle's [0-9]+ bytes are free again")"
    check $n "the new kernel runs (uname)" "$(has $n 1 "^Zenix 0\.2 \($V2\) m68k")"
    check $n "the root half: the owner's passwd kept, passwd.new written (news), hello replaced, motd replaced" \
        "$(grep -aqx 1 $OUT/$n/1.txt && grep -aq 'HELLO from pid' $OUT/$n/1.txt && grep -aq 'Zenix updated (update-test)' $OUT/$n/1.txt && echo ok || echo bad)"
    check $n "login shows the result line, with the kept passwd" "$(has $n 1 '^zup: installed Zenix 0\.2 \('$V2'\).*kept your /etc/passwd')"
    check $n "shells on two consoles keep working while /bin/sh is renamed over" "$(grep -aq '^c2-2$' $OUT/$n/1.txt && grep -aq '^renamed-4$' $OUT/$n/1.txt && grep -aq '^c2-5$' $OUT/$n/1.txt && echo ok || echo bad)"
    local f1 f2
    f1=$(grep -a '^fast RAM free' $OUT/$n/1.txt | sed -n 1p | grep -oE '[0-9]+'); f2=$(grep -a '^fast RAM free' $OUT/$n/1.txt | sed -n 2p | grep -oE '[0-9]+')
    # with memory protection on (tools/mmu-suite.sh) the translation tables' pool keeps the pages it grew by for the
    # bundle's tables in zup's tree (D60 section 4: the pool keeps its pages): 4 KB in FS-UAE's 040, 5 in Amiberry's
    # (D60 stage 5; the cause read from the code, not measured apart)
    local tol=0; grep -aq '^mmu: memory protection on' $OUT/$n/1.txt && tol=8
    check $n "the bundle's memory is back in the pool: free after the update ($f1 KB) is free without one ($f2 KB${tol:+, less $tol KB of tables with protection})" "$([ -n "$f1" ] && [ -n "$f2" ] && [ "$f1" -le "$f2" ] && [ "$f1" -ge $((f2 - tol)) ] && echo ok || echo bad)"
    check $n "the next start reads the confirmation and renames the bundle .done" "$(inorder $n 1 'reboot: filesystems synced' 'version '$V2' came up' 'renamed zenix-update.zup to zenix-update.done' 'state confirmed')"
    check $n "boot partition: zenix is the new kernel, zenix.old the old one, the bundle .done, state confirmed" \
        "$([ "$(same $b/zenix $OUT/b2/kernel.bin)" = ok ] && [ "$(same $b/zenix.old $B/kernel.bin)" = ok ] && [ -f $b/zenix-update.done ] && [ ! -f $b/zenix-update.zup ] && grep -q '^phase confirmed$' $b/state && echo ok || echo bad)"
    check $n "the signature: checked once (signed by the test key) before the kernel steps, renamed with the bundle (.done.sig)" \
        "$([ "$(inorder $n 1 'update: checking its signature' 'update: signed by test key [0-9a-f]{16} \(checked in [0-9]+\.[0-9]+ s\)' 'update: installing version '$V2)" = ok ] && [ "$(grep -ac 'checking its signature' $OUT/$n/1.txt)" = 1 ] && [ "$(same $b/zenix-update.done.sig $OUT/b2.zup.sig)" = ok ] && [ ! -f $b/zenix-update.zup.sig ] && grep -q '^sigdigest [0-9a-f]\{64\}$' $b/state && echo ok || echo bad)"
    check $n "the boot partition's bitmap is valid after the flushes (root block flag -1)" "$([ "$(python3 tools/ffsread.py $OUT/$n/disk.hdf --part ZB0 rootflag)" = -1 ] && echo ok || echo bad)"
    check $n "the root: e2fsck -fn clean" "$(rootok $n 1)"
    check $n "a shell prompt after the second boot" "$(has $n 1 '^zbok$')"
    # the same bundle offered again: retired at once, nothing installed, the real previous kernel kept
    cp $OUT/b2.zup $b/zenix-update.zup; cp $OUT/b2.zup.sig $b/zenix-update.zup.sig; ffs_put $n
    cat >$OUT/$n/s2.txt <<EOF
$S_PROMPT
sleep 2
send echo zb\x6fk\r
sleep 3
stop
EOF
    run $n 2 600 $OUT/$n/s2.txt
    check $n "the bundle offered again: retired at once, not installed again" "$(has $n 2 'version '$V2' is installed and confirmed already')"
    check $n "... and zenix.old is still the real previous kernel" "$([ "$(same $b/zenix.old $B/kernel.bin)" = ok ] && [ "$(same $b/zenix $OUT/b2/kernel.bin)" = ok ] && echo ok || echo bad)"
    check $n "... a shell prompt" "$(has $n 2 '^zbok$')"
}
setup_cold() {
    local n=cold
    disk $n $OUT/b2t3.zup || { check $n "the disk" bad; return; }
    printf '%s\nsleep 3\nstop\n' "$S_PROMPT" >$OUT/$n/s1.txt
    run $n 1 900 $OUT/$n/s1.txt
    check $n "the trial kernel came up (it never confirms: a test build)" "$(has $n 1 'diag: DIAG_TRIAL=3: not confirming')"
    head -c 40 $OUT/b2.zup.sig >$OUT/$n/boot/Zenix/zenix-update.zup.sig.part; ffs_put $n     # a .sig copy cut off
    printf '%s\nsleep 2\nsend uname; echo zb\\x6fk\\r\nsleep 3\nstop\n' "$S_PROMPT" >$OUT/$n/s2.txt
    run $n 2 900 $OUT/$n/s2.txt
    check $n "a cut-off .sig.part is deleted" "$(grep -aq 'zenix-update.zup.sig.part was not copied to the end: deleted' $OUT/$n/2.txt && [ ! -f $OUT/$n/boot/Zenix/zenix-update.zup.sig.part ] && [ -f $OUT/$n/boot/Zenix/zenix-update.zup.sig ] && echo ok || echo bad)"
    check $n "a cold start in the trial: no evidence, no question, a message" \
        "$(grep -aq 'was installed and not yet confirmed; if it misbehaves, choose Zenix (previous)' $OUT/$n/2.txt && ! grep -aq 'start the previous version' $OUT/$n/2.txt && echo ok || echo bad)"
    check $n "... the new kernel starts again, nothing rolled back" "$(grep -aq "^Zenix 0\.2 ($V2) m68k" $OUT/$n/2.txt && [ "$(same $OUT/$n/boot/Zenix/zenix $OUT/b2t3/kernel.bin)" = ok ] && grep -q '^phase trial$' $OUT/$n/boot/Zenix/state && grep -q '^handovers 2$' $OUT/$n/boot/Zenix/state && echo ok || echo bad)"
    check $n "... the root half still in place (passwd.new)" "$([ "$(rhas $n 2 /etc/passwd.new)" = yes ] && echo ok || echo bad)"
    check $n "the trial's second start does not check the signature again (sigdigest), the first did" \
        "$(grep -aq 'update: signed by test key' $OUT/$n/1.txt && grep -aq "its signature was verified at the trial's first start (sigdigest)" $OUT/$n/2.txt && ! grep -aq 'checking its signature' $OUT/$n/2.txt && echo ok || echo bad)"
    check $n "the root: e2fsck -fn clean" "$(rootok $n 2)"
}
setup_fail() {   # panic or hang
    local n=$1 t=$2 what=$3
    disk $n $OUT/b2t$t.zup || { check $n "the disk" bad; return; }
    printf '%s\nsleep 2\nsend uname; grep -c owner /etc/passwd; ls /etc/passwd.new; hello | head -1; echo zb\\x6fk\\r\nsleep 4\nstop\n' "wait (?m)^klog: boot 2, 600
$S_PROMPT" >$OUT/$n/s1.txt
    run $n 1 900 $OUT/$n/s1.txt
    check $n "the trial kernel installed the root half, then failed instead of confirming" "$(inorder $n 1 '^zup: installed Zenix .*\('$V2'\)' 'diag: DIAG_TRIAL='$t': not confirming')"
    check $n "the warm reset's log is evidence: the question, the previous version by default" \
        "$(inorder $n 1 'not confirming' "Zenix $V2 $what - start the previous version\\? \\(Y in 10 s\\) previous" 'renamed zenix-update.zup to zenix-update.rejected' 'renamed zenix to zenix.rejected' 'renamed zenix.old to zenix' 'state rejected')"
    check $n "the old kernel runs and zup put the root back (the flag)" "$(inorder $n 1 'Zenix \(previous\) was chosen: putting the version before '$V2' back' "^Zenix 0\\.2 \\($V1\\) m68k")"
    check $n "the root is the old version: the owner's passwd, no passwd.new, hello says hello" \
        "$(grep -aqx 1 $OUT/$n/1.txt && grep -aq 'passwd.new: not found' $OUT/$n/1.txt && grep -aq '^hello from pid' $OUT/$n/1.txt && echo ok || echo bad)"
    local b=$OUT/$n/boot/Zenix
    check $n "boot partition: zenix the old kernel, zenix.rejected the new one, the bundle .rejected" \
        "$([ "$(same $b/zenix $B/kernel.bin)" = ok ] && [ "$(same $b/zenix.rejected $OUT/b2t$t/kernel.bin)" = ok ] && [ -f $b/zenix-update.rejected ] && [ -f $b/zenix-update.rejected.sig ] && [ ! -f $b/zenix-update.zup.sig ] && [ ! -f $b/zenix.old ] && grep -q '^phase rejected$' $b/state && echo ok || echo bad)"
    check $n "the root: e2fsck -fn clean" "$(rootok $n 1)"
    check $n "a shell prompt" "$(has $n 1 '^zbok$')"
}
setup_previous() {
    local n=previous
    disk $n $OUT/b2t3.zup || { check $n "the disk" bad; return; }
    printf '%s\nsleep 3\nstop\n' "$S_PROMPT" >$OUT/$n/s1.txt
    run $n 1 900 $OUT/$n/s1.txt
    check $n "the update installed (a trial kernel that never confirms)" "$(has $n 1 '^zup: installed Zenix .*\('$V2'\)')"
    # PREVIOUS cut right after its first step: the bundle is .rejected, the kernels not yet swapped; then PREVIOUS again
    mv $OUT/$n/boot/Zenix/zenix-update.zup $OUT/$n/boot/Zenix/zenix-update.rejected
    printf 'SYS:zenixboot PREVIOUS\n' >$OUT/$n/boot/S/Startup-Sequence
    ffs_put $n
    printf '%s\nsleep 2\nsend uname; ls /etc/passwd.new; hello | head -1; echo zb\\x6fk\\r\nsleep 4\nstop\n' "$S_PROMPT" >$OUT/$n/s2.txt
    run $n 2 900 $OUT/$n/s2.txt
    check $n "PREVIOUS after a cut that renamed the bundle: the old kernel the default again" \
        "$(inorder $n 2 'renamed zenix to zenix.rejected' 'renamed zenix.old to zenix' 'state rejected')"
    check $n "... the old kernel runs and zup rolled the root back" "$(grep -aq "^Zenix 0\\.2 ($V1) m68k" $OUT/$n/2.txt && grep -aq 'passwd.new: not found' $OUT/$n/2.txt && grep -aq '^hello from pid' $OUT/$n/2.txt && echo ok || echo bad)"
    check $n "... boot partition: zenix old, zenix.rejected new" "$([ "$(same $OUT/$n/boot/Zenix/zenix $B/kernel.bin)" = ok ] && [ "$(same $OUT/$n/boot/Zenix/zenix.rejected $OUT/b2t3/kernel.bin)" = ok ] && echo ok || echo bad)"
    check $n "the root: e2fsck -fn clean" "$(rootok $n 2)"
}
setup_powercut() {
    local n=powercut d
    for d in 0 3 8 15; do               # the cut must land inside zup's install: try later and later
        disk $n $OUT/b2t3.zup || { check $n "the disk" bad; return; }
        printf 'wait (?m)^zup: installing %s \\(0\\.2\\) 900\nsleep %s\nstop\n' $V2 $d >$OUT/$n/s1.txt
        run $n 1 900 $OUT/$n/s1.txt
        [ "$(rhas $n 1 /var/lib/zpkg/journal)" = yes ] && break
    done
    check $n "the emulator killed while zup installs (a journal left; cut ${d}s into it)" "$([ "$(rhas $n 1 /var/lib/zpkg/journal)" = yes ] && echo ok || echo bad)"
    printf '%s\nsleep 2\nsend uname; grep -c owner /etc/passwd; ls /etc/passwd.new; hello | head -1; echo zb\\x6fk\\r\nsleep 4\nstop\n' "$S_PROMPT" >$OUT/$n/s2.txt
    run $n 2 900 $OUT/$n/s2.txt
    # a cut while the journal itself was written (it is written and synced before any change) leaves one without its
    # "end" line: "cut short, nothing had been changed" is then the right answer, and the install follows
    check $n "the next start: the journal finished, rolled back or found cut short, then installed" \
        "$(inorder $n 2 'a journal from an install that did not end' '(finished the install of|rolled the unfinished install of) '$V2'|the journal was cut short: nothing had been changed' "update: the bundle's [0-9]+ bytes are free again")"
    check $n "... the root is the new version" "$(grep -aqx 1 $OUT/$n/2.txt && grep -aq '^/etc/passwd.new' $OUT/$n/2.txt && grep -aq 'HELLO from pid' $OUT/$n/2.txt && echo ok || echo bad)"
    # (debugfs also lists a removed name that opens a directory block, with inode 0: not a file, skipped)
    check $n "... no journal left, no .zup-new" "$([ "$(rhas $n 2 /var/lib/zpkg/journal)" = no ] && ! debugfs -R 'ls -l /bin' $OUT/$n/root-2.img 2>/dev/null | awk '$1 != 0' | grep -q zup-new && echo ok || echo bad)"
    # ext2 has no journal: the cut may land inside a request that writes several blocks (most of zup's are), and
    # what is left must be a leak only (tools/e2safe.py; audit 2026-10-26 F5), on a root marked "needs a check"; the
    # next start checks and repairs it before zup's recovery runs (DESIGN D17), so then it is clean
    check $n "the root after the cut: e2fsck -fn clean, or at worst leaks with the root marked \"needs a check\"" "$(rootleak $n 1)"
    check $n "the next start checks the root with fsck.ext2 before zup's recovery" \
        "$(inorder $n 2 'boot: the root was not shut down cleanly: fsck.ext2 -y' 'fsck.ext2: ([0-9]+ repair\(s\) made|clean)$' 'zup: a journal from an install that did not end')"
    check $n "... and after it the root is e2fsck -fn clean (not only leaks)" "$(rootok $n 2)"
}
setup_bad() {
    local n=bad
    python3 -c 'import sys; d = bytearray(open(sys.argv[1], "rb").read()); d[len(d) // 2] ^= 0x10; open(sys.argv[2], "wb").write(d)' $OUT/b2.zup $OUT/bad.zup
    cp $OUT/b2.zup.sig $OUT/bad.zup.sig         # the header and the table are b2's: the signature verifies, a part does not
    disk $n $OUT/bad.zup || { check $n "the disk" bad; return; }
    head -c 1000 $OUT/b2.zup >$OUT/$n/boot/Zenix/zenix-update.zup.part; ffs_put $n
    printf '%s\nsleep 2\nsend uname; echo zb\\x6fk\\r\nsleep 3\nstop\n' "$S_PROMPT" >$OUT/$n/s1.txt
    run $n 1 900 $OUT/$n/s1.txt
    check $n "a .part (a copy cut off) is renamed .bad" "$(has $n 1 'zenix-update.zup.part was not copied to the end: renamed zenix-update.bad')"
    check $n "a damaged bundle is renamed .bad with the reason (after its signature verified), its .sig .bad.sig" \
        "$([ "$(inorder $n 1 'update: signed by test key' 'zenix-update.zup is not used: a part does not match its SHA-256')" = ok ] && [ -f $OUT/$n/boot/Zenix/zenix-update.bad.sig ] && [ ! -f $OUT/$n/boot/Zenix/zenix-update.zup.sig ] && echo ok || echo bad)"
    check $n "the installed system starts" "$(grep -aq "^Zenix 0\\.2 ($V1) m68k" $OUT/$n/1.txt && [ "$(same $OUT/$n/boot/Zenix/zenix $B/kernel.bin)" = ok ] && [ ! -f $OUT/$n/boot/Zenix/zenix.old ] && echo ok || echo bad)"
}
# refused / nozup: the root half fails (zup refuses the bundle, or there is no zup), the kernel confirms (login on
# console 1); the next start must keep the bundle and hand it over again (audit3 B1: it was retired as done)
setup_rootfail() {
    local n=$1 zup=$2 why=$3
    disk $n $zup || { check $n "the disk" bad; return; }
    cat >$OUT/$n/s1.txt <<EOF
$S_PROMPT
sleep 2
send reboot\r
wait (?m)^klog: boot 2, 300
wait (?m)^login: warning: root has no password 900
sleep 3
send uname; echo zb\x6fk\r
sleep 3
stop
EOF
    run $n 1 1500 $OUT/$n/s1.txt
    local b=$OUT/$n/boot/Zenix
    check $n "the kernel installed, the root half failed ($why)" "$(inorder $n 1 'update: installing version '$V2 'state trial' "$why")"
    check $n "the next start: it came up, but the bundle is kept and handed over again" \
        "$(inorder $n 1 'reboot: filesystems synced' 'Zenix '$V2' came up, but its root half was not installed' 'version '$V2' in trial: the bundle goes to Zenix again' "$why")"
    check $n "... not retired: no 'the update is done', no .done" "$(! grep -aq 'the update is done' $OUT/$n/1.txt && [ -f $b/zenix-update.zup ] && [ ! -f $b/zenix-update.done ] && grep -q '^phase trial$' $b/state && echo ok || echo bad)"
    check $n "... the signature checked at the first start only (sigdigest at the second)" \
        "$([ "$(grep -ac 'checking its signature' $OUT/$n/1.txt)" = 1 ] && [ "$(inorder $n 1 'update: signed by test key' 'reboot: filesystems synced' "verified at the trial's first start \(sigdigest\)")" = ok ] && echo ok || echo bad)"
    check $n "... the new kernel runs, a shell prompt" "$(grep -aq "^Zenix 0\.2 ($V2) m68k" $OUT/$n/1.txt && grep -aq '^zbok$' $OUT/$n/1.txt && echo ok || echo bad)"
    check $n "the root: e2fsck -fn clean" "$(rootok $n 1)"
}
setup_slowzup() {
    local n=slowzup
    disk $n $OUT/b2s.zup || { check $n "the disk" bad; return; }
    printf '%s\n%s\nsleep 2\nsend echo ==ps; ps; echo ==pse; echo zb\\x6fk\\r\nsleep 4\nstop\n' 'wait boot: /sbin/zup stopped 900' "$S_PROMPT" >$OUT/$n/s1.txt
    run $n 1 900 $OUT/$n/s1.txt
    check $n "zup installed the new zup (its manifest), which hangs as stage 2; boot stops after its limit" \
        "$([ "$(inorder $n 1 '^zup: diag: DIAG_SLOWZUP: stage 2 hangs' 'boot: /sbin/zup stopped after')" = ok ] &&
           rfile $n 1 /var/lib/zpkg/zup.manifest | grep -q "^version $V2 " && echo ok || echo bad)"
    check $n "... the bundle's memory is given back only after both zups are stopped" \
        "$(inorder $n 1 'boot: /sbin/zup stopped after' "update: the bundle's [0-9]+ bytes are free again" 'zenix:/#')"
    check $n "... both zups' last messages are on the console before boot stopped them (stage 1's progress, stage 2's message through printf)" \
        "$(inorder $n 1 '^zup: installing zup '$V2' first' '^zup: diag: DIAG_SLOWZUP: stage 2 hangs' 'boot: /sbin/zup stopped after')"
    check $n "... no zup runs at the prompt (ps)" "$(awk '$0 == "==ps" { f = 1; next } $0 == "==pse" { f = 0 } f' $OUT/$n/1.txt | grep -aqE ' zup$' && echo bad || { grep -aqx '==pse' $OUT/$n/1.txt && echo ok || echo bad; })"
    check $n "... a shell prompt" "$(has $n 1 '^zbok$')"
    check $n "the root: e2fsck -fn clean" "$(rootok $n 1)"
}
setup_zfsroot() {
    local n=zfsroot b=$OUT/zfsroot/boot/Zenix k=$OUT/kzfs512.bin
    # the installed kernel padded with zeros to a whole number of 512-byte blocks (zenixboot and the kernel ignore bytes
    # after the relocation table): AmigaOS's last IDE command before the hand-over is then a READ of several sectors
    # (the file's last blocks, read whole), after which FS-UAE 3.2 handed out a stale sector as IDENTIFY's data unless
    # the kernel starts the drive's transfer afresh first (kernel/ide.c ide_identify: a READ of one sector)
    cp $B/kernel-zfs.bin $k; python3 -c 'import os, sys; f = open(sys.argv[1], "ab"); f.write(bytes(-os.path.getsize(sys.argv[1]) % 512))' $k
    check $n "the installed kernel-zfs is a whole number of 512-byte blocks ($(stat -c %s $k) bytes)" "$([ $(( $(stat -c %s $k) % 512 )) = 0 ] && echo ok || echo bad)"
    KERNEL1=$k disk $n $OUT/b2.zup || { check $n "the disk" bad; return; }
    printf '%s\nsleep 2\nsend uname; echo zb\\x6fk\\r\nsleep 3\nstop\n' "$S_PROMPT" >$OUT/$n/s1.txt
    run $n 1 900 $OUT/$n/s1.txt
    check $n "a bundle whose kernel has no ZenixFS server, on a machine with the ZenixFS kernel: refused, renamed .bad" \
        "$(has $n 1 'zenix-update.zup is not used: its kernel has no ZenixFS server, and this machine runs a kernel for a ZenixFS root \(kernel-zfs\); renamed zenix-update.bad')"
    check $n "... the installed kernel starts, nothing replaced" "$(grep -aq "^Zenix 0\\.2 ($V1) m68k" $OUT/$n/1.txt && [ "$(same $b/zenix $k)" = ok ] && [ ! -f $b/zenix.old ] && [ -f $b/zenix-update.bad ] && grep -aq '^zbok$' $OUT/$n/1.txt && echo ok || echo bad)"
    rm -f $b/zenix-update.bad $b/zenix-update.bad.sig; cp $OUT/b2z.zup $b/zenix-update.zup; cp $OUT/b2z.zup.sig $b/zenix-update.zup.sig; ffs_put $n
    run $n 2 900 $OUT/$n/s1.txt
    check $n "a bundle with a ZenixFS kernel (kernel-zfs of the new version) is installed" \
        "$(grep -aq 'update: installing version '$V2 $OUT/$n/2.txt && grep -aq "^Zenix 0\\.2 ($V2) m68k" $OUT/$n/2.txt && [ "$(same $b/zenix $OUT/b2/kernel-zfs.bin)" = ok ] && [ "$(same $b/zenix.old $k)" = ok ] && echo ok || echo bad)"
    check $n "the root: e2fsck -fn clean" "$(rootok $n 2)"
}
ztool() { zenixfs/build/zenixfs-tool "$@"; }
zfsok() { ztool fsck $OUT/$1/root-$2.img >$OUT/$1/zfsck-$2.log 2>&1 && echo ok || echo bad; }
# zfsreal: a real ZenixFS root behind zenixboot (zfsroot's machine has an ext2 root): the bundle with the ZenixFS kernel is
# installed, both halves, on that root: zup's journal, rename-over and "kept" rules; confirmed at login; retired at the next
# start; "Zenix (previous)" takes kernel and root back. A bundle with the shipped kernel is refused, nothing replaced.
setup_zfsreal() {
    local n=zfsreal b=$OUT/zfsreal/boot/Zenix
    zroot_img || { check $n "the ZenixFS root image" bad; return; }
    ROOTIMG=$OUT/zroot.img KERNEL1=$B/kernel-zfs.bin disk $n $OUT/b2.zup || { check $n "the disk" bad; return; }
    printf '%s\nsleep 2\nsend mount; uname; echo zb\\x6fk\\r\nsleep 3\nstop\n' "$S_PROMPT" >$OUT/$n/s1.txt
    run $n 1 900 $OUT/$n/s1.txt
    check $n "the root is ZenixFS, started through zenixboot" "$(has $n 1 '^ide0p[0-9]+ +/ +zenixfs ')"
    check $n "a bundle with the shipped kernel: refused, renamed .bad, the installed kernel starts" \
        "$(grep -aq 'zenix-update.zup is not used: its kernel has no ZenixFS server' $OUT/$n/1.txt && [ "$(same $b/zenix $B/kernel-zfs.bin)" = ok ] && [ -f $b/zenix-update.bad ] && grep -aq "^Zenix 0\\.2 ($V1) m68k" $OUT/$n/1.txt && echo ok || echo bad)"
    rm -f $b/zenix-update.bad $b/zenix-update.bad.sig; cp $OUT/b2z.zup $b/zenix-update.zup; cp $OUT/b2z.zup.sig $b/zenix-update.zup.sig; ffs_put $n
    cat >$OUT/$n/s2.txt <<EOF
$S_PROMPT
sleep 2
send uname; mount; grep -c owner /etc/passwd; grep -c news /etc/passwd.new; hello | head -1; /sbin/zup -l | head -3; df; echo zb\x6fk\r
wait (?m)^zbok 60
sleep 1
send sync; reboot\r
wait (?m)^klog: boot [0-9]+, 300
$S_PROMPT
sleep 2
send uname; ls /var/lib/zpkg/journal; echo zb\x6fk2\r
wait (?m)^zbok2 60
sleep 1
stop
EOF
    run $n 2 1200 $OUT/$n/s2.txt
    check $n "the bundle with the ZenixFS kernel: installed, the new kernel runs on the ZenixFS root" \
        "$(grep -aq 'update: installing version '$V2 $OUT/$n/2.txt && grep -aq "^Zenix 0\\.2 ($V2) m68k" $OUT/$n/2.txt && grep -aqE '^ide0p[0-9]+ +/ +zenixfs ' $OUT/$n/2.txt && [ "$(same $b/zenix $OUT/b2/kernel-zfs.bin)" = ok ] && [ "$(same $b/zenix.old $B/kernel-zfs.bin)" = ok ] && echo ok || echo bad)"
    check $n "zup's root half on ZenixFS: the owner's passwd kept, passwd.new, hello replaced, the result line" \
        "$(grep -aq 'HELLO from pid' $OUT/$n/2.txt && grep -aq "^zup: installed Zenix .*($V2).*kept your /etc/passwd" $OUT/$n/2.txt && echo ok || echo bad)"
    check $n "df on the ZenixFS root" "$(has $n 2 '^ide0p[0-9]+ +[0-9]+ +[0-9]+ +[0-9]+ +[0-9]+% .*/$')"
    check $n "the host: fsck of the root after the update, clean" "$(zfsok $n 2)"
    check $n "... no journal, no .zup-new left" "$(! ztool stat $OUT/$n/root-2.img /var/lib/zpkg/journal >/dev/null 2>&1 && ! ztool ls $OUT/$n/root-2.img /bin 2>/dev/null | grep -q zup-new && echo ok || echo bad)"
    printf 'SYS:zenixboot PREVIOUS\n' >$OUT/$n/boot/S/Startup-Sequence; ffs_put $n
    printf '%s\nsleep 2\nsend uname; ls /etc/passwd.new; hello | head -1; mount; echo zb\\x6fk\\r\nsleep 4\nstop\n' "$S_PROMPT" >$OUT/$n/s3.txt
    run $n 3 900 $OUT/$n/s3.txt
    check $n "PREVIOUS: the old kernel and the root rolled back, on ZenixFS" \
        "$(grep -aq "^Zenix 0\\.2 ($V1) m68k" $OUT/$n/3.txt && grep -aq 'passwd.new: not found' $OUT/$n/3.txt && grep -aq '^hello from pid' $OUT/$n/3.txt && grep -aqE '^ide0p[0-9]+ +/ +zenixfs ' $OUT/$n/3.txt && echo ok || echo bad)"
    check $n "the host: fsck after the way back, clean" "$(zfsok $n 3)"
}
# zfscut: the emulator killed while zup installs on a ZenixFS root: the next start finishes or rolls back, no fsck at boot
setup_zfscut() {
    local n=zfscut d
    zroot_img || { check $n "the ZenixFS root image" bad; return; }
    for d in 0 2 5 9 15; do
        ROOTIMG=$OUT/zroot.img KERNEL1=$B/kernel-zfs.bin disk $n $OUT/b2z.zup || { check $n "the disk" bad; return; }
        printf 'wait (?m)^zup: installing %s \\(0\\.2\\) 900\nsleep %s\nstop\n' $V2 $d >$OUT/$n/s1.txt
        run $n 1 900 $OUT/$n/s1.txt
        ztool stat $OUT/$n/root-1.img /var/lib/zpkg/journal >/dev/null 2>&1 && break
    done
    check $n "the emulator killed while zup installs (a journal left; cut ${d}s into it)" "$(ztool stat $OUT/$n/root-1.img /var/lib/zpkg/journal >/dev/null 2>&1 && echo ok || echo bad)"
    check $n "the host: fsck right after the cut, clean (no check needed: atomic commits)" "$(zfsok $n 1)"
    printf '%s\nsleep 2\nsend uname; grep -c owner /etc/passwd; ls /etc/passwd.new; hello | head -1; echo zb\\x6fk\\r\nsleep 4\nstop\n' "$S_PROMPT" >$OUT/$n/s2.txt
    run $n 2 900 $OUT/$n/s2.txt
    check $n "the next start: the journal finished, rolled back or found cut short, then installed" \
        "$(inorder $n 2 'a journal from an install that did not end' '(finished the install of|rolled the unfinished install of) '$V2'|the journal was cut short: nothing had been changed' "update: the bundle's [0-9]+ bytes are free again")"
    check $n "... the root is the new version" "$(grep -aqx 1 $OUT/$n/2.txt && grep -aq '^/etc/passwd.new' $OUT/$n/2.txt && grep -aq 'HELLO from pid' $OUT/$n/2.txt && echo ok || echo bad)"
    check $n "boot ran no filesystem check" "$(grep -aq 'fsck' $OUT/$n/2.txt && echo bad || echo ok)"
    check $n "the host: fsck after it, clean, no journal" "$([ "$(zfsok $n 2)" = ok ] && ! ztool stat $OUT/$n/root-2.img /var/lib/zpkg/journal >/dev/null 2>&1 && echo ok || echo bad)"
}
# sig: one boot partition with a zenixboot (and its Zenix/) per case; the refused cases have a file that is not a
# kernel as Zenix/zenix, so zenixboot goes back to AmigaOS after refusing and the Startup-Sequence runs the next one
setup_sig() {
    local n=sig d=$OUT/sig k=$OUT/sigkeys c
    rm -rf $d $k; mkdir -p $d/boot/S $k/pub
    # a release key made for this test only (never a real one), and a release build of zenixboot that trusts it
    openssl genpkey -algorithm ed25519 -out $k/rel.key 2>/dev/null && openssl pkey -in $k/rel.key -pubout -out $k/pub/zenix-release-test.pub 2>/dev/null ||
        { check $n "a release key for the test (openssl)" bad; return; }
    tools/seed-make.sh -s BUILD=$OUT/rel RELEASE=1 RELEASE_KEYS=$k/pub $OUT/rel/zenixboot >$d/make.log 2>&1 || { check $n "the release build of zenixboot" bad; return; }
    local relid; relid=$(python3 tools/zsign.py keyid $k/pub/zenix-release-test.pub)
    python3 tools/mkzup.py bundle $d/rel.zup --channel testing --kernel $OUT/b2/kernel.bin $P zup base zenix-tests bench >/dev/null &&
        sign $d/rel.zup $k/rel.key || { check $n "a release bundle signed by the release key" bad; return; }
    check $n "zsign.py refuses to sign a release bundle with the test key" "$(cp $d/rel.zup $d/relt.zup; sign $d/relt.zup 2>/dev/null && echo bad || echo ok)"
    # the forged one: the test key's signature over the release bundle (zsign.py told not to know the test key)
    cp $d/rel.zup $d/relt.zup; ZSIGN_TEST_DIR=$d/none python3 tools/zsign.py sign --key $TKEY $d/relt.zup >/dev/null ||
        { check $n "a test-key signature on a release bundle" bad; return; }
    python3 -c 'import sys; d = bytearray(open(sys.argv[1], "rb").read()); d[40] ^= 1; open(sys.argv[2], "wb").write(d)' $d/rel.zup.sig $d/bad.sig
    python3 -c 'import sys; d = bytearray(open(sys.argv[1], "rb").read()); d[len(d) // 2] ^= 0x10; open(sys.argv[2], "wb").write(d)' $OUT/b2.zup $d/dmg.zup
    case1() {   # DIR ZENIXBOOT BUNDLE [SIG] [KERNEL]
        mkdir -p $d/boot/$1/Zenix; cp $2 $d/boot/$1/zenixboot; cp $3 $d/boot/$1/Zenix/zenix-update.zup
        [ -n "$4" ] && cp $4 $d/boot/$1/Zenix/zenix-update.zup.sig
        if [ -n "$5" ]; then cp $5 $d/boot/$1/Zenix/zenix; else echo 'not a kernel' >$d/boot/$1/Zenix/zenix; fi
    }
    case1 c1 $OUT/rel/zenixboot $d/rel.zup                           # release build: no .sig
    case1 c2 $OUT/rel/zenixboot $d/rel.zup $d/bad.sig                # a damaged .sig
    case1 c3 $OUT/rel/zenixboot $d/rel.zup $d/relt.zup.sig           # the test key over a release bundle
    case1 c4 $OUT/rel/zenixboot $OUT/b2.zup $OUT/b2.zup.sig          # a test bundle, rightly signed by the test key
    case1 c5 $OUT/rel/zenixboot $d/rel.zup                           # UNSIGNED_OK on a release build
    case1 t1 $B/zenixboot $OUT/b2.zup                                # test build: no .sig
    case1 t2 $B/zenixboot $d/dmg.zup                                 # test build, UNSIGNED_OK: taken, then its damaged part
    case1 c6 $OUT/rel/zenixboot $d/rel.zup $d/rel.zup.sig $B/kernel.bin   # release build, release key: installed
    printf 'FailAt 21\nSYS:c1/zenixboot\nSYS:c2/zenixboot\nSYS:c3/zenixboot\nSYS:c4/zenixboot\nSYS:c5/zenixboot UNSIGNED_OK\nSYS:t1/zenixboot\nSYS:t2/zenixboot UNSIGNED_OK\nSYS:c6/zenixboot\n' >$d/boot/S/Startup-Sequence
    ffs_put $n || { check $n "the disk" bad; return; }
    printf '%s\nsleep 2\nsend uname; echo zb\\x6fk\\r\nsleep 3\nstop\n' "$S_PROMPT" >$d/s1.txt
    run $n 1 900 $d/s1.txt
    local b=$d/boot ok
    badsig() { [ -f $b/$1/Zenix/zenix-update.bad ] && [ ! -f $b/$1/Zenix/zenix-update.zup ] && { [ -z "$2" ] || [ -f $b/$1/Zenix/zenix-update.bad.sig ]; } && [ ! -f $b/$1/Zenix/zenix-update.zup.sig ] && echo ok || echo bad; }
    check $n "release build, no .sig: refused, renamed .bad" "$([ "$(has $n 1 'zenix-update.zup is not used: it has no signature \(Zenix/zenix-update.zup.sig\); renamed zenix-update.bad')" = ok ] && [ "$(badsig c1)" = ok ] && echo ok || echo bad)"
    check $n "... a damaged .sig: refused (does not verify), both renamed (.bad, .bad.sig)" \
        "$([ "$(has $n 1 'zenix-update.zup is not used: its signature does not verify')" = ok ] && [ "$(badsig c2 1)" = ok ] && echo ok || echo bad)"
    check $n "... the test key's signature on a release bundle: refused (its key named, not a release key)" \
        "$([ "$(has $n 1 "is not used: it is signed by key $(python3 tools/zsign.py keyid ${TKEY%.key}.pub), not a release key")" = ok ] && [ "$(badsig c3 1)" = ok ] && echo ok || echo bad)"
    check $n "... a test bundle signed by the test key: refused (not a release channel)" \
        "$([ "$(has $n 1 'is not used: its channel is not a release channel')" = ok ] && [ "$(badsig c4 1)" = ok ] && echo ok || echo bad)"
    check $n "... UNSIGNED_OK: ignored by a release build, the unsigned bundle refused" \
        "$([ "$(inorder $n 1 'UNSIGNED_OK is for test builds: ignored' 'it has no signature')" = ok ] && [ "$(badsig c5)" = ok ] && echo ok || echo bad)"
    check $n "test build, no .sig: refused" "$([ "$(grep -ac 'it has no signature (Zenix/zenix-update.zup.sig); renamed' $d/1.txt)" = 3 ] && [ "$(badsig t1)" = ok ] && echo ok || echo bad)"
    check $n "test build, UNSIGNED_OK: an unsigned bundle taken (said), then checked as always (its damaged part refused)" \
        "$([ "$(inorder $n 1 'no signature, accepted: UNSIGNED_OK \(a test build\)' 'is not used: a part does not match its SHA-256')" = ok ] && [ "$(badsig t2)" = ok ] && echo ok || echo bad)"
    check $n "every refusal went back to AmigaOS without writing a kernel (the next case ran)" \
        "$([ "$(grep -ac 'no usable kernel in Zenix/' $d/1.txt)" = 7 ] && ! ls $b/c[1-5]/Zenix/zenix.new $b/t[12]/Zenix/zenix.new >/dev/null 2>&1 && echo ok || echo bad)"
    check $n "release build, the release key: verified (the key named), installed, the new version runs" \
        "$([ "$(inorder $n 1 "update: signed by release key $relid" 'update: installing version '$V2 '^zup: installed Zenix .*\('$V2'\)' "^Zenix 0\.2 \($V2\) m68k")" = ok ] && [ "$(same $b/c6/Zenix/zenix $OUT/b2/kernel.bin)" = ok ] && grep -q '^sigdigest [0-9a-f]\{64\}$' $b/c6/Zenix/state && echo ok || echo bad)"
    check $n "the check's stack: its high-water mark said, below the guard" "$(has $n 1 'the check used [0-9]+ of its 6144 bytes of stack')"
    check $n "a shell prompt" "$(has $n 1 '^zbok$')"
    check $n "the root: e2fsck -fn clean" "$(rootok $n 1)"
}

one() {
    case $1 in
    install) setup_install ;;
    cold) setup_cold ;;
    panic) setup_fail panic 1 crashed ;;
    hang) setup_fail hang 2 'did not come up \(reset before its login\)' ;;
    previous) setup_previous ;;
    powercut) setup_powercut ;;
    bad) setup_bad ;;
    refused) setup_rootfail refused $OUT/b2min.zup 'zup: the bundle needs base 4000000000 or newer' ;;
    slowzup) setup_slowzup ;;
    zfsroot) setup_zfsroot ;;
    zfsreal) setup_zfsreal ;;
    zfscut) setup_zfscut ;;
    nozup) ROOTIMG=$OUT/root-nozup.img setup_rootfail nozup $OUT/b2.zup 'boot: no /sbin/zup: the update is not installed' ;;
    sig) setup_sig ;;
    *) echo "FAIL unknown setup $1" >$OUT/$1.res ;;
    esac
}
for s in $SETUPS; do
    rm -f $OUT/$s.res
    if [ -n "$BG" ]; then one $s & sleep 2; else one $s; fi
done
wait
pass=1
for s in $SETUPS; do cat $OUT/$s.res 2>/dev/null || { echo "FAIL $s: no result"; pass=0; }; grep -q '^FAIL' $OUT/$s.res 2>/dev/null && pass=0; done
echo "logs in $OUT"
exit $((1 - pass))
