#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's deep bitmap (display/server/deep.c, DESIGN D70, docs/d70-zenith.md 15) on the PC, under AddressSanitizer
# and UBSan (tools/deep-host-test.c: every drawing operation against a plain model, the 8-bit palette and dither, the
# push into every card format with the pointer, clipped, at every scale).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-deep-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
cc -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/deep-host-test" \
    tools/deep-host-test.c display/server/deep.c display/server/fb.c || { echo "FAIL the host build"; exit 1; }
PAL8OUT="$T/pal8.txt" "$T/deep-host-test" || exit 1
# D70 stage 8: the theme palette's indices against tools/pal8.py, the model written from the rule's words
python3 - "$T/pal8.txt" <<'PYEOF'
import sys
sys.path.insert(0, 'tools')
import pal8
cols, got, bad, n = [], [], 0, 0
def flush():
    global bad, n
    if not cols:
        return
    tab = pal8.table(cols, pens, ent, lim)
    for c, g, row in zip(cols, got, tab):
        n += 1
        want = [int(row[pal8.BAYER.flat[k]]) for k in range(16)]
        if want != g:
            bad += 1
            if bad < 10:
                print('  pal8 model: %06X: server %s model %s' % (c, g, want))
for ln in open(sys.argv[1]):
    w = ln.split()
    if w[0] == 'pal':
        flush()
        cols, got = [], []
        k, lim = int(w[1]), int(w[2])
        pens = [int(v, 16) for v in w[3:19]]
        ent = [int(v, 16) for v in w[19:19 + k]]
    else:
        cols.append(int(w[1], 16))
        got.append([int(v) for v in w[2:18]])
flush()
print('%s deep-host-test: the theme palette against tools/pal8.py: %d colours, %d differ' % ('FAIL' if bad or not n else 'PASS', n, bad))
sys.exit(1 if bad or not n else 0)
PYEOF
