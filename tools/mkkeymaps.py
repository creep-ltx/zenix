#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The keymaps /bin/keymap loads (DESIGN D70 stage 12, docs/d70-zenith.md 28.2): rootfs/usr/share/keymaps/NAME.keymap.

The Swedish table is the kernel's built-in one (kernel/kbd.c: AmigaOS's keymap "s" as xkeyboard-config's se layout
gives it, checked key by key against Workbench 3.1's); this script reads it from kernel/kbd.c and checks that its own
copy is the same, so the file and the boot keymap never part. The US table is the one the kernel had until this stage.
UK and German follow xkeyboard-config's gb and de layouts (MIT/X11 licence; kernel/kbd.c carries its notice) on the
Amiga's keys: the key left of 1 stays ` and ~ and the key left of Backspace \\ and |, as on every Amiga keyboard;
accents that are dead keys there are typed as the spacing character (there is no composition, as in the kernel). The
Alt layers are AmigaOS's own, the same on every national keyboard (kernel/kbd.c): Latin-1 symbols on the letters and
digits, the US character on the other keys. Not checked against AmigaOS's own gb and d keymaps.

    tools/mkkeymaps.py [DIR]      write DIR (default rootfs/usr/share/keymaps); check the Swedish table
    tools/mkkeymaps.py --check    only compare the files there with what this would write (exit 1 if they differ)
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def row(s):
    """16 keys: a string of single characters, '.' for none, or a list (ints, strings)"""
    out = []
    for c in s:
        if isinstance(c, int):
            out.append(c)
        elif c == "\x00":
            out.append(0)
        else:
            out.append(ord(c))
    assert len(out) == 16, s
    return out


N = "\x00"
# the keypad's columns (0x0F, 0x1D-0x1F, 0x2D-0x2F, 0x3C-0x3F): the same everywhere
KP = [["0"], ["1", "2", "3"], ["4", "5", "6"], [".", "7", "8", "9"]]

US_ALT = [
    ['`', 0xB9, 0xB2, 0xB3, 0xA2, 0xBC, 0xBD, 0xBE, 0xB7, 0xAB, 0xBB, '-', '=', '\\', N, '0'],
    [0xE5, 0xB0, 0xA9, 0xAE, 0xFE, 0xA4, 0xB5, 0xA1, 0xF8, 0xB6, '[', ']', N, '1', '2', '3'],
    [0xE6, 0xDF, 0xF0, 0xB4, '`', '^', '~', 0xA8, 0xA3, ';', '\'', N, N, '4', '5', '6'],
    ['\\', 0xB1, 0xD7, 0xE7, 0xAA, 0xBA, 0xAD, 0xB8, ',', '.', '/', N, '.', '7', '8', '9'],
]
US_SALT = [
    ['~', '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '|', N, '0'],
    [0xC5, 0xB0, 0xA9, 0xAE, 0xDE, 0xA5, 0xB5, 0xA6, 0xD8, 0xB6, '{', '}', N, '1', '2', '3'],
    [0xC6, 0xA7, 0xD0, 0xB4, '`', '^', '~', 0xA8, 0xA3, ':', '"', N, N, '4', '5', '6'],
    ['|', 0xAC, 0xF7, 0xC7, 0xAA, 0xBA, 0xAF, 0xBF, '<', '>', '?', N, '.', '7', '8', '9'],
]


def layer(rows):
    return [b for r in rows for b in row(r)]


MAPS = {}
MAPS["us"] = dict(title="US English", caps=[0x00, 0x00, 0xFF, 0x03, 0xFF, 0x01, 0xFE, 0x00], layers=[
    layer([list("`1234567890-=\\") + [N, '0'], list("qwertyuiop[]") + [N, '1', '2', '3'],
           list("asdfghjkl;'") + [N, N, '4', '5', '6'], [N] + list("zxcvbnm,./") + [N, '.', '7', '8', '9']]),
    layer([list("~!@#$%^&*()_+|") + [N, '0'], list("QWERTYUIOP{}") + [N, '1', '2', '3'],
           list('ASDFGHJKL:"') + [N, N, '4', '5', '6'], [N] + list("ZXCVBNM<>?") + [N, '.', '7', '8', '9']]),
    layer(US_ALT), layer(US_SALT)])
MAPS["sv"] = dict(title="Swedish and Finnish", caps=[0x00, 0x00, 0xFF, 0x07, 0xFF, 0x07, 0xFE, 0x00], layers=[
    layer([list("`1234567890+") + [0xB4, '\\', N, '0'], list("qwertyuiop") + [0xE5, 0xA8, N, '1', '2', '3'],
           list("asdfghjkl") + [0xF6, 0xE4, '\'', N, '4', '5', '6'], list("<zxcvbnm,.-") + [N, '.', '7', '8', '9']]),
    layer([list('~!"') + [0xA3] + list("$%&/()=?`|") + [N, '0'], list("QWERTYUIOP") + [0xC5, '^', N, '1', '2', '3'],
           list("ASDFGHJKL") + [0xD6, 0xC4, '*', N, '4', '5', '6'], list(">ZXCVBNM;:_") + [N, '.', '7', '8', '9']]),
    layer([US_ALT[0], US_ALT[1], US_ALT[2][:10] + [0xB4, 0xFC] + US_ALT[2][12:], US_ALT[3]]),
    layer([US_SALT[0], US_SALT[1], US_SALT[2][:11] + [0xDC] + US_SALT[2][12:], US_SALT[3]])])
MAPS["gb"] = dict(title="UK English", caps=[0x00, 0x00, 0xFF, 0x03, 0xFF, 0x01, 0xFE, 0x00], layers=[
    layer([list("`1234567890-=\\") + [N, '0'], list("qwertyuiop[]") + [N, '1', '2', '3'],
           list("asdfghjkl;'#") + [N, '4', '5', '6'], list("\\zxcvbnm,./") + [N, '.', '7', '8', '9']]),
    layer([list('~!"') + [0xA3] + list("$%^&*()_+|") + [N, '0'], list("QWERTYUIOP{}") + [N, '1', '2', '3'],
           list("ASDFGHJKL:@~") + [N, '4', '5', '6'], list("|ZXCVBNM<>?") + [N, '.', '7', '8', '9']]),
    layer(US_ALT), layer(US_SALT)])
MAPS["de"] = dict(title="German", caps=[0x00, 0x00, 0xFF, 0x07, 0xFF, 0x07, 0xFE, 0x00], layers=[
    layer([list("`1234567890") + [0xDF, 0xB4, '\\', N, '0'], list("qwertzuiop") + [0xFC, '+', N, '1', '2', '3'],
           list("asdfghjkl") + [0xF6, 0xE4, '#', N, '4', '5', '6'], list("<yxcvbnm,.-") + [N, '.', '7', '8', '9']]),
    layer([list('~!"') + [0xA7] + list("$%&/()=?`|") + [N, '0'], list("QWERTZUIOP") + [0xDC, '*', N, '1', '2', '3'],
           list("ASDFGHJKL") + [0xD6, 0xC4, '\'', N, '4', '5', '6'], list(">YXCVBNM;:_") + [N, '.', '7', '8', '9']]),
    layer(US_ALT), layer(US_SALT)])


def kernel_sv():
    """the kernel's built-in table (kernel/kbd.c's keymaps[0]) as four layers of 64 and the caps bytes"""
    src = open(os.path.join(ROOT, "kernel", "kbd.c")).read()
    body = src[src.index("static const struct keymap keymaps[] = {"):]
    body = body[:body.index("};")]
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    toks = re.findall(r"'(?:\\.|[^'])'|0x[0-9A-Fa-f]+|\b\d+\b", body)
    vals = []
    for t in toks:
        if t.startswith("'"):
            c = t[1:-1]
            vals.append(ord({"\\\\": "\\", "\\'": "'"}.get(c, c)))
        else:
            vals.append(int(t, 0))
    assert len(vals) == 264, len(vals)
    return [vals[i * 64:(i + 1) * 64] for i in range(4)], vals[256:]


def text(name, m):
    L = ["# A keymap of Zenix (man keymap; DESIGN D70 stage 12, docs/d70-zenith.md 28.2), made by tools/mkkeymaps.py.",
         "# The Amiga's raw keys 0x00-0x3F in four layers (plain, Shift, Alt, Shift+Alt): each byte a Latin-1 character in",
         "# hexadecimal, 00 none; caps: the keys Caps Lock shifts (bit k of byte n: key 8n + k).",
         "name " + name, "title " + m["title"]]
    for w, lay in zip(("plain", "shift", "alt", "shift-alt"), m["layers"]):
        for q in range(4):
            L.append("%s%s %s" % (w, "" if q == 0 else "+", " ".join("%02X" % b for b in lay[q * 16:(q + 1) * 16])))
    L.append("caps " + " ".join("%02X" % b for b in m["caps"]))
    return "\n".join(L) + "\n"


def main():
    check = "--check" in sys.argv[1:]
    args = [a for a in sys.argv[1:] if a != "--check"]
    out = args[0] if args else os.path.relpath(os.path.join(ROOT, "rootfs", "usr", "share", "keymaps"))
    kl, kc = kernel_sv()
    if kl != MAPS["sv"]["layers"] or kc != MAPS["sv"]["caps"]:
        sys.exit("mkkeymaps: the Swedish table differs from kernel/kbd.c's built-in one")
    for name, m in MAPS.items():
        for lay in m["layers"]:
            assert len(lay) == 64 and all(0 <= b <= 255 for b in lay)
        if name != "sv":                            # (letters where the US has them, but the moved ones)
            pass
    bad = 0
    if not check:
        os.makedirs(out, exist_ok=True)
    for name, m in sorted(MAPS.items()):
        p = os.path.join(out, name + ".keymap")
        t = text(name, m)
        if check:
            if not os.path.exists(p) or open(p).read() != t:
                print("mkkeymaps: %s differs from what tools/mkkeymaps.py makes" % p)
                bad = 1
        else:
            with open(p, "w") as f:
                f.write(t)
    if not check:
        print("mkkeymaps: %d keymaps in %s (the Swedish one the kernel's)" % (len(MAPS), out))
    sys.exit(bad)


if __name__ == "__main__":
    main()
