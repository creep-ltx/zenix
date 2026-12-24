#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-write's core on the PC (DESIGN D127, docs/d127-office.md 17 and 18): the text store and undo under random
# changes beside a simple model, lines and pages against stored results and a second line breaker in Python, the
# program's own files and damaged copies of them, text and Markdown, .docx and .odt, the PDF, the spelling.
# Built with AddressSanitizer and UBSan. WRITE_FUZZ=N: N times the usual number of random runs and damaged copies.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-write-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
SAN="-Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
SRC="display/office/wdoc.c display/office/wlay.c display/office/wio.c display/office/wfont.c display/office/iff.c display/ttf/ttf.c"
DEF=""
# shellcheck disable=SC2086
cc $SAN $DEF -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$T/write" tools/write-host-test.c $SRC \
    2>"$T/cc.log" || { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
[ -s "$T/cc.log" ] && { echo "FAIL warnings"; cat "$T/cc.log"; }
python3 tools/write-host-test.py "$T" "$@"
