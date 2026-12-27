#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The office suite's core on the PC (DESIGN D127, docs/d127-office.md 10): the decimal numbers against Python's decimal, the
# formulas against LibreOffice's values (where it is installed), the sheets, files and CSV, damaged files, the PDF writer.
# Built with AddressSanitizer and UBSan.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-office-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
SAN="-Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
# shellcheck disable=SC2086
cc $SAN -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$T/office" tools/office-host-test.c \
    display/lib/zdec.c display/lib/zdecfn.c display/office/{fxcomp,fxeval,fxfn,fxmore,fxfin,fxstat,fxeng,numfmt,book,recalc,bookio,series,filter,chart,iff,pdfw,print,chdraw,chedit,zdoc,xlsx,ods}.c \
    display/ztools/zdefl.c user/zcrc.c display/ttf/ttf.c ports/ahiru/upstream/core/zip.c 2>"$T/cc.log" || { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
[ -s "$T/cc.log" ] && { echo "FAIL warnings"; cat "$T/cc.log"; }
python3 tools/office-host-test.py "$T" "$@"
