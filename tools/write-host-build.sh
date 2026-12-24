#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-write's core as a program of the PC (tools/write-host-test.c): write-host-build.sh OUT [CFLAGS...]
cd "$(dirname "$0")/.." || exit 1
o=$1; shift
SRC="display/office/wdoc.c display/office/wlay.c display/office/wio.c display/office/wfont.c display/office/iff.c display/ttf/ttf.c
     display/office/wzip.c display/office/docx.c display/office/odt.c display/office/zdoc.c ports/ahiru/upstream/core/zip.c display/ztools/zdefl.c display/office/wprint.c display/office/pdfw.c display/office/wspell.c"
# (zdoc.c is Sheet's too: what of it Write does not call is left out by the linker)
DEF="-DWITH_FILES -DWITH_PDF -DWITH_SPELL -ffunction-sections -fdata-sections -Wl,--gc-sections"
# shellcheck disable=SC2086
exec cc "$@" $DEF -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$o" tools/write-host-test.c $SRC
