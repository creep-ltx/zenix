#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# InstallerLG for ZINE's guest mode (docs/d57-zine-guest.md 26.1): the free interpreter of AmigaOS's installer scripts
# (github.com/sodero/InstallerLG, AROS Public License 1.1, a package of its own, never committed here), cloned at a pinned
# commit and built with the AmigaOS cross compiler in a cache outside this repository, nothing in it changed:
#   tools/installerlg-build.sh FOLDER     FOLDER/Installer (stripped), FOLDER/LICENSE, FOLDER/VERSION
# The source: $ZENIX_INSTALLERLG_REPO (a git URL or a local clone). The compiler: as tools/openmui-build.sh's. The cache:
# $ZENIX_INSTALLERLG_CACHE, or $XDG_CACHE_HOME/zenix-installerlg, or ~/.cache/zenix-installerlg. Exit status: 0 done; 2 not
# available here (no compiler, not fetched: the tests say SKIP, the package is left out with a line); 1 its build failed.
set -u
[ $# = 1 ] && [ "${1#-}" = "$1" ] || { echo "usage: tools/installerlg-build.sh FOLDER" >&2; exit 2; }
COMMIT=0b80d224e043d4f89070711ad8d1bd218dca9f32     # 1.0.9 (44.10), 2026-12-30
DAY=30.12.2026                                      # (its $VER's date: the commit's, so a build is the same every day)
REPO=${ZENIX_INSTALLERLG_REPO:-https://github.com/sodero/InstallerLG.git}
C=${ZENIX_INSTALLERLG_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/zenix-installerlg}
mkdir -p "$C" || exit 2
exec 9>"$C/.lock" && flock 9 || exit 2
if [ -n "${ZENIX_AMIGAOS_CROSS-}" ]; then CROSS=$ZENIX_AMIGAOS_CROSS
elif command -v m68k-amigaos-gcc >/dev/null; then CROSS=$(dirname "$(command -v m68k-amigaos-gcc)")/m68k-amigaos-
else CROSS=$HOME/opt/amiga-gcc16/bin/m68k-amigaos-; fi
[ -x "${CROSS}gcc" ] || { echo "installerlg-build: no AmigaOS cross compiler (${CROSS}gcc; set ZENIX_AMIGAOS_CROSS)" >&2; exit 2; }
S=$C/src-$COMMIT
if [ ! -f "$S/done" ]; then
    rm -rf "$S.part"
    git clone -q --no-checkout "$REPO" "$S.part" 2>/dev/null && git -C "$S.part" checkout -q "$COMMIT" ||
        { rm -rf "$S.part"; echo "installerlg-build: $REPO at $COMMIT could not be fetched" >&2; exit 2; }
    PATH=$(dirname "$CROSS"):$PATH make -C "$S.part/build" -j4 OS=AmigaOS CPU=m68k CC="${CROSS}gcc" DATE="$DAY" >"$C/build.log" 2>&1 &&
        "${CROSS}strip" -o "$S.part/Installer" "$S.part/build/Installer" && rm -rf "$S" && mv "$S.part" "$S" && touch "$S/done" ||
        { echo "installerlg-build: the build failed (see $C/build.log)" >&2; exit 1; }
fi
DEST=$1
if [ -e "$DEST" ] && [ ! -f "$DEST/.installerlg-build" ] && [ -n "$(ls -A "$DEST" 2>/dev/null)" ]; then
    echo "installerlg-build: $DEST: not empty and not made by this script" >&2; exit 1
fi
rm -rf "$DEST" && mkdir -p "$DEST" && echo "$COMMIT" > "$DEST/.installerlg-build" &&
    cp "$S/Installer" "$S/LICENSE" "$DEST/" &&
    sed -n 's/^#define _VER_ \([0-9.]*\)$/\1/p' "$S/src/version.h" | tr -d '\n' > "$DEST/VERSION" && [ -s "$DEST/VERSION" ] ||
    { echo "installerlg-build: copying the build failed" >&2; exit 1; }
