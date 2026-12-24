#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-write's core on the PC (DESIGN D127, docs/d127-office.md 17 and 18): the text store and undo under random
# changes beside a simple model, lines and pages against stored results and a second line breaker in Python, the
# program's own files and damaged copies of them, text and Markdown, .docx and .odt, the PDF, the spelling, tables; and
# the window itself (write.c) run without a display: what a key does and draws, and keys at random.
# Built with AddressSanitizer and UBSan. WRITE_FUZZ=N: N times the usual number of random runs and damaged copies.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-write-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
SAN="-Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
tools/write-host-build.sh "$T/write" $SAN 2>"$T/cc.log" || { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
[ -s "$T/cc.log" ] && { echo "FAIL warnings"; cat "$T/cc.log"; }
# the window itself on stand-ins for the kit (tools/write-view-test.c): its keys, what it draws, random runs
tools/write-host-build.sh "$T/wview" view $SAN -Wno-pointer-to-int-cast 2>"$T/cc2.log" || { echo "FAIL the host build of the window"; cat "$T/cc2.log"; exit 1; }
[ -s "$T/cc2.log" ] && { echo "FAIL warnings"; cat "$T/cc2.log"; }
python3 tools/write-host-test.py "$T" "$@"
