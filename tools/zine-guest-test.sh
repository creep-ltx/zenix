#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ZINE's guest mode, steps 0 and (a) (DESIGN D57, docs/d57-zine-guest.md 12.8) in FS-UAE through the cage rig
# (tools/shot.py). Our own test programs (tools/tests/zine/g*.S) run as guests with `zine -g`, inside ordinary Zenix
# processes, while the desktop runs:
#  a  the stock A1200 with 4 MB fast RAM (68EC020, no MMU): ghello's lines (PutStr, VPrintf, a second process and the
#     task switch, a file on T:, PROGDIR:, AvailMem, Delay, Supervisor with movec and rte through K2); gmiss stops with
#     the line naming the missing call (status 3); gcalls's checks (22.7: some fifty of the further exec, dos, graphics
#     and intuition calls); gwin opens an Amiga window on the desktop (zdesk): its frame, text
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
#     COP1LCH) and gpeek (reads memory not its own, too much of it) end with status 139 and zine's hint
#  c  the stock A1200 with 4 MB fast (step (c), docs/d57-zine-guest.md 14.8): three Aminet programs fetched at test
#     time (tools/aminet-fetch.sh, a cache outside the repository; without it part c says SKIP): VClock from the shell
#     (its digits, the seconds moving on, its size gadget, its menu's Quit) and from the Workbench (zine -w: icon.library
#     on demand, its tool types), Lister on a long text, Calci (detaches; 12 + 3 =); ggfx's checks (GZZ, Area, a clip
#     region, the blits, icon, keys, GetVar, ExNext, Assign, locale, MoveWindow); true-size pictures
#  e  the stock A1200 with 4 MB fast (step (e), docs/d57-zine-guest.md 16.10): OpenMUI built from its own repository
#     at test time (tools/openmui-build.sh, a cache outside this one; without it part e says SKIP) and installed where
#     its package goes; gboopsi's checks (BOOPSI loaded on demand, its classes, iffparse, commodities' MatchIX) and its
#     gadgets clicked, dragged and typed into; OpenMUI's tutorial programs (HelloMUI's button pressed, its close
#     gadget; Notify, HGroup, VGroup closed by Esc), MUImem from Aminet (freeware), a user's muimaster.library chosen
#     first; true-size pictures
#  d  the stock A1200 with 4 MB fast (step (d), 15.12): zine install and uninstall (hostile archives refused, a stale
#     unpack folder removed), Lister from zdesk's Amiga menu with its ASL file requester, "Install" in the file view,
#     a program from the Amiga menu that stops shown in zdesk's notice, gasl's checks and requesters (the font
#     requester's pen, style and draw mode gadgets, the zoom gadget)
#  g  the stock A1200 with 4 MB fast (17.10, 18): the openmui package by zpkg -U, gmui's list, pages, strings, the
#     window's border scroller, iconify and the AppIcon's double-click, two MUI guests, the regions
#  h  the stock A1200 with 4 MB fast (17.10, 18): OpenMUI's preferences editor, ToDo (its ghosted row arrows) and
#     MUIMine (its mine field, a cell opened) from Aminet, gmui38's checks
#  f  the 68060 with its FPU (memory protection on): two gfpu guests at once keep their own FP0 and FP7 across each
#     other's switches (K3); ggad's start checks (the math libraries on the FPU, utility, timer.device)
#  k  the stock A1200 with 4 MB fast (19.6): console windows: gcon's CON: window (its text, the bounds report, a typed
#     line, raw keys, WaitForChar, Ctrl-C), a RAW: window with AUTO, a WAIT window that stays; a CLI guest started as
#     the desktop starts it (ZINE_CONSOLE=window): its Output() and Input() in one window;
#     gcdev's console.device and input.device in a window (22.9, 22.10)
#  s  the stock A1200 with 4 MB fast (20.9): custom screens: gscreen's two screens (8 colours hires, 32 colours
#     lores) as displayd's own screens with their palettes, the title bar, two overlapping windows, a click, the
#     depth gadget, a drag, the menu on the screen's bar, SetRGB32, LoadRGB4/LoadRGB32, ScreenToFront, Left Amiga+N,
#     CloseScreen refused then done, an EasyRequest on the screen; the fallback (ZINE_SCREEN=window); Mandel from
#     Aminet (public domain) on its own 32-colour screen; true-size pictures checked by pixels
#  j  the stock A1200 with 4 MB fast (21): double buffering (gdbuf: pictures during its run each one whole frame, 50
#     frames a second with the messages and with WaitTOF), gsmore (the pointer, ASL on the screen, fonts, pens, widths,
#     two screens in turn)
#  i  the stock A1200 with 4 MB fast (26): an archive's installer script run by InstallerLG (tools/installerlg-build.sh; without
#     it SKIP) in the text console: what it puts in place, the user's own files kept, a delete outside refused, the assign of
#     its startup entry seen by a program, a second install over the first, uninstall; zine assign
#  p, q  music players (22): the comment at play()
#  x  the stock A1200 with 4 MB fast (22.5): gexe: Execute and SystemTagList (a program of its own with its arguments,
#     output and folder, LhA's x, Delete, a script, SYS_Asynch), DisplayAlert answered from the keyboard
#  n  the network (25): gsock, an AmiTCP program's calls on bsdsocket.library against nettest's servers on the loopback, on the
#     stock A1200 with 4 MB fast and on a 68030 with memory protection; Ctrl-C ends a recv that waits
# usage: tools/zine-guest-test.sh [a] [b] [c] [d] [e] [g] [h] [m] [f] [k] [s] [j] [p] [q] [x] [n] [i]   (default: all). ZENIX_SERIAL, ZENIX_OUT as the other tests.
cd "$(dirname "$0")/.." || exit 1
export ZSIGN_TEST_DIR=${ZSIGN_TEST_DIR:-$PWD/build/sign-test}   # one TEST key for every build this test makes (the Makefile's default is each build's own)
PARTS="${*:-a b c d e g h m f k s j p q x n i}"
for p in $PARTS; do                     # (an unknown part would run nothing and pass)
    case " a b c d e g h m f k s j p q x n i " in *" $p "*) ;; *) echo "zine-guest-test: no part '$p' (wb is tools/zine-wb-test.sh)"; exit 2 ;; esac
done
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
case " $PARTS " in *" c "*|*" m "*|*" d "*)
    aminet util/time/vclock-1.9a.lha 388ce4f24d6fe87f8b756ff5940ab2981f87aae5b654cdfc1c985cdf9d828f5e vclock || NOAMINET=1
    aminet text/show/Lister.lha d6cf5deb65de04f093d1df0ed0505869827a15d04acb838e6770ea82b3b0d4a0 lister || NOAMINET=1
    aminet misc/math/Calci.lha 23b20ea6cad5a553ce57e3c4a445e33756a7c0f609a2928603537d1b202eaacf calci || NOAMINET=1
    if [ -n "${NOAMINET-}" ]; then PARTS=${PARTS/c/}; PARTS=${PARTS/d/}; fi ;;
esac
# part d (15.12): the archives themselves on the test disk's /tests/aminet/arc (zine install unpacks them there), and
# hostile ones packed here by tools/mkarc.py's writer (a name that would run a command, an LZX archive)
# part e (16): OpenMUI built from its own repository into a cache outside this one (tools/openmui-build.sh), its
# library, class files and examples on the test disk's /tests/aminet/openmui
case " $PARTS " in *" s "*)
    # Mandel (20.9): "This program is hereby placed into the public domain." (its readme)
    aminet gfx/fract/mandel.lha a3999237532df0394c7d1dcd8d8b459390d72f76c04f8c2b2cdc3be70f9a995b mandel || NOMANDEL=1 ;;
esac
case " $PARTS " in *" e "*|*" m "*)
    tools/openmui-build.sh "$B/zinetests/aminet/openmui" || { echo "SKIP e: OpenMUI could not be built"; PARTS=${PARTS/e/}; NOMUI=1; }
    # MUImem 1.1 (Roland Fulde): "MUImem is Freeware" (its readme; docs/d57-zine-guest.md 16.13)
    aminet util/wb/MUImem.lha d453d47e7030db3c9289da08c15982135a465d6d05ab9eced6d212949db874dc muimem || { PARTS=${PARTS/e/}; NOMUI=1; } ;;
esac
# parts g and h (17.10): OpenMUI's examples and programs (as part e), our gmui built against its headers, the Aminet MUI
# programs (ToDo: public domain; MUIMine: freeware, redistributable unmodified; docs/d57-zine-guest.md 17.9)
case " $PARTS " in *" g "*|*" h "*|*" m "*)
    { tools/openmui-build.sh "$B/zinetests/aminet/openmui" &&
        tools/openmui-build.sh --prog tools/tests/zine/gmui.c "$B/zinetests/aminet/gmui/gmui"; } ||
        { echo "SKIP g h: OpenMUI could not be built"; PARTS=${PARTS/g/}; PARTS=${PARTS/h/}; NOGMUI=1; } ;;
esac
case " $PARTS " in *" h "*)
    aminet util/misc/ToDo.lha c5133384ca7fde5be8f0465a9163fa9b6fb1c307358b7fb7f665a7368b33f697 todo &&
        aminet game/think/MUIMine.lha 7a1d488fefd1316a86a0e84cfc704474f153df2ee623477e3de0f83737d6990e muimine &&
        cp -r "$B/zinetests/aminet/muimine/MUIMineInstall/images" "$B/zinetests/aminet/muimine/MUIMineInstall/progfiles/" &&
        for i in MineFieldImage.MWB:def_MineFieldImage FaceButtonImage.MWB:def_FaceButtonImage DigitsImage.7seg.MWB:def_DigitsImage; do
            cp "$B/zinetests/aminet/muimine/MUIMineInstall/progfiles/images/${i%%:*}" \
                "$B/zinetests/aminet/muimine/MUIMineInstall/progfiles/images/${i#*:}" || exit 1   # (its Install.readme's step 5)
        done ||
        { PARTS=${PARTS/h/}; } ;;
esac
case " $PARTS " in *" d "*|*" m "*)
    AC=${ZENIX_AMINET_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/zenix-aminet}
    mkdir -p "$B/zinetests/aminet/arc" &&
        cp "$AC/vclock-1.9a.lha" "$AC/Lister.lha" "$AC/Calci.lha" "$B/zinetests/aminet/arc/" &&
        python3 -I tools/zine-arcs.py "$B/zinetests/aminet/arc" || { echo "FAIL d: the archives could not be put on the disk"; exit 1; }
    # HippoPlayer as its user installs it (22): its update, the first release and the requester library
    aminet mus/play/hippoplayerupdate.lha 6868376ad7eefa40461d822f70e7d9efce882ecc276b59ee1f3ad2ecc6b4ba48 hippo &&
        aminet mus/play/hippoplayer.lha 837913afd07a68168ee8f6451896268e762cc3542fb28b7e041e70841f53b387 hippo &&
        aminet util/libs/ReqToolsUsr.lha 0a70c72f709a6d6487f45d8a937b69ac7030b560dc34f76a9a365683058f86e3 hippo &&
        cp "$AC/hippoplayerupdate.lha" "$AC/hippoplayer.lha" "$AC/ReqToolsUsr.lha" "$B/zinetests/aminet/arc/" || NOHIPPO=1
    rm -rf "$B/zinetests/aminet/hippo" ;;      # (only the archives are used)
esac
# part g (17.2): the package openmui as zpkg -U takes it (a package bundle of this build's pkg/openmui, signed with the
# TEST key, which a test build trusts), on the test disk's /tests/aminet/pkg
case " $PARTS " in *" g "*)
    tools/seed-make.sh -s BUILD="$B" "$B/pkg/list" >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; tail -15 "$OUT/build.log"; exit 1; }
    grep -qw openmui "$B/pkg/list" || { echo "FAIL g: the build's packages have no openmui ($(grep -a 'openmui' "$OUT/build.log"))"; exit 1; }
    mkdir -p "$B/zinetests/aminet/pkg" && python3 tools/zsign.py testkey >/dev/null &&
        python3 tools/mkzup.py bundle "$B/zinetests/aminet/pkg/openmui.zup" --no-kernel "$B/pkg" openmui >/dev/null &&
        python3 tools/zsign.py sign --key "$ZSIGN_TEST_DIR/zenix-test.key" "$B/zinetests/aminet/pkg/openmui.zup" >/dev/null ||
        { echo "FAIL g: the openmui package bundle"; exit 1; } ;;
esac
case " $PARTS " in *" i "*)
    tools/installerlg-build.sh "$B/zinetests/aminet/installerlg" && mkdir -p "$B/zinetests/aminet/arc" &&
        cp tools/tests/zine/set.sh "$B/zinetests/aminet/set.sh" &&
        python3 -I tools/zine-arcs.py "$B/zinetests/aminet/arc" || { echo "SKIP i: InstallerLG could not be built"; PARTS=${PARTS/ i/}; } ;;
esac
case " $PARTS " in *" x "*) mkdir -p "$B/zinetests" && cp tools/tests/archives/amiga-1.lha "$B/zinetests/gexe.lha" ;; esac
# (part d installs HippoPlayer twice: 1.4 MB free on the usual 20 MB test disk is too little)
{ tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" && rm -f "$B/zenix.hdf" &&
    tools/seed-make.sh -s BUILD="$B" DIWV=0x38 ROOTHD_SIZE=28M "$B/zenix.hdf"; } >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }

# the shell's lines that run ghello and gmiss, and the protection probes (part m)
hello() {
    cat <<'EOS'
send zine -g /tests/zine/ghello one two; echo ghello-rc=$?-$((40+1))\r
wait -41 120
send sh /tests/zine/zargu; echo zu-$((40+7))\r
wait zu-47 60
send zine -g /tests/zine/gmiss; echo gmiss-rc=$?-$((40+3))\r
wait -43 60
send zine -g /tests/zine/glof; echo glof-rc=$?-$((40+6))\r
wait -46 60
send zine -w /tests/zine/gneed; echo gneed-rc=$?-$((40+4))\r
wait -44 60
send sh /tests/zine/gprojicon; echo gproj-$((40+54))\r
wait -94 60
send zine -w /tests/zine/gfall; echo gfall-rc=$?-$((40+51))\r
wait -91 60
send zine -w /tests/zine/gdet; echo gdet-rc=$?-$((40+52))\r
wait -92 60
send until [ -s /tests/zine/gdet.txt ]; do sleep 1; done; cat /tests/zine/gdet.txt; echo gdet-$((40+53))\r
wait gdet-93 30
send mkdir -p /tests/zine/Libs /tests/zine/fonts; echo > /tests/zine/Libs/gcown.library; echo > /tests/zine/fonts/gcown.font; mkdir -p /tests/zine/gcbeside; echo > /tests/zine/gcbeside.font; echo own-$((40+8))\r
wait own-48 60
send cd /tests/zine; zine -g ./gcalls; echo gcalls-rc=$?-$((40+39)); cd /\r
wait -79 120
send zine -g /tests/zine/gcalls take; echo take-rc=$?-$((40+38))\r
wait -78 60
send zine -g /tests/zine/gcalls take blitter; echo takeb-rc=$?-$((40+138))\r
wait -178 60
send zine -g /tests/zine/gregs; echo gregs-rc=$?-$((40+139))\r
wait -179 60
send zine -g /tests/zine/gcalls patch; echo patch-rc=$?-$((40+37))\r
wait -77 60
send ZINE_GDEBUG=1 zine -g /tests/zine/gcalls view; echo view-rc=$?-$((40+36))\r
wait -76 60
send zine -g /tests/zine/gcalls new; echo new-rc=$?-$((40+35))\r
wait -75 60
EOS
}
# gwin on the desktop: zdesk first (the mouse one screen pixel a count, no acceleration), gwin in the background
deskup() {
    cat <<'EOS'
send echo acceleration none > /etc/zdesk/mouse; echo speed 100 >> /etc/zdesk/mouse; echo mouse-set-$((40+2))\r
wait mouse-set-42 30
send screenprefs -y console font zenix-8x8; echo pin""ned\r
wait pinned 30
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
wait gwin: raw D0 60
shot win
send free; ps; echo mem-open-$((40+2))\r
wait mem-open-42 30
send gcontest mouse -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 -128,-128,0 100,100,0 40,100,0 0,0,1 0,0,0\r
wait gwin: button E8 60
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
# text typed as raw keys (the kernel's default keymap, sv: the letters as USA's, ":" Shift+., "/" Shift+7, "-" the
# key right of .), Return at the end with -r
typed() { local s=$1 out="" c k i
    for ((i = 0; i < ${#s}; i++)); do
        c=${s:i:1}
        case $c in [a-z]) k=$(python3 -c "print('%02x' % {'q':16,'w':17,'e':18,'r':19,'t':20,'y':21,'u':22,'i':23,'o':24,'p':25,'a':32,'s':33,'d':34,'f':35,'g':36,'h':37,'j':38,'k':39,'l':40,'z':49,'x':50,'c':51,'v':52,'b':53,'n':54,'m':55}['$c'])")
                   out="$out $k $(printf %02x $((0x$k | 0x80)))";;
            [A-Z]) k=$(python3 -c "print('%02x' % {'q':16,'w':17,'e':18,'r':19,'t':20,'y':21,'u':22,'i':23,'o':24,'p':25,'a':32,'s':33,'d':34,'f':35,'g':36,'h':37,'j':38,'k':39,'l':40,'z':49,'x':50,'c':51,'v':52,'b':53,'n':54,'m':55}['${c,,}'])")
                   out="$out 60 $k $(printf %02x $((0x$k | 0x80))) e0";;
            :) out="$out 60 39 b9 e0";; /) out="$out 60 07 87 e0";; .) out="$out 39 b9";; -) out="$out 3a ba";;
            [1-9]) out="$out 0$c $(printf %02x $((0x0$c | 0x80)))";; 0) out="$out 0a 8a";;
        esac
    done
    [ "${2-}" = -r ] && out="$out 44 c4"
    echo "send gcontest keys$out\\r"; }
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
    at 465 53 "0,0,1 0,40,1 0,0,0"; echo 'wait ggad: let go 1 30'      # let go outside: SELECTUP
    at 465 53;  echo 'wait ggad: let go 2 30'      # GADGETDOWN only: SELECTUP when let go over it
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
    key 67 27 a7 e7; echo 'wait ggad: menunull 30'     # (the disabled item's)
    zb 'code 0 arg 4 at' 18
    key 67 13 93 e7; echo 'wait ggad: asking 30'; zm 'code 0 arg 4 at' 19
    echo 'shot request'
    key 66 34 b4 e6; echo 'wait ggad: req 1 30'
    # its own Requester, at 140,70 on the screen (23.28): its string field typed in, a key it does not use (x), a press on
    # the window's button beside it; the window dragged by 40,20 with it, then its button there
    key 13 93; echo 'wait ggad: activate 30'
    key 17 97 22 a2 44 c4; echo 'wait ggad: req text 30'
    key 32 b2; at 90 53
    echo 'shot requester'
    at 240 35 "0,0,1 0,0,1 0,0,1 0,0,1 20,0,1 20,0,1 0,40,1 0,0,0"; echo 'wait ggad: change 80 50 30'
    at 210 136; echo 'shot reqmoved'; echo 'wait ggad: reqclear 30'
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

# gblit show (23.21): a bar blitted into its window at 40,40, then a loop without a call until CIA-A's port has the button
gblit_show() {
    echo 'send zine -g /tests/zine/gblit show &\r'
    echo 'wait gblit: shown 60'
    echo 'send sleep 2; echo bs-$((40+34))\r'
    echo 'wait bs-74 30'
    echo 'shot gblit'
    at 150 100
    echo 'wait gblit: (no )?button 90'
    echo 'wait gblit: end 90'
}

# step (c) (14.8): small scripts typed once: zg NAME -g|-w PROGRAM ARGS (a guest with ZINE_GDEBUG, its lines and then
# "rc=STATUS" in /tmp/NAME.log), zf PATTERN FILE N MARK (FILE has PATTERN N times, then the marker zf-MARK)
cwsetup() {
    cat <<'EOS'
send echo 'n=$1; shift; ZINE_GDEBUG=1 zine "$@" > /tmp/$n.log 2>&1; echo rc=$? >> /tmp/$n.log' > /tmp/zg\r
send echo 'n=0; until [ $(grep -c "$1" $2) -ge $3 ]; do sleep 1; n=$((n+1)); [ $n -gt 60 ] && break; done; echo zf-$4' > /tmp/zf; echo zfs-$((40+1))\r
wait zfs-41 30
EOS
}
zf() { echo "send sh /tmp/zf '$1' $2 $3 $((40 + $4))\\r"; echo "wait zf-$((40 + $4)) 150"; }
aminet_c() {
    deskup
    zwsetup
    cwsetup
    zb 'event 32 ' 50                   # (zdesk's EV_WM_NEW: a window more than now)
    echo 'send term &\r'
    zm 'event 32 ' 51
    # VClock from the shell at 16,40 (its own options: 300 x 60 inside): the digits, the seconds moving on
    echo 'send sh /tmp/zg vc -g /tests/aminet/vclock/vClock/vClock -x 16 -y 40 -w 300 -h 60 &\r'
    zf 'window [0-9]* at' /tmp/vc.log 1 52
    zf 'post 4 ' /tmp/vc.log 1 53       # (its first IDCMP message: drawn by then)
    # (the seconds: two of Zenix's clock, which VClock reads through DateStamp, whatever the emulator's speed)
    echo 'send free; ps; echo mem-vc-$((40+7))\r'
    echo 'wait mem-vc-47 30'
    echo 'shot vclock1'
    echo 'send t=$(date +%s); until [ $(date +%s) -ge $((t+2)) ]; do sleep 1; done; echo vs-$((40+4))\r'
    echo 'wait vs-44 30'
    echo 'shot vclock2'
    # the size gadget dragged 80 across and 40 down: NEWSIZE, the digits drawn again bigger
    at 320 109 "0,0,1 40,0,1 40,80,1 0,0,0"
    zf 'event 5 ' /tmp/vc.log 2 54
    echo 'send sleep 2; echo vs-$((40+5))\r'
    echo 'wait vs-45 30'
    echo 'shot vclock3'
    key 67 10 90 e7                     # Right Amiga+Q: its menu's Quit
    zf '^rc=' /tmp/vc.log 1 55
    echo 'send cat /tmp/vc.log | grep -v "post\|event"; echo vc-done-$((40+6))\r'
    echo 'wait vc-done-46 30'
    # VClock as from the Workbench: its icon's tool types (X=0 Y=15 WIDTH=300 HEIGHT=47)
    echo 'send sh /tmp/zg vw -w /tests/aminet/vclock/vClock/vClock &\r'
    zf 'window [0-9]* at' /tmp/vw.log 1 56
    # Lister on a long text at 328,20 (300 x 200, its own options)
    echo 'send sh /tmp/zg ls -g /tests/aminet/lister/lister /tests/cmds.sh LEFT=328 TOP=24 WIDTH=300 HEIGHT=200 &\r'
    zf 'window [0-9]* at' /tmp/ls.log 1 57
    zf 'post 4 ' /tmp/ls.log 1 58
    # Calci: it detaches, the shell's prompt comes back; 12 + 3 = (Return) shown as typing 15 shows it
    echo 'send zine -g /tests/aminet/calci/Calci/Calci; echo calci-rc=$?-$((40+3))\r'
    echo 'wait -43 60'
    zm 'event 32 ' 59
    echo 'shot calc0'
    key 01 81 02 82 5e de 03 83 44 c4
    echo 'send sleep 2; echo cs-$((40+5))\r'
    echo 'wait cs-45 30'
    echo 'shot calc1'
    key 46 c6 01 81 05 85
    echo 'send sleep 2; echo cs-$((40+6))\r'
    echo 'wait cs-46 30'
    echo 'shot calc2'
    echo 'shot all'
    echo 'send free; ps; echo mem-all-$((40+8))\r'
    echo 'wait mem-all-48 30'
    at 333 29                           # Lister's close gadget
    zf '^rc=' /tmp/ls.log 1 60
    at 5 20                             # the Workbench VClock's close gadget
    zf '^rc=' /tmp/vw.log 1 61
    echo 'send grep -hv "post\|event" /tmp/ls.log /tmp/vw.log; echo ls-$(grep -c "^rc=0" /tmp/ls.log)-vw-$(grep -c "^rc=0" /tmp/vw.log)-lw-$((40+9))\r'
    echo 'wait -lw-49 30'
    ggfx_run
}
m_d() {    # part m: an install and gasl's checks under protection
    echo 'send zine install /tests/aminet/arc/Lister.lha; echo mi-rc=$?-$((40+18))\r'
    echo 'wait -58 120'
    echo 'send zine -g /tests/zine/gasl checks; echo mg-rc=$?-$((40+19))\r'
    echo 'wait -59 120'
}
m_e() {    # part m: gboopsi's checks and HelloMUI (OpenMUI) under protection, closed by its close gadget
    cwsetup
    echo 'send zine -g /tests/zine/gboopsi checks; echo mb-rc=$?-$((40+20))\r'
    echo 'wait -60 120'
    echo 'send mkdir -p /lib/zine/openmui; cp -r /tests/aminet/openmui/Libs /lib/zine/openmui/; echo om-$((40+21))\r'
    echo 'wait om-61 60'
    echo 'send sh /tmp/zg hz -g /tests/aminet/openmui/Examples/HelloMUI &\r'
    zf 'window [0-9]* shown' /tmp/hz.log 1 22
    PX=-1 PY=-1
    at 272 113; zf '^rc=' /tmp/hz.log 1 23
    echo 'send grep -v "post\|event" /tmp/hz.log; echo hz-$((40+24))\r'
    echo 'wait hz-64 30'
    # gmui (17.12 finding 5): its border scrollers and the class files loaded while it runs, under protection
    echo 'send sh /tmp/zg gm -g /tests/aminet/gmui/gmui &\r'
    zf 'window [0-9]* shown\|^rc=' /tmp/gm.log 1 25
    at 210 64; zf 'gmui: page 1\|^rc=' /tmp/gm.log 1 26
    at 295 48; zf '^rc=' /tmp/gm.log 1 27
    echo 'send grep -v post /tmp/gm.log | grep -v event; echo gm-$((40+28))\r'
    echo 'wait gm-68 30'
}
m_c() {    # part m: VClock (its GZZ window and Area fills under protection) and ggfx
    echo 'send sh /tmp/zg vc -g /tests/aminet/vclock/vClock/vClock -x 16 -y 40 -w 300 -h 60 &\r'
    zf 'post 4 ' /tmp/vc.log 1 52
    key 67 10 90 e7
    zf '^rc=' /tmp/vc.log 1 55
    echo 'send cat /tmp/vc.log | grep -v "post\|event"; echo vc-done-$((40+6))\r'
    echo 'wait vc-done-46 30'
    PX=-1 PY=-1
    ggfx_run
}
ggfx_run() {
    echo 'send sh /tmp/zg gx -g /tests/zine/ggfx &\r'
    zf 'ggfx: ready\|ggfx: no\|^rc=' /tmp/gx.log 1 62
    echo 'shot ggfx'
    at 341 65                           # its close gadget, after its MoveWindow to 336,60
    zf '^rc=' /tmp/gx.log 1 63
    echo 'send grep -v "post\|event" /tmp/gx.log; echo gx-$((40+10))\r'
    echo 'wait gx-50 30'
}

# an installer's script (26.6)
inst_i() {
    cat <<'EOS'
send A=/tests/aminet/arc/MyTool.lha; P=~/.zine/default; zine list; mkdir -p /tmp/keep $P/Work/Mine; echo k > /tmp/keep/f; echo m > $P/Work/Mine/f; echo one > $P/SYS/S/Kept.prefs; echo k-$((40+1))\r
wait k-41 30
send zine install $A; echo i1-rc=$?-$((40+2))\r
wait -42 60
send zine uninstall MyTool; mkdir -p /lib/zine/installer; cp /tests/aminet/installerlg/Installer /lib/zine/installer/; echo i2-$((40+3))\r
wait i2-43 60
send zine install $A; echo i3-rc=$?-$((40+4))\r
wait Proceed. / Abort 120
sleep 1
shot ask
send a\r
wait -44 60
send ls -a $P/Installed $P/Work; echo i4-$((40+5))\r
wait i4-45 30
send zine install $A; echo i5-rc=$?-$((40+6))\r
wait Proceed. / Abort 120
sleep 1
send 1\r
wait -46 60
send cat $P/Installed/MyTool; cat $P/SYS/S/user-startup; find $P/Work; ls /tmp/keep; tail -n 1 ~/.config/zdesk/amiga; echo i6-$((40+7))\r
wait i6-47 60
send mkdir "/tmp/two words"; echo 1 > "/tmp/two words/one.txt"; zine assign "Two Words:" /tmp; echo a0-rc=$?; zine assign Two: "/tmp/two words"; zine assign; echo a1-$((40+8))\r
wait a1-48 30
send zine install -t -s Install-Deutsch $A Again; echo i7-rc=$?-$((40+9)); ls /tmp/zine-0/seen*\r
wait Proceed. / Abort 120
sleep 1
send 1\r
wait -49 60
send zine assign two: none; zine assign Nowhere: /nowhere; echo a2-rc=$?; echo left[$(zine assign)]; zine install -s nope $A; echo a3-rc=$?-$((40+10))\r
wait -50 60
send zine install $A; echo i8-rc=$?-$((40+11))\r
wait Proceed. / Abort 120
sleep 1
send 1\r
wait -51 60
send grep -c . $P/Installed/MyTool; echo mine > $P/Work/Drawer/MyTool/Docs/mine.txt; zine uninstall MyTool; echo u1-rc=$?-$((40+12))\r
wait -52 60
send find $P/Work; ls $P/SYS/S $P/SYS/Libs $P/Installed; cat $P/SYS/S/Kept.prefs; grep -c MyTool ~/.config/zdesk/amiga; echo u2-$((40+13))\r
wait u2-53 60
send sh /tests/aminet/set.sh > /tmp/set.out 2>&1; echo s1-$((40+14))\r
wait s1-54 300
send cat /tmp/set.out; echo s2-$((40+15))\r
wait s2-55 60
EOS
}

# step (d) (15.12): zine install of the three archives, zdesk's Amiga menu, Lister from it with its ASL requester
install_d() {
    cat <<'EOS'
send zine install /tests/aminet/arc/vclock-1.9a.lha; echo i1-rc=$?-$((40+1))\r
wait -41 120
send zine install /tests/aminet/arc/Lister.lha; echo i2-rc=$?-$((40+2))\r
wait -42 120
send cat ~/.config/zdesk/amiga; ls ~/.zine/default/Work ~/.zine/default/Installed; echo i3-$((40+3))\r
wait i3-43 30
EOS
    deskup | sed 's/send zdesk -v/send ZINE_GDEBUG=1 zdesk -v/'
    zwsetup
    cwsetup
    cat <<'EOS'
send mkdir -p ~/.zine/default/Work/.inst-999/x; echo s > ~/.zine/default/Work/.inst-999/x/f; echo st-$((40+17))\r
wait st-57 30
send zine install /tests/aminet/arc/Calci.lha; echo i4-rc=$?-$((40+4))\r
wait -44 120
send ls -a ~/.zine/default/Work | grep -c inst; echo st-$((40+18))\r
wait st-58 30
send zine uninstall ../x; echo n1-rc=$?-$((40+5))\r
wait -45 30
send zine uninstall Nothing; echo n2-rc=$?-$((40+6))\r
wait -46 30
send mkdir ~/.zine/default/Work/Taken; zine install /tests/aminet/arc/Lister.lha Taken; echo n3-rc=$?-$((40+7))\r
wait -47 60
send zine install /tests/aminet/arc/evil.lha; echo n4-rc=$?-$((40+8))\r
wait -48 60
send zine install /tests/aminet/arc/Tool.lzx; echo i5-rc=$?-$((40+9))\r
wait -49 60
send zine install /tests/aminet/arc/badname.lha; echo n5-rc=$?-$((40+16))\r
wait -56 60
send cd ~/.zine/default/SYS; zine install /tests/aminet/arc/loose.lha; echo i7-rc=$?-$((60+1))\r
wait -61 60
send ls Libs/loose.library S/HippoPlayer.group S/Loose.prefs; echo i8-rc=$?-$((60+2))\r
wait -62 30
send zine install /tests/aminet/arc/deep.lha; echo i9-rc=$?-$((60+3))\r
wait -63 60
send grep Deep/ ~/.config/zdesk/amiga | cat; ls Libs/deep.library; echo i10-rc=$?-$((60+4))\r
wait -64 30
send zine uninstall loose; zine uninstall deep; ls Libs/loose.library Libs/deep.library S/HippoPlayer.group S/Loose.prefs; echo i11-$((60+5))\r
wait i11-65 60
EOS
    [ -n "${NOHIPPO-}" ] || cat <<'EOS'
send zine install /tests/aminet/arc/hippoplayerupdate.lha HippoPlayer; echo h1-rc=$?-$((60+6))\r
wait -66 180
send zine install /tests/aminet/arc/ReqToolsUsr.lha; echo h2-rc=$?-$((60+7))\r
wait -67 180
send zine install /tests/aminet/arc/hippoplayer.lha Hippo1; echo h3-rc=$?-$((60+8))\r
wait -68 240
send ls -l S/HippoPlayer.group Libs/reqtools.library Libs/playsid.library; echo h4-rc=$?-$((60+9))\r
wait -69 30
send grep HiP ~/.config/zdesk/amiga | cat; echo h5-$((60+10))\r
wait h5-70 30
send for i in HippoPlayer ReqTools Hippo1; do zine uninstall $i; done; ls Libs S; echo h6-$((60+11))\r
wait h6-71 120
EOS
    cat <<'EOS'
send zine list; cd /tmp; sh -c "$(grep "^x'" ~/.config/zdesk/amiga | sed 's/^.* = //')"; ls BAD; cd /; zine uninstall evil; echo i6-$((40+10))\r
wait i6-50 30
EOS
    zb 'event 32 ' 70
    # the Zenix menu from the keyboard: Amiga+Space, down to Amiga (the menu file's six programs, then Amiga), Right
    key 66 40 c0 e6; zw '^zdesk: menu drawn' 1 71
    key 4d cd 4d cd 4d cd 4d cd 4d cd 4d cd; zw 'highlight moved' 6 72
    key 4e ce; zw 'sub-menu drawn' 1 73
    echo 'shot amenu'
    # its second program: Lister, started as from the Workbench; with no file it opens its ASL file requester (the
    # guest's ZINE_GDEBUG, from zdesk's environment, says when a window's first picture was shown)
    key 4d cd; zw 'sub highlight 1' 1 74
    key 44 c4
    zw 'window [0-9]* shown' 1 75
    echo 'shot asl'
    # the file's name typed in the file gadget (active from the start), relative to the drawer Lister gave (SYS:,
    # the prefix's SYS folder: three folders up is Zenix's /), Return: Lister shows that file in its own window (a
    # small one: a long file takes Lister a while to read on a 68020)
    typed ///etc/motd
    echo 'send sleep 2; echo ty-$((40+7))\r'
    echo 'wait ty-47 30'
    echo 'shot asltyped'
    key 44 c4
    zw 'window [0-9]* shown' 2 77
    echo 'send sleep 3; echo ls-$((40+8))\r'
    echo 'wait ls-48 30'
    echo 'shot listed'
    echo 'send free; ps; echo mem-d-$((40+9))\r'
    echo 'wait mem-d-49 30'
    echo 'send zine uninstall Calci; cat ~/.config/zdesk/amiga; ls ~/.zine/default/Work; echo u1-rc=$?-$((40+11))\r'
    echo 'wait -51 60'
    echo 'send grep --color=never lister /tmp/z.log; echo zl-$((40+12))\r'
    echo 'wait zl-52 30'
    # "Install" in the file view (18): Return on an Amiga archive asks, y runs zine install in a terminal window (its
    # lines kept there until a key); Calci (uninstalled just before) is in the prefix again
    echo 'send files -v /tests/aminet/arc > /tmp/fv.log 2>&1 & echo $! > /tmp/fvpid; echo fv-$((40+20))\r'
    echo 'wait fv-60 30'
    zf 'files: row' /tmp/fv.log 1 97
    typed /Calci -r
    zf 'files: row [0-9]*\*: *Calci' /tmp/fv.log 1 98
    key 44 c4; zf 'say: Install Calci.lha for Amiga programs' /tmp/fv.log 1 99
    typed y
    echo 'send n=0; until ls ~/.zine/default/Work | grep -q Calci; do sleep 1; n=$((n+1)); [ $n -gt 60 ] && break; done; sleep 2; echo fi-$((40+21))\r'
    echo 'wait fi-61 90'
    echo 'shot fileinstall'
    key 44 c4
    echo 'send kill $(cat /tmp/fvpid); grep --color=never "start /bin/term" /tmp/fv.log; ls ~/.zine/default/Work; echo fi-$((40+22))\r'
    echo 'wait fi-62 30'
    # a program from the Amiga menu that stops (gmiss: a call guest mode lacks): its error in zdesk's notice (18),
    # closed by Return
    echo "send cp ~/.config/zdesk/amiga /tmp/amiga.bak; echo 'Stops = zine -g /tests/zine/gmiss' > ~/.config/zdesk/amiga; echo am-\$((40+14))\\r"
    echo 'wait am-54 30'
    zb '^zdesk: menu drawn' 80; key 66 40 c0 e6; zm '^zdesk: menu drawn' 81
    zb 'highlight moved' 82; key 4d cd 4d cd 4d cd 4d cd 4d cd 4d cd; zm 'highlight moved' 83
    zb 'sub-menu drawn' 84; key 4e ce; zm 'sub-menu drawn' 85
    key 44 c4; zw 'zdesk: notice Stops' 1 86
    echo 'send sleep 2; echo nt-$((40+15))\r'
    echo 'wait nt-55 30'
    echo 'shot notice'
    key 44 c4
    echo 'send sleep 2; cp /tmp/amiga.bak ~/.config/zdesk/amiga; grep -c notice /tmp/z.log; grep -c "gmiss called" /tmp/z.log; echo nt-$((40+16))\r'
    echo 'wait nt-56 30'
    gasl_run
}
# gasl (15.12): its checks, then each requester answered from the keyboard, its menus opened and closed
gasl_run() {
    echo 'send zine add /tests/fonts/ztest.font; echo add-rc=$?; echo gf-$((40+13))\r'
    echo 'wait gf-53 30'
    echo 'send sh /tmp/zg gs -g /tests/zine/gasl &\r'
    zf 'gasl: file-req' /tmp/gs.log 1 80
    zf 'window [0-9]* shown' /tmp/gs.log 2 81
    echo 'shot aslfile'
    typed ghello -r
    zf 'gasl: cancel-req' /tmp/gs.log 1 82
    zf 'window [0-9]* shown' /tmp/gs.log 3 83
    key 45 c5
    zf 'gasl: font-req' /tmp/gs.log 1 84
    zf 'window [0-9]* shown' /tmp/gs.log 4 85
    echo 'shot aslfont'
    key 44 c4
    zf 'gasl: mode-req' /tmp/gs.log 1 86
    zf 'window [0-9]* shown' /tmp/gs.log 5 87
    key 44 c4
    zf 'gasl: mode-req2' /tmp/gs.log 1 187
    zf 'window [0-9]* shown' /tmp/gs.log 6 188
    echo 'shot aslmode'
    key 44 c4
    zf 'gasl: mode-req3' /tmp/gs.log 1 189
    zf 'window [0-9]* shown' /tmp/gs.log 7 190
    at 200 60
    echo 'shot aslmode3'
    key 44 c4
    # the zoom gadget left of the depth gadget (gasl at 20,30, 400 x 110; its zoom box 200 x 40): there and back
    zf 'gasl: zoom-gadget' /tmp/gs.log 1 94
    at 385 35; zf 'gasl: zoomed' /tmp/gs.log 1 95
    echo 'send sleep 1; echo zg-$((40+19))\r'; echo 'wait zg-59 30'
    echo 'shot zoomed'
    at 185 35; zf 'gasl: unzoomed' /tmp/gs.log 1 96
    # the iconify gadget left of the zoom gadget
    zf 'gasl: iconify-gadget' /tmp/gs.log 1 140
    at 362 35; zf 'gasl: iconified' /tmp/gs.log 1 141
    zf 'gasl: menus' /tmp/gs.log 1 88
    echo 'shot gaslfont'
    zb '^zdesk: menu drawn' 89
    key 66 40 c0 e6; zm '^zdesk: menu drawn' 90
    zb '^zdesk: menu drawn' 91
    key 4e ce; zm '^zdesk: menu drawn' 92
    key 45 c5
    zf '^rc=' /tmp/gs.log 1 93
    echo 'send grep --color=never gasl: /tmp/gs.log; echo gs-$((40+14))\r'
    echo 'wait gs-54 30'
    echo 'send zine -g /tests/zine/gasl detach; echo dt-rc=$?-$((40+15))\r'
    echo 'wait -55 60'
    echo 'send zine -g /tests/zine/zovl; echo ov-rc=$?-$((40+17))\r'
    echo 'wait -57 120'
}

# step (e) (16.10): OpenMUI installed where its package will put it, gboopsi's checks and clicks, OpenMUI's tutorial
# programs as guests, a user's muimaster.library chosen first
mui_e() {
    deskup | sed 's/send zdesk -v/send ZINE_GDEBUG=1 zdesk -v/'
    zwsetup
    cwsetup
    echo 'send mkdir -p /lib/zine/openmui; cp -r /tests/aminet/openmui/Libs /lib/zine/openmui/; echo om-$((40+1))\r'
    echo 'wait om-41 60'
    # BOOPSI only when a program asks: ghello never loads it
    echo 'send sh /tmp/zg gh -g /tests/zine/ghello; grep -c boopsi /tmp/gh.log; grep -c "^rc=0" /tmp/gh.log; echo gh-$((40+2))\r'
    echo 'wait gh-42 120'
    # gboopsi at 40,30 (300 x 150): its button (20,60 60x14), its prop (120,20 16x80), its own gadget (160,60 30x20),
    # its string gadget (20,100 100x12)
    echo 'send sh /tmp/zg gb -g /tests/zine/gboopsi &\r'
    zf 'gboopsi: open\|gboopsi: no\|^rc=' /tmp/gb.log 1 3
    echo 'shot gboopsi'
    at 90 97;  zf 'gboopsi: up 1 ' /tmp/gb.log 1 4
    at 168 54 "0,0,1 0,10,1 0,10,1 0,10,1 0,10,1 0,0,0"; zf 'gboopsi: up 2 ' /tmp/gb.log 1 5
    at 215 100; zf 'gboopsi: up 3 ' /tmp/gb.log 1 6
    at 76 136; typed cd -r; zf 'gboopsi: string' /tmp/gb.log 1 7
    echo 'shot gboopsi2'
    # 17.7: its own active gadget (250,90 20x20) ends at a press on the button with GMR_REUSE, and the button gets the
    # press; Tab in it (GMR_NEXTACTIVE) activates the next gadget with GFLG_TABCYCLE (280,90), and from there back
    at 260 100; at 90 97; zf 'gboopsi: up 1 ' /tmp/gb.log 2 71
    at 260 100; key 42 c2; zf 'gboopsi: activated 6' /tmp/gb.log 1 72
    key 42 c2; zf 'gboopsi: activated 5' /tmp/gb.log 1 73
    at 45 35;  zf '^rc=' /tmp/gb.log 1 8
    echo 'send grep -v "post\|event" /tmp/gb.log; echo gb-$((40+9))\r'
    echo 'wait gb-49 30'
    # HelloMUI: its window centred (268,108, 104 x 39), the button held (pressed look), closed by its close gadget
    echo 'send sh /tmp/zg hz -g /tests/aminet/openmui/Examples/HelloMUI &\r'
    zf 'window [0-9]* shown' /tmp/hz.log 1 10
    echo 'send free; ps; echo mem-hz-$((40+11))\r'
    echo 'wait mem-hz-51 30'
    echo 'shot hz'
    at 315 128 "0,0,1"
    echo 'send sleep 2; echo hp-$((40+12))\r'
    echo 'wait hp-52 30'
    echo 'shot hzpress'
    at 315 128 "0,0,0"
    echo 'send sleep 2; echo hp-$((40+13))\r'
    echo 'wait hp-53 30'
    echo 'shot hzup'
    at 272 113; zf '^rc=' /tmp/hz.log 1 14
    echo 'send grep -v "post\|event" /tmp/hz.log; echo hz-$((40+15))\r'
    echo 'wait hz-55 30'
    # OpenMUI's other tutorial programs: each shown, then Esc (MUI's close request)
    local n=16 p
    for p in Notify HGroup VGroup; do
        echo "send sh /tmp/zg $p -g /tests/aminet/openmui/Examples/$p &\\r"
        zf 'window [0-9]* shown\|^rc=' /tmp/$p.log 1 $n
        echo "shot $p"
        key 45 c5; zf '^rc=' /tmp/$p.log 1 $((n + 1))
        echo "send grep -v \"post\\|event\" /tmp/$p.log; echo $p-\$((40+$((n + 2))))\\r"
        echo "wait $p-$((40 + n + 2)) 30"
        n=$((n + 3))
    done
    # MUImem (Aminet, freeware): its window shown, closed by Esc
    echo 'send sh /tmp/zg mm -g /tests/aminet/muimem/MUImem/MUImem &\r'
    zf 'window [0-9]* shown\|^rc=' /tmp/mm.log 1 25
    echo 'send sleep 3; echo mm-$((40+26))\r'
    echo 'wait mm-66 30'
    echo 'shot muimem'
    key 45 c5; zf '^rc=' /tmp/mm.log 1 27
    echo 'send grep -v "post\|event" /tmp/mm.log; echo mm-$((40+28))\r'
    echo 'wait mm-68 30'
    # a user's own muimaster.library in the prefix is found before OpenMUI's (gfakemui: version 1, its Open refuses)
    echo 'send cp /tests/zine/gfakemui /.zine/default/SYS/Libs/muimaster.library; sh /tmp/zg fk -g /tests/aminet/openmui/Examples/HelloMUI; rm /.zine/default/SYS/Libs/muimaster.library; grep --color=never loaded /tmp/fk.log; echo fk-$((40+30))\r'
    echo 'wait fk-70 120'
}

# part g (17.10): the package installed by zpkg, HelloMUI from it, gmui's pages, lists, border scrollers, strings,
# iconify; the regions; two MUI guests at once
mui_g() {
    deskup | sed 's/send zdesk -v/send ZINE_GDEBUG=1 zdesk -v/'
    zwsetup
    cwsetup
    # ZINE_GDEBUG=quiet: the guest's own lines without every event (a log that grows by each event makes every wait
    # on it slow at stock speed)
    echo "send echo 'n=\$1; shift; ZINE_GDEBUG=quiet zine \"\$@\" > /tmp/\$n.log 2>&1; echo rc=\$? >> /tmp/\$n.log' > /tmp/zq\\r"
    echo 'send zpkg -U /tests/aminet/pkg/openmui.zup; echo zu-rc=$?-$((40+1))\r'
    echo 'wait -41 300'
    echo 'send zpkg -Q openmui; ls /lib/zine/openmui/Libs/OpenMUI | wc -l; echo zq-$((40+2))\r'
    echo 'wait zq-42 60'
    echo 'send sh /tmp/zq hz -g /tests/aminet/openmui/Examples/HelloMUI &\r'
    zf 'window [0-9]* shown\|^rc=' /tmp/hz.log 1 3
    echo 'shot hzpkg'
    key 45 c5; zf '^rc=' /tmp/hz.log 1 4
    echo 'send grep -v "post\|event" /tmp/hz.log; echo hz-$((40+5))\r'
    echo 'wait hz-45 30'
    # gmui (17.3) at 40,30 (346 x 170), its objects where it says MUI put them ("gmui: box", the window's coordinates;
    # the true-size pictures stretch the lines a little, so places are taken from those lines, not from a picture):
    # Iconify (100,48) and Quit (295,50) on top, the register's tabs at y 64 (List 100, Virtual 210, Strings 310), the
    # list's lines from y 80 (8 a line), the strings at y 84 and 101, the bottom border scroller's right arrow 357,195. Free
    # memory before it, with it, and with HelloMUI beside it (two MUI guests, 17.4)
    echo 'send free; echo mem-g0-$((40+5))\r'
    echo 'wait mem-g0-45 30'
    echo 'send sh /tmp/zq gm -g /tests/aminet/gmui/gmui &\r'
    zf 'window [0-9]* shown\|^rc=' /tmp/gm.log 1 6
    echo 'send sleep 2; free; echo mem-g1-$((40+7))\r'
    echo 'wait mem-g1-47 30'
    echo 'shot gmui'
    echo 'send sh /tmp/zq h2 -g /tests/aminet/openmui/Examples/HelloMUI &\r'
    zf 'window [0-9]* shown\|^rc=' /tmp/h2.log 1 8
    echo 'send sleep 2; free; ps; echo mem-g2-$((40+9))\r'
    echo 'wait mem-g2-49 30'
    echo 'shot twomui'
    at 272 113; zf '^rc=' /tmp/h2.log 1 10       # (its close gadget, HelloMUI at 268,108 over gmui: Esc would go to
                                                 # whichever window has the focus)
    echo 'send cat /tmp/h2.log; echo h2-$((40+29))\r'
    echo 'wait h2-69 30'
    at 80 122; zf 'gmui: active' /tmp/gm.log 1 11
    key 4d cd 4d cd 4d cd; zf 'gmui: active' /tmp/gm.log 4 13      # (the cursor keys move the active line)
    echo 'shot gmuilist'
    at 210 64; zf 'gmui: page 1' /tmp/gm.log 1 14
    # the window's bottom border scroller's right arrow (gmui's "border bottom 326 160 16 10": 366..381 x 190..199 on
    # the screen) moves the virtual group (18: the arrows take their image's size, so they can be hit)
    at 374 195; zf 'gmui: virt left [1-9]' /tmp/gm.log 1 15
    echo 'shot gmuivirt'
    at 310 64; zf 'gmui: page 2' /tmp/gm.log 1 17
    echo 'shot gmuistr'
    at 200 84; typed abc -r; zf 'gmui: string1' /tmp/gm.log 1 18
    at 200 101; zf 'gmui: focus 2' /tmp/gm.log 1 19
    typed 1a2 -r; zf 'gmui: string2' /tmp/gm.log 1 20
    echo 'shot gmuityped'
    at 295 50; zf '^rc=' /tmp/gm.log 1 25
    echo 'send grep -v "post\|event" /tmp/gm.log; echo gm-$((40+26))\r'
    echo 'wait gm-66 30'
    # iconified by its button (a second gmui): the AppIcon window at the desktop's lower left (workbench.library, its
    # default icon from icon.library's GetDefDiskObject); a double-click on it brings the program back (18), then Quit
    echo 'send sh /tmp/zq g2 -g /tests/aminet/gmui/gmui &\r'
    zf 'window [0-9]* shown\|^rc=' /tmp/g2.log 1 27
    at 100 48; zf 'gmui: iconified 1' /tmp/g2.log 1 21
    zf 'window [0-9]* shown' /tmp/g2.log 2 22
    echo 'shot appicon'
    at 54 236 "0,0,1 0,0,0 0,0,1 0,0,0"; zf 'gmui: iconified 0' /tmp/g2.log 1 23
    zf 'window [0-9]* shown' /tmp/g2.log 3 24
    echo 'shot uniconified'
    at 295 50; zf '^rc=' /tmp/g2.log 1 28
    echo 'send cat /tmp/g2.log; echo g2-$((40+30))\r'
    echo 'wait g2-70 30'
}

# part h (17.10): OpenMUI's preferences editor and PSI, ToDo and MUIMine from Aminet, gmui38's checks of what MUI 3.8
# would open (iffparse's handlers, the clipboard read by a second guest, datatypes, rexxsyslib, pointerclass)
mui_h() {
    deskup | sed 's/send zdesk -v/send ZINE_GDEBUG=1 zdesk -v/'
    zwsetup
    cwsetup
    # ZINE_GDEBUG=quiet: the guest's own lines without every event (a log that grows by each event makes every wait
    # on it slow at stock speed)
    echo "send echo 'n=\$1; shift; ZINE_GDEBUG=quiet zine \"\$@\" > /tmp/\$n.log 2>&1; echo rc=\$? >> /tmp/\$n.log' > /tmp/zq\\r"
    echo 'send mkdir -p /lib/zine/openmui; cp -r /tests/aminet/openmui/Libs /lib/zine/openmui/; echo om-$((40+1))\r'
    echo 'wait om-41 60'
    echo 'send sh /tmp/zq g38 -g /tests/zine/gmui38; sh /tmp/zq g38r -g /tests/zine/gmui38 read; cat /tmp/g38.log /tmp/g38r.log; echo g38-$((40+2))\r'
    echo 'wait g38-42 180'
    local n=3 p
    for p in OpenMUI-Prefs; do      # (PSI, its screen inspector, needs muiscreen.library: not in the package)
        echo "send sh /tmp/zq $p -g /tests/aminet/openmui/Examples/$p &\\r"
        zf 'window [0-9]* shown\|^rc=' /tmp/$p.log 1 $n
        echo "send sleep 3; echo w-\$((40+$((n + 1))))\\r"
        echo "wait w-$((40 + n + 1)) 30"
        echo "shot $p"
        key 45 c5; zf '^rc=' /tmp/$p.log 1 $((n + 2))
        echo "send grep -v post /tmp/$p.log | grep -v event; echo $p-\$((40+$((n + 3))))\\r"
        echo "wait $p-$((40 + n + 3)) 30"
        n=$((n + 4))
    done
    echo 'send sh /tmp/zq td -g /tests/aminet/todo/ToDo/ToDo &\r'
    zf 'window [0-9]* shown\|^rc=' /tmp/td.log 1 11
    echo 'send sleep 3; echo td-$((40+12))\r'
    echo 'wait td-52 30'
    echo 'shot todo'
    # ToDo at 163,49 (313 x 158): its string at 300,166, the add button 447,166, its tabs at y 71 (Done 390)
    at 300 166; typed buymilk -r; at 447 166
    echo 'send sleep 3; echo ta-$((40+19))\r'; echo 'wait ta-59 30'
    echo 'shot todoadded'
    at 390 71
    echo 'send sleep 2; echo ta-$((40+20))\r'; echo 'wait ta-60 30'
    echo 'shot tododone'
    key 67 10 90 e7; zf '^rc=' /tmp/td.log 1 13
    echo 'send grep -v post /tmp/td.log | grep -v event; cat /tests/aminet/todo/ToDo/ToDo.db; echo td-$((40+14))\r'
    echo 'wait td-54 30'
    echo 'send sh /tmp/zq mi -g /tests/aminet/muimine/MUIMineInstall/progfiles/MUIMine &\r'
    zf 'window [0-9]* shown\|^rc=' /tmp/mi.log 1 15
    echo 'send sleep 3; echo mi-$((40+16))\r'
    echo 'wait mi-56 30'
    echo 'shot muimine'
    # its mine field (MUIMine at 233,31, 174 x 193: the field's 8 x 8 cells of 16 below the counters): a cell opened by
    # a click in its middle (18: the field window opens since PROGDIR:Images finds its "images" folder)
    at 318 150 "0,0,1 0,0,0 120,-100,0"     # (the pointer off the field again for the picture)
    echo 'send sleep 3; echo mi-$((40+19))\r'
    echo 'wait mi-59 30'
    echo 'shot mmcell'
    key 45 c5; zf '^rc=' /tmp/mi.log 1 17
    echo 'send grep -v post /tmp/mi.log | grep -v event; echo mi-$((40+18))\r'
    echo 'wait mi-58 30'
}

# part s (20.9): gscreen's screen A (640 x 256 hires: its pixels are the desktop's), then B (320 x 256 lores: two
# desktop pixels a screen pixel); keys go to the active window of the screen in front
screens_s() {
    deskup
    cwsetup
    echo 'send free; echo mem-s-$((40+1))\r'
    echo 'wait mem-s-41 30'
    echo 'send sh /tmp/zg gs -g /tests/zine/gscreen &\r'
    zf 'gscreen: open A' /tmp/gs.log 1 2
    zf 'window [0-9]* shown' /tmp/gs.log 2 3
    echo 'send free; ps; echo mem-s-$((40+4))\r'
    echo 'wait mem-s-44 30'
    echo 'shot screenA'
    at 100 80; zf 'gscreen: button 1 E8' /tmp/gs.log 1 5           # inside window one (behind two)
    at 313 25; zf 'gscreen: change 1' /tmp/gs.log 1 6              # one's depth gadget: in front of two
    echo 'shot front1'
    at 400 95 "0,0,1 30,30,1 30,30,1 0,0,0"; zf 'gscreen: change 2' /tmp/gs.log 1 7    # two dragged by its title
    echo 'shot dragged'
    at 100 80; zf 'gscreen: button 1 E8' /tmp/gs.log 2 23          # window one active again (its menus)
    at 30 5 "0,0,2 0,24,2"; zf 'menus shown' /tmp/gs.log 1 8       # the right button on the bar: Project, Hello
    echo 'shot menu'
    echo 'send gcontest mouse 0,0,0\r'; zf 'gscreen: menu 1' /tmp/gs.log 1 9
    key 19 99; zf 'gscreen: palette' /tmp/gs.log 1 10              # p: SetRGB32, colour 4 blue
    echo 'shot palette'
    key 35 b5; zf 'gscreen: open B' /tmp/gs.log 1 11               # b: screen B in front
    zf 'window [0-9]* shown' /tmp/gs.log 3 12
    echo 'shot screenB'
    key 20 a0; zf 'gscreen: front A' /tmp/gs.log 1 13              # a: ScreenToFront(A)
    echo 'shot backA'
    key 66 36 b6 e6; echo 'send sleep 2; echo ln-$((40+4))\r'; echo 'wait ln-44 30'    # Left Amiga+N: the desktop
    echo 'shot desk'
    key 66 36 b6 e6; echo 'send sleep 2; echo ln-$((40+5))\r'; echo 'wait ln-45 30'    # and the screen again
    echo 'shot againA'
    key 36 b6; zf 'gscreen: front B' /tmp/gs.log 1 14              # n: ScreenToFront(B)
    key 33 b3; zf 'gscreen: closed B' /tmp/gs.log 1 15             # c: CloseScreen refused, then done
    echo 'send sleep 2; echo cb-$((40+6))\r'; echo 'wait cb-46 30'
    echo 'shot closedB'
    key 13 93; zf 'window [0-9]* shown' /tmp/gs.log 4 16                # r: an EasyRequest on screen A
    echo 'shot request'
    key 66 34 b4 e6; zf 'gscreen: req' /tmp/gs.log 1 17            # Left Amiga+V: its first button
    at 25 25; zf '^rc=' /tmp/gs.log 1 18                           # window one's close gadget: the end
    echo 'send sleep 2; echo ge-$((40+9))\r'; echo 'wait ge-49 30'
    echo 'shot gone'
    echo 'send grep -v "post\|event" /tmp/gs.log; echo gs-$((40+8))\r'
    echo 'wait gs-48 30'
    echo 'send sh /tmp/zg gh -g /tests/zine/gscreen ham &\r'
    zf 'gscreen: ham' /tmp/gh.log 1 9                              # (22.17: HAM8, the control planes last)
    echo 'send sleep 1; echo gh-$((40+0))\r'; echo 'wait gh-40 30'
    echo 'shot ham'
    key 20 a0; zf '^rc=' /tmp/gh.log 1 10
    echo 'send grep -v "post\|event" /tmp/gh.log; echo gh-$((40+2))\r'
    echo 'wait gh-42 30'
    # the fallback: the screen in a desktop window at 16,16, 12 lines of frame above it (22.8;
    # window one's close gadget at 41,53 there)
    echo 'send ZINE_SCREEN=window sh /tmp/zg gq -g /tests/zine/gscreen quick &\r'
    zf 'window [0-9]* shown' /tmp/gq.log 1 19
    echo 'send sleep 2; echo gq-$((40+0))\r'; echo 'wait gq-40 30'
    echo 'shot fallback'
    at 140 102; zf 'gscreen: button 1 E8' /tmp/gq.log 1 20
    at 41 53; zf '^rc=' /tmp/gq.log 1 21
    echo 'send grep -v "post\|event" /tmp/gq.log; echo gq-$((40+2))\r'
    echo 'wait gq-42 30'
    echo 'send ZINE_SCREEN=window zine -g /tests/zine/gcalls over; echo go-rc=$?-$((40+6))\r'
    echo 'wait go-rc=[0-9]*-46 60'          # (23.19: a backdrop window, another over it, bytes into the planes)
    if [ -z "${NOMANDEL-}" ]; then
        echo 'send sh /tmp/zg mandel -g /tests/aminet/mandel/mandel.000 &\r'
        zf 'screen 0 320 x 256' /tmp/mandel.log 1 22
        echo 'send sleep 25; free; echo md-$((40+3))\r'; echo 'wait md-43 120'
        echo 'shot mandel'
        key 10 90; zf '^rc=' /tmp/mandel.log 1 24                  # q
        echo 'send grep -v "post\|event" /tmp/mandel.log; echo md-$((40+5))\r'
        echo 'wait md-45 30'
    fi
}
# part j (21): double buffering (gdbuf: four pictures during its run, each one whole frame), its pace without messages,
# then gsmore's checks (the pointer, ASL on the screen, fonts, pens, widths, two screens in turn)
screens_j() {
    deskup
    cwsetup
    at 630 70 "0,0,0"                   # (the pointer away from the bands and the box)
    # each run in the shell's foreground (no polling loop meanwhile: a process started on the stock A1200 costs it
    # frames); a picture at each "gdbuf: at N" it prints (frames 200-500; also in fast mode, where the emulated time
    # runs ahead of the PC's)
    echo 'send zine -g /tests/zine/gdbuf; echo db-$((40+4))\r'
    for k in 1 2 3 4; do echo "wait gdbuf: at $((100 + 100 * k)) 120"; echo "shot dbuf$k"; done
    echo 'wait db-44 120'
    echo 'send free; echo db-$((40+5))\r'
    echo 'wait db-45 30'
    for m in tof nodraw wait bench; do
        echo "send sh /tmp/zg d$m -g /tests/zine/gdbuf $m; grep --color=never 'gdbuf: [fb]' /tmp/d$m.log; echo d$m-\$((40+6))\r"
        echo "wait d$m-46 120"
    done
    # gsmore: screen C (256 x 200 lores: centred, its content x 0 at the glass's 32, two desktop pixels a pixel)
    echo 'send mkdir -p ~/.zine/default/SYS/Fonts; cp -r /tests/fonts/zfixed /tests/fonts/zfixed.font ~/.zine/default/SYS/Fonts/; echo gf-$((40+11))\r'
    echo 'wait gf-51 30'
    echo 'send sh /tmp/zg gm -g /tests/zine/gsmore &\r'
    zf 'gsmore: open C' /tmp/gm.log 1 12
    zf 'window [0-9]* shown' /tmp/gm.log 1 13
    at 264 80 "0,0,0"                   # inside w1 (active): its own pointer, a block of colour 17
    echo 'send sleep 1; echo gp-$((40+14))\r'; echo 'wait gp-54 30'
    echo 'shot ptrC'
    key 33 b3; zf 'gsmore: cleared' /tmp/gm.log 1 15                # c: ClearPointer
    echo 'send sleep 1; echo gp-$((40+16))\r'; echo 'wait gp-56 30'
    echo 'shot ptrClear'
    key 19 99; zf 'gsmore: pointer' /tmp/gm.log 1 17                # p: SetPointer again
    # each requester's window on C counted when shown (the library's ids 16384 on: "window 16NNN shown")
    key 23 a3; zf 'window 16[0-9]* shown' /tmp/gm.log 2 19         # f: ASL file requester (PubScreenName) on C
    echo 'shot aslC'
    key 44 c4; zf 'gsmore: file' /tmp/gm.log 1 20                   # Return in its File field: chosen
    at 264 80; zf 'gsmore: button 1' /tmp/gm.log 2 40               # w1 active again (a click inside)
    key 37 b7; zf 'window 16[0-9]* shown' /tmp/gm.log 3 21         # m: the screen mode requester over w1
    echo 'shot modeC'
    key 44 c4; zf 'gsmore: mode' /tmp/gm.log 1 22                   # Return: the screen's own mode
    at 264 80; zf 'gsmore: button 1' /tmp/gm.log 4 41
    key 12 92; zf 'window 16[0-9]* shown' /tmp/gm.log 4 23         # e: EasyRequest, no window: on C
    echo 'shot easyC'
    key 66 34 b4 e6; zf 'gsmore: easy' /tmp/gm.log 1 24             # Left Amiga+V: its first button
    at 264 80; zf 'gsmore: button 1' /tmp/gm.log 6 42
    key 16 96; zf 'gsmore: copper 1' /tmp/gm.log 1 43               # u: its user Copper list (23.23)
    echo 'send sleep 1; echo gd-$((40+44))\r'; echo 'wait gd-84 30'
    echo 'shot copperC'
    key 16 96; zf 'gsmore: copper 0' /tmp/gm.log 1 45               # u: freed
    echo 'send sleep 1; echo gd-$((40+46))\r'; echo 'wait gd-86 30'
    echo 'shot copperOff'
    key 35 b5; zf 'gsmore: bitmap 1 1' /tmp/gm.log 1 47             # b: a BitMap of its own in the RasInfo (23.27)
    echo 'send sleep 1; echo gd-$((40+48))\r'; echo 'wait gd-88 30'
    echo 'shot ownmapC'
    key 35 b5; zf 'gsmore: bitmap 0 1' /tmp/gm.log 1 49
    echo 'send sleep 1; echo gd-$((40+50))\r'; echo 'wait gd-90 30'
    echo 'shot ownmapOff'
    key 22 a2; zf 'gsmore: open D' /tmp/gm.log 1 25                 # d: screen D (480 wide) in front
    echo 'send sleep 1; echo gd-$((40+26))\r'; echo 'wait gd-66 30'
    echo 'shot screenD'
    key 32 b2; zf 'gsmore: scrolled' /tmp/gm.log 1 27               # x: RxOffset 100
    echo 'send sleep 1; echo gd-$((40+28))\r'; echo 'wait gd-68 30'
    echo 'shot scrolledD'
    key 20 a0; zf 'gsmore: front C' /tmp/gm.log 1 29                # a: ScreenToFront(C)
    echo 'send sleep 1; echo gd-$((40+30))\r'; echo 'wait gd-70 30'
    echo 'shot againC'
    key 36 b6; zf 'gsmore: front D' /tmp/gm.log 1 31                # n: ScreenToFront(D)
    echo 'send sleep 1; echo gd-$((40+32))\r'; echo 'wait gd-72 30'
    echo 'shot againD'
    key 11 91; zf 'gsmore: desk' /tmp/gm.log 1 33                   # w: a desktop window with its own pointer
    key 66 36 b6 e6; echo 'send sleep 2; echo gd-$((40+34))\r'; echo 'wait gd-74 30'    # Left Amiga+N: the desktop
    at 400 120 "0,0,1 0,0,0"; zf 'gsmore: button 0' /tmp/gm.log 2 35   # w0 clicked: active, its pointer
    echo 'send sleep 1; echo gd-$((40+36))\r'; echo 'wait gd-76 30'
    echo 'shot ptrDesk'
    key 10 90; zf '^rc=' /tmp/gm.log 1 37                           # q
    echo 'send grep -v "post\|event" /tmp/gm.log; echo gm-$((40+38))\r'
    echo 'wait gm-78 30'
}
j_checks() {    # $1 the part
    has 'gdbuf: start messages' && has 'gdbuf: end 1'
    check "$1: gdbuf: two ScreenBuffers (SB_SCREEN_BITMAP, SB_COPY_BITMAP), freed, the screen closed" $?
    local f t
    read -r f t < <(grep -a 'gdbuf: frames' "$L" | head -1 | sed 's/.*frames \([0-9]*\) ticks \([0-9]*\).*/\1 \2/')
    [ -n "$f" ] && [ "$f" = 750 ] && [ "$t" -gt 0 ] && [ $((f * 50 / t)) -ge 48 ]
    check "$1: gdbuf with the safe and disp messages: 750 frames in ${t-?} ticks (50 a second: at least 48 frames a second)" $?
    read -r f t < <(grep -a 'gdbuf: frames' "$L" | sed -n 2p | sed 's/.*frames \([0-9]*\) ticks \([0-9]*\).*/\1 \2/')
    [ -n "$f" ] && [ "$f" = 750 ] && [ "$t" -gt 0 ] && [ $((f * 50 / t)) -ge 48 ]
    check "$1: gdbuf tof (ChangeScreenBuffer, WaitTOF): 750 frames in ${t-?} ticks (WaitTOF in step with the frames)" $?
    has '^gsmore: font 9$' && has '^gsmore: scalable font 8$' && has '^gsmore: bar 11$' && has '^gsmore: border 12$' && has '^gsmore: window font 1 1$'
    check "$1: SA_Font (zfixed 9 from diskfont): BarHeight 11, a window's BorderTop 12 (WBorTop + 9 + 1)" $?
    has '^gsmore: pens 31 30 -1 31$'; check "$1: ObtainPen(-1) gives free pens from the top (31, 30), an exclusive one taken refused, ReleasePen" $?
    has 'zine: gsmore: screen 0 256 x 200 depth 5 (its own screen, lores)'; check "$1: a 256-pixel screen is displayd's own (centred)" $?
    has 'gsmore: screen window 16385 at 0,12' && has '^gsmore: file [01]$'
    check "$1: ASL file requester by ASLFR_PubScreenName (no window) on the custom screen, answered" $?
    has '^gsmore: mode 21000 320 256 5$'; check "$1: the screen mode requester (the display database) over w1: the screen's own mode first, its depth" $?
    has '^gsmore: easy 1$'; check "$1: EasyRequest without a window on the default public screen (the custom one)" $?
    has 'zine: gsmore: screen 1 480 x 256 depth 3 (its own screen, lores)' && has '^gsmore: open D 1$'
    check "$1: a 480-pixel screen is displayd's own (scrolled by RxOffset)" $?
    has '^gsmore: end 1$'; check "$1: gsmore ends, its screens closed" $?
}
m_s() {    # part m: gscreen's screen A under protection (its planes held, the D55 screen), ended by q
    cwsetup
    echo 'send sh /tmp/zg gs -g /tests/zine/gscreen &\r'
    zf 'window [0-9]* shown' /tmp/gs.log 2 30
    echo 'shot mscreen'
    key 10 90; zf '^rc=' /tmp/gs.log 1 31
    echo 'send grep -v "post\|event" /tmp/gs.log; echo ms-$((40+2))\r'
    echo 'wait ms-42 30'
    echo "send sh /tmp/zg db -g /tests/zine/gdbuf; grep --color=never 'gdbuf: [fe]' /tmp/db.log; echo mdb-\$((40+3))\r"   # (21.1)
    echo 'wait mdb-43 120'
}
s_checks() {    # $1 the part
    has 'gscreen: pub 1$'; check "$1: SA_PubName made public by PubScreenStatus, LockPubScreen(\"GSCREEN\") finds it" $?
    has 'gscreen: data 1 640 x 256 depth 3$'; check "$1: GetScreenData and GetScreenDrawInfo of the custom screen (640 x 256, depth 3)" $?
    has 'gscreen: mode 29000 pens 2$'; check "$1: GetVPModeID (PAL hires) and SA_Pens' SHINEPEN" $?
    has 'zine: gscreen: screen 0 640 x 256 depth 3 (its own screen, hires)'; check "$1: screen A is displayd's own screen (D55)" $?
    has 'gscreen: open A 1 1$'; check "$1: two windows on screen A" $?
    has 'gscreen: active 1$' && has 'gscreen: button 1 68 80 60$' && has 'gscreen: button 1 E8 80 60$'
    check "$1: a click in window one: activated, MOUSEBUTTONS at its own 80,60" $?
    has 'gscreen: change 1 20 20$'; check "$1: window one's depth gadget: CHANGEWINDOW" $?
    has 'gscreen: change 2 260 120$'; check "$1: window two dragged by its title bar to 260,120 (CHANGEWINDOW)" $?
    has 'gscreen: menu 1 F800$'; check "$1: the menu on the screen's bar: Project, Hello (MENUPICK F800)" $?
    has 'gscreen: palette 0 0 FF$'; check "$1: SetRGB32 colour 4, GetRGB32 gives it back" $?
    has 'gscreen: rgb4 C4 64 99$'; check "$1: SetRGB4 with values over 15, as AmigaOS 3.1" $?
    has 'zine: gscreen: screen 1 320 x 256 depth 5 (its own screen, lores)' && has 'gscreen: open B 1$'
    check "$1: screen B: 320 x 256 lores, 32 colours, a window on it" $?
    has 'gscreen: key 3 a$' && has 'gscreen: front A$'; check "$1: a key to B's window, ScreenToFront(A)" $?
    has 'gscreen: front B$' && has 'gscreen: closed B 0 1$'; check "$1: CloseScreen refused with a window open, then done" $?
    has 'gscreen: req 1$'; check "$1: an EasyRequest on the custom screen, answered" $?
    has 'gscreen: end$' && grep -a -A2 'gscreen: end' "$L" | grep -aq '^rc=0'; check "$1: window one's close gadget: gscreen ends (0)" $?
    has 'zine: gscreen: screen 0 400 x 180 depth 3 (a desktop window' && has 'zine: gscreen: screen in desktop window [0-9]* at 16,16'
    check "$1: ZINE_SCREEN=window: the screen in a desktop window" $?
    grep -a -A20 'gq-' "$L" | grep -aq 'gscreen: button 1 68 104 54' || has 'gscreen: button 1 68 104 54$'
    check "$1: the fallback window: a click reaches window one at its own 104,54" $?
    for s in 'written over' 'drawn under' 'shown while busy' 'moved over' 'locked under' activatewindow 'active again' 'gone over'; do
        has "^gcalls: $s ok\$"; check "$1: two windows on one screen in a desktop window: gcalls $s" $?
    done
    has '^gcalls: lowlevel keys ok$'; check "$1: lowlevel.library's keys of the active window: GetKey, QueryKeys, AddKBInt" $?
    has '^go-rc=0-46'; check "$1: gcalls over ends with status 0" $?
    if [ -z "${NOMANDEL-}" ]; then
        has 'zine: mandel.000: screen 0 320 x 256 depth [0-9] (its own screen, lores)'
        check "$1: Mandel (Aminet): its 320 x 256 lores screen as displayd's own" $?
        grep -a -B3 '^md-45' "$L" | grep -aq '^rc=0'      # (its own log's last line, before the marker)
        check "$1: Mandel ended by q (status 0)" $?
    else
        echo "SKIP $1: Mandel (not fetched)"
    fi
}

run() {    # $1 the part, $2 the config, $3 the script, $4 FS-UAE's settings
    local o=$OUT/$1
    mkdir -p "$o"
    { echo 'wait zenix:/# 240'; cat "$3"; echo 'send echo zguest-end-$((40+2))\r'; echo 'wait zguest-end-42 30'; echo 'shot end'; } > "$o/script.txt"   # (a shot line: the run lasts as long as its script)
    ZENIX_BUILD="$B" ZENIX_FSUAE_SET="$4" python3 tools/fsuae_conf.py "$2" "$o/run.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=${SHOT_LIMIT:-600} timeout -k 20 ${RUN_LIMIT:-900} python3 tools/shot.py "$o/run.fs-uae" "$o/script.txt" "$o/d" >"$o/shot.out" 2>&1
    L=$o/serial.txt
    tr -d '\r' < "$o/d.serial.log" > "$L" 2>/dev/null
    has '^zguest-end-42' || { echo "FAIL $1: the run did not reach its end (see $o/d.serial.log)"; pass=0; }
}

hello_checks() {    # $1 the part
    has '^hello$'; check "$1: zine -g ghello: \"hello\" from the guest (PutStr)" $?
    has '^zargu-rc=2$'; check "$1: a program and an argument with UTF-8 letters: the program reads Latin-1 (2 bytes)" $?
    has '^ghello: printf 12345 string 12ABCDEF$'; check "$1: VPrintf with a long, a string and a number in 16s, in capitals (RawDoFmt, shared with take-over)" $?
    has '^ghello: child runs$' && has "^ghello: child's arguments\$" && has '^ghello: signalled$'
    check "$1: a second process (CreateNewProc) runs and signals the first (the user-mode task switch)" $?
    has "^ghello: child's stack above\$"; check "$1: ... its stack lies above the first's (25.4)" $?
    has '^ghello: file ok$'; check "$1: a file written and read back on T: (a real Zenix file through the assigns)" $?
    has '^ghello: progdir ok$'; check "$1: PROGDIR: found (Lock)" $?
    has '^ghello: mem and delay ok$'; check "$1: AvailMem and Delay" $?
    has '^ghello: supervisor ok$'; check "$1: Supervisor() with movec VBR and rte (K2: privileged instructions to the guest)" $?
    has '^ghello-r[c=]*0-41'; check "$1: ghello ends with status 0" $?
    has 'zine: gmiss called graphics.library QBlit (offset -276), which guest mode does not have yet' && has '^gmiss-rc=3-43'
    check "$1: a missing call stops the guest with the line naming it (status 3)" $?
    has 'zine: glof needs the whole machine (its own display: GfxBase' && has '^glof-rc=3-46'
    check "$1: a Copper list of the program's own in GfxBase's LOFlist: the whole machine asked for (28)" $?
    has 'zine: gneed: closed without a window; not found: nosuch.library (if you have it: zine add FILE)' && has '^gneed-rc=0-44'
    check "$1: a tool that closes at once for want of a library: the library named" $?
    has 'zine: gproj: .*NoAssign' && has '^gprojicon-rc=0$'
    check "$1: a program whose project icon has itself as default tool gets itself as its first file (28)" $?
    has 'zine: gfall ended by a fault; not found: nowhere.library (if you have it: zine add FILE)' && has '^gfall-rc=139-91'
    check "$1: a tool that calls the library it did not get: the library named (status 139)" $?
    has '^gdet-rc=0-92' && has '^lives on'
    check "$1: a main task that ends with a process living on: its stack is freed from the other one's (gdet)" $?
    has 'zine: gcalls needs the whole machine (its own interrupt handlers at [0-9a-f]*): zine -t gcalls' && has '^take-rc=3-78'
    check "$1: a program with its own interrupt handlers is told to use zine -t (status 3)" $?
    [ "$(grep -ac 'zine: gcalls needs the whole machine (its own interrupt handlers at' "$L")" -ge 2 ] && has '^takeb-rc=3-178'
    check "$1: the same after OwnBlitter alone (status 3)" $?
    has '^gregs-rc=0-179' && python3 tools/regs_check.py "$L"
    check "$1: exec's and graphics' calls keep the registers AmigaOS keeps (gregs, 88 calls)" $?
    has '^gcalls: patched call ok$' && has 'zine: gcalls called graphics.library QBlit (offset -276), which guest mode does not have yet' && has '^patch-rc=3-77'
    check "$1: a call guest mode lacks, patched by the program; the old one ends it with that call's name (status 3)" $?
    has 'zine: gcalls needs the whole machine (its own display: LoadView at [0-9a-f]*): zine -t gcalls' && has '^view-rc=3-76'
    check "$1: LoadView of a View of the program's own is told to use zine -t (status 3)" $?
    has 'debug: view said' && ! has 'new said'
    check "$1: exec's debug output (RawPutChar) is shown with ZINE_GDEBUG only" $?
    has '^gcalls: no ViewPortExtra ok' && has 'zine: gcalls needs the whole machine (its own display: GfxNew at 1): zine -t gcalls' && has '^new-rc=3-75'
    check "$1: GfxNew for a View of the program's own is told to use zine -t (status 3)" $?
}

calls_checks() {    # $1 the part
    for t in 'blitter calls keep registers' 'port signals' 'audio locks' 'channels again' 'a wrong freemem' 'a task that is done' initstruct makefunctions semaphores traps dates 'date refused' yesterday readitem splitname namefromfh 'many files' 'locale patches' selectoutput \
        setfilesize parentoffh setfiledate links exall 'exall pattern' notify 'notify signal' 'notify wait' 'notify ended' checksignal segments runcommand packets \
        'pixel array written' 'pixel array read' 'pixel lines' 'chunky pixels' flood 'flood outline' bltpattern 'bltpattern jam2' 'bltpattern pattern' 'pattern in colours' 'mask blit' 'text of -1' \
        setmaxpen 'new screen' 'interleaved drawing' 'sprites, views' 'topaz latin-1' fontextent "a strip's picture" getprefs battclock 'memory for DMA' MemList 'fast first' 'a task that computes' turns "an interrupt's task" 'tc_Switch, tc_Launch' 'SetFont, DrawImage' CloseWorkBench 'names and bases' "the screen's pixels" 'default colours' 'an active window' 'an old library' pr_SegList 'SetSR, GetCC' 'a short port' 'a lock given back twice' 'a small stack' 'a stack left' PackStructureTags AttachCxObj 'no Akiko' 'a woken task runs' 'vblank counter' 'freed in parts' 'rexx port' 'own layer' itemaddress 'line pattern' borders drawimage printitext "a hook's a4" "dos answers in d1" frame "window's pens" 'small window' "string's place" 'one picture' 'one picture kept' 'one picture again' 'a window on a buffer' 'super bitmap' '... drawn on' '... scrolled' '... by hand' "... the program's own" 'super bitmap, borders' 'insert at the end' 'file packets' 'old look' "old look's pens" 'reserved vector' borderless 'borderless bar' 'string pens' 'box at once' 'changed box' 'changed box, own screen' 'under the bar' 'the bar stays' "by the window's BitMap" 'behind the bar' 'chip writes' 'chip reads' 'reads past the end' 'no A3000 chips' rootnode 'machine looked at' 'timer.device listed' 'battclock listed' \
        'mode flags' 'graphics base' 'monitor info' 'best mode' keymap 'layer scroll' \
        'window place' 'list callback' 'image keeps pens' \
        'slider level' 'list with its text' "list text's width" "fonts' room" 'ten folders' "lock's volume" "screen data's size" 'words in registers' superstate 'own traps' "a task's own traps" 'instructions the CPU lacks' 'damage after growing' 'input timer' trapv 'a date to nowhere' 'lowlevel ports' 'lowlevel interrupts' 'lowlevel time' gameport 'gameport time' 'open a folder' "process's stack" 'grouped numbers' 'keymap resource' assigns 'create dir' 'junk screen' 'new gadget last' 'label inside' 'string extended' 'string has pens' 'icon library' 'asl library' preferences 'interrupt server off' 'flags after a call' 'long templates and lists' 'arguments as on AmigaOS' 'sprite numbers' 'button bits' "program dir's name" 'cut copy' "bitmap's planes kept" 'keyboard.device listed' 'keyboard.device read' 'keyboard.device aborted' "packer's flicker" 'own folder as a volume' 'own Libs and Fonts'; do
        has "^gcalls: $t ok\$"; check "$1: gcalls $t" $?
    done
    has '^gcalls: end$' && has '^gcalls-rc=0-79'; check "$1: gcalls ends with status 0" $?
    ! has "the desktop refused the window's picture"; check "$1: gcalls: every window drawn at the size it opened with" $?
}
int_checks() {      # $1 the part: the sums are a 68020's (gint run on AmigaOS 3.1 and 3.2.1, 29.16)
    grep -a '^gint: ' "$L" | cmp -s - tools/tests/zine/gint.expected && has '^gint-rc=0-74'
    check "$1: the integer instructions a 68060 lacks (27 forms, 100 random operands each): as a 68020's, and the exceptions they take" $?
}
blit_checks() {     # $1 the part: the sums are the real blitter's (gblit run on AmigaOS 3.2.1, 23.21)
    for t in 'up FEBC9341' 'down 6051A35F' 'fill D6B50B7E' 'lines 25A39A6B' 'dots 7182A39B' 'forms DAD5F56A'; do
        has "^gblit: $t\$"; check "$1: a program that owns the blitter: ${t% *} as the real one's" $?
    done
    has '^gblit-rc=0-73'; check "$1: gblit ends with status 0" $?
    has '^gblit: audio 0$' && has '^gblit-a=0-75' && [ "$(grep -ac '^gblit: [a-z]* [0-9A-F]\{8\}' "$L")" = 12 ] &&
        [ "$(grep -a '^gblit: [a-z]* [0-9A-F]\{8\}' "$L" | sort -u | wc -l)" = 6 ]
    check "$1: ... the same sums while it holds audio.device's four channels (29.28)" $?
    has '^ggels-rc=0-74' && has "^$(sha256sum < tools/tests/zine/ggels.txt | cut -d' ' -f1)  /tmp/gg.txt"
    got=$?; check "$1: GELs (Bobs, collisions, AnimObs): ggels' $(wc -l < tools/tests/zine/ggels.txt) lines as AmigaOS 3.2.1 gives them (tools/tests/zine/ggels.txt)" $got
    [ "$1" = m ] || return
    has 'gblit: button$'; check "$1: a click ends its loop on CIA-A's port" $?
    python3 - "$OUT/m/d-gblit.png" <<'EOP'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert('L')
n = sum(im.getpixel((x, y)) < 60 for x in range(170, 244) for y in range(170, 262))     # the bar, light around it
m = sum(im.getpixel((x, y)) > 150 for x in range(256, 380) for y in range(170, 262))
print("gblit's bar:", n, "of", 74 * 92, "dark,", m, "of", 124 * 92, "light")
sys.exit(n < 6700 or m < 11300)
EOP
    check "$1: what it blitted into its window is shown though it calls nothing" $?
}
gwin_checks() {    # $1 the part
    has 'gwin: open 300 110 11$'; check "$1: gwin's window 300 x 110 with BorderTop 11 (WBorTop + the font + 1)" $?
    has 'gwin: key a$'; check "$1: a key as IDCMP_VANILLAKEY" $?
    has 'gwin: raw A0$' && has 'gwin: raw 50$' && has 'gwin: raw D0$'
    check "$1: key-ups and F1 as IDCMP_RAWKEY (A0, 50, D0)" $?
    has 'gwin: button 68 100 60$' && has 'gwin: button E8 100 60$'
    check "$1: a click inside as IDCMP_MOUSEBUTTONS (SELECTDOWN, SELECTUP at the window's 100, 60)" $?
    has 'gwin: key s$' && has 'gwin: newsize 340 130$'
    check "$1: SizeWindow through zdesk comes back as IDCMP_NEWSIZE (340 x 130)" $?
    has 'gwin: close$'; check "$1: a click on the close gadget gives IDCMP_CLOSEWINDOW" $?
}

c_checks() {    # $1 the part
    has 'zine: vClock: window [0-9]* at 16,40 size 308 x 73 (GZZ)'; check "$1: VClock from the shell: its GimmeZeroZero window as it asked (GetScreenData's borders)" $?
    grep -a -B3 '^vc-done' "$L" | grep -aq '^rc=0'
    check "$1: VClock ended by its menu's Quit (Right Amiga+Q), status 0" $?
    has 'zine: vClock: icon.library 47\.[0-9]* loaded from /lib/zine/libs/icon.library' && has 'zine: vClock: window [0-9]* at 0,15 size 308 x 60 (GZZ)'
    check "$1: zine -w VClock: icon.library loaded on demand, its icon's tool types taken (X=0 Y=15 WIDTH=300 HEIGHT=47)" $?
    ! has 'without replying its Workbench message' && has '^ls-.-vw-1-lw-49'
    check "$1: the Workbench VClock closed by its close gadget (status 0), its Workbench message replied" $?
    has 'zine: lister: window [0-9]* at 328,24 size 300 x 200' && has '^ls-1-vw-.-lw-49'
    check "$1: Lister's window (ReadArgs, its GadTools list view), closed by its close gadget (status 0)" $?
    has '^calci-rc=0-43'; check "$1: Calci detaches: the shell's prompt back at once (status 0), the program lives on" $?
    for t in screendata gzz area shapes region template clipblit 'clipblit bytes' scroll cybergraphics 'cybergraphics says no' 'own font' lines 'fine time' 'many big blocks' icon 'tool types without an end' 'icon refused' keys getvar exnext assign 'ram env' 'font prefs' 'big pictures' 'program dir' versions 'library path' 'trap handler' parents 'library here' 'font weights' 'no window' 'user copper' interleaved \
        'interleaved screen' locale; do
        has "^ggfx: $t ok\$"; check "$1: ggfx $t" $?
    done
    has '^ggfx: moved 336 60 (from \(296\|300\) 40)$'; check "$1: ggfx MoveWindow: CHANGEWINDOW at its new place" $?
    has '^ggfx: end$'; check "$1: ggfx closed by its close gadget" $?
}

d_checks() {    # $1 the part
    has '^vClock: installed in Work:vClock (1 in the Amiga menu' && has '^i1-rc=0-41'
    check "$1: zine install of VClock's archive: its folder in Work:, one menu entry" $?
    has '^Lister: installed in Work:Lister (1 in the Amiga menu' && has '^i2-rc=0-42'
    check "$1: Lister's archive (loose files): a folder named from the archive" $?
    has "^lister = zine -w '/.zine/default/Work/Lister/lister'\$" && has "^vClock = zine -w '/.zine/default/Work/vClock/vClock'\$"
    check "$1: the Amiga menu file's lines (zine -w, the path quoted)" $?
    has '^Calci: installed' && has "Calci = zine -g '/.zine/default/Work/Calci/Calci'"
    check "$1: Calci (no tool icon): zine -g, installed while zdesk runs" $?
    has 'uninstall: ../x: not a name' && has '^n1-rc=1-45' && has '^n2-rc=1-46' &&
        has 'Taken: already there and not put there by zine install' && has '^n3-rc=1-47'
    check "$1: refused: uninstall ../x, uninstall of a name not installed, install over a folder it did not make" $?
    grep -aqF "x';touch BAD;' = zine -w '/.zine/default/Work/evil/x'\\'';touch BAD;'\\'''" "$L" && has '^ls: BAD: not found'
    check "$1: a name that would run a command: quoted in the menu line, nothing run (sh -c of the line)" $?
    has '^Tool: installed' && has "Tool = zine -g '/.zine/default/Work/Tool/Tool'" && has '^i5-rc=0-49'
    check "$1: an LZX archive (unlzx)" $?
    has "^two_lines = zine -g '/.zine/default/Work/badname/two_lines'" && ! has '^two.lines = .*[^_]lines'
    check "$1: a name with a newline: made one line by unlha (two_lines), no second menu line" $?
    has '^loose: installed in Work:loose (1 in the Amiga menu, 1 libraries' && has '^i7-rc=0-61' && has '^i8-rc=0-62'
    check "$1: a library, HippoPlayer.group and an S folder beside a program: each in its SYS folder" $?
    has '^deep: installed in Work:deep (1 in the Amiga menu, 1 libraries' && has '^i10-rc=0-64' &&
        has "^Deep = zine -w '/.zine/default/Work/deep/Deep/Deep'"
    check "$1: a program one folder down (HippoPlayer's first archive): its menu line, not the support folder's program" $?
    has '^loose: uninstalled' && has '^deep: uninstalled' && [ "$(grep -ac '^ls: .*: not found' "$L")" -ge 5 ]
    check "$1: both uninstalled: the files in the SYS folders gone too" $?
    if [ -n "${NOHIPPO-}" ]; then
        echo "SKIP $1: HippoPlayer's archives could not be fetched"
    else
        has '^HippoPlayer: installed in Work:HippoPlayer (1 in the Amiga menu' && has '^h1-rc=0-66' && has '^h2-rc=0-67' &&
            has '^h4-rc=0-69' && has "^HiP = zine -w '/.zine/default/Work/HippoPlayer/HiP'"
        check "$1: HippoPlayer and ReqTools from their own archives: the menu line, S:HippoPlayer.group, reqtools.library" $?
        has '^h3-rc=0-68' && has "^HiP = zine -w '/.zine/default/Work/Hippo1/HippoPlayer/HiP'" && has 'S/HippoPlayer.group: kept'
        check "$1: HippoPlayer's first release (two folders) beside it: its menu line, the group file there kept" $?
        ! grep -a -A40 '^Hippo1: uninstalled' "$L" | sed '/h6-71/q' | grep -aq 'reqtools\|HippoPlayer.group'
        check "$1: the three uninstalled: their files in SYS gone" $?
    fi
    has '^evil: uninstalled' && ! grep -a -A2 '^evil: uninstalled' "$L" | grep -aq "^x'"
    check "$1: zine uninstall evil: its menu line gone" $?
    has '^zovl: node B ran; its BSS hunk was clear$' && has '^zovl: the data after the last node read through the overlay handle$' &&
        [ "$(grep -ac '^zovl: node A ran; the root.s data says: hello from the root.s data hunk$' "$L")" = 3 ] &&
        has '^zovl: a hunk table from its second entry on$'   # (its last step compares the machine's free memory, which the desktop changes meanwhile)
    check "$1: an overlaid program (take-over's zovl) as a guest: its nodes loaded by LoadSeg(NULL, table, handle)" $?
    has '^Calci: uninstalled' && has '^u1-rc=0-51' && ! grep -a -A4 '^Calci: uninstalled' "$L" | grep -aq '^Calci = '
    check "$1: zine uninstall Calci: its folder and its menu line gone, the others kept" $?
    has 'zine: lister: asl.library 47.1 loaded from /lib/zine/libs/asl.library'
    check "$1: Lister from the Amiga menu: asl.library loaded on demand" $?
    [ "$(grep -ac 'zine: lister: window [0-9]* shown' "$L")" = 2 ]
    check "$1: Lister's ASL requester: a file typed (sys:///etc/motd), Lister opened its window on it" $?
    for t in offsets doslist volume envsys catalog 'catalog path' parsedate strconvert puticon colouricon drawcolour colourgone zip; do
        has "^gasl: $t ok\$"; check "$1: gasl $t" $?
    done
    has '^gasl: file Zenix:tests/zine ghello$'; check "$1: the ASL file requester: a name typed, Return (fr_Drawer, fr_File)" $?
    has '^gasl: cancel$'; check "$1: the ASL file requester cancelled by Esc (FALSE)" $?
    has '^ztest.font: added$' && has '^add-rc=0$'; check "$1: zine add puts a font and its sizes into the prefix" $?
    has '^gasl: font ztest.font 11$' && has '^gasl: diskfont ok ztest.font 11$'
    check "$1: the ASL font requester, its font opened by diskfont.library (FONTS: in the prefix) and drawn" $?
    has '^gasl: mode [0-9a-f]* 640 256 [34]$'; check "$1: the ASL screen mode requester (the desktop's mode)" $?
    has '^gasl: mode2 [12]9000 100 50 [48] 3 0$'; check "$1: ... with every gadget: the program's own size, its depth at most the mode's (25.5)" $?
    has '^gasl: mode3 [12]1000 320 2[05][06] [48] 3 0$'; check "$1: ... another mode chosen: that mode's size, the depth kept" $?
    has '^gasl: verify 1$' && has '^gasl: menunull FFFF$'
    check "$1: MENUVERIFY before the menus show, MENUNULL when they close without a pick" $?
    [ "$(grep -a -B2 '^nt-56' "$L" | grep -ac '^1$')" = 2 ] && [ -f "$OUT/d/d-notice.png" ]
    check "$1: a program from the Amiga menu that stops: its error shown in zdesk's notice (and passed on to zdesk's output), closed by Return" $?
    has 'zine: install: an unpack folder left by an earlier install removed (.inst-999)' && grep -a -B2 '^st-58' "$L" | grep -aq '^0$'
    check "$1: a stale unpack folder (a crashed install's) removed by the next install" $?
    has '^gasl: zoomed 1$' && has '^gasl: unzoomed 1$'
    check "$1: the zoom gadget in the title bar (WA_Zoom): to the zoom box and back (ZipWindow, CHANGEWINDOW)" $?
    has '^gasl: iconify-gadget 40000000$' && has '^gasl: iconified 1$'
    check "$1: the iconify gadget in the title bar (WA_IconifyGadget): CLOSEWINDOW with code 1" $?
    has '^gasl: fontopts 2 3 0 2$'
    check "$1: the ASL font requester's pen, style and draw mode gadgets: the given choices answered (fo_FrontPen, fo_BackPen, fo_DrawMode, ta_Style)" $?
    has 'files: start /bin/term -H -e /bin/zine install /tests/aminet/arc/Calci.lha' && grep -a -B4 '^fi-62' "$L" | grep -aq '^Calci'
    check "$1: Install in the file view: Return on an Amiga archive, y: zine install in a terminal window (Calci in the prefix again)" $?
    has '^gasl: end$'; check "$1: gasl ends" $?
    has '^dt-rc=5-55'; check "$1: a program that detaches: zine ends at once with the main task's status (5)" $?
}

e_checks() {    # $1 the part
    grep -a -B3 '^gh-42' "$L" | grep -aq '^0$' && grep -a -B3 '^gh-42' "$L" | grep -aq '^1$' && ! grep -aq 'zine: ghello: boopsi' "$L"
    check "$1: BOOPSI loaded only when a program calls it (ghello: never)" $?
    has 'zine: gboopsi: boopsi.library 40.1 loaded from /lib/zine/libs/boopsi.library'
    check "$1: boopsi.library loaded on demand at gboopsi's first BOOPSI call" $?
    for t in setfunction rootclass freeclass icclass modelclass disposed unknown tags iffparse matchix calls gadgets frameiclass sysiclass "texts' pens" gadgetmethod drawn 'gadget rastport' freed; do
        has "^gboopsi: $t ok\$"; check "$1: gboopsi $t" $?
    done
    has '^gboopsi: update 1 ' && has '^gboopsi: up 1 1$'
    check "$1: buttongclass: IDCMP_IDCMPUPDATE with its GA_ID (ICTARGET_IDCMP), GADGETUP at the release" $?
    has '^gboopsi: update 2 [1-9][0-9]* 1$' && has '^gboopsi: up 2 [1-9]'
    check "$1: propgclass dragged: PGA_Top notified with IEQUALIFIER_REPEAT while moving, GADGETUP with the top" $?
    has '^gboopsi: up 3 77$'; check "$1: a gadget class of its own (gadgetclass): GM_GOACTIVE's GMR_VERIFY, its code" $?
    has '^gboopsi: string abcd$'; check "$1: strgclass: a click in it, typed text, Return (STRINGA_TextVal)" $?
    [ "$(grep -ac '^gboopsi: up 1 1$' "$L")" = 2 ]
    check "$1: a gadget ending with GMR_REUSE at a press outside it: the press given on (the button under it)" $?
    has '^gboopsi: activated 6$' && has '^gboopsi: activated 5$'
    check "$1: GMR_NEXTACTIVE: the next gadget with GFLG_TABCYCLE activated (GM_GOACTIVE without an event), wrapping" $?
    has '^gboopsi: end$'; check "$1: gboopsi closed, its gadgets and class freed" $?
    has 'zine: HelloMUI: muimaster.library [0-9.]* loaded from /lib/zine/openmui/Libs/muimaster.library' &&
        has 'zine: HelloMUI: window [0-9]* shown'
    check "$1: HelloMUI (OpenMUI's tutorial program): OpenMUI from its package's place, its window shown" $?
    grep -a -B3 '^hz-55' "$L" | grep -aq '^rc=0'; check "$1: HelloMUI closed by its close gadget (status 0)" $?
    for p in Notify HGroup VGroup; do
        has "zine: $p: window [0-9]* shown" && grep -a -B4 "^$p-" "$L" | grep -aq '^rc=0'
        check "$1: $p (OpenMUI's tutorial program) shown, closed by Esc (status 0)" $?
    done
    has 'zine: MUImem: window [0-9]* shown' && grep -a -B4 '^mm-68' "$L" | grep -aq '^rc=0'
    check "$1: MUImem (Aminet, freeware) shown with OpenMUI, closed by Esc (status 0)" $?
    has 'zine: HelloMUI: muimaster.library 1.0 loaded from /.zine/default/SYS/Libs/muimaster.library'
    check "$1: a user's muimaster.library in the prefix's SYS:Libs is chosen before OpenMUI's" $?
}

g_checks() {    # $1 the part
    has '^zu-rc=0-41'; check "$1: the package openmui installed by zpkg -U (signed with the build's key)" $?
    has 'zine: HelloMUI: muimaster.library [0-9.]* loaded from /lib/zine/openmui/Libs/muimaster.library' &&
        has 'zine: HelloMUI: window [0-9]* shown' && grep -a -B4 '^hz-45' "$L" | grep -aq '^rc=0'
    check "$1: HelloMUI with OpenMUI from the package: shown, closed by Esc (status 0)" $?
    has '^gmui: open 1$' && has 'zine: gmui: window [0-9]* shown'; check "$1: gmui's window shown (Register, Listview, Scrollgroup with the window's border scrollers)" $?
    [ "$(grep -ac 'zine: HelloMUI: window [0-9]* shown' "$L")" -ge 2 ] && grep -a -B3 '^h2-69' "$L" | grep -aq '^rc=0'
    check "$1: a second MUI guest (HelloMUI) beside gmui, closed by its close gadget" $?
    has '^gmui: active [0-9]' && [ "$(grep -ac '^gmui: active [0-9]' "$L")" -ge 4 ]
    check "$1: a click on a list's line (MUIA_List_Active), the cursor keys moving it on" $?
    has '^gmui: page 1$' && has '^gmui: page 2$'; check "$1: the register's pages chosen by their tabs" $?
    has '^gmui: string1 abc$'; check "$1: a string gadget: clicked, typed, Return (MUIA_String_Acknowledge)" $?
    has '^gmui: focus 2$' && has '^gmui: string2 12$'
    check "$1: a digits-only string (MUIA_String_Accept) refusing a letter" $?
    has '^gmui: iconified 1$' && has 'zine: gmui: workbench.library [0-9.]* loaded' && has 'zine: gmui: window [0-9]* at 34,2[0-9]* size'
    check "$1: iconified by MUI: workbench.library's AppIcon, a small window at the desktop's lower left" $?
    [ "$1" != e ] || has 'zdesk: event 32 win [0-9]* code 0 arg 1[05][0-9][0-9] at'     # (part g logs no events)
    [ "$1" != e ] || check "$1: the AppIcon's window asked to come up behind the others (WF_BACK: 1024 in EV_WM_NEW's arg)" $?
    has '^gmui: iconified 0$' && grep -a -B3 '^g2-70' "$L" | grep -aq '^rc=0'
    check "$1: the AppIcon's double-click brings the MUI program back (its AppMessage), then its Quit" $?
    has '^gmui: virt left [1-9]'
    check "$1: the window's border scroller's arrow moves MUI's virtual group (MUIA_Virtgroup_Left)" $?
    grep -a -B6 '^gm-66' "$L" | grep -aq '^rc=0' && has '^gmui: quit 1$' && has '^gmui: end 0$'
    check "$1: gmui ended by its Quit button (status 0)" $?
    has 'zine: gmui: regions: at most [0-9]* of 15'; check "$1: the regions gmui held (ZINE_GDEBUG)" $?
}

h_checks() {    # $1 the part
    for c in handlers return2client clipboard datatypes dtlayout dtunknown rexxsyslib pointerclass; do
        has "^gmui38: $c ok\$"; check "$1: gmui38 $c" $?
    done
    has '^gmui38: clip zenix clip$'; check "$1: the clipboard written by one guest read by another (CLIPS:0)" $?
    for p in OpenMUI-Prefs; do
        has "zine: $p: window [0-9]* shown" && grep -a -B12 "^$p-" "$L" | grep -aq '^rc=0'
        check "$1: OpenMUI's $p shown, closed by Esc (status 0)" $?
    done
    has 'zine: ToDo: window [0-9]* shown' && grep -a -B12 '^td-54' "$L" | grep -aq '^rc=0'
    check "$1: ToDo (Aminet, public domain) shown, ended by its menu's Quit (Amiga+Q)" $?
    grep -a -B12 '^td-54' "$L" | grep -aqi 'buymilk'
    check "$1: ToDo: a task typed into its string gadget and added (its list, its file PROGDIR:ToDo.db)" $?
    has 'zine: MUIMine: window [0-9]* at [0-9]*,[0-9]* size 174 x 193' && grep -a -B12 '^mi-58' "$L" | grep -aq '^rc=0' &&
        has 'zine: MUIMine: datatypes.library [0-9.]* loaded'
    check "$1: MUIMine (Aminet, freeware): its mine field window (its images through datatypes.library, PROGDIR:Images found without case), closed by Esc" $?
}

# part k (19.6): console windows. gcon from the shell (its lines on the serial line), the keys typed into its window
con_k() {
    deskup
    cat <<'EOS'
send free; echo mem-k-$((40+8))\r
wait mem-k-48 30
send zine -g /tests/zine/gcon &\r
wait gcon: type a line 120
shot con
send free; echo mem-k-$((40+7))\r
wait mem-k-47 30
send gcontest keys 20 a0 35 b5 32 b2 41 c1 33 b3 44 c4\r
wait gcon: raw 60
send gcontest keys 10 90\r
wait gcon: key 60
send gcontest keys 4c cc\r
wait gcon: press 60
shot conraw
send gcontest keys 31 b1\r
wait gcon: ctrl-c 60
send gcontest keys 63 33 b3 e3\r
wait gcon: end 120
send sleep 2; echo cw-$((40+2))\r
wait cw-42 30
shot waitwin
send ps | grep -c term; echo terms-$((40+3))\r
wait terms-43 30
send ZINE_CONSOLE=window zine -g /tests/zine/gcon print &\r
send sleep 6; echo pw-$((40+4))\r
wait pw-44 60
shot printwin
send gcontest keys 18 98 27 a7 44 c4\r
send until [ -f /tmp/gcon-print ]; do sleep 1; done; cat /tmp/gcon-print; echo; echo pf-$((40+5))\r
wait pf-45 60
send sleep 2; ps | grep -c term; echo terms-$((40+6))\r
wait terms-46 30
shot printdone
send zine -g /tests/zine/gcdev &\r
wait gcdev: type 120
shot cdev
send gcontest keys 32 b2 4c cc 63 33 b3 e3 50 d0 44 c4 10 90\r
wait gcdev: end 60
send zine -g /tests/zine/gcdev & p=$!\r
wait gcdev: type 120
send kill $p; wait $p; echo killed-rc=$?-$((40+8))\r
wait -48 60
send ps | grep -c '[g]uest --zine'; echo guests-$((40+9))\r
wait guests-49 30
send zine -g /tests/zine/gcon win &\r
wait gcon: own type 120
send gcontest keys 20 a0 35 b5 41 c1 33 b3\r
send sleep 1; echo ow-$((40+2))\r
wait ow-42 30
shot conown
send gcontest keys 4c cc 44 c4\r
wait gcon: own raw 60
send gcontest keys 4c cc\r
wait gcon: own closed 60
EOS
}
k_checks() {    # $1 the part
    has 'gcon: open ok$'; check "$1: CON:20/30/400/120/gcon test/CLOSE opened (zcon.library on demand, a pty, term -m)" $?
    has 'gcon: star 1$'; check "$1: \"*\" without a CLI: the console window the program opened itself" $?
    has 'gcon: bounds 13 47$'; check "$1: the window's bounds asked (CSI 0 SP q) and answered on the input: 13 rows, 47 columns" $?
    has 'gcon: packets early 0, write 1, read 1$' && has 'gcon: read at close 1$'; check "$1: the console by packets: a write answered at once, a read when there is something, the end when the window closes" $?
    has 'gcon: line abc (4)$'; check "$1: a typed line read in cooked mode, edited by Backspace, echoed by the guest" $?
    has 'gcon: key 113 (1)$'; check "$1: SetMode(1): one key at once (q)" $?
    has 'gcon: csi A$'; check "$1: the Up arrow as the Amiga's CSI A" $?
    has 'gcon: wait 0$' && has 'gcon: wait 1 122$'; check "$1: WaitForChar: 0 after its time with nothing typed, DOSTRUE for a key (z)" $?
    has 'gcon: break ok$'; check "$1: Ctrl-C in the window: SIGBREAKF_CTRL_C to the program" $?
    has 'gcon: raw open 1$'; check "$1: RAW:////gcon raw/AUTO opened, written (its window then), closed" $?
    has 'gcon: end 1$'; check "$1: a WAIT window written and closed, gcon ended" $?
    grep -a -B2 '^terms-43' "$L" | grep -aqx 1; check "$1: the WAIT window's term stays after the program ended (one term left)" $?
    has 'line:ok$'; check "$1: started as the desktop starts it (ZINE_CONSOLE=window): Output() written and a line read from Input() in one window" $?
    for t in opened unit 'cursor block' bounds text tab place moves 'next line' 'split sequence' wrap 'no wrap' bottom 'tab stops' \
        reset colours inverse bold insert delete 'insert line' scroll erase clear abort keymap 'size report'; do
        has "gcdev: $t ok\$"; check "$1: console.device in a window: $t" $?
    done
    { grep -ao 'gcdev: read [0-9A-F ]*' "$L" | tr -d '\n'; echo; } | sed 's/gcdev: read//g' | grep -qi '^ 78 9b 41 03 9b 30 7e 0d 71$'
    check "$1: ... the keys x, Up, Ctrl-C, F1, Return, q as the console gives them, the window's IDCMP asking for none" $?
    has 'gcdev: end$'; check "$1: ... closed" $?
    has 'gcon: own window 1 0$' && has 'gcon: own line ac (3)$' && has 'gcon: own quiet 0$' && has 'gcon: own key 155 65 (2)$' && has 'gcon: own closed 0$'
    check "$1: CON: on the program's own window (WINDOW0xADDR): a line edited, raw keys, Close closes it; a wrong address refused" $?
    has 'killed-rc=143-48' && grep -a -B2 '^guests-49' "$L" | grep -aqx 0; check "$1: zine ended by kill ends its program too (status 143, no guest left)" $?
}

ggad_checks() {    # $1 the part
    has 'ggad: utility ok$'; check "$1: utility.library (SDivMod32, Amiga2Date, GetTagData)" $?
    has 'ggad: math ok$'; check "$1: mathffp, mathtrans, mathieeedoubbas, mathieeedoubtrans" $?
    has 'ggad: dos ok 3 files, 2 match$'; check "$1: dos: ReadArgs, CreateDir, ExNext, a pattern, a local variable" $?
    has 'ggad: timer ok$'; check "$1: timer.device: a half-second TR_ADDREQUEST, GetSysTime, CmpTime" $?
    has 'ggad: open 40 30 11$'; check "$1: ggad's window at 40,30 with its gadgets" $?
    has 'ggad: overlap 1 2 1 0$'; check "$1: of two gadgets that overlap the first in the list is on top" $?
    has 'ggad: hung picture 1 3 [^3]$'; check "$1: a picture hung on a GadTools button's own is drawn over it" $?
    has 'ggad: widened 3$'; check "$1: a GadTools gadget the program widens keeps its picture's size" $?
    has 'ggad: field 2 [^2] 2$'; check "$1: a text field is drawn over what is there, a changed text clears the old one's place only" $?
    has 'ggad: knob 36 1 2 [^2]$' && has 'ggad: knob 18 1 2 [^2]$' && has 'ggad: knob 0 1 2 [^2]$' && has 'ggad: propinfo 55 1039 4 2$'
    check "$1: a program's own knob picture is where the pot says, whatever its LeftEdge was" $?
    has 'ggad: up 1 0$'; check "$1: BUTTON_KIND: GADGETUP" $?
    has 'ggad: up 2 1$'; check "$1: CHECKBOX_KIND: checked (code 1)" $?
    has 'ggad: up 3 1$'; check "$1: CYCLE_KIND: the next choice (code 1)" $?
    has 'ggad: up 13 0$'; check "$1: an Intuition boolean gadget (RELVERIFY)" $?
    has 'ggad: let go 1$' && has 'ggad: down 13 0$' && has 'ggad: let go 2$'
    check "$1: let go outside, or GADGETDOWN only: MOUSEBUTTONS with SELECTUP" $?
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
    has 'ggad: menunull$'; check "$1: Right Amiga+K, a disabled item's shortcut: MENUPICK with MENUNULL, as on 3.2.1" $?
    has 'ggad: menu 0 0 31$'; check "$1: Right Amiga+O: the item's shortcut" $?
    has 'ggad: req 1$'; check "$1: EasyRequest from a menu shortcut, answered (Left Amiga+V: 1)" $?
    has 'ggad: ticks$'; check "$1: INTUITICKS" $?
    has 'ggad: requester 1 1 2 1$' && has 'ggad: activate 1$' && has 'ggad: reqset$' && has 'ggad: req text id window 1$' &&
        has 'ggad: req button at 13[0-9] 8[0-9]$' && has 'ggad: reqclear 0 0$' && ! has 'ggad: key x$' && ! has 'ggad: left$' && [ "$(grep -c 'ggad: up 1 0$' "$L")" = 1 ]
    check "$1: a Requester with gadgets: shown, typed in, over its window as it moves, ended by its button, its window active all the time" $?
    has 'ggad: change 80 50$'; check "$1: dragged by its title bar (CHANGEWINDOW, the new place)" $?
    has 'ggad: end$'; check "$1: Right Amiga+Q: Quit, ggad ends" $?
}

# parts p and q (22): what a music player asks: gplay's checks, then its faults inside the timer's interrupt while the
# program waits for the display server, the channels asked for by a user who may not have them, and the shell still
# there after all of it
play() {
    deskup
    cat <<'EOS'
send ZINE_GDEBUG=1 zine -g /tests/zine/gplay; echo gplay-rc=$?-$((40+6))\r
wait -46 90
send zine -g /tests/zine/gplay crash; echo crash-rc=$?-$((40+7))\r
wait -47 60
send (zine -g /tests/zine/gplay hang > /tmp/hang.log 2>&1; r=$?; echo; echo hang-rc=$r-$((40+8))) &\r
send until grep -q hangs /tmp/hang.log; do sleep 1; done; ps; kill -9 $(ps | awk '/guest/ { print $1 }')\r
wait -48 60
send zine -g /tests/zine/gplay poke; echo poke-rc=$?-$((40+9))\r
wait -49 60
send ZINE_GDEBUG=1 zine -g /tests/zine/gplay tracker; echo tracker-rc=$?-$((40+14))\r
wait -54 60
send echo "zine -g /tests/zine/gplay noaudio" | su guest; echo guest-$((40+10))\r
wait guest-50 60
send ZINE_GDEBUG=1 zine -g /tests/zine/gplay; echo again-rc=$?-$((40+11))\r
wait -51 90
send echo "ZINE_GDEBUG=1 zine -g /tests/zine/gaud" | su guest; echo gaud-$((40+13))\r
wait gaud-53 60
send ZINE_GDEBUG=1 zine -g /tests/zine/gahid; echo gahid-rc=$?-$((40+15))\r
wait -55 60
send ps; free; echo play-end-$((40+12))\r
wait play-end-52 30
EOS
}
tracker_checks() {  # $1 the part, $2 the status (139 under protection: its last write is to no register of Paula's); 23.33
    for t in timer sound stop; do
        has "^gplay: tracker $t ok"; got=$?; check "$1: gplay tracker $t: $(grep -a "^gplay: tracker $t " "$L" | tail -1)" $got
    done
    has "^tracker-rc=$2-54"; check "$1: gplay tracker ends ($2)" $?
}
play_checks() {
    for t in timer busy removed vblank audio scope keys stack raster regs scale read; do
        [ "$(grep -ac "^gplay: $t ok" "$L")" = 2 ]; rc=$?
        check "$1: gplay $t: $(grep -a "^gplay: $t " "$L" | tail -1)" $rc
    done
    tracker_checks "$1" $([ "$1" = q ] && echo 139 || echo 0)
    for t in alloc queue cycles turns forever finish stop flush key 'key only' closed; do
        has "^gaud: $t ok"; got=$?; check "$1: gaud $t, a user's own sounds: $(grep -a "^gaud: $t " "$L" | tail -1)" $got
    done
    for t in attrs alloc play busy stop again; do       # AHI's driver (D141)
        has "^gahid: $t ok"; got=$?; check "$1: gahid $t, AHI's driver: $(grep -a "^gahid: $t " "$L" | tail -1)" $got
    done
    has '^gahid-rc=0-55'; check "$1: gahid ends (0)" $?
    has 'audio.device: plays at period 355,'; check "$1: gaud: the stream at the sound's own period" $?
    has '^gplay-rc=0-46' && has '^again-rc=0-51'; check "$1: gplay ends (0), and once more after the faults" $?
    has '^crash-rc=139-47'; check "$1: a fault in the timer's interrupt, inside a server call: the guest ends (139)" $?
    has '^hang-rc=[1-9][0-9]*-48'; check "$1: an interrupt that never returns: kill -9 ends the guest" $?
}

for p in $PARTS; do
    case $p in
    p)
        play > "$OUT/p.txt"
        run p fsuae/a1200-020-fast.fs-uae "$OUT/p.txt" "${ZGUEST_SET-}"
        play_checks p
        has '^gplay: poke ok' && has '^poke-rc=0-49'; check "p: without memory protection the chips are open to every program" $?
        ;;
    x)
        { deskup; zwsetup; cwsetup
          cat <<'EOS'
send ZINE_GDEBUG=1 zine -g /tests/zine/gexe; echo gexe-rc=$?-$((40+6))\r
wait -46 180
send ls -d /tmp/gexe* /tmp/*/gexe*; ps; echo left-$((40+7))\r
wait left-47 30
send sh /tmp/zg a1 -g /tests/zine/gexe alert &\r
EOS
          zf 'window [0-9]* shown' /tmp/a1.log 1 20
          echo 'shot alert'
          key 66 34 b4 e6; zf 'alert answered' /tmp/a1.log 1 21
          echo 'send sh /tmp/zg a2 -g /tests/zine/gexe alert &\r'
          zf 'window [0-9]* shown' /tmp/a2.log 1 22
          key 66 35 b5 e6; zf 'alert answered' /tmp/a2.log 1 23
          echo 'send cat /tmp/a1.log /tmp/a2.log; echo x-end-$((40+8))\r'; echo 'wait x-end-48 30'; } > "$OUT/x.txt"
        SHOT_LIMIT=900 RUN_LIMIT=1200 run x fsuae/a1200-020-fast.fs-uae "$OUT/x.txt" "warp_mode=0${ZGUEST_SET:+;$ZGUEST_SET}"
        for t in code args folder lha unknown notours cpu delete script async 'goes on' cli open; do
            has "^gexe: $t ok"; got=$?; check "x: gexe $t: $(grep -a "^gexe: $t " "$L" | tail -1)" $got
        done
        has '^gexe-rc=0-46'; check "x: gexe ends (0)" $?
        has '^gexe: alert answered 1' && has '^gexe: alert answered 0'
        check "x: DisplayAlert: Left Amiga+V answers TRUE, Left Amiga+B FALSE" $?
        ;;
    q)
        play > "$OUT/q.txt"
        run q fsuae/matrix/a1200-040.fs-uae "$OUT/q.txt" "uae_fpu_model=68040"
        play_checks q
        has '^gplay: poke ok' && has '^gplay: dropped ok' && ! has '^gplay: survived' && has '^poke-rc=139-49'
        check "q: with memory protection the sound chip is the guest's only while it has the channels (then 139)" $?
        has '^gplay: refused ok'; check "q: a user outside the group zine gets no sound chip under protection" $?
        ;;
    n)
        cat > "$OUT/n.txt" <<'EOS'
send nettest serve tcp 7001 echo & nettest serve udp 7003 echo &\r
send zine -g /tests/zine/gsock; echo gsock-rc=$?-$((40+1))\r
wait -41 240
send zine -g /tests/zine/gsock wait; echo wait-rc=$?-$((40+2))\r
wait gsock: waiting 30
send \x03
wait -42 60
send kill %1 %2; netstat; echo net-$((40+3))\r
wait net-43 30
EOS
        for c in fsuae/a1200-020-fast.fs-uae fsuae/matrix/a1200-030.fs-uae; do
            w=n; [ $c = fsuae/a1200-020-fast.fs-uae ] || w=n030
            run $w $c "$OUT/n.txt" "${ZGUEST_SET-}"
            n=$(grep -ac '^gsock: .* ok$' "$L")
            has '^gsock: end 0$' && has '^gsock-rc=0-41' && ! grep -aq '^gsock: .* BAD' "$L"
            check "$w: bsdsocket.library: gsock's $n checks: $(grep -a '^gsock: .* BAD' "$L" | head -3 | tr '\n' ' ')" $?
            has '^gsock: Ctrl-C ok$' && has '^wait-rc=0-42'; check "$w: Ctrl-C ends a recv that waits (EINTR, the signal still set)" $?
        done
        ;;
    a)
        { hello; desk; } > "$OUT/a.txt"
        run a fsuae/a1200-020-fast.fs-uae "$OUT/a.txt" "${ZGUEST_SET-}"
        hello_checks a
        calls_checks a
        gwin_checks a
        for s in columns win sized closed; do
            [ -f "$OUT/a/d-$s.png" ] || { echo "FAIL a: no screenshot $s"; pass=0; }
        done
        python3 tools/colour-test.py columns "$OUT/a/d-columns.png" > "$OUT/geom"; rc=$?
        check "a: the screen's geometry ($(head -1 "$OUT/geom"))" $rc
        px() { s=$1; shift; python3 tools/dpy-test.py px "$OUT/a/d-$s.png" "$OUT/geom" "$@"; }
        # gwin at 40,40 on the screen, 300 x 110, borders 4/11/4/10: the title bar in FILLPEN (the look's nearest to
        # the Workbench's blue), the inside in BACKGROUNDPEN, the boxes in pens 3 and 2 (blue and white, as
        # the Workbench has them: 22.12), the desktop around it
        px win 285,45,47B 240,120,BBC 102,86,47B 194,86,EEE 400,200,344 280,75,BBC
        check "a: the window on the desktop: its Amiga title bar, the inside, the two boxes, the desktop beside it" $?
        px sized 360,45,47B 330,140,BBC 337,100,BBC 200,145,BBC 102,86,47B 194,86,EEE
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
        # the sub-menu open beside Project's Sub with Beta highlighted; Options with the check marks of Toggle and Mode A (in microknight7)
        pxb menusub 200,57,47B && pxb menucheck 129,28,112 129,20,FFF
        check "b: zdesk's bar: a sub-menu open with its item highlighted, the check marks drawn" $?
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -6
        ;;
    s)
        screens_s > "$OUT/s.txt"
        SHOT_LIMIT=1200 RUN_LIMIT=1500 run s fsuae/a1200-020-fast.fs-uae "$OUT/s.txt" "${ZGUEST_SET-}"
        s_checks s
        python3 tools/colour-test.py columns "$OUT/s/d-columns.png" > "$OUT/geoms"
        pxs() { s=$1; shift; python3 tools/dpy-test.py px "$OUT/s/d-$s.png" "$OUT/geoms" "$@"; }
        # screen A: the bar (white), window one's red box, two's green box over one, the background (grey, pen 0)
        pxs screenA 300,5,FFF 50,45,F00 230,115,0F0 600,200,AAA
        check "s: screen A: its own palette, the title bar, the two windows (two over one), pen 0 around them" $?
        pxs front1 230,115,AAA 50,45,F00
        check "s: window one in front after its depth gadget (two's box now under one)" $?
        pxs dragged 290,150,0F0 205,115,AAA
        check "s: window two after its drag (its box at the new place, the old place painted again)" $?
        pxs menu 55,29,FFF 60,17,0F0
        check "s: the menu open on the screen's bar: Quit in the bar's pen, Hello highlighted (complemented)" $?
        pxs palette 50,45,00F
        check "s: SetRGB32: window one's box blue at once" $?
        pxs screenB 10,200,00F 170,200,807 310,200,F00 330,200,000 490,200,080 630,200,0F0
        check "s: screen B: 32 colours (LoadRGB4 for 0-15, LoadRGB32 for 16-31) in stripes on its own RastPort" $?
        pxs backA 50,45,00F && pxs againA 50,45,00F
        check "s: ScreenToFront(A), and A again after Left Amiga+N twice" $?
        pxs desk 400,200,344
        check "s: Left Amiga+N: the desktop in front" $?
        pxs closedB 50,45,00F && pxs gone 400,200,344
        check "s: B closed: A in front again; gscreen ended: the desktop" $?
        pxs ham 100,100,0F0 500,100,FF0
        check "s: a HAM8 screen: a palette colour, and it held with its red changed" $?
        for sh in ham screenA front1 dragged menu palette screenB backA desk againA closedB request gone fallback; do
            [ -f "$OUT/s/d-$sh.png" ] || { echo "FAIL s: no screenshot $sh"; pass=0; }
        done
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -8
        ;;
    j)
        screens_j > "$OUT/j.txt"
        SHOT_LIMIT=1200 RUN_LIMIT=1500 run j fsuae/a1200-020-fast.fs-uae "$OUT/j.txt" "${ZGUEST_SET-}"
        j_checks j
        python3 tools/colour-test.py columns "$OUT/j/d-columns.png" > "$OUT/geomj"
        for k in 1 2 3 4; do
            python3 tools/dpy-test.py dbuf "$OUT/j/d-dbuf$k.png" "$OUT/geomj"
            check "j: double buffering: picture $k during gdbuf's run is one whole frame (no tearing)" $?
        done
        pxj() { s=$1; shift; python3 tools/dpy-test.py px "$OUT/j/d-$s.png" "$OUT/geomj" "$@"; }
        pxj ptrC 270,84,FF0 && pxj ptrClear 270,84,F0F
        check "j: SetPointer on a custom screen: w1's block in colour 17 (yellow); ClearPointer: the arrow in the screen's 18" $?
        pxj againC 60,5,000 68,5,888 572,5,888 600,5,000 70,10,888 70,11,FFF 110,50,F00 && pxj ptrC 500,170,FFF
        check "j: screen C centred (the bar from the glass's 32 to 288), SA_Font's bar 11 lines, w1's red box, ObtainPen's white" $?
        pxj copperC 524,90,000 524,130,00F 554,170,0F0 110,50,F00 && pxj copperOff 524,130,000 554,170,000
        check "j: a user Copper list's colours down screen C (blue from line 100, green from 150), gone when it is freed" $?
        pxj ownmapC 524,90,000 524,130,888 554,190,888 110,50,000 && pxj ownmapOff 524,130,000 110,50,F00 70,11,FFF
        check "j: a BitMap of the program's own in the RasInfo (MakeVPort, MrgCop, LoadView): shown without the screen's windows, then the screen again" $?
        pxj screenD 16,100,F00 48,100,0F0 80,100,00F
        check "j: screen D's left part (16-pixel stripes)" $?
        pxj scrolledD 8,100,FFF 40,100,F00 60,100,0F0 && pxj againD 8,100,FFF 40,100,F00
        check "j: screen D scrolled by RxOffset 100 (fetch units and BPLCON1); D again after C (two screens in turn)" $?
        pxj ptrDesk 406,124,000
        check "j: SetPointer on a desktop window: w0's block in the desktop's pointer colour 17 while it is active" $?
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -8
        ;;
    m)
        { hello; desk; gblit_show; ggad; [ -z "${NOAMINET-}" ] && { cwsetup; m_c; m_d; }; [ -z "${NOMUI-}" ] && m_e; m_s; cat <<'EOS'
send zine -g /tests/zine/gblit; echo gblit-rc=$?-$((40+33))\r
wait -73 120
send zine -g /tests/zine/gblit a; echo gblit-a=$?-$((40+35))\r
wait gblit-a=[0-9]*-75 120
send zine -g /tests/zine/ggels > /tmp/gg.txt; echo ggels-rc=$?-$((40+34)); sha256sum /tmp/gg.txt; tail -n 1 /tmp/gg.txt; echo gg-$((40+36))\r
wait gg-76 120
send zine -g /tests/zine/gpoke; echo gpoke-rc=$?-$((40+4))\r
wait -44 60
send zine -w /tests/zine/gpoke; echo gpokew-rc=$?-$((40+6))\r
wait -46 60
send zine -g /tests/zine/gpeek; echo gpeek-rc=$?-$((40+5))\r
wait -45 60
EOS
        } > "$OUT/m.txt"
        SHOT_LIMIT=1200 RUN_LIMIT=1500 run m fsuae/matrix/a1200-040.fs-uae "$OUT/m.txt" "uae_fpu_model=68040"
        has 'mmu: memory protection on'; check "m: memory protection on (68040)" $?
        hello_checks m
        calls_checks m
        blit_checks m
        gwin_checks m
        ggad_checks m
        has 'zine: gscreen: screen 0 640 x 256 depth 3 (its own screen, hires)' && has 'gscreen: open A 1 1$' &&
            grep -a -A3 'gscreen: end' "$L" | grep -aq '^rc=0'
        check "m: gscreen's screen and windows under memory protection, ended by q" $?
        has 'gdbuf: frames 750 ' && has 'gdbuf: end 1'
        check "m: gdbuf's double buffering under memory protection (its buffers' region grown, the flips, the messages)" $?
        has '^gpoke-rc=139-44' && has 'zine: gpoke ended by a fault'
        check "m: a guest that writes the custom chips ends (139) with zine's hint" $?
        has '^gpokew-rc=139-46' && has 'zine: gpoke ended by a fault (it has no icon: one for the shell is started with zine -g /tests/zine/gpoke; a program'
        check "m: ... started as from the Workbench without an icon: the shell named too" $?
        has '^gpeek-rc=139-45' && has 'zine: gpeek ended by a fault'
        check "m: a guest's stray reads give zeros, the 65th page ends it (139)" $?
        has 'read 0x57000010, memory not its own: shown as empty'; check "m: the kernel's log says the first stray read" $?
        if [ -z "${NOAMINET-}" ]; then
            has 'zine: vClock: window [0-9]* at 16,40 size 308 x 73 (GZZ)' && grep -a -B3 '^vc-done' "$L" | grep -aq '^rc=0'
            check "m: VClock under memory protection (GZZ, Area), ended by its Quit" $?
            for t in gzz area shapes region template clipblit scroll cybergraphics 'cybergraphics says no' 'own font' lines 'fine time' 'many big blocks' icon keys getvar exnext assign locale; do
                has "^ggfx: $t ok\$"; check "m: ggfx $t" $?
            done
            has '^ggfx: end$'; check "m: ggfx closed" $?
            has '^Lister: installed in Work:Lister' && has '^mi-rc=0-58'; check "m: zine install under protection" $?
            for t in offsets doslist volume envsys catalog 'catalog path' parsedate strconvert puticon colouricon drawcolour colourgone; do
                has "^gasl: $t ok\$"; check "m: gasl $t" $?
            done
            has '^mg-rc=0-59'; check "m: gasl's checks end (status 0)" $?
        else
            echo "SKIP m: VClock and ggfx (the Aminet programs could not be fetched)"
        fi
        if [ -z "${NOMUI-}" ]; then
            for t in setfunction rootclass freeclass icclass modelclass disposed unknown tags iffparse matchix calls gadgets; do
                has "^gboopsi: $t ok\$"; check "m: gboopsi $t (protection on)" $?
            done
            has '^mb-rc=0-60'; check "m: gboopsi's checks end (status 0)" $?
            has 'zine: HelloMUI: window [0-9]* shown' && grep -a -B3 '^hz-64' "$L" | grep -aq '^rc=0'
            check "m: HelloMUI (OpenMUI) under memory protection, closed by its close gadget" $?
            has '^gmui: page 1$' && grep -a -B12 '^gm-68' "$L" | grep -aq '^rc=0'
            check "m: gmui (its register, the window's border scrollers) under memory protection, ended by Quit" $?
        else
            echo "SKIP m: gboopsi and HelloMUI (OpenMUI could not be built)"
        fi
        ;;
    c)
        aminet_c > "$OUT/c.txt"
        # at stock speed even in check.sh's fast mode: the seconds compared between two screenshots by the cage rig
        # (in warp mode FS-UAE shows few frames, and a picture may be an old one)
        run c fsuae/a1200-020-fast.fs-uae "$OUT/c.txt" "warp_mode=0${ZGUEST_SET:+;$ZGUEST_SET}"
        c_checks c
        for s in vclock1 vclock2 vclock3 calc0 calc1 calc2 all ggfx; do
            [ -f "$OUT/c/d-$s.png" ] || { echo "FAIL c: no screenshot $s"; pass=0; }
        done
        python3 tools/colour-test.py columns "$OUT/c/d-columns.png" > "$OUT/geomc"
        dt() { python3 tools/dpy-test.py "$1" "${@:2}"; }
        S=$OUT/c/d
        # VClock at 16,40 (308 x 73, GZZ, its inside 20..319 x 51..102): set segments in pen 2 (EEE), the unset ones
        # and the background in pen 3 (47B, the desktop's blue: 22.12); the seconds' digit changed in
        # three seconds; made bigger, digits reach past the old right edge
        dt colours "$S-vclock1.png" "$OUT/geomc" 20,51,300,52 40 EEE 47B
        check "c: VClock's window: its seven-segment digits drawn by the Area calls (the set and unset pens)" $?
        dt differ "$S-vclock1.png" "$S-vclock2.png" "$OUT/geomc" 215,51,88,52       # (both digits of the seconds)
        check "c: VClock's seconds move on (timer.device, its own redraw)" $?
        dt colours "$S-vclock3.png" "$OUT/geomc" 330,51,60,80 20 EEE
        check "c: VClock made bigger by its size gadget: NEWSIZE, its digits drawn again at the new size" $?
        dt samerect "$S-calc1.png" "$S-calc2.png" "$OUT/geomc" 400,12,240,48 && dt differ "$S-calc0.png" "$S-calc1.png" "$OUT/geomc" 400,12,240,48
        check "c: Calci: 12 + 3 = gives what typing 15 gives (RawKeyConvert, its own drawing)" $?
        for s in vclock1 vclock3 all ggfx; do       # true-size pictures for the partner
            dt truesize "$S-$s.png" "$OUT/geomc" "$OUT/c/true-$s.png" >/dev/null
        done
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -12
        ;;
    d)
        install_d > "$OUT/d.txt"
        # at stock speed even in check.sh's fast mode, as part c: in warp mode FS-UAE shows few frames, and a
        # screenshot taken at a serial mark may show an older picture
        SHOT_LIMIT=1500 RUN_LIMIT=1800 run d fsuae/a1200-020-fast.fs-uae "$OUT/d.txt" "warp_mode=0${ZGUEST_SET:+;$ZGUEST_SET}"
        d_checks d
        for s in amenu asl asltyped listed fileinstall notice aslfile aslfont zoomed gaslfont; do
            [ -f "$OUT/d/d-$s.png" ] || { echo "FAIL d: no screenshot $s"; pass=0; }
        done
        python3 tools/colour-test.py columns "$OUT/d/d-columns.png" > "$OUT/geomd"
        for s in amenu asl listed fileinstall notice aslfile aslfont zoomed gaslfont; do     # true-size pictures for the partner
            python3 tools/dpy-test.py truesize "$OUT/d/d-$s.png" "$OUT/geomd" "$OUT/d/true-$s.png" >/dev/null
        done
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -12
        ;;
    e)
        mui_e > "$OUT/e.txt"
        # at stock speed, as parts c and d (screenshots at serial marks)
        SHOT_LIMIT=1500 RUN_LIMIT=1800 run e fsuae/a1200-020-fast.fs-uae "$OUT/e.txt" "warp_mode=0${ZGUEST_SET:+;$ZGUEST_SET}"
        e_checks e
        for s in gboopsi gboopsi2 hz hzpress hzup Notify HGroup VGroup muimem; do
            [ -f "$OUT/e/d-$s.png" ] || { echo "FAIL e: no screenshot $s"; pass=0; }
        done
        python3 tools/colour-test.py columns "$OUT/e/d-columns.png" > "$OUT/geome"
        dt() { python3 tools/dpy-test.py "$1" "${@:2}"; }
        S=$OUT/e/d
        # HelloMUI's button (window 268,108: the button 276..369 x 120..133) pressed: drawn otherwise while held
        # (MUI's filled, recessed look), as before after the release (left of the pointer, which is over it then)
        dt differ "$S-hz.png" "$S-hzpress.png" "$OUT/geome" 280,121,80,11 && dt differ "$S-hzpress.png" "$S-hzup.png" "$OUT/geome" 280,121,30,11 &&
            dt samerect "$S-hz.png" "$S-hzup.png" "$OUT/geome" 278,121,30,11
        check "e: HelloMUI's MUI button drawn pressed while held, as before when let go" $?
        for s in gboopsi gboopsi2 hz hzpress Notify HGroup VGroup muimem; do       # true-size pictures for the partner
            dt truesize "$S-$s.png" "$OUT/geome" "$OUT/e/true-$s.png" >/dev/null
        done
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -12
        ;;
    g)
        mui_g > "$OUT/g.txt"
        SHOT_LIMIT=2400 RUN_LIMIT=2700 run g fsuae/a1200-020-fast.fs-uae "$OUT/g.txt" "warp_mode=0${ZGUEST_SET:+;$ZGUEST_SET}"
        g_checks g
        python3 tools/colour-test.py columns "$OUT/g/d-columns.png" > "$OUT/geomg"
        for s in hzpkg gmui twomui gmuilist gmuivirt gmuistr gmuityped appicon uniconified; do
            [ -f "$OUT/g/d-$s.png" ] || { echo "FAIL g: no screenshot $s"; pass=0; continue; }
            python3 tools/dpy-test.py truesize "$OUT/g/d-$s.png" "$OUT/geomg" "$OUT/g/true-$s.png" >/dev/null
        done
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -12
        ;;
    h)
        mui_h > "$OUT/h.txt"
        SHOT_LIMIT=1500 RUN_LIMIT=1800 run h fsuae/a1200-020-fast.fs-uae "$OUT/h.txt" "warp_mode=0${ZGUEST_SET:+;$ZGUEST_SET}"
        h_checks h
        python3 tools/colour-test.py columns "$OUT/h/d-columns.png" > "$OUT/geomh"
        for s in OpenMUI-Prefs todo todoadded tododone muimine mmcell; do
            [ -f "$OUT/h/d-$s.png" ] || { echo "FAIL h: no screenshot $s"; pass=0; continue; }
            python3 tools/dpy-test.py truesize "$OUT/h/d-$s.png" "$OUT/geomh" "$OUT/h/true-$s.png" >/dev/null
        done
        # ToDo's row arrows (its one task: both disabled), at 382..405 x 86..93: MUI's ghost pattern (SetAfPt in
        # RectFill, 18) leaves the button's background showing; drawn solid they were black boxes
        python3 tools/dpy-test.py colours "$OUT/h/d-todoadded.png" "$OUT/geomh" 382,86,22,8 30 BBC
        check "h: ToDo's disabled row arrows ghosted by MUI's area pattern (not black boxes)" $?
        python3 tools/dpy-test.py differ "$OUT/h/d-muimine.png" "$OUT/h/d-mmcell.png" "$OUT/geomh" 256,96,124,110
        check "h: MUIMine: a click on its mine field opens cells (its custom class's drawing from the image's bitmap)" $?
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -12
        ;;
    k)
        con_k > "$OUT/k.txt"
        SHOT_LIMIT=900 RUN_LIMIT=1200 run k fsuae/a1200-020-fast.fs-uae "$OUT/k.txt" "warp_mode=0${ZGUEST_SET:+;$ZGUEST_SET}"
        k_checks k
        python3 tools/colour-test.py columns "$OUT/k/d-columns.png" > "$OUT/geomk"
        dt() { python3 tools/dpy-test.py "$1" "${@:2}"; }
        # gcon's window at 20,30 (47 x 13 cells): "gcon" in pen 2, bright white (CSI 1;32m through 0x9B: 29.25), "café" in pen 3 on pen 2 in its first line, the
        # typed line "Name: abc" in the text colour below it; the desktop's CLI start: "gcon says hello" in its window
        dt colours "$OUT/k/d-conraw.png" "$OUT/geomk" 100,40,32,8 20 FFF && dt colours "$OUT/k/d-conraw.png" "$OUT/geomk" 132,41,32,8 80 FFF && dt colours "$OUT/k/d-conraw.png" "$OUT/geomk" 16,49,80,8 30 BBC
        check "k: the console window's text: the 8-bit CSI's colour, the typed line echoed (pixels)" $?
        dt colours "$OUT/k/d-printwin.png" "$OUT/geomk" 8,41,120,8 40 BBC
        check "k: the desktop's CLI start: its Output() shown in a window (pixels)" $?
        for s in con conraw waitwin printwin printdone; do
            [ -f "$OUT/k/d-$s.png" ] || { echo "FAIL k: no screenshot $s"; pass=0; continue; }
            python3 tools/dpy-test.py truesize "$OUT/k/d-$s.png" "$OUT/geomk" "$OUT/k/true-$s.png" >/dev/null
        done
        grep -a '^chip\|^fast\|guest\|Mem' "$L" | head -12
        ;;
    i)
        inst_i > "$OUT/i.txt"
        SHOT_LIMIT=900 RUN_LIMIT=1200 run i fsuae/a1200-020-fast.fs-uae "$OUT/i.txt" "${ZGUEST_SET-}"
        has 'the package installerlg runs it' && has '^i1-rc=0-42'
        check "i: without the interpreter the files are copied, and its package is named" $?
        has 'Intermediate user' && has '^i3-rc=[1-9][0-9]*-44' && has 'MyTool: its installer put nothing in place'
        check "i: stopped at its first question: nothing put in place" $?
        python3 - "$L" <<'PY'
import re, sys
t = re.sub(r'\x1b\[[0-9;?]*[A-Za-z]', '', open(sys.argv[1], encoding='latin1').read()).replace('\r', '')
bad = 0
def ck(what, ok):
    global bad
    print(('PASS i: ' if ok else 'FAIL i: ') + what)
    bad |= not ok
def part(a, b):
    m = re.search(r'\n[^\n]*%s\n(.*?)\n[^\n]*%s\n' % (a, b), t, re.S)
    return m.group(1) if m else ''
p = part('-44', 'i4-45')
ck('nothing left of a stopped one: no list, no notes, no unpacked folder', 'Mine' in p and 'MyTool' not in p.split('\n', 1)[-1] and '.inst-' not in p)
ck('its delete outside the prefix refused, by its name and by a way round', 'i5-rc=0-46' in t and t.count('tmp/keep: not written: an installer writes only') >= 4)
p = part('i5-rc=0-46', 'i6-47')
W = '/.zine/default/Work/Drawer'
want = ['d ' + W, 'd ' + W + '/MyTool', 'f ' + W + '/MyTool/MyTool', 'f ' + W + '/MyTool/Docs/More/two.txt',
        'l /.zine/default/SYS/Libs/mytool.library', 'k /.zine/default/SYS/S/Kept.prefs', "m MyTool = zine -w '" + W + "/MyTool/MyTool'", 's MyTool',
        'd /.zine/default/SYS/Envarc/MyTool', 'd /.zine/default/ENV/MyTool', 'f /.zine/default/ENV/MyTool/x.prefs',
        'f /.zine/default/SYS/Envarc/MyTool/x.prefs']
miss = [w for w in want if '\n' + w + '\n' not in p]
ck('the list of what went where: made, kept, the library, the menu, the startup entry%s' % (' (missing %s)' % miss if miss else ''), not miss)
ck("the user's folder renamed and their file changed are not its own", 'Mine.old/f' in p and 'Mine' not in p[:p.find('s MyTool')])
ck('the startup entry written, the menu line added', ';BEGIN MyTool' in p and 'Assign >NIL: MyTool:' in p and "\nMyTool = zine -w '" in p)
ck('the file outside is still there', '\nf\n' in p)
ck('zine assign: a name with a blank refused, a folder with one kept, listed', 'a0-rc=1' in t and '\nTwo: "/tmp/two words"\n' in t)
ck('an assign of S:User-Startup and one of the assigns file seen by a program', 'i7-rc=' in t and re.search(r'/seen\b', t) and '/seen2' in t)
ck('zine assign: taken out, a folder that is not there refused; an unknown script refused', 'a2-rc=1' in t and 'left[]' in t and 'a3-rc=1-50' in t)
n = part('i8-rc=0-51[^\n]*', 'u1-rc=0-52')
ck('a second install over the first: the list no longer (%s lines)' % (n.split('\n')[1:2] or ['none'])[0], re.search(r'^18$', n, re.M))
ck('uninstall keeps a file made since, and says so', 'Drawer/MyTool/Docs: kept (it holds files made since)' in n)
p = part('u1-rc=0-52', 'u2-53')
ck('uninstall: its files, library, startup entry, menu line and list gone, the rest there', 'mine.txt' in p and 'Mine.old/f' in p and 'Kept.prefs' in p and
   'new\n' in p and 'two.txt' not in p and 'mytool.library' not in p and 'user-startup' not in p and re.search(r'^0$', p, re.M))
got = re.search(r'\n== refused\n.*?\n== end\n', t, re.S)
got = [l for l in (got.group(0) if got else '').split('\n') if l]
want = open('tools/tests/zine/set.expected').read().split('\n')[:-1]
d = next((i for i in range(max(len(got), len(want))) if got[i:i + 1] != want[i:i + 1]), None)
ck('zine set: each setting, its refusals, what a program sees, an upgrade, a damaged file%s' %
   ('' if d is None else ' (line %d: %r, wanted %r)' % (d + 1, got[d:d + 1], want[d:d + 1])), d is None)
sys.exit(bad)
PY
        [ $? = 0 ] || pass=0
        ;;
    f)
        cat > "$OUT/f.txt" <<'EOS'
send zine -g /tests/zine/gfpu 3 & zine -g /tests/zine/gfpu 7; wait; echo gfpu-done-$((40+2))\r
wait gfpu-done-42 120
send ZINE_GDEBUG=1 zine -g /tests/zine/ggad checks COUNT 3 QUIET; echo ggad-rc=$?-$((40+3))\r
wait -43 120
send mkdir -p /tests/zine/Libs /tests/zine/fonts; echo > /tests/zine/Libs/gcown.library; echo > /tests/zine/fonts/gcown.font; mkdir -p /tests/zine/gcbeside; echo > /tests/zine/gcbeside.font; echo own-$((40+8))\r
wait own-48 60
send zine -g /tests/zine/gcalls; echo gcalls-rc=$?-$((40+39))\r
wait -79 120
send zine -g /tests/zine/gblit; echo gblit-rc=$?-$((40+33))\r
wait -73 120
send zine -g /tests/zine/gblit a; echo gblit-a=$?-$((40+35))\r
wait gblit-a=[0-9]*-75 120
send zine -g /tests/zine/gint; echo gint-rc=$?-$((40+34))\r
wait gint-rc=[0-9]*-74 120
send zine -g /tests/zine/gplay tracker; echo tracker-rc=$?-$((40+14))\r
wait -54 60
send zine -g /tests/zine/ggels > /tmp/gg.txt; echo ggels-rc=$?-$((40+34)); sha256sum /tmp/gg.txt; tail -n 1 /tmp/gg.txt; echo gg-$((40+36))\r
wait gg-76 120
EOS
        # the 68030 first: a dropped chip write is another matter on each CPU (22.14; the 68040 is part m's)
        sed -n '5,$p' "$OUT/f.txt" > "$OUT/f3.txt"
        run f3 fsuae/matrix/a1200-030.fs-uae "$OUT/f3.txt" ""
        has 'mmu: memory protection on'; check "f3: memory protection on (68030)" $?
        calls_checks f3
        blit_checks f3
        int_checks f3
        tracker_checks f3 139
        run f fsuae/zine/a1200-060fpu.fs-uae "$OUT/f.txt" ""
        calls_checks f
        blit_checks f
        int_checks f
        tracker_checks f 139
        has '^gfpu: 3 ok$' && has '^gfpu: 7 ok$'
        check "f: two guests keep their own FP registers across each other's switches (K3, 68060)" $?
        has 'the math libraries on the FPU' && has 'ggad: math ok' && has 'ggad: utility ok' &&
            has 'ggad: dos ok' && has 'ggad: timer ok' && has 'ggad-rc=0-43'
        check "f: the math libraries on the 68060's FPU (bfpu.S's wraps), utility, timer.device" $?
        ;;
    esac
done
mkdir -p "${ZD57_SHOTS:-/dev/null/x}" 2>/dev/null && cp "$OUT"/*/d-*.png "$OUT"/*/true-*.png "$ZD57_SHOTS/" 2>/dev/null
[ $pass = 1 ] && echo "zine-guest-test: all passed" || { echo "zine-guest-test: FAILED (see $OUT)"; exit 1; }
