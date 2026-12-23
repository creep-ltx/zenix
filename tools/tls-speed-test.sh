#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# A TLS handshake's time on the stock A1200 (68EC020 14 MHz, 2 MB chip RAM) in FS-UAE at its own speed (never fast
# mode: the times are the point), against the PC's test servers of tools/wget-test.sh (tools/wget-ns.py: a test CA
# made at this run, its keys only in the output folder): wget over each kind of certificate chain the test CA has
# (RSA-2048 under RSA-2048, ECDSA P-256 under P-256, RSA-2048 under RSA-4096, ECDSA P-256 under P-384), then a
# second connection to the same server in the same wget (the session resumed: wget hands tlspipe -r the session
# the first helper said), and two servers with the same intermediate (the second takes it as known). Round 14,
# docs/d94-render.md section 25. EMULATOR figures: the A1200's own come from the machine.
# Also the times of a plain http fetch and of starting the helper alone (what every handshake pays besides the
# arithmetic). Checked: every fetch succeeded and the server saw the second connection resume; the times are printed.
#   tools/tls-speed-test.sh
# Needs what tools/wget-test.sh needs (openssl, Python's cryptography module, debugfs, unprivileged namespaces).
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "FAIL the build"; exit 1; }
OUT=${ZENIX_OUT:-${TMPDIR:-/tmp}/zenix-tlsspeed}; mkdir -p $OUT
OUT=$(cd "$OUT" && pwd); BD=$(cd "$BD" && pwd)
for t in debugfs e2fsck; do command -v $t >/dev/null || { echo "FAIL $t is not installed"; exit 1; }; done
python3 -c 'import cryptography' 2>/dev/null || { echo "FAIL Python's cryptography module is missing"; exit 1; }
unshare --map-root-user --map-auto -nm true 2>/dev/null || { echo "FAIL unshare --map-root-user --map-auto fails"; exit 1; }
T=$OUT/ns; rm -rf "$T"; mkdir -p "$T"
head -c 64 /dev/urandom > $OUT/seed
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1 || { echo "FAIL the image"; exit 1; }
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > $OUT/interfaces
printf '127.0.0.1\tlocalhost\n' > $OUT/hosts
for n in rsa.test ecdsa.test rsa4096.test p384.test a.wild.test; do printf '10.0.2.2\t%s\n' $n >> $OUT/hosts; done
cat > $OUT/ts.sh <<'EOS'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
cat /tests/seed > /dev/random
cd /tmp
wget -q -O /dev/null http://rsa.test/small.txt
echo ==plain; time wget -q -O /dev/null http://rsa.test/small.txt; echo rc=$?
echo ==helper; time /lib/tls/tlspipe; echo rc=$?
for h in rsa ecdsa rsa4096 p384; do
    echo ==$h; time wget -q -O /dev/null https://$h.test/small.txt; echo rc=$?
done
echo ==resume; time wget -q -O /dev/null https://rsa.test/close/small.txt https://rsa.test/small.txt; echo rc=$?
echo ==known; time wget -q -O /dev/null https://rsa.test/close/small.txt https://a.wild.test/small.txt; echo rc=$?
echo ==end
EOS
cat > $OUT/k.txt <<'EOS'
wait zenix:/# 120
sleep 1
send sh /tests/ts.sh > /tmp/ts.out 2>&1; sync; echo ts-do""ne\r
wait ts-done 3000
stop
EOS
cat > $OUT/inner.sh <<'EOS'
#!/usr/bin/env bash
T=$1 OUT=$2 BD=$3
img=$BD/zenix.hdf
put() {
    debugfs -w -R "rm $2" $img >/dev/null 2>&1
    debugfs -w -R "write $1 $2" $img >/dev/null 2>&1
    debugfs -w -R "sif $2 uid 0" $img >/dev/null 2>&1
    debugfs -w -R "sif $2 gid 0" $img >/dev/null 2>&1
    debugfs -w -R "sif $2 mode 0100$3" $img >/dev/null 2>&1
}
mkd() { debugfs -w -R "mkdir $1" $img >/dev/null 2>&1; debugfs -w -R "sif $1 uid 0" $img >/dev/null 2>&1
        debugfs -w -R "sif $1 mode 040755" $img >/dev/null 2>&1; }
mkd /etc/network; mkd /etc/ssl; mkd /tests
put $OUT/interfaces /etc/network/interfaces 644
put $OUT/hosts /etc/hosts 644
put $T/tls/test.anchors /etc/ssl/anchors 644
put $OUT/seed /tests/seed 600
put $OUT/ts.sh /tests/ts.sh 755
ZENIX_BUILD=$BD tools/run-test.sh "$OUT/a1200-a2065.fs-uae" 3300 "$OUT/k.txt"
EOS
chmod +x $OUT/inner.sh
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020.fs-uae > "$OUT/a1200-a2065.fs-uae"
unset ZENIX_FAST                        # (the emulator at the machine's own speed: the times are the point)
unshare --map-root-user --map-auto -nm python3 -I tools/wget-ns.py "$T" -- "$OUT/inner.sh" "$T" "$OUT" "$BD" > $OUT/run.log 2>&1
rc=$?
[ $rc = 0 ] || { echo "FAIL the run (exit $rc)"; grep -a 'FAIL\|wget-ns\|Error' $OUT/run.log | head -5; }
debugfs -R "cat /tmp/ts.out" $BD/zenix.hdf 2>/dev/null | tr -d '\r' > $OUT/ts.out
python3 - "$OUT/ts.out" "$T/log.txt" <<'PY'
import ast, os, re, sys
log = open(sys.argv[1]).read()
srv = ast.literal_eval(open(sys.argv[2]).read()) if os.path.exists(sys.argv[2]) else {}
bad = 0
secs = {}
for name in ("plain", "helper", "rsa", "ecdsa", "rsa4096", "p384", "resume", "known"):
    m = re.search(r"^==%s\n(.*?)(?=^==)" % name, log, re.S | re.M)
    part = m.group(1) if m else ""
    t = re.search(r"real\s+(\d+)m(\d+)\.(\d+)s", part)
    ok = ("rc=0" in part or (name == "helper" and "rc=2" in part)) and t is not None
    secs[name] = int(t.group(1)) * 60 + int(t.group(2)) + int(t.group(3)) / 1000 if t else None
    print(("PASS " if ok else "FAIL ") + "%s: %s" % (name, "%.1f s (EMULATOR)" % secs[name] if t else part.strip()[-300:]))
    bad += not ok
if secs.get("resume") and secs.get("rsa"):
    ok = secs["resume"] < 2 * secs["rsa"] - 1
    ok = ok and True in srv.get("reused", [])
    print(("PASS " if ok else "FAIL ") + "two connections to rsa.test, the second resumed (tlspipe -r; the server's "
          "count %s): %.1f s (one full: %.1f s)" % (srv.get("reused"), secs["resume"], secs["rsa"]))
    bad += not ok
sys.exit(1 if bad else 0)
PY
