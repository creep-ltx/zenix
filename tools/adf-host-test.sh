#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# disk images unpacked (user/zine/disks.c) on the PC: tools/adf-host-test.py
cd "$(dirname "$0")/.." || exit 1
exec python3 -B tools/adf-host-test.py "$@"
