#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Power cuts on ext2, on the PC: tools/ext2-cut-test.py (docs/d17-ext2-clean-mark.md section 15). usage: tools/ext2-cut-test.sh
cd "$(dirname "$0")/.." || exit 1
exec python3 -I tools/ext2-cut-test.py "$@"
