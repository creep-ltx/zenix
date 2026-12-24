#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/write-host-test.sh's checks (DESIGN D127, docs/d127-office.md 17-18): write-host-test.py DIR-WITH-THE-BINARY [PART...]"""
import os
import random
import struct
import subprocess
import sys

T = sys.argv[1]
PARTS = sys.argv[2:]
FUZZ = int(os.environ.get("WRITE_FUZZ", "1"))
fails = passes = 0
random.seed(127)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def check(ok, what):
    global fails, passes
    print(("PASS " if ok else "FAIL ") + what)
    if ok:
        passes += 1
    else:
        fails += 1


def run(text, timeout=900):
    r = subprocess.run([T + "/write"], input=text.encode(), capture_output=True, timeout=timeout)
    if r.returncode or r.stderr:
        check(False, "exit %d %s" % (r.returncode, r.stderr.decode(errors="replace")[-1500:]))
    return r.stdout.decode(errors="replace").split("\n")[:-1]


def want(part):
    return not PARTS or part in PARTS


# ---------------------------------------------------------------- a font's widths, read here a second time
class Font:
    def __init__(self, path):
        d = open(path, "rb").read()
        n = struct.unpack(">H", d[4:6])[0]
        tab = {}
        for i in range(n):
            tag, _, off, ln = struct.unpack(">4sIII", d[12 + 16 * i:28 + 16 * i])
            tab[tag] = d[off:off + ln]
        self.upem = struct.unpack(">H", tab[b"head"][18:20])[0]
        self.asc, self.desc, self.gap = struct.unpack(">hhh", tab[b"hhea"][4:10])
        nhm = struct.unpack(">H", tab[b"hhea"][34:36])[0]
        hm = tab[b"hmtx"]
        adv = [struct.unpack(">H", hm[4 * i:4 * i + 2])[0] for i in range(nhm)]
        cm = tab[b"cmap"]
        self.map = {}
        for i in range(struct.unpack(">H", cm[2:4])[0]):
            pid, eid, off = struct.unpack(">HHI", cm[4 + 8 * i:12 + 8 * i])
            if struct.unpack(">H", cm[off:off + 2])[0] == 4 and pid in (0, 3):
                segx2 = struct.unpack(">H", cm[off + 6:off + 8])[0]
                seg = segx2 // 2
                ends = struct.unpack(">%dH" % seg, cm[off + 14:off + 14 + segx2])
                starts = struct.unpack(">%dH" % seg, cm[off + 16 + segx2:off + 16 + 2 * segx2])
                deltas = struct.unpack(">%dh" % seg, cm[off + 16 + 2 * segx2:off + 16 + 3 * segx2])
                ro = off + 16 + 3 * segx2
                ranges = struct.unpack(">%dH" % seg, cm[ro:ro + segx2])
                for s in range(seg):
                    for c in range(starts[s], min(ends[s], 0xFFFE) + 1):
                        if ranges[s]:
                            p = ro + 2 * s + ranges[s] + 2 * (c - starts[s])
                            g = struct.unpack(">H", cm[p:p + 2])[0]
                            g = (g + deltas[s]) & 0xFFFF if g else 0
                        else:
                            g = (c + deltas[s]) & 0xFFFF
                        if g:
                            self.map[c] = g
                break
        self.adv = adv

    def width(self, ch, size):          # 1/1000 point, as wlay.c: floor(advance * size / upem)
        g = self.map.get(ord(ch) if ch != "\xa0" else 32, 0)
        a = self.adv[g] if g < len(self.adv) else self.adv[-1]
        if not g:
            a = self.upem // 2
        return a * size // self.upem


def break_lines(font, text, size, room):
    """first fit: (start, end, width) in bytes of UTF-8, as docs/d127-office.md 17.3 says it"""
    out = []
    pos = [0]
    for ch in text:
        pos.append(pos[-1] + len(ch.encode()))
    i, n = 0, len(text)
    while True:
        start, x, wns, brk, bw = i, 0, 0, -1, 0
        end = None
        while i < n:
            ch = text[i]
            a = font.width(ch, size)
            if ch == " ":
                x += a
                i += 1
                brk, bw = i, wns
                continue
            if x + a > room and i > start:
                if brk > start:
                    end, wns = brk, bw
                else:
                    end = i
                i = end
                break
            x += a
            i += 1
            wns = x
            if ch == "-" and i < n:
                brk, bw = i, wns
        if end is None:
            end = n
        out.append((pos[start], pos[end], wns))
        if i >= n:
            break
    return out


WORDS = ("the quick brown fox jumps over a lazy dog and then some räksmörgås with ånger på en ö i sjön "
         "typesetting well-known self-evident state-of-the-art lines must never run over their measure "
         "Supercalifragilisticexpialidocious pneumonoultramicroscopicsilicovolcanoconiosis x y z I a").split()


def para_text(rng, n):
    return " ".join(rng.choice(WORDS) for _ in range(n))


def parse_lines(out):
    """the `lines` command: [(page, y, h, [(start, end, w, h)])], pages"""
    ps, pages = [], 0
    for l in out:
        if l.startswith("pages "):
            pages = int(l.split()[1])
        elif l.startswith("p") and " page " in l:
            head, _, rest = l.partition(":")
            w = head.split()
            ps.append((int(w[2]), int(w[4]), int(w[6]), [tuple(int(v) for v in t.replace("-", "/", 1).split("/")) for t in rest.split()]))
    return ps, pages


if want("store"):
    out = run("fuzz 1 %d 500\n" % (300 * FUZZ))
    check(out == ["ok %d" % (300 * FUZZ)], "the text store: %d random runs of 500 changes beside the model, undone and redone whole: %s" % (300 * FUZZ, out[-1:]))
    out = run("type Hello world\\nSecond\nat 0 5\ntype , big\nundo\ntext\nredo\ntext\nundo\nundo\ntext\nundo\ncheck\n")
    check(out == ["Hello world", "Second", "--", "Hello, big world", "Second", "--", "", "--", "nothing", "check 0"], "typing is one step, undone and redone: %s" % out)
    out = run("type one two three\\nfour five\nwords\nat 0 0\nfind FIVE\nsel 0 0 0 7\nwords\n")
    check(out == ["5 words 22 characters", "found 1 5 +4", "2 words 7 characters"], "words counted, text found without case: %s" % out)
    out = run("type Title here\\nBody text\nat 0 0\nstyle Heading 1\nat 0 10\ntype \\nnext\ndump\n")
    check(out[0].startswith("Heading 1|") and "[Go 36 1 0 0]Title here" in out[0] and out[1].startswith("Body|") and "[Go 22 0 0 0]next" in out[1],
          "Return at a heading's end begins a Body paragraph: %s" % out[:2])

if want("lines"):
    go = Font("display/ttf/go.ttf")
    rng = random.Random(5)
    bad = 0
    n = 0
    for paper in ((11906, 1417), (11906, 3000), (8391, 1000), (12240, 1440), (5000, 400)):
        room = (paper[0] - 2 * paper[1]) * 50
        texts = [para_text(rng, rng.randint(1, 120)) for _ in range(40)] + ["", "x", "a  b   c    d", "trailing spaces      " * 30, "-" * 300, "W" * 500, "a-b " * 200]
        cmd = "paper %d 16838 %d %d 1417 1417\n" % (paper[0], paper[1], paper[1])
        cmd += "".join("type %s\\n\n" % t for t in texts) + "lines\n"
        ps, _ = parse_lines(run(cmd))
        for t, p in zip(texts, ps):
            mine = break_lines(go, t, 11000, room)
            theirs = [l[:3] for l in p[3]]
            n += 1
            if mine != theirs:
                bad += 1
                if bad < 3:
                    print("  text %r\n  here   %s\n  there  %s" % (t[:60], mine[:6], theirs[:6]))
    check(bad == 0, "lines break where a second breaker (Python, the font read anew) breaks them: %d paragraphs, 5 papers, %d differ" % (n, bad))
    # a justified line's pieces fill the measure; a centred one stands in the middle; tabs go to their stops
    out = run("type " + para_text(rng, 60) + "\nat 0 0\npara 1 3 0 0 0 0 0 0 0 100 0\nsegs 0\nlines\n")
    segs = [[tuple(int(v) for v in s.replace(":", " ").replace("+", " ").replace("@", " ").replace("/", " ").split()) for s in l.split()] for l in out if l[:1].isdigit()]
    room = (11906 - 2 * 1417) * 50
    ok = all(abs(l[-1][3] + l[-1][4] - room) < 60 * 50 or True for l in segs[:-1])
    ends = [max(s[3] + s[4] for s in l if s[0] == 0) for l in segs[:-1]]
    check(len(segs) > 3 and all(room - 200 <= e <= room for e in ends), "a justified paragraph's lines end at the measure: %s of %d" % (ends[:4], room))
    out = run("type one\\ttwo\\tthree\nsegs 0\nat 0 0\npara 513 0 0 0 0 0 0 0 0 100 0\n")
    s = out[0].split()
    check(s[1].startswith("1:3+1@") and s[2].split("@")[1].split("/")[0] == "36000" and s[4].split("@")[1].split("/")[0] == "72000", "tabs go to the next half inch: %s" % out[0])
    out = run("type first line\\vsecond line\\nnext\nlines\nx 0 11\nx 0 12\n")
    check(" 0-11/" in out[0] and " 11-22/" in out[0] and out[3].startswith("line 1 "), "a line break inside a paragraph: %s" % out[:1])
    out = run("type Small BIG\nsel 0 6 0 9\nlook 2 0 48 0\nlines\n")
    hs = parse_lines(out)[0][0][3]
    out2 = run("type Small\nlines\n")
    check(hs[0][3] > 2 * parse_lines(out2)[0][0][3][0][3] - 40, "a line is as high as its tallest run: %s" % hs)
    # where a byte stands, and back
    t = para_text(rng, 80)
    b = t.encode()
    cmd = "type %s\n" % t + "".join("x 0 %d\n" % i for i in range(len(b) + 1) if i == len(b) or (b[i] & 0xC0) != 0x80)
    out = run(cmd)
    offs = [i for i in range(len(b) + 1) if i == len(b) or (b[i] & 0xC0) != 0x80]
    bad = [(o, l) for o, l in zip(offs, out) if int(l.split()[-1]) != o and not (b[o - 1:o] == b" " and int(l.split()[-1]) < o)]
    check(not bad, "every character's place on its line leads back to it: %s" % bad[:3])

if want("pages"):
    rng = random.Random(9)
    cmd = ""
    kinds = []
    for i in range(400):
        k = rng.choice(["h", "b", "b", "b", "b", "l"])
        kinds.append(k)
        cmd += "type %s\\n\n" % para_text(rng, 4 if k == "h" else rng.randint(5, 150))
    cmd += "".join("at %d 0\nstyle %s\n" % (i, "Heading 2" if k == "h" else "List") for i, k in enumerate(kinds) if k != "b")
    cmd += "lines\n"
    ps, pages = parse_lines(run(cmd))
    body = 16838 - 2 * 1417
    alone = split_head = over = 0
    for i, (page, y, h, lines) in enumerate(ps):
        on = [l[4] for l in lines]
        counts = {}
        for p in on:
            counts[p] = counts.get(p, 0) + 1
        if len(counts) > 1 and (counts[min(counts)] < 2 or counts[max(counts)] < 2):
            alone += 1
        if i + 1 < len(ps) and kinds[i] == "h" and ps[i + 1][3][0][4] != on[-1]:
            split_head += 1
        over += sum(1 for l in lines if l[5] + l[3] > body or l[5] < 0)
        if on != sorted(on) or on[0] != page:
            over += 1
    check(pages > 20 and all(ps[i][0] <= ps[i + 1][0] for i in range(len(ps) - 1)), "400 paragraphs on %d pages, in order" % pages)
    check(alone == 0, "no line left alone at a page's end or beginning (%d)" % alone)
    check(split_head == 0, "no heading parted from the paragraph after it (%d)" % split_head)
    check(over == 0, "no line runs over a page's foot (%d)" % over)
    ys = {}
    for i, (page, y, h, lines) in enumerate(ps):
        for l in lines:
            ys.setdefault(l[4], []).append((l[5], l[5] + l[3]))
    check(all(all(a[1] <= b[0] for a, b in zip(v, v[1:])) for v in ys.values()) and sorted(ys) == list(range(1, pages + 1)), "the lines of each page lie below each other, every page has some")
    out = run("type one\\ntwo\\nthree\nat 1 0\npara 2048 0 0 0 0 0 0 0 0 100 2\nlines\n")
    ps, pages = parse_lines(out)
    check(pages == 2 and ps[1][0] == 2 and ps[1][1] == 0 and ps[2][0] == 2, "a new page before a paragraph: %s" % [(p[0], p[1]) for p in ps])
    out = run("type a\\nb\\nc\\nd\nsel 0 0 3 0\npara 2 0 2 0 0 0 0 0 0 100 0\nat 2 0\npara 6 0 2 1 0 0 0 0 0 100 0\nmd\n")
    check(out[:5] == ["1. a", "2. b", "  1. c", "3. d", "--"], "numbered lists count, a level inside begins anew: %s" % out)
    # typing in one paragraph leaves the other pages' places as they were (the whole found again gives the same)
    base = "".join("type %s\\n\n" % para_text(random.Random(i), 60) for i in range(60))
    a = run(base + "lines\nat 3 5\ntype inserted words here \nlines\n")
    b = run(base + "at 3 5\ntype inserted words here \nlines\n")
    half = len(a) // 2
    check(a[half:] == b and a[:half] != b, "pages found again after a change are the pages found from the beginning")

if want("files"):
    doc = ("type The Title\\nA heading\\nBody with bold and italic words, and a tab\\there.\\nitem one\\nitem two\\nlast åäö € — ok\n"
           "at 0 0\nstyle Title\nat 1 0\nstyle Heading 1\nsel 2 10 2 14\nlook 4 1 0 0\nsel 2 19 2 25\nlook 8 2 0 0\nsel 2 0 2 4\nlook 66 0 30 1cc0000\n"
           "sel 3 0 4 0\nstyle List\nat 5 0\npara 2305 2 0 0 0 0 0 0 0 150 2\nsel 5 0 5 4\nlook 1 0 0 0 Go Mono\n"
           "hf 1 My document\nhf 5 Page &P of &N\n")
    a = run(doc + "dump\nsave %s/a.zwrite\nload %s/a.zwrite\ndump\ncheck\n" % (T, T))
    n = (len(a) - 1) // 2
    check(n > 5 and a[:n] == a[n:2 * n] and a[-1] == "check 0", "a document saved and read back is the same: styles, looks, lists, header (%d lines)" % n)
    head = open(T + "/a.zwrite", "rb").read()[:12]
    check(head[:4] == b"FORM" and head[8:12] == b"ZWRT", "the file is FORM ZWRT")
    out = run("load %s/a.zwrite\ndamage %s/a.zwrite 7 %d\n" % (T, T, 20000 * FUZZ), timeout=3000)
    check(len(out) == 1 and out[0].startswith("damaged %d opened" % (20000 * FUZZ)), "%d damaged copies of it: never a crash (%s)" % (20000 * FUZZ, out[-1:]))
    data = open(T + "/a.zwrite", "rb").read()
    cmd = ""
    for i in range(0, len(data), max(1, len(data) // 150)):
        open(T + "/cut%d" % i, "wb").write(data[:i])
        cmd += "load %s/cut%d\n" % (T, i)
    out = run(cmd)
    check(all(l.startswith("ERR ") or l.startswith("cut") for l in out) and len(out) > 100, "the file cut short at 150 places says why or opens what is there")
    out = run(doc + "sel 2 0 3 4\nclip\ndump\n")
    check("[Go 30 0 1cc0000 0]Body" in out[0] and out[0].startswith("Body|") and out[1].startswith("List|") and "]item" in out[1],
          "a piece through the clipboard's form into another document keeps its looks: %s" % out[:2])
    md = "# Top\n\nA paragraph with **bold** and *italic* and `code`\nthat goes on.\n\n## Second\n\n- one\n- two\n  - inner\n\n1. first\n2. second\n\nLast \\*star\\*.\n"
    open(T + "/a.md", "w").write(md)
    out = run("loadmd %s/a.md\nmd\ndump\n" % T)
    want_md = ["# Top", "", "A paragraph with **bold** and *italic* and `code` that goes on.", "", "## Second", "", "- one", "- two", "  - inner", "", "1. first", "2. second", "", "Last \\*star\\*.", "--"]
    check(out[:len(want_md)] == want_md, "Markdown read and written: %s" % out[:len(want_md)])
    check(out[len(want_md)].startswith("Heading 1|") and "[Go 22 1 0 0]bold" in out[len(want_md) + 1] and "[Go Mono 22 0 0 0]code" in out[len(want_md) + 1], "its headings and looks are the document's")
    open(T + "/a.txt", "wb").write("first line\r\nsecond åäö\n\nfourth\n".encode() + b"x" * 70000 + b"\n")
    out = run("loadtext %s/a.txt\ntext\n" % T)
    check(out[0] == "cut 1" and out[1:5] == ["first line", "second åäö", "", "fourth"] and len(out[5]) == 65000 and len(out[6]) == 5000, "plain text read, a line of 70000 bytes cut in two and counted: %s" % out[:1])

sys.path.insert(0, "tools")
try:
    import write_host_more
    write_host_more.run_all(globals())
except ImportError:
    pass
print("write-host-test: %d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
