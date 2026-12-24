#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# libzt's sheet grid on the PC (DESIGN D127, docs/d127-office.md 16.1): what is copied and drawn in parts is the whole
# picture, with rows hidden too (ASan and UBSan). usage: tools/host/ztsheet-test.sh [ROUNDS]
cd "$(dirname "$0")/../.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-ztsheet.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -O1 -g -Wall -Wextra -Wno-format-truncation -fsanitize=address,undefined -Itools/host/ztools -Iuser -Idisplay/zt -o "$T/zt" tools/host/ztsheet-test.c 2>"$T/cc.log" ||
    { echo "FAIL build"; cat "$T/cc.log"; exit 1; }
[ -s "$T/cc.log" ] && { echo "FAIL warnings"; cat "$T/cc.log"; exit 1; }
"$T/zt" "$@"
