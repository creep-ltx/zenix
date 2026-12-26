#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Base's record store and tables on the PC (DESIGN D127 19, docs/d127-office.md): random work on the trees against a
# plain list; the power cut at every write of a run of steps (in order, and with any unsynced write lost); each write
# refused while the program lives on (a full disk); tens of
# thousands of damaged copies; tables, indexes and queries against a list of records; queries, totals, fields and CSV
# with the answers written down. Built with AddressSanitizer and UBSan.
# usage: tools/base-host-test.sh [PART...]   (store crash fail damage records tables csv big; BASE_DAMAGE=N copies)
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-base-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
SAN="-Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
# shellcheck disable=SC2086
cc $SAN -Itools/host/ztools -Iuser -Idisplay/office -o "$T/base" tools/base-host-test.c display/lib/zdec.c 2>"$T/cc.log" ||
    { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
[ -s "$T/cc.log" ] && { echo "FAIL warnings"; cat "$T/cc.log"; }
python3 tools/base-host-test.py "$T" "$@"
