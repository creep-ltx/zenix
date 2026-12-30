#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# An Amiga program's own screen in a window, and over the whole display (DESIGN D57, docs/d57-zine-guest.md 22.8), in
# FS-UAE through the cage rig: an A1200 with a 68020, Zenith as its package gives it, a pretend card of 800 x 600 at 32
# bits. /tests/zine/gscreen (640 x 256 hires, 8 colours) runs three times. Checked, in the card's own pixels:
#  - the window: the screen's exact colours, every line twice (an Amiga monitor's shape: 640 x 512), Zenith's frame
#  - a click on it reaches the Amiga window at the Amiga's coordinates; a colour set by the program shows
#  - Right Amiga+Return: the whole display, black at the edges, the picture the same size in the middle; a click there;
#    the key again: the window; ~/.config/zine/screens remembers the last way for the program
#  - the frame's close gadget closes the Amiga window that has one
#  - ZINE_SCREEN=full with a small screen (400 x 180): stretched to the display's edge, its shape kept
#  - a screen as large as the desktop: the whole of it, its shape kept, though a hires screen of 600 lines is a tall one
#  - "key none" and "PROGRAM window" in the file: the key does nothing
# usage: tools/zine-screen-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests; ZD_SHOTS: the pictures copied there)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zs-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zscreen.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZD_KEEP" ] || trap 'rm -rf "$B"' EXIT
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data
rm -rf "$D"; mkdir -p "$D"
# each run's lines in its own file; "q" ends gscreen
cat > "$D/r1.sh" <<'EOF'
#!/bin/sh
ZINE_GDEBUG=1 /bin/zine -g /tests/zine/gscreen > /root/zx/s1.txt 2>&1; echo "rc $?" >> /root/zx/s1.txt
cp /.config/zine/screens /root/zx/conf1.txt
EOF
cat > "$D/r2.sh" <<'EOF'
#!/bin/sh
while ! grep -q "^rc" /root/zx/s1.txt; do sleep 1; done      # (the run before has ended)
ZINE_SCREEN=full ZINE_GDEBUG=1 /bin/zine -g /tests/zine/gscreen quick > /root/zx/s2.txt 2>&1; echo "rc $?" >> /root/zx/s2.txt
EOF
cat > "$D/r3.sh" <<'EOF'
#!/bin/sh
while ! grep -q "^rc" /root/zx/s2.txt; do sleep 1; done      # (the run before has ended)
printf '# the test\nkey none\ndefault full\ngscreen window\n' > /.config/zine/screens
ZINE_GDEBUG=1 /bin/zine -g /tests/zine/gscreen > /root/zx/s3.txt 2>&1; echo "rc $?" >> /root/zx/s3.txt
EOF
cat > "$D/r4.sh" <<'EOF'
#!/bin/sh
while ! grep -q "^rc" /root/zx/s3.txt; do sleep 1; done      # (the run before has ended)
ZINE_GDEBUG=1 /bin/zine -g /tests/zine/gscreen desk > /root/zx/s4.txt 2>&1; echo "rc $?" >> /root/zx/s4.txt
EOF
# (0x44 0x67: Return with the right Amiga key held; the colours waited for are gscreen's red, blue and window ground)
cat > "$D/s.txt" <<'EOF'
session
sleep 1500
moveto 790 590
run /bin/sh /root/zx/r1.sh
waitpixel 120 90 150 FF0000 0
waitpixel 60 250 290 00FF00 0
gadgets gscreen
dump /root/zx/win.raw
click 80 150
key 0x19
waitpixel 60 90 150 0000FF 0
moveto 790 590
dump /root/zx/blue.raw
key 0x44 0x67
waitpixel 60 2 590 000000 0
waitpixel 60 120 130 0000FF 0
dump /root/zx/full.raw
click 130 130
moveto 790 590
key 0x44 0x67
waitpixel 60 90 150 0000FF 0
waitpixel 60 250 290 00FF00 0
dump /root/zx/back.raw
gadclick gscreen close
run /bin/sh /root/zx/r2.sh
waitpixel 120 2 590 000000 0
waitpixel 60 150 150 FF0000 0
dump /root/zx/small.raw
key 0x10
run /bin/sh /root/zx/r3.sh
waitpixel 120 90 150 FF0000 0
key 0x44 0x67
sleep 200
dump /root/zx/nokey.raw
key 0x10
run /bin/sh /root/zx/r4.sh
waitpixel 120 90 480 FF0000 0
dump /root/zx/desk.raw
gadclick gscreen close
sleep 600
quit
EOF
{
    echo "mkdir /root/zx"
    for f in s.txt r1.sh r2.sh r3.sh r4.sh; do echo "write $D/$f /root/zx/$f"; done
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
cat > "$OUT/zs-script.txt" <<'EOF'
wait zenix:/# 150
send mkdir -p /.config/zenith; echo theme daylight > /.config/zenith/settings; ztgallery -fb 800x600x4 -s /root/zx/s.txt\r
wait zenith: leaving|ztgallery: end 1500
send sync; echo zs-end-$((40+2))\r
wait zs-end-42 60
shot end
EOF
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae \
    "$OUT/zs.fs-uae" || exit 1
ZOOMOUT=0 SHOT_LIMIT=1600 timeout -k 20 1700 python3 tools/shot.py "$OUT/zs.fs-uae" "$OUT/zs-script.txt" "$OUT/zs" \
    >"$OUT/shot.log" 2>&1
for f in win blue full back small nokey desk; do
    debugfs -R "dump /root/zx/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/$f.raw" ] && python3 tools/ztmodel.py png "$OUT/$f.raw" 800 600 4 "$OUT/$f.png" >/dev/null 2>&1
done
for f in s1 s2 s3 s4 conf1; do debugfs -R "dump /root/zx/$f.txt $OUT/$f.txt" "$B/zenix.hdf" >/dev/null 2>&1; done
[ -n "$ZD_SHOTS" ] && mkdir -p "$ZD_SHOTS" && cp "$OUT"/{win,full,small}.png "$ZD_SHOTS/" 2>/dev/null
python3 - "$OUT" <<'EOF'
import os, re, sys
out = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print("%s %s" % ("PASS" if ok else "FAIL", what))
    bad += not ok
def text(n):
    p = "%s/%s.txt" % (out, n)
    return open(p, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(p) else ""
class Shot:
    def __init__(s, n):
        p = "%s/%s.raw" % (out, n)
        s.d = open(p, "rb").read() if os.path.exists(p) else b""
        s.ok = len(s.d) >= 800 * 600 * 4
    def px(s, x, y):
        i = (y * 800 + x) * 4
        return tuple(s.d[i + 1:i + 4])
    def box(s, c):                      # the first block of colour c: its top left and size, whole or nothing
        for y in range(600 if s.ok else 0):
            for x in range(800):
                if s.px(x, y) == c:
                    w = h = 0
                    while x + w < 800 and s.px(x + w, y) == c: w += 1
                    while y + h < 600 and s.px(x, y + h) == c: h += 1
                    full = all(s.px(i, j) == c for j in range(y, y + h) for i in range(x, x + w))
                    return (x, y, w, h) if full else (x, y, 0, 0)
        return None
RED, GREEN, BLUE = (255, 0, 0), (0, 255, 0), (0, 0, 255)
s1, s2, s3, s4 = map(text, "s1 s2 s3 s4".split())
win, blue, full, back, small, nokey, desk = map(Shot, "win blue full back small nokey desk".split())
# gscreen's red block is 57 x 29 of the Amiga's pixels, 8, 13 from its window's corner (28, 33 from the screen's)
r = win.box(RED)
check("size 640 x 512" in s1, "the window's inside is 640 x 512 for a 640 x 256 screen")
check(bool(r) and r[2:] == (57, 58), "the program's own red, exactly, every line twice (%s)" % (r,))
g = win.box(GREEN)
check(bool(g and r) and (g[0] - r[0], g[1] - r[1]) == (180, 140), "the second window where the screen has it, in green (%s)" % (g,))
def clicked(s, box, at, n):
    m = re.findall(r"gscreen: button 1 68 (\d+) (\d+)", s)
    if not box or len(m) <= n:
        return False, "no click %d (%s)" % (n, m)
    want = (8 + at[0] - box[0], 13 + (at[1] - box[1]) // 2)
    return tuple(map(int, m[n])) == want, "%s, wanted %s" % (m[n], want)
ok, why = clicked(s1, r, (80, 150), 0)
check(ok, "a click in the window is at the Amiga's coordinates (%s)" % why)
b = blue.box(BLUE)
check(bool(b) and r and b[:2] == r[:2] and b[2:] == (57, 58), "a colour the program changes shows at once (%s)" % (b,))
f = full.box(BLUE)
check(f == (80 + 28, 44 + 66, 57, 58), "the whole display: the picture 640 x 512 in the middle (%s)" % (f,))
edge = [full.px(x, y) for x, y in ((0, 0), (799, 0), (0, 599), (799, 500), (400, 20), (400, 580), (40, 300), (760, 300))] if full.ok else []
check(bool(edge) and set(edge) == {(0, 0, 0)}, "... black around it, no bar, no frame")
ok, why = clicked(s1, f, (130, 130), 1)
check(ok, "... a click there at the Amiga's coordinates (%s)" % why)
check(bool(b) and back.box(BLUE) == b, "the key again: the window, where it was (%s)" % (back.box(BLUE),))
check(text("conf1").split("\n")[:1] == ["gscreen window"], "the last way remembered: %r" % text("conf1"))
check("gscreen: end" in s1 and "rc 0" in s1, "the frame's close gadget closed the Amiga window: the program ended")
q = small.box(RED)                      # 400 x 360 at 5/3: 666 x 600
check(bool(q) and abs(q[2] - 57 * 666 / 400) <= 1.5 and abs(q[3] - 58 * 600 / 360) <= 1.5, "ZINE_SCREEN=full: a 400 x 180 screen to the display's edge, its shape kept (%s)" % (q,))
check("rc 0" in s2, "... ended")
n = nokey.box(RED)
check(bool(n) and n[2:] == (57, 58) and nokey.ok and nokey.px(0, 599) != (0, 0, 0), "the file: this program in a window, no key (%s)" % (n,))
k = desk.box(RED)                       # 800 x 600 in at most 784 x 528: 704 x 528
check("screen 0 800 x 600" in s4 and bool(k) and abs(k[2] - 57 * 0.88) <= 1.5 and abs(k[3] - 29 * 0.88) <= 1.5,
      "a screen as large as the desktop: the whole of it, its shape kept (%s)" % (k,))
check("rc 0" in s4, "... ended")
for i, s in enumerate((s1, s2, s3, s4)):
    l = [x for x in s.split("\n") if re.search("refused|not understood|does not have", x)]
    check(not l and s, "run %d: nothing refused (%s)" % (i + 1, l[:2]))
sys.exit(bad != 0)
EOF
