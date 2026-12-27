#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's session (DESIGN D70 stage 6, docs/d70-zenith.md 22) in FS-UAE through the cage rig: an A1200 (68EC020) with
# 8 MB of fast RAM, its image given Zenith as the package gives it (tools/zenith-install.sh: the server, the drop-ins,
# the themes, /bin/zenith, the launcher's programs). ztgallery -s (display/test/ztgallery.c) makes a pretend card of
# 800 x 600 at 32 bits, starts /bin/zenith -v and opens the gallery's three windows as a client; zenith places and
# frames them. Then, by keys and the mouse as a user would:
#  - the screen in Daylight (the gradient wallpaper), every pixel the model draws compared with tools/zsmodel.py's
#    (the wallpaper, the windows' frames, gadgets and shadows, the panel's line): the session composes it right
#  - Amiga+Space opens the Zenith menu (by the keyboard), its Theme sub-menu switches to Heritage (its tile), then to
#    Undercity: each compared with the model again; back to Daylight; every theme's pictures come from its pack.1x
#    (D70 stage 9: no PNG decoded, no ~/.cache/zenith/THEME.1x made); ~/.config/zenith/settings names the theme
#  - Amiga+Left moves the focused window, Amiga+M minimises it: compared with the model again (the shadows' old places
#    pushed: what 21.5's first try lost)
#  - Amiga+Tab (twice: the minimised one comes back first) focuses Controls; the keyboard menus walk to its Edit menu and pick Paste: the
#    program gets EV_MENU 1 2 (DPY_MENU's menus through the panel)
#  - the right button held over a window: the menus at the panel; dragged onto the Zenith menu's Terminal and let go:
#    a terminal starts (a new window placed by the session)
#  - Amiga+R opens the launcher; "files" typed and Return: the Files program starts from its .app file
#  - the Zenith menu's Log out: the session ends (its keys typed in one burst with Amiga+Space: held for the menu)
#  - D70 stage 7: the session twice more, on a card of 16 bits in the Picasso II's order (R5G6B5PC) and on one of 8
#    bits (the deep screen dithered into the fixed palette), Daylight and Undercity in each, compared with the model
#    (at 8 bits every pixel's palette index)
# Screenshots (the card's pixels at true size): OUT/zs-THEME-800x600.png (and -16, -8), copied to ZT_SHOTS when set.
# usage: tools/zsession-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENITH_THEMES="daylight heritage undercity"     # (these only: their places in the menu stay)
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zs-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zs.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
W=800 H=600
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-term.zx" >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }

# the raw keys: Space 0x40, Tab 0x42, Return 0x44, Esc 0x45, Up 0x4C, Down 0x4D, Right 0x4E, R 0x13; the left Amiga
# key 0x66 held around a key
cat >"$OUT/s.txt" <<'EOS'
session
icons
gallery
shown 4
sleep 300
moveto 760 560
dump /root/zs/s1.raw
key 0x4F 0x66
sleep 200
key 0x37 0x66
sleep 300
dump /root/zs/s1b.raw
key 0x40 0x66
sleep 200
dump /root/zs/s2.raw
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
key 0x4D
arm
key 0x44
await
sleep 300
moveto 760 560
dump /root/zs/s3.raw
key 0x40 0x66
sleep 200
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
key 0x4D
key 0x4D
arm
key 0x44
await
sleep 300
moveto 760 560
dump /root/zs/s4.raw
key 0x40 0x66
sleep 200
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
arm
key 0x44
await
sleep 300
moveto 760 560
dump /root/zs/s5.raw
moveto 245 345
left 1
left 0
sleep 100
key 0x40 0x66
sleep 100
key 0x4E
sleep 100
key 0x4E
sleep 100
key 0x4D
key 0x4D
key 0x44
sleep 100
moveto 400 300
right 1
sleep 50
moveto 30 12
sleep 100
moveto 30 52
sleep 50
right 0
sleep 1500
key 0x13 0x66
sleep 300
moveto 760 560
dump /root/zs/s6.raw
key 0x23
key 0x17
key 0x28
key 0x12
key 0x21
sleep 50
key 0x44
sleep 600
setline panel-position bottom
setline panel-height 26
hupsession
sleep 1800
key 0x40 0x66
sleep 300
key 0x45
sleep 200
setline panel-position top
setline panel-height auto
hupsession
sleep 1800
run /bin/sh -c ps>/root/zs/ps.txt
sleep 300
moveto 30 12
left 1
left 0
sleep 100
key 0x45
sleep 100
moveto 760 560
gadgets sh
setline theme heritage
arm
hupsession
await
sleep 300
gadgets sh
setline theme daylight
arm
hupsession
await
sleep 300
gadgets sh
sleep 800
info
raw 66 40 C0 E6 4C CC 44 C4
sleep 600
EOS
# D70 stage 7: the session again on a card of 16 bits in the Picasso II's order (R5G6B5PC: Daylight, then Undercity
# by the menu) and of 8 bits (the deep screen dithered: Undercity, the setting the 16-bit run left, then Daylight)
cat >"$OUT/s16.txt" <<'EOS'
session
gallery
icons
shown 4
sleep 300
moveto 760 560
dump /root/zs/p1.raw
key 0x40 0x66
sleep 200
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
key 0x4D
key 0x4D
arm
key 0x44
await
sleep 300
moveto 760 560
dump /root/zs/p2.raw
key 0x40 0x66
sleep 100
key 0x4C
key 0x44
sleep 600
EOS
cat >"$OUT/s8.txt" <<'EOS'
session
gallery
icons
shown 4
sleep 300
moveto 760 560
dump /root/zs/q1.raw
key 0x40 0x66
sleep 200
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
arm
key 0x44
await
sleep 300
moveto 760 560
dump /root/zs/q2.raw
key 0x40 0x66
sleep 200
key 0x4D
key 0x4D
key 0x4D
sleep 100
key 0x4E
key 0x4D
arm
key 0x44
await
sleep 300
moveto 760 560
dump /root/zs/q3.raw
key 0x40 0x66
sleep 100
key 0x4C
key 0x44
sleep 600
EOS
printf '# the user\x27s own line, kept when the theme is written\ntheme daylight\n' > "$OUT/settings.in"
{
    echo "mkdir /.config"; echo "mkdir /.config/zenith"
    echo "write $OUT/settings.in /.config/zenith/settings"
    echo "mkdir /root/zs"
    echo "write $OUT/s.txt /root/zs/s.txt"
    echo "write $OUT/s16.txt /root/zs/s16.txt"; echo "write $OUT/s8.txt /root/zs/s8.txt"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} | debugfs -w -f - "$B/zenix.hdf" >/dev/null 2>&1

cat >"$OUT/zs-script.txt" <<EOS
wait zenix:/# 150
sleep 2
send ztgallery -fb ${W}x${H}x4 -s /root/zs/s.txt\r
wait zenith: leaving 2400
sleep 8
send sync; echo zs-a-\$((40+2))\r
wait zs-a-42 60
send ztgallery -fb ${W}x${H}x2p -s /root/zs/s16.txt\r
wait zenith: leaving 1200
sleep 8
send sync; echo zs-b-\$((40+2))\r
wait zs-b-42 60
send ztgallery -fb ${W}x${H}x1 -s /root/zs/s8.txt\r
wait zenith: leaving 1200
sleep 8
send sync; echo zs-end-\$((40+2))\r
wait zs-end-42 60
shot end
EOS
# (24 MB: with less than 14 MB free the session leaves the theme's art out of the wallpaper, desk.c desk_art, and the model draws it)
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/zs.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=4800 timeout -k 20 4900 python3 tools/shot.py "$OUT/zs.fs-uae" "$OUT/zs-script.txt" "$OUT/zs" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zs-serial-all.txt; tr -d '\r' < "$OUT/zs.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
L=$OUT/zs-serial.txt; sed '/zs-a-42/q' "$LA" > "$L"   # (the 32-bit run's part; the 16- and 8-bit runs after it)
sed -n '/zs-a-42/,/zs-b-42/p' "$LA" > "$OUT/zs-serial-16.txt"; sed -n '/zs-b-42/,$p' "$LA" > "$OUT/zs-serial-8.txt"

NAPPS=$(ls display/zenith/apps/*.app | wc -l)       # (the launcher's programs: every .app the package ships)
grep -aq "zenith: running, theme daylight, [0-9]* keys, $NAPPS programs, drag outline" "$L"
check "zenith started on the deep screen: the theme, the keys file, the launcher's $NAPPS programs, outline drags on a 68020" $?
grep -aq 'ztgallery: session [0-9]* themed' "$L"
check "the session's theme reached its client (DPYS_THEME)" $?
[ "$(grep -ac 'zenith: window [0-9]* "\(Controls\|Files\|Settings\|Places\)"' "$L")" -ge 4 ]
check "the session placed the client's four windows (EV_WM_NEW)" $?
for f in s1 s1b s2 s3 s4 s5 s6 p1 p2 q1 q2 q3; do debugfs -R "dump /root/zs/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1; done
debugfs -R "cat /.config/zenith/settings" "$B/zenix.hdf" >"$OUT/settings.txt" 2>/dev/null     # (root's home is /)
k=0
for d in s1:daylight s3:heritage s4:undercity; do
    f=${d%%:*} t=${d#*:}
    r=$(python3 tools/zsmodel.py check "$L" "/root/zs/$f.raw" "$OUT/$f.raw" display/zt/themes $W $H 4 \
        --png "$OUT/zs-$t-${W}x$H.png")
    echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 the session in $t: /"
    case "$r" in PASS*) ;; *) pass=0;; esac
done
r=$(python3 tools/zsmodel.py check "$L" /root/zs/s1b.raw "$OUT/s1b.raw" display/zt/themes $W $H 4 --png "$OUT/zs-moved.png")
echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 a window moved by Amiga+Left and another minimised by Amiga+M (where their shadows were pushed again): /"
case "$r" in PASS*) ;; *) pass=0;; esac
r=$(python3 tools/zsmodel.py check "$L" /root/zs/s5.raw "$OUT/s5.raw" display/zt/themes $W $H 4 --png "$OUT/zs-cached.png")
echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 Daylight again: /"
case "$r" in PASS*) ;; *) pass=0;; esac
r=$(python3 tools/zsmodel.py check "$L" /root/zs/s2.raw "$OUT/s2.raw" display/zt/themes $W $H 4 --png "$OUT/zs-menu.png")
echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 the Zenith menu open (the rest of the screen unchanged): /"
case "$r" in PASS*) ;; *) pass=0;; esac
for d in p1:daylight:2p:16 p2:undercity:2p:16 q1:undercity:1:8 q2:daylight:1:8 q3:heritage:1:8; do
    IFS=: read -r f t b n <<<"$d"
    r=$(python3 tools/zsmodel.py check "$OUT/zs-serial-$n.txt" "/root/zs/$f.raw" "$OUT/$f.raw" display/zt/themes $W $H "$b" \
        --png "$OUT/zs-$t-${W}x$H-$n.png")
    echo "$r" | sed "s/^\(PASS\|FAIL\) /\1 the session at $n bits$([ "$n" = 8 ] && echo ', dithered') in $t: /"
    case "$r" in PASS*) ;; *) pass=0;; esac
done
python3 tools/ztmodel.py png "$OUT/s6.raw" $W $H 4 "$OUT/zs-launcher-${W}x$H.png" >/dev/null 2>&1
[ -s "$OUT/zs-launcher-${W}x$H.png" ]
check "the launcher open (Amiga+R) with its programs' icons: a screenshot (zs-launcher-${W}x$H.png)" $?
[ "$(grep -ac 'ztgallery: icons 43 of 43 found' "$LA")" = 3 ]
check "the Places window (the kit's grid) found every one of the theme's 43 icons at 16 and 32 in each run" $?
grep -aq 'zenith: menu -1 at ' "$L"
check "Amiga+Space opened the Zenith menu (the keys file's menu)" $?
grep -aq 'zenith: pick zenith 3 1' "$L" && grep -aq 'zenith: pick zenith 3 2' "$L" && grep -aq 'zenith: pick zenith 3 0' "$L" &&
    grep -q '^theme heritage' "$OUT/settings.txt" && grep -q "^# the user's own line" "$OUT/settings.txt" &&
    [ "$(grep -c '^theme' "$OUT/settings.txt")" = 1 ] && [ "$(grep -ac 'ztgallery: await themed' "$L")" = 5 ]
check "its Theme sub-menu switched to Heritage, Undercity and back to Daylight; the setting says so (Heritage, the 8-bit run's last), the user's other line kept" $?
! debugfs -R "ls -l /.cache/zenith" "$B/zenix.hdf" 2>/dev/null | grep -q '\.1x' &&
    ! grep -aq 'pack.1x is for another theme file\|the theme.s pack: .* is damaged' "$LA" &&
    [ "$(grep -acE 'published in|style sent again' "$LA")" -ge 9 ]
check "every theme came from its pack.1x (D70 stage 9: no PNG decoded, so no ~/.cache/zenith/THEME.1x made)" $?
grep -aq 'ztgallery: menu Controls 1 2' "$L"
check "the panel showed the focused program's menus (DPY_MENU) and a pick reached it (EV_MENU: Edit, Paste)" $?
grep -aq 'zenith: pick zenith 1 -1' "$L" && grep -aq 'zenith: run zenith-term' "$L"
check "the right button held over a window opened the menus at the panel; let go on Terminal: zenith-term started" $?
# D112 step 6: "panel-position bottom" and "panel-height 26", SIGHUP: the panel at the screen's bottom, the Zenith menu
# opening above it; then back at the top
by=$((H - 26))
grep -aq "zenith: panel 26 high at $by" "$L" &&
    awk -v by=$by '/zenith: panel 26 high at/{f=1} f && /zenith: menu -1 at /{if ($6 + $8 == by) ok=1; exit} END{exit !ok}' "$L" &&
    awk '/zenith: panel 26 high at/{f=1} f && /zenith: panel [0-9]+ high at 0/{ok=1} END{exit !ok}' "$L"
check "panel-position bottom and panel-height 26 (SIGHUP): the panel 26 high at the bottom, the Zenith menu above it; back at the top after" $?
grep -aq 'zenith: settings read again, the style sent again (no pictures)' "$L"
check "D112 step 11: the panel's look lines changed alone: the style sent again without making a picture" $?
# found on the PiStorm (2026-12-22): a menu opened by a click took no keys (Esc left it open); a program the menus
# start had a "sh -c" as its parent for its whole life (62 KB; Zenix has no exec); a window that changes its size
# with the theme (the terminal's cells) crept left at every switch (its inside re-aligned to 8 pixels each time)
sed -n '/ztgallery: run \/bin\/sh/,$p' "$L" | awk '/zenith: menu -1 at /{o=1; next} o && /zenith: menu closed/{c=1} o && /ztgallery: gadget/{exit} END{exit !(o && c)}'
check "a click on the Zenith menu's title left it open; Esc closed it (its keys taken as by the keyboard's menu)" $?
debugfs -R "cat /root/zs/ps.txt" "$B/zenix.hdf" 2>/dev/null >"$OUT/ps.txt"
zp=$(awk '$NF=="zenith"{print $1}' "$OUT/ps.txt"); tp=$(awk '$NF=="zenith-term"{print $2; exit}' "$OUT/ps.txt")
[ -n "$zp" ] && [ "$tp" = "$zp" ]
check "the menu's Terminal started without a shell between (zenith-term's parent is zenith $zp: $tp)" $?
xs=$(sed -n 's/^ztgallery: frame sh \(-\?[0-9]*\) .*/\1/p' "$L" | tr '\n' ' ')
set -- $xs; [ $# = 3 ] && [ "$1" = "$2" ] && [ "$2" = "$3" ]
check "Heritage and back to Daylight (the terminal's cells and window resized each time): it kept its place (x: $xs)" $?
grep -aq "zenith: launcher open, $NAPPS programs" "$L" && grep -aq 'zenith: run zenith-files' "$L"
check "Amiga+R opened the launcher; \"files\" and Return started Files from its .app file" $?
grep -aq 'zenith: pick zenith 7 -1' "$L" && grep -aq 'zenith: leaving' "$L"
check "Log out ended the session (Amiga+Space, Up and Return in one burst with the terminal focused: the server held Up and Return for the menu, DPYK_HOLD)" $?
grep -a 'zenith: connected in\|zenith: theme .* published in\|ztgallery: await \|zenith: menu drawn in\|ztgallery: open 0' "$LA" | sed 's/^/  /'
if [ -n "$ZT_SHOTS" ]; then mkdir -p "$ZT_SHOTS" && cp "$OUT"/zs-*.png "$ZT_SHOTS/"; fi
exit $((1 - pass))
