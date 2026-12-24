#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# A release that changes only an app leaves the system as it was (DESIGN D86, docs/d86-package-versions.md section 8).
# Two full release builds the way the release script makes them (RELEASE=1, ZVSTR from tools/mkrepo.py nextsys, a
# new ZVNUM each), of this tree copied twice: the second copy has one app's file changed and a later commit time in
# the same month (SOURCE_DATE_EPOCH: a later commit). Both are published to a test channel; the second must change
# that app's package alone: the same system (number and string), its third part one up. Before 2026-12-17 the build
# date (the commit's time, in zpkg) made every release a new system. Work files in ZENIX_OUT or a temporary folder.
cd "$(dirname "$0")/.." || exit 1
ROOT=$PWD
T=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/relsys.XXXXXX")}
mkdir -p "$T"
fails=0
check() { if [ "$2" = ok ]; then echo "PASS relsys: $1"; else echo "FAIL relsys: $1${3:+: $3}"; fails=$((fails + 1)); fi; }
export ZSIGN_TEST_DIR=$T/keys
python3 tools/zsign.py testkey >/dev/null || { echo "FAIL relsys: the test key"; exit 1; }
KEY=$ZSIGN_TEST_DIR/zenix-test.key
R=$T/repo
E1=1796515200                  # 2026-12-06 00:00 UTC and ten days later: two commits of one month
E2=$((E1 + 10 * 86400))
V1=2026120601 V2=2026121601

copy() {                       # the tree as git sees it (the working copy's files) into $1
    mkdir -p "$1" && { git ls-files -z 2>/dev/null || find . \( -path ./build -o -path ./.git \) -prune -o -type f -print0; } |
        tar --null -T - -cf - | tar -x -C "$1"      # (no .git, a source archive: every file but the build's)
}
release() {                    # SRC BUILD ZVNUM EPOCH: one release build and its publication
    local s
    s=$(python3 tools/mkrepo.py nextsys "$R" test) || return 1
    SOURCE_DATE_EPOCH=$4 make -s -C "$1" -j"${ZENIX_JOBS:-4}" RELEASE=1 BUILD="$2" ZVNUM=$3 ZVSTR="$s" \
        "$2/kernel.bin" "$2/kernel-zfs.bin" "$2/pkg/list" >"$2.make.log" 2>&1 || { tail -20 "$2.make.log"; return 1; }
    python3 tools/mkrepo.py add "$R" test "$2" --key "$KEY" --date $(( $3 / 100 )) >"$2.add.log" 2>&1 ||
        { cat "$2.add.log"; return 1; }
}

copy "$T/a" && copy "$T/b" || { echo "FAIL relsys: copying the tree"; exit 1; }
echo ' (changed by relsys-host-test)' >>"$T/b/docs/man/sumi.txt"
release "$T/a" "$T/build-a" $V1 $E1 || { echo "FAIL relsys: the first release"; exit 1; }
release "$T/b" "$T/build-b" $V2 $E2 || { echo "FAIL relsys: the second release"; exit 1; }

A=$(grep '^test: system' "$T/build-a.add.log"); B=$(grep '^test: system' "$T/build-b.add.log")
check "the first release: a new system 0.2.0" "$(echo "$A" | grep -q "^test: system $V1 0\.2\.0 (new);" && echo ok)" "$A"
check "the second (only sumi's page, a later commit, a new ZVNUM and ZVSTR 0.2.1): sumi 0.2.1 alone, the system $V1 0.2.0 kept" \
    "$([ "$B" = "test: system $V1 0.2.0; changed: sumi 0.2.1" ] && echo ok)" "$B"
check "the build dates of both are the month's first day (Makefile BUILD_DATE)" \
    "$(grep -qx "#define ZENIX_BUILD_DATE 1796083200u" "$T/build-a/builddate.h" &&
       cmp -s "$T/build-a/builddate.h" "$T/build-b/builddate.h" && echo ok)"
python3 tools/mkrepo.py check "$R" --test-pub "$ZSIGN_TEST_DIR/zenix-test.pub" >"$T/check.log" 2>&1
check "the repository checks" "$([ $? = 0 ] && echo ok)" "$(tail -3 "$T/check.log")"
[ $fails = 0 ] && [ -z "$ZENIX_OUT" ] && rm -rf "$T"
echo "relsys-host-test: $([ $fails = 0 ] && echo "all passed" || echo "$fails FAILED")"
exit $fails
