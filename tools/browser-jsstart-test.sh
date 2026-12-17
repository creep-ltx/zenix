#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-web-js started with no address draws its welcome page (docs/d82-browser.md section 16): on the PiStorm
# (Emu68: a 68040-class CPU with an FPU, 1.8 GB of fast RAM, the clock set) the release of 2026-12-17 never drew a
# page and spun, while no test opened the welcome page or ran zenith-web-js on another CPU (docs/d82-browser.md section
# 16: Emu68 shifts a muls.l product's upper half into lsr.l Dn; patch 0007). First, in the built program (FS-UAE
# computes that pair right, so no boot can catch it): every right shift by a register of one of QuickJS's
# multiplicative hashes (muls.l #0x61C88647) is masked (an and.l) before it is used. Then two boots in FS-UAE:
# "020" (a 68020, 8 MB fast + 16 MB Zorro III, as tools/browser-test.sh) and "040" (a 68040 with its FPU and no MMU,
# as Emu68; 8 MB fast + JS_Z3 KB on Zorro III, default 1 GB); each sets the clock to 2026 and runs
# `zenith-web-js -v` with no address. Checked from its -v lines: the welcome page done (its height), its runtime made,
# the page's script context made (runtime.js run: the JavaScript heap at least 200 KB when the page is done; the
# PiStorm hung while making it), and the program ended by Ctrl+Q.
# usage: tools/browser-jsstart-test.sh [020|040]   (both without; ZENIX_SERIAL, ZENIX_OUT, ZENIX_FAST as other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zjs-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zjsstart.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
BOOTS=${1:-"020 040"}
Z3=${JS_Z3:-1048576}
rm -f "$B/zenix.hdf"
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-web-js.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data; rm -rf "$D"; mkdir -p "$D"
python3 - > "$D/s.txt" <<'EOP'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("bc", "tools/browser-check.py"); bc = importlib.util.module_from_spec(spec)
sys.argv = ["browser-check.py"]; spec.loader.exec_module(bc)
s = ["session", "sleep 1500", "run /bin/zenith-web-js -v", "sleep 24000"]   # (ticks: 240 s) + bc.dump("welcome")
s += bc.ctrl("q", 2500) + ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
print("\n".join(s))
EOP
printf 'date -s "2026-12-17 12:00:00"\ndate\nfree\necho setup-done\n' > "$D/setup.sh"
R=ports/netsurf/upstream/netsurf/resources
{
    echo "mkdir /root/zw"
    for f in s.txt setup.sh; do echo "rm /root/zw/$f"; echo "write $D/$f /root/zw/$f"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-web-js"; echo "write $B/zenith-web-js.zx /bin/zenith-web-js"
    echo "sif /bin/zenith-web-js mode 0100755"
    echo "mkdir /usr/share/zenith-web"
    for f in default.css adblock.css quirks.css internal.css welcome.html credits.html licence.html; do
        echo "rm /usr/share/zenith-web/$f"; echo "write $R/$f /usr/share/zenith-web/$f"
        echo "sif /usr/share/zenith-web/$f mode 0100644"
    done
    echo "rm /usr/share/zenith-web/Messages"; echo "write ports/netsurf/gen/Messages /usr/share/zenith-web/Messages"
    echo "sif /usr/share/zenith-web/Messages mode 0100644"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
python3 - > "$OUT/zj-script.txt" <<'EOP'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("bc", "tools/browser-check.py"); bc = importlib.util.module_from_spec(spec)
sys.argv = ["browser-check.py"]; spec.loader.exec_module(bc)
s = ["wait zenix:/# 150", "sleep 2"] + bc.send("sh /root/zw/setup.sh") + ["wait setup-done 120"]
s += bc.send("/bin/ztgallery -fb %dx%dx4 -s /root/zw/s.txt" % (bc.W, bc.H)) + ["wait zenith: leaving 4000", "sleep 8"]
s += bc.mark(4, "free; sync") + ["sleep 2", "shot end"]
print("\n".join(s))
EOP
fail=0
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2"; fail=1; fi; }
P=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
"${P}objdump" -d --no-show-raw-insn "$B/zenith-web-js.uelf" > "$OUT/zwjs.dis" 2>/dev/null
bad=$(awk -F'\t' '/mulsl #1640531527/ { n = 8; s = 0; next }
    n > 0 { n--; if ($2 ~ /^lsrl %d/) { s = 10; at = $1; n = 0 } ; next }
    s > 0 { s--; if ($2 ~ /^andl/) s = 0; else if (s == 0) print at }' "$OUT/zwjs.dis")
[ -s "$OUT/zwjs.dis" ] && [ -z "$bad" ]
check $? "QuickJS's hash indexes masked after their right shifts (patch 0007)${bad:+: unmasked at $bad}"
for boot in $BOOTS; do
    case "$boot" in
        020) SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384"; CONF=fsuae/a1200-020-fast.fs-uae ;;
        040) SET="uae_cpu_model=68040;uae_fpu_model=68040;fast_memory=8192;zorro_iii_memory=$Z3"
             CONF=fsuae/a1200-020-fast.fs-uae ;;  # (no MMU model: as Emu68, which has none; memory protection off)
        *) echo "usage: tools/browser-jsstart-test.sh [020|040]" >&2; exit 2 ;;
    esac
    ZENIX_FSUAE_SET="$SET" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$CONF" "$OUT/zj-$boot.fs-uae" || exit 1
    cp "$B/zenix.hdf" "$OUT/zenix-$boot.hdf"
    sed -i "s|^hard_drive_0 = .*|hard_drive_0 = $OUT/zenix-$boot.hdf|" "$OUT/zj-$boot.fs-uae"
    ZOOMOUT=0 SHOT_LIMIT=4000 timeout -k 20 4100 python3 tools/shot.py "$OUT/zj-$boot.fs-uae" "$OUT/zj-script.txt" \
        "$OUT/zj-$boot" >"$OUT/shot-$boot.log" 2>&1
    L=$OUT/zj-$boot-serial-all.txt; tr -d '\r' < "$OUT/zj-$boot.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
    debugfs -R "dump /home/user/zw-welcome.raw $OUT/zw-$boot.raw" "$OUT/zenix-$boot.hdf" >/dev/null 2>&1
    [ -s "$OUT/zw-$boot.raw" ] && python3 tools/ztmodel.py png "$OUT/zw-$boot.raw" 1024 640 4 "$OUT/zj-$boot.png" >/dev/null 2>&1
    grep -a -E 'zenith-web-js: |^(fast|chip) RAM free|^[A-Z][a-z][a-z] [A-Z][a-z][a-z] .*2026' "$L" | sed "s/^/  [$boot] /" | head -30
    grep -a -q -E 'zenith-web-js: done file:///usr/share/zenith-web/welcome.html: [0-9]+x[0-9]{3,}' "$L"
    check $? "[$boot] zenith-web-js with no address drew its welcome page"
    grep -a -q 'zenith-web-js: js: runtime made' "$L"; check $? "[$boot] its JavaScript runtime made"
    js=$(grep -a -E 'zenith-web-js: done file:///usr/share/zenith-web/welcome.html: ' "$L" |
        sed -n 's/.*JavaScript \([0-9]*\) KB.*/\1/p' | head -1)
    [ "${js:-0}" -ge 200 ]; check $? "[$boot] the page's script context made (runtime.js run: JavaScript ${js:-?} KB)"
    grep -a -q 'zenith: leaving' "$L"; check $? "[$boot] the session ended (Ctrl+Q reached the program)"
    [ -s "$OUT/zj-$boot.png" ] && echo "     screen: $OUT/zj-$boot.png"
done
exit $fail
