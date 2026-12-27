#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-write's core as a program of the PC (tools/write-host-test.c): write-host-build.sh OUT [CFLAGS...]
cd "$(dirname "$0")/.." || exit 1
o=$1; shift
SRC="display/office/wdoc.c display/office/wlay.c display/office/wio.c display/office/wfont.c display/office/iff.c display/ttf/ttf.c
     display/office/wzip.c display/office/docx.c display/office/odt.c display/office/zdoc.c ports/ahiru/upstream/core/zip.c display/ztools/zdefl.c user/zcrc.c display/office/wprint.c display/office/pdfw.c display/office/wspell.c"
# (zdoc.c is Sheet's too: what of it Write does not call is left out by the linker)
# every allocation goes through the test (t_malloc ...), which lets the Nth one fail when it is asked to
DEF="-Dmalloc=t_malloc -Dcalloc=t_calloc -Drealloc=t_realloc -DWITH_FILES -DWITH_PDF -DWITH_SPELL -ffunction-sections -fdata-sections -Wl,--gc-sections"
# shellcheck disable=SC2086
if [ "$1" = view ]; then            # the window too, on stand-ins for the kit (tools/write-view-test.c)
    shift
    exec cc "$@" $DEF -DWRITE_HOST -DFONT_DIR='"display/ttf/"' -DSPELL_DIR="\"$(dirname "$o")/\"" -include tools/write-view-host.h -Itools -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office \
        -Iports/ahiru/upstream/core -o "$o" tools/write-view-test.c display/office/write.c display/office/wextra.c display/office/keep.c display/lib/recent.c $SRC
fi
exec cc "$@" $DEF -Itools/host/ztools -Iuser -Idisplay/zt -Idisplay/office -Iports/ahiru/upstream/core -DFONTS='"display/ttf/"' -o "$o" tools/write-host-test.c $SRC
