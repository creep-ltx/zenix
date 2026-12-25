#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's PNG decoder (display/img/png.c, DESIGN D70, docs/d70-zenith.md 15) on the PC: tools/mkpngs.py's cases
# decoded and compared, damaged ones refused, and mutations under AddressSanitizer and UBSan (tools/png-host-test.c).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-png-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
python3 tools/mkpngs.py "$T/cases" || { echo "FAIL the generator"; exit 1; }
cc -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Iuser/miniz -o "$T/png-host-test" \
    tools/png-host-test.c display/img/png.c user/zcrc.c user/miniz/miniz_tinfl.c 2>"$T/cc.log" ||
    { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
grep -v miniz "$T/cc.log" | grep -q warning && { echo "FAIL warnings:"; grep -v miniz "$T/cc.log"; exit 1; }
"$T/png-host-test" "$T/cases" "${PNG_MUTATIONS:-20000}"
