#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A Hunspell dictionary (NAME.aff, NAME.dic) made into the form zenith-write's spelling checker reads (DESIGN D127,
docs/d127-office.md 18; display/office/wspell.c): the words sorted and packed in blocks that are read from the disk as
they are needed, the affix rules as a table. A 4 MB word list is never read as text on the Amiga.

    mkspell.py NAME.aff NAME.dic OUT.zsd

ZSD1, big-endian: "ZSD1", u32 version 1, words, blocks, words a block; then offset and length of: the blocks' first
words (u32 offsets into the pool of them, then the pool), the blocks' places (u32 each, one more at the end), the
flag sets (u16 count; each u8 n and n u16), the rules. A block: for each word u8 bytes it shares with the word before,
u8 bytes of its own, those bytes, its flag set (a byte, or 255 and a u16). The rules: eleven u16 special flags
(need-affix, forbidden, only-in-compound, compound begin, middle, end, permit, no-suggest, keep-case, compound,
force-upper-case), u8 the least letters of a compound's part, u8 its most words, u8 bits (1 no triple letters, 2 a
triple written double, 4 no word twice), u8 0; the TRY letters (u16 length); the REP pairs (u16 count; each two
u8-length texts); the affix rules (u16 count; each u8 kind (0 suffix, 1 prefix), u8 cross, u16 flag, three u8-length
texts: what is taken away, what is added, the condition; u8 n and n u16: the flags the affixed form gets).
"""
import struct
import sys

PER = 128


def die(m):
    sys.exit("mkspell: " + m)


def main():
    aff, dic, out = sys.argv[1:4]
    lines = open(aff, "rb").read().split(b"\n")
    kind = "char"
    ids = {}

    def fid(b):
        if b not in ids:
            ids[b] = len(ids) + 1
            if len(ids) > 65000:
                die("too many flags")
        return ids[b]

    def flags(b):
        """a flag text -> the flags' numbers"""
        if kind == "char":
            return [fid(bytes([c])) for c in b]
        if kind == "long":
            return [fid(b[i:i + 2]) for i in range(0, len(b) - 1, 2)]
        if kind == "num":
            return [fid(x) for x in b.split(b",") if x]
        return [fid(c.encode()) for c in b.decode("utf-8")]

    special = {}
    names = ["NEEDAFFIX", "FORBIDDENWORD", "ONLYINCOMPOUND", "COMPOUNDBEGIN", "COMPOUNDMIDDLE", "COMPOUNDEND", "COMPOUNDPERMITFLAG", "NOSUGGEST", "KEEPCASE", "COMPOUNDFLAG", "FORCEUCASE"]
    cmin, cmax, bits = 3, 0, 0
    tryc = b""
    reps, rules = [], []
    for raw in lines:
        l = raw.split()
        if not l or raw.lstrip()[:1] == b"#":
            continue
        k = l[0].decode("ascii", "replace")
        if k == "SET" and l[1].upper() not in (b"UTF-8", b"UTF8"):
            die("only UTF-8 dictionaries are read (%s)" % l[1].decode())
        elif k == "FLAG":
            kind = {b"long": "long", b"num": "num", b"UTF-8": "utf8"}.get(l[1], "char")
        elif k in ("AF", "AM"):
            die("flag aliases (AF, AM) are not read")
        elif k in names and len(l) > 1:
            special[k] = flags(l[1])[0]
        elif k == "COMPOUNDMIN":
            cmin = max(1, min(int(l[1]), 20))
        elif k == "COMPOUNDWORDMAX":
            cmax = max(2, min(int(l[1]), 8))
        elif k == "CHECKCOMPOUNDTRIPLE":
            bits |= 1
        elif k == "SIMPLIFIEDTRIPLE":
            bits |= 2
        elif k == "CHECKCOMPOUNDDUP":
            bits |= 4
        elif k == "TRY" and len(l) > 1:
            tryc = l[1][:400]
        elif k == "REP" and len(l) >= 3 and not l[1].isdigit():
            a, b = l[1].replace(b"_", b" "), l[2].replace(b"_", b" ")
            if a[:1] != b"^" and a[-1:] != b"$" and len(a) < 40 and len(b) < 40 and len(reps) < 1000:
                reps.append((a, b))
        elif k in ("SFX", "PFX") and len(l) >= 5:
            strip = b"" if l[2] == b"0" else l[2]
            add, _, cont = l[3].partition(b"/")
            add = b"" if add == b"0" else add
            cond = b"" if l[4] == b"." else l[4]
            if len(strip) > 60 or len(add) > 60 or len(cond) > 120:
                continue
            rules.append([0 if k == "SFX" else 1, 0, flags(l[1])[0], strip, add, cond, flags(cont) if cont else [], l[1]])
        elif k in ("SFX", "PFX") and len(l) == 4:
            cross[l[1]] = l[2] == b"Y"
    return aff, dic, out, kind, flags, special, names, cmin, cmax, bits, tryc, reps, rules


cross = {}
aff, dic, out, kind, flags, special, names, cmin, cmax, bits, tryc, reps, rules = main()
for r in rules:
    r[1] = 1 if cross.get(r[7]) else 0
words = {}
first = True
for raw in open(dic, "rb").read().split(b"\n"):
    l = raw.rstrip(b"\r")
    if first:
        first = False
        if l.strip().isdigit():
            continue
    l = l.split(b"\t")[0]
    if not l or l[:1] == b"#":
        continue
    # a word, then / and its flags (\\/ is a slash of the word); morphological fields after a space are not the word's
    w, f, i = l, b"", 1
    while True:
        i = l.find(b"/", i)
        if i < 0:
            w = l
            break
        if l[i - 1:i] == b"\\":
            l = l[:i - 1] + l[i:]
            continue
        w, f = l[:i], l[i + 1:]
        break
    f = f.split(b" ")[0]
    sp = w.find(b" ")
    while sp >= 0:                      # ("word po:noun": a field)
        if len(w) > sp + 3 and w[sp + 3:sp + 4] == b":":
            w = w[:sp]
            break
        sp = w.find(b" ", sp + 1)
    w = w.strip()
    if not w or len(w) > 120:
        continue
    words.setdefault(w, set()).update(flags(f) if f else [])
sets = {(): 0}
setlist = [()]
keys = sorted(words)
blocks, firsts = [], []
for b in range(0, len(keys), PER):
    blk = bytearray()
    prev = b""
    firsts.append(keys[b])
    for w in keys[b:b + PER]:
        fs = tuple(sorted(words[w]))
        if fs not in sets:
            sets[fs] = len(setlist)
            setlist.append(fs)
            if len(setlist) > 65000:
                die("too many kinds of flags on words")
        p = 0
        while p < len(prev) and p < len(w) and p < 255 and prev[p] == w[p]:
            p += 1
        blk += bytes([p, len(w) - p]) + w[p:]
        s = sets[fs]
        blk += bytes([s]) if s < 255 else b"\xff" + struct.pack(">H", s)
        prev = w
    blocks.append(bytes(blk))


def t8(b):
    return bytes([len(b)]) + b


pool = bytearray()
keyoff = []
for k in firsts:
    keyoff.append(len(pool))
    pool += t8(k)
fsb = struct.pack(">H", len(setlist)) + b"".join(bytes([len(s)]) + b"".join(struct.pack(">H", x) for x in s) for s in setlist)
affb = b"".join(struct.pack(">H", special.get(n, 0)) for n in names) + bytes([cmin, cmax or 0, bits, 0])
affb += struct.pack(">H", len(tryc)) + tryc + struct.pack(">H", len(reps)) + b"".join(t8(a) + t8(b) for a, b in reps)
affb += struct.pack(">H", len(rules))
for kind_, cr, fl, strip, add, cond, cont, _ in rules:
    cont = cont[:255]
    affb += bytes([kind_, cr]) + struct.pack(">H", fl) + t8(strip) + t8(add) + t8(cond) + bytes([len(cont)]) + b"".join(struct.pack(">H", x) for x in cont)
head = 52
o_keyidx = head
o_keys = o_keyidx + 4 * len(keyoff)
o_blkidx = o_keys + len(pool)
o_blkidx += -o_blkidx & 3
o_sets = o_blkidx + 4 * (len(blocks) + 1)
o_aff = o_sets + len(fsb)
o_blocks = o_aff + len(affb)
places, at = [], o_blocks
for b in blocks:
    places.append(at)
    at += len(b)
places.append(at)
f = open(out, "wb")
f.write(b"ZSD1" + struct.pack(">12I", 1, len(keys), len(blocks), PER, o_keyidx, o_keys, len(pool), o_blkidx, o_sets, len(fsb), o_aff, len(affb)))
f.write(b"".join(struct.pack(">I", x) for x in keyoff) + bytes(pool))
f.write(b"\0" * (o_blkidx - o_keys - len(pool)))
f.write(b"".join(struct.pack(">I", x) for x in places) + fsb + affb + b"".join(blocks))
f.close()
print("mkspell: %s: %d words in %d blocks, %d rules, %d kinds of flags, %d bytes (in memory: %d)" % (out, len(keys), len(blocks), len(rules), len(setlist), at, o_blocks))
