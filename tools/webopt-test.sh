#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith Web's options window (DESIGN D110, docs/d110-web-options.md 10) in FS-UAE through the cage rig: an A1200
# (68EC020) with 8 MB of fast RAM and 16 MB on Zorro III, Zenith installed as its package gives it
# (tools/zenith-install.sh), zenith-web and zenith-web-options, a pretend card of 640 x 256 (the screen the window
# must fit). As root: zenith-web shows a file:// page, Ctrl+O opens the options, the keys change the text size, the
# smallest text, the zoom and pictures (the browser told through its pipe lays the page out again), Undo puts the tab
# back, the Rendering tab (D119) shown, "This page" makes the home page, Esc closes. tools/webopt-check.py checks
# the programs' -v lines (the window's
# size, every control's place, each setting written and told), the settings file and the screenshots.
# Screenshots: OUT/wo-*.png, copied to ZT_SHOTS as webopt-*.png when set.
# usage: tools/webopt-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-wo-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-webopt.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
rm -f "$B/zenix.hdf"
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-web.zx" "$B/zenith-web-options.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/webopt-check.py script > "$D/s.txt" || exit 1
python3 tools/webopt-check.py serial > "$OUT/wo-script.txt" || exit 1
R=ports/netsurf/upstream/netsurf/resources
{
    echo "mkdir /root/wo"
    echo "write $D/s.txt /root/wo/s.txt"
    echo "write tools/tests/browser/local.html /root/wo/local.html"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    for p in zenith-web zenith-web-options; do
        echo "rm /bin/$p"; echo "write $B/$p.zx /bin/$p"; echo "sif /bin/$p mode 0100755"
    done
    echo "mkdir /usr/share/zenith-web"
    for f in default.css adblock.css quirks.css internal.css welcome.html credits.html licence.html; do
        echo "rm /usr/share/zenith-web/$f"; echo "write $R/$f /usr/share/zenith-web/$f"
        echo "sif /usr/share/zenith-web/$f mode 0100644"
    done
    echo "rm /usr/share/zenith-web/Messages"; echo "write ports/netsurf/gen/Messages /usr/share/zenith-web/Messages"
    echo "sif /usr/share/zenith-web/Messages mode 0100644"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py \
    fsuae/a1200-020-fast.fs-uae "$OUT/wo.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=3000 timeout -k 20 3100 python3 tools/shot.py "$OUT/wo.fs-uae" "$OUT/wo-script.txt" "$OUT/wo" \
    >"$OUT/shot.log" 2>&1
LA=$OUT/wo-serial-all.txt; tr -d '\r' < "$OUT/wo.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in general pages changed undone scripts privacy logins rendering; do
    debugfs -R "dump /root/wo/wo-$f.raw $OUT/wo-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/wo-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/wo-$f.raw" 640 256 4 "$OUT/wo-$f.png" >/dev/null 2>&1
done
grep -a -E 'zenith-web(-options)?: |ztgallery: (win|run)' "$LA" | sed 's/^/  /' | head -120
python3 tools/webopt-check.py check "$OUT" "$LA"
r=$?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/wo-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/webopt-$(basename "$f" .png | sed 's/^wo-//').png"; done
fi
exit $r
