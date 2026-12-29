#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# memcpy, memmove and memset (kernel/lcopy.h), libz's and the kernel's, in Musashi's 68020 (tools/bench-sim.py; needs the
# Python package machine68k, else SKIP): tools/tests/lcopytest.c.   tools/lcopy-host-test.sh
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}; T=$(mktemp -d "${TMPDIR:-/tmp}/lcopy.XXXXXX"); trap 'rm -rf "$T"' EXIT
CC=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}gcc
F="-m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -O2 -Wall -Wextra -fno-strict-aliasing -fno-common -ffunction-sections -fdata-sections -Iuser"
make -s BUILD="$BD" "$BD/crt0.o" "$BD/libz.uo" >"$T/log" 2>&1 || { echo "FAIL the build"; exit 1; }
awk '/^void \*mem(set|cpy|move)\(/ { on = 1 } on { print } /^}/ { on = 0 }' kernel/main.c > "$T/k.inc"
r=0
for v in libz kernel; do
    $CC $F $([ $v = kernel ] && echo "-DKMAIN=\"$T/k.inc\"") -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
        "$BD/crt0.o" tools/tests/lcopytest.c "$BD/libz.uo" "$($CC -mcpu=68060 -msoft-float -print-libgcc-file-name)" -o "$T/$v.elf" 2>"$T/log" ||
        { echo "FAIL $v: the build"; cat "$T/log"; exit 1; }
    tools/bench-sim.py "$T/$v.elf" >"$T/out" 2>&1; s=$?
    [ $s = 77 ] && { echo "SKIP machine68k is not installed"; exit 0; }
    if [ $s = 0 ] && grep -q ' 0 wrong$' "$T/out"; then echo "PASS $v's: $(tail -1 "$T/out")"; else echo "FAIL $v's (status $s)"; tail -6 "$T/out"; r=1; fi
done
exit $r
