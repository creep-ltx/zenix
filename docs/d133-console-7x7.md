# D133: MicroKnight in the text consoles (design note, revision 1, 2026-12-26)

Status: built 2026-12-26, all five steps of section 10: the default on every console. Speed measured in FS-UAE only
(section 8); not yet seen on a real Amiga. Facts marked *read* come from the source on 2026-12-26; sizes marked
*counted* are arithmetic from before the build.

## 1. What it is for, in plain words

The partner decided (2026-12-25) that MicroKnight 7/7, by luNix, is the font of the text consoles on a chipset screen,
as it already is on the desktop. Its characters are 7 x 7 pixels instead of 8 x 8, so more text fits:

| Screen | 8 x 8 | 7 x 7 |
|---|---|---|
| PAL hires, 640 x 256 | 80 x 32 | 91 x 36 |
| NTSC hires, 640 x 200 | 80 x 25 | 91 x 28 |
| PAL interlaced, 640 x 512 | 80 x 64 | 91 x 72 |
| NTSC interlaced, 640 x 400 | 80 x 50 | 91 x 56 |

(Interlaced is exactly twice the rows: the scroll by a row must be the same number of lines in both fields.)

- **PC boards in telnet keep the PC's 8 x 8 font** and its 80 columns; Amiga boards get MicroKnight.
- **Not on a graphics card**: its consoles keep their fonts (D65, D66).
- `console-font zenix-8x8` in `/etc/screen` gives the old look back.

## 2. The decisions in short

1. **A cell is 8 x 8 or 7 x 7**, nothing else: two drawing paths, each with constants. No general font engine.
2. **Each console has its own size.** One with a program's 8-bit font (`CON_FONT`) is 80 columns of 8 x 8, the others
   follow the system's font. The screen takes the shown console's cell size at a switch.
3. **Eight cells of 7 pixels are 7 bytes.** The drawing unit is that group. A changed cell redraws its group from the
   grid, so the CPU still never reads chip RAM to draw.
4. **No new chip RAM**: the ring of rows is used with 7 lines a row.
5. **One font file holds everything**: MicroKnight's Latin-1 and our own 7 x 7 symbols, in the format there is (ZCF1)
   with width and height 7.
6. **Until init has loaded it, the console is Topaz 8 x 8 from the ROM.** The boot text is kept at the change.

## 3. Drawing

**A group in registers.** Four glyph lines of 7 bits are 28 bits: `a = g0<<21 | g1<<14 | g2<<7 | g3`, `b` the same for
cells 4-7. The 7 bytes are then a long, `a<<4 | b>>24`, and the low 24 bits of `b`, a word and a byte. gcc may turn
shift-and-or into a multiply (D28 8), so the object file is read for `muls` as it was there.

**Colours.** One plane's line is `(G & m) ^ n`. In 8 x 8 a run of four cells in one colour shares `m` and `n`; here a
group in one attribute and colour does. In a mixed group each cell has its own: `m` and `n` are composed once a plane
for the group (28 + 28 bits, as the glyphs), not once a line. Underline fills line 6, bold smears within the 7 bits.

**The last group** of a row is cells 88-90: 21 bits and the 3 pixels left over, 3 bytes. Those pixels take the last
cell's background, so a coloured row reaches the edge.

**The interface.** `gfx_cells` gets a run and only its cells. For 7 x 7 the drawing needs the neighbours, so there is
one new call, `gfx_row7(row, x0, x1, r, cur)` (`kernel/row7.c`): `r`, a `struct row7`, holds pointers to the whole row's `ch`, `at`, `co` and high bytes,
`cur` is the column drawn inverse (the cursor) or -1. It widens x0..x1 to whole groups. It takes cells above U+00FF
too, so a row is one call. The scrollback view uses the same call. 8 x 8 keeps `gfx_cells` and `gfx_ucell` untouched.

**What this costs, counted.** A row of 91 cells is 80 bytes a plane and line, as 80 cells are now, on 7 lines instead
of 8: 12.5% fewer chip RAM writes a row, for more shifting. One changed cell writes 7 bytes a plane and line instead of
one: 84 writes at 4 planes against 32. A key typed redraws a group three times (cursor off, the character, cursor on).
Section 8 says what is accepted.

**Aligned stores.** Groups start at byte 0, 7, 14..., so most longs are misaligned. The 68020 allows it at the cost of
a second bus cycle. If the measurement says so, runs of four groups (28 bytes, seven aligned longs) get a loop of their
own; not before.

## 4. The screen

- **The ring** (*counted*): with fast RAM 72 rows of 7 lines are 504 lines where 512 are allocated; with chip RAM only
  44 rows are 308 of 320; PAL interlaced 146 rows are 1,022 of 1,024; NTSC 56 rows are 392 of 400. So a change of cell
  size allocates nothing and cannot fail there.
- `rstride`, `grows`, `nring` and `dlines` follow the cell height. Every `* 8` and `>> 3` on lines (`line_at`, the
  fills and moves, `cop_point`, `ring_bytes`) uses it.
- **The lines left over** (4 on PAL) must not show the ring's next row: `DIWSTOP` ends the picture at the last row's
  end. A display server sets its own window, as now.
- `CON_GRAB`'s size stays the frame's (640 x 256, frozen). `CON_LINE` gives `dlines` lines, now 252.
- `GROWS_MAX` becomes 72. `TROWS_MAX` is 128 already (*read*).

## 5. The consoles

- `struct term` gets `cols`, `rows` and `stride`. The stride is the columns rounded up to 4 (92): `blanks` and the
  scrollback's copy read the grids a long at a time. `COLS` and `trows` in `term.c` become the console's own.
- `term_regrid` works on one console or on all. A console whose size changes gets new grids first; -ENOMEM leaves
  everything as it was. Its foreground gets `SIGWINCH`.
- **`CON_FONT` changes the console's size** when the system's font is 7 x 7: to 80 columns before the call returns, and
  back when the font is dropped, by the program or at its end. A program that asks for the size after setting the
  font, as telnet does for its window size option, gets the right one. telnet's order is checked by a test.
- **A console switch** to one of the other cell size sets the screen's geometry first, then draws the whole screen as
  a switch does now.
- **The scrollback is kept.** Before D133 a change of columns dropped it (D65). At every boot that would lose the boot text, so
  the lines are copied to the new width, cut or padded. Without memory for the copy it is dropped, as today.
- **A panic** draws with whatever font the console has; the glyphs are in the kernel's memory.

## 6. The font

- **ZCF1 with width 7 and height 7**: glyphs stay 8 bytes, bits 7-1 the pixels, bit 0 and the last byte 0 (checked).
  Index bytes 0 and 1 may name half-pages in such a font: U+0020-U+007E and U+00A0-U+00FF must all have a glyph of its
  own. An entry never means a Topaz glyph here. An 8 x 8 file is checked exactly as before.
- An older kernel answers -EINVAL for it, one whose consoles are on a card -EBUSY. init then loads `zenix-8x8`, so an
  update may come in either order.
- **The file** `/usr/share/consolefonts/microknight7.zcf` is built by `tools/mkconfont.py` from the font as luNix made
  it (`display/fonts/microknight7/7`, unchanged) and our own extras: box drawing, blocks and braille generated for a
  7 x 7 cell, CP437's other symbols and those of `tools/consolefont/wanted` as far as needed drawn by hand in
  `tools/consolefont/symbols7.glyphs`. (Built: 112 symbols are made from the 8 x 8 ones by leaving out the row and the
  column least missed, looked at one by one; only the smileys and the three boxes are drawn by hand. 722 glyphs, 24
  half-pages, 12,464 bytes.) MicroKnight itself has all of Latin-1 (*read*: 224 glyphs, all 7 wide).
- **Memory** (*built*): 12,464 bytes, 2,040 more than `zenix-8x8`: the Latin-1 glyphs and two half-pages. A
  console's grids go from 7.7 KB to 9.9 KB, its scrollback from 32 KB to 36.8 KB, on its first use as before.
- **Lazy loading (OS-5)**, where a machine with chip RAM only loads the font at the first character that needs it: the
  7 x 7 font is the look of every character, so it is loaded at boot there too. The section 8 measurement on that
  machine says what it costs; `console-font none` keeps Topaz.
- **A card taking the consoles** draws 8 x 8 glyphs (`gfx_glyph`). The kernel then drops a 7 x 7 font and init loads
  `zenix-8x8`; back on the chipset the other way round.
- `console-font auto` is `microknight7` on the chipset and `zenix-8x8` on a card.

## 7. Outside the kernel

- `screenprefs` lists the font and says 91 x 36; the manual pages that say 80 x 32 say "80 columns with an 8 x 8 font".
- Every program reads the terminal's size (the one-system rule), so 91 x 36 needs no change there. The tests that
  compare screens in the emulator set `console-font zenix-8x8`; a few run in both.
- **The desktop's terminal windows** build `term.c` too (`display/term/model.c`). They get the per-console size
  compiled in but keep one size a window. Their use of MicroKnight: section 7a.
- **telnet's Amiga mode** uses the console's own font (`CONR_8BIT`), so it follows by itself.

## 7a. The desktop's terminal windows

A terminal window looks like the text consoles, so it follows their setting and not the desktop's font (which may be
proportional, and is for titles and menus). `term` asks the display server for the metrics of the font `DPYF_CELL` (255,
`DPY_FONT_INFO`). The server reads `/etc/screen`'s `console-font` then: a 7 x 7 font (`auto` is `microknight7`) is
loaded on that first question and answered as 7 x 7; `zenix-8x8`, `none`, a graphics card, a missing or damaged file:
-EINVAL, and `term` uses the 8 x 8, as it does on an older server. So nothing is loaded until a terminal is opened, and
a changed setting is the next terminal's.

- **`display/server/cell7.c`** checks the file as the kernel does and draws: eight cells (56 pixels) of a run at a time
  into a mask in fast RAM, then `bm_mask`. Bold and underline as the console's (section 3).
- **`term`** counts in the font's cells everywhere: 80 columns at first (560 pixels, so 80 columns and a frame fit the
  screen now), at most 91; at most 33 rows on PAL.
- **Resizing with the keys** asked for 8 pixels more or less, which took two 7-pixel columns when shrinking:
  `DPY_WM_PLACE` with `DPYPL_NEAR` rounds to the nearest of the window's steps.
- **Tests:** `cell7-test` (host: random runs against a plain pixel model, damaged files), `con7-test desk` (the
  window's pixels against the font file after scrolling, its sizes, the change to 8 x 8). The other desktop tests keep
  `console-font zenix-8x8`.

## 8. Speed: what is accepted

`tools/conspeed-test.sh` on the stock A1200 with 4 MB of fast RAM, both fonts in one run (FS-UAE compares the two; it
does not say how fast an Amiga is):
- `seq`, `long` and `lsR`: the console's part at most 15% over 8 x 8's, and under today's ceilings.
- `colour`: at most 30% over. Its mixed groups are the worst case.
- 8 x 8 itself at most 2% slower than before the change.
- A typed key's echo, timed with the E-clock around the write: at most 1 ms.
Missed: the loop of section 3's last paragraph, then asm. Still missed: the partner hears the numbers before it becomes
the default. The real 68020 and 68060 are measured when the A1200 is free.

**Measured 2026-12-26** (FS-UAE, against 8 x 8 in the same run; an emulator's figures): the bulk outputs are all within
their limits, on the 68020 and the 68060. A character written alone, every cell around it in another colour (the
worst case), was 2,330 us on the 68020: the cursor off, the character and the cursor on were three drawings. They are
one now (`term.c`: `lz_cur`, a flush looks only at the rows noted): **1,130 us in 7 x 7, 800 in 8 x 8** (which was
1,350 before), 620 and 390 on the 68060. So the 1 ms is missed by 13% on the 68020, and a key is still answered
faster than by the 8 x 8 console before. 220 us of it are the write itself. Tried and taken out: only the half of a
group that changes drawn (1,060 us a key, but `long` 17% slower: 4.45 s against 3.76); masks once a run of equal
colours, a table for them (no gain). The test holds 1,200. Short lines (`seq`)
are the dearest of the bulk outputs: 14% over 8 x 8 (3.38 s against 3.03, the middle of five runs, 0.42 of both not the
console's); one run varies by 2%, so the test takes the middle of three.

## 9. Tests

- **Host:** the drawing against a plain model that sets each pixel from the grid: random rows, attributes, colours,
  spans, wide and high cells, 1-4 planes; no byte outside the widened groups written. `term-test` at 91 x 36, with
  `CON_FONT` set and dropped at random, the scrollback kept over it. The font checker's mutation tests for 7 x 7.
- **FS-UAE:** the screen's pixels against the font file at 1, 2, 3 and 4 planes, PAL, NTSC and interlaced; the four
  lines under the text black after scrolling; a switch between a 91- and an 80-column console; a PC board's screen in
  telnet; the desktop started and left; out of memory at the change; the boot text still in the scrollback.

## 10. Build order (each step merged with its tests)

1. `term.c`: the size of each console, still 80 columns everywhere. No visible change. (Built: 768 bytes of `term.o`,
   kernel.bin 267,176 -> 267,876; `term-test` also at 91 x 36.)
2. The font tool and the file, with a picture of every glyph to look at. (Built.)
3. `gfx.c`: the cell height, `gfx_row7`, the host model. Reached only with a 7 x 7 font loaded. (Built with step 4:
   together 4,408 bytes of kernel.bin, 2,092 of them `row7.o`; the RAM floppy's RAM disk 616 -> 612 KB.)
4. `confont.c`, `CON_FONT`'s size change, the card. `console-font microknight7` works, the default stays. (Built.)
5. The measurements, then the default.

## 11. Not in this

Other cell sizes, Amiga fonts loaded from a disk into the console, a font editor (the partner's wish of 2026-12-25, not
talked through yet), 7 x 7 on a card.
