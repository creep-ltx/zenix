#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The desktop audit of 2026-12-24, its findings that only the real machine shows, in FS-UAE through the cage rig: an
# A1200 (68020) with 24 MB and a pretend card of 800 x 600 at 32 bits, Zenith installed as its package gives it;
# ztgallery -s starts the session and drives it. Each check names its finding (docs: the audit's report).
#  04  zenith-calc started with 40 "(" and with 60 "-": no "overflowed its user stack" from the kernel; it runs on
#  03  zenith-pdf with an operand of 32 and of 200 nested arrays, 9 and 40 forms inside each other, a catalogue of 32
#      nested arrays: the same; each window is there (the real 16/24 KB stacks, which no PC test has)
#  17  a three-page PDF: its first page drawn once, not twice; Down draws only the rows that came in
#  01  user's program copies; the session becomes guest's (DPY_SESSION, as dlogin's next login): the clipboard is empty
#  15  ... and user's program, dropped by the server, has ended (it ran on unseen)
#  12  twenty calculators at once: twenty windows (sixteen programs was the ceiling)
#  11  400 one-pixel pictures asked by one program: 128 given; the theme switch after it still has its pictures
#  02  the launcher runs /bin/false: a notice on the screen says it could not start
#  08  the launcher's field: typed text copied with Ctrl-C is the clipboard; a clipboard pasted with Ctrl-V is run
#  13  zenith-irc's "Connect to a network" form: the session's close (Amiga+Q) closes it
# And on the classic desktop (the chipset's 640 x 256 in 16 pens, zdesk):
#  19  zenith-pdf shows the page (it was an empty grey area): the screenshot's page is white with ink
# Screenshots: OUT/za-notice.png, OUT/za-twenty.png, OUT/zb-pdf.png; copied to ZT_SHOTS when set.
# usage: tools/zaudit-test.sh [zenith] [classic]     (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-za-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zaudit.XXXXXX")}; mkdir -p "$OUT"
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
PARTS=${*:-zenith classic}
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-calc.zx" "$B/zenith-pdf.zx" "$B/zenith-irc.zx" "$B/libzt.1" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
rm -rf "$OUT/data"; mkdir -p "$OUT/data"
D=$OUT/data
python3 - "$D" <<'PYEOF'
import sys
d = sys.argv[1]
def handpdf(objs):
    out = b"%PDF-1.4\n"
    offs = []
    for i, o in enumerate(objs):
        offs.append(len(out))
        out += b"%d 0 obj\n" % (i + 1) + o + b"\nendobj\n"
    x = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objs) + 1)
    for o in offs: out += b"%010d 00000 n \n" % o
    out += b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objs) + 1, x)
    return out
def stream(data, extra=b""):
    return b"<< /Length %d %s>>\nstream\n" % (len(data), extra) + data + b"\nendstream"
page = b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>"
font = b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"
def onepage(content, cat=b""):
    return handpdf([b"<< /Type /Catalog /Pages 2 0 R " + cat + b">>", b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>", page, stream(content), font])
box = b"0.2 0.4 0.8 rg 50 700 200 50 re f "
for n in (32, 200):
    open("%s/cnest%d.pdf" % (d, n), "wb").write(onepage(box + b"[" * n + b"1" + b"]" * n + b" TJ " + box))
open(d + "/nest32.pdf", "wb").write(onepage(box, b"/X " + b"[" * 32 + b"1" + b"]" * 32 + b" "))
for n in (9, 40):
    objs = [b"<< /Type /Catalog /Pages 2 0 R >>", b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Resources << /XObject << /F1 5 0 R >> >> >>",
            stream(box + b"q /F1 Do Q")]
    for i in range(n):
        last = i == n - 1
        body = b"0.8 0.2 0.2 rg 50 500 200 50 re f" if last else b"q /F%d Do Q" % (i + 2)
        res = b"" if last else b"/Resources << /XObject << /F%d %d 0 R >> >> " % (i + 2, i + 6)
        objs.append(stream(body, b"/Type /XObject /Subtype /Form /BBox [0 0 612 792] " + res))
    open("%s/form%d.pdf" % (d, n), "wb").write(handpdf(objs))
# three pages of text
objs = [b"<< /Type /Catalog /Pages 2 0 R >>", b"<< /Type /Pages /Kids [3 0 R 5 0 R 7 0 R] /Count 3 >>"]
for pg in range(3):
    lines = b"".join(b"BT /F1 12 Tf 72 %d Td (Page %d line %d: the quick brown fox jumps over the lazy dog) Tj ET " % (740 - 16 * i, pg + 1, i) for i in range(40))
    objs.append(b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents %d 0 R /Resources << /Font << /F1 9 0 R >> >> >>" % (len(objs) + 2))
    objs.append(stream(lines))
objs.append(font)
open(d + "/doc.pdf", "wb").write(handpdf(objs))
PYEOF
K() { printf 'key %s %s\nsleep %s\n' "$1" "${3:-}" "${2:-150}"; }
T() { python3 tools/keycodes.py -c 8 "$1" | while read -r l; do echo "raw $l"; echo "sleep 40"; done; }
CLOSE='key 0x10 0x66\nsleep 500\n'        # Amiga+Q: the focused window closed
{
    printf 'session\nsleep 2500\n'
    # 04, 03: the parsers on the real stacks
    printf 'run /bin/echo za-stack-begin\n'
    printf 'run /bin/zenith-calc ((((((((((((((((((((((((((((((((((((((((1\nsleep 900\n'
    printf 'run /bin/zenith-calc 0------------------------------------------------------------1\nsleep 900\n'
    for f in cnest32 cnest200 nest32 form9 form40; do printf 'run /bin/zenith-pdf -v /root/za/%s.pdf\nsleep 1500\n' $f; done
    printf 'order\nrun /bin/echo za-stack-end\nsleep 100\n'
    for i in 1 2 3 4 5 6 7 8 9 10; do printf "$CLOSE"; done     # (seven windows, and some to spare)
    # 17: the first page once
    printf 'run /bin/echo za-doc-begin\nrun /bin/zenith-pdf -v /root/za/doc.pdf\nsleep 6000\nkey 0x4D\nsleep 1500\nrun /bin/echo za-doc-end\nsleep 100\n'"$CLOSE"
    # 12: twenty programs
    for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do printf 'run /bin/zenith-calc\nsleep 500\n'; done
    printf 'sleep 800\norder\nmoveto 400 590\nsleep 300\ndump /root/za/twenty.raw\n'
    for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do printf "$CLOSE"; done
    # 11: a program that takes pictures without end; the theme's pictures after it
    printf 'imgflood 400\nsleep 200\n'
    # 02, 08: the launcher's field and a program that cannot start
    printf 'key 0x13 0x66\nsleep 600\n'; T 'copied-by-the-field'
    K 0x33 300 0x63                             # Ctrl-C
    K 0x45 400                                  # Esc
    printf 'clip field\nclipset /bin/false\nkey 0x13 0x66\nsleep 600\n'
    K 0x34 400 0x63                             # Ctrl-V
    K 0x44 2500                                 # Return: run
    printf 'moveto 400 590\nsleep 300\ndump /root/za/notice.raw\n'
    K 0x44 400                                  # Return: the notice's OK
    # 13: IRC's form and its close
    printf 'run /bin/zenith-irc -v\nsleep 3000\n'"$CLOSE"'sleep 500\n'"$CLOSE"
    # 01, 15: the clipboard and the programs of the last user
    printf 'sessionuid 1000\nrun /bin/sudo -u user /bin/zenith-calc 123456789*8\nsleep 1500\n'
    K 0x33 400 0x63                             # Ctrl-C: the result copied
    printf 'clip before\nrun /bin/echo za-ps-before\nrun /bin/ps\nsleep 300\nsessionuid 1001\nsleep 500\nclip after\nrun /bin/echo za-ps-after\nrun /bin/ps\nsleep 300\n'
    printf 'sessionuid 0\nsleep 300\n'
    printf 'key 0x40 0x66\nsleep 100\nkey 0x4C\nkey 0x44\nsleep 3000\nquit\n'
} > "$D/s.txt"
run_zenith() {
    {
        echo "mkdir /root/za"
        for f in "$D"/*; do echo "write $f /root/za/$(basename "$f")"; done
        echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
        echo "rm /bin/zenith-irc"; echo "write $B/zenith-irc.zx /bin/zenith-irc"; echo "sif /bin/zenith-irc mode 0100755"
        echo "mkdir /usr/share/zenith"; echo "mkdir /usr/share/zenith/apps"
        echo "rm /usr/share/zenith/apps/irc.app"; echo "write display/zirc/irc.app /usr/share/zenith/apps/irc.app"
    } > "$OUT/debugfs.cmd"
    debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
    cat >"$OUT/za-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send mkdir -p /.config/zenith; echo theme daylight > /.config/zenith/settings\r
sleep 2
send ztgallery -fb 800x600x4 -s /root/za/s.txt\r
wait zenith: leaving 3000
sleep 8
send dmesg | tail -30; ps; sync; echo za-end-$((40+2))\r
wait za-end-42 60
shot end
EOS
    ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py \
        fsuae/a1200-020-fast.fs-uae "$OUT/za.fs-uae" || return 1
    ZOOMOUT=0 SHOT_LIMIT=3200 python3 tools/shot.py "$OUT/za.fs-uae" "$OUT/za-script.txt" "$OUT/za" >"$OUT/shot.log" 2>&1
    L=$OUT/za-serial-all.txt; tr -d '\r' < "$OUT/za.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
    for f in twenty notice; do
        debugfs -R "dump /root/za/$f.raw $OUT/$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
        python3 tools/ztmodel.py png "$OUT/$f.raw" 800 600 4 "$OUT/za-$f.png" >/dev/null 2>&1
    done
    grep -a 'ztgallery: \(clip\|imgflood\|order\)\|zenith: notice\|overflowed\|zenith-irc: form\|zenith-pdf: \(shown\|drawn\)' "$L" | sed 's/^/  /' | cut -c1-220 | head -60
    part() { awk -v a="$1" -v b="$2" 'index($0, a) { on = 1 } on { print } index($0, b) { on = 0 }' "$L"; }
    ! grep -aq 'overflowed its user stack' "$L"; check "03, 04: no program overran its stack (the kernel's guard said nothing)" $?
    o=$(part za-stack-begin za-stack-end | grep -a 'ztgallery: order' | tail -1)
    nc=$(echo "$o" | tr '|' '\n' | grep -c 'Calculator'); np=$(part za-stack-begin za-stack-end | grep -ac 'zenith-pdf: shown')
    [ "$nc" -ge 2 ] && [ "$np" -ge 5 ]; check "03, 04: both calculators and the five PDFs with nested arrays and forms are open ($nc calculators, $np viewers shown)" $?
    nd=$(part za-doc-begin za-doc-end | grep -ac 'zenith-pdf: drawn rows 0-')
    [ "$nd" = 1 ]; check "17: the first page of a three-page PDF drawn once ($nd times)" $?
    sc=$(part za-doc-begin za-doc-end | grep -a -o 'zenith-pdf: drawn rows [0-9]*-[0-9]*' | sed -n 2p | sed 's/.*rows //')
    [ -n "$sc" ] && [ "${sc%-*}" -gt 0 ] && [ $(( ${sc#*-} - ${sc%-*} )) -le 80 ]
    check "17: Down scrolls by copying: only the rows that came in are drawn (rows $sc)" $?
    nt=$(grep -a 'ztgallery: order' "$L" | sed -n 2p | tr '|' '\n' | grep -c 'Calculator')
    [ "$nt" -ge 20 ]; check "12: twenty calculators at once: $nt windows (sixteen programs was the ceiling)" $?
    grep -aq 'ztgallery: imgflood 400: 12[4-8] made' "$L"; got=$?; check "11: 400 one-pixel pictures asked by one program: $(grep -a -o 'imgflood 400: [0-9]* made' "$L" | head -1)" $got
    grep -aq "ztgallery: clip field: [0-9]* type 'text' len 19 'copied-by-the-field'" "$L"; check "08: Ctrl-C in the launcher's field: the clipboard has its text" $?
    grep -aq 'zenith: notice: false could not start' "$L"; check "08, 02: the clipboard pasted into the launcher with Ctrl-V and run; /bin/false: a notice says it could not start" $?
    [ -s "$OUT/za-notice.png" ]; check "02: the notice's screenshot (za-notice.png)" $?
    n1=$(grep -an 'zenith-irc: form open' "$L" | head -1 | cut -d: -f1); n2=$(grep -an 'zenith-irc: form cancelled' "$L" | head -1 | cut -d: -f1)
    [ -n "$n1" ] && [ -n "$n2" ] && [ "$n1" -lt "$n2" ]; check "13: the close of zenith-irc's form closes it" $?
    grep -aq "ztgallery: clip before: [0-9]* type 'text' len 9 '987654312'" "$L"; check "01: user's calculator copied its result (the clipboard: 987654312)" $?
    grep -a 'ztgallery: clip after:' "$L" | grep -avq '987654312' && grep -aq 'ztgallery: clip after:' "$L"; got=$?; check "01: guest's session: the clipboard does not hold it ($(grep -a -o 'clip after: .*' "$L" | head -1))" $got
    part za-ps-before za-ps-after | grep -aq 'zenith-calc' && ! awk 'index($0, "za-ps-after") { on = 1 } on' "$L" | grep -a -m1 -B200 'za-end' | grep -aq 'zenith-calc'
    check "15: user's calculator, dropped by the server for guest's session, has ended" $?
    if [ -n "$ZT_SHOTS" ]; then mkdir -p "$ZT_SHOTS"; cp "$OUT"/za-*.png "$ZT_SHOTS/" 2>/dev/null; fi
}
run_classic() {
    # the classic desktop: zdesk on the chipset's screen, on the same image (no card without ztgallery's pretend one)
    # (only where the first part did not make it: debugfs's mkdir of a folder that is there leaves half an inode behind)
    debugfs -R "stat /root/za" "$B/zenix.hdf" 2>/dev/null | grep -q directory || debugfs -w -R "mkdir /root/za" "$B/zenix.hdf" >/dev/null 2>&1
    debugfs -w -R "write $D/doc.pdf /root/za/doc.pdf" "$B/zenix.hdf" >/dev/null 2>&1
    cat >"$OUT/zb-script.txt" <<'EOS'
wait zenix:/# 150
sleep 2
send zdesk -v > /tmp/z.log 2>&1 &\r
sleep 14
send zenith-pdf -v /root/za/doc.pdf > /tmp/p.log 2>&1 &\r
sleep 90
shot pdf
send cat /tmp/p.log; echo zb-end-$((40+2))\r
wait zb-end-42 30
EOS
    ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/zb.fs-uae" || return 1
    ZOOMOUT=0 SHOT_LIMIT=600 python3 tools/shot.py "$OUT/zb.fs-uae" "$OUT/zb-script.txt" "$OUT/zb" >"$OUT/shot2.log" 2>&1
    L2=$OUT/zb-serial-all.txt; tr -d '\r' < "$OUT/zb.serial.log" > "$L2"
    grep -a 'zenith-pdf: ' "$L2" | sed 's/^/  /' | head -8
    [ -s "$OUT/zb-pdf.png" ] && python3 - "$OUT/zb-pdf.png" <<'PYEOF'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGB")
w, h = im.size
px = im.load()
white = dark = 0
for y in range(h // 5, h * 4 // 5, 2):
    for x in range(w // 4, w * 3 // 4, 2):
        r, g, b = px[x, y]
        if r > 215 and g > 215 and b > 215: white += 1
        elif r < 90 and g < 90 and b < 90: dark += 1
n = (h * 3 // 5 // 2) * (w // 2 // 2)
print("  the middle of the screen: %d %% white, %d %% dark of %d pixels" % (white * 100 // n, dark * 100 // n, n))
sys.exit(0 if white * 100 // n >= 25 and dark * 1000 // n >= 5 else 1)
PYEOF
    check "19: the classic desktop: zenith-pdf's page is white with its text's ink (zb-pdf.png)" $?
    if [ -n "$ZT_SHOTS" ]; then mkdir -p "$ZT_SHOTS"; cp "$OUT"/zb-pdf.png "$ZT_SHOTS/" 2>/dev/null; fi
}
for p in $PARTS; do
    case $p in zenith) run_zenith ;; classic) run_classic ;; *) echo "FAIL no part $p"; pass=0 ;; esac
done
exit $((1 - pass))
