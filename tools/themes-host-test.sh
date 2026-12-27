#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's themes on the PC (DESIGN D70, docs/d70-zenith.md 24): tools/mkthemes.py draws them again and every
# picture's pixels and every theme file must equal what is committed (display/zt/themes: the artwork is the script's
# and nothing else's); the theme files' colours keep text readable (WCAG contrast: 4.5 for text, the dim text
# included, 3 for an inactive title and the default button's words); the 8-bit palette (pal8 lines) holds at most 112 colours and every flat colour
# a theme draws with exactly; every icon of zt_iconname is there at 16, 32 and 64 pixels; every path of the package
# fits its 55 bytes. D122: the Classic font equals what tools/mkclassicfont.py draws. D123: the settings lines per
# theme (tools/host/tscope-test.c).
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-themes-host.XXXXXX")
trap 'rm -rf "$T" "$T-sample"' EXIT
python3 tools/mkthemes.py "$T" >"$T/mk.log" 2>&1 || { echo "FAIL mkthemes.py:"; tail -5 "$T/mk.log"; exit 1; }
python3 - "$T" <<'EOF'
import os
import re
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, 'tools')
import ztmodel as zm  # noqa: E402

T = sys.argv[1]
fails, checks = 0, 0


def check(ok, what):
    global fails, checks
    checks += 1
    if not ok:
        fails += 1
        print('FAIL ' + what)


ref = 'display/zt/themes'
# D112 step 8: the sample theme (display/zt/sample-themes), drawn again the same
import subprocess
subprocess.run([sys.executable, 'tools/mkthemes.py', '--sample', os.path.join(T, '..', os.path.basename(T) + '-sample')],
               stdout=subprocess.DEVNULL, check=True)
sref, sout = 'display/zt/sample-themes', os.path.join(T, '..', os.path.basename(T) + '-sample')
for d, _, fs in os.walk(sref):
    for f in fs:
        a, b = os.path.join(d, f), os.path.join(sout, os.path.relpath(os.path.join(d, f), sref))
        same = os.path.exists(b) and (np.asarray(Image.open(a).convert('RGBA')).tolist() ==
                                      np.asarray(Image.open(b).convert('RGBA')).tolist() if f.endswith('.png') else
                                      open(a, 'rb').read() == open(b, 'rb').read())
        check(same, '%s: the sample theme\'s file differs from mkthemes.py --sample\'s' % a)
        check(len('/usr/share/doc/zenith/themes/' + os.path.relpath(a, sref)) <= 55, '%s: its package path is too long' % a)
# the same pictures and files, drawn again
for d, _, fs in os.walk(ref):
    for f in fs:
        a, b = os.path.join(d, f), os.path.join(T, os.path.relpath(os.path.join(d, f), ref))
        if not os.path.exists(b):
            check(False, '%s: not drawn by mkthemes.py' % a)
            continue
        if f.endswith('.png'):
            pa = np.asarray(Image.open(a).convert('RGBA'))
            pb = np.asarray(Image.open(b).convert('RGBA'))
            check(pa.shape == pb.shape and (pa == pb).all(), '%s: its pixels differ from mkthemes.py\'s' % a)
        else:
            check(open(a, 'rb').read() == open(b, 'rb').read(), '%s differs from mkthemes.py\'s' % a)
for d, _, fs in os.walk(T):
    for f in fs:
        rel = os.path.relpath(os.path.join(d, f), T)
        if rel != 'mk.log':
            check(os.path.exists(os.path.join(ref, rel)), '%s: drawn but not committed' % rel)
            check(len('/usr/share/themes/' + rel) <= 55, '%s: the package path is longer than 55 bytes' % rel)


def lum(c):
    g = [(c >> s & 255) / 255 for s in (16, 8, 0)]
    g = [x / 12.92 if x <= 0.03928 else ((x + 0.055) / 1.055) ** 2.4 for x in g]
    return 0.2126 * g[0] + 0.7152 * g[1] + 0.0722 * g[2]


def ratio(a, b):
    la, lb = sorted([lum(a), lum(b)], reverse=True)
    return (la + 0.05) / (lb + 0.05)


names = re.findall(r'"([a-z-]+)"', open('display/zt/theme.c').read().split('zt_iconname[ZI_N] = {')[1].split('};')[0])
for t in sorted(os.listdir(ref)):
    th = zm.Theme(os.path.join(ref, t))
    col = th.col
    for a, b, k in (('text', 'window', 4.5), ('text', 'field', 4.5), ('text-dim', 'window', 4.5),
                    ('text-dim', 'field', 4.5), ('select-text', 'select', 4.5), ('accent-text', 'accent', 4.5),
                    ('title-text', 'title-active', 4.5), ('panel-text', 'panel', 4.5), ('field-text', 'field', 4.5),
                    ('title-text-inactive', 'title-inactive', 3.0)):
        r = ratio(col[a], col[b])
        check(r >= k, '%s: %s on %s: contrast %.2f, under %.1f' % (t, a, b, r, k))
    ms = Image.open(os.path.join(ref, t, 'menu-select.png')).convert('RGB')     # the chosen menu item's text on its picture
    mr, mg, mb = ms.getpixel((ms.width // 2, ms.height // 2))
    mt = 'accent-text' if 'menu-text accent' in open(os.path.join(ref, t, 'theme')).read().split('\n') else 'select-text'
    r = ratio(col[mt], mr << 16 | mg << 8 | mb)
    check(r >= 4.5, '%s: %s on its menu-select picture: contrast %.2f, under 4.5' % (t, mt, r))
    ls = open(os.path.join(ref, t, 'theme')).read().split('\n')
    dt = 'text' if any('default-text text' == x.strip() for x in ls) else 'accent-text'
    for st, wt in (('button-normal', 'text'), ('button-pressed', 'text')):   # (the panel's button of the focused window too)
        ms = Image.open(os.path.join(ref, t, st + '.png')).convert('RGB')
        mr, mg, mb = ms.getpixel((ms.width // 2, ms.height // 2))
        r = ratio(col[wt], mr << 16 | mg << 8 | mb)
        k = 2.3 if t == 'wb13' else 3.0         # (Workbench 1.3's white on orange: one of its four colours)
        check(r >= k, '%s: %s on its %s picture: contrast %.2f, under %.1f' % (t, wt, st, r, k))
    gx = [int(x.split()[3]) for x in ls if re.match(r'gadget \w+ (left|right) ', x)]
    check(all(0 < x < 128 for x in gx), '%s: a gadget\'s place outside 1-127 (it would not be shown)' % t)
    for st in ('default', 'default-hover'):     # the default button's words on its picture
        ms = Image.open(os.path.join(ref, t, st + '.png')).convert('RGB')
        mr, mg, mb = ms.getpixel((ms.width // 2, ms.height // 2))
        r = ratio(col[dt], mr << 16 | mg << 8 | mb)
        check(r >= 3.0, '%s: %s on its %s picture: contrast %.2f, under 3' % (t, dt, st, r))
    p = th.pens()
    check(0 < len(p.ent) <= 112, '%s: %d colours in the 8-bit palette (1-112)' % (t, len(p.ent)))
    ents = {e & 0xFFFFFF for e in p.ent}
    for role in ('window', 'field', 'text', 'text-dim', 'border', 'panel', 'panel-text', 'select', 'select-text',
                 'accent', 'accent-text', 'title-active', 'title-inactive', 'title-text', 'title-text-inactive',
                 'field-text', 'group'):
        check(col[role] in ents or col[role] in p, '%s: %s (#%06X) is not a colour of its 8-bit palette' %
              (t, role, col[role]))
    for n in names:
        for s in (16, 32, 64):
            f = os.path.join(ref, t, 'icons', str(s), n + '.png')
            ok = os.path.exists(f) and Image.open(f).size == (s, s) and Image.open(f).mode == 'RGBA'
            check(ok, '%s: the icon %s at %d pixels is missing or not %d x %d RGBA' % (t, n, s, s, s))
print('%s themes-host-test: %d checks, %d failed' % ('FAIL' if fails else 'PASS', checks, fails))
sys.exit(1 if fails else 0)
EOF
r=$?
# D70 stage 9: each theme's pack.1x (display/img/zpk.c) decodes to exactly its PNGs' premultiplied pixels, under
# AddressSanitizer and UBSan, with mutations refused or kept inside their pictures (tools/zpk-host-test.c)
cc -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Iuser/miniz -Idisplay/img \
    -o "$T/zpk-host-test" tools/zpk-host-test.c display/img/zpk.c display/img/png.c user/zcrc.c user/miniz/miniz_tinfl.c \
    2>"$T/cc.log" || { echo "FAIL the pack test's host build"; cat "$T/cc.log"; exit 1; }
grep -v miniz "$T/cc.log" | grep -q warning && { echo "FAIL warnings:"; grep -v miniz "$T/cc.log"; exit 1; }
for d in display/zt/themes/*/; do "$T/zpk-host-test" "${d%/}" || r=1; done
# D122: the Workbench themes' Classic 8 x 8 face is what tools/mkclassicfont.py draws, and the font reader takes it
if python3 tools/mkclassicfont.py --check && python3 tools/mkclassicfont.py "$T/font" >/dev/null &&
    cmp -s "$T/font/classic/8" display/zt/fonts/classic/8; then
    echo "PASS the Classic font (display/zt/fonts) is what tools/mkclassicfont.py draws"
else
    echo "FAIL the Classic font differs from tools/mkclassicfont.py's"; r=1
fi
# D123: the settings lines of a theme ("[NAME] KEY"): the keys, the scope, the writer's rewrite (tools/host/tscope-test.c)
cc -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/tscope" tools/host/tscope-test.c \
    2>"$T/cc.log" && ! grep -q warning "$T/cc.log" || { echo "FAIL the tscope test's host build"; cat "$T/cc.log"; exit 1; }
"$T/tscope" || r=1
exit $r
