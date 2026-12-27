# D127: Zenith Office - a spreadsheet, a budget, a database and a word processor (design note)

Revision 1, 2026-12-23, branch `office-design` (from main `01fbd988`). What is built since is section 14, "As built". The approval is
docs/decisions.md 2026-12-18 ("An office suite for Zenith"): four Zenith programs sharing one core (the formula
engine, file storage, PDF export written once), built in the order **spreadsheet, home budget, database, word
processor**, after the work already in the order; each complete and usable, "not a demo"; the programs' own formats
plus CSV and PDF first, Word/Excel/LibreOffice files as optional parts loaded only when used; PDF export is how a
document is printed (Zenix has no printer support); the golden path holds. The partner's later wish, relayed by the
main session on 2026-12-23, names three (a word processor, "calc, like Excel", a database "why not"); the budget of
2026-12-18 is kept in this note and is question 1 in section 12. Facts marked *read* come from this branch's code or
from a project's own pages; *measured* figures were taken for this note (how is said with each); everything else is
*proposed*.

## 1. In plain words

- **Four programs, one family:** **Sheet** (a spreadsheet, like Excel), **Budget** (a home budget made of Sheet's
  formulas and Base's storage, with ready-made pages), **Base** (a database you design yourself: a phone book, a
  record collection, from a template or from scratch), **Write** (a word processor with pages, styles, pictures and
  tables). Working names; each is a Zenith program made of ZT's classes, so every theme (Daylight to WB 1.3) and every
  Look setting reaches it, on a graphics card (Zenith) and on the chipset (zdesk, 4 to 256 colours).
- **Nothing to port whole, plenty to learn from.** The Amiga's classics (Final Writer, Wordworth, TurboCalc,
  Datastore) are closed; the open Amiga ones (ignition, BeeBase) are GPL version 3, which Zenix's GPL-2.0-only code
  cannot take. The best ready parts are small and permissive: an XML reader (yxml, MIT), Excel writers to learn from
  (libxlsxwriter, BSD-2; xlsxio, MIT), WordGrinder's ODT code (MIT). Zenix already has most of the hard parts: exact
  decimal numbers (the calculator's), zip and deflate, a PDF reader, a TrueType rasteriser, the parts loader.
- **Small by default, more on demand:** each program carries only its own format, CSV/text and PDF out. Excel, Word,
  LibreOffice and RTF files, the spell checker, rarer formula functions and charts are separate small files read the
  first time they are needed.
- **Own database storage, not SQLite.** SQLite measured 459 KB of 68k code even trimmed; a record store of our own
  does what Base and Budget need in about 25 KB. Opening SQLite files (BeeBase's) can be an optional part later.
- **Numbers are exact decimals** (0.1 + 0.2 is 0.3, money adds up), 18 digits, more than Excel's 15, with no FPU
  needed; a 68030 without one is the reference.
- **Targets on a 68030/50 with 16 MB:** a key shows in the cell or the page within a frame (20 ms); 1,000 formulas
  recalculate in under 0.1 s; a 50-page document shows its first page within 1 s and is fully paginated within 3 s.
- **Order:** shared foundations, then Sheet, Budget, Base, Write (the approved order). Each ships complete with tests,
  sizes and timings measured.

## 2. What exists in Zenix (*read*)

| What | Where | For the office programs |
|---|---|---|
| ZT, the kit: boxes, fields, lists, a sortable table, tabs, a document view (`zt_docview`: a canvas with the kit's scroll bar), a canvas, the file chooser, menus in the panel, info bars | display/zt (libzt.1, 97,912 bytes, shared by every Zenith program) | every window's chrome; the sheet grid and the rich-text field become new ZT classes (5.4, 5.5), as the 2026-12-19 rule asks |
| Look settings per program (`@NAME` lines), themes, the WB themes, scale 1/1.5/2, pens on the chipset | D112, D122, D125 7.2, decisions 2026-12-23 | free for programs made of ZT classes; the content areas follow the theme's colours by role |
| The keys files (`~/.config/NAME/keys`, `NAME -K`) | display/keys.h, display/lib/keys.c | every key configurable, as everywhere |
| Exact decimal numbers: 18 digits and a power of ten, one parser, formatting | display/ztools/calcnum.c (zenith-calc, 426 lines), host-tested against Python's decimal | the number type of the formula engine (5.2) |
| Deflate out (68k-tuned), CRC-32; inflate (miniz's tinfl); zip read (Ahiru's core) and written | display/ztools/zdefl.c, user/miniz, display/ztools/arcz.c | ODS/XLSX/ODT/DOCX are zip files of XML; PDF streams |
| A PDF reader and renderer, 16.16 fixed point, no library | display/ztools/pdf*.c (zenith-pdf, 83,256 bytes) | checks our own PDF output in tests; its object code is a guide for the writer |
| A TrueType reader and rasteriser; Go, Go Medium, Go Mono (BSD-3) | display/ttf | Write's fonts on screen and their metrics for PDF |
| The picture library (PNG, JPEG, GIF, ILBM, BMP) | display/img | pictures in documents and records |
| A Markdown renderer | display/ztools/mdr.c | Markdown in and out for Write, cheaply |
| Parts loaded on demand (ZPT1: checked against the program's import table, relocated, never unloaded) | ports/netsurf/zenix/zpart.c, tools/mkpart.py (D94, D120) | importers, exporters, spell checking, function groups (5.7); moved to shared code first |
| The clipboard: one type at a time (`text`, `file`, or a program's own), a serial that changes at every set | display/proto.h `DPY_CLIP` | text between all programs; rich content between the four (5.6) |
| The editor's gap buffer and line table, the only-what-changed row drawing | display/edit (zenith-edit, 62,584 bytes) | the model for Write's paragraphs and drawing |
| No stdio, no floating-point printf in Zenith programs; the FPU usable by a process where the kernel keeps one | docs/zenith-dev-guide.md 2; D105 | integer and decimal code only; an FPU build of a function part later, if measured worth it |
| A program imports from **one** library (ZEXL) | docs/d72-zenith-kit.md | the shared office core cannot be a second shared library without a loader change (5.1) |

Sizes for scale (build of 2026-12-17): zenith-edit 62,584 bytes, zenith-calc 39,936, zenith-pdf 83,256, zenith-mail
103,368, libzt.1 97,912. A Zenith program takes about 3.4 s from start to its window on an emulated 14 MHz 68020,
2.5 s of it the kit's theme and fonts (d70-zenith.md 30.7): the kit's start, not the program's, is the floor.

## 3. Survey of existing work (*read* from each project's pages and licence files, 2026-12-23)

The test for taking code: GPL-2.0-only compatible (public domain, MIT, BSD-2/3, zlib, LGPL-2.1, GPL-2 or "2 or
later"), plain C, no hidden floating point, no threads, and small. Never leaked or closed source; closed programs are
studied only from their manuals and reviews (what they did, never how).

### 3.1 Amiga

| Program | Kind | Status, licence | What we take |
|---|---|---|---|
| Final Writer (SoftWood) | WP, the Amiga's best page-faithful one | commercial, closed | ideas from its manual: styles, outline fonts, a clean page view, text effects done right |
| Wordworth (Digita) | WP | commercial, closed | ideas only: friendly toolbars, templates, mail merge with a database |
| TurboCalc (Michael Friedrich) | spreadsheet, the best-selling Amiga one | shareware, closed; only demos on Aminet (biz/spread/TurboCalc5); an open-source release was discussed in 2002 and never happened that we can find | its scope as a yardstick for "complete" on a 68k: functions, charts, CSV/Excel import, speed on an 030 |
| Datastore (Digita), Superbase (Precision) | flat and relational databases | commercial, closed | ideas only: a form designer, templates, reports |
| ignition (Axel Dörfler, pinc) | spreadsheet, MUI, OS3/OS4/MorphOS; ODS plug-ins | **GPL-3.0** since 2008 (SourceForge ignition-amiga); its libs/ MIT | ideas from its documentation; not its code (GPL-3 cannot go into GPL-2.0-only Zenix) |
| BeeBase (formerly MUIbase, Steffen Gutmann) | relational database, MUI 3.8, its own language with SELECT-FROM-WHERE, SQLite import/export | **GPL-3.0** (SourceForge listing), 1.2 of 2025-09-07 on Aminet | ideas only; a user's BeeBase data may come over through SQLite (4.3) |
| db (Orlowski, Ekholm), AmigaBase, MicroBase, AlphaBase | simple Amiga databases | source of db under a no-commercial, no-modified-name condition; the rest freeware without source | nothing |
| PageStream, AmigaWriter | DTP, OS4 WP | commercial | nothing |

### 3.2 Unix and portable C

| Project | Licence (checked) | Size, language | Verdict |
|---|---|---|---|
| **sc** (the 1981 Unix spreadsheet, 7.x) | public domain | about 10k lines of C | its recalculation order and cell-reference syntax are a clean, small model; float-based, so its numbers are not taken |
| **sc-im** (sc's modern successor) | **BSD 4-clause** (the advertising clause: not GPL compatible) | C, ncurses | ideas only (vi-like keys, CSV/XLSX through xlsxio) |
| **Gnumeric** | GPL-2 or GPL-3, the user's choice: compatible | 258 MB repository, GLib/GTK, double | its function definitions and its test sheets are the best free reference for Excel's behaviour (edge cases of ROUND, dates, financial functions); used as a test oracle and read for algorithms, code not taken (GLib, double) |
| **LibreOffice** | MPL-2.0 | huge, C++ | headless on the PC as the **test oracle**: it converts our fixtures and checks our output opens (tests only, never shipped) |
| **AbiWord** | GPL-2.0 | 90 MB repository, C++/GTK, a multi-MB program | too big; its RTF/ODT/DOCX importers show which features real documents use |
| **Ted** (Mark de Does) | GPL-2.0-only: compatible | C, X11; Debian package 3.0 MB; last release 2.23 (2013) | an RTF word processor in C: its RTF reader and writer and its page layout are the closest thing to portable; read for RTF, maybe parts adapted (it is GPL-2) |
| **WordGrinder** (David Given) | MIT | C + Lua (now Luau, C++); SCOWL word list | a lean word processor's scope; its ODT and HTML import/export are small and permissive: a model for ours |
| **SQLite** | public domain | **measured**: 535,958 bytes of 68k code at -Os with no OS layer; 458,713 bytes with 19 run-time features left out (WAL, UTF-16, JSON, the date functions, extensions, shared cache, tracing, ...) | too big to be Base's storage on a lean system (4.3); an optional part to open `.sqlite` files later |
| **LMDB** | OpenLDAP (BSD-like) | small, but built on mmap | needs memory mapping: unusable without an MMU |
| **xlsxio** (Brecht Sanders) | MIT | C, on expat and minizip | its XLSX reading (shared strings, sheets as a stream) is a model; its libraries are not needed (we have zip, and a smaller XML reader) |
| **libxlsxwriter** (John McNamara) | BSD-2 (FreeBSD) | C, 27 MB repository with tests | how to write a minimal valid XLSX; full library too big, its smallest workbook XML is the guide |
| **libxls** | BSD-2 | C | old binary .xls (BIFF8) reading: a later optional part if the partner needs .xls |
| **antiword / catdoc** | GPL-2 | C | old binary .doc as text: a later optional part if asked |
| **yxml** (Yoran Heling) | MIT | one C file, about 1,000 lines, no allocation | **taken**: the XML reader for every zip/XML format (about 6 KB of code, *proposed* figure) |
| **PDFGen** (André Renaud) | Unlicense | **measured**: 46,407 bytes of 68k code at -Os | uses stdio and float; our own writer on zdefl and the TrueType reader is smaller and exact (4.4); PDFGen's layout of objects is a model |
| **libharu** | zlib | C, 29 MB repository | too big for its use here |
| **Hunspell** | LGPL-2.1 / MPL / GPL | C++ | its dictionary format (.aff/.dic, documented in hunspell(5)) is the standard every language has; we read that format with our own small C checker (4.5); Hunspell's code not taken (C++) |
| **tinyexpr** | zlib | C, double | not needed: calcnum's parser is ours and exact |

**Formats are open specifications**, which is what the readers and writers are written from: OpenDocument 1.3
(OASIS), Office Open XML (ECMA-376, free), RTF 1.9.1 (Microsoft's published specification), PDF (ISO 32000-1, as
zenith-pdf), CSV (RFC 4180).

**A compiler trap found while measuring** (*measured*, m68k-elf-gcc 16.1.0): SQLite's amalgamation with
`-DSQLITE_OMIT_INCRBLOB` at `-Os -m68020-60` makes gcc emit `sub.l -236(%fp),-358(%fp)` (memory to memory, not a
68k instruction) and the assembler refuses it. Every other option compiled. Recorded in the knowledge base; any code
we port gets compiled with our flags early.

## 4. The decisions in this note (*proposed*)

### 4.1 Write our own, take small permissive parts

No existing open program fits: the Amiga ones are GPL-3 or closed, the Unix ones are big, C++, or float-based. The
programs are written for Zenith, from the specifications, with yxml taken whole and the permissive projects of 3.2
read as models. That is also what keeps them lean: each carries only what it uses.

### 4.2 Numbers: exact decimals, no FPU needed

calcnum's `struct dec` (an unsigned 64-bit mantissa below 10^18 and a power of ten) becomes the cell value's number.
Money and percentages come out exact; Excel's binary doubles do not (Excel shows 15 digits; we keep 18 and show 15 by
default, so imported values read back the same). The functions that are not exact in any representation (square
root, powers, logarithms, the trigonometric ones, IRR and RATE's iteration) are computed in decimal to 18 digits by
range reduction and series, host-tested against Python's decimal as calcnum is. Dates and times are day numbers with
a fraction, Excel's 1900 system (its 29 February 1900 kept for files' sake; the 1904 system read from old Mac
files). An FPU build of the slow functions is a later, measured option (D105), never a requirement.

### 4.3 Base's storage: our own record store, not SQLite

What Base and Budget need: tables of typed records (text, number, money, date, yes/no, choice, picture, link to
another table's record), sorted views, search, a few indexes, safe saving (a crash or a power cut never leaves a
broken file), files from a few records to about 100,000. SQLite does far more and costs 459 KB of code in its
smallest build here: more than the four programs together (section 7). Our store:

- **One file a database**, `NAME.zbase`, in 4 KB pages: a header, the schema (tables, fields, forms, views), and per
  table a B+tree of records by their number, with one more B+tree per index the user asks for (sort or search fields).
- **Safe writes the simple way:** before a page is changed its old contents go to `NAME.zbase-j` (a rollback journal
  with a checksum per page); the journal is removed at the end of the save; at open, a journal left behind is played
  back. No MMU, mmap or threads needed.
- **A page cache** of 32 pages (128 KB) by default, more with more memory: big files never need to be in memory.
- **Search** through an index when the field has one, else a scan (10,000 records of 200 bytes is 2 MB read).
- About **25 KB** of code (*proposed*, to be measured).
- **SQLite and BeeBase:** opening and saving `.sqlite`/`.db` is a later optional part that carries SQLite itself
  (about 450 KB, loaded only for that). CSV in and out is in Base itself.

### 4.4 Printing is PDF

Zenix has no printing system (decisions 2026-12-18), so every program exports PDF, written once in the core: pages
of text runs, lines, fills and pictures; fonts embedded as TrueType subsets (only the glyphs used); streams
compressed with zdefl; numbers written as fixed point (no float). About 15-20 KB of code (*proposed*), against
PDFGen's measured 46 KB, which still lacks font embedding. PostScript is not written: PDF is what printers, phones
and every PC open. A later option (question 5): sending the PDF straight to a network printer that takes PDF (IPP).

### 4.5 Spell checking: Hunspell's dictionaries, our own checker, a part

Every language's dictionary exists in Hunspell's format (`.aff` rules and a `.dic` word list), used by LibreOffice
and Firefox. A small checker in C reads that format's common subset (prefix and suffix rules, flags, compounding,
which Swedish needs, the replacement table for suggestions) into a compact table and checks a word in microseconds.
It is a part of about 15 KB (*proposed*), loaded when the user turns spell checking on; a dictionary is a package of
its own per language (English from SCOWL, permissive; Swedish from the LibreOffice dictionaries, whose licence is
checked before it is packaged). Suggestions use the dictionary's own replacement table and one-edit variants. A
dictionary loaded takes about 0.5-1.5 MB in memory (*proposed*, measured per language); a machine without the room
says so in the bar and keeps working without the check.

### 4.6 Fonts

The Go fonts (sans, mono) are there; documents also want a serif and fonts that measure like the ones Word files
name, so their pages break where they did. Proposed (question 4): an optional package of the **Liberation** fonts
(SIL OFL 1.1; Serif, Sans and Mono measure like Times New Roman, Arial and Courier New), cut to Latin, Greek and
Cyrillic, about 600 KB on disk, plus Go's italic and bold faces. Write lays text out in the font's own units, in
16.16 fixed point, so the screen and the PDF break lines at the same places; the screen draws glyphs from the
display server's grey cache (Zenith) or its 1-bit cache in pens (zdesk), sized to the zoom.

## 5. Shared parts (*proposed*)

### 5.1 How the core is shared

A Zenith program imports from one library (ZEXL, D72), and libzt.1 is loaded by every Zenith program: putting the
office core into libzt would make every Zenith user pay for it. So: **the core is one source tree,
`display/office/`, compiled into each program** (only the parts it uses: Write links no formula engine), and
**everything optional is a ZPT1 part** in `/usr/lib/zenith-office/`, shared on disk by all four. Two cheap changes
to shared code come first: zpart.c moves from ports/netsurf to display/lib (a helper used twice, per the one-system
rule) and learns **`zpart_unload`** for parts marked "leaf" (an importer that keeps no pointers of the program's:
loaded, run, freed). The loader keeps its one library; if a later measurement shows two office programs open at
once wasting much memory, a second library is a loader change for its own note.

### 5.2 The formula engine (`display/office/formula*.c`)

- **Formulas as in Excel** (`=SUM(A1:B7)*2`, `$A$1`, `Sheet2!C3`, names, `A:A` columns), in English function names
  in the file (as Excel and LibreOffice store them); shown and typed in the user's language later (question 7).
- **Compiled once into a small byte code** (references, constants, operators, calls), stored per cell: about 12-24
  bytes for a typical formula. Shown again as text from the byte code, so the source is not kept twice.
- **Recalculation only of what changed:** each formula lists what it reads; a reverse index (by column blocks)
  finds what depends on a changed cell; the dirty cells are computed in dependency order; a loop is found and shown
  (`#CYCLE!`), never hangs the program. Volatile functions (NOW, TODAY, RAND) recalc on demand or on open.
- **Function groups:** the core (about 60: arithmetic, SUM/AVERAGE/MIN/MAX/COUNT/COUNTA, IF/IFS/AND/OR/NOT/IFERROR,
  ROUND and friends, text, dates, VLOOKUP/HLOOKUP/INDEX/MATCH/XLOOKUP, SUMIF(S)/COUNTIF(S)/AVERAGEIF(S)) is in the
  engine; **financial** (PMT, PV, FV, NPV, IRR, RATE, ...), **statistics** (STDEV, MEDIAN, PERCENTILE, CORREL, ...),
  **engineering and the rest** are parts loaded the first time a formula names one. Budget uses only the core.
- **Errors as in Excel:** `#DIV/0!`, `#VALUE!`, `#REF!`, `#NAME?`, `#N/A`, `#NUM!`, so imported sheets behave.
- Built and tested on the PC first (as calcnum and the editor's buffer are): every function against values from
  LibreOffice headless and Gnumeric's documented cases.

### 5.3 The document model and the file format

- **Sheets:** cells kept sparse, in blocks of 32 rows x 16 columns allocated only where something is; a cell is a
  value (number, text, yes/no, error, empty), a style number and, for a formula, its byte code: about 16 bytes plus
  the text or code. Styles (number format, font, colours, borders, alignment) are shared in a table and referred to
  by number, as Excel does.
- **Text (Write, Base's long text fields):** paragraphs, each a UTF-8 gap buffer with a run table (where a
  character style starts) and a paragraph style; named styles (Heading 1, Body, Quote, ...) in a table; objects
  (pictures, tables, page breaks, fields such as the page number) anchored at a character. Undo as zenith-edit's
  log of steps.
- **One container for all four: IFF** (the Amiga's own: big-endian, chunks with a name and a length, an unknown
  chunk skipped). `FORM ZSHT` (Sheet), `FORM ZWRT` (Write), `FORM ZBGT` (Budget); Base's page file has an IFF header
  chunk. Loading is reading chunks straight into the structures, the fastest open on a 68k; a later version adds
  chunks and an older one skips them (the frozen-interfaces rule: formats only grow). Saved as a new file, then
  renamed over the old, so a failed save never loses the document. Each format goes into docs/frozen-interfaces.md
  when its program ships.

### 5.4 The sheet grid: a ZT class `zt_sheet`

Column and row headers (letters, numbers), grid lines, the selection and the cursor, frozen rows and columns,
column widths and row heights dragged with the mouse, scrolling by copying what stays and drawing the new strip, the
editing field over a cell. The cells' contents are drawn by the program in a callback (the class's content area,
D112's rule), each cell only when its own state changed (zenith-edit's row-number trick: a number made from what the
cell shows). Linked into each program that shows one (`display/zt/ztsheet.c`, 15 KB), not into libzt: it was there at first, and the 15 KB
it cost every desktop kept zenith-web from starting on a machine with 8 MB (*measured* 2026-12-24, browser-test's
small machine). libzt knows the kind `ZW_SHEET` and reaches the grid through its table `struct zts_ops`. The same goes for `zt_rich` (5.5).

### 5.5 The rich-text field: a ZT class `zt_rich`

A multi-line field with character styles (bold, italic, underline, colour, two sizes) for forms and notes: Base's
long text fields, Budget's notes, later mail. Write's page view is not this class: it is a `zt_docview` content area
drawn by the shared layout code, because pages, columns and pictures are Write's alone. About 8 KB in libzt
(*proposed*); the layout code it uses (line breaking with styled runs) is the same as Write's, so the two never
disagree.

### 5.6 The clipboard between the four, and with everything else

The clipboard holds one type. So a copy in an office program sets **plain text** (tab-separated for cells, so a
terminal, the editor or a mail gets something useful) and writes the rich form (cells with formulas and styles, or
styled text) to `~/.cache/zenith-office/clip` with the clipboard's serial. A paste in an office program whose serial
still matches takes the rich form; otherwise the text. No protocol change, nothing paid by other programs. Pasting
cells into Write makes a table; pasting a table from Write into Sheet makes cells; Base pastes records as rows.
A clipboard of several types at once is a possible later, additive change to `DPY_CLIP` (its own note).

### 5.7 Parts (ZPT1, `/usr/lib/zenith-office/`, each its own package or in `zenith-office-formats`)

| Part | Loaded when | Size (*proposed*) |
|---|---|---|
| `xml` (yxml + a small tree helper) | the first zip/XML file | 6-8 KB |
| `ods-r`, `ods-w` | an .ods opened, saved | 15 KB, 10 KB |
| `xlsx-r`, `xlsx-w` | an .xlsx opened, saved | 18 KB, 12 KB |
| `odt-r`, `odt-w` | an .odt opened, saved | 18 KB, 12 KB |
| `docx-r`, `docx-w` | a .docx opened, saved | 22 KB, 14 KB |
| `rtf-r`, `rtf-w` | an .rtf opened, saved | 12 KB, 6 KB |
| `functions` (built as one, 24) | one of its functions is computed | 53 KB |
| `chart` | the first chart drawn or exported | 15-20 KB |
| `spell` + a dictionary package | spell checking switched on | 15 KB + 0.5-1.5 MB in memory |
| later: `xls-r` (libxls-style), `doc-r` (text only), `sqlite` (Base) | if the partner wants them | 30-60 KB, 30 KB, about 450 KB |

A part that is missing says which package brings it ("Excel files need the package zenith-office-formats"); a
part from another build is refused by its hash and said in the bar (D120's wording). Every reader treats the file
as untrusted: lengths and counts checked, a limit hit is said, never a crash (CLAUDE.md's rules). Formats that do
not fit are refused with what was not understood listed ("2 charts and a pivot table were left out").

## 6. The programs: first version and later (*proposed*)

"Complete and usable" (decisions 2026-12-18) is read as: what a home user does with Excel, Access-style tools and
Word in a year, done properly; the rarely used corners later.

### 6.1 Sheet (`zenith-sheet`, the first to ship)

**First version:** several sheets in tabs; typing values and formulas with the formula bar and the reference picked
with the mouse or keys; the core functions plus the three groups as parts; fill down/right and series (1, 2, 3;
months); copy, cut, paste with references moved; insert and delete rows and columns with references kept right;
sort and filter (auto-filter); number formats (money in the user's currency, percent, dates, thousands, decimals,
custom codes as Excel's `#,##0.00`); fonts, bold/italic, colours, borders, alignment, wrap, merged cells;
conditional colours (a value over or under); frozen panes; find and replace; named ranges; undo without limit;
**charts** (bar, column, line, pie, scatter, as a part) in the sheet and in PDF; print to PDF with page setup
(paper, margins, fit to width, repeated header rows, the print area); CSV/TSV in and out (separator and encoding
detected, chosen when unsure); the keys of Excel by default, all configurable; recent files; autosave and recovery.
**Optional parts in the first version:** ODS and XLSX in and out (values, formulas, styles, several sheets, merged
cells, column widths; charts kept only on our own format at first).
**Later:** pivot tables, data validation lists, comments, more chart kinds, Lua macros (zenith-lua exists),
goal seek, the old .xls, hiding and grouping rows.

### 6.2 Budget (`zenith-budget`, the second)

A program, not a template: accounts (bank, cash, card), transactions with categories, a monthly budget per category
against what was spent, the month's and year's overview with charts, recurring items (rent, salary), CSV import of
a bank's statement with a column mapping remembered per bank, search, PDF reports. Its data is a Base store; its
sums are Sheet's formula engine; "open as a sheet" exports a month or a year to Sheet. **Later:** loans and savings
goals, several currencies, OFX/CAMT bank files.

### 6.3 Base (`zenith-base`, the third)

**First version:** a database is made from a template (address book, record collection, books, recipes, inventory,
the budget's tables) or from nothing: tables, fields of the types in 4.3, required fields and defaults; three views
of a table: a list (the sheet grid class), a form (designed by placing fields in a grid, with labels, pictures and
the rich-text field), a card; sort by any field, quick search over all text, filters saved as views ("LPs from the
80s"); links between tables (an album's tracks); CSV in and out; reports and labels to PDF; undo of the last changes
(the journal); several windows on one file. **Later:** calculated fields with Sheet's formulas, a query builder,
mail merge with Write, SQLite/BeeBase files (the part), a Lua scripting hook.

### 6.4 Write (`zenith-write`, the fourth)

**First version:** pages as they print (A4/Letter, margins, portrait/landscape) or a draft view without pages;
paragraph and character styles (named, editable, a document's own set); fonts, sizes, bold, italic, underline,
strike, colour, highlight, super/subscript; alignment and justification, indents, spacing, tab stops; bulleted and
numbered lists with levels; tables (rows, columns, borders, merged cells, a cell's own alignment); pictures inline
and anchored with text beside; headers and footers with page numbers and the date; page and section breaks; find and
replace (also by style); word and character counts; spell check (the part) with red underlines and suggestions;
undo without limit; PDF out; plain text and Markdown in and out (Markdown through mdr.c); autosave and recovery.
**Optional parts in the first version:** RTF, ODT and DOCX in and out (text, styles, lists, tables, pictures,
headers and footers; what is left out listed).
**Later:** footnotes and endnotes, a table of contents, columns, comments, hyphenation (Hunspell's patterns, a part),
mail merge from Base, templates, a document outline, track changes (only if asked: it is a large feature), the old
.doc as text.

## 7. Size and memory budgets (*proposed*; every one measured as built, growth said)

The reference machine: a 68030/50 with 16 MB of fast RAM (Zenith on a card), where a Zenith session with three
programs takes about 10-13 MB (d70-zenith.md 12). The floor: zdesk on a stock A1200 with 4 MB of fast RAM, where
every program must still run (the 2026-12-23 decision), with modest documents.

| | On disk | Code + data in memory | Per document |
|---|---|---|---|
| shared core (in each program, what it links) | - | formula engine 35 KB, document model 15 KB, IFF 3 KB, PDF out 18 KB, record store 25 KB, layout 15 KB | - |
| `zenith-sheet` | 120-150 KB | 180 KB | about 16 bytes a cell + its text/byte code: 10,000 cells about 400 KB |
| `zenith-budget` | 80-100 KB | 140 KB | a year of 2,000 transactions about 200 KB (most on disk in the store) |
| `zenith-base` | 90-110 KB | 150 KB + the page cache (128 KB) | on disk; memory independent of the file's size |
| `zenith-write` | 130-160 KB | 200 KB + the glyph cache (at most 512 KB, least used dropped) | the text + 8 bytes a run + the layout of the pages shown and their neighbours: a 50-page document (25,000 words, about 150 KB) about 600 KB |
| libzt growth (`zt_sheet`, `zt_rich`) | 14 KB | 14 KB (shared, paid once a session) | - |
| parts (5.7) | 6-22 KB each | their size, while loaded (leaf parts freed after use) | - |
| fonts package (question 4) | about 600 KB | glyphs drawn on demand | - |

**Limits said, never silent:** at the floor a sheet of 50,000 cells or a 300-page document may not fit; the
program says how much memory it needs and how much is free (D120's wording), never crashes, and offers what it can
(open read-only, or as text).

## 8. Responsiveness targets (68030/50 + card, 16 MB; *proposed*)

| Action | Target | How it is kept |
|---|---|---|
| A key typed in a cell or in the page, to its glyph on the screen | under 20 ms (a frame), as D70 14 asks of a field | only the edited line (Write: the paragraph's changed lines) laid out and drawn; following lines moved by a copy |
| The cursor moved, a cell selected | within a frame | two cells / two lines drawn, the headers' marks |
| Scrolling a row, a line | within a frame | a copy and a strip (as zenith-edit) |
| Recalculation of 1,000 formula cells (a full recalc of a sheet of 1,000 `=A1*B1+C1`-sized formulas, and of 1,000 chained `SUM`s) | under 100 ms | byte code, decimal arithmetic on 32-bit halves (68030's 32 x 32 multiply), dependency order; the hot loop in 68k asm only if measurement asks |
| One cell changed, its dependents recalculated and redrawn | under 20 ms for 100 dependents | only the dirty cells, only cells whose shown text changed drawn |
| Opening a 50-page native document | the first page shown within 1 s of choosing the file; all pages counted within 3 s (in the idle time, the page count in the status line when done) | IFF chunks read straight in; layout of the shown page first, the rest in idle slices of 20 ms |
| Opening the same document as DOCX | first page within 2 s, all within 5 s | inflate + yxml in one streaming pass, no tree of the whole file |
| Opening a 10,000-cell sheet | under 1 s (native), under 3 s (XLSX) | the same |
| PDF export of 50 pages | under 10 s, a progress bar | fonts subset once; deflate level 1 for speed, 2 by a setting |
| Base: a search on an indexed field over 10,000 records | under 50 ms | the B+tree; a scan of all text under 1 s |
| Program start to the window | the kit's start + under 0.3 s of its own | the core initialises lazily; parts not loaded |

Workbench 3.x on a stock A1200 is the partner's yardstick for feel (decisions 2026-12-22): menus, windows and typing
must answer at once. **How measured:** the amount of work by `DPY_STAT` and the program's own counters in FS-UAE
(the same in an emulator as on hardware); times in FS-UAE's 68030 at 50 MHz labelled as an emulator's; then on the
Apollo 1260 (68060) and the stock A1200 (68EC020, the floor) as real-hardware figures with their dates. There is no
68030/50 test machine (CLAUDE.md lists three): its figures are emulated until one is borrowed (question 8).

## 9. Drawing correctly (*proposed*)

Correct over fast (the partner's rule): text is laid out in the font's units in fixed point and only then rounded
to pixels per run, so a line never overlaps its neighbour and the PDF matches the screen; a cell's text is clipped
to its cell or flows into the empty neighbour as Excel does; at every zoom and scale lines stay one pixel and
borders stay aligned. On the chipset at 4 or 8 pens, colours of the content map through the theme's colour-to-pen
table (D125 7.2): charts use patterns (hatching) when there are fewer pens than series, selections use the theme's
selection pen, never a colour the screen lacks. A WB 1.3 theme at 4 colours is a test case for every window.

## 10. Tests

- **On the PC (host builds, as calcnum and zenith-edit's buffer):** the formula engine against reference values
  (LibreOffice headless computes every fixture, plus Gnumeric's documented edge cases); the decimal functions against
  Python's decimal; the record store under power cuts (the journal killed at every write, the file checked); every
  reader with good files, damaged files and a fuzz run (one fuzz job at a time, memory watched); every writer's
  output opened by LibreOffice headless and read back by our own reader (round trips); PDF output checked by `qpdf
  --check`, `pdftotext` and our own zenith-pdf renderer; Write's line breaks and page breaks against stored results.
- **In FS-UAE (tools/run-test.sh, slots):** each program opens, edits, saves, exports and quits under Zenith and under
  zdesk at 4, 8 and 16 colours; the work counts of section 8 checked as numbers (pixels pushed for a key, cells
  drawn for a recalc); memory at the floor (4 MB fast) with the documented sizes, and the "not enough memory" path.
- **Keys:** `NAME -K` prints the defaults; a keys file changes them (the one parser's test).
- **Draw check:** `tools/zt-draw-check.py` lists no drawing outside content areas.
- **Real hardware:** each program on the 060 and the stock A1200 before it is called ready; figures dated.

## 11. Phasing (my own hours, *proposed*)

| Step | What | Hours |
|---|---|---|
| 0 | Foundations: zpart to display/lib with `zpart_unload`; yxml in; the IFF helper; decimal functions (sqrt, ln, exp, powers, trig); the PDF writer with font subsetting; the clipboard side file; host test harness with LibreOffice as oracle | 30 |
| 1 | **Sheet**: `zt_sheet`, the formula engine and core functions, styles and formats, CSV, PDF, undo, find, sort/filter; then the function parts and charts | 80 |
| 1b | Sheet's ODS and XLSX parts | 25 |
| 2 | **Budget**: the record store (shared with Base), accounts, transactions, budget against actual, bank CSV import, charts, reports | 35 |
| 3 | **Base**: templates, schema editor, list/form/card views, the form designer, links between tables, search, reports and labels | 55 |
| 4 | **Write**: the paragraph model, layout and pagination, `zt_rich`, styles, lists, tables, pictures, headers/footers, PDF, Markdown; the fonts package | 90 |
| 4b | Write's RTF, ODT, DOCX parts; the spell part and two dictionaries | 45 |

Each step is merged on its own with its tests, its manual page (docs/man), its lines in docs/features.md and
docs/commands.md, its format in docs/frozen-interfaces.md, its sizes and timings in this note's "As built" section.
One helper at a time. The order is the approved one; nothing starts before the work ahead of it in docs/ROADMAP.md's
order of work, unless the partner moves it.

## 12. Questions for the partner (plain; what is done meanwhile in brackets)

1. **Four programs or three?** In December you approved a home budget program as well (spreadsheet, budget,
   database, word processor, in that order). Your latest message names three. Keep the budget, second in line?
   (This note keeps it.)
2. **Which one first?** The approved order starts with the spreadsheet. Still right, or would you rather have the
   word processor first? (Foundations, step 0, serve both.)
3. **Other people's files:** do you actually get Excel or Word files you need to open and send back? Only the
   modern ones (.xlsx, .docx), or the old ones (.xls, .doc) too? (Planned: modern ones as an optional extra; old
   ones only if you say so.)
4. **Fonts:** may we add a free font package (Liberation: looks and measures like Times, Arial and Courier, about
   600 KB on the disk), so Word files keep their page breaks? (Planned as optional.)
5. **Printing:** PDF only, as decided? Or do you have a network printer you would like to print to straight from
   the Amiga later? (PDF only meanwhile.)
6. **Spell checking:** Swedish and English? Any other language? (Both planned.)
7. **Language of formulas:** Excel shows Swedish names to Swedish users (SUMMA, OM). English names (SUM, IF) as in
   the files, or Swedish names on screen too? (English first; Swedish is a small table later.)
8. **A 68030 to test on:** the target feel is set on a 68030/50 with 16 MB, which we only have in the emulator.
   Is one available to borrow, or do we judge on the 68060 and the stock A1200? (Emulator figures, labelled.)
9. **The database's file:** our own small format (fast, lean), with opening SQLite or BeeBase files as a later
   extra? (Planned so.)

## 13. Self-review

- Against the golden path: hot paths named and budgeted (key to glyph, recalc, scroll); cold code at -Os and in
  parts; nothing paid by users of other programs except the two ZT classes (about 14 KB, said).
- Against one system: keys files, settings files, `--help`/`--version`, error wording, the file chooser, info bars
  instead of requesters, ZT classes for all chrome, content areas only for cells and pages.
- Against the frozen interfaces: no system call, message or kernel change; the clipboard is used as it is; libzt
  grows at its end; the new file formats are versioned IFF that only grows.
- Risks: Write's layout engine is the largest single piece (bidirectional text and complex scripts are out of the
  first version: said in its manual page); DOCX's variety (a reader that keeps text, styles, lists, tables and
  pictures and lists what it left out is the honest goal); the recalc target depends on the decimal multiply's
  speed, measured in step 0 before the engine is built on it.

## 14. As built: the foundations and Sheet's first version (2026-12-24, branch office-found)

The partner's answers (docs/decisions.md 2026-12-23) hold. Built: step 0 (11) and the first part of step 1.

### 14.1 What is where

| File | What it is |
|---|---|
| `display/lib/zdec.c`, `zdecfn.c`, `zdec.h` | the exact decimals (4.2), taken out of zenith-calc's calcnum.c, which uses them now; roots, exponentials, logarithms, powers and the trigonometric functions added (right to about 16 digits; answers rounded to 16, so 8^(1/3) is 2) |
| `display/office/fx.h` | every call of the core |
| `fxcomp.c` | a formula's text to byte code by an operator stack (no recursion; 8192 characters, 64 levels, 255 arguments: each limit said), the text made again from the code, references moved by copies, rows, columns and moves, a file's code checked before it runs (`fx_check`) |
| `fxeval.c`, `fxfn.c` | the machine; 111 functions, all of 5.2's core and some more. The rest: section 24 |
| `recalc.c` | who reads whom (tiles of 16 rows x 8 columns, areas over 64 tiles in a list of their own), the waiting formulas, the computing in dependency order |
| `book.c` | sheets, cells (32 of a column in a block, 18 bytes a cell), undo and redo, copies, moves, rows and columns, sorting |
| `numfmt.c` | format codes, dates, typed text as a value |
| `iff.c`, `bookio.c` | IFF, `FORM ZSHT`, CSV and tab-separated text |
| `sheet.c`, `sheet.app` | zenith-sheet, a package of its own |
| `print.c`, `pdfw.c` | the part `/usr/lib/zenith-office/pdf`: a sheet on A4 pages, PDF with TrueType subsets |
| `display/zt/ztsheet.c` | the sheet grid (`ZW_SHEET`, `zt_sheet`), linked into the programs that show one; libzt's hooks for it `__zl_abi_10` |
| `display/lib/zpart.c` | the parts loader, moved from ports/netsurf (zenith-web uses this one), with `zpart_unload` for a part that leaves nothing behind |

### 14.2 Where it differs from the design

- **Cells are blocks of 32 rows of one column**, not of 32 rows x 16 columns: a lone column of numbers, the usual
  case, would have filled a sixteenth of each block.
- **The waiting formula is found while the reader runs**, not looked for before: the run stops at the first cell that
  is not computed yet, that one is computed and the reader begun again. Most formulas stand in the order they are
  computed in and are run once. So a loop through the branch of an IF that is not taken is no loop, as in Excel.
- **Comparisons are of 15 digits** (as numbers show), and a difference that all but cancels is 0: `1/3*3=1` is TRUE and
  `1/3*3-1` is 0, though a third is not exact in decimals either.
- **The PDF writer is a part**, not linked in: 25 KB that nobody pays for before the first PDF.
- **The clipboard's side file** is `FORM ZSHT` with the clipboard's serial in the chunk `CLIP`. The chipset's display
  server has no clipboard (`-ENODEV`): there the side file alone carries cells between two Sheets.
- **Colours a document names are made readable** in the theme's: a text too near its ground goes half way to white or
  black (a red number on WB 1.3's blue, a light heading in Undercity). The document keeps the colour it names.
- **The kit's texts without a background** (`zt_text`, bg -1) got a box of pen 0 on the chipset, in every program: a
  server of pens draws no text without a box. The kit now remembers its last fills and gives the pen that lies there.

### 14.3 The document, `FORM ZSHT` version 1 (frozen: docs/frozen-interfaces.md)

Big-endian. `HEAD`: u16 version, u16 number of sheets, u8 the decimal sign (`.` or `,`), u8 0. `FMTS`: the format codes
after the 12 built in, each u8 length and bytes. `STYL`: 12 bytes a style from number 1: u16 format, u8 alignment (0
by kind, 1 left, 2 middle, 3 right), u8 flags (1 bold, 2 italic, 4 underlined, 16 32 64 128 a line above, below, left,
right), u32 text colour, u32 ground (0x01RRGGBB, 0 the theme's). Then for each sheet: `SHET`: u8 length and name,
eight u32 (cursor row and column, the area's other corner, first row and column shown, rows and columns kept in view);
`COLW`: pairs of u16 column and u16 width in 1/8 digits; `CELS`: runs down the columns: u16 column, u32 row, u16 count,
then each cell: u16 style, u8 kind (`VT_*`, 0x40 negative, 0x80 a formula follows), the value (a number: u64 and s16
power of ten; a text: u16 length and UTF-8; yes/no and errors: u8), and a formula's u16 length and byte code. The
values are kept, so a document shows without computing; TODAY, NOW and RAND are computed at open.

### 14.4 Sizes (this build, 68k code; the budget of section 7 in brackets)

| | Bytes |
|---|---|
| `zenith-sheet` on disk | 139,188 (120-150 KB), of it the engine (compiler, machine, functions, recalculation, decimals) 53,700 (35 KB), sheets, formats and files 27,700 (15 + 3 KB), the window 25,500 |
| in memory | 189 KB with its data (180 KB) |
| the PDF part | 26,680 on disk, loaded only while it writes |
| libzt.1 | 113,904 to 127,664 bytes of image: `zt_sheet` 12,700 (6 KB) and the kit's fills remembered, paid once a session |
| zenith-calc | 30,432 to 33,544 on disk |
| a filled cell | 18 bytes and its text; a formula 26 and its code (7 a reference, 13 an area), and 4 for each tile it reads |

The engine is over its budget by the 111 functions (22 KB); the grid by what it does itself (frozen panes, dragged
widths, editing in place). Both are named for the next look at size.

### 14.5 Speed (*measured* in FS-UAE, an emulator's figures; no real 68030 exists here)

A 68030 at 50 MHz is FS-UAE's cycle-exact one with `uae_cpu_multiplier=14` (4 is the A1200's 14 MHz; a multiplier of
7 ran 1.8 times as fast as it, 14 3.65 times). `OFF_PART=speed` with `OFF_CONF` and `ZENIX_FSUAE_SET` runs it.

| | 68EC020, 14 MHz | 68030, 50 MHz | Target |
|---|---|---|---|
| 1,000 formulas `=A1*B1+C1`, all computed | 293 ms | 80 ms | 100 ms: met |
| 1,000 sums `=SUM(A2:C2,D1)`, each reading the last | 423 ms | 115 ms | 100 ms: missed by 15 |
| one cell changed, one formula reads it | 0.4 ms | 0.12 ms | |
| a key typed into a cell, to the screen (median) | 61 ms | 17 ms | 20 ms: met; the slowest tenth 26 ms (the first letter, which opens the cell) |
| the cursor moved a cell | 113 ms | 26 ms | a frame: missed by 6 |
| a document of 4,000 cells opened | 2.9 s | 0.9 s | 10,000 in 1 s: about twice that |

The first run took 681 and 965 ms at 14 MHz; what helped: no look before the run (one look at a cell instead of
two), a sum's own loop down the columns, the usual addition without the general one, a table instead of a
multiplication for a cell's place. A row scrolled takes 0.6 s at 14 MHz on the tests' pretend card, whose copy the
processor makes; a real card's or the chipset's blitter does it (not measured).

### 14.6 Tests

`tools/office-host-test.sh` on the PC (AddressSanitizer, UBSan): the decimals against Python's; 248 formulas compiled,
their text got back, 239 of them with LibreOffice's values (it computes the same sheet, headless) and 9 with Excel's where
LibreOffice differs; undo, rows and columns, moves, sheets, sorting; loops; a chain of 20,000 formulas each waiting for
the next; documents saved, read, cut short everywhere and damaged; CSV; random formulas and random byte codes; the PDFs
read by poppler and Ghostscript. `tools/office-test.sh` in FS-UAE: a card in Daylight, a screen of 640 x 256,
zdesk with 8 and 16 colours (`OFF_THEME` another theme: looked at in WB 1.3 and Undercity). `tools/host/zpart-test.sh`: the loader. Never run on a real Amiga.

**A compiler trap found** (m68k-elf-gcc 16.1.0): `r[k] < 0 || r[k] >= 0x100000` on an `int` in memory became
`cmpi.w #16,(a0)+`: the upper half compared, the pointer moved by 2 instead of 4, and the next element read from the
wrong place. `=SUM(A1:C1)` filled down became `=SUM(A2:C65537)` on the 68k only, while every test on the PC passed.
Written with the value in a register it is right. The other programs of this build were searched for the pattern: one more place, right as it is (fatd compares 16-bit characters).
The 68k objects were then run through the host tests, all but the PDF's, in a processor simulator (Musashi, outside the repository):
passed.

### 14.7 Not built yet, and what comes next

(Charts and filters: section 16; recent files: 23; the function parts: 24.)

### 14.8 The page setup (2026-12-26, branch sheet-replace)

A sheet's `struct pageset` (fx.h; none: everything, A4 upright, fitted, 15 mm): the area printed, the rows that begin every
page after them (half a page of them at most), the margin, on its side, Letter, full size. Changed by the Page menu, undoable
(`bk_page`), moved with rows and columns as filters are; an area whose rows all go is no area. Only filled cells of an area are
printed. In `FORM ZSHT` the chunk `PAGE`: six i32 (the area's first row and column, last row and column, -1 without one;
the first and last row on every page, the last -1 without), u8 the margin in mm, u8 flags (1 on its side, 2 Letter, 4 full size). In
`.xlsx` `_xlnm.Print_Area`, `_xlnm.Print_Titles`, `pageMargins`, `pageSetup`, `pageSetUpPr`; columns on every page, several
areas, other papers, a scale and breaks set by hand are named as left out ("page setup"). In `.ods` the print range and the
header rows; paper, side and margins lie in LibreOffice's page styles: named as left out when such a file is written, not read. zenith-sheet
+2.6 KB, the part `pdf` +1.3 KB, `files` +3.2 KB. Tests: `tools/office-host-test.sh page` (13, two of them through LibreOffice), the menu
in `tools/office-test.sh kept`.

### 14.9 Names for areas (2026-12-26, branch sheet-replace)

A name is a table entry of the book (`struct aname`: the text and an area of one sheet), nothing in the byte code: the compiler
writes the cells themselves, with their sheet and `$`, and `fx_text` shows such a reference by the name its cells have. So an
older Sheet reads the document (it shows the cells), nothing costs time while computing, and rows, columns, moved blocks and
sheets move a name by the same code as a formula's reference; a name whose cells go goes with them. An area has one name.
`Sheet1!$A$1` typed by hand is shown by its name too. When a name is given to other cells the formulas that have it, and those
that said #NAME? for it, are compiled again from their text, in the same undo step. Up to 1,000 names of 31 bytes. `FORM ZSHT`: the
chunk `NAMS` before the sheets: u8 length, the text, five i32 (sheet, first row and column, last row and column). `.xlsx`
`definedName`, `.ods` `named-range`, both ways: names of one sheet only, of relative cells or of anything else than one area
stay as before (the formulas have their cells or value, said). zenith-sheet +4.2 KB, `files` +1.1 KB. Tests: `tools/office-host-test.sh
names` (12, through LibreOffice both ways, 20,000 damaged copies), the menu in `tools/office-test.sh kept`.

### 14.10 Colours by a condition (2026-12-26, branch sheet-replace)

A sheet's `struct crules` (fx.h): up to 100 rules, each an area, a condition as a filter's (`fx_crit`), a text colour and a fill
(0: not changed). The first rule that has the cell and holds gives them (`bk_look`, at drawing and printing; a sheet without rules
pays one test a cell); a new rule goes first. Undoable, moved with rows and columns; copied cells do not take rules along. `FORM
ZSHT`: the chunk `RULE`: for each rule four i32 (its area), u32 text colour, u32 fill, u8 length, the condition, numbers with a point.
`.xlsx` `conditionalFormatting` with its `dxfs` (compared with a number or a text, a part of a text), `.ods`
`calcext:conditional-formats` with named styles, both ways. Colour scales, bars, icons, formulas, between two values, bold or lines by
a condition are named as left out. zenith-sheet +2.8 KB, `files` +6.9 KB. Tests: `tools/office-host-test.sh rules` (11, through
LibreOffice both ways, 20,000 damaged copies), the menu in `tools/office-test.sh kept`.

### 14.11 Wrapped text, rows' heights (2026-12-27, branch sheet-replace)

A look's flag `ST_WRAP` (8) breaks a text at its spaces, a word wider than the column by its letters, and at its own new lines
(`bk_wrap`, book.c; the screen and the PDF each with its own font's widths). **A row's height is whole text lines**, a byte in the
sheet's `rowh`: set by hand (`RH_HAND`, 1-30, `bk_rowh`, undoable, moved and removed with the rows), or found by Sheet when the row is
first drawn and kept until a cell in it, a width or the font changes (`RH_OLD`). So opening a document measures only the rows
seen, and these are in no file. The grid (ztsheet.c) asks `tall` for a row's lines only when the document has such a look or height;
without one every place is a multiplication as before. A row dragged by its lower edge calls `high`. Texts stand at the row's
foot, as Excel's and LibreOffice's do.

`FORM ZSHT`: the chunk `ROWH`, for each run of rows with the same height by hand: u32 the first row, u32 how many, u16 lines. `.xlsx`
`wrapText`, `ht` with `customHeight` (13 points a line; read in lines of `defaultRowHeight`), `.ods` `fo:wrap-option`, `style:row-height`
without the best height; both ways. zenith-sheet +4.1 KB, `files` +1.5 KB, `pdf` +1.1 KB. Tests: `tools/office-host-test.sh wrap` (9,
through LibreOffice both ways, 20,000 damaged copies) and `page` (printed), `tools/host/ztsheet-test.sh` (the random moves with rows of
1 to 30 lines, the drag), the menu in `tools/office-test.sh kept`. Not on a real Amiga yet.

### 14.12 Merged cells (2026-12-27, branch sheet-replace)

A sheet has a list of areas that are one cell (`mg`, `bk_merge`, at most 500, looked through: a sheet has few), none over
another; every change swaps the whole list, undoable (`U_MERGE`). The first cell is the one there is: the cursor stands in it, its text
and look are drawn in all the room, the lines at the far edges are the last cells'. Merging keeps the first text there is, moved
into the first cell with the formulas that read it. Rows and columns make an area larger or smaller (`bk_span`; one cell left is no
area), a copy carries the ones wholly in it and takes away those it meets, one cell copied goes into one; a move takes them along; a
sort of them is refused. What a file has under one stays in its cells (Excel counts it too) and shows when they are taken apart.

The grid (ztsheet.c) gets the list and draws those cells after the others, once each, cut by the panes; the chosen area grows to
all of every one it touches, except whole rows and columns. A document without any pays one comparison a cell. Printing does the
same on each page: one cut by a page's edge goes on on the next.

`FORM ZSHT`: the chunk `MERG`, for each four i32: first row, first column, last row, last column. `.xlsx` `mergeCells`, `.ods` the
spanned columns and rows with covered cells; both ways. zenith-sheet +7.0 KB, `files` +1.0 KB, `pdf` +1.2 KB. Tests:
`tools/office-host-test.sh merge` (17: LibreOffice both ways, 18,000 random steps undone to the same document, 20,000 damaged
copies), `tools/host/ztsheet-test.sh` (the random moves with random areas), the menu in `tools/office-test.sh kept`. Not on a real Amiga
yet.

### 14.13 Fill series (2026-12-27, branch sheet-fill)

`series.c`, `bk_series`: each column of the chosen area (one row chosen: along it) goes on as its filled cells down to the
first empty one began. Numbers by an exact decimal step (one alone by 1), dates by days, or by months when every step is
the same number of months on the same day (a month without that day: its last); the English names of days and months,
written as the first one is; a text with up to nine digits at its end, their zeros kept. Uneven steps, formulas and everything else are
repeated by `bk_copy`, so references move. The looks repeat with the cells that began it. Rows a filter hides and
cells under a merged one are passed over; a number or date that runs out stops it, said. Undone as one step. Edit, Fill series, or
Alt+J. zenith-sheet +4.2 KB. Tests: `tools/office-host-test.sh series` (24), the key in `tools/office-test.sh kept`. Not on a real
Amiga yet.

## 15. As built: other programs' files, speed, few colours (2026-12-24, branch office-found)

### 15.1 `.xlsx` and `.ods`

One part, `/usr/lib/zenith-office/files` (`display/office/zdoc.h`), reads and writes both and is given back after each
file; section 5.7 had five for that (`xml`, `ods-r`, `ods-w`, `xlsx-r`, `xlsx-w`), but two thirds of the code is
shared:

| File | What it is |
|---|---|
| `zdoc.c` | the zip file (Ahiru's reader, `zdefl` to write), the XML reader, other programs' formulas turned into ours and back, what is left out in words, a sheet walked row by row |
| `xlsx.c` | Office Open XML: styles with theme and numbered colours, shared texts and formulas, the 1904 calendar, names for cells |
| `ods.c` | OpenDocument: styles that inherit, number formats as XML turned into codes and back, repeated rows and cells, OpenFormula's `[.A1]` |

- **Kept both ways:** values (a number of 18 digits stays one when Sheet wrote the file; a double's 17 digits are read
  as the 15 they stand for), formulas, number formats, bold, italic, underlined, text and ground colours, thin lines,
  alignment, column widths, the rows and columns that stay in view, the cursor, all the sheets.
- **A file is unpacked and read as a stream:** the document is in memory once, and 64 KB of windows and buffers.
- **What a file has that Sheet does not keep is counted while it is read** (28 kinds, `L_*`) and said in words when it
  is opened, again as a question before the file is written over (Save, Save as Sheet's, Cancel), and after. What only
  a style has that no cell uses is not said. A formula with a function, a list or another file's cell in it keeps its
  value.
- **Names for cells** become the cells in the formulas, when the name stands for cells given with `$`.
- **yxml is not used** (4.1 took it): a call for each byte, opening a sheet cost 1,300 cycles a byte of its XML in
  all, a fifth of them in yxml and more in what it handed on byte by byte. The reader in `zdoc.c` takes a tag where it
  lies in the unzipped piece; with it and some smaller changes opening became twice as fast. It checks that tags
  match, one root, entities; the same document in pieces of 1 to 39 bytes gives the same (tested).
- **Hostile files:** a member of 16 MB or more packed 200 times smaller, 256 MB in all, 100 elements inside each
  other, a tag of 256 KB, 3 million cells written, texts over 32,767 bytes, places outside a sheet, check sums: each
  refused or left out, and said. Nothing calls itself. Password-locked files and `.xls`/`.xlsb` are named as what they
  are.

### 15.2 Speed (*measured* in FS-UAE, an emulator's figures: 14.5 says how)

| | 68EC020, 14 MHz | 68030, 50 MHz | Target |
|---|---|---|---|
| 1,000 formulas `=A1*B1+C1` | 292 ms | 79 ms | 100 ms: met |
| 1,000 sums, each reading the last | 349 ms (was 423) | 95 ms (was 115) | 100 ms: met |
| a key typed into a cell (median; slowest tenth) | 40 ms (was 61); 60 ms | 11 ms; 17 ms (were 17; 26) | 20 ms: met |
| the cursor moved a cell | 73 ms (was 113) | 19-23 ms, down 20.5 (was 26) | a frame, 20 ms: missed by 1-3 |
| undo of a change 1,000 formulas read | | 47 ms and the picture (was the whole window drawn twice) | |
| 10,000 cells opened: own format | 5.1 s | 1.5 s | 1 s: missed |
| ... `.xlsx` (425 KB of XML) | 23.8 s (was 45) | 6.5 s | 3 s: missed |
| ... `.ods` (1.36 MB of XML) | 38.6 s (was 91) | 10.6 s | |
| 10,000 cells saved: own, `.xlsx`, `.ods` | 14, 23, 43 s | 4.6, 6.8, 12.3 s | |

Saving waits for the disk first: ext2 takes 14 KB a second at 14 MHz there (d42-faster-ide.md: about 20). Where the
time went: a sum over cells beside each other took the way made for long columns (one row has its own now), the first
number of a sum the general addition; each key drew the formula's field in its whole width, about 13,000 pixels beside
the 8,000 of the rest of a cursor move (now as far as its text goes). An `.xlsx` cell costs 27,000 cycles, spread
thin: the unzipping 15 %, the XML 25 %, the check sum 4 %, the rest numbers, places, cells and formulas.

### 15.3 Few colours, and the least machine

- **A desktop of 4 colours** (`desktop-depth 2`, decisions 2026-12-23) did not exist: displayd took 3 and 4 planes
  only. 2 are taken now, on every chipset; zdesk shows each of a theme's 16 pens as the nearest of four (the theme
  line `four` names them, else the first), and never a text in the colour of its ground. **More than 16 colours is not
  built** (displayd's screens can, the desktop's palette and its protocol have 16 pens): it belongs to zdesk's own
  work (decisions 2026-12-23).
- **The kit chose pens by its own theme's colours, not the screen's**, in every program on the chipset: Sheet's red
  numbers were black at 16 colours. It asks the desktop for them now (`DPY_PALETTE`), after each change; the answers
  are kept (each cost 48 multiplications).
- **Lines and what is chosen** had vanished at 4 colours (their greys all became the light one): the kit takes another
  pen for them when the nearest is that of the ground.
- **A stock A1200 with 4 MB of fast RAM** (FS-UAE, zdesk, 8 colours): 2,980 KB of fast RAM are free before Sheet and
  2,138 KB with 10,000 cells of an `.xlsx` open (2,500 of them formulas): 842 KB for the program, the kit's library
  and the document. A second Sheet given 300,000 cells said "not enough memory for this document"; it had 1,808 KB
  left and the first went on.

### 15.4 Sizes (this build)

| | Bytes |
|---|---|
| `zenith-sheet` on disk, in memory | 145,088 (was 139,188), 198,864 with its data (was 189,540) |
| the files part | 96,576 on disk, loaded only while a file is read or written |
| the PDF part | 26,680, as it was |
| libzt.1 | 128,240 of image (was 127,664) |

### 15.5 Tests

`tools/office-host-test.sh`, 123 checks on the PC: files with every kind of content written and read back, exactly;
the same through LibreOffice 26.8 to `.xlsx` and to `.ods` and back (cells, formulas, looks); LibreOffice shows the
same in 22 cells of each; two files made by hand with what others write and Sheet does not; the hostile ones of 15.1;
files cut short at 150 places, thousands of damaged copies, whole zip files with changed XML (`ZOFF_FUZZ=6000` found a
column outside every sheet that wrote past the book). Beside it, once: 106 files of pandas's tests and LibreOffice's
help, 105 read (the other is empty), written again as both, and LibreOffice's values of the copies compared with its
values of the originals: the same but for random numbers, formulas LibreOffice computes anew, dates in another order
and two calendars it reads differently itself. `tools/office-test.sh` in FS-UAE: the part `files` (open, the question,
save, save for LibreOffice, a zip bomb, 10,000 cells each way, the saved ones read on the PC by both programs), zdesk
at 4 colours too, and `floor` for 4 MB. Never opened in Excel itself, never run on a real Amiga.

## 16. As built: hidden rows, filters, charts (2026-12-24, branch office-found)

### 16.1 Rows that are not shown

A sheet has one bit a row, and no bits at all while every row is shown: every function of the grid that walks rows
(`display/zt/ztsheet.c`) then does the addition it did before, after one comparison. With bits, a count of shown rows
goes 32 at a time: 10,000 rows are 313 words. The grid is given the program's bits (`hid`, `nhid`) and passes over the rows in
drawing, scrolling, the bar's thumb, areas, page keys, the pointer and the rows that stay in view; a mark on the accent colour under
a row's number says that rows are missing below it. `tools/host/ztsheet-test.sh` runs the grid on the PC: after each of
thousands of random moves the picture made by copies and parts must be the whole one. It found two older faults (the
cursor's frame left behind by a scroll sideways; the chosen colour in rows that stay when the area began below them).

### 16.2 Filters

`display/office/filter.c`. A filter is an area whose first row is the headings, and a condition for some columns: values
(the texts the cells show, days as days), one or two conditions as COUNTIF writes them, or the largest or smallest
n (or n in 100). Taking the block around the cursor leaves out a last line with a SUBTOTAL; applied again it takes in
new rows below. A row is the filter's when it lies in its area and some column has a condition, else hidden by hand: files
of other programs say no more either. **What was chosen, as Excel does unless said:**

| | Rows the filter hides |
|---|---|
| Copy, the clipboard's text | left out. Cut and paste moves all of them |
| Clear, a look, fill down, one row or cell pasted into many, deleting rows | left alone |
| A block of rows pasted | goes in row after row, hidden ones too: said in the bar (Excel does not say it) |
| Sort | they stay where they are; with the cursor in the filter's area its rows are sorted |
| The bottom line's sum, Find, the arrows, Ctrl+arrow, the PDF | passed over |
| Formulas | counted, but for SUBTOTAL 1-11; 101-111 pass over rows hidden by hand too |
| CSV | written |
| A chart | not in it |

Applied at once and at "Filter again", not at each change of a cell (as Excel). Conditions are kept with a decimal point and
days as numbers, so a document means the same with another decimal sign. The question's window is a part (7.9 KB, loaded for it); this
window waits while it is open.

### 16.3 Charts

- **What a document keeps** (`chart.c`, 2 KB in the program) is a kind, a title and references written as a formula's byte code: the
  cells the chart lies on, then for each series its name, labels and values. So rows put in, cells moved and sheets
  taken out change it by the code that changes formulas, and undo keeps the whole thing. A chart lies on whole cells: it
  shrinks when its rows are hidden, as Excel's do.
- **The part `/usr/lib/zenith-office/chart`** (`chart.h`; 26 KB of memory) draws them, makes them from an area and moves them. It is loaded
  when a chart is to be drawn or asked for and given back when the document has none.
- **One drawing for screen and paper:** whole numbers in the target's unit, everything a fill; paper also takes shapes of
  points. The angles come from the exact decimals' sine, no floating point. In full colour the lines and a pie's rim have
  soft edges where the server blends. The eight colours were checked for colour-blind eyes and have a second set for dark themes.
- **Few pens:** each colour's nearest pen of the screen while it is near enough and free, then the pens left that stand out from the
  ground, then the same with lines lying or standing in them; a line's marks differ by shape on every screen.
- **The axis** goes from and to a multiple of 1, 2 or 5 times a power of ten, from nothing unless lines stay far from it, and
  writes numbers as the cells do with the decimals its steps need. Labels are thinned out, or cut when they are few texts.
- **Live:** a cell that a series reads makes only the chart's rectangle draw again.
- **Points** (2026-12-27, kind 5): two axes of numbers. The first column (or row) with numbers or days is the x of the others, kept where
  the other kinds keep a series' labels, so nothing in the format is new but the number; an older Sheet leaves such a chart out and
  says so (2.8 KB more in the charts' part, 1.9 KB in the files part, none in the program). A point without an x is not drawn; with no x at all they are 1, 2, 3. Only marks, no lines between them. A chart changed to points, or
  from them, is made again from its cells.
- **Bars** start at the top, as they are read; the files say so (Excel's own start at the bottom).

### 16.4 In files

`FORM ZSHT` (version 1, chunks added; an older Sheet passes over them): `HIDE`: a u32 for each 32 rows, the first
row the lowest bit. `FILT`: four u32 (first row and column, last row and column), then for each condition: u16 column, u8 kind (1 values, 2
conditions, 3 the largest), u8 both hold, u8 flags of kind 3 (1 the smallest, 2 per cent), u8 0, u16 how many texts (or rows), u32
their bytes, the texts with a 0 after each. `CHRT`, one a chart: u8 kind (1 columns, 2 bars, 3 lines, 4 a pie, 5 points: the labels are the x), u8 flags (1
names shown, 2 columns or bars piled up, 4 the last series a line with its own axis), u8 series, u8 the title's length, u16 the code's, the title, the code.

`.xlsx`: `autoFilter`, `hidden`, drawings and charts with their relations. `.ods`: database ranges, a row's `visibility`, `Object N` for each
chart. Both ways, through LibreOffice too: places, series, titles and names came back the same. A chart of another kind,
of parts of a hundred, two kinds in one other than columns and a line (27), or values that are not one area of cells is named as left out ("charts of
other kinds"); points are `scatterChart` and `chart:scatter`, and lines that joined them are named as lost with the details; axis titles and numbers at the points are named and the chart kept. LibreOffice 26.8 itself loses
some conditions in some directions (the test lists them); the rows hidden were right in all of them.

### 16.5 Sizes and speed

| | Bytes, before | now |
|---|---|---|
| `zenith-sheet` on disk; in memory with its data | 145,112; 198,884 | 167,704; 218,176 |
| libzt.1, the shared image | 128,672 | 130,752 |
| the filter's question, loaded for it | | 7,968 on disk, 6,592 in memory |
| the charts' part, loaded for a document with one | | 24,076 on disk, 26,396 in memory |
| the files part, loaded while a file is read or written | 96,652; 87,028 | 133,232; 118,744 |
| the PDF part | 26,680 | 27,828 |

A sheet without a chart has none of the drawing in memory; what charts are in a document (undo, moved references) and their place on the
sheet are about 5 KB of the program, the filters and SUBTOTAL about 9, opening faster about 2. The files part's readers and
writers of charts and filters are 30 KB.

Opening (FS-UAE's 68030 at 50 MHz, an emulator's figures, 14.5 says how; 10,000 cells, 2,500 of them formulas):

| | before | now | Target |
|---|---|---|---|
| own format | 1.5 s | 1.05 s | 1 s: missed by 50 ms |
| `.xlsx` | 6.5 s | 4.1 s | 3 s: missed |
| `.ods` | 10.6 s | 10.0 s | |
| 1,000 formulas; 1,000 sums | 79; 95 ms | 80; 96 ms | |
| a key typed into a cell; the cursor down a cell | 11; 20.5 ms | 11-12; 21.1 ms (20.9 for the commit before, run the same way) | |

What helped, by a profile of the 68k code in a processor simulator (Musashi): the document's cells are read where they lie, a cell's
length tested once, into 32 cells found once; a formula's references go into the same tile as the last ones without a search; one
look checks a code and finds what must be computed at each opening. In an `.xlsx` a cell written the usual way (`<c r s t><f><v>`)
whole in one piece is taken in one go; anything unusual in it comes element by element as before. Every check of the file is
still made. Of the 3.2 s of computing that are left a third is unpacking and check sums, the rest is spread thin; the part is read from the disk first.
A condition on 2,500 rows takes about 130 ms, a list of values 430 (the simulator's cycles at 50 MHz).

### 16.6 Tests

`tools/office-host-test.sh`, 175 checks on the PC: filters against the same thing done in Python; rows and columns put in and taken out,
undo; `.xlsx` and `.ods` with ten filters and five charts, read back and through LibreOffice 26.8 to both and back; charts as other
programs make them; the drawing's orders made into pictures: columns as high as their numbers, slices as large as their share,
nothing outside the chart, series told apart on 4, 8 and 16 pens; damaged copies of documents, and of the files' XML, with both.
`tools/host/ztsheet-test.sh`: the grid (16.1). `tools/office-test.sh`: the parts `filter` and `chart` on the card, charts and a filter's question
on zdesk at 4, 8 and 16 colours. Fifteen documents read by the 68k code in the simulator gave the bytes the PC gives. Never run on a real Amiga.

### 16.7 Not built

(Hidden columns: section 25.) Filters inside a "table" of an .xlsx; areas, lines and parts of a hundred piled up, lines between points; a chart's own colours; numbers at the points. A
slice's share is written beside its name instead.

## 17. Budget: as planned (2026-12-24, branch office-budget)

Section 6.2 in detail, decided before the building; section 18 says what was built. For a household, not for an
accountant: money in, money out, what was meant to be spent, what is left.

- **Its data is its own, in memory, not a Base store and not Sheet's formulas** (6.2 had both): Base's store does
  not exist yet, and a year of a household is a few thousand transactions of 22 bytes. Sums are plain additions of
  whole numbers. The formula engine is not linked into the program at all: it is in the part that makes sheets (below).
- **Amounts are whole numbers of the smallest unit** (öre: 64 bits, two decimals by default, 0-3 by the document):
  exact, and one `add`/`addx` on a 68k. Typed and imported text goes through `dec_parse` (4.2), rounded once.
- **Dates are days** in Sheet's count (1900 system), never times. Today is Sheet's `now()`, the clock's zone.
- **What a document holds:** accounts (bank, cash, savings, card; an opening balance), categories (income or
  expense, a budget a month, another for single months), transactions (day, amount, category, account, note; a
  transfer names a second account and is neither income nor expense), recurring items (weekly, monthly, yearly,
  every n; entered as transactions when their day has come, at opening and on demand, at most 60 an item at once),
  rules (a text found in a bank's note gives a category; the longest wins), and what was learnt of each bank's file
  (its heading line: which account it goes to).
- **Rules are learnt:** giving a category to an imported transaction remembers its note's first words, and gives the
  category to the other imported ones without one that have them. One step, undone whole.
- **Bank files (CSV):** UTF-8 or Latin-1, `;` `,` or tab, lines before the headings passed over, the date, amount and
  text columns found by their headings (Swedish and English) or by what they hold, dates as 2026-12-24, 20261224,
  24.12.2026, 24/12/2026, amounts with a comma or a point, spaces between thousands, a minus of any kind. A row
  already there (same day, amount, note, account) is left out, so overlapping statements can be read again.
  Nothing unsure is guessed silently: a file without a date and an amount column is refused, in words.
- **The window:** seven views chosen by segments or keys: Month (each category's outcome against its budget as a
  bar, read without colour too: an over-spent bar is striped and says by how much), Year (categories by months),
  Transactions (the month's, the year's or all; a table of the kit's, any column sorted, a text found), Accounts
  (balances), Recurring, Categories, Rules. One form line below, shown while a row is added or changed. Everything
  undone and redone without limit; every key from the keys file.
- **Useful when empty:** a first start makes a document with four accounts and a Swedish household's usual
  categories (in English, as the whole program), at `~/budget.zbudget`; no questions.
- **Out:** CSV of the transactions shown; and a month or a year **as a sheet**, made by a part
  (`/usr/lib/zenith-office/budget`) that holds Sheet's core: it builds a book (sums as formulas) and writes Sheet's
  own `.zsheet`, or hands it to the existing parts `files` (`.xlsx`, `.ods`) and `pdf` (the report printed). A part
  that loads parts: it carries their tables. The program pays nothing for any of it until a report is made.
- **The file:** `FORM ZBGT`, chunks `HEAD ACCT CATS BUDG TXNS RECU RULE BANK`; saved as Sheet's are (a new file,
  renamed).
- **Budgets:** the program under 60 KB on disk (section 7 had 80-100), the part about 80 KB, 10,000 transactions
  under 400 KB of memory, opened within a second and scrolled a row a frame on the 68030/50.
- **Later:** a year's chart, savings goals, split payments (each its own step after the first version), loans,
  several currencies, OFX/CAMT.

## 18. Budget: as built (2026-12-24, branch office-budget)

### 18.1 What is where

| File | What it is |
|---|---|
| `display/office/bgt.c`, `bgt.h` | the document: the lists (transactions kept by their days), their undo, the sums, recurring items, rules, typed days and amounts, `FORM ZBGT` |
| `bgtcsv.c` | a bank's statement read, the transactions written as CSV |
| `budget.c`, `budget.app` | zenith-budget, a package of its own |
| `bgtout.c`, `bgtout.h` | the part `/usr/lib/zenith-office/budget`: a month or a year built as a book of Sheet's |

The program links no formula engine, no decimals, no sheet grid and no PDF writer: `bgt`, `bgtcsv`, `iff`, the parts
loader and the clock's zones (for today's day, as Sheet).

### 18.2 Where it differs from the plan (17) and from 6.2

- **Amounts are read without `dec_parse`:** the digits go straight into a whole number, rounded half away from zero at
  the document's decimals (tested against Python's decimal). So the decimals are not linked either.
- **Undo is a list of small changes** (put in, taken out, replaced: 10 bytes and the element), turned round in place when a
  step is undone, so redo needs nothing more. A step that runs out of memory is still made, and says that it cannot be
  undone; the steps before it are forgotten then (their places would be wrong).
- **The sign of a typed amount comes from its category:** money spent is typed as it stands on the receipt.
- **A category that nobody has is made when it is typed**, and said; an account is not (a typing slip would open one).
- **One form line for every view** (at most six fields) instead of a window for each kind of thing.
- **The reports' part loads Sheet's parts itself:** it is linked with their tables (`zo-filesimp.c`, `zo-pdfimp.c`) and
  with the office core they call, and asks the program only for memory, texts, the loader and six of the document's
  functions (31 names). Nothing in the loader changed. The package depends on `zenith-sheet`, which brings `pdf` and `files`.
- **No icon of its own:** the launcher shows the kit's `document`, as Sheet's entry does. A new icon is a name in libzt's
  table and two pictures a theme in the display server's memory, paid by every desktop (question below).
- **The mapping of a bank's columns is not kept**, only where its lines went: the columns are found again each time,
  the same way.

### 18.3 The document, `FORM ZBGT` version 1 (frozen: docs/frozen-interfaces.md)

Big-endian; amounts are signed 64-bit whole numbers of 10^-decimals, days are Sheet's day numbers, texts a u8 length
and UTF-8. `HEAD`: u16 version, u8 decimals (0-3), u8 the decimal sign, the currency's text. `ACCT`, each: u8 number
(1-63), u8 kind (0 bank, 1 cash, 2 savings, 3 card), the opening balance, the name. `CATS`, each: u16 number (1-511),
u8 kind (0 expense, 1 income), u8 0, the usual budget of a month, the name. `BUDG`, each: u16 category, u16 month (year
x 12 + month - 1), the amount. `TXNS`, each: u32 day, the amount, u16 category (0 none), u8 account, u8 the account a
transfer goes to (0 none), u8 flags (1 from a bank's file, 2 entered by a recurring item, 4 one more part of the line
before), the note. `RECU`, each: u32 first day, u32 last day (0 none), u32 how many were entered, the amount, u16
category, u8 account, u8 to, u8 unit (1 week, 2 month, 3 year), u8 every, the note. `RULE`, each: u16 category, the
text. `BANK`, each: u32 a check sum of the file's headings, u8 account, u8 0. `GOAL` (kept for savings goals), each: the
amount wanted, u32 by which day (0 none), u8 account, the name. A reader refuses a number, a kind or a day out of range
and an account that is not there; a category that is not there becomes none; lines out of order are sorted.

`ITEM` (2026-12-26, after `CATS`), each: u16 category, u16 the category it is an item of (0 none), u8 1 when its items are
shown, u8 0; only for categories where one of them is set. An item of an item, or of itself, is refused as damage. A
Budget from before it passes over the chunk (the items are plain categories there) and does not write it back.

### 18.3b Items in a category (partner, 2026-12-26)

Subscriptions shows its month's sum; opened, it shows Netflix, Claude Code and the others. **An item is a category that
knows which one it belongs to** (`bg_cat.of`), one level deep, so transactions, budgets, recurring items, rules, the
search and undo work for items with nothing new. A category's sum is its own and its items' (`bg_cat_total`); what is on
the category itself is a line `Without an item`. Its budget is its own when it has one (the items' are then a plan inside
it), else its items' together (`bg_budget`). Which categories are open is kept in the document but is no change of it:
no undo, no question at the close. In the sheets the items stand under their category and the sums' formulas name the
categories' lines only (`=SUM(C7:C8;C10:C10)`). Not in it: items of items, one name in two categories.

### 18.4 The window

Seven views (segments at the top, F4 to F10): **Month** is a document view drawn by the program, a line a category:
its outcome, its budget and what is left, and a bar. An expense over its budget has a full bar in the danger colour
with stripes, and a negative number: three signs, two of them without colour. **Year** is the kit's table, twelve
months and the year; where the window is too narrow for the widest number in twelve columns it is another table of the
four quarters (a number cut short would read as another number). A number over its budget is red and has a `!`.
Over it, in a window at least 320 lines high, **a chart** (2026-12-26): a pair of bars a month, income (with an edge) and
expenses (solid); on another line than the first shown, that category's months, with its budget as a line and what is over it
striped and red as in Month. A click on a month shows that month. +3.0 KB.
**Transactions**, **Accounts**, **Recurring**, **Categories** and **Rules** are the kit's tables. One form of at
most six fields opens below the list for the row that is added or changed, in two rows of three: the kit's field is
never narrower than 40 units, so six beside each other do not fit a screen of 640. On a window under 300 lines the
status line gives its room to the form.

The list's own keys (Up, Down, a page, the ends) are in the keys file too: the program hands the kit the key the kit
knows. In a field the field's keys hold; only Return, Esc, save and close are the program's there.

### 18.5 Bank files

`bgtcsv.c` reads a file in one pass over its first 200 lines (the sign between fields, the headings or the first line
with a day and an amount, the days' order, the decimal sign, a column of balances) and one over all of them. The
twelve kinds in the host test are what Swedish banks' pages give (Handelsbanken's and SEB's Latin-1 with `;`,
Swedbank's line of words before the headings and twelve columns, files without headings, a balance before or after
the amount) and English ones (commas, quotes, decimal points, month first). Not understood, and said: money out and
money in as two columns; UTF-16; an Excel document under a `.csv` name. No real bank's file was at hand: the kinds
are written from what the banks' help pages describe, so a real file may still surprise (a question below).

### 18.6 Sizes (this build, 68k code; the budget of section 7 in brackets)

| | Bytes |
|---|---|
| `zenith-budget` on disk | 78,440 with items, 72,368 before them on 2026-12-26 (82,116 two days before; 80-100 KB planned; the plan of 17 said under 60: wrong by the window, 31 KB of it) |
| in memory with its data | 79 KB (140 KB) |
| of it: the window 31,200, the document 16,800, bank files and CSV 5,900, the clock's zones (today's day) 9,600, the kit's frame 3,000, the parts loader 1,500, IFF 1,400 | |
| the part `budget` | 94,940 on disk, 111 KB in memory while a report is made (Sheet's core is 80 KB of it), then given back |
| a transaction | 22 bytes and its note; an undo step 10 bytes and the element a change |
| libzt.1, the kernel, every other program | unchanged |

### 18.7 Speed (*measured* in FS-UAE, an emulator's figures: 14.5 says how; 10,000 transactions of four years)

| | 68EC020, 14 MHz | 68030, 50 MHz |
|---|---|---|
| the document (407 KB) opened | 5.7 s | 1.6 s |
| the month's view computed and drawn (208 lines in the month) | 36 ms | 9 ms |
| the year's view | 63 ms | 13 ms |
| all 10,000 lines listed and summed | 0.14 s | 43 ms |
| the choice moved a line | 115 ms | not measured |
| a line scrolled (the same with 200 lines as with 10,000) | 0.57 s on the tests' pretend card, whose copy the processor makes (14.5) | not measured |
| a text found in 10,000 notes | 3.3 s (20.5 s before the search was rewritten) | 0.9 s |
| the document saved | 5.5 s (21.9 s before ext2 wrote a block once, not six times: audit 2026-12-24 FS-06) | 1.7 s |
| a month as `.zsheet`, `.xlsx`, PDF (a household's 230 lines) | 1.8 s, 4.7 s, 5.9 s | |
## 19. Base: the design where 6.3 left it open, and as built (2026-12-24, branch office-base)

6.3 says what Base is for; 4.3 that it keeps its records in a store of its own. This section decides what those left open
(19.1-19.5, *proposed* when written, then built as written unless 19.9 says otherwise) and says what was built and measured (19.6 on).

### 19.1 In plain words

- **A database is one file, `NAME.zbase`, and it is always saved.** There is no Save: a record is on the disk when its
  field is left. Undo takes changes back (19.4).
- **A power cut never breaks the file.** Before a page of the file is changed, its old contents are written to a small
  file beside it (`NAME.zbase-j`, the journal) and that file is on the disk first. A cut at any moment leaves either the
  record as it was or as it became; the half-done change is taken back when the file is opened next. The journal is removed when Base closes the file.
- **Nothing but what is on the screen is in memory.** A table of 100,000 records opens as fast as one of 10: the rows shown are
  read by their number in the order (19.3), 128 KB of pages are kept, and that is all.
- **Sorting makes an index and keeps it.** The first sort by a field reads the table once; after that the order is there at once and is kept
  right with every change.
- **Queries are built from the table, without a language:** put the cursor on a value and say "only this", "not this", "at least this",
  "contains..."; each adds a condition, all of them or any of them must hold; a query is saved under a name. Totals (count, sum,
  average, least, largest) for each value of a field are one more command.

### 19.2 The file (frozen: docs/frozen-interfaces.md)

4 KB pages, big-endian. Each page ends in a checksum over its bytes and its own number, so a page that rotted, or lies in
the wrong place, is noticed when it is read and said ("the file is damaged"), never trusted.

- **Page 0, the header:** `FORM`, u32 4088, `ZBAS`, `HEAD` (IFF's first words: 5.3), u16 version 1, u16 12 (the page size's
  power of two), u32 pages in use, u32 first free page, u32 free pages, u32 the catalog's tree, u32 the file's id, u32 a count
  of the steps saved. The file's length on the disk may be more than its pages in use (a step taken back leaves pages behind
  the end; they are used again).
- **Every other page:** u8 kind (1 a leaf, 2 an inner page, 3 a long value's page, 4 free), u8 0, u16 cells, u16 where the
  cells' bytes begin, u16 bytes lost between them, u32 one word (a tree's first page: its owner's; a long value's and a free
  page: the next page), then the cells' places (u16 each, sorted by key), the cells from the end downwards.
- **Trees** are B+trees whose inner pages count: a leaf's cell is u8 key length, u16 value length, key, value (bit 15 of the
  length: the value, longer than 1000 bytes, lies in pages of its own, and the cell has u32 its length and u32 its first page);
  an inner page's cell is u32 child, **u32 the keys under that child**, u8 key length, the smallest key that may lie under
  it. So "the 70,000th row in this order" and "which row is this record" are each one walk down the tree (3 pages for 100,000 records):
  that is what lets the grid show any part of a big table without reading the rest. Keys are bytes compared as bytes, 64 at most.
  A tree's first page never moves (when it splits its halves go to new pages), so a tree is named by one number for good.
  A page that empties is given back; half-empty pages are not joined (a table that shrank much keeps its pages for its next records).
- **The catalog** is a tree: `T` and a table's number -> its description (name, its records' tree, each field's number, kind, name, column
  width, decimals, its index's tree, a choice's list, a link's table and shown field; the field shown first, the sort); `Q` and a query's number ->
  the query (table, the conditions, all or any, the sort, the totals' field); `N` -> the last table number given (numbers are never used twice: links name tables by them).
- **A table's records** are a tree of u32 record number -> the record: for each field that has a value u8 field number, u8 kind, the value
  (1 text: u16 length, UTF-8; 2 number: u8 sign and length, s16 power of ten, the digits' bytes: 4.2's exact decimal; 3 date: s32 days as Sheet
  counts them; 4 yes/no: u8; 5 link: u32 the other table's record number). The kind is with each value: a field whose kind is
  changed reads its old values as the new kind (a text "1974" is the number 1974; what cannot be read as it shows empty and comes back with the old kind), with no pass over the records. The tree's own word is the last record number given.
- **An index** is a tree of keys alone: a byte (0x10; 0xF0 for records where the field is empty, so they are last in both directions),
  the value in a form that sorts as bytes (a text's first 40 bytes without case, Swedish å ä ö in their order; a number as sign, exponent and
  18 digits; a date; yes/no; a link by the text it shows), then the record number. An index over a link is dropped when the linked table changes and made again at the next use.

**Limits (each said when met):** a file 2 GB; 32 tables at a time, 255 over a file's life; 64 fields a table at a time, 249 over its life; a text 32,767 bytes;
a record 66,000 bytes; a choice list 2,000 bytes; 64 saved queries of 8 conditions; 2,000 groups in totals; names 31 bytes.

### 19.3 Crash safety, exactly

A **step** (a record written with its index keys, a field added, an import's 200 rows) is all or nothing:

1. the first time a page is to change in a step, its bytes as the file has them are appended to the journal, with its number and a checksum that
   also covers a number drawn for the step;
2. before any changed page is written to the file, the journal's pages of this step get a header (the file's id, the step's number, how many pages the file had, the
   count of saved steps, how many pages follow, a checksum) and **the journal is synced**;
3. the changed pages are written, the header page last, and **the file is synced**;
4. the journal's first header is overwritten with zeros and **synced** again: the step is saved.

At open, a journal whose first header is sound and belongs to this file in this state is played back: its pages are written back group by group (a
group only when every page of it is sound: a group that is not whole on the disk was never followed by writes to the file), the file is synced,
the journal spoiled. This holds whichever of the writes not yet synced reach the disk and in whatever order, not only when writes stop in the order made:
the test loses a random half of them (19.8). A long step that fills the cache writes pages early by the same rule (one more journal group, synced, first).
Zenix has no sync of one file: `sync()` is called, three times a step (*measured*: 19.7).

### 19.4 Memory, speed, undo

- **The page cache** is 32 pages (128 KB) on a machine with less than 8 MB free, 256 pages (1 MB) otherwise (`cache-pages` in the settings sets it).
  Beside it: one record being edited (33 KB of text at most), the 48 rows last drawn, a sort's keys while an index is made (1 MB when there is room,
  less down to 16 KB otherwise: then more passes), a query's answer (4 bytes a row), undo.
- **An index is made** by reading the table once in the order entered, sorting the keys a heap at a time and putting each heap into the tree in order:
  the tree's pages are written a few times each, not once per key.
- **A query** reads the table once in the order entered (no index is used to choose rows in this version); a condition on a linked record's text reads the linked
  table once first. Its rows are sorted in memory, or, when they are more than the sort's memory holds, by walking the sort field's index with the chosen records marked.
- **Find** reads the table once and marks the records that have the text in any field; "next" then walks the shown order to the next marked one.
- **Undo** keeps, for each of the last changes, the record as it was (256 KB at most, the oldest go first); a step of many records (rows deleted, a paste) is undone whole.
  Changes to tables and fields are asked about first and are not undone.

### 19.5 What the program is

One window made of the kit's classes: tools, a line that shows the cursor's field whole (and where questions are answered), the sheet grid (5.4: the table's rows under the
fields' names; or one record as a form, a field a row; or a query's totals), the tables' names, a status line. Other programs' files (Sheet's own, .xlsx, .ods) and
PDF go through one part loaded for the moment, `/usr/lib/zenith-office/sheets`: it holds Sheet's cells and formula engine (which the existing parts `files` and `pdf` need from
their program) and loads those two itself, so Base carries none of it.

### 19.6 As built: what is where

| File | What it is |
|---|---|
| `display/office/zdb.c`, `zdb.h` | the store: pages and their cache, the journal, counted B+trees (put, delete, get, a key's number, the key at a number, cursors), the whole file's check |
| `display/office/zbase.c` | the catalog, records and their values, indexes (made a heap of sorted keys at a time), views (a table's rows in an order), queries, find, totals, CSV in and out, the three templates |
| `display/office/base.c`, `base.app` | zenith-base, a package of its own |
| `display/office/basex.c`, `basex.h` | the part `/usr/lib/zenith-office/sheets`: what is shown as a sheet (Sheet's document, .xlsx, .ods, PDF), a sheet as CSV for Base to read |
| `display/zt/ztsheet.c` | the grid's headings may be the program's (`head`: a field's name, an arrow at the one sorted by): 10 lines, nothing in libzt |
| `tools/base-host-test.sh`, `.c`, `.py`; `tools/base-test.sh`, `tools/base-check.py` | the tests (19.8) |

**The window.** Tools, the line (the cursor's field whole; questions are answered there: a name, a text to find, a list of choices), the bar for
messages and questions, the grid, the tables' names, the status line (how many records, the query in words, the order). The table: the fields' names
as headings, a row a record, the row after the last a new record. The form: a field a row, the record's place in the heading. Totals: a row a group.
What a field can be picked from (a choice's list, a link's records, the field kinds, the templates, the kept queries) is a small window with a list.
Without a database: three buttons (from a template, empty, open); started without a name, the database used last is opened.

### 19.7 Sizes and speed

**Sizes** (68k code, this build; section 7's budget in brackets):

| | Bytes |
|---|---|
| `zenith-base` on disk | 128,332 (90-110 KB: over it by the window, 36 KB, and by a store and tables of 43 KB where 25 were proposed; named for the next look at size): the window 36,100, the tables 25,600, the store 17,700 (25 KB proposed for both: 4.3), the grid 15,200, decimals 7,800, the rest the parts' loader, the clock's zones and the kit's glue |
| in memory | 158 KB with its data (150 KB + the cache), of it 33 KB the line's text buffer; the cache 128 KB (32 pages) or 1 MB (256); a record buffer of 66 KB |
| the part `sheets` | 94,756 on disk, loaded only while it writes or reads a sheet (with it the part `files` or `pdf`) |
| libzt.1, the kernel, every other program | unchanged |
| a database | 4 KB a page: 2 pages empty, the collection's template 5; 100,000 records of 10 fields (95 bytes each) 9.5 MB, an index on a text field 3.3 MB more, on a number 2.0 MB |

**Speed** (*measured* in FS-UAE, an emulator's figures, `tools/base-test.sh` on 2026-12-24 while the PC was loaded; the A1200's 68EC020 at 14 MHz with 8 MB, a cache of
32 pages; **no figure of a 68030 at 50 MHz was taken**: the run with `BASE_CONF` could not be made that day, and 14.5's factor of 3.65 is the only guide):

| | 68EC020, 14 MHz | Target (section 8, for a 68030/50) |
|---|---|---|
| a key typed into a field, to the screen (median of 191) | 39 ms; the slowest tenth 52 ms | 20 ms |
| a field left: the record written with its index keys, journal and three syncs, the row drawn | 120-160 ms in a table of 3; 0.9 s in one of 100,000 with two indexes (4.6 s the first time, its pages not yet read) | |
| a database of 100,000 records (14 MB) opened to its first rows | 1.8 s, as one of 5 records (1.0-1.8 s) | |
| sorted by a field that has its index, 100,000 records | 2.3 s | |
| the first sort by a field: its index made of 100,000 keys | **32 minutes** | missed by far: below |
| find a text in every field of 100,000 records | 6.9 minutes (before a change that should help; not measured again) | 10,000 in 1 s: missed |
| a query of one condition over 100,000 records, 25,003 rows sorted | 2.1 minutes | an indexed search of 10,000 in 50 ms: not built (19.9) |
| totals of those 25,003 rows | 10.8 minutes, the records read one by one in the sorted order (now read in the table's order, as a query: not measured again) | |
| a table of 3 records written as CSV / Sheet's / .xlsx / .ods / PDF | 2.5 / 3.1 / 4.7 / 4.6 / 5.8 s (CSV: 1.2 s of it making the file; the others load the part of 95 KB) | |
| a sheet of 3 rows read into a new table: CSV / Sheet's / .xlsx / .ods | 2.0 / 3.2 / 4.9 / 4.9 s | |
| the program's start to its window | 4.0 s (the kit's start is 3.4 s of it: section 2) | the kit's start + 0.3 s |

**What these say.** Opening, showing, moving about and typing do not depend on a table's size: that part of the design holds. Everything that reads the whole table
does not meet "responsive" on a 14 MHz machine at 100,000 records, and the making of an index is far off: 19 ms a record where reading one costs about 1 ms. Why is **not
found yet**: the memory the sort got was not logged (with little memory the keys go into the tree in many heaps, each a pass over the tree's pages; `-v` now says the
number of heaps), and the pages written when the cache of 32 fills were not counted. It is the first thing to look at, on a quiet machine, with the 68030's figures and the 4 MB
floor (`BASE_PART=speed`, `floor`: written, not run). At 10,000 records the same figures are a tenth: an index in about 3 minutes by this measure, which is still too slow.

### 19.8 Tests

`tools/base-host-test.sh` on the PC (AddressSanitizer, UBSan), 68 checks: **the store** under 4,000 rounds of random puts, deletes and rollbacks on four trees
against a sorted list (every key both ways, by number, by key; the whole file's check; reopened), three seeds; **the power cut** at every write of 60 steps with the
writes reaching the disk in order, and of 45 steps three times with any of the unsynced writes lost at random (about 4,000 cuts): the file opens, is sound, holds the step before
or the one being saved, and takes another step; **30,000 damaged copies** of a store (bytes changed, bits flipped, a page of noise, a page of another, cut short; half with the
page's checksum put right so that what lies behind it is reached) and 3,000 of a database with tables, indexes and a query, each opened, shown in every order, searched, totalled and written:
none crashes or hangs; **tables against a list of records** (8,000 rounds, three seeds: every order, queries against each record asked alone, totals, find, a linked table changed);
**written-down answers** for values, kinds, queries (20 kinds of condition), totals, fields changed, the templates, CSV in and out (quotes, line breaks, Latin-1, semicolons, tabs, no headings);
100,000 records written, indexed and queried with a cache of 32 pages. `tools/base-test.sh` in FS-UAE: the parts `rtg` (a card, 800 x 600: a database from a template, typed,
sorted, queried, totalled, the form, undo, find, a field added, written as CSV, .zsheet, .xlsx, .ods and PDF, read back on the PC; a CSV read; opened again), `big` (100,000 records), `small` (640 x 256),
`chip` (zdesk at 4, 8 and 16 colours), and by request `speed` and `floor` (4 MB). In tools/check.sh as `base-host-test` and `base-test`. Never run on a real Amiga.

### 19.9 Where it differs from 6.3 and 19.1-19.5, and what is not built

- **The form is laid out by itself** (a field a row, in the fields' order, which Table - Move the field changes); a form designed by placing fields, pictures in records, the
  rich-text field for long texts (5.5 is not built) and the card view are not there. A long text is edited in the line, as one line.
- **Reports and labels** are the PDF of what is shown (a table's or a query's rows, totals, one record's form) on the existing sheet pages; no layout of their own.
- **Queries choose rows by reading the table** (19.4); an index is used for the order only. Conditions are joined by all or any, not mixed.
- **One window on a file.** Opening the same file twice at once is not guarded against (the second would see the first's journal): to be done before two Bases share files.
- **Calculated fields** (kind 8 is kept for them), SQLite and BeeBase files, a scripting hook, mail merge: later, as 6.3 says.
- **A link shows the other table's first field** and cannot be pointed elsewhere after it is made; records that link to a deleted record show nothing there.
- **A number's decimal sign** in what is typed is a comma or a point; shown as the setting `decimal-sign` says (a point by default).
- **The icon** is the kit's `document`, as Sheet's: the launcher's icons are a fixed list inside libzt that every desktop loads, so an icon of Base's own is a question for the whole suite (section 12).
- **The package** zenith-base needs zenith-sheet (for the parts `files` and `pdf`); a package of the parts alone would spare that.
## 20. Write: the design where 6.4 leaves things open (2026-12-24, branch office-write; *proposed*, section 21 says what was built)

Delegated by the partner ("decide details, keep it lean"). What 5.3, 5.5 and 6.4 say holds; this section fixes the rest.

### 20.1 The text store (`display/office/wdoc.c`, `wdoc.h`)

- **A document is a list of paragraphs** (an array of pointers: a paragraph put in or taken out moves 4 bytes for each
  one after it; 100 pages are about 1,500). **A paragraph is its UTF-8 text in one piece of memory with some spare room**
  (not a gap buffer each, as 5.3 had it: a paragraph is seldom over 1 KB, and moving that for a key costs less than the
  gap's bookkeeping), **a run table** (where a character style begins: 4 bytes a run) and two numbers: its named
  style and its format. A paragraph holds at most 65,535 bytes; a longer one of a file is cut in two, and said.
- **Character styles and paragraph formats are kept once each in two tables of the document** and named by their
  number, as Sheet's cell styles: a character style is font, size (half points), bold, italic, underline, strike, raised,
  lowered, colour and marker colour (12 bytes); a paragraph format is alignment, indents, space before and after, line
  spacing, list kind and level, tab stops (8), "keep with the next", "a new page before" (32 bytes). The tables only grow
  while a document is open and are written anew when it is saved.
- **Named styles** (Body, Title, Heading 1-3, List, and a document's own; 64 at most) are a name, a character style, a
  paragraph format and the style that follows after Return. A paragraph carries its style's number as a label and its own format:
  applying a style sets both; changing a style changes every paragraph and run that still has the style's own looks.
  Files of other programs get the style and only what differs from it.
- **Inside the text:** a tab is U+0009, a line break inside a paragraph U+000B, a picture U+FFFC whose run names the
  picture's number in the document's list of objects (the file's own bytes, PNG or JPEG, kept as they came, and a size
  on paper). A page break is the paragraph format's "a new page before". A table is paragraphs that carry a table's number, a row
  and a column (20.6).
- **One way to change a document:** `wd_replace(from, to, piece)` puts a piece (some text with its runs, or several
  paragraphs) in place of a stretch and gives back what was there. A paragraph's looks belong to its beginning: joining two
  keeps the first one's, as LibreOffice does. Typing, deleting, pasting, bold on a stretch and replace-all are all this
  one call; a paragraph's format and the document's setup (paper, styles, header) have a second and third step kind.
- **Undo is a list of such steps**, each holding what was there before (zenith-edit's way), letters typed in a row one
  step; undoing a step makes the step that redoes it. Without limit but memory: when an allocation fails the oldest steps go first.
- **Memory:** the text, 4 bytes a run, 44 bytes and three pieces of memory a paragraph, 16 bytes a laid-out line. A
  100-page document (50,000 words, 300 KB of text, 1,500 paragraphs, 4,500 lines) is about 300 + 12 + 100 + 72 = under 500 KB.

### 20.2 Fonts and measuring (`wlay.c`)

- **Everything is measured in the font's own numbers**, never in pixels: an advance is the font's units times the size,
  kept in 1/1000 point; heights and paper sizes are in twips (1/20 point, Word's unit). So a line breaks at the same
  place on a card at any zoom, on the chipset, and in the PDF.
- **Write reads each font's widths once** (the characters the display server's fonts have: Latin, Greek, Cyrillic,
  punctuation, about 3.5 KB a face) with the TrueType reader, then gives the file back. No kerning (the reader has none).
- **The faces:** sans (Go; bold is Go Medium), mono (Go Mono), and serif when a font named for it is installed
  (Liberation Serif, 4.6: the package is still a question); italic is the upright face slanted, as the kit's. A file's font names are kept; "Times New
  Roman" and its like are shown in the serif, "Courier" in the mono, the rest in the sans. Without Liberation a Word
  file's lines break at other words than in Word: said in the manual page.
- **On the screen** the display server draws the text from its own font table, at the size in lines nearest to the
  zoom; Write places each word where the layout has it, so the rounding of a pixel font never adds up along a line.
  A client may hold 12 table fonts and the kit has 7: Write keeps the last-used few and gives back the one unused longest, as zenith-web.

### 20.3 Lines and pages

- **Lines** are broken first-fit (as Word and LibreOffice): at spaces and after hyphens; a word longer than the line is cut at a character;
  spaces at a line's end hang outside the measure; a tab goes to the paragraph's next stop, else to the next half inch.
  Justified lines spread their spare room over the spaces, but not on a paragraph's last line. A line is as high as its
  tallest run (the font's ascent, descent and gap) times the line spacing.
- **A paragraph keeps its lines** (16 bytes each: where it begins and ends, its width, height, ascent, spaces). What is
  inside a line (each word's place) is worked out again when the line is drawn, clicked or printed, by one walker.
- **Pages:** paragraphs are put down the page; a paragraph that does not fit goes on line by line on the next, but
  never leaves one line alone at a page's end or beginning when it has more (widows and orphans, as Word's default), and a
  heading stays with the paragraph after it. Headers and footers are one line each of three parts (left, middle,
  right; `&P` the page, `&N` the pages, `&D` the date), which is what Word's and LibreOffice's default header is made
  of (two tab stops).
- **What is laid out when:** a paragraph's lines are made when something first needs them; the page of each paragraph is
  known for a beginning of the document that grows: at once up to the page shown, the rest in slices of 20 ms while the
  program waits, the page count in the status line when it is done. A key re-breaks its one paragraph; when the lines
  are as high as before, nothing after it is touched and only the lines that differ are drawn; when the paragraph grew or shrank, the pages
  after it are found again up to the view at once and the rest while waiting.

### 20.4 Drawing

The page view is a `zt_docview` (5.5): the paper in the theme's field colour with a rim, text in the document's colours made readable on it (as
Sheet's cells), the cursor a bar, what is chosen on the theme's selection colour. Zoom: the paper's width fitted to the
window, the text's width fitted (the usual on a 640-pixel screen: an 11-point body is then 8 lines high), or 100-200 %.
On the chipset the pixel is taller than wide: the two directions have their own scale and the fonts are the server's
1-bit ones in pens (O_TEXT with a font of the server's table: drawn as 8 x 8 until 2026-12-26, so the words ran into
each other). Pictures are scaled by Write to the zoom and given to the server once.

### 20.5 Files

- **`FORM ZWRT`** (20.7), saved whole to a new file that replaces the old.
- **Plain text and Markdown** in the program (headings, lists, bold, italic, code as mono; a paragraph a line of plain text).
- **`.docx` and `.odt`** by a part, `/usr/lib/zenith-office/wfiles`, on Sheet's zip and XML code (`zdoc.c`), loaded for a file and
  given back. Kept both ways: paragraphs, named styles, fonts' names, sizes, the looks of 20.1, lists, tabs, page breaks, paper and
  margins, the header's and footer's text and page numbers, pictures in line, simple tables. Left out, counted and said at opening and
  before the file is written over (Sheet's question): footnotes, comments, tracked changes (the final text is kept), text boxes and
  shapes, columns, sections with other paper, fields other than page numbers, pictures beside text (put in line), merged cells.
- **PDF** by a part of its own, `/usr/lib/zenith-office/wpdf` (the writer `pdfw.c` and Write's pages), because Sheet's PDF part
  carries Sheet's code.

### 20.6 Tables, spelling, the clipboard

- **A table** is a list of column widths in the document and paragraphs that name it, their row and their column; a row is as
  high as its tallest cell and is not broken across pages; cells have thin lines around them. The cursor walks through cells as
  through paragraphs; Tab goes to the next cell.
- **Spelling** is the part `/usr/lib/zenith-office/spell` (4.5): a `.dic` and `.aff` from `/usr/share/hunspell/` read into one table (the words
  sorted, front-coded in blocks, each with its flags; the affix rules), a word checked by stripping affixes; suggestions
  from the REP table and one-edit variants; a user's word list in `~/.config/zenith-write/words`; the language a setting of the document.
  Only the lines in view are checked, a paragraph's result kept until it changes.
- **The clipboard** is 5.6: plain text for everybody, and the piece as `FORM ZWRT` in `~/.cache/zenith-office/clip-write` with the clipboard's serial.

### 20.7 `FORM ZWRT` version 1

Big-endian. `HEAD`: u16 version 1, u16 flags, u32 paragraphs, 4 char the language ("sv", "en"). `PAGE`: u32 paper width, height, the four margins
(left, right, top, bottom), header and footer distance, all twips; u8 landscape, u8 the first page's number shown (0: none on page 1). `FONT`: the
fonts' names, each u8 length and bytes. `CSTY`: 12 bytes a character style: u8 font, u8 flags (1 bold, 2 italic, 4 underline, 8 strike, 16 raised, 32
lowered, 64 an object), u16 size in half points, u32 colour (0 the theme's text, else 0x01RRGGBB; an object: its number), u32 marker colour. `PFMT`: 32 bytes a paragraph format: u8 alignment
(0 left, 1 middle, 2 right, 3 both), u8 list (0, 1 bullets, 2 numbers), u8 level, u8 flags (1 keep with the next, 2 a new page before), s16 left, right and
first-line indent, u16 space before and after, u16 line spacing in percent, u8 tab stops, u8 0, 8 u16 stops (the top two bits: 0 left, 1 middle, 2 right, 3 decimal),
all twips. `STYL`: each named style: u8 length and name, u16 character style, u16 paragraph format, u8 next, u8 kind (0 the document's own, 1 Body, 2 Title, 3-5 Heading 1-3, 6 List).
`HDFT`: six texts, each u16 length and bytes: the header's left, middle, right, the footer's. `OBJS`, one an object: u8 kind (1 a picture), u8 0, u16 width and height on paper (twips), u32 length and the file's bytes.
`TABL`, one a table: u16 its number, u16 columns, then their widths in twips. `TEXT` (may come several times; each holds whole paragraphs): for each paragraph u16 style, u16
format, u16 table (0: none), u8 row, u8 column, u16 bytes of text, u16 runs, the runs (u16 where, u16 character style), the text. `VIEW`: u32 the cursor's paragraph and byte, u16 zoom.

## 21. As built: Write's first version (2026-12-24, branch office-write)

Section 20 was the plan; this is what stands. All five stages were built: the text store, lines, pages, the window,
its own files and the PDF (1); styles, lists, headers and footers, pictures (2); `.docx` and `.odt` (3); spelling (4);
tables (5).

### 21.1 What is where

| File | What it is |
|---|---|
| `display/office/wdoc.h` | every call of the document, the layout and the files |
| `wdoc.c` | the text store (20.1): paragraphs, runs, the two tables of looks, named styles, objects, tables' columns; `wd_replace`; undo and redo; counting and finding |
| `wlay.c` | fonts' numbers into widths, the line breaker, a line walked piece by piece, pages with their rules, a table's rows (-O2: it is a key's time) |
| `wio.c` | `FORM ZWRT` written and read, a piece for the clipboard, plain text, Markdown |
| `wfont.c` | a face's widths from its `.ttf` (display/ttf's reader), the file given back after |
| `write.c`, `wview.h` | zenith-write: the window, what is where on the screen, the cursor, keys, menus, files, questions |
| `wextra.c` | pictures (through the decoder programs of display/img), tables in the window, the spelling's side in the window |
| `wprint.c`, `wprint.h` | the part `/usr/lib/zenith-office/wpdf`: the program's own lines and pages given to `pdfw.c` (which got `pw_image`) |
| `wzip.c`, `docx.c`, `odt.c`, `wfile.h`, `wfint.h` | the part `/usr/lib/zenith-office/wfiles`: both kinds read and written, on `zdoc.c`'s zip and XML code |
| `wspell.c`, `wspell.h` | the part `/usr/lib/zenith-office/spell`: the checker |
| `tools/mkspell.py` | a Hunspell dictionary packed for the checker (ZSD1); `display/office/dict/`: the Swedish and the English one, as they came |

### 21.2 Where it differs from sections 4-6 and 17

- **A paragraph's text is one piece of memory, not a gap buffer** (20.1 says why); the document is still 5.3's.
- **The dictionaries are packed on the PC, and stay on the disk** (4.5 had them read as `.dic` and `.aff` into 0.5-1.5 MB of
  memory): the Swedish list is 3.9 MB of text and 269,270 words, which a 14 MHz machine would read for most of a minute
  at every start. `tools/mkspell.py` sorts the words, packs them in blocks of 128 (each word as what it shares with the
  one before, its own letters, its flag set's number) and writes the affix rules as a table: 2.09 MB for Swedish, 318 KB
  for English. The checker keeps the blocks' first words, the flag sets and the rules in memory (74 KB Swedish, 14 KB
  English) and the 24 blocks used last (about 20 KB); a word looked up reads one block of about 1 KB when it is not
  among them. A language is a `.aff` and a `.dic` in `display/office/dict/`, a line in the Makefile, a package.
- **The checker is our own and does less than Hunspell** (4.5 said so): a word of the list; with one suffix, one prefix,
  or both where the rules cross; made of words by the compound flags (first, middle, last part, affixes inside where
  the dictionary permits, the least letters and most words, no word twice, three letters alike not written, or written
  double); parts between hyphens; capitals at a sentence's beginning and in headings; the user's own words. Not: rules by
  pattern (`COMPOUNDRULE`: 1st, 2nd), two suffixes on a word, `ICONV`/`MAP` tables, `KEEPCASE`. Suggestions: the
  dictionary's `REP` table, a capital, two letters swapped, a letter too many, a wrong or missing letter of the `TRY`
  line, two words run together; words of the list before compounds.
- **Markdown has a small reader and writer of its own** in `wio.c` (6.4 named `mdr.c`): that file is zenith-mdview's
  layout and would bring the viewer's drawing with it.
- **Sheet's PDF part carries Sheet**, so Write has its own (`wpdf`, 27 KB) around the same writer `pdfw.c`.
- **`.docx` and `.odt` are one part**, as `.xlsx` and `.ods` are (15.1), not the four of 5.7.
- **Headers and footers are three texts each** (20.3), not paragraphs: a second line or a picture in a file's header is
  said and left out.
- **A document opens at its beginning**, the cursor's place in `VIEW` is written but not followed: only the first page
  is then laid out before the window shows.
- **Not built of 6.4's first version:** a draft view without pages, merged cells, pictures with text beside them,
  section breaks, the date in a header as its own setting (`&D` is there), find by style, RTF. (Autosave and recovery: section 22.)
  A table row is not parted across pages; a paragraph has left tab stops only.
- **No serif font is shipped** (4.6's Liberation package is still a question): Write looks for `serif.ttf` and
  `serif-bold.ttf` in `/usr/share/fonts/truetype` and shows serif names in Go without them. Italic is the upright face
  slanted on a card; the chipset's fonts have no slanted form, italic text is shown upright there (and is italic in
  the PDF).

### 21.3 How a key is kept short

A typed letter goes into its paragraph (bytes moved inside one piece of memory, the runs after it shifted), the
paragraph's lines are broken again (a table look-up a letter), and the new lines are compared with the old ones: when
they are as many and as high, no page is found again and only the lines whose words changed are drawn, a left-aligned
line only from the word that changed to its end. The cursor is a bar drawn with them. Scrolling by the arrows copies
what stays and draws the new strip. The status line's word count waits until the keys rest; so does the spelling,
which then looks at the one paragraph typed in.

### 21.4 The files, what is kept and what is said

`.docx`: `word/document.xml`, `styles.xml` (styles based on each other worked out, Word's own names for Normal,
Title, heading 1-3 and List Paragraph matched to ours, the others added: 64 at most), `numbering.xml` (a list is
bullets or numbers by its level's `numFmt`; `none` is no list), the relations, the default header and footer. `.odt`:
`styles.xml` and `content.xml` (common and automatic styles with their parents, list styles, the first master page's
paper, header and footer, font faces). Written: everything of 20.1, a numbered list that begins anew as a list of its
own, pictures as their own files, tables with thin lines. Twenty-one kinds of what is left out are counted while
reading (`WL_*`, wfile.h) and said in words when the file opens, again as a question before it is written over, and
after. LibreOffice 26.8 reads both kinds as Write wrote them and gives back the same document through the other kind
(but a twip or two of rounding). Never opened in Word itself.

### 21.5 Sizes and speed

| | Bytes |
|---|---|
| `zenith-write` on disk; in memory with its data | 127,700; 134,900 (budget 130-160 KB; 200 KB) |
| the PDF part `wpdf`, loaded while a PDF is written | 27,212 on disk, 26,056 in memory |
| the files part `wfiles`, loaded while a `.docx` or `.odt` is read or written | 87,364 on disk, 90,480 in memory |
| the spelling part, loaded while spelling is on | 9,704 on disk, 8,848 in memory; with a dictionary open 19 KB more (English), 97 KB (Swedish) |
| the dictionaries (packages of their own) | Swedish 2,092,806, English 317,576 on disk |
| libzt.1, the kernel, the servers | unchanged: nothing of Write is in them |
| Sheet's PDF part | 28,184 (was 27,828): the writer's page now names its pictures |
| a document in memory | its text, 4 bytes a run, 44 bytes and three pieces of memory a paragraph, 16 bytes a line laid out |

Speed, *measured* in FS-UAE's cycle-exact 68EC020 at 14 MHz with 8 MB (the A1200; an emulator's figures, taken on a PC
that was busy with other work; 14.5 says how a 68030 at 50 MHz compares: about 3.65 times as fast). No 68030 run was made.

| | 68EC020, 14 MHz | Target (8), on the 68030/50 |
|---|---|---|
| start to the empty window | 4.2 s, of it Go's widths read 0.19 s | the kit's start + 0.3 s |
| a letter typed, to the screen (median; the fastest) | 70-75 ms; 50 ms: before the last round of work on it (below), not measured after | 20 ms: 70 ms is 19 ms there, so on the edge |
| ... of it the document and its lines; the drawing | 10-30 ms (a long paragraph the more); 4-24 ms in three calls | |
| 99 pages (872 paragraphs, 343 KB) opened: read and the first page laid out; the window shown | 2.5-3.9 s; 8.8-10.5 s after the program's start | first page within 1 s of choosing: about met at 50 MHz |
| ... all its pages found, while the program waits | found (99); not timed in that run | 3 s |
| ... saved | 61 s: the disk (ext2 writes 14 KB a second there, 15.2) | |
| ... as a PDF | 278 s, 2.8 s a page | 50 pages in 10 s: missed many times over |
| a `.docx` of 17 paragraphs with a picture and a table opened; saved; saved as `.odt` | 2.9 s; 7.3 s; 5.6 s | |
| a dictionary opened: English, Swedish | 0.08 s, 0.29 s | |
| suggestions for a wrong word: English, Swedish | 4.0 s, 11.7 s (before look-ups were made faster, below) | |
| a document's first showing with sizes of a font never used before | 13-28 s once: the display server draws each new size and keeps it on the disk | |

After that run a key's work was cut (not measured again, the PC being too busy for more emulator runs): the line
walker takes plain letters without a call (a profile on the PC: 3.0 million calls of the UTF-8 reader for 8,300 keys
became 0.87 million), the cursor's place is worked out once a key instead of three or four times, the old and new
cursor are drawn with the line's changed part instead of in rectangles of their own, and a dictionary block is
searched without copying its words. **Named for the next look at speed:** the PDF (a text order a word, each made
by `snprintf`; a line's words of one look could go as one order with their gaps), a long document's save (the disk),
suggestions in Swedish.

### 21.6 Tests

`tools/write-host-test.sh` on the PC (AddressSanitizer, UBSan), 87 checks: 300 runs of 500 random changes beside a
model of a byte and its style, everything undone and redone; lines against a second breaker written in Python that
reads the font anew (235 paragraphs on five papers, the same breaks and widths to the 1/1000 point); justified lines,
tabs, breaks, tall runs, every character's place and back; 400 paragraphs on 58 pages with no line alone and no
heading parted; pages found again after a change against pages found from the beginning; `FORM ZWRT` there and back,
20,000 damaged copies, cut at 150 places; the clipboard's piece; Markdown and text; `.docx` and `.odt` there and back,
through LibreOffice both ways, two files made by hand with what Write does not keep, 32,000 copies with damaged XML
(packed again by the test, so the damage reaches the readers) and 600 damaged zip files; the PDF's pages read back by
poppler line for line, its fonts, Ghostscript; tables' rows and pages; the checker on a small dictionary with every
rule it knows, 20,000 damaged dictionaries, and beside Hunspell itself on 4,229 English and 3,000 Swedish words (one
judged otherwise). **The window itself runs on the PC too** (`tools/write-view-test.c`): `write.c` and `wextra.c` as
they are, on stand-ins for the kit, the display library and the parts' loader that check every drawing order. So what
a key draws is a number (a letter at a line's end: 12 orders where the whole view is 315; sixty lines down by
copies: 7 % of sixty whole views), the questions and choosers are answered by the test, the files the window saves
are read back, and 12 runs of 2,500 keys, clicks, drags and answers at random must leave the document in order with
nothing drawn outside what was asked; a third of those runs have allocations that fail now and then. It found two faults before the first emulator run of them: a style applied
through a pointer into the looks' table, which had moved when the table grew (freed memory read: on an Amiga, wrong
looks or worse), and a picture's screen copy kept after its document. **When memory runs out:** sixteen things (an edit, looks, a format, the setup, undo, the pages, each file kind read and
written, the PDF, the checker) are done again and again with the first, second, third ... allocation failing, until each
gets through (520 failures): the document must stay in order, an edit that said no must have changed nothing, and
nothing may be left behind. That found a paragraph without lines after a failed layout (a crash at the next key; a
paragraph now always has a line, a document a page), a loop that never ended when pages could not be found, and two
pieces of memory not given back (Markdown's reader, the PDF without its font). `WRITE_FUZZ=N` multiplies the random
runs. `tools/write-test.sh` in FS-UAE: the parts `rtg`, `files`,
`spell`, `small` on a card, `chip` on zdesk at 4, 8 and 16 colours, `speed` and `floor` when asked for. Never run on a
real Amiga.

## 22. Unsaved work kept: Write, Sheet and Budget (6.1, 6.4; 2026-12-26, branch office-keep)

`display/office/keep.c`, one set of code for the three. (Base saves every record as it is left: 19.) The user's own file
is never written by this: a copy lies beside the system's other caches, and only the user's Save touches the document.

- **Where:** `~/.cache/zenith-office/unsaved/PROG-TIME-CLOCK` (hexadecimal; the folder is the user's alone, 0700). Its bytes are
  the document as Save writes it (`FORM ZWRT`, `ZSHT`, `ZBGT`), then the document's whole path and 32 bytes: the process, the
  time, the size and time the document's own file had, the path's length, the document's length, 0, `ZKP1`. The programs pass
  over what follows a `FORM`, so a copy can also be opened by hand.
- **When:** three seconds after the last change; the next at least `autosave` minutes later (1; 0-60, 0 never), after three
  seconds' rest, or without a rest once three times that has passed. A copy that takes long moves the next one away, so it
  takes at most a fiftieth of the time. Written beside and renamed (`iff_save`), as every save. A failure is said once.
  When the display goes away under the program, the copy is written at once. Sheet, which sleeps until an event, wakes for it
  only while a change waits.
- **When it goes:** at a save, at another document, at a close, at "Do not save". Budget's changes that are undone
  back to the file's state are no changes (its states are counted); Write and Sheet count an undone change as one, as their
  question at the close always did.
- **At a start** the newest copy whose program no longer runs (its process number and name) is asked about in the bar: Get it back,
  Throw away, Later; after the last two the next older one is asked about, after the first it waits for the next start. A copy taken back is the program's own from then on, under
  the document's name when its file is as it was, else untitled, and so is work on another program's file (`.docx`, `.xlsx`,
  CSV ...), whose own things are not in the copy. Changes the program made itself since its start (Budget's recurring items of the day) are
  not asked about; the user's are.
- **Damaged copies** (a wrong end, a length that does not fit) are never offered; half a copy (`.new`) goes after an hour.
- **Sizes:** `keep.c` 4.0 KB of code; zenith-write 120,116 -> 125,808 bytes, zenith-sheet 174,912 -> 180,468, zenith-budget 78,440 ->
  84,036. Memory while a copy is written: the packed document once, twice for a moment when it cannot grow in place.
- **Tests:** `tools/write-host-test.sh` (part `view`): Write's window on the PC dies and starts again, 17 checks and 60 damaged
  copies; `tools/budget-test.sh kept` and `tools/office-test.sh kept`: the program killed in FS-UAE, the work taken back and
  saved, the document read on the PC. Never run on a real Amiga.

## 23. File, Recent (6.1; 2026-12-27, branch sheet-fill)

`display/lib/recent.c` (`display/recent.h`), taken out of zenith-edit and now used by it, Sheet, Write, Budget and Base: `~/.config/PROG/recent`, a whole path a
line, the newest of 12 first; File, Recent shows ten, fewer when the menus would pass the server's 4096 bytes. The office programs look at their document's path
in every pass of their loop, so a file opened, dropped, taken back or saved under another name is in the list without a call at each of those places. The file is read
again before it is written: two windows of a program share it. A file that is gone is said when it is picked, and stays in the list. Edit's own code left a path out that did
not fit, and every pick after it opened the wrong file; the list ends there now. About 2.2 KB in each office program, 0.8 KB in Edit. Tests: `tools/write-host-test.sh view` (Write's window
on the PC: 7 checks), `tools/office-test.sh kept` (Sheet's file, written in FS-UAE). Never run on a real Amiga.

## 24. The function groups (5.2, 5.7; 2026-12-27, branch sheet-fn)

123 functions more (`display/office/fxmore.def`): loans, savings and depreciation (PMT ... NOMINAL), the days money is counted by (YEARFRAC, NETWORKDAYS,
WORKDAY, DATEDIF ...), statistics (STDEV and its family, percentiles, ranks, correlation, the normal, binomial and Poisson distributions, MAXIFS, MINIFS) and
mathematics, number bases, bits and units (CONVERT). Newer names of the same (STDEV.S, NORM.DIST) have numbers of their own, so a formula comes back as typed.

- **One part, not three** (`/usr/lib/zenith-office/functions`, 41 KB; 53 KB with T, chi-squared and F): three share their arithmetic and would each carry it. The names, the numbers of arguments
  and the flags are in every program with the engine (2.5 KB), so a formula is checked, shown and saved without the part. It is loaded the first time one of them is *computed*
  (`fx_load`, set by Sheet) and stays. Without it, and in Base's and Budget's parts, which use none of them, they answer #NAME?; Sheet says why, from its main loop.
- **Numbers by pointer** (`fxmore.h`): `ad(a, mu(b, c))` on 12-byte numbers handed over whole made 74 KB. The answers lie in a ring of 256, a loop keeps what was
  answered before it (LOOP, LOCK), and the part was 41 KB.
- **Roots** (RATE, IRR, XIRR): two sides go out from the guess until the sign changes, then the chord with halvings. The middle and tail of the normal curve: a series without
  differences, a continued fraction; NORMSINV by Halley's steps from a fraction near by. 13 digits or better in the tests' lists of 900 numbers.
- **Where Excel and LibreOffice differ, Excel's answer** (MROUND of two signs, ATAN2(0,0), EFFECT of 0 ...). CONVERT's units are the defined ones.
- **Files:** the newer names get Excel's `_xlfn.` and LibreOffice's `COM.MICROSOFT.`, NORMSDIST, NORMSINV, CHIDIST, CHIINV, FDIST and FINV its
  `LEGACY.`: OpenFormula's own FDIST and FINV count from the left, so a bare one read from .ods is F.DIST or F.INV (`of_text`); both ways tested.
- **T, chi-squared and F** (2026-12-27, 19 names): two curves (the incomplete gamma and beta function) and one way back. Their scale is
  Stirling's formula around the curve's middle, so many degrees of freedom lose no digits; the way back steps on the area's logarithm against
  ln v, which bends one way only, so it cannot run in circles. Right to 12 digits or more against exact sums, parts down to 1E-200 and
  degrees up to 100,000. At most 10^10 degrees, whole (cut); a curve that needs more than 200,000 terms (chi-squared or F with
  thousands of millions of degrees near its middle) is #NUM!, as Excel's limits are. A negative x is #NUM! (Excel's way).
- **Not in it:** bonds (PRICE, YIELD ...), complex numbers, Bessel functions, ROMAN's shortened forms. The byte code
  has 3 numbers left for functions; after those it needs an operation with a wider one.
- **Found by it:** a power above 9999 was refused (`1.0001^20000` said #NUM!, in Calc too): `dec_powi` counts any whole power now.

Cost: `zenith-sheet` 3.7 KB, `budget` and Base's `sheets` 2.9 KB each. Tests: `tools/office-host-test.sh functions` (276 formulas against LibreOffice, 21 against exact sums, .xlsx and .ods both ways),
`tools/office-test.sh kept` (the part loaded in FS-UAE). Never run on a real Amiga.

## 25. Hidden columns (2026-12-27, branch sheet-hide)

Data, Hide columns (Alt+B) and Show hidden columns (Alt+V: the ones between the chosen columns, or all). As rows hidden by hand (16.1):
formulas count them (SUBTOTAL too, as Excel's), copying takes them, a block pasted goes into them; the arrows, Find, Replace, the sum at the bottom, printing and charts pass over them.

- **A bit of the width** (`CW_HID`, 0x8000 of `colw[]`, `bk_chid`, `bk_width`, `bk_wide`): columns put in and taken out, undo and the width kept come with
  what the widths had already. One undo entry a column, so 256 at a time at most.
- **The grid** asks `colw()` as before: 0 pixels is a column that is not shown (`zt_sheet_col` steps over them, as `zt_sheet_row`). An accent line at a letter's right edge says where some are.
- **Files:** `FORM ZSHT`: the chunk `HCOL`, pairs of u16 first and last column; an older Sheet passes over it and shows them. `.xlsx` a `col`'s `hidden`, `.ods` a column's
  `table:visibility`; a file that hides every column to the last one keeps those shown, said when it is opened.
- **Cost:** `zenith-sheet` 2.6 KB, Base 0.7 KB (the grid), the parts that print and read files a few hundred bytes.
- **Tests:** `tools/office-host-test.sh columns` (undo, columns put in, the three files, LibreOffice both ways, the PDF, a chart), `tools/host/ztsheet-test.sh` (the grid's pictures with random
  columns hidden), `tools/office-test.sh filter` (the keys, in FS-UAE). Never run on a real Amiga.

## 26. Series piled up (2026-12-27, branch sheet-hide)

The chart's window has "Piled up" beside "Their names below", for columns and bars only: each point is one column, the series on top of each other from
the first one; numbers below zero go the other way from zero, each pile by itself (as Excel's). The axis reaches the piles' ends, added exactly.

- **`CF_STACK` 2** in the flags of `CHRT` (`ch_stacks()`: other kinds do not look at it). An older Sheet draws the columns beside each other and keeps the flag until the chart is changed there.
- **Files:** `.xlsx` `grouping` `stacked` with `overlap` 100, `.ods` `chart:stacked`. Lines piled up and `percentStacked` are still said to be left out.
- **Tests:** `tools/office-host-test.sh chart` (lengths, order and zero read from the drawing, both kinds, three files, LibreOffice both ways), `tools/office-test.sh chart` (the keys,
  in FS-UAE). Never run on a real Amiga.

## 27. An axis to the right (2026-12-27, branch sheet-hide)

"Last one: axis to the right" in the chart's window, for columns and lines with two series or more: the last series is drawn as a line by an axis of its own at the
right edge (rain as columns, warmth as a line). The lines across belong to the left axis; the right one has short marks. A line over columns has the ground at its
sides, and the text's colour where there are only four pens.

- **`CF_AXIS2` 4** in the flags of `CHRT` (`ch_second()`: other kinds, and a chart with one series, do not look at it). It goes together with 26: the others piled up.
- **Files:** `.xlsx` a second group, `lineChart`, with axes of its own (`axId` 3 and 4); `.ods` the series' `chart:attached-axis` `secondary-y` and class `chart:line`. Read when the second
  group is one line on another axis; several series to the right, or two kinds on one axis, are still said to be left out.
- **Tests:** `tools/office-host-test.sh chart` (the line's place by the right axis' numbers, three files, LibreOffice both ways). Never run on a real Amiga.

## 28. Lists in { }, and SUMPRODUCT with conditions (5.2; 2026-12-27, branch sheet-lists)

`{1,2;3,4}` in a formula, and what a list does where one value is wanted: the operator or function is computed for each of its
values and gives a list again. Inside SUMPRODUCT an area of cells does the same, as in Excel: `SUMPRODUCT((A1:A99="food")*B1:B99)`,
`SUMPRODUCT(1/COUNTIF(A1:A9,A1:A9))`.

- **A list is an area.** While a formula runs its lists lie on a sheet of their own (`FX_SCR`, number 253, never one of the document's), each in columns of
  its own from row 0, so every function that takes an area takes a list, unchanged. Its texts are the formula's own memory, and it is emptied with that.
- **Two operations more:** `OP_LIST` (u8 length, u8 columns, the values as the code has them elsewhere) and `OP_LIFT`, one byte before an operator or function inside
  SUMPRODUCT: only those formulas are new to an older Sheet, which keeps their values. Outside SUMPRODUCT an area where one value is wanted is still the one on the formula's row or column.
- **Which arguments are one value** is in a function's flags (`FNF_S0`-`FNF_SN`): LARGE's second, VLOOKUP's first and third, COUNTIFS' every second. Without `FNF_REF` all are.
- **Shapes:** a list of one row or column goes with every row or column of the other; where one ends before the other, #N/A (Excel's; LibreOffice cuts to the shorter).
- **Whole columns:** the last row is computed first. When it gives 0, FALSE or "" the rows below the last one in use are left out; else they are all computed, to 65536 values.
- **Not in it:** a list as IF's or CHOOSE's condition, formulas that fill several cells ("array formulas": their values are kept, said at opening).
- **Files:** `.xlsx` as typed; `.ods` has ; and | where Excel has , and ;.
- **Found by it:** a `.ods` of ours did not say how its texts are compared, so in LibreOffice `"a"="A"` was false and `*` in COUNTIF was not a wildcard:
  `table:calculation-settings` says it now, and the first functions' formulas go through both files as well.
- **Cost:** `zenith-sheet` 5.9 KB, the part with the sheets for Base and Budget the same.
- **Tests:** `tools/office-host-test.sh lists` (LibreOffice's values, both files both ways, what is refused, computed again after a change), `formulas` (random ones, and random code), `tools/office-test.sh kept` (in FS-UAE).
  Never run on a real Amiga.
