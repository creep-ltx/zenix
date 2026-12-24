#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/office-host-test.sh's checks (DESIGN D127): office-host-test.py DIR-WITH-THE-BINARY [PART...]"""
import os
import random
import re
import shutil
import subprocess
import sys
import zipfile
from decimal import (ROUND_CEILING, ROUND_DOWN, ROUND_FLOOR, ROUND_HALF_UP, ROUND_UP, Decimal, getcontext)

T = sys.argv[1]
PARTS = sys.argv[2:]
fails = passes = 0
getcontext().prec = 60
getcontext().Emax = 99999
getcontext().Emin = -99999
random.seed(127)


def check(ok, what):
    global fails, passes
    print(("PASS " if ok else "FAIL ") + what)
    if ok:
        passes += 1
    else:
        fails += 1


def run(mode, text, *args):
    r = subprocess.run([T + "/office", mode, *args], input=text, capture_output=True, text=True, timeout=600)
    if r.returncode or r.stderr:
        check(False, "%s: exit %d %s" % (mode, r.returncode, r.stderr[-1500:]))
    return r.stdout.split("\n")[:-1]


def sig(d, n=18):
    """d rounded to n significant digits, half away from zero"""
    if d == 0:
        return Decimal(0)
    return d.quantize(Decimal(1).scaleb(d.adjusted() - n + 1), ROUND_HALF_UP)


PI = Decimal("3.14159265358979323846264338327950288419716939937510582097494459")


def taylor(x, n0):
    s = t = x if n0 else Decimal(1)
    n = n0
    while abs(t) > Decimal("1e-55"):
        t = -t * x * x / ((n + 1) * (n + 2))
        n += 2
        s += t
    return s


def atan(x):
    k = 0
    while abs(x) > Decimal("0.05"):
        x = x / (1 + (1 + x * x).sqrt())
        k += 1
    s = t = x
    n = 1
    while abs(t) > Decimal("1e-55"):
        t = -t * x * x
        n += 2
        s += t / n
    return s * 2 ** k


def part_dec():
    def rnd():
        nd = random.choice([1, 2, 3, 5, 9, 10, 15, 17, 18])
        m = random.randrange(10 ** (nd - 1), 10 ** nd)
        if random.random() < 0.15:
            m = 10 ** nd - 1
        return Decimal(random.choice([1, -1]) * m).scaleb(random.choice([0, 0, -2, -2, -5, 3, -17, 8, random.randrange(-40, 40)]))
    ops, want = [], []
    for _ in range(6000):
        a, b = rnd(), rnd()
        op = random.choice(["add", "sub", "mul", "div", "cmp"])
        if op == "cmp":
            if random.random() < .3:
                b = a * 1
            w = str((a > b) - (a < b))
        else:
            w = {"add": a + b, "sub": a - b, "mul": a * b, "div": a / b}[op]
        ops.append("%s %s %s" % (op, a, b))
        want.append(w)
    got = run("dec", "\n".join(ops) + "\n")
    bad = []
    for o, w, g in zip(ops, want, got):
        if isinstance(w, str):
            ok = w == g
        elif o[:3] in ("add", "sub"):
            # one addend may be rounded to the other's place first: within one of the 18th digit
            a, b = Decimal(o.split()[1]), Decimal(o.split()[2])
            ok = abs(Decimal(g) - w) <= max(Decimal(1).scaleb(max(a.adjusted(), b.adjusted()) - 17),
                                               Decimal(1).scaleb(w.adjusted() - 17) if w else 0)
        else:
            ok = Decimal(g) == sig(w)
        if not ok:
            bad.append((o, str(w), g))
    check(len(got) == len(ops) and not bad, "dec: 6000 random +, -, *, /, comparisons against Python's decimal %s" % bad[:3])
    ops, want = [], []
    modes = {"round": ROUND_HALF_UP, "down": ROUND_DOWN, "up": ROUND_UP, "floor": ROUND_FLOOR, "ceil": ROUND_CEILING}
    for _ in range(2000):
        a, p = rnd(), random.randrange(-6, 12)
        op = random.choice(list(modes))
        ops.append("%s %s %d" % (op, a, p))
        want.append(sig(a.quantize(Decimal(1).scaleb(-p), modes[op])) if a.adjusted() + p < 58 else a)
    got = run("dec", "\n".join(ops) + "\n")
    bad = [(o, str(w), g) for o, w, g in zip(ops, want, got) if Decimal(g) != w]
    check(not bad, "dec: 2000 roundings, five ways %s" % bad[:3])
    ops, want = [], []
    for _ in range(400):
        x = abs(rnd())
        ops.append("sqrt %s" % x)
        want.append(x.sqrt())
        ops.append("ln %s" % x)
        want.append(x.ln())
        y = Decimal(random.randrange(-10 ** 8, 10 ** 8)).scaleb(-random.randrange(5, 10))
        ops.append("exp %s" % y)
        want.append(y.exp())
        ops.append("atan %s" % y)
        want.append(atan(y))
        ops.append("sin %s" % y)
        r = y % (2 * PI)
        want.append(taylor(r, 1))
        ops.append("cos %s" % y)
        want.append(taylor(r, 0))
        p = abs(y) + Decimal("0.001")
        q = Decimal(random.randrange(-500, 500)).scaleb(-2)
        ops.append("pow %s %s" % (p, q))
        want.append(p ** q)
    got = run("dec", "\n".join(ops) + "\n")
    worst = {}
    for o, w, g in zip(ops, want, got):
        op = o.split()[0]
        if g.startswith("err"):
            worst[op] = (Decimal(9), o, g)
            continue
        e = abs((Decimal(g) - w) / w) if w else abs(Decimal(g))
        if op in ("sin", "cos"):
            e = abs(Decimal(g) - w)
        if op not in worst or e > worst[op][0]:
            worst[op] = (e, o, g)
    for op, (e, o, g) in sorted(worst.items()):
        lim = Decimal("1e-17") if op == "sqrt" else Decimal("6e-16")
        check(e <= lim, "dec: 400 %s, the largest error %.1e (%s)" % (op, e, o))
    for o, w in (("sqrt 144", "12"), ("sqrt 0.0001", "0.01"), ("sqrt 2", "1.41421356237309505"), ("pow 8 0.333333333333333333", "2"),
                 ("pow 1.1 2", "1.21"), ("pow 2 -2", "0.25"), ("pow 0 -1", "err 2"), ("pow -8 0.5", "err 4"),
                 ("div 1 0", "err 2"), ("sin 3.14159265358979324", "0"), ("exp 100000", "err 3"), ("exp -100000", "0"),
                 ("mul 9e9998 9e9", "err 3"), ("add 0.1 0.2", "0.3"), ("sqrt -1", "err 4"), ("ln 0", "err 4"),
                 ("add 999999999999999999 1", "1E18"), ("pow 9 999999", "err 3")):
        g = run("dec", o + "\n")[0]
        check(g == w, "dec: %s = %s (%s)" % (o, w, g))



DATA = {  # the cells the formulas read
    "A1": 1, "A2": 2, "A3": 3.5, "A4": -4, "A5": 0, "A6": "text", "A7": True, "A9": 10, "A10": 0.1, "A11": 0.2,
    "B1": "apple", "B2": "banana", "B3": "Apple pie", "B4": "cherry", "B5": "date", "B6": "10", "B7": "", "B8": "x*y",
    "C1": 10, "C2": 20, "C3": 30, "C4": 40, "C5": 50, "C6": 60,
    "D1": 1.005, "D2": 2.675, "D3": -2.5, "D4": 12345.6789, "D5": 1e-9, "D6": 99999999999,
    "E1": 45000, "E2": 45658.75, "E3": 46380, "E4": 36526, "E5": 59, "E6": 61,
    "F1": 5, "F2": 3, "F3": 9, "F4": 3, "F5": 7, "F6": 1,
}
FORMULAS = r"""1+2*3|-2^2|2^3^2|2^-1|10%|50%*200|(1+2)*3|1/4|7/3|"a"&"b"|"a"&1.5|1=1|"a"="A"|"a"<"b"|1<"a"|TRUE>99|A1+A8|A8=0|A8=""|-A4
--"5"|"3"*4|A7+1|1/0|A6+1|NOSUCH(1)|nosuchname|#N/A|A1:A3*1|SUM(A1:A11)|SUM(A1:A5,10,"5")|SUM(A1,A2)|SUM(A6)|AVERAGE(A1:A5)|AVERAGE(A6)
MIN(A1:A11)|MAX(A1:A11)|MIN(A6)|COUNT(A1:A11)|COUNTA(A1:A11)|COUNTBLANK(A1:A11)|PRODUCT(A1:A3)|SUMPRODUCT(A1:A3,C1:C3)|MEDIAN(F1:F6)|MEDIAN(F1:F5)
LARGE(F1:F6,2)|SMALL(F1:F6,2)|LARGE(F1:F6,9)|SUMIF(A1:A5,">1")|SUMIF(B1:B6,"a*",C1:C6)|SUMIF(B1:B6,"apple",C1:C6)|SUMIF(A1:A6,2,C1:C6)
COUNTIF(B1:B6,"*e*")|COUNTIF(A1:A5,"<>2")|COUNTIF(B1:B6,"??te")|COUNTIF(F1:F6,3)|COUNTIF(F1:F6,">="&F2)|COUNTIFS(F1:F6,">2",C1:C6,"<50")
SUMIFS(C1:C6,F1:F6,">2",B1:B6,"<>date")|AVERAGEIF(F1:F6,">2",C1:C6)|AVERAGEIF(F1:F6,">200")|AVERAGEIFS(C1:C6,F1:F6,"<8",F1:F6,">2")
IF(A1>0,"yes","no")|IF(A5,"yes","no")|IF(A5,"yes")|IF(1/0,1,2)|IF(TRUE,,2)|IFERROR(1/0,"oops")|IFERROR(5,"oops")|IFNA(#N/A,1)|IFNA(1/0,1)|IF(FALSE,1/0,7)
AND(TRUE,A1>0)|OR(FALSE,A5)|NOT(A5)|XOR(TRUE,TRUE,TRUE)|AND(A6)|TRUE()|IFS(A1>5,"a",A2>1,"b")|IFS(FALSE,1)|SWITCH(A2,1,"one",2,"two","other")|SWITCH(9,1,2,3)|CHOOSE(2,"a","b","c")|CHOOSE(9,1,2)
ROUND(D1,2)|ROUND(D2,2)|ROUND(D3,0)|ROUND(D4,-2)|ROUNDUP(D4,1)|ROUNDDOWN(D4,1)|ROUNDUP(D3,0)|INT(D3)|INT(7.9)|TRUNC(D3)|TRUNC(D4,2)|MOD(10,3)|MOD(-10,3)|MOD(10,-3)|MOD(5.5,2)|MOD(1,0)
ABS(A4)|SIGN(A4)|SQRT(2)|SQRT(-1)|POWER(2,10)|POWER(2,0.5)|POWER(-8,1/3)|EXP(1)|LN(10)|LN(0)|LOG(8,2)|LOG(1000)|LOG10(0.001)|PI()|SIN(1)|COS(1)|TAN(1)|ASIN(0.5)|ACOS(0.5)|ATAN(2)|ASIN(2)
CEILING(4.2,1)|CEILING(4.2,0.5)|FLOOR(4.8,1)|FLOOR(4.8,0.5)|INT(1/3*3)|1/3*3=1|1/3*3-1|A10+A11=0.3|0.1*3-0.3
LEN(B3)|LEN("åäö")|LEFT(B1,3)|LEFT(B1)|RIGHT(B1,3)|MID(B3,7,3)|MID(B1,9,3)|UPPER("åäö abc")|LOWER("ÅÄÖ ABC")|PROPER("hello wORLD")|TRIM("  a   b  ")|FIND("p",B1)|FIND("p",B1,3)|FIND("P",B1)|SEARCH("P",B1)|SEARCH("p?e",B3)
SUBSTITUTE("banana","a","o")|SUBSTITUTE("banana","a","o",2)|REPLACE("abcdef",2,3,"XY")|REPT("ab",3)|CONCATENATE("a",1,TRUE)|CONCAT(A1:A3)|TEXTJOIN("-",TRUE,B1:B3)|EXACT("a","A")|CHAR(65)|CODE("A")
VALUE("12.5")|VALUE("x")|TEXT(D4,"0.00")|TEXT(D4,"#,##0.00")|TEXT(0.256,"0.0%")|TEXT(1234567,"#,##0")|TEXT(5,"000")|TEXT(-5,"0.0;(0.0)")|TEXT(0,"0.0;(0.0);\z")|TEXT(E1,"yyyy-mm-dd")|TEXT(E2,"d/m/yy hh:mm")|TEXT(E3,"ddd d mmm yyyy")|TEXT(12345,"0.00E+00")|TEXT(0.00012,"0.0E-0")|TEXT(1.5,"# ##0.0")|TEXT(E2,"h:mm AM/PM")|TEXT(1234.5,"$#,##0.00")
DATE(2024,2,29)|DATE(2024,14,1)|DATE(2024,1,0)|DATE(2023,2,29)|YEAR(E1)|MONTH(E1)|DAY(E1)|HOUR(E2)|MINUTE(E2)|SECOND(0.5001)|TIME(12,30,0)|TIME(25,0,0)|WEEKDAY(E3)|WEEKDAY(E3,2)|WEEKDAY(E3,3)|ISOWEEKNUM(E3)|ISOWEEKNUM(E4)|EDATE(E1,1)|EDATE(DATE(2024,1,31),1)|EOMONTH(E1,0)|EOMONTH(E1,-2)|DAYS(E3,E1)|DATEVALUE("2024-03-01")
ROW()|COLUMN()|ROW(C5)|COLUMN(C5)|ROWS(A1:B9)|COLUMNS(A1:B9)|VLOOKUP("cherry",B1:C5,2,FALSE)|VLOOKUP("nope",B1:C5,2,FALSE)|VLOOKUP(35,C1:F6,4)|VLOOKUP(5,C1:F6,4)|VLOOKUP("b*",B1:C5,2,FALSE)|VLOOKUP(10,C1:F6,9)|HLOOKUP(10,A1:F2,2,FALSE)
MATCH(30,C1:C6,0)|MATCH(35,C1:C6)|MATCH(35,C1:C6,1)|MATCH("date",B1:B6,0)|MATCH(99,F1:F6,0)|INDEX(C1:C6,3)|INDEX(A1:C3,2,3)|INDEX(A1:C3,9,1)|SUM(INDEX(A1:C3,0,3))|INDEX(C1:C6,MATCH("banana",B1:B6,0))
XLOOKUP("cherry",B1:B5,C1:C5)|XLOOKUP("nope",B1:B5,C1:C5,"none")|XLOOKUP(35,C1:C6,F1:F6,0,-1)|XLOOKUP(35,C1:C6,F1:F6,0,1)
ISBLANK(A8)|ISBLANK(A1)|ISNUMBER(A1)|ISNUMBER(B6)|ISTEXT(B1)|ISLOGICAL(A7)|ISERROR(1/0)|ISNA(NA())|ISNA(1/0)|ISEVEN(4)|ISODD(4)|ISNUMBER(1/0)
SUM(A:A)|SUM(2:2)|COUNTIF(B:B,"apple")|SUM($A$1:A$3)|1000000*1000000|D6*D6|D5/1000|123456789012|0.000001234|1E+20|-1/3|2/3|100000/7""".replace("\n", "|").split("|")
# where Excel's way is taken and LibreOffice has another: ours
KNOWN = {"TRUE>99": "TRUE", "SUM(A1:A11)": "12.8", "SUM(A:A)": "12.8", "COUNT(A1:A11)": "8", "SUM(A1:A5,10,\"5\")": "17.5",
         "POWER(-8,1/3)": "#NUM!", "CONCATENATE(\"a\",1,TRUE)": "a1TRUE", "VLOOKUP(10,C1:F6,9)": "#REF!", "10%": "0.1"}
DATES = re.compile(r"^(DATE|TIME|EDATE|EOMONTH|DATEVALUE)\(")


def xlsx(path, cells):
    """a smallest workbook of cells {ref: value or '=formula'}, no results in it: LibreOffice computes them all"""
    esc = lambda t: t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    rows = {}
    for ref, v in cells.items():
        m = re.match(r"([A-Z]+)(\d+)", ref)
        rows.setdefault(int(m.group(2)), []).append((len(m.group(1)), m.group(1), v))
    out = []
    new = {"CONCAT", "TEXTJOIN", "IFS", "SWITCH", "XLOOKUP", "IFNA", "XOR", "ISOWEEKNUM", "DAYS"}
    for r in sorted(rows):
        out.append('<row r="%d">' % r)
        for _, c, v in sorted(rows[r]):
            a = 'r="%s%d"' % (c, r)
            if isinstance(v, bool):
                out.append('<c %s t="b"><v>%d</v></c>' % (a, v))
            elif isinstance(v, (int, float)):
                out.append('<c %s><v>%r</v></c>' % (a, v))
            elif v.startswith("="):
                f = re.sub(r"\b([A-Z]+)\(", lambda m: ("_xlfn." if m.group(1) in new else "") + m.group(0), v[1:])
                out.append('<c %s><f>%s</f></c>' % (a, esc(f)))
            else:
                out.append('<c %s t="inlineStr"><is><t xml:space="preserve">%s</t></is></c>' % (a, esc(v)))
        out.append("</row>")
    ns = 'xmlns="http://schemas.openxmlformats.org/'
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("[Content_Types].xml", '<Types %spackage/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/><Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/></Types>' % ns)
        z.writestr("_rels/.rels", '<Relationships %spackage/2006/relationships"><Relationship Id="r1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/></Relationships>' % ns)
        z.writestr("xl/workbook.xml", '<workbook %sspreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><sheets><sheet name="Sheet1" sheetId="1" r:id="r1"/></sheets></workbook>' % ns)
        z.writestr("xl/_rels/workbook.xml.rels", '<Relationships %spackage/2006/relationships"><Relationship Id="r1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/></Relationships>' % ns)
        z.writestr("xl/worksheets/sheet1.xml", '<worksheet %sspreadsheetml/2006/main"><sheetData>%s</sheetData></worksheet>' % (ns, "".join(out)))


def office_csv(path):
    """LibreOffice's values of a file's first sheet, as rows of texts"""
    import csv
    d = T + "/lo"
    os.makedirs(d, exist_ok=True)
    env = dict(os.environ, HOME=T, SAL_USE_VCLPLUGIN="svp")
    subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to",
                    'csv:Text - txt - csv (StarCalc):44,34,76,1,,1033,false,false', "--outdir", d, path],
                   env=env, capture_output=True, timeout=180)
    f = d + "/" + os.path.basename(path).rsplit(".", 1)[0] + ".csv"
    with open(f, newline="", encoding="utf-8") as h:
        return list(csv.reader(h))


def alike(a, b):
    if a == b:
        return True
    try:
        x, y = float(a), float(b)
        return abs(x - y) <= 1e-8 * max(abs(x), abs(y)) or abs(x - y) < 1e-15
    except ValueError:
        pass
    err = {"#VALUE!": ("Err:502", "#VALUE!"), "#NUM!": ("Err:502", "Err:503", "#NUM!", "#VALUE!")}
    return b in err.get(a, ())


def part_sheet():
    rows0 = 1
    cells = {k: v for k, v in DATA.items() if v != ""}
    script = []
    for k, v in cells.items():
        script.append("set %s %s" % (k, "TRUE" if v is True else ("'" if isinstance(v, str) else "") + str(v)))
    for i, f in enumerate(FORMULAS):
        cells["J%d" % (rows0 + i)] = "=" + f + ("*1" if DATES.match(f) else "")
        script.append("set J%d =%s" % (rows0 + i, f))
    script += ["fmt J%d General" % (rows0 + i) for i in range(len(FORMULAS))]
    ask = ["show J%d" % (rows0 + i) for i in range(len(FORMULAS))]
    got = run("sheet", "\n".join(script + ask) + "\n")
    said = got[:len(got) - len(ask)]
    check(not said, "sheet: %d formulas compiled %s" % (len(FORMULAS), said[:3]))
    got = got[len(got) - len(ask):]
    edits = run("sheet", "\n".join(script + ["edit J%d" % (rows0 + i) for i in range(len(FORMULAS))]) + "\n")
    bad = [(f, e) for f, e in zip(FORMULAS, edits) if e != "=" + f and f not in ("1E+20", "0.000001234", "1000000*1000000")]
    check(not bad, "sheet: every formula's text comes back from its byte code as typed %s" % bad[:4])
    if not shutil.which("soffice"):
        print("SKIPPED the comparison with LibreOffice: not installed")
    else:
        xlsx(T + "/f.xlsx", cells)
        lo = office_csv(T + "/f.xlsx")
        bad = []
        for i, f in enumerate(FORMULAS):
            r = lo[rows0 - 1 + i] if rows0 - 1 + i < len(lo) else []
            w = r[9] if len(r) > 9 else ""
            if f in KNOWN:
                w = KNOWN[f]
            if not alike(got[i], w):
                bad.append("%s: ours %s, LibreOffice %s" % (f, got[i], w))
        for b in bad:
            print("  " + b)
        check(not bad, "sheet: %d formulas have LibreOffice's values, %d Excel's where the two differ" % (len(FORMULAS) - len(KNOWN), len(KNOWN)))


def session(lines):
    return run("sheet", "\n".join(lines) + "\n")


def expect(what, lines, want):
    got = session(lines)
    check(got == want, "%s%s" % (what, "" if got == want else ": %s, wanted %s" % (got, want)))


def part_edit():
    expect("edit: a change computes what reads it, down a chain", ["set A1 1", "set A2 =A1+1", "set A3 =A2+1", "set A4 =SUM(A1:A3)",
           "evals", "set A1 10", "show A4", "evals", "set B1 5", "evals"], ["3 7", "33", "3 4", "0 1"])
    expect("edit: a formula entered before what it reads", ["set A1 =B1*2", "set B1 =C1*2", "set C1 4", "show A1"], ["16"])
    expect("edit: a loop is said, and goes when it is broken", ["set A1 =B1", "set B1 =C1+1", "set C1 =A1", "set D1 =A1+1", "show A1",
           "show B1", "show D1", "set C1 5", "show A1", "show D1", "set A5 =A5", "show A5", "set A6 =SUM(A1:A9)", "show A6"],
           ["#CYCLE!", "#CYCLE!", "#CYCLE!", "6", "7", "#CYCLE!", "#CYCLE!"])
    expect("edit: undo and redo, step by step", ["set A1 1", "set A1 2", "set A2 =A1*10", "undo", "undo", "show A1", "redo", "redo", "show A2",
           "undo", "set A1 7", "redo", "show A1", "undo", "undo", "undo", "undo", "all"],
           ["typing", "typing", "1", "typing", "typing", "20", "typing", "nothing", "7", "typing", "typing", "typing", "nothing",
            "sheet Sheet1 0 0"][:12] + ["nothing", "sheet Sheet1 0 0"])
    rows = ["set A1 1", "set A2 2", "set A3 3", "set A4 =SUM(A1:A3)", "set B4 =$A$2+A3", "set C1 =A4"]
    expect("edit: a row put in moves cells and references, undone whole", rows + ["rows 1 1", "edit A5", "edit B5", "edit C1", "show C1",
           "set A2 10", "show C1", "undo", "undo", "edit A4", "edit B4", "show C1"],
           ["=SUM(A1:A4)", "=$A$3+A4", "=A5", "6", "16", "typing", "rows", "=SUM(A1:A3)", "=$A$2+A3", "6"])
    expect("edit: a row taken out", rows + ["rows 1 -1", "edit A3", "edit B3", "show A3", "show B3", "show C1", "undo", "show A4", "show B4", "edit B4", "show A2"],
           ["=SUM(A1:A2)", "=#REF!+A2", "4", "#REF!", "4", "rows", "6", "5", "=$A$2+A3", "2"])
    expect("edit: columns put in and taken out", ["set A1 1", "set B1 2", "set C1 =A1+B1", "set D1 =SUM(A1:C1)", "cols 1 2", "edit E1", "edit F1", "show F1",
           "cols 0 -1", "edit D1", "show E1", "undo", "undo", "edit D1", "show D1"],
           ["=A1+D1", "=SUM(A1:E1)", "6", "=#REF!+C1", "#REF!", "cols", "cols", "=SUM(A1:C1)", "6"])
    expect("edit: a copy moves the references without $, fills an area", ["set A1 1", "set A2 2", "set A3 3", "set B1 =A1*$A$1+A$2", "copy B1:B1 B1:B3",
           "edit B3", "show B3", "copy A1:B1 C5:F6", "edit F6", "edit C5", "undo", "show F6", "show B3"],
           ["=A3*$A$1+A$2", "5", "=E6*$A$1+E$2", "1", "copy", "", "5"])
    expect("edit: a copy off the sheet's edge", ["set B2 =A1", "copy B2:B2 A1:A1", "edit A1", "show A1"], ["=#REF!", "#REF!"])
    expect("edit: cells moved: whoever read them reads them there", ["set A1 1", "set A2 2", "set A3 =A1+A2", "set B1 =A1", "set B2 =SUM(A1:A2)",
           "move A1:A2 C5:C6", "edit A3", "edit B1", "edit B2", "show B2", "show A1", "set C5 10", "show B2", "undo", "undo", "edit B2", "show B2", "show A1",
           "move A1:A3 A2:A4", "edit A4", "show A4", "show A2"],
           ["=C5+C6", "=C5", "=SUM(C5:C6)", "3", "", "12", "typing", "move", "=SUM(A1:A2)", "3", "1", "=A2+A3", "3", "1"])
    rows = ["set A1 Name", "set B1 Age", "set A2 bo", "set B2 30", "set C2 =B2*2", "set A3 Al", "set B3 4", "set C3 =B3*2", "set A4 cy", "set C4 =B4*2",
            "set A5 di", "set B5 30", "set C5 =B5*2+$B$2", "set E9 1"]
    expect("edit: rows sorted by a column, their formulas with them, equal ones in their order, the empty last", rows +
           ["block B3", "sort A2:C5 B1", "show A2", "show A3", "show A4", "show A5", "edit C2", "show C4", "edit C4", "sortdown A2:C5 A1", "show A2", "show B5",
            "undo", "undo", "show A2", "edit C5"],
           ["A1:C5", "Al", "bo", "di", "cy", "=B2*2", "64", "=B4*2+$B$2", "di", "4", "sort", "sort", "bo", "=B5*2+$B$2"])
    expect("edit: several sheets", ["addsheet Data", "set 1!A1 5", "set A1 =Data!A1*2", "show A1", "set 1!A1 6", "show A1", "rename 1 My-data", "edit A1",
           "addsheet First 0", "edit 1!A1", "show 1!A1", "delsheet 2", "edit 1!A1", "show 1!A1", "undo", "show 1!A1", "undo", "undo", "undo", "show A1"],
           ["10", "12", "='My-data'!A1*2", "='My-data'!A1*2", "12", "=#REF!*2", "#REF!", "delsheet", "12", "addsheet", "rename", "typing", "10"])
    expect("edit: typed values", ["set A1 1,234", "set A2 3,5", "set A3 1 234,5", "set A4 12%", "set A5 '007", "set A6 24/12/2026", "set A7 13:45", "set A8 2026-02-30",
           "set A9 true", "set A10 1e3", "set A11 -.5", "set A12 1.2.3", "all"],
           ["sheet Sheet1 12 1", "A1|1234|1234|0", "A2|3.5|3.5|0", "A3|1234.5|1234.5|0", "A4|12%|12%|1", "A5|'007|007|0", "A6|2026-12-24|2026-12-24|2",
            "A7|13:45|13:45|3", "A8|2026-02-30|2026-02-30|0", "A9|TRUE|TRUE|0", "A10|1000|1000|0", "A11|-0.5|-0.5|0", "A12|1.2.3|1.2.3|0"])
    expect("edit: the decimal comma", ["point ,", "set A1 2,5", "set A2 =SUM(A1;1,5)*2", "show A2", "edit A2", "edit A1"], ["8", "=SUM(A1;1,5)*2", "2,5"])
    got = session(["set A1 =" + x for x in ("1+", "SUM(1", "1)", "(", "", "A1:", "\"abc", "1 2", "IF(1)", "ROUND(1,2,3)", "{1,2}", "Nosheet!A1", "XFE1",
                                            "A1048577", "'x", "&", "," )])
    check(len(got) == 14 and all("error -22" in g for g in got) or all("error" in g for g in got), "edit: %d wrong formulas refused with words" % len(got))
    check(session(["set A1 =" + "(" * 60 + "1" + ")" * 60, "show A1", "set A1 =" + "(" * 70 + "1" + ")" * 70]) ==
          ["1", "error -22 The formula is nested too deeply at 64"], "edit: 60 parentheses deep, not 70")
    got = session(["set A1 =1" + "+1" * 4000, "show A1", "set A2 =1" + "+1" * 5000, "set A3 =SUM(" + ",".join(["1"] * 255) + ")", "show A3",
                   "set A4 =SUM(" + ",".join(["1"] * 256) + ")", "set A5 =" + "-" * 200 + "1", "set A6 =" + "-" * 300 + "1"])
    check(got[0] == "4001" and "too long" in got[1] and got[2] == "255" and "255 arguments" in got[3] and len(got) == 5,
          "edit: very long formulas: 4000 additions, 255 arguments, longer ones refused %s" % got[1:])
    n = 20000
    got = session(["set A%d 1" % n, "set A1 =A2+1", "copy A1:A1 A1:A%d" % (n - 1), "show A1"])
    check(got[0] == str(n), "edit: a chain of %d formulas, each waiting for the next: %s" % (n, got[0]))


def part_files():
    f = T + "/a.zsheet"
    lines = ["set A1 1", "set A2 0.1", "set B1 =SUM(A1:A2)*2", "set B2 text", "set C1 =IF(B1>2,\"yes\",\"no\")", "set C2 2026-12-24", "set D5 =1/0",
             "addsheet Other", "set 1!A1 =Sheet1!B1&\"x\"", "set Z500 -12.75", "fmt Z500 #,##0.0 \"kr\"", "set A3 =IFERROR(D5,\"e\")", "set A4 TRUE"]
    a = session(lines + ["all", "save " + f])
    b = session(["load " + f, "all", "set A1 5", "show C1", "show B1", "show 1!A1", "save %s.2" % f])
    check(a == b[:-3] and len(a) > 10, "files: a document saved and read back, the same in every cell (%d lines)" % len(a))
    check(b[-3:] == ["yes", "10.2", "10.2x"], "files: it computes on after it was read %s" % b[-3:])
    size = os.path.getsize(f)
    d = open(f, "rb").read()
    check(d[:4] == b"FORM" and d[8:12] == b"ZSHT" and int.from_bytes(d[4:8], "big") + 8 == size, "files: an IFF FORM ZSHT of %d bytes" % size)
    extra = d[:12] + b"NOTE\0\0\0\3abc\0" + d[12:]
    extra = extra[:4] + (len(extra) - 8).to_bytes(4, "big") + extra[8:]
    open(f + ".x", "wb").write(extra)
    check(session(["load " + f + ".x", "all"]) == a, "files: a chunk nobody knows is passed over")
    cut = 0
    for n in range(0, len(d), 7):
        open(f + ".c", "wb").write(d[:n])
        cut += run("check", "", f + ".c")[0] in ("The document is damaged", "This is not a Sheet document")
    check(cut == len(range(0, len(d), 7)), "files: cut short at %d places, refused each time" % cut)
    n = os.environ.get("ZOFF_FUZZ", "1500")
    r = run("fuzz", "", f, n, "1") + run("fuzz", "", f, n, "2")
    check(len(r) == 2, "files: 2 x " + n + " damaged copies read, computed, rows put in: no crash (%s)" % ", ".join(r))
    c = T + "/t.csv"
    open(c, "w", newline="").write('Name;Price;Date\r\n"Smör; salt";12,50;2026-12-24\r\n"He said ""hi""";1 234,75;007\r\nx;;3.5\r\n')
    expect("csv: semicolons, a decimal comma, quotes, a date, 007", ["csv " + c, "all"],
           ["csv 4", "sheet Sheet1 4 3", "A1|Name|Name|0", "B1|Price|Price|0", "C1|Date|Date|0", "A2|Smör; salt|Smör; salt|0", "B2|12.5|12.5|0",
            "C2|2026-12-24|2026-12-24|1", "A3|He said \"hi\"|He said \"hi\"|0", "B3|1234.75|1234.75|0", "C3|'007|007|0", "A4|x|x|0", "C4|3.5|3.5|0"])
    open(c, "wb").write("a,b\nRäksmörgås,1\n\"two\nlines\",2".encode("latin-1"))
    expect("csv: Latin-1, a line break inside quotes, no last newline", ["csv " + c, "show A2", "show B3", "csvout"],
           ["csv 3", "Räksmörgås", "2", "a,b", "Räksmörgås,1", "\"two", "lines\",2"])
    out = session(["set A1 1.5", "set B1 'a,b", "set A2 '12", "set B2 =A1*2", "set A3 50%", "set C3 2026-12-24", "csvout", "tsv A1:B2"])
    check(out == ["1.5,\"a,b\",", "\"12\",3,", "50%,,2026-12-24", "1.5\ta,b", "12\t3"], "csv: written with quotes only where they are needed %s" % out)
    if shutil.which("soffice"):
        w = T + "/w.csv"
        open(w, "w", newline="").write("\n".join(session(["set A1 1.5", "set B1 'a,b", "set A2 '12", "set B2 =A1*2", "csvout"])))
        lo = office_csv(w)
        check(lo[:2] == [["1.5", "a,b"], ["12", "3"]], "csv: LibreOffice reads what is written %s" % lo[:3])
    open(c, "wb").write(bytes(random.randrange(256) for _ in range(20000)))
    check(session(["csv " + c])[0].startswith("csv"), "csv: 20000 random bytes read")


def part_formulas():
    for seed in (1, 2, 3):
        r = run("formulas", "", "60000", str(seed))
        check(len(r) == 1 and ", 0 wrong" in r[0], "formulas: random texts and random codes: %s" % (r[:3],))


def part_pdf():
    f = T + "/t.pdf"
    r = run("pdf", "", f, "display/ttf/go.ttf", "display/ttf/go-mono.ttf")
    d = open(f, "rb").read()
    check(r == ["3 pages, end 0"] and d[:5] == b"%PDF-", "pdf: three pages written, %d bytes with two fonts" % len(d))
    xref = int(d[d.rindex(b"startxref") + 10:].split()[0])
    rows = d[xref:].split(b"\n")
    n = int(rows[1].split()[1])
    bad = [i for i in range(1, n) if not d[int(rows[2 + i][:10]):].startswith(b"%d 0 obj" % i)]
    check(rows[0] == b"xref" and not bad, "pdf: its table finds every one of %d objects" % (n - 1))
    if shutil.which("pdftotext"):
        t = subprocess.run(["pdftotext", "-layout", f, "-"], capture_output=True, text=True)
        check(t.stdout.count("r\u00e4ksm\u00f6rg\u00e5s (\\)") == 3 and "-1234.50" in t.stdout and not t.stderr,
              "pdf: poppler reads the text back %s" % t.stderr[:200])
        t = subprocess.run(["pdffonts", f], capture_output=True, text=True)
        check(t.stdout.count("CID TrueType") == 2 and t.stdout.count("yes yes yes") == 2 and not t.stderr, "pdf: both fonts embedded as subsets, with Unicode")
    else:
        print("SKIPPED poppler's reading: not installed")
    lines = ["set A%d Row %d" % (i, i) for i in range(1, 121)] + ["set B%d =A%d&\"!\"" % (i, i) for i in range(1, 121)]
    lines += ["set C1 'A long text that goes on over the empty cells at its right", "set D3 -1234.5", "look D3:D3 1 0 C00000 0 #,##0.00", "set M5 far away"]
    session(lines + ["save " + T + "/p.zsheet"])
    r = run("print", "", T + "/p.zsheet", T + "/p.pdf", "0")
    check(r == ["print 0, 2 pages"], "pdf: a sheet of 120 rows and 13 columns fitted on two pages %s" % r)
    if shutil.which("pdftotext"):
        t = subprocess.run(["pdftotext", "-layout", T + "/p.pdf", "-"], capture_output=True, text=True).stdout
        check("goes on over the empty cells" in t and "-1,234.50" in t and "far away" in t and "Row 120!" in t and bool(re.search("2 ?/ ?2", t)), "pdf: the sheet's texts are on its pages")
    if shutil.which("gs"):
        t = subprocess.run(["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=nullpage", f], capture_output=True, text=True)
        check(not t.returncode and not t.stderr and "rror" not in t.stdout, "pdf: Ghostscript draws it without a word %s" % (t.stdout + t.stderr)[:200])


def part_xml():
    f = T + "/t.xml"
    open(f, "w").write('<?xml version="1.0"?>\n<!-- c > -- --><!DOCTYPE a [ <!ENTITY b "c"> ]><a x="1 &lt; 2>" y = \'&#229;&#x1F600;"\' ><b>t&amp;u<![CDATA[<raw>&]]></b><c /><skip z="1"><d/>no</skip>e</a>\n')
    r = run("xml", "", f, "40000")
    want = '<a x=1 < 2> y=\u00e5\U0001f600"><b>\'t&u<raw>&\'</b><c></c><skip z=1>\'no\'</skip>\'e\'</a>'
    check(r == [want, "0", "0 pieces odd"],
          "xml: elements, attributes, entities, CDATA, comments, the same in pieces of 1 to 39 bytes; 40000 damaged copies without harm %s" % r)
    for t, w, what in (("<a>" * 101 + "</a>" * 101, "-7", "101 elements deep refused"), ("<a>" * 100 + "</a>" * 100, "0", "100 are not"), ("<a><b></a></b>", "-22", "tags crossed"),
                       ("<a>&nosuch;</a>", "-22", "an entity nobody declared"), ("<a><b>", "1", "cut short"), ("<a/><b/>", "-22", "two roots"),
                       ("<a x=1/>", "-22", "a value without quotes"), ("", "1", "nothing"), ("<a>&#0;</a>", "-22", "the character 0"), ("<a>x & y</a>", "-22", "a & alone")):
        open(f, "w").write(t)
        r = run("xml", "", f, "0")
        check(r[1:] == [w, "0 pieces odd"], "xml: %s %s" % (what, r[1:]))


# ---------------------------------------------------------------- .xlsx and .ods
RICH = ["set A1 Household & \"budget\" <x>", "set A2   two  spaces ", "set A3 'räka _x000D_ €", "set B1 1.5", "set B2 0.123456789012345678",
        "set B3 =SUM(B1:B2)*2", "set B4 =IF(B1>1,\"yes\",\"no\")", "set C1 2026-12-24", "set C2 13:45", "set C3 2026-12-24 13:45", "set C4 12.5%",
        "set C5 TRUE", "set C6 =1/0", "set C7 =IFNA(#N/A,\"gone\")", "set C8 =XLOOKUP(1.5,B1:B3,A1:A3,\"none\",0)", "set C9 =CONCAT(\"a\",B4,\"[x],;\")",
        "addsheet My~data", "set 1!A1 42", "set 1!Z40 far", "set D1 ='My~data'!A1*2", "set D2 =SUM('My~data'!$A$1:B$2,A:A,3:4)",
        "set D3 -5", "fmt D3 #,##0.00;[Red]-#,##0.00", "set D4 1234.5", "fmt D4 #,##0.00 \"kr\"", "set D5 1234567", "fmt D5 0.00E+00", "set D6 46380",
        "fmt D6 ddd d mmmm yyyy", "set D7 1.5", "fmt D7 [h]:mm:ss", "set D8 0", "fmt D8 0.0;(0.0);\"nil\"", "set D9 -1E-30", "look A5:C5 113 2 0 1D7E3F7 General",
        "look A6:A6 6 3 1C00000 0 General", "look B7:B7 1 1 100FF00 1000000 0.00%", "width 0 200", "width 3 61", "freeze 2 1"]
LOOKS = ["looks A5", "looks C5", "looks A6", "looks B7", "looks D3", "looks D4", "looks D5", "looks D6", "looks D7", "looks D8", "view 0"]


def zipped(path, files):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for n, d in files.items():
            z.writestr(n, d)


REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
FILES_XLSX = {  # by hand: what other programs write and Sheet does not
    "[Content_Types].xml": "<Types/>",
    "_rels/.rels": '<Relationships><Relationship Id="a" Type="%s/officeDocument" Target="/xl/workbook.xml"/></Relationships>' % REL,
    "xl/_rels/workbook.xml.rels": '<Relationships><Relationship Id="r1" Type="%s/worksheet" Target="worksheets/one.xml"/><Relationship Id="r2" Type="%s/worksheet" Target="/xl/worksheets/two.xml"/><Relationship Id="r3" Type="%s/styles" Target="styles.xml"/><Relationship Id="r4" Type="%s/sharedStrings" Target="sharedStrings.xml"/><Relationship Id="r5" Type="%s/theme" Target="theme/theme1.xml"/><Relationship Id="r6" Type="%s/chartsheet" Target="chartsheets/sheet1.xml"/></Relationships>' % ((REL,) * 6),
    "xl/workbook.xml": '<x:workbook xmlns:x="m" xmlns:r="%s"><x:sheets><x:sheet name="A chart" sheetId="9" r:id="r6"/><x:sheet name="First" sheetId="1" r:id="r1"/><x:sheet name="A name of more than thirty-one bytes: åäö [2]" sheetId="2" state="hidden" r:id="r2"/></x:sheets><x:definedNames><x:definedName name="Rate">First!$B$1</x:definedName><x:definedName name="Rows">\'A name of more than thirty-one bytes: åäö [2]\'!$A$1:$A$3</x:definedName><x:definedName name="Below">First!A2</x:definedName><x:definedName name="_xlnm.Print_Area" localSheetId="1">First!$A$1:$B$9</x:definedName></x:definedNames></x:workbook>' % REL,
    "xl/theme/theme1.xml": '<a:theme xmlns:a="t"><a:themeElements><a:clrScheme name="Office"><a:dk1><a:sysClr val="windowText" lastClr="000000"/></a:dk1><a:lt1><a:sysClr val="window" lastClr="FFFFFF"/></a:lt1><a:dk2><a:srgbClr val="44546A"/></a:dk2><a:lt2><a:srgbClr val="E7E6E6"/></a:lt2><a:accent1><a:srgbClr val="4472C4"/></a:accent1></a:clrScheme></a:themeElements></a:theme>',
    "xl/styles.xml": '<styleSheet><numFmts count="1"><numFmt numFmtId="170" formatCode="[$€-407]\\ #,##0.00"/></numFmts><fonts><font><sz val="11"/><color theme="1"/><name val="Calibri"/></font><font><b/><i val="0"/><sz val="11"/><color theme="4" tint="-0.5"/><name val="Calibri"/></font></fonts><fills><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill><fill><patternFill patternType="solid"><fgColor theme="4" tint="0.5"/></patternFill></fill></fills><borders><border/><border><left/><bottom style="medium"><color auto="1"/></bottom></border></borders><cellStyleXfs><xf fontId="1"/></cellStyleXfs><cellXfs><xf numFmtId="0"/><xf numFmtId="14"/><xf numFmtId="170" fontId="1" fillId="2" borderId="1"><alignment horizontal="center" wrapText="1"/></xf><xf numFmtId="12"/></cellXfs><dxfs><dxf><font><b/></font></dxf></dxfs></styleSheet>',
    "xl/sharedStrings.xml": '<sst><si><t>plain</t></si><si><r><rPr><b/></rPr><t xml:space="preserve">two </t></r><r><t>looks</t></r><rPh sb="0" eb="1"><t>NO</t></rPh></si><si><t>line_x000D_\nfeed _x005F_x000D_</t></si></sst>',
    "xl/charts/chart1.xml": "<c/>", "xl/comments1.xml": "<c/>", "xl/vbaProject.bin": "x", "xl/media/image1.png": "x",
    "xl/worksheets/one.xml": '<worksheet><sheetViews><sheetView><pane ySplit="1" state="frozen"/></sheetView></sheetViews><cols><col min="2" max="3" width="20.71"/><col min="4" max="16384" width="9"/></cols><sheetData>'
    '<row r="1"><c r="A1" t="s"><v>0</v></c><c r="B1"><v>28.120000000000001</v></c><c t="s"><v>1</v></c><c r="D1" s="2"><v>2</v></c><c r="E1" s="1"><v>46380</v></c><c r="F1" s="3"><v>0.5</v></c></row>'
    '<row><c r="A2"><f t="shared" ref="A2:A4" si="0">B1*2+$B$1</f><v>84.36</v></c><c r="C2" t="str"><f>UNKNOWN(1)</f><v>kept</v></c><c r="D2" t="e"><f>1/0</f><v>#DIV/0!</v></c><c r="E2"><f t="array" ref="E2:E3">B1:B2*2</f><v>56</v></c></row>'
    '<row r="3"><c r="A3"><f t="shared" si="0"/><v>1</v></c><c r="B3"><f>Rate*2</f><v>56.24</v></c><c r="C3"><f>SUM(Rows)+1</f><v>7</v></c><c r="D3"><f>Below</f><v>3</v></c><c r="E3" t="s"><v>2</v></c></row>'
    '<row r="4" hidden="1"><c r="A4"><f t="shared" si="0"/><v>1</v></c><c r="B4" t="b"><v>1</v></c><c r="C4"><f>_xlfn.IFNA(5,_xlfn.XOR(TRUE,FALSE))</f><v>5</v></c></row></sheetData>'
    '<mergeCells><mergeCell ref="A9:B9"/></mergeCells><conditionalFormatting/><dataValidations><dataValidation/></dataValidations><hyperlinks><hyperlink/></hyperlinks><autoFilter/></worksheet>',
    "xl/worksheets/two.xml": '<worksheet><sheetData><row><c><v>1</v></c></row><row><c><v>2</v></c></row><row><c><v>3</v></c><c r="ZZZZ1"><v>3</v></c><c r="B2000000"><v>3</v></c></row></sheetData></worksheet>',
}
ONS = 'xmlns:office="o" xmlns:table="t" xmlns:text="x" xmlns:style="s" xmlns:fo="f" xmlns:number="n" xmlns:draw="d" xmlns:dc="c" xmlns:calcext="e"'
FILES_ODS = {
    "mimetype": "application/vnd.oasis.opendocument.spreadsheet",
    "content.xml": '<office:document-content %s><office:automatic-styles><number:date-style style:name="N1"><number:day/><number:text>/</number:text><number:month/><number:text> </number:text><number:year number:style="long"/></number:date-style>'
    '<number:currency-style style:name="N2P0" style:volatile="true"><number:number number:decimal-places="2" number:min-integer-digits="1" number:grouping="true"/><number:text> </number:text><number:currency-symbol>kr</number:currency-symbol></number:currency-style>'
    '<number:currency-style style:name="N2"><style:text-properties fo:color="#ff0000"/><number:text>-</number:text><number:number number:decimal-places="2" number:min-integer-digits="1" number:grouping="true"/><number:text> </number:text><number:currency-symbol>kr</number:currency-symbol><style:map style:condition="value()&gt;=0" style:apply-style-name="N2P0"/></number:currency-style>'
    '<style:style style:name="co1" style:family="table-column"><style:table-column-properties style:column-width="1in"/></style:style>'
    '<style:style style:name="ce1" style:family="table-cell" style:data-style-name="N1"><style:text-properties fo:font-weight="bold"/></style:style>'
    '<style:style style:name="ce2" style:family="table-cell" style:parent-style-name="ce1" style:data-style-name="N2"><style:table-cell-properties fo:border="0.06pt solid #000000" fo:border-left="none"/><style:paragraph-properties fo:text-align="end"/></style:style>'
    '</office:automatic-styles><office:body><office:spreadsheet><table:tracked-changes><table:table-cell><text:p>gone</text:p></table:table-cell></table:tracked-changes>'
    '<table:table table:name="One"><table:shapes><draw:frame><draw:object/><draw:image/></draw:frame></table:shapes><table:table-column table:style-name="co1" table:default-cell-style-name="ce1"/><table:table-column table:number-columns-repeated="16383"/>'
    '<table:table-row><table:table-cell office:value-type="date" office:date-value="2026-12-24T06:00:00.5"><office:annotation><dc:creator>x</dc:creator><text:p>a note</text:p></office:annotation><text:p>x</text:p></table:table-cell>'
    '<table:table-cell table:style-name="ce2" office:value-type="currency" office:value="-1234.5"/><table:table-cell office:value-type="string"><text:p> a  b<text:s text:c="2"/><text:span>c</text:span></text:p><text:p>second<text:tab/>x</text:p></table:table-cell>'
    '<table:table-cell table:formula="of:=SUM([$Two.A1:.A3];[.B1])*[Two.$A$1]" office:value-type="float" office:value="-1228.5"/><table:table-cell table:formula="of:=Later*2" office:value-type="float" office:value="4"/></table:table-row>'
    '<table:table-row table:number-rows-repeated="3"><table:table-cell table:number-columns-repeated="2" office:value-type="float" office:value="7"/><table:covered-table-cell/><table:table-cell office:value-type="time" office:time-value="-PT0H00M01S"/></table:table-row>'
    '<table:table-row table:number-rows-repeated="1048000"><table:table-cell table:style-name="ce2" table:number-columns-repeated="16384"/></table:table-row></table:table>'
    '<table:table table:name="Two"><table:table-row><table:table-cell office:value-type="float" office:value="1"/></table:table-row><table:table-row><table:table-cell office:value-type="float" office:value="2"/></table:table-row><table:table-row><table:table-cell office:value-type="float" office:value="3" table:number-columns-spanned="2"/><table:table-cell office:value-type="boolean" office:boolean-value="true"/><table:table-cell table:formula="of:=\'file:///x.ods\'#$A.A1" office:value-type="percentage" office:value="0.5"/><table:table-cell office:value-type="string" calcext:value-type="error"><text:p>#DIV/0 !</text:p></table:table-cell></table:table-row></table:table>'
    '<table:named-expressions><table:named-range table:name="Later" table:cell-range-address="$Two.$A$2" table:base-cell-address="$One.$A$1"/></table:named-expressions></office:spreadsheet></office:body></office:document-content>' % ONS,
}


def part_other():
    if not shutil.which("soffice"):
        print("SKIPPED LibreOffice's side of .xlsx and .ods: not installed")
    first = [x for x in session(RICH + ["all"])]
    looks = session(RICH + LOOKS)
    texts = [x.rsplit("|", 1)[0] for x in first]
    for k in ("xlsx", "ods"):
        f = "%s/x.%s" % (T, k)
        got = session(RICH + ["write " + f])
        check(got == ["write 0 ||0 0"], "%s: written, nothing left out %s" % (k, got))
        got = session(["read " + f, "all"])
        check(got[0] == "read 0 ||0 0" and [x.rsplit("|", 1)[0] for x in got[1:]] == texts,
              "%s: every text, number of 18 digits, date and formula read back (%d lines) %s" % (k, len(texts), [x for x in zip(got[1:], texts) if x[0].rsplit("|", 1)[0] != x[1]][:3]))
        got = session(["read " + f] + LOOKS)[1:]
        check(got[:-1] == looks[:-1] and got[-1].split()[:8] == looks[-1].split()[:8], "%s: looks, formats, widths and panes too %s" % (k, [x for x in zip(got, looks) if x[0] != x[1]][:3]))
        got = session(["set A1 1", "addsheet a:b", "addsheet a?b", "set A2 ='a:b'!A1+'a?b'!A1", "write " + f, "edit A2", "read " + f, "edit A2"])
        check(got == ["write 0 |some sheets' names (changed)|0 0", "='a:b'!A1+'a?b'!A1", "read 0 ||0 0", "=a_b!A1+'a_b~2'!A1"],
              "%s: names of sheets others do not take: changed in the file, with the formulas, and said %s" % (k, got))
    if shutil.which("soffice"):
        session(RICH + ["write %s/x.xlsx" % T, "write %s/x.ods" % T])
        env = dict(os.environ, HOME=T, SAL_USE_VCLPLUGIN="svp")

        def convert(to, f, d):
            os.makedirs(d, exist_ok=True)
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", d, f], env=env, capture_output=True, timeout=180)
        fifteen = [re.sub(r"0\.123456789012345678", "0.123456789012346", x) for x in texts]
        for k in ("xlsx", "ods"):
            f = "%s/x.%s" % (T, k)
            lo = office_csv(f)
            bad = []
            for ref in ("A1", "A2", "B1", "B3", "B4", "C1", "C2", "C3", "C4", "C5", "C6", "C7", "C8", "C9", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "D8"):
                c, r = ord(ref[0]) - 65, int(ref[1:]) - 1
                w = lo[r][c] if r < len(lo) and c < len(lo[r]) else ""
                ours = session(RICH + ["show " + ref])[0]
                if not alike(ours, w):
                    bad.append((ref, ours, w))
            check(not bad, "%s: LibreOffice shows the same in 22 cells %s" % (k, bad[:4]))
            for to in ("xlsx", "ods"):
                convert(to, f, T + "/back" + k)
                g = "%s/back%s/x.%s" % (T, k, to)
                got = session(["read " + g, "all"])
                b = [x.rsplit("|", 1)[0].replace("|=TRUE()|", "|TRUE|") for x in got[1:]]
                odd = [x for x in zip(b, fifteen) if x[0] != x[1]]
                check(got[0] == "read 0 ||0 0" and len(b) == len(fifteen) and not odd, "%s: through LibreOffice to .%s and back: the same cells %s %s" % (k, to, got[0], odd[:3]))
                got = session(["read " + g] + LOOKS)[1:]
                same = lambda s: s.lower().replace("\\", "").replace("\"", "")
                odd = [x for x in zip(got[:-1], looks[:-1]) if same(x[0]) != same(x[1])]
                check(not odd, "%s: ... to .%s: the same looks %s" % (k, to, odd[:3]))
    f = T + "/hand.xlsx"
    zipped(f, FILES_XLSX)
    got = session(["read " + f, "all", "looks D1", "looks E1", "looks F1", "view 0", "rename 1 Two", "edit C3"])
    want = ["read 0 |charts, pictures, comments, merged cells (shown apart), colours by conditions, lists and rules for what is typed, filters, links, "
            "lines broken within cells, hiding (all is shown), macros, looks of parts of a text, some number formats, kinds of lines and grounds, "
            "formulas Sheet cannot compute (their values kept), names for cells (formulas name the cells), page setup, cells outside a sheet, some sheets' names (changed)|3 0",
            "sheet First 4 6", "A1|plain|plain|0", "B1|28.12|28.12|0", "C1|two looks|two looks|0", "D1|2|€ 2.00|2", "E1|2026-12-24|2026-12-24|1", "F1|0.5|0.5|0",
            "A2|=B1*2+$B$1|84.36|0", "C2|kept|kept|0", "D2|=1/0|#DIV/0!|0", "E2|56|56|0", "A3|=B2*2+$B$1|1|0", "B3|=First!$B$1*2|56.24|0",
            "C3|=SUM('A name of more than thirty-one '!$A$1:$A$3)+1|7|0", "D3|3|3|0", "E3|line", "feed _x000D_|line", "feed _x000D_|0",
            "A4|=B3*2+$B$1|1|0", "B4|TRUE|TRUE|0", "C4|=IFNA(5,XOR(TRUE,FALSE))|5|0", "sheet A name of more than thirty-one  3 1", "A1|1|1|0", "A2|2|2|0", "A3|3|3|0"]
    check(got[:len(want)] == want, "xlsx: a file made by hand: shared formulas, names, a prefix, texts in parts, what is left out said %s" % [x for x in zip(got, want) if x[0] != x[1]][:3])
    got = got[len(want):]
    check(got[:3] == ["33 2 1223962 1a1b8e1 [$€-407] #,##0.00", "0 0 0 0 yyyy-mm-dd", "0 0 0 0 General"] and got[3].startswith("1 0 0 0 0 160 160") and got[4] == "=SUM(Two!$A$1:$A$3)+1",
          "xlsx: ... theme colours, a border, a width, a frozen row %s" % got)
    f = T + "/hand.ods"
    zipped(f, FILES_ODS)
    got = session(["read " + f, "all", "looks A1", "looks B1", "view 0", "set 1!A1 10", "show D1", "show E1", "show 1!D3"])
    want = ["read 0 |charts, comments, merged cells (shown apart), formulas Sheet cannot compute (their values kept), names for cells (formulas name the cells), looks of whole rows and columns|1 0",
            "sheet One 4 5", "A1|2026-12-24 06:00|24/12 2026|1", "B1|-1234.5|-1,234.50 kr|2", "C1|a b  c", "second\tx|a b  c", "second\tx|0",
            "D1|=SUM(Two!A1:A3,B1)*Two!$A$1|-1228.5|0", "E1|=Two!$A$2*2|4|0"]
    want += [x for r in (2, 3, 4) for x in ("A%d|1900-01-07|7/1 1900|1" % r, "B%d|7|7|0" % r, "D%d|" % r)]
    want += ["sheet Two 3 4", "A1|1|1|0", "A2|2|2|0", "A3|3|3|0", "B3|TRUE|TRUE|0", "C3|0.5|0.5|0", "D3|"]
    cut = [x[:3] if re.match(r"D[234]\|", x) else x for x in got]
    check(cut[:len(want)] == want, "ods: a file made by hand: repeated rows, a sheet and a name that come later, notes left out %s" % [x for x in zip(cut, want) if x[0] != x[1]][:4])
    got = got[len(want):]
    check(got[0] == "1 0 0 0 d/m yyyy" and got[1] == "177 3 0 0 #,##0.00 \"kr\";[Red]-#,##0.00 \"kr\"" and got[2].split()[4:5] == ["104"] and got[3:] == ["-12195", "4", "#DIV/0!"],
          "ods: ... a currency's two looks, a border on three sides, a width; it computes on %s" % got)
    # ---- files made to harm
    f = T + "/bad.xlsx"

    def says(files, words, what):
        zipped(f, files)
        g = session(["read " + f])[0]
        check(words in g, "hostile: %s: %s" % (what, g[:150]))
    says(dict(FILES_XLSX, **{"xl/worksheets/one.xml": b"<worksheet><sheetData>" + b" " * (20 << 20)}), "enormous", "a sheet of 20 MB of nothing in 20 KB")
    says(dict(FILES_XLSX, **{"xl/sharedStrings.xml": "<sst>" * 5000}), "too deeply", "XML 5000 deep")
    says(dict(FILES_XLSX, **{"xl/worksheets/one.xml": "<worksheet><" + "x" * 100000 + ">"}), "too deeply", "a name of 100000 letters")
    says(dict(FILES_XLSX, **{"xl/worksheets/one.xml": "<worksheet><sheetData><row></sheetData>"}), "damaged", "tags that do not match")
    says(dict(FILES_XLSX, **{"xl/worksheets/one.xml": "<worksheet><sheetData>"}), "cut short", "a sheet that ends in the middle")
    says({k: v for k, v in FILES_XLSX.items() if "one" not in k}, "missing", "a sheet that is not there")
    says({"a.txt": "x"}, "not an Excel", "a zip file of something else")
    odd = '<worksheet><sheetData><row r="99999999999"><c r="A1"><v>1</v></c><c r="A0"><v>1</v></c><c r="A99999999999999"><v>1</v></c><c r="XFE1"><v>1</v></c><c r="-1"><v>1</v></c><c r="A1"><v>2</v></c><c r="B2" s="-5" t="s"><v>99999999999</v></c><c r="B3" s="70000" t="q"/><c r="B4"><f t="shared" si="4000000000"/></c><c r="B5"><f t="shared" si="-7">1</f></c><c r="B6"><v>1e999999999</v></c></row></sheetData></worksheet>'
    says(dict(FILES_XLSX, **{"xl/worksheets/one.xml": odd}), "read 0", "cells at impossible places, numbers past every table")
    rows = lambda n: '<table:table-row table:number-rows-repeated="%d"><table:table-cell office:value-type="float" office:value="1" table:number-columns-repeated="%d"/></table:table-row>' % n
    body = '<office:document-content %s><office:body><office:spreadsheet><table:table table:name="One">%%s</table:table></office:spreadsheet></office:body></office:document-content>' % ONS
    f = T + "/bad.ods"
    says({"mimetype": "x", "content.xml": body % rows((1048576, 16384))}, "not enough memory", "17 thousand million cells in one line")
    says({"mimetype": "x", "content.xml": body % ('<table:table-row table:number-rows-repeated="1000000"/>' * 5000 + rows((2, 2)))}, "read 0", "rows far below the last one")
    says({"mimetype": "x", "content.xml": (body % rows((1, 1))).replace("<table:table ", '<table:table-column table:default-cell-style-name="x"/><table:table-row/><table:table ')}, "read 0", "a column before the first sheet")
    # the directory says a size that is not the data's
    good = {"xlsx": T + "/x.xlsx", "ods": T + "/x.ods"}
    for k, g in good.items():
        session(RICH + ["write " + g])
        d = open(g, "rb").read()
        at = d.index(b"PK\1\2")
        big = d[:at + 24] + b"\xff\xff\xff\x7f" + d[at + 28:]
        open("%s/big.%s" % (T, k), "wb").write(big)
        got = session(["read %s/big.%s" % (T, k)])[0]
        check(got.startswith(("read -", "read 0")), "hostile: %s: a member that says it is 2 GB: %s" % (k, got[:100]))
        bad = []
        lines = []
        for n in range(0, len(d) - 1, max(1, len(d) // 150)):
            open("%s/cut%d.%s" % (T, n, k), "wb").write(d[:n])
            lines.append("read %s/cut%d.%s" % (T, n, k))
        got = session(lines)
        check(len(got) == len(lines) and all(x.startswith("read -") for x in got), "hostile: %s: cut short at %d places, refused each time" % (k, len(lines)))
        n = os.environ.get("ZOFF_FUZZ", "400")
        got = run("zfuzz", "", g, n, "5", "%s/z.%s" % (T, k))
        check(len(got) == 1, "hostile: %s: %s damaged copies of the file: no crash (%s)" % (k, n, got))
        # the XML itself changed, the zip file whole
        src = zipfile.ZipFile(g)
        files = {i: src.read(i) for i in src.namelist()}
        for hand in ({}, FILES_XLSX if k == "xlsx" else FILES_ODS):
            base = {a: (b.encode() if isinstance(b, str) else b) for a, b in (hand or files).items()}
            lines = []
            for i in range(int(n) // 2):
                fs = dict(base)
                nm = random.choice([a for a in fs if a.endswith((".xml", ".rels"))])
                m = bytearray(fs[nm])
                for _ in range(random.randrange(1, 5)):
                    at = random.randrange(len(m))
                    how = random.randrange(4)
                    if how == 0:
                        m[at] = random.choice(b"0123456789<>\"/ -aZ$!:.&;[]")
                    elif how == 1:
                        a, b = sorted((at, min(len(m), at + random.randrange(1, 60))))
                        m[a:b] = m[a:b] * 3
                    elif how == 2:
                        del m[at:at + random.randrange(1, 30)]
                        m = m or bytearray(b"<a/>")
                    else:
                        q = re.compile(rb"\d+").search(m, at)
                        if q:
                            m[q.start():q.end()] = random.choice([b"4294967295", b"-1", b"2147483647", b"0", b"1048577", b"16385", b"1e400"])
                fs[nm] = bytes(m)
                p = "%s/m%d.%s" % (T, i, k)
                with zipfile.ZipFile(p, "w") as z:
                    for a, b in fs.items():
                        z.writestr(a, b)
                lines += ["read " + p, "recalc"]
            got = session(lines)
            check(len(got) == len(lines) // 2, "hostile: %s: %d files with %s XML changed: %d read, no crash" % (k, len(lines) // 2, "a hand-made file's" if hand else "our own", sum("read 0" in x for x in got)))


ALL = {"dec": part_dec, "sheet": part_sheet, "edit": part_edit, "files": part_files, "other": part_other, "formulas": part_formulas, "pdf": part_pdf, "xml": part_xml}
for name, fn in ALL.items():
    if not PARTS or name in PARTS:
        fn()
print("office-host-test: %d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
