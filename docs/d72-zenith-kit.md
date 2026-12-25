# D72: the Zenith kit round - the kit as one shared library, fonts, widgets, the server's wishes

Revision 1, 2026-12-15, branch `d72-kit`: the design (sections 1-9) before any code; what was built follows in
section 10. The work list is the main session's (the tools helper's wishes, docs/d71-zenith-tools.md 11.4, and the
leftovers of docs/d70-zenith.md 29), in this order: (1) libzt, libdisplay and the parts of libz every Zenith program
uses as **one shared library**; (2) monospace fonts right in every theme; (3) the kit widgets the tools wanted;
(4) the server and kernel wishes; (5) the kit's redraw leftovers. Facts marked *measured* were taken with the
project's cross compiler on this branch's build; FS-UAE figures are an emulator's and labelled.

The partner's spirit for Zenith holds for every item: a modern desktop, not bloated; snappy like AmigaOS; small;
modular, loaded on demand; correct drawing before speed; only what changed drawn again.

## 1. In plain words

- Every Zenith program carries its own copy of the widget kit, the display library and libz: about 50-55 KB of each
  80-110 KB file, loaded again for every program running. After this round the kit is **one file,
  `/lib/libzt.1`, in memory once** for all Zenith programs, as an AmigaOS library is. A program file shrinks to its own
  code (25-50 KB); the library's code (about 73 KB) is loaded with the first Zenith program (the session) and shared.
- Code in every theme is shown in a fixed-width font (Go Mono), so it lines up.
- The kit gets the pieces the small tools had to draw themselves: a table with sortable, resizable columns, a
  segmented header button, an inline message bar, a canvas for a program's own drawing, an italic font.
- The display server lets the desktop's own user read their screen (screenshots without a set-user-id helper), takes
  a bigger clipboard or a file name on it, and has a frameless window above the panel for picking a region. The
  kernel counts each process's CPU time and the idle time, so the system monitor shows real figures.
- Lists and the file manager draw only the rows that changed or scrolled into view.

## 2. The kit as a shared library (DESIGN D13 stage 2, for the kit)

### 2.1 Why now, and what was measured

D13 section 9 left shared libraries for later; D27 section 8 decided when: "the desktop (block 5) has its client
library, which every graphical program will carry", with its shape: a library written for Zenix with a settled
interface, opened by name, its data per opener in a register, a file magic of its own, ZEXE and ZEX2 unchanged, and a
program that opens no library paying nothing. D70 8.4 named libzt the candidate. The tools helper measured the cost
(docs/d71-zenith-tools.md 11.3): every tool over its budget by 12-22 KB, the kit about 50-55 KB of each file.

*Measured* (this branch, `make`, 68k bytes): the Zenith programs' files today

| Program | File | text | data | bss |
|---|---|---|---|---|
| zenith (the session) | 105,200 | 92,975 | 62 | 86,400 |
| zenith-files | 103,668 | 89,021 | 154 | 71,184 |
| zenith-term | 104,756 | 91,931 | 626 | 97,760 |
| zenith-calc | 86,572 | 75,933 | 230 | 61,344 |
| (the others: section 10) | | | | |

A prototype (scratch build, not committed): the kit, libdisplay, the PNG reader, tinfl, the keys parser and the libz
functions the programs use, linked once as shared code: **67.6 KB code + 5.5 KB constants** shared, 1.4 KB table
(341 slots) + 1.1 KB data + 13.7 KB bss a process; the programs linked against it: zenith 31.2 KB of text (was 93.0),
zenith-files 43.3 (89.0), zenith-term 49.9 (91.9), zenith-calc 29.4 (75.9). 147 symbols are imported by the 13
programs (134 functions, 13 data).

### 2.2 Choices considered

1. **gcc's `-mid-shared-library`** (uClinux's): every function reloads `a5` from a table by library number; D13 9
   measured +5.9% instructions and 792 indirect calls in `sh`. Costs every call of every program. Rejected (as D13).
2. **AmigaOS's jump table with a base in `a6`:** the kit's 147 entry points would each need a stub that loads the
   base, and the kit's callbacks into the program (a button's function, a list's rows, the hooks) would run with the
   library's register state; the kit's C code would need its globals reached through the base by hand. Rejected: a
   rewrite of the kit for a calling convention C does not have.
3. **The program as ZEX2 (pure) and the library sharing its `a5`:** one table for both needs the library's table
   slots at the same offsets in every program: the linker cannot be told that. Rejected.
4. **Chosen: the library is pure code with its data reached through `a5` (D13's `-msep-data`, unchanged); the
   program is ordinary private code (ZEXE-like, absolute addresses relocated at load) compiled with `-ffixed-a5`, so
   it never touches `a5`; the kernel binds the program's references to the library's symbols at load, from the
   library's export table.**
   - **No cost a call:** a program calls `zt_button` with the same `jsr abs.l` as today, straight into the shared code;
     the library reaches its globals as a ZEX2 program does (D13 3: 5 clocks a global with the 16-bit table).
   - **Callbacks just work:** the program's code never changes `a5`, so when the kit calls a button's function `a5`
     is still the library's, and when that function calls back into the kit it is right. libgcc's functions save and
     restore `a5` (callee-saved) and call nothing of the kit; a signal handler gets `a5` from the kernel (D16's frame
     sets it from `struct proc`'s `a5`, as for ZEX2).
   - **The kernel reuses D13's segments whole:** the library's code is a segment (found by its file's key, checksummed,
     `ETXTBSY`, the mount generations, references, the crash check, `free`'s and `ps`'s shared figures, D41/D60's
     read-only global pages, D54's private copy under the debugger). A process has one segment: for a library program
     it is the library. The program's own code is private, as every ZEXE program's is today: each Zenith program runs
     once (its windows are one process), and its own code is 25-50 KB.
   - **What it costs:** `a5` is not a free register in the program's code (D13 3 measured gcc using it 124 times in
     `sh`: a small loss); a program that would run twice carries its own code twice (none does).

### 2.3 The formats (new magics; ZEXE and ZEX2 unchanged)

**The library, `ZLB1`** (tools/mkzexe.py `--lib`): ZEX2's layout and rules exactly (shared part first, then from
`text_size` the data part: table, `.got.plt`, `.data`, `.bss`; two relocation lists, both inside the data image; no
relocation in the shared part; every rule D13 4 lists), with its own header:

```
+0   u16 0x4AFC (ILLEGAL: a library is never run), u16 0
+4   'ZLB1'
+8   text_size, +12 data_size, +16 mem_size, +20 nrel_code, +24 nrel_data, +28 reloc_off   (as ZEX2)
+32  exp_off     the export table's offset in the shared part (4-aligned; in ZEX2 the stack size)
+36  nexp        its entries: u32 link addresses (below text_size: code or constants; from text_size: the data
                 part); slot i is export i of the library's list, for ever
```

ZEX2's 40 bytes exactly, so the header is inside fill_v2's check that the file did not change between its two reads
(review 7c). The library's own build number is the long word before the table (no slot; the kernel does not read it).

The export table lives in the shared part as constants (link addresses, never relocated): the kernel reads it from
the segment it already checksummed; no per-process copy, no per-spawn relocations for it.

**The program, `ZEXL`** (a ZEXE that imports from one library; an older kernel refuses it as "not a Zenix program"):

```
+0   bra.w, +4 'ZEXL'
+8   image_size, +12 mem_size, +16 nreloc, +20 reloc_off, +24 stack_size   (as ZEXE: its own image, relocated)
+28  nimp        imports, after the nreloc relocations: nimp pairs of u32 (place, slot << 16 | addend & 0xFFFF):
                 place a 32-bit word of the image (even), slot the library's export, addend signed 16-bit
+32  lib[24]     the library's path, absolute, 0-terminated within the 24 bytes
```

Any absolute path is accepted (review 5): the library runs inside the program's own process as its own code would,
so a program naming another file gains nothing it could not do in its own code. A **set-user-id ZEXL program is
refused** (review 4: the library is opened with the caller's rights and could be the caller's): none needs it.

**Linking a program** (`build/zl/libzt.imp.ld`, made from the export list): every export is an absolute symbol
`zt_button = 0xE0000000 + slot * 0x10000;`; mkzexe turns every `R_68K_32` naming one into an import (the addend from
the relocation). gcc's tail calls and long branches to an import (`bra.l`/`bsr.l`, `R_68K_PC32`) are rewritten in
place to `jmp`/`jsr abs.l` (the same six bytes) and become imports; any other relocation naming an import is refused
(PC-relative data, 16-bit). A program with constructors (`.init_array`) is refused: `_zlstart` runs none. A
program needing a symbol the list lacks fails to link with that name: it is appended to the list (section 2.5).

### 2.4 The kernel: why, and how little

Sharing memory between processes is the kernel's: the segment's owner, references, the checksum, `ETXTBSY`, the
MMU's read-only pages. User space cannot do it without a new system call that hands out shared code, which would be
the same code plus a protocol. So the loader learns `ZEXL`, reusing what is there:

1. `zexe_bad`'s checks for the program's first seven words; `nimp` against the file; the library's path checked.
2. The library opened as a program is (`fs_exec_open`: the user's execute permission), its header read and checked
   (`zex2_bad`'s rules plus `exp_off`/`nexp` inside the shared part), its segment found (`seg_find`).
3. One block for the process: the program's image and bss, the library's data part (16-aligned), the stack, the
   arguments. The program's image is read and relocated (`fill_fs`); the block's rest cleared; the library's data
   part filled by `fill_v2` (the segment found, or loaded and listed by it: the same code path as a ZEX2 program).
4. The imports read (at most one per long word of the image, review 2: the kernel heap's table, 8 bytes an import, is
   at most twice the image) and each checked before it is applied (its place a whole even word of the image; its slot below `nexp`);
   a refused one fails the spawn and the block, written only inside, is freed (review 13). Where an import points is
   the program's own business: it is written only into its own image (review 7a). Applied as
   `word = (e < text_size ? code + e : libdata + e - text_size) + addend`, `e = export[slot]`.
5. `a5` = the library's data part (the first frame, as for ZEX2); `p->seg`, `p->code`, `p->csize` the library's.
   The entry is the program's image start.

A slot past the library's `nexp` refuses the spawn with "library too old" in the kernel log (the program was built
against a newer library), and only that line (its own return code inside the loader, second review). A full segment
table (`NSEG`) is said once a boot ("NSEG full: a private copy") instead of every program silently loading its own. The library's loader state is kmalloc'd, not on `proc_load`'s
stack (review 3: D26's deepest chain of nested loads). *Measured*: 1,520 bytes of kernel.bin with the CPU count and
the crash line's `image+` offset (review 8); the RAM floppy had 284 bytes left, so the RAM disks give 2 KB and 1 KB
(`RAMDISK_K` 639 -> 637, the mount tests' 638 -> 637), the way every kernel growth was paid. `NSEG` 8 -> 12 (review
9: the library takes a slot beside sh, login, ssh and an old copy after an update). The debugger's part (`dbg.kmod`)
takes a breakpoint in a `ZEXL` program's own image, also in a process it attached to. A breakpoint in the library's
code works only in a program started under the debugger (it gets a private copy of the library, D54 10); attached to a
running Zenith program, whose library the session shares, it is refused with `ETXTBSY` (review 1, second review).
zdb names addresses in the library from `LIBRARY.map` beside it (`/lib/libzt.1.map`, nm -n's format, as a program's
`PROG.map`), so a breakpoint by a library function's name, a stop in it and a crash's `code+N` get names.
- **Protection, said openly (second review):** a library's file mode `0711` (execute only) does not keep its code from
  its users: every user of it runs it in their own process and may read it there. And a program that runs foreign code
  inside itself (zine's AmigaOS programs, a guest) must never be ZEXL: the foreign code's `a5` would reach the kit's
  data. zine and the guest are ZEXE (the Makefile says so where they link); the a5 check of mkzexe covers what is linked,
  not what a program loads at run time.

### 2.5 Versioning: old programs keep working

- **What is frozen now, and what later (review 6):** the kernel's side is frozen at once: the magics, both headers, the
  import entries, the export table's meaning, `a5` = the library's data part. The kit's side - the slot list and the
  layouts below - is **package-internal until the developer kit ships** (decisions.md 2026-12-14): every program that
  uses it is in the package `zenith`, built with it; the rules below hold from now on as a build aid and become the
  frozen promise with the developer kit.
- **The export list** `display/zt/libzt.exports` is append-only: a line is a slot for ever (a removed function keeps
  its line, pointing at a stub that says so). A new kit function is appended; the library's `nexp` grows; older
  programs use the slots they know. A program built against a newer list on an older library is refused at load with
  the reason ("library too old"), never run half bound.
- **What the program sees is frozen with the slots:** the meaning of every exported function, the layout of every
  exported data object (`zt_th`, `zt_font`, `zt_caps`, the hooks, `zerrno`, `dpy_w`...) and of every struct a program
  reaches into (`zt_w`, `zt_win`, `zt_theme`, `zt_prefs`, `zt_dmg`, `dpyfont`, `dpycaps`, `dpyev`...): they grow only
  at the end, and only where the kit, not the program, allocates them; `zt_theme` and `zt_prefs`, which programs keep
  in their own memory, are frozen at their size. This round adds the fields the new widgets need first.
- **A change that cannot keep that rule** makes `/lib/libzt.2`: both files may be installed, each program names its
  own. ZEXE and ZEX2 stay as they are; nothing else changes for any other program.
- **Layouts have a version mark too (second review):** the slots version functions and data by name; a struct that
  grew is not a new slot. So whenever an exported layout grows, a symbol `__zl_abi_N` is defined in the library
  (display/zt/zlstart.c) and appended to the list; `tools/mklib.py` writes the newest one into `libzt-abi.h` and
  crt0-zl.S refers to it (a word after the entry code: an import like any other). A program built against the new
  layout then needs that slot and is refused by an older library ("library too old") even if it calls only old
  functions. `__zl_abi_1` marks this round's layouts.
- **The build checks it:** `tools/zlib-host-test.sh` compares the list with main's (a changed or removed line fails),
  and every program's link fails on a missing export.
- **Updates (review 12):** the package `zenith` installs `/lib/libzt.1` before its programs (the list's order); a
  program started in between is refused ("library too old"), never run half bound. A rename-over keeps the old copy in
  memory until the last program using it ends (the session's restart).

### 2.6 What is in the library, and what stays in the programs

In `/lib/libzt.1`: libzt (zt.c, theme.c, choose.c and this round's widgets), libdisplay, the keys parser
(display/lib/keys.c), the PNG reader with tinfl (the theme's pictures), zpk (the theme's picture packs), and the
libz functions any Zenith program or the kit uses (gc'd to the export list; libz has state: the allocator, `zerrno`,
the output buffer, so the programs take every libz function from the library and link no libz of their own).

Stays in each program: its own code; `imgload` (8 KB of buffers a process, used by six of the thirteen), the
decoders' client, `menutext`, `mousefile`, the editor's and terminal's models, the tools' frame `zx.c` (the tools
helper's, until it moves to the kit's widgets: section 7), libgcc's helpers (64-bit division: stateless).

**Load on demand:** the library is loaded by the first program that names it (in a session: `zenith`, at login) and
shared by every Zenith program after; when the last one ends it is freed (D13's rule). Its parts are not split
further: one segment, one checksum, one read. A classic program (zdesk, files, the text tools) pays nothing.

### 2.7 The build

- `link/zlib.ld` (pure.ld with the library's header first), `user/crt0-zl.S` (the ZEXL header block; the entry pushes
  `main` and calls the library's `_zlstart(main, argc, argv)`), `display/zt/zlstart.c` (`_zargv`, `main`, `_zexit`:
  libz's `_zstart` with `main` passed in).
- The library's objects are pure builds (`tools/purecc.sh`, `.po`); every object linked into a library program is
  built with `-ffixed-a5`; `tools/check-a5.sh` fails a library program whose code (libgcc's excepted: they save and
  restore it and call nothing) writes `a5`.
- `tools/mklib.py`: the export list -> the export table's assembler, the programs' `libzt.imp.ld`.
- The Makefile's Zenith programs link `crt0-zl.o`, their own objects, `libzt.imp.ld` and libgcc; the package
  `zenith` carries `/lib/libzt.1`.

### 2.8 Tests

- **Host:** `tools/mkzexe-test.sh` grows: a ZLB1's header, table and lists (a relocation in the shared part refused as
  for ZEX2; an export into neither part refused); a ZEXL's imports (a PC-relative or 16-bit reference to an import
  refused, the addend kept, a missing export a link error). `tools/mkbadzexe.py` writes corrupt ZEXL and ZLB1 files
  (an import outside the image, odd, a slot past `nexp`, a library path outside `/lib`, a library that is a ZEX2, a
  library missing, an export outside its parts).
- **FS-UAE** (`tools/zlib-test.sh`, new; and every Zenith test, which now runs the library): two Zenith programs share
  one copy (`free`'s "shared code", `ps`'s SHR); the library is freed after the last; the corrupt files are refused
  with their reasons and nothing runs; a program built against more slots than the library has is refused ("library
  too old"); `ETXTBSY` on writing `/lib/libzt.1` while in use, a rename-over picked up by the next start; a crash in a
  program leaves the others (the library's checksum said intact); signals into a library program (its handler runs
  with the library's `a5`); the debugger sets a breakpoint in the program and in the library.
- **Sizes and start times** before and after for every Zenith program (file, resident, the library once), section 10.

### 2.9 Risks, said openly

- **The kit's interface is young** (D27 8's warning): this round freezes what it exports. Mitigated by the slots'
  append-only rule and `libzt.2` beside `libzt.1` for a break; until the developer kit (decisions.md 2026-12-14)
  ships, every program that uses the library is in the package `zenith` and is rebuilt with it.
- **A damaged library hurts every Zenith program at once** (no MMU): the checksum at every start and at a crash says
  so, as D13 does for `sh`; with the MMU on (D41/D60) the library's pages are read-only.
- **`-ffixed-a5` must hold in every object of a library program:** the build check (2.7) is the guard (it reads the
  disassembly, so hand-written assembler is covered too). A program that runs foreign code (zine, a guest) may never
  be ZEXL: a guest's a5 would reach the kit.
- **The checksum at every start** (seg_find sums the whole segment, about 19,000 long words for 76 KB): *estimated*
  15-25 ms a Zenith start on a stock 68020; D13's open audit item (the lazy sum) would remove it.

## 3. Monospace fonts in every theme

*Read:* tools/mkthemes.py names `font-mono go 14` in Daylight, Heritage and Undercity (`go` is proportional); only the
terminal's `term-font` is `go-mono`. So the kit's `ZF_MONO` is proportional and code does not line up (the tools'
`zx_mono` loads Go Mono itself). The fix: the three themes' `font-mono go-mono 14`; the kit checks a mono role it
loads (`DPYFF_PROP` set: Go Mono at that size instead, said once with `-v`), so a user's theme naming a proportional
font there still gets code aligned; the user's own mono font (`zt_prefs.font[1]`) the same. Paths checked: the
editor (zenith-edit's text view), the terminal (its own `term-font`), the help viewer and the Markdown viewer (code
blocks through `ZF_MONO`), zenith-files' list (none), zenith-settings' font preview.

## 4. Kit widgets (d71 11.4 items 2 and 5)

All drawn with section 29's model: a change damages the widget's own rectangle (or the rows involved), each damaged
rectangle drawn clipped in one batch; nothing else moves on the screen.

- **`zt_table(cols, ncol, count, cell, fn)`** (`ZW_TABLE`): a header of columns (a click sorts by the column,
  again: reversed, an arrow shows which; the program's `sort` callback reorders its rows), columns resized by
  dragging the line between two header cells (the widths kept in the widget; `zt_table_widths` gives them to the
  program to remember), virtual rows (only the visible ones asked for), the choice and hover drawn as two rows, the
  keys of a list (arrows, Page, Home, End, Return: `fn`), a scroll bar, a right-aligned column flag for numbers, an
  icon in the first column. `struct zt_col { const char *name; short w; unsigned char flags; }`.
- **`zt_segment(labels, n, sel, fn)`** (`ZW_SEGMENT`): buttons side by side with one chosen (a header's views: Day
  / Week / Month, the calculator's modes); keys Left/Right when focused.
- **`zt_infobar()`** (`ZW_INFOBAR`) with `zt_info(w, kind, text, buttons, fn)`: an inline bar in the window, never a
  requester: `ZTI_INFO`, `ZTI_OK`, `ZTI_WARN`, `ZTI_ERROR` in the theme's colours (accent, ok, warn, danger), up to
  three buttons (an action: Retry, Undo, Open), `zt_info_timeout(w, ticks)` for one that goes by itself; hidden (no
  room) while empty, so showing it relays the window out once.
- **`zt_canvas(w, h, draw, input)`** (`ZW_CANVAS`): a program's own drawing in a kit window: `draw(w, x, y, ww, hh)`
  is called with the damaged part only (clipped); `zt_draw_part` damages a part of it; `input(w, ev)` gets the
  pointer and keys while it has the focus. Replaces the tools' "own window drawn by the program" for one area.
- **`ZF_ITALIC`**, a font role: the theme's `font-italic NAME SIZE` (the three themes: `go-italic 14`). No new font
  file: the server's TrueType path takes a name ending in `-italic` whose own `.ttf` is missing as the base font
  slanted: `ttf2font -s` shears the outlines by 12 degrees before rasterizing (the advance widths unchanged), into its
  own cache (`/var/cache/fonts/go-italic/14.aa`). An older server says the font is not there and the kit falls back
  to `ZF_UI` (the dim colour, as the tools did).

## 5. The server and the kernel (d71 11.4 items 1, 6, 7, 8)

- **The desktop's user may read their own desktop (item 1).** `DPY_REMOTE`'s `RM_INFO`, `RM_PIXELS` and `RM_WINS`
  answer the session's user (`session_uid`, set at the session's hello) as well as root; every other op
  (`RM_MENUPICK`, `RM_POINTER`, `RM_FRONT`, `RM_UI*`, `RM_GADGETS`, `RM_MENUGET`) stays root's. Why it is safe: only the
  session's user and root may be clients of this server at all (displayd's hello rule), so the desktop shows only
  windows of that user and root; no session (dlogin's login screen, a password typed there) means `session_uid` < 0
  and nobody but root reads. A root program's window shown on the user's desktop is readable by the user (root chose
  to show it there), said in the man page. Then zenith-shot asks the server itself and `/lib/zenith/grab` and its
  set-user-id bit can go (the tools helper's change: section 7).
- **A bigger clipboard, or a file (item 6).** The server takes up to `DPY_CLIPBIG` (1 MB) when it has the memory
  (fast RAM first; -ENOMEM keeps the old one, as before); `DPY_CLIPMAX` (64 KB) stays the number older programs
  check. A new type `CLIP_FILE` "file": an absolute path (UTF-8, one line), for "copy a big picture as its file".
  An older server answers -E2BIG past 64 KB: a program then offers the file instead.
- **`WK_OVERLAY` 5 (item 8):** no frame, no shadow, above the panel and every window, not in the window list or
  the focus cycle, gets the pointer and keys while shown (a region picker over the whole screen); one at a time a
  client; ended by its client (or the client's end).
- **CPU time (item 7):** the 100 Hz tick adds one to the running process's `cpu` (the idle process's when nothing
  runs: the idle count); `struct uproc` grows by `u32 cpu` at its end (`SYS_procinfo` passes the caller's size, so
  old programs are untouched; slot 0, "idle", answers the idle count). A sampled count, as Unix's: a process that runs
  between ticks is not seen; good enough for a monitor's percentages over a second. *Estimate:* 20-40 bytes of kernel.

## 6. The kit's redraw leftovers (d70 29)

- **Widgets drawn whole inside their damage:** a list's, a grid's and the new table's rows outside the damaged
  rectangle are skipped, not sent and clipped (the rectangle being drawn is known: `zt_dmg_draw`'s current one).
- **zenith-files' multi-selection and scrolling:** a selection change damages the cells whose state changed; a
  scroll by fewer rows than the view moves the rows that stay with the server's copy (`dpy_copy`, the D28-style row
  copy on the card) and draws only the rows that came into view; the same in the kit's list, grid and table.

## 7. For the tools helper: dropping the local copies (migration notes)

The tools (display/ztools, the tools helper's) are not changed here; they are linked against the library (their
link lines and `-ffixed-a5` only, so their sizes are measured) and keep `zx.c`. When they move:

- **zx's table** (`struct zx_table`, `zx_table_*`) -> `zt_table`: `cell(row, col)` becomes `cell(w, row, col)`;
  `icon(row)` returns an icon's name (as `zt_list`'s) instead of an id; `colour(row, col)` stays (`zt_table_colour`);
  sorting: `w->value` holds the row chosen, `zt_table_sorted(w, col, desc)` calls the program's sort; widths in
  units become pixels in the widget (`zt_px`).
- **zx_seg** -> `zt_segment` (labels, the chosen one in `value`, `fn` on a change).
- **zx_bar** -> `zt_infobar` + `zt_info` (kinds ZXI_INFO/OK/ERR/ASK -> ZTI_INFO/OK/ERROR, a question is a bar
  with buttons; the password field in a bar stays the program's: a `zt_field` made secret by `zt_secret`, added
  here).
- **The clipboard in a field** (2026-12-24, the audit's desktop-08): `zt_field` copies its text with Ctrl-C, cuts it
  with Ctrl-X and puts the clipboard's text (to its first line's end, as far as the field holds) in at the cursor
  with Ctrl-V; Amiga+C, X, V the same. A secret field is never copied. 368 bytes of the library.
- **Waiting** (2026-12-24, desktop-16): a program with nothing due calls `zt_step(-1)` and is not run until an event;
  `zt_step` returns after every event, so "has the field changed?" needs no timer. The kit wakes by itself only while
  an inline bar with a time is up. A program names what else is due (a job's pipe, a second's sample) in its wait.
- **zx's own window drawing** -> one `zt_canvas` for the program's own area beside kit widgets.
- **zx_mono** -> `zt_font[ZF_MONO]` (fixed width after section 3).
- **italic in the dim colour** -> `ZF_ITALIC`.
- **/lib/zenith/grab** -> `dpy_remote(RM_PIXELS)` as the session's user (section 5), then the helper and its
  set-user-id go from the package.
- **the region picker's `WK_GUEST`** -> `WK_OVERLAY` (above the panel).
- **the monitor's CPU estimate** -> `uproc.cpu` differences over a second; idle from slot 0.
- **copying a screenshot over 64 KB** -> `CLIP_SET` up to 1 MB, or `CLIP_FILE` with its path.

## 8. Interfaces (claimed in docs/claims.md and frozen in docs/frozen-interfaces.md first, each in its step's commit)

The file magics `ZLB1` 0x5A4C4231 and `ZEXL` 0x5A45584C, their headers (2.3), the import entry and the export table's
meaning; `/lib/libzt.1` and the append-only `libzt.exports` slots, the exported data's and structs' layouts (2.5);
`a5` in a library program = the library's data part (the start contract); the widget kinds `ZW_TABLE` 17,
`ZW_SEGMENT` 18, `ZW_INFOBAR` 19, `ZW_CANVAS` 20, the font role `ZF_ITALIC` 6, `ZTI_*`, `ZTC_*`, `ZWX_SECRET` 1; the theme
keys `font-italic`; the `-italic` font name rule and `ttf2font -s`; `RM_INFO`/`RM_PIXELS`/`RM_WINS` for the session's
user; `DPY_CLIPBIG` 1 MB and `CLIP_FILE` "file"; `WK_OVERLAY` 5; `struct uproc`'s `cpu` (UPROC size 36) and slot 0's
idle count.

## 9. Order of work (my hours), each step tested and committed

1. This note; the claims and frozen entries (0.5 h).
2. The shared library: mkzexe's ZLB1/ZEXL, mklib, crt0-zl, the kernel loader, dbg.kmod, the Makefile, the tests;
   every Zenith program moved; sizes and start times (8-10 h).
3. Fonts (1 h). 4. Widgets and italic (4-5 h). 5. Server and kernel wishes (3 h). 6. Redraw leftovers (2 h).
7. The whole suite named in the brief; the note's "as built"; the Knowledge note.

## 10. As built (2026-12-15, branch `d72-kit`)

### 10.1 The shared library (section 2)

Built as designed, with the review's findings (one independent design review of section 2, its 13 findings taken:
the numbers in 2.3-2.9 name them). Departures and things found while building:
- **gcc's tail calls:** `-O2`/`-Os` code ends many functions with `jra func` (`bra.l`, `R_68K_PC32`) to an import - a
  PC-relative branch to an absolute symbol, wrong after loading. mkzexe rewrites such a `bra.l`/`bsr.l` in place to
  `jmp`/`jsr abs.l` (the same six bytes) and makes it an import (1-10 a program); any other PC-relative reference to an
  import is refused (the host test checks both).
- **Shared objects built with `-ffixed-a5`:** the objects a Zenith program shares with classic programs (imgload,
  menutext, mousefile, zdesk's keys reader, cfgfile, tdefl, the terminal's model and pty layer) are built with
  `-ffixed-a5` for everyone (a register fewer for gcc in zdesk, gzip, term); mkzexe's disassembly check found tdefl
  using `a5` before the flag reached it.
- **Constructors:** `link/user.ld` only defines `__init_array_start/end` when something refers to them, so the ZEXL
  link asks for them (`-u`) and mkzexe refuses a program whose arrays are not empty.
- **The kernel** (proc.c's `zexl_bad`, `lib_open`, `lib_bind`, the `ZEXL` path in `proc_load`; dbg.kmod's breakpoint
  rule; main.c's `image+` crash offset; `NSEG` 12): kernel.bin 245,476 -> 246,996 bytes with the CPU count (1,520); the
  RAM disks 639 -> 637 and 638 -> 637 KB. "library too old" is followed by the loader's general "a relocation points
  outside the program" line (one more line in the log, no more bytes for a second reason).
- **The export list** has 221 slots: libzt's whole public interface (also what no program calls yet: the developer
  kit's), libdisplay's, the keys files', `_zlstart`, and the 61 libz functions the Zenith programs and the kit use.
- **Per-process data:** the library's table, data and bss are 15.0 KB a Zenith process (table 1.4 KB, data 1.1 KB,
  bss 12.5 KB: the theme 1.5 KB, the fonts 2.1 KB, libdisplay's queue and ring 3 KB, the PNG CRC table 1 KB, the
  environment 1 KB); theme_load's 2 KB copy of the old fonts moved from static data to a malloc while it runs.

**Sizes** (68k bytes; the program's block = its image, bss and, for a ZEXL program, the library's data part; the
heap and stack are unchanged). The library: `/lib/libzt.1` 90,904 bytes, **86,064 shared** (code and constants, once
in memory for all), 14,976 of data a process.

| Program | File before | File after | Block before | Block after |
|---|---|---|---|---|
| zenith (the session) | 105,200 | 39,132 | 145,088 | 86,400 |
| zenith-files | 103,668 | 56,328 | 110,464 | 71,184 |
| zenith-view | 79,600 | 29,812 | 87,392 | 46,688 |
| zenith-term | 104,756 | 59,120 | 135,840 | 97,760 |
| zenith-settings | 97,660 | 48,840 | 119,568 | 79,136 |
| zenith-edit | 111,892 | 60,488 | 125,232 | 81,920 |
| zenith-calc | 86,572 | 39,672 | 99,504 | 61,344 |
| zenith-monitor | 79,160 | 32,156 | 85,856 | 47,392 |
| zenith-shot | 91,964 | 44,448 | 98,304 | 59,424 |
| zenith-software | 78,756 | 31,716 | 90,528 | 52,128 |
| zenith-mdview | 87,732 | 39,796 | 107,296 | 68,064 |
| zenith-help | 104,476 | 55,612 | 125,888 | 85,392 |
| all twelve | 1,131,436 | 537,120 | 1,330,960 | 836,832 + 86,064 shared |

(The "after" files carry this round's widgets in the library: section 4 added about 10 KB of shared code.) A session
with one program (zenith and zenith-files) holds 255.6 KB of blocks before and 157.6 + 86.1 = 243.6 KB after; with
three (and zenith-term) 391.4 against 341.4 KB; every further Zenith program saves 38-45 KB. The disk: 594 KB less for
the twelve.

**Load figures** (FS-UAE's A1200, a 68EC020 at 14 MHz with 8 MB fast RAM: **an emulator's figures**, not a
hardware claim; `tools/zlib-measure.sh`: each program's `--version` three times, the loader's work up to libz's option
parser; the ZEXL build with a small program holding the library, as the session does): see 10.6.

### 10.2 Fonts (section 3)

The three themes name `font-mono go-mono 14` (tools/mkthemes.py; the themes and their packs made again) and the
built-in default is Go Mono; the kit replaces a proportional mono font (`DPYFF_PROP`, a user's `font-mono`) by Go Mono
at its size. The editor (ZF_MONO), the Markdown viewer and help (the tools' `zx_mono`, which now finds the theme's mono
fixed) line up in every theme; the terminal keeps its own `term-font`.

### 10.3 Widgets (section 4)

`display/zt/ztw.c` (8.0 KB of 68k code at -Os; zt.c +1.6 KB for the hooks, the field's secret, the skipped rows and
the scroll copy), behind `display/zt/ztint.h` (the library's inside: never exported). As designed; the table's `fn`
runs on Return and a double click (a single click chooses), its header's own row has no hover. `ZF_ITALIC`: the
themes' `font-italic go-italic 14`; displayd-zenith makes `NAME-italic` without a file of its own from NAME's .ttf with
`ttf2font -s` (the outline sheared by 12 degrees before rasterizing, the advances kept: ttf-host-test checks the lean
and the advance), cached as `/var/cache/fonts/go-italic/SIZE.aa`; an older server: the UI font. The gallery's command
`kit` shows them all (zt-test's part kit, the screenshots in 10.7).

### 10.4 The server and the kernel (section 5)

As designed. `remote()` lets the session's user (`session_uid` > 0, never root's greeter) read `RM_INFO`,
`RM_PIXELS` and `RM_WINS` in displayd-zenith (the base displayd stays root-only); `DPY_CLIP` takes up to `DPY_CLIPBIG`
(1 MB); `WK_OVERLAY` 5 is a fourth layer in front of the bars, not managed (no frame, no `EV_WM_NEW`, no
`EV_WM_CLICK`: the session never sees it), focused when it opens, one a client (-EBUSY); the tick's `current->cpu++`
and `uproc.cpu` (slot 0: idle). The other helper's tools are not changed here: section 7's notes say what they drop.

### 10.5 Redraw leftovers (section 6)

The kit's list, grid and table skip every row outside the rectangle being drawn (`zt__clip`, set while a damaged
rectangle or a part is drawn); a list's and a table's scroll by fewer rows than the view copies the rows that stay
(`dpy_copy`, one order) and draws the rows that came in, the bar and the hovered row (`zt__scroll`). zenith-files:
a selection's change (a click, Shift-click, Space, select all, Esc, a click on nothing) draws the cells whose state
changed (a snapshot of the view's selection before it); a move of the cursor or the thumb by fewer rows than the view
copies the rows that stay; a page (the bar's track) and a jump still draw the view whole.

### 10.6 Load figures (FS-UAE's A1200, 68EC020 14 MHz, 8 MB fast RAM: an emulator's figures)

`tools/zlib-measure.sh`, each program's `--version` (the file read, relocated and bound, libz's option parser
answering before any window), three runs, the median; after: the library held by another program, as the session
holds it in a desktop.

| Program | before | after |
|---|---|---|
| zenith | 0.187 s | 0.178 s |
| zenith-files | 0.186 s | 0.190 s |
| zenith-view | 0.143 s | 0.164 s |
| zenith-term | 0.186 s | 0.194 s |
| zenith-settings | 0.174 s | 0.176 s |
| zenith-edit | 0.196 s | 0.201 s |
| zenith-calc | 0.152 s | 0.179 s |
| zenith-monitor | 0.136 s | 0.155 s |
| zenith-shot | 0.163 s | 0.179 s |
| zenith-software | 0.145 s | 0.155 s |
| zenith-mdview | 0.160 s | 0.175 s |
| zenith-help | 0.187 s | 0.205 s |

**The load is 0-27 ms slower, not faster:** reading 25-60 KB less is outweighed by the check of the library's 86 KB
in memory at every start (`seg_find`'s checksum, D13 7: about 21,500 long words; D13 estimated 10-25 ms for sh's 72 KB
on the stock A1200, which these figures match) and by binding 200-500 imports. The window's start is mostly the theme
and the fonts (docs/d71-zenith-tools.md 11.5: 1.1-4.3 s), unchanged. The cure is the open audit item OS-14 (the
shared code's check made lazy: before the first run after a write, not at every reuse); with the MMU on the library's
pages cannot be written at all, so the check could be skipped there. Not built here (a kernel rule of D13's, for its
own design step); said in 10.8.

### 10.7 Tests (2026-12-15, FS-UAE fast mode unless said)

- **New:** `tools/zlib-host-test.sh` (the library and the thirteen ZEXL files loaded as the kernel loads them, every import
  checked against the ELF; the refusals; the list only grew); `tools/zlib-test.sh` (65 checks on a 68020 and on a
  68030 with memory protection on: sharing, freeing, a crash's `image+N`, a signal handler, `ETXTBSY` and a rename,
  seven corrupt or refused programs, the CPU count: a busy second counts 100 ticks to the program, a second asleep 100
  idle ticks); zt-test's part `kit` (the table sorted both ways, a row chosen, a column dragged 170 -> 200 pixels, a
  segment, the bar's button and its time out, the canvas's press, an overlay in front and focused with a second one
  -EBUSY, the session's user reading its desktop and another user refused); ttf-host-test's slant (an I of 23 lines
  leans 4 pixels, the advance kept).
- **Passed:** every host test (`tools/check.sh`'s HOST list: zup-host-test and zld-host-test after their fixes for
  the library: the package's file list, zld's ZEXL links left out); mmu-test, svc-test, pure-test, signal-test,
  zdb-test, usize-test; zt-test, zsession-test, zfiles-test, zview-test, zterm-test, zedit-test, ztools-test (the
  six tools on the library, three themes and 640 x 256: 31 checks), zenith-test,
  dpy-test, rtg-test, card-test; dpy-mmu-test on its second run (the first: a key's echo landed in front of a
  `dpytest: info` line on the 68040, the value itself right).
- **zsettings-test:** 40 of 41 checks pass; its `flicker` part's hover check (a quarter of the window at most) fails in
  the full run (89,304 and 114,904 pixels in two runs) and passes alone (40,656, as main's). Main's own build fails the
  same check in its full run (hover1, 84,144 pixels, measured the same day): the full run's timing, not this branch.
- The screenshots of the kit's window: zt-test's `OUT/zt-kit-daylight.png`, `-undercity.png`, `-heritage.png`.

### 10.8 What is left

- **The tools helper's side (section 7):** zenith-shot still uses `/lib/zenith/grab` (the server now answers its
  user directly), its region picker `WK_GUEST`, its clipboard 64 KB; the monitor estimates CPU from the run queue; the
  tools keep `zx.c`'s table, bar, segments and `zx_mono`. Each has its kit piece now; their code is theirs to move.
- **zenith-edit and zenith-term** still copy at most `DPY_CLIPMAX` (64 KB); with displayd-zenith's 1 MB they could
  copy more (a paste asks the length first).
- **The start's checksum** of the library (10.6): OS-14's lazy check, or none while the MMU guards the pages.
- **Smaller per-process data:** the library's bss (12.5 KB a Zenith process) holds libdisplay's 2 KB queue and 1 KB
  ring, the PNG CRC table (1 KB, could be built when first needed), the environment's 1 KB.
- **Not done:** the theme icons for the tools (d71 11.4 item 4, not in this round's list); an italic flag for labels
  (the role exists: `zt_text(win, ZF_ITALIC, ...)`); real hardware (nothing here ran on a real card or a real 68020:
  the start's checksum cost is to be timed on the stock A1200).
