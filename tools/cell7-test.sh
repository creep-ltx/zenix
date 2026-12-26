#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Host test of the terminal windows' 7 x 7 text (display/server/cell7.c, DESIGN D133): tools/cell7-test.sh
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-cell7.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
[ -f build/microknight7.zcf ] || make -s build/microknight7.zcf || exit 1
cc -Wall -Wextra -Wno-attributes -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -o "$T/t" tools/cell7-test.c && ASAN_OPTIONS=detect_leaks=0 "$T/t" build/microknight7.zcf
