#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith Web's external rendering (DESIGN D119, docs/d119-remote-render.md 10) in FS-UAE through the cage rig: an
# A1200 (68EC020) with 8 MB of fast RAM and 16 MB on Zorro III, FS-UAE's A2065 (slirp), Zenith installed as its
# package gives it, a pretend card of 1024 x 640. On the PC: zenith-render (remote/, built now) with Firefox and the
# test pages (remote/testdata) on two free ports, a token made for the run. On the Amiga, as root: the settings say
# render every and render-servers names the PC (10.0.2.2); zenith-web hands the page to zenith-web-remote, which pings
# the server, sends its proof and shows the page; a click into the text field and typing (local, then Return: the
# page's script sets the title), the pointer over a link (the status line), Space and Ctrl+Up (scrolls), a click on
# the link (the second page), F7 (the page back in zenith-web). The pages are 127.0.0.1 addresses: the server's
# Firefox opens them on the PC (the Amiga's own zenith-web, after F7, cannot: only the hand-over is checked). tools/render-check.py checks the programs' -v lines,
# the screenshots and the server's log, and says the frames' times and bytes (an emulator's figures).
# RT_SITE=URL: a second boot (64 MB on Zorro III) shows that live site externally, then natively (F7), and keeps
# Firefox's own picture (OUT/rt-site-firefox.png): the side-by-side pictures (GET only). RT_ONLY=site: that boot alone.
# RT_CPU=68060 (or 68030, 68040): the card boots with that CPU (an emulator's upper figure, D124).
# RT_CHIP=1: a boot on the chipset's screen (no card, 4 MB of fast RAM): the test page in mode 1 (OUT/rc-chip.png);
# RT_ONLY=chip: that boot alone.
# (D124, docs/d124-remote-full.md 12) A second boot, always (RT_ONLY=files: that boot alone): remote/testdata/files.html
# sealed (render-encrypt auto: private on a 68020), Ctrl+C and Ctrl+V through the page, keys a page gets, a 512 KB
# download (its sha256 on the Amiga against the PC's), a file sent from the chooser to the page's file field; then
# remote/testdata/demo.html 40 s at render-scale 1, at 2, and at 2 with ADPCM sound: the pictures a second and the
# sound's pieces.
# Screenshots: OUT/rt-*.png, copied to ZT_SHOTS as render-*.png when set.
# usage: tools/render-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests; needs Go and Firefox)
cd "$(dirname "$0")/.." || exit 1
# In tools/check.sh's STOCK list (slirp lags the emulated clock by seconds in warp mode, and zenith-web-remote gives the
# server 15 s: with ZENIX_FAST=1 the hello came after 14-15 s and the test failed, 2026-12-22): run by itself with
# ZENIX_FAST=1 it keeps stock speed too, as check.sh runs it (as calendar-test and player-test do)
why=$(tools/check.sh --stock-reason render-test)
if [ "${ZENIX_FAST:-0}" != 0 ] && [ -n "$why" ]; then echo "render-test: at stock speed, not in warp mode: $why"; export ZENIX_FAST=0; fi
command -v go >/dev/null || { echo "SKIP render-test: no Go"; exit 0; }
command -v firefox >/dev/null || command -v firefox-esr >/dev/null || { echo "SKIP render-test: no Firefox"; exit 0; }
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-rt-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-render.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
SP=; HP=
cleanup() { [ -n "$SP" ] && kill "$SP" 2>/dev/null; [ -n "$HP" ] && kill "$HP" 2>/dev/null; wait 2>/dev/null
            [ -n "$ZT_KEEP" ] || rm -rf "$B" "$OUT/srv"; }
trap cleanup EXIT
rm -f "$B/zenix.hdf"
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-web.zx" "$B/zenith-web-remote.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
(cd remote && CGO_ENABLED=0 GOPROXY=off GOTOOLCHAIN=local GOFLAGS=-mod=mod go build -o "$OUT/zenith-render" .) || { echo "FAIL the server's build"; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 160M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
read -r P1 P2 < <(python3 -c 'import socket
s=[socket.socket() for _ in range(2)]
[x.bind(("127.0.0.1",0)) for x in s]
print(*[x.getsockname()[1] for x in s])')
WWW=$OUT/www; rm -rf "$WWW"; mkdir -p "$WWW"; cp remote/testdata/* "$WWW/"
head -c 524288 /dev/urandom > "$WWW/big.bin"; sha256sum "$WWW/big.bin" > "$OUT/big.sha"
python3 tools/render-www.py "$P1" "$WWW" >"$OUT/http.log" 2>&1 &
HP=$!
S=$OUT/srv; rm -rf "$S"; mkdir -p "$S"
head -c 18 /dev/urandom | od -An -tx1 | tr -d ' \n' > "$S/token"
mkdir -p "$OUT/ff"
ZWR_DUMP="$OUT/ff" "$OUT/zenith-render" -listen "127.0.0.1:$P2" -data "$S" -token-file "$S/token" -v >"$OUT/server.log" 2>&1 &
SP=$!
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/render-check.py script "$P1" > "$D/s.txt" || exit 1
python3 tools/render-check.py serial > "$OUT/rt-script.txt" || exit 1
if [ -n "$RT_CHIP" ]; then
    python3 tools/render-check.py chipscript "$P1" > "$D/c.txt" || exit 1
    python3 tools/render-check.py chipserial > "$OUT/rc-script.txt" || exit 1
fi
python3 tools/render-check.py filesscript "$P1" > "$D/f.txt" || exit 1
python3 tools/render-check.py filesserial > "$OUT/rf-script.txt" || exit 1
printf 'D124 says hello from the Amiga\n' > "$D/up.txt"
printf '# the render test (D124)\nrender every\n' > "$D/settings-f"
printf '# the render test (D124, the demo at scale 2)\nrender every\nrender-scale 2\n' > "$D/settings-2"
printf 'cp /root/rt/settings-2 /root/.config/zenith-web/settings\n/bin/zenith-web-remote -v -at 39 48 http://127.0.0.1:%s/demo.html\n' \
    "$P1" > "$D/scale2.sh"
printf '# the render test (D124, scale 2, ADPCM)\nrender every\nrender-scale 2\nrender-sound adpcm\n' > "$D/settings-3"
printf 'cp /root/rt/settings-3 /root/.config/zenith-web/settings\n/bin/zenith-web-remote -v -at 39 48 http://127.0.0.1:%s/demo.html\n' \
    "$P1" > "$D/adpcm.sh"
if [ -n "$RT_SITE" ]; then
    python3 tools/render-check.py sitescript "$RT_SITE" > "$D/site.txt" || exit 1
    python3 tools/render-check.py siteserial > "$OUT/rs-script.txt" || exit 1
fi
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf '127.0.0.1\tlocalhost\n' > "$D/hosts"
# (round 14) a seed for the random pool: the site boot's native view fetches over https, and a fresh image's pool
# fills only from key presses (tlspipe waited until zenith-web's 240 s ran out)
head -c 64 /dev/urandom > "$D/seed"
cat > "$D/setup.sh" <<'EOF'
cat /root/rt/seed > /dev/random
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
echo setup-done
EOF
printf '# the render test\nrender every\nrender-rate 2\n' > "$D/settings"
printf '# the render test\npc 10.0.2.2:%s %s\n' "$P2" "$(cat "$S/token")" > "$D/servers"
R=ports/netsurf/upstream/netsurf/resources
{
    echo "mkdir /root/rt"; echo "mkdir /etc/network"
    for f in seed s.txt setup.sh site.txt c.txt f.txt up.txt settings-f settings-2 scale2.sh settings-3 adpcm.sh; do
        [ -f "$D/$f" ] && echo "write $D/$f /root/rt/$f"
    done
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /etc/hosts"; echo "write $D/hosts /etc/hosts"; echo "sif /etc/hosts mode 0100644"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    for p in zenith-web zenith-web-remote; do
        echo "rm /bin/$p"; echo "write $B/$p.zx /bin/$p"; echo "sif /bin/$p mode 0100755"
    done
    echo "mkdir /lib/zenith-web"
    for p in svg ttf; do echo "rm /lib/zenith-web/$p"; echo "write $B/zenith-web-$p /lib/zenith-web/$p"; echo "sif /lib/zenith-web/$p mode 0100644"; done
    echo "rm /usr/share/fonts/truetype/zenix-symbols.ttf"; echo "write display/ttf/zenix-symbols.ttf /usr/share/fonts/truetype/zenix-symbols.ttf"
    echo "mkdir /usr/share/zenith-web"
    for f in default.css adblock.css quirks.css internal.css welcome.html credits.html licence.html; do
        echo "rm /usr/share/zenith-web/$f"; echo "write $R/$f /usr/share/zenith-web/$f"
        echo "sif /usr/share/zenith-web/$f mode 0100644"
    done
    echo "rm /usr/share/zenith-web/Messages"; echo "write ports/netsurf/gen/Messages /usr/share/zenith-web/Messages"
    echo "sif /usr/share/zenith-web/Messages mode 0100644"
    echo "mkdir /root/.config"; echo "mkdir /root/.config/zenith-web"
    echo "rm /root/.config/zenith-web/settings"; echo "write $D/settings /root/.config/zenith-web/settings"
    echo "rm /root/.config/zenith-web/render-servers"; echo "write $D/servers /root/.config/zenith-web/render-servers"
    echo "sif /root/.config/zenith-web/render-servers mode 0100600"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020-fast.fs-uae > "$OUT/a2065.fs-uae"
ZENIX_FSUAE_SET="cpu=${RT_CPU:-68020};fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py \
    "$OUT/a2065.fs-uae" "$OUT/rt.fs-uae" || exit 1
if [ -z "$RT_ONLY" ]; then
    ZOOMOUT=0 SHOT_LIMIT=4000 timeout -k 20 4100 python3 tools/shot.py "$OUT/rt.fs-uae" "$OUT/rt-script.txt" "$OUT/rt" \
        >"$OUT/shot.log" 2>&1
fi
if [ -n "$RT_CHIP" ]; then        # (RT_CHIP=1: the chipset's screen, no card: a stock A1200 with 4 MB of fast RAM)
    ZENIX_FSUAE_SET="cpu=68020;fast_memory=4096" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py \
        "$OUT/a2065.fs-uae" "$OUT/rc.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=3000 timeout -k 20 3100 python3 tools/shot.py "$OUT/rc.fs-uae" "$OUT/rc-script.txt" "$OUT/rc" \
        >"$OUT/shot-chip.log" 2>&1
    tr -d '\r' < "$OUT/rc.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$OUT/rc-serial-all.txt"
    grep -a -E 'zenith-web-remote: ' "$OUT/rc-serial-all.txt" | sed 's/^/  chip: /' | head -40
    [ "$RT_ONLY" = chip ] && exit 0
fi
if [ -n "$RT_SITE" ]; then
    ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=65536" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py \
        "$OUT/a2065.fs-uae" "$OUT/rs.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/rs.fs-uae" "$OUT/rs-script.txt" "$OUT/rs" \
        >"$OUT/shot-site.log" 2>&1
    last=$(ls -t "$OUT"/ff/session*-last.png 2>/dev/null | head -1)
    [ -n "$last" ] && cp "$last" "$OUT/rt-site-firefox.png"
    for f in site-external site-native; do
        debugfs -R "dump /root/rt/rt-$f.raw $OUT/rt-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
        [ -s "$OUT/rt-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/rt-$f.raw" 1024 640 4 "$OUT/rt-$f.png" >/dev/null 2>&1
    done
    tr -d '\r' < "$OUT/rs.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$OUT/rs-serial-all.txt"
    grep -a -E 'zenith-web(-remote)?: (frame|page|hello|server|received|handing|url|page done)' "$OUT/rs-serial-all.txt" | sed 's/^/  site: /' | head -60
    [ "$RT_ONLY" = site ] && exit 0
fi
if [ -z "$RT_ONLY" ] || [ "$RT_ONLY" = files ]; then     # (D124: the files boot)
    ZOOMOUT=0 SHOT_LIMIT=4000 timeout -k 20 4100 python3 tools/shot.py "$OUT/rt.fs-uae" "$OUT/rf-script.txt" "$OUT/rf" \
        >"$OUT/shot-files.log" 2>&1
    tr -d '\r' < "$OUT/rf.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$OUT/rf-serial-all.txt"
    grep -a -E 'zenith-web-remote: (welcome|the seal|clipboard|page:|download|upload|file field|sound|received)|Downloads/big' \
        "$OUT/rf-serial-all.txt" | sed 's/^/  files: /' | head -60
    for f in file demo1 demo2; do
        debugfs -R "dump /root/rt/rt-$f.raw $OUT/rt-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
        [ -s "$OUT/rt-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/rt-$f.raw" 1024 640 4 "$OUT/rt-$f.png" >/dev/null 2>&1
    done
fi
LA=$OUT/rt-serial-all.txt
[ -f "$OUT/rt.serial.log" ] && tr -d '\r' < "$OUT/rt.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in first typing typed hover scrolled top second; do
    debugfs -R "dump /root/rt/rt-$f.raw $OUT/rt-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/rt-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/rt-$f.raw" 1024 640 4 "$OUT/rt-$f.png" >/dev/null 2>&1
done
[ -f "$LA" ] && grep -a -E 'zenith-web(-remote)?: |ztgallery: (win|run|waitpixel)' "$LA" | sed 's/^/  /' | head -150
python3 tools/render-check.py check "$OUT" "$LA" "$OUT/server.log"
r=$?
e2fsck -fn "$B/zenix.hdf" > "$OUT/e2fsck.log" 2>&1 && echo "PASS the host's e2fsck finds the root clean" || { echo "FAIL e2fsck"; r=1; }
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/rt-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/render-$(basename "$f" .png | sed 's/^rt-//').png"; done
fi
exit $r
