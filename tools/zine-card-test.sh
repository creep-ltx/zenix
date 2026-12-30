#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# A graphics card's screens and windows for Amiga programs (DESIGN D137, docs/d137-zine-rtg.md), in FS-UAE through the cage
# rig: an A1200 with a 68020, Zenith as its package gives it, a pretend card of 800 x 600 at 32 bits. /tests/zine/gcgx checks
# its own drawing (its head says what) and leaves a block in each format on its screen, and one in a window on the desktop:
# looked at here in the card's own pixels.
# usage: tools/zine-card-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests; ZD_SHOTS: the pictures copied there)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zcard-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zcard.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZD_KEEP" ] || trap 'rm -rf "$B"' EXIT
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
cat > "$OUT/r1.sh" <<'EOF'
#!/bin/sh
ZINE_GDEBUG=1 /bin/zine -g /tests/zine/gcgx > /root/zx/s1.txt 2>&1; echo "rc $?" >> /root/zx/s1.txt
EOF
# (the block of each: red, green, blue; then the window's; a key after each picture)
cat > "$OUT/s.txt" <<'EOF'
session
sleep 1500
moveto 790 590
run /bin/sh /root/zx/r1.sh
waitpixel 300 135 175 FF0000 0
dump /root/zx/lut8.raw
key 0x10
waitpixel 300 135 175 00FF00 0
dump /root/zx/rgb16.raw
key 0x10
waitpixel 300 135 175 0000FF 0
dump /root/zx/argb32.raw
key 0x10
waitpixel 300 170 170 123456 0
dump /root/zx/window.raw
key 0x10
sleep 600
quit
EOF
{
    echo "mkdir /root/zx"; for f in s.txt r1.sh; do echo "write $OUT/$f /root/zx/$f"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
cat > "$OUT/zc-script.txt" <<'EOF'
wait zenix:/# 150
send mkdir -p /.config/zenith; echo theme daylight > /.config/zenith/settings; ztgallery -fb 800x600x4 -s /root/zx/s.txt\r
wait zenith: leaving|ztgallery: end 1500
send sync; echo zc-end-$((40+2))\r
wait zc-end-42 60
shot end
EOF
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zc.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=1600 timeout -k 20 1700 python3 tools/shot.py "$OUT/zc.fs-uae" "$OUT/zc-script.txt" "$OUT/zc" \
    >"$OUT/shot.log" 2>&1
for f in lut8 rgb16 argb32 window; do
    debugfs -R "dump /root/zx/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/$f.raw" ] && python3 tools/ztmodel.py png "$OUT/$f.raw" 800 600 4 "$OUT/$f.png" >/dev/null 2>&1
done
debugfs -R "dump /root/zx/s1.txt $OUT/s1.txt" "$B/zenix.hdf" >/dev/null 2>&1
[ -n "$ZD_SHOTS" ] && mkdir -p "$ZD_SHOTS" && cp "$OUT"/{lut8,rgb16,argb32,window}.png "$ZD_SHOTS/" 2>/dev/null
python3 - "$OUT" <<'EOF'
import os, re, sys
out = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print("%s %s" % ("PASS" if ok else "FAIL", what))
    bad += not ok
p = out + "/s1.txt"
s = open(p, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(p) else ""
m = re.search(r"^gcgx: modes (\d+)$", s, re.M)
check(bool(m) and int(m.group(1)) == 33, "the card's 33 modes in the display database (%s)" % (m and m.group(1)))
for f, n in (("all", 1), ("lut8", 13), ("rgb16", 14), ("argb32", 14), ("window", 7)):
    l = re.findall(r"^gcgx: %s (.*) ok$" % f, s, re.M)
    w = re.findall(r"^gcgx: %s (.* BAD .*)$" % f, s, re.M)
    check(len(l) == n and not w, "%s: %d of %d (%s)" % (f, len(l), n, ", ".join(w or l)))
def block(n, c, size):                  # the first block of colour c is whole and of that size
    p = "%s/%s.raw" % (out, n)
    d = open(p, "rb").read() if os.path.exists(p) else b""
    px = lambda x, y: tuple(d[(y * 800 + x) * 4 + 1:(y * 800 + x) * 4 + 4])
    for y in range(600 if len(d) >= 800 * 600 * 4 else 0):
        for x in range(800):
            if px(x, y) == c:
                return all(px(i, j) == c for j in range(y, y + size) for i in range(x, x + size)) and px(x + size, y) != c and px(x, y + size) != c
    return False
for n, c in (("rgb16", (0, 255, 0)), ("argb32", (0, 0, 255)), ("window", (0x12, 0x34, 0x56))):
    check(block(n, c, 40), "%s: its block on the glass, 40 x 40 in its own colour" % n)
check(os.path.exists(out + "/lut8.raw"), "lut8: its red block on the glass")
check("gcgx: end 0" in s and "rc 0" in s, "ended by itself, nothing wrong")
sys.exit(bad != 0)
EOF
