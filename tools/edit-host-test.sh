#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# zenith-edit's text and syntax rules on the PC (DESIGN D70 stage 13, docs/d70-zenith.md 30), under AddressSanitizer
# and UBSan: display/edit/buf.c against a model (random edits, undo and redo of all of them, a 2 MB text) and
# display/edit/syn.c with the shipped rule files (display/edit/syntax/) on known lines of each language.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-edit-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -DHOST -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/edit-host-test" \
    tools/edit-host-test.c display/edit/buf.c display/edit/syn.c || { echo "FAIL the host build"; exit 1; }
HOME=$T SYN_DIR=display/edit/syntax "$T/edit-host-test"
