#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""tools/base-host-test.sh's checks (DESIGN D127 19): base-host-test.py DIR-WITH-THE-BINARY [PART...]"""
import os
import subprocess
import sys
import time

T = sys.argv[1]
PARTS = sys.argv[2:] or ["store", "crash", "fail", "damage", "records", "tables", "csv", "big"]
fails = passes = 0


def check(ok, what):
    global fails, passes
    print(("PASS " if ok else "FAIL ") + what)
    if ok:
        passes += 1
    else:
        fails += 1


def run(*args, text=None, timeout=3000):
    r = subprocess.run([T + "/base", *[str(a) for a in args]], input=text, capture_output=True, text=True, timeout=timeout, errors="replace")
    return r.returncode, r.stdout, r.stderr


def mode(what, *args):
    """a mode of the program that says its own failures: one line of summary expected, no FAIL, no sanitizer's word"""
    rc, out, err = run(*args)
    last = out.strip().split("\n")[-1] if out.strip() else ""
    check(rc == 0 and "FAIL" not in out and not err, "%s: %s" % (what, last or err[-300:]))


def base(lines):
    rc, out, err = run("base", text="\n".join("\t".join(str(x) for x in line) for line in lines) + "\n")
    if rc or err:
        check(False, "the program: %d %s" % (rc, err[-400:]))
    return out.split("\n")[:-1]


def rows(out, at=0):
    """the rows after the at-th "rows N" line"""
    k = [i for i, x in enumerate(out) if x.startswith("rows ")][at]
    return out[k + 1:k + 1 + int(out[k].split()[1])]


if "store" in PARTS:
    for seed in (1, 2, 3):
        mode("the trees, seed %d" % seed, "store", seed, 4000)
if "crash" in PARTS:
    mode("the power cut at every write, in order", "crash", 11, 60, 0)
    for seed in (12, 13, 14):
        mode("the power cut at every write, unsynced writes lost at random (seed %d)" % seed, "crash", seed, 45, 1)
if "fail" in PARTS:
    for seed in (15, 16):
        mode("each write or sync refused once, the program living on (seed %d)" % seed, "fail", seed, 45, 0)
        mode("the disk refusing everything from there on (seed %d)" % seed, "fail", seed, 45, 1)
if "damage" in PARTS:
    n = int(os.environ.get("BASE_DAMAGE", "30000"))
    mode("damaged stores", "damage", 21, n)
    mode("damaged databases", "basedamage", 22, n // 10)
if "records" in PARTS:
    for seed in (31, 32, 33):
        mode("tables against a list, seed %d" % seed, "records", seed, 8000)

DB = T + "/t.zbase"
COLLECTION = [("new", DB), ("template", 1),
              ("add", "Artists", "Kraftwerk|Germany"), ("add", "Artists", "Åsa Öst|Sweden"), ("add", "Artists", "abba|Sweden"), ("add", "Artists", "Ärlig|Sweden"),
              ("add", "Records", "Autobahn|Kraftwerk|1974|LP|Electronic|5|1999-03-04|120,50|yes|"),
              ("add", "Records", "Arrival|abba|1976|LP|Pop|4|24/12/2001|45|no|a note"),
              ("add", "Records", "Computer World|Kraft|1981|CD|Electronic|5||99.9||"),
              ("add", "Records", "Ångest|Åsa|2001|Cassette|Other||2002-02-28|0,5|x|"),
              ("add", "Records", "No artist||1999|File|||||n|"),
              ("add", "Records", "zebra|#4||||3|||")]
if "tables" in PARTS:
    out = base(COLLECTION + [("add", "Records", "Nothing|nobody"), ("add", "Records", "Bad|abba|year"), ("add", "Records", "Bad|abba|1|LP|Pop|1|1999-02-29"),
                             ("show", "Records", "Artist", 0), ("show", "Records", "Price", 1), ("show", "Records", "Title", 0), ("show", "Records", "", 1),
                             ("show", "Records", "Bought", 0), ("show", "Records", "Lent out", 1), ("show", "Artists", "Name", 0), ("tables",), ("check",)])
    check("refused: No record of Artists is called that" in out and "refused: Year takes a number" in out and
          "refused: Bought takes a date, as 2026-12-24 or 24/12/2026" in out, "values that are not their field's kind are refused in words")
    r = rows(out, 0)
    check(r[0] == "2|Arrival|abba|1976|LP|Pop|4|2001-12-24|45.00|No|a note" and r[1].startswith("1|Autobahn|Kraftwerk|1974|LP|Electronic|5|1999-03-04|120.50|Yes|"),
          "a record as shown: a link's text, a date, two decimals, yes and no")
    check([x.split("|")[0] for x in r] == ["2", "1", "3", "4", "6", "5"], "sorted by a link: by the linked record's text, without case, the Swedish letters last, empty last: %s" % [x.split("|")[2] for x in r])
    check([x.split("|")[8] for x in rows(out, 1)] == ["120.50", "99.90", "45.00", "0.50", "", ""], "sorted down by a number, the empty ones still last")
    check([x.split("|")[1] for x in rows(out, 2)] == ["Arrival", "Autobahn", "Computer World", "No artist", "zebra", "Ångest"], "sorted by a text")
    check([x.split("|")[0] for x in rows(out, 3)] == ["6", "5", "4", "3", "2", "1"], "as entered, newest first")
    check([x.split("|")[7] for x in rows(out, 4)] == ["1999-03-04", "2001-12-24", "2002-02-28", "", "", ""], "sorted by a date")
    check([x.split("|")[9] for x in rows(out, 5)] == ["Yes", "Yes", "No", "No", "", ""], "sorted down by yes and no")
    check([x.split("|")[1] for x in rows(out, 6)] == ["abba", "Kraftwerk", "Åsa Öst", "Ärlig"], "a-ring before a-umlaut")
    check("Records: Title(Text, index) Artist(Link, index) Year(Number) Format(Choice) Genre(Choice) Rating(Number) Bought(Date, index) Price(Number, index) Lent out(Yes or no, index) Notes(Long text) [6]" in out,
          "the indexes made by sorting are kept: %s" % [x for x in out if x.startswith("Records:")])
    check(out[-1] == "check sound", "the file is sound")

    def q(sort, desc, anyof, conds, table="Records"):
        o = base([("open", DB), ("query", table, sort, desc, anyof, conds)])
        return [x.split("|")[0] for x in rows(o)], o
    for conds, anyof, want, what in (
            ("Artist,is,kraftwerk;Year,is at least,1975", 0, ["3"], "a link's text and a number, both"),
            ("Artist,is,kraftwerk;Year,is at least,1999", 1, ["1", "3", "4", "5"], "either"),
            ("Title,contains,AR", 0, ["2", "5"], "contains, without case"),
            ("Title,begins with,a", 0, ["1", "2"], "begins with"),
            ("Title,begins with,å", 0, ["4"], "begins with a Swedish letter, either case"),
            ("Price,is more than,45", 0, ["1", "3"], "more than"), ("Price,is at most,45,00", 0, ["2", "4"], "at most, a comma as the point"),
            ("Price,is empty,", 0, ["5", "6"], "empty"), ("Price,is not empty,;Year,is less than,1980", 0, ["1", "2"], "not empty and less than"),
            ("Bought,is less than,2002-01-01", 0, ["1", "2"], "a date before"), ("Bought,is,28/2/2002", 0, ["4"], "a date typed the other way"),
            ("Lent out,is,yes", 0, ["1", "4"], "yes"), ("Lent out,is not,yes", 0, ["2", "3", "5", "6"], "not yes: no and the empty ones"),
            ("Format,is not,LP", 0, ["3", "4", "5", "6"], "is not"), ("Artist,contains,s", 0, ["4"], "a link's text contains"),
            ("Artist,is empty,", 0, ["5"], "no link"), ("Year,contains,97", 0, ["1", "2"], "a number's digits"),
            ("Notes,is,A NOTE", 0, ["2"], "a long text is"), ("Year,is,abc", 0, [], "a number that is no number: nothing"),
            ("Artist,is more than,b", 0, ["1", "3", "4", "6"], "a link's text after a letter")):
        got, o = q("", 0, anyof, conds)
        check(got == want, "query %s: %s (%s)" % (what, got, o[1] if len(o) > 1 else o))
    got, o = q("Year", 1, 0, "Year,is not empty,")
    check(got == ["4", "5", "3", "2", "1"], "a query sorted down by a number: %s" % got)
    o = base([("open", DB), ("sortmem", 16384), ("query", "Records", "Title", 0, 0, ""), ("totals", "Records", "Format"), ("totals", "Records", ""), ("totals", "Records", "Artist"),
              ("savequery", "Records", "Year", 0, 0, "Price,is at least,45", "Dear ones"), ("find", "Records", "WERK"), ("find", "Records", "200"), ("open", DB), ("runquery", "Records", "Dear ones"), ("check",)])
    k = o.index("rows 6")
    check(o[k + 7:k + 12] == ["Cassette|1|2001|2001|2001|2001|||||0.50|0.50|0.50|0.50", "CD|1|1981|1981|1981|1981|5|5|5|5|99.90|99.90|99.90|99.90",
                              "File|1|1999|1999|1999|1999||||||||", "LP|2|3950|1975|1974|1976|9|4.5|4|5|165.50|82.75|45.00|120.50", "|1|||||3|3|3|3||||"], "totals for each value of a choice: count, sum, average, least, largest: %s" % o[k + 7:k + 12])
    check(o[k + 12] == "|6|9931|1986.2|1974|2001|17|4.25|3|5|265.90|66.48|0.50|120.50", "totals of all: %s" % o[k + 12])
    check(o[k + 13:k + 17] == ["abba|1|1976|1976|1976|1976|4|4|4|4|45.00|45.00|45.00|45.00", "Kraftwerk|2|3955|1977.5|1974|1981|10|5|5|5|220.40|110.20|99.90|120.50",
                               "Åsa Öst|1|2001|2001|2001|2001|||||0.50|0.50|0.50|0.50", "Ärlig|1|||||3|3|3|3||||"], "totals for each linked record: %s" % o[k + 13:k + 18])
    check("found 2: 1 2" in o and "found 2: 0 5" in o, "find in every field, the rows it is at: %s" % [x for x in o if x.startswith("found")])
    check([x.split("|")[0] for x in rows(o, 1)] == ["1", "2", "3"] and "opened 2 tables, 1 queries" in "\n".join(o), "a saved query run after the file was opened again")
    # a field's kind changed and back, renamed, moved, removed; a table removed
    o = base([("open", DB), ("kind", "Records", "Year", "Text"), ("set", "Records", 5, "Year", "long ago"), ("show", "Records", "Year", 0),
              ("kind", "Records", "Year", "Number"), ("show", "Records", "Year", 0), ("kind", "Records", "Year", "Text"), ("show", "Records", "", 0),
              ("rename", "Records", "Year", "When"), ("move", "Records", "When", 0), ("delfield", "Records", "Genre"), ("places", "Records", "Price", 0), ("show", "Records", "", 0),
              ("field", "Records", "When", "Text"), ("field", "Records", "Seen", "Yes or no"), ("set", "Records", 2, "Seen", "ja"), ("tables",), ("deltable", "Artists"), ("show", "Records", "", 0), ("check",),
              ("open", DB), ("tables",), ("check",)])
    check([x.split("|")[3] for x in rows(o, 0)] == ["1974", "1976", "1981", "2001", "long ago", ""], "a number field made a text field: sorted as texts")
    check([x.split("|")[3] for x in rows(o, 1)] == ["1974", "1976", "1981", "2001", "", ""], "and a number field again: what is no number shows empty")
    check(rows(o, 2)[4].split("|")[3] == "long ago", "and is still there as text")
    check(rows(o, 3)[1] == "2|1976|Arrival|abba|LP|4|2001-12-24|45|No|a note" and rows(o, 3)[0].split("|")[7] == "121", "renamed, moved first, a field removed, no decimals: %s" % rows(o, 3)[:2])
    check("failed: the name is taken" in o and rows(o, 4)[1] == "2|1976|Arrival||LP|4|2001-12-24|45|No|a note|Yes", "a name twice refused; a new field filled; a link whose table is gone shows nothing: %s" % rows(o, 4)[1])
    check(o[-1] == "check sound" and o[-2].startswith("Records: When(Text) Title(Text, index) Artist(Link) Format(Choice) Rating(Number) Bought(Date, index) Price(Number, index) Lent out(Yes or no, index) Notes(Long text) Seen(Yes or no) [6]"),
          "all of it there after opening again: %s" % o[-2])
    o = base([("new", DB)] + [("template", k) for k in (0, 1, 2)] + [("tables",), ("add", "Things", "Amiga 1200|Hall|Computers|1993-11-02|3995|1500|A1200-123|1994-11-02|yes|In the box"), ("add", "Addresses", "Lisa|Storgatan 1|123 45|Umeå|Sweden|090-123|l@example.org|1/2/1980|Family|"),
                              ("add", "Things", "Sofa|Veranda"), ("show", "Things", "", 0), ("show", "Addresses", "", 0), ("tables",), ("check",)])
    check(len([x for x in o[:6] if "[0]" in x]) == 4 and rows(o, 0)[0] == "1|Amiga 1200|Hall|Computers|1993-11-02|3995.00|1500.00|A1200-123|1994-11-02|Yes|In the box" and
          rows(o, 1)[0] == "1|Lisa|Storgatan 1|123 45|Umeå|Sweden|090-123|l@example.org|1980-02-01|Family|", "the three templates: addresses, a collection, an inventory")
    check(rows(o, 0)[1] == "2|Sofa|Veranda||||||||" and "Room(Choice)" in o[-2] and o[-1] == "check sound", "a choice typed that the list has not is kept")

if "csv" in PARTS:
    open(T + "/a.csv", "w").write('Name,Year,Price,Bought,"Lent, or not",Zip,Notes\n"Autobahn, the record",1974,"120,50",1999-03-04,yes,00123,"said ""hi""\nand left"\n'
                                  'Arrival,1976,45,2001-12-24,no,90210,\n\n,,,,,,only a note\nÅngest,2001,0.5,,yes,12345,x\n')
    open(T + "/l.csv", "wb").write("Namn;Ort;Antal\r\nÅsa;Umeå;3\r\nJörgen;Malmö;12,5\r\n".encode("latin-1"))
    open(T + "/n.csv", "w").write("1\t2\t3\n4\t5\n6\t7\t8\t9\n")
    o = base([("new", DB), ("csvin", T + "/a.csv", "Records"), ("csvin", T + "/l.csv", "Folk"), ("csvin", T + "/n.csv", "Records"), ("csvin", T + "/none.csv", "x"), ("tables",),
              ("show", "Records", "", 0), ("csvout", "Records", T + "/a2.csv", ","), ("show", "Folk", "Antal", 1), ("csvout", "Folk", T + "/l2.csv", ";"), ("show", "Records 2", "", 0),
              ("csvin", T + "/a2.csv", "Again"), ("show", "Again", "", 0), ("csvout", "Again", T + "/a3.csv", ","), ("check",)])
    check("read 4 rows into Records" in o and "Records: Name(Text) Year(Number) Price(Number) Bought(Date) Lent, or not(Yes or no) Zip(Text) Notes(Text) [4]" in o,
          "a CSV read: the fields' names from its first line, their kinds from what they hold (a number that begins with 0 stays a text): %s" % [x for x in o if x.startswith("Records:")])
    r = rows(o, 0)
    check(r[0] == '1|Autobahn, the record|1974|120.5|1999-03-04|Yes|00123|said "hi"' and r[1] == "and left" and r[3] == "3|||||||only a note" and "4|Ångest|2001|0.5||Yes|12345|x" in o, "quotes, a line break in a cell, an empty line passed over: %s" % r)
    check("Folk: Namn(Text) Ort(Text) Antal(Number) [2]" in o and rows(o, 1) == ["2|Jörgen|Malmö|12.5", "1|Åsa|Umeå|3"], "semicolons, Latin-1 letters, a comma as the decimal sign: %s" % rows(o, 1))
    check("Records 2: Field 1(Number) Field 2(Number) Field 3(Number) Field 4(Number) [3]" in o and rows(o, 2) == ["1|1|2|3|", "2|4|5||", "3|6|7|8|9"], "tabs, no headings, lines of different lengths; a name taken gets a number")
    a2, a3 = open(T + "/a2.csv").read(), open(T + "/a3.csv").read()
    check(a2 == 'Name,Year,Price,Bought,"Lent, or not",Zip,Notes\n"Autobahn, the record",1974,120.5,1999-03-04,Yes,00123,"said ""hi""\nand left"\nArrival,1976,45,2001-12-24,No,90210,\n,,,,,,only a note\nÅngest,2001,0.5,,Yes,12345,x\n',
          "written as CSV: %r" % a2)
    check(a2 == a3 and open(T + "/l2.csv").read() == "Namn;Ort;Antal\nJörgen;Malmö;12.5\nÅsa;Umeå;3\n" and o[-1] == "check sound" and "no file" in o, "written, read and written again: the same")
    open(T + "/b.csv", "wb").write(b"a,b\n" + b"x" * 80000 + b",1\n")
    o = base([("open", DB), ("csvin", T + "/b.csv", "Big"), ("tables",), ("check",)])
    check("failed: too large" in o and not [x for x in o if x.startswith("Big")] and o[-1] == "check sound", "a cell too large for a record: said, and no half a table left")

if "big" in PARTS:
    t0 = time.time()
    o = base([("new", DB, 32), ("template", 1), ("fill", "Artists", 20, 1), ("fill", "Records", 100000, 2), ("tables",), ("check",)])
    t1 = time.time()
    size = os.path.getsize(DB)
    check("[100000]" in "\n".join(o) and o[-1] == "check sound", "100,000 records written with a cache of 32 pages: %.1f MB, %.0f s here (with the sanitizers)" % (size / 1e6, t1 - t0))
    o = base([("open", DB, 32), ("show", "Records", "Title", 0)])
    t2 = time.time()
    r = rows(o)
    titles = [x.split("|")[1] for x in r]
    fold = lambda s: s.lower().replace("å", "\x01").replace("ä", "å").replace("\x01", "ä")
    check(len(r) == 100000 and all(fold(titles[i]) <= fold(titles[i + 1]) for i in range(len(r) - 1)), "sorted by a text: an index made of 100,000 keys, all rows in order (%.0f s)" % (t2 - t1))
    o = base([("open", DB, 32), ("sortmem", 65536), ("query", "Records", "Price", 1, 0, "Year,is less than,50000;Format,is,LP"), ("totals", "Records", "Format"), ("find", "Records", "zorro copper 9"), ("check",)])
    r = rows(o)
    price = [float(x.split("|")[8]) for x in r]
    k = o.index("rows %d" % len(r)) + len(r) + 1
    check(len(r) > 10000 and all(price[i] >= price[i + 1] for i in range(len(r) - 1)) and all(int(x.split("|")[3]) < 50000 and x.split("|")[4] == "LP" for x in r),
          "a query's %d rows of 100,000, sorted down through the index" % len(r))
    check(o[k].split("|")[:2] == ["LP", str(len(r))] and abs(float(o[k].split("|")[10]) - sum(price)) < 0.01 and o[-1] == "check sound" and o[-2].startswith("found "), "their totals; find over all: %s" % o[-2][:40])

print("base-host-test: %d passed, %d failed" % (passes, fails))
sys.exit(1 if fails else 0)
