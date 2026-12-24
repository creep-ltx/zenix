#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith Budget's document on the PC (DESIGN D127, docs/d127-office.md 18): days and amounts against Python's, the sums
# against the same sums made in Python, undo and redo, recurring items, bank statements of many kinds and damaged ones,
# the document file cut short everywhere and damaged. Built with AddressSanitizer and UBSan.
# usage: tools/budget-host-test.sh   (BGT_FUZZ=N damaged copies of each kind, 4000)
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-budget-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
SAN="-Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
# shellcheck disable=SC2086
cc $SAN -Itools/host/ztools -Iuser -Idisplay/office -o "$T/budget" tools/budget-host-test.c display/office/{bgt,bgtcsv,iff}.c \
    2>"$T/cc.log" || { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
[ -s "$T/cc.log" ] && { echo "FAIL warnings"; cat "$T/cc.log"; }
python3 tools/budget-host-test.py "$T" "$@"
