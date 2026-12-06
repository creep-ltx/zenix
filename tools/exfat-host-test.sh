#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The exFAT server on the PC: reading (tools/exfat-host-test.py, DESIGN D47) and writing (tools/exfat-write-test.py, D67,
# with its power cuts in order and reordered). usage: tools/exfat-host-test.sh [fuzz-rounds] (default 600)
cd "$(dirname "$0")/.." || exit 1
python3 tools/exfat-host-test.py "$@"; a=$?
python3 tools/exfat-write-test.py; b=$?
[ $a = 0 ] && [ $b = 0 ]
