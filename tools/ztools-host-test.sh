#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's small tools on the PC (DESIGN D71 9, docs/d71-zenith-tools.md): the calculator's numbers and expressions
# against Python's decimal and integers, the PNG writer's pictures read back by PIL, the Markdown layout's text; batch 2
# (D71 12): zdefl's streams inflated by Python's zlib, the archives (tar, tar.gz, gz, zip, LhA made here by Python's
# tarfile/zipfile/gzip and the PC's lha and 7z where present) listed and extracted, the writers' archives read by
# Python and unzip, hostile names refused, and every archive reader fuzzed (mutated copies); the PDF renderer on PDFs
# made here (pycairo's embedded TrueType, Ghostscript's object streams, hand-written ones: an xref table, an
# incremental update, a broken xref, an inline image, encryption) against poppler's pdftoppm and pdftotext where
# present, and fuzzed; D88's catalogue lines (Amiga Programs) read and sorted; all built with
# AddressSanitizer and UBSan. Needs PIL. ZT_FUZZ=N rounds a kind (default 150); ZT_LHA=PATH an lha that makes
# archives (LHa for UNIX; lhasa only reads): without one the LhA cases are skipped and said.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-ztools-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
SAN="-Wall -Wextra -Wno-format-truncation -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
export TZ=Europe/Stockholm           # (user/ztz.c: the archives' local dates, D128)
cc $SAN -DZHOST -Itools/host/ztools -Iuser/miniz -Iuser -Iports/ahiru/upstream/core -o "$T/zt" tools/ztools-host-test.c \
    display/ztools/calcnum.c display/lib/zdec.c display/lib/zdecfn.c display/ztools/pngw.c display/ztools/zdefl.c user/zcrc.c display/ztools/mdr.c display/ztools/arcz.c \
    user/ztz.c user/arcread.c user/arclha.c user/arclzx.c ports/ahiru/upstream/core/arc.c ports/ahiru/upstream/core/zip.c \
    user/miniz/miniz_tinfl.c display/ztools/pdfobj.c display/ztools/pdfdraw.c display/ztools/pdfrast.c display/ttf/ttf.c display/ztools/amicat.c \
    2>"$T/cc.log" ||
    { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
grep -v miniz "$T/cc.log" | grep -q warning && { echo "FAIL warnings:"; grep -v miniz "$T/cc.log"; exit 1; }
# audit 2026-12-24 (desktop-03, -04, section 6): the same file as 32-bit code without the sanitizers, its frames about
# the 68k's size, for the runs on the stack a Zenix program has ("zt32 -stack N ...": tools/ztools-host-test.c)
SRC32=$(sed -n '/^cc \$SAN/,/2>"\$T\/cc.log"/p' "$0" | tr -d '\\' | tr ' ' '\n' | grep '\.c$' | tr '\n' ' ')
if cc -m32 -Os -mpreferred-stack-boundary=2 -fno-strict-aliasing -w -Itools/host/ztools -Iuser/miniz -Iuser -Iports/ahiru/upstream/core \
    -o "$T/zt32" $SRC32 2>"$T/cc32.log"; then :; else rm -f "$T/zt32"; echo "SKIP the small-stack runs: no 32-bit build on this PC ($(head -1 "$T/cc32.log"))"; fi
export ASAN_OPTIONS=detect_leaks=1
python3 - "$T" <<'PYEOF' || exit 1
import os, random, subprocess, sys
from decimal import Decimal, getcontext, ROUND_HALF_UP
t = sys.argv[1]
fails = 0
def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += 0 if ok else 1
def run(lines):
    r = subprocess.run([t + "/zt", "calc"], input="\n".join(lines) + "\n", capture_output=True, text=True)
    if r.returncode or r.stderr: print(r.stderr); sys.exit(1)
    return r.stdout.split("\n")
def dec16(x):
    """Python's decimal shown as calcnum.c does: 16 significant digits, fixed from 1E-7 to below 1E16"""
    if x == 0: return "0"
    getcontext().prec = 60
    q = Decimal(x)
    e = q.adjusted()
    q = q.quantize(Decimal(1).scaleb(e - 15), rounding=ROUND_HALF_UP)
    if q.adjusted() != e: e = q.adjusted(); q = q.quantize(Decimal(1).scaleb(e - 15), rounding=ROUND_HALF_UP)
    sign = "-" if q < 0 else ""
    digits = str(abs(q).as_tuple().digits and int("".join(map(str, abs(q).as_tuple().digits)))).rstrip("0") or "0"
    if e >= 16 or e < -7:
        return sign + digits[0] + ("." + digits[1:] if len(digits) > 1 else "") + "E" + str(e)
    s = format(abs(q).normalize(), "f")
    if "." in s: s = s.rstrip("0").rstrip(".")
    return sign + s
# the standard mode: random sums, products and quotients of decimals against Python's decimal
random.seed(7)
exprs, want = [], []
def num():
    return random.choice(["%d" % random.randint(0, 99999), "%d.%0*d" % (random.randint(0, 9999), random.randint(1, 6), random.randint(0, 999999))])
for i in range(400):
    a, b, op = num(), num(), random.choice("+-*/")
    if op == "/" and Decimal(b) == 0: continue
    exprs.append("%s%s%s" % (a, op, b))
    getcontext().prec = 60
    x = {"+": Decimal(a) + Decimal(b), "-": Decimal(a) - Decimal(b), "*": Decimal(a) * Decimal(b),
         "/": Decimal(a) / Decimal(b) if Decimal(b) else 0}[op]
    want.append(dec16(x))
got = run(exprs)
bad = [(e, w, g) for e, w, g in zip(exprs, want, got) if w != g]
check(not bad, "calc: 400 random +, -, *, / of decimals equal Python's decimal at 16 digits %s" % (bad[:3] if bad else ""))
fixed = [("0.1+0.2", "0.3"), ("12*(3+4)-5/2", "81.5"), ("2^10", "1024"), ("2^3^2", "512"), ("-3^2", "-9"), ("10%", "0.1"),
         ("1/0", "error 2"), ("sqrt(2)", "1.414213562373095"), ("1e20*1e20", "1E40"), ("7 mod 3", "1"), ("-7 mod 3", "2"),
         ("(1+2", "3"), ("1+", "error 1"), ("1,5*2", "3"), ("2^0.5", "error 4"), ("9e9999*10", "error 3")]
got = run([e for e, _ in fixed])
for (e, w), g in zip(fixed, got):
    check(w == g, "calc: %s = %s (%s)" % (e, w, g))
prog = [("mode 1 8 1 16", None), ("FF", "-1 FF 11111111"), ("7F+1", "-128 80 10000000"), ("0xFF & 0x0F << 4", "-16 F0 11110000"),
        ("mode 1 32 0 16", None), ("1 rol 33", "524288 80000 10000000000000000000"), ("0-1", "4294967295 FFFFFFFF " + "1" * 32),
        ("mode 1 64 1 10", None), ("1<<63", "-9223372036854775808 8000000000000000 1" + "0" * 63), ("5/0", "error 2"),
        ("mode 1 16 1 2", None), ("1010 xor 1111", "5 5 101"), ("not 0", "-1 FFFF " + "1" * 16)]
got = run([e for e, _ in prog])
k = 0
for e, w in prog:
    if w is None: continue
    check(got[k] == w, "calc programmer: %s = %s (%s)" % (e, w, got[k]))
    k += 1
# the PNG writer
from PIL import Image
for w, h in ((1, 1), (17, 5), (800, 600)):
    p = os.path.join(t, "p.png")
    r = subprocess.run([t + "/zt", "png", str(w), str(h), p], capture_output=True, text=True)
    ok = r.returncode == 0
    if ok:
        im = Image.open(p).convert("RGB")
        ok = im.size == (w, h) and all(im.getpixel((x, y)) == (((x * 7 + y) & 255), ((y * 3) & 255), (((x ^ y) * 5) & 255))
                                      for y in range(0, h, max(1, h // 37)) for x in range(0, w, max(1, w // 41)))
    check(ok, "png: %dx%d written by pngw.c, read back by PIL, the same pixels (%s)" % (w, h, r.stderr.strip()[:200]))
# D71 12.1: rows in runs of 8 alike (zdefl_repeat, the sums carried over), each level; the zlib stream's own check
import struct, zlib as _z
for lv in (0, 1, 2):
    p = os.path.join(t, "q.png")
    r = subprocess.run([t + "/zt", "png", "800", "600", p, str(lv)], capture_output=True, text=True)
    ok = r.returncode == 0
    if ok:
        im = Image.open(p).convert("RGB")
        ok = all(im.getpixel((x, y)) == (((x * 7 + y // 8) & 255), (((y // 8) * 3) & 255), (((x ^ (y // 8)) * 5) & 255))
                 for y in range(0, 600, 7) for x in range(0, 800, 13))
        d = open(p, "rb").read(); i = 8; z = b""
        while i < len(d):
            n = struct.unpack(">I", d[i:i + 4])[0]
            if d[i + 4:i + 8] == b"IDAT": z += d[i + 8:i + 8 + n]
            i += 12 + n
        try:
            _z.decompress(z)
        except _z.error:
            ok = False
    check(ok, "png: 800x600 with rows repeated, level %d: the pixels and zlib's Adler-32 check (%s)" % (lv, r.stderr.strip()[:200]))
# the Markdown layout
md = os.path.join(t, "d.md")
sys.path.insert(0, "tools")
import importlib.util
spec = importlib.util.spec_from_file_location("zc", "tools/ztools-check.py")
zc = importlib.util.module_from_spec(spec); spec.loader.exec_module(zc)
open(md, "w").write(zc.README)
r = subprocess.run([t + "/zt", "md", md], capture_output=True, text=True)
o = r.stdout
check(r.returncode == 0 and not r.stderr, "md: laid out under the sanitizers")
check(o.split("\n")[0] == "height 570 pictures 1 links second.md https://example.com", "md: the links and the picture found (%s)" % o.split("\n")[0])
check("Test document |Some italic and bold text with code and a link to the |second and https://example.com . A" in o,
      "md: the heading, emphasis, code and links as text")
check("|int main(void) |{ |return 0;   /* a tab before it */ |} |" in o, "md: the code block's lines (a tab to the next stop)")
check("|Name Size Kind |alpha 1 text |beta gamma 22 picture" in o, "md: the table's cells")
check("1. first |2. second" in o and "an open task |a done task" in o, "md: numbered items and tasks")
check("matches 4 anchor 127" in o, "md: find (4 lines with beta) and the heading's anchor")
# hostile input: nothing past the end, nothing left over
junk = os.path.join(t, "j.md")
random.seed(3)
pieces = ["#", "*", "_", "`", "[", "](", ")", "|", "-", " ", "\n", "> ", "```", "1. ", "- [ ] ", "![", "<http", "~~", "\\", "\t", "a", "é"]
ok = True
for i in range(60):
    open(junk, "w").write("".join(random.choice(pieces) for _ in range(random.randint(1, 3000))))
    r = subprocess.run([t + "/zt", "md", junk], capture_output=True, text=True)
    if r.returncode != 0 or r.stderr: ok = False; print(r.stderr[:2000]); break
check(ok, "md: 60 random documents of Markdown's signs laid out under the sanitizers")
# ---- D71 12.1: zdefl ----
import zlib, shutil, tarfile, zipfile, gzip, io
random.seed(11)
inputs = {"empty": b"", "one": b"x", "zeros": bytes(1 << 20), "random": os.urandom(100000),
          "text": open("display/ztools/zdefl.c", "rb").read() * 6,
          "mixed": b"".join(random.choice([bytes(random.randint(1, 600)), os.urandom(random.randint(1, 300)),
                                            b"abcabcabd" * random.randint(1, 90)]) for _ in range(400))}
for lv in (0, 1, 2):
    bad = []
    for name, data in inputs.items():
        i, o = os.path.join(t, "zin"), os.path.join(t, "zout")
        open(i, "wb").write(data)
        r = subprocess.run([t + "/zt", "zdefl", str(lv), i, o], capture_output=True, text=True)
        try:
            ok = r.returncode == 0 and zlib.decompress(open(o, "rb").read(), -15) == data
        except zlib.error as e:
            ok = False
        if not ok: bad.append((name, r.stderr[:300]))
    check(not bad, "zdefl level %d: empty, 1 byte, 1 MB of zeros, random, text, mixed inflate to themselves %s" % (lv, bad[:2]))

# ---- D71 12.2: the archives ----
A = os.path.join(t, "arc"); shutil.rmtree(A, ignore_errors=True); os.makedirs(A)
src = os.path.join(A, "src")
LD = "sub/deeper/" + "a-folder-with-a-long-name-" * 3
os.makedirs(os.path.join(src, LD))
files = {"a.txt": b"hello\n", "empty": b"", "sub/n.txt": "".join("%d\n" % k for k in range(20000)).encode(),
         "sub/r.bin": os.urandom(150000), LD + "/" + "long-name-" * 6 + ".txt": b"a long path\n",
         "caf\u00e9.txt": b"accented\n"}
for n, d in files.items():
    open(os.path.join(src, n), "wb").write(d)
os.symlink("a.txt", os.path.join(src, "link"))
def zt(*a):
    r = subprocess.run([t + "/zt"] + list(a), capture_output=True, text=True, errors="replace", timeout=60)
    if r.stderr: print(r.stderr[:3000])
    return r
def same(dir_):
    for n, d in files.items():
        p = os.path.join(dir_, n)
        if not os.path.exists(p) or open(p, "rb").read() != d: return n
    return None
made = {}
def mk(name, fn):
    p = os.path.join(A, name)
    fn(p)
    made[name] = p
def mktar(p, mode, what, arc, **kw):
    with tarfile.open(p, mode, **kw) as tf: tf.add(what, arcname=arc)
mk("t.tar", lambda p: mktar(p, "w", src, ".", format=tarfile.GNU_FORMAT))
mk("u.tar", lambda p: mktar(p, "w", os.path.join(src, "sub"), "sub", format=tarfile.USTAR_FORMAT))
mk("x.tar", lambda p: mktar(p, "w", src, ".", format=tarfile.PAX_FORMAT))
mk("t.tar.gz", lambda p: mktar(p, "w:gz", src, "."))
def mkzip(p, how):
    with zipfile.ZipFile(p, "w", how) as z:
        for n, d in files.items(): z.writestr(n, d)
mk("d.zip", lambda p: mkzip(p, zipfile.ZIP_DEFLATED))
mk("s.zip", lambda p: mkzip(p, zipfile.ZIP_STORED))
mk("n.txt.gz", lambda p: open(p, "wb").write(gzip.compress(files["sub/n.txt"])))
def mkmulti(p):                 # one tar in three gzip members, as pigz and cat make them, padded with zeros
    b = io.BytesIO()
    with tarfile.open(fileobj=b, mode="w") as tf: tf.add(src, arcname=".")
    d = b.getvalue(); k = len(d) // 3 + 7
    open(p, "wb").write(b"".join(gzip.compress(d[i:i + k]) for i in range(0, len(d), k)) + bytes(512))
mk("m.tar.gz", mkmulti)
LHA = os.environ.get("ZT_LHA", "lha")       # (an lha that makes archives: LHa for UNIX; lhasa only reads)
if shutil.which(LHA) and subprocess.run([LHA, "aq", os.path.join(A, "t.lha"), "a.txt", "empty", "sub"], cwd=src,
                                        capture_output=True).returncode == 0:
    made["t.lha"] = os.path.join(A, "t.lha")
else:
    print("SKIP LhA: no lha that makes archives (ZT_LHA=PATH)")
if shutil.which("7z"):
    mk("7.zip", lambda p: subprocess.run(["7z", "a", "-tzip", "-bd", "-bb0", p, "."], cwd=src, check=True, capture_output=True))
for name, p in made.items():
    x = os.path.join(A, "x-" + name); os.makedirs(x)
    r1, r2 = zt("arc", "l", p), zt("arc", "x", p, x)
    if name == "u.tar":
        ok = all(open(os.path.join(x, n), "rb").read() == d for n, d in files.items() if n.startswith("sub/"))
    elif name == "n.txt.gz":
        ok = open(os.path.join(x, "n.txt"), "rb").read() == files["sub/n.txt"]
    elif name == "t.lha":
        ok = all(open(os.path.join(x, n), "rb").read() == d for n, d in files.items() if "\u00e9" not in n)
    else:
        ok = same(x) is None
    ok = ok and "list 0" in r1.stdout and "extract 0 fail 0" in r2.stdout
    if (name.endswith("tar") or name.endswith("tar.gz")) and name != "u.tar":     # (u.tar holds only sub/)
        ok = ok and "link !" in r1.stdout and not os.path.exists(os.path.join(x, "link"))
    check(ok, "archive %s: listed and extracted, every file the same (a link listed, refused)" % name)
# the writers: read back by Python, unzip and tar
for out in ("w.zip", "w.tar", "w.tar.gz"):
    p = os.path.join(A, out)
    r = zt("arc", "c", p, src)
    ok = "close 0" in r.stdout
    if ok and out.endswith(".zip"):
        with zipfile.ZipFile(p) as z:
            ok = z.testzip() is None and all(z.read("src/" + n) == d for n, d in files.items())
        u = subprocess.run(["unzip", "-tq", p], capture_output=True, text=True) if shutil.which("unzip") else None
        ok = ok and (u is None or u.returncode == 0)
    elif ok:
        with tarfile.open(p) as tf:
            ok = all(tf.extractfile("src/" + n).read() == d for n, d in files.items())
        b = subprocess.run(["tar", "tf", p], capture_output=True, text=True)
        ok = ok and b.returncode == 0
    check(ok, "writer %s: read back by Python (and unzip / tar), every file the same (%s)" % (out, r.stdout.strip()))
p = os.path.join(A, "w.gz")
r = zt("arc", "c", p, os.path.join(src, "sub", "n.txt"))
check("close 0" in r.stdout and gzip.decompress(open(p, "rb").read()) == files["sub/n.txt"], "writer w.gz: gzip's own reader agrees")
r = zt("arc", "c", os.path.join(A, "w2.gz"), src)
check("close 0" not in r.stdout and not os.path.exists(os.path.join(A, "w2.gz")), "writer: a folder into a .gz refused, nothing left")
for a_, b_ in (("d.zip", "c.zip"), ("t.tar.gz", "c2.zip"), ("d.zip", "c3.tar.gz"), ("t.tar", "c4.tar")) + ((("t.lha", "c5.zip"),) if "t.lha" in made else ()):
    p = os.path.join(A, b_)
    r = zt("arc", "r", made[a_], p)
    x = os.path.join(A, "x-" + b_); os.makedirs(x)
    zt("arc", "x", p, x)
    ok = "fail 0 close 0" in r.stdout
    wantf = {n: d for n, d in files.items() if a_ != "t.lha" or "\u00e9" not in n}
    ok = ok and all(os.path.exists(os.path.join(x, n)) and open(os.path.join(x, n), "rb").read() == d for n, d in wantf.items())
    if b_.endswith(".zip"):
        with zipfile.ZipFile(p) as z: ok = ok and z.testzip() is None
    check(ok, "copy %s -> %s: the members as they were (zip into zip unpacked not) (%s)" % (a_, b_, r.stdout.strip()))
# hostile names: never written outside
h = os.path.join(A, "evil.tar")
with tarfile.open(h, "w") as tf:
    for n in ("../evil1", "/tmp/evil2", "ok/../../evil3", "dev:evil4", "fine.txt"):
        ti = tarfile.TarInfo(n); ti.size = 3; tf.addfile(ti, io.BytesIO(b"bad"))
hz = os.path.join(A, "evil.zip")
with zipfile.ZipFile(hz, "w") as z:
    for n in ("../evilz", "fine.txt"):
        z.writestr(zipfile.ZipInfo(n), b"bad")
ok = True
for f in (h, hz):
    xd = os.path.join(A, "deep", "x"); shutil.rmtree(os.path.join(A, "deep"), ignore_errors=True); os.makedirs(xd)
    r = zt("arc", "x", f, xd); l = zt("arc", "l", f)
    ok = ok and os.listdir(os.path.join(A, "deep")) == ["x"] and os.listdir(xd) == ["fine.txt"] and l.stdout.count(" !") >= 1
check(ok, "hostile names (.., /abs, a: device) listed as refused, only fine.txt written")
# fuzz: every reader on mutated copies (no sanitizer report, no hang)
rounds = int(os.environ.get("ZT_FUZZ", "150"))
random.seed(5)
bad = []
for name, p in list(made.items()) + [("evil.tar", h)]:
    orig = open(p, "rb").read()
    for k in range(rounds):
        b = bytearray(orig)
        how = random.random()
        if how < 0.15: b = b[:random.randint(0, len(b))]
        else:
            for _ in range(random.randint(1, 24)):
                b[random.randrange(len(b))] = random.choice([0, 255, 0x7F, 0x80, random.randrange(256)])
        f = os.path.join(A, "fz" + os.path.splitext(name)[1] if not name.endswith(".tar.gz") else os.path.join(A, "fz.tar.gz"))
        if name.endswith(".tar.gz"): f = os.path.join(A, "fz.tar.gz")
        elif name.endswith(".txt.gz"): f = os.path.join(A, "fz.gz")
        open(f, "wb").write(b)
        xd = os.path.join(A, "fx"); shutil.rmtree(xd, ignore_errors=True); os.makedirs(xd)
        for args in (("arc", "l", f), ("arc", "x", f, xd)):
            try:
                r = subprocess.run([t + "/zt"] + list(args), capture_output=True, text=True, errors="replace", timeout=30)
                if "Sanitizer" in r.stderr or "runtime error" in r.stderr or r.returncode > 1:
                    bad.append((name, k, r.stderr[:1500])); break
            except subprocess.TimeoutExpired:
                bad.append((name, k, "hang")); break
        if bad: break
    if bad: break
check(not bad, "fuzz: %d mutated copies of each test archive listed and extracted under the sanitizers %s" % (rounds, bad[:1]))

# ---- D71 12.5: the PDF renderer ----
Q = os.path.join(t, "pdf"); os.makedirs(Q, exist_ok=True)
def pdf(*a):
    r = subprocess.run([t + "/zt", "pdf"] + list(a), capture_output=True, text=True, errors="replace", timeout=120)
    if r.stderr: print(r.stderr[:3000])
    return r
pdfs = {}
try:
    import cairo, math
    cp = os.path.join(Q, "cairo.pdf")
    sf = cairo.PDFSurface(cp, 595, 842)
    c = cairo.Context(sf)
    c.set_source_rgb(0.1, 0.2, 0.6); c.select_font_face("sans"); c.set_font_size(28)
    c.move_to(60, 80); c.show_text("Zenith PDF test page")
    c.set_source_rgb(0, 0, 0); c.set_font_size(12)
    for i in range(20):
        c.move_to(60, 120 + i * 18); c.show_text("Line %d: the quick brown fox jumps over the lazy dog" % i)
    c.select_font_face("monospace"); c.move_to(60, 520); c.show_text("int main(void) { return 0; }")
    c.set_source_rgb(0.9, 0.2, 0.1); c.rectangle(350, 560, 150, 80); c.fill()
    c.set_source_rgb(0.1, 0.6, 0.2); c.arc(200, 640, 60, 0, 2 * math.pi); c.fill()
    c.set_source_rgb(0, 0, 0); c.set_line_width(3); c.move_to(60, 740); c.line_to(530, 760); c.stroke()
    img = cairo.ImageSurface(cairo.FORMAT_RGB24, 64, 64); ic = cairo.Context(img)
    for yy in range(8):
        for xx in range(8):
            ic.set_source_rgb(xx / 8, yy / 8, 0.5); ic.rectangle(xx * 8, yy * 8, 8, 8); ic.fill()
    c.save(); c.translate(400, 380); c.scale(2, 2); c.set_source_surface(img, 0, 0); c.paint(); c.restore()
    c.show_page()
    c.select_font_face("serif"); c.set_font_size(18); c.move_to(80, 100); c.show_text("Second page, the word needle here")
    c.show_page(); sf.finish()
    pdfs["cairo.pdf"] = cp
except ImportError:
    print("SKIP pycairo missing: no TrueType PDF")
if shutil.which("gs"):
    ps = os.path.join(Q, "g.ps")
    open(ps, "w").write("%!PS\n/Helvetica findfont 20 scalefont setfont 72 700 moveto (Ghostscript page one) show\n"
                        "0.2 0.4 0.8 setrgbcolor 100 300 200 150 rectfill showpage\n"
                        "/Courier findfont 12 scalefont setfont 72 700 moveto (Page two in Courier) show showpage\n")
    gp = os.path.join(Q, "gs.pdf")
    if subprocess.run(["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=pdfwrite", "-sOutputFile=" + gp, ps]).returncode == 0:
        pdfs["gs.pdf"] = gp
def handpdf(objs, broken=False, update=None, trailer_extra=""):
    """a PDF of the given object bodies (1-based), an xref table; broken: its offsets wrong"""
    out = b"%PDF-1.4\n"
    offs = []
    for i, o in enumerate(objs):
        offs.append(len(out))
        out += b"%d 0 obj\n" % (i + 1) + o + b"\nendobj\n"
    x = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objs) + 1)
    for o in offs: out += b"%010d 00000 n \n" % (o + (7 if broken else 0))
    out += b"trailer\n<< /Size %d /Root 1 0 R %s>>\nstartxref\n%d\n%%%%EOF\n" % (len(objs) + 1, trailer_extra.encode(), x)
    if update:                          # an incremental update: object 4 (the content) again
        n4 = len(out)
        out += b"4 0 obj\n" + update + b"\nendobj\n"
        x2 = len(out)
        out += b"xref\n4 1\n%010d 00000 n \ntrailer\n<< /Size %d /Root 1 0 R /Prev %d >>\nstartxref\n%d\n%%%%EOF\n" % (n4, len(objs) + 1, x, x2)
    return out
def stream(data, extra=b""):
    return b"<< /Length %d %s>>\nstream\n" % (len(data), extra) + data + b"\nendstream"
content = b"BT /F1 24 Tf 72 700 Td (Hand made first) Tj ET 0 0 1 rg 72 500 m 300 500 l 186 650 l h f " \
          b"q 100 0 0 50 72 300 cm BI /W 4 /H 2 /CS /RGB /BPC 8 ID \xff\x00\x00\x00\xff\x00\x00\x00\xff\xff\xff\x00" \
          b"\x00\xff\xff\xff\x00\xff\x80\x80\x80\x00\x00\x00 EI Q"
base = [b"<< /Type /Catalog /Pages 2 0 R >>", b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>",
        stream(content), b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"]
for name, data in (("hand.pdf", handpdf(base)), ("broken.pdf", handpdf(base, broken=True)),
                   ("update.pdf", handpdf(base, update=stream(b"BT /F1 24 Tf 72 700 Td (Updated text) Tj ET"))),
                   ("deflate.pdf", handpdf(base[:3] + [stream(zlib.compress(content), b"/Filter /FlateDecode ")] + base[4:])),
                   ("crypt.pdf", handpdf(base, trailer_extra="/Encrypt << /Filter /Standard >> "))):
    pdfs[name] = os.path.join(Q, name)
    open(pdfs[name], "wb").write(data)
want_text = {"cairo.pdf": "Line 19: the quick brown fox", "gs.pdf": "Ghostscript page one", "hand.pdf": "Hand made first",
             "broken.pdf": "Hand made first", "update.pdf": "Updated text", "deflate.pdf": "Hand made first"}
for name, p in pdfs.items():
    r = pdf(p, "0", "72", os.path.join(Q, name + ".ppm"))
    o = r.stdout
    if name == "crypt.pdf":
        check("open " in o and "encrypted" in o, "pdf %s: refused with the reason (%s)" % (name, o.strip()[:80])); continue
    ok = r.returncode == 0 and "size " in o and want_text[name] in o
    sim = None
    if ok and shutil.which("pdftoppm") and name in ("cairo.pdf", "deflate.pdf", "hand.pdf"):
        ref = os.path.join(Q, name + "-ref")
        subprocess.run(["pdftoppm", "-r", "72", "-f", "1", "-l", "1", p, ref], check=True)
        a = Image.open(os.path.join(Q, name + ".ppm")).convert("L")
        b = Image.open(ref + "-1.ppm").convert("L")
        if a.size == b.size:
            from PIL import ImageFilter
            a, b = a.filter(ImageFilter.BoxBlur(2)), b.filter(ImageFilter.BoxBlur(2))
            pa, pb = a.tobytes(), b.tobytes()
            sim = sum(abs(x - y) for x, y in zip(pa, pb)) / len(pa)
            ok = ok and sim < (6 if name == "cairo.pdf" else 12)
        else:
            ok = False
    check(ok, "pdf %s: opened, drawn, its text found%s %s" % (name, " (%.1f of 255 from pdftoppm's, blurred)" % sim if sim is not None else "",
                                                            "" if ok else o[:300]))
if "cairo.pdf" in pdfs:
    r = pdf(pdfs["cairo.pdf"], "1", "72", os.path.join(Q, "p2.ppm"))
    check("needle" in r.stdout and "pages 2" in r.stdout, "pdf cairo.pdf: the second page's text")
# fuzz: mutated copies of each PDF drawn (no sanitizer report, no hang)
random.seed(9)
bad = []
for name, p in pdfs.items():
    orig = open(p, "rb").read()
    for k in range(rounds):
        b = bytearray(orig)
        if random.random() < 0.15: b = b[:random.randint(0, len(b))]
        else:
            for _ in range(random.randint(1, 30)):
                b[random.randrange(len(b))] = random.choice([0x20, 0x30, 0x39, 0x2F, 0x28, 0x5B, 0x3C, 0xFF, 0, random.randrange(256)])
        f = os.path.join(Q, "fz.pdf")
        open(f, "wb").write(b)
        try:
            r = subprocess.run([t + "/zt", "pdf", f, "0", "36", os.path.join(Q, "fz.ppm")], capture_output=True, text=True,
                               errors="replace", timeout=60)
            if "Sanitizer" in r.stderr or "runtime error" in r.stderr or r.returncode:
                bad.append((name, k, r.stderr[:1500])); break
        except subprocess.TimeoutExpired:
            bad.append((name, k, "hang")); break
    if bad: break
check(not bad, "fuzz: %d mutated copies of each test PDF opened and drawn under the sanitizers %s" % (rounds, bad[:1]))
# audit 2026-12-24 (desktop-03, -04): nothing typed and no file overruns the program's stack. The 32-bit build on a
# stack of the program's size with a page below it that cannot be written: an overrun is SIGSEGV (-11)
if os.path.exists(t + "/zt32"):
    def small(stack, args, inp=None):
        r = subprocess.run([t + "/zt32", "-stack", str(stack)] + args, input=inp, capture_output=True, text=True, errors="replace", timeout=120)
        return r.returncode, r.stdout
    deep = [("(" * 40 + "1", "error 6"), ("(" * 255, "error 6"), ("-" * 250 + "1", "error 6"), ("-" * 15 + "1", "-1"), ("-(-(-(-(-(-(-(-(1))))))))", "1"), ("2^" * 120 + "2", "error 6"),
            ("(" * 9 + "1+1" + ")" * 9, "2"), ("-(-(-(-(-(1)))))", "-1"), ("sqrt(" * 60 + "2", "error 6"), ("((((((((((1", "error 6"),
            ("(((((((((1", "1")]
    rc, o = small(16384, ["calc"], "\n".join(e for e, _ in deep) + "\n")
    got = o.split("\n")
    badc = [(e[:20], w, g) for (e, w), g in zip(deep, got) if w != g]
    check(rc == 0 and not badc, "calc on a 16 KB stack: 40 and 255 brackets, 250 signs, 120 powers say \"Too many brackets\" (error 6), 9 deep is computed (exit %d) %s" % (rc, badc[:2]))
    def nestpdf(kind, n):
        if kind == "content":           # an operand of n arrays inside each other in the page
            c = b"0.2 0.4 0.8 rg 50 700 200 50 re f " + b"[" * n + b"1" + b"]" * n + b" TJ 0.8 0.2 0.2 rg 50 500 200 50 re f"
            return handpdf(base[:3] + [stream(c)] + base[4:])
        if kind == "catalog":           # the same in the catalogue
            return handpdf([b"<< /Type /Catalog /Pages 2 0 R /X " + b"[" * n + b"1" + b"]" * n + b" >>"] + base[1:])
        if kind == "dict":              # dictionaries inside each other in the page object
            pg = base[2][:-2] + b"/X " + b"<< /A " * n + b"1" + b" >>" * n + b" >>"
            return handpdf(base[:2] + [pg] + base[3:])
        if kind == "tree":              # a page tree n levels deep
            objs = [b"<< /Type /Catalog /Pages 2 0 R >>"]
            for i in range(n):
                objs.append(b"<< /Type /Pages /Kids [%d 0 R] /Count 1 >>" % (i + 3))
            k = len(objs) + 1
            objs.append(b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents %d 0 R >>" % (k + 1))
            objs.append(stream(b"0 0 1 rg 72 500 200 100 re f"))
            return handpdf(objs)
        if kind == "length":            # a stream's length through n objects that each point at the next
            objs = base[:3] + [b"<< /Length 6 0 R >>\nstream\n0 0 1 rg 72 500 200 100 re f\nendstream", base[4]]
            for i in range(n):
                objs.append(b"%d 0 R" % (len(objs) + 2))
            objs.append(b"28")
            return handpdf(objs)
        # forms inside each other, the innermost draws
        objs = [b"<< /Type /Catalog /Pages 2 0 R >>", b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Resources << /XObject << /F1 5 0 R >> >> >>",
                stream(b"0.2 0.4 0.8 rg 50 700 200 50 re f q /F1 Do Q")]
        for i in range(n):
            last = i == n - 1
            body = b"0.8 0.2 0.2 rg 50 500 200 50 re f" if last else b"q /F%d Do Q" % (i + 2)
            res = b"" if last else b"/Resources << /XObject << /F%d %d 0 R >> >> " % (i + 2, i + 6)
            objs.append(stream(body, b"/Type /XObject /Subtype /Form /BBox [0 0 612 792] " + res))
        return handpdf(objs)
    bads = []
    for kind, ns in (("content", (12, 32, 200, 5000)), ("catalog", (20, 32, 500)), ("dict", (12, 40, 400)), ("form", (3, 7, 9, 40)),
                     ("tree", (8, 40, 300)), ("length", (3, 12, 60))):
        for n in ns:
            f = os.path.join(Q, "nest-%s-%d.pdf" % (kind, n))
            open(f, "wb").write(nestpdf(kind, n))
            rc, o = small(24576, ["pdf", f, "0", "36", os.path.join(Q, "nest.ppm")])
            if rc not in (0, 1) or (kind in ("content", "form") and n <= 7 and "drawn" not in o and "pages 1" not in o):
                bads.append((kind, n, rc, o[:80]))
    check(not bads, "pdf on its 24 KB stack: arrays, dictionaries, forms, page trees and lengths nested 3 to 5000 deep opened and drawn or refused, no overrun %s" % bads[:3])
    # a document of containers inside containers (the layout's own structure)
    mdf = os.path.join(t, "deep.md")
    open(mdf, "w").write("".join("%s- item %d\n" % ("  " * i, i) for i in range(200)) + "\n" + ">" * 300 + " quoted\n" + "*" * 500 + "x" + "*" * 500 + "\n" + "[" * 400 + "a" + "](b)" * 400 + "\n")
    rc, o = small(16384, ["md", mdf])
    check(rc == 0, "markdown on a 16 KB stack: lists 200 deep, 300 quote marks, 500 stars, 400 brackets laid out (exit %d)" % rc)
# audit 2026-12-24, section 6: the Markdown layout was not fuzzed: mutated copies of a document with every construct
mdsrc = ("# Head\n\nText with *stars*, **bold**, `code`, a [link](http://x/y) and ![pic](nopic.png).\n\n"
         "> quoted\n>> deeper\n\n- one\n  - two\n    1. three\n- [x] done\n\n```\ncode block\n```\n\n"
         "| a | b |\n|---|--:|\n| 1 | 2 |\n\n---\n\n    indented\n\nLast &amp; line\\\nbreak\n").encode()
random.seed(11)
badm = []
for k in range(rounds * 2):
    b = bytearray(mdsrc * random.choice((1, 1, 3)))
    for _ in range(random.randint(1, 25)):
        i = random.randrange(len(b))
        r = random.random()
        if r < 0.5: b[i] = random.choice(b"#>*_`[]()!|-\n \t\\&0123456789" + bytes([0, 255, 0xC3, 0xA5]))
        elif r < 0.75: b[i:i] = bytes([b[i]]) * random.choice((2, 30, 300))
        else: del b[i:i + random.randint(1, 40)]
    f = os.path.join(t, "fz.md")
    open(f, "wb").write(b)
    try:
        r = subprocess.run([t + "/zt", "md", f], capture_output=True, text=True, errors="replace", timeout=60)
        if "Sanitizer" in r.stderr or "runtime error" in r.stderr or r.returncode:
            badm.append((k, r.stderr[:600])); break
    except subprocess.TimeoutExpired:
        badm.append((k, "hang")); break
check(not badm, "fuzz: %d mutated copies of a Markdown document parsed and laid out under the sanitizers %s" % (rounds * 2, badm[:1]))
# D88: Amiga Programs' catalogue lines (display/ztools/amicat.c): each kind, zine install's quoting, the shell's lines
hk = os.path.join(t, "demo"); open(hk, "wb").write(b"\0\0\x03\xf3rest")
nh = os.path.join(t, "text"); open(nh, "wb").write(b"#!/bin/sh\n")
cases = [("0 zine -g '/w/Lister/Lister'", "1|/w/Lister/Lister"),
         ("0 zine -w '/w/it'\\''s/VClock' a.txt", "1|/w/it's/VClock"),
         ("1 zine -w '/w/it'\\''s/VClock' a.txt", "1|/w/it's/VClock|/bin/zine|-t|/w/it's/VClock"),
         ("1 zine -g /w/g x y", "1|/w/g|/bin/zine|-t|/w/g|x|y"),
         ("0 zine /home/demos/arte", "0|/home/demos/arte|/bin/zine|/home/demos/arte"),
         ("0 /bin/zine -c -l /d/old a", "0|/d/old|/bin/zine|-c|-l|/d/old|a"),
         ("0 zine -- -odd", "0|-odd|/bin/zine|--|-odd"),
         ("0 zine -t \"/d/sp ace\"", "0|/d/sp ace|/bin/zine|-t|/d/sp ace"),
         ("0 %s arg" % hk, "0|%s|/bin/zine|%s|arg" % (hk, hk)),
         ("0 %s" % nh, "2|"),
         ("0 echo hi", "2|"),
         ("0 zine install x.lha", "2|"),
         ("0 zine list", "2|"),
         ("0 zine ~/demos/x", "0||/bin/sh|-c|zine ~/demos/x"),
         ("0 cd /d; zine x", "0||/bin/sh|-c|cd /d; zine x"),
         ("0 echo $HOME", "2|"),
         ("0 zine 'unclosed", "0||/bin/sh|-c|zine 'unclosed"),
         ("0 ", "2|"),
         ("0 " + " ".join(["w"] * 30), "2|")]
r = subprocess.run([t + "/zt", "amicat"], input="\n".join(c for c, _ in cases) + "\n", capture_output=True, text=True)
got = r.stdout.split("\n")
badl = [(c, w, g) for (c, w), g in zip(cases, got) if g != w]
check(not r.returncode and not r.stderr and not badl,
      "amicat: %d catalogue lines read as sh reads them and sorted (guest, whole machine, command) %s" % (len(cases), badl[:2]))
sys.exit(1 if fails else 0)
PYEOF
echo "ztools-host-test: ok"
