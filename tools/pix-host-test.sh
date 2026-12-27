#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-pixel's document on the PC (DESIGN D134, docs/d134-pixel.md): tools/pix-host-test.c with AddressSanitizer and
# UBSan: the tools, the steps back, PNG files (read by the PC's Python too, when it has Pillow), Amiga fonts (Zenix's own
# and the ones the font reader's test makes) opened, saved and opened again.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-pix-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
SAN="-Wall -Wextra -Wno-format-truncation -Wno-unused-parameter -Wno-sign-compare -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
# shellcheck disable=SC2086
cc $SAN -Itools/host/ztools -Idisplay/ztools -Iuser/miniz -o "$T/t" tools/pix-host-test.c display/ztools/pix.c display/ztools/pngw.c \
    display/ztools/zdefl.c display/img/png.c display/server/amifont.c display/ttf/ttfont.c display/ttf/ttf.c user/miniz/miniz_tinfl.c user/zcrc.c 2>"$T/cc.log" ||
    { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
[ -s "$T/cc.log" ] && { echo "FAIL warnings"; cat "$T/cc.log"; }
mkdir -p "$T/f"
python3 tools/mkamifont.py fonts "$T/f" || { echo "FAIL the test fonts"; exit 1; }
"$T/t" "$T" "$T/f/ztest/11" "$T/f/zfixed/9" display/fonts/microknight7/* display/zt/fonts/classic/*; rc=$?
python3 - "$T/a.png" <<'P' || rc=1
import sys
try:
    from PIL import Image
except ImportError:
    print("SKIP the PC's reader of PNG files (no Pillow)"); sys.exit(0)
i = Image.open(sys.argv[1])
ok = i.mode == "RGBA" and i.size == (16, 16) and i.getpixel((1, 2)) == (0x12, 0x34, 0x56, 0x40) and i.getpixel((0, 0))[3] == 0 and i.getpixel((8, 8)) == (0, 0, 0, 255)
print("PASS" if ok else "FAIL", "the PC's own reader sees the same PNG"); sys.exit(not ok)
P
exit $rc
