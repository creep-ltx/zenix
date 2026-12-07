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
#  m  the matrix A1200 with a 68040 and memory protection on: ghello and gwin as in a; gpoke (writes COLOR00) and
#     gpeek (reads the kernel's low memory) end with status 139 and zine's hint
#  f  the 68060 with its FPU (memory protection on): two gfpu guests at once keep their own FP0 and FP7 across each
#     other's switches (K3)
# usage: tools/zine-guest-test.sh [a] [m] [f]   (default: all three). ZENIX_SERIAL, ZENIX_OUT as the other tests.
cd "$(dirname "$0")/.." || exit 1
PARTS="${*:-a m f}"
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zguest-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zguest.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
trap 'rm -rf "$B"' EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
has() { grep -aq -- "$1" "$L"; }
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
desk() {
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
    has 'zine: gmiss called intuition.library DrawImage (offset -114), which guest mode does not have yet' && has '^gmiss-rc=3-43'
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
    m)
        { hello; desk; cat <<'EOS'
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
        has '^gpoke-rc=139-44' && has 'zine: gpoke ended by a fault'
        check "m: a guest that writes the custom chips ends (139) with zine's hint" $?
        has '^gpeek-rc=139-45' && has 'zine: gpeek ended by a fault'
        check "m: a guest that reads memory not its own ends (139)" $?
        ;;
    f)
        cat > "$OUT/f.txt" <<'EOS'
send zine -g /tests/zine/gfpu 3 & zine -g /tests/zine/gfpu 7; wait; echo gfpu-done-$((40+2))\r
wait gfpu-done-42 120
EOS
        run f fsuae/zine/a1200-060fpu.fs-uae "$OUT/f.txt" ""
        has '^gfpu: 3 ok$' && has '^gfpu: 7 ok$'
        check "f: two guests keep their own FP registers across each other's switches (K3, 68060)" $?
        ;;
    esac
done
mkdir -p "${ZD57_SHOTS:-/dev/null/x}" 2>/dev/null && cp "$OUT"/*/d-*.png "$ZD57_SHOTS/" 2>/dev/null
[ $pass = 1 ] && echo "zine-guest-test: all passed" || { echo "zine-guest-test: FAILED (see $OUT)"; exit 1; }
