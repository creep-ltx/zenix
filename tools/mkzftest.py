import struct, sys, os, zlib
out = sys.argv[1]
def png(path, w, h, f):
    raw = b''.join(b'\0' + bytes(sum((f(x, y) for x in range(w)), ())) for y in range(h))
    def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                           ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b''))
def info(path, w, h):
    gad = struct.pack('>IhhhhhhhIIIIIhI', 0, 0, 0, w, h, 5, 3, 1, 1, 0, 0, 0, 0, 0, 0)
    do = struct.pack('>HH', 0xE310, 1) + gad + struct.pack('>BBIIiiIIi', 3, 0, 0, 0, 0x80000000 - 1 + 1 - 0x80000000, 0, 0, 0, 4096)
    assert len(do) == 78, len(do)
    im = struct.pack('>hhhhhIBBI', 0, 0, w, h, 2, 1, 3, 0, 0)
    bpr = (w + 15) // 16 * 2
    planes = bytearray()
    for p in range(2):
        for y in range(h):
            row = bytearray(bpr)
            for x in range(w):
                pen = 0 if (x < 2 or x >= w - 2 or y < 1 or y >= h - 1) else (1 if x in (2, w - 3) or y in (1, h - 2) else (3 if y < h // 2 else 2))
                if pen >> p & 1: row[x // 8] |= 0x80 >> (x % 8)
            planes += row
    open(path, 'wb').write(do + im + planes)
a = os.path.join(out, 'a'); os.makedirs(os.path.join(a, 'Docs'), exist_ok=True)
os.makedirs(os.path.join(out, 'b'), exist_ok=True)
open(os.path.join(a, 'notes.txt'), 'w').write('Zenith files test\n' * 20)
open(os.path.join(a, 'Docs', 'readme.txt'), 'w').write('inside Docs\n')
open(os.path.join(a, 'song.mod'), 'wb').write(b'\0' * 2000)
png(os.path.join(a, 'sunset.png'), 120, 80, lambda x, y: (255 - y * 3, 120 + x // 2, 60 + y, 255))
open(os.path.join(a, 'Tool'), 'wb').write(b'\0\0\x03\xf3' + b'\0' * 60)
info(os.path.join(a, 'Tool.info'), 40, 20)
big = os.path.join(out, 'big'); os.makedirs(big, exist_ok=True)
for i in range(int(sys.argv[2]) if len(sys.argv) > 2 else 0):
    open(os.path.join(big, 'file%05d.txt' % i), 'w').close()
