#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Local time everywhere (DESIGN D128, docs/d128-local-time.md 7) in FS-UAE: the stock A1200 with 4 MB of fast RAM, the zone
# Europe/Stockholm in /etc/clock. A card as tools/pfs3-test.sh's: the ext2 root and an RDB with a PFS3 and an FFS volume
# whose files carry AmigaOS's own datestamps (local time), and a FAT floppy made by mtools in Stockholm's time.
# Checked: date (shown, typed, -u, TZ=), ls -l and stat of a summer's and a winter's file, touch, tar, the three
# volumes read, FFS written (the stamp on the disk judged on the PC), the C library (Lua), unlha, hwclock, daylight
# saving off, a zone changed while a program runs. The panel's clock: tools/zclock-test.sh; mail: tools/mail-test.sh.
#   tools/localtime-test.sh
# LT_LS=FILE: an ls.zx of before, timed against this one over a folder of 500 files (printed, not checked).
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD="$BD" all >/dev/null 2>&1 || { echo "FAIL the build"; exit 1; }
OUT=${ZENIX_OUT:-/tmp/zenix-localtime}; mkdir -p "$OUT"
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-localtime-serial}
export LC_ALL=C.UTF-8 MTOOLS_SKIP_CHECK=1
CARD=$OUT/card.hdf F=$OUT/df1.adf R=$OUT/root.hdf L=$OUT/lt.log
cp "$BD/zenix.hdf" "$R"
printf 'time-zone Europe/Stockholm\nbattery-clock local\n' > "$OUT/clock"
cat > "$OUT/run.lua" <<'EOS'
-- a running program while /etc/clock changes under it
local t = 1784030422
print("lua-1 " .. os.date("%Y-%m-%d %H:%M:%S %Z", t))
print("lua-2 " .. os.date("%H:%M %Z %z", 1768476030) .. " " .. os.date("!%H:%M", t))
print("lua-3 " .. os.time{year=2026, month=7, day=14, hour=14, min=0, sec=22} .. " " .. os.time{year=2026, month=1, day=15, hour=12, min=20, sec=30})
local f = io.open("/etc/clock", "w"); f:write("time-zone Asia/Kolkata\n"); f:close()
os.execute("sleep 7")
print("lua-4 " .. os.date("%H:%M %Z", t))
f = io.open("/etc/clock", "w"); f:write("time-zone Europe/Stockholm\ndaylight-saving off\n"); f:close()
os.execute("sleep 7")
print("lua-5 " .. os.date("%H:%M %Z", t))
EOS
cat > "$OUT/lt.sh" <<'EOS'
date -s "2026-07-14 14:00:22" > /dev/null; date "+d1 %F %H:%M %Z"; date -u "+d2 %F %H:%M %Z"
TZ=America/New_York date "+d3 %F %H:%M %Z"; TZ=IST-5:30 date "+d4 %H:%M %Z"; echo d5 $(( ($(date +%s) - 1784030422) / 60 ))
date | grep -c 'CEST 2026' | sed 's/^/d6 /'
touch /tmp/now; ls -l /tmp/now; stat /tmp/now
cd /tests; tar xf lt.tar; ls -l lt/summer lt/winter lt/old; stat lt/summer lt/winter
TZ=America/New_York ls -l lt/summer | sed 's/^/ny /'
unlha l lt0.lha; unlha l lt2.lha; unlha x -d /tmp lt0.lha; TZ=UTC0 stat /tmp/lhafile | grep Modify | sed 's/^/lha /'
mkdir -p /mnt /ffs /flop
mount ide0p3 /mnt; mount -o rw ide0p4 /ffs; mount -t fat df1 /flop; mount
ls -l /mnt; stat /mnt/sommar; ls -l /ffs; ls -l /flop; stat /ffs/amiga /flop/SOMMAR.TXT | grep Modify | sed 's/^/vol /'
cp -p /tests/lt/winter /ffs/winter; cp -p /tests/lt/summer /ffs/summer; ls -l /ffs/winter /ffs/summer
stat /ffs/winter /ffs/summer | grep Modify | sed 's/^/ffs /'
hwclock
date -s "2026-01-15 12:20:30" > /dev/null; date "+w1 %F %H:%M %Z"; date -u "+w2 %H:%M"
umount /ffs; echo umount=$?
lua run.lua
if [ -f /tests/ls-old ]; then
    mkdir -p /tests/many; cd /tests/many; for i in 0 1 2 3 4; do for j in 0 1 2 3 4 5 6 7 8 9; do for k in 0 1 2 3 4 5 6 7 8 9; do : > f$i$j$k; done; done; done; cd /tests
    printf 'time-zone Europe/Stockholm\n' > /etc/clock
    /tests/ls-old -l many > /dev/null; ls -l many > /dev/null
    for i in 1 2 3; do echo old; time /tests/ls-old -l many > /dev/null; echo new; time ls -l many > /dev/null; done
    for i in 1 2 3; do echo old1; time /tests/ls-old -l /etc/clock > /dev/null; echo new1; time ls -l /etc/clock > /dev/null; done
fi
echo ==end
EOS
python3 -B - "$OUT" "$F" <<'PY' || { echo "FAIL the images"; exit 1; }
import calendar, io, os, struct, subprocess, sys, tarfile
sys.path.insert(0, "tools"); sys.dont_write_bytecode = True
import mkpfs3, mkffs
out, flop = sys.argv[1:3]
S, W, O = 1784030422, 1768476030, calendar.timegm((2019, 7, 1, 22, 30, 0))     # 14:00:22 CEST, 12:20:30 CET, 00:30 CEST
with tarfile.open(out + "/lt.tar", "w", format=tarfile.USTAR_FORMAT) as t:
    for n, m in (("summer", S), ("winter", W), ("old", O)):
        i = tarfile.TarInfo("lt/" + n); i.size, i.mtime = 2, m
        t.addfile(i, io.BytesIO(b"x\n"))
def crc16(b):
    c = 0
    for x in b:
        c ^= x
        for _ in range(8): c = c >> 1 ^ (0xA001 if c & 1 else 0)
    return c
data, name = b"lha\n", b"lhafile"
dos = (2026 - 1980) << 25 | 7 << 21 | 14 << 16 | 14 << 11 | 0 << 5 | 22 // 2           # AmigaOS's: local 14:00:22
h = b"-lh0-" + struct.pack("<IIIBB", len(data), len(data), dos, 0x20, 0) + bytes([len(name)]) + name + struct.pack("<H", crc16(data))
open(out + "/lt0.lha", "wb").write(bytes([len(h), sum(h) & 255]) + h + data + b"\0")
h = b"-lh0-" + struct.pack("<IIIBB", len(data), len(data), S, 0x20, 2) + struct.pack("<HB", crc16(data), ord("U"))
h += struct.pack("<H", 3 + len(name)) + b"\x01" + name + struct.pack("<H", 0)
open(out + "/lt2.lha", "wb").write(struct.pack("<H", len(h) + 2) + h + data + b"\0")
day = lambda y, m, d: calendar.timegm((y, m, d, 0, 0, 0)) // 86400 - 2922
C = 504 * 1024
v = mkpfs3.Volume(2 * C // 512, "Tider")
v.add_file("sommar", b"s\n", date=(day(2026, 7, 14), 840, 1100))
v.add_file("vinter", b"v\n", date=(day(2026, 1, 15), 740, 1500))
open(out + "/a.img", "wb").write(v.image())
v = mkffs.Volume(2 * C // 512, "Ffs", True, 3)
v.date = mkffs.amiga_date(calendar.timegm((2026, 7, 14, 13, 30, 0)))
v.add_file("amiga", b"a\n")
open(out + "/b.img", "wb").write(v.image())
subprocess.run([sys.executable, "tools/mkrdb-multi.py", out + "/rdb.img", out + "/a.img:pfs3:DH0", out + "/b.img:ffs3:DH1"], check=True, stdout=subprocess.DEVNULL)
open(flop, "wb").write(bytes(901120))
subprocess.run(["mkfs.fat", "-F", "12", "-n", "FLOP", flop], check=True, stdout=subprocess.DEVNULL)
open(out + "/sommar.txt", "w").write("s\n"); os.utime(out + "/sommar.txt", (S, S))
subprocess.run(["mcopy", "-m", "-i", flop, out + "/sommar.txt", "::SOMMAR.TXT"], check=True, env=dict(os.environ, TZ="Europe/Stockholm"))
PY
{
    for f in lt.sh run.lua lt.tar lt0.lha lt2.lha; do echo "write $OUT/$f /tests/$f"; done
    [ -n "$LT_LS" ] && { echo "write $LT_LS /tests/ls-old"; echo "sif /tests/ls-old mode 0100755"; }
    echo "write $OUT/clock /etc/clock"
} | debugfs -w -f - "$R" >/dev/null 2>&1
python3 -B - "$R" "$OUT/rdb.img" "$CARD" "$OUT/at" <<'PY'
import struct, sys
r0, p2 = open(sys.argv[1], "rb").read(), open(sys.argv[2], "rb").read()
s1 = 2048; s2 = (s1 + len(r0) // 512 + 2047) // 2048 * 2048; total = (s2 + len(p2) // 512 + 2047) // 2048 * 2048
m = bytearray(512)
for i, (a, t, s, n) in enumerate(((0x80, 0x83, s1, len(r0) // 512), (0, 0x76, s2, len(p2) // 512))):
    m[446 + 16 * i:462 + 16 * i] = struct.pack("<B3sB3sII", a, b"\xfe\xff\xff", t, b"\xfe\xff\xff", s, n)
m[510:512] = b"\x55\xaa"
img = bytearray(total * 512); img[:512] = m; img[s1 * 512:s1 * 512 + len(r0)] = r0; img[s2 * 512:s2 * 512 + len(p2)] = p2
open(sys.argv[3], "wb").write(img); open(sys.argv[4], "w").write(str(s2 * 512))
PY
cat > "$OUT/k.txt" <<'EOS'
wait zenix:/# 90
sleep 1
send sh /tests/lt.sh; echo lt-do""ne\r
wait lt-done 900
sleep 1
stop
EOS
sed -e "s#hard_drive_0 = .*#hard_drive_0 = $(realpath "$CARD")\nhard_drive_0_type = rdb#" \
    -e "s#^floppy_drive_0 = .*#&\nfloppy_drive_1 = $(realpath "$F")\nfloppy_drive_count = 2#" fsuae/a1200-020-fast.fs-uae > "$OUT/lt.fs-uae"
tools/run-test.sh "$OUT/lt.fs-uae" 1000 "$OUT/k.txt" > "$L" 2>&1
python3 - "$L" "$CARD" "$(cat "$OUT/at")" <<'PY'
import calendar, re, struct, sys
log = re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", open(sys.argv[1], errors="replace").read().replace("\r", ""))
bad = 0
def has(what, rx):
    global bad
    ok = re.search(rx, log, re.M) is not None
    print(("PASS " if ok else "FAIL ") + what); bad += not ok
D = r"^-\S+ +\d+ \S+ +\S+ +\d+ "
has("the script ran to the end", r"^==end$")
has("date: a typed time is local, summer time by its name", r"^d1 2026-07-14 14:00 CEST$")
has("date -u: UTC", r"^d2 2026-07-14 12:00 UTC$")
has("TZ=America/New_York date: that place's time", r"^d3 2026-07-14 08:00 EDT$")
has("TZ= a POSIX rule", r"^d4 17:30 IST$")
has("the clock itself is UTC (date +%s)", r"^d5 0$")
has("date's own format ends in the zone and the year", r"^d6 1$")
has("touch, ls -l: now, in local time", D + r"Jul 14 14:00 /tmp/now$")
has("stat: local time, the zone and the seconds", r"^Modify: 2026-07-14 14:00:\d\d CEST \(17840304\d\d\)$")
has("ls -l in July: a file of the summer", D + r"Jul 14 14:00 lt/summer$")
has("... a file of the winter, by the winter's hour in stat", r"^Modify: 2026-01-15 12:20:30 CET \(1768476030\)$")
has("... an old one, the local day (22:30 UTC on 1 July)", D + r"Jul  2  2019 lt/old$")
has("stat: summer 14:00:22 CEST", r"^Modify: 2026-07-14 14:00:22 CEST \(1784030422\)$")
has("TZ= for ls too", r"^ny .*Jul 14 08:00 lt/summer$")
has("unlha l: AmigaOS's local date as it is, a Unix date inside made local", r"2026-07-14 14:00 .*lhafile\n(.*\n)*?.*2026-07-14 14:00 .*lhafile$")
has("unlha: the file unpacked at that moment (12:00 UTC)", r"^lha Modify: 2026-07-14 12:00:22 UTC \(1784030422\)$")
has("PFS3: AmigaOS's 14:00 is 14:00 here, summer", D + r"Jul 14 14:00 sommar$")
has("... and a winter's file is listed", D + r"Jan 15 +(2026|12:20) vinter$")
has("... the same moment as the ext2 file", r"/mnt/sommar\n(.*\n){1,4}?Modify: 2026-07-14 14:00:22 CEST \(1784030422\)$")
has("FFS: AmigaOS's 13:30 is 13:30", D + r"Jul 14 13:30 amiga$")
has("... stat", r"^vol Modify: 2026-07-14 13:30:00 CEST \(1784028600\)$")
has("FAT: 14:00 as the PC in the same zone wrote it", D + r"Jul 14 14:00 (SOMMAR.TXT|sommar.txt)$")
has("... stat", r"^vol Modify: 2026-07-14 14:00:22 CEST \(1784030422\)$")
has("FFS written by cp -p: winter the same moment", r"^ffs Modify: 2026-01-15 12:20:30 CET \(1768476030\)$")
has("... summer", r"^ffs Modify: 2026-07-14 14:00:22 CEST \(1784030422\)$")
if re.search(r"^hwclock: no battery clock", log, re.M): print("SKIP hwclock: the boot missed the battery clock (warp mode; tools/d121-test.sh checks it)")
else: has("hwclock says local time, no UTC", r"^hwclock: the battery clock \(MSM6242\) says [-0-9]+ [:0-9]+, local time \(Europe/Stockholm\): [-0-9]+ [:0-9]+ CES?T; the system clock 2026-07-14 14:0\d:\d\d CEST$")
has("date -s in winter: CET", r"^w1 2026-01-15 12:20 CET$")
has("... an hour behind in UTC", r"^w2 11:20$")
has("Lua's os.date (the C library): local, the zone's name", r"^lua-1 2026-07-14 14:00:22 CEST$")
has("... %Z %z in winter; ! is UTC", r"^lua-2 12:20 CET \+0100 12:00$")
has("os.time reads local fields", r"^lua-3 1784030422 1768476030$")
has("the zone changed while it runs: seen within 7 s", r"^lua-4 17:30 IST$")
has("daylight-saving off: 13:00 CET in July", r"^lua-5 13:00 CET$")
has("umount wrote the FFS volume", r"^umount=0$")
raw = open(sys.argv[2], "rb").read()[int(sys.argv[3]):]
day = lambda y, m, d: calendar.timegm((y, m, d, 0, 0, 0)) // 86400 - 2922
for n, want in ((b"winter", (day(2026, 1, 15), 740, 1500)), (b"summer", (day(2026, 7, 14), 840, 1100))):
    got = [struct.unpack(">3I", raw[b + 420:b + 432]) for b in range(0, len(raw), 512)
           if raw[b:b + 4] == b"\0\0\0\2" and raw[b + 432:b + 433 + len(n)] == bytes([len(n)]) + n]
    ok = want in got
    print(("PASS " if ok else "FAIL ") + "on the FFS disk %s carries AmigaOS's local stamp %s%s" % (n.decode(), want, "" if ok else ": %s" % got)); bad += not ok
t = re.findall(r"^(old1?|new1?)\n(.*?real.*?)$", log, re.M | re.S)
for k in ("old", "new", "old1", "new1"):
    v = [x[1].strip().replace("\n", " ") for x in t if x[0] == k]
    if v: print("  ls -l %s (an emulator's figure): %s: %s" % ("500 files" if len(k) == 3 else "one file", k, " | ".join(v)))
print("%s localtime-test" % ("FAIL" if bad else "PASS"))
sys.exit(1 if bad else 0)
PY
rc=$?
rm -f "${CARD:?}" "${R:?}" "${F:?}" "${OUT:?}/a.img" "${OUT:?}/b.img" "${OUT:?}/rdb.img"
exit $rc
