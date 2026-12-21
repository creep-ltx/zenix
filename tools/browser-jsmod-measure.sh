#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DESIGN D120 (docs/d120-js-module.md 11): the browser's start time and memory with JavaScript off and on, the one
# program with its JavaScript part against the two programs before it, on one FS-UAE boot of a 68020 (8 MB fast +
# 16 MB Zorro III, as tools/browser-test.sh). Emulator figures: no claim about a real Amiga's speed.
# Each run starts a browser with js.html (tools/tests/browser) from the disk at the window place browser-check.py
# knows, waits until the page is drawn (ztgallery's waitpixel: the page's background without scripts; the timer's
# block, drawn by the page's scripts 1.5 s after its load, with them) and quits with Ctrl+Q. The runs: OLD's zenith-web
# (JavaScript off), the new zenith-web (off), OLD's zenith-web-js with no bytecode cached, the new zenith-web -j (the
# cache warm), OLD's zenith-web-js (warm), the new -j with no cache. Printed: the time from the start to the page
# drawn, the memory the program held at its start, the fast RAM free when the page was done, the JavaScript part's
# load, the memory in use.
# usage: tools/browser-jsmod-measure.sh OLD_BUILD   (a build of the commit before D120 holding zenith-web.zx and
# zenith-web-js.zx; ZENIX_SERIAL, ZENIX_OUT, ZENIX_FAST as other tests)
cd "$(dirname "$0")/.." || exit 1
OLD=$1
[ -f "$OLD/zenith-web.zx" ] && [ -f "$OLD/zenith-web-js.zx" ] || { echo "usage: tools/browser-jsmod-measure.sh OLD_BUILD" >&2; exit 2; }
OLD=$(cd "$OLD" && pwd)
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-jsmod-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-jsmod.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
[ -n "$ZT_KEEP" ] || trap 'rm -rf "$B"' EXIT
rm -f "$B/zenix.hdf"
make -s -j8 BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-web.zx" "$B/zenith-web-js.zx" "$B/zenith-web-js-part" "$B/zenith-web-js-fpu-part" \
    >"$OUT/build.log" 2>&1 || { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 64M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
D=$OUT/data; rm -rf "$D"; mkdir -p "$D"
python3 - > "$D/s.txt" <<'EOP'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("bc", "tools/browser-check.py"); bc = importlib.util.module_from_spec(spec)
sys.argv = ["browser-check.py"]; spec.loader.exec_module(bc)
page = "file:///root/zw/js.html"
s = ["session", "sleep 1500"]
def run(cmd, where, rgb):
    return ["run %s -v -at %d %d %s" % ((cmd,) + bc.FRAME + (page,)),
            "waitpixel 900 %d %d %s" % (where + (rgb,)), "sleep 1000"] + bc.ctrl("q", 3000)
nojs, js = (bc.PAGEBG, "f0f0d0"), (bc.TIMERBLOCK, "e07010")
s += run("/bin/zenith-web-old", *nojs) + run("/bin/zenith-web", *nojs)
s += ["run /bin/rm -rf /root/.cache/zenith-web", "sleep 300"] + run("/bin/zenith-web-js-old", *js)
s += run("/bin/zenith-web -j", *js) + run("/bin/zenith-web-js-old", *js)
s += ["run /bin/rm -rf /root/.cache/zenith-web", "sleep 300"] + run("/bin/zenith-web -j", *js)
s += ["key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 600", "quit"]
print("\n".join(s))
EOP
printf 'date -s "2026-12-21 12:00:00"\nfree\necho setup-done\n' > "$D/setup.sh"
{
    echo "mkdir /root/zw"
    for f in s.txt setup.sh; do echo "rm /root/zw/$f"; echo "write $D/$f /root/zw/$f"; done
    echo "rm /root/zw/js.html"; echo "write tools/tests/browser/js.html /root/zw/js.html"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    tools/zweb-files.sh "$B"
    echo "rm /bin/zenith-web-old"; echo "write $OLD/zenith-web.zx /bin/zenith-web-old"; echo "sif /bin/zenith-web-old mode 0100755"
    echo "rm /bin/zenith-web-js-old"; echo "write $OLD/zenith-web-js.zx /bin/zenith-web-js-old"; echo "sif /bin/zenith-web-js-old mode 0100755"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
python3 - > "$OUT/script.txt" <<'EOP'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("bc", "tools/browser-check.py"); bc = importlib.util.module_from_spec(spec)
sys.argv = ["browser-check.py"]; spec.loader.exec_module(bc)
s = ["wait zenix:/# 150", "sleep 2"] + bc.send("sh /root/zw/setup.sh") + ["wait setup-done 120"]
s += bc.send("/bin/ztgallery -fb %dx%dx4 -s /root/zw/s.txt" % (bc.W, bc.H)) + ["wait zenith: leaving 5000", "sleep 8", "shot end"]   # (a shot line: the run lasts until the script ends)
print("\n".join(s))
EOP
ZENIX_FSUAE_SET="cpu=68020;fast_memory=8192;zorro_iii_memory=16384" ZENIX_BUILD="$B" \
    python3 tools/fsuae_conf.py fsuae/a1200-020-fast.fs-uae "$OUT/m.fs-uae" || exit 1
sed -i "s|^hard_drive_0 = .*|hard_drive_0 = $B/zenix.hdf|" "$OUT/m.fs-uae"
ZOOMOUT=0 SHOT_LIMIT=5000 timeout -k 20 5100 python3 tools/shot.py "$OUT/m.fs-uae" "$OUT/script.txt" "$OUT/m" \
    >"$OUT/shot.log" 2>&1
L=$OUT/m-serial-all.txt; tr -d '\r' < "$OUT/m.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$L"
python3 - "$L" <<'EOP'
import re, sys
names = ["before: zenith-web (off)", "D120: zenith-web (off)", "before: zenith-web-js cold", "D120: zenith-web -j warm",
         "before: zenith-web-js warm", "D120: zenith-web -j cold"]
runs, cur = [], None
for l in open(sys.argv[1], errors="replace"):
    l = l.strip()
    m = re.search(r"ztgallery: run (/bin/\S+)", l)
    if m and "zenith-web" in m.group(1):
        cur = {"prog": names[len(runs)] if len(runs) < len(names) else m.group(1), "draw": "?", "held": "?", "free": "?", "use": "?", "js": "", "part": ""}
        runs.append(cur)
        continue
    if cur is None:
        continue
    m = re.search(r"waitpixel .*: (shown|not in time) .* after (\d+) ms", l)
    if m: cur["draw"] = m.group(2) if m.group(1) == "shown" else "not drawn (%s)" % m.group(2)
    m = re.search(r"zenith-web(?:-js)?: memory at start: (\d+) KB held", l)
    if m: cur["held"] = m.group(1)
    m = re.search(r"zenith-web(?:-js)?: done file:///root/zw/js.html: .*fast RAM free (\d+) KB \(in use (\d+) KB.*?\)(?:, JavaScript (\d+) KB)?", l)
    if m: cur["free"], cur["use"], cur["js"] = m.group(1), m.group(2), m.group(3) or ""
    m = re.search(r"js: (\S+) read and placed in (\d+) ms", l)
    if m: cur["part"] = m.group(2)
print("%-28s %12s %10s %12s %10s %9s %9s" % ("program", "drawn after", "held KB", "free KB", "in use KB", "JS KB", "part ms"))
for r in runs:
    print("%-28s %12s %10s %12s %10s %9s %9s" % (r["prog"], r["draw"], r["held"], r["free"], r["use"], r["js"], r["part"]))
EOP
