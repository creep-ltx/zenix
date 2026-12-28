# SPDX-License-Identifier: GPL-2.0-only
# Amiga icons with a colour picture made for amicontest (tools/img-host-test.sh): amicontest.py PROGRAM FOLDER
import os, random, struct, subprocess, sys, zlib
prog, out = sys.argv[1:3]
os.makedirs(out, exist_ok=True)
random.seed(3)
def ch(t, d): return t + struct.pack('>I', len(d)) + d + (b'\0' if len(d) & 1 else b'')
def icon(path, w, h, *chunks):
    body = b'ICON' + ch(b'FACE', bytes([w - 1, h - 1, 0, 0x11, 0, 0])) + b''.join(chunks)
    open(path, 'wb').write(b'\xe3\x10\0\1' + bytes(74) + b'FORM text of a tool type\0' + b'FORM' + struct.pack('>I', len(body)) + body)
def pack(v, bits):
    s, i = '', 0
    while i < len(v):
        k = 1
        while i + k < len(v) and k < 128 and v[i + k] == v[i]: k += 1
        if k > 2: s += format(257 - k, '08b') + format(v[i], '0%db' % bits); i += k; continue
        j = i
        while j < len(v) and j - i < 128 and not (j + 2 < len(v) and v[j] == v[j + 1] == v[j + 2]): j += 1
        s += format(j - i - 1, '08b') + ''.join(format(x, '0%db' % bits) for x in v[i:j]); i = j
        if len(s) % 7 == 0: s += format(128, '08b')         # (a count that means nothing)
    s += '0' * (-len(s) % 8)
    return bytes(int(s[k:k + 8], 2) for k in range(0, len(s), 8))
def imag(v, pal, bits, tr, fi, fp):
    im = pack(v, bits) if fi else bytes(v); pb = bytes(sum(pal, ())); p = pack(list(pb), 8) if fp else pb
    return ch(b'IMAG', bytes([max(tr, 0), len(pal) - 1, 2 | (tr >= 0), fi, fp, bits]) + struct.pack('>HH', len(im) - 1, len(p) - 1) + im + p)
def want(name, w, h, px):
    r = subprocess.run([prog, os.path.join(out, name)], capture_output=True, text=True).stdout.split()
    if r != [str(w), str(h)] + ['%08x' % x for x in px]: sys.exit('FAIL amicon ' + name + ' ' + ' '.join(r[:6]))
    print('PASS amicon', name)
def rgb(c): return 0xFF000000 | c[0] << 16 | c[1] << 8 | c[2]
for bits, tr, fi, fp, w, h in ((5, 0, 1, 1, 46, 46), (3, -1, 1, 0, 17, 9), (8, 7, 0, 1, 20, 31), (1, 1, 1, 1, 256, 5)):
    pal = [tuple(random.randrange(256) for _ in 'rgb') for _ in range(1 << bits)]
    v = []
    while len(v) < w * h: v += [random.randrange(1 << bits)] * random.choice((1, 1, 2, 3, 40, 200))
    v = v[:w * h]; n = 'imag%d.info' % bits
    icon(os.path.join(out, n), w, h, imag(v, pal, bits, tr, fi, fp), imag([0] * w * h, pal, bits, tr, fi, fp))
    want(n, w, h, [0 if x == tr else rgb(pal[x]) for x in v])
px = [random.choice((0, 0x80FF4020, 0xFF102030, random.randrange(1 << 32))) for _ in range(48 * 48)]
z = zlib.compress(struct.pack('>%dI' % len(px), *px))
icon(os.path.join(out, 'argb.info'), 48, 48, ch(b'ARGB', struct.pack('>IIH', 1, len(z) - 1, 0) + z)); want('argb.info', 48, 48, px)
if subprocess.run([prog, 'fit'], capture_output=True, text=True).stdout.split() != ['bf5f7f3f', '00000000', 'ff80ff00']: sys.exit('FAIL amicon_fit')
print('PASS amicon_fit')
