#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Sets of disk images (docs/d138-adf.md 8) in FS-UAE: two floppies made by tools/mkdosadf.py, installed with zine install, their
# first disk's S/Startup-Sequence done by /lib/zine/diskstart in the whole-machine mode, the second one there by its name
# and as DF1: (tools/tests/zine/zdisks.c checks it from the inside); three disks started from the first one's boot block, read
# and written by trackdisk.device (section 9; tools/tests/zine/zboot.c).
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
make -s BUILD=$BD $BD/zinetests/zdisks $BD/zinetests/zboot >/dev/null 2>&1 || { echo "zdisks or zboot does not build"; exit 1; }
OUT=${ZENIX_OUT:-/tmp/zenix-zdisks}; mkdir -p $OUT/1/S $OUT/1/Game $OUT/1/C $OUT/2/data $OUT/3
cp $BD/zinetests/zdisks $OUT/1/Game/zdisks
cp $BD/zinetests/zhello $OUT/1/C/Hello
echo 'disk one' > $OUT/1/Game/here; echo one > $OUT/1/both; echo two > $OUT/2/both; echo gone > $OUT/2/gone; echo moved > $OUT/2/move
echo 'picture two' > $OUT/2/data/pic; echo 'echo "second script"' > $OUT/1/S/More
cat > $OUT/1/S/Startup-Sequence <<'X'
; the test's script
C:SetPatch >NIL: QUIET
FailAt 21
If NOT EXISTS Game/nothing
  If EXISTS DF0:nothing2
    Echo "BAD: nested"
  Else
    Echo "ds: if and else"
  EndIf
Else
  Echo "BAD: not"
EndIf
Skip over
Echo "BAD: skipped"
Lab over
MakeDir RAM:new
Copy Game/here TO RAM:new QUIET
If EXISTS RAM:new/here
  Echo "ds: copied"
EndIf
Execute More
Hello
Assign Two: DF1:data
If EXISTS Two:pic
  Echo "ds: assigned"
EndIf
CD Game
Stack 20000
zdisks one two
If WARN
  Echo "ds: warned"
EndIf
LoadWB
EndCLI >NIL:
Echo "BAD: after the end"
X
D=$BD/zinetests/aminet/disks; mkdir -p "$D"
python3 tools/mkdosadf.py $D/Game1.adf Game1 $OUT/1 && python3 tools/mkdosadf.py --ofs $D/Game2.adf Game2 $OUT/2 &&
    python3 tools/mkdosadf.py --boot own $D/Own.adf Own $OUT/3 &&
    python3 tools/mkdosadf.py --boot more $D/Intro.adf Intro $OUT/1 || { echo "FAIL the test's disks could not be made"; exit 1; }
head -c 901120 /dev/zero > $D/Blank.adf
python3 - tools $BD/zinetests/zboot $D/Boot <<'X' || exit 1     # disks of sectors that say which they are
import struct, sys
sys.path.insert(0, sys.argv[1])
from mkdosadf import bootsum
code = open(sys.argv[2], 'rb').read()
assert len(code) <= 64 * 512
for d in 1, 2, 3:
    b = bytearray(b''.join(struct.pack('>I', d << 16 | n) * 128 for n in range(1760)))
    if d == 1:
        b[:len(code)] = code
        bootsum(b)
    open(f'{sys.argv[3]}{d}.adf', 'wb').write(b)
X
mkdir -p $OUT/5/S; cp $BD/zinetests/zdisks $OUT/5/zdisks; echo zdisks > $OUT/5/S/Startup-Sequence; echo x > $OUT/5/sectors
python3 tools/mkdosadf.py $D/Mixed.adf Mixed $OUT/5 || exit 1
mkdir -p $OUT/4/S $OUT/4/Things; echo LoadWB > $OUT/4/S/startup-sequence; cp $BD/zinetests/zhello $OUT/4/Things/Tool
python3 - $OUT/4/Things/Tool.info <<'X'          # an icon's head: magic, version, WBTOOL
import struct, sys
d = bytearray(78); struct.pack_into('>HH', d, 0, 0xE310, 1); d[48] = 3; open(sys.argv[1], 'wb').write(d)
X
python3 tools/mkdosadf.py $D/Bench.adf Bench $OUT/4 || exit 1
rm -f $BD/zenix.hdf; make -s BUILD=$BD ROOTHD_SIZE=32M $BD/zenix.hdf >$OUT/hdf.log 2>&1 || { echo "FAIL the disk image could not be made ($OUT/hdf.log)"; exit 1; }
cat > $OUT/session.txt <<'X'
wait zenix:/# 120
send cd /tests/aminet/disks; zine install Game1.adf Game2.adf "My Game"; echo inst-rc=$?\r
wait inst-rc=\d 60
send W=~/.zine/default/Work; ls "$W/My Game" "$W/My Game/2"; cat "$W/My Game/disks"; echo ls-end\r
wait (?m)^ls-end 30
send zine -t "$W/My Game"; echo set-rc=$?\r
wait set-rc=\d 120
send cd "$W/My Game/2"; ls data saves .; cat both data/score saves/a renamed data/moved ../1/Game/here; ls -l both; cd -; echo kept-rc=$?\r
wait kept-rc=\d 60
send zine uninstall "My Game"; zine install Game1.adf Game2.adf "My Game" > /dev/null; echo fresh-rc=$?\r
wait fresh-rc=\d 60
send zine -t "$W/My Game/1/Game/zdisks" one two; echo prog-rc=$?\r
wait prog-rc=\d 120
send zine install Game1.adf Game2.adf "My Game"; echo again-rc=$?\r
wait again-rc=\d 60
send zine install Boot1.adf Boot2.adf Boot3.adf Boot; zine -t $W/Boot; echo boot-rc=$?\r
wait boot-rc=\d 180
send for i in 1 2 3; do cmp Boot$i.adf $W/Boot/$i.adf; done; grep -c WROT $W/Boot/1.adf; zine uninstall Boot; echo wrote-rc=$?\r
wait wrote-rc=\d 60
send zine install Own.adf; cat $W/Own/disks; echo own-rc=$?\r
wait own-rc=\d 60
send zine list; zine uninstall "My Game"; zine uninstall Own; ls $W; echo un-end\r
wait (?m)^un-end 60
send zine install Blank.adf; echo blank-rc=$?\r
wait blank-rc=\d 60
send zine uninstall Blank; zine install Intro.adf; cat $W/Intro/disks; zine -t $W/Intro; zine uninstall Intro; echo intro-rc=$?\r
wait intro-rc=\d 120
send zine Game1.adf Game2.adf; echo loose-rc=$?\r
wait loose-rc=\d 120
send zine -c Boot1.adf Boot2.adf Boot3.adf; echo lboot-rc=$?\r
wait lboot-rc=\d 180
send ls -a $W; ls ~/.zine/default/Installed; echo left-rc=$?\r
wait left-rc=\d 60
send zine Game1.adf nosuch.adf; echo nofile-rc=$?\r
wait nofile-rc=\d 60
send zine install -g Game1.adf Game2.adf "Win Game" > /dev/null; grep Win ~/.config/zdesk/amiga | cat; zine -g "$W/Win Game"; echo gset-rc=$?\r
wait gset-rc=\d 120
send cd "$W/Win Game/2"; ls data saves .; cat both data/score saves/a renamed data/moved ../1/Game/here; ls -l both; cd -; echo gkept-rc=$?\r
wait gkept-rc=\d 60
send zine uninstall "Win Game"; zine -g Game1.adf Game2.adf; ls -a $W; echo gloose-rc=$?\r
wait gloose-rc=\d 120
send zine -g Boot1.adf Boot2.adf; echo gboot-rc=$?\r
wait gboot-rc=\d 60
send zine install Bench.adf Game2.adf; cat $W/../../../.config/zdesk/amiga; echo bench-rc=$?\r
wait bench-rc=\d 60
send zine install Mixed.adf Boot2.adf Boot3.adf Mixed; cat $W/Mixed/disks; zine -t $W/Mixed; echo mixed-rc=$?\r
wait mixed-rc=\d 180
send cmp Boot2.adf $W/Mixed/2.adf; cmp Mixed.adf $W/Mixed/1.adf; grep -c WROT $W/Mixed/2.adf; echo mwrote-rc=$?\r
wait mwrote-rc=\d 60
stop
X
ZENIX_BUILD=$BD tools/run-test.sh fsuae/a1200-020-fast.fs-uae 640 "$OUT/session.txt" > $OUT/serial.log 2>&1
pass=1
ok() { echo "PASS $1"; }
no() { echo "FAIL $1"; pass=0; }
log=$(tr -d '\r' < $OUT/serial.log)
has() { echo "$log" | grep -aq -- "$1"; }
part() { echo "$log" | awk -v e="$1" '$0 ~ "^" e "-rc=[0-9]" { print b; exit } /-rc=[0-9]/ { b = ""; next } { b = b $0 "\n" }'; }
check() { if echo "$2" | grep -aq -- "$3"; then ok "$1"; else no "$1"; fi; }
has '^inst-rc=0' && has '^disk 1 files Game1$' && has '^disk 2 files Game2$' && ok "zine install: two disks in one set" || no "zine install: $(part inst)"
s=$(part set); p=$(part prog)
for l in "ds: if and else" "ds: copied" "second script" "hello from an AmigaOS program" "ds: assigned" "ds: warned"; do
    check "the script: $l" "$s" "^$l"
done
echo "$s" | grep -aq '^BAD' && no "the script did a line it should not: $(echo "$s" | grep -a '^BAD')" || ok "the script: nothing it should pass over"
n=$(echo "$s" | grep -ac '^zdisks: .* ok$'); b=$(echo "$s" | grep -a '^zdisks: .* BAD')
[ "$n" = 22 ] && [ -z "$b" ] && ok "zdisks: all $n checks" || no "zdisks: $n of 22 ok; $b"
k=$(part kept | sed -n '/^data:$/,$p')
want='two, changed
new
saved
renamed
moved
changed'; want3=$want
[ "$(echo "$k" | sed -n '/^two, changed/,/^changed/p')" = "$want" ] && ! echo "$k" | grep -aqw 'gone\|move\|new.tmp' && ok "what it wrote is on the set's disks: replaced, new, in a new folder, renamed, deleted" || no "what it wrote: $k"
check "zine says what it kept" "$s" "^ZINE: kept on the set's disks: 2/"
n=$(echo "$p" | grep -ac '^zdisks: .* ok$')
[ "$n" = 22 ] && has '^prog-rc=5' && ok "a program of the set started by its own name has the set's disks" || no "a program of the set: $n ok; $(echo "$p" | tail -5)"
has '^again-rc=[1-9]' && ok "a second install over a set is refused" || no "a second install: $(part again)"
s=$(part boot); want=$(grep -c '^ *ok("' tools/tests/zine/zboot.c); want2=$want
n=$(echo "$s" | grep -ac '^zboot: .* ok$'); b=$(echo "$s" | grep -a '^zboot: .* BAD')
[ "$n" = $((want + 1)) ] && [ -z "$b" ] && has '^boot-rc=0' && ok "a disk that starts itself: all $n checks" || no "a disk that starts itself: $n of $((want + 1)) ok; $b"
s=$(part wrote)
check "zine says which disk was written on" "$(part boot)" "^ZINE: what was written on disk 1 is kept"
[ "$(echo "$s" | grep -ac 'differ')" = 1 ] && echo "$s" | grep -aq '1.adf.*differ' && echo "$s" | grep -aqx '[1-9][0-9]*' && ok "it is on the set's own first disk, the others as they were" || no "what was written: $s"
check "a first disk without files starts itself" "$(part own)" '^start disk'
has '^blank-rc=[0-9]' && ok "a blank image: $(part blank | grep -a '^zine' | head -1)"
l=$(part intro)
echo "$l" | grep -aq '^disk 1 files,adf Intro' && echo "$l" | grep -aq '^start disk' && echo "$l" | grep -aq '^ds: if and else' && ok "boot code of its own that goes on with AmigaDOS: the script is run" || no "own boot code with a script: $l"
s=$(part loose); n=$(echo "$s" | grep -ac '^zdisks: .* ok$')
[ "$n" = 22 ] && echo "$s" | grep -aq "^ZINE: what Game wrote on its disks is not kept" && ok "disks started without an install: all $n checks, and it says that nothing is kept" ||
    no "without an install: $n of 22; $(echo "$s" | tail -4)"
s=$(part lboot); n=$(echo "$s" | grep -ac '^zboot: .* ok$')
[ "$n" = $((want2 + 1)) ] && has '^lboot-rc=0' && ok "a disk that starts itself, without an install and in chip memory: all $n checks" || no "without an install, from the boot block: $n of $((want2 + 1)); $(echo "$s" | grep -a BAD)"
s=$(part left)
echo "$s" | grep -aq '^\.\.$\|\.\.' && ! echo "$s" | grep -aq 'inst-\|Game\|Boot$' && ok "nothing of them is left" || no "left behind: $s"
check "an image that is not there is said" "$(part nofile)" "nosuch.adf: no such file"
check "zine install -g: its line starts it as a guest" "$(part gset)" "^Win Game = zine -g"
s=$(part gset); b=$(echo "$s" | grep -a 'BAD')
m=0; for l in "ds: if and else" "ds: copied" "second script" "hello from an AmigaOS program" "ds: assigned" "ds: warned"; do echo "$s" | grep -aq "^$l" && m=$((m + 1)); done
n=$(echo "$s" | grep -ac '^zdisks: .* ok$')
[ "$m" = 6 ] && [ "$n" = 22 ] && [ -z "$b" ] && ok "the set as a guest (zine -g): its script's 6 lines and all $n checks" || no "the set as a guest: $m of 6 lines, $n of 22; $b"
k=$(part gkept | sed -n '/^data:$/,$p')
[ "$(echo "$k" | sed -n '/^two, changed/,/^changed/p')" = "$want3" ] && ! echo "$k" | grep -aqw 'gone\|move\|new.tmp' && ok "what it wrote as a guest is on the set's disks" || no "what it wrote as a guest: $k"
s=$(part gloose)
[ "$(echo "$s" | grep -ac '^zdisks: .* ok$')" = 22 ] && ! echo "$s" | sed -n '/^zdisks/,$p' | grep -aq 'inst-' && ok "images as a guest without an install" || no "images as a guest: $(echo "$s" | tail -4)"
check "a set that starts itself says it needs the whole machine" "$(part gboot)" "needs the whole machine"
l=$(part bench)
check "a disk that opens the Workbench: its programs with icons are in the menu" "$l" "^Tool = zine -w '.*/Bench/1/Things/Tool'"
s=$(part mixed); want=$(grep -c 'ok("sectors: ' tools/tests/zine/zdisks.c); n=$(echo "$s" | grep -ac '^zdisks: sectors: .* ok$')
[ "$n" = "$want" ] && ! echo "$s" | grep -aq '^zdisks: .* BAD' && echo "$s" | grep -aq '^disk 1 files,adf Mixed' && ! echo "$s" | grep -aq '^start disk' && has '^mixed-rc=0' &&
    ok "a program started from its file reads the set's disks of sectors: all $n checks" || no "disks of sectors beside a disk with files: $n of $want; $(echo "$s" | grep -a 'BAD\|^zine\|^ZINE')"
s=$(part mwrote); [ "$(echo "$s" | grep -ac 'differ')" = 1 ] && echo "$s" | grep -aq '2.adf.*differ' && ok "what it wrote by sectors is kept, on that disk alone" || no "written by sectors: $s"
u=$(echo "$log" | sed -n '/^own-rc/,/^un-end/p')
echo "$u" | grep -aq "^    My Game = zine -t" && echo "$u" | grep -aq '^My Game: uninstalled, with its disks' && ! echo "$u" | sed -n '/^Own: uninst/,$p' | grep -aqx 'Own' && ok "listed, and taken out" || no "uninstall: $u"
[ $pass = 1 ] && echo "zine-disks-test: all checks passed" || { echo "zine-disks-test: FAILED (log: $OUT/serial.log)"; exit 1; }
