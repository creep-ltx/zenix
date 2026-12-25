#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# D121 in FS-UAE (docs/d121-time.md 8): the time. The stock A1200 (FS-UAE's MSM6242 keeps the PC's local time, as
# AmigaOS keeps an A1200's: the partner's case) with the A2065 (slirp) against an SNTP server on the PC in a user and
# network namespace (tools/d121-ns.py), first silent. A test build (UDIAG=-DDIAG_SYNC_HOUR=10: init's "hour" is 10 s)
# with /etc/clock naming the PC's own offset and `battery-clock local`, /etc/sntp `every 1`. Checked:
#   a  after the boot (hwclock -s before the network, the server silent) the clock is the PC's UTC, not an hour off;
#      hwclock says the battery clock keeps local time and the boot's time was corrected; its kernel-log line
#   a2 hwclock -s again changes nothing (once a boot)
#   b  a sync started before the network (as ifup's at boot on real hardware, where the Ethernet link and the DHCP
#      lease take seconds): /etc/sntp names the server by a name only the lease's name server knows (slirp's 10.0.2.3
#      -> the test's DNS server, NAME.zenix.test); with the network down (ifdown -a) `sntp --auto` waits, ifup -a
#      3 s later, then it looks the name up and asks (the server silent: "no answer"). Before, it found no name server
#      and gave up at once: the real A1200's boot sync, 2026-12-21. b2: the syncs' lines are in the kernel log
#   c  the server an hour ahead: init's periodic sync (no one runs sntp) sets the clock an hour ahead, but the answer
#      disagrees with the battery clock, so neither the floor nor the battery clock is written (write-battery-clock yes)
#   d  the server good: sntp by hand sets the clock right again, trusted; hwclock -v says so
#   e  sync off: init's syncs stop (the server an hour ahead again, the clock stays); sntp --auto does nothing (0)
#   f  hwclock -w runs (FS-UAE ignores the writes: the digits are only read back) and hwclock reads them again
#   tools/d121-test.sh
# Needs debugfs and unprivileged user namespaces with an /etc/subuid range (as wget-test). Stock speed: the battery
# clock is missed in warp mode and the waits are the PC's seconds (tools/check.sh STOCK).
cd "$(dirname "$0")/.." || exit 1
grep() { /usr/bin/grep "$@"; }
OUT=${ZENIX_OUT:-/tmp/zenix-d121}; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
BD=$OUT/build
tools/seed-make.sh -s BUILD=$BD UDIAG=-DDIAG_SYNC_HOUR=10 all >"$OUT/build.log" 2>&1 || { echo "FAIL the build"; tail -5 "$OUT/build.log"; exit 1; }
command -v debugfs >/dev/null || { echo "FAIL debugfs is not installed"; exit 1; }
unshare --map-root-user --map-auto -nm true 2>/dev/null || { echo "FAIL unshare --map-root-user --map-auto fails (newuidmap, /etc/subuid)"; exit 1; }
T=$OUT/ns; rm -rf "$T"; mkdir -p "$T"
rm -f $BD/zenix.hdf; make -s BUILD=$BD UDIAG=-DDIAG_SYNC_HOUR=10 $BD/zenix.hdf >>"$OUT/build.log" 2>&1 || { echo "FAIL the image"; exit 1; }
# the PC's offset east of UTC now, as a POSIX rule ("<PC>-1" is UTC+1): what FS-UAE's battery clock keeps
OFF=$(python3 -c 'import time; o = time.localtime().tm_gmtoff; s = "-" if o >= 0 else "+"; o = abs(o); print("<PC>%s%d:%02d" % (s, o // 3600, o // 60 % 60))')
printf 'time-zone %s\nbattery-clock local\n' "$OFF" > $OUT/clock
printf 'server time.zenix.test\nevery 1\nwrite-battery-clock yes\n' > $OUT/sntp
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > $OUT/interfaces
cat > $OUT/t.sh <<'EOS'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
echo ==a; date +%s; hwclock -v; echo a=$?; dmesg | grep -E 'hwclock|^clock'
echo ==b; cp /etc/sntp /tmp/sntp.was; printf 'server b.zenix.test\nevery 1\n' > /etc/sntp; ifdown -a
sntp --auto > /tmp/b.out 2>&1 &
sleep 3; ifconfig eth0 > /dev/null 2>&1 || echo b-down; ifup -a; sleep 15; cat /tmp/b.out; cp /tmp/sntp.was /etc/sntp
echo ==b2; dmesg | grep -E 'sntp: (the network|time)' 
echo ==a2; hwclock -s -v; echo a2=$?; date +%s
echo ==c; wget -q -O /dev/null http://10.0.2.2:8080/mode/liar-near; sleep 25; date +%s; dmesg | grep -E 'sntp|init: /etc/sntp'
echo ==d; wget -q -O /dev/null http://10.0.2.2:8080/mode/good; sntp; echo d=$?; date +%s; hwclock -v
echo ==e; printf 'server 10.0.2.2\nsync off\nevery 1\nwrite-battery-clock yes\n' > /etc/sntp
wget -q -O /dev/null http://10.0.2.2:8080/mode/liar-near; sleep 25; date +%s; sntp --auto; echo e=$?; date +%s
echo ==f; wget -q -O /dev/null http://10.0.2.2:8080/mode/good; hwclock -w; echo f=$?; hwclock; echo f2=$?
echo ==end
sync
EOS
cat > $OUT/k.txt <<'EOS'
wait zenix:/# 120
sleep 1
send sh /tests/t.sh > /tmp/t.out 2>&1; echo t-do""ne\r
wait t-done 600
stop
EOS
cat > $OUT/inner.sh <<'EOS'
#!/usr/bin/env bash
# inside the namespace: the files onto the image, then the run
OUT=$1 BD=$2
img=$BD/zenix.hdf
put() {     # put FILE PATH MODE: a file on the image, root's
    debugfs -w -R "rm $2" $img >/dev/null 2>&1
    debugfs -w -R "write $1 $2" $img >/dev/null 2>&1
    debugfs -w -R "sif $2 uid 0" $img >/dev/null 2>&1
    debugfs -w -R "sif $2 gid 0" $img >/dev/null 2>&1
    debugfs -w -R "sif $2 mode 0100$3" $img >/dev/null 2>&1
}
debugfs -w -R "mkdir /etc/network" $img >/dev/null 2>&1
put $OUT/interfaces /etc/network/interfaces 644
put $OUT/clock /etc/clock 644
put $OUT/sntp /etc/sntp 644
put $OUT/t.sh /tests/t.sh 755
date +%s > $OUT/start-time
ZENIX_FAST= ZENIX_BUILD=$BD tools/run-test.sh "$OUT/a1200-a2065.fs-uae" 700 "$OUT/k.txt" > $OUT/serial.log 2>&1
r=$?
date +%s > $OUT/end-time
exit $r
EOS
chmod +x $OUT/inner.sh
sed '/^\[fs-uae\]/a network_card = a2065\nuae_rtc = MSM6242B' fsuae/a1200-020.fs-uae > "$OUT/a1200-a2065.fs-uae"
unshare --map-root-user --map-auto -nm python3 -I tools/d121-ns.py "$T" silent -- "$OUT/inner.sh" "$OUT" "$BD" > $OUT/run.log 2>&1
rc=$?
pass=1
[ $rc = 0 ] || { echo "FAIL the run (exit $rc)"; tail -5 $OUT/run.log; pass=0; }
debugfs -R "cat /tmp/t.out" $BD/zenix.hdf 2>/dev/null | tr -d '\r' > $OUT/t.out
python3 - "$OUT" "$T" <<'PY' || pass=0
import re, sys
out, T = sys.argv[1:3]
log = open(out + "/t.out", errors="replace").read()
t0, t1 = int(open(out + "/start-time").read()), int(open(out + "/end-time").read())
bad = 0
def check(ok, what, detail=""):
    global bad
    print(("PASS " if ok else "FAIL ") + what + ("" if ok else ": " + str(detail)[-900:]))
    bad += not ok
def part(n):
    m = re.search(r"^==%s\n(.*?)(?=^==)" % re.escape(n), log, re.S | re.M)
    return m.group(1) if m else ""
def st(n):
    m = re.search(r"^%s=(\d+)$" % n, log, re.M)
    return int(m.group(1)) if m else None
def times(p):
    return [int(x) for x in re.findall(r"^(\d{9,10})$", p, re.M)]
now_ok = lambda t: t0 - 5 <= t <= t1 + 5             # the PC's UTC during the run
p = part("a"); ts = times(p)
check(ts and now_ok(ts[0]), "after the boot the clock is the PC's UTC (the battery clock's local time corrected)", (ts, t0, t1, p))
check(st("a") == 0 and "local time (<PC>" in p and "corrected from local time" in p,
      "hwclock: the battery clock keeps local time, the boot's time corrected", p)
check("hwclock: the battery clock keeps local time" in p and "the clock set to" in p, "hwclock -s's line in the kernel log", p)
p = part("a2"); ts = times(p)
check(st("a2") == 0 and "already corrected" in p and ts and now_ok(ts[0]), "hwclock -s again: nothing moved", p)
p = part("b")
check("b-down" in p and "sntp: the network came up after" in p and "sntp: b.zenix.test: no answer" in p,
      "sntp --auto started with the network down waited for the lease, then looked up a new name and asked it", p)
p = part("b2")
check("sntp: time.zenix.test: no answer" in p, "the boot's and init's syncs write to the kernel log (dmesg)", p)
p = part("c"); ts = times(p)
check(ts and now_ok(ts[0] - 3600), "init's periodic sync (nobody ran sntp) set the clock an hour ahead from the server", (ts, p))
check("battery clock not written (an answer not trusted" in p and "the floor stays" in p,
      "the answer disagreed with the battery clock: neither the floor nor the battery clock written", p)
p = part("d"); ts = times(p)
check(st("d") == 0 and ts and now_ok(ts[0]) and "since set from the network" in p, "sntp by hand: right again, trusted", p)
check("the battery clock set to" in p, "a trusted answer wrote the battery clock (hwclock -w, local time)", p)
p = part("e"); ts = times(p)
check(len(ts) == 2 and now_ok(ts[0]) and now_ok(ts[1]) and st("e") == 0, "sync off: no periodic sync, sntp --auto does nothing", (ts, p))
p = part("f")
check(st("f") == 0 and st("f2") == 0 and "the battery clock set to" in p and "says" in p,
      "hwclock -w and a read after it (FS-UAE ignores the writes)", p)
n = len([l for l in open(T + "/sntp.log").read().split("\n") if l.startswith("liar-near")])
check(n >= 1, "the server was asked while an hour ahead (%d requests)" % n)
print("%s d121-test" % ("FAIL" if bad else "PASS"))
sys.exit(1 if bad else 0)
PY
[ $pass = 1 ] && exit 0 || exit 1
