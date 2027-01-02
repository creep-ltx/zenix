#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ZINE in FS-UAE (DESIGN D29 sections 15 and 16): step 2, the kernel's pause and resume with the null blob
# (/tests/zine/null.blob: back at once through the resume routine), once and then twenty times in a row in a script,
# and Zenix as before afterwards: the memory (as after the first run), the console's input (CON_INPUT), a file written
# and read back. zine runs only at the Amiga's own console: the serial line's input is the shown console's (kernel/tty.c).
# DESIGN D60 7.3 (stage 5): on the 68030, 68040 and 68060 with memory protection on, every session pauses it and turns
# it back on after the kernel checked its code and records and made every tree again; on the 030 and the 040 a last
# session changes a byte of the kernel's code (zpoke, tools/tests/zine-poke-test.txt): the check finds it, the machine
# is reset, and the next boot says the previous one ended so.
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1
OUT=${ZENIX_OUT:-/tmp/zenix-zine}; mkdir -p $OUT
# the stray write's place: a byte of upd_release, kernel code that no session's way back runs (D60 7.3)
NM=${TOOLPREFIX:-$( command -v m68k-elf-nm >/dev/null && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}nm
off=$($NM $BD/kernel.elf | awk '$3 == "upd_release" { print $1 }')
# (the kernel's place is read at the start: later the sessions' lines have pushed the boot's out of the log)
withpoke() { { sed -n 1,2p "$1"; echo "send KBASE=\$(dmesg | grep '^kernel:' | head -1 | cut -d' ' -f5); echo kbase-\$KBASE\\r"; echo 'wait kbase-0x 20'
        sed 1,2d "$1"; sed "s/@OFF@/${off:-0}/" tools/tests/zine-poke-test.txt; printf 'stop\n'; } > "$2"; }   # (stop: not idle until the time limit)
withpoke tools/tests/zine-null-test.txt "$OUT/zine-null.txt"
ZENIX_BUILD=$BD tools/run-test.sh fsuae/a1200-020-fast.fs-uae 640 "$OUT/zine-null.txt" > $OUT/serial.log 2>&1
L=$OUT/serial.log
pass=1
ok() { echo "PASS $1"; }
no() { echo "FAIL $1"; pass=0; }
log=$(tr -d '\r' < $L)
n=$(echo "$log" | grep -ac '^zine: back after [0-9]* s (0)')
[ "$n" = 73 ] && ok "every session came back (the kernel's 'back' line 73 times)" || no "the kernel's 'back' line $n times, not 73 (21 null sessions; zexit, the long name, zhello, ztake, zcrash, zwb, zbadcall, zalloc three times, zscreen, zovl twice, zpkt twice, zcrunch, zsuper, zcalls, zbig twice, zhello -c, zlean, the Latin-1 name, the UTF-8 name, znext, zview, zrow, zintsrv, zlibs, zwrite, zcase twice, zexec, zmmu, zfpu; ztake with the background writer; three by name; the group member twice; ztask, zdetach, zsound, gcalls draw, ggels, gcalls gadget, gregs, gcalls ask, gcalls window, gcalls fields, gcalls requests)"
echo "$log" | grep -aq '^count=20 ok=20' && ok "the console's shell ran zine twenty times and went on" || no "the console's loop: $(echo "$log" | grep -a '^count=')"
# the best of three readings each: the process before may still be taken apart (some 9 KB)
best() { echo "${3:-$log}" | grep -a "^$1 RAM free" | sed -n "$2p" | tr -dc '0-9\n' | sort -n | tail -1; }
f1=$(best fast 1,3); f2=$(best fast 4,6)
c1=$(best chip 1,3); c2=$(best chip 4,6)
[ -n "$f1" ] && [ "$f1" = "$f2" ] && [ "$c1" = "$c2" ] && ok "free memory after twenty more sessions as after the first (chip $c1 KB, fast $f1 KB)" \
    || no "free memory changed: chip $c1 -> $c2 KB, fast $f1 -> $f2 KB"
echo "$log" | grep -aq '^typed-after' && ok "the console takes input afterwards" || no "the console's input afterwards"
echo "$log" | grep -aq '^disk-ok' && ok "a file written and read back afterwards" || no "the disk afterwards"
# step 3, the real blob (/lib/zine/zine.blob) with the test programs, AmigaOS hunk executables written for the purpose
echo "$log" | grep -aq '^zexit-rc=7' && echo "$log" | grep -aq 'zexit ended (return code 7)' && ok "zexit: an AmigaOS program ran and returned 7" || no "zexit: $(echo "$log" | grep -a 'zexit' | tail -2)"
echo "$log" | grep -aq '^zlong-rc=7' && ok "a program whose name is longer than 31 bytes (the owner's Desire-BaconOfHope-HDVersion.exe)" || no "a long name: $(echo "$log" | grep -a 'zexit-with' | tail -2)"
echo "$log" | grep -aq '^hello from an AmigaOS program' && echo "$log" | grep -aq '^zhello-rc=0' && ok "zhello: dos.library's Output() and Write(), the text shown after" || no "zhello: $(echo "$log" | grep -a 'zhello' | tail -2)"
echo "$log" | grep -aq 'ztake ended (return code 0) after [0-4] s' && echo "$log" | grep -aq '^ztake-rc=0' && ok "ztake: its own Copper list for 150 frames, the display given back" || no "ztake: $(echo "$log" | grep -a 'ztake' | tail -2)"
echo "$log" | grep -aq 'zcrash crashed: illegal instruction at' && echo "$log" | grep -aq '^zcrash-rc=1' && ok "zcrash: an illegal instruction is reported, Zenix is back" || no "zcrash: $(echo "$log" | grep -a 'zcrash' | tail -2)"
echo "$log" | grep -aq 'zwb stopped with its own error: zwb finds it and closes it' && echo "$log" | grep -aq '^zwb-rc=1' && ok "zwb: a Blitz program finds the Workbench's screen, CloseWorkBench takes it away, and its run-time error is said" || no "zwb: $(echo "$log" | grep -a 'zwb' | tail -3)"
echo "$log" | grep -aq 'zbadcall called exec.library ObtainSemaphoreList (offset -582, from' && ok "zbadcall: a call ZINE lacks is named, the program stopped" || no "zbadcall: $(echo "$log" | grep -a 'zbadcall' | tail -2)"
echo "$log" | grep -aq '^zalloc-rc=0' && ok "zalloc: 1 MB fast and 256 KB chip from AllocMem, written and read back, freed; a pool: two small blocks next to each other in one puddle (no bookkeeping between them, a write before the second harmless), a big one apart, freed, DeletePool (16.22); AvailMem as before" || no "zalloc: $(echo "$log" | grep -a 'zalloc' | tail -2)"
# zalloc b runs after the last memory reading: one more command line there grew the shell's own heap by 6 KB (its history), not ZINE's memory (round 13)
echo "$log" | grep -aq '^ZINE: FreeMem of 00000040 bytes at 00f80000, in no memory list' && echo "$log" | grep -aq '^zallocb-rc=0' && ok "zalloc b: a FreeMem of a block in no memory list named (size and address, 16.22), and the program goes on, as on AmigaOS 3.1 (16.59)" || no "zalloc b: $(echo "$log" | grep -a 'FreeMem of\|zalloc' | tail -3)"
[ "$(echo "$log" | grep -ac '^ZINE: FreeMem of 00000040 bytes at .*, in no memory list')" = 2 ] && echo "$log" | grep -aq '^zallocc-rc=0' && ok "zalloc c: a FreeMem of Zenix's own memory, inside a memory header's bounds, refused the same way (ZINE-08)" || no "zalloc c: $(echo "$log" | grep -a 'FreeMem of\|zallocc' | tail -3)"
echo "$log" | grep -aq '^zscreen-rc=0' && ok "zscreen: an 8-plane screen from intuition, LoadRGB32's colours, a user Copper list on its ViewPort (its MOVE seen in DMACONR, gone after FreeVPortCopLists; 16.18), a sprite from AllocSpriteDataA as sprite 2, moved by MoveSprite (its control words, the hardware's collision with plane 1 seen only while it is shown; 16.19), CloseScreen" || no "zscreen: $(echo "$log" | grep -a 'zscreen' | tail -2)"
# 16.6: an overlaid program: its root loaded with the overlay handle and tables, two nodes through its own overlay
# supervisor (Seek, LoadSeg(NULL, table, handle)), one replacing the other, the data after the nodes read through the
# handle; then an overlay entry with no node behind it: LoadSeg's refusal named and the supervisor's alert
echo "$log" | grep -aq '^ZINE: zovl is overlaid: 2 later parts' && ok "zovl: zine sees an overlaid program (2 later parts)" || no "zovl: zine's overlay line: $(echo "$log" | grep -a 'zovl is' | tail -1)"
echo "$log" | grep -aq '^zovl: LoadSeg wrote the overlay handle, the overlay table and the hunk table into the root' && ok "zovl: LoadSeg wrote the overlay handle and both tables into the root's overlay header" || no "zovl: the overlay header: $(echo "$log" | grep -a '^zovl' | head -2)"
na=$(echo "$log" | grep -ac "^zovl: node A ran; the root's data says: hello from the root's data hunk$")
[ "$na" = 3 ] && echo "$log" | grep -aq "^zovl: a hunk table from its second entry on" && ok "zovl: node A ran three times (loaded, replaced by B, loaded again, and with the table given from its second entry), relocated to itself and to the root's data hunk" || no "zovl: node A's line $na times, not 3"
echo "$log" | grep -aq '^zovl: node B ran; its BSS hunk was clear$' && echo "$log" | grep -aq "^zovl: node B's BSS slot cleared when A came back" && ok "zovl: node B ran in A's place (its code and chip BSS), its slot cleared after" || no "zovl: node B: $(echo "$log" | grep -a 'node B' | tail -2)"
echo "$log" | grep -aq '^zovl: the data after the last node read through the overlay handle' && echo "$log" | grep -aq '^zovl: memory as before' && echo "$log" | grep -aq '^zovl-rc=0' && ok "zovl: the data after the nodes read through the overlay handle, memory as before, return code 0" || no "zovl: the end: $(echo "$log" | grep -a 'zovl' | tail -3)"
echo "$log" | grep -aq '^ZINE: zovl is damaged (no overlay part where its overlay table points) (the overlay part at byte [0-9]*)' && echo "$log" | grep -aq 'zovl crashed (alert 0700000c: its overlay supervisor could not load a part)' && echo "$log" | grep -aq '^zovlbad-rc=1' && ok "zovl bad: LoadSeg's refusal named, the supervisor's AN_BadOverlay ends it, Zenix back" || no "zovl bad: $(echo "$log" | grep -a 'zovl' | tail -3)"
# 16.7: a cruncher's data after its overlay table (Spaceballs' Peek's form), read with packets the program sends to its
# overlay handle's fh_Type itself; a packet to Output()'s; dos Execute answered done, not run; a dos call ZINE lacks
# shows its first argument's text
echo "$log" | grep -aq '^ZINE: zpkt keeps 1 KB of data after its overlay table and reads it itself through its overlay file' && ok "zpkt: zine's line for an overlay table with data and no parts" || no "zpkt: zine's line: $(echo "$log" | grep -a 'ZINE: zpkt' | head -1)"
echo "$log" | grep -aq "^zpkt: the data after the overlay table read with packets to the overlay handle's handler port" && echo "$log" | grep -aq '^ZINE: a packet of type 9999 sent to a file.s handler, which ZINE does not know: answered with an error' && ok "zpkt: ACTION_SEEK from the end, ACTION_READ, ACTION_FLUSH answered through fh_Type, an unknown action refused and named" || no "zpkt: the packets: $(echo "$log" | grep -a 'zpkt' | tail -3)"
echo "$log" | grep -aq "^zpkt: written with a packet to Output()'s handler port" && ok "zpkt: ACTION_WRITE to Output()'s handler port" || no "zpkt: the written packet"
echo "$log" | grep -aq '^ZINE: zpkt asked dos Execute to run "run >nil: setpatch": not run (ZINE has no shell), answered as done' && echo "$log" | grep -aq '^zpkt: Execute answered done' && echo "$log" | grep -aq '^zpkt-rc=0' && ok "zpkt: Execute named, not run, answered DOSTRUE; return code 0" || no "zpkt: Execute: $(echo "$log" | grep -a 'Execute\|zpkt-rc' | tail -2)"
echo "$log" | grep -aq '^ZINE: the call.s first argument (d1) reads "RAM:zpkt-gone"' && echo "$log" | grep -aq 'zpkt called dos.library MakeLink (offset -444, from' && echo "$log" | grep -aq '^zpktu-rc=1' && ok "zpkt u: a dos call ZINE lacks named with its first argument's text" || no "zpkt u: $(echo "$log" | grep -a 'MakeLink\|first argument\|zpktu' | tail -3)"
# 16.12: the Top 100's fixes: the cruncher's overlay form (two hunks listed, one before HUNK_OVERLAY: Love,
# Boogietown), SuperState/UserState, the calls the productions asked for, a Latin-1 file name that is not UTF-8
echo "$log" | grep -aq '^ZINE: zcrunch keeps 1 KB of data after its overlay table' && echo "$log" | grep -aq '^zcrunch-rc=0' && ok "zcrunch: the cruncher's overlay form (two hunks listed, the second empty) loaded; its data read with packets; return code 0" || no "zcrunch: $(echo "$log" | grep -a 'zcrunch' | tail -2)"
echo "$log" | grep -aq "^zsuper: SuperState and UserState on the program's own stack; the user vectors low; an interrupt with ExecBase written over acknowledged" && echo "$log" | grep -aq '^zsuper-rc=0' && ok "zsuper: SuperState (supervisor mode, the same stack, the system stack in d0; 0 when already there) and UserState; the user vectors 64-255 at a low stub (no 68010 bit at 297 through a base of 0, 16.22); with ExecBase written over a SOFTINT acknowledged, nothing called through it (16.23)" || no "zsuper: $(echo "$log" | grep -a 'zsuper' | tail -2)"
zc() { echo "$log" | grep -aq "$1"; }
zc '^zcalls-raw: RawPutChar on the serial port' && zc "^zcalls: exec's IO requests, public ports and debug serial port answered" && ok "zcalls: CreateIORequest/DeleteIORequest, AddPort/FindPort/RemPort, RawIOInit/RawMayGetChar, RawPutChar on the serial line" || no "zcalls exec: $(echo "$log" | grep -a 'zcalls' | head -3)"
zc '^zcalls: FWrite in two blocks.$' && zc '^zcalls: IsInteractive, FWrite, GetProgramName, ReadArgs answered' && ok "zcalls: IsInteractive, FWrite, GetProgramName, ReadArgs of FROM/A,TO/K,N=NUM/K/N,Q=QUIET/S,REST/M and a missing /A (116), AllocDosObject" || no "zcalls dos: $(echo "$log" | grep -a 'zcalls' | tail -3)"
zc '^ZINE: no font "nosuch.font"' && zc '^zcalls: topaz 8 drew an A; GetBitMapAttr, SetChipRev, BestModeIDA answered' && ok "zcalls: OpenFont topaz 8 (another name said and 0), Text drew A's rows, TextLength, GetBitMapAttr, SetChipRev (\$1F on AGA, 16.20), BestModeIDA" || no "zcalls graphics: $(echo "$log" | grep -a 'zcalls\|font' | tail -3)"
zc '^zcalls: the public screen and screen buffers answered' && zc 'the program asks (a requester): ok .ok|ok.: answered with the left one' && zc "^zcalls: utility.library's tags, division, multiply, Stricmp and dates answered" && zc '^zcalls: the six math libraries computed' && zc '^zcalls-rc=0' && ok "zcalls: LockPubScreen, GetScreenData, the screen buffers, GfxBase's LOFlist; utility.library; the six math libraries; return code 0" || no "zcalls: the rest: $(echo "$log" | grep -a 'zcalls' | tail -3)"
zc '^ZINE: zbig is loaded from its file now' && zc '^zbig: loaded from its file before the hand-over: its chip, fast and BSS hunks right' && ok "zbig: a program whose file and hunks do not fit together loaded by zine from its file (chip, fast and BSS hunks, relocations)" || no "zbig: the load: $(echo "$log" | grep -a 'zbig' | head -4)"
zc '^ZINE: zlean is loaded from its file now; its file (420 KB) is not kept' && zc '^zlean-rc=0' && ok "zlean: a big plain program's file not kept, its fast hunk loaded from the file below 16 MB (16.18, 16.19)" || no "zlean: $(echo "$log" | grep -a 'zlean' | tail -3)"
zc '^zbig: its fast hunk freed by itself, the memory there again' && ok "zbig: a hunk zine loaded before the hand-over, freed by the program itself (16.22)" || no "zbig: its own hunk freed: $(echo "$log" | grep -a 'zbig\|FreeMem' | tail -3)"
# 16.23: zbig.huge (400 KB) stays on the disk and is read from there during the session; with -m (every file in memory)
# the folder is too big for the volume as before
zbd=$(echo "$log" | grep -a "^ZINE: [0-9]* of zbig's files ([0-9]* KB) stay on the disk" | head -1 | cut -d' ' -f2)
[ -n "$zbd" ] && [ "$zbd" -ge 2 ] && zc "^zine: zbig's directory holds" && zc '^zbig: zbig.small found; zbig.huge read from the disk (its first longword, 1 KB, across sectors, the last bytes, the end, 100 KB across runs) right; zbig.mid1 and .mid6 right; zbig-pack.lha left out' && zc '^zbig-rc=0' && ok "zbig: a big data file read from the disk during the session (16.23): its first longword, an aligned 1 KB straight into the buffer, 8 bytes through the sector cache, 8 across a sector's end, the last 8 from the end, then the end, 100 KB in one read past the 12th block; the folder over the volume's budget: $zbd files on the disk, the 60 KB ones it would leave out among them, read right, the archive left out; return code 0" || no "zbig: from the disk: $(echo "$log" | grep -a 'zbig' | tail -4)"
zc '^zbig: zbig.part, a program on the disk, loaded from there and its memory given back' && ok "zbig: a 70 KB program file that stayed on the disk, loaded from there with LoadSeg, its data hunk right, AvailMem after UnLoadSeg as before (16.62)" || no "zbig: a program on the disk: $(echo "$log" | grep -a 'zbig\|not enough' | tail -3)"
zc '^zine: zbig-pack.lha left out (41 KB): an archive or a disk image' && zc '^zine: and [0-9]* more files left out' && zc '^zbig: zbig.small found; zbig.huge and zbig-pack.lha left out of the volume' && zc '^zbigm-rc=0' && ok "zbig -m: every file in memory: a folder too big for the volume: the archive, then the largest files left out and named; the small file found; return code 0" || no "zbig -m: the volume: $(echo "$log" | grep -a 'zbig' | tail -4)"
# 16.23: zine -c, chip RAM only (as NoFastMem): the program sees no fast RAM and runs
zc '^ZINE: zhello sees chip RAM only (-c)' && zc '^ZINE: zhello had [0-9]* KB chip and 0 KB fast RAM' && zc '^zhelloc-rc=0' && ok "zhello -c: chip RAM only (16.23): no fast RAM in its memory lists, its hunks in chip RAM; return code 0" || no "zhello -c: $(echo "$log" | grep -a 'zhello' | tail -3)"
zc '^hello from an AmigaOS program' && zc '^zlatin-rc=0' && ok "a program whose file name is Latin-1 (not UTF-8) on the Zenix disk runs" || no "the Latin-1 name: $(echo "$log" | grep -a 'zlatin\|AmigaDOS name' | tail -2)"
zc '^zutf-rc=2' && ok "zårg: a program whose name has a UTF-8 letter runs, its argument's é one Latin-1 byte (2 with the line's end)" || no "the UTF-8 name: $(echo "$log" | grep -a 'zutf\|rg ' | tail -3)"
# 16.13: the third Top 100 round (znext.S, run by tools/tests/zine/zfix17): the calls, and diskfont on the test fonts
zc '^znext: exec.s Allocate, Deallocate and FindSemaphore answered' && ok "znext: Allocate/Deallocate on a MemHeader of its own (8-byte blocks, a freed block reused, too big 0), FindSemaphore" || no "znext exec: $(echo "$log" | grep -a 'znext' | head -3)"
zc '^znext: Lock, Examine, ExNext, NameFromLock, ParentDir, CurrentDir and DateStamp answered' && zc '^ZINE: znext asks for the volume ZDisk:, which ZINE takes as the program.s own folder' && ok "znext: Lock/Examine of Data/Sub/f.txt, ExNext of DATA (Sub, then 232), NameFromLock ZINE:Data, ParentDir the top, CurrentDir (Sub/f.txt read, /znext found), a missing Lock 205, DateStamp; ZDisk:Data/Sub/f.txt found in its folder (said), T:znext not" || no "znext dos: $(echo "$log" | grep -a 'znext' | tail -3)"
zc '^znext: GetVPModeID, ModeNotAvailable, VideoControl, QueryOverscan, BltClear, sprites, Draw, DrawBorder answered' && ok "znext: GetVPModeID \$29000, ModeNotAvailable, VideoControl's tags, ScrollVPort/RethinkDisplay/MakeScreen/MoveScreen, QueryOverscan's rectangles, BltClear, GetSprite/FreeSprite, Draw/DrawBorder/PolyDraw pixels" || no "znext graphics: $(echo "$log" | grep -a 'znext' | tail -3)"
zc '^ZINE: the program asks (a requester) "ZNext": Pick one \[Yes|No\]: answered with the leftmost gadget' && zc '^ZINE: the program shows an alert: ZNEXT ALERT (answered with the right mouse button: FALSE)' && zc "^znext: intuition's Remember lists, requester and alert answered" && ok "znext: AllocRemember/FreeRemember (memory back), EasyRequestArgs said and answered 1 (one gadget: 0), DisplayAlert said and FALSE, WBenchToFront FALSE" || no "znext intuition: $(echo "$log" | grep -a 'znext\|requester\|alert' | tail -3)"
zc '^ZINE: znext needs nosuch.font size 8: copy it into /usr/share/fonts/amiga' && zc '^ZINE: znext: the font zbad.font size 11 cannot be used: FONTS:zbad/11 is damaged (' && zc '^ZINE: znext: ztest.font size 12 is not there (11 are): size 11 given instead' && zc '^ZINE: znext needs ztest.font size 12: FONTS:ztest.font has sizes 11 only' && ok "znext: diskfont: a missing font named with where to put it; a damaged one refused with its reason; a size it lacks: the nearest given and said, FPF_DESIGNED refused" || no "znext fonts said: $(echo "$log" | grep -a 'font' | tail -4)"
zc "^zview: 8 HAM planes in the chips' order; a View's mode by VTAG_NORMAL_DISP_SET; Views of other sizes and places" && zc '^zview-rc=0' && ok "zview: a HAM screen of 8 planes shows the BitMap's planes 6 and 7 as the chips' 1 and 2; a View in HAM hires by VideoControl's VTAG_NORMAL_DISP_SET alone (16.63; as AmigaOS 3.1); three Views narrower, lower, scrolled and partly above the display: the windows AmigaOS makes (16.66), and a double-scan one of 100 rows over 200 lines (16.68)" || no "zview: $(echo "$log" | grep -a 'zview' | tail -3)"
zc '^zrow-rc=0' && ok "zrow: two blocks asked for one after the other lie so, not one in a leftover of Zenix's memory (16.64)" || no "zrow: $(echo "$log" | grep -a 'zrow' | tail -2)"
zc '^1110000011011100000011111111111' && zc '^zintsrv-rc=0' && ok "zintsrv: the calls that end with the interrupts on, and those that leave them off, are AmigaOS 3.1's; Supervisor's function finds the return address on the user stack (16.64, 16.65)" || no "zintsrv: $(echo "$log" | grep -a -A3 'zintsrv-next' | head -4)"
zc '^znext: the second batch (pixels, ColorMaps, a View of its own, DBufInfo, FilePart, Fault, timer units) answered' && zc '^znext: no more entries in directory' && ok "znext: WritePixel/ReadPixel, GetColorMap/SetRGB4CM/GetRGB4/GetRGB32, a View of its own (InitView, InitVPort, LoadView, MrgCop, WaitBOVP), AllocDBufInfo/ChangeVPBitMap, FilePart/PathPart/AddPart, Fault and PrintFault, SumKickData, timer.device's UNIT_WAITECLOCK (an E-clock time 0.1 s ahead: 0.05-1 s)" || no "znext second batch: $(echo "$log" | grep -a 'znext' | tail -3)"
zc '^znext: the DOS list, GetDeviceProc, DoPkt, 40 open files, CompareDates, CopyMem and RectFill answered' && ok "znext: LockDosList, NextDosEntry (the volume ZINE, then the RAM device), FindDosEntry without case, UnLockDosList; GetDeviceProc (the handler port, the volume's node; a second call 0), FreeDeviceProc; DoPkt to the handler port (ACTION_IS_FILESYSTEM, ACTION_DISK_INFO) and to a non-port (DOSFALSE, error 209; 16.19); 40 files open at once (16.19); CompareDates in the manual's order; CopyMem of 45 bytes from and to odd addresses; RectFill set and complemented byte-wise (16.18)" || no "znext dos list: $(echo "$log" | grep -a 'znext' | tail -3)"
zc "^znext: diskfont opened fonts from FONTS: and the program's own folder; AvailFonts listed them" && zc '^znext-rc=0' && ok "znext: OpenDiskFont ztest 11 from /usr/share/fonts/amiga (proportional widths), zfixed 9 from the program's own Fonts folder, OpenFont finds a loaded one, AvailFonts; return code 0" || no "znext: the end: $(echo "$log" | grep -a 'znext' | tail -3)"
# 16.16: more than one task (ztask.S, zsound.S)
zc '^zdetach: the second process ran on' && zc '^zdetach-rc=3' && ok "zdetach: a program that detaches from its Shell: the session goes on until its second process ends, with the first one's return code 3" || no "zdetach: $(echo "$log" | grep -a 'zdetach' | tail -3)"
zc '^ztask: all 10 parts right' && zc '^ztask-rc=0' && ok "ztask: a child of higher priority runs at once, 100 signals ping-ponged with a switch at each, 10 messages and ReplyMsg, preemption from a vertical blank server, the quantum among equals, Forbid holding the task, a semaphore waited for, AddTask/RemTask, dos Exit with its exit hook; every child gone" || no "ztask: $(echo "$log" | grep -a 'ztask' | tail -3)"
zc '^zsound: played and drew' && zc '^zsound-rc=0' && ok "zsound: a CreateNewProc process played eight double-buffered audio.device writes (channel 0's DMA on, in order, about their length) while the first task drew with WaitTOF" || no "zsound: $(echo "$log" | grep -a 'zsound' | tail -3)"
# 16.8: Ltx-Snigelsaft's sequence with a library of ZINE's own: written to RAM:, Execute "Ram:Assign LIBS: Ram:" done
# by ZINE, OpenLibrary loading it from RAM: (RomTag, auto-init), its functions, CloseLibrary, LIBS: back, DeleteFile;
# semaphores, audio.device's channels, Paula's and CIA-B's interrupts as a SID player uses them; memory as before
zl() { echo "$log" | grep -aq "$1"; }
zl '^zlibs: the library written to RAM: and read back' && ok "zlibs: a file written to RAM: and read back" || no "zlibs: RAM: $(echo "$log" | grep -a 'zlibs' | tail -2)"
zl '^ZINE: zlibs asked dos Execute to run "Assign LIBS: SYS:LIBS": done by ZINE itself (LIBS: is now SYS:LIBS)' && zl '^ZINE: no library zt.library' && ok "zlibs: Execute \"Assign LIBS: SYS:LIBS\" done by ZINE; zt.library not found there" || no "zlibs: the first assign: $(echo "$log" | grep -a 'Assign\|no library' | head -3)"
zl '^ZINE: zlibs asked dos Execute to run "Ram:Assign LIBS: Ram:": done by ZINE itself (LIBS: is now Ram:)' && zl '^ZINE: zt.library (version 3) loaded from Ram:zt.library' && zl '^zlibs: zt.library opened from RAM:' && ok "zlibs: \"Ram:Assign LIBS: Ram:\", OpenLibrary loaded zt.library from RAM: (RomTag, MakeLibrary, InitStruct, init, Open) and its functions answered" || no "zlibs: the library from RAM: $(echo "$log" | grep -a 'zt.library\|Ram:Assign' | head -3)"
zl '^ZINE: zt.library is version 3, the program asks for version 4' && ok "zlibs: a newer version asked for: refused, said" || no "zlibs: the version line"
zl '^ZINE: zlibs asked dos Execute to run "C:Assign LIBS: SYS:LIBS/": done by ZINE itself (LIBS: is now SYS:LIBS/)' && zl '^zlibs: the file deleted from RAM:, gone' && ok "zlibs: LIBS: back, DeleteFile of the RAM: file, a second delete ERROR_OBJECT_NOT_FOUND" || no "zlibs: the delete: $(echo "$log" | grep -a 'zlibs' | tail -2)"
zl '^zlibs: still loaded after the delete; RemLibrary expunged it' && ok "zlibs: the library stays loaded after the delete; RemLibrary runs its Expunge, its segments unloaded" || no "zlibs: the expunge"
zl '^zlibs: audio.device gave the four channels' && ok "zlibs: semaphores; audio.device's channels allocated, a second request and its CMD_WRITE refused (ADIOERR_NOALLOCATION: not its channels; d29 16.16)" || no "zlibs: audio.device: $(echo "$log" | grep -a 'zlibs\|audio' | tail -2)"
zl "^zlibs: Paula's channel 0 interrupt through SetIntVector" && zl '^zlibs: CIA-B timer A through ciab.resource' && ok "zlibs: Paula's level 4 interrupt (SetIntVector) and CIA-B timer A (ciab.resource) delivered" || no "zlibs: the interrupts: $(echo "$log" | grep -a 'zlibs' | tail -2)"
zl "^zlibs: the CIA resources found through ExecBase's chains, a handler written into the vector called" && ok "zlibs: the CIA resources as Loonies' replayer finds them (16.20): the first node of the EXTER and PORTS chains 42 bytes into ciab/ciaa.resource, the in-use mask 40 bytes in, a handler written into timer A's vector (68 bytes in) called by the interrupt, the old one not" || no "zlibs: the CIA resources' private fields: $(echo "$log" | grep -a 'zlibs' | tail -2)"
zl '^zlibs: memory as at the start' && zl '^zlibs-rc=0' && ok "zlibs: AvailMem as at the start, return code 0" || no "zlibs: the end: $(echo "$log" | grep -a 'zlibs' | tail -3)"
# 16.9: a write to any path kept in memory for the session (zwrite.S), the disk untouched
zl '^zwrite: T:, ENV:, the program.s folder and DH0: written and read back from memory' && ok "zwrite: T:, ENV:, PROGDIR: and DH0: files written and read back by other forms of their paths; NIL: keeps nothing" || no "zwrite: the paths: $(echo "$log" | grep -a 'zwrite' | tail -2)"
zl '^zwrite: its own zexit shadowed by what it wrote' && zl '^zwrite: zhello changed through MODE_READWRITE, a copy in memory' && ok "zwrite: a file of its own folder shadowed by a written one; MODE_READWRITE changes a copy in memory" || no "zwrite: the shadow: $(echo "$log" | grep -a 'zwrite' | tail -2)"
zl '^zwrite: the deleted files are gone for the session' && zl '^zwrite-rc=0' && ok "zwrite: DeleteFile of a shadowed, an unwritten and a T: file: not found afterwards, a second delete ERROR_OBJECT_NOT_FOUND; return code 0" || no "zwrite: the deletes: $(echo "$log" | grep -a 'zwrite' | tail -3)"
zl '^zwrite: SetProtection, SetComment and SetFileDate answer' && ok "zwrite: SetProtection, SetComment, SetFileDate: DOSTRUE for a written file, one of its own; ERROR_OBJECT_NOT_FOUND for a deleted one (16.24)" || no "zwrite: the attributes: $(echo "$log" | grep -a 'zwrite' | tail -3)"
zl '^zwrite: FGetC, UnGetC and FGets read zw.new a line at a time' && ok "zwrite: FGetC, UnGetC (the byte again) and FGets (a line, then 0 at the end) (16.24)" || no "zwrite: FGetC/FGets: $(echo "$log" | grep -a 'zwrite' | tail -3)"
zl '^zwdisk-same' && ok "zwrite: the disk afterwards as before (zexit, zhello, zbadcall the same bytes; no zw.new, zw or T written)" || no "zwrite: the disk changed after the session"
[ "$(echo "$log" | grep -ac '^ZINE: zt.library (version 3) loaded from SYS:L[Ii][Bb][Ss]/zt.library')" = 2 ] && zl '^zadded-rc=0' && ok "a library the user added (zine add) found in LIBS: with the whole machine (16.44)" || no "zine add's library: $(echo "$log" | grep -a 'zadded\|zt.library\|added' | tail -4)"
# 16.10: names found without case, in subdirectories of the program's folder (zcase.S)
zl '^zcase: files in subdirectories found by names of another case' && ok "zcase: DATA/Xyl.Tp3, PROGDIR:data/xyl.tp3 and SYS:data/deep/er/mod.x found (Data/XYL.TP3, three levels down)" || no "zcase: the subdirectories: $(echo "$log" | grep -a 'zcase\|no file' | tail -2)"
zl '^ZINE: Data/clash and Data/CLASH differ only in case, which AmigaDOS does not tell apart: a name the program uses finds the one spelt exactly so, else Data/clash' && zl '^zcase: two names the same but for case: the exact one, else the first found' && ok "zcase: Data/clash and Data/CLASH: said once; each found by its exact name, Data/Clash the first found" || no "zcase: the twins: $(echo "$log" | grep -a 'zcase\|differ only' | tail -2)"
zl '^ZINE: zt.library (version 3) loaded from SYS:LIBS/zt.library' && zl '^zcase: LoadSeg and OpenLibrary from LIBS: by names of another case' && ok "zcase: LoadSeg of data/DEEP/er/ZEXIT; OpenLibrary loaded zt.library from the folder's LIBS/ZT.Library" || no "zcase: LoadSeg, OpenLibrary: $(echo "$log" | grep -a 'zcase\|zt.library' | tail -2)"
zl '^zcase: written, shadowed and deleted by names of another case' && zl '^zcase-rc=0' && ok "zcase: data/NEW.txt read back as DATA/new.TXT; DATA/xyl.TP3 written over the folder's file, read back as Data/XYL.TP3, deleted as data/Xyl.tp3; return code 0" || no "zcase: the writes: $(echo "$log" | grep -a 'zcase' | tail -3)"
zl '^CLASH Deep XYL.TP3 clash zcase-ls' && echo "$log" | grep -a -B2 '^CLASH Deep XYL.TP3' | grep -aq '^upper' && ok "zcase: the folder afterwards as before (Data/XYL.TP3 still \"upper\", no NEW.txt)" || no "zcase: the folder changed: $(echo "$log" | grep -a -B2 'zcase-ls' | head -3)"
# 16.11: a demo made of separate programs (Spaceballs' HOG): dos Execute runs a command that names a program file
# (zexec.S runs zpart.S: in its folder, in a subfolder, nested, to ZINE's limit)
zl '^ZINE: zexec asked dos Execute to run "zpart >NIL: one  "two words"  ": runs zpart$' && zl '^ZINE: the command zpart ended with return code 5; zexec goes on' && zl '^zexec: part one ran with its arguments, its output to NIL:, return code 5' && ! zl 'must not be seen' && ok "zexec: a part run for real with its argument line (a0/d0, ending in a newline), its stack from its \$STACK: cookie, cli_Module; >NIL: took its output; return code 5 as IoErr() and cli_ReturnCode" || no "zexec: part one: $(echo "$log" | grep -a 'zexec\|zpart' | head -4)"
zl '^ZINE: zexec asked dos Execute to run "parts/SECOND two": runs parts/SECOND' && zl '^zpart: two ran from its subfolder, PROGDIR:here its own; its command name: parts/SECOND$' && ok "zexec: a part in a subfolder named in another case; PROGDIR: its own folder, cli_CommandName as given" || no "zexec: the subfolder part: $(echo "$log" | grep -a 'SECOND\|zpart: two\|zpart: failed' | head -3)"
zl '^ZINE: zpart asked dos Execute to run "run >NIL: zpart deep": runs zpart (after run, but to its end before the program goes on: ZINE runs one task)' && zl '^ZINE: the command zpart ended with return code 7; zpart goes on' && zl '^zpart: the nested part ended with Exit(7)' && zl '^zexec: the nested parts ran, return code 3' && ok "zexec: a part that Executes \"run >NIL: zpart deep\" (run synchronously, said); dos Exit(7) ends only the nested part" || no "zexec: nested: $(echo "$log" | grep -a 'deep\|nest' | head -3)"
nl=$(echo "$log" | grep -ac '^zpart: the ninth loop refused at ZINE.s limit')
zl '^ZINE: zpart asked dos Execute to run "zpart loop": ZINE runs at most 8 commands inside one another, answered as failed' && [ "$nl" = 1 ] && ok "zexec: parts inside parts: 8 run, the ninth refused (DOSFALSE), said once" || no "zexec: the limit ($nl refusals): $(echo "$log" | grep -a 'at most 8\|ninth' | head -2)"
zl '^ZINE: zexec asked dos Execute to run "nosuchpart x": no program nosuchpart in its folder or C: (a Shell says "nosuchpart: Unknown command"), answered as failed' && zl '^zexec: a missing part answered DOSFALSE, ERROR_OBJECT_NOT_FOUND' && ok "zexec: a name that is no program: said, DOSFALSE and ERROR_OBJECT_NOT_FOUND" || no "zexec: the missing part: $(echo "$log" | grep -a 'nosuchpart\|missing' | head -2)"
zl '^ZINE: zexec asked dos Execute to run "zpart hand": runs zpart$' && zl '^zpart: its segments handed over in cli_Module, a 64 KB segment first$' && ok "zexec: a part that hands its segments over in cli_Module, as a decruncher (CrunchMania) does, ran" || no "zexec: the hand-over: $(echo "$log" | grep -a 'hand' | head -3)"
zl '^zexec: SystemTagList answered 5 and -1' && ok "zexec: SystemTagList: a part's return code, -1 for a name that is no program (16.28)" || no "zexec: SystemTagList: $(echo "$log" | grep -a 'zexec' | tail -2)"
zl '^zexec: RunCommand answered 3' && ok "zexec: RunCommand: a part the program loaded itself, on a stack of its own, its return code (16.70)" || no "zexec: RunCommand: $(echo "$log" | grep -a 'zexec' | tail -2)"
zl '^zexec: NewLoadSeg answered as LoadSeg' && ok "zexec: NewLoadSeg without tags: a part loaded and unloaded; a missing one 0 and ERROR_OBJECT_NOT_FOUND (16.73)" || no "zexec: NewLoadSeg: $(echo "$log" | grep -a 'zexec' | tail -2)"
zl '^ZINE: zexec asked dos Execute to run "stack 20000": not run (ZINE has no shell), answered as done' && zl '^zexec: memory as at the start' && zl '^zexec-rc=0' && ok "zexec: a Shell command not run, answered as done; every part's segments, stack and files freed (AvailMem as at the start; the hand-over's: the list in cli_Module when it ended, as the Shell unloads it); return code 0" || no "zexec: the end: $(echo "$log" | grep -a 'zexec' | tail -3)"
# (a kernel log line may land inside the zbg line: the count and the last line are checked apart)
echo "$log" | grep -aq '^zbg=400' && echo "$log" | grep -aq 'last=399$' && ok "a background job writing a file during a session: its requests held at the sync and done afterwards, none lost" || no "the held writes: $(echo "$log" | grep -a '^zbg=' | tail -1)"
# 16.5: a 68030 MMU instruction on a CPU without that MMU (the 68020 here) is a no-op; an FPU instruction this machine
# lacks (no FPU here) is named in the crash line
echo "$log" | grep -aq '^zmmu-rc=0' && echo "$log" | grep -aq 'ZINE: an MMU instruction (PMOVE, PFLUSH, PTEST) taken as a no-op' && ok "zmmu: PMOVE to and from TC, TT0, CRP, SRP (memory, (An)+, -(sp), d16(An), #imm), PFLUSHA, and in supervisor mode the 68040's PFLUSHA and PMOVE TC, as no-ops on a 68020" || no "zmmu: $(echo "$log" | grep -a 'zmmu\|MMU instruction' | tail -2)"
echo "$log" | grep -aq 'zfpu crashed: line F instruction at .* (instruction f200 000e: FSIN, ' && echo "$log" | grep -aq '^zfpu-rc=1' && ok "zfpu: FSIN without an FPU: the crash line names it" || no "zfpu: $(echo "$log" | grep -a 'zfpu' | tail -2)"
# D29 12.1: an executable AmigaOS program runs by its name (the kernel runs /bin/zine PATH ARGS); without x it does not
echo "$log" | grep -aq '^byname1=7' && ok "an AmigaOS program run by its path (/tmp/zx/zexit a b: through zine, return code 7)" || no "by path: $(echo "$log" | grep -a 'byname1' | tail -1)"
echo "$log" | grep -aq '^byname2=7' && ok "an AmigaOS program run as ./zexit" || no "./zexit: $(echo "$log" | grep -a 'byname2' | tail -1)"
echo "$log" | grep -aq '^byname3=7' && ok "an AmigaOS program found on PATH" || no "on PATH: $(echo "$log" | grep -a 'byname3' | tail -1)"
echo "$log" | grep -aq '^byname4=126' && ok "an AmigaOS program without the x bit is not run by name" || no "without x: $(echo "$log" | grep -a 'byname4' | tail -1)"
f3=$(best fast 10,12); c3=$(best chip 10,12)
# (up to 8 KB less: the login shell takes one more block for its history of these long lines)
# the mark: taken after the files above are written, just before the real programs (they stay in the RAM disk)
f1=$(best fast 7,9); c1=$(best chip 7,9)
[ -n "$f3" ] && [ "$f3" -le "$f1" ] && [ "$f3" -ge $((f1 - 8)) ] && [ "$c3" = "$c1" ] && ok "free memory after the real programs as before them" || no "free memory after the real programs: chip $c3 KB, fast $f3 KB (before: $c1, $f1)"
echo "$log" | grep -aq '^zgroup1=1' && echo "$log" | grep -aq 'zine: not allowed: root and the members of the group zine' && ok "a user outside the group zine is refused" || no "zine group, outside: $(echo "$log" | grep -a 'zgroup1\|group zine' | tail -2)"
echo "$log" | grep -aq '^zgroup2=7' && ok "after gpasswd -a user zine the user runs zine (set-user-id root, the group checked by zine)" || no "zine group, member: $(echo "$log" | grep -a 'zgroup2' | tail -2)"
echo "$log" | grep -aq '^zgroup3=7' && ok "zine reads a 640 program of the group zine for a user in it as a supplementary group" || no "zine group, a group-readable program: $(echo "$log" | grep -a 'zgroup3' | tail -1)"
echo "$log" | grep -aq '^zgroup4=1' && ok "zine refuses a 640 program of root's group to that user (it reads only what the user may)" || no "zine group, root's group: $(echo "$log" | grep -a 'zgroup4' | tail -1)"
# 16.25: the rest of graphics' drawing and layers, from layers.library read when they are first asked for; the blitter's calls
for t in "display facts" "own font" "new screen" drawimage "interleaved drawing" qblit selectoutput "current time" "double click" "asl screen mode" "port signals" "audio locks" "channels again" "a wrong freemem" "a task that is done" "the text's page" "a view's lists" "a window on no screen" printitext "a hook's a4" "dos answers in d1" "misc and potgo" "blitter calls keep registers" assigns "pixel array written" "pixel array read" "pixel lines" "chunky pixels" "flood" "flood outline" bltpattern "mask blit" setmaxpen fontextent "layer scroll" "own layer" "line pattern" "two screens" "a low screen" "window calls" "registers after a call" "program dir" "create dir" "icon library" "asl library" "asl cancelled" preferences "interrupt server off" "flags after a call" "long templates and lists" "arguments as on AmigaOS" "sprite numbers" "button bits" "no key to wait for"; do
    echo "$log" | grep -aq "^gcalls: $t ok\$" && ok "the whole machine: gcalls $t" || no "the whole machine: gcalls $t: $(echo "$log" | grep -a "^gcalls: $t\|^ZINE: gcalls" | tail -2)"
done
back=$(echo "$log" | sed -n 's/^zine: back after \([0-9]*\) s.*/\1/p' | sort -n | tail -1)
[ "${back:-99999}" -lt 3600 ] && ok "no session counts as hours, the one that set CIA-A's clock (gcalls draw) too" || no "a session of '$back' s: gcalls draw sets CIA-A's clock"
echo "$log" | grep -aq '^draw-rc=0' && ok "gcalls draw ends with status 0" || no "gcalls draw: $(echo "$log" | grep -a '^draw-rc\|^ZINE: gcalls' | tail -2)"
want=$(python3 -c 'h = 2166136261
for b in open("tools/tests/zine/ggels.txt", "rb").read(): h = (h ^ b) * 16777619 & 0xffffffff
print("%08x" % h)')
echo "$log" | grep -aq '^ggels-rc=0' && echo "$log" | grep -aiq "^ggels-sum: $want" &&
    ok "the whole machine: GELs (Bobs, collisions, AnimObs) as AmigaOS 3.2.1 gives them (tools/tests/zine/ggels.txt, its sum)" ||
    no "the whole machine: ggels, not $want: $(echo "$log" | grep -a '^ggels-\|^ZINE: ggels' | tail -2)"
echo "$log" | grep -aq '^ZINE: gcalls looks like a program for a window: in Zenith, "zine -w" runs it in one' && ok "a program stopped at a gadget call is told of zine -w" ||
    no "zine -w not named: $(echo "$log" | grep -a '^ZINE: gcalls\|^gadget-rc' | tail -3)"
echo "$log" | grep -aq '^gregs-rc=0' && lost=$(python3 tools/regs_check.py $L 1 short 2>&1) && ok "the whole machine: exec's and graphics' calls keep the registers AmigaOS keeps (gregs, 62 calls)" ||
    no "gregs: $lost"
# 16.73: questions on the screen, answered by events through input.device; the pointer. zcalls and znext above ran without the library
n=0
for t in "the picture shown" "a question's window" "the pointer's sprite" "SetPointer, ClearPointer" "the pointer beside a wide sprite" "a click on the middle one" "the picture whole again" "Left Amiga+V and B" "a class asked for" "let go beside the button" AutoRequest "an alert's two answers" "the display after an alert" "a display of its own" "its memory freed" "with a second task" "interrupts off" "its own first Copper list" "FreeSprite(0)" "without the pointer's sprite" "a dead-end alert"; do
    echo "$log" | grep -aq "^gcalls: ask: $t ok\$" && ok "a question: $t" || no "a question: $t: $(echo "$log" | grep -a "^gcalls: ask: $t\|^ZINE: gcalls" | tail -2)"
done
n=$(echo "$log" | grep -ac '^ZINE: the program asks (a requester) "gcalls asks": .* \[Left|Middle|Right\]: answered with the leftmost gadget$')
echo "$log" | grep -aq '^ask-rc=0' && [ "$n" = 2 ] && ok "gcalls ask ends with status 0; the two questions that could not be asked were said and answered" || no "gcalls ask: $n of 2 said, $(echo "$log" | grep -a '^ask-rc')"
# 16.73, step 3: a window's frame and its boolean gadgets
while read -r t; do
    echo "$log" | grep -aq "^gcalls: window: $t ok\$" && ok "a window: $t" || no "a window: $t: $(echo "$log" | grep -a "^gcalls: window: $t\|^ZINE: gcalls" | tail -2)"
done <<'END'
a bare one
its frame
its gadgets drawn
drawn in at its place
the pointer
GADGETDOWN, GADGETUP
let go beside it
a toggle
GadTools' and a disabled one left out
OnGadget
the close gadget
GimmeZeroZero
the pressed one is the active one
RemoveGList, a new title
the picture whole again
gadgets added to a bare one
a small one draws at its place
its screen closed first
END
echo "$log" | grep -aq '^window-rc=0' && ok "gcalls window ends with status 0" || no "gcalls window: $(echo "$log" | grep -a '^window-rc')"
# step 4: string and proportional gadgets
while read -r t; do
    echo "$log" | grep -aq "^gcalls: fields: $t ok\$" && ok "a window's gadgets: $t" || no "a window's gadgets: $t: $(echo "$log" | grep -a "^gcalls: fields: $t\|^ZINE: gcalls" | tail -2)"
done <<'END'
a frame for each WaitTOF
a string gadget
a number, Tab, Right Amiga+X and Q
ActivateGadget, and its window's turn over
a knob dragged
a page
NewModifyProp, ModifyProp
the picture and the memory as before
END
echo "$log" | grep -aq '^fields-rc=0' && ok "gcalls fields ends with status 0" || no "gcalls fields: $(echo "$log" | grep -a '^fields-rc')"
# step 5: requesters, a window moved and sized, GetScreenDrawInfo, dos' variables
while read -r t; do
    echo "$log" | grep -aq "^gcalls: requests: $t ok\$" && ok "a window's requesters and place: $t" || no "a window's requesters and place: $t: $(echo "$log" | grep -a "^gcalls: requests: $t\|^ZINE: gcalls" | tail -2)"
done <<'END'
shown, REQSET
its window holds still
its gadget
GACT_ENDGADGET ends it, what it lay on whole again
the window's gadget again
two of them, NOISYREQ
an empty one
MoveWindow, the drag bar
WindowLimits, SizeWindow, the size gadget
not with another over it; ChangeWindowBox
the picture whole again
GetScreenDrawInfo
the memory as before
SetVar, FindVar, GetVar, DeleteVar
StrToLong, Cli
END
echo "$log" | grep -aq '^requests-rc=0' && ok "gcalls requests ends with status 0" || no "gcalls requests: $(echo "$log" | grep -a '^requests-rc')"
echo "$log" | grep -aq '^zine-null-done' || no "the script did not reach its end"
# audit 2026-12-24 ZINE-01: the same stray write without memory protection: the kernel's own sum finds it
echo "$log" | grep -aq "^zine: Zenix's memory was changed while the Amiga program had the machine" &&
    echo "$log" | grep -aq "=== previous boot ([0-9]*) ended here after ZINE: the Amiga program wrote over Zenix's memory" &&
    ! echo "$log" | grep -aq '^poke-rc=' && echo "$log" | grep -aq '^zdmg-done' &&
    ok "68020, no memory protection: a stray write into Zenix found by the sum, the machine reset, the next boot says why" ||
    no "68020 damaged path: $(echo "$log" | grep -a 'was changed\|previous boot\|poke-rc' | tail -3)"
# 16.4/16.5 on a 68040 with its FPU (the matrix's A1200 040 with FS-UAE's 68040 FPU, fsuae/zine): the MMU's registers
# saved and put back around each session, the 68030 MMU instructions as no-ops; 16.14: FSIN and zfpux's 36 other
# instructions the 040 lacks (as a real one) emulated by Motorola's package (/lib/zine/sp040), every answer right
damaged() {     # damaged NAME LOG: the stray write found, the machine reset, the next boot says why
    echo "$2" | grep -aq "^mmu: after ZINE: Zenix's memory is damaged (code)" &&
        echo "$2" | grep -aq "=== previous boot ([0-9]*) ended here after ZINE: the Amiga program wrote over Zenix's memory" &&
        ! echo "$2" | grep -aq '^poke-rc=' && echo "$2" | grep -aq '^zdmg-done' &&
        ok "$1: a byte of the kernel's code changed during a session: found after it, the machine reset, the next boot says why (D60 7.3)" ||
        no "$1 damaged path: $(echo "$2" | grep -a 'after ZINE\|previous boot\|poke-rc' | tail -3)"
    local np nb
    np=$(echo "$2" | grep -ac '^mmu: memory protection paused for ZINE'); nb=$(echo "$2" | grep -ac '^mmu: memory protection back on, the kernel checked')
    [ "$np" -ge 2 ] && [ "$nb" = $((np - 1)) ] && ok "$1: every session paused protection and turned it back on after the checks ($nb), but the damaged one" ||
        no "$1: paused $np times, back on $nb times"
}
L4=$OUT/serial-040.log
withpoke tools/tests/zine-040-test.txt "$OUT/zine-040.txt"
ZENIX_BUILD=$BD tools/run-test.sh fsuae/zine/a1200-040fpu.fs-uae 500 "$OUT/zine-040.txt" > $L4 2>&1
log4=$(tr -d '\r' < $L4)
echo "$log4" | grep -aq '^zmmu-rc=0' && echo "$log4" | grep -aq 'ZINE: an MMU instruction (PMOVE, PFLUSH, PTEST) taken as a no-op' && ok "68040: zmmu's 68030 MMU instructions as no-ops" || no "68040 zmmu: $(echo "$log4" | grep -a 'zmmu\|MMU instruction' | tail -2)"
echo "$log4" | grep -aq "^ZINE: the 68040's missing FPU instructions are emulated (Motorola's M68040 Floating Point Software Package)" && echo "$log4" | grep -aq '^zfpu-rc=0' && ok "68040: FSIN (the 040 lacks it) emulated by the 68040 package (16.14)" || no "68040 zfpu: $(echo "$log4" | grep -a 'zfpu\|sp040\|68040.s' | tail -2)"
echo "$log4" | grep -aq '^zfpux: all 38 answers right' && echo "$log4" | grep -aq '^zfpux-rc=0' && ok "68040: zfpux: FSIN ... FREM, FMOVECR, FSINCOS, packed decimal, a denormal, an immediate; MULU.L/DIVU.L 64, MOVEP, CAS2, CHK2: every answer right" || no "68040 zfpux: $(echo "$log4" | grep -a 'zfpux' | tail -3)"
echo "$log4" | grep -aq '^zcalls: the six math libraries computed' && echo "$log4" | grep -aq '^zcalls-rc=0' && ok "68040: zcalls' math libraries on the FPU (16.13: the soft-float calls wrapped), every answer as without one" || no "68040 zcalls: $(echo "$log4" | grep -a 'zcalls' | tail -2)"
echo "$log4" | grep -aq '^zcon: written through console.device$' && echo "$log4" | grep -aq '^ZINE: AllocMem of 1048576 KB refused: the largest free block is ' && echo "$log4" | grep -aq '^zcon: all answered' && echo "$log4" | grep -aq '^zcon-rc=0' && ok "zcon (16.14): console.device's CMD_WRITE in the output without its control sequences, a CMD_READ in progress until AbortIO, the ConUnit's 80 x 25 grid; input.device's handler added and removed; ViewAddress; a refused 1 GB AllocMem said" || no "zcon: $(echo "$log4" | grep -a 'zcon\|AllocMem of' | tail -3)"
# 16.15: a program that switches the 040's data cache on itself and writes chip RAM: the blitter sees the write
echo "$log4" | grep -aq '^zcache: all answered' && echo "$log4" | grep -aq '^zcache-rc=0' && ok "68040: zcache: the data cache switched on by the program, a chip RAM write seen by the blitter (DTT0 inhibits the first 16 MB); MOVEC CAAR a no-op; AttnFlags say the FPU; CacheControl keeps the data cache off ($(echo "$log4" | grep -a '^zcache: control' | sed 's/.*(//; s/)//'))" || no "68040 zcache: $(echo "$log4" | grep -a 'zcache\|CAAR' | tail -3)"
echo "$log4" | grep -aq '^ztake-rc=0' && echo "$log4" | grep -aq '^zcrash-rc=1' && ok "68040: ztake and zcrash, Zenix back each time (the MMU registers and caches restored)" || no "68040 ztake/zcrash: $(echo "$log4" | grep -a 'ztake-rc\|zcrash-rc' | tail -2)"
g1=$(best fast 1,3 "$log4"); g2=$(best fast 4,6 "$log4")
[ -n "$g1" ] && [ "$g1" = "$g2" ] && echo "$log4" | grep -aq '^zine-040-done' && echo "$log4" | grep -aq '^disk-ok' && ok "68040: free memory as before, the disk written afterwards" || no "68040: memory $g1 -> $g2 KB, or the end not reached"
# D41 section 19: memory protection is on there by default (FS-UAE's MMU model): every session switched it off and back
# on (the kernel's 'back' lines), and after them a stray write is still stopped
prot() {    # prot NAME LOG
    echo "$2" | grep -aq "^mmu: memory protection on: $1" && echo "$2" | grep -aq '^prot-rc=139' &&
        echo "$2" | grep -aq 'memory protection: a write to 0x1000 (the kernel.s memory): killed' &&
        ok "$1: memory protection on at boot, and on again after the sessions (a stray write stopped, status 139)" ||
        no "$1 protection: $(echo "$2" | grep -a '^mmu:\|prot-rc\|memory protection' | tail -3)"
}
prot 68040 "$log4"
damaged 68040 "$log4"
echo "$log4" | grep -aiE 'panic|exception|guru' && no "68040: the kernel log has a panic or exception"
# 16.14 on a 68060 with its FPU (fsuae/zine: FS-UAE's 68060 FPU, PCR ID 0x0430, switched off at the start as on a real
# 68060 before 68060.library): Motorola's 68060 package (/lib/zine/sp060) for the FPU's and the integer unit's
# missing instructions; Zenix back each time, its memory as before
L6=$OUT/serial-060.log
ZENIX_BUILD=$BD tools/run-test.sh fsuae/zine/a1200-060fpu.fs-uae 300 tools/tests/zine-060-test.txt > $L6 2>&1
log6=$(tr -d '\r' < $L6)
echo "$log6" | grep -aq "^ZINE: the 68060's missing instructions are emulated (Motorola's M68060 Software Package)" && echo "$log6" | grep -aq '^zfpu-rc=0' && ok "68060: FSIN emulated by the 68060 package, the FPU switched on for the program" || no "68060 zfpu: $(echo "$log6" | grep -a 'zfpu\|68060.s' | tail -2)"
echo "$log6" | grep -aq '^zfpux: all 38 answers right' && echo "$log6" | grep -aq '^zfpux-rc=0' && ok "68060: zfpux: the 32 FPU answers and the 5 integer ones (MULU.L/DIVU.L 64, MOVEP, CAS2, CHK2) right" || no "68060 zfpux: $(echo "$log6" | grep -a 'zfpux' | tail -3)"
echo "$log6" | grep -aq '^zcrash-rc=1' && echo "$log6" | grep -aq '^zcalls-rc=0' && ok "68060: zcrash's crash named and zcalls' answers with the package in place" || no "68060 zcrash/zcalls: $(echo "$log6" | grep -a 'zcrash-rc\|zcalls-rc' | tail -2)"
# 16.15: the same on the 68060 (its EDC bit); a second process refused as AmigaOS refuses one (0, IoErr 103), said once
echo "$log6" | grep -aq '^zcache: all answered' && echo "$log6" | grep -aq '^zcache-rc=0' && echo "$log6" | grep -aq '^ZINE: a MOVEC to or from CAAR (68020/030 only) taken as a no-op on this CPU' && ok "68060: zcache: the data cache switched on by the program, a chip RAM write seen by the blitter; MOVEC CAAR a no-op, said; AttnFlags say the FPU; CacheControl keeps the data cache off ($(echo "$log6" | grep -a '^zcache: control' | sed 's/.*(//; s/)//'))" || no "68060 zcache: $(echo "$log6" | grep -a 'zcache\|CAAR' | tail -3)"
# 16.16: more than one task: the same on the 68060 (with the FPU's state kept per task)
echo "$log6" | grep -aq '^ztask: all 10 parts right' && echo "$log6" | grep -aq '^ztask: FP0 kept for each task' && echo "$log6" | grep -aq '^ztask-rc=0' && ok "68060: ztask: the nine parts as on the 68020, and FP0 kept for each task across 20 switches" || no "68060 ztask: $(echo "$log6" | grep -a 'ztask' | tail -3)"
echo "$log6" | grep -aq '^zsound: played and drew' && echo "$log6" | grep -aq '^zsound-rc=0' && ok "68060: zsound: a CreateNewProc process played eight audio.device writes while the first task drew" || no "68060 zsound: $(echo "$log6" | grep -a 'zsound' | tail -3)"
# 16.23: zine -l on the machine with 8 MB of fast RAM below 16 MB and 64 MB above: the program sees only the 8 MB
f1=$(echo "$log6" | grep -a -m1 '^ZINE: zexit had' | sed 's/.* and \([0-9]*\) KB fast.*/\1/'); fl=$(echo "$log6" | grep -a '^ZINE: zalloc had' | sed 's/.* and \([0-9]*\) KB fast.*/\1/')
echo "$log6" | grep -aq '^ZINE: zalloc sees chip RAM and the fast RAM below 16 MB only (-l)' && [ -n "$fl" ] && [ "$fl" -gt 1024 ] && [ "$fl" -le 8192 ] && [ -n "$f1" ] && [ "$f1" -gt 16384 ] && echo "$log6" | grep -aq '^zallocl-rc=0' && ok "68060: zine -l: zalloc sees $fl KB of fast RAM below 16 MB (zexit without -l: $f1 KB), its AllocMem of 1 MB fast and the pool there; return code 0" || no "68060 zine -l: fast $f1 -> $fl KB: $(echo "$log6" | grep -a 'zalloc' | tail -3)"
h1=$(best fast 1,3 "$log6"); h2=$(best fast 4,6 "$log6")
[ -n "$h1" ] && [ "$h1" = "$h2" ] && echo "$log6" | grep -aq '^zine-060-done' && echo "$log6" | grep -aq '^disk-ok' && ok "68060: free memory as before, the disk written afterwards" || no "68060: memory $h1 -> $h2 KB, or the end not reached"
prot 68060 "$log6"
n6=$(echo "$log6" | grep -ac '^mmu: memory protection back on, the kernel checked'); z6=$(echo "$log6" | grep -ac '^zine: back after')
[ "$z6" -ge 5 ] && [ "$n6" = "$z6" ] && ok "68060: every session's way back checked the kernel and made the trees again ($n6)" || no "68060: back on $n6 times for $z6 sessions"
echo "$log6" | grep -aiE 'panic|exception|guru' && no "68060: the kernel log has a panic or exception"
# D60 7.3 on the 68030 (FS-UAE's 68030 MMU, the 8 MB Zorro II fast RAM): sessions, Zenix and protection back each time,
# the memory as before; then the stray write found
L3=$OUT/serial-030.log
withpoke tools/tests/zine-030-test.txt "$OUT/zine-030.txt"
ZENIX_BUILD=$BD tools/run-test.sh fsuae/matrix/a1200-030.fs-uae 400 "$OUT/zine-030.txt" > $L3 2>&1
log3=$(tr -d '\r' < $L3)
echo "$log3" | grep -aq '^first-rc=7' && echo "$log3" | grep -aq '^zhello-rc=0' && echo "$log3" | grep -aq '^ztake-rc=0' &&
    echo "$log3" | grep -aq '^zcrash-rc=1' && echo "$log3" | grep -aq '^zalloc-rc=0' &&
    ok "68030: zexit, zhello, ztake, zcrash and zalloc as on the 68020" || no "68030: $(echo "$log3" | grep -a -- '-rc=' | tr '\n' ' ')"
k1=$(best fast 1,3 "$log3"); k2=$(best fast 4,6 "$log3")
[ -n "$k1" ] && [ "$k1" = "$k2" ] && echo "$log3" | grep -aq '^zine-030-done' && echo "$log3" | grep -aq '^disk-ok' && ok "68030: free memory as before, the disk written afterwards" || no "68030: memory $k1 -> $k2 KB, or the end not reached"
prot 68030 "$log3"
damaged 68030 "$log3"
echo "$log3" | grep -aiE 'panic|exception in the kernel|guru' && no "68030: the kernel log has a panic or exception"
echo "$log" | grep -aiE 'panic|exception|guru' && no "the kernel log has a panic or exception"
exit $((1 - pass))
