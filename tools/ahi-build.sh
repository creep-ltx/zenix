#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# AHI's ahi.device for ZINE (docs/d141-ahi.md): retargetable sound for Amiga programs, a program of its own with its own
# licence (GNU Library GPL 2; never committed here), cloned at a pinned commit and built with the AmigaOS cross compiler in a
# cache outside this repository, nothing in it changed:
#   tools/ahi-build.sh FOLDER     FOLDER/ahi.device (68020 and up), FOLDER/LICENSE, FOLDER/VERSION
# The source: $ZENIX_AHI_REPO (a git URL or a local clone); there is no default.
# The compiler: as tools/openmui-build.sh's. The cache: $ZENIX_AHI_CACHE, or $XDG_CACHE_HOME/zenix-ahi, or
# ~/.cache/zenix-ahi. Exit status: 0 done; 2 not available here (no source named, no compiler: the package is left out
# with a line); 1 its build failed.
set -u
[ $# = 1 ] && [ "${1#-}" = "$1" ] || { echo "usage: tools/ahi-build.sh FOLDER" >&2; exit 2; }
COMMIT=43d592c                                      # ahi.device 6.35, 2027-01-01
REPO=${ZENIX_AHI_REPO-}
[ -n "$REPO" ] || { echo "ahi-build: no source (set ZENIX_AHI_REPO to a clone of AHI 6)" >&2; exit 2; }
C=${ZENIX_AHI_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/zenix-ahi}
mkdir -p "$C" || exit 2
exec 9>"$C/.lock" && flock 9 || exit 2
if [ -n "${ZENIX_AMIGAOS_CROSS-}" ]; then CROSS=$ZENIX_AMIGAOS_CROSS
elif command -v m68k-amigaos-gcc >/dev/null; then CROSS=$(dirname "$(command -v m68k-amigaos-gcc)")/m68k-amigaos-
else CROSS=$HOME/opt/amiga-gcc16/bin/m68k-amigaos-; fi
[ -x "${CROSS}gcc" ] || { echo "ahi-build: no AmigaOS cross compiler (${CROSS}gcc; set ZENIX_AMIGAOS_CROSS)" >&2; exit 2; }
S=$C/src-$COMMIT
if [ ! -f "$S/done" ]; then
    rm -rf "$S.part"
    git clone -q --no-checkout "$REPO" "$S.part" 2>/dev/null && git -C "$S.part" checkout -q "$COMMIT" ||
        { rm -rf "$S.part"; echo "ahi-build: $REPO at $COMMIT could not be fetched" >&2; exit 2; }
    AMIGA_GCC=$(dirname "$(dirname "$CROSS")") bash "$S.part/build.sh" 68020 >"$C/build.log" 2>&1 && [ -f "$S.part/build/68020/ahi.device" ] &&
        rm -rf "$S" && mv "$S.part" "$S" && touch "$S/done" ||
        { echo "ahi-build: the build failed (see $C/build.log)" >&2; exit 1; }
fi
mkdir -p "$1" && cp "$S/build/68020/ahi.device" "$1/ahi.device" && cp "$S/COPYING.LIB" "$1/LICENSE" &&
    tr -d '\n' < "$S/VERSION" > "$1/VERSION" && echo "$COMMIT" > "$1/.ahi-build" ||
    { echo "ahi-build: copying the build failed" >&2; exit 1; }
