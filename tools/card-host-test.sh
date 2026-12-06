#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DESIGN D65: the PC's test of the consoles on a card (card/con.c) and the Picasso II's mode arithmetic (card/cirrus.c,
# its driver functions renamed out of the way of the test's pretend driver): tools/card-host-test.sh (AddressSanitizer)
set -e
cd "$(dirname "$0")/.."
mkdir -p build
F="-DCARD_HOST -Wall -Wextra -Wno-unused-parameter -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -O1 -g -fsanitize=address,undefined -fno-strict-aliasing"
R="-Ddrv_sync=cl_sync -Ddrv_fill=cl_fill -Ddrv_copy=cl_copy -Ddrv_consize=cl_consize -Ddrv_conpic=cl_conpic -Ddrv_conpal=cl_conpal -Dcard_entry=cl_entry"
cc $F $R -c card/cirrus.c -o build/card-host-cirrus.o
cc $F -o build/card-host-test tools/card-host-test.c card/con.c build/card-host-cirrus.o
build/card-host-test
