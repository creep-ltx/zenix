#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ZINE's guest mode, steps 0 and (a) (DESIGN D57, docs/d57-zine-guest.md 12.8) in FS-UAE through the cage rig
# (tools/shot.py). Our own test programs (tools/tests/zine/g*.S) run as guests with `zine -g`, inside ordinary Zenix
# processes, while the desktop runs:
#  a  the stock A1200 with 4 MB fast RAM (68EC020, no MMU): ghello's lines (PutStr, VPrintf, a second process and the
#     task switch, a file on T:, PROGDIR:, AvailMem, Delay, Supervisor with movec and rte through K2); gmiss stops with
#     the line naming the missing call (status 3); gwin opens an Amiga window on the desktop (zdesk): its frame, text
#     and boxes checked by pixels on a screenshot; keys typed (VANILLAKEY a, RAWKEY for F1 and key-ups), a click inside
#     (MOUSEBUTTONS with the window's coordinates), its own SizeWindow (NEWSIZE 340 x 130), a click on the close gadget
#     (CLOSEWINDOW: it ends 0); a second screenshot after it closed: the desktop again
#  b  the stock A1200 with 4 MB fast (step (b), docs/d57-zine-guest.md 13.8): ggad's start checks (utility, the math
#     libraries, dos, timer.device), a click on each GadTools kind and an Intuition boolean gadget with the message
#     and code each gives, typing in the string and integer gadgets, zdesk's bar menus from the keyboard (a sub-item,
#     check marks with a mutual exclusion), Right Amiga shortcuts, an EasyRequest, INTUITICKS, the title bar's drag
#     (CHANGEWINDOW at the new place) and the depth gadget in front of and behind gwin (pixels); screenshots of the
#     gadgets, the menus open and the requester
#  m  the matrix A1200 with a 68040 and memory protection on: ghello, gwin and ggad as in a and b; gpoke (writes
#     COLOR00) and gpeek (reads the kernel's low memory) end with status 139 and zine's hint
#  f  the 68060 with its FPU (memory protection on): two gfpu guests at once keep their own FP0 and FP7 across each
#     other's switches (K3); ggad's start checks (the math libraries on the FPU, utility, timer.device)
# usage: tools/zine-guest-test.sh [a] [b] [m] [f]   (default: all four). ZENIX_SERIAL, ZENIX_OUT as the other tests.
cd "$(dirname "$0")/.." || exit 1
PARTS="${*:-a b m f}"
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zguest-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zguest.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
has() { grep -aq -- "$1" "$L"; }
# part c: the Aminet programs (docs/d57-zine-guest.md 14.1, their licences there), fetched at test time into a cache
# outside the repository and put on the test disk's /tests/aminet (tools/mkroot.sh)
aminet() {    # $1 Aminet path, $2 its sha256, $3 the folder under /tests/aminet
    tools/aminet-fetch.sh "$1" "$2" "$B/zinetests/aminet/$3" || { echo "SKIP c: $1 could not be fetched"; return 1; }
}
case " $PARTS " in *" c "*)
    aminet util/time/vclock-1.9a.lha 388ce4f24d6fe87f8b756ff5940ab2981f87aae5b654cdfc1c985cdf9d828f5e vclock || PARTS=${PARTS/c/}
    aminet text/show/Lister.lha d6cf5deb65de04f093d1df0ed0505869827a15d04acb838e6770ea82b3b0d4a0 lister
    aminet misc/math/Calci.lha 23b20ea6cad5a553ce57e3c4a445e33756a7c0f609a2928603537d1b202eaacf calci ;;
esac
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }

# the shell's lines that run ghello and gmiss, and the protection probes (part m)
hello() {
    cat <<'EOS'
send zine -g /tests/zine/ghello one two; echo ghello-rc=$?-$((40+1))\r
wait -41 120
send zine -g /tests/zine/gmiss; echo gmiss-rc=$?-$((40+3))\r
wait -43 60
EOS
}
# gwin on the desktop: zdesk first (the mouse one screen pixel a count, no acceleration), gwin in the background
deskup() {
    cat <<'EOS'
send echo acceleration none > /etc/zdesk/mouse; echo speed 100 >> /etc/zdesk/mouse; echo mouse-set-$((40+2))\r
wait mouse-set-42 30
send termtest columns\r
wait q quits 30
shot columns
send q
send zdesk -v > /tmp/z.log 2>&1 &\r
send until grep -q 'zdesk: running' /tmp/z.log; do sleep 1; done; echo desk-up-$((40+2))\r
wait desk-up-42 90
EOS
}
desk() {
    deskup
    cat <<'EOS'
send zine -g /tests/zine/gwin &\r
wait gwin: open 120
send gcontest keys 20 a0 50 d0\r
wait gwin: raw d0 60
shot win
send free; ps; echo mem-open-$((40+2))\r
wait mem-open-42 30
send gcontest mouse -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 100,100,0 40,100,0 0,0,1 0,0,0\r
wait gwin: button e8 60
send gcontest keys 21 a1\r
wait gwin: newsize 60
shot sized
send gcontest mouse -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 45,90,0 0,0,1 0,0,0\r
wait gwin: close 60
send while ps | grep -q guest; do sleep 1; done; echo gwin-gone-$((40+2))\r
wait gwin-gone-42 60
shot closed
send free; ps; echo mem-end-$((40+2))\r
wait mem-end-42 30
EOS
}

# the mouse to the screen's X, Y (one count a pixel across, two a line down: the desk's setting above), then RECORDS
# (default a click); the pointer's place is kept (PX, PY) so each move is short: a typed line over the shell's width
# is slow to echo
PX=-1 PY=-1
at() { local r="" x y
       if [ "$PX" -lt 0 ]; then r="-128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 "; PX=0 PY=0; fi
       x=$(( $1 - PX )) y=$(( ($2 - PY) * 2 ))
       while [ "$x" -ne 0 ] || [ "$y" -ne 0 ]; do
           local dx=$(( x > 120 ? 120 : x < -120 ? -120 : x )) dy=$(( y > 120 ? 120 : y < -120 ? -120 : y ))
           r="$r$dx,$dy,0 "; x=$((x - dx)); y=$((y - dy)); done
       PX=$1 PY=$2
       local recs="${3:-0,0,1 0,0,0}" e
       for e in $recs; do PX=$((PX + ${e%%,*})); e=${e#*,}; PY=$((PY + ${e%%,*} / 2)); done
       echo "send gcontest mouse $r$recs\\r"; }
key() { echo "send gcontest keys $*\\r"; }
# zdesk's log (zdesk -v, /tmp/z.log) has PATTERN at least N times, or more than when zb counted (zm): then the marker
# zw-(40 + M) on the serial line (small scripts typed once by zwsetup: a long line typed each time is slow)
zwsetup() {
    cat <<'EOS'
send echo 'n=0; until [ $(grep -c "$1" /tmp/z.log) -ge $2 ]; do sleep 1; n=$((n+1)); [ $n -gt 30 ] && break; done; echo zw-$3' > /tmp/zw\r
send echo 'grep -c "$1" /tmp/z.log > /tmp/zbn; echo zw-$2' > /tmp/zb; echo zws-$((40+1))\r
wait zws-41 30
EOS
}
zw() { echo "send sh /tmp/zw '$1' $2 $((40 + $3))\\r"; echo "wait zw-$((40 + $3)) 60"; }
zb() { echo "send sh /tmp/zb '$1' $((40 + $2))\\r"; echo "wait zw-$((40 + $2)) 30"; }
zm() { echo "send sh /tmp/zw '$1' \$((\$(cat /tmp/zbn)+1)) $((40 + $2))\\r"; echo "wait zw-$((40 + $2)) 60"; }
# ggad (13.8): GadTools' kinds, menus in zdesk's bar, EasyRequest, the drag and the depth gadget; ggad's window at
# 40,30 (480 x 150, its gadgets at the window's coordinates + 40,30 on the screen)
ggad() {
    zwsetup
    cat <<'EOS'
send zine -g /tests/zine/ggad test COUNT 3 QUIET &\r
wait ggad: open 120
send free; ps; echo mem-ggad-$((40+7))\r
wait mem-ggad-47 30
EOS
    at 90 53;   echo 'wait ggad: up 1 0 30'
    at 203 52;  echo 'wait ggad: up 2 1 30'
    at 340 53;  echo 'wait ggad: up 3 1 30'
    at 465 53;  echo 'wait ggad: up 13 0 30'
    at 140 77;  key 20 a0 35 b5 33 b3 44 c4; echo 'wait ggad: string 30'
    at 370 77;  key 04 84 02 82 44 c4; echo 'wait ggad: integer 30'
    at 108 108; echo 'wait ggad: down 7 1 30'
    at 260 105; echo 'wait ggad: up 9 2 30'
    at 360 118; echo 'wait ggad: up 6 2 30'
    at 274 140; echo 'wait ggad: up 10 1 30'
    at 270 160; echo 'wait ggad: up 11 6 30'
    at 205 160 "0,0,1 15,0,1 15,0,1 0,0,0"; echo 'wait ggad: up 11 [7-9] 30'
    echo 'shot gadgets'
    # the menus from the keyboard: Amiga+Space (the Zenix menu), Right (Project), Down Down (Sub, past the bar),
    # Right (into its sub-items), Down (Beta), Return; each step after zdesk said it (its log)
    key 66 40 c0 e6; zw '^zdesk: menu drawn' 1 10
    key 4e ce; zw '^zdesk: menu drawn' 2 11
    key 4d cd 4d cd; zw 'sub-menu drawn' 1 12
    key 4e ce 4d cd; zw 'sub highlight 1' 1 13
    echo 'shot menusub'
    key 44 c4; echo 'wait ggad: menu 0 3 1 30'
    key 66 40 c0 e6; zw '^zdesk: menu drawn' 3 14
    key 4e ce 4e ce; zw '^zdesk: menu drawn' 5 15
    key 44 c4; echo 'wait ggad: checks 1 1 0 30'
    key 66 40 c0 e6; zw '^zdesk: menu drawn' 6 16
    key 4e ce 4e ce; zw '^zdesk: menu drawn' 8 17
    echo 'shot menucheck'
    key 4d cd 4d cd 44 c4; echo 'wait ggad: checks 1 0 1 30'
    key 67 18 98 e7; echo 'wait ggad: menu 0 0 31 30'
    zb 'code 0 arg 4 at' 18
    key 67 13 93 e7; echo 'wait ggad: asking 30'; zm 'code 0 arg 4 at' 19
    echo 'shot request'
    key 66 34 b4 e6; echo 'wait ggad: req 1 30'
    at 240 35 "0,0,1 0,0,1 0,0,1 0,0,1 20,0,1 20,0,1 0,40,1 0,0,0"; echo 'wait ggad: change 80 50 30'
    cat <<'EOS'
send zine -g /tests/zine/gwin &\r
wait gwin: open 120
EOS
    at 554 55; echo 'wait ggad: change 30'
    echo 'shot front'
    at 554 55; echo 'wait ggad: change 30'
    echo 'shot back'
    key 67 10 90 e7; echo 'wait ggad: end 30'
}

run() {    # $1 the part, $2 the config, $3 the script, $4 FS-UAE's settings
    local o=$OUT/$1
    mkdir -p "$o"
    { echo 'wait zenix:/# 240'; cat "$3"; echo 'send echo zguest-end-$((40+2))\r'; echo 'wait zguest-end-42 30'; echo 'shot end'; } > "$o/script.txt"   # (a shot line: the run lasts as long as its script)
    ZENIX_BUILD="$B" ZENIX_FSUAE_SET="$4" python3 tools/fsuae_conf.py "$2" "$o/run.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=600 timeout -k 20 900 python3 tools/shot.py "$o/run.fs-uae" "$o/script.txt" "$o/d" >"$o/shot.out" 2>&1
    L=$o/serial.txt
    tr -d '\r' < "$o/d.serial.log" > "$L" 2>/dev/null
    has '^zguest-end-42' || { echo "FAIL $1: the run did not reach its end (see $o/d.serial.log)"; pass=0; }
}

hello_checks() {    # $1 the part
    has '^hello$'; check "$1: zine -g ghello: \"hello\" from the guest (PutStr)" $?
    has '^ghello: printf 12345 string$'; check "$1: VPrintf with a long and a string (RawDoFmt, shared with take-over)" $?
    has '^ghello: child runs$' && has '^ghello: signalled$'
    check "$1: a second process (CreateNewProc) runs and signals the first (the user-mode task switch)" $?
    has '^ghello: file ok$'; check "$1: a file written and read back on T: (a real Zenix file through the assigns)" $?
    has '^ghello: progdir ok$'; check "$1: PROGDIR: found (Lock)" $?
    has '^ghello: mem and delay ok$'; check "$1: AvailMem and Delay" $?
    has '^ghello: supervisor ok$'; check "$1: Supervisor() with movec VBR and rte (K2: privileged instructions to the guest)" $?
    has '^ghello-rc=0-41'; check "$1: ghello ends with status 0" $?
    has 'zine: gmiss called intuition.library OpenScreen (offset -198), which guest mode does not have yet' && has '^gmiss-rc=3-43'
    check "$1: a missing call stops the guest with the line naming it (status 3)" $?
}

gwin_checks() {    # $1 the part
    has 'gwin: open 300 110 11$'; check "$1: gwin's window 300 x 110 with BorderTop 11 (WBorTop + the font + 1)" $?
    has 'gwin: key a$'; check "$1: a key as IDCMP_VANILLAKEY" $?
    has 'gwin: raw a0$' && has 'gwin: raw 50$' && has 'gwin: raw d0$'
    check "$1: key-ups and F1 as IDCMP_RAWKEY (a0, 50, d0)" $?
    has 'gwin: button 68 100 60$' && has 'gwin: button e8 100 60$'
    check "$1: a click inside as IDCMP_MOUSEBUTTONS (SELECTDOWN, SELECTUP at the window's 100, 60)" $?
    has 'gwin: key s$' && has 'gwin: newsize 340 130$'
    check "$1: SizeWindow through zdesk comes back as IDCMP_NEWSIZE (340 x 130)" $?
    has 'gwin: close$'; check "$1: a click on the close gadget gives IDCMP_CLOSEWINDOW" $?
}

ggad_checks() {    # $1 the part
    has 'ggad: utility ok$'; check "$1: utility.library (SDivMod32, Amiga2Date, GetTagData)" $?
    has 'ggad: math ok$'; check "$1: mathffp, mathtrans, mathieeedoubbas, mathieeedoubtrans" $?
    has 'ggad: dos ok 3 files, 2 match$'; check "$1: dos: ReadArgs, CreateDir, ExNext, a pattern, a local variable" $?
    has 'ggad: timer ok$'; check "$1: timer.device: a half-second TR_ADDREQUEST, GetSysTime, CmpTime" $?
    has 'ggad: open 40 30 11$'; check "$1: ggad's window at 40,30 with its gadgets" $?
    has 'ggad: up 1 0$'; check "$1: BUTTON_KIND: GADGETUP" $?
    has 'ggad: up 2 1$'; check "$1: CHECKBOX_KIND: checked (code 1)" $?
    has 'ggad: up 3 1$'; check "$1: CYCLE_KIND: the next choice (code 1)" $?
    has 'ggad: up 13 0$'; check "$1: an Intuition boolean gadget (RELVERIFY)" $?
    has 'ggad: up 4 0$' && has 'ggad: string abc$'; check "$1: STRING_KIND: typed, Return, its text" $?
    has 'ggad: integer 42$'; check "$1: INTEGER_KIND: typed, Return, its number" $?
    has 'ggad: down 7 1$'; check "$1: MX_KIND: GADGETDOWN with the second choice" $?
    has 'ggad: up 9 2$'; check "$1: PALETTE_KIND: colour 2" $?
    has 'ggad: up 6 2$'; check "$1: LISTVIEW_KIND: the third row (ordinal 2)" $?
    has 'ggad: up 10 1$'; check "$1: SCROLLER_KIND: its arrow, top 1" $?
    has 'ggad: up 11 6$'; check "$1: SLIDER_KIND: a click on the track, level 6" $?
    has 'ggad: move 11 [7-9]' && has 'ggad: up 11 [7-9]'; check "$1: SLIDER_KIND: the knob dragged (MOUSEMOVE, GADGETUP)" $?
    has 'ggad: menu 0 3 1$'; check "$1: a sub-item picked in zdesk's bar from the keyboard (FULLMENUNUM 0 3 1)" $?
    has 'ggad: checks 1 1 0$' && has 'ggad: checks 1 0 1$'
    check "$1: check marks: a toggle set, a mutually exclusive pair switched" $?
    has 'ggad: menu 0 0 31$'; check "$1: Right Amiga+O: the item's shortcut" $?
    has 'ggad: req 1$'; check "$1: EasyRequest from a menu shortcut, answered (Left Amiga+V: 1)" $?
    has 'ggad: ticks$'; check "$1: INTUITICKS" $?
    has 'ggad: change 80 50$'; check "$1: dragged by its title bar (CHANGEWINDOW, the new place)" $?
    has 'ggad: end$'; check "$1: Right Amiga+Q: Quit, ggad ends" $?
}

for p in $PARTS; do
    case $p in
    a)
        { hello; desk; } > "$OUT/a.txt"
        run a fsuae/a1200-020-fast.fs-uae "$OUT/a.txt" "${ZGUEST_SET-}"
        hello_checks a
        gwin_checks a
        for s in columns win sized closed; do
            [ -f "$OUT/a/d-$s.png" ] || { echo "FAIL a: no screenshot $s"; pass=0; }
        done
        python3 tools/colour-test.py columns "$OUT/a/d-columns.png" > "$OUT/geom"; rc=$?
        check "a: the screen's geometry ($(head -1 "$OUT/geom"))" $rc
        px() { s=$1; shift; python3 tools/dpy-test.py px "$OUT/a/d-$s.png" "$OUT/geom" "$@"; }
        # gwin at 40,40 on the screen, 300 x 110, borders 4/11/4/10: the title bar in FILLPEN (the look's nearest to
        # the Workbench's blue), the inside in BACKGROUNDPEN, the boxes in pens 3 and 2, the desktop around it
        px win 300,45,47B 240,120,BBC 102,86,223 194,86,EEE 400,200,344 280,75,BBC
        check "a: the window on the desktop: its Amiga title bar, the inside, the two boxes, the desktop beside it" $?
        px sized 360,45,47B 330,140,BBC 337,100,BBC 200,145,BBC 102,86,223 194,86,EEE
        check "a: made bigger (340 x 130): the title bar and the inside reach the new edges, the old borders gone, the drawing kept" $?
        px closed 240,120,344 102,86,344
        check "a: closed: the desktop where it was" $?
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -6
        ;;
    b)
        { deskup; ggad; } > "$OUT/b.txt"
        run b fsuae/a1200-020-fast.fs-uae "$OUT/b.txt" "${ZGUEST_SET-}"
        ggad_checks b
        for s in gadgets menusub menucheck request front back; do
            [ -f "$OUT/b/d-$s.png" ] || { echo "FAIL b: no screenshot $s"; pass=0; }
        done
        python3 tools/colour-test.py columns "$OUT/b/d-columns.png" > "$OUT/geomb"
        pxb() { s=$1; shift; python3 tools/dpy-test.py px "$OUT/b/d-$s.png" "$OUT/geomb" "$@"; }
        # the depth gadget: ggad (at 80,50 after its drag) in front of gwin, its palette's white over gwin's inside;
        # then behind it again
        pxb front 300,120,EEE && pxb back 300,120,BBC
        check "b: the depth gadget: in front of gwin, then behind it (the focus kept)" $?
        # the sub-menu open beside Project's Sub with Beta highlighted; Options with the check marks of Toggle and Mode A
        pxb menusub 200,57,47B && pxb menucheck 136,29,112 136,19,FFF
        check "b: zdesk's bar: a sub-menu open with its item highlighted, the check marks drawn" $?
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -6
        ;;
    m)
        { hello; desk; ggad; cat <<'EOS'
send zine -g /tests/zine/gpoke; echo gpoke-rc=$?-$((40+4))\r
wait -44 60
send zine -g /tests/zine/gpeek; echo gpeek-rc=$?-$((40+5))\r
wait -45 60
EOS
        } > "$OUT/m.txt"
        run m fsuae/matrix/a1200-040.fs-uae "$OUT/m.txt" "uae_fpu_model=68040"
        has 'mmu: memory protection on'; check "m: memory protection on (68040)" $?
        hello_checks m
        gwin_checks m
        ggad_checks m
        has '^gpoke-rc=139-44' && has 'zine: gpoke ended by a fault'
        check "m: a guest that writes the custom chips ends (139) with zine's hint" $?
        has '^gpeek-rc=139-45' && has 'zine: gpeek ended by a fault'
        check "m: a guest that reads memory not its own ends (139)" $?
        ;;
    c)
        { deskup; cat tools/tests/zine-guest-c.txt; } > "$OUT/c.txt"
        run c fsuae/a1200-020-fast.fs-uae "$OUT/c.txt" "${ZGUEST_SET-}"
        grep -a 'zine:\|vclock\|lister\|calci' "$L" | head -40
        ;;
    f)
        cat > "$OUT/f.txt" <<'EOS'
send zine -g /tests/zine/gfpu 3 & zine -g /tests/zine/gfpu 7; wait; echo gfpu-done-$((40+2))\r
wait gfpu-done-42 120
send ZINE_GDEBUG=1 zine -g /tests/zine/ggad checks COUNT 3 QUIET; echo ggad-rc=$?-$((40+3))\r
wait -43 120
EOS
        run f fsuae/zine/a1200-060fpu.fs-uae "$OUT/f.txt" ""
        has '^gfpu: 3 ok$' && has '^gfpu: 7 ok$'
        check "f: two guests keep their own FP registers across each other's switches (K3, 68060)" $?
        has 'the math libraries on the FPU' && has 'ggad: math ok' && has 'ggad: utility ok' &&
            has 'ggad: dos ok' && has 'ggad: timer ok' && has 'ggad-rc=0-43'
        check "f: the math libraries on the 68060's FPU (bfpu.S's wraps), utility, timer.device" $?
        ;;
    esac
done
mkdir -p "${ZD57_SHOTS:-/dev/null/x}" 2>/dev/null && cp "$OUT"/*/d-*.png "$ZD57_SHOTS/" 2>/dev/null
[ $pass = 1 ] && echo "zine-guest-test: all passed" || { echo "zine-guest-test: FAILED (see $OUT)"; exit 1; }
