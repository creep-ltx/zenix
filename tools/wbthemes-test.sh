#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's Workbench themes and their machinery (DESIGN D122, docs/d122-workbench-themes.md 4) in FS-UAE through the
# cage rig: an A1200 (68EC020) with 8 MB of fast RAM, Zenith installed as its package gives it
# (tools/zenith-install.sh), a pretend card of 800 x 600 at 32 bits, then 640 x 256. ztgallery -s starts the session
# and drives it; tools/wbthemes-check.py checks the session's and the gallery's lines:
#  - each theme published from its pack (no PNG decoded), its 43 icons found, its gadgets where
#    the theme puts them (RM_GADGETS: close at the left; front and back, or zoom and depth, or iconify, zoom and depth
#    at the right; the size gadget in the bottom right corner), the gallery's widgets (a screenshot)
#  - WB 1.3: the to-back gadget sends a window to the back, the to-front gadget brings it back (RM_WINS' order)
#  - WB 4.x: the depth gadget sends the front window back, and again brings it to the front; iconify hides a window
#    and puts its icon on the desktop (a screenshot), a double click on the icon brings it back; window-gadgets
#    "|close,depth" (SIGHUP) moves close to the right and hides iconify and zoom; panel-menus held: the panel's title
#    instead of the menus, the menus shown while the right button is held and hidden after
#  - each theme with programs open (Settings, Files, a terminal, the archiver with its Open dialog) at 800 x 600 and 640 x 256:
#    the screenshots OUT/wb-THEME-desk-WxH.png (and OUT/wb-THEME-gallery.png, OUT/wb-wb4-iconified.png), copied to
#    ZT_SHOTS when it is set
#  - D123 (first run): an older settings file with Go 18, Go Mono 18 and a red accent set under Daylight; WB 1.3 chosen
#    (as Settings does: the theme line, SIGHUP) shows its own Classic face and accent, Daylight again the user's, and
#    the file keeps them as "[daylight] ..." lines (screenshots OUT/wb-d123-*.png)
# W2K, Platinum, NeXTSTEP, CDE, GEM, Warp and BeOS (docs/zenith-themes.md 7) are run the same way, W2K and Platinum once more with panel-menus window (d122 3.9):
# the row of titles in the frame, its menus by the mouse, the keyboard and the right button, maximised, taken away.
# usage: tools/wbthemes-test.sh [THEME...]   (ZENIX_SERIAL, ZENIX_OUT as the other tests; WB_THEMES="wb13 ..." only those;
#        WB_D123=0 without the fonts run)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-wb-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-wb.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
THEMES=${*:-${WB_THEMES:-wb13 wb3 wb4 w2k platinum nextstep cde gem warp beos}}
case " $THEMES " in *" wb13 "*) ;; *) export WB_D123=0;; esac      # (D123's run goes with WB 1.3's)
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-term.zx" "$B/zenith-files.zx" "$B/zenith-settings.zx" "$B/zenith-archive.zx" \
    >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
ZENITH_THEMES="daylight $THEMES" tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 320M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/wbthemes-check.py data "$D" || exit 1
runs=""
if [ "${WB_D123:-1}" != 0 ]; then       # (D123: the fonts run first)
    python3 tools/wbthemes-check.py script daylight fonts 800 600 > "$D/s-daylight-fonts.txt" || exit 1
    runs="daylight:fonts:800:600"
fi
for th in $THEMES; do
    python3 tools/wbthemes-check.py script "$th" gallery 800 600 > "$D/s-$th-gallery.txt" || exit 1
    python3 tools/wbthemes-check.py script "$th" desk 800 600 > "$D/s-$th-desk-800x600.txt" || exit 1
    python3 tools/wbthemes-check.py script "$th" desk 640 256 > "$D/s-$th-desk-640x256.txt" || exit 1
    case $th in w2k|platinum)           # (panel-menus window: the menus' titles in the frames)
        python3 tools/wbthemes-check.py script "$th" menus 800 600 > "$D/s-$th-menus.txt" || exit 1
        runs="$runs $th:menus:800:600";;
    esac
    [ -n "$WB_MENUSONLY" ] && continue    # (while working on them; the count of runs is then said wrong)
    runs="$runs $th:gallery:800:600 $th:desk-800x600:800:600 $th:desk-640x256:640:256"
done
{
    echo "mkdir /root/wb"
    for f in "$D"/*; do [ -d "$f" ] || echo "write $f /root/wb/$(basename "$f")"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
{
    echo "wait zenix:/# 150"
    echo "sleep 2"
    n=0
    for r in $runs; do
        IFS=: read -r th what w h <<<"$r"
        if [ "$what" = fonts ]; then
            echo "send mkdir -p /.config/zenith; cp /root/wb/settings-d123 /.config/zenith/settings\\r"
        else
            echo "send mkdir -p /.config/zenith; echo theme $th > /.config/zenith/settings\\r"
        fi
        echo "sleep 2"
        echo "send echo wb-run-\$((40+2)) $th $what; ztgallery -fb ${w}x${h}x4 -s /root/wb/s-$th-$what.txt\\r"
        echo "wait zenith: leaving 4500"
        echo "sleep 8"
        n=$((n + 1))
        echo "send sync; echo wb-$n-\$((40+2))\\r"
        echo "wait wb-$n-42 60"
        [ "$what" = fonts ] && echo "send cp /.config/zenith/settings /root/wb/d123-settings; sync\\r" && echo "sleep 3"
    done
    echo "send sync; echo wb-end-\$((40+2))\\r"
    echo "wait wb-end-42 60"
    echo "shot end"
} > "$OUT/wb-script.txt"
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/wb.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=16000 timeout -k 20 16100 python3 tools/shot.py "$OUT/wb.fs-uae" "$OUT/wb-script.txt" "$OUT/wb" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/wb-serial-all.txt; tr -d '\r' < "$OUT/wb.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
debugfs -R "ls -l /root/wb" "$B/zenix.hdf" 2>/dev/null | awk '{print $NF}' | grep '\.raw$' | while read -r f; do
    debugfs -R "dump /root/wb/$f $OUT/$f" "$B/zenix.hdf" >/dev/null 2>&1
    case $f in *640x256*) w=640 h=256;; *) w=800 h=600;; esac
    python3 tools/ztmodel.py png "$OUT/$f" $w $h 4 "$OUT/wb-${f%.raw}.png" >/dev/null 2>&1
done
grep -a 'wb-run-42 \|zenith: running\|zenith: window .* iconified\|zenith: icon \|zenith: panel menus\|ztgallery: \(gadget\|frame\|order\|gadclick\|icons\|no \)' \
    "$LA" | sed 's/^/  /' | head -200
debugfs -R "dump /root/wb/d123-settings $OUT/d123-settings" "$B/zenix.hdf" >/dev/null 2>&1
python3 tools/wbthemes-check.py check "$OUT" "$LA" $THEMES
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/wb-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/"; done
    cp "$LA" "$ZT_SHOTS/wb-serial.txt"
fi
exit $r
