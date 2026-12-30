#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# zine set (docs/d57-zine-guest.md 27) for zine-guest-test's part i: what it says is compared with set.expected
H=${HOME%/}; P=$H/.zine/default M=$H/.config/zdesk/amiga T=/tmp/zset
rm -rf $T; mkdir -p $T/one $T/ml /etc/zdesk $H/.config/zdesk
cp /tests/zine/gneed $T/one/tool; cp /tests/zine/gneed $T/other; cp /tests/zine/gold13 $T/one; cp /tests/zine/gold13 $T
cp /lib/zine/libs/locale.library $T/ml/nosuch.library
echo "== refused"
zine set $T/one/tool assign SYS: /tmp; echo $?
zine assign PROGDIR: /tmp; echo $?
zine set $T/one/tool assign Two /tmp; echo $?
zine set $T/one/tool stack 100; echo $?
zine set $T/nothing stack 40000; echo $?
zine set /etc/passwd stack 40000; echo $?
zine set $T/one/tool start shell; echo $?
zine set $T/one/tool colour red 2> /dev/null; echo $?
echo "== its own assign"
zine set $T/one/tool assign NoAssign: /etc
zine set $T/one/tool stack 65536
zine set $T/one/tool
zine -w $T/one/tool x; echo $?
zine -w $T/other x; echo $?
for i in $T/one/tool $T/other; do ZINE_GDEBUG=1 zine -w $i x 2>&1 | grep "a stack of"; done
echo "== of the program that started it"
ZINE_PARENT=$T/one/tool zine -w $T/other x; echo $?
echo "== LIBS: in front"
zine -w $T/other
zine set $T/other assign LIBS: $T/ml
zine -w $T/other; echo $?
echo "== common, replaced for one"
zine assign NoAssign: $T; zine assign Three: $T $T/one "$T/ml"
zine -w $T/other x
zine -w $T/one/tool x; echo $?
zine assign
zine assign NoAssign: none; zine assign Three: none
echo "== screens"
mkdir -p $H/.config/zine; printf 'default window\ntool box full\n' > $H/.config/zine/screens
zine set $T/one/tool screen full; zine set $T/one/tool; cat $H/.config/zine/screens
zine set $T/one/tool screen none; cat $H/.config/zine/screens
echo "== start"
mv $M $M.was; printf "Sys = echo hi\nTwo = zine -w '$T/one/tool' /etc/passwd\n" > /etc/zdesk/amiga
zine set $T/one/tool start shell; echo $?; cat $M
zine set two start machine; zine set -l Two; cat $M
echo "Again = zine -g $T/one/tool" >> $M
zine set $T/one/tool start window; echo $?
zine set Again start window; tail -n 1 $M
zine set Sys start window; echo $?
rm /etc/zdesk/amiga $M; mv $M.was $M
echo "== an upgrade keeps, uninstall takes out"
zine install /tests/aminet/arc/loose.lha > /dev/null
zine set Loose start shell; zine set Loose assign Mine: /etc
zine install /tests/aminet/arc/loose.lha > /dev/null 2>&1
grep Loose $M; zine set Loose; grep -c Loose $P/programs
zine uninstall loose > /dev/null; grep -c Loose $M $P/programs
zine set $T/one/tool assign NoAssign: none; zine set $T/one/tool stack none; zine set $T/other assign libs: none; wc -c < $P/programs
echo "== a damaged file"
printf 'junk\n[no end\n[%s]\nbogus 1\nassign x\nassign NoAssign: /etc\n[]\n' $T/other > $P/programs
zine -w $T/other x; echo $?
rm $P/programs
echo "== end"
