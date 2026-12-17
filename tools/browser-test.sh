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
# Screenshots: OUT/zw-*.png, copied to ZT_SHOTS as zweb-*.png when set.
# usage: tools/browser-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zw-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zweb.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
python3 -c 'import cryptography, PIL, numpy' 2>/dev/null || { echo "FAIL Python's cryptography, PIL or numpy is missing"; exit 1; }
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-web.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
P=$OUT/pages; rm -rf "$P"; mkdir -p "$P"
cp tools/tests/browser/* "$P/" && python3 tools/browser-check.py pics "$P" || { echo "FAIL the test pages"; exit 1; }
cat > "$OUT/inner.sh" <<'EOS'
#!/usr/bin/env bash
# with the servers running: their ports into the scripts, the files onto the image, the run
T=$1 OUT=$2 B=$3
read -r HP SP < "$T/ports"
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
python3 tools/browser-check.py script "$HP" "$SP" > "$D/s.txt" || exit 1
python3 tools/browser-check.py serial > "$OUT/zw-script.txt" || exit 1
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf '127.0.0.1\tlocalhost\n10.0.2.2\trsa.test\n' > "$D/hosts"
head -c 64 /dev/urandom > "$D/seed"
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
    for f in s.txt setup.sh seed; do echo "rm /root/zw/$f"; echo "write $D/$f /root/zw/$f"; done
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /etc/hosts"; echo "write $D/hosts /etc/hosts"; echo "sif /etc/hosts mode 0100644"
    echo "rm /etc/ssl/anchors"; echo "write $T/tls/test.anchors /etc/ssl/anchors"; echo "sif /etc/ssl/anchors mode 0100644"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-web"; echo "write $B/zenith-web.zx /bin/zenith-web"; echo "sif /bin/zenith-web mode 0100755"
    echo "mkdir /usr/share/zenith-web"
    for f in default.css adblock.css quirks.css internal.css welcome.html credits.html licence.html; do
        echo "rm /usr/share/zenith-web/$f"; echo "write $R/$f /usr/share/zenith-web/$f"
        echo "sif /usr/share/zenith-web/$f mode 0100644"
    done
    echo "rm /usr/share/zenith-web/Messages"; echo "write ports/netsurf/gen/Messages /usr/share/zenith-web/Messages"
    echo "sif /usr/share/zenith-web/Messages mode 0100644"
    echo "rm /home/user/local.html"; echo "write tools/tests/browser/local.html /home/user/local.html"
    echo "sif /home/user/local.html mode 0100644"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020-fast.fs-uae > "$OUT/a2065.fs-uae"
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/zw.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=5400 timeout -k 20 5500 python3 tools/shot.py "$OUT/zw.fs-uae" "$OUT/zw-script.txt" "$OUT/zw" \
    >"$OUT/shot.log" 2>&1
exit 0
EOS
chmod +x "$OUT/inner.sh"
T=$OUT/srv; rm -rf "$T"; mkdir -p "$T"
python3 -I tools/browser-servers.py "$T" "$P" -- "$OUT/inner.sh" "$T" "$OUT" "$B" > "$OUT/servers.log" 2>&1 ||
    { echo "FAIL the run:"; tail -5 "$OUT/servers.log"; exit 1; }
LA=$OUT/zw-serial-all.txt; tr -d '\r' < "$OUT/zw.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in local index page2 back scrolled tls; do
    debugfs -R "dump /home/user/zw-$f.raw $OUT/zw-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/zw-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/zw-$f.raw" 1024 640 4 "$OUT/zw-$f.png" >/dev/null 2>&1
done
grep -a 'zenith-web: ' "$LA" | sed 's/^/  /' | head -80
python3 tools/browser-check.py check "$OUT" "$LA" "$T/http.log"
r=$?
e2fsck -fn "$B/zenix.hdf" > "$OUT/e2fsck.log" 2>&1 && echo "PASS the host's e2fsck finds the root clean" || { echo "FAIL e2fsck"; r=1; }
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/zw-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/zweb-$(basename "$f" .png | sed 's/^zw-//').png"; done
fi
exit $r
