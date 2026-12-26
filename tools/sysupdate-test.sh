#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The system update from Zenix itself (DESIGN D22 4.5, as built 2026-10-31): zpkg -Syu writes the system bundle onto
# the AmigaDOS boot partition (Zenix/zenix-update.zup and its .sig, user/zpkg/bootfs.c), zenixboot installs it at the
# next start (D15). In FS-UAE, against a test repository (the test channel, signed with the TEST key, tools/mkrepo.py)
# served by tools/host/http-test-server.py in a user, mount and network namespace (the Amiga reaches it as 10.0.2.2
# through FS-UAE's A2065), on an A1200 (68EC020; part b with 8 MB of fast RAM as the PiStorm and the 060 have, part m
# with 2 MB of chip RAM alone). On 2 MB of chip RAM alone AmigaOS's start reuses the top of chip RAM, so zenixboot
# never sees the new system's confirmation and retires an update after its third start (D15's rule): found here on
# 2026-10-31; zpkg's message for a waiting update says "at most three starts later".
#   b   the owner's way, from the system the owner runs (an image built from git commit $ZENIX_SYSUP_OLD, default
#       381e9b1: Zenix 2026103000, whose zpkg has no boot partition writer and whose zenixboot is the one on the owner's
#       card): an IDE disk with an RDB (ZB0 the FFS boot partition with that zenixboot and kernel, ZR0 the ext2 root);
#       "zpkg -Syu" (the old zpkg) brings zpkg-new and only downloads the system; "zpkg-new -Syu" writes it to ZB0 and
#       stages the rest (V1 is the first system with an interface level: DESIGN D76); "reboot": zenixboot installs it,
#       init's zpkg --staged confirms the trial on the boot partition, takes the bundle off and installs the staged
#       packages; then the power is cut (login's note in chip RAM lost). The partner's state is then made on the PC
#       (the state file back to "trial", the bundle back) and a cold start follows: "zpkg -Syu" confirms and retires it
#       with no restart; a second update V2 (base and cu changed, the same level): cu installed live at once while V2 is
#       written; one reboot installs V2. After each run the boot partition is checked on the PC (tools/ffsread.py
#       check: every block, chain and checksum, the bitmap) and by amitools' xdfscan; the root by e2fsck -fn
#   m   the owner's card layout (tools/mkcard.py sd: an MBR, the RDB inside its partition of type 0x76, the root a PC
#       partition), Zenix started from the floppy: zpkg -Syu finds the boot partition inside the MBR's RDB and writes
#       the update there; then a disk without a boot partition: zpkg says what it cannot do, writes nothing, and with
#       a newer /bin/zpkg-new installed it says "run zpkg-new -Syu"
#   z   a ZenixFS root (DESIGN D34; the disk made by mkcard.py ide, kernel-zfs behind zenixboot, version $VZ): zpkg -Syu takes the
#       list's systemz line: a program installed live, zenixz-$V1 written to the boot partition; reboot: zenixboot installs it,
#       zup the root half; then zpkg -Syu installs what waited; the root's fsck on the PC clean
#   o   the partner's case (D22 amendment 3): an image of $ZENIX_ONEBOOT_A (default 1f4c96f^, before D62: /bin/deskprefs
#       in desktop) updated by its zpkg to a release of $ZENIX_ONEBOOT_B (default b992963, the code of 2026112801:
#       deskprefs in sysutils, no takes; published by that commit's own mkrepo, which this one refuses), where the
#       second zpkg -Syu stops on deskprefs (reproduced); then that zpkg's one zpkg -Syu with this build and one reboot:
#       everything current, zpkg -Syu up to date; then from this build a move between two live packages with a new
#       system: one zpkg -Syu, one reboot, everything current
# usage: tools/sysupdate-test.sh [PART...]     (ZENIX_SERIAL, ZENIX_OUT, ZENIX_BUILD as the other tests)
# Needs git (the old commit), debugfs, e2fsck, resize2fs, openssl, unprivileged user namespaces (as zpkg-emu-test);
# amitools' xdfscan where installed.
cd "$(dirname "$0")/.." || exit 1
grep() { /usr/bin/grep "$@"; }
BD=${ZENIX_BUILD:-build}
OUT=${ZENIX_OUT:-/tmp/zenix-sysup}; mkdir -p "$OUT"
OLD=${ZENIX_SYSUP_OLD:-381e9b1}
SER=${ZENIX_SERIAL:-/tmp/zenix-sysup-serial}
export ZSIGN_TEST_DIR=$PWD/build/sign-test          # one TEST key for the old build, the new ones and the repository
make -s BUILD=$BD all $BD/zenixboot >"$OUT/make.log" 2>&1 || { tail "$OUT/make.log"; echo "FAIL the build"; exit 1; }
OUT=$(cd "$OUT" && pwd); BD=$(cd "$BD" && pwd)
for t in openssl debugfs e2fsck resize2fs git; do command -v $t >/dev/null || { echo "FAIL $t is not installed"; exit 1; }; done
unshare --map-root-user --map-auto -nm true 2>/dev/null || { echo "FAIL unshare --map-root-user --map-auto fails (newuidmap, /etc/subuid)"; exit 1; }
pass=1
KEY=$ZSIGN_TEST_DIR/zenix-test.key
python3 tools/zsign.py testkey >/dev/null || { echo "FAIL the test key"; exit 1; }
today=$(date +%Y%m%d)
R() { echo "$1" >>"$OUT/results"; case $1 in FAIL*) pass=0 ;; esac; echo "$1"; }
check() { if [ "$2" = ok ]; then R "PASS $1"; else R "FAIL $1"; fi; }
: >"$OUT/results"

# ---- the builds: the owner's (old), this one as V1, and as V2 (with a new motd in base) ----
V0=2026103000
V1=2026103101; V2=2026103102
O=$OUT/old
if [ ! -f "$O/build/zenix.hdf" ] || [ "$(cat "$O/commit" 2>/dev/null)" != "$(git rev-parse "$OLD")" ]; then
    rm -rf "$O"; mkdir -p "$O/src"
    git archive "$OLD" | tar -x -C "$O/src" || { echo "FAIL git archive $OLD"; exit 1; }
    SOURCE_DATE_EPOCH=$(git log -1 --format=%ct "$OLD") make -s -C "$O/src" BUILD="$O/build" -j"${ZENIX_JOBS:-4}" \
        "$O/build/zenixboot" "$O/build/kernel.bin" "$O/build/zenix.hdf" "$O/build/pkg/list" >"$OUT/make-old.log" 2>&1 ||
        { tail "$OUT/make-old.log"; echo "FAIL the build of $OLD"; exit 1; }
    git rev-parse "$OLD" >"$O/commit"
    rm -rf "$O/src"
fi
OV=$(python3 -I -c 'import sys; sys.path.insert(0, "tools"); import mkzup; print(mkzup.kernel_version(open(sys.argv[1], "rb").read())[0])' "$O/build/kernel.bin")
[ "$OV" = $V0 ] || { echo "FAIL the old build says version $OV, not $V0"; exit 1; }
# One build date for V1 and V2 (2026-11-04): the Makefile takes it from the tree's last commit, and wget, sntp, reboot
# (sysutils) and zpkg carry it; a commit in the main tree between the two builds made those three packages "changed"
# in V2, so they waited for V2 and the last zpkg -Syu installed them (seen once in a fast-mode run, read as a timing
# question). The repository check below says so at once if V2 ever changes more than the base group again.
SDE=$(git log -1 --format=%ct)
SOURCE_DATE_EPOCH=$SDE make -s BUILD=$OUT/b1 ZVNUM=$V1 $OUT/b1/kernel.bin $OUT/b1/kernel-zfs.bin $OUT/b1/pkg/list >>"$OUT/make.log" 2>&1 || { echo "FAIL build V1"; exit 1; }
SOURCE_DATE_EPOCH=$SDE make -s BUILD=$OUT/b2 ZVNUM=$V2 $OUT/b2/kernel.bin $OUT/b2/pkg/list >>"$OUT/make.log" 2>&1 || { echo "FAIL build V2"; exit 1; }
echo ' Zenix updated twice (sysupdate-test)' >$OUT/motd2
python3 tools/mkzup.py repack $OUT/b2/pkg base /etc/motd=$OUT/motd2 >/dev/null || { echo "FAIL repack"; exit 1; }
# ... and cu (a live package: D76, the same interface level as V1, so it installs live while V2 waits for the restart)
{ tar -xzOf $OUT/b2/pkg/cu.tgz usr/man/cu.txt; echo ' (changed by sysupdate-test)'; } >$OUT/cu2.txt
python3 tools/mkzup.py repack $OUT/b2/pkg cu /usr/man/cu.txt=$OUT/cu2.txt >/dev/null || { echo "FAIL repack cu"; exit 1; }

# ---- the repository: r = the old system, then V1; r2 = r, then V2 ----
W=$OUT/www; rm -rf $W; mkdir -p $W
{ python3 tools/mkrepo.py add $W/r test $O/build --key $KEY --date $today &&
  python3 tools/mkrepo.py add $W/r test $OUT/b1 --key $KEY --date $today &&
  cp -a $W/r $W/r2 && python3 tools/mkrepo.py add $W/r2 test $OUT/b2 --key $KEY --date $today &&
  python3 tools/mkrepo.py check $W/r2 --test-pub $ZSIGN_TEST_DIR/zenix-test.pub; } >$OUT/repo.log 2>&1 ||
    { cat $OUT/repo.log; echo "FAIL the repository"; exit 1; }
SYS1=$W/r/pool/zenix-$V1.zup; SYS2=$W/r2/pool/zenix-$V2.zup
# V2 differs from V1 only in base (its motd) and cu (a page): any other package mkrepo calls changed makes the checks
# below fail for a reason that is not the update path's
grep -qE "^test: system $V2 [^ ]+ \(new\); changed: cu [^ ]+$" $OUT/repo.log ||
    { grep "changed:" $OUT/repo.log | tail -1; echo "FAIL the repository: V2 changes more than base and cu (the builds differ)"; exit 1; }
grep -A8 "^pkg cu" $(ls $W/r2/test/index-* | grep -v sig | sort | tail -1) | grep -q "^depends base $V1$" ||
    { echo "FAIL the repository: cu $V2 does not depend on base $V1 (D76: the oldest system of its interface level)"; exit 1; }
grep -q "^pkg zpkg-new" $W/r/test/index-* && grep -A8 "^pkg sysutils" $(ls $W/r/test/index-* | grep -v sig | sort | tail -1) | grep -q "^depends zpkg-new" ||
    { echo "FAIL the repository has no zpkg-new, or sysutils does not depend on it"; exit 1; }
echo "sysupdate-test: the repository: system $V0 -> $V1 -> $V2; $(grep -c '^pkg ' $(ls $W/r/test/index-* | grep -v sig | sort | tail -1)) packages"

get() { debugfs -R "cat $2" $1 2>/dev/null | tr -d '\r'; }
put() {     # put IMG FILE PATH MODE
    debugfs -w -R "rm $3" $1 >/dev/null 2>&1
    debugfs -w -R "write $2 $3" $1 >/dev/null 2>&1
    debugfs -w -R "sif $3 uid 0" $1 >/dev/null 2>&1
    debugfs -w -R "sif $3 gid 0" $1 >/dev/null 2>&1
    debugfs -w -R "sif $3 mode 0100$4" $1 >/dev/null 2>&1
}
mkd() { debugfs -w -R "mkdir $2" $1 >/dev/null 2>&1; debugfs -w -R "sif $2 uid 0" $1 >/dev/null 2>&1; debugfs -w -R "sif $2 mode 040755" $1 >/dev/null 2>&1; }
root_img() {    # IMG FROM: a root of 24 MB (room for the downloads and the kept versions; 16 MB was too small after block 7: the full audit FA-44), the network, the scripts
    local img=$1
    cp $2 $img
    e2fsck -fy $img >/dev/null 2>&1; resize2fs $img ${ROOTSIZE:-24M} >/dev/null 2>&1 || return 1
    mkd $img /etc/network; mkd $img /tests
    printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' >$OUT/interfaces
    put $img $OUT/interfaces /etc/network/interfaces 644
    for f in $OUT/s*.sh $OUT/conf.*; do put $img $f /tests/$(basename $f) 644; done
}
# the scripts on the Amiga: each prints its markers and keeps its output in /tests/oN (read back on the PC)
cat >$OUT/net.sh <<'EOS'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig 2>/dev/null | grep -q 'lease [0-9]\|inet 10.0.2.15' && break
    sleep 1
done
EOS
step() {        # step N CMD...: one command, its output and status into /tests/oN and onto the console
    printf 'echo ==o%s; %s > /tests/o%s 2>&1; echo r%s=$? >> /tests/o%s; cat /tests/o%s; sync\n' "$1" "$2" "$1" "$1" "$1" "$1"
}
{ cat $OUT/net.sh; echo 'cp /tests/conf.r /etc/zpkg.conf; zpkg -Qi zpkg > /tests/o0 2>&1'
  step 1 'zpkg -Syu'; step 2 'zpkg-new -Syu'; step 3 'zpkg -Qi zpkg-new sysutils'; echo 'echo s1-d""one'; } >$OUT/s1.sh
{ cat $OUT/net.sh; step 4 'uname'; step 5 'zpkg -Syu'; step 6 'zpkg -Qi zpkg sysutils base'
  echo 'cp /tests/conf.r2 /etc/zpkg.conf'; step 7 'zpkg -Syu'; step 8 'zpkg -Qi cu'; echo 'echo s2-d""one'; } >$OUT/s2.sh
{ cat $OUT/net.sh; step 9 'uname'; step 10 'cat /etc/motd'; step 11 'zpkg -Qi base zpkg'; step 12 'zpkg -Syu'
  echo 'dmesg > /tests/dmesg; sync; echo s4-d""one'; } >$OUT/s4.sh
{ cat $OUT/net.sh; echo 'cp /tests/conf.r /etc/zpkg.conf'; step 21 'zpkg -Syu'; echo 'echo m-d""one'; } >$OUT/sm.sh

boot_check() {  # NAME DISK PARTIMG WHAT FRESH: the FFS boot partition on the PC: the whole volume, and amitools agrees
                # (nothing it says of the fresh volume FRESH it did not say before)
    local n=$1 img=$3
    python3 tools/ffsread.py $2 --part ZB0 dump $img 2>/dev/null || python3 tools/ffsread.py $2 dump $img
    local o; o=$(python3 tools/ffsread.py $img check 2>&1)
    local x=ok
    if command -v xdfscan >/dev/null; then    # (its complaints about the fresh image, mkffs's: bits past the end, ignored)
        cp $img $img.hdf; xdfscan -v $img.hdf 2>&1 | grep -a 'ERROR\|WARN' | sort >$img.x; rm -f $img.hdf
        cp $5 $img.hdf; xdfscan -v $img.hdf 2>&1 | grep -a 'ERROR\|WARN' | sort >$img.x0; rm -f $img.hdf
        [ -z "$(comm -23 $img.x $img.x0)" ] || x=bad
    fi
    check "$n: $4: the boot partition is a valid volume on the PC ($o; amitools' xdfscan: $x)" \
        "$([ "$o" = "ok, 0 leaked blocks" ] && [ $x = ok ] && echo ok || echo bad)"
}
has() { grep -aqE -- "$2" "$1" && echo ok || echo bad; }
inorder() {   # FILE REGEX...: the lines appear in this order
    local f=$1 n=0 l; shift
    for re in "$@"; do l=$(grep -anE -- "$re" $f | awk -F: -v n=$n '$1 > n { print $1; exit }'); [ -n "$l" ] || { echo bad; return; }; n=$l; done
    echo ok
}

# runs inside the namespace: the test server, then FS-UAE (inner NAME CONF SECONDS KEYSCRIPT PORT)
inner() {
    cat >$OUT/inner-$1.sh <<EOS
#!/usr/bin/env bash
ip link set lo up
python3 -I tools/host/http-test-server.py $W $OUT/port-$1 $5 & srv=\$!
for i in \$(seq 50); do [ -s $OUT/port-$1 ] && break; sleep 0.1; done
ZENIX_SERIAL=$SER-$1 ZENIX_BUILD=$BD tools/run-test.sh "$2" $3 "$4"
rc=\$?
kill \$srv
exit \$rc
EOS
    chmod +x $OUT/inner-$1.sh
}
fsconf() {      # OUT DISK [FLOPPY]: the A1200 with the A2065 (and FAST KB of fast RAM), booted from DISK (and FLOPPY)
    sed -e '/^\[fs-uae\]/a network_card = a2065' -e "s|^hard_drive_0 = .*|hard_drive_0 = $2|" \
        -e "s|^fast_memory = .*|fast_memory = ${FAST:-0}|" fsuae/a1200-020.fs-uae |
        if [ -n "$3" ]; then sed "s|^floppy_drive_0 = .*|floppy_drive_0 = $3|"; else grep -v '^floppy_drive_0'; fi >$1
}
# the server's port: a fixed one per part (each run has a network namespace of its own)
conf_files() {
    printf 'channel test\nserver http://10.0.2.2:%s/r\n' $1 >$OUT/conf.r
    printf 'channel test\nserver http://10.0.2.2:%s/r2\n' $1 >$OUT/conf.r2
}

part_b() {
    # D76: the trial's confirmation on the disk (zpkg), so a power-off loses nothing; packages live while a system waits
    local n=b d=$OUT/b; rm -rf $d; mkdir -p $d/boot/S $d/boot/Zenix
    conf_files 8098
    root_img $d/root.img $O/build/zenix.hdf || { R "FAIL b: the root image"; return; }
    printf 'SYS:zenixboot\n' >$d/boot/S/Startup-Sequence
    cp $O/build/zenixboot $d/boot/zenixboot; cp $O/build/kernel.bin $d/boot/Zenix/zenix
    python3 tools/mkffs.py $d/ffs.img 16632K ZenixBoot $d/boot/S/Startup-Sequence=S/Startup-Sequence \
        $d/boot/zenixboot=zenixboot $d/boot/Zenix/zenix=Zenix/zenix >/dev/null &&
        python3 tools/mkcard.py ide $d/disk.hdf $d/ffs.img $d/root.img >/dev/null || { R "FAIL b: the disk"; return; }
    FAST=8192 fsconf $d/b.fs-uae $d/disk.hdf      # (on 2 MB of chip RAM alone the confirmation is lost: see the notes)
    # run 1: the old zpkg, zpkg-new writes V1; reboot: the trial's first start (zenixboot installs, zup, zpkg --staged);
    # then the power is cut at the prompt (FS-UAE killed: chip RAM, and login's note in it, gone)
    cat >$d/keys.txt <<EOF
wait zenix:/# 900
sleep 2
send sh /tests/s1.sh\r
wait (?m)^s1-done 3000
send reboot\r
wait (?m)^klog: boot [0-9]+, 300
wait zenix:/# 1500
sleep 2
send sync\r
sleep 3
stop
EOF
    inner b $d/b.fs-uae 6000 $d/keys.txt 8098
    unshare --map-root-user --map-auto -nm $OUT/inner-b.sh >$d/run.log 2>&1 || R "FAIL b: the run ($(grep -a 'FAIL\|timed out' $d/run.log | head -2 | tr '\n' ' '))"
    tr -d '\r' <$d/run.log | sed 's/\x1b\[[0-9;:]*[mK]//g' >$d/log.txt
    python3 tools/ffsread.py $d/disk.hdf --part ZR0 dump $d/root-1.img
    for i in 0 1 2 3; do get $d/root-1.img /tests/o$i >$d/o$i; done
    local L=$d/log.txt
    check "b: the old system (zpkg $V0, the image of $OLD) runs" "$(has $d/o0 "^Version .*\($V0\)")"
    check "b: 1. zpkg -Syu with the old zpkg: zpkg-new installed live, the rest waits for Zenix $V1, the system only downloaded" \
        "$([ "$(has $d/o1 '^zpkg: 1 package installed')" = ok ] && [ "$(has $d/o1 'wait.* for the system update')" = ok ] &&
            [ "$(has $d/o1 "^r1=0")" = ok ] && [ "$(grep -ac "^Version .*($V1)\|^Version .*($V0)" $d/o3)" = 2 ] &&
            [ "$(has $d/o3 "^Name *: zpkg-new")" = ok ] && echo ok || echo bad)"
    check "b: 2. zpkg-new -Syu writes Zenix $V1 to the boot partition (read back and checked)" \
        "$([ "$(inorder $d/o2 "writing Zenix .*\($V1\) to the boot partition \(ide0p1, Zenix/zenix-update.zup" "Zenix .*\($V1\) is ready on the boot partition")" = ok ] &&
            [ "$(has $d/o2 '^r2=0')" = ok ] && echo ok || echo bad)"
    local nw; nw=$(grep -a '^zpkg: [0-9]* packages\{0,1\} waits\{0,1\} for the new system: restart to finish$' $d/o2 | tail -1 | sed 's/^zpkg: \([0-9]*\) .*/\1/')
    check "b: ... V1 is the first system with an interface level: its $nw changed packages wait (said plainly), the last line asks for a restart" \
        "$([ -n "$nw" ] && [ "$nw" -gt 0 ] && [ "$(grep -a '^zpkg: ' $d/o2 | tail -1)" = "zpkg: restart to finish the system update (Zenix 0.2, $V1)" ] &&
            [ "$(has $d/o2 '^zup: installing')" = bad ] && echo ok || echo bad)"
    check "b: 3. reboot: the owner's zenixboot checks the signature, installs the kernel, zup the root half" \
        "$(inorder $L 'sh /tests/s1.sh' 'update: signed by test key' "update: installing version $V1" 'renamed zenix.new to zenix' "^zup: installed Zenix .*\($V1\)")"
    check "b: ... the same start: zpkg --staged confirms the trial on the boot partition, takes the bundle off, installs the $nw staged packages" \
        "$(inorder $L "^zup: installed Zenix .*\($V1\)" "^zpkg: the system update to Zenix .*\($V1\) is confirmed: it runs" "^zpkg: the system update to Zenix $V1 is finished" "^zpkg: $nw packages installed with Zenix" 'zenix:/# ')"
    rm -rf $d/bootx; mkdir -p $d/bootx; python3 tools/ffsread.py $d/disk.hdf --part ZB0 extract $d/bootx
    local z=$d/bootx/Zenix
    check "b: ... after the power cut the disk says it: state confirmed for $V1, no bundle left" \
        "$(grep -q '^phase confirmed$' $z/state && grep -q "^version $V1$" $z/state && [ ! -e $z/zenix-update.zup ] && [ ! -e $z/zenix-update.zup.sig ] && echo ok || echo bad)"
    boot_check b $d/disk.hdf $d/zb0-1.img "after the trial's first start" $d/ffs.img
    # the partner's state (an older zpkg placed the trial, nothing confirmed it, the note lost): the state file back to
    # "trial" and V1's bundle back on the partition, the root as run 1 left it
    sed -i 's/^phase confirmed$/phase trial/' $z/state
    cp $SYS1 $z/zenix-update.zup; cp $SYS1.sig $z/zenix-update.zup.sig
    python3 tools/mkffs.py $d/ffs2.img 16632K ZenixBoot $d/bootx/S/Startup-Sequence=S/Startup-Sequence $d/bootx/zenixboot=zenixboot \
        $(for f in $z/*; do printf '%s=Zenix/%s ' $f $(basename $f); done) >/dev/null &&
        python3 tools/mkcard.py ide $d/disk2.hdf $d/ffs2.img $d/root-1.img >/dev/null || { R "FAIL b: the second disk"; return; }
    FAST=8192 fsconf $d/b2.fs-uae $d/disk2.hdf
    # run 2: a cold start (no note): zpkg -Syu confirms and retires with no restart; the V2 list: cu live, V2 written at
    # once; one reboot installs V2
    cat >$d/keys2.txt <<EOF
wait zenix:/# 1500
sleep 2
send sh /tests/s2.sh\r
wait (?m)^s2-done 3000
send reboot\r
wait (?m)^klog: boot [0-9]+, 300
wait zenix:/# 1500
sleep 2
send sh /tests/s4.sh\r
wait (?m)^s4-done 3000
stop
EOF
    inner b2 $d/b2.fs-uae 6000 $d/keys2.txt 8098
    unshare --map-root-user --map-auto -nm $OUT/inner-b2.sh >$d/run2.log 2>&1 || R "FAIL b: the second run ($(grep -a 'FAIL\|timed out' $d/run2.log | head -2 | tr '\n' ' '))"
    tr -d '\r' <$d/run2.log | sed 's/\x1b\[[0-9;:]*[mK]//g' >$d/log2.txt
    python3 tools/ffsread.py $d/disk2.hdf --part ZR0 dump $d/root-after.img
    for i in 4 5 6 7 8 9 10 11 12; do get $d/root-after.img /tests/o$i >$d/o$i; done
    get $d/root-after.img /tests/dmesg >$d/dmesg
    L=$d/log2.txt
    check "b: 4. a cold start with the trial unconfirmed: zenixboot hands Zenix $V1 over again (no evidence, no question)" \
        "$([ "$(has $L "Zenix $V1 was installed and not yet confirmed")" = ok ] && [ "$(has $L 'start the previous version')" = bad ] && [ "$(has $d/o4 "\($V1\) m68k")" = ok ] && echo ok || echo bad)"
    check "b: 5. zpkg -Syu (up to date) confirms the trial on the disk and takes the bundle off: no extra restart" \
        "$([ "$(inorder $d/o5 "is confirmed: it runs" "the system update to Zenix $V1 is finished" '^zpkg: everything is up to date')" = ok ] &&
            [ "$(has $d/o5 '^r5=0')" = ok ] && [ "$(has $d/o5 'restart')" = bad ] && [ "$(grep -ac "^Version .*($V1)" $d/o6)" = 3 ] && echo ok || echo bad)"
    check "b: 6. the V2 list at once (no restart between): cu installed live while V2 is written to the boot partition" \
        "$([ "$(inorder $d/o7 '^zup: installing' "Zenix .*\($V2\) is ready on the boot partition" '^zpkg: 1 package installed' "^zpkg: restart to finish the system update \(Zenix 0.2, $V2\)$")" = ok ] &&
            [ "$(grep -a '^zpkg: ' $d/o7 | tail -1)" = "zpkg: restart to finish the system update (Zenix 0.2, $V2)" ] &&
            [ "$(has $d/o7 '^r7=0')" = ok ] && [ "$(has $d/o7 'wait')" = bad ] && [ "$(has $d/o8 "^Version .*\($V2\)")" = ok ] && echo ok || echo bad)"
    check "b: 7. one reboot: Zenix $V2 installed and running (confirmed on the disk at once), base $V2 with the new motd" \
        "$([ "$(inorder $L 'sh /tests/s2.sh' "update: installing version $V2" "^zup: installed Zenix .*\($V2\)" "is confirmed: it runs")" = ok ] &&
            [ "$(has $d/o9 "\($V2\) m68k")" = ok ] && [ "$(has $d/o10 'Zenix updated twice')" = ok ] && [ "$(grep -ac "^Version .*($V2)" $d/o11)" = 2 ] && echo ok || echo bad)"
    check "b: ... zpkg -Syu then says everything is up to date, nothing more" \
        "$([ "$(grep -a '^zpkg: ' $d/o12 | tail -1)" = "zpkg: everything is up to date" ] && [ "$(has $d/o12 '^r12=0')" = ok ] && echo ok || echo bad)"
    rm -rf $d/bootx; mkdir -p $d/bootx; python3 tools/ffsread.py $d/disk2.hdf --part ZB0 extract $d/bootx
    check "b: the boot partition at the end: zenix is V2's kernel, zenix.old V1's, the state confirmed for V2, no bundle" \
        "$([ ! -e $z/zenix-update.zup ] && [ ! -e $z/zenix-update.zup.sig ] && grep -q '^phase confirmed$' $z/state && grep -q "^version $V2$" $z/state &&
           python3 -I -c '
import sys; sys.path.insert(0, "tools"); import mkzup
k, o = open(sys.argv[1], "rb").read(), open(sys.argv[2], "rb").read()
sys.exit(0 if mkzup.kernel_version(k)[0] == int(sys.argv[3]) and mkzup.kernel_version(o)[0] == int(sys.argv[4]) else 1)' $z/zenix $z/zenix.old $V2 $V1 && echo ok || echo bad)"
    boot_check b $d/disk2.hdf $d/zb0.img "after both updates" $d/ffs2.img
    e2fsck -fn $d/root-after.img >$d/e2fsck.log 2>&1 && R "PASS b: the root: e2fsck -fn clean" || R "FAIL b: the root: e2fsck (log $d/e2fsck.log)"
    check "b: no process faulted" "$(grep -aq '\[kernel\]' $d/dmesg && echo bad || echo ok)"
}

part_m() {
    local n=m d=$OUT/m; rm -rf $d; mkdir -p $d
    conf_files 8099
    root_img $d/root.img $BD/zenix.hdf || { R "FAIL m: the root image"; return; }
    printf 'SYS:zenixboot\n' >$d/ss
    python3 tools/mkffs.py $d/ffs.img 16632K ZenixBoot $d/ss=S/Startup-Sequence $BD/zenixboot=zenixboot \
        $BD/kernel.bin=Zenix/zenix >/dev/null &&
        python3 tools/mkcard.py sd $d/sd.img $d/ffs.img $d/root.img >/dev/null || { R "FAIL m: the card image"; return; }
    fsconf $d/m.fs-uae $d/sd.img $BD/zenix.adf
    printf 'wait zenix:/# 900\nsleep 2\nsend sh /tests/sm.sh\\r\nwait (?m)^m-done 3000\nstop\n' >$d/keys.txt
    inner m $d/m.fs-uae 4000 $d/keys.txt 8099
    unshare --map-root-user --map-auto -nm $OUT/inner-m.sh >$d/run.log 2>&1 || R "FAIL m: the run ($(grep -a 'FAIL\|timed out' $d/run.log | head -2 | tr '\n' ' '))"
    # the card's p2 (the RDB) and p3 (the root) out of the MBR image
    local p2 p3
    p2=$(sfdisk -d $d/sd.img 2>/dev/null | grep 'type=76' | sed 's/.*start= *\([0-9]*\), size= *\([0-9]*\).*/\1 \2/')
    p3=$(sfdisk -d $d/sd.img 2>/dev/null | grep 'type=83' | sed 's/.*start= *\([0-9]*\), size= *\([0-9]*\).*/\1 \2/')
    dd if=$d/sd.img of=$d/p2.img bs=512 skip=${p2% *} count=${p2#* } status=none
    dd if=$d/sd.img of=$d/root-after.img bs=512 skip=${p3% *} count=${p3#* } status=none
    get $d/root-after.img /tests/o21 >$d/o21
    check "m: the card's layout (the RDB inside the MBR's partition 0x76): zpkg -Syu writes Zenix $V1 there" \
        "$([ "$(has $d/o21 "Zenix .*\($V1\) is ready on the boot partition")" = ok ] && [ "$(has $d/o21 '^r21=0')" = ok ] && echo ok || echo bad)"
    rm -rf $d/bootx; mkdir -p $d/bootx; python3 tools/ffsread.py $d/p2.img --part ZB0 extract $d/bootx
    check "m: ... the bundle and its .sig on the PC as the repository's" \
        "$(cmp -s $d/bootx/Zenix/zenix-update.zup $SYS1 && cmp -s $d/bootx/Zenix/zenix-update.zup.sig $SYS1.sig && echo ok || echo bad)"
    boot_check m $d/p2.img $d/zb0.img "the card layout" $d/ffs.img
    e2fsck -fn $d/root-after.img >$d/e2fsck.log 2>&1 && R "PASS m: the root: e2fsck -fn clean" || R "FAIL m: the root: e2fsck (log $d/e2fsck.log)"
    # a disk without a boot partition (the root alone, started from the floppy): said, nothing written
    root_img $d/root2.img $BD/zenix.hdf || { R "FAIL m: the second root image"; return; }
    # ... with a /bin/zpkg-new newer than its zpkg installed (the owner's finding of 2026-11-04): zpkg names it
    get $d/root2.img /var/lib/zpkg/zpkg.manifest | sed -e 's/^name zpkg$/name zpkg-new/' -e 's/^version [0-9]* /version 2099010100 /' \
        -e 's#/bin/zpkg$#/bin/zpkg-new#' | grep -v '^c \|^depends ' >$d/zpkg-new.manifest
    put $d/root2.img $d/zpkg-new.manifest /var/lib/zpkg/zpkg-new.manifest 644
    put $d/root2.img $BD/zpkg.zx /bin/zpkg-new 755
    fsconf $d/m2.fs-uae $d/root2.img $BD/zenix.adf
    inner m2 $d/m2.fs-uae 3000 $d/keys.txt 8099
    unshare --map-root-user --map-auto -nm $OUT/inner-m2.sh >$d/run2.log 2>&1 || R "FAIL m: the second run ($(grep -a 'FAIL\|timed out' $d/run2.log | head -2 | tr '\n' ' '))"
    get $d/root2.img /tests/o21 >$d/o21b
    check "m: no boot partition (a floppy start): zpkg says it puts no system update there, exit 1" \
        "$([ "$(has $d/o21b 'no AmigaDOS boot partition with a Zenix folder')" = ok ] && [ "$(has $d/o21b '^r21=1')" = ok ] && echo ok || echo bad)"
    check "m: ... and, /bin/zpkg-new being newer, its last word: run zpkg-new -Syu" \
        "$(has $d/o21b '^zpkg: /bin/zpkg-new \(2099010100\) is newer than this zpkg \([0-9]+\) and may place the system where this one cannot: run zpkg-new -Syu$')"
    check "m: ... no such word where the system was written (the card)" "$(grep -aq 'zpkg-new -Syu' $d/o21 && echo bad || echo ok)"
}

part_z() {
    local n=z d=$OUT/z; rm -rf $d; mkdir -p $d/boot/S $d/boot/Zenix
    local VZ=$V0 BZ=$OUT/bz P Z=zenixfs/build/zenixfs-tool
    conf_files 8097
    tools/seed-make.sh -s BUILD=$BZ ZVNUM=$VZ all $BZ/kernel-zfs.bin $BZ/zenixboot $BZ/pkg/list >>"$OUT/make.log" 2>&1 || { R "FAIL z: build"; return; }
    P=$(make -s BUILD=$BZ ZVNUM=$VZ -f Makefile --eval 'pa:;@echo $(UAPPS) $(SBINAPPS) $(NETDRVS:%=drv-%)' pa 2>/dev/null)
    PKGDB=1 RAWIMG=1 tools/mkroot-zenixfs.sh $d/root.img $BZ "$P" 48 >/dev/null || { R "FAIL z: the root"; return; }
    $Z mkdir $d/root.img /etc/network
    printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' >$OUT/interfaces
    $Z put $d/root.img $OUT/interfaces /etc/network/interfaces
    { cat $OUT/net.sh; echo 'cp /tests/conf.r /etc/zpkg.conf; zpkg -Qi base > /tests/o30 2>&1'; step 31 'zpkg -Syu'; echo 'echo z1-d""one'; } >$OUT/sz1.sh
    { cat $OUT/net.sh; step 32 'uname'; step 33 'zpkg -Syu'; step 34 'zpkg -Qi base sysutils'; step 35 mount; echo 'sync; echo z2-d""one'; } >$OUT/sz2.sh
    $Z put $d/root.img $OUT/sz1.sh /tests/sz1.sh; $Z put $d/root.img $OUT/sz2.sh /tests/sz2.sh; $Z put $d/root.img $OUT/conf.r /tests/conf.r
    printf 'SYS:zenixboot\n' >$d/boot/S/Startup-Sequence
    python3 tools/mkffs.py $d/ffs.img 16632K ZenixBoot $d/boot/S/Startup-Sequence=S/Startup-Sequence \
        $BZ/zenixboot=zenixboot $BZ/kernel-zfs.bin=Zenix/zenix >/dev/null &&
        python3 tools/mkcard.py ide $d/disk.hdf $d/ffs.img $d/root.img >/dev/null || { R "FAIL z: the disk"; return; }
    FAST=8192 fsconf $d/z.fs-uae $d/disk.hdf
    cat >$d/keys.txt <<EOF
wait zenix:/# 900
sleep 2
send sh /tests/sz1.sh\r
wait (?m)^z1-done 3000
send reboot\r
wait (?m)^klog: boot [0-9]+, 300
wait zenix:/# 1500
sleep 2
send sh /tests/sz2.sh\r
wait (?m)^z2-done 3000
stop
EOF
    inner z $d/z.fs-uae 6000 $d/keys.txt 8097
    unshare --map-root-user --map-auto -nm $OUT/inner-z.sh >$d/run.log 2>&1 || R "FAIL z: the run ($(grep -a 'FAIL\|timed out' $d/run.log | head -2 | tr '\n' ' '))"
    tr -d '\r' <$d/run.log | sed 's/\x1b\[[0-9;:]*[mK]//g' >$d/log.txt
    python3 tools/ffsread.py $d/disk.hdf --part ZR0 dump $d/root-after.img
    for i in 30 31 32 33 34 35; do $Z cat $d/root-after.img /tests/o$i >$d/o$i 2>/dev/null; done
    check "z: zpkg -Syu on a ZenixFS root: the system with the ZenixFS kernel is written to the boot partition" \
        "$([ "$(has $d/o31 "Zenix .*\($V1\) is ready on the boot partition")" = ok ] && [ "$(has $d/o31 '^r31=0')" = ok ] && echo ok || echo bad)"
    rm -rf $d/bootx; mkdir -p $d/bootx; python3 tools/ffsread.py $d/disk.hdf --part ZB0 extract $d/bootx
    check "z: reboot: zenixboot takes it, the kernel has the ZenixFS server, zup installs the root half" \
        "$(inorder $d/log.txt 'sh /tests/sz1.sh' 'update: signed by test key' "update: installing version $V1" "^zup: installed Zenix .*\($V1\)")"
    check "z: ... the kernel on the boot partition is the repository's systemz's; its trial confirmed on the disk and the bundle taken off (D76)" \
        "$(python3 -I -c '
import sys; sys.path.insert(0, "tools"); import mkzup
_, parts = mkzup.read_bundle(open(sys.argv[2], "rb").read())
sys.exit(0 if dict(parts)["boot/zenix"] == open(sys.argv[1], "rb").read() else 1)' $d/bootx/Zenix/zenix $W/r/pool/zenixz-$V1.zup &&
           grep -q '^phase confirmed$' $d/bootx/Zenix/state && [ ! -e $d/bootx/Zenix/zenix-update.zup ] && echo ok || echo bad)"
    check "z: the new system runs on ZenixFS" "$([ "$(has $d/o32 "\($V1\) m68k")" = ok ] && [ "$(has $d/log.txt '^ide0p[0-9]+ +/ +zenixfs ')" = ok ] && echo ok || echo bad)"
    check "z: zpkg -Syu after the restart: what waited is installed live on ZenixFS" "$([ "$(has $d/o33 '^r33=0')" = ok ] && [ "$(grep -ac "^Version .*($V1)" $d/o34)" = 2 ] && echo ok || echo bad)"
    $Z fsck $d/root-after.img >$d/fsck.log 2>&1 && R "PASS z: the root: the PC's fsck clean" || R "FAIL z: the root: fsck (log $d/fsck.log)"
}

# ---- part o: the partner's case (D22 amendment 3): an A1200 of before D62 updated to the code of 2026112801, where
# the moved /bin/deskprefs is refused (reproduced), then to this build: one zpkg -Syu with that old zpkg, one reboot,
# everything current; then a move between two live packages with a new system from the new zpkg: one -Syu, one reboot
obuild() {      # DIR COMMIT VNUM TARGETS...: a build of an older commit, kept (its tools too) until the commit changes
    local o=$1 c=$2 v=$3; shift 3
    if [ ! -f "$o/build/pkg/list" ] || [ "$(cat "$o/commit" 2>/dev/null)" != "$(git rev-parse "$c") $v" ]; then
        rm -rf "$o"; mkdir -p "$o/src"
        git archive "$c" | tar -x -C "$o/src" || return 1
        SOURCE_DATE_EPOCH=$(git log -1 --format=%ct "$c") make -s -C "$o/src" BUILD="$o/build" ZVNUM=$v -j"${ZENIX_JOBS:-4}" \
            "${@/#/$o/build/}" >"$o/make.log" 2>&1 || { tail "$o/make.log"; return 1; }
        echo "$(git rev-parse "$c") $v" >"$o/commit"
    fi
}
part_o() {
    local d=$OUT/o; rm -rf $d; mkdir -p $d/boot/S $d/boot/Zenix
    local VA=2026112403 VB=2026112801 VC=2026112850 VD=2026112860   # (a serial is at most its date x 100 + 99: the test runs from 2026-11-28 on)
    local CA=${ZENIX_ONEBOOT_A:-1f4c96f^} CB=${ZENIX_ONEBOOT_B:-b992963}
    local OA=$OUT/old-a OB=$OUT/old-b
    obuild $OA "$CA" $VA zenixboot kernel.bin zenix.hdf pkg/list || { R "FAIL o: the build of $CA"; return; }
    obuild $OB "$CB" $VB kernel.bin pkg/list || { R "FAIL o: the build of $CB"; return; }
    SOURCE_DATE_EPOCH=$SDE make -s BUILD=$OUT/bc ZVNUM=$VC $OUT/bc/kernel.bin $OUT/bc/pkg/list >>"$OUT/make.log" 2>&1 || { R "FAIL o: build $VC"; return; }
    SOURCE_DATE_EPOCH=$SDE make -s BUILD=$OUT/bd ZVNUM=$VD $OUT/bd/kernel.bin $OUT/bd/pkg/list >>"$OUT/make.log" 2>&1 || { R "FAIL o: build $VD"; return; }
    echo ' Zenix updated in one restart (sysupdate-test o)' >$OUT/motd3
    python3 tools/mkzup.py repack $OUT/bd/pkg base /etc/motd=$OUT/motd3 >/dev/null &&
        python3 tools/mkzup.py move $OUT/bd/pkg /bin/rev textutils coreutils >/dev/null || { R "FAIL o: the move in $VD"; return; }
    grep -q '/bin/deskprefs$' $OA/build/pkg/desktop.manifest && grep -q '/bin/deskprefs$' $OB/build/pkg/sysutils.manifest &&
        ! grep -q '^takes desktop' $OB/build/pkg/sysutils.manifest ||
        { R "FAIL o: the builds are not the partner's case (deskprefs in desktop, then in sysutils without takes)"; return; }
    # the repository: ro1 = the old release, then 2026112801's (published by that commit's own mkrepo, as it was);
    # this mkrepo refuses that second release; ro2 = ro1 + this build; ro3 = ro2 + the live move with a new system
    local P=$W/ro1
    { python3 tools/mkrepo.py add $P test $OA/build --key $KEY --date $today && cp -a $P $W/rox &&
      python3 $OB/src/tools/mkrepo.py add $P test $OB/build --key $KEY --date $today; } >$d/repo.log 2>&1 || { cat $d/repo.log; R "FAIL o: the repository"; return; }
    python3 tools/mkrepo.py add $W/rox test $OB/build --key $KEY --date $today >$d/rox.log 2>&1
    check "o: this mkrepo refuses to publish 2026112801 as it was (deskprefs from desktop to sysutils, no rule M, no takes)" \
        "$(grep -q 'moves from desktop to sysutils, and the zup that installs it has no rule M' $d/rox.log && echo ok || echo bad)"
    { cp -a $P $W/ro2 && python3 tools/mkrepo.py add $W/ro2 test $OUT/bc --key $KEY --date $today &&
      cp -a $W/ro2 $W/ro3 && python3 tools/mkrepo.py add $W/ro3 test $OUT/bd --key $KEY --date $today &&
      python3 tools/mkrepo.py check $W/ro3 --test-pub $ZSIGN_TEST_DIR/zenix-test.pub; } >>$d/repo.log 2>&1 ||
        { cat $d/repo.log; R "FAIL o: the repository with this build (mkrepo refused it)"; return; }
    for r in ro1 ro2 ro3; do printf 'channel test\nserver http://10.0.2.2:8096/%s\n' $r >$OUT/conf.$r; done
    { cat $OUT/net.sh; echo 'cp /tests/conf.ro1 /etc/zpkg.conf'; step 41 'zpkg -Syu'; echo 'echo o1-d""one'; } >$OUT/so1.sh
    { cat $OUT/net.sh; step 42 'zpkg -Syu'; step 43 'zpkg -Qo /bin/deskprefs'; echo 'echo o2-d""one'; } >$OUT/so2.sh
    # (a restart between, as on the partner's machine since: zenixboot retires 2026112801's bundle at the start after
    # its confirmed one, and a zpkg -Syu before that start says "restart first")
    { cat $OUT/net.sh; echo 'cp /tests/conf.ro2 /etc/zpkg.conf'; step 44 'zpkg -Syu'; echo 'echo o5-d""one'; } >$OUT/so5.sh
    { cat $OUT/net.sh; step 45 'uname'; step 46 'zpkg -Qo /bin/deskprefs /usr/man/deskprefs.txt'; step 47 'zpkg -Qu'
      step 48 'zpkg -Syu'; echo 'echo o3-d""one'; } >$OUT/so3.sh
    { cat $OUT/net.sh; echo 'cp /tests/conf.ro3 /etc/zpkg.conf'; step 50 'zpkg -Syu'; echo 'echo o6-d""one'; } >$OUT/so6.sh   # (the restart before: as above)
    { cat $OUT/net.sh; step 51 'uname'; step 52 'zpkg -Qo /bin/rev'; step 53 'zpkg -Qu'; step 54 'zpkg -Syu'
      step 55 'cat /etc/motd'; echo 'dmesg > /tests/dmesg; sync; echo o4-d""one'; } >$OUT/so4.sh
    # (40 MB: three releases of every package pass through it, two in the cache at once; 24 MB ran out at the first
    # restart's staged packages once the Zenith packages came, 2026-12-15, on main as well)
    ROOTSIZE=40M root_img $d/root.img $OA/build/zenix.hdf || { R "FAIL o: the root image"; return; }
    for f in $OUT/so*.sh $OUT/conf.ro*; do put $d/root.img $f /tests/$(basename $f) 644; done
    printf 'SYS:zenixboot\n' >$d/boot/S/Startup-Sequence
    python3 tools/mkffs.py $d/ffs.img 16632K ZenixBoot $d/boot/S/Startup-Sequence=S/Startup-Sequence \
        $OA/build/zenixboot=zenixboot $OA/build/kernel.bin=Zenix/zenix >/dev/null &&
        python3 tools/mkcard.py ide $d/disk.hdf $d/ffs.img $d/root.img >/dev/null || { R "FAIL o: the disk"; return; }
    FAST=8192 fsconf $d/o.fs-uae $d/disk.hdf
    {   printf 'wait zenix:/# 900\nsleep 2\nsend sh /tests/so1.sh\\r\nwait (?m)^o1-done 3000\n'
        for n in 2 5 3 6 4; do printf 'send reboot\\r\nwait (?m)^klog: boot [0-9]+, 300\nwait zenix:/# 2400\nsleep 2\nsend sh /tests/so%s.sh\\r\nwait (?m)^o%s-done 3000\n' $n $n; done
        echo stop; } >$d/keys.txt
    inner o $d/o.fs-uae 14000 $d/keys.txt 8096
    unshare --map-root-user --map-auto -nm $OUT/inner-o.sh >$d/run.log 2>&1 || R "FAIL o: the run ($(grep -a 'FAIL\|timed out' $d/run.log | head -2 | tr '\n' ' '))"
    tr -d '\r' <$d/run.log | sed 's/\x1b\[[0-9;:]*[mK]//g' >$d/log.txt
    python3 tools/ffsread.py $d/disk.hdf --part ZR0 dump $d/root-after.img
    for i in $(seq 41 55); do get $d/root-after.img /tests/o$i >$d/o$i; done
    get $d/root-after.img /tests/dmesg >$d/dmesg
    local L=$d/log.txt
    check "o: 1. the old system's zpkg -Syu writes 2026112801's system; reboot installs it" \
        "$([ "$(has $d/o41 "Zenix .*\($VB\) is ready on the boot partition")" = ok ] && [ "$(inorder $L 'sh /tests/so1.sh' "^zup: installed Zenix .*\($VB\)")" = ok ] && echo ok || echo bad)"
    check "o: 2. the partner's refusal reproduced: its second zpkg -Syu stops on D62's change (deskprefs still desktop's, or conprefs a file that became a link: by the order)" \
        "$([ "$(has $d/o42 'deskprefs belongs to package desktop: refused|conprefs exists and is not a link: not replaced')" = ok ] && [ "$(has $d/o42 '^zpkg: stopped: ')" = ok ] && echo ok || echo bad)"
    check "o: 3. that zpkg (2026112801's) -Syu with this release: no refusal, the system written" \
        "$([ "$(has $d/o44 'refused')" = bad ] && [ "$(has $d/o44 "Zenix .*\($VC\) is ready on the boot partition")" = ok ] && [ "$(has $d/o44 '^r44=0')" = ok ] && echo ok || echo bad)"
    check "o: 4. one reboot: zup installs Zenix $VC, init installs what waited (zpkg --staged) before the login" \
        "$(inorder $L 'sh /tests/so5.sh' "^zup: installed Zenix .*\($VC\)" "^zpkg: [0-9]+ packages? installed with Zenix" 'zenix:/# ')"
    # (-Qu says nothing but zpkg's "the clock is behind the package list's date" note: the machine has no battery clock
    # ("clock: none") and its time stays more than a day behind the lists, which are dated the day the test runs; D99)
    check "o: ... everything current: /bin/deskprefs and its page are sysutils' alone, zpkg -Qu names nothing, zpkg -Syu: up to date" \
        "$([ "$(has $d/o45 "\($VC\) m68k")" = ok ] && [ "$(grep -ac 'is owned by' $d/o46)" = 2 ] && [ "$(grep -ac 'is owned by sysutils' $d/o46)" = 2 ] &&
            [ "$(grep -av '^r47=' $d/o47 | grep -avc "clock is behind")" = 0 ] && [ "$(has $d/o48 '^zpkg: everything is up to date')" = ok ] && echo ok || echo bad)"
    check "o: 5. the new zpkg: a live move (/bin/rev to coreutils) with a new system of the same interface level: the move installed live (D76), the system written, a restart asked" \
        "$([ "$(has $d/o50 "Zenix .*\($VD\) is ready on the boot partition")" = ok ] && [ "$(has $d/o50 '^zup: installing')" = ok ] &&
            [ "$(grep -a '^zpkg: ' $d/o50 | tail -1)" = "zpkg: restart to finish the system update (Zenix 0.2, $VD)" ] && echo ok || echo bad)"
    check "o: 6. one reboot: Zenix $VD and the staged packages; /bin/rev is coreutils' alone and works; -Qu nothing; -Syu up to date" \
        "$([ "$(inorder $L 'sh /tests/so6.sh' "^zup: installed Zenix .*\($VD\)" 'zenix:/# ')" = ok ] &&
            [ "$(has $d/o51 "\($VD\) m68k")" = ok ] && [ "$(grep -ac 'is owned by' $d/o52)" = 1 ] && [ "$(has $d/o52 '/bin/rev is owned by coreutils')" = ok ] &&
            [ "$(grep -av '^r53=' $d/o53 | grep -avc "clock is behind")" = 0 ] && [ "$(has $d/o54 '^zpkg: everything is up to date')" = ok ] && [ "$(has $d/o55 'one restart')" = ok ] && echo ok || echo bad)"
    python3 -I - $d/root-after.img $W/ro3 <<'PYEOF' >$d/vers.log 2>&1
import sys, subprocess, os, re
sys.path.insert(0, "tools"); import mkrepo
img, repo = sys.argv[1], sys.argv[2]
_, ix = mkrepo.current(repo, "test")
ls = subprocess.run(["debugfs", "-R", "ls /var/lib/zpkg", img], capture_output=True, text=True).stdout.split()
bad = []
for f in ls:
    if not f.endswith(".manifest"): continue
    t = subprocess.run(["debugfs", "-R", "cat /var/lib/zpkg/" + f, img], capture_output=True, text=True).stdout
    n, v = f[:-9], int(re.search(r"^version (\d+)", t, re.M).group(1))
    want = ix["system"]["vnum"] if n in ("zup", "base", "zpkg") else ix["pkgs"].get(n, {}).get("vnum")
    if want is not None and v != want: bad.append("%s %d (the list: %d)" % (n, v, want))
print("bad:", bad) if bad else print("ok")
PYEOF
    check "o: the root on the PC: every installed package at the list's version" "$(grep -qx ok $d/vers.log && echo ok || { cat $d/vers.log >&2; echo bad; })"
    e2fsck -fn $d/root-after.img >$d/e2fsck.log 2>&1 && R "PASS o: the root: e2fsck -fn clean" || R "FAIL o: the root: e2fsck (log $d/e2fsck.log)"
    check "o: no process faulted" "$(grep -aq '\[kernel\]' $d/dmesg && echo bad || echo ok)"
}

[ $# = 0 ] && set -- b m z o
for p in "$@"; do
    case $p in b|m|z|o) "part_$p" ;; *) echo "sysupdate-test: unknown part $p"; exit 2 ;; esac
done
exit $((1 - pass))
