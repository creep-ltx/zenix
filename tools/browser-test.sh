#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web, the web browser (DESIGN D82, docs/d82-browser.md section 9), in FS-UAE through the cage rig: an A1200
# (68EC020) with 8 MB of fast RAM and FS-UAE's A2065 (slirp), Zenith installed as its package gives it
# (tools/zenith-install.sh), zenith-web with its resources, a pretend card of 1024 x 640. tools/browser-servers.py
# serves tools/tests/browser/ (and its pictures, made by tools/browser-check.py pics) over HTTP and HTTPS on two free
# ports of the PC, with a test CA made at this run (its anchors the image's /etc/ssl/anchors, rsa.test in /etc/hosts
# as 10.0.2.2). ztgallery's session runs zenith-web -v: a file:// page, the HTTP test page (CSS: floats, flexbox, a
# table, PNG, JPEG and GIF pictures, Swedish text), a link followed, Back, the page scrolled to its end, an HTTPS page
# typed into the address field. tools/browser-check.py checks the program's -v lines (titles, pages done, no failed
# fetch, the memory), the servers' log (every request answered) and the screenshots (each page's own colours there).
# Step 2 (section 12): user logs in on the serial console first (the keyring opens) and the session runs through sudo
# (as tools/zirc-test.sh); after step 1's pages: a cookie, a bookmark, a second tab (a gzip page), Ctrl+Tab, Ctrl+W,
# a GET form and a POST form typed into, a download (compared byte for byte), a Basic login remembered in the keyring,
# a deep page (the stack); the second start: the bookmark from the list (the cookie sent again), the address completed
# from the history, the login from the keyring with no question, the history window. Then a second boot of a
# machine with too little memory (8 MB of fast RAM holding the pretend card): the warning and the low-memory path.
# Step 3 (section 14): a third and a fourth start: the script pages in zenith-web (no JavaScript) and, after F6, in
# zenith-web-js (document.write, the DOM, a timer, a click handler, a form checked by its script, a script-heavy page,
# two pages of D90's modern-web corpus (dom-basics, spa: their checks all pass, the page turns green), D90 step 4's
# canvas page (its pixels read back), typed-array page (little-endian on the 68k), section 18's report page (its PDF
# button: window.open's written page in a new tab, print() saving it, the tab closed) and audio page (a square wave; play -S while it plays: sndd's stream),
# a runaway loop stopped by the time limit and one by Esc), F6 back, the setting "Always use JavaScript" followed by the
# next start and turned off with Shift+F6. ZWEB_ONLY=js runs that part alone (no step 1 and 2, no other boot);
# ZWEB_ONLY=sites the boot with 64 MB alone (Aminet's front page in zenith-web; the partner's sites in zenith-web-js);
# ZWEB_ONLY=low the boot with too little memory alone.
# ZWEB_ONLY=scale (D93, docs/d82-browser.md section 19): one start of zenith-web-js on a desktop at 1.5x (the user's
# settings "scale 1.5"): a form field and its button, a picture, the report page's PDF button, by clicks at their
# drawn places; screenshots OUT/zwjs-s15-*.png.
# ZWEB_WEB_ZX=FILE puts that zenith-web on the image instead (a measuring build: ZWEB_MEMPROF, zmem.c).
# Screenshots: OUT/zw-*.png and OUT/zwjs-*.png, copied to ZT_SHOTS as zweb-*.png and zwebjs-*.png when set.
# usage: tools/browser-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zw-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zweb.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
rm -f "$B/zenix.hdf"                    # (a fresh root: no settings, keyring or cookies from an earlier run)
python3 -c 'import cryptography, PIL, numpy' 2>/dev/null || { echo "FAIL Python's cryptography, PIL or numpy is missing"; exit 1; }
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-web.zx" "$B/zenith-web-js.zx" "$B/tlspipe.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
# (320 MB: about 45 screenshots of 2.6 MB each are written to it)
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 320M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
P=$OUT/pages; rm -rf "$P"; mkdir -p "$P"
cp -r tools/tests/browser/* "$P/" && python3 tools/browser-check.py pics "$P" || { echo "FAIL the test pages"; exit 1; }
# copies of Aminet and the partner's sites (tools/browser-sites.py: fetched now, never kept in the repository); without
# internet their parts are left out and the checks say SKIP
SITES=$OUT/sites; rm -rf "$SITES"; mkdir -p "$SITES"
python3 tools/browser-sites.py fetch "$SITES" 2>"$OUT/sites.err" || echo "SKIP the sites' copies (no internet: $(head -1 "$OUT/sites.err"))"
[ -f "$SITES/ok" ] && export ZWEB_SITES=1
cat > "$OUT/inner.sh" <<'EOS'
#!/usr/bin/env bash
# with the servers running: their ports into the scripts, the files onto the image, the run
T=$1 OUT=$2 B=$3
read -r HP SP < "$T/ports"
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/browser-check.py script "$HP" "$SP" > "$D/s.txt" || exit 1
python3 tools/browser-check.py serial > "$OUT/zw-script.txt" || exit 1
python3 tools/browser-check.py lowscript "$HP" > "$D/low.txt" || exit 1
python3 tools/browser-check.py lowserial > "$OUT/zl-script.txt" || exit 1
python3 tools/browser-check.py sitescript "$HP" > "$D/sites.txt" || exit 1
python3 tools/browser-check.py siteserial > "$OUT/zs-script.txt" || exit 1
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf '127.0.0.1\tlocalhost\n10.0.2.2\trsa.test aminet.test droppoint.test bytebandit.test\n' > "$D/hosts"
head -c 64 /dev/urandom > "$D/seed"
printf 'play -S > /home/user/snd.txt 2>&1\n' > "$D/snd.sh"     # (D90: sndd's state while audio.html plays)
cat > "$D/setup.sh" <<'EOF2'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
cat /root/zw/seed > /dev/random
echo setup-done
EOF2
R=ports/netsurf/upstream/netsurf/resources
{
    echo "mkdir /root/zw"; echo "mkdir /etc/network"; echo "mkdir /etc/ssl"
    for f in s.txt low.txt sites.txt setup.sh seed snd.sh; do echo "rm /root/zw/$f"; echo "write $D/$f /root/zw/$f"; done
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /etc/hosts"; echo "write $D/hosts /etc/hosts"; echo "sif /etc/hosts mode 0100644"
    echo "rm /etc/ssl/anchors"; echo "write $T/tls/test.anchors /etc/ssl/anchors"; echo "sif /etc/ssl/anchors mode 0100644"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-web"; echo "write ${ZWEB_WEB_ZX:-$B/zenith-web.zx} /bin/zenith-web"; echo "sif /bin/zenith-web mode 0100755"
    echo "rm /usr/share/fonts/truetype/zenix-symbols.ttf"; echo "write display/ttf/zenix-symbols.ttf /usr/share/fonts/truetype/zenix-symbols.ttf"   # (D116)
    echo "mkdir /lib/zenith-web"; echo "rm /lib/zenith-web/ttf"; echo "write $B/zenith-web-ttf /lib/zenith-web/ttf"; echo "sif /lib/zenith-web/ttf mode 0100644"   # (D116: its rasteriser part)
    echo "mkdir /lib/zenith-web"; echo "rm /lib/zenith-web/svg"; echo "write $B/zenith-web-svg /lib/zenith-web/svg"; echo "sif /lib/zenith-web/svg mode 0100644"   # (its SVG part, D113)
    echo "rm /bin/zenith-web-js"; echo "write $B/zenith-web-js.zx /bin/zenith-web-js"; echo "sif /bin/zenith-web-js mode 0100755"
    echo "mkdir /usr/share/zenith-web"
    for f in default.css adblock.css quirks.css internal.css welcome.html credits.html licence.html; do
        echo "rm /usr/share/zenith-web/$f"; echo "write $R/$f /usr/share/zenith-web/$f"
        echo "sif /usr/share/zenith-web/$f mode 0100644"
    done
    echo "rm /usr/share/zenith-web/Messages"; echo "write ports/netsurf/gen/Messages /usr/share/zenith-web/Messages"
    echo "sif /usr/share/zenith-web/Messages mode 0100644"
    printf '# zenith-web (the sites boot: root)\nscript-time 600\n' > "$D/settings"
    echo "mkdir /root/.config"; echo "mkdir /root/.config/zenith-web"
    echo "rm /root/.config/zenith-web/settings"; echo "write $D/settings /root/.config/zenith-web/settings"
    echo "rm /home/user/local.html"; echo "write tools/tests/browser/local.html /home/user/local.html"
    echo "sif /home/user/local.html mode 0100644"
    if [ "$ONLY" = scale ]; then                      # (section 19: the desktop at 1.5x for user)
        printf 'scale 1.5\n' > "$D/zsettings"
        echo "mkdir /home/user/.config"; echo "mkdir /home/user/.config/zenith"
        echo "rm /home/user/.config/zenith/settings"; echo "write $D/zsettings /home/user/.config/zenith/settings"
        echo "sif /home/user/.config/zenith/settings mode 0100644"; echo "sif /home/user/.config/zenith/settings uid 1000"
        echo "sif /home/user/.config uid 1000"; echo "sif /home/user/.config/zenith uid 1000"
    fi
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020-fast.fs-uae > "$OUT/a2065.fs-uae"
if [ "$ONLY" != sites ] && [ "$ONLY" != low ]; then     # (ZWEB_ONLY=sites: the third boot alone; low: the second)
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/zw.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=9000 timeout -k 20 9100 python3 tools/shot.py "$OUT/zw.fs-uae" "$OUT/zw-script.txt" "$OUT/zw" \
    >"$OUT/shot.log" 2>&1
fi
# the third boot: Aminet's front page in zenith-web with plenty of memory (64 MB on Zorro III, as a PiStorm or a 060
# card has: until 2026-12-17 the allocator's 16 regions held at most ~13 MB and the page failed); step 3: the
# partner's sites in zenith-web-js there, with root's
# script-time at its most (600 s): how long a stock 68020 takes is measured (FS-UAE's 68060 has an MMU, under which
# ztgallery's pretend card cannot be made; a faster CPU setting hangs FS-UAE's IDE: tools/fsuae_conf.py)
if [ -n "$ZWEB_SITES" ] && [ "$ONLY" != low ] && [ "$ONLY" != js ] && [ "$ONLY" != scale ]; then
    ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=65536" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/zs.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=6000 timeout -k 20 6100 python3 tools/shot.py "$OUT/zs.fs-uae" "$OUT/zs-script.txt" "$OUT/zs" \
        >"$OUT/shot-sites.log" 2>&1
fi
[ "$ONLY" = js ] || [ "$ONLY" = sites ] || [ "$ONLY" = scale ] && exit 0      # (ZWEB_ONLY=js, sites or scale: no second boot)
# the second boot: too little memory (8 MB of fast RAM, the pretend card's 2.5 MB in it: no Zorro III memory)
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/zl.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=3000 timeout -k 20 3100 python3 tools/shot.py "$OUT/zl.fs-uae" "$OUT/zl-script.txt" "$OUT/zl" \
    >"$OUT/shot-low.log" 2>&1
exit 0
EOS
chmod +x "$OUT/inner.sh"
T=$OUT/srv; rm -rf "$T"; mkdir -p "$T"
export ONLY=${ZWEB_ONLY:-}
python3 -I tools/browser-servers.py "$T" "$P" "$SITES" -- "$OUT/inner.sh" "$T" "$OUT" "$B" > "$OUT/servers.log" 2>&1 ||
    { echo "FAIL the run:"; tail -5 "$OUT/servers.log"; exit 1; }
LA=$OUT/zw-serial-all.txt; tr -d '\r' < "$OUT/zw.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
LL=$OUT/zl-serial-all.txt; tr -d '\r' < "$OUT/zl.serial.log" 2>/dev/null | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LL"
LS=$OUT/zs-serial-all.txt; tr -d '\r' < "$OUT/zs.serial.log" 2>/dev/null | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LS"
debugfs -R "dump /home/user/Downloads/file.bin $OUT/file.bin" "$B/zenix.hdf" >/dev/null 2>&1
for f in local index page2 back scrolled tls cookie tab2 tab1 closed form get typed posted download login secret deep \
         bookmarks bmopen completed secret2 history aminet aminet-search aminet-readme low lowjs lowjs2; do
    debugfs -R "dump /home/user/zw-$f.raw $OUT/zw-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/zw-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/zw-$f.raw" 1024 640 4 "$OUT/zw-$f.png" >/dev/null 2>&1
done
debugfs -R "dump /home/user/snd.txt $OUT/snd.txt" "$B/zenix.hdf" >/dev/null 2>&1
for f in s15-form s15-sent s15-index s15-report s15-tab nojs js click short sent heavy modern-dom modern-spa canvas typed report report-tab report-saved audio loop esc lastguide salary droppoint aminet64 back setting off svg-web; do
    debugfs -R "dump /home/user/zwjs-$f.raw $OUT/zwjs-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/zwjs-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/zwjs-$f.raw" 1024 640 4 "$OUT/zwjs-$f.png" >/dev/null 2>&1
done
grep -a -E 'zenith-web(-js)?: |ztgallery: (win|menus|run)' "$LA" | sed 's/^/  /' | head -400
grep -a -A12 'z2-\$((40+2))' "$LA" | sed 's/^/  /' | head -24
python3 tools/browser-check.py check "$OUT" "$LA" "$T/http.log" "$LL" "$LS"
r=$?
e2fsck -fn "$B/zenix.hdf" > "$OUT/e2fsck.log" 2>&1 && echo "PASS the host's e2fsck finds the root clean" || { echo "FAIL e2fsck"; r=1; }
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/zw-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/zweb-$(basename "$f" .png | sed 's/^zw-//').png"; done
    for f in "$OUT"/zwjs-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/zwebjs-$(basename "$f" .png | sed 's/^zwjs-//').png"; done
fi
exit $r
