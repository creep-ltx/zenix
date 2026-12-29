#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-settings, Zenith's settings (DESIGN D70 stage 12, docs/d70-zenith.md 28), in FS-UAE through the cage rig: an
# A1200 (68EC020) with 8 MB of fast RAM, Zenith installed as its package gives it (tools/zenith-install.sh), a pretend
# card of 800 x 600 at 32 bits, then 640 x 256. ztgallery -s starts the session and drives zenith-settings by keys:
#  - Appearance: the theme by its cards (Heritage, then Undercity, live: the session reads its settings again on
#    SIGHUP and every program draws again), the accent colour (live: its colour on the screen, the settings program's
#    own theme has it), the wallpaper a colour (the desktop's pixels), each written into ~/.config/zenith/settings
#  - Keyboard: the keymap German through /bin/keymap (CON_KEYMAP, /etc/keymap written); a key typed into the
#    pane's field gives the German character (z where the Swedish keymap gives y); the repeat
#  - Mouse: the speed (DPY_MOUSE at once, /etc/zdesk/mouse written, mouseprefs' file)
#  - Date & time (D73): the clock's zone, the long date, 12 hours and the week number written, the session's clock
#    follows without the theme published again; D121: daylight saving Off written, and root's zone and daylight saving
#    also the machine's (/etc/clock)
#  - Display: the card's sizes (screenprefs -l); a new size asks to be kept and goes back by itself (the revert)
#  - the search: typed letters show the matching settings of every pane
#  - screenshots at true size (ZT_SHOTS): settings-THEME-PANE.png, settings-640x256-*.png
# usage: tools/zsettings-test.sh            (ZENIX_SERIAL, ZENIX_OUT as the other tests; ZS_PART=main|card|big|pi|flicker
#        runs only that part)
cd "$(dirname "$0")/.." || exit 1
export ZENITH_THEMES="daylight heritage undercity"     # (these only: their places in the menu stay)
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zs-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zsettings.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-settings.zx" "$B/zenith-term.zx" "$B/zenith-view.zx" "$B/keymap.zx" \
    >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
rm -rf "$OUT/data"; mkdir -p "$OUT/data"
D=$OUT/data
printf '#!/bin/sh\n/bin/zenith-settings -v\n' > "$D/r-set.sh"
printf '#!/bin/sh\n/bin/zenith-settings -v mouse\n' > "$D/r-mouse.sh"
printf '#!/bin/sh\n/bin/zenith-settings -v display\n' > "$D/r-display.sh"
# the wallpaper a picture (the session's decoders: /lib/img/png), as the settings program writes it, the session told
printf '#!/bin/sh\necho wallpaper picture /usr/share/themes/daylight/art.png fill >> /.config/zenith/settings\npkill -HUP -x zenith\n' > "$D/r-pic.sh"
# raw keys: Right 0x4E, Left 0x4F, Down 0x4D, Up 0x4C, Return 0x44, Esc 0x45; Ctrl 0x63 (C-Down: the next pane);
# y/z's key 0x15, a 0x20, c 0x33
K() { printf 'key %s %s\nsleep %s\n' "$1" "${3:-}" "${2:-150}"; }
{
    printf 'session\nsleep 1500\nrun /bin/sh /root/zs/r-set.sh\nsleep 3500\n'
    printf 'moveto 790 590\ndump /root/zs/a-day.raw\n'
    K 0x4E 100                                  # the rows: the theme's cards
    printf 'arm\n'; K 0x4E 100; printf 'await\nsleep 1500\nmoveto 790 590\ndump /root/zs/a-her.raw\n'
    K 0x4D 100                                  # the accent: the first colour (blue)
    printf 'arm\n'; K 0x4E 100; printf 'await\nsleep 1500\nmoveto 790 590\ndump /root/zs/a-acc.raw\n'
    K 0x4D 100                                  # the wallpaper: Colour, then its second colour
    printf 'arm\n'; K 0x4E 100; printf 'await\nsleep 800\n'
    K 0x4D 100
    printf 'arm\n'; K 0x4E 100; printf 'await\nsleep 1500\nmoveto 790 590\ndump /root/zs/a-wall.raw\n'
    K 0x4C 100; K 0x4C 100; K 0x4C 100          # back to the cards: Undercity
    printf 'arm\n'; K 0x4E 100; printf 'await\nsleep 1500\nmoveto 790 590\ndump /root/zs/a-und.raw\n'
    K 0x4D 150 0x63                             # Display
    printf 'sleep 600\nmoveto 790 590\ndump /root/zs/d-und.raw\n'
    K 0x4D 150 0x63                             # Keyboard: German (sv -> gb -> de), then the field: "ac", Ctrl-A, z
    K 0x4F 1500; K 0x4F 1500
    K 0x4D 100; K 0x4D 100; K 0x4D 100; K 0x44 200; K 0x20 150; K 0x33 150; K 0x20 200 0x63; K 0x15 200; K 0x44 400
    printf 'moveto 790 590\ndump /root/zs/k-und.raw\n'
    K 0x4D 150 0x63                             # Mouse: the speed a step up
    K 0x4E 800
    printf 'moveto 790 590\ndump /root/zs/m-und.raw\n'
    K 0x4D 150 0x63                             # D73: Date & time: the zone Europe/Stockholm (five steps from UTC),
    K 0x4E 300; K 0x4E 300; K 0x4E 300; K 0x4E 300; K 0x4E 600   # D121: daylight saving Off; the long date, 12 hours,
    K 0x4D 100; K 0x4E 300; K 0x4E 600                           # the week number
    K 0x4D 100; K 0x4E 600; K 0x4D 100; K 0x4D 100; K 0x4E 600; K 0x4D 100; K 0x4D 100; K 0x4E 800
    printf 'moveto 790 590\ndump /root/zs/t-und.raw\n'
    K 0x4D 150 0x63; K 0x4D 150 0x63; K 0x4D 150 0x63; K 0x4D 150 0x63; K 0x4D 150 0x63   # About (D75: Passwords before it)
    printf 'sleep 600\nmoveto 790 590\ndump /root/zs/about-und.raw\n'
    K 0x20 100; K 0x33 300                      # "ac": the search
    printf 'moveto 790 590\ndump /root/zs/search-und.raw\n'
    K 0x45 300
    printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n'
} > "$D/s1.txt"
{   # Daylight's panes for the screenshots, the mouse pane by its name; the display's revert
    printf 'session\nsleep 1500\nrun /bin/sh /root/zs/r-mouse.sh\nsleep 3500\n'
    printf 'moveto 790 590\ndump /root/zs/m-day.raw\n'
    K 0x4D 150 0x63; K 0x4D 150 0x63; K 0x4D 150 0x63; K 0x4D 150 0x63; K 0x4D 150 0x63; K 0x4D 150 0x63   # Startup, then About (D75: Passwords before them)
    printf 'sleep 600\nmoveto 790 590\ndump /root/zs/start-day.raw\n'
    K 0x4D 150 0x63
    printf 'sleep 600\nmoveto 790 590\ndump /root/zs/about-day.raw\n'
    printf 'arm\nrun /bin/sh /root/zs/r-pic.sh\nawait\nwaitpixel 180 10 590 49668a 40\nsleep 200\nmoveto 790 590\ndump /root/zs/pic-day.raw\n'
    printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n'
} > "$D/s2.txt"
{   # 640 x 256: the settings window on the smallest screen
    printf 'session\nsleep 1500\nrun /bin/sh /root/zs/r-set.sh\nsleep 3500\nmoveto 630 250\ndump /root/zs/a-640.raw\n'
    K 0x4D 150 0x63; K 0x4D 150 0x63; K 0x4D 150 0x63
    printf 'sleep 600\nmoveto 630 250\ndump /root/zs/m-640.raw\n'
    printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n'
} > "$D/s3.txt"
{
    echo "mkdir /root/zs"
    for f in "$D"/*; do echo "write $f /root/zs/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
cat >"$OUT/zs-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send screenprefs -l; keymap\r
sleep 3
send ztgallery -fb 800x600x4 -s /root/zs/s1.txt\r
wait zenith: leaving 4500
sleep 8
send sync; echo zs-a-$((40+2))\r
wait zs-a-42 60
send cp /.config/zenith/settings /root/zs/settings-s1; echo theme daylight > /.config/zenith/settings\r
sleep 2
send ztgallery -fb 800x600x4 -s /root/zs/s2.txt\r
wait zenith: leaving 4500
sleep 8
send sync; echo zs-b-$((40+2))\r
wait zs-b-42 60
send ztgallery -fb 640x256x4 -s /root/zs/s3.txt\r
wait zenith: leaving 4500
sleep 8
send sync; cat /root/zs/settings-s1 /etc/keymap /etc/zdesk/mouse; keymap; echo zs-c-$((40+2))\r
wait zs-c-42 60
shot end
EOS
r=0
if [ -z "$ZS_PART" ] || [ "$ZS_PART" = main ]; then
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zs.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/zs.fs-uae" "$OUT/zs-script.txt" "$OUT/zs" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/zs-serial-all.txt; tr -d '\r' < "$OUT/zs.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in a-day a-her a-acc a-wall a-und d-und k-und m-und t-und about-und search-und m-day start-day about-day pic-day a-640 m-640; do
    debugfs -R "dump /root/zs/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in *-640) w=640 h=256;; *) w=800 h=600;; esac
    python3 tools/ztmodel.py png "$OUT/$f.raw" $w $h 4 "$OUT/$f.png" >/dev/null 2>&1
done
for f in /root/zs/settings-s1 /etc/keymap /etc/zdesk/mouse /etc/clock; do
    debugfs -R "dump $f $OUT/$(basename "$f").txt" "$B/zenix.hdf" >/dev/null 2>&1
done
grep -a 'zenith-settings: \|zenith: settings\|keymap\|desktop-card' "$LA" | sed 's/^/  /' | head -80
python3 tools/zsettings-check.py "$OUT" "$LA"
r=$?
fi
if [ -z "$ZS_PART" ] || [ "$ZS_PART" = card ]; then
# the display's sizes on a card with a Zenix driver (the emulated Picasso II+, as tools/card-test.sh zenith): the next
# size set from the Display pane and left unanswered (the size before comes back in 15 s), then set and kept (root:
# saved in /etc/screen)
CARD="graphics_card=picasso-ii+;graphics_card_memory=2048;window_width=800;window_height=600;zoom=auto"
printf 'session\nsleep 1500\nrun /bin/sh /root/zs/r-display.sh\nsleep 3500\n' > "$D/s4.txt"
{ K 0x4E 150; K 0x4E 150; K 0x4D 150; K 0x44 2600
  K 0x4C 150; K 0x4E 150; K 0x4D 150; K 0x44 1500; K 0x44 1200
  printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n'; } >> "$D/s4.txt"
debugfs -w -R "write $D/s4.txt /root/zs/s4.txt" "$B/zenix.hdf" >/dev/null 2>&1
cat >"$OUT/zc-script.txt" <<'EOS'
wait zenix:/# 180
sleep 2
send screenprefs -l | grep desktop-card; echo zc-a-$((40+2))\r
wait zc-a-42 30
send ztgallery -s /root/zs/s4.txt\r
wait zenith: leaving 2400
sleep 8
send sync; grep desktop-card /etc/screen; echo zc-end-$((40+2))\r
wait zc-end-42 30
shot end
EOS
ZENIX_FSUAE_SET="$CARD;cpu=68020;fast_memory=4096;zorro_iii_memory=16384" ZENIX_BUILD="$B" \
    python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/zc.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=2400 timeout -k 20 2600 python3 tools/shot.py "$OUT/zc.fs-uae" "$OUT/zc-script.txt" "$OUT/zc" \
    >"$OUT/shot-zc.log" 2>&1
LC=$OUT/zc-serial-all.txt; tr -d '\r' < "$OUT/zc.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LC"
grep -a "zenith-settings: \|desktop-card\|card's desktop" "$LC" | sed 's/^/  /' | head -30
python3 tools/zsettings-check.py --card "$LC" || r=1
fi
if [ -z "$ZS_PART" ] || [ "$ZS_PART" = big ]; then
# a big screen (the partner's PiStorm HDMI is 1600 x 1200): a pretend card of 1600 x 1200 with the desktop's scale
# auto (D66 would double it into 800 x 600): the session sets 1x and the kit's automatic scale is 1.5x; the screenshot
printf 'session\nsleep 2000\nrun /bin/sh /root/zs/r-set.sh\nsleep 6000\nmoveto 1590 1190\ndump /root/zs/big.raw\n' > "$D/s7.txt"
printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n' >> "$D/s7.txt"
debugfs -w -R "write $D/s7.txt /root/zs/s7.txt" "$B/zenix.hdf" >/dev/null 2>&1
cat >"$OUT/zb-script.txt" <<'EOS'
wait zenix:/# 180
sleep 2
send ztgallery -fb 1600x1200x4 -s /root/zs/s7.txt\r
wait zenith: leaving 3000
sleep 8
send sync; echo zb-end-$((40+2))\r
wait zb-end-42 30
shot end
EOS
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=65536" ZENIX_BUILD="$B" \
    python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/zb.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=3000 timeout -k 20 3200 python3 tools/shot.py "$OUT/zb.fs-uae" "$OUT/zb-script.txt" "$OUT/zb" \
    >"$OUT/shot-zb.log" 2>&1
LB=$OUT/zb-serial-all.txt; tr -d '\r' < "$OUT/zb.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LB"
debugfs -R "dump /root/zs/big.raw $OUT/big.raw" "$B/zenix.hdf" >/dev/null 2>&1
python3 tools/ztmodel.py png "$OUT/big.raw" 1600 1200 4 "$OUT/big.png" >/dev/null 2>&1
grep -a "zenith-settings: window\|desktop's scale\|RTG screen\|at scale" "$LB" | sed 's/^/  /' | head
python3 tools/zsettings-check.py --big "$OUT" "$LB" || r=1
fi
if [ -z "$ZS_PART" ] || [ "$ZS_PART" = pi ]; then
# the PiStorm's VideoCore driver on a pretend Pi (a kernel built with CARDTEST=1, as tools/rtg-test.sh pi): with no
# desktop-card line, displayd-zenith takes the HDMI's own size (sharp: no stretching by the HVS), at 1600 x 1200,
# 1920 x 1080 and 1280 x 720 (7 MB of picture memory, the test driver's most: 16 bits); the Display pane marks it the
# sharpest
PB=$OUT/build-pi
tools/seed-make.sh -s BUILD="$PB" DIWV=0x38 CARDTEST=1 "$PB/zenix.adf" "$PB/zenix.hdf" "$PB/displayd-zenith.zx" \
    "$PB/ztgallery.zx" "$PB/zenith.zx" "$PB/zenith-settings.zx" >"$OUT/build-pi.log" 2>&1 ||
    { echo "FAIL build (CARDTEST):"; grep -v 'RWX permissions' "$OUT/build-pi.log" | tail -15; exit 1; }
tools/zenith-install.sh "$PB/zenix.hdf" "$PB" || { echo "FAIL zenith-install (pi)"; exit 1; }
e2fsck -fy "$PB/zenix.hdf" >/dev/null 2>&1; resize2fs "$PB/zenix.hdf" 64M >/dev/null 2>&1
printf 'session\nsleep 2000\nrun /bin/sh /root/zs/r-display.sh\nsleep 6000\n' > "$D/s8.txt"
printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n' >> "$D/s8.txt"
{
    echo "mkdir /root/zs"
    for f in "$D"/r-display.sh "$D"/s8.txt; do echo "write $f /root/zs/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $PB/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} | debugfs -w -f - "$PB/zenix.hdf" >/dev/null 2>&1
for sz in 1600x1200 1920x1080 1280x720; do
    cp "$PB/zenix.hdf" "$OUT/pi-$sz.hdf"
    cat >"$OUT/zp-$sz-script.txt" <<EOS
wait zenix:/# 180
sleep 1
send echo quit > /tmp/c0; dpytest -pi ${sz}x7 -f /tmp/c0; /sbin/gfxcard; echo zp-a-\$((40+2))\r
wait zp-a-42 60
send ztgallery -s /root/zs/s8.txt\r
wait zenith: leaving 3000
sleep 8
send echo zp-end-\$((40+2))\r
wait zp-end-42 30
shot end
EOS
    ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=65536" ZENIX_BUILD="$PB" \
        python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/zp-$sz.fs-uae" || exit 1
    sed -i "s|$PB/zenix.hdf|$OUT/pi-$sz.hdf|" "$OUT/zp-$sz.fs-uae"
    ZOOMOUT=0 SHOT_LIMIT=3000 timeout -k 20 3200 python3 tools/shot.py "$OUT/zp-$sz.fs-uae" "$OUT/zp-$sz-script.txt" \
        "$OUT/zp-$sz" >"$OUT/shot-zp-$sz.log" 2>&1
    LP=$OUT/zp-$sz-serial.txt; tr -d '\r' < "$OUT/zp-$sz.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LP"
    grep -a "card's desktop\|zenith-settings: window\|zenith-settings: size\|output's own" "$LP" | sed 's/^/  /' | head
    python3 tools/zsettings-check.py --pi "$sz" "$LP" || r=1
done
fi
if [ -z "$ZS_PART" ] || [ "$ZS_PART" = flicker ]; then
# no flicker (D70 29): one change redraws only what changed, in one batch. The Mouse pane at 800 x 600; the server's
# pixels pushed onto the card counted (DPY_STAT bit 3, ztgallery's stat) for: the focus onto the first row, the focus
# one row down, one choice changed (Buttons), changed back, the pointer over two rows (hover) and away. A change that
# pushes a quarter of the window or more fails (before D70 29: the whole window, and the whole screen at a hover).
{ printf 'session\nsleep 1500\nrun /bin/sh /root/zs/r-mouse.sh\nsleep 3500\nmoveto 790 590\nsleep 200\nstat start\n'
  K 0x4E 300; printf 'stat focus\n'
  K 0x4D 300; printf 'stat down\n'
  K 0x4D 300; printf 'stat down2\n'
  K 0x4E 300; printf 'stat change\n'
  K 0x4F 300; printf 'stat back\n'
  printf 'info\nmoveto 400 250\nsleep 300\nstat hover1\nmoveto 400 290\nsleep 300\nstat hover2\n'
  printf 'moveto 790 590\nsleep 300\nstat away\n'
  printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 600\nquit\n'; } > "$D/s9.txt"
debugfs -w -R "write $D/s9.txt /root/zs/s9.txt" "$B/zenix.hdf" >/dev/null 2>&1
cat >"$OUT/zf-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send ztgallery -fb 800x600x4 -s /root/zs/s9.txt\r
wait zenith: leaving 3000
sleep 8
send echo zf-end-$((40+2))\r
wait zf-end-42 30
shot end
EOS
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zf.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=3000 timeout -k 20 3200 python3 tools/shot.py "$OUT/zf.fs-uae" "$OUT/zf-script.txt" "$OUT/zf" \
    >"$OUT/shot-zf.log" 2>&1
LF=$OUT/zf-serial-all.txt; tr -d '\r' < "$OUT/zf.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LF"
grep -a "ztgallery: bench\|zenith-settings: window" "$LF" | sed 's/^/  /' | head -20
python3 tools/zsettings-check.py --flicker "$LF" || r=1
fi
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in a-day:daylight-appearance a-her:heritage-appearance a-acc:heritage-accent a-wall:heritage-wallpaper \
             a-und:undercity-appearance d-und:undercity-display k-und:undercity-keyboard m-und:undercity-mouse \
             about-und:undercity-about search-und:undercity-search m-day:daylight-mouse start-day:daylight-startup about-day:daylight-about \
             pic-day:daylight-picture big:1600x1200-appearance \
             a-640:640x256-appearance m-640:640x256-mouse; do
        [ -s "$OUT/${f%%:*}.png" ] && cp "$OUT/${f%%:*}.png" "$ZT_SHOTS/settings-${f#*:}.png"
    done
fi
exit $r
