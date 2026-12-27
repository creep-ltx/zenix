# D65: native RTG - the text consoles and the desktop on a graphics card, with Zenix's own drivers

The partner, 2026-12-06 (decisions.md "Native RTG for the console and the desktop, no AmigaOS"): "I want to be able to
use RTG in console and desktop without relying on AmigaOS, Zenix is an independent OS." Zenix's own drivers put both
the ten text consoles and the desktop on a graphics card: the PiStorm's VideoCore (D63 grown) and a Zorro card the
emulator models, so the whole path is tested here; `zenixboot RTG` (D43) stays only as the fallback for a card without
a Zenix driver. Revision 3, 2026-12-06, branch `nrtg`, after two independent reviews (section 20), and as built (section 18).

## 1. In plain words

- **A card driver is a small file** in `/lib/card/` (`picasso2.card`, `vc4.card`). At boot, right after the root is
  up, `init` asks the kernel whether the machine has a board a driver could serve; only then it runs `/sbin/gfxcard`,
  which hands the matching driver to the kernel; then init closes the door (no driver can be loaded after that, by
  anyone). On a machine without a card nothing is loaded and nothing changes: the stock A1200 pays two system calls
  at boot.
- **The kernel draws the consoles on the card.** All ten consoles, Amiga+F1..F10, the scrollback, the same 8 x 8
  Unicode font and the same 16 colours as on the chipset; the rows and columns come from the card's size (640 x 480:
  80 x 60; 800 x 600: 100 x 75; 1024 x 768: 128 x 96; since D66 the cell is a setting too, 8 x 16 by default from 640 x
  480 up: docs/d66-ui-scaling.md 4). The boot's kernel log, which is in console 1's grid, moves onto
  the card with the consoles (from then on the log is `dmesg`'s, as on the chipset once the root is up); a kernel
  panic shows on the card, white on dark red, as on the chipset.
- **The desktop goes on the same card by default**, in its own picture beside the consoles' one. Amiga+F*n* switches
  pictures on the card (on the PiStorm: two HVS planes swapped; on the Picasso II: two pictures in its memory, by
  default of one mode, so only the start address changes and the monitor does not resync); a crashed display server, or a panic, gives the card back to the consoles - the kernel owns the
  card, not the display server.
- **No AmigaOS after the start, no Picasso96, no `zenixboot RTG`:** the boot loader only finds the boards (the Zorro
  list in the hardware table, as for every board today); Zenix sets the card's mode itself.
- **screenprefs** lists the card's modes for the consoles and for the desktop, with the 10-second keep test. The
  chipset (on the partner's PiStorm: the C790 capture) stays a choice for each: `console-card off`, `desktop-card off`.
- **Two drivers:** the Raspberry Pi's VideoCore under Emu68 (the partner's PiStorm; D63's HVS knowledge, now in the
  kernel's driver), and the **Village Tronic Picasso II/II+** (Cirrus Logic GD5426/GD5428, Zorro II), the most common
  Zorro II RTG card, modelled by FS-UAE without any ROM, so the whole path is tested here.
- **A card without a Zenix driver** (any other Picasso96 board) keeps D43: `zenixboot RTG` hands the desktop over;
  the consoles stay on the chipset.

## 2. What is read, and from where (no AmigaOS source; clean room as CLAUDE.md)

- **Linux's `cirrusfb`** (`drivers/video/fbdev/cirrusfb.c`, `include/video/vga.h`, `include/video/cirrus.h`, v6.12;
  GPL-2.0, the same licence as Zenix; read, not copied): the Picasso II's two Zorro boards (Village Tronic 2167,
  product 11 the memory, 12 the registers), the VGA ports at the register board's base + the port number, the DAC's
  data and index-read ports at + 0xFFF more on this board, the monitor switch (a byte written at + 0x8000: the card's
  picture; at + 0x9000: the Amiga's), the GD542x reset and extension unlock (SR6 0x12), the CRTC words from a
  timing, the clock (VCLK3 from SR0E/SR1E, 14.31818 MHz reference, `bestclock`'s search), SR07 0x21 for 8 bits on this
  board, SR0F 0xB0, the hidden DAC register's access sequence, the start address in 4-byte units (CR0C, CR0D, CR1B
  bits 0, 2, 3), the pitch (CR13, CR1B bit 4), the BitBLT registers (GR20-GR32, GR31 bit 1 start, bit 3 busy), the
  solid fill as a colour-expand with one colour.
- **The Cirrus Logic CL-GD542x Technical Reference Manual** (public; its register summary) for the same registers'
  meaning, and **VESA's DMT 1.13** for the three timings used (640 x 480, 800 x 600, 1024 x 768 at 60 Hz).
- **FS-UAE 3.2.35's `gfxboard.cpp`** (GPL-2.0, read to know what the emulator models): the Picasso II and II+ boards
  (GD5426, GD5428, 1 or 2 MB; no ROM needed), the monitor switch at + 0x8000 / + 0x9000, linear memory once SR07 bit
  0 is set, the BitBLT through QEMU's Cirrus model. The Picasso IV needs its flash ROM image, which is not free to ship
  or to have here: not chosen.
- **D63's sources** for the VideoCore (VideoCore.card's `vc6.c`, Emu68, Linux's vc4 driver): unchanged, through
  `display/server/hvslist.c`, which the kernel's driver now links too.

## 3. The cards

| Card | Bus | Chip | Memory | Why |
|---|---|---|---|---|
| Raspberry Pi 4 / CM4 under Emu68 (the partner's PiStorm) | the Pi's | VideoCore VI's HVS | `vc4-mem`, 16 MB by default | the partner's machine; D63's driver grown |
| Picasso II / II+ (Village Tronic) | Zorro II (A2000, A3000, A4000; an A1200 with a busboard) | CL-GD5426 / GD5428, BitBLT | 1 or 2 MB, linear in the Zorro II space | the most common Zorro II card; FS-UAE models it with no ROM; Linux documents it |

Not now (question 0 in section 19): the Picasso IV (its flash ROM), Piccolo, Piccolo SD64, Spectrum (the same chip family: a driver of the same
code with their own switch register is a small step later, untested until an emulator config is tried), CyberVision.

## 4. The shape: the kernel owns the card, a driver is loaded on demand

The card must be drawn by the kernel: the kernel log, the panic screen, and getting the consoles back from a display
server that died are the kernel's. But a card's code must not be in every kernel (the partner's rule: modular, load on
demand; the stock A1200's free memory must not drop). So a **card driver** is a piece of kernel code in a file:

- **The file** is a ZEXE image (the program format, relocatable) with a `ZCRD` header at offset 32: the magic, the
  layout number `CARD_LAYOUT` (the kernel and the drivers come in one system update; a mismatch is refused), the
  boards it serves (up to 8 Zorro manufacturer/product pairs) or `CARDH_PI4` (a Pi 4 under Emu68, or a test's pretend
  Pi), and its name. `gfxcard` checks the file's CRC32 (written by `tools/mkcarddrv.py`, as ZINE's blob) before passing it.
- **`CON_CARD`'s `CARD_LOAD`** (root, and only through the door below): the file is copied into kernel memory first
  (at most 64 KB) and every check runs on that copy: the ZEXE header (the loader's `zexe_bad`), the `ZCRD` header,
  the relocations (the loader's own check, and none inside the `ZCRD` header), and that the hardware table names a
  board in its list (else -ENODEV, nothing kept). Then the image is relocated in place (`fill_mem`'s steps), its bss
  part zeroed, the instruction cache flushed, and its entry called with `struct cardenv` (section 6). The entry finds
  its card (registers answer, the chip's id) and returns its `struct cardops`, or 0 (freed again, -ENODEV). One
  driver a boot; a second load is -EEXIST. A driver is never unloaded.
- **The door (D60's "root through checked doors"):** loading kernel code is not one of root's raw powers. `CARD_LOAD`
  is open only from the kernel's start until init closes it (`CARD_CLOSE`, right after its `gfxcard` step, or at once
  when `CARD_PROBE` found nothing); with memory protection on, only a child of init may use it while it is open. After
  that every `CARD_LOAD` is -EPERM, for root too. The table of D60 section 8 gets the row.
- **A test's pretend Pi** (`HWFB_TEST | HWFB_PI`, which a root program can write into low memory) is accepted as a
  board only by a kernel built for the tests (`make CARDTEST=1`: `-DCARD_TEST`, which also leaves the door open), never
  by a normal kernel.
- **The mouse button:** with the left mouse button held at the kernel's start (read once by the kernel then, the same
  reading as D41's memory protection uses) no driver is loaded this boot ("card: the left mouse button was held at the
  start: the card is not used this boot"): one press at power-on turns off both, the way back from a card that shows
  nothing.

The kernel's own new code is only the glue (section 5); everything about drawing and the card is in the driver.

## 5. The kernel (resident part)

- **`kernel/card.c`** (new, -Os): `CON_CARD` (`SYS_console` op 14, section 6.1): the door and the load, the state (a
  driver; the consoles on the card or not; a desktop picture or not), the checks of every request (the caller's
  memory, the grab, root), and `card_view()`, which tells the driver what the screen shows now: the consoles'
  picture, the desktop's, or the chipset's (Picasso II: the monitor switch to the Amiga; PiStorm: the C790's list,
  D63's "ZCON" record). It is called whenever that may change: the consoles moved on or off the card, a desktop
  picture made, the grab shown or released (`gcon_shown`, `let_go`: process context), and a panic. **Never with the
  interrupts masked:** `gfx_hand` calls it after its `irq_save` section, and `end_grab` (which `proc_exit` runs with
  the interrupts off) only notes it: kwork does the switch, as it already does the redraw (`redraw_to`). A Picasso
  mode set or the Pi's blank list and frame wait never run with interrupts off.
- **`kernel/gfx.c`**: each drawing entry the terminal calls (`gfx_cells`, `gfx_cell`, `gfx_ucell`, `gfx_fill_rows`,
  `gfx_move_rows`, `gfx_jump`, `gfx_clear_text`, `gfx_conline`, and `gfx_show` after its own state, `gfx_panic` before
  it) starts with one test of a pointer (`cardcon`, 0 unless the consoles are on a card) and goes to the driver when it
  is set; the chipset's code below is unchanged. Its cost on the chipset: one `tst.l` and a branch a call (a call draws
  a run of cells, not a pixel); `tools/conspeed-test.sh` before and after, in FS-UAE, says whether it shows at all (no
  speed claim from an emulator). The glyph of a cell (the font shown, Topaz's bytes, the stand-ins, the box and the wide
  box's halves) is one helper, `gfx_glyph(v, part)`, used by `gfx_ucell` and given to the drivers in `cardenv`: the
  rules are written once. The chipset's own row count becomes gfx.c's `grows` (its ring, its Copper lists,
  `rowoff[GROWS_MAX 64]`); `trows`, the consoles' rows, is `grows` while the consoles are on the chipset. `CON_COLOURS`
  and `CON_MODE` answer as always; with the consoles on a card a setting changes only the chipset's screen (no regrid,
  `trows` untouched), in effect when the consoles are on the chipset again.
- **`kernel/term.c`**: `COLS` (the rows' stride in the grids) becomes a variable, `tcols` (80 on the chipset, at most
  `COLS_MAX` 128, a multiple of 4, as the four-cells-at-a-time paths want); `WCOLS`, the width in use, stays `COLS` in
  the kernel (the term model sets its own). The rows may reach `TROWS_MAX` 128 (64 before; the desktop's terminal
  model gets the same cap). The row table `rx` moves out of `struct term` into the grids' block (2 bytes a row in use:
  64 bytes for 32 rows instead of 128 a console); a region's rows turn in place (three reversals: no table on the
  stack); the scrollback is reached by a computed row (`u8 *hist`). `term_regrid(rows, cols)` makes every used
  console's grids for a new size first (-ENOMEM: nothing changes), `term_regrid_cancel()` gives them back when the
  switch then fails, and `term_regrid(0, 0)` moves the text over, as D28 22 does for rows; on a change of columns the
  scrollback and its high rows are freed first (their lines are of the old width; made again at the next scroll) and
  the rows that do not fit are dropped, not pushed; a wide character cut at the new last column is blanked. The
  lazy-drawing ring (`lz_c`, 3 bytes a row) grows to 128 entries: +192 bytes.
- **`kernel/gcon.c`**: `end_grab` notes the desktop picture gone (its pages' grant out, section 8) for kwork.
- **`kernel/proc.c`**: `zexe_bad` and the relocation check are used by card.c too (no longer static).
- **`kernel/mmu.c`**: the left mouse button read once at its start for everyone (`boot_lmb`), not only when memory
  protection was asked for.
- **`kernel/emmc.c`** (boot-only, a Pi only): when the "ZCON" record names the C790's list, it is written into
  `SCALER_DISPLIST1` at boot, so after a reset the HDMI shows the chipset's picture (the boot's colours and log), not
  the last boot's frozen console plane (the VideoCore is not reset with the Amiga).
- **Panic:** `gfx_panic` with the consoles on a card calls the driver's `con_panic`: it resets its blitter (a panic may
  come in the middle of a blit or between an index write and its data), writes every register it needs itself, shows
  the consoles' picture, and sets its palette dark red and white; the terminal then draws the panic text as always
  (`term_panic`). With the consoles on the chipset and a desktop on the card, the card is switched to the chipset's
  picture first.
- **The rule for drivers:** every operation leaves the card idle and consistent when it returns (no blit set up across
  calls: kwork runs between the pieces of a terminal write). A driver's log line (`cardenv.log`) goes to the kernel
  log and the serial port only, never through the console (the console is what the driver is drawing; a panic
  mirrors the log to the screen): no driver call comes back into the driver.

Budget (section 15): about 1.2 KB of kernel code and 200 bytes of data on every machine; the stock A1200's free
memory must not drop.

## 6. The interface between the kernel and a driver (`kernel/card.h`)

Internal to the kernel and the drivers built with it (`CARD_LAYOUT`), not frozen for programs. The kernel gives
`struct cardenv`: the layout, its own copy of the hardware table (D60 6.3: low chip RAM is not trusted; the test
kernel's pretend Pi is read from the table in low memory) and `struct hwdisp`, the E-clock (`hr_time`, `eclock_hz`),
kernel memory (`alloc`, `free`: a pretend Pi's), `log`, `mmu` (a card region's cache mode, D37/D41: never copyback),
`glyph` (`gfx_glyph`: the 8 bytes of a cell's glyph, the shown font's), and the 16 colours and CGA's. The driver gives
`struct cardops`: its name, memory, output size and flags, `modes`, the consoles' operations (`con_geom` (the text size
a picture would give, nothing changed), `con_set`, `con_cells`, `con_ucell`, `con_fill`, `con_move`, `con_jump`,
`con_clear`, `con_show`, `con_line`, `con_panic`), the desktop's (`desk_set`, `desk_pal`) and `view`.

The drawing in the consoles' picture is shared code (`card/con.c`, linked into every driver): a chunky picture of one
byte a pixel, pens 0-15, a cell 8 x 8 pixels; the 8 bytes come from `glyph`, and con.c only expands them (bold smeared
one pixel, underline the last line, inverse, a long word for four pixels at a time); a card's driver gives it `fill`
and `copy` of rectangles (the Cirrus BitBLT; the CPU on the Pi) and the palette.

### 6.1 `CON_CARD`: `SYS_console` op 14 (claimed; frozen)

`a2` a `struct ucard` in the caller's memory (first size `UCARD_FIRST` 64), `a3` the request. The op word's descriptor
is the grab's for `CARD_DESK` and `CARD_PAL` (`op | (fd + 1) << 8`), none for the others.

```
struct ucard {                      /* 64 bytes, UCARD_FIRST; every u32 4-aligned */
    u16 size;                       /* 0: in, UCARD_FIRST or more */
    u16 flags;                      /* 2: out, UCARDF_LOADED 1, UCARDF_CON 2, UCARDF_DESK 4, UCARDF_PI 8, UCARDF_TEST 16 */
    u32 data, len;                  /* 4, 8: CARD_LOAD the file; CARD_MODES a buffer of struct ucardmode; CARD_PAL colours */
    u16 w, h;                       /* 12, 14: CARD_CON, CARD_DESK in (0: the default); out: the consoles' picture */
    u8 bits, first;                 /* 16: CARD_DESK in (0: the default), out; 17: CARD_PAL's first pen */
    u16 cols, rows;                 /* 18, 20: out, the consoles' text (0: not on the card) */
    u16 ow;                         /* 22: out, the output's own width (the HDMI's), 0 not fixed */
    u32 base, bpr;                  /* 24, 28: CARD_DESK out, the desktop picture's first pixel and bytes a row */
    u32 vram;                       /* 32: out, the card's picture memory */
    u16 oh, dw, dh;                 /* 36, 38, 40: out, the output's height; the desktop picture's size, 0 none */
    u8 format, pad;                 /* 42: out, its Picasso96 RGBFormat number (1 CLUT, 4 R5G6B5PC, 9 B8G8R8A8) */
    char name[20];                  /* 44: out, the driver's name */
};
struct ucardmode { u16 w, h; u8 bits, flags; u16 pad; };   /* 8 bytes: bits a mask (UCMB_8 1, UCMB_16 2, UCMB_32
                                     * 4), flags UCMF_NATIVE 1, UCMF_PREF 2, UCMF_CON 4 (a size the consoles take; the
                                     * consoles' default UCMF_CDEF 16), UCMF_DESK 8 (the desktop's default) */
```

| a3 | Request | Who | Answer |
|---|---|---|---|
| 0 `CARD_INFO` | the state, the size of each picture, the names | any process | 0; -ENODEV no driver loaded |
| 1 `CARD_PROBE` | is there a board a driver may serve: a Zorro board that is not RAM, a Pi 4 under Emu68 (a test kernel: a pretend Pi) | any process | 1 or 0 |
| 2 `CARD_LOAD` | the driver file (section 4) | root, the door open | 0; -ENODEV not its card (or the mouse button held: the log says so), -EEXIST, -ENOEXEC, -ENOMEM, -EPERM the door closed |
| 3 `CARD_MODES` | the modes, as many as fit `len` | any process | how many; -ENODEV |
| 4 `CARD_CON` | the consoles on the card at w x h (0: the default; on the Pi only with a monitor's EDID, else -ENODEV) | root | 0; -EINVAL a size it has not, -ENOMEM (nothing changes), -EIO the card refused it; also while the desktop is shown (the hidden consoles change) |
| 5 `CARD_CONOFF` | the consoles back on the chipset | root | 0; -ENOMEM |
| 6 `CARD_DESK` | the desktop's picture at w x h x bits (0: the default); on the grab's descriptor (the display server), or none (root, no grab: `pidisplay test`'s picture) | as said | 0 and base, bpr, format; -EINVAL, -E2BIG, -ENODEV, -EBUSY |
| 7 `CARD_PAL` | the desktop picture's pens (`first + len` at most 256), on the grab's descriptor or (root, no grab) none | as said | 0; -EINVAL |
| 8 `CARD_CLOSE` | the door closed for this boot | root (init) | 0 |
| 9 `CARD_SHOW` | w 0: the consoles' picture (or the chipset's), 1: the desktop's picture; root, no grab (`pidisplay test` and `console`) | root | 0; -EBUSY a grab holds the screen |

`CARD_CON` behaves as `CON_MODE`'s switch does: the size checked with `con_geom`, every used console's grids made for
the new text size, then the picture set (a failure gives the grids back), then the text moved over and `SIGWINCH` to
each console's foreground; the shown console drawn again.

## 7. The consoles on a card

- **The picture** is always 8 bits a pixel, pens 0-15 of the card's palette: the lightest, and a palette change
  (the CGA palette rule, a panic) is a palette write, never a redraw, as on the chipset.
- **The size:** any mode the driver lists for the consoles; **the default** is the driver's: on the Picasso II
  800 x 600 (100 x 75), the desktop's default too, so Amiga+F*n* changes only the start address (a different mode
  for each picture costs a monitor resync, 1-2 s on a real monitor, at every switch: said in screenprefs); on the Pi
  the HDMI's size divided by the largest whole factor that leaves it at least 640 wide (1920 x 1080: 640 x 360, 80 x 45;
  1280 x 1024: 640 x 512, 80 x 64; 1280 x 720: 640 x 360), so every pixel of the font is the same whole number of the
  HDMI's pixels: sharp.
- **Rows and columns:** `cols = w / 8` rounded down to a multiple of 4, `rows = h / 8`, at most 128 x 100 (the remote
  control's grid, wasabid's `WSB_GRID`): a consoles' picture wider than 1024 or taller than 800 is not offered (on the
  Pi a bigger HDMI takes a smaller picture the HVS scales: 960 x 540 on 1920 x 1080 gives 120 x 67). The cells are centred (the left edge on a multiple of 4 pixels), the
  rest the background colour.
- **Drawing:** the glyph from `gfx_glyph`, expanded into the chunky picture (section 6), two long words a glyph line;
  the CPU never reads the card to draw. A console switch redraws the whole screen: at 100 x 75 that is 480 KB written
  over the Zorro II bus on the Picasso II, roughly a tenth of a second or more on a real machine (not measured: no
  card here), slower than the chipset's switch; the Pi's is in its memory. **Scrolling** is one rectangle copy (`con_jump`, `con_move`) and
  one fill: the Cirrus BitBLT inside the card (no Zorro bus traffic), the CPU in `vc4-mem` on the Pi. Every blitter
  wait has a timeout of 100 ms and says so once on the log.
- **Amiga+F*n***, the scrollback, the cursor, the colours, 8-bit fonts, the rules: all term.c's, unchanged.
- **`CON_READ`** gives the new size; **`CON_LINE`** reads a line of the consoles' picture (pens; the width is the
  picture's); the console's `TTYC_GWINSZ` and `SYS_ttyinfo` the new rows and columns, so `stty size`, the shell's
  `LINES` and `COLUMNS` follow.
- **The kernel log:** console 1's text moves onto the card with the switch (`term_regrid`), so the boot so far is
  there. The kernel stops mirroring its log to the screen when the root is up (`klog_mirror_off`, before init), as on
  the chipset, so later lines are `dmesg`'s; a panic mirrors again and shows on the card. Earlier than init cannot be:
  the driver is a file on the root.
- **Not drawn on a card:** nothing the chipset console does is missing; the chipset's own 2-16 colour choice and its
  hires/interlace mode do not apply to the card (its consoles always have 16 colours).

## 8. The desktop on a card

- **displayd's start** (`screen_up`), in order: (1) a driver is loaded (`CARD_INFO`) and the desktop is not set to
  the chipset (`desktop-card off`): `CARD_DESK` with the size from `/etc/screen` (or the driver's `UCMF_DESK`
  default); (2) else D43's record from `zenixboot RTG`, only when no driver is loaded (with a driver the card's modes
  are Zenix's, and the record's memory may be in use); (3) else the chipset. A failure in (1) is one line and the next
  way is taken.
- **Drawing** is D43's: the pens in fast RAM, the changed rectangles converted into the card's picture (fb.c; at 8
  bits a copy), the pointer drawn by the server in the card's own pixels (D61). At 8 bits the 16 pens and the
  pointer's three colours go to the card through `CARD_PAL` (the Cirrus DAC; the HVS's palette words, as D63).
- **The defaults:** Picasso II 800 x 600, 8 bits (both pictures fit 1 MB; 1024 x 768 is offered with 2 MB); Pi: the HDMI's own
  size at 8 bits (the desktop has 16 pens: 8 bits shows every one of them, and is the lightest; 16 and 32 stay
  choices, as D63 made them).
- **Showing it:** the kernel shows the desktop's picture whenever the grab's console is in front (`gfx_hand`), the
  consoles' (or the chipset's) otherwise. A display server killed while the desktop is shown: the grab ends and the
  kernel shows the consoles at once - D43's and D63's limit ("the frozen desktop stays") is gone on a card with a
  driver.
- **`DPY_CARD`** (D63's request) now serves any driver's card: GET gives the picture's size and bits, flags
  `DPYCF_LIVE` and `DPYCF_DRIVER` (4, new) and `DPYCF_PI` on the Pi; SET makes a new desktop picture through
  `CARD_DESK` (D63's live switch, unchanged otherwise: the pointer in proportion, `EV_SCREEN`, the windows kept on the
  screen). D63's own HVS code in displayd (its lists, the pretend Pi, the palette words) goes: the driver does it.
  displayd no longer links hvslist.c.
- **Full memory protection** (a big-box Amiga with a 68030/040/060 and a Picasso II): `CARD_DESK` grants the desktop
  picture's pages to the display server (`mmu_grant`, inhibited and serialized, as a claim's registers); the grab's
  end takes them back. The card's registers are the kernel's alone. Checked by card-test on a 68030 with the MMU on
  (section 16); D43's hand-over stays refused under full protection as before.

## 9. The Picasso II driver (`card/cirrus.c`, `/lib/card/picasso2.card`)

- **Found** by its two boards in the hardware table (2167/12 the registers, 64 KB; 2167/11 the memory, its size the
  window). The chip's id (CR27: 0x90 GD5426, 0x98 GD5428) checked after the extension registers are unlocked; another
  answer is not this card (-ENODEV, nothing more written). The memory's size: 2 MB when a word written at 1 MB does not
  show at 0 (else 1 MB).
- **Set-up** (cirrusfb's order for this board): the board's vertical-blank interrupt off first (+0x1000; CR11 bit 5
  set and bit 4 clear: none pending, so no INT2 nobody clears, even after a Picasso96 that left it on), SR1F 0x22 (the
  memory clock), the monitor switch to the Amiga, 500 us, the wake-up and setup registers, the sequencer reset, the
  extensions unlocked, SR0F 0xB0, SR16 0x0F, chain-4 linear memory, no banking (GR9-GRB 0), SR07 0x21 (8 bits,
  linear), the attribute controller (pens 0-15 as they are, graphics, 8-bit pixels), the cursor off, then the mode.
- **Modes:** 640 x 480, 800 x 600 and 1024 x 768 at 60 Hz (VESA DMT), 8 bits, each picture in its half of the memory
  (1 MB each with 2 MB: all three; 512 KB each with 1 MB: 640 x 480 and 800 x 600).
  16 bits is not offered (the desktop's 16 pens look the same at 8; the GD542x's 16-bit clock doubling is a later
  step). **D70 stage 7 (docs/d70-zenith.md 23):** the desktop's picture also at 16 bits (R5G6B5PC: SR07 0x27 as
  cirrusfb's Picasso, the hidden DAC 0xC1, the pitch doubled, the timing and clock as at 8 bits) where it fits its
  half (2 MB: 640 x 480 and 800 x 600); the consoles stay 8 bits; the desktop's palette holds 256 colours (Zenith's
  8-bit dither) and is not written at 16 bits.
- **A mode** is the CRTC words from the timing (cirrusfb's arithmetic), the clock from `bestclock`, MISC with VCLK3
  and the timing's sync polarities, the pitch, the start address of its picture (the consoles' at 0, the desktop's at
  half the memory), written twice (cirrusfb's note: some boards take it only then). Switching pictures of the same mode
  writes only the start address; of different modes, the other picture's mode; the monitor switch is set to the
  card. `view(CARDV_CHIP)` sets it to the Amiga.
- **The palette:** the DAC's index (0x3C8) and data (+ 0xFFF + 0x3C9), 6 bits a gun. One DAC serves both
  pictures (their pens are both 0-18), so the driver keeps a palette for each and loads the shown picture's at every
  switch; `CARD_PAL` while the consoles are shown, and the panic's colours, change only their own picture's copy.
- **The blitter:** a rectangle copy (forwards, or backwards for an overlap downwards) and a solid fill (colour
  expand, one colour), as cirrusfb's; GR31 bit 3 waited for with a timeout.
- **Delays** (cirrusfb's `udelay`s for the hidden DAC register) count the E-clock (`hr_time`), never loops.

## 10. The PiStorm's VideoCore driver (`card/vc4.c`, `/lib/card/vc4.card`): D63 grown

- **Found** as D63 (`hvs_find`: a Pi 4 under Emu68, `vc4-mem`, the HDMI's size from `struct hwdisp`), or a test's
  pretend Pi (the record `HWFB_TEST | HWFB_PI` that `dpytest -pi` writes): the driver then makes the HVS's window
  (32 KB) and the picture memory in kernel memory and writes their addresses into the record (`hvs`, `base`), so the
  test reads them back as before.
- **The consoles are a plane:** list C at words 0x860-0x87F, its palette at 0x880-0x88F (both inside Zenix's
  0x800-0x9FF, so nothing of AmigaOS's or the C790's is touched), the consoles' picture at the start of `vc4-mem`
  (at most 1024 x 800 x 8), the desktop's after the consoles' largest (at 800 KB; with a `vc4-mem` under 4 MB after its
  half, on a page), its lists A and B and palette at 0x900 as D63; the desktop's mode list counts the memory left, so
  the two pictures never meet.
  `hvs_list` takes the palette's word as a parameter (0: 0x900, D63's).
- **Switching** consoles and desktop writes the other plane's list into `SCALER_DISPLIST1`: no flip back to the
  C790's list. `view(CARDV_CHIP)` writes the C790's (the "ZCON" record at 0x801-0x802, kept as D63 keeps it: what
  the register held when the driver was loaded, unless it was 0 or Zenix's own), so `console-card off` shows the
  chipset's consoles through the capture as today.
- **Rewriting a shown list** (a new console or desktop size) keeps D63's rule: the blank list first, a wait for the
  frame count (60 ms at most, `hr_time`), then the new list.
- **pidisplay:** `--list` and `--dump` as before. `test` and `console` keep their meaning through the driver while it
  holds the HVS: `test WxHxBITS` takes a desktop picture with `CARD_DESK` (root, no grab), draws its bands there,
  shows it for 5 seconds with `CARD_SHOW` and shows the consoles again; `console` is `CARD_SHOW` 0. Without the driver
  (it was not loaded: the mouse button) they work as D63 built them.
- **After a reset** the boot-only Pi code writes the C790's list back (section 5), so a hanging boot never shows the
  last boot's console plane.

## 11. `gfxcard` and init

- **`/sbin/gfxcard`** (`user/gfxcard.c`, -Os, about 6 KB, on the disk only): with no argument (init's call, root) it
  loads the first file in `/lib/card/*.card` whose CRC is right and that the kernel takes, then applies `/etc/screen`'s
  `console-card` line (auto: the driver's default; off: the consoles stay on the chipset; `WIDTHxHEIGHT`); it says
  what it did on the console ("gfxcard: Picasso II+, GD5428, 2048 KB: the consoles at 800x600, 100x75"). What the card
  can show is screenprefs' (`--list`), the consoles' size the terminal's (`stty`'s, `termtest size`). One system's
  conventions (`--help`, `--version`, usage status 2, `gfxcard: object: reason`).
- **init** calls `CARD_PROBE` after the console's settings and, only on a 1, runs `gfxcard` and waits for it; then
  `CARD_CLOSE` (init is resident: 64 bytes more). A missing `/sbin/gfxcard` (the RAM floppy, the demo floppies) is
  silent. `CARD_PROBE` answers 1 for any Zorro board that is not RAM
  (a network or SCSI card too): gfxcard then finds no driver and ends, a few tens of milliseconds at boot.

## 12. screenprefs: the provider and the rows

D62 8.1's provider interface, one more entry: `{ "card", card_here, card_modes }` from `CARD_MODES`.

- **Rows** (shown when a driver is loaded or `/etc/screen` has a card line): **Card consoles** (`console-card off|
  auto|WIDTHxHEIGHT`) and **Card desktop** (`desktop-card off|auto|WIDTHxHEIGHTxBITS`). The form (on a console)
  applies the consoles' row live (`CARD_CON`, root); the window (on the desktop) the desktop's (`DPY_CARD` SET). A
  change asks "Keep this mode?" for 10 seconds and goes back by itself (D62's fall-back, the same code). `off` on the
  row that is in effect switches at once too (the consoles to the chipset; the desktop from its next start, as D63's
  `pi off`).
- **The command line:** `screenprefs [-s] [-y] console-card off|auto|WxH`, `desktop-card off|auto|WxHxBITS`;
  `--list` adds `console-card WxH CxR [*]` and `desktop-card WxH BITS (live|next start) [*]` lines and the `off`
  lines; `-q` ends with `, card ...` when a driver is loaded.
- **D63's `pi` words** (frozen): `/etc/screen`'s `pi` line is read as `desktop-card` on a Pi when no `desktop-card`
  line is there; screenprefs' `pi ...` command is `desktop-card ...`; on a Pi `--list` keeps its `pi` lines and `-q`
  its `, pi ...`. A Save writes `desktop-card` and takes the `pi` line out (as D62 moved conprefs' lines).
- **The chipset rows** (Console mode, Console colours) say "(the consoles are on the card)" while they are, and
  count from when the consoles are on the chipset again.

### 12.1 zdesk's own output (2026-12-26, approved by the partner 2026-12-24)

On a machine with a card zdesk may run on the chipset (the Amiga's own video output, a real 15 kHz monitor) while the
login screen, the consoles and Zenith keep the card. One line of `/etc/screen`: `zdesk-card auto|off` (auto and no line:
as `desktop-card` says; off: the chipset). `desktop-card` keeps its meaning and its size, so Zenith's Settings and zdesk's
output do not undo each other.

- **displayd decides at its first client**, when it takes the screen (the hello's name): "zdesk" with `zdesk-card off`
  takes the chipset; "zenith" takes the card also with `desktop-card off` (Zenith cannot run on the chipset; it refused
  to start before). Every other first client: `desktop-card`, as before. The screen is chosen once in a server's life; no
  live move from a card to the chipset.
- **dlogin** has the server for its login screen, on the card. For a session with another screen it says goodbye and does
  not name the user; the server ends with its last client, the session's hello starts the next one, whose user is the
  first client's. When the session ends dlogin opens the display again. The hello may come in the same pass as the
  goodbye: the server stops taking requests at its last client's goodbye, and the kernel gives what waits to the next one
  (D11's clean stop).
- **screenprefs**: the row "Zdesk shown on" (root's, shown with a card), `-s zdesk-card auto|off`, a line in `-l`, and
  `, zdesk-card off` at the end of `-q` when it is off.
- A session's program that starts zdesk from a script is not known to dlogin: zdesk then joins the login screen's server.
- One desktop at a time, as before. Test: `card-test login` (an emulated Picasso II+).

## 13. Precedence, fallback, the way back

| Situation | Consoles | Desktop |
|---|---|---|
| no card, or a card without a Zenix driver, no `zenixboot RTG` | chipset | chipset |
| a card without a Zenix driver, `zenixboot RTG` | chipset (on a Pi: through the C790) | the card, D43 |
| a card with a driver (default) | the card | the card |
| `console-card off` | chipset (on the Pi through the C790; on the Picasso II the monitor switch passes the Amiga's picture) | as set |
| `desktop-card off` | as set | chipset (Zenith: the card) |
| `zdesk-card off` | as set | zdesk: chipset; the login screen and Zenith: as `desktop-card` |
| the left mouse button held at boot | chipset; no driver this boot | chipset, or D43 |
| full memory protection, a Picasso II | the card | the card (the picture's pages granted to the display server) |

On the PiStorm the VideoCore driver serves every Pi 4, so D43's hand-over is reached there only with the mouse button
held (or after a failed load).

A dark screen on the partner's first run: telnet or the serial line, `sudo screenprefs -s console-card off`, or the
left mouse button held at the next boot.

## 14. Numbers claimed, frozen interfaces

Claimed (docs/claims.md): `SYS_console` op 14 `CON_CARD`; its requests `CARD_INFO` 0 .. `CARD_SHOW` 9; `struct ucard`
(`UCARD_FIRST` 64) with `UCARDF_*` 1-16; `struct ucardmode` (8 bytes) with `UCMB_*` 1-4 and `UCMF_*` 1-16; `DPYCF_DRIVER`
4; the HVS list words 0x860-0x88F (list C and the consoles' palette); the `ZCRD` header (magic 0x5A435244, `CARD_LAYOUT`
1, `CARDH_PI4` 1).

Frozen (docs/frozen-interfaces.md): `CON_CARD` and its structs and requests; `/etc/screen`'s `console-card` and
`desktop-card` lines; screenprefs' `console-card`/`desktop-card` commands and `--list` lines; `gfxcard`'s command
line (no argument) and its line; `/lib/card/NAME.card` as the place of drivers. Not frozen: `struct cardenv`/`cardops`
(internal, guarded by `CARD_LAYOUT`). `pidisplay test` and `console` keep their meaning (through `CON_CARD` while the driver
holds the HVS, section 10). `/etc/screen`'s `pi` line taken out by a
Save: displayd and screenprefs of this system read `desktop-card` first and `pi` as its older spelling; an older
displayd never meets this file's new lines (an update installs both together, and an older displayd ignores lines
it does not know, D62 6).

## 15. Sizes and memory (budgets; the as-built figures in section 18)

- **Every machine:** the kernel about +1.2 KB of code (card.c's door, load and checks; the hooks; term.c's variable
  stride), +192 bytes of data (`lz_c`), -64 bytes a used console (`rx` in the grids' block: 64 bytes for 32 rows
  instead of 128), init +60 bytes. **The stock A1200's free memory with one login must not drop** (CLAUDE.md): what
  is left after making the new code small is paid back by the kernel itself (section 18 says how, measured).
- **With a card:** the driver 8-12 KB of kernel memory; a used console's grids grow with the size (3 bytes a cell:
  80 x 60 is 14 KB, 128 x 96 is 37 KB; the scrollback 2 bytes a cell over 200 lines: 32 KB at 80 columns, 51 KB at
  128); the card's picture memory is the card's.
- **On the disk:** `gfxcard` about 6 KB, each driver 8-12 KB; displayd shrinks by D63's code (about 4 KB).
- The demo floppies are left alone (CLAUDE.md): their displayd stays `-DNO_RTG`, they carry no driver.

## 16. Tests

- **`tools/card-test.sh`** (FS-UAE, the A1200 with 4 MB of fast RAM and an emulated Picasso II+ with 2 MB,
  `graphics_card = picasso-ii+`, booted the normal way: no zenixboot, no AmigaOS screen, no Picasso96):
  `card`: the driver loaded at boot (the log's lines); the consoles at 800 x 600 (`termtest size`: 75 x 100) and a
  screenshot of the boot log on the card; screenprefs' card rows; Amiga+F2 (console 2's login on the card, a
  screenshot) and back; the consoles at 640 x 480 live (80 x 60) and 1024 x 768 left unanswered (back after 10 s);
  the desktop on the card (displayd's line: 800 x 600, 8 bits, at the card's second half; `DPY_CARD` live and a
  driver's; the desktop's colour in the screenshot), Amiga+F2 from it (the consoles' picture) and back; the desktop at
  1024 x 768 live and 640 x 480 left unanswered (back); the display server killed while shown (the consoles back at
  once); no D43 record; `console-card off` (80 x 32, the monitor switch to the Amiga). `panic`: a STACK_TEST build's
  `crash idle`: dark red behind white text on the card. `mmu`: a 68030 with full memory protection: the confined
  display server draws the desktop on the card.
- **`tools/rtg-test.sh pi`** (a `CARDTEST=1` kernel): the VideoCore driver on a pretend Pi (section 18), 23 checks.
- **`tools/card-host-test.sh`** (the PC): card/con.c against a pixel model (4,000 runs of cells with every attribute
  and colour, cells above U+00FF, 300 fills, moves both ways and jumps, nothing written outside the picture, the CGA
  palette, the panic's colours, 640 x 480 inside the picture, the 128 x 100 limit) and the Picasso II's CRTC words for
  640 x 480 and its clocks for the three modes, against values worked out by hand from cirrusfb's formulas.
- **Unchanged and run:** rtg-test (32, 16, pi), screenprefs-test, con-test, gcon-test, dpy-test, zdesk-test,
  mouse-test, mmu-test, mounttest, cmds2-test, colour-test, term-test (the regrid's API now takes the columns),
  hvs-host-test, rtg-host-test, usize-test.
- **Free memory:** the stock A1200 (2 MB chip only, FS-UAE, `free` with one login), before and after (section 18).
- **Not tested here** (no emulator or model can): a real Picasso II (FS-UAE's QEMU Cirrus model ignores the clocks, the
  memory clock, the hidden DAC and the monitor switch's settle time; the GD5426 and a 1 MB board were not booted), a
  real Pi (the mailbox, the HVS reading the lists, its frame count, the EDID check of `auto`), the left mouse button at
  boot (FS-UAE's mouse cannot be held through the boot by the cage rig), `CARD_LOAD` after `CARD_CLOSE` (gfxcard asks
  `CARD_INFO` first, so only a second driver file would show the refusal), the card's level-2 interrupt staying off
  (no interrupt counter is shown to programs), ZINE with the consoles on a card. (The scrollback over a change of
  columns, high cells with it: kept since D133, `term-test`.)

## 17. Later (not built)

The GD542x's colour expansion from system memory for the console's glyphs (8 bytes a cell over Zorro II instead of
64); Piccolo, Piccolo SD64, Spectrum (the same chips, their own switch register), the Picasso IV (needs its ROM to test),
16 and 24 bits on the Cirrus cards, the hardware cursor and pointer sprites, the HVS's sprite as the pointer, more than
16 pens on a card, a console font of 8 x 16, the consoles and the desktop on two different outputs at once; a ZINE
program that programs the card; the hidden chipset console's bitplane DMA off while the consoles are on a card; screens of their own shown through the card's chipset picture.

## 18. As built (branch nrtg, 2026-12-06, FS-UAE)

**What runs.** On FS-UAE's Picasso II+ (GD5428, 2 MB): init's gfxcard loads `picasso2.card` at boot, the consoles move
to 800 x 600 (100 x 75) with the boot log, Amiga+F*n* works on the card, 640 x 480 (80 x 60) and back live, the desktop
on the card's second half at 800 x 600 and 1024 x 768 (8 bits), a killed display server gives the card back to the
consoles at once, `console-card off` passes the Amiga's picture, the panic screen is dark red and white on the card,
and with a 68030 and full memory protection the confined display server draws the desktop on the card (its pages
granted). On a pretend Pi (`CARDTEST=1` kernels only): the VideoCore driver's consoles plane (list C, its palette),
the desktop's lists A and B in turn, Amiga+F*n* swapping the planes (never the C790's 0x2E8), live switches at 8, 16
and 32 bits, the consoles off (0x2E8) and at 640 x 480, `pidisplay test` through the driver.

**Found while building** (each fixed): the GD542x's CRTC answers at 0x3D4 only after MISC bit 0 (colour addressing)
is set: CR27 read 0xFF before; `kprintf` has no `%.16s` (the driver's name must end in its 16 bytes: checked); init is
boot's child, not pid 1 (the door asks for the grandparent); `CON_LINE`'s pens on the PC's test need the byte order
of the long-word glyph path (the table builds pixels in memory order on either). The shell's `COLUMNS` was a fixed 80:
it is the terminal's now, as `LINES` was.

**Sizes** (bytes; main at 5df9a9e against this branch, `make`):

| What | Before | After | Note |
|---|---|---|---|
| `kernel.bin` | 236,008 | 237,660 | of it the card span 2,432 (given back at boot without a card) |
| resident kernel (.text + .rodata + .data + .bss) | 220,473 | 219,607 | -866: term +724 and +196 bss, gfx +332, card.c's hooks +600, gcon, serial, mem, proc small; the system call switch at -Os -3,430 |
| `/lib/card/picasso2.card` | - | 7,788 | kernel memory only on a machine with that card (7,776 in memory) |
| `/lib/card/vc4.card` | - | 11,580 | (11,580 in memory) |
| `/sbin/gfxcard` | - | 13,608 | the disk only (libz and the screen file's reader) |
| displayd | 93,336 | 90,496 | D63's HVS code went to the driver; the demo floppies' `-DNO_RTG` one unchanged in kind |
| screenprefs | 61,716 | 63,580 | the card rows |
| pidisplay | 12,028 | 14,480 | test and console through the driver |
| init | 14,104 | 14,256 | resident: the probe, gfxcard, the door's close |
| sh (pure) | 96,712 | 96,880 | `COLUMNS` from the terminal |

The mount tests' RAM disk 647 -> 646 KB (Makefile; 932 bytes left on that floppy). **Free memory** with one login on
the stock A1200 (2 MB chip, FS-UAE, `free`): 1,353 KB before, 1,354 KB after; the boot log there says "mem: 2416 bytes
of graphics card code given back" (measured before the code review's fixes: 16 bytes more since).

**Tests** (2026-12-06): `tools/card-test.sh` card (12 checks), panic (1), mmu (1): passed; `tools/rtg-test.sh pi` (23
checks): passed; `tools/card-host-test.sh` (116 checks: con.c against a pixel model, the CRTC words and clocks):
passed; `tools/term-test.sh`, `hvs-host-test.sh`, `rtg-host-test.sh`: passed; the regression list of section 16
through `tools/check.sh` (two emulators at a time): see the line below.

`tools/check.sh` (fast mode, two emulators at a time, 2026-12-06): rtg-test (32, 16, pi), card-test (card, panic,
mmu), screenprefs-test, con-test, gcon-test, dpy-test, zdesk-test, mouse-test, mmu-test, mounttest, cmds2-test,
colour-test, hvs-host-test, rtg-host-test, term-test, usize-test, card-host-test: all passed (card-test, rtg-test,
screenprefs-test, mmu-test and mouse-test again after the code review's fixes).


**The code review (one, on the built branch, 2026-12-06; taken):** a command-line Save of another setting turned the
`pi` line into a comment without writing `desktop-card` (now only a Save of the card desktop row does it); displayd
changed the card's picture before it had the fast RAM for its pens, so a failure left the two at different pitches
(now the pens' bitmap first, the driver's default size asked first, a picture not as asked put back); a failed grant
of the desktop's pages kept the picture live (now dropped and the view set again; the new range granted after the old
one is out); the Pi driver's failed consoles list could be shown torn (now the chipset's list or the blank one); the
Pi's desktop could sit at the consoles' place on a small `vc4-mem` (now after the consoles' largest, on a page); the
boot's HDMI restore used plain accesses (now with Emu68's barrier, and any C790 list below 4,096 that is not Zenix's);
`CARD_PAL`'s refusal is -EPERM; the GD542x's busy wait looks at GR31 bit 3 only, as cirrusfb; the note said -EBUSY where
the code changes the chipset only; comments.
## 21. On the PiStorm (the partner's checklist; nothing here has run on a Pi)

Open a telnet session from the PC first (the way back if the HDMI goes dark). Hold the left mouse button while Zenix
starts if the picture is gone: no card driver then (and memory protection stays off).

0. Boot this build from the SD card as usual (no `zenixboot RTG`). `dmesg | grep card` should say "card: VideoCore VI,
   HDMI WxH, vc4-mem 16384 KB at 0x..., the C790's list 0x..." and "card: the consoles at WxH, CxR". If it says
   "the Pi's screen: ..." or nothing, send those lines and `dmesg | grep pi:`.
1. The consoles on the HDMI: the boot text, then the login, sharp (the HDMI's size over a whole factor: 640 x 360 on
   a 1080p screen, 80 x 45). `termtest size` says the rows and columns. Note what looks wrong (colours, a shifted or
   stretched picture, nothing).
2. Amiga+F2 .. F10: each console's login on the HDMI; Amiga+F1 back.
3. `sudo screenprefs -y console-card 960x540`: 120 x 67. `sudo screenprefs console-card 1280x720` and answer nothing:
   back after 10 seconds.
4. Start the desktop (`zdesk`): the HDMI shows the desktop at the HDMI's own size, 8 bits. Amiga+F2 and back: the
   consoles' plane and the desktop swap at once, no flash of the C790's picture (that is the planes swapping).
5. In the desktop, screenprefs (Zenix menu, Preferences, Screen): "Card desktop" 1280x720, 16 bits, Test, Keep; then
   one left unanswered: back after 10 seconds.
6. From a console: `sudo screenprefs -y console-card off`: the HDMI shows the chipset's console through the C790
   capture (80 x 32); `sudo screenprefs -y console-card auto` back on the HDMI.
7. Kill the desktop from telnet (`sudo kill $(pgrep displayd)`) while it is shown: the consoles come back on the HDMI
   by themselves.
8. Reboot (`sudo reboot`): the HDMI goes back to the C790's picture for the boot; nothing of the last session stays.
9. How it feels: `ls -laR /` on a console on the HDMI, a window dragged on the desktop.

Every step leaves the machine usable by keyboard, the serial line and telnet; `sudo screenprefs -s console-card off`
and `sudo screenprefs -s desktop-card off` put both back on the chipset for good.

## 19. Questions for the partner (each with what is done meanwhile)

0. **The card chosen:** the decision of 2026-12-06 names a card "Picasso IV class"; FS-UAE's Picasso IV needs the
   card's flash ROM image, which is not free to ship or to have here, so the whole path could not be tested. Chosen:
   the Picasso II/II+ (the same Cirrus family, the most common Zorro II card, modelled with no ROM). The Picasso IV
   (GD5446) is a small step from this driver once a ROM image can be used for a test.
1. **The default on the PiStorm:** the consoles and the desktop on the HDMI's own picture at boot, once this build is
   on the machine. Built as asked; `console-card off` is the C790 way, the left mouse button the way back for a boot.
2. **The consoles' size on the Pi:** a whole fraction of the HDMI (640 x 360 on a 1080p screen: 80 x 45, big and
   sharp). Bigger text sizes are one setting away (`console-card 960x540`: 120 x 67).
3. **Screens of their own on a card:** `show`'s own screen (the partner's default, 2026-11-17), the intro's and the
   games' screens are the chipset's; with the desktop on a card they fall back to a window, as on D43's card. The card
   could switch to the chipset's picture while such a screen is in front (the Picasso's monitor switch, the Pi's
   C790's list); built: the fallback.

## 20. The reviews

**The first (independent, on revision 1, 2026-12-06; taken):** loading kernel code was one of root's raw powers
(D60): now a door init closes after its gfxcard step, children of init only under protection, the pretend Pi only in
test kernels, the file checked on the kernel's copy (64 KB at most, the bss zeroed); `end_grab` runs with interrupts
off, so the card's switch from there is kwork's, and `gfx_hand` switches outside its masked section; a driver's log
lines never go through the console it is drawing, and `con_panic` resets its blitter and writes every register
itself, with the rule that every operation leaves the card idle; `term_regrid` with fewer columns pushed rows into a
scrollback of the old width: the scrollback and its high rows are freed first and those rows dropped, and a failed
switch gives the grids back (`term_regrid_cancel`); the Pi's fixed 2 MB layout did not fit the pretend Pi or a small
`vc4-mem`: the desktop's picture follows the consoles' own; the Picasso's vertical-blank interrupt off and SR1F
first; one DAC for two pictures: a palette kept for each; the consoles default to the desktop's mode on the Picasso
(no monitor resync at Amiga+F*n*); the glyph rules written once (`gfx_glyph`); the font's scale 2 dropped (the HVS
scales); the old block's `rx` read in place and the region turned in place (no 256-byte tables on 4 KB kernel
stacks); `rowoff` kept at 64 rows; `pidisplay test` and `console` keep their frozen meaning through `CON_CARD`;
`struct ucard` with its u32s aligned; full protection tested on a 68030; the mouse button read once at the kernel's
start; the kernel-log claim corrected (the log stops being mirrored when the root is up); the Pi's stale picture after
a reset; the speed of a console switch over Zorro II said; the card choice made a question (0). Left: moving the requests' logic into the driver (`ioctl`): the checks of the caller's memory, the grab and root
are the kernel's anyway; instead the requests are in a span given back at boot on a machine without a card (section
15). Patching `jmp`s into gfx.c's entries: not done (a call draws a run of cells; the test is one instruction pair).

**The second (independent, on revision 2, 2026-12-06; taken):** the panic drew through the card before switching
it: `card_panic_begin` now runs first in `panic_begin`, once; a second panic (one inside the driver) puts a null driver
in (nothing drawn, the log goes on to the serial port) and never calls the driver again. ZINE: the card shows the
chipset's picture while the program runs and the kernel's view again after it (`card_zine`); a ZINE program that
programs the card itself is not supported (section 17). A desktop picture made without a grab (`pidisplay test`)
belongs to its process and is undone at its exit, and is refused under memory protection. `CON_MODE` and
`CON_COLOURS` keep their frozen answers: with the consoles on a card they change only the chipset's screen (no regrid,
`trows` untouched), in effect when the consoles come back. The size is planned and measured (section 15: the card
span, the budget lines, the RAM disk). The door: only a child of init (boot's child), until `CARD_CLOSE`. `CARD_CON`
and `CARD_CONOFF` work while the desktop is shown (only the hidden consoles change), so `console-card off` over
telnet is the way back. The Pi's desktop picture sits past the consoles' largest (1024 x 800) when `vc4-mem` has 4 MB
or more. `auto` on the Pi needs a monitor's valid EDID (a PiStorm whose monitor is on the RGB port keeps its consoles
there). After `zenixboot RTG` the C790's list is D43's `dl_chip`, not the register (which then shows VideoCore.card's
list). Halt shows the consoles, reboot the chipset's picture. Boards AmigaOS shut up (`CDF_SHUTUP`, address 0) are
skipped. `gfxcard -l` dropped (screenprefs lists the modes: one place). The consoles on a card are at most 128 x 100
(the remote control's grid). The card's CON_LINE generation starts apart from the chipset's. Left, said: a desktop's
start switches the card twice (the grab is shown before its picture exists: one resync on the Picasso, the C790 for a
moment on the Pi); the Picasso console's speed (the CPU writes 64 bytes a cell over Zorro II; the GD542x's colour
expansion from system memory, 8 bytes a cell, is section 17's first item); D55's screens of their own stay refused on
a card, as on D43's (question 3); the hidden chipset console's bitplane DMA keeps running; an older D63 displayd with
this kernel (packages updated apart) could write the HVS itself: the base and desktop packages come in one update.
