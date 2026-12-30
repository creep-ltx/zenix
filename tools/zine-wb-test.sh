#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ZINE's guest mode with a user's own Workbench folder (docs/d57-zine-guest.md 23), on the stock A1200 with 4 MB fast,
# without the desktop. The "Workbench" is made here of ZINE's own test library, no file of AmigaOS's: a library is
# found in its Libs and Classes (names without case), the runtime's own icon.library goes before the one there, a
# library that drives hardware is not taken, the program can neither write nor delete a file there; without the link
# all is as before.
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
OUT=${ZENIX_OUT:-${TMPDIR:-/tmp}/zenix-zine-wb}; mkdir -p "$OUT"
make -s BUILD=$BD all $BD/zinetests/gopen $BD/zinetests/ztlib.hunk >/dev/null 2>&1 || { echo "build failed"; exit 1; }
# the same library with version 60 in its RomTag, for a program that asks for a newer one than ZINE's own
python3 - $BD/zinetests/ztlib.hunk $OUT/zt60 <<'END' || exit 1
import sys
d = bytearray(open(sys.argv[1], 'rb').read()); i = d.index(b'\x4a\xfc'); assert d[i + 11] == 3
d[i + 11] = 60; open(sys.argv[2], 'wb').write(d)
END
python3 -c 'import sys; d = bytearray(78); d[0:4] = b"\xe3\x10\0\1"; d[48] = 3; open(sys.argv[1], "wb").write(d)' $OUT/tool.info || exit 1
D=$BD/zine-wb.hdf; cp $BD/zenix.hdf $D || exit 1
for f in "mkdir /tests/zine" "write $BD/zinetests/gopen /tests/zine/gopen" "write $BD/zinetests/ztlib.hunk /tests/zine/zt.library" \
    "write $OUT/zt60 /tests/zine/zt60" "write $OUT/tool.info /tests/zine/tool.info" \
    "sif /tests/zine/gopen mode 0100755"; do debugfs -w -R "$f" $D >/dev/null 2>&1; done
sed 's#\.\./build/zenix\.hdf#../build/zine-wb.hdf#' fsuae/a1200-020-fast.fs-uae > $OUT/wb.fs-uae
tools/run-test.sh $OUT/wb.fs-uae 600 tools/tests/zine-wb-test.txt 2>&1 | tr -d '\r' | sed 's/\x1b\[[0-9;:]*[mK]//g' > $OUT/run.log
pass=1
part() { sed -n "/^$1-[0-9]*-done/,/^$2-[0-9]*-done/p" $OUT/run.log; }
want() { if part "$2" "$3" | grep -aqx -- "$4"; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
grep -aqx "none" $OUT/run.log && grep -aq "^zine: workbench: /etc: no Libs folder in it: not a Workbench" $OUT/run.log &&
    grep -aq "^A-1-done" $OUT/run.log && echo "PASS none at first; a folder without Libs is refused" || { echo "FAIL the refusal"; pass=0; }
want "without it the library is not there" B C "gopen: zt.library not opened"
want "zine workbench prints the folder, whole" C D "/tmp/Wb"
want "a library from its Libs, in any case" D E "gopen: ZT.library 3.7"
want "... from its Classes" D E "gopen: ztc.library 3.7"
want "one that drives hardware is not taken" D E "gopen: mmu.library not opened"
want "ZINE's own network goes before the one there" D E "gopen: bsdsocket.library 4.1"
part D E | grep -aqE "^gopen: icon.library ([4-9]|[1-9][0-9])" && echo "PASS ZINE's own icon.library goes first" ||
    { echo "FAIL ZINE's own icon.library goes first"; pass=0; }
want "a file there is read, not written, not deleted (223)" D E "gopen: LIBS:zt.library reads 64, write 223, delete 223"
want "a new file goes to the prefix's own folder" D E "gopen: LIBS:mine reads 0, write 0, delete 0"
want "the file is as it was" E F "F-0-done"
want "zine workbench none: gone again" F G "gopen: zt.library not opened"
want "... its files stay" F G "4"
want "ZINE's own library when it is new enough" G2 H "gopen: rexxsyslib.library 36.1"
want "... the Workbench's when a newer one is asked for (its version from the RomTag)" G2 H "gopen: rexxsyslib.library 60.7"
want "a newer dos.library than ZINE's: refused" G2 H "gopen: dos.library not opened"
want "VSNPrintf: cut, the whole length answered" G2 H "gopen: VSNPrintf 13 <Workbench 4>"
want "Strncpy, Strncat" G2 H "gopen: Strncpy 3 Strncat 0 <abcdefghijk>"
want "UDivMod64" G2 H "gopen: UDivMod64 429496730 1"
want "UDivMod64 at the 32 bits' end" G2 H "gopen: UDivMod64 FFFFFFFF 6"
want "expansion.library: no boards, nothing to mount" G2 H "gopen: expansion 1, board 0, mounts empty 1"
want "SDivMod64" G2 H "gopen: SDivMod64 -14 -2"
want "SDivMod64 too big: the registers as they were" G2 H "gopen: SDivMod64 8 9"
want "named objects: no duplicate, found without case" G2 H "gopen: named added 1 0, found 1, next 0"
want "named objects: removed when let go, the message then" G2 H "gopen: named removed 0 1, gone 1, message 1"
want "icon.library's later calls" G2 H "gopen: icon type 2, copy's tool C:Ed, rect 36, default 1 error 0, control 2 palette 0 name 25"
want "the built-in libraries are 40 without a Workbench" B C "gopen: intuition.library not opened"
want "... and 47 with one" G2 H "gopen: intuition.library 47.1"
want "InternalLoadSeg by a read function of the program, InternalUnLoadSeg" G2 H "gopen: InternalLoadSeg 1, unloaded 1"
want "NewMinList" G2 H "gopen: NewMinList 1"
want "ScaleGadgetRectA: quarters of a cell and pixels" G2 H "gopen: ScaleGadgetRectA 10,7 16,8 answer 1 flags 0"
want "InstallLayerHook, DoHookClipRects: the layer, the clipped rectangle, its offset" G2 H "gopen: layer hook, before 1, layer 1 at C0007 F000E offset 2,2"
want "EraseRect clears by the layer's hook" G2 H "gopen: EraseRect by the hook, called 2 at A0005 D0008 gone 1"
want "the terminal's port answers DISK_INFO put on it: a console without a window" H I "gopen: console packet 1 answer -1 type 434F4E00 window 0"
part H I | grep -aqE "^gopen: raw -1, bounds 1 <1;1;[0-9]+;[0-9]+ r>" && echo "PASS the raw terminal tells its bounds as the Amiga's console" ||
    { echo "FAIL the raw terminal's bounds"; pass=0; }
want "its programs with a tool icon in the Amiga menu, one without is not" I2 J "/tmp/Wb: 1 program in the Amiga menu"
want "... by the link's path, beside the user's own line, once when pointed twice" I2 J "menu 2 1 1"
want "... started by its line, as the Workbench starts a tool (gopen knows no Workbench message: said)" J K "zine: Show it: the program ended without replying its Workbench message"
want "none: its lines out, the user's own stays" K L "Mine = zine -g /tests/zine/gopen"
want "... only that" K L "menu 1"
[ $pass = 1 ] || tail -n 60 $OUT/run.log
rm -f $D
exit $((1 - pass))
