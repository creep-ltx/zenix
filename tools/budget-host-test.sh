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
cc $SAN -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$T/budget" tools/budget-host-test.c display/office/{bgt,bgtcsv,bgtout}.c \
    display/lib/zdec.c display/lib/zdecfn.c display/office/{fxcomp,fxeval,fxfn,numfmt,book,recalc,bookio,filter,chart,iff,pdfw,print,zdoc,xlsx,ods}.c \
    display/ztools/zdefl.c user/zcrc.c display/ttf/ttf.c ports/ahiru/upstream/core/zip.c 2>"$T/cc.log" || { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
[ -s "$T/cc.log" ] && { echo "FAIL warnings"; cat "$T/cc.log"; }
# Sheet's own program on the PC reads what the reports' part wrote (tools/office-host-test.c)
cc -w -O1 -fno-strict-aliasing -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$T/office" tools/office-host-test.c display/lib/zdec.c \
    display/lib/zdecfn.c display/office/{fxcomp,fxeval,fxfn,fxmore,fxfin,fxstat,fxeng,numfmt,book,recalc,bookio,series,filter,chart,iff,pdfw,print,chdraw,chedit,zdoc,xlsx,ods}.c display/ztools/zdefl.c user/zcrc.c display/ttf/ttf.c ports/ahiru/upstream/core/zip.c ||
    { echo "FAIL the office host program"; exit 1; }
python3 tools/budget-host-test.py "$T" "$@"
