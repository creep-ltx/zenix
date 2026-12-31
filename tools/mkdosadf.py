#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A small AmigaDOS floppy writer for the tests of disk sets (docs/d138-adf.md 8.11).
usage: tools/mkdosadf.py [--ofs] [--boot none|std|own|more] IMAGE VOLUME FOLDER        a folder's files as an ADF
As a module: Adf(volume, ffs=True, boot='std'), .file(path, data, ...), .dir(path), .link(path, target), .save(name)."""
import os, struct, sys

STD = bytes.fromhex('43fa00184eaeffa04a80670a20402068001670004e7570ff60fa') + b'dos.library\0'
OWN = bytes.fromhex('4e7133fc0f0000dff18060f6')      # (any code that is not AmigaDOS's)
ROOT, SIZE = 880, 1760
BOOT = {'std': STD, 'own': OWN, 'more': bytes.fromhex('4e71') + STD}     # more: code of its own that goes on as AmigaDOS's does


def up(c):
    return c - 32 if 97 <= c <= 122 or 224 <= c <= 254 and c != 247 else c


def bootsum(out):
    """the boot block's sum put into an image"""
    out[4:8] = bytes(4)
    s = 0
    for (w,) in struct.iter_unpack('>I', out[:1024]):
        s += w
        s = (s & 0xFFFFFFFF) + (s >> 32)
    out[4:8] = struct.pack('>I', ~s & 0xFFFFFFFF)


class Adf:
    def __init__(self, volume, ffs=True, boot='std'):
        self.ffs, self.boot = ffs, boot
        self.b = {}
        self.free = [i for i in range(2, SIZE) if i != ROOT and i != ROOT + 1]
        self.dirs = {'': ROOT}
        r = self.new(ROOT, 2, volume, 1, 0)
        struct.pack_into('>I', r, 12, 72)

    def new(self, n, typ, name, sec, parent):
        b = self.b[n] = bytearray(512)
        struct.pack_into('>II', b, 0, typ, 0 if n == ROOT else n)
        nm = name if isinstance(name, bytes) else name.encode('latin1')
        b[432] = len(nm)
        b[433:433 + len(nm)] = nm
        struct.pack_into('>III', b, 420, 17000, 600, 100)
        struct.pack_into('>IIi', b, 500, parent, 0, sec)
        return b

    def enter(self, path, n):
        d, name = path.rpartition('/')[::2] if isinstance(path, str) else path
        p = self.dirs[d]
        nm = name if isinstance(name, bytes) else name.encode('latin1')
        h = len(nm)
        for c in nm:
            h = (h * 13 + up(c)) & 0x7FF
        at = 24 + 4 * (h % 72)
        self.b[n][496:500] = self.b[p][at:at + 4]
        struct.pack_into('>I', self.b[p], at, n)
        return p

    def parts(self, path):
        d, name = path.rpartition('/')[::2] if isinstance(path, str) else path
        return self.dirs[d], name

    def dir(self, path, name=None):
        p, nm = self.parts(path)
        n = self.free.pop(0)
        self.new(n, 2, name or nm, 2, p)
        self.enter(path if name is None else (path.rpartition('/')[0], name), n)
        self.dirs[path] = n
        return n

    def file(self, path, data, prot=0, blocks=None):
        """blocks: data blocks to share instead of new ones (a hostile disk)"""
        p, nm = self.parts(path)
        n = self.free.pop(0)
        h = self.new(n, 2, nm, -3, p)
        per = 512 if self.ffs else 488
        parts = [data[i:i + per] for i in range(0, len(data), per)]
        ptr = []
        for i, d in enumerate(parts):
            if blocks:
                ptr.append(blocks[i])
                continue
            b = self.free.pop(0)
            ptr.append(b)
            self.b[b] = bytearray(d.ljust(512, b'\0')) if self.ffs else \
                bytearray(struct.pack('>IIIIII', 8, n, i + 1, len(d), 0, 0) + d.ljust(488, b'\0'))
        struct.pack_into('>II', h, 320, prot, len(data))
        cur, k = h, n
        for at in range(0, len(ptr), 72):
            part = ptr[at:at + 72]
            if at:
                e = self.free.pop(0)
                x = self.b[e] = bytearray(512)
                struct.pack_into('>II', x, 0, 16, e)
                struct.pack_into('>IIi', x, 500, n, 0, -3)
                struct.pack_into('>I', cur, 504, e)
                cur = x
            struct.pack_into('>I', cur, 8, len(part))
            for i, b in enumerate(part):
                struct.pack_into('>I', cur, 308 - 4 * i, b)
        self.enter(path, n)
        return ptr

    def link(self, path, target, folder):
        p, nm = self.parts(path)
        n = self.free.pop(0)
        self.new(n, 2, nm, 4 if folder else -4, p)
        struct.pack_into('>I', self.b[n], 468, target)
        self.enter(path, n)

    def image(self):
        out = bytearray(SIZE * 512)
        for n, b in self.b.items():
            if struct.unpack_from('>I', b)[0] in (2, 8, 16) and not (self.ffs and n not in self.heads()):
                struct.pack_into('>I', b, 20, 0)
                struct.pack_into('>I', b, 20, -sum(struct.unpack('>128I', b)) & 0xFFFFFFFF)
            out[n * 512:n * 512 + 512] = b
        out[0:4] = b'DOS' + bytes([self.ffs])
        if self.boot != 'none':
            code = BOOT[self.boot]
            out[8:12] = struct.pack('>I', ROOT)
            out[12:12 + len(code)] = code
            bootsum(out)
        return bytes(out)

    def heads(self):
        return {n for n, b in self.b.items() if n == ROOT or struct.unpack_from('>I', b, 4)[0] == n}

    def save(self, name):
        with open(name, 'wb') as f:
            f.write(self.image())


def main(a):
    ffs, boot = True, 'std'
    while a and a[0].startswith('--'):
        if a[0] == '--ofs':
            ffs = False
        elif a[0] == '--boot':
            boot = a.pop(1)
        a.pop(0)
    if len(a) != 3:
        sys.exit(__doc__)
    d = Adf(a[1], ffs, boot)
    for top, ds, fs in os.walk(a[2]):
        ds.sort()
        rel = os.path.relpath(top, a[2])
        rel = '' if rel == '.' else rel + '/'
        for n in ds:
            d.dir(rel + n)
        for n in sorted(fs):
            with open(os.path.join(top, n), 'rb') as f:
                d.file(rel + n, f.read())
    d.save(a[0])


if __name__ == '__main__':
    main(sys.argv[1:])
