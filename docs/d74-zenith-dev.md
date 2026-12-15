# D74: the Zenith developer environment - programs made on Zenix itself

Revision 1, 2026-12-15, branch `d74-dev`: the design (sections 1-9) before any code; what was built follows in section
10. The approval is docs/decisions.md 2026-12-14, "A development environment in Zenith": the editor's Build and Run
(done in stage 13), then a developer step: a Zenith developer kit (libzt's headers and library, example programs, a
guide, a "new Zenith app" template), Lua for Zenith programs, and zdb in a window. Facts marked *measured* were taken on
this branch's build; FS-UAE figures are an emulator's and labelled.

The partner's spirit holds for every item: modern but not bloated; small and instant; loaded on demand (nothing here
costs a user who does not install it); every key configurable; three themes, scale 1, 1.5 and 2; only what changed is
drawn again.

## 1. In plain words

- **A Zenith program can be written, built, run and debugged on Zenix itself.** `zenith-new hello` makes a folder with
  a Makefile, `main.c` and a launcher entry; the editor builds it with F7 and runs it with F5; `tcc -zenith` compiles it
  against the shared kit `/lib/libzt.1` exactly as the PC's build makes the system's own Zenith programs.
- **A small program can be a Lua file:** `zenith-lua app.lua`, with a module `zt` for windows, widgets, events,
  timers, the clipboard and the file chooser.
- **zdb in a window:** `zenith-debug prog` shows the source with breakpoints in the margin, steps by lines, the calls,
  the local variables and the registers; a crash opens at its line.
- **One package, `zenith-dev`**, holds all of it (headers, the start file, the import list, the template, the
  examples, the guide, zenith-lua, zenith-debug, zenith-new). Not installed, it costs nothing.

## 2. Before the new work: four leftovers (the brief's step 0)

1. **libzt.1 exports `tinfl_decompress`** (a new slot at the end of `display/zt/libzt.exports`); zenith-archive and
   zenith-pdf drop their own 8 KB copy and take the library's (D71 13.5).
2. **zenith-shot asks the display server itself** (`DPY_REMOTE`'s `RM_INFO`, `RM_WINS`, `RM_PIXELS`, which
   displayd-zenith answers for the session's user since D72 5): `/lib/zenith/grab` and its set-user-id bit leave the
   package (one privilege path less).
3. **The tools on the kit's widgets where simple.** Read before deciding (d72 7): every tool draws one window of its own
   through `zx.c` (a header, a sidebar, the table, the bar, the field, all placed and drawn by the program); the kit's
   table, segments and bar live in kit windows (`zt_w` trees laid out by the kit). Moving a tool is rebuilding its
   window, not swapping a call. The simple parts are taken now: `zx_mono` returns the theme's `ZF_MONO` (fixed width
   always since D72 3: no private Go Mono load), italic text uses `ZF_ITALIC`. The table, segments and bar of each
   tool move when that tool's window is next reworked (said in section 10, not done silently).
4. **libz's memcpy and memmove by long words when the ends are unaligned.** The 68020 and later read and write a long
   word at any even or odd address (more bus cycles than an aligned one, far fewer than four byte moves). Now: bytes
   unless both ends are 4-aligned. New: bytes until the destination is aligned, then long words read through a packed
   type (gcc emits one `move.l`), then the tail. Measured before and after in FS-UAE (an emulator's figures) with a
   small test program.

## 3. The native toolchain for Zenith programs

### 3.1 What the PC does today (read from the Makefile, D72 2.7)

objects built with `-ffixed-a5`; `gcc ... crt0-zl.o OBJECTS libzt.imp.ld libgcc.a` with the constructor arrays' bounds
asked for; `tools/mkzexe.py` turns the ELF into a `ZEXL`: imports from every `R_68K_32` naming an import symbol
(0xE0000000 + slot << 16), a `bra.l`/`bsr.l` (`R_68K_PC32`) to one rewritten in place to `jmp`/`jsr abs.l`, every other
reference to an import refused, constructors refused, and any use of `a5` outside libgcc's functions refused (it reads
objdump's disassembly).

### 3.2 zld writes ZEXL

zld already gives ZEXE and ZEX2 byte for byte as ld + mkzexe.py (D52 5). It learns the third format the same way:

- **The import list is an input file** like any other: a file that is neither an object nor an archive and holds only
  assignments `NAME = NUMBER;` (one a line, `/* */` and `#` comments) is read as ld reads such a linker script: each an
  absolute symbol, defined where the file stands among the inputs (archives searched after it do not pull a member for
  it). So `build/zl/libzt.imp.ld` serves gcc's link and zld's unchanged, and on Zenix it is
  `/usr/lib/zenith/libzt.imp.ld`.
- **The format is chosen by crt0's magic** at offset 4, as today: `ZEXL` gives the ZEXE layout (link/user.ld's) with
  the import table after the relocations, the header's `nimp` filled; crt0-zl's 24-byte library path checked as
  mkzexe checks it (under `/lib/`, no `..`, no `//`, at most 23 bytes).
- **Imports, as mkzexe.py:** an `R_68K_32` to an absolute symbol in the import range with the low 16 bits clear is an
  import `(place, slot << 16 | addend & 0xFFFF)` (the addend within 16 bits, the place an even word of the image), the
  word itself written as ld writes it (the symbol's value plus the addend); an `R_68K_PC32` in code whose two bytes
  before are `60 FF` or `61 FF` with addend 0 is rewritten to `4E F9`/`4E B9` and becomes an import of addend 0; any other
  relocation naming an import is refused with its place and name. Imports sorted by place.
- **Constructors refused** (`.init_array`/`.fini_array` not empty), as mkzexe.
- **`a5` refused**, which on Zenix has no objdump: zld decodes the 68k code itself. A compact decoder (the 68000-68060
  integer set and the 68881 general forms the build's code can hold: lengths of every instruction and extension word,
  and every register field - effective addresses with their index registers, address-register operands, `movem`
  masks, `link`/`unlk`, `exg`, `cmpm`, `addx`/`subx` -(An), `cas2`/`chk2`/`moves`'s register words, bit fields' EAs)
  walks every kept code section of the program's objects (members of an archive named `libgcc.a` exempt, as mkzexe
  exempts libgcc's functions) from its start and names the first function using `a5`. The same linear walk objdump
  does (a jump table in code is read as instructions by both). **Checked against objdump:** the host test runs the
  decoder over every object of the build (every function of the ZEXL programs' objects, which must say "no a5", and
  libc.a's, which uses `a5` in about 1,400 places) and compares function by function with objdump's verdict.
- **Byte for byte:** every ZEXL program of the build (the thirteen Zenith programs and the tools) linked by zld equals
  what gcc + mkzexe.py make (`tools/zld-host-test.sh`, which left them out until now).

### 3.3 tcc builds for Zenith: `tcc -zenith`

- **`-zenith`** (a Zenix option, read by the driver before tcc's own parser) makes a Zenith program: the include path is
  tcc's own headers then `/usr/include/zenith/{user,display,display/zt}` instead of the C library's (a Zenith program
  uses libz from the library, as every Zenith program on the PC does), `__ZENITH__` defined, `a5` reserved (below),
  and the link is `zld -o OUT /usr/lib/zenith/crt0-zl.o OBJECTS /usr/lib/zenith/libzt.imp.ld -lgcc`: no C library,
  no floating-point printf, the library's libz.
- **`-ffixed-a5`** (implied by `-zenith`; accepted alone, as gcc's) keeps `a5` out of the object. tcc's code generator
  never allocates `a5` (its registers are d0-d4, a0, a1, a6 the frame: m68k-gen.c), so what remains is inline
  assembly: with the flag, an `asm` naming `a5` (an operand, a register variable, a clobber) is refused with a message.
  zld's check (3.2) stays the guard for everything else (zas sources, objects from elsewhere).
- **`-g`** keeps tcc's stabs (it makes them already) and has the driver ask zld for the program's map and debug lines
  beside it (`PROG.map`, `PROG.dbg`, section 6); without `-g` nothing more is written.
- The PC's cross compiler (`build/tcc/m68k-tcc`) takes the same options, so the host test builds the examples there
  and FS-UAE builds them again on Zenix: the objects compared byte for byte.

### 3.4 Headers and files on Zenix (package `zenith-dev`)

| Path | What |
|---|---|
| `/usr/include/zenith/user/libz.h`, `usys.h`, ... | libz and the system calls (the source tree's paths kept below `/usr/include/zenith`, so their relative includes hold) |
| `/usr/include/zenith/kernel/*.h` | the kernel headers those include (errno, dirents, the debugger's protocol ...) |
| `/usr/include/zenith/display/display.h`, `proto.h`, `keys.h`, `zt/zt.h` | libdisplay, the protocol, the keys files, the kit |
| `/usr/lib/zenith/crt0-zl.o` | the start (ZEXL header, `/lib/libzt.1`, the ABI mark) |
| `/usr/lib/zenith/libzt.imp.ld` | the import list (the library's slots), for zld and for gcc |
| `/usr/share/zenith-dev/template/` | `zenith-new`'s files |
| `/usr/share/zenith-dev/examples/` | the C and Lua examples (section 4) |
| `/usr/share/doc/zenith-dev/guide.md` | the guide (section 8), read in zenith-mdview or zenith-help |
| `/bin/zenith-new`, `/bin/zenith-lua`, `/bin/zenith-debug` | the template's maker, Lua for Zenith, the debugger's window |

The header list is not written by hand: the Makefile asks gcc for the headers `libz.h` and `zt.h` include (`-MM`)
and copies exactly those. `zenith-dev` depends on `devel` (tcc, zld, zas, zdb, libgcc) and `zenith` (the library).

### 3.5 The ABI: frozen now

D72 2.5 kept the kit's slot list and layouts "package-internal until the developer kit ships". This is that kit, so
from this round they are the frozen promise (docs/frozen-interfaces.md, D74): every slot of `libzt.exports` keeps its
meaning for ever (append only, a removed function keeps a slot that says so), every exported data object and every
struct a program reaches into grows only at its end and only where the kit allocates it, `zt_theme` and `zt_prefs`
keep their size, a layout that grows gets the next `__zl_abi_N`, and a break makes `/lib/libzt.2` beside `.1`. The
D72 test that compares the list with main's (a changed or removed line fails) is the build's guard.

## 4. The template and the examples

- **`zenith-new [-l] NAME`** (a shell script, `/bin/zenith-new`): makes `NAME/` in the current folder with
  `Makefile`, `main.c` (a window with a label and a button, the theme's way: `zt_open`, a box, `zt_window`, `zt_run`)
  and `NAME.app` (the launcher's three lines); `-l` makes `main.lua` and a Makefile that runs it instead. The
  Makefile's targets: `all` (`tcc -zenith -g`), `run`, `debug` (`zenith-debug ./NAME`), `install` (the program to
  `~/bin`, the `.app` to `~/.config/zenith/apps`), `clean`. A name is letters, digits, `-` and `_`; an existing
  folder is refused.
- **The editor:** Build -> "New Zenith app..." asks for a folder and a name in the kit's file chooser (its Save
  form), runs `zenith-new` there and opens `NAME/main.c`; F7 builds (make, as before), F5 runs (`make run`).
- **Examples** (`/usr/share/zenith-dev/examples/`, each a folder with a Makefile): `hello` (a window, a label, a
  button), `list` (a list with Add and Remove buttons and a field), `canvas` (a canvas drawn in the theme's colours,
  redrawn only where damaged, clicks draw dots), `form` (a settings-like form: a group with checks, radios, a slider,
  a field and Apply/Revert, written to `~/.config/form-example/settings`); the same four in Lua.

## 5. Lua for Zenith: `zenith-lua` and the module `zt`

### 5.1 Why a program of its own

`/bin/lua` is a plain program over the C library (Lua needs stdio, floating point printf, setjmp, the maths
library); the kit is in `/lib/libzt.1`, reachable only from a ZEXL program, whose code may never touch `a5`. So
`zenith-lua` is Lua built a second time as a ZEXL program: Lua's objects and the C library's built with `-ffixed-a5`
(a third build of libc, `libc-zl.a`, in the build tree only), the binding `ports/lua/zenix/lzt.c`, and the kit from
the library. `/bin/lua` is unchanged and pays nothing; `zenith-lua` is in `zenith-dev` (loaded on demand: only a Lua
Zenith program starts it).

- **One heap:** the C library's allocator is libz's own source (user/zmalloc.c, D27); in zenith-lua `malloc`,
  `free`, `calloc` and `realloc` are bound to the library's, so the kit and Lua share one heap (two would each think
  they own the process's 16 memory regions). The rest of the C library (stdio, printf with floats, strtod, the maths,
  the environment) is the program's own copy; the libz names the library also exports are bound to the program's own
  C library, not to the library's (a link list without them: `libzt-lua.imp.ld`, from the export list).
- **The start:** crt0-zl's `main` is the binding's start, which sets the C library's state (`_zargv`, the constructors
  through `__libc_init_array`, as libc's own start does) and ends through the C library's `exit` (its streams
  flushed). mkzexe's constructor check is told so (`--ctors`: the program runs its own).
- **The display only when used:** the connection opens at the first window (`zt_open` from the binding), so
  `zenith-lua` also runs a plain Lua script, and the editor's F5 runs every `.lua` file through it when it is
  installed (else `/bin/lua`, as before).

### 5.2 The module

```lua
local zt = require "zt"
local count = 0
local label = zt.label("Pressed 0 times")
local win = zt.window("Hello", zt.vbox(label, zt.button("Press", function()
    count = count + 1
    label:text("Pressed " .. count .. " times")
end)))
zt.run()
```

- Boxes and widgets: `zt.vbox(...)`, `zt.hbox(...)`, `zt.group(...)`, `zt.label(text)`, `zt.head(text)`,
  `zt.button(text, fn)`, `zt.check(text, on, fn)`, `zt.radio(text, group, on, fn)`, `zt.field(text, fn)`,
  `zt.list(items, fn)`, `zt.table(columns, rows, fn)`, `zt.slider(min, max, value, fn)`, `zt.progress(value, max)`,
  `zt.segment(labels, chosen, fn)`, `zt.tabs{ {name, page}, ... }`, `zt.sep()`, `zt.space()`,
  `zt.canvas(w, h, paint, input)`.
- A widget's methods: `:text(s)`, `:value()` / `:set(v)`, `:items(t)` (a list's or table's rows), `:enable(on)`,
  `:grow()`, `:fill()`, `:default()`, `:dim()`, `:redraw([x, y, w, h])`; a canvas's drawing inside `paint` (the
  canvas's own coordinates, clipped to the part asked for): `:rect(x, y, w, h, colour)`, `:print(x, y, text, colour
  [, font])`, `:textwidth(text [, font])`; colours by the theme's roles (`zt.colour "accent"`) or `0xRRGGBB`.
- Windows: `zt.window(title, root [, w, h])` -> a window with `:close()`, `:menu(text, fn)`, `.onclose`, `.onkey`.
- Events and time: `zt.run()`, `zt.quit()`, `zt.timer(ms, fn [, repeat])` -> a timer with `:stop()` (the loop waits
  `zt_step` until the next timer, never polls).
- The clipboard `zt.copy(text)`, `zt.paste()`; dialogs `zt.choose{title=, dir=, name=, save=, done=fn}` (the kit's
  file chooser) and `zt.message(title, text, buttons, fn)` (a small kit window).
- Every callback runs protected: an error is shown in an inline message window and on the error stream, never a
  crash of the window loop.

Widgets made from Lua live as long as the program (the kit frees a window's tree with the window; the binding keeps
each userdata reachable from a registry table so a callback's function never goes while its widget is shown).

## 6. The debugger in a window: `zenith-debug`

### 6.1 Line information: `PROG.dbg` (zld, from tcc's stabs)

tcc writes stabs in `-g` (checked: a `.stab` section with `SO` file names, `FUN` per function, `SLINE` lines as offsets
from the function's start, `LSYM`/`PSYM` locals and arguments as offsets from the frame pointer `a6`, `LBRAC`/`RBRAC`
blocks, type definitions). zld, asked with `--debug=FILE`, writes the program's lines and locals in a small text file
(zdb's map is the symbols; this is the rest):

```
ZDBG 1
F /home/me/hello/main.c        a source file (the compile's folder joined to the name)
f main 40 a6                   a function: its name, first offset and end (hex, the program's offsets)
L 40 12                        code at offset 0x40 begins line 12 (of the last F)
a argc 8 4 i                   an argument of the last f: frame offset (decimal, from a6), bytes, kind
v count -4 4 i                 a local: the same (kinds: i signed, u unsigned, c char, p pointer, f float, d double,
                               s struct or array: shown as bytes)
```

The function's address comes from the object's own symbol of that name (the stab's `FUN` names it; no relocations
needed), lines from `SLINE`, a function's end from the next function or the map. A file of other objects (no stabs)
has no lines: the debugger falls back to symbols. gcc's objects (DWARF) are not read: the line view is for tcc's
programs, which is what is built on Zenix.

### 6.2 zdb as the engine

zenith-debug runs `zdb -O PROG ARGS` with three pipes: commands to its standard input, replies from its standard
output, and the program's own output on its standard error. **`-O`** (new, "front end"): the program started with
standard input from `/dev/null` and standard output and error to zdb's standard error; after every reply, and at the
start, a line `(zdb)` (the prompt as a line: the window knows a reply is whole). Everything else is zdb's existing
commands: `b`, `d`, `c`, `s`, `n`, `r`, `x`, `bt`, `k`; a stop is zdb's own line ("breakpoint at main+0x1c (0x...)").
The window turns them into source-level steps:

- **Step (into):** `s` until the PC is on another line (or leaves the program's code: then `finish` back).
- **Next (over):** `n` until another line of the same function, or the function returns.
- **Finish:** a breakpoint at the return address (the frame's, from `bt`), `c`, the breakpoint taken out.
- **Continue:** `c`; **Pause:** SIGINT to zdb (it stops the program, D54).
- **Breakpoints:** a click in the margin of a line with code sets `b 0xADDR` at the line's first address (D54's
  16 at most); a line without code moves to the next that has some.
- **Locals:** the frame pointer from `r`, each local read with `x` (one request for the frame's span) and shown by its
  kind; the stack from `bt`, each frame's line from `PROG.dbg`, a click shows that frame's source and locals.
- **A crash:** `zenith-debug -c PROG` reads the kernel log's last crash of PROG (`dmesg | zdb -c - PROG`) and opens
  the source at its line with the registers and the calls.

### 6.3 The window

A toolbar (Continue, Pause, Next, Step, Finish, Restart, Stop as the theme's icons with tooltips), the source in a
canvas (the theme's mono font, the gutter with line numbers, a dot for a breakpoint, an arrow and the selection colour
for the current line, only changed rows drawn again), beside it the calls (a list) and the locals and registers (a
table), under it the program's output (a list, its last 500 lines) and a status line. Keys (configurable,
`~/.config/zenith-debug/keys`, `zenith-debug -K`): F5 continue, F6 next, F7 step, F8 finish, F9 a breakpoint on the
current line, Shift-F5 stop, Ctrl-R restart, Ctrl-Q quit (an Amiga keyboard has F1-F10 only). The three themes and
the scale through the kit.

**The editor:** Build -> "Debug" (Shift-F7, in its keys file): `make debug` with a Makefile, else `tcc -g` of the lone
C file and `zenith-debug` on it.

## 7. Interfaces (claimed in docs/claims.md and frozen in docs/frozen-interfaces.md first)

The libzt ABI as the frozen promise (3.5) and the export slot `tinfl_decompress`; zld's ZEXL output and import-list
inputs and its `--debug=FILE`; the `PROG.dbg` format `ZDBG 1` (grows only: new line kinds added, readers skip unknown
ones); tcc's `-zenith` and `-ffixed-a5`; zdb's `-O`; the paths of 3.4; the package `zenith-dev`; the template's file
names and Makefile targets; the Lua module `zt`'s names (grow only); zenith-debug's and zenith-lua's command lines;
mkzexe.py's `--ctors`.

## 8. The guide

`docs/zenith-dev-guide.md`, installed as `/usr/share/doc/zenith-dev/guide.md`: a first program in C (the template
line by line), building and running from the editor and the shell, the kit's widgets each with a few lines, windows
and menus, the theme, the scale and the damage rules (never draw yourself outside a canvas; a canvas draws only the
part asked), keys files, settings files, the same in Lua, debugging, packaging (a `.app`, a zpkg package), and what
is frozen.

## 9. Tests and order of work (my hours)

- **Host:** `tools/zld-host-test.sh` grows: every ZEXL program of the build linked by zld, byte for byte against gcc +
  mkzexe.py; refusals (an import by PC16, a constructor, `a5` in a function, a path outside /lib) with their
  messages; the decoder against objdump over every object of the build; the `.dbg` of a tcc `-g` program checked
  against the stabs (objdump -G) and the map. `tools/zdev-host-test.sh` (new): the examples built by the cross
  compiler with `-zenith` and linked by zld; tcc refusing `a5` in inline asm; the template made by zenith-new and built.
- **FS-UAE** `tools/zdev-test.sh` (new): on Zenix, `zenith-new` and `make` build the template; tcc builds each example
  as ZEXL (the objects compared with the PC's); each opens its window (a screenshot); the Lua examples run under
  `zenith-lua`; `zenith-debug` stops at a breakpoint by line, steps, and shows a local's value.
- Order: this note and the claims (0.5 h); step 0 (3 h); zld ZEXL and the decoder (5 h); tcc -zenith, headers, the
  package (3 h); template and examples (2 h); zenith-lua (5 h); the `.dbg` and zenith-debug (6 h); the guide (2 h);
  the tests and the suite (3 h).

## 10. As built (2026-12-15, branch `d74-dev`)

### 10.1 Step 0

- **tinfl:** slot 213 of `libzt.exports` is `tinfl_decompress`; zenith-archive 103,456 -> 95,360 bytes, zenith-pdf
  91,080 -> 82,984 (their own 8 KB copy gone); `miniz_tinfl.uo` left the `-ffixed-a5` list (gzip and zup get a5 back).
- **zenith-shot** reads `RM_INFO`, `RM_WINS` and `RM_PIXELS` itself (its rows straight into the PNG writer, as the
  helper's pipe gave them); `/lib/zenith/grab`, its source and its set-user-id entry are gone from the build, the
  package and zenith-install.sh (44,876 -> 43,552 bytes). ztools-test's "another user is refused" check now runs
  zenith-shot itself as that user: the server refuses the connection, no file is written.
- **The tools on the kit's widgets:** only `zx_mono` moved (it is `&zt_font[ZF_MONO]`, fixed width since D72 3: its
  private Go Mono load is gone). No tool draws italic text of its own, so nothing moved to `ZF_ITALIC`. The table, the
  segments and the inline bar stay `zx.c`'s: each tool draws one window of its own and the kit's widgets live in kit
  windows, so moving one is rebuilding that tool's window (2.3); not done here.
- **memcpy/memmove** (user/libz.c): bytes until the destination is aligned, then an asm loop of `move.l (a0)+,(a1)+`
  whatever the source's alignment, then the tail. A packed C type was tried first: gcc splits it into four byte loads
  on this target, so the loop is asm. *Measured* (FS-UAE's 68020, fast mode, an emulator's figures; membench in
  zdev-test): 800 KB copied with an unaligned source 1,878 ms before, 252 ms after; aligned 469 -> 222 ms. Checked at
  every alignment pair and length 0-79, memmove both ways. kernel.bin 246,996 -> 246,872 bytes (its own programs' copy
  is smaller).
- Found and fixed on the way: **libz's atoi did not skip leading white space** (C's does; zenith-debug's `.dbg`
  reader read every line as 0); **zdb's back trace at a function's entry** knew `link.w` but not tcc's `link.l`
  (0x480E), so its "#1" was the caller's caller.

### 10.2 The toolchain (section 3)

- **zld** writes ZEXL: import lists as inputs, imports, tail calls rewritten, constructors refused, the library path
  checked, and its own 68k decoder for a5 (`a5scan`, about 220 lines; the header of crt0-zl, which is data, skipped).
  The decoder agrees with objdump on every function of the build's objects (15,189 functions, 2,047 using a5, in the
  development run; the host test checks the 8,135 of the ZEXL programs' objects, the library's and the C library's).
  Matching objdump needed its own reading of data in code: the restart at every symbol, static bit operations' bits
  7-6, the extension words objdump validates (chk2, cas, moves, mul.l), the full format's reserved bits it ignores,
  ColdFire's mvs/mvz and cpNld/st. **All 15 ZEXL programs of the build, linked by zld, are gcc + mkzexe.py's byte for
  byte** (tools/zld-host-test.sh, which now has 241 links). `--debug=FILE` writes `PROG.dbg` from the stabs (6.1); a
  line at an odd offset (tcc's last line of a function names its end) is left out. zld 36,132 -> 46,500 bytes.
- **tcc:** `-zenith` and `-ffixed-a5` are taken out by the driver, which puts the kit's include path in and runs tcc's
  main again; the link is zld with crt0-zl.o, the import list and libgcc. With the flag, inline assembly naming a5 (an
  operand, a register variable, a clobber, a movem range over it) is refused and the "a" constraint never picks a5.
  `-g` adds `-M PROG.map --debug=PROG.dbg`. tcc 257,756 -> 259,048 bytes.
- **The package `zenith-dev`** (tools/mkzenithdev.sh, mkzup's family): 208 KB packed; the headers are the 9 files
  `gcc -MM` finds for libz.h, zt.h and keys.h.
- *Measured on Zenix* (FS-UAE's 68020, fast mode, an emulator's figures): `make` of the template or an example (tcc
  -zenith -g, zld) 6.0-7.1 s; the programs 872-4,056 bytes.

### 10.3 The template and the examples (section 4)

As designed. The editor's entry is in the Build menu (beside Debug), not File: it asks through the file chooser.
The launcher reads only `/usr/share/zenith/apps`, so `make install`'s `~/.config/zenith/apps` copy is for a later
launcher (display/zenith is the clock helper's this round): said in zenith-new's page.

### 10.4 zenith-lua (section 5)

Built as designed, 260,176 bytes (`/bin/lua` 267,104). Found: picolibc's setjmp/longjmp save a5 (harmless, a5 never
changes, but the check refuses it): ports/lua/zenix/zlsetjmp.S, the same jmp_buf without a5's slot, linked first. The
binding (ports/lua/zenix/lzt.c, about 900 lines) gives canvases their own coordinates (0, 0 the canvas's corner),
not the window's. Its widgets live as long as the program.

### 10.5 zenith-debug (section 6)

Built as designed, 20 KB; zdb -O. Variables are those of the current function; a float is shown as bytes (libz has
no float formatting). Step goes into the program's own calls; a call into the library or libgcc is run to its return.

### 10.6 Tests

- **New:** `tools/zdev-host-test.sh` (the PC: the examples and the template built by the cross compiler with
  -zenith -g, PROG.dbg against the stabs, a5 refused in inline assembly four ways, zenith-new's refusals, the
  package's files); `tools/zdev-test.sh` (FS-UAE, 16 checks, 5 min 19 s in fast mode: on Zenix the template and the
  four examples built by make and tcc, their objects and programs the PC's byte for byte, tcc -g's lines, memcpy
  checked and timed; in a session the nine windows (C and Lua) opened and managed, hello's default button, zenith-lua's
  timer, callback, quit and floats, zenith-debug stopping at main's line 5, next to 6 and 7, a breakpoint, step into
  sq, finish, the breakpoint hit with i = 2, the program's output and status 5). zld-host-test grew the ZEXL links,
  refusals and the decoder's comparison.
- zenith-debug's window is a little taller than 600 lines at scale 1 with Daylight's fonts: its status line falls
  below an 800 x 600 screen (the window can be made smaller; its least size is to shrink).

### 10.7 What is left

- The tools' tables, segments and inline bars on the kit's widgets (each tool's window rebuilt; 10.1).
- The launcher reading the user's own `.app` files (`~/.config/zenith/apps`).
- zenith-debug: variables of other frames (zdb's bt gives no frame pointers), floats as numbers, a watch list.
- zenith-lua: freeing a closed window's widgets; `zt.table`'s widths remembered.
- Real hardware: nothing here ran on a real Amiga; the first run should time `make` of the template on the stock
  A1200 and the 1260.
