#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The JPEG decoder's assembler (display/img/jpeg68k.S, DESIGN D70 stage 11, docs/d70-zenith.md 27.2) on a 68020 in
# FS-UAE (an A1200, 68EC020 at 14 MHz, cycle exact, 4 MB of fast RAM): /lib/img/jpeg (the entropy loop and the 8 x 8
# IDCT in assembler) against the same decoder with jpeg.c's C there (img-jpegc, built for this test only), whose
# output the PC's img-host-test and zview-test hold exact. Pictures made from numbers (tools/mkzvtest.py's scene and
# landscape, cjpeg): a 1600 x 1200 photo (4:2:0, q 88) as a thumbnail (1/8), fitted (1/2, averaged) and at 800 x 600
# (-q); 640 x 480 at full size in 4:4:4 q 95, 4:2:0 with a restart marker every row of blocks, 4:2:2 at q 100 (large
# coefficients: the slow way's codes), grey, 33 x 17 and 1 x 1. Every stream's MD5 must be the C decoder's; the times
# of both are said (an emulator's figures: the speed up, not a claim about hardware).
# usage: tools/jpeg68k-test.sh            (ZENIX_SERIAL, ZENIX_OUT, ZENIX_BUILD as the other tests)
cd "$(dirname "$0")/.." || exit 1
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-jpeg68k.XXXXXX")}; mkdir -p "$OUT"
BD=${ZENIX_BUILD:-build}
for t in cjpeg; do command -v $t >/dev/null || { echo "FAIL $t is missing (libjpeg-turbo's tools)"; exit 1; }; done
tools/seed-make.sh -s BUILD=$BD "$BD/zenix.adf" "$BD/zenix.hdf" "$BD/img-jpeg.zx" "$BD/img-jpegc.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL the build"; grep -v 'RWX permissions' "$OUT/build.log" | tail -5; exit 1; }
D=$OUT/data; rm -rf "$D"; mkdir -p "$D"
python3 - "$D" <<'PY' || { echo "FAIL the test pictures"; exit 1; }
import os, subprocess, sys
sys.path.insert(0, "tools")
from mkzvtest import scene, landscape
from PIL import Image
d = sys.argv[1]
Image.fromarray(landscape(1600, 1200)).save(os.path.join(d, "photo.jpg"), quality=88, subsampling=2)
s = Image.fromarray(scene(640, 480))
s.save(os.path.join(d, "s444.jpg"), quality=95, subsampling=0)
s.convert("L").save(os.path.join(d, "grey.jpg"), quality=85)
s.resize((33, 17)).save(os.path.join(d, "odd.jpg"), quality=90)
s.resize((1, 1)).save(os.path.join(d, "one.jpg"), quality=90)
ppm = os.path.join(d, "s.ppm")
s.save(ppm)
subprocess.run(["cjpeg", "-quality", "85", "-sample", "2x2", "-restart", "1", "-outfile", os.path.join(d, "s420r.jpg"), ppm], check=True)
subprocess.run(["cjpeg", "-quality", "100", "-sample", "2x1", "-outfile", os.path.join(d, "s422q.jpg"), ppm], check=True)
os.remove(ppm)
PY
cp "$BD/zenix.hdf" "$OUT/zenix.hdf.orig" 2>/dev/null
{
    echo "mkdir /root/jt"
    for f in "$D"/*.jpg; do echo "write $f /root/jt/$(basename "$f")"; done
    echo "write $BD/img-jpeg.zx /root/jt/jasm"; echo "sif /root/jt/jasm mode 0100755"
    echo "write $BD/img-jpegc.zx /root/jt/jc"; echo "sif /root/jt/jc mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$BD/zenix.hdf" >"$OUT/debugfs.log" 2>&1
# each case: NAME, the decoder's options, the file
CASES=("thumb|-s 200 150|photo.jpg" "fit|-s 624 468|photo.jpg" "quick|-q -s 800 600|photo.jpg" "s444|-s 640 480|s444.jpg"
       "s420r|-s 640 480|s420r.jpg" "s422q|-s 640 480|s422q.jpg" "grey|-s 640 480|grey.jpg" "odd|-s 33 17|odd.jpg"
       "one|-s 1 1|one.jpg")
[ -n "$JT_CASES" ] && IFS=";" read -r -a CASES <<<"$JT_CASES"    # (by hand: JT_CASES="thumb|-s 200 150|photo.jpg;...")
S=$OUT/script.txt
echo 'wait zenix:/# 120' > "$S"
echo 'send cd /root/jt; echo ==s""tart\r' >> "$S"
echo 'wait ==start\n 30' >> "$S"
for c in "${CASES[@]}"; do
    IFS='|' read -r n o f <<<"$c"
    for v in jasm jc; do
        echo "send echo ==$n-$v; ./$v $o $f | md5sum; time ./$v $o $f > /dev/null; echo ==e""nd-$n-$v\\r" >> "$S"
        echo "wait ==end-$n-$v\\n 900" >> "$S"
    done
done
echo 'send echo ==a""ll\r' >> "$S"
echo 'wait ==all\n 30' >> "$S"
echo 'stop' >> "$S"
ZENIX_BUILD=$BD tools/run-test.sh fsuae/a1200-020-fast.fs-uae 3600 "$S" 2>&1 | tr -d '\r' > "$OUT/run.log"
cp "$OUT/zenix.hdf.orig" "$BD/zenix.hdf" 2>/dev/null; rm -f "$OUT/zenix.hdf.orig"
python3 - "$OUT/run.log" "${CASES[@]}" <<'PY'
import re, sys
sys.path.insert(0, "tools")
from screenlog import Log
L = Log(sys.argv[1])
rows = []
for c in sys.argv[2:]:
    n = c.split("|")[0]
    got = {}
    for v in ("jasm", "jc"):
        m = re.search(r"^==%s-%s\n(.*?)^==end-%s-%s$" % (n, v, n, v), L.text, re.M | re.S)
        t = m.group(1) if m else ""
        md = re.search(r"^([0-9a-f]{32})", t, re.M)
        tm = re.search(r"^real\t(\d+)m(\d+)\.(\d+)s$", t, re.M)
        got[v] = (md and md.group(1), tm and int(tm.group(1)) * 60 + int(tm.group(2)) + int(tm.group(3)) / 1000)
    ok = got["jasm"][0] is not None and got["jasm"][0] == got["jc"][0]
    L.check(ok, "%s (%s): the assembler's stream is the C's, byte for byte (MD5 %s)" % (n, c.split("|")[1], got["jasm"][0]),
            got)
    rows.append((n, got["jc"][1], got["jasm"][1]))
print("     the decoder's time, C -> assembler (FS-UAE's A1200, 68EC020 14 MHz, cycle exact: an emulator's figures):")
for n, a, b in rows:
    if a and b:
        print("       %-6s %7.2f s -> %7.2f s  (%.0f %% less)" % (n, a, b, 100 * (a - b) / a))
L.waits()
L.done()
PY
