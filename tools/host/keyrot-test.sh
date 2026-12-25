#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The key list's tests (DESIGN D21 amendment 1, audit SYS-03): a hand-over from one signing key to the next, on the PC
# only, with keys made for the run (the TEST key of tools/zsign.py and three more; never a release key):
#   tools/host/keyrot-test.sh
# The "machine" is tools/host/keyrot-host.c: the code zenixboot and zpkg run (crypto/zc/zc_keys.c, zc_sig.c) built
# with AddressSanitizer and UBSan; a "release" is a package list and a system bundle signed by tools/zsign.py.
#   a  a release signed by key 2 is refused by a machine that knows only key 1
#   b  after a hand-over signed by key 1 the same release is accepted
#   c  a hand-over by an unknown key, by a key that is trusted but does not hand over, a damaged one, a cut one, a
#      replayed older one, one of another history, one by a retired key, one with no key, with five keys, with a
#      wrong number: refused, and the stored list is the same bytes afterwards
#   d  a machine that trusts keys 1 and 2 accepts releases signed by either
#   e  after key 1 is retired a release signed by key 1 is refused
#   f  the stored list damaged, cut or empty: the built-in key works (and the retired key 1 with it: rule 4), the
#      good list is taken again
#   g  a newer program whose built-in key is key 2, and one whose built-in key is the newest: the same file
#   h  16 records are the limit, 4 keys a list's
#   i  tools/zsign.py: its own walk agrees with the C code on every list of this run; a key with a passphrase signs
#      (and not with a wrong one, and not without a terminal); a key file others can read is refused
#   j  20,000 damaged lists: refused with nothing changed, or exactly a list the file's own records name
# Needs a C compiler with AddressSanitizer, python3, openssl. Work files go to a new folder run.XXXXXX in
# KEYROT_TEST_OUT (default build/keyrot-host); the run's private keys are taken away at its end.
cd "$(dirname "$0")/../.." || exit 1
OUT=${KEYROT_TEST_OUT:-${ZENIX_OUT:-build/keyrot-host}}
mkdir -p "$OUT" || exit 1
W=$(mktemp -d "$(cd "$OUT" && pwd)/run.XXXXXX") || exit 1
HOSTCC=${HOSTCC:-cc}
command -v openssl >/dev/null || { echo "SKIPPED keyrot-test: no openssl"; exit 0; }
export ZSIGN_TEST_DIR=$W/sign-test
Z="python3 -I tools/zsign.py"
H=$W/keyrot-host
P="python3 -I tools/host/keyrot-test.py"
pass=0
fails=0
ok() { pass=$((pass + 1)); echo "PASS $1"; }
bad() { fails=$((fails + 1)); echo "FAIL keyrot-test: $1"; }
# yes WHAT CMD...: the command must succeed; no WHAT CMD...: it must fail with status 1 (2 and up are the test's own)
yes() { local w=$1; shift; if "$@" >"$W/last" 2>&1; then ok "$w"; else bad "$w: $(tail -2 "$W/last" | tr '\n' ' ')"; fi; }
no() { local w=$1 rc; shift; "$@" >"$W/last" 2>&1; rc=$?; if [ $rc = 1 ]; then ok "$w"; else bad "$w (status $rc): $(tail -2 "$W/last" | tr '\n' ' ')"; fi; }
same() { if cmp -s "$2" "$3"; then ok "$1"; else bad "$1"; fi; }

# shellcheck disable=SC2046
$HOSTCC -std=gnu99 -g -O1 -Wall -Wextra -Werror -ffunction-sections -Wl,--gc-sections -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
    -DBR_LE_UNALIGNED=0 -DBR_BE_UNALIGNED=0 -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -Icrypto/bearssl/inc -Icrypto/bearssl/src \
    -o "$H" tools/host/keyrot-host.c crypto/zc/zc_keys.c crypto/zc/zc_sig.c crypto/zc/zc_verify.c crypto/zc/zc_ed25519.c \
    crypto/monocypher/monocypher.c crypto/monocypher/monocypher-ed25519.c \
    $(find crypto/bearssl/src/hash crypto/bearssl/src/codec -name '*.c' | sort) 2>"$W/build.log" ||
    { tail -20 "$W/build.log"; echo "FAIL keyrot-test: keyrot-host does not build"; exit 1; }

# the keys: 1 is the TEST key (what a test build has built in), 2 and 3 follow it, x is nobody's
$Z testkey >/dev/null || { echo "FAIL keyrot-test: no test key"; exit 1; }
K1=$ZSIGN_TEST_DIR/zenix-test.key
P1=$ZSIGN_TEST_DIR/zenix-test.pub
for k in 2 3 x; do
    (umask 077; openssl genpkey -algorithm ed25519 -out "$W/k$k.key") && openssl pkey -in "$W/k$k.key" -pubout -out "$W/k$k.pub" ||
        { echo "FAIL keyrot-test: openssl makes no key"; exit 1; }
done
K2=$W/k2.key; P2=$W/k2.pub; K3=$W/k3.key; P3=$W/k3.pub; KX=$W/kx.key; PX=$W/kx.pub
B1=$($P raw "$P1"); B2=$($P raw "$P2"); B3=$($P raw "$P3")

# the releases: a package list and a system bundle signed by each key
for k in 1 2 3; do
    eval "key=\$K$k"
    printf 'zpkgindex 1\nchannel test\nserial 202612240%s\ndate 20261224\nexpires 20270222\n' "$k" >"$W/r$k.index"
    $P bundle "$W/r$k.zup" "202612240$k"
    # shellcheck disable=SC2154
    $Z sign --key "$key" --kind index "$W/r$k.index" >/dev/null && $Z sign --key "$key" "$W/r$k.zup" >/dev/null ||
        { echo "FAIL keyrot-test: zsign.py does not sign"; exit 1; }
done
# rel WHAT yes|no N BUILTIN [LIST]: release N (its list and its bundle) on a machine
rel() { local w=$1 e=$2 n=$3 b=$4 l=$5
    # shellcheck disable=SC2086
    $e "$w: the package list" "$H" check index "$b" "$W/r$n.index" "$W/r$n.index.sig" $l
    # shellcheck disable=SC2086
    $e "$w: the system bundle" "$H" check bundle "$b" "$W/r$n.zup" "$W/r$n.zup.sig" $l; }
S=$W/stored
: >"$S"
# take WHAT yes|no OFFER: the machine with key 1 built in and $S stored is given OFFER; refused must leave $S as it was
take() { local w=$1 e=$2 o=$3
    cp "$S" "$S.before"
    $e "$w" "$H" take "$B1" "$S" "$o"
    if [ "$e" = no ]; then same "$w: the stored list is untouched" "$S" "$S.before"; fi; }

# a, b
rel "a: key 1 only, a release by key 1" yes 1 "$B1"
rel "a: key 1 only, a release by key 2" no 2 "$B1"
yes "b: zsign.py makes the hand-over to keys 1 and 2" $Z handover --key "$K1" "$W/h1.list" "$P1" "$P2"
take "b: the hand-over signed by key 1 is taken" yes "$W/h1.list"
rel "b: after the hand-over, the release by key 2" yes 2 "$B1" "$S"
# d
rel "d: keys 1 and 2 trusted, a release by key 1" yes 1 "$B1" "$S"
rel "d: keys 1 and 2 trusted, a release by key 3" no 3 "$B1" "$S"
# c, on the machine that has h1 (keys 1 and 2; key 1 hands over)
$P forge "$W/cx.list" "$KX" 1 1 "$PX"
take "c: a hand-over by an unknown key" no "$W/cx.list"
cp "$W/h1.list" "$W/cx2.list"; $P forge "$W/cx2.list" "$KX" 2 1 "$PX"
take "c: the list continued by an unknown key" no "$W/cx2.list"
cp "$W/h1.list" "$W/c2.list"; $P forge "$W/c2.list" "$K2" 2 1 "$P2"
take "c: the list continued by key 2, trusted but not the hand-over key" no "$W/c2.list"
no "c: zsign.py refuses to hand over with key 2" $Z handover --key "$K2" "$W/h1.list" "$P2"
cp "$W/h1.list" "$W/h2.list"
yes "e: zsign.py makes the hand-over that retires key 1" $Z handover --key "$K1" "$W/h2.list" "$P2"
$P damage "$W/h2.list" "$W"
for n in key sig count number first cut cut2 long; do take "c: a damaged hand-over ($n)" no "$W/cd-$n.list"; done
cp "$W/h1.list" "$W/c0.list"; $P forge "$W/c0.list" "$K1" 2 0
take "c: a hand-over that leaves no key" no "$W/c0.list"
cp "$W/h1.list" "$W/c5.list"; $P forge "$W/c5.list" "$K1" 2 5 "$P1" "$P2" "$P3" "$PX"
take "c: a hand-over with a count of five keys" no "$W/c5.list"
cp "$W/h1.list" "$W/cn.list"; $P forge "$W/cn.list" "$K1" 3 1 "$P2"
take "c: a hand-over with a wrong record number" no "$W/cn.list"
no "c: zsign.py makes no list of no keys" $Z handover --key "$K1" "$W/none.list"
no "c: zsign.py makes no list of five keys" $Z handover --key "$K1" "$W/five.list" "$P1" "$P2" "$P3" "$PX" "$P1"
$P forge "$W/cf.list" "$K1" 1 2 "$P1" "$P3"
take "c: a list of another history (key 1 signed it, but it does not continue the stored one)" no "$W/cf.list"
take "c: the stored list given again" no "$W/h1.list"
# e
take "e: the hand-over that retires key 1 is taken" yes "$W/h2.list"
rel "e: key 1 retired, a release by key 1" no 1 "$B1" "$S"
rel "e: key 1 retired, a release by key 2" yes 2 "$B1" "$S"
take "c: the older list replayed" no "$W/h1.list"
cp "$W/h2.list" "$W/cr.list"; $P forge "$W/cr.list" "$K1" 3 2 "$P1" "$P3"
take "c: a hand-over by the retired key 1" no "$W/cr.list"
no "c: zsign.py refuses to hand over with the retired key" $Z handover --key "$K1" "$W/h2.list" "$P1"
# f
cp "$S" "$W/stored.good"
for n in key sig count cut cut2 long; do
    rel "f: the stored list damaged ($n): the built-in key 1 works" yes 1 "$B1" "$W/cd-$n.list"
    rel "f: the stored list damaged ($n): key 2 is not known" no 2 "$B1" "$W/cd-$n.list"
done
: >"$W/empty.list"
rel "f: the stored list empty: the built-in key 1 works" yes 1 "$B1" "$W/empty.list"
cp "$W/cd-sig.list" "$S"
take "f: over a damaged stored list the good one is taken again" yes "$W/h2.list"
same "f: and it is the good list" "$S" "$W/stored.good"
# g
cp "$W/h2.list" "$W/h3.list"
yes "g: key 2 hands over to keys 2 and 3" $Z handover --key "$K2" "$W/h3.list" "$P2" "$P3"
take "g: taken by the machine with key 1 built in" yes "$W/h3.list"
rel "g: key 1 built in, three hand-overs, a release by key 3" yes 3 "$B1" "$S"
rel "g: key 2 built in (a newer program), a release by key 3" yes 3 "$B2" "$S"
rel "g: key 2 built in, a release by key 1" no 1 "$B2" "$S"
rel "g: key 3 built in (newer than every record), a release by key 3" yes 3 "$B3" "$S"
rel "g: key 3 built in, a release by key 2" no 2 "$B3" "$S"
rel "g: keys 2 and 3 built in and no list, a release by key 3" yes 3 "$B2,$B3"
# h
cp "$W/h3.list" "$W/h16.list"
for i in 4 5 6 7 8 9 10 11 12 13 14 15 16; do
    if [ $((i % 2)) = 0 ]; then $Z handover --key "$K2" "$W/h16.list" "$P2" "$P1" "$P3" "$PX" >/dev/null
    else $Z handover --key "$K2" "$W/h16.list" "$P2" "$P3" >/dev/null; fi
done
yes "h: a list of 16 records (and of 4 keys) walks" "$H" walk "$B1" "$W/h16.list"
no "h: zsign.py adds no 17th record" $Z handover --key "$K2" "$W/h16.list" "$P2"
cp "$W/h16.list" "$W/h17.list"; $P forge "$W/h17.list" "$K2" 17 1 "$P2"
no "h: a list of 17 records is refused" "$H" walk "$B1" "$W/h17.list"
# i: zsign.py's walk against the C code, on every list of the run
agree=0; differ=0
for l in "$W"/*.list; do
    [ -s "$l" ] || continue
    "$H" walk "$B1" "$l" >/dev/null 2>&1; c=$?
    $Z keys "$l" --pub "$P1" >/dev/null 2>&1; p=$?
    if [ $c = $p ]; then agree=$((agree + 1)); else differ=$((differ + 1)); echo "differ: $l (C $c, zsign.py $p)"; fi
done
if [ $differ = 0 ] && [ $agree -ge 20 ]; then ok "i: zsign.py keys and the C code agree on $agree lists"; else bad "i: zsign.py keys and the C code: $differ of $((agree + differ)) differ"; fi
printf 'a passphrase for the test\n' >"$W/pass"; printf 'not it\n' >"$W/nopass"
openssl pkcs8 -topk8 -in "$K2" -out "$W/k2enc.key" -v2 aes-256-cbc -scrypt -passout "file:$W/pass" 2>"$W/last" && chmod 600 "$W/k2enc.key" ||
    bad "i: openssl makes no key with a passphrase: $(tail -1 "$W/last")"
cp "$W/r2.index" "$W/rp.index"; echo "desc signed with a passphrase" >>"$W/rp.index"
yes "i: a key with a passphrase signs" $Z sign --key "$W/k2enc.key" --passin "file:$W/pass" --kind index "$W/rp.index"
yes "i: and the machine accepts it as key 2's" "$H" check index "$B2" "$W/rp.index" "$W/rp.index.sig"
mv "$W/rp.index.sig" "$W/rp.index.sig.good"
no "i: a wrong passphrase signs nothing" $Z sign --key "$W/k2enc.key" --passin "file:$W/nopass" --kind index "$W/rp.index"
no "i: no passphrase and no terminal signs nothing" $Z sign --key "$W/k2enc.key" --kind index "$W/rp.index" </dev/null
if [ ! -e "$W/rp.index.sig" ]; then ok "i: no signature file was left"; else bad "i: a refused run left a signature file"; fi
cp "$W/h3.list" "$W/hp.list"
yes "i: a hand-over made with the passphrase key" $Z handover --key "$W/k2enc.key" --passin "file:$W/pass" "$W/hp.list" "$P2"
yes "i: and it walks" "$H" walk "$B1" "$W/hp.list"
cp "$K3" "$W/k3open.key"; chmod 640 "$W/k3open.key"
no "i: a key file its group can read is refused" $Z sign --key "$W/k3open.key" --kind index "$W/rp.index"
if grep -q 'chmod 600' "$W/last"; then ok "i: and the message says what to do"; else bad "i: the refusal does not say chmod 600"; fi
chmod 604 "$W/k3open.key"
no "i: a key file others can read is refused" $Z handover --key "$W/k3open.key" "$W/open.list" "$P3"
# j
yes "j: 20,000 damaged lists" "$H" damage "$B1" "$W/h3.list" 20000
tail -1 "$W/last"
# the run's private keys go (throwaway ones, but no key is left lying about)
(cd "$W" && rm -f k2.key k3.key kx.key k2enc.key k3open.key pass sign-test/zenix-test.key)
echo "keyrot-test: $pass passed, $fails failed"
[ $fails = 0 ]
