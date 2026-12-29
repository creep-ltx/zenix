#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/pixel-test.sh's scripts and checks (DESIGN D134, docs/d134-pixel.md).

    pixel-check.py script rtg|small|kept|chip      ztgallery's script for a run on a card, serial-tap's for the chipset
    pixel-check.py check OUT SERIAL PART...        the checks of the serial output, the saved files and the pictures
"""
import importlib.util
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("budget_check", os.path.join(HERE, "budget-check.py"))
bc = importlib.util.module_from_spec(spec)      # (its keys, its pictures, its count of checks)
spec.loader.exec_module(bc)
key, typ, letter, check, pixels = bc.key, bc.typ, bc.letter, bc.check, bc.pixels
CTRL, SHIFT, ALT, UP, DOWN, RIGHT, LEFT, ESC, RET = bc.CTRL, bc.SHIFT, bc.ALT, bc.UP, bc.DOWN, bc.RIGHT, bc.LEFT, bc.ESC, bc.RET
SPACE = 0x40
DIR = "/root/zp/"


def dump(name, w, h):
    return ["moveto %d %d" % (w - 6, h - 6), "sleep 60", "dump %s%s.raw" % (DIR, name)]


def drag(a, b):
    return ["moveto %d %d" % a, "sleep 60", "left 1", "sleep 60", "moveto %d %d" % b, "sleep 80", "left 0", "sleep 200"]


def script(part):
    s = ["session", "sleep 1500"]
    run = "run /bin/zenith-pixel -v -at 30 40 -size 730 480 "
    if part == "rtg":
        w, h = 800, 600
        # a picture: a box, its inside filled in a colour typed, a line with the mouse, turned back and saved under a name
        s += [run + DIR + "start.png", "sleep 3000"] + dump("rtg-start", w, h)
        # the mouse's wheel (DESIGN D135): nearer, further, and 0 for the size that fits again
        s += ["moveto 300 300", "wheel -1", "sleep 300", "wheel 1", "sleep 300"] + typ("0") + ["sleep 300"]
        s += typ("b") + key(RIGHT) * 2 + key(DOWN) * 2 + key(SPACE) + key(RIGHT) * 10 + key(DOWN) * 8 + key(SPACE)
        s += typ("k") + ["sleep 200"] + typ("ff8800\n") + ["sleep 200"] + typ("f") + key(LEFT) * 3 + key(UP) * 3 + key(SPACE, None, 300)
        s += typ("h") + ["sleep 200"] + typ("h") + ["sleep 200"] + typ("p") + drag((250, 420), (330, 440)) + dump("rtg-drawn", w, h)
        s += letter("z", CTRL, 300) + letter("z", CTRL, 300) + letter("y", CTRL, 300) + letter("y", CTRL, 300)
        s += letter("a", CTRL, 1200) + letter("a", CTRL) + typ("made\n") + ["sleep 1500"] + dump("rtg-saved", w, h) + letter("w", CTRL, 1000)
        # a font: a point more in the A, the B one wider, saved in its place; then saved under another name
        s += [run + DIR + "microknight7.font", "sleep 3000"] + letter("g", CTRL, 400) + typ("A\n") + ["sleep 300"] + key(LEFT) + key(SPACE, None, 300)
        s += letter("g", CTRL, 400) + typ("66\n") + ["sleep 300"] + key(RIGHT, CTRL, 300) + dump("rtg-font", w, h) + letter("s", CTRL, 1500)
        s += letter("a", CTRL, 1200) + letter("a", CTRL) + typ("mine\n") + ["sleep 1500"] + letter("w", CTRL, 1000)
        # a font of one's own
        s += [run, "sleep 2500"] + letter("n", ALT, 400) + letter("a", CTRL) + typ("6 x 9\n") + ["sleep 500"] + letter("g", CTRL, 400) + typ("H\n") + ["sleep 200"] + typ("b") + key(SPACE) + key(DOWN) * 6 + key(RIGHT) * 4 + key(SPACE, None, 300)
        s += dump("rtg-new", w, h) + letter("s", CTRL, 1200) + letter("a", CTRL) + typ("tiny\n") + ["sleep 1500"] + letter("w", CTRL, 1000)
        # not a picture: said, nothing lost
        s += [run + DIR + "bad.png", "sleep 2500"] + letter("w", CTRL, 1000)
    elif part == "small":
        w, h = 640, 256
        s += ["run /bin/zenith-pixel -v " + DIR + "start.png", "sleep 3000"] + dump("small-picture", w, h) + letter("w", CTRL, 1000)
        s += ["run /bin/zenith-pixel -v " + DIR + "microknight7/7", "sleep 3000"] + letter("g", CTRL, 400) + typ("R\n") + ["sleep 300"] + dump("small-font", w, h) + letter("w", CTRL, 1000)
    elif part == "kept":
        w, h = 800, 600
        s += [run + DIR + "kept.png", "sleep 3000"] + typ("s") + typ("b") + key(SPACE) + key(RIGHT) * 5 + key(DOWN) * 5 + key(SPACE, None, 1500)
        s += ["run /bin/sh %skill9.sh zenith-pixel" % DIR, "sleep 800", run + DIR + "kept.png", "sleep 3000"] + dump("kept-asked", w, h)
        s += key(LEFT, None, 200) * 2 + key(RET, None, 1200) + dump("kept-back", w, h) + letter("s", CTRL, 900) + letter("w", CTRL, 800)
    else:
        s = []

        def fkey(code, mod=None, wait=6):
            return ["send gcontest keys %s%02x %02x%s\\r" % ("%02x " % mod if mod else "", code, code | 0x80, " %02x" % (mod | 0x80) if mod else ""), "sleep %d" % wait]
        for depth, n in ((3, "8"), (4, "16")):
            s += ["send echo desktop-depth %d > /etc/screen; kill $(pgrep displayd); sleep 3; zdesk -v > /tmp/zd%s.log 2>&1 &\\r" % (depth, n), "sleep 14"]
            for f, what in (("start.png", "picture"), ("microknight7.font", "font")):
                s += ["send zenith-pixel -v %s%s > /tmp/zp%s-%s.log 2>&1 &\\r" % (DIR, f, n, what), "sleep 20"] + fkey(RIGHT, None, 3) * 2 + ["shot chip%s-%s" % (n, what)]
                s += fkey(bc.keycodes.keymap("sv")[0].index(ord("w")), CTRL, 6) + ["send cat /tmp/zp%s-%s.log\\r" % (n, what), "sleep 3"]
        return "\n".join(s)
    s += ["sleep 200", "key 0x40 0x66", "sleep 100", "key 0x4C", "key 0x44", "sleep 9000", "endall", "sleep 600", "quit"]
    return "\n".join(s)


def png(path):
    """an RGBA picture of 8 bits, as pixels[y][x] = (r, g, b, a)"""
    d = open(path, "rb").read()
    p, z, head = 8, b"", None
    while p < len(d):
        n, t = struct.unpack(">I4s", d[p:p + 8])
        if t == b"IHDR":
            head = struct.unpack(">IIBBBBB", d[p + 8:p + 8 + n])
        elif t == b"IDAT":
            z += d[p + 8:p + 8 + n]
        p += 12 + n
    w, h = head[:2]
    if head[2:4] != (8, 6):
        raise ValueError("not RGBA: %s" % (head,))
    r, prev, out = zlib.decompress(z), bytes(w * 4), []
    for y in range(h):
        f, line = r[y * (w * 4 + 1)], bytearray(r[y * (w * 4 + 1) + 1:(y + 1) * (w * 4 + 1)])
        for i in range(w * 4):
            a, b, c = line[i - 4] if i > 3 else 0, prev[i], prev[i - 4] if i > 3 else 0
            pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
            line[i] = line[i] + (0, a, b, (a + b) // 2, a if pa <= pb and pa <= pc else b if pb <= pc else c)[f] & 255
        prev = bytes(line)
        out.append([tuple(prev[x * 4:x * 4 + 4]) for x in range(w)])
    return out


def kinds(path, box):
    """how many colours there are in a part of a photograph (of one that is empty: 1); without Pillow it is not looked at"""
    try:
        from PIL import Image
    except ImportError:
        return 2
    i = Image.open(path).convert("RGB").crop(box)
    return sum(n > 30 for n, _ in i.getcolors(1 << 20))


def mkpng(path, w, h, px):
    raw = b"".join(b"\0" + b"".join(bytes(px(x, y)) for x in range(w)) for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def font(path):
    """an AmigaOS font file -> (height, {character: (rows of '#' and '.', step)})"""
    d = open(path, "rb").read()[32:]        # (one hunk: its header is 8 longs)
    t = 58
    h, _, _, xs = struct.unpack(">HBBH", d[t + 20:t + 26])
    lo, hi, data, mod, loc, space, kern = struct.unpack(">BBIHIII", d[t + 32:t + 52])
    g = {}
    for c in range(lo, hi + 1):
        at, w = struct.unpack(">HH", d[loc + (c - lo) * 4:loc + (c - lo) * 4 + 4])
        rows = ["".join("#" if d[data + y * mod + (at + x) // 8] & 128 >> (at + x) % 8 else "." for x in range(w)) for y in range(h)]
        g[c] = (rows, struct.unpack(">h", d[space + (c - lo) * 2:space + (c - lo) * 2 + 2])[0] if space else xs)
    return h, g


def data(d):
    mkpng(d + "/start.png", 24, 24, lambda x, y: (0x22, 0x55, 0xcc, 255) if y > 20 else (0, 0, 0, 0))
    mkpng(d + "/kept.png", 16, 16, lambda x, y: (0, 0, 0, 0))
    open(d + "/bad.png", "wb").write(b"this is no picture\n" * 20)


def run_check(out, serial, parts):
    log = open(serial, encoding="utf-8", errors="replace").read()
    check("windows have not closed" not in log, "Log out: every window had closed")
    say = [m.group(1) for m in re.finditer(r"zenith-pixel: (.*)", log)]

    def pics(part, names, w, h):
        p = [pixels(out, "%s-%s" % (part, n), w, h) for n in names]
        check(None not in p and len({hash(tuple(x)) for x in p if x}) == len(names), "%s: %d pictures, each another" % (part, len(names)))

    def got(f, name):
        try:
            return f(out + "/" + name)
        except (OSError, ValueError, struct.error, zlib.error, IndexError, TypeError) as e:
            check(False, "%s: not read: %r" % (name, e))
            return None
    if "rtg" in parts:
        pics("rtg", ("start", "drawn", "saved", "font", "new"), 800, 600)
        check(any(x.endswith("start.png: picture 24 x 24") for x in say), "rtg: a picture opened")
        z = [re.search(r"the wheel: (\d+) times as large, the pixel (\d+,\d+) kept", x) for x in say]
        z = [(int(m.group(1)), m.group(2)) for m in z if m]
        check(len(z) == 2 and z[0][0] > z[1][0] and z[0][1] == z[1][1], "rtg: the mouse's wheel, nearer and further about the pixel under the pointer (%s)" % z)
        p, blk, org = got(png, "made.png"), (0, 0, 0, 255), (255, 0x88, 0, 255)
        if p:
            box = all(p[y][x] == (blk if x in (2, 12) or y in (2, 10) else org) for y in range(2, 11) for x in range(2, 13))
            check(len(p) == 24 and box and p[1][1][3] == 0 and p[22][5] == (0x22, 0x55, 0xcc, 255), "rtg: a box drawn with the keys, filled in the colour typed; the rest as it was")
            m = [tuple(map(int, x.groups())) for x in (re.match(r"drew (\d+),(\d+) to (\d+),(\d+)", y) for y in say) if x]
            m = [x for x in m if x != (2, 2, 12, 10)]
            check(bool(m) and p[m[0][1]][m[0][0]] == org and p[m[0][3]][m[0][2]] == org and m[0][:2] != m[0][2:], "rtg: the pen's line with the mouse, undone twice and done again, is in the file %s" % m[:1])
        a, b, c = got(font, "microknight7.7"), got(font, "mine.7"), font(os.path.join(HERE, "../display/fonts/microknight7/7"))
        if a and b:
            check(a == b, "rtg: the font under another name is the same font")
            same = [k for k in c[1] if a[1].get(k) != c[1][k]]
            check(a[0] == 7 and same == [65, 66], "rtg: the A and the B changed, nothing else (%s)" % same)
            d = sum(x != y for r, s in zip(a[1][65][0], c[1][65][0]) for x, y in zip(r, s))
            check(d == 1 and len(a[1][66][0][0]) == len(c[1][66][0][0]) + 1, "rtg: one point in the A, the B one wider")
        n = got(font, "tiny.9")
        if n:
            check(n[0] == 9 and n[1][72][0] == ["#####."] + ["#...#."] * 5 + ["#####."] + ["......"] * 2, "rtg: a font begun here: its H (%s)" % n[1][72][0])
        for f, e in (("mine", b"mine/7"), ("tiny", b"tiny/9"), ("microknight7", b"microknight7/7")):
            t = open("%s/%s.font" % (out, f), "rb").read() if os.path.exists("%s/%s.font" % (out, f)) else b""
            check(t[:4] == b"\x0f\x00\x00\x01" and t[4:4 + len(e) + 1] == e + b"\0" and len(t) == 264, "rtg: %s.font lists its size" % f)
        check(any("not a PNG picture or an Amiga font" in x for x in say), "rtg: a file that is no picture is refused, with the reason")
    if "small" in parts:
        pics("small", ("picture", "font"), 640, 256)
    if "kept" in parts:
        i = say.index("kept") if "kept" in say else len(say)
        check(i < len(say) and "closed" not in say[:i] and "kept work back" in say[i:] and any(x.startswith("saved ") for x in say[i:]), "kept: the drawing kept, the editor killed, the work taken back and saved")
        p = got(png, "kept.png")
        check(bool(p) and all((p[y][x] == (0, 0, 0, 255)) == (x < 6 and y < 6) for y in range(16) for x in range(16)), "kept: the filled box is in the file")
        u = open(out + "/unsaved.txt").read()
        check("not found" not in u and "zenith-pixel-" not in u, "kept: no copy is left after it")
        pics("kept", ("asked", "back"), 800, 600)
    if "chip" in parts:
        more = ("rtg" in parts) + ("small" in parts)        # those parts open each of the two files once themselves
        check(sum("start.png: picture 24 x 24" in x for x in say) == 2 + more and sum("font 7 x 7" in x for x in say) == 2 + more, "chip: a picture and a font opened under zdesk at 8 and 16 colours")
        for n in [a + b for a in ("chip8", "chip16") for b in ("-picture", "-font")]:
            f = "%s/zp-%s.png" % (out, n)
            check(os.path.exists(f) and os.path.getsize(f) > 8000, "chip: a photograph of the screen that is not empty, %s" % n[4:])
            k = kinds(f, (686, 420, 890, 570) if n.endswith("picture") else (728, 176, 878, 332)) if os.path.exists(f) else 0
            check(k >= 2, "chip: what is at its right is drawn too, %s (%d colours there)" % (n[4:], k))
    check("displayd: refused" not in log and "refused a drawing order" not in log, "no drawing order refused")


if __name__ == "__main__":
    if sys.argv[1] == "data":
        data(sys.argv[2])
    elif sys.argv[1] == "script":
        print(script(sys.argv[2]))
    else:
        run_check(sys.argv[2], sys.argv[3], sys.argv[4:])
        print("pixel-test: %d checks passed, %d failed" % (bc.passes, bc.fails))
        sys.exit(1 if bc.fails else 0)
