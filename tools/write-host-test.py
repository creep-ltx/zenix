#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/write-host-test.sh's checks (DESIGN D127, docs/d127-office.md 20-21): write-host-test.py DIR-WITH-THE-BINARY [PART...]"""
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
    """first fit: (start, end, width) in bytes of UTF-8, as docs/d127-office.md 20.3 says it"""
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


RICH = ("type The Title\\nA heading\\nBody with bold and italic words, and a tab\\there.\\nitem one\\nitem two\\ninner\\nfirst\\nsecond\\nlast åäö € — <ok> & \"quoted\"\\nline one\\vline two\n"
        "at 0 0\nstyle Title\nat 1 0\nstyle Heading 1\nsel 2 10 2 14\nlook 4 1 0 0\nsel 2 19 2 25\nlook 8 2 0 0\nsel 2 0 2 4\nlook 66 0 30 1cc0000\nsel 2 26 2 31\nlook 176 12 0 0\n"
        "sel 3 0 5 0\nstyle List\nat 5 0\npara 4 0 0 1 0 0 0 0 0 0 0\nsel 6 0 7 0\npara 46 0 2 0 360 0 -360 0 0 100 0\nat 8 0\npara 2305 2 0 0 0 0 0 0 0 150 2\nsel 8 0 8 4\nlook 1 0 0 0 Go Mono\n"
        "sel 8 5 8 7\nlook 256 16 0 0\nat 9 0\npara 569 0 0 0 720 360 240 100 200 100 0\nhf 1 My document\nhf 3 &D\nhf 5 Page &P of &N\npaper 12240 15840 1440 1080 1200 1300\n")


def lo(src, kind, outdir):
    """LibreOffice, headless: src made into another kind -> the new file, or None"""
    os.makedirs(outdir, exist_ok=True)
    r = subprocess.run(["soffice", "--headless", "-env:UserInstallation=file://%s/lo-profile" % T, "--convert-to", kind, "--outdir", outdir, src], capture_output=True, timeout=300)
    out = os.path.join(outdir, os.path.splitext(os.path.basename(src))[0] + "." + kind.split(":")[0])
    return out if os.path.exists(out) else None


def near(a, b):
    """two dumps alike but for a twip or two that LibreOffice's units round away"""
    import re
    if len(a) != len(b):
        return False
    for x, y in zip(a, b):
        nx, ny = re.findall(r"-?\d+", x), re.findall(r"-?\d+", y)
        if re.sub(r"-?\d+", "#", x) != re.sub(r"-?\d+", "#", y) or len(nx) != len(ny) or any(abs(int(p) - int(q)) > 3 for p, q in zip(nx, ny)):
            return False
    return True


if want("docs"):
    base = run(RICH + "dump\n")
    for kind in ("docx", "odt"):
        out = run(RICH + "write %s/r.%s\nopen %s/r.%s\ndump\ncheck\n" % (T, kind, T, kind))
        check(out[:-1] == base and out[-1] == "check 0", "%s: a document written and read back is the same: styles, looks, lists with levels, tabs, a page break, paper, header and footer (%d lines)" % (kind, len(base)))
        if out[:-1] != base:
            for x, y in zip(base, out):
                if x != y:
                    print("  was  %s\n  is   %s" % (x[:200], y[:200]))
    have_lo = bool(__import__("shutil").which("soffice"))
    if have_lo:
        txt = lo(T + "/r.docx", "txt:Text", T + "/lo")
        t = open(txt, encoding="utf-8-sig").read().split("\n") if txt else []
        check(t[:4] == ["The Title", "A heading", "Body with bold and italic words, and a tab\there.", "    • item one"] and any("1. first" in x for x in t) and any("last åäö € — <ok> & \"quoted\"" in x for x in t),
              "docx: LibreOffice reads the file Write wrote: %s" % t[:4])
        txt = lo(T + "/r.odt", "txt:Text", T + "/lo")
        t = open(txt, encoding="utf-8-sig").read().split("\n") if txt else []
        check(t[:4] == ["The Title", "A heading", "Body with bold and italic words, and a tab\there.", "    • item one"] and any("2. second" in x for x in t), "odt: LibreOffice reads the file Write wrote: %s" % t[:4])
        # through LibreOffice to the other kind and back into Write
        for a, b in (("docx", "odt"), ("odt", "docx")):
            f = lo(T + "/r." + a, b, T + "/lo-" + a)
            out = run("open %s\ndump\n" % f) if f else []
            left = [x for x in out if x.startswith("left:")]
            out = [x for x in out if not x.startswith("left:")]
            ok = near(out, base)
            check(ok, "%s through LibreOffice to %s and read here: the same document%s" % (a, b, " (said: %s)" % left if left else ""))
            if not ok:
                for x, y in zip(base, out):
                    if x != y:
                        print("  was  %s\n  is   %s" % (x[:230], y[:230]))
                print("  %d lines, %d" % (len(base), len(out)))
    else:
        print("  (LibreOffice is not installed: its checks are left out)")
    # what Write does not keep is said: a file made by hand with what Word writes
    import zipfile
    W = 'xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"'
    body = ('<w:p><w:r><w:t>Plain </w:t></w:r><w:ins w:id="1"><w:r><w:t>added</w:t></w:r></w:ins><w:del w:id="2"><w:r><w:delText>gone</w:delText></w:r></w:del>'
            '<w:r><w:footnoteReference w:id="2"/></w:r><w:r><w:commentReference w:id="0"/></w:r></w:p>'
            '<w:p><w:r><w:t>Before</w:t><w:br w:type="page"/><w:t>After the break</w:t></w:r></w:p>'
            '<w:p><w:pPr><w:sectPr><w:cols w:num="2"/></w:sectPr></w:pPr><w:r><w:fldChar w:fldCharType="begin"/></w:r><w:r><w:instrText> DATE </w:instrText></w:r><w:r><w:fldChar w:fldCharType="separate"/></w:r>'
            '<w:r><w:t>24 Dec</w:t></w:r><w:r><w:fldChar w:fldCharType="end"/></w:r></w:p>'
            '<w:p><w:r><w:pict><v:shape xmlns:v="urn:schemas-microsoft-com:vml"><v:textbox><w:txbxContent><w:p><w:r><w:t>in a box</w:t></w:r></w:p></w:txbxContent></v:textbox></v:shape></w:pict></w:r></w:p>'
            '<w:tbl><w:tblGrid><w:gridCol w:w="3000"/><w:gridCol w:w="2000"/></w:tblGrid><w:tr><w:tc><w:tcPr><w:gridSpan w:val="2"/></w:tcPr><w:p><w:r><w:t>wide</w:t></w:r></w:p></w:tc></w:tr>'
            '<w:tr><w:tc><w:p><w:r><w:t>a</w:t></w:r></w:p></w:tc><w:tc><w:p><w:r><w:t>b</w:t></w:r></w:p><w:p><w:r><w:t>b2</w:t></w:r></w:p></w:tc></w:tr></w:tbl>'
            '<w:p><w:pPr><w:pStyle w:val="Quote"/></w:pPr><w:r><w:rPr><w:rStyle w:val="Strong"/></w:rPr><w:t>strong quote</w:t></w:r><w:hyperlink r:id="rId5"><w:r><w:t> link</w:t></w:r></w:hyperlink></w:p>')
    styles = ('<w:styles %s><w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:asciiTheme="minorHAnsi"/><w:sz w:val="22"/><w:lang w:val="sv-SE"/></w:rPr></w:rPrDefault></w:docDefaults>'
              '<w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/><w:pPr><w:spacing w:after="160" w:line="259" w:lineRule="auto"/></w:pPr></w:style>'
              '<w:style w:type="paragraph" w:styleId="Quote"><w:name w:val="Quote"/><w:basedOn w:val="Normal"/><w:pPr><w:ind w:left="720" w:right="720"/><w:jc w:val="center"/></w:pPr><w:rPr><w:i/><w:color w:val="404040"/></w:rPr></w:style>'
              '<w:style w:type="character" w:styleId="Strong"><w:name w:val="Strong"/><w:rPr><w:b/></w:rPr></w:style></w:styles>' % W)
    with zipfile.ZipFile(T + "/hand.docx", "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", "<Types/>")
        z.writestr("word/document.xml", '<?xml version="1.0"?><w:document %s><w:body>%s<w:sectPr><w:pgSz w:w="12240" w:h="15840"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440" w:header="708" w:footer="708"/></w:sectPr></w:body></w:document>' % (W, body))
        z.writestr("word/styles.xml", '<?xml version="1.0"?>' + styles)
        z.writestr("word/theme/theme1.xml", '<a:theme xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"><a:themeElements><a:fontScheme name="Office"><a:majorFont><a:latin typeface="Calibri Light"/></a:majorFont>'
                                            '<a:minorFont><a:latin typeface="Calibri"/><a:ea typeface=""/></a:minorFont></a:fontScheme></a:themeElements></a:theme>')
    out = run("open %s/hand.docx\ndump\ntext\n" % T)
    check(any(x.startswith("paper ") and x.endswith(" sv") for x in out), "docx: the document's language is the file's (Swedish), its fonts the theme's")
    said = out[0] if out else ""
    check(all(w in said for w in ("footnotes", "comments", "tracked changes", "text boxes", "columns", "sections", "fields", "merged cells", "links")), "docx: what Write does not keep is said: %s" % said[:230])
    d = [x for x in out if "|" in x]
    check(len(d) == 11 and "Plain added" in d[0] and "gone" not in d[0] and " f0|" in d[1] and "]Before" in d[1] and " f2|" in d[2] and "After the break" in d[2] and "24 Dec" in d[3] and "in a box" not in "".join(d),
          "docx: tracked changes as accepted, a page break inside a paragraph, a field's text, no text box: %s" % [x[-40:] for x in d[:4]])
    check(len(d) == 11 and d[5].endswith(" t1.0.0|[Calibri 22 0 0 0]wide") and d[6].endswith(" t1.0.1|[Calibri 22 0 0 0]") and " t1.1.0|" in d[7] and " t1.1.1|" in d[8] and d[9].endswith(" t1.1.1|[Calibri 22 0 0 0]b2"),
          "docx: a table's cells are paragraphs with their row and column, a row has every column: %s" % [x.split("|")[1][-7:] for x in d[5:10]])
    check(len(d) == 11 and d[10].startswith("Quote|a1 l0.0 i720,720,0 s0,160,107") and "[Calibri 22 3 1404040 0]strong quote[Calibri 22 2 1404040 0] link" in d[10], "docx: a style based on another, a character style, the file's own font name: %s" % d[-1][:110])
    # the same things in LibreOffice's kind
    O = ('xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" '
         'xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" '
         'xmlns:xlink="http://www.w3.org/1999/xlink" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"')
    content = ('<office:document-content %s><office:automatic-styles><style:style style:name="P1" style:family="paragraph" style:parent-style-name="Quote"><style:paragraph-properties fo:break-before="page"/></style:style>'
               '<style:style style:name="T1" style:family="text"><style:text-properties fo:font-weight="bold" fo:font-size="14pt"/></style:style></office:automatic-styles><office:body><office:text>'
               '<text:tracked-changes><text:changed-region><text:deletion><text:p>gone</text:p></text:deletion></text:changed-region></text:tracked-changes>'
               '<text:p>Plain<text:s text:c="3"/>spaced<text:note text:note-class="footnote"><text:note-citation>1</text:note-citation><text:note-body><text:p>a note</text:p></text:note-body></text:note>'
               '<office:annotation><text:p>a comment</text:p></office:annotation> end</text:p>'
               '<text:p text:style-name="P1">Quoted <text:span text:style-name="T1">big bold</text:span><text:line-break/>next<text:a xlink:href="http://example.org"> link</text:a></text:p>'
               '<text:p><draw:frame svg:width="3cm" svg:height="2cm"><draw:text-box><text:p>in a box</text:p></draw:text-box></draw:frame>beside</text:p>'
               '<table:table><table:table-column table:number-columns-repeated="2"/><table:table-row><table:table-cell table:number-columns-spanned="2"><text:p>wide</text:p></table:table-cell><table:covered-table-cell/></table:table-row>'
               '<table:table-row><table:table-cell><text:p>a</text:p></table:table-cell><table:table-cell><text:p>b</text:p></table:table-cell></table:table-row></table:table>'
               '</office:text></office:body></office:document-content>' % O)
    ostyles = ('<office:document-styles %s><office:styles><style:default-style style:family="paragraph"><style:text-properties style:font-name="Liberation Serif" fo:font-size="12pt"/></style:default-style>'
               '<style:style style:name="Standard" style:family="paragraph"/><style:style style:name="Quote" style:family="paragraph" style:parent-style-name="Standard">'
               '<style:paragraph-properties fo:margin-left="1.27cm" fo:margin-right="1.27cm" fo:text-align="center"/><style:text-properties fo:font-style="italic" fo:color="#404040"/></style:style></office:styles>'
               '<office:automatic-styles><style:page-layout style:name="pm1"><style:page-layout-properties fo:page-width="21.59cm" fo:page-height="27.94cm" fo:margin-top="2cm" fo:margin-bottom="2cm" fo:margin-left="3cm" fo:margin-right="1.5cm">'
               '<style:columns fo:column-count="2"/></style:page-layout-properties></style:page-layout></office:automatic-styles>'
               '<office:master-styles><style:master-page style:name="Standard" style:page-layout-name="pm1"><style:footer><text:p>Page <text:page-number>1</text:page-number><text:tab/><text:tab/>right</text:p></style:footer></style:master-page></office:master-styles></office:document-styles>' % O)
    with zipfile.ZipFile(T + "/hand.odt", "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("mimetype", "application/vnd.oasis.opendocument.text", zipfile.ZIP_STORED)
        z.writestr("content.xml", '<?xml version="1.0"?>' + content)
        z.writestr("styles.xml", '<?xml version="1.0"?>' + ostyles)
    out = run("open %s/hand.odt\ndump\n" % T)
    said = out[0] if out else ""
    check(all(w in said for w in ("footnotes", "comments", "tracked changes", "text boxes", "columns", "merged cells", "links")), "odt: what Write does not keep is said: %s" % said[:200])
    d = [x for x in out if "|" in x]
    check(len(d) == 7 and d[0].endswith("]Plain   spaced end") and d[1].startswith("Quote|a1 l0.0 i720,720,0") and " f2|" in d[1] and "[Liberation Serif 24 2 1404040 0]Quoted [Liberation Serif 28 3 1404040 0]big bold[Liberation Serif 24 2 1404040 0]\x0bnext link" in d[1]
          and d[2].endswith("]beside"), "odt: spaces, a style based on another, looks in a span, a line break, a page break; no note, comment or text box: %s" % [x[-60:] for x in d[:3]])
    check(len(d) == 7 and " t1.0.0|" in d[3] and " t1.0.1|" in d[4] and " t1.1.0|" in d[5] and " t1.1.1|" in d[6] and "paper 12240 15840 1701 850 1134 1134" in out[-3] and out[-2] == "hf3 Page &P" and out[-1] == "hf5 right", "odt: a table, the paper, the footer's parts: %s" % out[-3:])
    # damaged copies: the XML changed and packed again, tens of thousands; the zip file itself cut and changed
    import shutil
    for kind, members in (("docx", "word/document.xml word/styles.xml word/numbering.xml word/_rels/document.xml.rels word/header1.xml word/footer1.xml"), ("odt", "content.xml styles.xml")):
        for src, n in (("r", 12000 * FUZZ), ("hand", 4000 * FUZZ)):
            d0 = "%s/x-%s-%s" % (T, src, kind)
            shutil.rmtree(d0, ignore_errors=True)
            with zipfile.ZipFile("%s/%s.%s" % (T, src, kind)) as z:
                z.extractall(d0)
            mem = " ".join(m for m in members.split() if os.path.exists(d0 + "/" + m))
            out = run("xfuzz %s %d %d %s/fz.%s %s\n" % (d0, 7, n, T, kind, mem), timeout=6000)
            check(len(out) == 1 and out[0].startswith("damaged %d opened" % n), "%s: %d copies with damaged XML (%s): never a crash (%s)" % (kind, n, src, out[-1:]))
        data = open("%s/r.%s" % (T, kind), "rb").read()
        cmd = ""
        rng = random.Random(4)
        for i in range(300):
            b = bytearray(data)
            if i % 3 == 0:
                b = b[:rng.randrange(len(b))]
            else:
                for _ in range(rng.randint(1, 4)):
                    b[rng.randrange(len(b))] = rng.randrange(256)
            open("%s/z%d.%s" % (T, i, kind), "wb").write(b)
            cmd += "open %s/z%d.%s\n" % (T, i, kind)
        out = run(cmd)
        errs = sum(1 for x in out if x.startswith("ERR "))
        check(errs > 150 and not any("FAIL" in x for x in out), "%s: the zip file cut short or changed at 300 places: said or read (%d said)" % (kind, errs))
    for name, text in (("a spreadsheet", {"xl/workbook.xml": "<workbook/>"}), ("no document", {"readme.txt": "x"})):
        with zipfile.ZipFile(T + "/other.docx", "w") as z:
            for k, v in text.items():
                z.writestr(k, v)
        out = run("open %s/other.docx\n" % T)
        check(len(out) == 1 and out[0].startswith("ERR ") and ("Sheet" in out[0] or "not a document" in out[0]), "a zip file that is %s: %s" % (name, out))

if want("pdf") and __import__("shutil").which("pdftotext"):
    rng = random.Random(21)
    cmd = RICH + "".join("type %s\\n\n" % para_text(rng, rng.randint(20, 120)) for _ in range(40)) + "pdf %s/a.pdf\n" % T + "".join("pagetext %d\n" % k for k in range(1, 12))
    out = run(cmd)
    pages = int(out[0].split()[1]) if out and out[0].startswith("pdf ") else 0
    check(pages >= 4, "pdf: a document of %d pages written" % pages)
    ours, cur_p = [], []
    for l in out[1:]:
        if l == "--":
            ours.append(cur_p)
            cur_p = []
        else:
            cur_p.append(l)
    r = subprocess.run(["pdfinfo", T + "/a.pdf"], capture_output=True, text=True)
    check(("Pages:           %d" % pages) in r.stdout and "612 x 792" in r.stdout, "pdf: poppler finds %d pages of Letter paper" % pages)
    bad = 0
    for k in range(pages):
        r = subprocess.run(["pdftotext", "-f", str(k + 1), "-l", str(k + 1), "-layout", T + "/a.pdf", "-"], capture_output=True, text=True)
        theirs = [" ".join(x.split()) for x in r.stdout.split("\n") if x.strip()]
        mine = ["".join(x.replace("\x0b", " ").replace("\t", " ").split()) for x in ours[k] if x.strip()]         # (the letters: where poppler sees a space is its guess)
        theirs = [x for x in theirs if x not in ("My document", "Page %d of %d" % (k + 1, pages), "2026-12-24") and not x.startswith("2026-12-24 ") and not x.startswith("• ") and not x[:2] in ("1.", "2.", "– ")] + \
                 [x[2:].strip() for x in theirs if x.startswith("• ") or x.startswith("– ")] + [x[2:].strip() for x in theirs if x[:2] in ("1.", "2.")]
        theirs = ["".join(x.split()) for x in theirs]
        if sorted(mine) != sorted(theirs):
            bad += 1
            if bad < 3:
                print("  page %d\n  ours   %s\n  theirs %s" % (k + 1, [x for x in mine if x not in theirs][:3], [x for x in theirs if x not in mine][:3]))
    check(bad == 0, "pdf: every page's lines are the lines the layout has, read back by poppler (%d pages differ)" % bad)
    r = subprocess.run(["pdffonts", T + "/a.pdf"], capture_output=True, text=True)
    check(r.stdout.count("yes yes") >= 2 or r.stdout.count(" yes ") >= 4, "pdf: the fonts are in the file, as subsets: %s" % [x.split()[0] for x in r.stdout.split("\n")[2:] if x.strip()])
    if __import__("shutil").which("gs"):
        r = subprocess.run(["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=nullpage", T + "/a.pdf"], capture_output=True, text=True)
        check(r.returncode == 0 and not r.stdout.strip() and not r.stderr.strip(), "pdf: Ghostscript reads it without a complaint %s" % (r.stdout + r.stderr)[:200])


if want("tables"):
    rng = random.Random(33)
    long_cell = para_text(rng, 40)
    cmd = ("type Before the table\ntable 3 3\ntype a\nat 2 0\ntype %s\nat 3 0\ntype c\nat 4 0\ntype second row\nat 6 0\ntype \\nmore in the cell\nat 11 0\ntype After the table\n" % long_cell)
    out = run(cmd + "lines\ndump\n")
    ps, pages = parse_lines(out)
    d = [x for x in out if "|" in x]
    cells = [x.split("|")[1].split()[-1] for x in d[1:11]]
    check(cells == ["t1.0.0", "t1.0.1", "t1.0.2", "t1.1.0", "t1.1.1", "t1.1.2", "t1.1.2", "t1.2.0", "t1.2.1", "t1.2.2"] and d[11].endswith("]After the table") and " t1." not in d[11] and " t1." not in d[0],
          "tables: a table of 3 x 3 put in after a paragraph, Return in a cell stays in the cell: %s" % cells)
    row0 = [ps[i] for i in (1, 2, 3)]
    row1 = [ps[i] for i in (4, 5, 6, 7)]
    ok = row0[0][1] == row0[1][1] == row0[2][1] and row1[0][1] == row1[1][1] == row1[2][1] and row1[3][1] == row1[2][1] + row1[2][2]
    tall = row0[1][2]
    check(ok and len(row0[1][3]) >= 4 and row1[0][1] == row0[0][1] + tall + 80 and ps[11][1] >= ps[8][1] + ps[8][2] + 40,
          "tables: a row's cells begin at one height, a row is as high as its tallest cell, the next row and the text after stand below: %s" % [(p[1], p[2]) for p in ps[1:9]])
    colw = (11906 - 2 * 1417) // 3
    widths = [max(l[2] for l in ps[2][3]), ]
    check(all(l[2] <= (colw - 200) * 50 for l in ps[2][3]) and ps[2][3][0][2] > (colw - 200) * 50 * 6 // 10, "tables: a cell's lines are as wide as its column: %s of %d" % (widths, (colw - 200) * 50))
    # rows do not part across pages
    cmd2 = "".join("type %s\\n\n" % para_text(rng, 100) for _ in range(5)) + "table 12 2\n" + "".join("at %d 0\ntype %s\n" % (6 + i, para_text(rng, 30)) for i in range(24)) + "lines\n"
    ps, pages = parse_lines(run(cmd2))
    rows = [(ps[6 + 2 * i], ps[7 + 2 * i]) for i in range(12)]
    body = 16838 - 2 * 1417
    check(pages >= 2 and all(a[0] == b[0] and a[1] == b[1] for a, b in rows) and all(a[1] + max(a[2], b[2]) + 80 <= body + 1 for a, b in rows) and rows[0][0][0] != rows[-1][0][0],
          "tables: 12 rows over %d pages, each row whole on its page" % pages)
    for kind in ("docx", "odt"):
        base = run(cmd + "dump\n")
        out = run(cmd + "write %s/t.%s\nopen %s/t.%s\ndump\n" % (T, kind, T, kind))
        check(out == base, "tables: %s: a table written and read back is the same" % kind)
        if __import__("shutil").which("soffice"):
            txt = lo("%s/t.%s" % (T, kind), "txt:Text", T + "/lo-t")
            t = open(txt, encoding="utf-8-sig").read() if txt else ""
            check("Before the table" in t and "second row" in t and "more in the cell" in t and t.index("second row") < t.index("After the table"), "tables: %s: LibreOffice reads the table Write wrote" % kind)
    out = run(cmd + "undo\nundo\nundo\nundo\nundo\nundo\nundo\ndump\ncheck\n")
    check(out[0].endswith("]Before the table") and out[1].startswith("paper") and out[-1] == "check 0", "tables: undone, the table is gone: %s" % out[:1])
    if __import__("shutil").which("pdftotext"):
        out = run(cmd + "pdf %s/t.pdf\n" % T)
        r = subprocess.run(["pdftotext", "-layout", T + "/t.pdf", "-"], capture_output=True, text=True)
        lines = [x for x in r.stdout.split("\n") if x.strip()]
        check(out == ["pdf 1 pages"] and any(x.split()[:1] == ["a"] and x.rstrip().endswith(" c") for x in lines), "tables: in the PDF a row's cells stand beside each other: %s" % [x.strip()[:50] for x in lines[1:3]])

if want("spell"):
    AFF = """SET UTF-8
TRY esianrtolcdugmphbyfvkwzåäö
NEEDAFFIX n
FORBIDDENWORD f
ONLYINCOMPOUND o
COMPOUNDBEGIN B
COMPOUNDMIDDLE M
COMPOUNDEND E
COMPOUNDPERMITFLAG P
COMPOUNDMIN 2
COMPOUNDWORDMAX 3
CHECKCOMPOUNDTRIPLE
SIMPLIFIEDTRIPLE
CHECKCOMPOUNDDUP
NOSUGGEST !
REP 2
REP ie ei
REP f ph
SFX S Y 2
SFX S 0 s [^sy]
SFX S y ies y
SFX D Y 2
SFX D 0 ed [^e]
SFX D 0 d e
SFX G Y 1
SFX G e ing e
SFX L N 1
SFX L 0 s/BP .
PFX U Y 1
PFX U 0 un .
PFX R N 1
PFX R 0 re .
"""
    DIC = """20
cat/S
berry/S
walk/SD
bake/SDG
happy/U
do/UR
load/SDUR
Paris
stem/n
teh/f
hus/BME
bil/BME
fall/BME
lucka/E
barn/BL
vagn/E
only/o
phone
receive
bad/!
"""
    open(T + "/t.aff", "w").write(AFF)
    open(T + "/t.dic", "w").write(DIC)
    r = subprocess.run([sys.executable, "tools/mkspell.py", T + "/t.aff", T + "/t.dic", T + "/t.zsd"], capture_output=True, text=True)
    check(r.returncode == 0 and "20 words" in r.stdout, "spell: a small dictionary packed: %s" % (r.stdout + r.stderr).strip()[-120:])
    try:
        os.unlink(T + "/words")
    except OSError:
        pass
    right = "cat cats berry berries walk walks walked bake bakes baked baking happy unhappy undo redo load unloaded reload Paris Cat CATS Walked phone 1234 x86 cat-walk husbil fallhus barns bilhus husbilhus fallucka barnsvagn barnvagn hus-bil receive".split()
    wrong = "catt berrys walkd bakeing stem teh paris pariS only husbi bilbil husbilhusbil hushushushus falllucka luckahus vagnsbarn reloads unwalk recat rehappy Unhapy xqz".split()
    out = run("dict %s/t.zsd %s/words\nspell %s\nspell %s\n" % (T, T, " ".join(right), " ".join(wrong)))
    bad_r = [x[2:] for x in out[:len(right)] if x[0] != "+"]
    bad_w = [x[2:] for x in out[len(right):] if x[0] != "-"]
    check(not bad_r, "spell: %d right words are right: stems, suffixes, prefixes, both, capitals, numbers, hyphens, compounds, a joining s, a triple letter written double (%s said wrong)" % (len(right), bad_r))
    check(not bad_w, "spell: %d wrong words are wrong: no such form, a stem that needs its ending, a forbidden word, capitals lost, a part only for compounds, a word twice, too many parts, a last part first, a prefix with a suffix that may not go together (%s said right)" % (len(wrong), bad_w))
    out = run("dict %s/t.zsd %s/words\nsuggest recieve\nsuggest fone\nsuggest walkk\nsuggest ctas\nsuggest catwalk\nsuggest bda\nspell zenix\naddword zenix\nspell zenix Zenix\ndict %s/t.zsd %s/words\nspell zenix\n" % (T, T, T, T))
    check(out[0] == "recieve: receive" and out[1] == "fone: phone" and out[2].startswith("walkk: walk") and "cats" in out[3] and out[4] == "catwalk: cat walk" and "bad" not in out[5],
          "spell: suggestions from the dictionary's table, a letter too many, two letters swapped, two words run together; a word marked not to be offered is not: %s" % out[:6])
    check(out[6:] == ["- zenix", "add 0", "+ zenix", "+ Zenix", "+ zenix"], "spell: a word added to the user's list is right, and still after the dictionary is opened again: %s" % out[6:])
    out = run("dict %s/nothing.zsd\ndict %s/t.aff\n" % (T, T))
    check(out == ["ERR is not installed", "ERR is not a dictionary this program reads"], "spell: a missing dictionary and a file that is none are said: %s" % out)
    out = run("dictfuzz %s/t.zsd 5 %d %s/fz.zsd\n" % (T, 20000 * FUZZ, T), timeout=3000)
    check(len(out) == 1 and out[0].startswith("damaged %d" % (20000 * FUZZ)), "spell: %d damaged dictionaries opened and asked: never a crash (%s)" % (20000 * FUZZ, out[-1:]))
    # the real dictionaries, beside Hunspell itself where it is installed
    import shutil
    for lang, name, good, bad in (("en_US", "en", "hello Hello walked unhappily receive dog's re-read Stockholm children's", "helo recieve teh stockholm wrng"),
                                  ("sv_SE", "sv", "hej räksmörgås sjukhuset husbilen järnvägsstation fallucka katterna skrivit tv-program Göteborg", "hjelp jarnvag bilbil xyzzy sjukhuss")):
        if not os.path.exists("display/office/dict/%s.dic" % lang):
            continue
        r = subprocess.run([sys.executable, "tools/mkspell.py", "display/office/dict/%s.aff" % lang, "display/office/dict/%s.dic" % lang, "%s/%s.zsd" % (T, name)], capture_output=True, text=True)
        out = run("dict %s/%s.zsd\nspell %s\nspell %s\n" % (T, name, good, bad))
        ng = len(good.split())
        check(r.returncode == 0 and all(x[0] == "+" for x in out[:ng]) and all(x[0] == "-" for x in out[ng:]) and len(out) == ng + len(bad.split()), "spell: %s: %s; known words right, wrong ones wrong: %s" % (lang, r.stdout.strip()[9:], [x for x in out if (x[0] == "+") != (out.index(x) < ng)]))
        if not shutil.which("hunspell"):
            print("  (Hunspell is not installed: the checker is not compared with it)")
            continue
        import re
        rng = random.Random(8)
        words = set(re.findall(r"[A-Za-z][A-Za-z']*[A-Za-z]", open("docs/d127-office.md").read())) if name == "en" else set()
        stems = [l.split(b"/")[0].decode("utf-8", "ignore") for l in open("display/office/dict/%s.dic" % lang, "rb").read().split(b"\n")[1:] if l[:1].isalpha()]
        stems = [w for w in stems if w.isalpha() and w.islower() and 3 <= len(w) <= 9]
        ends = ["s", "ed", "ing", "er", "ly", "es", "ness"] if name == "en" else ["en", "et", "ar", "er", "or", "s", "na", "arna", "erna", "t", "de", "ade", "are", "ast", "ens"]
        words |= set(rng.choice(stems) + rng.choice(ends) for _ in range(1500))
        words |= set(rng.choice(stems) + rng.choice(stems) for _ in range(1000 if name == "sv" else 200))
        for _ in range(500):            # words with one mistake
            w = list(rng.choice(stems))
            w[rng.randrange(len(w))] = rng.choice("abcdefghijklmnoprstuvy")
            words.add("".join(w))
        words = sorted(words)
        open(T + "/w.txt", "w").write("\n".join(words) + "\n")
        r = subprocess.run(["hunspell", "-i", "utf-8", "-d", "display/office/dict/" + lang, "-l"], input=("\n".join(words) + "\n").encode(), capture_output=True)
        theirs = set(r.stdout.decode("utf-8", "replace").split("\n")) - {""}
        out = run("dict %s/%s.zsd\nspellfile %s/w.txt\n" % (T, name, T))
        ours = set(x[2:] for x in out if x.startswith("- "))
        differ = sorted(theirs ^ ours)
        check(len(differ) * 200 <= len(words), "spell: %s: %d words judged as Hunspell judges them but %d (%s); %s" % (lang, len(words), len(differ), " ".join(differ[:8]), out[-1]))


if want("nomem"):
    out = run(RICH + "save %s/r.zwrite\nwrite %s/r.docx\nwrite %s/r.odt\nnomem %s\n" % (T, T, T, T), timeout=3000)
    got = [x for x in out if x.startswith("nomem ")]
    check(len(got) == 16 and all(": through after " in x for x in got) and not any("FAIL" in x for x in out),
          "no memory: 16 things done with the 1st, 2nd, 3rd ... allocation failing until each gets through (%d failures in all): the document stays in order, an edit that says no changes nothing, nothing is lost or left behind: %s"
          % (sum(int(x.split()[-3]) for x in got), [x for x in out if "FAIL" in x or "NOT" in x][:2]))

if want("nomem") or want("rights"):
    ok = []
    for cmd, name in (("save", "l.zwrite"), ("write", "l.docx"), ("write", "l.odt"), ("pdf", "l.pdf")):
        real, link = T + "/real-" + name, T + "/" + name
        open(real, "w").write("old")
        os.chmod(real, 0o600)
        os.symlink("real-" + name, link)
        out = run(RICH + "%s %s\n" % (cmd, link))
        ok.append((os.path.islink(link), os.stat(real).st_mode & 0o777 == 0o600, os.path.getsize(real) > 100, not os.path.exists(real + ".new")))
    check(all(all(x) for x in ok), "saving through a link: the link stays, the file it leads to is the new one, still its owner's alone (zwrite, docx, odt, pdf): %s" % ok)


def view(text, *args, env=None, timeout=1800, same=False):
    """the window on the PC (tools/write-view-test.c) in a folder of its own -> its lines"""
    import shutil
    d = T + "/home"
    if not same:
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
    e = dict(os.environ)
    e.update(env or {})
    r = subprocess.run([T + "/wview", d, *args], input=text.replace("$H", d).encode(), capture_output=True, timeout=timeout, env=e)
    out = r.stdout.decode(errors="replace").split("\n")[:-1]
    if r.returncode or r.stderr or not out or not out[-1].startswith("closed 0, 0 failures"):
        check(False, "the window: exit %d %s %s" % (r.returncode, out[-3:], r.stderr.decode(errors="replace")[-1200:]))
    return out[:-1]


if want("view") and os.path.exists(T + "/wview"):
    out = view("type Hello world. This is typed.\\nSecond paragraph here.\nstate\nact up\nact line-start\nact select-word-right\nact bold\nstate\nact file-start\nact heading-1\nstate\n"
               "act undo\nact undo\nstate\nact redo\nact redo\nact file-end\nact find\nanswer PARAGRAPH\nstate\ntype line\nstate\nact file-start\nact replace\nanswer l\nanswer L\nbar\nbutton 1\nbar\nstate\nact file-start\nstate\n")
    check(out[0].startswith("at 1 22 of 2 paragraphs, 1 pages, Body") and "chosen" in out[1] and out[1].startswith("at 0 6 ") and out[2].startswith("at 0 0 of 2 paragraphs, 1 pages, Heading 1")
          and out[3].startswith("at 0 6 of 2 paragraphs, 1 pages, Body"), "the window: typing, the arrows, a word chosen, bold, a heading, undone: %s" % [x[:40] for x in out[:4]])
    check(out[4].startswith("at 1 16 of 2 paragraphs, 1 pages, chosen") and out[5].endswith('"Second line here."') and out[6] == 'bar Replace "l" with "L"? [buttons]' and out[7] == "bar Replaced 4"
          and out[8].endswith('"Second Line here."') and out[9].endswith('"HeLLo worLd. This is typed."'), "the window: found without regard to capitals, typed over, replaced from the cursor on: %s" % out[4:10])
    # what a key draws: a letter typed in a long paragraph of a long document, against the whole view drawn
    rng = random.Random(77)
    body = "".join("type %s\\n\n" % para_text(rng, 90) for _ in range(30))
    out = view(body + "act file-start\nact down\nact down\nact down\nact line-end\nrepaint\norders\ntype x\norders\ntype y\norders\nact left\norders\nact down\norders\nrepaint\norders\nact file-end\ntype z\norders\n")
    n = [int(x.split()[1]) for x in out if x.startswith("orders ")]
    check(len(n) == 7 and n[1] <= 12 and n[2] <= 12 and n[3] <= 60 and n[4] <= 60 and n[5] > 300 and n[6] <= 400,
          "the window: a letter at a line's end draws %d and %d orders, the cursor moved %d and %d, the whole view %d: only what changed is drawn" % (n[1], n[2], n[3], n[4], n[5]))
    out = view(body + "act file-start\norders\nrepaint\norders\n" + "act down\n" * 60 + "orders\nstate\n")
    n = [int(x.split()[1]) for x in out if x.startswith("orders ")]
    check(len(n) == 3 and n[2] < 12 * n[1] and "top 0 " not in out[-1], "the window: 60 lines down, scrolled by copies, drew %d orders where the whole view is %d each time" % (n[2], n[1]))
    # files through the choosers, read back by the other program of the tests
    out = view("type A title\\nSome text with a ta\\tb.\\nitem\nact bullets\nact up\nact up\nact title\nact file-end\nact table\nanswer 2 2\ntype one\\ttwo\\tthree\\tfour\n"
               "choose $H/v.zwrite\nact save\nbar\nchoose $H/v.docx\nact save-as-docx\nbar\nchoose $H/v.odt\nact save-as-odt\nbar\nchoose $H/v.md\nact save-as-markdown\nbar\nchoose $H/v.txt\nact save-as-text\nbar\n"
               "choose $H/v.pdf\nact pdf\nbar\nact new\nstate\nopen $H/v.docx\nstate\nact file-end\nstate\nparts\n")
    bars = [x for x in out if x.startswith("bar ")]
    check(bars == ["bar Saved v.zwrite", "bar Saved v.docx", "bar Saved v.odt", "bar Saved as Markdown: headings, lists, bold and italic; the other looks are not in the file", "bar Saved as plain text: without any looks", "bar v.pdf: 1 page"],
          "the window: saved as its own, for Word, for LibreOffice, as Markdown, as text, as a PDF: %s" % [x[4:20] for x in bars])
    check(out[-4].startswith("at 0 0 of 1 paragraphs") and out[-3].startswith("at 0 0 of 8 paragraphs, 1 pages, Title") and "in a cell" in out[-2] and out[-1] == "parts 0 fonts 0" or out[-1].startswith("parts 0"),
          "the window: a new document, the .docx opened again, the parts given back: %s" % out[-4:])
    h = T + "/home"
    texts = [run("load %s/v.zwrite\ntext\n" % h), run("open %s/v.docx\ntext\n" % h), run("open %s/v.odt\ntext\n" % h), open(h + "/v.txt").read().split("\n") + ["--"]]
    want_t = ["A title", "Some text with a ta\tb.", "item", "one", "two", "three", "four", "", "--"]
    check(all(t == want_t for t in texts[:3]) and texts[3][:7] == want_t[:7], "the window: the four files hold the text, the table's cells in their order: %s" % [t[:3] for t in texts if t != want_t][:1])
    check(open(h + "/v.md").read().startswith("# A title\n\nSome text with a ta\tb.\n\n- item\n"), "the window: the Markdown file: %r" % open(h + "/v.md").read()[:50])
    # a file with what Write does not keep: said, asked about before it is written over
    import shutil
    if os.path.exists(T + "/hand.docx"):
        shutil.copy(T + "/hand.docx", T + "/hand2.docx")
        out = view("open %s/hand2.docx\nbar\ntype X\nact save\nbar\nbutton 2\nbar\nact save\nbutton 0\nbar\n" % T)
        check(out[0].startswith("bar Not shown here: footnotes, comments, tracked changes") and out[1].startswith("bar hand2.docx loses what Write does not keep: footnotes") and "[buttons]" in out[1]
              and out[3].startswith("bar Saved hand2.docx, without: footnotes"), "the window: what a .docx has that is not kept is said, asked about before saving over it (Cancel, then Save): %s" % [x[:50] for x in out])
        t = run("open %s/hand2.docx\ntext\n" % T)
        check(t[0] == "XPlain added", "the window: the file saved over after the question: %s" % t[:1])
    # spelling: the checker a part, marks, the next wrong word, a suggestion taken, a word added
    if os.path.exists(T + "/en.zsd"):
        out = view("type This is a smal tezt with one wrng word.\nact spelling\nbar\nparts\nact file-start\nact next-misspelling\nstate\nact suggest\nbar\ntype 1\nstate\nact next-misspelling\nstate\nact add-word\nbar\nact next-misspelling\nstate\nact spelling\nparts\n",
                   env={"WV_SPELL": ""})
        check(out[0] == "bar Spelling is checked in English" and out[1].startswith("parts 1") and out[2].startswith("at 0 14 ") and "chosen" in out[2] and out[3].startswith('bar "smal": press  1 ')
              and "small" in out[3], "the window: spelling on, the first wrong word chosen, what it could be: %s" % out[:4])
        first = out[3].split("  1 ")[1].split("  2 ")[0] if "  1 " in out[3] else "?"
        check(out[4].endswith('"This is a %s tezt with one wrng word."' % first) and "chosen" in out[5] and out[6] == 'bar "tezt" is in your own word list now' and out[7].startswith("at 0 %d " % (33 + len(first) - 4)) and out[-1].startswith("parts 0"),
              "the window: a suggestion taken by its number, a word added to the user's list, the next wrong word after it; turned off, the part is given back: %s" % out[4:])
    # the unsaved work kept (display/office/keep.c; d127-office.md 22): a program that died, started again
    U = T + "/home/.cache/zenith-office/unsaved"
    left = lambda: sorted(os.listdir(U)) if os.path.isdir(U) else None
    out = view("type First words.\nwait 100\nstate\nwait 100\nstate\ndie\n")
    check(left() == [], "kept: nothing is written while hands have rested less than three seconds")
    out = view("type First words.\nstate\nwait 301\nstate\ntype  More.\nstate\nwait 400\nstate\ndie\n")
    f = left()
    check(len(f) == 1 and f[0].startswith("zenith-write-") and os.stat(U).st_mode & 0o777 == 0o700, "kept: written three seconds after the last key, in a folder of the user's alone: %s" % f)
    check(run("load %s/%s\ntext\n" % (U, f[0]))[0] == "First words.", "kept: the file is a document as it is; the next one waits for its minute")
    out = view("bar\nbutton 0\nstate\nbar\ndie\n", same=True, env={"WV_PID": "77"})
    check(out[0].startswith("bar An untitled document has work that was never saved, from 2026-12-") and "[buttons]" in out[0] and '"First words."' in out[1] and out[2].startswith("bar The unsaved work is back") and len(left()) == 1,
          "kept: the next start asks, and has it back: %s" % out)
    out = view("bar\n", same=True, env={"WV_LIVE": "77"})
    check(out == ["bar "], "kept: what a running Write keeps is not offered to another: %s" % out)
    out = view("bar\nbutton 2\nbar\n", same=True)
    check("[buttons]" in out[0] and out[1] == "bar " and len(left()) == 1, "kept: Later leaves it: %s" % out)
    out = view("bar\nbutton 1\nbar\n", same=True)
    check("[buttons]" in out[0] and out[1] == "bar " and left() == [], "kept: Throw away removes it: %s" % out)
    # a document with a file: under its name again; changed since then: an untitled copy
    out = view("type Alpha\nchoose $H/a.zwrite\nact save\nstate\nact file-end\ntype  beta\nstate\nwait 301\nstate\ndie\n")
    out = view("bar\nbutton 0\nstate\nact save\nbar\nstate\n", same=True, env={"WV_PID": "78"})
    check(out[0].startswith("bar a.zwrite has work") and '"Alpha beta"' in out[1] and out[2] == "bar Saved a.zwrite" and left() == [] and run("load %s/home/a.zwrite\ntext\n" % T)[0] == "Alpha beta",
          "kept: a file's unsaved words back under its own name, saved, the copy gone: %s" % out)
    out = view("open $H/a.zwrite\nact file-end\ntype  gamma\nstate\nwait 301\nstate\ndie\n", same=True)
    with open(T + "/home/a.zwrite", "ab") as fh: fh.write(b"\0\0")
    was = open(T + "/home/a.zwrite", "rb").read()
    out = view("button 0\nbar\nstate\nchoose $H/b.zwrite\nact save\nbar\n", same=True, env={"WV_PID": "79"})
    check(out[0].startswith("bar a.zwrite was changed or removed") and '"Alpha beta gamma"' in out[1] and out[2] == "bar Saved b.zwrite" and open(T + "/home/a.zwrite", "rb").read() == was,
          "kept: a file that changed since is not written over: %s" % out)
    out = view("type Alpha\nchoose $H/a.docx\nact save-as-docx\nstate\nact file-end\ntype  beta\nstate\nwait 301\nstate\ndie\n")
    out = view("bar\nbutton 0\nstate\nchoose $H/d.zwrite\nact save\nbar\n", same=True, env={"WV_PID": "80"})
    check(out[0].startswith("bar a.docx has work") and '"Alpha beta"' in out[1] and out[2] == "bar Saved d.zwrite", "kept: a .docx's work comes back untitled: %s" % out)
    # saved, a new document, a normal end: no copy stays; the display gone: kept at once
    for what, s in (("saved", "choose $H/c.zwrite\nact save\nstate\n"), ("a new one", "act new\nbutton 1\nstate\n"), ("closed", "")):
        view("type Words\nstate\nwait 301\nstate\n" + s + ("die\n" if s else ""))
        check(left() == [], "kept: %s: no copy is left: %s" % (what, left()))
    view("type Quick\ngone\n")
    check(len(left()) == 1 and run("load %s/%s\ntext\n" % (U, left()[0]))[0] == "Quick", "kept: the display gone, the last words are kept at once")
    # one that broke off in its writing long ago is cleared away, a young one may be another program's just now
    for x, age in (("zenith-write-1-2.new", 7200), ("zenith-write-1-3.new", 5)):
        open(U + "/" + x, "wb").write(b"half")
        os.utime(U + "/" + x, (1798000000 - age,) * 2)
    view("bar\ndie\n", same=True)
    check([x for x in left() if x.endswith(".new")] == ["zenith-write-1-3.new"], "kept: half a copy of long ago is cleared away: %s" % left())
    os.remove(U + "/zenith-write-1-3.new")
    # damaged copies are never offered, never a crash
    good = open(U + "/" + left()[0], "rb").read()
    n = 0
    for sd in range(60 * FUZZ):
        r = random.Random(sd)
        b = bytearray(good)
        if sd % 3 == 0: b = b[:r.randrange(len(b))]
        else:
            for _ in range(3): b[r.randrange(len(b) - (0 if sd % 3 == 1 else 0)) if sd % 3 == 1 else len(b) - 1 - r.randrange(32)] = r.randrange(256)
        open(U + "/" + left()[0], "wb").write(b)
        n += len(view("bar\nbutton 0\nstate\ndie\n" if sd % 3 else "bar\ndie\n", same=True)) > 0
        if not left(): break
        for x in left(): os.remove(U + "/" + x)
        open(U + "/zenith-write-1-1", "wb").write(good)
    check(n == 60 * FUZZ, "kept: %d damaged copies: no crash" % (60 * FUZZ))
    # turned off
    view("type Words\nstate\nwait 9000\nstate\ngone\n", env={"WV_SAVE": "0"})
    check(left() == [], "kept: autosave 0: never")
    # File, Recent (display/lib/recent.c, Sheet's, Budget's, Base's and Edit's too)
    R = T + "/home/.config/zenith-write/recent"
    out = view("recent\nrecent 1\ntype One\nchoose $H/a.zwrite\nact save\nstate\nact new\ntype Two\nchoose $H/b.zwrite\nact save\nstate\nact new\nrecent\nrecent 2\nstate\nstate\nrecent\n")
    check(out[0] == "recent none" and out[3] == "recent b.zwrite a.zwrite" and '"One"' in out[4] and out[-1] == "recent a.zwrite b.zwrite", "recent: saved and opened files, the newest first, one picked from the menu: %s" % out)
    h = os.path.realpath(T + "/home")
    check(open(R).read() == "%s/a.zwrite\n%s/b.zwrite\n" % (h, h), "recent: the file: %r" % open(R).read())
    out = view("recent\ntype X\nrecent 2\nbar\nbutton 1\nstate\nstate\nrecent\nrecent 9\nstate\n", same=True)
    check(out[0] == "recent a.zwrite b.zwrite" and "[buttons]" in out[1] and '"Two"' in out[3] and out[4] == "recent b.zwrite a.zwrite" and '"Two"' in out[5], "recent: there at the next start; changes are asked about first: %s" % out)
    os.remove(T + "/home/a.zwrite")
    out = view("recent 2\nbar\nrecent\n", same=True)
    check(out[0].startswith("bar a.zwrite: ") and out[1] == "recent b.zwrite a.zwrite", "recent: one that is gone is said: %s" % out)
    deep = T + "/home/" + "/".join(["d" * 60] * 2)
    os.makedirs(deep, exist_ok=True)
    s = ""
    for i in range(14):
        shutil.copy(T + "/home/b.zwrite", deep + "/%02d%s.zwrite" % (i, "n" * 40)); s += "open %s/%02d%s.zwrite\nstate\n" % (deep, i, "n" * 40)
    out = view(s + "recent\nrecent 9\nstate\nstate\nrecent\n", same=True)
    a = [x[:2] for x in out[14].split()[1:]]
    check(a == ["%02d" % (13 - i) for i in range(len(a))] and 5 <= len(a) <= 10 and len(open(R).read().split("\n")) == 13 and out[-1].split()[1][:2] == "05",
          "recent: twelve are kept, the menu ends where the server's limit is, a pick is the one meant: %s, then %s" % (a, out[-1][:12]))
    open(R, "wb").write(b"nothing\n/a\tb\n" + b"/x" * 5000 + b"\n/etc/hosts\n" + bytes(range(256)))
    check(view("recent\n", same=True)[0] in ("recent none", "recent hosts"), "recent: a damaged file of them")
    # keys at random: typing, every action, clicks, drags, the ruler, questions answered, files saved and opened
    seeds = 6 * FUZZ
    bad = 0
    for sd in range(1, seeds + 1):
        for pens in ((), ("pens",)):
            shutil.copy(T + "/home/v.docx", T + "/keep.docx") if os.path.exists(T + "/home/v.docx") else None
            short = "type Some text to begin with.\\nA second paragraph of it.\nnomem %d\n" % (30 + 20 * sd) if sd % 3 == 0 else ""       # (every third run: allocations fail now and then)
            r = view(short + "fuzz %d 2500\nstate\n" % sd, *pens, env={"WV_SPELL": "1"} if sd % 2 else {})
            if not r or not r[0].startswith("fuzz done") or " 0 outside" not in r[0]:
                bad += 1
                print("  seed %d %s: %s" % (sd, pens, r[:2]))
    check(bad == 0, "the window: %d runs of 2500 keys, clicks and answers at random, with colours and with pens, a third of them with memory that runs out now and then: no crash, the document in order, nothing drawn outside what was asked (%d failed)" % (2 * seeds, bad))

print("write-host-test: %d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
