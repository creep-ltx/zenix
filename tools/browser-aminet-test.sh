#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web on aminet.net's front page in FS-UAE (DESIGN D85, docs/d85-browser-memory.md section 6): a copy of the
# page and its pictures fetched with curl into this run's folder (never kept in the repository; no network: SKIP),
# served by tools/browser-servers.py; a 68020 machine with AMINET_MEM of memory (default: 8 MB of fast RAM and 16 MB
# on Zorro III for the pretend card, as tools/browser-test.sh; "small": 8 MB of fast RAM and nothing else, the pretend
# card's 2.5 MB in it; "8mb": 8 MB of fast RAM for the system and the browser, the card in 4 MB of its own; "big":
# 8 MB + 256 MB on Zorro III). zenith-web -v opens the page, the screen is dumped, the
# page is reloaded (Ctrl+R) and dumped again. Checked: the page was drawn both times (its -v "done" lines, Aminet's
# title), no low-memory bar unless the machine is "small"; the memory lines and the layout's time are printed.
# usage: tools/browser-aminet-test.sh   (ZENIX_SERIAL, ZENIX_OUT, ZENIX_FAST as the other tests; AMINET_MEM)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-za-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zaminet.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
MEM=${AMINET_MEM:-default}
FB=4                                    # (the pretend card's bytes a pixel)
case "$MEM" in
    small) SET="cpu=68020;fast_memory=8192" ;;
    8mb) SET="cpu=68020;fast_memory=8192;zorro_iii_memory=4096"; FB=2 ;;    # (8 MB for the system and the browser:
                                                                            # the 16-bit pretend card's 1.3 MB and the
                                                                            # desktop's screen copies in 4 MB more, as
                                                                            # a real A1200's display is in chip RAM)
    big) SET="cpu=68020;fast_memory=8192;zorro_iii_memory=262144" ;;
    *) SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ;;
esac
P=$OUT/pages; rm -rf "$P"; mkdir -p "$P/pics"
if ! curl -sfL --max-time 60 -A 'Mozilla/5.0 (compatible; zenix-browser-test)' -o "$P/aminet.html" https://aminet.net/; then
    echo "SKIP aminet.net could not be fetched (no network?)"; exit 0
fi
for f in $(grep -o 'src="/pics/[^"]*"' "$P/aminet.html" | sort -u | sed 's|src="/pics/||; s|"$||'); do
    curl -sfL --max-time 30 -o "$P/pics/$f" "https://aminet.net/pics/$f" || true
done
echo "     the copy: $(stat -c %s "$P/aminet.html") bytes, $(grep -o '<tr' "$P/aminet.html" | wc -l) rows, $(ls "$P/pics" | wc -l) pictures"
rm -f "$B/zenix.hdf"
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-web.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
cat > "$OUT/inner.sh" <<'EOS'
#!/usr/bin/env bash
T=$1 OUT=$2 B=$3 SET=$4 FB=$5
read -r HP SP < "$T/ports"
D=$OUT/data; rm -rf "$D"; mkdir -p "$D"
python3 - "$HP" > "$D/s.txt" <<'EOP'
import importlib.util, sys
hp = sys.argv[1]
spec = importlib.util.spec_from_file_location("bc", "tools/browser-check.py"); bc = importlib.util.module_from_spec(spec)
sys.argv = ["browser-check.py"]; spec.loader.exec_module(bc)
# (the page's grey head at a place of the screen, with or without a bar above it: ztgallery waitpixel; then a few
# seconds for the pictures; Reload keeps the page shown until the new one is done, so its wait is a time)
s = ["session", "sleep 1500", "run /bin/zenith-web -v http://aminet.test:%s/aminet.html" % hp,
     "waitpixel 1500 450 180 cccccc", "sleep 20000"]
s += bc.dump("aminet") + bc.ctrl("r", 600000) + ["waitpixel 900 450 180 cccccc", "sleep 5000"] + bc.dump("reload")
s += bc.ctrl("q", 2500) + ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
print("\n".join(s))
EOP
python3 - "$FB" > "$OUT/za-script.txt" <<'EOP'
import importlib.util, sys
fb = sys.argv[1]
spec = importlib.util.spec_from_file_location("bc", "tools/browser-check.py"); bc = importlib.util.module_from_spec(spec)
sys.argv = ["browser-check.py"]; spec.loader.exec_module(bc)
s = ["wait zenix:/# 150", "sleep 2"] + bc.send("sh /root/zw/setup.sh") + ["wait setup-done 120"]
s += bc.send("/bin/ztgallery -fb %dx%dx%s -s /root/zw/s.txt" % (bc.W, bc.H, fb)) + ["wait zenith: leaving 9000", "sleep 8"]
s += bc.mark(4, "free; sync") + ["sleep 2", "shot end"]
print("\n".join(s))
EOP
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf '127.0.0.1\tlocalhost\n10.0.2.2\taminet.test\n' > "$D/hosts"
cat > "$D/setup.sh" <<'EOF2'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
free
echo setup-done
EOF2
R=ports/netsurf/upstream/netsurf/resources
{
    echo "mkdir /root/zw"; echo "mkdir /etc/network"
    for f in s.txt setup.sh; do echo "rm /root/zw/$f"; echo "write $D/$f /root/zw/$f"; done
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /etc/hosts"; echo "write $D/hosts /etc/hosts"; echo "sif /etc/hosts mode 0100644"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-web"; echo "write $B/zenith-web.zx /bin/zenith-web"; echo "sif /bin/zenith-web mode 0100755"
    echo "mkdir /lib/zenith-web"; echo "rm /lib/zenith-web/svg"; echo "write $B/zenith-web-svg /lib/zenith-web/svg"; echo "sif /lib/zenith-web/svg mode 0100644"   # (its SVG part, D113)
    echo "mkdir /usr/share/zenith-web"
    for f in default.css adblock.css quirks.css internal.css welcome.html credits.html licence.html; do
        echo "rm /usr/share/zenith-web/$f"; echo "write $R/$f /usr/share/zenith-web/$f"
        echo "sif /usr/share/zenith-web/$f mode 0100644"
    done
    echo "rm /usr/share/zenith-web/Messages"; echo "write ports/netsurf/gen/Messages /usr/share/zenith-web/Messages"
    echo "sif /usr/share/zenith-web/Messages mode 0100644"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020-fast.fs-uae > "$OUT/a2065.fs-uae"
ZENIX_FSUAE_SET="$SET" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/za.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=9000 timeout -k 20 9100 python3 tools/shot.py "$OUT/za.fs-uae" "$OUT/za-script.txt" "$OUT/za" \
    >"$OUT/shot.log" 2>&1
exit 0
EOS
chmod +x "$OUT/inner.sh"
T=$OUT/srv; rm -rf "$T"; mkdir -p "$T"
python3 -I tools/browser-servers.py "$T" "$P" -- "$OUT/inner.sh" "$T" "$OUT" "$B" "$SET" "$FB" > "$OUT/servers.log" 2>&1 ||
    { echo "FAIL the run:"; tail -5 "$OUT/servers.log"; exit 1; }
LA=$OUT/za-serial-all.txt; tr -d '\r' < "$OUT/za.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in aminet reload; do
    debugfs -R "dump /home/user/zw-$f.raw $OUT/zw-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/zw-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/zw-$f.raw" 1024 640 $FB "$OUT/za-$f.png" >/dev/null 2>&1
done
grep -a -E 'zenith-web: |^ *(total|Mem|chip|fast)' "$LA" | sed 's/^/  /' | head -80
fail=0
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2"; fail=1; fi; }
n=$(grep -a -c -E 'zenith-web: done http://aminet.test:[0-9]+/aminet.html: [0-9]+x[0-9]{4,}' "$LA")     # (a whole page)
[ "$n" -ge 2 ]; check $? "Aminet's front page drawn, and again after Reload ($n done lines)"
grep -a -q 'zenith-web: title Aminet' "$LA"; check $? "the page's title"
! grep -a -q 'fetcherror' "$LA"; check $? "no fetch error page"
if [ "$MEM" != small ]; then
    ! grep -a -q 'zenith-web: memory low' "$LA"; check $? "no low-memory path on a machine with room ($MEM)"
    ! grep -a -q 'zenith-web: bar Memory ran' "$LA"; check $? "no low-memory bar"
fi
np=$(grep -a -c 'zenith-web: picture .*out of memory' "$LA")      # (D87: pictures left out say so)
if [ "$np" -gt 0 ]; then
    grep -a -q 'zenith-web: bar Too little memory to show' "$LA"
    check $? "$np pictures left out for want of memory, and the bar said so"
fi
[ -s "$OUT/za-aminet.png" ]; check $? "the screen dumped ($OUT/za-aminet.png)"
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/za-aminet.png "$OUT"/za-reload.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/zslim-$MEM-$(basename "$f" .png | sed 's/^za-//').png"; done
fi
exit $fail
