# D66: UI scaling - the desktop and the consoles made bigger on a graphics card's big screen

The partner, 2026-12-06 (decisions.md "Five approvals, building now", item 1): "UI scaling (configurable), yes." On a
graphics card's big picture (the PiStorm's HDMI at 1920 x 1080, a Picasso II at 1024 x 768) the desktop and the
consoles are drawn in the chipset's sizes (an 8 x 8 font, 16 x 16 pointer, frames for 640 x 256) and look tiny. This
note makes both bigger, configurable, the way Linux and AmigaOS do it. Revision 2, 2026-12-06, branch `uiscale`, after
two independent reviews (section 13), and as built (section 10).

## 1. In plain words

- **The desktop gets a scale**: 1x, 1.5x, 2x, 3x or 4x, or `auto`. At 2x every pixel the desktop draws (frames,
  gadgets, fonts, icons, pictures, the pointer) becomes 2 x 2 pixels of the card: a 1920 x 1080 picture is a desktop
  of 960 x 540, as sharp and as big as the chipset's hires desktop on a monitor. Programs see the smaller size (960 x
  540) and the scale, so a program sizes itself as on any screen and needs no change.
- **The consoles get a text size**: cells of 8 x 8, 8 x 16, 16 x 16 or 16 x 32 pixels, or `auto`. 8 x 16 is the same
  8 x 8 font with every line twice: exactly how Topaz looks on the Amiga's own hires screen, whose pixels are about
  twice as tall as wide. A Picasso II at 1024 x 768 shows 128 x 48 instead of 128 x 96.
- **`auto` picks from the size:** the desktop the largest whole scale that leaves at least 640 x 400 (1920 x 1080: 2x;
  1280 x 1024: 2x; 1024 x 768 and smaller: 1x); the consoles the biggest cell that still gives 80 x 30 (640 x 480 and
  up: 8 x 16; where the output already enlarges the picture twice or more, as the Pi's HDMI does with its 640 x 360
  consoles picture: 8 x 8).
- **screenprefs** has a row for each (Desktop scale in the window, Console text in the console's form), with the
  10-second keep test, and commands for scripts: `screenprefs desktop-scale 2`, `sudo screenprefs console-cell 8x16`.
  Saved in `/etc/screen` (and a user's own `~/.config/screen/screen` for the desktop scale).
- **The chipset's screens do not change:** hires and the other chipset modes stay 1x (their pixels are the Amiga's
  own); the rows are shown only when a card shows the desktop or the consoles. The stock A1200 runs no new code: the
  kernel's part is in the card span (given back at boot without a card), the desktop's in displayd's card path.

## 2. How others do it (read, for the shape only)

- **Linux, X11/Wayland:** GTK's `GDK_SCALE` (a whole factor; every coordinate a program sees is in logical pixels,
  the toolkit draws at the factor), `Xft.dpi` (fonts only), Wayland's per-output `scale` (whole, and fractional with
  `wp_fractional_scale`, which programs may ignore and are then enlarged by the compositor). GNOME's automatic choice:
  2x only on a big, dense screen.
- **Linux consoles:** `setfont` with a bigger font (Terminus 16x32), `setfont -d` (the font doubled), the kernel's
  `fbcon=font:` choosing a font by the screen's size (`fbcon` picks 8x16 for anything up to 1600 x 1200's density,
  then bigger ones); KMS sets the mode, the console counts its columns from it.
- **AmigaOS:** the Font preferences (the screen's and the system's fonts: programs follow the screen's font size),
  Picasso96's pointer preferences (a bigger pointer); no scale for the whole screen.
- **macOS's "looks like"** modes: the desktop drawn at a logical size and enlarged to the panel.
- **Taken:** a logical size that programs see, with the scale beside it (GDK_SCALE's and Wayland's contract); whole
  scales as the sharp default, a fractional one available and said to be less sharp (Wayland's enlarged fallback);
  the font size of the consoles chosen from the screen's size (fbcon) and doubled glyphs (`setfont -d`); "auto" by
  the screen's size. **Not taken (now):** drawing at the card's resolution (sharp big TrueType text at fractional
  scales): every drawing order, image and the pointer would need a second path (section 12).

## 3. The desktop's scale: where it is done

The desktop on a card is drawn by the CPU into **pens in fast RAM** (one byte a pixel) and converted into the card's
pixels by changed rectangles (D43 section 4: `fb.c`'s `fb_put`, the only place pens become card pixels, with the
pointer drawn there too). So the scale is done **there, and only there**:

- displayd's screen (`scr`, the pens) is the **logical** size: the card's picture divided by the scale. `struct
  fbcard`'s `w`, `h` become the logical size (every part of displayd already uses them as the screen's size: windows,
  the mouse's range, `EV_SCREEN`); the card's own size is kept beside it (`pw`, `ph`), with the scale `q` and a row
  buffer. The sites that mean the card's own size use `pw`, `ph`: the picture asked of the driver (and its put-back
  after a refusal), "already this size" in a live size change, `DPY_CARD`'s answer, the log lines.
- **`fb_put`** with a scale `q` (in halves: 2 = 1x, 3 = 1.5x, 4 = 2x, 6 = 3x, 8 = 4x): logical rectangle `[x0, x1)` is
  card columns `[ceil(x0 q/2), ceil(x1 q/2))`, exactly the card pixels X whose `floor(2X/q)` falls in `[x0, x1)`, so
  neighbouring rectangles and bands tile with no gap or overlap (the same for rows). For each card row the logical row
  is expanded once into the row buffer (each pen repeated 1, 2 or 3 times), the pointer's pixels are put into the
  buffer as values 16-18, and the buffer goes through `put_row` (the table look-up into the card's format), whose
  tables grow from 16 to 32 entries so 16-18 are the pointer's three colours (the 8-bit picture's bytes 16-18 are
  already those colours, D63). The next card row of the same logical row writes the same buffer again (unless the
  pointer was put into it): no read of the card (slow over Zorro II). `q == 2` keeps today's path unchanged.
- **The pointer** is drawn at the scale from its own card origin `ceil(px q/2)`: card pixel X of it shows its picture's
  pixel `floor(2(X - origin)/q)`, so its shape is the same wherever it is (at 1.5x too); it covers `8q` card pixels,
  exactly the mapped extent of its 16 logical pixels, so its damage rectangles stay logical. It still moves in logical
  pixels (D61's `struct umouse` range is the logical size; its gains depend only on the ratio of width to height); at
  100% speed a count moves one logical pixel (2 card pixels at 2x), as on the chipset's hires.
- **The strip at the right and bottom** that a scale leaves (`pw - ceil(floor(2 pw / q) q / 2)`, up to `q/2 - 1`
  pixels: 1 at 1.5x, 1 at 3x, 3 at 4x of 1366) is filled with pen 0's colour by `fb_strip`, called from `set_palette`,
  which every path that makes a picture or changes the pens ends with (the start, D43's hand-over and a test's
  pretend card filled with 0x5A, a live size change, a scale change, a theme).
- **The bands:** `fb_show` puts changed rectangles on the card in bands, looking at the mouse between them (D61); a
  band is 32 of the card's lines at every scale (`64 / q` logical lines), so the pointer waits no longer at 2x.
- **Fractional 1.5x** is the same code; every second logical column and row is two card pixels wide, the others one,
  so thin lines and letters are a little uneven. It is offered and said ("1.5x, less sharp"), never chosen by auto.
- **A live size change** (`DPY_CARD` SET, D63's Pi) keeps the scale asked for: `auto` is worked out again for the new
  size, and a fixed scale whose logical size would fall under 320 x 200 (3x at 800 x 600: 266 x 200) takes the next
  smaller scale that fits, said in the log (a size change is never refused for the scale).

What programs see:

- **The logical size** everywhere it is seen today: `DPY_HELLO`'s answer, `EV_SCREEN`'s `w`, `h`, libdisplay's
  `dpy_w`, `dpy_h`; every coordinate (windows, events, drawing) is logical. A program written for 640 x 256 works.
- **The scale:** `struct dpyhello` grows by 4 bytes (`scale`, `pad`; `DPYHELLO_SCALE` 48) so a client learns it at
  its hello, with no extra request (libdisplay's `dpy_scale`, 2 from an older server); `EV_SCREEN`'s `y` carries it
  in every `EV_SCREEN` the server sends (a mode change 2, a font change and a size or scale change the scale in
  effect; 0 from an older server: libdisplay changes `dpy_scale` only for a `y` above 0, as it does the depth in
  `x`); `DPY_SCALE` asks or sets it (`dpy_scaleset`). A program that wants sharper pictures may draw them smaller
  itself; nothing does yet.
- **`DPY_CARD`**'s `w`, `h` stay the card picture's size (they are the card's mode, which screenprefs compares with
  the modes); the logical size is `dpy_w`, `dpy_h`.

### 3.1 `DPY_SCALE` (request 23, claimed; frozen)

`a[0]`: 0 asks; `DPYSC_AUTO` 0xFF the automatic choice; 2, 3, 4, 6 or 8 the scale in halves. `a[1]`: 0 (another:
`-EINVAL`). The answer:
the scale in effect (halves) `| DPYSCF_AUTO 0x100` when it is auto's choice; `-ENODEV` the desktop is on the chipset
(the scale is a card's), `-EINVAL` another value, `-E2BIG` the logical size would be under 320 x 200 (`fb_size_ok`),
`-ENOMEM` no fast RAM for the new pens (nothing changed), `-EBUSY` a drag under way. Any client of the desktop's
session, as `DPY_MODE`. A change: the new pens' bitmap first (fast RAM; on failure nothing changes), then the card
picture cleared to pen 0, the pointer at the same place on the glass, `EV_SCREEN` to every client (windows kept on
the screen and drawn again: `win_screen`, as a mode change), the whole screen drawn. An older server answers
`-EINVAL` (unknown request).

### 3.2 The automatic scale

`auto` (no line, or `desktop-scale auto`): the largest whole `s` from 1 to 4 with `W / s >= 640` and `H / s >= 400`
for the card picture W x H: 640 x 480 .. 1024 x 768 and 1280 x 720: 1x; 1280 x 800, 1280 x 1024, 1920 x 1080: 2x;
2560 x 1440: 3x; 3840 x 2160: 4x (a monitor's preferred size on the Pi). The floor is the chipset desktop's own width
(640) and a little more than its NTSC height, so no auto scale makes a desktop narrower than hires. One function in
displayd (`scale_auto`); screenprefs shows what displayd reports ("auto (2x)").

### 3.3 Fonts

Every font is drawn at its own size in logical pixels and enlarged with the rest: the built-in 8 x 8, the Amiga
bitmap fonts (D38) and TrueType (D51). At 2x Topaz 8 is 16 x 16 card pixels, block-sharp, the Amiga look. A bigger
font without scaling the rest is still the Desktop font row (Xft.dpi's part); with a scale both multiply. Drawing
TrueType at the card's resolution (sharp curves at 2x) is section 12.

### 3.4 On the PiStorm

The same software path (the HDMI's picture, the pens enlarged by the CPU). The HVS could enlarge a smaller picture by
itself (D63: a `desktop-card 960x540x8` picture is stretched to the HDMI already), which takes a quarter of the memory
and conversion; but D63 sets its scaler to filter (soft edges), whether it can be set to nearest neighbour is not
known here (proposed, unverified: section 12), and the scale must behave the same on every card and be testable here
on the Picasso II. So the scale is fb.c's on every card; a 960 x 540 desktop picture remains a choice on the Pi.

### 3.5 A user's session

zdesk applies the user's `desktop-scale` at the session's start and puts back what it found at Log out, keeping
`auto` as auto (it keeps `DPY_SCALE`'s answer with its `DPYSCF_AUTO` flag). The user's scale is applied after
displayd has drawn the login screen at the system's scale, so a login with a scale of its own draws the screen twice
(over Zorro II a second or so on a real machine: said, not avoided).

## 4. The consoles' text size: where it is done

The consoles on a card are drawn by `card/con.c` (D65 section 6, linked into every driver) from each cell's 8 glyph
bytes (`cenv->glyph`, the kernel's `gfx_glyph`: one set of rules for the shown font, Topaz, the stand-ins and the box
characters). A **cell** of `cw x ch` pixels:

| cell | how | 1024 x 768 | 800 x 600 | 640 x 480 | 640 x 360 (Pi) |
|---|---|---|---|---|---|
| 8 x 8 | as today | 128 x 96 | 100 x 75 | 80 x 60 | 80 x 45 |
| 8 x 16 | every glyph line twice | 128 x 48 | 100 x 37 | 80 x 30 | 80 x 22 |
| 16 x 16 | every pixel 2 x 2 | 64 x 48 | 48 x 37 | 40 x 30 | 40 x 22 |
| 16 x 32 | every pixel 2 x 4 | 64 x 24 | 48 x 18 | 40 x 15 | 40 x 11 |

(columns rounded down to a multiple of 4, as D65; at least 20 x 10, at most 128 x 100: a cell that gives less or
more for the picture is refused, `-EINVAL`.)

- **The pictures do not change:** the drivers' consoles' pictures stay as D65 lists them (at most 1024 x 800, the
  Pi's limits); the cell changes only the grid. So 16 x 16 and 16 x 32 never reach 80 columns, and auto is in effect
  "8 x 16 from 480 lines up, else 8 x 8".
- **Drawing:** `put_glyph` keeps D65's 8 x 8 path as it is (its colour table). The bigger cells write each glyph line
  `ch / 8` times, with constant masks instead of a colour table (each long `(mask[nibble] & (fg ^ bg) x 0x01010101) ^
  bg x 0x01010101`, gfx.c's own trick): no table to make again when the colours change, which the cursor's inverse
  does at every key. At `cw` 16 a constant table doubles each nibble's bits first. Bold, underline (the cell's last
  `ch / 8` lines), inverse: the same rules on the 8 x 8 glyph before it is enlarged, once per glyph line. Fills, moves
  and jumps multiply rows by `ch` and columns by `cw` (the card's blitter, as today). An 8 x 16 cell writes twice the
  bytes of an 8 x 8 one, but a screen holds half as many: a full redraw writes the same.
- **A change of cell at the same size** keeps the consoles' picture (no mode set again: no monitor resync on the
  Picasso, no blank list on the Pi): the kernel passes `CELL_KEEP` when the consoles are on the card already.
- **Why doubled glyphs and not a second font:** the console's text is Unicode (D28): its glyphs come from the shown
  font, Topaz and the stand-ins, all 8 x 8, through one function. A real 8 x 16 font would need every source twice
  and a second `gfx_glyph`; doubled lines are what the Amiga's own screen shows. A true 16-line font is section 12.
- **`auto`** is the driver's (con.c, one place): the biggest of 16 x 32, 16 x 16, 8 x 16 that gives at least 80 x 30
  for the picture, else 8 x 8; and 8 x 8 where the output shows the picture enlarged twice or more (`con_ow`, the
  output's width, set by the Pi's driver: 640 x 360 or 640 x 512 on the HDMI). screenprefs learns what auto (or any
  cell) gives without applying it through `CARD_GEOM` (section 4.1), so the rule is never copied.
- **The chipset's consoles** stay 8 x 8, 80 columns (D62 section 3: its grids are 80 wide).
- **Nothing else assumes 8-pixel cells on a card:** `CON_LINE` is in pixels, the panic only changes the palette,
  gfx.c's hooks pass rows and columns. The remote control's `screen` answer counted the height as rows x 8 (already
  wrong for a centred picture): it gives the picture's lines now.

### 4.1 The kernel: `struct ucard` grows, `CARD_GEOM` (in the card span)

`struct ucard` (D65 6.1, frozen, grows at its end) gets 4 bytes: `u8 cellw, cellh` at 64, 65 and `u16 pad3` at 66;
`UCARD_CELL` 68 is the size with them. The kernel checks the caller's 68 bytes (`user_ok_wr`) when `size` says so.

- **`CARD_CON`** (in): with `size >= UCARD_CELL`, the cell: 0 x 0 auto, or 8 x 8, 8 x 16, 16 x 16, 16 x 32 (another,
  also a half-zero one: `-EINVAL`); with a smaller `size` 8 x 8, as before (only callers of the same system update
  exist: gfxcard and screenprefs pass the cell; an older caller would reset a configured cell to 8 x 8).
- **`CARD_INFO`** (out, `size >= UCARD_CELL`): the cell in use (0 x 0 with the consoles off the card).
- **`CARD_GEOM`** 10 (new, any process, `size >= UCARD_CELL`): the text `w x h` (0: the driver's default) with the
  cell (0 x 0 auto) would give: `cols`, `rows` and the cell taken; nothing changes; `-EINVAL` a size or cell the
  driver does not take. screenprefs' every `console-card WxH CxR` and `console-cell` line and its rows use it.
- The driver interface (internal, `CARD_LAYOUT` 2): `con_geom(w, h, &cell, &cols, &rows)` and `con_set(w, h, &cell,
  ...)` take the cell in and give the cell taken out (`cw | ch << 8`, 0 auto, `| CELL_KEEP` in `con_set`); the kernel
  keeps it for `CARD_INFO`. No new operation (a null driver after a double panic has nothing new to call). An older
  driver file is refused (-ENOEXEC) and the consoles stay on the chipset, said; the kernel and the drivers come in one
  system update.
- The kernel's line says the cell at its end: "card: the consoles at 1024x768, 128x48 (8x16 cells)"; gfxcard's frozen
  line gains it at its end too: "...: the consoles at 1024x768, 128x48, 8x16 cells".
- Size: all of it in `card.c`'s requests (the card span, `KHWCARD`) and the drivers, but 16 bytes of strings and 2 of
  bss: nothing else resident on a machine without a card.

## 5. The settings

`/etc/screen` and `~/.config/screen/screen` (D62 section 6's format, one reader `display/lib/screenfile.c`), two
lines more, frozen:

```
console-cell auto|8x8|8x16|16x16|16x32  # the consoles' text on a card (root's; /etc/screen only)
desktop-scale auto|1|1.5|2|3|4          # the desktop on a card (/etc/screen: the default; a user's file: theirs)
```

- **`console-cell`**: gfxcard applies it at boot with `console-card` (one `CARD_CON` with the size and the cell);
  `auto` (and no line) is the driver's choice. Root's, as `console-card`.
- **`desktop-scale`**: displayd reads `/etc/screen`'s at its start (the desktop's default and dlogin's screen); zdesk
  applies the user's at the session's start and puts back what it found at Log out, as it does the mode and the font
  (D62 6). `auto` and no line: section 3.2. Ignored on the chipset.
- `struct dpyscreen` gets `ccell` (0 auto, else `cw | ch << 8`) and `dscale` (0 auto, else halves) with the flags
  `SF_CCELL` 128 and `SF_DSCALE` 256; these flags alone do not count as the old files' replacement (a file with only a
  `desktop-scale` line still lets the older `/etc/zdesk/screen` count, D62 6); a user's file with only a
  `desktop-scale` line still gives the user's scale. zdesk reads the word itself (it links no screen file reader).

## 6. screenprefs

- **Rows:** "Desktop scale" (`desktop-scale`; values "auto (2x)", "1x", "1.5x (less sharp)", "2x", "3x", "4x"),
  shown when the desktop is on a card (a driver's or D43's) or the file has the line; "Console text" (`console-cell`;
  "auto (8 x 16, 128 x 48)", "8 x 8, 128 x 96", ...: the text size each gives at the consoles' picture), shown when a
  driver is loaded (beside Card consoles). Console text is a console row (root's); Desktop scale a desktop row (a
  user's or root's, as Desktop font).
- **Live:** the window applies Desktop scale (`DPY_SCALE`), the form applies Console text (`CARD_CON` at the size in
  effect with the new cell, so the consoles' picture's mode does not change); each asks "Keep this mode?" and goes
  back by itself after 10 s (D62's fall-back, the same code), the other face's row counts from that screen's next
  start, as every row.
- **Command line:** `screenprefs [-s] [-y] desktop-scale auto|1|1.5|2|3|4` (applied when the desktop runs on a
  card; a user's `-s` writes their file), `screenprefs [-s] [-y] console-cell auto|8x8|8x16|16x16|16x32` (root,
  applied when the consoles are on a card); `--list` adds `console-cell CELL COLSxROWS [*]` lines (auto's as `auto
  (8x16) 128x48`) when the consoles are on a card, and `desktop-scale VALUE LOGICALWxH [*]` lines when the desktop is
  (auto's size only when auto is in effect: its choice is displayd's), a scale too small for the card left out;
  `console-card WxH CxR` gives CxR at the cell in effect (from `CARD_GEOM`); `-q` ends with `, cell CELL` (when a
  driver is loaded) and `, scale VALUE` (when the row is shown), after D63's `, pi ...` (lines grow at their end).
- **The cell in effect:** the setting from `/etc/screen`, or the cell the consoles have when the setting gives another
  (a session's `-y` or Use), as Desktop depth does.
- `console-card` with a size passes the row's cell choice (0 for auto, never the cell auto last took), so auto is
  counted again for the new size.

## 7. What does not change, and the cost

- **The chipset's desktop and consoles:** no change (no row, `DPY_SCALE` `-ENODEV`, `console-cell` only read on a
  card). D55's screens of their own are the chipset's (on a card they fall back to a window, as now: D65 question 3).
- **The stock A1200 (no card):** the kernel's change is inside the card span (freed at boot without a card); init is
  unchanged; displayd's change is inside its card path (`#ifndef NO_RTG`, the code only, a few hundred bytes of
  text; its row buffer is allocated only while a scale other than 1x is set). Free memory with one login measured
  before and after (section 10).
- **With a card:** a row buffer of the card's width (at most 4 KB; at 2x 1920 bytes) and the pens at the logical
  size (a quarter at 2x: 1920 x 1080 needs 518 KB of pens at 2x instead of 2 MB). The conversion writes the same
  number of card pixels (each from a buffer in fast RAM): the speed of a full redraw is about today's; a whole
  scaled row is expanded once per logical row.
- **The demo floppies:** their displayd is `-DNO_RTG` (no card path): unchanged.

## 8. Numbers claimed, frozen interfaces, updates

- **Claimed** (docs/claims.md): `DPY_SCALE` 23 with `DPYSC_AUTO` 0xFF and `DPYSCF_AUTO` 0x100; `EV_SCREEN`'s `y` (the
  scale, halves); `struct dpyhello`'s `scale` and `DPYHELLO_SCALE` 48; `CARD_GEOM` 10; `struct ucard`'s `cellw`,
  `cellh` and `UCARD_CELL` 68; `CARD_LAYOUT` 2 with `CELL_KEEP` 0x10000 (internal); `SF_CCELL` 128, `SF_DSCALE` 256
  (internal to screenfile.h, listed for one place).
- **Frozen** (docs/frozen-interfaces.md): `DPY_SCALE`; `EV_SCREEN.y`; `struct dpyhello`'s growth; `CARD_GEOM`;
  `struct ucard`'s growth; `/etc/screen`'s and the user file's `console-cell` and `desktop-scale` lines; screenprefs'
  `desktop-scale` and `console-cell` commands, `--list` lines and `-q`'s ends; `console-card WxH CxR`'s CxR now "at
  the cell in effect"; gfxcard's line's cell at its end; libdisplay's `dpy_scale` and `dpy_scaleset`.
- **Updates (D22 amendment 3):** no file moves between packages. The kernel and the card drivers are in the system
  update together (mkzup's base): `CARD_LAYOUT` 2 is met by drivers of the same build. displayd, zdesk and screenprefs
  are updated in the same `zpkg -Syu`; an older displayd with a newer screenprefs answers `DPY_SCALE` with `-EINVAL`
  and the row is hidden; an older displayd ignores `desktop-scale` lines (D62 6: lines it does not know). One restart.

## 9. Tests

- **`tools/rtg-host-test.c`** (the PC): `fb_put` at every scale (2, 3, 4, 6, 8) against a model (each card pixel the
  pen of `floor(2X/q)`, `floor(2Y/q)`), rectangles at odd places, the pointer at the scale (its pixels, its place,
  partly off each edge), nothing written outside the rectangle's card pixels, every card format (8, 16, 24, 32 bits).
- **`tools/card-host-test.c`** (the PC): con.c at every cell (8 x 8, 8 x 16, 16 x 16, 16 x 32) against the pixel
  model (runs of cells with every attribute, fills, moves, jumps, nothing outside the picture), `auto`'s choice for the
  table's sizes, the refusals.
- **`tools/card-test.sh scale`** (FS-UAE, the Picasso II+ with 2 MB): `/etc/screen` with `console-card 1024x768`:
  the consoles at 128 x 48 (auto, 8 x 16) at boot; `console-cell 16x32` live (64 x 24), `8x8` (128 x 96), one left
  unanswered (back after 10 s); the desktop at 1024 x 768 1x, then `desktop-scale 2` live: the program's screen 512 x
  384 (`EV_SCREEN`), a window's pens doubled on the card (`peek`); 1.5x (682 x 512); auto (1x at 1024 x 768); the
  pointer's size on the card; screenshots of the desktop at 1x and 2x and of the console at 8 x 16 and 16 x 32.
  The `card` part's sizes follow the new auto (800 x 600: 100 x 37).
- **`tools/rtg-test.sh pi`** (the pretend Pi): the desktop at the pretend HDMI's size and `desktop-scale 2`: half the
  size for the program, the pens doubled in the picture (`peek`).
- **`tools/screenprefs-test.sh`**: the `rtg` part (D43's pretend card): `--list`'s `desktop-scale` lines, `-s
  desktop-scale 2` written, refused values, a user's `-s` into their file; the `cli` part: on the chipset no
  `desktop-scale`/`console-cell` line and the command refused ("the desktop is on the chipset").
- **The regression list** through `tools/check.sh` (its own pace): screenprefs-test card-test card-host-test rtg-test
  con-test gcon-test dpy-test zdesk-test mouse-test mmu-test mounttest cmds2-test colour-test zup-host-test zpkg-test.
- **Free memory:** the stock A1200 (2 MB chip, FS-UAE, `free` with one login) before and after.

## 10. As built (branch uiscale, 2026-12-06, FS-UAE and the PC)

**What runs.** On FS-UAE's Picasso II+ at 1024 x 768: the consoles in 8 x 16 cells by default (128 x 48), 16 x 32
(64 x 24) and 8 x 8 (128 x 96) live from screenprefs with the keep test, saved and put back by gfxcard at the next
boot; the desktop at 1x, 2x (512 x 384) and 1.5x (682 x 512) live, every card pixel of a window's inside checked, the
pointer four times its pixels at 2x, the strip in pen 0, auto (1x there), a scale too big refused, saved and taken by
displayd at the next start; on zenixboot's pretend card (D43) the same scale; on the pretend Pi the consoles' auto and
the desktop at 2x. The chipset's desktop and consoles: no row, the commands refused, nothing else changed.

**Found while building** (each fixed): a window drawn later covered the block a pixel test looked at (the test looks
at the top window); a test must let the server show what was drawn before reading the card; screenprefs' new process
did not know a cell set by an earlier `-y` (the cell in effect is now read from `CARD_INFO` when it is not what the
setting gives); the face is decided before a command's refusals are; zdesk links no screen file reader (its own word
for `desktop-scale`); FS-UAE's headless output (1280 x 720) crops a 1024 x 768 card picture's top, so the partner's
screenshots of the desktop are the card's picture dumped by `dpytest ppm` and read from the disk image; the file
server takes no card memory as a write buffer (copied through the heap).

**Sizes** (bytes; main at a57566b against this branch, `make`):

| What | Before | After | Note |
|---|---|---|---|
| `kernel.bin` | 237,660 | 238,052 | +392, all but 16 bytes of strings and 2 of bss in the card span (given back at boot without a card) |
| `/lib/card/picasso2.card` | 7,788 | 9,320 | the cells' drawing (-O2), auto, `CELL_KEEP`; kernel memory only with that card |
| `/lib/card/vc4.card` | 11,580 | 13,136 | the same |
| displayd | 90,496 | 93,664 | the scale (fb.c's scaled path +790, the switch, the helpers, `DPY_SCALE`); the demo floppies' `-DNO_RTG` build has only the stubs |
| screenprefs | 63,580 | 69,020 | the two rows, `CARD_GEOM`, the commands, `--list` and `-q` (on the disk; in memory while it runs) |
| gfxcard | 13,608 | 14,096 | the cell (disk only) |
| zdesk | 46,116 | 46,596 | the session's scale |
| init | 14,256 | 14,256 | unchanged |

The mount tests' RAM disk 646 -> 645 KB (Makefile; the floppy had 540 bytes left). **Free memory** with one login on
the stock A1200 (2 MB chip, FS-UAE, `free`): 1,354 KB before, 1,354 KB after (the kernel's growth is in the card span,
given back at boot; the display server's only loads with the desktop).

**Tests** (2026-12-06): `tools/card-test.sh` card (12 checks, the new default sizes), scale (17): passed;
`tools/rtg-host-test.sh` (11,371 checks: every scale and format against a model, the pointer, the strip): passed;
`tools/card-host-test.sh` (843 checks: every cell against the enlarged model, auto, the refusals, `CELL_KEEP`): passed.
`tools/check.sh` (fast mode, two emulators at a time, 2026-12-06): screenprefs-test, card-test, card-host-test,
rtg-test, con-test, gcon-test, dpy-test, zdesk-test, mouse-test, mmu-test, mounttest, cmds2-test, colour-test,
zup-host-test, zpkg-test, rtg-host-test, term-test, usize-test. Three failed and were fixed: screenprefs-test's own new
checks (a window of lines too short for `-q`, a marker the typing's echo ran into); mouse-test's card part, whose
1280 x 960 pretend card auto now shows at 2x (it tests D61's card units: it sets `desktop-scale 1`); rtg-test 16's peek
of the pointer's old place, whose line the typing's echo ran into (the value was right; the check takes the line's last
word now, and fb.c makes the pens' table once a rectangle instead of once a row, faster than before D66). Run again
after the fixes: screenprefs-test rtg, mouse-test d and l, rtg-test 32, 16 and pi, card-test card and scale: passed.

**The code review** (one, on the built branch, 2026-12-06; taken): the screenshot checks only looked for the files
(now also the pointer's pixel count at 1x and 2x and the strip's pen); a picture put back after a driver's refusal was
left blank (now drawn again with the strip); the step down to a smaller scale went through 5 (now a table of the
scales). Left: `CELL_KEEP` trusts that a driver keeps the consoles' picture where it was while the desktop is shown
(true of both drivers: fixed places); screenprefs asks `CARD_GEOM` at each redraw of its rows (a few system calls).
Not tested: the pointer's latency counters at 2x (mouse-test runs its card at 1x); zdesk putting a user's scale back
at Log out (zdesk-test runs on the chipset); an open screenprefs window does not follow a scale another program changed.

## 11. Questions for the partner (each with what is done meanwhile)

1. **The default:** `auto` is the default for both, so a card's consoles change at the next boot (800 x 600: 100 x 37
   instead of 100 x 75; 1024 x 768: 128 x 48 instead of 128 x 96) and a 1920 x 1080 desktop on the Pi becomes 2x.
   Built so; `console-cell 8x8` and `desktop-scale 1` give back D65's sizes.
2. **1024 x 768's desktop** stays 1x under auto (2x would be 512 x 384, narrower than the chipset's hires); 1.5x
   (682 x 512) is the size between, a little less sharp. Built: auto 1x, 1.5x and 2x one click away.

## 12. Later (not built)

- Drawing at the card's resolution where it pays: TrueType text at the scale (sharp curves, fractional scales
  without uneven strokes), pictures (`show`) at the card's pixels; programs told through `dpy_scale` already.
- A real 16-line console font (and 32 lines), e.g. from the shown font's own larger sizes, with the Unicode
  stand-ins; a console font per mode on the chipset's super-hires (D62 12's 160-column console).
- The HVS's scaler on the Pi as an option (section 3.4), the card's hardware cursor for the pointer.
- A scale per program (Wayland's per-surface buffer scale): not needed while programs draw in logical pixels.

## 13. The reviews

**The first (independent, on revision 1, 2026-12-06; taken):** the note said put_row could not take the pointer's
values (its tables now have 32 entries, 16-18 the pointer's colours; the host test checks every format); `struct
fbcard`'s logical and card sizes named site by site (the picture asked for, its put-back, "already this size",
`DPY_CARD`, the logs use the card's); a live size change with a scale (auto again, or the next smaller scale that fits);
`EV_SCREEN`'s `y` set by every sender and read only above 0; the strip's width (up to q/2 - 1) and every path that
makes a picture paints it (`fb_strip` in `set_palette`); the bands 32 card lines; the console's rule in one place
(`CARD_GEOM`, not a copy in screenprefs); the hello grows instead of a request at every client's start; `CARD_INFO`'s
cell by size; no new driver operation (the cell in and out); a cell change keeps the picture (`CELL_KEEP`); zdesk
keeps auto's flag at Log out; a login with a scale of its own draws twice (said). Left: the HVS's scaler on the Pi
(whether it can be set to nearest neighbour is unverified: section 12).

**The second (independent, on revision 1, 2026-12-06; taken):** `CARD_GEOM` so screenprefs shows what a cell or auto
gives without applying it; auto judged on the glass (8 x 8 where the output enlarges the picture: the Pi), the
pictures' limits unchanged and said; the glyph path with constant masks instead of a second colour table; `int *cell`
in and out instead of a new operation (a null driver's table has nothing to call); the remote control's `screen`
height from the picture's lines; `-q`'s ends after D63's `, pi`, gfxcard's line's cell at its end; the second
`user_ok_wr` for 68 bytes and the half-zero cell refused; `console-card` passes the row's cell choice; a cell change at
the same size skips the mode set; the tests: the host test's model enlarged independently, the pretend Pi's and the
card part's new default sizes, the man pages' examples.
