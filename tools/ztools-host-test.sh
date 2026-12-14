#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith's small tools on the PC (DESIGN D71 9, docs/d71-zenith-tools.md): the calculator's numbers and expressions
# against Python's decimal and integers, the PNG writer's pictures read back by PIL, the Markdown layout's text, all
# built with AddressSanitizer and UBSan. Needs PIL.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-ztools-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
SAN="-Wall -Wextra -Wno-format-truncation -O1 -g -fno-strict-aliasing -fsanitize=address,undefined -fno-sanitize-recover=all"
cc $SAN -Itools/host/ztools -Iuser/miniz -Iuser -o "$T/zt" tools/ztools-host-test.c display/ztools/calcnum.c \
    display/ztools/pngw.c display/ztools/mdr.c user/miniz/miniz_tdef.c 2>"$T/cc.log" ||
    { echo "FAIL the host build"; cat "$T/cc.log"; exit 1; }
grep -v miniz "$T/cc.log" | grep -q warning && { echo "FAIL warnings:"; grep -v miniz "$T/cc.log"; exit 1; }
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
check(o.split("\n")[0] == "height 606 pictures 1 links second.md https://example.com", "md: the links and the picture found (%s)" % o.split("\n")[0])
check("Test document |Some italic and bold text with code and a link to the |second and https://example.com . A" in o,
      "md: the heading, emphasis, code and links as text")
check("|int main(void) |{ |return 0;   /* a tab before it */ |} |" in o, "md: the code block's lines (a tab to the next stop)")
check("|Name Size Kind |alpha 1 text |beta gamma 22 picture" in o, "md: the table's cells")
check("1. first |2. second" in o and "an open task |a done task" in o, "md: numbered items and tasks")
check("matches 4 anchor 131" in o, "md: find (4 lines with beta) and the heading's anchor")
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
sys.exit(1 if fails else 0)
PYEOF
echo "ztools-host-test: ok"
