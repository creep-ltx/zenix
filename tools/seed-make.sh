#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# A test's own build: tools/seed-make.sh MAKE-ARGS...  (in place of "make -jN MAKE-ARGS...")
# Runs make with the one job limit of the test run (ZENIX_JOBS, default 4). Before that, when the BUILD=DIR among
# the arguments is new and tools/check.sh gave this job a finished build (ZENIX_BUILD), DIR starts as a copy of it
# (cp --reflink=auto: no bytes copied where the file system can share them), so make rebuilds only what the test's
# switches (DIWV=0x38, CARDTEST=1, DIAG, UDIAG, GFXDEPTH: tools/swcheck.py makes the objects that see them old) or
# targets ask for, seconds instead of the whole system (audit 2026-12-24 SYS-04: 46 tests built everything from
# nothing with a fixed -j8, up to 48 compilers on 16 cores). Not seeded: a build with ZVNUM, ZVSTR, FPU, RELEASE or
# TOOLPREFIX (another system: a directory of its own from nothing), make -C (another source tree), and
# ZENIX_NOSEED=1.
dir=; seed=1
for a in "$@"; do
    case "$a" in
    BUILD=*) dir=${a#BUILD=} ;;
    ZVNUM=?*|ZVSTR=?*|FPU=?*|RELEASE=?*|TOOLPREFIX=*|-C) seed=0 ;;
    esac
done
src=${ZENIX_BUILD:-}
if [ $seed = 1 ] && [ -z "${ZENIX_NOSEED:-}" ] && [ -n "$dir" ] && [ -n "$src" ] && [ -f "$src/.switches" ] &&
   [ ! -e "$dir/.switches" ] && [ "$(readlink -f "$dir")" != "$(readlink -f "$src")" ]; then
    mkdir -p "$dir" && cp -a --reflink=auto "$src/." "$dir/" || { echo "seed-make: could not copy $src to $dir" >&2; exit 1; }
fi
exec make -j"${ZENIX_JOBS:-4}" "$@"
