# D125: Zenith on the chipset - how it should draw, measured against Workbench 3.1 on a stock A1200

Revision 1, 2026-12-22, branch `d125-chipset-study`. A study, measurements and a design; **nothing of the edition is
built**. The partner approved the study on 2026-12-22 (docs/decisions.md); building waits for the partner's yes to
section 7's recommendation and section 10's questions. Facts are marked *read* (from this branch's code, a manual or
AROS's source), *measured* (run here, in FS-UAE: an emulator's figures, cycle-exact but not a real A1200) or
*proposed* (this note's design).

## 1. In plain words

- **The yardstick (the partner, 2026-12-22):** Workbench 3.x on a stock A1200 (no accelerator, no card) feels
  responsive for everyday work - menus, windows, typing, dragging - though not for drawing many icons; they use 8,
  at most 16 colours on the chipset. A Zenith for the chipset must feel at least as quick there.
- **What runs today (*read*):** Zenith does not run on the chipset at all. The session refuses ("needs a graphics
  card at 15 bits or more", display/zenith/zenith.c) because `DPY_CAPS` gives no `DPYCAP_RGB` on a chip screen. The
  stock A1200 runs the classic desktop, zdesk, on the base display server, which already draws straight into the
  bitplanes with the blitter. Zenith's programs (libzt) also run under zdesk on the chipset, with the kit's fallback:
  plain fills and the desktop's font in the nearest of 16 pens. The only chunky-to-planar conversion (c2p) in Zenix
  is D114's, for `DPY_PIXELS` pictures (the browser, the player): 0.87 s for a 320 x 256 frame on a 14 MHz 68020
  (*measured* in D114, emulator).
- **What we measured (section 5):** Workbench 3.1, zdesk and Zenith's programs under zdesk, the same everyday actions,
  on the same emulated stock A1200, with one black-box method on both systems.
- **What we found (an emulator's figures):** zdesk's planar drawing already matches or beats Workbench 3.1 for
  closing windows and dragging, and is a frame or two behind for opening one; it is clearly behind for menus (5-6
  frames against 2-3) and a key's echo in a terminal (3 frames against 1, waiting rather than drawing, a problem of
  today's terminals). 8 colours instead of 16 save 10-20 % of the work on both systems.
- **Fixed since (section 11, 2026-12-23):** the echo (1 frame with fast RAM), the menus (2 frames to open and to close
  once drawn), the idle desktop's once-a-second job, and focus changes; the raise did raise (the study's click was
  lost by the method).
- **The recommendation (section 7):** the chipset edition is **not** a deep RGB picture converted to planes. It is the
  base server's planar drawing (blitter fills and copies, the CPU's text a byte a plane, kept copies for smart
  refresh, the sprite pointer, AGA's dual-playfield drag) **with Zenith's protocol answered in pens**: themes carry an
  8- or 16-pen variant (WB 1.3 and WB 3.x are that natively), their frame and widget pictures become small planar
  images with a 1-bit mask, the kit draws through the same calls in pens. One server (displayd-zenith's chip path),
  one kit (libzt), one session (zenith): no second toolkit. The base displayd and zdesk do not change.

## 2. What exists (*read*)

| What | Where | For a chipset Zenith |
|---|---|---|
| Planar drawing: blitter fills, inverts and copies; the CPU's text a byte a plane; damage painted back to front, each pixel once | display/server/draw.c, win.c (D38) | the drawing engine as it is |
| Smart refresh: a partly covered window keeps a copy of its inside in chip RAM (256 KB budget), raise/move/uncover are copies; past the budget, simple refresh | win.c `keep` (D38) | as it is (Workbench's smart refresh, in our own form: only while covered) |
| The pointer is sprite 0, moved in the vertical blank (at most a frame of lag) | kernel, D61 | as it is |
| AGA drag: the window lifted into playfield 2 and moved by the Copper (0.46 ms of CPU a move); outline (XOR) on OCS/ECS and for resizes | displayd (D38 "Dragging with the chips"), knowledge base amiga/zenix-desktop-design.md | as it is |
| Screens of their own with their Copper lists (D55); the desktop's Copper list | screen.c | the panel could be a Copper split later (section 7.6) |
| `DPYCAP_SHARED` requests (shared images by name, `O_NINE`, `DPY_WM_STYLE2`, `DPY_POINTER2`, drag and drop, the clipboard, `EV_ENTER`) | displayd.c `#ifdef ZENITH` | answered today only on a deep screen (`DPY_WM_STYLE2` refuses a chip screen) |
| libzt's classic path: `zt_rgb` 0 gives fills and text in the nearest pen (`pen_of`: a search of 16 pens a call), no pictures | display/zt/zt.c | the start of the pen mode; the search becomes a cached table |
| A theme's `classic` line (16 colours) and `pal8` ramps | display/zt/themes/*/theme | the pen palette of the chipset variant |
| D114's c2p: the CPU packs 4 pens a word by a table, two blitter passes make the planes | win.c `win_pixels_planar`, draw.c `blit_c2p4` | for pictures only, as today |
| Sizes (68k, this branch's build) | build/ | displayd 112,528 B, displayd-zenith 184,888 B, zdesk 55,028 B, zenith 70,604 B, libzt 119,788 B, term 43,404 B, zenith-term 59,132 B, files 45,636 B, zenith-files 58,452 B |

## 3. How Workbench keeps itself quick (a study in our own words)

Sources: the ROM Kernel Reference Manual: Libraries 3rd ed. (RKM-L) and its Includes and Autodocs, the Devices
volume (RKM-D), the Hardware Reference Manual 3rd ed. (AHRM), our verified notes in the knowledge base
(amiga/graphics-and-performance.md, amiga/intuition-menus.md, demoscene/dma-and-chip-bus.md,
demoscene/copper-and-blitter-techniques.md) and AROS's source (rom/hyperlayers, rom/intuition, rom/graphics,
arch/m68k-amiga/hidd/amigavideo; APL, read, nothing copied), and the knowledge base's clean AmigaOS 3.1 study notes
(aos31-study/: ideas and facts in our own words, the clean-room rule of CLAUDE.md). AROS is a re-implementation: it
shows a clean way, not necessarily the original's. No AmigaOS source was opened for this study. Where a point is
our inference it says so.

1. **Draw once, on the screen.** Every window draws straight into the screen's bitplanes through its layer; there is
   no per-window buffer that is composited. Layers cut each drawing call into the window's visible rectangles
   (ClipRects) and the blitter does one blit per rectangle per plane (RKM-L layers chapter; AROS
   rom/graphics/gfxfuncsupport.c). So the cost of a call is *planes x visible rectangles* blits: the master metric is
   the number of blits, not bytes (knowledge base graphics-and-performance.md, *verified* on the A1200).
2. **Keep only what is hidden (smart refresh).** A smart-refresh window's covered parts are kept off-screen in chip
   RAM; uncovering, raising and moving are blits of those pieces, never a redraw by the program. A simple-refresh
   window keeps nothing and the program redraws its damage between BeginRefresh and EndRefresh (RKM-L "Window
   Refresh", p.93-98; layers p.703-706).
3. **Menus are short, modal and pre-drawn.** "Menus are not layered so they lock the screen while they are
   displayed" (RKM-L p.170): while a menu is up, all other drawing on that screen waits. The menu panel is drawn
   into a private bitmap first; the screen area is copied out and the panel copied in with two straight copies, word
   aligned so the blitter never shifts; without memory for the buffer it falls back to an XOR swap (AmigaOS 3.1
   study, aos31-study/intuition-and-console.md; the layers autodoc's cheap method, RKM-L p.712). Closing a menu is
   one copy back, never a redraw of the windows under it.
4. **Drag an outline, move once.** The window follows the pointer as a rubber band drawn in complement mode, edge
   by edge so each edge flickers for the shortest time and corners are not drawn twice (aos31-study/
   intuition-and-console.md); the layers are locked meanwhile, and the layer is moved once at the release (AROS
   rom/intuition/windowclasses.c does the same). A smart-refresh window raised to the front swaps its saved pixels
   with the screen by three XOR blits, no temporary buffer (aos31-study/graphics-and-layers.md).
5. **The pointer costs nothing.** It is a hardware sprite whose position words are written in the vertical blank:
   never redrawn, never saved under (RKM-L p.272; AUTO MoveSprite; AROS amigavideo_chipset.c). Screen dragging and
   depth changes rebuild the Copper lists, not pixels (RKM-L p.66-74).
6. **Text is cheap per key.** The console prints a typed character as one Text() call (glyphs from the font's
   packed strike, a template blit) and moves its cursor with one complement fill; a line feed at the bottom is one
   ScrollRaster. It masks the planes to the pens it uses (our *verified* notes on console.device 46.1), and does not
   scroll blank lines.
7. **Why many icons are slow.** An icon's data is tiny, but each one is several blits (planes x visible rectangles,
   a label's text, a background fill), and a drawer's refresh redraws every icon in the damage. Blit setup on a
   14 MHz 68020 from chip RAM is the cost, so many small blits are slow where one large one would not be.
8. **Fewer planes is faster everywhere.** Hires 4 planes takes all the even DMA slots in the display window; 3 planes
   leaves the CPU and blitter about twice the free slots and makes every blit a quarter cheaper (AHRM p.193 and the
   DMA slot map; demoscene/dma-and-chip-bus.md). This is why 8 colours feel quicker than 16 on a stock A1200, and
   section 5 shows it.

What a new design can do better (our proposals, grounded in the above): merge damage into few rectangles before
blitting (rectangles a word apart cost less as one blit than as two); keep a window's copy only while it is covered
(Zenix already does); never lock all clients for a menu - the server can hold their drawing until the menu closes;
default to 3 planes on a chip-RAM-only machine. Interleaved bitmaps cut blit setup by the plane count:
graphics.library does one tall one-plane blit for a copy between two interleaved bitmaps of the same depth
(aos31-study/graphics-and-layers.md); for Zenix they change the screen's layout and the console's sharing of it, so
they are a later, measured step.

## 4. How it was measured (*measured*, FS-UAE, an emulator's figures)

- **The machines:** FS-UAE's A1200 model, accuracy 1 (a cycle-exact 68EC020 at 14 MHz, AGA), Kickstart 3.1
  (40.068); 2 MB of chip RAM and no fast RAM, or 2 MB + 4 MB of fast RAM. PAL hires 640 x 256 at 8 colours (3 planes)
  and at 16 (4 planes). AmigaOS 3.1: a copy of the clean test machine `a1200-31` (Workbench 3.1, nothing added but
  the screen mode, a drawer of 20 tool icons and the timing tool). Zenix: this branch's `make all`, booted as the
  tests boot it (`fsuae/a1200-020-fast.fs-uae` with the memory set), `desktop-depth` 3 or 4, zdesk with its default
  theme (flat), at stock speed (no warp).
- **One method on both systems (a black box):** a process at the lowest priority reads the E-clock in a loop; every
  stretch in which it could not run (someone else used the CPU), and every stretch in which the blitter was busy
  (DMACONR's BBUSY), is recorded. An action is injected the way a user's would come (input.device events on AmigaOS,
  `CON_INPUT` mouse and key records on Zenix; window opening by the program's own call). Time is cut into 20 ms
  frames from the action; a frame belongs to the action while its busy time is above the background's usual frame
  by more than the background's own spread (its 95th percentile). **Response** = from the action to the end of its
  last busy frame (a frame that shows the result has been drawn); **work** = the busy time above the background's in
  the whole wait after the action (CPU and blitter, all processes). Medians of 7-12 repetitions (56 for drag steps).
  The tools (wbtime for AmigaOS, ztime for Zenix) are scratch programs, not part of Zenix.
- **Its limits:** the background takes about 3.5 ms a frame on Zenix with fast RAM (the vertical blank and the 100
  Hz tick, about 1.2-1.7 ms and 0.2 ms each time, and the desktop's own small jobs; a 10 ms system job once a second
  is left out by its phase) and about 1 ms on AmigaOS (the vertical blank, and a 1.6 ms stretch every 120 ms that is
  there without the remote-control daemon too). A frame counts as the action's when it is about 1 ms busier than
  usual, so an action that adds less than that to every frame shows as response "under a frame" and its work is
  the less exact the smaller it is. Disk times are an emulated disk's (a host directory on AmigaOS, an emulated IDE
  image on Zenix): the drawer opening is about icons and drawing,
  not the disk. The actions differ in detail where the desktops differ (zdesk has no depth gadget: a click raises;
  zdesk's menu opens when the right button is pressed on the bar's first title, Workbench's on its first menu
  title). Nothing here was measured on a real A1200.

## 5. The measurements

Response in PAL frames (20 ms) / work in ms (CPU and blitter, all processes, above the background); medians. **WB**
= Workbench 3.1, **zdesk** = Zenix's classic desktop on the base displayd, **kit** = the same with the Zenith package
installed (displayd-zenith on the chip screen and Zenith's programs, which fall back to pens there). "chip" = 2 MB of
chip RAM only, "+4" = with 4 MB of fast RAM (Zenix's floor). An emulator's figures (section 4).

| Action | WB 8c chip | WB 16c chip | WB 8c +4 | WB 16c +4 | zdesk 8c chip | zdesk 8c +4 | zdesk 16c +4 | kit 16c +4 |
|---|---|---|---|---|---|---|---|---|
| Menu opens (right button on the first title) | 3.0 / 41 | 3.0 / 48 | 2.0 / 33 | 3.0 / 53 | 9.0 / 63 | 5.0 / 88 | 5.9 / 101 | 6.0 / 97 |
| Menu closes | 2.0 / 32 | 2.0 / 34 | 1.0 / 22 | 1.0 / 39 | 1.0 / 0 | 0.9 / 22 | 1.0 / 29 | 0.9 / 3 |
| Window opens (360 x 140, a title, gadgets) | 7.0 / 151 | 8.0 / 166 | 6.0 / 118 | 7.0 / 138 | 11.0 / 90 | 7.0 / 106 | 8.0 / 125 | 8.9 / 145 |
| Window closes (what was under it drawn again) | 8.0 / 176 | 13.0 / 188 | 6.0 / 126 | 8.0 / 141 | 6.0 / 43 | 4.0 / 54 | 3.9 / 70 | 5.0 / 76 |
| Drag: press on the title | 1.0 / 20 | 1.0 / 23 | 1.0 / 19 | 1.0 / 17 | 5.0 / 40 | 3.9 / 48 | 12.9 / 217 | 14.9 / 227 |
| Drag: each 8 x 4 pixel step | 1.0 / 12 | 1.0 / 13 | 1.0 / 9 | 1.0 / 10 | 1.0 / 3 | 1.0 / 5 | 0.9 / 6 | 0.9 / 1 |
| Drag: let go (the window moved) | 11.0 / 200 | 13.0 / 225 | 8.0 / 150 | 9.0 / 175 | 8.0 / 61 | 5.0 / 83 | 4.9 / 90 | 5.0 / 73 |
| Depth gadget (WB) | 2.0 / 48 | 2.0 / 48 | 1.0 / 33 | 1.0 / 32 | - | - | - | - |
| Another window made active by a click | 6.0 / 84 | 5.0 / 105 | 3.0 / 58 | 4.0 / 64 | <1 / 0 | <1 / 5 | <1 / 1 | <1 / 7 |
| A key's echo in a terminal (Shell; term) | 0.9 / 7 | 1.0 / 12 | 1.0 / 8 | 1.0 / 8 | 3.0 / 7 | 2.9 / 14 | 2.9 / 14 | 2.9 / 10 |
| Backspace's echo | 0.9 / 9 | 1.0 / 13 | 1.0 / 8 | 1.0 / 8 | 3.0 / 8 | 2.9 / 13 | 2.9 / 14 | 2.9 / 8 |
| A drawer of 20 icons opens (WB, double click) | 52 / 1056 | 51 / 972 | 35 / 752 | 37 / 776 | | | | |
| The disk's window, 10 icons (WB, first open) | 33 / 751 | 36 / 767 | 24 / 540 | 26 / 558 | | | | |
| A folder of 20 files: `files` starts (a list) | | | | | (n/a) | 75 / 1256 | 85 / 1378 | 79 / 1353 |
| ... `zenith-files` starts (the kit's list view) | | | | | | | | 96 / 1643 |
| `term` starts (a terminal window with a shell) | | | | | (n/a) | 29 / 432 | 32 / 503 | 32 / 616 |
| ... `zenith-term` starts | | | | | | | | 71 / 1255 |

Notes on the table:
- zdesk drags differently by depth: at 16 colours on AGA the press lifts the window into playfield 2 (the press
  costs 13-15 frames, then every step is the Copper's alone); at 8 colours it drags an outline, as Workbench does.
- zdesk has no depth gadget: its raise is a click on a covered window. That run drew nothing in the server's counts
  (no blit), so the click may not have raised the window: not in the table, to be measured again.
- A click that only changes the active window draws nothing on zdesk (its frames do not change colour between
  active and inactive in the flat theme); Workbench redraws both windows' frames.
- Programs starting on Zenix (`files`, `term`, ...) include loading the program from the emulated disk; Workbench's
  drawer opening includes reading 20 icon files from the host's disk. Not the same work: shown for scale only. On
  the chip-only Zenix the program starts came in pieces with long disk waits between them, which the method cannot
  join (n/a).
- **Zenix's idle desktop is not idle enough:** about 8 % of the CPU with fast RAM (150 ms in 2 s, the spinner
  without the blitter bit), and the blitter bit set for about as long again; Workbench 3.1 idles at about 4 %. Where
  it goes (the vertical blank's 1.2-1.7 ms, the once-a-second 10 ms job, the bar's clock) is to be looked at; it is
  taken from every program on a stock A1200.
- Responses where no frame was about 1 ms busier than usual show as "under a frame" or as the first frame (section 4);
  the response is counted to the end of the last busy frame's last stretch, so a quick action reads about 1 frame.

**What the table says:**
1. **zdesk's planar drawing is in Workbench's class or better** where pixels are moved: closing a window, letting go
   of a drag and each drag step cost zdesk half or less of Workbench's work, and every one of them is shown within
   Workbench's time or sooner. Opening a window is a frame or two slower on zdesk (7-8 frames against 6-7 with fast
   RAM; 11 against 7 on chip RAM alone).
2. **Menus are zdesk's weak spot:** 5-6 frames to show a menu of eight items against Workbench's 2-3 (9 against 3 on
   chip RAM alone). Workbench draws the panel off-screen and copies it in (section 3); zdesk opens a window and
   draws 83 glyphs with the CPU.
3. **A key's echo takes 3 frames on Zenix against 1 on Workbench**, with about the same work: the time is waiting,
   not drawing. `term` holds what changed for up to `PRESENT` (4) ticks and sleeps a tick when output comes in
   pieces (display/term/term.c), and the shell's line editor writes the echo in more than one piece. This is a
   problem found by the study, in today's desktop, not only the chipset's (to be fixed next, by the main session's
   choice).
4. **8 colours instead of 16 cut zdesk's work by 10-20 %** (menu 88 against 101 ms, window 106 against 125) and
   Workbench's by about the same (menu 33 against 53, window 118 against 138, with fast RAM).
5. **Fast RAM matters to both.** Without it Workbench's window and drag times grow by 20-40 %, zdesk's responses by
   more (menu 9 frames, window 11): Zenix's processes then run from chip RAM too.
6. **Zenith's own programs on the chipset today** (the kit's fallback in pens, on displayd-zenith's chip screen) draw
   about as zdesk does; a window of the kit opens in 1.3-1.6 s from its start (zenith-files), mostly the program's
   start, which is a separate question from drawing.
7. **The deep picture and c2p (option A) is out of reach:** one 360 x 140 window's redraw converted would cost about
   0.4 s (D114's 0.87 s for 320 x 256), against Workbench's 6-7 frames for a whole window opening.

## 6. Options

| Option | What | For | Against |
|---|---|---|---|
| **A. Deep picture + c2p** | Zenith as on a card: every change drawn into a 32-bit picture in fast RAM, the damage converted to 3-4 planes (D114's c2p) | the whole look, unchanged; no theme variants | a 640 x 256 deep picture is 640 KB of fast RAM; the conversion alone is about 0.9 s for 320 x 256 (D114, emulated 68020), so a 360 x 140 window's redraw would take about half a second before anything shows; a stock 2 MB machine has no fast RAM for it at all. Far from Workbench's 3-8 frames (section 5) |
| **B. Pens on the planar screen** (recommended) | the base server's planar drawing, and Zenith's protocol (shared images, frames from pictures, gadgets, the pointer) answered in pens: themes carry an 8- or 16-pen variant, pictures are planar with a 1-bit mask | the speed of zdesk (section 5), one kit and one session for both kinds of machine, the WB themes exact | each theme needs a pen variant (made by the same scripts); no smooth text, no alpha, no shadows on the chipset |
| **C. zdesk overhauled, no Zenith on the chipset** | keep two desktops: zdesk with its own classic programs, Zenith only on cards | nothing new to build in the server | two kits and two sets of programs forever: Zenith's programs look and behave differently on the chipset; against the partner's "one system" and the 2026-12-14 decision (zdesk stays until Zenith works on the chipset) |
| D. B with interleaved bitmaps | B, plus the screen and the kept copies interleaved so a fill or copy is one blit for all planes (as graphics.library does for interleaved bitmaps: aos31-study/graphics-and-layers.md) | blit setups cut by the plane count | the screen's layout changes for the console's hand-over, the AGA drag and D55's screens; a later, measured step inside B, not a start |

C stays the fallback the partner named on 2026-12-14 (if Zenith turns out too big for the chipset, zdesk gets an
overhaul instead).

## 7. The recommendation: Zenith drawn in pens on the planar screen (*proposed*)

### 7.1 One server, its chip path

- displayd-zenith (the package's server; the base displayd stays byte for byte) gets a third kind of screen beside
  the deep and the chunky one: the **planar screen it already has**, now answering Zenith's requests. `DPY_CAPS` on a
  chip screen gives `DPYCAP_SHARED` (and `DPYCAP_PIXELS` as today) and a new flag, proposed `DPYCAP_PENS` 256 ("shared
  images, frames and gadgets are planar, in the screen's pens"), never `DPYCAP_RGB` or `DPYCAP_ALPHA`. The number is
  claimed and frozen in its own commit first (docs/claims.md, frozen-interfaces.md), as D70 did.
- **Images:** `DPY_IMAGE` already takes planar images (depth 1-4); a theme's pictures become planar images with a
  mask plane, kept in **chip RAM** (the blitter reads them) and named for every client by `DPY_IMAGE_NAME` as on a
  card. Drawn with the masked copy (A mask, B image, C screen, D screen) only where the mask has holes; an opaque
  picture is a plain copy.
- **Frames from pictures (`DPY_WM_STYLE2`) and `O_NINE`:** allowed on the chip screen; the nine parts are drawn as
  blits (the corners once, the edges' middle repeated by copies of growing width, not a blit a pixel). The title
  text in the theme's pens. Gadgets with their normal, hover and pressed images as today.
- **Pointer:** sprite 0 as today; `DPY_POINTER2` on a chip screen takes a 4-colour (2-plane) picture of 16 pixels
  across from the theme (the WB themes' pointers are drawn that way); other themes keep the classic pointer.
- **Damage and smart refresh:** as today (each change painted back to front, each pixel once; covered windows keep
  copies in chip RAM within the budget). Proposed small gains from section 3: damage rectangles merged to whole words
  before blitting; the per-window copy budget said in the settings for chip-only machines.
- **Drag:** outline (XOR, edge by edge) or AGA's dual-playfield drag, as zdesk does now, chosen by the theme's
  `drag` and the CPU (D70's rule: whole windows only on fast CPUs).
- **Text:** bitmap fonts only, drawn by the CPU a byte a plane (the server's planar text path): the theme's Amiga
  bitmap face or the Classic 8 x 8 (D122); a TrueType face gives its 1-bit cache (D51's `ttf2font` without `-a`).
  `O_RTEXT`/`O_RFILL` are not sent (no `DPYCAP_RGB`): the kit sends `O_TEXT`/`O_FILL` in pens.

### 7.2 One kit: libzt's pen mode

- libzt today chooses between RGB (`zt_rgb`) and the classic fallback. A third mode, **pens**, when the server says
  `DPYCAP_SHARED | DPYCAP_PENS`: the theme's chip variant is published (planar parts, the pen palette), every widget
  draws its pictures by name as on a card, colours go through a 4 KB colour-to-pen table made once per theme (the
  fallback's search of 16 pens per call goes), text in pens with the theme's bitmap face.
- No program changes: the programs already draw through the kit, and their layout already works at 640 x 256 with
  tall pixels (D70 25.4, 26.6). Programs that draw pictures (the viewer, the player, the browser) keep `DPY_PIXELS`,
  D114's blitter c2p, for the picture only.

### 7.3 One session

- zenith starts on a server with `DPYCAP_PENS` (today it refuses anything without `DPYCAP_RGB`), sets the screen's
  palette from the theme's pens (`DPY_PALETTE`, 8 or 16 colours: `desktop-depth` 3 or 4), and runs as on a card:
  the panel, menus (the right button held, the Amiga way), the launcher, workspaces, iconify.
- **Off on the chipset:** soft shadows, rounded and see-through corners, alpha, smooth text, hover fades, picture
  wallpapers. A theme's wallpaper becomes its backdrop pen, or a Copper gradient (one colour change per line on
  pen 0, free of CPU and blitter time: proposed as a later step, it needs the desktop's Copper list to grow), or a
  small planar pattern tiled by the blitter.

### 7.4 Themes in 8 and 16 pens

- **WB 1.3** (4 colours) and **WB 3.x** (8 colours) are pen themes already: their pictures are drawn in their own
  colours with hard edges (tools/mkwbthemes.py), so their chip variant is the same pictures stored planar.
- **WB 4.x, Heritage, Daylight, Undercity:** a chip variant re-rendered by the theme scripts with every layer's
  colour snapped to the theme's `classic` 16 pens (or 8), masks made 1-bit, gradients turned into flat fills or a
  two-pen dither (D70 24.8b already planned this). Heritage's flat style fits best; Daylight and Undercity lose
  their soft art.
- **Tall pixels:** hires 640 x 256 pixels are twice as tall as wide; icons and gadgets get a half-height size
  (`icons/32x16/`, D70 24.8b), the kit's metrics a y scale.
- Stored beside the theme's pictures as one packed file (`pack.chip`, like `pack.1x`), made at build time, so the
  session's start decodes no PNG on a 14 MHz 68020.

### 7.5 What it gains (from section 5)

From section 5, a chipset Zenith built on the planar path starts where zdesk is: at or under Workbench 3.1 for
window closing, dragging and letting go; one to two frames behind for opening a window. Its frames and widgets are
pictures (nine-part frames, gadget images) rather than zdesk's fills, so a window's first drawing will have more
blits than zdesk's (the measured counts: zdesk 137 blits for a window, the kit's fallback 137-1045 for a program's
first window): the budget is to stay within Workbench's 6-8 frames for a window and its frame, which leaves about
20-40 ms of work for the pictures. What the edition must add to meet the yardstick everywhere:
- **Menus in 2-3 frames:** draw the menu panel off-screen into a chip-RAM bitmap once per menu and show it with one
  copy (Workbench's way), instead of a window drawn glyph by glyph; reuse the drawn panel while the menu strip is
  unchanged.
- **A key's echo in 1 frame:** the terminals show a key's echo at once (this applies to `term` and `zenith-term`
  today, on every machine).
- **8 colours by default without fast RAM.**

### 7.6 Later, measured steps (not part of the first build)

Interleaved screen and copies (option D); the panel as a Copper split with its own palette (as a screen's title
bar); a Copper gradient backdrop; menus drawn off-screen and swapped in (Workbench's way: aos31-study/
intuition-and-console.md) if section 5's menu figures on the real A1200 ask for it.

## 8. What it costs in size and memory (*proposed*, estimates to be measured as built)

- **displayd-zenith:** planar shared images, `O_NINE` and frames by blits, the pen pointer, `DPYCAP_PENS`: about
  4-6 KB of code (the planar copy, mask and fill paths exist). The base displayd: 0 bytes.
- **libzt:** the pen mode (the colour-to-pen table, the planar parts' publishing): about 2-3 KB; the table 4 KB of
  memory per program while the theme is in pens (could be shared through the server later).
- **zenith:** a few hundred bytes (the start check, the palette).
- **Themes:** a chip variant of 60 parts and 40 icons at 16 pens, half height, with masks: roughly 20-40 KB per
  theme on disk, in chip RAM only for what is shown (about 15-25 KB).
- **Memory on a stock A1200:** no deep picture (a 640 x 256 deep picture would be 640 KB); the planar screen is 80
  KB at 4 planes (60 KB at 3), as zdesk's. The session, the kit and a program or two: zenith 70 KB + libzt 120 KB
  shared + each program's own. On 2 MB of chip RAM alone this is tight (best effort, as the rule says); with 4 MB of
  fast RAM it fits.

## 9. Steps (my own hours)

| Step | What | Hours |
|---|---|---|
| 1 | Claims and frozen items: `DPYCAP_PENS`, the planar shared images, `DPY_WM_STYLE2` and `DPY_POINTER2` on a chip screen; a review against frozen-interfaces.md | 2 |
| 2 | displayd-zenith's chip path: planar named images in chip RAM, masked blits, `O_NINE` by blits, frames and gadgets, the pen pointer; host tests of the planar nine-part drawing against a model | 10 |
| 3 | libzt's pen mode: the colour table, the chip variant's parts, text in pens with bitmap faces; zt-test on a chip screen against tools/ztmodel.py (a pen model) | 8 |
| 4 | Themes: chip variants from mkthemes.py, mkicons.py, mkwbthemes.py (WB 1.3 and WB 3.x first, then WB 4.x and Heritage, Daylight and Undercity flat), `pack.chip`, half-height icons | 8 |
| 5 | The session on the chipset: the start check, the palette, backdrop pen, drag mode; zsession-test on the chip screen | 6 |
| 6 | This note's measurements again (ztime, wbtime) on the edition, at 8 and 16 colours, chip-only and with 4 MB fast; a table for the partner, then the partner's A1200 | 4 |
| | Total | about 38 |

The 2026-12-14 estimate for the chipset edition was about 50 hours; this design reuses more of the server than that
estimate assumed. OCS/ECS (4-16 colours, no dual playfield) come with the same code; the AGA-only parts (the
dual-playfield drag, 64-bit fetch) are already chosen by the chips.

## 10. Questions for the partner

1. **Colours:** 8 colours (3 planes) as the default on a stock A1200 and 16 with fast RAM, as the measurements
   suggest (section 5: 16 colours cost every drawing action about a fifth more)? Or 16 everywhere?
2. **Which themes on the chipset:** WB 1.3 and WB 3.x first (exact), then WB 4.x and Heritage flat; Daylight and
   Undercity also in flat variants, or left to cards?
3. **The backdrop:** a plain pen, a small pattern, or a Copper gradient (a later step)?
4. **zdesk:** per the 2026-12-14 decision it stays until this edition covers what it does; the edition would then be
   the chipset's default session and zdesk an option for a while. Agreed?
5. **Build it:** the steps of section 9 in that order, after the work in hand, as one helper at a time?

Meanwhile nothing is built; the study's tools stay scratch programs outside the repository.

## 11. The four findings fixed (2026-12-23, branch fix-echo-menus; *measured*, FS-UAE, an emulator's figures)

Section 5's four findings were fixed at once (the partner's rule: fixed when found). What was behind them (*read*
and *measured* with ztime's traces of each process's and the server's time):
1. **A key's echo** waited for term's jump-scroll timer: an empty showing restarted it, so the echo that came right
   after the key's own pass waited PRESENT ticks. The shell writes the echo in one piece (section 5 said pieces:
   wrong). Now the first small output after a key is shown at once (term, zenith-term); the timer stays as it was
   (with only real showings restarting it, zenith-term's smooth text through cat was three times slower and term
   among several streaming terminals did not finish in zterm-test's time). The text console already draws at the end
   of each write.
2. **A menu's opening** was a `stat` of zdesk's Amiga-menu file (9 ms), a new window (14 ms), the server's drawing
   (21 ms: 0.6 ms a fill, 1.8 ms a text run) and the close the desktop drawn again by its program. Now Workbench's way:
   a closed menu is hidden, so its pixels stay in the server's kept copy and the next opening is one copy; the server
   saves what a menu covers and copies it back at the close (dropped if anything below it changes there); the file is
   looked at every 5 s at most. Every window change also copied all 32 windows' regions as whole structs (3 ms): now
   their pieces in use.
3. **Idle:** the once-a-second job was displayd's check that its clients live: 64 `sys_procinfo` calls (10 ms; 26 ms
   on chip RAM alone): now one call a client. zdesk slept half a second at a time for a clock that changes once a
   minute: now until a bar block is due.
4. **The raise did raise:** ztime's click was a press and a release in one input record pair, read at one vertical
   blank, so the click was lost (a method fault, not zdesk's). With the button held, a raise and a focus change were
   slow because zdesk's bar was drawn whole and both frames painted whole: now the bar sends only what changed, a new
   focus repaints the title bars only, and the focus comes before the raise (the title is not painted twice).

Also found about the method: zdesk keeps a menu open when the button is let go on its title, so section 5's "menu
closes" timed nothing (the figures below move the pointer off the title first); and ztime's own process, waking every tick, was
about a tenth of the "background" (the idle figures below poll twice a second).

Response in frames / work in ms (medians, 8 colours; WB from section 5; zdesk before = main at a7e2190d, after = this
branch, the same ztime):

| Action | WB chip | WB +4 | zdesk chip before | after | zdesk +4 before | after |
|---|---|---|---|---|---|---|
| A key's echo in term | 0.9 / 7 | 1.0 / 8 | 2.9 / 12 | 1.9 / 12 | 2.9 / 12 | 0.9 / 11 |
| Backspace's echo | 0.9 / 9 | 1.0 / 8 | 2.9 / 13 | 1.9 / 12 | 2.9 / 13 | 0.9 / 12 |
| A key's echo in zenith-term (kit) | | | | | 2.9 / 12 | 0.9 / 11 |
| Menu opens (drawn before) | 3.0 / 41 | 2.0 / 33 | 5.9 / 46 | 2.9 / 22 | 3.9 / 47 | 1.9 / 22 |
| Menu closes (let go off the title) | 2.0 / 32 | 1.0 / 22 | 6.9 / 55 | 1.9 / 16 | 4.9 / 67 | 1.9 / 16 |
| Window opens (360 x 140) | 7.0 / 151 | 6.0 / 118 | 9.9 / 83 | 8.9 / 80 | 6.9 / 101 | 5.9 / 92 |
| Window closes | 8.0 / 176 | 6.0 / 126 | 4.9 / 43 | 4.9 / 41 | 3.9 / 52 | 2.9 / 49 |
| Drag: press on the title | 1.0 / 20 | 1.0 / 19 | 4.9 / 42 | 3.9 / 24 | 2.9 / 39 | 1.9 / 23 |
| Drag: each step | 1.0 / 12 | 1.0 / 9 | 0.9 / 6 | 1.9 / 7 * | 0.9 / 5 | 0.9 / 5 |
| Drag: let go | 11.0 / 200 | 8.0 / 150 | 7.9 / 60 | 7.9 / 62 | 4.9 / 73 | 4.9 / 70 |
| Raise by a click (WB: depth gadget) | 2.0 / 48 | 1.0 / 33 | 10.9 / 88 | 9.9 / 85 | 7.9 / 114 | 6.9 / 101 |
| Another window active by a click | 6.0 / 84 | 3.0 / 58 | 7.9 / 60 | 6.9 / 55 | 4.9 / 69 | 3.9 / 59 |
| Idle desktop, CPU + blitter | | about 4 % | | | 5.1 % | 4.2 % |

\* the same 8 blits and work: the steps fall either side of a frame's edge (19.9 or 39.6 ms) and the median moved.

- A menu's first opening is still drawn (about 4 frames with fast RAM, 5-6 on chip RAM alone); every later opening
  of the same menu is the copy above.
- The idle figures include about 0.7 % of ztime's own waking; Workbench's 4 % is section 5's. The rest of Zenix's
  idle is the 100 Hz tick and the vertical blank (about 0.2 ms each, 3 % together), as Workbench's vertical blank.
  On chip RAM alone the spinner itself is slowed a thousand times a second, so the method gives no idle figure there.
- Still behind Workbench: a raise (7 frames against the depth gadget's 1; two kept copies swapped by the blitter and
  the title bars) and a window's opening on chip RAM alone (9 against 7).
- Tests: zdesk-test checks a key's echo in term within 30 ms (`dpytest echo`; 14 ms measured); zdesk-draw-test checks
  a menu opened again (its kept pixels, pixel for pixel) and closed again (the save-under, no glyph drawn).

