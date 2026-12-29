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
                 ("add 999999999999999999 1", "1E18"), ("pow 9 999999", "err 3"), ("pow 2 -100000", "0"), ("pow 0.5 -100000", "err 3"), ("pow -1 1000001", "-1")):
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
# the part `functions` (d127-office.md 24)
MORE = r"""PMT(0.05/12,360,200000)|PMT(0.05/12,360,200000,0,1)|PMT(0,10,1000)|PMT(0.08/12,10,10000,500,1)|FV(0.06/12,10,-200,-500,1)|FV(0,10,-200,-500)|PV(0.08/12,240,500,,0)|PV(0.01,12,-100,-1000,1)|PV(0,12,100)
NPER(0.12/12,-100,-1000,10000,1)|NPER(0.12/12,-100,-1000,10000)|NPER(0,-100,1000)|NPER(0.1,-1,1000)|RATE(48,-200,8000)|RATE(48,-200,8000,0,1)|RATE(360,-1073.64324602427,200000)|RATE(12,-100,1200)|RATE(10,0,-100,200)|RATE(12,-90,1200)|RATE(-1,1,1)
IPMT(0.1/12,1,36,8000)|IPMT(0.1,3,3,8000)|IPMT(0.1/12,5,36,8000,0,1)|IPMT(0.1/12,1,36,8000,0,1)|PPMT(0.1/12,1,24,2000)|PPMT(0.08,10,10,200000)|PPMT(0.1/12,5,36,8000,100,1)|IPMT(0.1,9,3,8000)
CUMIPMT(0.09/12,360,125000,13,24,0)|CUMIPMT(0.09/12,360,125000,1,1,0)|CUMIPMT(0.09/12,360,125000,1,12,1)|CUMPRINC(0.09/12,360,125000,13,24,0)|CUMPRINC(0.09/12,360,125000,1,12,1)|CUMPRINC(0.09/12,360,125000,5,3,0)
NPV(0.1,-10000,3000,4200,6800)|NPV(0.08,G2:G6)+G1|IRR(G1:G6)|IRR(G1:G5)|IRR(G1:G3,-0.4)|IRR(C1:C6)|MIRR(G1:G6,0.1,0.12)|MIRR(G1:G4,0.1,0.14)|XNPV(0.09,H1:H5,I1:I5)|XIRR(H1:H5,I1:I5,0.1)|XIRR(H1:H5,I1:I5)
SLN(30000,7500,10)|SYD(30000,7500,10,1)|SYD(30000,7500,10,10)|DDB(2400,300,3650,1)|DDB(2400,300,120,1,2)|DDB(2400,300,10,2,1.5)|DDB(2400,300,10,10)|DB(1000000,100000,6,1,7)|DB(1000000,100000,6,2,7)|DB(1000000,100000,6,7,7)|DB(1000000,100000,6,3)
EFFECT(0.0525,4)|NOMINAL(0.053543,4)|EFFECT(0,4)|YEARFRAC(DATE(2012,1,1),DATE(2012,7,30))|YEARFRAC(DATE(2012,1,1),DATE(2012,7,30),1)|YEARFRAC(DATE(2012,1,1),DATE(2012,7,30),2)|YEARFRAC(DATE(2012,1,1),DATE(2012,7,30),3)|YEARFRAC(DATE(2012,1,31),DATE(2012,7,31),4)|YEARFRAC(DATE(2020,3,1),DATE(2025,9,30),1)
DAYS360(DATE(2011,1,30),DATE(2011,2,1))|DAYS360(DATE(2011,1,1),DATE(2011,12,31))|DAYS360(DATE(2011,1,1),DATE(2011,12,31),TRUE)|DAYS360(DATE(2011,1,31),DATE(2011,3,31))
DATEDIF(DATE(2001,1,1),DATE(2003,1,1),"Y")|DATEDIF(DATE(2001,6,1),DATE(2002,8,15),"D")|DATEDIF(DATE(2001,6,20),DATE(2002,8,15),"M")|DATEDIF(DATE(2001,6,1),DATE(2002,8,15),"YD")|DATEDIF(DATE(2001,6,20),DATE(2002,8,15),"ym")|DATEDIF(DATE(2001,6,20),DATE(2002,8,15),"MD")
NETWORKDAYS(DATE(2012,10,1),DATE(2013,3,1))|NETWORKDAYS(DATE(2012,10,1),DATE(2013,3,1),K1:K3)|NETWORKDAYS(DATE(2013,3,1),DATE(2012,10,1))|WORKDAY(DATE(2008,10,1),151)*1|WORKDAY(DATE(2012,10,1),60,K1:K3)*1|WORKDAY(DATE(2012,10,1),-7)*1
WEEKNUM(DATE(2012,3,9))|WEEKNUM(DATE(2012,3,9),2)|WEEKNUM(DATE(2012,3,9),21)|WEEKNUM(DATE(2021,1,1),13)|WEEKNUM(DATE(2024,12,30),21)|TIMEVALUE("13:30")*1|TIMEVALUE("x")
STDEV(F1:F6)|STDEVP(F1:F6)|VAR(F1:F6)|VARP(F1:F6)|STDEV.S(F1:F6)|STDEV.P(F1:F6)|VAR.S(A1:A6)|VAR.P(1,2,3)|STDEV(5)|AVEDEV(F1:F6)|DEVSQ(F1:F6)|GEOMEAN(C1:C6)|HARMEAN(C1:C6)|GEOMEAN(A1:A5)|SKEW(F1:F6)|KURT(F1:F6)|SKEW(1,1,1)
TRIMMEAN(F1:F6,0.4)|MODE(F1:F6)|MODE(C1:C6)|MODE.SNGL(3,1,1)|RANK(3,F1:F6)|RANK(3,F1:F6,1)|RANK.EQ(9,F1:F6)|RANK.AVG(3,F1:F6)|RANK(4,F1:F6)|PERCENTILE(F1:F6,0.3)|PERCENTILE.INC(F1:F6,1)|PERCENTILE.EXC(F1:F6,0.3)|PERCENTILE.EXC(F1:F6,0.01)|QUARTILE(F1:F6,1)|QUARTILE.INC(F1:F6,3)|PERCENTRANK(C1:C6,35)|PERCENTRANK(C1:C6,20)|PERCENTRANK(C1:C6,5)
CORREL(C1:C6,F1:F6)|PEARSON(C1:C6,F1:F6)|RSQ(C1:C6,F1:F6)|COVAR(C1:C6,F1:F6)|COVARIANCE.P(C1:C6,F1:F6)|COVARIANCE.S(C1:C6,F1:F6)|SLOPE(F1:F6,C1:C6)|INTERCEPT(F1:F6,C1:C6)|STEYX(F1:F6,C1:C6)|FORECAST(70,F1:F6,C1:C6)|FORECAST.LINEAR(70,F1:F6,C1:C6)|CORREL(C1:C6,F1:F5)|CORREL(A1:A6,C1:C6)
MAXIFS(C1:C6,F1:F6,3)|MAXIFS(C1:C6,F1:F6,">2",B1:B6,"<>date")|MINIFS(C1:C6,F1:F6,">4")|MINIFS(C1:C6,F1:F6,">40")|STANDARDIZE(42,40,1.5)|NORMSDIST(1.333333)|NORMSDIST(-3.5)|NORMSDIST(0)|NORM.S.DIST(1.3,TRUE)|NORM.S.DIST(1.3,FALSE)|NORMDIST(42,40,1.5,TRUE)|NORM.DIST(42,40,1.5,FALSE)|NORMSINV(0.908789)|NORMSINV(0.5)|NORM.S.INV(0.000001)|NORMSINV(1)|NORMINV(0.908789,40,1.5)|NORM.INV(0.1,40,1.5)|CONFIDENCE(0.05,2.5,50)
BINOMDIST(6,10,0.5,FALSE)|BINOM.DIST(6,10,0.5,TRUE)|BINOMDIST(3,10,1,TRUE)|POISSON(2,5,TRUE)|POISSON.DIST(2,5,FALSE)|POISSON(-1,5,TRUE)
T.DIST(2.1,9,TRUE)|T.DIST(-1.3,4,TRUE)|T.DIST(1.5,3,FALSE)|T.DIST(0,5,FALSE)|T.DIST.RT(1.96,60)|T.DIST.2T(1.959999998,60)|TDIST(1.96,60,1)|TDIST(1.96,60,2)|TDIST(-1,5,1)|TDIST(1,5,3)|T.INV(0.75,2)|T.INV(0.025,14.9)|T.INV(0.5,7)|T.INV(1,7)|T.INV.2T(0.546449,60)|TINV(0.05,10)|TINV(1,10)|TINV(0,10)
CHISQ.DIST(0.5,1,TRUE)|CHISQ.DIST(2,3,FALSE)|CHISQ.DIST(0,2,FALSE)|CHISQ.DIST.RT(18.307,10)|CHIDIST(18.307,10)|CHIDIST(18.307,0)|CHISQ.DIST(-1,2,TRUE)|CHISQ.INV(0.93,1)|CHISQ.INV(0,4)|CHISQ.INV(1,4)|CHISQ.INV.RT(0.050001,10)|CHIINV(0.050001,10)|CHIINV(1,10)|CHIINV(0,10)
F.DIST(15.2069,6,4,TRUE)|F.DIST(15.2069,6,4,FALSE)|F.DIST(0,2,4,TRUE)|F.DIST.RT(15.2069,6,4)|FDIST(15.2069,6,4)|FDIST(-1,6,4)|FDIST(1,6,0)|F.INV(0.01,6,4)|F.INV.RT(0.01,6,4)|FINV(0.01,6,4)|FINV(1,6,4)|FINV(1.1,6,4)
FACT(5)|FACT(0)|FACT(20)|FACT(-1)|COMBIN(8,2)|COMBIN(49,6)|COMBIN(3,5)|PERMUT(100,3)|GCD(24,36)|GCD(5,0)|LCM(24,36)|LCM(5,2)|SUMSQ(3,4)|SUMSQ(A1:A6)|QUOTIENT(-10,3)|QUOTIENT(5,0)|MROUND(10,3)|MROUND(-10,-3)|MROUND(1.3,0.2)|MROUND(5,-2)|EVEN(1.5)|EVEN(3)|EVEN(-1)|EVEN(0)|ODD(1.5)|ODD(2)|ODD(-2)|ODD(0)|EVEN(2)|ODD(-1)
DEGREES(PI())|RADIANS(270)|ATAN2(1,1)|ATAN2(-1,-1)|ATAN2(-1,1)|ATAN2(0,-1)|ATAN2(0,0)|SINH(1)|SINH(0.01)|COSH(4)|TANH(-2)|TANH(0.1)|SQRTPI(2)|ERF(0.745)|ERF(1,2)|ERF(-0.3)|ERFC(1)|ERFC(5)|ERFC(-1)|DELTA(5,4)|DELTA(5,5)|GESTEP(5,4)|GESTEP(-5)
DEC2BIN(9,4)|DEC2BIN(-100)|DEC2BIN(512)|DEC2BIN(9,2)|DEC2OCT(58,3)|DEC2OCT(-100)|DEC2HEX(100,4)|DEC2HEX(-54)|DEC2HEX(549755813887)|BIN2DEC("1100100")|BIN2DEC(1111111111)|BIN2DEC(2)|OCT2DEC("54")|OCT2DEC("7777777533")|HEX2DEC("A5")|HEX2DEC("FFFFFFFF5B")|HEX2DEC("3da408b9")|BIN2OCT(1001,3)|BIN2HEX("11111011",4)|HEX2BIN("F",8)|HEX2BIN("FFFFFFFFFF")|HEX2OCT("3B4E")|OCT2BIN(3,3)|OCT2HEX(100,4)
BASE(7,2)|BASE(100,16)|BASE(15,2,10)|DECIMAL("FF",16)|DECIMAL("zap",36)|BITAND(13,25)|BITOR(23,10)|BITXOR(5,3)|BITLSHIFT(4,2)|BITRSHIFT(13,2)|BITLSHIFT(8,-2)|BITAND(-1,1)|ROMAN(499)|ROMAN(3999)|ROMAN(0)|ROMAN(4000)|ARABIC("LVII")|ARABIC("mcmxii")|ARABIC("ABC")
CONVERT(1,"lbm","kg")|CONVERT(68,"F","C")|CONVERT(2.5,"ft","sec")|CONVERT(100,"km","mi")|CONVERT(1,"ly","m")|CONVERT(300,"K","F")|CONVERT(5,"gal","l")|CONVERT(1,"cup","ml")|CONVERT(1,"HP","W")|CONVERT(1,"kWh","J")|CONVERT(100,"km/h","mph")|CONVERT(1,"ha","m2")|CONVERT(1,"yd","cm")|CONVERT(1,"x","cm")|CONVERT(1,"psi","Pa")|CONVERT(3,"day","hr")|CONVERT(1,"Nmi","m")|CONVERT(1,"atm","kPa")|CONVERT(1,"Pa","psi")""".replace("\n", "|").split("|")
MOREDATA = {"G1": -70000, "G2": 12000, "G3": 15000, "G4": 18000, "G5": 21000, "G6": 26000, "H1": -10000, "H2": 2750, "H3": 4250, "H4": 3250, "H5": 2750,
            "I1": 39448, "I2": 39508, "I3": 39751, "I4": 39859, "I5": 39904, "K1": 41235, "K2": 41247, "K3": 41295}
MOREKNOWN = {"RATE(12,-100,1200)": "0", "MROUND(5,-2)": "#NUM!", "QUOTIENT(5,0)": "#DIV/0!", "ATAN2(0,0)": "#DIV/0!", "EFFECT(0,4)": "#NUM!", "SKEW(1,1,1)": "#DIV/0!", "CHISQ.DIST(0,2,FALSE)": "0.5", "MODE(C1:C6)": "#N/A",
             "PERCENTRANK(C1:C6,5)": "#N/A", "CORREL(C1:C6,F1:F5)": "#N/A", "CONVERT(2.5,\"ft\",\"sec\")": "#N/A", "CONVERT(1,\"x\",\"cm\")": "#N/A",
             # the units as they are defined (LibreOffice has older, shorter numbers)
             "CONVERT(1,\"lbm\",\"kg\")": "0.45359237", "CONVERT(1,\"ly\",\"m\")": "9.4607304725808E15", "CONVERT(1,\"HP\",\"W\")": "745.69987158227",
             "CONVERT(1,\"psi\",\"Pa\")": "6894.75729316836", "CONVERT(1,\"atm\",\"kPa\")": "101.325", "CONVERT(1,\"Pa\",\"psi\")": "0.000145037737730209"}
SHOWN = re.compile(r"^(I?PMT|PPMT|FV|PV|RATE|CUM|NPV|M?IRR|SLN|SYD|D?DB|EFFECT|NOMINAL)")      # (LibreOffice shows these as money or percent)
DATES = re.compile(r"^(DATE|TIME|EDATE|EOMONTH|DATEVALUE)\(")


def xlsx(path, cells):
    """a smallest workbook of cells {ref: value or '=formula'}, no results in it: LibreOffice computes them all"""
    esc = lambda t: t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    rows = {}
    for ref, v in cells.items():
        m = re.match(r"([A-Z]+)(\d+)", ref)
        rows.setdefault(int(m.group(2)), []).append((len(m.group(1)), m.group(1), v))
    out = []
    new = {"CONCAT", "TEXTJOIN", "IFS", "SWITCH", "XLOOKUP", "IFNA", "XOR", "ISOWEEKNUM", "DAYS", "MAXIFS", "MINIFS", "BASE", "DECIMAL", "ARABIC",
           "BITAND", "BITOR", "BITXOR", "BITLSHIFT", "BITRSHIFT"}
    for r in sorted(rows):
        out.append('<row r="%d">' % r)
        for _, c, v in sorted(rows[r]):
            a = 'r="%s%d"' % (c, r)
            if isinstance(v, bool):
                out.append('<c %s t="b"><v>%d</v></c>' % (a, v))
            elif isinstance(v, (int, float)):
                out.append('<c %s><v>%r</v></c>' % (a, v))
            elif v.startswith("="):
                f = re.sub(r"\b([A-Z][A-Z0-9.]*)\(", lambda m: ("_xlfn." if m.group(1) in new or "." in m.group(1) else "") + m.group(0), v[1:])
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
    err = {"#VALUE!": ("Err:502", "#VALUE!"), "#NUM!": ("Err:502", "Err:503", "Err:504", "Err:523", "#NUM!", "#VALUE!")}
    return b in err.get(a, ())


def formulas(name, FORMULAS, DATA, KNOWN):
    rows0 = 1
    cells = {k: v for k, v in DATA.items() if v != ""}
    script = []
    for k, v in cells.items():
        script.append("set %s %s" % (k, "TRUE" if v is True else ("'" if isinstance(v, str) else "") + str(v)))
    for i, f in enumerate(FORMULAS):
        cells["Z%d" % (rows0 + i)] = "=" + f + ("*1" if DATES.match(f) else '&""' if SHOWN.match(f) else "")
        script.append("set Z%d =%s" % (rows0 + i, f))
    script += ["fmt Z%d General" % (rows0 + i) for i in range(len(FORMULAS))]
    ask = ["show Z%d" % (rows0 + i) for i in range(len(FORMULAS))]
    got = run("sheet", "\n".join(script + ask) + "\n")
    said = got[:len(got) - len(ask)]
    check(not said, name + ": %d formulas compiled %s" % (len(FORMULAS), said[:3]))
    got = got[len(got) - len(ask):]
    edits = run("sheet", "\n".join(script + ["edit Z%d" % (rows0 + i) for i in range(len(FORMULAS))]) + "\n")
    bad = [(f, e) for f, e in zip(FORMULAS, edits) if e != "=" + f and f not in ("1E+20", "0.000001234", "1000000*1000000")]
    check(not bad, name + ": every formula's text comes back from its byte code as typed %s" % bad[:4])
    if not shutil.which("soffice"):
        print("SKIPPED the comparison with LibreOffice: not installed")
    else:
        xlsx(T + "/f.xlsx", cells)
        lo = office_csv(T + "/f.xlsx")
        bad = []
        for i, f in enumerate(FORMULAS):
            r = lo[rows0 - 1 + i] if rows0 - 1 + i < len(lo) else []
            w = r[25] if len(r) > 25 else ""
            if f in KNOWN:
                w = KNOWN[f]
            if not alike(got[i], w):
                bad.append("%s: ours %s, LibreOffice %s" % (f, got[i], w))
        for b in bad:
            print("  " + b)
        check(not bad, name + ": %d formulas have LibreOffice's values, %d Excel's where the two differ" % (len(FORMULAS) - len(KNOWN), len(KNOWN)))


def part_sheet():
    formulas("sheet", FORMULAS, DATA, KNOWN)
    both_ways("sheet", FORMULAS, DATA, KNOWN)


def both_ways(name, FORMULAS, DATA, KNOWN):
    # other programs' files: written by us, read by LibreOffice; written again by it, read by us
    if shutil.which("soffice"):
        fs = [f for f in FORMULAS if f not in KNOWN and "nosuch" not in f.lower()]        # (an unknown name: a file keeps its value)
        cells = {k: v for k, v in DATA.items() if v != ""}
        script = ["set %s %s" % (k, "TRUE" if v is True else ("'" if isinstance(v, str) else "") + str(v)) for k, v in cells.items()]
        script += ["set Z%d =%s%s" % (i + 1, f, '&""' if SHOWN.match(f) or DATES.match(f) else "") for i, f in enumerate(fs)]
        ask = ["show Z%d" % (i + 1) for i in range(len(fs))]
        edit = ["edit Z%d" % (i + 1) for i in range(len(fs))]
        first = run("sheet", "\n".join(script + ["write %s/fn.xlsx" % T, "write %s/fn.ods" % T] + ask + edit) + "\n")[-2 * len(fs):]
        env = dict(os.environ, HOME=T, SAL_USE_VCLPLUGIN="svp")
        plain = lambda t: t.replace(" ", "").replace("TRUE()", "TRUE").replace("FALSE()", "FALSE").replace("2012,3,9))", "2012,3,9),1)")
        for k in ("xlsx", "ods"):
            lo = office_csv("%s/fn.%s" % (T, k))
            bad = [(f, g, lo[i][25] if len(lo) > i and len(lo[i]) > 25 else "") for i, (f, g) in enumerate(zip(fs, first))]
            bad = [b for b in bad if not alike(b[1], b[2])]
            check(not bad, name + ": LibreOffice's values of our .%s %s" % (k, bad[:6]))
            os.makedirs(T + "/again", exist_ok=True)
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", k, "--outdir", T + "/again", "%s/fn.%s" % (T, k)],
                           env=env, capture_output=True, timeout=180)
            back = run("sheet", "\n".join(["read %s/again/fn.%s" % (T, k), "recalc"] + ask + edit) + "\n")[-2 * len(fs):]
            bad = [(a, b) for a, b in zip(first, back) if not alike(a, b) and plain(a) != plain(b)]
            check(len(back) == len(first) and not bad, name + ": LibreOffice's own .%s of it read back: the same formulas and values %s" % (k, bad[:8]))


# lists in { }, and what SUMPRODUCT does with conditions (d127-office.md 28)
LISTS = r"""SUM({1,2,3})|SUM({1,2;3,4})|SUM({-1,2.5,1000})|SUMPRODUCT(5,2)|COUNTA({"a","b""c",TRUE,#N/A})|MAX({3;9;4})|AVERAGE({1,2;3,6})|{7,8,9}|{"x","y"}&"z"|COUNT({1,"2",TRUE})|SUM({1,2,3}*2)|SUM({1,2,3}*{4,5,6})|SUM({1,2,3}*{10;20})
SUM(-{1,2})|SUM({50,25}%)|SUM({1,2}^{3;2})|SUM({1,2,3}+{1,2})|SUM(LARGE(F1:F6,{1,2,3}))|SUM(SMALL(F1:F6,{1;2}))|SUM(COUNTIF(F1:F6,{3,7}))|SUM(SUMIF(F1:F6,{3,7},C1:C6))|SUM(COUNTIFS(F1:F6,{3,7},C1:C6,"<45"))|SUM(SUMIFS(C1:C6,F1:F6,{3,7}))
MATCH(5,{1,5,9},0)|MATCH("b",{"a","b","c"},0)|MATCH(6,{1,5,9})|MATCH(6,{1;5;9},1)|INDEX({1,2;3,4},2,1)|INDEX({"a","b","c"},3)|SUM(INDEX({1,2;3,4},2,0))|SUM(INDEX({1,2;3,4},0,2))|VLOOKUP(2,{1,"one";2,"two";3,"three"},2,FALSE)|VLOOKUP(25,{0,"F";10,"D";20,"C";30,"A"},2)|HLOOKUP(2,{1,2;"a","b"},2,FALSE)
LOOKUPS({1})|ROWS({1,2;3,4;5,6})|COLUMNS({1,2,3})|OR(A2={1,2,3})|OR(A3={1,2,3})|AND({1,1,0})|MEDIAN({5,3,9})|SUM(LEN({"a","bb","ccc"}))|SUM(ROUND({1.26,2.34},1))|SUM(ABS({-1,-2}))|SUM(1/{1,0})|IFERROR(SUM(1/{1,0}),"none")|TEXTJOIN("-",TRUE,{"a","b";"c","d"})|TEXTJOIN(",",TRUE,LEFT({"apple","pear"},2))
SUMPRODUCT({1,2,3},{4,5,6})|SUMPRODUCT((F1:F6=3)*C1:C6)|SUMPRODUCT(--(F1:F6=3),C1:C6)|SUMPRODUCT((B1:B5="apple")*(C1:C5>5)*C1:C5)|SUMPRODUCT((F1:F6>2)+0)|SUMPRODUCT(C1:C6*F1:F6)|SUMPRODUCT(C1:C6-F1:F6)|SUMPRODUCT(C1:C6/F1:F6)|SUMPRODUCT(-C1:C6)|SUMPRODUCT(C1:C6^2)|SUMPRODUCT(C1:C6%)
SUMPRODUCT(1/COUNTIF(F1:F6,F1:F6))|SUMPRODUCT(LEN(B1:B6))|SUMPRODUCT((LEFT(B1:B5,1)="a")*C1:C5)|SUMPRODUCT(ROUND(D1:D3,0))|SUMPRODUCT((MOD(ROW(C1:C6),2)=0)*C1:C6)|SUMPRODUCT(COLUMN(A1:C1)*{1,1,1})|SUMPRODUCT(MAX(C1:C6)*{1,2})|SUMPRODUCT(SUM(C1:C6))|SUMPRODUCT((MONTH(E1:E4)=1)*1)|SUMPRODUCT(ISNUMBER(A1:A7)*1)
SUMPRODUCT((C1:F1=10)*C2:F6)|SUMPRODUCT((C1:C6>20)*(F1:F6<{4,8}))|SUMPRODUCT((A:A=10)*C:C)|SUMPRODUCT((F:F=3)*C:C)|SUMPRODUCT((B1:B5&"x"="applex")*1)|SUMPRODUCT((C1:C6>20)*(F1:F5<4))|SUMPRODUCT(A1:A6*1)|SUMPRODUCT(SUMIF(F1:F6,F1:F6,C1:C6))|SUMPRODUCT(VLOOKUP({10,30},C1:F6,4,FALSE))|SUMPRODUCT(LARGE(C1:C6,ROW(A1:A3)))
SUM(IF(A1>0,{1,2,3},0))|SUM(IF(A1<0,{1,2,3},C1:C2))|SUM(PERCENTILE(F1:F6,{0.2,0.8}))|SUM(FACT({1,2,3}))|SUM(MAXIFS(C1:C6,F1:F6,{3,7}))|SUM(RANK({3,9},F1:F6))|SUM(BITAND({5,6},4))""".replace("\n", "|").split("|")
LISTS.remove("LOOKUPS({1})")
LISTSKNOWN = {"COUNTA({\"a\",\"b\"\"c\",TRUE,#N/A})": "4", "COUNT({1,\"2\",TRUE})": "1", "SUM({1,2,3}+{1,2})": "#N/A",
              "SUMPRODUCT(ISNUMBER(A1:A7)*1)": "5", "SUMPRODUCT((C1:C6>20)*(F1:F5<4))": "#N/A"}


def part_lists():
    formulas("lists", LISTS, DATA, LISTSKNOWN)
    both_ways("lists", LISTS, DATA, LISTSKNOWN)
    # with a decimal comma: \\ between a row's values
    got = run("sheet", "point ,\nset A1 =SUM({1,5\\2;3\\4})\nset A2 =MATCH(2;{1\\2\\3};0)\nedit A1\nshow A1\nshow A2\n")
    check(got == ["=SUM({1,5\\2;3\\4})", "10,5", "2"], "lists: with a decimal comma %s" % got)
    # refused, with a reason
    for f, why in (("{1,2", "}"), ("{1,2;3}", "as long as"), ("{A1}", "numbers, texts"), ("{}", "numbers, texts"), ("{1,{2}}", "numbers, texts"), ("{-TRUE}", "numbers, texts"),
                   ("SUM({%s})" % ",".join(["70000"] * 40), "too long")):
        got = run("sheet", "set A1 =%s\n" % f)
        check(got and why in " ".join(got), "lists: =%s is refused %s" % (f[:20], got))
    # what a list was computed from changes: computed again
    got = run("sheet", "set A1 1\nset A2 2\nset B1 5\nset B2 6\nset C1 =SUMPRODUCT((A1:A2=2)*B1:B2)\nshow C1\nset A1 2\nshow C1\nset B2 =B1*2\nshow C1\nset B1 7\nshow C1\n")
    check(got == ["6", "11", "15", "21"], "lists: computed again when a cell of it changes %s" % got)


def part_functions():
    formulas("functions", MORE, {**DATA, **MOREDATA}, MOREKNOWN)
    # long lists: against Python's own sums, 40 digits
    vals = [Decimal(random.randrange(-10 ** 7, 10 ** 7)).scaleb(-3) + 5000 for _ in range(900)]
    ys = [v * Decimal("1.7") + random.randrange(-500, 500) for v in vals]
    n = Decimal(len(vals))
    m, my = sum(vals) / n, sum(ys) / n
    ss, sy, sxy = sum((v - m) ** 2 for v in vals), sum((v - my) ** 2 for v in ys), sum((v - m) * (w - my) for v, w in zip(vals, ys))
    sd = (ss / (n - 1)).sqrt()
    z4 = sum(((v - m) / sd) ** 4 for v in vals)
    srt = sorted(vals)
    flow = [Decimal(-90000)] + [Decimal(150 + i % 7) for i in range(899)]
    want = {"STDEV(A1:A900)": sd, "VARP(A1:A900)": ss / n, "AVEDEV(A1:A900)": sum(abs(v - m) for v in vals) / n,
            "SKEW(A1:A900)": n / ((n - 1) * (n - 2)) * sum(((v - m) / sd) ** 3 for v in vals),
            "KURT(A1:A900)": n * (n + 1) / ((n - 1) * (n - 2) * (n - 3)) * z4 - 3 * (n - 1) ** 2 / ((n - 2) * (n - 3)),
            "PERCENTILE(A1:A900,0.25)": srt[224] + (srt[225] - srt[224]) * Decimal("0.75"), "TRIMMEAN(A1:A900,0.1)": sum(srt[45:-45]) / 810,
            "CORREL(A1:A900,B1:B900)": sxy / (ss * sy).sqrt(), "SLOPE(B1:B900,A1:A900)": sxy / ss, "INTERCEPT(B1:B900,A1:A900)": my - m * sxy / ss,
            "STEYX(B1:B900,A1:A900)": ((sy - sxy ** 2 / ss) / (n - 2)).sqrt(), "SUMSQ(A1:A900)": sum(v * v for v in vals),
            "NPV(0.003,C1:C900)": sum(v / Decimal("1.003") ** (i + 1) for i, v in enumerate(flow)), "NPV(IRR(C1:C900,0.01),C1:C900)+1": Decimal(1),
            "RATE(240,-PMT(0.004,240,-250000),250000)": Decimal("0.004"), "XNPV(XIRR(C1:C900,E1:E900),C1:C900,E1:E900)+1": Decimal(1),
            "NORMSDIST(NORMSINV(0.00037))": Decimal("0.00037"), "NORMSDIST(NORMSINV(0.9731))": Decimal("0.9731"),
            "1.0001^20000": Decimal("7.38831727951656068"), "BINOMDIST(5200,10000,0.51,TRUE)": Decimal("0.97781909953631949"), "BINOMDIST(100000,200000,0.5,FALSE)": Decimal("0.0017841218859990199"), "BINOMDIST(50000,100000,0.5,TRUE)": Decimal("0.50126156310709837")}
    # T, chi-squared and F: exact by sums of positive terms (gamma of whole numbers and halves), and the ways back
    pi = Decimal("3.14159265358979323846264338327950288420")
    def gam(k):                         # gamma(k / 2)
        r = pi.sqrt() if k % 2 else Decimal(1)
        for j in range(1 if k % 2 else 2, k, 2):
            r *= Decimal(j) / 2
        return r
    def below(p, q, x, y):              # the incomplete beta of p/2 and q/2 at x, y being 1 - x
        a, b = Decimal(p) / 2, Decimal(q) / 2
        if x > a / (a + b):
            return 1 - below(q, p, y, x)
        s = t = 1 / a
        k = 0
        while t > s * Decimal("1e-30"):
            t *= (a + b + k) * x / (a + k + 1)
            s, k = s + t, k + 1
        return x ** a * y ** b * gam(p + q) / gam(p) / gam(q) * s
    def beyond(f, p, q):
        w = p * f + q
        return below(q, p, q / w, p * f / w)
    def chi(x, k):
        a, x, i = Decimal(k) / 2, x / 2, 1
        s = t = 1 / a
        while t > s * Decimal("1e-30"):
            t *= x / (a + i)
            s, i = s + t, i + 1
        return x ** a * (-x).exp() / gam(k) * s
    for df in (1, 2, 5, 301, 2000):
        for v in ("0.001", "0.7", "1.96", "40"):
            want["T.DIST.2T(%s,%d)" % (v, df)] = beyond(Decimal(v) ** 2, 1, df)
        for r in ("0.6", "1", "1.3"):
            x = Decimal(r) * df
            want["CHISQ.DIST(%s,%d,TRUE)" % (x, df)] = chi(x, df)
        for d2 in (1, 4, 80, 1000):
            for f in ("0.3", "1", "1.1", "50"):
                want["FDIST(%s,%d,%d)" % (f, df, d2)] = beyond(Decimal(f), df, d2)
    for p in ("1E-200", "1E-12", "0.05", "0.5", "0.7", "0.999999"):
        for df in (1, 2, 45, 3000):
            for way in ("T.DIST.2T(TINV(%s,%d),%d)", "T.DIST(T.INV(%s,%d),%d,TRUE)", "CHISQ.DIST(CHISQ.INV(%s,%d),%d,TRUE)", "CHIDIST(CHIINV(%s,%d),%d)",
                        "F.DIST(F.INV(%s,%d,7),%d,7,TRUE)", "FDIST(FINV(%s,%d,700),%d,700)"):
                want[way % (p, df, df)] = Decimal(p)
    script = ["set %s%d %s" % (c, i + 1, v) for c, l in (("A", vals), ("B", ys), ("C", flow), ("E", [40000 + 30 * i for i in range(900)])) for i, v in enumerate(l)]
    script += ["set F%d =%s" % (i + 1, f) for i, f in enumerate(want)] + ["set G%d =TEXT(F%d,\"0.00000000000000E+00\")" % (i + 1, i + 1) for i in range(len(want))]
    got = run("sheet", "\n".join(script + ["show G%d" % (i + 1) for i in range(len(want))]) + "\n")
    off = {}
    for (f, w), g in zip(want.items(), got):
        try:
            e = abs((Decimal(g) - w) / w)
        except ArithmeticError:
            e = Decimal(9)
        if e > (Decimal("1e-6") if "IRR" in f else Decimal("1e-12") if "E-200" in f or w < Decimal("1e-150") else Decimal("2e-13")):
            off[f] = (g, "%.15g" % w)
    check(len(got) == len(want) and not off, "functions: lists of 900 numbers, right to 13 digits %s" % (off or ""))
    expect("functions: without the part they say #NAME?, and the rest goes on", ["nofunctions", "set A1 =STDEV(1,2)", "set A2 =SUM(1,2)", "set A3 =IFERROR(PMT(1,1,1),5)", "show A1", "show A2", "show A3"], ["#NAME?", "3", "5"])
    both_ways("functions", MORE, {**DATA, **MOREDATA}, MOREKNOWN)


def colname(c):
    """0 -> A, 25 -> Z, 26 -> AA"""
    n = ""
    c += 1
    while c:
        c, r = divmod(c - 1, 26)
        n = chr(65 + r) + n
    return n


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
    expect("edit: replaced: texts, numbers, formulas; a wrong formula refused; the ' of a text kept; counted; undone whole",
           ["set A1 Food and food", "set A2 '007", "set A3 1500", "set A4 =SUM(A3:A3)+15", "set A5 =A3*2", "set A6 \u00c5sa", "replace A1:A6 food", "replace A1:A6 FOOD Mat", "show A1",
            "replace A2:A2 0 1", "edit A2", "replace A3:A5 15 20", "edit A3", "edit A4", "show A4", "show A5", "replace A1:A6 A3 (", "edit A4", "edit A5",
            "replace A6:A6 \u00e5 O", "show A6", "replace A6:A6 Osa ", "show A6", "undo", "undo", "undo", "undo", "undo", "edit A2", "edit A3", "undo", "show A1"],
           ["replaced 2, 0 refused", "replaced 2, 0 refused", "Mat and Mat", "replaced 2, 0 refused", "'117", "replaced 2, 0 refused", "2000", "=SUM(A3:A3)+20", "2020", "4000",
            "replaced 0, 2 refused", "=SUM(A3:A3)+20", "=A3*2", "replaced 1, 0 refused", "Osa", "replaced 1, 0 refused", "", "replace", "replace", "replace", "replace", "replace", "'007", "1500", "typing", "Food and food"])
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
    check(run("saved", "") == ["saved state ok"], "files: saved, a step undone and another made: changed, not saved")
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


def part_page():
    """how a sheet is printed: the area, the rows on every page, paper, margins; undone, moved with the rows, in every file"""
    data = ["set A1 Heads", "set B1 Second", "set D1 Aside"] + ["set A%d Row %d!" % (i, i) for i in range(2, 121)] + ["set B%d right%d" % (i, i) for i in range(2, 121)] + ["set D120 Aside!"]
    expect("page: set, undone, done again; the usual is nothing", ["page 0 A2:B9 1-1 20 3", "pages 0", "undo", "pages 0", "redo", "pages 0", "page 0 - - 15 0", "pages 0", "undo", "pages 0"],
           ["A2:B9 1-1 20 3", "page", "usual", "page", "A2:B9 1-1 20 3", "usual", "page", "A2:B9 1-1 20 3"])
    expect("page: rows and columns put in and taken out before, inside, across the ends, all; undone",
           ["page 0 B3:D9 2-3", "rows 1 2", "pages 0", "undo", "cols 2 1", "pages 0", "undo", "rows 1 -4", "pages 0", "undo", "pages 0", "cols 1 -3", "pages 0", "undo", "rows 1 -20", "pages 0", "undo", "pages 0"],
           ["B5:D11 4-5 15 0", "rows", "B3:E9 2-3 15 0", "cols", "B2:D5 1-0 15 0", "rows", "B3:D9 2-3 15 0", "-:- 2-3 15 0", "cols", "usual", "rows", "B3:D9 2-3 15 0"])
    expect("page: whole columns stay whole", ["page 0 A:C", "pages 0", "rows 4 3", "pages 0", "rows 2 -9", "pages 0"], ["A1:C1048576 1-0 15 0"] * 3)
    name = "addsheet It's~a,~B"
    for ext in ("zsheet", "xlsx", "ods"):
        p = "%s/pg.%s" % (T, ext)
        keep = ext != "ods"
        session(data + [name, "set 1!C3 x", "page 0 A2:B100 1-1 %d %d" % ((20, 3) if keep else (15, 0)), "page 1 - 2-4 %d %d" % ((8, 4) if keep else (15, 0)), ("save " if ext == "zsheet" else "write ") + p])
        got = session([("load " if ext == "zsheet" else "read ") + p, "pages 0", "pages 1", "show 1!C3", "show A120"])
        want = ["A2:B100 1-1 20 3", "-:- 2-4 8 4"] if keep else ["A2:B100 1-1 15 0", "-:- 2-4 15 0"]
        check(got[-4:] == want + ["x", "Row 120!"], "page: kept in a .%s, a sheet's name with ' and , too %s" % (ext, got[-5:]))
        if ext != "zsheet" and shutil.which("soffice"):
            got = "ods" if ext == "xlsx" else "xlsx"
            env = dict(os.environ, SAL_USE_VCLPLUGIN="svp", LC_ALL="C.UTF-8")
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", got, "--outdir", T + "/pgo", p], env=env, capture_output=True, timeout=180)
            got = session(["read %s/pgo/pg.%s" % (T, got), "pages 0", "pages 1"])[-2:]
            check([x.split()[:2] for x in got] == [["A2:B100", "1-1"], ["-:-", "2-4"]], "page: .%s through LibreOffice into its other kind: %s" % (ext, got))
    if not shutil.which("pdftotext"):
        return
    def pages(cmds, land="0", more=()):
        session(data + list(more) + cmds + ["save %s/pp.zsheet" % T])
        r = run("print", "", T + "/pp.zsheet", T + "/pp.pdf", land)
        info = subprocess.run(["pdfinfo", T + "/pp.pdf"], capture_output=True, text=True).stdout
        return r, subprocess.run(["pdftotext", "-layout", T + "/pp.pdf", "-"], capture_output=True, text=True).stdout.split("\f")[:-1], re.search(r"Page size: *(\S+) x (\S+)", info).groups()
    r, t, size = pages(["page 0 A2:B100 1-1 15 0"])
    rows = [[int(x) for x in re.findall(r"Row (\d+)!", p)] for p in t]
    check(len(t) > 1 and all("Heads" in p and "Second" in p for p in t) and not any("Aside" in p for p in t) and sum(rows, []) == list(range(2, 101)) and size[0].startswith("595"),
          "page: the area only, each row once, its headings on every page: %s %s" % (r, [len(x) for x in rows]))
    r, t, size = pages(["page 0 - 1-3 15 3", "hide A2 A2", "hide A50 A59"])
    rows = [[int(x) for x in re.findall(r"Row (\d+)!", p)] for p in t]
    check(all("Heads" in p for p in t) and all(x[0] == 3 for x in rows) and
          sorted(x for p in rows for x in p if x != 3) == [x for x in range(4, 121) if not 50 <= x < 60] and size == ("792", "612"), "page: Letter on its side, hidden rows out, 3 rows on top: %s %s" % (size, r))
    r, t, size = pages(["page 0 - 1-90 15 0"])
    rows = [int(x) for p in t for x in re.findall(r"Row (\d+)!", p)]
    check(set(rows) == set(range(2, 121)), "page: more heading rows than fit: every row is still there: %s" % r)
    wide = ["set %s1 col%d" % (c, i) for i, c in enumerate("EFGHIJKLMNOP")]
    n = [len(pages(["page 0 - - 15 %d" % fl], more=wide)[1]) for fl in (0, 4)]
    check(n[1] > n[0], "page: full size takes more pages than fitted: %s" % n)
    words = "alpha beta gamma delta epsilon zeta eta theta iota kappa"
    tall = [x for i in range(3, 121, 3) for x in ("set C%d %s%d" % (i, words, i), "look C%d 8 0 0 0 General" % i)]
    was = len(t)
    r, t, size = pages(["page 0 - 1-1 15 0", "high 5 6"], more=tall)
    rows = [int(x) for p in t for x in re.findall(r"Row (\d+)!", p)]
    ends = [int(x) for p in t for x in re.findall(r"kappa(\d+)", p)]
    check(rows == list(range(2, 121)) and ends == list(range(3, 121, 3)) and not any("alpha beta gamma delta" in p for p in t) and len(t) > was and all("Heads" in p for p in t),
          "page: broken texts whole, their rows higher, each once: %s, %d rows, %d ends" % (r, len(rows), len(ends)))
    r, t, size = pages(["page 0 F200:G300 - 15 0"])
    check(len(t) == 1 and "Row" not in t[0], "page: an area with nothing in it is one empty page: %s" % r)


def part_names():
    """names for cells: typed, shown, moved with their cells, changed, taken away, undone, in every file"""
    data = ["set A1 1", "set A2 2", "set A3 3", "set B1 0.25"]
    expect("names: a formula takes a name for its cells and shows it", data + ["name A1:A3 Food", "name B1 Rate", "names", "set C1 =sum(food)*RATE", "show C1", "edit C1", "set A2 12", "show C1"],
           ["Food 0!A1:A3, Rate 0!B1:B1", "1.5", "=SUM(Food)*Rate", "4"])
    expect("names: waited for: #NAME? becomes the cells when the name comes, and back at an undo", data + ["set C1 =SUM(Food)+1", "show C1", "name A1:A3 Food", "show C1", "undo", "show C1", "edit C1", "redo", "show C1"],
           ["#NAME?", "7", "name", "#NAME?", "=SUM(Food)+1", "name", "7"])
    expect("names: other cells get it: the formulas follow", data + ["name A1:A3 Food", "set C1 =SUM(Food)", "name A1:A2 Food", "show C1", "edit C1", "names", "name B1 Food", "show C1", "edit C1", "undo", "undo", "show C1", "names"],
           ["3", "=SUM(Food)", "Food 0!A1:A2", "0.25", "=SUM(Food)", "name", "name", "6", "Food 0!A1:A3"])
    expect("names: a new name for the same cells; none: the cells stand there", data + ["name A1:A3 Food", "set C1 =SUM(Food)", "name A1:A3 Meals", "edit C1", "name A1:A3", "edit C1", "show C1", "names", "undo", "edit C1"],
           ["=SUM(Meals)", "=SUM(Sheet1!$A$1:$A$3)", "6", "none", "name", "=SUM(Meals)"])
    expect("names: with rows, columns, a block moved, a sheet before it; gone with their cells", data + ["name A1:A3 Food", "name B1 Rate", "set C5 =SUM(Food)*Rate", "rows 1 2", "names", "show C7", "edit C7", "move A1:A5 E1",
                                                                                                        "names", "edit C7", "cols 1 -1", "names", "edit B7", "undo", "names", "show C7"],
           ["Food 0!A1:A5, Rate 0!B1:B1", "1.5", "=SUM(Food)*Rate", "Food 0!E1:E5, Rate 0!B1:B1", "=SUM(Food)*Rate", "Food 0!D1:D5", "=SUM(Food)*#REF!", "cols", "Food 0!E1:E5, Rate 0!B1:B1", "1.5"])
    got = session(data + ["name A1:A3 %s" % n for n in ("TAX1", "R", "r1c1", "c", "TRUE", "1a", "a-b", "a b"[:1] + "!", "x" * 32)] + ["names", "name A1:A3 Räksmörgås_2.b", "set C1 =SUM(RÄKSMÖRGÅS_2.B)", "edit C1"])
    check(got[:9] == ["error -22"] * 9 and got[9:] == ["none", "=SUM(Räksmörgås_2.b)"], "names: what is no name is refused %s" % got)
    for ext in ("zsheet", "xlsx", "ods"):
        p = "%s/nm.%s" % (T, ext)
        session(data + ["addsheet It's~a", "set 1!A1 40", "name A1:A3 Food", "name 1!A1 Åre", "name B1 Unused", "set C1 =SUM(Food)*Åre", "page 0 A1:C9 1-1", ("save " if ext == "zsheet" else "write ") + p])
        got = session([("load " if ext == "zsheet" else "read ") + p, "names", "edit C1", "show C1", "pages 0"])
        check(got[-4:] == ["Food 0!A1:A3, Åre 1!A1:A1, Unused 0!B1:B1", "=SUM(Food)*Åre", "240", "A1:C9 1-1 15 0"] and "names" not in got[0], "names: kept in a .%s %s" % (ext, got))
        if ext != "zsheet" and shutil.which("soffice"):
            to = "ods" if ext == "xlsx" else "xlsx"
            env = dict(os.environ, SAL_USE_VCLPLUGIN="svp", LC_ALL="C.UTF-8")
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", T + "/nmo", p], env=env, capture_output=True, timeout=180)
            got = session(["read %s/nmo/nm.%s" % (T, to), "names", "edit C1", "recalc", "show C1"])
            check(len(got) > 3 and sorted(got[1].split(", ")) == ["Food 0!A1:A3", "Unused 0!B1:B1", "Åre 1!A1:A1"] and "=SUM(Food)*Åre" in got and got[-1] == "240", "names: .%s through LibreOffice into its other kind %s" % (ext, got))
    r = run("fuzz", "", T + "/nm.zsheet", "20000", "5")
    check(bool(r), "names: 20000 damaged copies of a document with names and a page setup, no harm: %s" % r)


def part_wrap():
    """texts broken into lines, rows' heights: the breaks, undone, moved with the rows, in every file, damaged files"""
    one = ["set A1 the quick brown fox", "wrap A1 9", "wrap A1 10", "wrap A1 5", "wrap A1 3", "wrap A1 1"]
    expect("wrap: at the spaces, a long word by its letters", one,
           ["the quick|brown fox|", "the quick|brown fox|", "the|quick|brown|fox|", "the|qui|ck|bro|wn|fox|", "t|h|e|q|u|i|c|k|b|r|o|w|n|f|o|x|"])
    expect("wrap: its own breaks, empty lines, accents, spaces at the end", ["set A1 one~~two three~", "breaks A1", "wrap A1 5", "set A2 \u00e5\u00e4\u00f6\u00e5\u00e4\u00f6 \u00f6l", "wrap A2 4", "set A3 ab   ", "wrap A3 2"],
           ["one||two|three|", "\u00e5\u00e4\u00f6\u00e5|\u00e4\u00f6|\u00f6l|", "ab|"])
    expect("wrap: heights by hand: undone, moved with the rows, gone with them and back", ["high 3 4", "high 5 2", "heights 0", "undo", "heights 0", "redo", "rows 0 2", "heights 0", "rows 3 3", "heights 0", "rows 7 -2", "heights 0", "undo", "heights 0", "high 8 99", "heights 0", "high 8 0", "heights 0"],
           ["3:4 5:2", "high", "3:4", "high", "5:4 7:2", "8:4 10:2", "8:2", "rows", "8:4 10:2", "8:30 10:2", "10:2"])
    cells = ["set A1 a long text that is broken into lines", "look A1 8 0 0 0 General", "set B1 two~lines", "breaks B1", "look B1 9 3 0 1fff2c4 General", "set C1 whole", "look C1 0 2 0 0 General", "set A3 x",
             "high 1 3", "high 4 2", "high 5 2", "high 6 1", "high 9 30", "hide A5 A6"]
    ask = ["looks A1", "looks B1", "looks C1", "edit B1", "heights 0"]
    want = ["8 0 0 0 General", "9 3 0 1fff2c4 General", "0 2 0 0 General", "two", "lines", "1:3 4:2 5:2 6:1 9:30"]
    for ext in ("zsheet", "xlsx", "ods"):
        p = "%s/wr.%s" % (T, ext)
        session(cells + [("save " if ext == "zsheet" else "write ") + p])
        got = session([("load " if ext == "zsheet" else "read ") + p] + ask)
        check(got[-6:] == want and (ext == "zsheet" or got[0].startswith("read 0 ||")), "wrap: kept in a .%s %s" % (ext, got))
        if ext != "zsheet" and shutil.which("soffice"):
            to = "ods" if ext == "xlsx" else "xlsx"
            env = dict(os.environ, SAL_USE_VCLPLUGIN="svp", LC_ALL="C.UTF-8")
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-wrap" % T, "--headless", "--convert-to", to, "--outdir", T + "/wro", p], env=env, capture_output=True, timeout=180)
            got = session(["read %s/wro/wr.%s" % (T, to)] + ask)
            check(got[-6:] == want and "lines broken" not in got[0] and "row heights" not in got[0], "wrap: .%s through LibreOffice into its other kind %s" % (ext, got))
    session(cells + ["save %s/wrf.zsheet" % T])
    r = run("fuzz", "", T + "/wrf.zsheet", "20000", "11")
    check(bool(r), "wrap: 20000 damaged copies, no harm: %s" % r)


def part_series():
    def s(name, first, area, cells, want, *more):
        """the first cells typed from A1 down, the area filled, then what the cells show"""
        cmds = ["set A%d %s" % (i + 1, t) for i, t in enumerate(first)] + ["series " + area] + ["show A%d" % i for i in cells]
        expect("series: " + name, cmds + list(more[0] if more else []), want + list(more[1] if more else []))
    s("one number counts on, undone whole", ["5"], "A1:A4", [2, 3, 4], ["series 3", "6", "7", "8"], ["undo", "show A2", "show A1"], ["series", "", "5"])
    s("two numbers give the step, decimals exact", ["0.1", "0.3"], "A1:A5", [3, 4, 5], ["series 3", "0.5", "0.7", "0.9"])
    s("downwards below zero", ["2", "0"], "A1:A4", [3, 4], ["series 2", "-2", "-4"])
    s("no even step: repeated", ["1", "2", "9"], "A1:A7", [4, 5, 6, 7], ["series 4", "1", "2", "9", "1"])
    s("a date by days, over the year's end", ["2026-12-30"], "A1:A4", [2, 3, 4], ["series 3", "2026-12-31", "2027-01-01", "2027-01-02"])
    s("dates by weeks", ["2026-12-20", "2026-12-27"], "A1:A3", [3], ["series 1", "2027-01-03"])
    s("dates by months, the last day where a month is shorter", ["2027-12-31", "2028-01-31"], "A1:A6", [3, 4, 5, 6], ["series 4", "2028-02-29", "2028-03-31", "2028-04-30", "2028-05-31"])
    s("from a short month on", ["2027-01-30", "2027-02-28"], "A1:A4", [3, 4], ["series 2", "2027-03-30", "2027-04-30"])
    s("dates by years", ["2026-06-01", "2027-06-01"], "A1:A4", [3, 4], ["series 2", "2028-06-01", "2029-06-01"])
    s("dates by months backwards", ["2027-03-15", "2027-02-15"], "A1:A5", [3, 5], ["series 3", "2027-01-15", "2026-11-15"])
    s("months", ["Nov"], "A1:A4", [2, 3, 4], ["series 3", "Dec", "Jan", "Feb"])
    s("months, May is short and whole", ["apr", "may"], "A1:A4", [3, 4], ["series 2", "jun", "jul"])
    s("every second month, whole and in capitals", ["OCTOBER", "DECEMBER"], "A1:A4", [3, 4], ["series 2", "FEBRUARY", "APRIL"])
    s("weekdays", ["Saturday"], "A1:A4", [2, 3, 4], ["series 3", "Sunday", "Monday", "Tuesday"])
    s("a text with a number, its zeros kept", ["Item 08"], "A1:A4", [2, 3, 4], ["series 3", "Item 09", "Item 10", "Item 11"])
    s("the text's step", ["Week 2", "Week 4"], "A1:A4", [3, 4], ["series 2", "Week 6", "Week 8"])
    s("a number below 0 in a text: it ends there", ["Lap 2", "Lap 1"], "A1:A6", [3, 4], ["series -34", "Lap 0", ""])
    s("other texts repeated", ["yes", "no"], "A1:A5", [3, 4, 5], ["series 3", "yes", "no", "yes"])
    s("a long number at the end is no number to count", ["x1234567890"], "A1:A2", [2], ["series 1", "x1234567890"])
    s("formulas go along", ["1", "=A1*2"], "A2:A4", [3, 4], ["series 2", "4", "8"])
    s("nothing to begin with, nothing empty", [], "A1:A3", [1], ["series 0", ""], ["set B1 1", "set B2 2", "series B1:B2", "show B2"], ["series 0", "2"])
    s("the cells after an empty one are written over too", ["1", "2"], "A1:A3", [3], ["series 1", "3"], ["set B1 1", "set B3 77", "series B1:B4", "show B3"], ["series 3", "3"])
    expect("series: along the rows, each its own; a look goes along", ["set A1 Mon", "set A2 10", "set B2 20", "fmt A2 #,##0.00", "series A1:D2 right", "show D1", "show C2", "show D2"], ["series 5", "Thu", "30.00", "40"])
    expect("series: rows a filter hides are passed over", ["set A1 n", "set B1 k", "set A2 1", "set B2 x", "set B3 y", "set B4 x", "autofilter A1:B4", "filter 0 B list x", "series A2:A4", "show A3", "show A4"],
           ["A1:B4", "series 1", "", "2"])
def part_merge():
    """cells that are one: made, taken apart, copied, moved, with rows and columns, sorted never, in every file"""
    expect("merge: one text stays, the first there is; undone, done again", ["set B2 title", "set C3 gone", "set D9 =B2", "merge B2:D3", "merged 0", "show B2", "show C3", "undo", "merged 0", "show C3", "redo", "merged 0", "apart C2", "merged 0", "show D9"],
           ["B2:D3", "title", "", "merge", "none", "gone", "merge", "B2:D3", "none", "title"])
    expect("merge: an empty first cell takes the text, a formula that reads it follows", ["set B1 7", "set D5 =B1+1", "merge A1:C2", "show A1", "edit D5", "show D5"], ["7", "=A1+1", "8"])
    expect("merge: over others takes them in; one cell, whole columns: refused", ["merge A1:B2", "merge D4:E5", "merge B2:D4", "merged 0", "merge A9", "merge A:B", "merged 0"], ["B2:D4", "error -22", "error -22", "B2:D4"])
    expect("merge: rows and columns put in and taken out: moved, grown, shrunk, gone; undone",
           ["merge B3:C4", "rows 0 2", "merged 0", "cols 2 1", "merged 0", "rows 5 -1", "merged 0", "cols 2 -2", "merged 0", "undo", "undo", "merged 0", "rows 4 -2", "merged 0", "undo", "merged 0"],
           ["B5:C6", "B5:D6", "B5:D5", "none", "cols", "rows", "B5:D6", "none", "rows", "B5:D6"])
    expect("merge: copied along, twice; one cell goes into one that is there; more take it away",
           ["set A1 x", "merge A1:B1", "copy A1:B2 D1:G2", "merged 0", "show F1", "set A9 y", "copy A9 D1:E1", "show D1", "show E1", "merged 0", "copy A8:B9 D1:E2", "merged 0", "undo", "merged 0"],
           ["A1:B1 D1:E1 F1:G1", "x", "y", "", "A1:B1 D1:E1 F1:G1", "A1:B1 F1:G1", "copy", "A1:B1 D1:E1 F1:G1"])
    expect("merge: moved, over itself, to another sheet, what lies in the way gone; undone",
           ["addsheet Two", "set A1 x", "merge A1:B2", "merge D1:E1", "move A1:B2 B2", "merged 0", "move B2:C3 D1", "merged 0", "move D1:E2 1!A5", "merged 0", "merged 1", "show 1!A5", "undo", "undo", "undo", "merged 0", "merged 1"],
           ["B2:C3 D1:E1", "D1:E2", "none", "A5:B6", "x", "move", "move", "move", "A1:B2 D1:E1", "none"])
    expect("merge: a sort of them is refused", ["set A1 2", "set A2 1", "set A3 0", "merge A2:B2", "sort A1:B3 A1", "show A1", "apart A1:B3", "sort A1:B3 A1", "show A1"], ["error -22", "2", "0"])
    cells = ["set A1 over all", "merge A1:D1", "look A1:D1 0 2 0 1fff2c4 General", "set A2 down", "merge A2:A5", "set B2 1", "set C3 in one", "merge C3:D4", "set F9 last", "merge F9:G12", "addsheet B", "set 1!B2 b", "merge 1!B2:C2"]
    ask = ["merged 0", "merged 1", "show A1", "show A2", "show C3", "show B2", "looks A1", "show 1!B2"]
    want = ["A1:D1 A2:A5 C3:D4 F9:G12", "B2:C2", "over all", "down", "in one", "1", "0 2 0 1fff2c4 General", "b"]
    for ext in ("zsheet", "xlsx", "ods"):
        p = "%s/mg.%s" % (T, ext)
        got = session(cells + [("save " if ext == "zsheet" else "write ") + p])
        got = got + session([("load " if ext == "zsheet" else "read ") + p] + ask)
        check(got[-8:] == want and not any("merged cells" in x for x in got), "merge: kept in a .%s %s" % (ext, got))
        if ext != "zsheet" and shutil.which("soffice"):
            to = "ods" if ext == "xlsx" else "xlsx"
            env = dict(os.environ, SAL_USE_VCLPLUGIN="svp", LC_ALL="C.UTF-8")
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-merge" % T, "--headless", "--convert-to", to, "--outdir", T + "/mgo", p], env=env, capture_output=True, timeout=180)
            got = session(["read %s/mgo/mg.%s" % (T, to)] + ask)
            check([" ".join(sorted(x.split())) if ":" in x else x for x in got[-8:]] == want and "merged" not in got[0], "merge: .%s through LibreOffice into its other kind %s" % (ext, got))
    for seed in ("1", "2", "3"):
        got = session(["set A1 1", "set C4 t", "set D6 =A1+1", "addsheet T", "merge B2:C3", "storm 6000 " + seed])
        check(got == ["storm ok, undone whole, enough of them"], "merge: 6000 random steps, storm %s %s" % (seed, got))
    session(cells + ["save %s/mgf.zsheet" % T])
    r = run("fuzz", "", T + "/mgf.zsheet", "20000", "13")
    check(bool(r), "merge: 20000 damaged copies, no harm: %s" % r)
    r = run("print", "", T + "/mgf.zsheet", T + "/mg.pdf", "0")
    if shutil.which("pdftotext"):
        t = subprocess.run(["pdftotext", "-layout", T + "/mg.pdf", "-"], capture_output=True, text=True).stdout
        check(all(t.count(x) == 1 for x in ("over all", "down", "in one", "last")), "merge: printed, each text once %s" % r)

def part_rules():
    """colours by a condition: what is seen, its order, undone, moved with rows and columns, in every file"""
    data = ["set A1 5", "set A2 -3", "set A3 Late again", "set A4 2026-12-24", "set A5 =A1*2", "set B1 yes"]
    expect("rules: seen while they hold, the newest first, live, undone", data + ["rule A1:A9 0 1F8D4D0 <0", "seen A1", "seen A2", "set A1 -9", "seen A1", "seen A5", "seen A9", "seen B1", "rule A1:A3 1B00020 0 <=-3", "seen A2", "seen A5", "undo", "seen A2"],
           ["0 0", "0 1f8d4d0", "0 1f8d4d0", "0 1f8d4d0", "0 0", "0 0", "1b00020 0", "0 1f8d4d0", "rule", "0 1f8d4d0"])
    expect("rules: texts, a part of a text, empty cells, a day", data + ["rule A1:B9 0 1000001 *late*", "rule B1:B9 0 1000002 yes", "rule A4 0 1000003 >=2026-12-24", "rule B3:B4 0 1000004 =", "seen A3", "seen B1", "seen A4", "seen B3", "seen B5", "seen A1"],
           ["0 1000001", "0 1000002", "0 1000003", "0 1000004", "0 0", "0 0"])
    expect("rules: the same condition again changes its colour; nothing takes away what touches", ["rule A1:A9 0 1000001 >1", "rule A1:A9 0 1000002 >1", "rules 0", "rule C1:C2 0 1000003 >1", "rule A9:B9 0 0", "rules 0", "undo", "rules 0"],
           ["A1:A9 >1 0 1000002", "C1:C2 >1 0 1000003", "rule", "C1:C2 >1 0 1000003, A1:A9 >1 0 1000002"])
    expect("rules: with rows and columns, gone with them, undone", ["rule B3:C9 0 1000001 >1", "rule A1:A2 0 1000002 <1", "rows 0 2", "rules 0", "cols 0 -1", "rules 0", "undo", "undo", "rules 0", "rows 2 -20", "rules 0"],
           ["A3:A4 <1 0 1000002, B5:C11 >1 0 1000001", "A5:B11 >1 0 1000001", "cols", "rows", "A1:A2 <1 0 1000002, B3:C9 >1 0 1000001", "A1:A2 <1 0 1000002"])
    got = session(["rule A1:A2 0 1000001 %s" % ("x" * 63), "rules 0", "rule A1:A2 0 1000001 %s" % ("x" * 62), "rules 0"])
    check(got[0].startswith("error -") and got[1] == "none" and got[2].startswith("A1:A2 =xxx"), "rules: a condition too long is refused %s" % got[:2])
    want = "A1:A9 <0 0 1f8d4d0, B1:B9 =*late \"x\" & co* 1b00020 1fff2c4, C1:C9 =say \"hi\" 0 1dcefd6, D1:D9 >=2.5 0 1000005, E1:E9 <> 0 1000006, F1:F9 <>7 0 1000007"
    cmds = ["rule F1:F9 0 1000007 <>7", "rule E1:E9 0 1000006 <>", "rule D1:D9 0 1000005 >=2.5", 'rule C1:C9 0 1DCEFD6 say "hi"', 'rule B1:B9 1B00020 1FFF2C4 *late "x" & co*', "rule A1:A9 0 1F8D4D0 <0"]
    for ext in ("zsheet", "xlsx", "ods"):
        p = "%s/cr.%s" % (T, ext)
        c = [x if ext == "zsheet" else x.replace('late "x" & co', "late & co") for x in cmds]
        w = want if ext == "zsheet" else want.replace('late "x" & co', "late & co")
        session(["set A1 -1"] + c + ["page 0 A1:C9 1-1", ("save " if ext == "zsheet" else "write ") + p])
        got = session([("load " if ext == "zsheet" else "read ") + p, "rules 0", "seen A1"])
        check(got[-2:] == [w, "0 1f8d4d0"] and "conditions" not in got[0], "rules: kept in a .%s %s" % (ext, got))
        if ext != "zsheet" and shutil.which("soffice"):
            to = "ods" if ext == "xlsx" else "xlsx"
            env = dict(os.environ, SAL_USE_VCLPLUGIN="svp", LC_ALL="C.UTF-8")
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", T + "/cro", p], env=env, capture_output=True, timeout=180)
            got = session(["read %s/cro/cr.%s" % (T, to), "rules 0", "seen A1"])
            check(sorted(got[1].split(", ")) == sorted(w.split(", ")) and got[-1] == "0 1f8d4d0", "rules: .%s through LibreOffice into its other kind %s" % (ext, got))
    session(["set A1 -1"] + cmds + ["save %s/crf.zsheet" % T])
    r = run("fuzz", "", T + "/crf.zsheet", "20000", "7")
    check(bool(r), "rules: 20000 damaged copies, no harm: %s" % r)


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
    "xl/workbook.xml": '<x:workbook xmlns:x="m" xmlns:r="%s"><x:sheets><x:sheet name="A chart" sheetId="9" r:id="r6"/><x:sheet name="First" sheetId="1" r:id="r1"/><x:sheet name="A name of more than thirty-one bytes: åäö [2]" sheetId="2" state="hidden" r:id="r2"/></x:sheets><x:definedNames><x:definedName name="Rate">First!$B$1</x:definedName><x:definedName name="Rows">\'A name of more than thirty-one bytes: åäö [2]\'!$A$1:$A$3</x:definedName><x:definedName name="Below">First!A2</x:definedName><x:definedName name="_xlnm.Print_Area" localSheetId="1">First!$A$1:$B$9</x:definedName><x:definedName name="_xlnm.Print_Titles" localSheetId="1">First!$A:$A,First!$1:$1</x:definedName></x:definedNames></x:workbook>' % REL,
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


# a list of sales: a heading, eight rows, a line of sums below
SALES = ["set A1 Town", "set B1 Item", "set C1 Pieces", "set D1 Day"] + [
    "set %s%d %s" % (c, i + 2, v) for i, r in enumerate([
        ("Umea", "Lamp", 12, "2026-01-05"), ("Lund", "lamp", 3, "2026-01-19"), ("Umea", "Table", 7, "2026-02-02"), ("Kiruna", "Chair", 25, "2026-02-03"),
        ("Lund", "Chair", 18, "2026-03-09"), ("umea", "Chair", 1, "2026-03-30"), ("Lund", "", 9, "2026-04-01"), ("Malmo", "Lamp shade", 30, "2027-01-02")])
    for c, v in zip("ABCD", r) if v != ""] + ["set A11 All", "set C11 =SUBTOTAL(9,C2:C9)", "set E11 =SUBTOTAL(2,C2:C11)", "set F11 =SUM(C2:C9)"]
HEAD = ["autofilter A3:A3"]


def part_columns():
    """columns that are not shown: hidden, shown again, moved by columns put in, saved, .xlsx and .ods, printed, in charts"""
    base = ["set A1 One", "set B1 Two", "set C1 Three", "set D1 Four", "set E1 Five", "width 1 160", "set A3 text that goes over what is beside it"]
    w = lambda *x: [" ".join(["0 0 0 0"] + [str(i) for i in x])]        # (the columns after them: the usual width)

    def expect(what, lines, want):
        got = [re.sub(r"( 0)+$", "", x) if x.count(" ") > 6 else x for x in session(lines)]
        got = [x + " 0 0 0"[:2 * (3 - x.count(" "))] if x[:1] == "0" and x.count(" ") < 3 else x for x in got]
        check(got == want, "%s%s" % (what, "" if got == want else ": %s, wanted %s" % (got, want)))
    expect("columns: hidden and shown again, their widths kept", base + ["hidecols B1 C1", "view 0", "showcols C1 C1", "view 0", "undo", "view 0", "undo", "view 0", "redo", "view 0", "showcols A1 XFD1", "view 0"],
           w(0, -160, "-0") + w(0, -160) + ["showcols"] + w(0, -160, "-0") + ["hidecols"] + w(0, 160) + ["hidecols"] + w(0, -160, "-0") + w(0, 160))
    expect("columns: put in before a hidden one, taken out", base + ["hidecols B1 C1", "cols 1 2", "view 0", "undo", "cols 1 -1", "view 0", "undo", "view 0"],
           w(0, 0, 0, -160, "-0") + ["cols"] + w(0, "-0") + ["cols"] + w(0, -160, "-0"))
    expect("columns: too many at once refused", ["hidecols A1 XFD1", "view 0"], ["error -7", "0 0 0 0"])
    keep = base + ["hidecols B1 C1", "hidecols E1 E1"]
    want = w(0, -160, "-0", 0, "-0")
    expect("columns: .zsheet", keep + ["save %s/hc.zsheet" % T, "load %s/hc.zsheet" % T, "view 0"], want)
    env = dict(os.environ, HOME=T, SAL_USE_VCLPLUGIN="svp")
    shut = lambda v: [i for i, x in enumerate(v.split()[4:]) if x.startswith("-")]
    for k in ("xlsx", "ods"):
        g = "%s/hc.%s" % (T, k)
        got = session(keep + ["write " + g, "read " + g, "view 0"])
        check(got[-2] == "read 0 ||0 0" and shut(got[-1]) == [1, 2, 4] and got[-1].split()[5] == "-160", "columns: .%s read back %s" % (k, got))
        if shutil.which("soffice"):
            for to in ("xlsx", "ods"):
                subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", T + "/hco", g], env=env, capture_output=True, timeout=180)
                got = session(["read %s/hco/hc.%s" % (T, to), "view 0"])
                check(len(got) == 2 and shut(got[1]) == [1, 2, 4] and abs(int(got[1].split()[5]) + 160) <= 10, "columns: .%s through LibreOffice to .%s %s" % (k, to, got))
            shutil.rmtree(T + "/hco", ignore_errors=True)
    session(keep + ["save %s/hc.zsheet" % T])
    run("print", "", T + "/hc.zsheet", T + "/hc.pdf", "0")
    t = subprocess.run(["pdftotext", "-layout", T + "/hc.pdf", "-"], capture_output=True, text=True).stdout
    check("One" in t and "Four" in t and not any(x in t for x in ("Two", "Three", "Five", "#")) and "beside it" in t, "columns: not printed %s" % t.split("\n")[:4])
    session(BOOK + ["chart A1:E7 G1:M16 1 1 -1", "hidecols C1 D1", "draw 0!0 400 250 0 %s/hc" % T, "chart A1:E7 G1:M16 1 1 -1"])
    a = [x[2] for x in picture(T + "/hc", 400, 250)[1]]
    check("Rent" in a and "Travel" in a and "Food" not in a and "Electricity" not in a, "chart: columns that are not shown are not in it %s" % a[-6:])


def part_filter():
    def f(what, lines, want):
        expect("filter: " + what, SALES + HEAD + lines, ["A1:D9"] + want)
    f("the block without its headings and its line of sums is the area", [], [])
    f("chosen values, without case", ["filter 0 A list Umea", "hidden 0", "show C11", "show E11", "show F11"], ["3 5 6 8 9 | A1:D9 A list Umea", "20", "3", "105"])
    f("two columns together", ["filter 0 A list Umea|Lund", "filter 0 B list Chair", "hidden 0", "show C11"], ["2 3 4 5 8 9 | A1:D9 B list Chair A list Umea|Lund", "19"])
    f("the empty ones", ["filter 0 B list ", "hidden 0", "filter 0 B list |Table", "hidden 0"], ["2 3 4 5 6 7 9 | A1:D9 B list ", "2 3 5 6 7 9 | A1:D9 B list |Table"])
    f("conditions", ["filter 0 C and >3|<=12", "hidden 0", "filter 0 C or <3|>=25", "hidden 0", "filter 0 C and <>9", "hidden 0"],
      ["3 5 6 7 9 | A1:D9 C and >3|<=12", "2 3 4 6 8 | A1:D9 C or <3|>=25", "8 | A1:D9 C and <>9"])
    f("contains, begins with, empty, not empty", ["filter 0 B and =*lamp*", "hidden 0", "filter 0 B and <>*lamp*", "hidden 0", "filter 0 B and =", "hidden 0", "filter 0 B and <>", "hidden 0",
      "filter 0 B and =l*|<>lamp", "hidden 0"],
      ["4 5 6 7 8 | A1:D9 B and =*lamp*", "2 3 9 | A1:D9 B and <>*lamp*", "2 3 4 5 6 7 9 | A1:D9 B and =", "8 | A1:D9 B and <>", "2 3 4 5 6 7 8 | A1:D9 B and =l*|<>lamp"])
    f("days, a month, a year, days by a condition", ["filter 0 D list @2026-01-19|@2026-02", "hidden 0", "filter 0 D list @2027", "hidden 0", "filter 0 D and >=2026-03-01|<2026-04-01", "hidden 0"],
      ["2 6 7 8 9 | A1:D9 D list @2026-01-19|@2026-02", "2 3 4 5 6 7 8 | A1:D9 D list @2027", "2 3 4 5 8 9 | A1:D9 D and >=2026-03-01|<2026-04-01"])
    f("the largest, the smallest, a share", ["filter 0 C top 2", "hidden 0", "filter 0 C bottom 3", "hidden 0", "filter 0 C toppct 50", "hidden 0"],
      ["2 3 4 6 7 8 | A1:D9 C top 2", "2 5 6 8 9 | A1:D9 C bottom 3", "3 4 7 8 | A1:D9 C toppct 50"])
    f("cleared, taken off, undone, done again", ["filter 0 A list Lund", "filter 0 A clear", "hidden 0", "undo", "hidden 0", "show C11", "unfilter 0", "hidden 0", "undo", "undo", "undo", "hidden 0", "show C11", "redo", "redo",
      "hidden 0"], ["| A1:D9", "filter", "2 4 5 7 9 | A1:D9 A list Lund", "30", "|", "unfilter", "filter", "autofilter", "|", "105", "autofilter", "filter", "2 4 5 7 9 | A1:D9 A list Lund"])
    f("SUBTOTAL with rows hidden by hand", ["hide A2 A4", "show C11", "set G1 =SUBTOTAL(109,C2:C9)", "show G1", "set G2 =SUBTOTAL(1,C2:C9)", "set G3 =SUBTOTAL(104,C2:C9)", "set G4 =SUBTOTAL(3,A1:D11)",
      "set G5 =SUBTOTAL(107,C2:C9)", "set G6 =SUBTOTAL(11,C2:C9)", "set G7 =SUBTOTAL(12,C2:C9)", "set G8 =SUBTOTAL(6,C2:C3)", "show G2", "show G3", "show G4", "show G5", "show G6", "show G7", "show G8", "unhide A3 A3", "show G1"],
      ["105", "83", "13.125", "30", "36", "11.76010204", "94.359375", "#VALUE!", "36", "86"])
    f("copies take the rows left, fills and clearing pass over the others", ["filter 0 A list Lund", "copy A1:C9 H1:J4", "show H2", "show J3", "show J4", "set K1 0", "copy K1:K1 C3:C9", "unfilter 0", "show C3", "show C4", "show C6", "undo",
      "clear A2:D9", "unfilter 0", "show C3", "show C4"], ["Lund", "18", "9", "0", "7", "0", "unfilter", "", "7"])
    f("sorting leaves the hidden rows where they are", ["filter 0 A list Lund|Kiruna", "sort A2:D9 C1", "unfilter 0", "tsv C2:C9"], ["12", "3", "7", "9", "18", "1", "25", "30"])
    f("rows and columns put in and taken out", ["filter 0 C and >10", "rows 3 2", "hidden 0", "rows 0 1", "cols 1 1", "hidden 0", "undo", "undo", "undo", "rows 3 -2", "hidden 0", "undo", "hidden 0", "cols 2 -1", "hidden 0", "undo", "hidden 0",
      "rows 0 -1", "hidden 0", "undo", "hidden 0"],
      ["3 6 9 10 | A1:D11 C and >10", "4 7 10 11 | A2:E12 D and >10", "cols", "rows", "rows", "3 5 6 | A1:D7 C and >10", "rows", "3 4 7 8 | A1:D9 C and >10", "| A1:C9", "cols", "3 4 7 8 | A1:D9 C and >10",
       "|", "rows", "3 4 7 8 | A1:D9 C and >10"])
    f("new rows below are taken in when it is applied again", ["set A10 Lund", "set C10 44", "filter 0 A list Lund", "hidden 0", "show C11"], ["2 4 5 7 9 | A1:D10 A list Lund", "30"])
    f("saved and read", ["filter 0 A list Lund|umea", "filter 0 C top 4", "filter 0 D or >2026-02-01|<2026-01-10", "hide A20 A22", "save %s/fl.zsheet" % T, "load %s/fl.zsheet" % T, "hidden 0", "show C11"],
      ["3 4 5 7 8 9 20 21 22 | A1:D9 D or >2026-02-01|<2026-01-10 C top 4 A list Lund|umea", "30"])
# .xlsx and .ods: ours and back, through LibreOffice and back
    keep = ["filter 0 A list |Lund|umea", "filter 0 B or =*lamp*|=c?air", "filter 0 C and >3|<=25.5", "filter 0 D list @2026-02|@2026-01-19|@2027", "hide A20 A22"]
    more = [("A list Kiruna|Lund", "filter 0 A list Kiruna|Lund"), ("B and =*lamp*", "filter 0 B and =*lamp*"), ("B and <>l*", "filter 0 B and <>l*"), ("B and <>", "filter 0 B and <>"), ("B and =", "filter 0 B and ="),
            ("C or <3|>=25", "filter 0 C or <3|>=25"), ("C and >3|<20", "filter 0 C and >3|<20"), ("C top 3", "filter 0 C top 3"), ("C bottompct 30", "filter 0 C bottompct 30"), ("A list Lund", "filter 0 A list Lund")]
    for k in ("xlsx", "ods"):
        g = "%s/fl.%s" % (T, k)
        want = session(SALES + HEAD + keep + ["hidden 0", "show C11"])[1:]
        got = session(SALES + HEAD + keep + ["rename 0 It's", "write " + g, "read " + g, "hidden 0", "show C11"])[1:]
        ok = got[:2] == ["write 0 ||0 0", "read 0 ||0 0"] if k == "xlsx" else got[0].startswith("write 0 |some filters' conditions|")       # (b?d: LibreOffice's are regular expressions)
        w = sorted(want[0].split(" | ")[1].split(" ")[1:]) if k == "xlsx" else None
        check(ok and got[2].split("|")[0] == want[0].split("|")[0] and got[3] == want[1] and (not w or sorted(got[2].split(" | ")[1].split(" ")[1:]) == w), "%s: a filter on four columns, rows hidden by hand, read back %s" % (k, got))
        bad = []
        for text, line in more:
            a = session(SALES + HEAD + [line, "hidden 0", "write " + g, "read " + g, "hidden 0"])[1:]
            if a[1:3] != ["write 0 ||0 0", "read 0 ||0 0"] or a[0] != a[3] or not a[0].endswith(text):
                bad.append((text, a))
        check(not bad, "%s: ten filters read back as they were %s" % (k, bad[:3]))
    if shutil.which("soffice"):
        env = dict(os.environ, HOME=T, SAL_USE_VCLPLUGIN="svp")
        d = T + "/flo"
        os.makedirs(d, exist_ok=True)
        # (LibreOffice 26.8 writes an empty cell's condition as "**none**" in .xlsx, forgets an .ods's numbers there, and turns an .ods's "top values" into its number)
        LOST = {("B and <>", "xlsx", "xlsx"), ("B and =", "xlsx", "xlsx"), ("B and =", "ods", "xlsx"), ("B and <>", "ods", "xlsx"), ("C or <3|>=25", "ods", "xlsx"), ("C and >3|<20", "ods", "xlsx"),
                ("C top 3", "ods", "xlsx"), ("C bottompct 30", "ods", "xlsx"), ("C top 3", "ods", "ods"), ("C bottompct 30", "ods", "ods"), ("B and <>", "ods", "ods")}
        for k in ("xlsx", "ods"):
            for i, (text, line) in enumerate(more):
                session(SALES + HEAD + [line, "write %s/f%d.%s" % (d, i, k)])
            for to in ("xlsx", "ods"):
                subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", d + "/" + k + to] + ["%s/f%d.%s" % (d, i, k) for i in range(len(more))],
                               env=env, capture_output=True, timeout=300)
                bad = []
                for i, (text, line) in enumerate(more):
                    a = session(SALES + HEAD + [line, "hidden 0", "read %s/%s/f%d.%s" % (d, k + to, i, to), "hidden 0", "show C11"])[1:]
                    if len(a) < 3 or (a[1] != "read 0 ||0 0" and "|some filters' conditions|" not in a[1]) or (a[0] != a[2] and (text, k, to) not in LOST) or a[0].split("|")[0] != a[2].split("|")[0]:
                        bad.append((text, a))
                for x in bad:
                    print("  ", x)
                check(not bad, "%s: ten filters through LibreOffice to .%s and back" % (k, to))
        # against the same thing done in Python: many lists, many conditions
    bad = 0
    for k in range(12):
        n = random.randrange(5, 400)
        v = [random.choice(["", "a", "B", "b", "c d", "x1"]) if random.random() < .5 else random.randrange(-20, 60) for _ in range(n)]
        w = [random.randrange(100) for _ in range(n)]
        lines = ["set A1 x", "set B1 y"] + ["set A%d %s" % (i + 2, x) for i, x in enumerate(v) if x != ""] + ["set B%d %d" % (i + 2, x) for i, x in enumerate(w)]
        a, b = random.randrange(100), random.randrange(100)
        pick = random.sample(["", "A", "b", "x1", "3", "17", "-4", "40"], 4)
        want = [str(i + 2) for i in range(n) if not (w[i] > a or w[i] <= b) or str(v[i]).lower() not in [p.lower() for p in pick]]
        got = session(lines + ["autofilter A1:B%d" % (n + 1), "filter 0 B or >%d|<=%d" % (a, b), "filter 0 A list " + "|".join(pick), "hidden 0"])
        bad += got[1].split("|")[0].split() != want
    check(not bad, "filter: 12 random lists as Python has them (%d wrong)" % bad)
    name = T + "/fl.zsheet"
    n = os.environ.get("ZOFF_FUZZ", "1500")
    got = run("fuzz", "", name, n, "9")
    check(bool(got) and "read" in got[-1], "filter: damaged copies of a document with a filter: %s" % got[-1:])


COSTS = [("", "January", "February", "March", "April", "May", "June"), ("Rent", 8250, 8250, 8250, 8400, 8400, 8400), ("Food", 4312.75, 3980.4, 4120, 5210, 3900, 4600),
         ("Electricity", 1240, 1105, 890, 640, 410, 300), ("Travel", 600, -450, 1200, 900, 2300, 3100)]
BOOK = ["set %s%d %s" % ("ABCDE"[c], r + 1, COSTS[c][r]) for r in range(7) for c in range(5) if COSTS[c][r] != ""] + ["look B2:E7 0 0 0 0 #,##0.00"]


def picture(name, w, h):
    """the orders of a drawing as a picture: {colour: pixels}, the texts; an order outside it is a fault"""
    px, texts, out = [[None] * w for _ in range(h)], [], 0
    for line in open(name, encoding="utf-8"):
        q = line.rstrip("\n").split(" ", 5)
        if q[0] == "t":
            x, y = int(q[2]), int(q[3])
            out += x < 0 or y < 0 or y + 13 > h or x + 6 * len(q[5]) > w + 1
            texts.append((x, y, q[5]))
            continue
        x, y, ww, hh = map(int, q[1:5])
        out += x < 0 or y < 0 or x + ww > w or y + hh > h or ww < 1 or hh < 1
        if int(q[5][:2], 16) < 128:
            continue
        for j in range(max(y, 0), min(y + hh, h)):
            px[j][max(x, 0):max(min(x + ww, w), 0)] = [q[5][2:]] * (min(x + ww, w) - max(x, 0))
    n = {}
    for row in px:
        for c in row:
            n[c] = n.get(c, 0) + 1
    return n, texts, out, px


def chart_points(env):
    """points: a column of numbers or days is the others' x (D127 16.3)"""
    xs, ys, zs = [2, 4, 5, 9, 12, 20], [10, 40, 20, 80, 60, 100], [5, 0, 15, 30, 90, 50]
    pts = ["set A1 Km", "set B1 Litres", "set C1 Cost"] + ["set %s%d %d" % (c, i + 2, v) for c, l in (("A", xs), ("B", ys), ("C", zs)) for i, v in enumerate(l)]
    expect("chart: points take the first numbers or days for x, down or along, with names or without; one column has none",
           pts + ["chart A1:C7 E1:K16 5 1 -1 Fuel", "chart A2:B7 E1:K16 5 0 -1", "chart B1:B7 E1:K16 5 0 -1", "chart A2:C3 E1:K16 5 0 1", "charts"],
           ["chart 0, 2 series, way 0", "chart 1, 1 series, way 0", "chart 2, 1 series, way 0", "chart 3, 1 series, way 1",
            "0!0 5 1 'Fuel' E1:K16 B1 A2:A7 B2:B7 C1 A2:A7 C2:C7", "0!1 5 0 '' E1:K16 - A2:A7 B2:B7", "0!2 5 0 '' E1:K16 B1 - B2:B7", "0!3 5 0 '' E1:K16 - A2:C2 A3:C3"])
    expect("chart: points: days are an x, texts are none; an empty corner",
           ["set A2 2026-01-05", "set A3 2026-02-05", "set B1 Kg", "set B2 80", "set B3 79", "set D1 Who", "set E1 Age", "set F1 Kg", "set D2 a", "set D3 b", "set E2 4", "set E3 7", "set F2 16", "set F3 23",
            "chart A1:B3 H1:N9 5 0 -1", "chart D1:F3 H1:N9 5 0 -1", "charts"],
           ["chart 0, 1 series, way 0", "chart 1, 1 series, way 0", "0!0 5 0 '' H1:N9 B1 A2:A3 B2:B3", "0!1 5 0 '' H1:N9 F1 E2:E3 F2:F3"])
    one = "chart A1:B7 E1:K16 5 1 -1 Fuel"
    session(pts + [one] + ["draw 0!0 400 250 %d %s/p%d" % (m, T, m) for m in (0, 1, 2, 4, 8, 16)])
    bad = [m for m in (0, 1, 2, 4, 8, 16) if picture("%s/p%d" % (T, m), 400, 250)[2]]
    n, texts, _, px = picture(T + "/p0", 400, 250)
    names = [t[2] for t in texts]
    check(not bad and all(x in names for x in ("Fuel", "Litres", "0", "18", "20", "100")), "chart: points: nothing outside, both axes have numbers %s %s" % (bad, names))
    # the marks lie where the numbers say: centres of the blobs against the line through the first and last
    low = min(t[1] for t in texts if t[2] == "Litres")
    left = {(x, y) for y in range(low - 4) for x in range(400) if px[y][x] == "2a78d6"}
    blobs = []
    while left:
        todo, blob = [left.pop()], []
        while todo:
            x, y = todo.pop()
            blob.append((x, y))
            for q in [(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)]:
                if q in left:
                    left.remove(q)
                    todo.append(q)
        blobs.append((sum(p[0] for p in blob) / len(blob), sum(p[1] for p in blob) / len(blob)))
    blobs.sort()
    ok = len(blobs) == 6
    if ok:
        (xa, ya), (xb, yb) = blobs[0], blobs[-1]
        ok = all(abs(xa + (xb - xa) * (x - 2) / 18 - p[0]) < 1.6 and abs(ya + (yb - ya) * (y - 10) / 90 - p[1]) < 1.6 for x, y, p in zip(xs, ys, blobs))
    check(ok, "chart: points: the marks lie where x and y say %s" % blobs)
    odd = {"one": (["3"], ["1"]), "same": (["5", "5"], ["7", "7"]), "text x": (["a", "b"], ["1", "2"]), "a gap": (["1", "", "3"], ["1", "2", "3"]), "large": (["1e300", "-2e300"], ["1e-9", "2"]), "error": (["=1/0", "2"], ["1", "=1/0"])}
    bad = []
    for k, (x, y) in odd.items():
        session(["set A%d %s" % (i + 1, v) for i, v in enumerate(x) if v] + ["set B%d %s" % (i + 1, v) for i, v in enumerate(y)] +
                ["chart A1:B%d C1:H9 5 1 0 x" % len(x)] + ["draw 0!0 %d %d %d %s/po%d" % (w, h, m, T, i) for i, (w, h, m) in enumerate(((400, 250, 0), (90, 70, 4), (33, 200, 0)))])
        bad += [(k, i) for i, (w, h) in enumerate(((400, 250), (90, 70), (33, 200))) if not os.path.exists("%s/po%d" % (T, i)) or picture("%s/po%d" % (T, i), w, h)[2]]
    check(not bad, "chart: points: one, equal, without an x, enormous, in tiny windows %s" % bad)
    many = ["chart A1:C7 E1:K16 5 1 -1 Fuel", "chart B1:B7 E18:K30 5 0 -1"]
    want = session(pts + many + ["charts"])[2:]
    f = T + "/pts.zsheet"
    check(session(pts + many + ["save " + f, "load " + f, "charts"])[-2:] == want, "chart: points kept in a document")
    for k in ("xlsx", "ods"):
        g = "%s/pts.%s" % (T, k)
        got = session(pts + many + ["write " + g, "read " + g, "charts"])[2:]
        check(got == ["write 0 ||0 0", "read 0 ||0 0"] + want, "%s: points read back as they were %s" % (k, got))
        for to in ("xlsx", "ods") if shutil.which("soffice") else ():
            d = "%s/ptlo-%s%s" % (T, k, to)
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", d, g], env=env, capture_output=True, timeout=180)
            got = session(["read %s/pts.%s" % (d, to), "charts"])
            check(got == ["read 0 ||0 0"] + want, "%s: ... points through LibreOffice to .%s %s" % (k, to, got))
        # another program's: joined by lines
        with zipfile.ZipFile(g) as i, zipfile.ZipFile("%s/ptj.%s" % (T, k), "w") as o:
            for n in i.namelist():
                o.writestr(n, i.read(n).decode().replace("<a:noFill/></a:ln>", "</a:ln>") if k == "xlsx" else re.sub(r'(style:name="s\d".*?draw:stroke=)"none"', r'\1"solid"', i.read(n).decode()))
        got = session(["read %s/ptj.%s" % (T, k), "charts"])
        check(got == ["read 0 |charts' axis titles and other details|0 0"] + want, "%s: points joined by lines: read, the lines said to be lost %s" % (k, got))


def chart_stacked(env):
    """columns and bars whose series lie on top of each other: heights, what is below zero, files"""
    hues = ("2a78d6", "eb6834")
    W, H = 400, 250
    s = ["set A1 x", "set B1 p", "set C1 q", "set A2 a", "set A3 b", "set A4 c", "set A5 d"]
    v = ((100, 50), (100, -50), (-25, -75), (0, 150))
    s += ["set %s%d %d" % (c, r + 2, v[r][i]) for r in range(4) for i, c in enumerate("BC")]
    one = ["chart A1:C5 E1:K16 1 2 -1 up", "chart A1:C5 E1:K16 2 2 -1 along", "chart A1:C5 E1:K16 3 2 -1 lines"]
    session(s + one + ["draw 0!%d %d %d %d %s/st%d-%d" % (i, W, H, m, T, i, m) for i in range(3) for m in (0, 4, 8, 16)])
    out = [(i, m) for i in range(3) for m in (0, 4, 8, 16) if picture("%s/st%d-%d" % (T, i, m), W, H)[2]]
    check(not out, "chart: piled up: nothing drawn outside it %s" % out)
    for lies in (0, 1):
        n, texts, _, px = picture("%s/st%d-0" % (T, lies), W, H)
        at = (lambda a, b: px[b][a]) if not lies else (lambda a, b: px[a][b])       # a: along the points, b: along the numbers
        A, B = (W, H) if not lies else (H, W)
        runs, was = [], None
        for a in range(A):              # each column's pieces: (colour, from, to), the same as the one before it: once
            col = [at(a, b) for b in range(B)]
            r = [(h, col.index(h), B - 1 - col[::-1].index(h)) for h in hues if h in col]
            if r and r != was:
                runs.append(r)
            was = r
        runs = [r for r in runs if max(x[2] - x[1] for x in r) > 8]
        if len(runs) != 4 or any(len(r) != (1 if i == 3 else 2) for i, r in enumerate(runs)):
            check(False, "chart: piled up: four piles %s" % runs)
            continue
        ln = lambda x: x[2] - x[1] + 1
        full = ln(runs[3][0]) / 150     # one unit's pixels
        ok = all(abs(ln(x) - abs(n) * full) <= 2.5 for r, p in zip(runs, v) for x, n in zip(r, [q for q in p if q]))
        first, down = runs[0], runs[2]
        zero = runs[1][0][1 if lies else 2]     # where the first series of b begins
        up = (lambda x: x[1] - zero) if lies else (lambda x: zero - x[2])
        ok = ok and abs(up(first[0])) <= 2 and abs(up(first[1]) - ln(first[0])) <= 2 and abs(up(runs[3][0])) <= 2
        below = (lambda x: zero - x[2]) if lies else (lambda x: x[1] - zero)
        ok = ok and abs(below(runs[1][1])) <= 2 and abs(below(down[0])) <= 2 and abs(below(down[1]) - ln(down[0])) <= 2
        check(ok, "chart: piled up, %s: each number's length, on top of the one before, those below zero downwards %s" % ("bars" if lies else "columns", runs))
        nums = [t[2] for t in texts]
        check("150" in nums and "-100" in nums and "300" not in nums, "chart: piled up: the axis reaches what they are together %s" % nums)
    keep = one[:2]
    want = session(s + keep + ["charts"])[2:]
    check([x.split("'")[0] for x in want] == ["0!0 1 2 ", "0!1 2 2 "], "chart: piled up is a flag of it %s" % want)
    f = T + "/st.zsheet"
    check(session(s + keep + ["save " + f, "load " + f, "charts"])[-2:] == want, "chart: piled up kept in a document")
    for k in ("xlsx", "ods"):
        g = "%s/st.%s" % (T, k)
        got = session(s + keep + ["write " + g, "read " + g, "charts"])[2:]
        check(got == ["write 0 ||0 0", "read 0 ||0 0"] + want, "%s: charts piled up read back as they were %s" % (k, got))
        for to in ("xlsx", "ods") if shutil.which("soffice") else ():
            d = "%s/stlo-%s%s" % (T, k, to)
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", d, g], env=env, capture_output=True, timeout=180)
            got = session(["read %s/st.%s" % (d, to), "charts"])
            check(got == ["read 0 ||0 0"] + want, "%s: ... and through LibreOffice to .%s %s" % (k, to, got))
def chart_second(env):
    """the last series a line with an axis of its own to the right: where it lies, both axes' numbers, files"""
    W, H = 400, 250
    s = ["set A1 month", "set B1 rain", "set C1 warm"]
    v = ((400, 1.5), (800, 2), (200, 3.5), (600, 5))
    s += ["set %s%d %s" % (c, r + 2, v[r][i]) for r in range(4) for i, c in enumerate("BC")] + ["set A%d m%d" % (r + 2, r) for r in range(4)]
    all4 = [(k, f) for k in (1, 3) for f in (5, 7)]
    make = ["chart A1:C5 E1:K16 %d %d -1 both" % x for x in all4]
    session(s + make + ["draw 0!%d %d %d %d %s/ax%d-%d" % (i, W, H, m, T, i, m) for i in range(4) for m in (0, 4, 8, 16)])
    out = [(i, m) for i in range(4) for m in (0, 4, 8, 16) if picture("%s/ax%d-%d" % (T, i, m), W, H)[2]]
    check(not out, "chart: two axes: nothing drawn outside it %s" % out)
    for i, (kind, _) in enumerate(all4):
        n, texts, _, px = picture("%s/ax%d-0" % (T, i), W, H)
        legend = min(t[1] for t in texts if t[2] == "rain")
        left = [t for t in texts if t[2] in ("0", "200", "400", "600", "800", "1000") and t[0] < W / 2]
        right = sorted((float(t[2]), t[1]) for t in texts if t[0] > W * 3 / 4 and t[1] < legend and re.fullmatch(r"[0-9.]+", t[2]))
        ok = len(left) >= 3 and len(right) >= 3 and right[0][1] > right[-1][1]
        check(ok, "chart: two axes, kind %d: numbers on both sides %s %s" % (kind, [t[2] for t in left], right))
        if not ok:
            continue
        # the line's marks: the middle of what is its colour in the middle of each point's place, by the right axis' numbers
        unit = (right[0][1] - right[-1][1]) / (right[-1][0] - right[0][0])
        th = 13 / 2
        x = [sum(t[0] for t in texts if t[2] == "m%d" % p) + 6 for p in range(4)]
        at = []
        for p in range(4):
            ys = [y for y in range(legend - 4) for a in range(x[p] - 1, x[p] + 2) if px[y][a] == "eb6834"]
            at.append(right[0][0] + (right[0][1] + th - (min(ys) + max(ys)) / 2) / unit if ys else None)
        check(all(a is not None and abs(a - q[1]) < .35 for a, q in zip(at, v)), "chart: two axes, kind %d: the last one's line lies by the numbers to the right %s" % (kind, at))
    want = session(s + make + ["charts"])[4:]
    f = T + "/ax.zsheet"
    check(session(s + make + ["save " + f, "load " + f, "charts"])[-4:] == want and "0!0 1 5 " in want[0], "chart: two axes kept in a document %s" % want[:1])
    clean = [x.replace("0!2 3 5", "0!2 3 5").replace("0!3 3 7", "0!3 3 5") for x in want]     # (lines are not piled up)
    for k in ("xlsx", "ods"):
        g = "%s/ax.%s" % (T, k)
        got = session(s + make + ["write " + g, "read " + g, "charts"])[4:]
        check(got == ["write 0 ||0 0", "read 0 ||0 0"] + clean, "%s: charts with two axes read back as they were %s" % (k, got))
        for to in ("xlsx", "ods") if shutil.which("soffice") else ():
            d = "%s/axlo-%s%s" % (T, k, to)
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", d, g], env=env, capture_output=True, timeout=180)
            got = session(["read %s/ax.%s" % (d, to), "charts"])
            check(got == ["read 0 ||0 0"] + clean, "%s: ... two axes through LibreOffice to .%s %s" % (k, to, got))
def part_chart():
    way = lambda a: [x.split(", ", 1)[1] for x in a]
    expect("chart: a heading row and a column of names, a corner empty, texts and days between, numbers alone",
           ["chart A1:E7 G1:M16 1 1 -1 All", "chart B2:C7 G1:M16 1 0 -1", "chart A1:B7 G1:M16 4 1 -1 Rent", "chart A1:E3 G1:M16 1 1 -1", "charts"] and
           BOOK + ["chart A1:E7 G1:M16 1 1 -1 All", "chart B2:C7 G1:M16 1 0 -1", "chart A1:B7 G1:M16 4 1 -1 Rent", "chart A1:E3 G1:M16 1 1 -1", "chart H1:J9 G1:M16 1 1 -1", "charts"],
           ["chart 0, 4 series, way 0", "chart 1, 2 series, way 0", "chart 2, 1 series, way 0", "chart 3, 2 series, way 1", "no numbers",
            "0!0 1 1 'All' G1:M16 B1 A2:A7 B2:B7 C1 A2:A7 C2:C7 D1 A2:A7 D2:D7 E1 A2:A7 E2:E7", "0!1 1 0 '' G1:M16 - - B2:B7 - - C2:C7", "0!2 4 1 'Rent' G1:M16 B1 A2:A7 B2:B7",
            "0!3 1 1 '' G1:M16 A2 B1:E1 B2:E2 A3 B1:E1 B3:E3"])
    expect("chart: names beside the numbers and no headings", ["set A1 x", "set A2 y", "set B1 1", "set B2 2", "set C1 3", "set C2 4", "chart A1:B2 E1:H9 4 1 -1", "chart A1:C2 E1:H9 1 1 1", "charts"],
           ["chart 0, 1 series, way 0", "chart 1, 2 series, way 1", "0!0 4 1 '' E1:H9 - A1:A2 B1:B2", "0!1 1 1 '' E1:H9 A1 - B1:C1 A2 - B2:C2"])
    one = ["chart A1:B7 D2:H9 3 0 -1 It"]
    expect("chart: rows, columns, cells and sheets moved: it follows; undone", BOOK + one + ["rows 3 2", "cols 0 1", "charts", "undo", "undo", "charts", "move A1:B7 A11:A11", "charts", "undo", "addsheet New 0", "charts", "undo",
           "movechart 0!0 J20:M30", "charts", "undo", "rows 0 -10", "charts", "undo", "charts", "unchart 0 0", "charts", "undo", "charts"],
           ["chart 0, 1 series, way 0", "0!0 3 0 'It' E2:I11 C1 B2:B9 C2:C9", "cols", "rows", "0!0 3 0 'It' D2:H9 B1 A2:A7 B2:B7", "0!0 3 0 'It' D2:H9 B11 A12:A17 B12:B17", "move", "1!0 3 0 'It' D2:H9 B1 A2:A7 B2:B7", "addsheet",
            "0!0 3 0 'It' J20:M30 B1 A2:A7 B2:B7", "movechart", "rows", "0!0 3 0 'It' D2:H9 B1 A2:A7 B2:B7", "unchart", "0!0 3 0 'It' D2:H9 B1 A2:A7 B2:B7"])
    f = T + "/ch.zsheet"
    kinds = ["chart A1:E7 G1:M16 %d 1 -1 What it costs, %s" % (k, n) for k, n in ((1, "åäö"), (2, "bars"), (3, "lines"))] + ["chart A1:B7 G20:M36 4 1 -1 Rent"]
    a = session(BOOK + kinds + ["charts", "save " + f, "load " + f, "charts"])
    check(len(a) == 12 and a[4:8] == a[8:] and "åäö" in a[4], "chart: kept in a document %s" % a[4:5])
    n = os.environ.get("ZOFF_FUZZ", "1500")
    got = run("fuzz", "", f, n, "11")
    check(bool(got) and "read" in got[-1], "chart: damaged copies of a document with charts: %s" % got[-1:])
    env = dict(os.environ, HOME=T, SAL_USE_VCLPLUGIN="svp")
    # ---- drawn: what lies where, in full colour (light, dark, no blending) and on 4, 8 and 16 pens
    W, H = 400, 250
    lines, modes = [], (0, 1, 2, 4, 8, 16)
    for i in range(4):
        lines += ["draw 0!%d %d %d %d %s/d%d-%d" % (i, W, H, m, T, i, m) for m in modes]
    session(BOOK + kinds + lines)
    outside = [(i, m) for i in range(4) for m in modes if picture("%s/d%d-%d" % (T, i, m), W, H)[2]]
    check(not outside, "chart: nothing drawn outside it, four kinds on six screens %s" % outside)
    n, texts, _, px = picture(T + "/d0-0", W, H)
    check([t[2] for t in texts][:1] == ["What it costs, åäö"] and all(x in [t[2] for t in texts] for x in ("-2,000", "0", "2,000", "8,000", "10,000", "January", "June", "Rent", "Travel")),
          "chart: the title, round steps written as the cells are, months and names %s" % [t[2] for t in texts][:9])
    legend = min(t[1] for t in texts if t[2] == "Rent")
    bars = lambda colour: [sum(px[y][x] == colour for y in range(legend - 4)) for x in range(W)]
    tall = lambda colour: [k for i, k in enumerate(bars(colour)) if k and (i == 0 or not bars(colour)[i - 1])]
    a, b = tall("2a78d6"), tall("eb6834")
    ok = len(a) == len(b) == 6 and all(abs(p / a[0] - v / 8250) < .02 for p, v in zip(a, COSTS[1][1:])) and all(abs(p / a[0] - v / 8250) < .02 for p, v in zip(b, COSTS[2][1:]))
    check(ok, "chart: the columns are as high as their numbers %s %s" % (a, b))
    chart_stacked(env)
    chart_second(env)
    lim = {4: 3, 8: 7, 16: 15}
    for m in (4, 8, 16):
        looks = []
        n, texts, _, px = picture("%s/d0-%d" % (T, m), W, H)
        for t in texts:
            if t[2] in ("Rent", "Food", "Electricity", "Travel"):
                looks.append(tuple(px[y][t[0] - (8 if m == 16 else 20)] for y in range(t[1], t[1] + 13)))
        check(len(set(looks)) == 4, "chart: four series look apart on %d pens" % m)
    # seven slices on 4 pens: each name's field has the lines its slice has
    session(["set A%d x%d" % (i, i) for i in range(1, 8)] + ["set B%d 1" % i for i in range(1, 8)] + ["chart A1:B7 D1:K20 4 1 0", "chart A1:B7 D1:K20 2 1 1", "draw 0!0 440 150 4 %s/sl" % T, "draw 0!1 440 190 4 %s/sb" % T])
    for name, what in (("sl", "a pie"), ("sb", "bars")):
        n, texts, _, px = picture("%s/%s" % (T, name), 440, 150 if name == "sl" else 190)
        fields = {t[2].split()[0]: tuple(tuple(px[y][x] for x in range(t[0] - 28, t[0] - 12)) for y in range(t[1] + 3, t[1] + 10)) for t in texts if re.match(r"x\d", t[2]) and t[0] > 30}
        check(len(fields) == 7 and len(set(fields.values())) == 7, "chart: seven names of %s, seven looks on 4 pens (%d)" % (what, len(set(fields.values()))))
    n = picture(T + "/d3-2", W, H)[0]
    hue = ["2a78d6", "eb6834", "1baf7a", "eda100", "e87ba4", "008300"]
    total = sum(n.get(c, 0) for c in hue)
    share = [n.get(c, 0) / total for c in hue]
    check(all(abs(x - v / sum(COSTS[1][1:])) < .012 for x, v in zip(share, COSTS[1][1:])), "chart: a pie's slices are as large as their numbers %s" % ["%.3f" % x for x in share])
    # odd ones: one point, one value, nothing but zeros, negatives in a pie, a slice of nearly all, enormous and tiny numbers, thousands of points, rows hidden
    odd = {"one": ["1"], "zeros": ["0", "0"], "minus": ["-5", "-7", "3"], "all": ["1000", "1", "0"], "large": ["1e300", "2e300"], "small": ["0.0000012", "0.0000019"], "errors": ["=1/0", "x", "4"], "same": ["5", "5"]}
    bad = []
    for k, v in odd.items():
        s = ["set A1 n"] + ["set A%d %s" % (i + 2, x) for i, x in enumerate(v)]
        d = ["chart A1:A%d C1:H9 %d 1 -1 x" % (len(v) + 1, q) for q in (1, 2, 3, 4)] + ["draw 0!%d %d %d %d %s/o%d" % (q, w, h, m, T, q) for q in range(4) for w, h in ((400, 250), (90, 70), (33, 200)) for m in (0, 4)]
        session(s + d)
        for q in range(4):
            if not os.path.exists("%s/o%d" % (T, q)) or picture("%s/o%d" % (T, q), 33, 200)[2]:
                bad.append((k, q))
    check(not bad, "chart: one point, zeros, enormous numbers, tiny windows %s" % bad)
    s = ["set A%d %d" % (i, i * 7 % 101) for i in range(1, 3001)] + ["set B1 3", "chart A1:A3000 C1:H9 1 0 -1", "chart A1:A3000 C1:H9 3 0 -1", "chart A1:A3000 C1:H9 4 1 -1"] + ["draw 0!%d 400 250 0 %s/m%d" % (q, T, q) for q in range(3)]
    session(s)
    a = [picture("%s/m%d" % (T, q), 400, 250) for q in range(3)]
    check(not any(x[2] for x in a) and any(t[2].startswith("The rest") for t in a[2][1]), "chart: 3000 points; a pie's small ones together")
    session(BOOK + ["chart A1:B7 G1:M16 1 0 -1", "hide A3 A5", "draw 0!0 400 250 0 %s/h" % T])
    a = [t[2] for t in picture(T + "/h", 400, 250)[1]]
    check("January" in a and "May" in a and "March" not in a, "chart: rows that are not shown are not in it %s" % a[-4:])
    # ---- .xlsx and .ods: ours, through LibreOffice; what other programs put there
    many = [kinds[0], kinds[1].replace("G1:M16", "A18:E33"), kinds[2].replace("G1:M16", "G18:M33").replace(" 3 1 ", " 3 0 "), "chart A1:B7 A35:E50 4 1 -1 Rent & <food>", "rename 0 It's", "addsheet Two", "chart 0!A1:C3 1!B2:F9 1 1 1"]
    want = session(BOOK + many + ["charts"])[5:]
    env = dict(os.environ, HOME=T, SAL_USE_VCLPLUGIN="svp")
    for k in ("xlsx", "ods"):
        g = "%s/chf.%s" % (T, k)
        got = session(BOOK + many + ["write " + g, "read " + g, "charts"])[5:]
        check(got == ["write 0 ||0 0", "read 0 ||0 0"] + want, "%s: five charts on two sheets read back as they were %s" % (k, [x for x in got[2:] if x not in want][:2]))
        for to in ("xlsx", "ods") if shutil.which("soffice") else ():
            d = "%s/chlo-%s%s" % (T, k, to)
            subprocess.run(["soffice", "-env:UserInstallation=file://%s/lo-profile" % T, "--headless", "--convert-to", to, "--outdir", d, g], env=env, capture_output=True, timeout=180)
            got = session(["read %s/chf.%s" % (d, to), "charts"])
            check(got == ["read 0 ||0 0"] + want, "%s: ... and through LibreOffice to .%s %s" % (k, to, got[:1] + [x for x in got[1:] if x not in want][:2]))
    chart_points(env)
    session(BOOK + ["chart A1:E7 G1:M16 1 1 -1 T", "write %s/o.xlsx" % T, "write %s/o.ods" % T])

    def foreign(k, part, changes, more=""):
        with zipfile.ZipFile("%s/o.%s" % (T, k)) as i, zipfile.ZipFile("%s/o2.%s" % (T, k), "w") as o:
            for n in i.namelist():
                x = i.read(n).decode()
                if n.endswith(part):
                    for a, b in changes:
                        if a not in x:
                            return ["no %s there" % a]
                        x = x.replace(a, b, 1)
                o.writestr(n, x)
        return session(["read %s/o2.%s" % (T, k), "charts"])
    c1, s1 = "charts/chart1.xml", "0!0 1 1 'T' G1:M16 B1 A2:A7 B2:B7 C1 A2:A7 C2:C7 D1 A2:A7 D2:D7 E1 A2:A7 E2:E7"
    odd = [("xlsx", c1, [('val="clustered"', 'val="stacked"')], ["", s1.replace("0!0 1 1", "0!0 1 3")]), ("xlsx", c1, [('val="clustered"', 'val="percentStacked"')], ["charts of other kinds"]), ("xlsx", c1, [("<c:barChart>", "<c:areaChart>"), ("</c:barChart>", "</c:areaChart>")], ["charts of other kinds"]),
           ("xlsx", c1, [("</c:barChart>", "</c:barChart><c:lineChart/>")], ["charts of other kinds"]), ("xlsx", c1, [("$B$2:$B$7", "$B$2:$B$3,'Sheet1'!$B$5")], ["charts of other kinds"]),
           ("xlsx", c1, [("<c:crossAx", "<c:title><c:tx><c:rich><a:p><a:r><a:t>Axis</a:t></a:r></a:p></c:rich></c:tx></c:title><c:crossAx")], ["charts' axis titles and other details", s1]),
           ("xlsx", "drawing1.xml", [("<xdr:twoCellAnchor>", "<xdr:oneCellAnchor>"), ("</xdr:twoCellAnchor>", "</xdr:oneCellAnchor>"), ("<xdr:to>", '<xdr:ext cx="3048000" cy="1905000"/><xdr:x>'), ("</xdr:to>", "</xdr:x>")], ["", s1.replace("M16", "K10")]),
           ("xlsx", "drawing1.xml", [("<xdr:clientData/>", "<xdr:clientData/><xdr:sp/>")], ["pictures", s1]),
           ("ods", "Object 1/content.xml", [("chart:symbol-type", 'chart:stacked="true" chart:symbol-type')], ["", s1.replace("0!0 1 1", "0!0 1 3")]),
           ("ods", "Object 1/content.xml", [("chart:symbol-type", 'chart:percentage="true" chart:symbol-type')], ["charts of other kinds"]), ("ods", "Object 1/content.xml", [("chart:chart ", "chart:chart "), ('"chart:bar"', '"chart:ring"')], ["charts of other kinds"]),
           ("ods", "Object 1/content.xml", [('chart:style-name="y">', 'chart:style-name="y"><chart:title><text:p>Axis</text:p></chart:title>')], ["charts' axis titles and other details", s1]),
           ("ods", "/content.xml", [("office:chart>", "office:chart>")], ["", s1])]
    bad = []
    for k, part, ch, w in odd:
        got = foreign(k, part, ch)
        if got != ["read 0 |%s|0 0" % w[0]] + w[1:]:
            bad.append((k, ch[0][1][:40], got))
    check(not bad, "chart: %d charts as other programs make them: read, or said to be left out %s" % (len(odd), bad))
    session(BOOK + [kinds[0], kinds[1].replace("G1:M16", "A9:E24"), kinds[3], "save %s/chp.zsheet" % T])
    r = run("print", "", T + "/chp.zsheet", T + "/chp.pdf", "1")
    ok = r and r[0].startswith("print 0")
    if ok and shutil.which("pdftoppm"):
        r = subprocess.run(["pdftoppm", "-r", "50", T + "/chp.pdf", T + "/chp"], capture_output=True, text=True)
        t = subprocess.run(["pdftotext", "-layout", T + "/chp.pdf", "-"], capture_output=True, text=True).stdout
        d = b"".join(open(T + "/" + x, "rb").read() for x in sorted(os.listdir(T)) if x.startswith("chp-") and x.endswith(".ppm"))
        ok = not r.stderr and "What it costs" in t and "10,000" in t and d.count(bytes((0x2A, 0x78, 0xD6))) > 150 and d.count(bytes((0xEB, 0x68, 0x34))) > 60
    check(ok, "chart: printed into the PDF, poppler reads it")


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
    # audit 2026-12-24, desktop-10: writing costs what the sheet holds, not its extent (the row walker's steps counted)
    for k in ("xlsx", "ods"):
        f = "%s/far.%s" % (T, k)
        got = session(["set A1 1", "set XFD1048576 2", "wksteps", "write " + f, "wksteps", "read " + f, "edit XFD1048576", "edit A1"])
        steps = int(got[2]) if len(got) > 2 and got[2].isdigit() else -1
        check(got[1] == "write 0 ||0 0" and 0 <= steps < 200000 and got[3:] == ["read 0 ||0 0", "2", "1"],
              "%s: a cell at A1 and one at XFD1048576 written in %d steps of the row walker (it was 537 million), and read back %s" % (k, steps, got[:1] + got[3:]))
        # an L: the first row across 300 columns and the first column down 3,000 rows, and a far block
        ell = ["set %s1 %d" % (colname(c), c) for c in range(300)] + ["set A%d %d" % (r, r) for r in range(2, 3000, 7)] + ["set AAA99999 7"]
        got = session(ell + ["wksteps", "write " + f, "wksteps", "read " + f, "edit KN1", "edit A2998", "edit AAA99999"])
        steps = int(got[-5]) if got[-5].isdigit() else -1
        check(got[-6] == "write 0 ||0 0" and 0 <= steps < 400000 and got[-4:] == ["read 0 ||0 0", "299", "2998", "7"],
              "%s: a row of 300, a column of 430 and a far cell: %d steps, every one read back %s" % (k, steps, got[-6:]))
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
    want = ["read 0 |charts of other kinds, pictures, comments, colours by conditions, lists and rules for what is typed, some filters' conditions, links, "
            "hidden sheets (all are shown), macros, looks of parts of a text, some number formats, kinds of lines and grounds, "
            "formulas Sheet cannot compute (their values kept), page setup, cells outside a sheet, some sheets' names (changed)|3 0",
            "sheet First 4 6", "A1|plain|plain|0", "B1|28.12|28.12|0", "C1|two looks|two looks|0", "D1|2|€ 2.00|2", "E1|2026-12-24|2026-12-24|1", "F1|0.5|0.5|0",
            "A2|=B1*2+$B$1|84.36|0", "C2|kept|kept|0", "D2|=1/0|#DIV/0!|0", "E2|56|56|0", "A3|=B2*2+$B$1|1|0", "B3|=Rate*2|56.24|0",
            "C3|=SUM(Rows)+1|7|0", "D3|3|3|0", "E3|line", "feed _x000D_|line", "feed _x000D_|0",
            "A4|=B3*2+$B$1|1|0", "B4|TRUE|TRUE|0", "C4|=IFNA(5,XOR(TRUE,FALSE))|5|0", "sheet A name of more than thirty-one  3 1", "A1|1|1|0", "A2|2|2|0", "A3|3|3|0"]
    check(got[:len(want)] == want, "xlsx: a file made by hand: shared formulas, names, a prefix, texts in parts, what is left out said %s" % [x for x in zip(got, want) if x[0] != x[1]][:3])
    got = got[len(want):]
    check(got[:3] == ["41 2 1223962 1a1b8e1 [$€-407] #,##0.00", "0 0 0 0 yyyy-mm-dd", "0 0 0 0 General"] and got[3].startswith("1 0 0 0 0 160 160") and got[4] == "=SUM(Rows)+1",
          "xlsx: ... theme colours, a border, a width, a frozen row %s" % got)
    f = T + "/hand.ods"
    zipped(f, FILES_ODS)
    got = session(["read " + f, "all", "looks A1", "looks B1", "view 0", "set 1!A1 10", "show D1", "show E1", "show 1!D3"])
    want = ["read 0 |charts of other kinds, comments, formulas Sheet cannot compute (their values kept), looks of whole rows and columns|1 0",
            "sheet One 4 5", "A1|2026-12-24 06:00|24/12 2026|1", "B1|-1234.5|-1,234.50 kr|2", "C1|a b  c", "second\tx|a b  c", "second\tx|0",
            "D1|=SUM(Two!A1:A3,B1)*Two!$A$1|-1228.5|0", "E1|=Later*2|4|0"]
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
    odd = '<worksheet><cols>' + "".join('<col min="%d" max="%d" width="%s"/>' % (i + 1, i + 1, w) for i, w in enumerate(("429496720", "-429496720", "99999999999.999", "-1", "1e400"))) + '</cols><sheetData/></worksheet>'
    says(dict(FILES_XLSX, **{"xl/worksheets/one.xml": odd}), "read 0", "columns of impossible widths")
    rows = lambda n: '<table:table-row table:number-rows-repeated="%d"><table:table-cell office:value-type="float" office:value="1" table:number-columns-repeated="%d"/></table:table-row>' % n
    body = '<office:document-content %s><office:body><office:spreadsheet><table:table table:name="One">%%s</table:table></office:spreadsheet></office:body></office:document-content>' % ONS
    f = T + "/bad.ods"
    says({"mimetype": "x", "content.xml": body % rows((1048576, 16384))}, "not enough memory", "17 thousand million cells in one line")
    says({"mimetype": "x", "content.xml": body % ('<table:table-row table:number-rows-repeated="1000000"/>' * 5000 + rows((2, 2)))}, "read 0", "rows far below the last one")
    for w in ("-99999999cm", "99999999cm", "-99999999in", "-1mm", "1e400pt"):
        wide = {a: (b.replace('style:column-width="1in"', 'style:column-width="%s"' % w) if isinstance(b, str) else b) for a, b in FILES_ODS.items()}
        says(wide, "read 0", "a column %s wide" % w)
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
        full = "%s/full.%s" % (T, k)
        session(BOOK + ["chart A1:E7 G1:M16 1 1 -1 One", "chart A1:B7 G17:M30 4 1 -1 Two", "chart A1:E3 G31:M40 3 0 -1", "autofilter A1:E7", "filter 0 B and >3|<=8300", "filter 0 A list March|May|June|April", "hide A20 A22", "write " + full])
        full = zipfile.ZipFile(full)
        for hand in ({}, FILES_XLSX if k == "xlsx" else FILES_ODS, {i: full.read(i) for i in full.namelist()}):
            mine = len(hand) > 0 and hand.keys() != (FILES_XLSX if k == "xlsx" else FILES_ODS).keys()
            base = {a: (b.encode() if isinstance(b, str) else b) for a, b in (hand or files).items()}
            lines = []
            for i in range(int(n) // 2):
                fs = dict(base)
                nm = random.choice([a for a in fs if a.endswith((".xml", ".rels")) and (not mine or re.search(r"sheet1|chart|drawing|Object|content", a))])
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
                lines += ["read " + p, "recalc"] + (["drawall %s/dr" % T, "save %s/mm.zsheet" % T] if mine else [])
            got = session(lines)
            lines = [x for x in lines if x[:3] == "rea"] * 2
            check(len(got) == len(lines) // 2, "hostile: %s: %d files with %s XML changed: %d read, no crash" % (k, len(lines) // 2, "charts' and filters'" if mine else "a hand-made file's" if hand else "our own", sum("read 0" in x for x in got)))


ALL = {"dec": part_dec, "sheet": part_sheet, "lists": part_lists, "functions": part_functions, "edit": part_edit, "files": part_files, "other": part_other, "filter": part_filter, "chart": part_chart, "formulas": part_formulas, "pdf": part_pdf, "page": part_page, "names": part_names, "wrap": part_wrap, "merge": part_merge, "series": part_series, "rules": part_rules, "columns": part_columns, "xml": part_xml}
for name, fn in ALL.items():
    if not PARTS or name in PARTS:
        fn()
print("office-host-test: %d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
