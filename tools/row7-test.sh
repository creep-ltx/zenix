#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Host test of the console's 7 x 7 drawing (kernel/row7.c, DESIGN D133): tools/row7-test.sh
cd "$(dirname "$0")/.." || exit 1
mkdir -p build
cc -Wall -Wextra -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Wno-unknown-pragmas -O1 -g -fsanitize=address,undefined \
    -o build/row7-test tools/row7-test.c && build/row7-test
