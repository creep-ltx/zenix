#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""PNG test cases for Zenith's decoder (display/img/png.c, DESIGN D70, docs/d70-zenith.md 15).

usage: mkpngs.py DIR

Writes DIR/NNN.png with DIR/NNN.want (the RGBA the decoder must give: "w h flags\n" then w*h*4 bytes) or
DIR/NNN.bad (the decoder must refuse it). The pictures are written by this script's own encoder (every colour type
and depth, every filter, Adam7, IDAT split at random places, tRNS, PLTE shorter than the depth allows), so nothing
depends on another program's choices; a few are written by PIL as a second encoder's view; then damaged ones."""
import os
import random
import struct
import sys
import zlib

PNG_ALPHA, PNG_LACE, PNG_CUT = 1, 2, 4
A7 = [(0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)]


def chunk(t, data):
    return struct.pack(">I", len(data)) + t + data + struct.pack(">I", zlib.crc32(t + data) & 0xFFFFFFFF)


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else b if pb <= pc else c


def filt(kind, row, prev, bpp):
    out = bytearray()
    for i, x in enumerate(row):
        a = row[i - bpp] if i >= bpp else 0
        b = prev[i]
        c = prev[i - bpp] if i >= bpp else 0
        pred = [0, a, b, (a + b) >> 1, paeth(a, b, c)][kind]
        out.append((x - pred) & 255)
    return bytes([kind]) + bytes(out)


def pack_row(samples, depth):
    if depth == 8:
        return bytes(samples)
    if depth == 16:
        return b"".join(struct.pack(">H", s) for s in samples)
    out, acc, nb = bytearray(), 0, 0
    for s in samples:
        acc = acc << depth | s
        nb += depth
        if nb == 8:
            out.append(acc)
            acc, nb = 0, 0
    if nb:
        out.append(acc << (8 - nb))
    return bytes(out)


def encode(w, h, ct, depth, px, lace, plte=None, trns=None, rnd=random):
    """px[y][x]: a tuple of samples. -> the file's bytes"""
    chans = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ct]
    bpp = max(1, chans * depth // 8)
    raw = bytearray()
    passes = A7 if lace else [(0, 0, 1, 1)]
    for (x0, y0, dx, dy) in passes:
        pw = (w - x0 + dx - 1) // dx if w > x0 else 0
        ph = (h - y0 + dy - 1) // dy if h > y0 else 0
        if not pw or not ph:
            continue
        prev = bytes((pw * chans * depth + 7) // 8)
        for j in range(ph):
            y = y0 + j * dy
            samples = []
            for i in range(pw):
                samples.extend(px[y][x0 + i * dx])
            row = pack_row(samples, depth)
            raw += filt(rnd.randrange(5), row, prev, bpp)
            prev = row
    z = zlib.compress(bytes(raw), rnd.choice([0, 1, 6, 9]))
    out = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ct, 0, 0, 1 if lace else 0))
    if rnd.random() < 0.3:
        out += chunk(b"tEXt", b"Comment\x00made for the test")
    if plte is not None:
        out += chunk(b"PLTE", b"".join(bytes(c) for c in plte))
    if trns is not None:
        out += chunk(b"tRNS", trns)
    pos = 0
    while pos < len(z) or pos == 0:       # IDAT split at random places (an empty one now and then)
        k = rnd.choice([len(z), rnd.randrange(1, 64), rnd.randrange(0, 4000)])
        out += chunk(b"IDAT", z[pos:pos + k])
        pos += k
        if k == 0 and pos >= len(z):
            break
    return out + chunk(b"IEND", b"")


def to8(v, depth):
    return v >> 8 if depth == 16 else v if depth == 8 else v * 255 // ((1 << depth) - 1)


def case(rnd):
    ct = rnd.choice([0, 2, 3, 4, 6])
    depth = rnd.choice({0: [1, 2, 4, 8, 16], 2: [8, 16], 3: [1, 2, 4, 8], 4: [8, 16], 6: [8, 16]}[ct])
    w, h = rnd.choice([(1, 1), (rnd.randrange(1, 40), rnd.randrange(1, 40)), (rnd.randrange(1, 9), rnd.randrange(1, 9))])
    lace = rnd.random() < 0.4
    mx = (1 << depth) - 1
    chans = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ct]
    plte = trns = None
    flags = (PNG_LACE if lace else 0) | (PNG_ALPHA if ct in (4, 6) else 0)
    if ct == 3:
        n = rnd.randrange(1, (1 << depth) + 1)
        plte = [tuple(rnd.randrange(256) for _ in range(3)) for _ in range(n)]
        nt = rnd.choice([0, 0, rnd.randrange(0, n + 1)])
        if nt:
            trns = bytes(rnd.randrange(256) for _ in range(nt))
            flags |= PNG_ALPHA
        px = [[(rnd.randrange(n if rnd.random() < 0.95 else (1 << depth)),) for _ in range(w)] for _ in range(h)]
    else:
        px = [[tuple(rnd.randrange(mx + 1) for _ in range(chans)) for _ in range(w)] for _ in range(h)]
        if ct in (0, 2) and rnd.random() < 0.4:
            key = px[rnd.randrange(h)][rnd.randrange(w)] if rnd.random() < 0.7 else tuple(rnd.randrange(mx + 1) for _ in range(chans))
            trns = b"".join(struct.pack(">H", s) for s in key)
            flags |= PNG_ALPHA
    data = encode(w, h, ct, depth, px, lace, plte, trns, rnd)
    want = bytearray()
    for y in range(h):
        for x in range(w):
            s = px[y][x]
            if ct == 3:
                i = s[0]
                if i < len(plte):
                    a = trns[i] if trns is not None and i < len(trns) else 255
                    want += bytes(plte[i]) + bytes([a])
                else:
                    want += b"\x00\x00\x00\xff"
            elif ct in (0, 4):
                g = to8(s[0], depth)
                a = to8(s[1], depth) if ct == 4 else (0 if trns is not None and struct.pack(">H", s[0]) == trns else 255)
                want += bytes([g, g, g, a])
            else:
                rgb = [to8(v, depth) for v in s[:3]]
                if ct == 6:
                    a = to8(s[3], depth)
                else:
                    a = 0 if trns is not None and b"".join(struct.pack(">H", v) for v in s) == trns else 255
                want += bytes(rgb + [a])
    return data, w, h, flags, bytes(want)


def main():
    d = sys.argv[1]
    os.makedirs(d, exist_ok=True)
    rnd = random.Random(70)
    k = 0

    def put(data, want=None):
        nonlocal k
        open(os.path.join(d, "%03d.png" % k), "wb").write(data)
        if want is None:
            open(os.path.join(d, "%03d.bad" % k), "w").write("")
        else:
            w, h, flags, px = want
            open(os.path.join(d, "%03d.want" % k), "wb").write(b"%d %d %d\n" % (w, h, flags) + px)
        k += 1

    good = []
    for _ in range(400):
        data, w, h, flags, want = case(rnd)
        good.append(data)
        put(data, (w, h, flags, want))
    try:                                        # a second encoder's view
        from PIL import Image
        import io
        for mode in ("RGB", "RGBA", "L", "P", "1", "LA"):
            im = Image.new("RGB", (37, 23))
            im.putdata([(rnd.randrange(256), rnd.randrange(256), rnd.randrange(256)) for _ in range(37 * 23)])
            if mode == "RGBA" or mode == "LA":
                im = im.convert("RGBA")
                im.putalpha(Image.frombytes("L", im.size, bytes(rnd.randrange(256) for _ in range(37 * 23))))
            im = im.convert(mode)
            b = io.BytesIO()
            im.save(b, "PNG", optimize=rnd.random() < 0.5)
            ref = im.convert("RGBA")
            flags = PNG_ALPHA if mode in ("RGBA", "LA") else 0
            put(b.getvalue(), (37, 23, flags, ref.tobytes()))
    except ImportError:
        pass
    # damaged files: the decoder must refuse them (or give a cut picture, which the C test accepts for truncations)
    base = good[5]
    put(base[:7])                                               # not even a signature
    put(base[:8])                                               # a signature alone
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IDAT", b"x"))            # IHDR not first
    bad = bytearray(base)
    bad[20] ^= 0x40                                             # IHDR's CRC breaks
    put(bytes(bad))
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 5000, 5, 8, 2, 0, 0, 0)) + chunk(b"IEND", b""))
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 4000, 4000, 8, 6, 0, 0, 0)) + chunk(b"IEND", b""))
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 5, 5, 3, 2, 0, 0, 0)) + chunk(b"IEND", b""))
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 5, 5, 8, 3, 0, 0, 0)) +
        chunk(b"IDAT", zlib.compress(bytes(30))) + chunk(b"IEND", b""))      # a palette picture without PLTE
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 0, 0, 0, 0)) +
        chunk(b"IDAT", zlib.compress(b"\x07\x00\x00\x00\x00\x00")) + chunk(b"IEND", b""))   # an unknown filter
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 0, 0, 0, 0)) +
        chunk(b"ABCD", b"") + chunk(b"IEND", b""))              # an unknown critical chunk
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 0, 0, 0, 0)) + chunk(b"IEND", b""))
    z = zlib.compress(bytes(6))
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 0, 0, 0, 0)) +
        chunk(b"IDAT", z[:3]) + chunk(b"tEXt", b"a\x00b") + chunk(b"IDAT", z[3:]) + chunk(b"IEND", b""))  # split IDAT
    put(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 2, 8, 0, 0, 0, 0)) +
        chunk(b"IDAT", z[:-4] + bytes([z[-4] ^ 1]) + z[-3:]) + chunk(b"IEND", b""))         # adler32 wrong
    print("mkpngs: %d cases" % k)


if __name__ == "__main__":
    main()
