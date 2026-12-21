#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith programs are made of ZT classes (the partner 2026-12-19, docs/decisions.md; DESIGN D112,
docs/d112-zenith-prefs.md 10): only a content area (a web page, a picture, terminal text, a canvas) is drawn by hand,
inside a ZT class meant for it. This check finds every function of a Zenith program that calls a drawing function
directly and compares the list with tools/zt-draw-allow.list:

  FILE FUNCTION content   drawing a content area (stays)
  FILE FUNCTION todo      hand-drawn interface still to become ZT classes (the list shrinks to zero)

A function not listed fails the check (new hand-drawn interface); a listed one that no longer draws is said
("stale", fails too, so the list stays true).

  tools/zt-draw-check.py            the check (exit 1 on a finding)
  tools/zt-draw-check.py --list     every drawing function found, with its count of calls (to make the list)
  tools/zt-draw-check.py --count    the todo entries' and calls' totals per program
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
# the Zenith programs' sources: not the kit itself, the display server and drivers, the tests, the classic desktop
DIRS = ['display/settings', 'display/edit', 'display/zfiles', 'display/term', 'display/ztools', 'display/zview',
        'display/zcal', 'display/zirc', 'display/zenith', 'display/zmail', 'display/zplayer', 'display/ztransfer',
        'display/dev', 'ports/netsurf/zenix', 'ports/lua/zenix']
SKIP = {'display/term/term.c'}          # (the classic console terminal, not a Zenith program)
DRAW = re.compile(r'\b(zt_fill|zt_text|zt_text_fit|zt_part|zt_icon_draw|dpy_rtext|dpy_textf|dpy_fill|dpy_rfill|'
                  r'dpy_nine|dpy_image|dpy_box)\s*\(')
FUNC = re.compile(r'^(?:static\s+)?(?:inline\s+)?[A-Za-z_][\w\s\*]*?\b([A-Za-z_]\w*)\s*\([^;]*$')


def functions(path):
    """{function: number of direct drawing calls} by a brace count from each top-level definition"""
    out, name, depth = {}, None, 0
    for line in open(path, errors='replace'):
        code = re.sub(r'"(\\.|[^"\\])*"', '""', line.split('//')[0])
        if depth == 0:
            m = FUNC.match(code)
            if m and not code.lstrip().startswith(('#', 'return', 'else', 'if')):
                name = m.group(1)
        if depth > 0 and name:
            n = len(DRAW.findall(code))
            if n:
                out[name] = out.get(name, 0) + n
        depth += code.count('{') - code.count('}')
        if depth < 0:
            depth = 0
    return out


def scan():
    found = {}
    for d in DIRS:
        for dp, _, fs in os.walk(os.path.join(ROOT, d)):
            for f in sorted(fs):
                if not f.endswith('.c'):
                    continue
                rel = os.path.relpath(os.path.join(dp, f), ROOT)
                if rel in SKIP:
                    continue
                for fn, n in functions(os.path.join(dp, f)).items():
                    found[(rel, fn)] = n
    return found


def allow():
    a = {}
    for ln in open(os.path.join(ROOT, 'tools/zt-draw-allow.list')):
        w = ln.split('#')[0].split()
        if len(w) >= 3:
            a[(w[0], w[1])] = w[2]
    return a


def main():
    found = scan()
    if '--list' in sys.argv:
        for (f, fn), n in sorted(found.items()):
            print('%s %s %d' % (f, fn, n))
        return 0
    a = allow()
    if '--count' in sys.argv:
        per = {}
        for (f, fn), kind in a.items():
            if kind == 'todo':
                k = per.setdefault(os.path.dirname(f) if 'ztools' not in f else f, [0, 0])
                k[0] += 1
                k[1] += found.get((f, fn), 0)
        for k, (nf, nc) in sorted(per.items()):
            print('%-36s %3d functions %4d calls' % (k, nf, nc))
        print('todo: %d functions, %d calls' % (sum(v[0] for v in per.values()), sum(v[1] for v in per.values())))
        return 0
    bad = 0
    for key, n in sorted(found.items()):
        if key not in a:
            print('FAIL %s %s: draws by hand (%d calls) and is not in tools/zt-draw-allow.list: make it ZT classes, or '
                  'list it as content if it draws a content area' % (key[0], key[1], n))
            bad += 1
    for key, kind in sorted(a.items()):
        if key not in found:
            print('FAIL %s %s: listed (%s) but draws nothing by hand now: take it off the list' % (key[0], key[1], kind))
            bad += 1
    todo = sum(1 for k in a.values() if k == 'todo')
    print('%s zt-draw-check: %d functions draw by hand, %d of them content, %d still to convert' %
          ('FAIL' if bad else 'PASS', len(found), len(found) - todo, todo))
    return 1 if bad else 0


sys.exit(main())
