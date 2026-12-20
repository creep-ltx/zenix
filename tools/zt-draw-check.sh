#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith programs made of ZT classes (DESIGN D112, docs/d112-zenith-prefs.md 10): no function of a Zenith program
# draws by hand unless tools/zt-draw-allow.list lists it (content areas for good, the rest until converted)
cd "$(dirname "$0")/.." || exit 1
exec python3 tools/zt-draw-check.py
