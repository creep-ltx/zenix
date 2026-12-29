#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's frames, shadows, themes and widget kit (DESIGN D70 stages 4-5, docs/d70-zenith.md 21) in FS-UAE through the
# cage rig: an A1200 (68EC020) with 8 MB of fast RAM, its image given Zenith's display server, the drop-in, the three
# themes and Go Medium as the package zenith gives them (tools/zenith-install.sh). ztgallery (display/test/ztgallery.c)
# makes a pretend card of 800 x 600 at 32 bits, becomes the window manager, names each theme's pictures and shows:
#  - the check scene: two windows without titles, an empty button in each, on the plain desktop; dumped in its states
#    (the pointer away, over the front button, the button pressed and let go: hover, pressed, the focus ring) in all
#    three themes (a live switch each time); every pixel compared with tools/ztmodel.py's model, which is written
#    from deep.h's formulas and the frozen rules (the frame's opaque part, the shadow and the see-through corners
#    blended back to front where no higher window covers them), reading the theme's own files
#  - the check scene again on cards of 16 bits (R5G6B5, and R5G6B5PC: the Picasso II's order) and of 8 bits (D70
#    stage 7: the deep screen dithered into the fixed palette; the model gives every pixel's index)
#  - the gallery: every widget in three windows, a dump in each theme (the screenshots: OUT/zt-THEME.png, true size;
#    copied to ZT_SHOTS when it is set), and the costs: a window moved with shadows, raised, redrawn, a theme switch
#    (DPY_STAT's counts and the E-clock: an emulator's figures), the memory of the program and the server
#  - the kit's newer widgets (D72, docs/d72-zenith-kit.md 4; part "kit"): a table sorted by its headers both ways, a
#    row chosen by a double click, a column widened by dragging its header's line, segments, an inline bar's button and
#    its time running out, a canvas's press in its own coordinates, a secret field; dumped in the three themes
#    (OUT/zt-kit-THEME.png). ztgallery runs as a ZEXL program on /lib/libzt.1 (D72 2)
#  - (D112 steps 0-1, docs/d112-zenith-prefs.md 4.1-4.3, in the kit part) the look's lines: D108's heights in zt_lk,
#    "spacing", a program's own "@ztgallery" lines and not another's, a line only in /etc/zenith, the lines' check
# usage: tools/zt-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zt-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zt.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT       # (ZT_KEEP=1: the build and its image kept)
# ZT_BIG=1: the same at 1024 x 768 on an A4000 with a 68020 and 32 MB of Zorro III RAM (the card and the deep screen
# need more than an A1200's 8 MB): the screenshots' size of docs/d70-zenith.md 9.5
W=800 H=600 PLACE="place Controls 24 40;place Files 516 28;place Settings 350 340" MOVETO="600 160"
MACHINE=fsuae/a1200-020-fast.fs-uae SET="fast_memory=8192"
if [ -n "$ZT_BIG" ]; then
    W=1024 H=768 PLACE="place Controls 112 96;place Files 456 72;place Settings 592 376" MOVETO="600 200"
    MACHINE=fsuae/a4000-dev.fs-uae SET="zorro_iii_memory=32768;uae_cpu_model=68020;uae_mmu_model="
fi
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
# room for the dumps (11 of 1.9 MB): the test's own copy of the image grown to 80 MB (64 was full at the last of them: ENOSPC, and the settings after it not kept)
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 80M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }

cat >"$OUT/check.txt" <<'EOS'
flat 1
theme daylight
check
away
dump /root/zt/c1.raw
hover
dump /root/zt/c2.raw
left 1
dump /root/zt/c3.raw
redraw
dump /root/zt/c3b.raw
left 0
dump /root/zt/c4.raw
away
theme heritage
dump /root/zt/c5.raw
hover
dump /root/zt/c6.raw
away
theme undercity
dump /root/zt/c7.raw
hover
left 1
dump /root/zt/c8.raw
left 0
quit
EOS
cat >"$OUT/check16.txt" <<'EOS'
flat 1
theme undercity
check
away
dump /root/zt/d1.raw
hover
left 1
dump /root/zt/d2.raw
left 0
quit
EOS
# D70 stage 7: the Picasso II's 16-bit order (R5G6B5PC) and the 8-bit fallback (the deep screen dithered)
cat >"$OUT/check16p.txt" <<'EOS'
flat 1
theme daylight
check
away
dump /root/zt/e1.raw
hover
left 1
dump /root/zt/e2.raw
left 0
quit
EOS
cat >"$OUT/check8.txt" <<'EOS'
flat 1
theme daylight
check
away
dump /root/zt/f1.raw
hover
left 1
dump /root/zt/f2.raw
left 0
away
theme undercity
dump /root/zt/f3.raw
quit
EOS
cat >"$OUT/gallery.txt" <<'EOS'
theme daylight
gallery
@PLACE@
menus Controls
focus Settings
focus Controls
key 0x42
moveto @MOVETO@
mem
dump /root/zt/g-daylight.raw
bench-move 16
bench-raise 9
bench-redraw 4
bench-theme 0
dump /root/zt/g-heritage.raw
bench-move 16
bench-theme 1
dump /root/zt/g-undercity.raw
bench-move 16
mem
quit
EOS
# the push's cost at 16 bits (the Picasso II's order) and 8 bits (dithered): the same moves and redraws
cat >"$OUT/benchd.txt" <<'EOS'
theme daylight
gallery
@PLACE@
focus Settings
focus Controls
moveto @MOVETO@
bench-move 16
bench-redraw 4
quit
EOS
# D72 (docs/d72-zenith-kit.md 4): the kit's table, segments, inline bar, canvas and secret field in a window of their own
cat >"$OUT/kit.txt" <<'EOS'
theme daylight
kit
place Kit 40 40
focus Kit
kitinfo start
dump /root/zt/k-daylight.raw
kitclick head0
kitclick head1
kitclick row2 dbl
kitclick edge0 30
kitinfo dragged
kitclick seg0
kitclick btn0
kitclick canvas
kitclick field
key 0x20 0x63
key 0x12
kitfield
kitrows 60
kitclick row0
kitclick page
wheel -9
kitclick row1
wheel 1
wheel 9
wheel -1
kitclick field
wheel 1
kitrows 6
kitbar 30
kitinfo shown
sleep 150
kitinfo gone
more
focus Buttons
moreclick
sleep 50
dump /root/zt/k-more.raw
morepick
moreinfo
overlay
sessionuid 1000
run /bin/sudo -u user /bin/ztgallery -remote
sleep 400
sessionuid 1001
run /bin/sudo -u user /bin/ztgallery -remote
sleep 400
sessionuid 0
theme undercity
dump /root/zt/k-undercity.raw
theme heritage
dump /root/zt/k-heritage.raw
look before
etcline font-head go-medium 16
setline spacing -1
setline @ztgallery row-spacing 2
setline @zenith-other font-ui go 20
reload
look after
setline @ztgallery font-ui go 11
reload
look own
setline colour-text #102030
setline colour-accent #F0E060
setline @ztgallery colour-window #203040
setline @zenith-other colour-window #FF0000
reload
look colours
setline colour-text theme
reload
look themecol
lookstyle plainstyle
setline button-style flat
setline @ztgallery frame-group none
setline @zenith-other frame-field line
setline scrollbar 8
setline window-margin 2
setline group-gap 3
setline list-stripes yes
setline slider-style flat
setline tab-style line
reload
sleep 50
lookstyle styled
setline button-style picture
setline background-window gradient #203040 #607080
setline background-group dither #FFFFFF #E0E4EA
setline background-panel #A01010
setline background-button gradient #FFFFFF #C0C8D0
setline background-list dither #FFFFFF #E8ECF0
theme heritage
sleep 50
lookbg bg
dump /root/zt/k-bg.raw
setline background-window theme
setline background-group theme
setline background-button theme
setline background-list theme
theme heritage
lookbg nobg
theme mine
look mine
lookstyle mine
theme bad2
theme bad
theme deco
sleep 50
dump /root/zt/k-deco.raw
setline colour-accent theme
setline @ztgallery colour-window theme
setline @ztgallery row-spacing 0
theme slate
sleep 50
dump /root/zt/k-slate.raw
setline button-style picture
theme slate
theme daylight
setline title-align left
setline gadgets left
theme daylight
theme slate
theme daylight
setline title-align theme
setline gadgets theme
theme heritage
quit
EOS
# D112 step 8: themes of the user's (~/.local/share/zenith/themes): one over Heritage ("base"), one with a picture
# that is not a PNG, one that names itself as its base (a loop)
TH=/.local/share/zenith/themes      # (root's home is / in a test build, tools/mkroot.sh)
printf 'base heritage\nname Mine\ntext #334455\nscrollbar-style thin\n' >"$OUT/mine.theme"
printf 'base heritage\nname Bad2\n' >"$OUT/bad2.theme"
printf 'base bad\nname Bad\n' >"$OUT/bad.theme"
echo "not a picture" >"$OUT/notpng.png"
# ... and one with its own window decorations (a title band and a border pattern over Heritage's frames, step 8)
printf 'base heritage\nname Deco\n' >"$OUT/deco.theme"
python3 - "$OUT" <<'EOF'
import struct, sys, zlib
def png(path, w, h, rgba):
    raw = b''.join(b'\0' + bytes(rgba) * w for _ in range(h))
    ch = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                           ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b''))
for k in ('active', 'inactive'):       # (the same both ways: the window may or may not have the keys when dumped)
    png(sys.argv[1] + '/title-%s.png' % k, 8, 8, (0x13, 0xA5, 0x7B, 255))
    png(sys.argv[1] + '/border-%s.png' % k, 4, 4, (0x7B, 0x13, 0xA5, 255))
EOF
{
    for d in /.local /.local/share /.local/share/zenith $TH $TH/mine $TH/bad2 $TH/bad $TH/deco; do echo "mkdir $d"; done
    echo "write $OUT/deco.theme $TH/deco/theme"
    for k in active inactive; do
        echo "write $OUT/title-$k.png $TH/deco/title-$k.png"; echo "write $OUT/border-$k.png $TH/deco/border-$k.png"
    done
    echo "mkdir $TH/slate"           # (the sample theme, display/zt/sample-themes: as a user copies it)
    for f in display/zt/sample-themes/slate/*; do echo "write $f $TH/slate/${f##*/}"; done
    echo "write $OUT/mine.theme $TH/mine/theme"
    echo "write $OUT/bad2.theme $TH/bad2/theme"
    echo "write $OUT/notpng.png $TH/bad2/button-normal.png"
    echo "write $OUT/bad.theme $TH/bad/theme"
    echo "write $OUT/notpng.png $TH/bad/button-normal.png"
    echo "mkdir /root/zt"
    echo "write $OUT/kit.txt /root/zt/kit.txt"
    for f in "$OUT/check.txt" "$OUT/check16.txt" "$OUT/check16p.txt" "$OUT/check8.txt"; do
        echo "write $f /root/zt/$(basename "$f")"
    done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} | debugfs -w -f - "$B/zenix.hdf" >/dev/null 2>&1
for f in gallery benchd; do
    sed -i "s|^@PLACE@\$|$(echo "$PLACE" | sed 's/;/\\n/g')|; s|@MOVETO@|$MOVETO|" "$OUT/$f.txt"
    debugfs -w -R "write $OUT/$f.txt /root/zt/$f.txt" "$B/zenix.hdf" >/dev/null 2>&1
done

cat >"$OUT/zt-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send ztgallery -fb @FB@ /root/zt/check.txt\r
wait ztgallery: end 1200
sleep 4
send ztgallery -fb @FB16@ /root/zt/check16.txt\r
wait ztgallery: end 900
sleep 4
send ztgallery -fb @FB16@p /root/zt/check16p.txt\r
wait ztgallery: end 900
sleep 4
send ztgallery -fb @FB8@ /root/zt/check8.txt\r
wait ztgallery: end 900
sleep 4
GALLERY
KIT
send sync; echo zt-end-$((40+2))\r
wait zt-end-42 60
shot end
EOS
# ZT_PARTS=check, gallery or kit: that part alone (a quicker run while working on it); push: only the push's costs (a move
# and a redraw at 32, 16 and 8 bits: benchd.txt)
G=gallery
[ "$ZT_PARTS" = push ] && G=benchd
if [ "$ZT_PARTS" = gallery ] || [ "$ZT_PARTS" = push ] || [ "$ZT_PARTS" = kit ]; then
    sed -i '/check.txt\\r$/,/^sleep 4$/d; /check16.txt\\r$/,/^sleep 4$/d; /check16p.txt\\r$/,/^sleep 4$/d; /check8.txt\\r$/,/^sleep 4$/d' \
        "$OUT/zt-script.txt"
fi
if [ "${ZT_PARTS:-check gallery}" != check ] && [ "$ZT_PARTS" != kit ]; then
    sed -i 's|^GALLERY$|send ztgallery -fb @FB@ /root/zt/'$G'.txt\\r\nwait ztgallery: end 1200\nsleep 4\nsend ztgallery -fb @FB16@p /root/zt/benchd.txt\\r\nwait ztgallery: end 900\nsleep 4\nsend ztgallery -fb @FB8@ /root/zt/benchd.txt\\r\nwait ztgallery: end 900\nsleep 4|' "$OUT/zt-script.txt"
else
    sed -i '/^GALLERY$/d' "$OUT/zt-script.txt"
fi
if [[ " ${ZT_PARTS:-check gallery kit} " == *" kit "* ]]; then
    sed -i 's|^KIT$|send ztgallery -fb @FB@ /root/zt/kit.txt\\r\nwait ztgallery: end 1200\nsleep 4|' "$OUT/zt-script.txt"
else
    sed -i '/^KIT$/d' "$OUT/zt-script.txt"
fi
sed -i "s|@FB@|${W}x${H}x4|g; s|@FB16@|${W}x${H}x2|g; s|@FB8@|${W}x${H}x1|g" "$OUT/zt-script.txt"
ZENIX_FSUAE_SET="$SET" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$MACHINE" "$OUT/zt.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=2400 timeout -k 20 2500 python3 tools/shot.py "$OUT/zt.fs-uae" "$OUT/zt-script.txt" "$OUT/zt" \
    >"$OUT/shot.log" 2>&1
L=$OUT/zt-serial.txt; tr -d '\r' < "$OUT/zt.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"

if [ "$ZT_PARTS" != kit ]; then        # (ZT_PARTS=kit: only the kit part ran)
c=$(grep -aoE "ztgallery: open 0 screen ${W}x$H caps [0-9]+" "$L" | head -1 | awk '{print $NF}')
[ -n "$c" ] && [ $((c & 31)) = 31 ]     # (the bits this test knows; a newer server says more: 127 since D107)
check "the server says RGB, alpha, smooth fonts, shared images (DPYCAP_SHARED) and DPY_PIXELS (D78) on the 32-bit card (caps $c)" $?
[ "$(grep -acE 'ztgallery: theme (daylight|heritage|undercity) 0 \((Daylight|Heritage|Undercity), [1-9][0-9]+ parts found\)' "$L")" -ge 5 ]
check "every theme switch named the theme's parts and the kit found them (DPY_IMAGE_NAME, DPY_IMAGE_FIND, DPY_WM_STYLE2)" $?
# c4 had the front button under the pointer; "away" leaves its window in one step of the pointer (no motion event
# inside it on the way), so only EV_ENTER can have told the kit: the button not hot before c5's dump
awk '/ztgallery: dump \/root\/zt\/c4.raw/{f=1} f && /ztgallery: btn /{if (++n == 2) {print; exit}}' "$L" | grep -q 'hot 0'
check "EV_ENTER: the pointer left the window and the kit took the hover away" $?
for f in c1 c2 c3 c3b c4 c5 c6 c7 c8 d1 d2 e1 e2 f1 f2 f3 g-daylight g-heritage g-undercity; do
    debugfs -R "dump /root/zt/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
done
n=0
for k in 1 2 3 3b 4 5 6 7 8; do
    r=$(python3 tools/ztmodel.py check "$L" "/root/zt/c$k.raw" "$OUT/c$k.raw" display/zt/themes $W $H 4 \
        --png "$OUT/zt-check-$k.png")
    echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 check scene $k: /"
    case "$r" in PASS*) n=$((n + 1));; *) pass=0;; esac
done
for k in 1 2; do                        # the card at 16 bits (R5G6B5)
    r=$(python3 tools/ztmodel.py check "$L" "/root/zt/d$k.raw" "$OUT/d$k.raw" display/zt/themes $W $H 2 \
        --png "$OUT/zt-check16-$k.png")
    echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 check scene at 16 bits $k: /"
    case "$r" in PASS*) ;; *) pass=0;; esac
done
for k in 1 2; do                        # the Picasso II's 16 bits (R5G6B5PC, the low byte first)
    r=$(python3 tools/ztmodel.py check "$L" "/root/zt/e$k.raw" "$OUT/e$k.raw" display/zt/themes $W $H 2p \
        --png "$OUT/zt-check16pc-$k.png")
    echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 check scene at 16 bits, the PC order, $k: /"
    case "$r" in PASS*) ;; *) pass=0;; esac
done
for k in 1 2 3; do                      # the 8-bit fallback: every pixel's palette index (a pen, or the dither's)
    r=$(python3 tools/ztmodel.py check "$L" "/root/zt/f$k.raw" "$OUT/f$k.raw" display/zt/themes $W $H 1 \
        --png "$OUT/zt-check8-$k.png")
    echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 check scene at 8 bits, dithered, $k: /"
    case "$r" in PASS*) ;; *) pass=0;; esac
done
for t in daylight heritage undercity; do
    python3 tools/ztmodel.py png "$OUT/g-$t.raw" $W $H 4 "$OUT/zt-$t-${W}x$H.png" ||
        { echo "FAIL the gallery's dump in $t"; pass=0; }
done
[ -s "$OUT/zt-daylight-${W}x$H.png" ] && [ -s "$OUT/zt-heritage-${W}x$H.png" ] && [ -s "$OUT/zt-undercity-${W}x$H.png" ]
check "the gallery in the three themes dumped (OUT/zt-THEME-${W}x$H.png)" $?
grep -aq 'ztgallery: menus Controls: Project|Open|Save|Quit/Edit|Cut|Copy|Paste' "$L" && grep -aq 'ztgallery: menu Controls 1 2' "$L"
check "menus: the kit gave the window's menus to the server (DPY_MENU), a pick came back (EV_MENU: Edit, Paste)" $?
grep -a 'ztgallery: open 0 \|ztgallery: bench \|ztgallery: mem \|displayd: prof \|zt: publish prof' "$L" | sed 's/^.*\(ztgallery\|displayd\|zt\): /  \1: /'
[ "$(grep -ac 'ztgallery: bench .* (an emulator' "$L")" -ge 11 ]
check "the costs measured (a move in each theme: Daylight's soft shadows, Heritage without, Undercity's hard edge; raise, redraw, two theme switches; a move and a redraw at 16 and 8 bits; an emulator's figures)" $?
fi
if [[ " ${ZT_PARTS:-check gallery kit} " == *" kit "* ]]; then     # D72: the kit's new widgets
    kl() { grep -aE -- "$1" "$L" >/dev/null; }
    kl 'ztgallery: kit table [0-9]+ [0-9]+ [0-9]+ [0-9]+ value -1 sort 0 0 widths [0-9]+ [0-9]+ [0-9]+ seg .* bar [0-9]+ [0-9]+ [0-9]+ [1-9][0-9]* start'
    check "kit: a table, segments and an inline bar shown (the bar has room while it holds a message)" $?
    kl 'ztgallery: sorted by 0 reversed: Zenix.pdf first'; check "kit: a click on the sorted column's header reverses it" $?
    kl 'ztgallery: sorted by 1: Startup.sh first'; check "kit: a click on another header sorts by it" $?
    kl 'ztgallery: table row 2 \(Photo.png\)'; check "kit: a double click on a row chooses it (fn, the row in the sorted order)" $?
    kl 'ztgallery: table top [1-9][0-9]* value 0'; got=$?; check "kit: a click in the scroll bar's track goes a page on, though the chosen row leaves the view ($(grep -aoE 'table top .*' "$L" | head -1))" $got
    # D135: the wheel over the table moves the view 3 rows a step, stops at both ends, leaves the choice; over the
    # field (which has the keys then) the table stays
    kl 'ztgallery: wheel -9: table top 0 value 0' && kl 'ztgallery: wheel 1: table top 3 value 1' &&
        [ "$(grep -aoE 'ztgallery: wheel 9: table top [0-9]+' "$L" | grep -oE '[0-9]+$')" -eq $(($(grep -aoE 'ztgallery: wheel -1: table top [0-9]+' "$L" | grep -oE '[0-9]+$') + 3)) ] &&
        [ "$(grep -aoE 'ztgallery: wheel 1: table top [0-9]+' "$L" | tail -n 1 | grep -oE '[0-9]+$')" -eq "$(grep -aoE 'ztgallery: wheel -1: table top [0-9]+' "$L" | grep -oE '[0-9]+$')" ]
    got=$?; check "kit: the mouse's wheel scrolls the table under the pointer, 3 rows a step, to its ends; elsewhere it does not ($(grep -aoE 'wheel -?[0-9]+: table top .*' "$L" | tr '\n' ';'))" $got
    w0=$(grep -aoE 'kit table .* widths [0-9]+' "$L" | head -1 | awk '{print $NF}')
    w1=$(grep -aE 'kit table .* dragged' "$L" | head -1 | sed -E 's/.* widths ([0-9]+) .*/\1/')
    [ -n "$w0" ] && [ -n "$w1" ] && [ "$w1" -ge $((w0 + 20)) ]
    check "kit: dragging the line after a header widens its column ($w0 -> $w1 pixels)" $?
    kl 'ztgallery: segment 0'; check "kit: a click on a segment chooses it" $?
    kl 'ztgallery: bar button 0'; check "kit: the inline bar's button calls back with its number" $?
    kl 'ztgallery: canvas pressed at 5 7'; check "kit: the canvas gets its press in its own coordinates" $?
    kl "ztgallery: kitfield 'e'"; got=$?; check "kit: Ctrl-A in a field chooses its whole text, a typed letter replaces it ($(grep -aoE "kitfield '.*'" "$L" | head -1))" $got
    kl 'ztgallery: kit table .* bar [0-9]+ [0-9]+ [0-9]+ [1-9][0-9]* shown' && kl 'ztgallery: kit table .* bar [0-9]+ [0-9]+ [0-9]+ 0 gone' &&
        kl 'ztgallery: bar button -1'
    check "kit: an inline bar with a time goes by itself (and calls back with -1)" $?
    # D108 step 7: a row of seven buttons in a 300-pixel window: the first ones at their words' width, the rest in More
    kl 'ztgallery: more row [0-9]+ wide, shown Back .*, more yes, over .*Check'; r=$?
    check "kit: a row too wide for its window keeps its first buttons and puts the last ones (Check) in a More button ($(grep -aoE 'more row .*' "$L" | head -1))" $r
    kl 'ztgallery: more button (Forward|Delete|Reply|Write|Folders)$' && ! grep -aq 'ztgallery: more button Check' "$L"; r=$?
    check "kit: the More menu's first item calls the hidden button's own callback ($(grep -aoE 'more button .*' "$L" | head -1))" $r
    kl "ztgallery: overlay 1 front kind 5 focus 1 frame (96|100) 120 200 80 second -16"   # (x on the 8-pixel step)
    check "an overlay window is in front of everything, frameless where asked, given the keys; a second one -EBUSY" $?
    kl 'ztgallery: remote uid 1000 info 0 pixels 16 wins [1-9][0-9]* pointer -1$'
    check "the desktop's own user reads its picture and windows (RM_INFO, RM_PIXELS, RM_WINS), not its pointer (root's)" $?
    kl 'ztgallery: remote uid 1000 info -1 pixels -1 wins -1 pointer -1$'
    check "... another user reads nothing (-EPERM)" $?
    for t in daylight undercity heritage more bg deco slate; do
        debugfs -R "dump /root/zt/k-$t.raw $OUT/k-$t.raw" "$B/zenix.hdf" >/dev/null 2>&1
        python3 tools/ztmodel.py png "$OUT/k-$t.raw" $W $H 4 "$OUT/zt-kit-$t.png" >/dev/null 2>&1
    done
    [ -s "$OUT/zt-kit-daylight.png" ] && [ -s "$OUT/zt-kit-undercity.png" ] && [ -s "$OUT/zt-kit-heritage.png" ]
    check "kit: the window dumped in the three themes (OUT/zt-kit-THEME.png)" $?
    # D112 steps 0-1 (docs/d112-zenith-prefs.md 4.1-4.3): the look's lines read with the settings, line by line
    python3 - "$L" $W $H "$OUT" <<'EOF'
import re, sys
looks = {}
for ln in open(sys.argv[1], errors='replace'):
    m = re.search(r'ztgallery: look unit (\d+) control (\d+) row (\d+) pad (\d+) gap (\d+) margin (\d+) bar (\d+) '
                  r'status (\d+) scrollbar (\d+) fonts ((?:\S+/\d+ ){7})sum ([0-9a-f]{8}) colours text ([0-9a-f]{6}) window '
                  r'([0-9a-f]{6}) accent ([0-9a-f]{6}) accent-text ([0-9a-f]{6}) (\w+)', ln)
    if m:
        v = [int(x) for x in m.groups()[:9]]
        fonts = [(f.split('/')[0], int(f.split('/')[1])) for f in m.group(10).split()]
        looks[m.group(16)] = dict(zip('unit control row pad gap margin bar status scrollbar'.split(), v), fonts=fonts,
                                  sum=m.group(11), text=m.group(12), window=m.group(13), accent=m.group(14),
                                  atext=m.group(15))
ok = True
def check(c, what):
    global ok
    print(('PASS ' if c else 'FAIL ') + what)
    ok &= bool(c)
b, a, o = looks.get('before'), looks.get('after'), looks.get('own')
check(b and a and o, 'look: the kit said its look before and after the lines (%s)' % ' '.join(sorted(looks)))
if b and a and o:
    F, s = b['fonts'][0][1], b['unit']
    check(b['margin'] == (3 * s + 1) // 2 and b['bar'] == b['control'] + s and b['status'] == b['fonts'][4][1] + s,
          'look: D108\'s margin, bar and status in zt_lk from the step (%d %d %d, step %d)' % (b['margin'], b['bar'], b['status'], s))
    s1 = s - 1
    want = dict(unit=s1, control=F + s1 + 2, row=max(F + s1, 18) + 2, margin=(3 * s1 + 1) // 2)
    got = {k: a[k] for k in want}
    check(got == want, 'look: "spacing -1" moves the step, "@ztgallery row-spacing 2" adds to a row (%s, the model %s)' % (got, want))
    check(a['bar'] == a['control'] + s1, 'look: the bar follows the step (%d)' % a['bar'])
    check(a['fonts'][5] == ('go-medium', 16), 'look: a line only in /etc/zenith counts (font-head go-medium 16: %s/%d)' % a['fonts'][5])
    check(a['fonts'][0][1] == F, 'look: another program\'s "@zenith-other font-ui go 20" is not this one\'s (%d)' % a['fonts'][0][1])
    check(a['sum'] != b['sum'], 'look: the look lines\' check changed (%s -> %s)' % (b['sum'], a['sum']))
    check(o['fonts'][0] == ('go', 11) and o['fonts'][1][1] == 11 and o['fonts'][2][1] == 11,
          'look: the program\'s own "@ztgallery font-ui go 11" sets its text size, and the bold and title fonts follow (%s)' % o['fonts'][:3])
c, t = looks.get('colours'), looks.get('themecol')
check(c and t, 'look: the colour lines read (colours, themecol)')
if c and t and b:
    check(c['text'] == '102030' and c['window'] == '203040' and c['accent'] == 'f0e060' and c['atext'] == '101418',
          'look: "colour-text", "colour-accent" (its text made dark on a light accent) and the program\'s own '
          '"@ztgallery colour-window" (not another program\'s) are the colours in use (%s %s %s %s)' %
          (c['text'], c['window'], c['accent'], c['atext']))
    check(t['text'] == b['text'], 'look: "colour-text theme" gives the theme\'s colour back (%s)' % t['text'])
st = {}
for ln in open(sys.argv[1], errors='replace'):
    m = re.search(r'ztgallery: lookstyle (\d) (\d) (\d) (\d) (\d) scrollbar (\d+) gap (\d+) margin (\d+) '
                  r'button-picture (\d) field-picture (\d) (\w+)', ln)
    if m:
        st[m.group(11)] = [int(x) for x in m.groups()[:10]]
p0, p1 = st.get('plainstyle'), st.get('styled')
check(p0 and p1, 'look: the frames\' styles said before and after (%s)' % ' '.join(sorted(st)))
if p0 and p1:
    check(p0[:5] == [0] * 5 and p0[8] == 1, 'look: by default every frame is the theme\'s picture (%s)' % p0)
    check(p1[:5] == [1, 0, 0, 4, 0], 'look: "button-style flat", the program\'s own "@ztgallery frame-group none", '
          'not another program\'s frame-field (%s)' % p1[:5])
    check(p1[8] == 0 and p1[9] == p0[9], 'look: flat buttons are drawn from the colours, fields keep their picture '
          '(button %d, field %d)' % (p1[8], p1[9]))
    check(p1[5:8] == [8, 3, 2], 'look: "scrollbar 8", "group-gap 3", "window-margin 2" (%s)' % p1[5:8])
sts = {}
for ln in open(sys.argv[1], errors='replace'):
    m = re.search(r'ztgallery: lookstyle .* (\w+) stripes (\d) more (\d) (\d) (\d)', ln)
    if m:
        sts[m.group(1)] = [int(x) for x in m.groups()[1:]]
check(sts.get('plainstyle') == [0, 0, 0, 0] and sts.get('styled') == [1, 1, 0, 2],
      'look: "list-stripes yes", "slider-style flat", "tab-style line" said to the kit, menus left the theme\'s (%s)' % sts)
bgs = {}
for ln in open(sys.argv[1], errors='replace'):
    m = re.search(r'ztgallery: lookbg ((?:\d+ ){7})named (\d) (\d) sizes (\d+)x(\d+) (\d+)x(\d+) panel ([0-9a-f]{6}) (\w+)', ln)
    if m:
        bgs[m.group(9)] = ([int(x) for x in m.group(1).split()], [int(x) for x in m.groups()[1:7]], m.group(8))
g, ng = bgs.get('bg'), bgs.get('nobg')
check(g and ng, 'look: the backgrounds said with and without (%s)' % ' '.join(sorted(bgs)))
if g and ng:
    check(g[0][3] == 2 and ng[0][3] == 0, 'look: a two-colour pattern behind lists, tiled, and gone with "theme" (%s %s)' % (g[0], ng[0]))
    check(g[0][:3] == [1, 2, 1] and g[1] == [1, 1, 16, 256, 128, 128],
          'look: a gradient behind windows (stretched, 16 x 256) and a two-colour pattern behind groups (tiled, 128 x 128), '
          'both made and named once by the window manager, and a gradient in the buttons (%s %s)' % (g[0], g[1]))
    check(g[2] == 'a01010', 'look: "background-panel #A01010" is the panel\'s colour (%s)' % g[2])
    check(ng[0][:3] == [0, 0, 0] and ng[1][:2] == [0, 0],
          'look: "theme" again: no pictures, their names given back (%s %s)' % (ng[0], ng[1]))
th = {}
for ln in open(sys.argv[1], errors='replace'):
    m = re.search(r'ztgallery: theme (\w+) (-?\d+) \((\w+), (\d+) parts found\)', ln)
    if m:
        th[m.group(1)] = (int(m.group(2)), m.group(3), int(m.group(4)))
h, mi, b2, bd = th.get('heritage'), th.get('mine'), th.get('bad2'), th.get('bad')
check(h and mi and mi[0] == 0 and mi[1] == 'Mine' and mi[2] == h[2],
      'look: a theme of three lines in ~/.local/share/zenith/themes over Heritage ("base") has all of Heritage\'s parts (%s %s)' % (mi, h))
mn = looks.get('mine')
check(mn and mn['text'] == '334455', 'look: ... and its own text colour (%s; its window colour is the user\'s own '
      '@ztgallery line, which wins)' % (mn and mn['text']))
check(b2 and h and b2[0] == 0 and b2[2] == h[2] - 1,
      'look: a picture that is not a PNG is left out, that part drawn from the colours, the rest Heritage\'s (%s)' % (b2,))
check(bd and bd[0] == 0 and bd[1] == 'Bad', 'look: a theme that names itself as its base still loads (%s)' % (bd,))
import numpy as np
sys.path.insert(0, 'tools')
import ztmodel
def near(path, rgb):
    a = ztmodel.load_dump(path, int(sys.argv[2]), int(sys.argv[3]), 4)
    if a is None: return -1
    d = sum(np.abs((a >> s & 255) - (rgb >> s & 255)) for s in (16, 8, 0))
    return int((d <= 24).sum())
out = sys.argv[4]
t0, b0 = near(out + '/k-heritage.raw', 0x13A57B), near(out + '/k-heritage.raw', 0x7B13A5)
t1, b1 = near(out + '/k-deco.raw', 0x13A57B), near(out + '/k-deco.raw', 0x7B13A5)
check(t0 == 0 and b0 == 0 and t1 > 300 and b1 > 100,
      'look: a theme\'s title-active.png and border-active.png laid into its frame pictures: the active window\'s title '
      'bar and borders in their colours (%d and %d pixels; %d and %d without them)' % (t1, b1, t0, b0))
tg = []
for ln in open(sys.argv[1], errors='replace'):
    m = re.search(r'ztgallery: theme daylight 0 \(Daylight, \d+ parts found\) centre (\d) gadgets (\d+) (\d+) (\d+)', ln)
    if m:
        tg.append([int(x) for x in m.groups()])
check(len(tg) >= 2 and tg[0][0] == 1 and tg[-1][0] == 0 and all(a >= 128 for a in tg[0][1:]) and
      all(b == a - 128 - 20 for a, b in zip(tg[0][1:], tg[-1][1:])),     # (from the right: to a gadget's far edge, 20 on)
      'look: "title-align left" and "gadgets left": Daylight\'s title at the left, its gadgets as far from the left '
      'edge as they were from the right (%s)' % (tg[:1] + tg[-1:]))
sg = re.findall(r'ztgallery: theme slate 0 \(Slate, \d+ parts found\) centre (\d) gadgets (\d+) (\d+) (\d+)',
                open(sys.argv[1], errors='replace').read())
check(len(sg) >= 3 and tg and [int(x) for x in sg[-1]] == tg[0],
      'look: ... and only under Daylight, where they were chosen: Slate keeps its own places (%s)' % sg[-1:])
# the parts the kit did not find, by name, at each switch (a style's parts are drawn from the colours: not looked for)
ms_ = {}
for m in re.finditer(r'ztgallery: missing (\w+):([^\r\n]*)', open(sys.argv[1], errors='replace').read()):
    ms_.setdefault(m.group(1), []).append(set(m.group(2).split()))
own = [s - ms_['daylight'][0] for s in ms_.get('slate', [])] if ms_.get('daylight') else []
check(own and own[0] and all(p.startswith('button-') for p in own[0]),
      'look: Slate\'s own "button-style flat" counts: only its buttons are drawn without their pictures (%s)' %
      ' '.join(sorted(own[0]) if own else '?'))
sl, dl = th.get('slate'), th.get('daylight')    # (Slate's last: under the user's "button-style picture")
ts = near(out + '/k-slate.raw', 0x26313B) + near(out + '/k-slate.raw', 0x535E67)   # (the bands' ends: active, inactive)
check(sl and dl and sl[0] == 0 and sl[1] == 'Slate' and sl[2] == dl[2] and ts > 200,
      'look: the sample theme Slate (over Daylight, its own title bands and borders) has all of Daylight\'s parts '
      '(its buttons\' too, with "button-style picture") and its dark title bars (%s %s, %d pixels)' % (sl, dl, ts))
ms = st.get('mine')
check(ms and ms[4] == 5 and ms[0] == 0, 'look: a theme\'s own look line ("scrollbar-style thin") is its default, the user\'s '
      'lines still win (button-style picture) (%s)' % (ms and ms[:5]))
sys.exit(0 if ok else 1)
EOF
    [ $? = 0 ] || pass=0
    python3 tools/ztmodel.py png "$OUT/k-bg.raw" $W $H 4 "$OUT/zt-kit-backgrounds.png" >/dev/null 2>&1
fi
if [ -n "$ZT_SHOTS" ]; then mkdir -p "$ZT_SHOTS" && cp "$OUT"/zt-*.png "$ZT_SHOTS/"; fi
exit $((1 - pass))
