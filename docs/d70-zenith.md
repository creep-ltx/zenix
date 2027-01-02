# D70: Zenith - a modern desktop for graphics cards

The partner, 2026-12-13: "Create a fast, stylish, modern desktop environment for Zenix with RTG. And create modern apps
for it. File manager, image viewer, media player, and so on. It must support themes and TrueType & BitMap fonts. PNG
icons and so on." Then: "make it fast, modern, and beautiful"; three looks shipped ("yes to all": clean light, an
Amiga flavour, dark and gritty); the name **Zenith** (the classic desktop stays the Zenix desktop, `zdesk`).
Revision 1, 2026-12-13, branch `d70-design`: the design, its self-review (section 17), and stage 1 as built
(section 18). Not yet approved for building past stage 1: the partner's yes and the main session's review come first.
Approved 2026-12-13 (docs/decisions.md); stages 2 and 3 built on branch `d70-stage2` (section 20).
Stages 4 and 5 (frames, shadows, themes; the widget kit) built on branch `d70-stage4` (section 21).
Stage 6 (the session `zenith`, and the speed work 21.5 asked for) built on branch `d70-stage6` (section 22).
Stage 7 (16- and 8-bit cards) on branch `d70-stage7` (section 23); stage 8 (the themes, the icons, the 8-bit
palette from the theme's colours) on branch `d70-stage8` (section 24); stage 9 (the file manager `zenith-files`, drag
and drop, a theme's pictures decoded ahead) on branch `d70-stage9` (section 25).
Stage 10 (the viewer `zenith-view`, the picture library's decoders as programs, JPEG and BMP) on branch
`d70-stage10` (section 26).
Stage 11 (the terminal `zenith-term`, the clipboard, a theme switch's hold, the JPEG decoder's assembler) on branch
`d70-stage11` (section 27).
Stage 12 (text drawn from ready runs, the settings `zenith-settings`, a loadable keymap, sharp on the PiStorm's HDMI)
on branch `d70-stage12` (section 28).
No flicker in Zenith's programs (section 29) and stage 13 (the text editor `zenith-edit`, section 30) on branch
`d70-stage13`.

## 1. In plain words

- **Zenith is a second desktop, for machines with a graphics card** (a Zorro card at 15, 16, 24 or 32 bits, or the
  PiStorm's VideoCore). It looks like a desktop of today: smooth (anti-aliased) text, soft shadows, rounded or square
  frames, real colour pictures and icons with see-through edges, three themes to switch between while it runs.
- **The stock A1200 does not change.** It keeps today's Zenix desktop (`zdesk`), byte for byte: Zenith is a set of
  optional packages, and nothing of it is in the base system. A machine without Zenith installed runs exactly the
  programs it runs today.
- **One display server, not two.** Zenith's drawing is added to `displayd` itself, but compiled into a *second build*
  of the same source files (`displayd-zenith`), the way the demo floppy already has its own `displayd-nortg`. The
  base `displayd` is built without it (so it does not grow by one byte); the Zenith package installs its build and a
  one-line service file that makes it the display server. Every program that runs on the Zenix desktop today
  (terminals, `files`, `show`, screenprefs, Amiga programs through ZINE) runs unchanged on Zenith.
- **Fonts:** TrueType fonts drawn smooth (grey edges) by our own font renderer (D51's, grown), once a size, into a
  cache file; Amiga bitmap fonts drawn sharp. Both work in every Zenith program and in the terminal.
- **Pictures:** PNG (our own decoder over the inflate code Zenix already has), JPEG, GIF, IFF ILBM, BMP. Icons are
  PNG with see-through edges at several sizes; Amiga `.info` icons are shown too.
- **Themes are folders** (colours, sizes, fonts, PNG pieces for frames and buttons, an icon set, a wallpaper).
  Three shipped, all drawn by us: **Daylight** (clean and light), **Heritage** (an Amiga flavour: the blue, white
  and orange mood, bevels, square frames), **Undercity** (dark and gritty, hard edges). Working names, easy to change.
- **The programs**, each its own small program over one shared widget kit: the desktop itself (window manager,
  panel, launcher, notifications, wallpaper), files, pictures, terminal, settings, text editor, media player.
- **Fast first:** the screen is drawn only where something changed; text on a plain background costs the same as
  today's sharp text (a 16-entry colour table per line of text, no arithmetic a pixel); no effect is computed per
  frame (shadows and highlights are pictures made once).
- **Smallest machine:** a 68030 with 16 MB of fast RAM and a graphics card (or the PiStorm). Better: a 68040/060
  with 32 MB. Measured figures replace the estimates here as each stage is built.

## 2. Goals and non-goals

**Goals**
1. A modern, beautiful desktop on graphics cards: anti-aliased text everywhere, alpha-blended images and frame parts,
   three themes, a consistent grid (section 9).
2. Snappy like AmigaOS on a 68030/040/060 with a card: input to screen within a frame, damage-only drawing.
3. One display server and one protocol (D38's, grown at its end); every existing client keeps working, including
   D57's guest windows (Amiga programs) and D55's screens where they work today.
4. Nothing for machines that do not install it: the base `displayd`, `zdesk` and the stock A1200 unchanged in size
   and speed (checked by `usize-test` and the existing tests' pixel comparisons).
5. Small: every program loaded on demand; a size budget per package (section 13).
6. Every part tested automatically in FS-UAE (pretend cards and the emulated Picasso II+), with screenshots of each
   theme kept for the partner (section 15).

**Non-goals**
- No compositing manager: windows are not drawn off-screen and blended every frame; no translucent windows, no
  animated window effects, no blur. (Shadows and rounded corners are blended once, where they are damaged.)
- Not on the chipset: AGA's 8 planes cannot carry it at a speed that feels right, and the stock machine's memory is
  the floor of the base system. Zenith refuses to start there and says so; the Zenix desktop runs.
- No web browser, no office suite, no video codecs of today (H.264 and the like): the media player plays what a
  68k plays (section 11.7).
- No shared-library format in this design: the widget kit is a static library at first (section 8.4).
- No copying of other systems' looks, icons, cursors, sounds or names. All artwork original.

## 3. What it builds on (read from the code and the notes)

| What exists | Where | How Zenith uses it |
|---|---|---|
| displayd, protocol v1 (frozen), libdisplay | `display/server/`, `display/proto.h`, D38 | grown at the end; one server, a second build |
| The card path: a 16-pen chunky bitmap in fast RAM, damage rectangles converted into the card's format at the end of each pass (`fb_put`) | `display/server/fb.c`, D43 | the same shape at 32 bits: a deep bitmap (XRGB) in fast RAM, damage converted the same way |
| Card drivers in the kernel, `CARD_DESK` (8/16/32 bits), `DPY_CARD` live size | `card/`, D65 | the desktop's picture at 16 or 32 bits; the Picasso II driver gains 16 bits (stage 7) |
| UI scale (logical size, `fb_put` enlarges) | D66 | kept for classic clients; Zenith sets 1x and scales itself, crisp (section 4.7) |
| TrueType rasteriser (integer, no FPU), cache in `/var/cache/fonts`, made by `ttf2font` when displayd needs it | `display/ttf/`, D51 | grows a grey (coverage) output: a second cache file kind; the rasteriser stays out of displayd |
| Amiga bitmap font reader | `display/server/amifont.c`, D38 "Fonts" | unchanged; its glyphs drawn in RGB |
| ILBM and GIF decoders, `pic_row` as RGB | `display/show/pic.c`, D50 | moved to a shared picture library with PNG, JPEG, BMP beside it |
| inflate | `user/miniz/miniz_tinfl.c` (MIT; gzip, zup) | PNG's zlib streams (no second inflate) |
| Sound: sndd, `snddec.c` (WAV, 8SVX, AIFF), modplay's core | D40, D56 | the media player is a window over them |
| The terminal: `term` (the console's own parser) | `display/term/` | grows a deep path (smooth mono font, RGB) instead of a new terminal |
| Key files, settings files, `--help`, error wording | one-system conventions | every Zenith program follows them |
| ZINE guest windows (planar canvas, own frames, `DPY_MENU`) | D57 | drawn through the theme's 16 classic pens; menus in Zenith's panel |
| The service manager, `/etc/svctab` | D11 | grows drop-in files `/etc/svctab.d/` (section 4.2) |

## 4. Architecture: the server

### 4.1 One server, two builds

`displayd`'s sources get one new file, `display/server/deep.c` (the deep bitmap's drawing and its conversion to the
card, no system calls, built on the PC too as `fb.c` is), and `#ifdef ZENITH` branches in `draw.c`, `win.c`, `font.c`
and `displayd.c` for the new requests. Two builds:

| Build | Installed as | Package | Deep path |
|---|---|---|---|
| `displayd` | `/sbin/displayd` | base (desktop) | compiled out: today's binary, the same bytes but for unrelated changes |
| `displayd-zenith` | `/sbin/displayd-zenith` | `zenith` | compiled in |
| `displayd-nortg` | the demo floppies | (D43) | compiled out, and no card at all |

The base build's object files are compiled without `-DZENITH`, so its size and speed do not change (the test: the
size of `displayd.zx` before and after stage 2 is equal, `usize-test`; every existing desktop test runs on it).
`displayd-zenith` on a machine without a deep card (the chipset, or an 8-bit picture by choice) behaves as the base
build (the same code paths; its only cost there is its larger file, paid by whoever installed Zenith).

### 4.2 Which build runs: `/etc/svctab.d/`

The service `display` is started by the service manager from `/etc/svctab` (D11), a config file that updates never
overwrite, and Zenix has no install scripts (D22). So a package cannot edit it. The design adds **drop-in files**,
the Unix way (`/etc/profile.d`, systemd's drop-ins): `boot` reads `/etc/svctab`, then each file in `/etc/svctab.d/` in
name order, each holding lines of the same format; a line for a port already named replaces that port's program and
nice (logged: `svc: display: /sbin/displayd-zenith (from /etc/svctab.d/zenith)`). The `zenith` package owns
`/etc/svctab.d/zenith`:

```
# Zenith (DESIGN D70): its build of the display server serves the desktop
display   -5    /sbin/displayd-zenith
```

Removing the package removes the file; the next boot is back to `/sbin/displayd`. An older `boot` ignores the
folder (the base server runs: safe). A drop-in naming a missing program is reported and skipped (the base line
stays). Cost: about 300 bytes in `boot`, one `readdir` at boot. Frozen: the folder, its format (svctab's), the order
and the replace rule (`docs/frozen-interfaces.md`, stage 2's own commit).

**As built (stage 2, after two independent reviews; section 20.2):** read by `init` (its first step), not `boot`: the
kernel image had 88 bytes of room and the reader with the reviews' checks is about 1.6 KB of code, so boot is unchanged byte for
byte; init runs right after boot's svctab and before anything calls a service, so the effect is the same. zup
applies svctab and the drop-ins again after a live transaction (removing the package gives `display` its base
program at its next start, no restart). The checks the reviews asked for are in; the rules are in
`docs/frozen-interfaces.md` and man/init.txt "SERVICE DROP-INS".

### 4.3 The deep bitmap

- On a card whose desktop picture is 15, 16, 24 or 32 bits (the card's `struct fbcard` format, D43/D65), the
  screen `scr` is a **deep bitmap**: 4 bytes a pixel, `0x00RRGGBB` in the CPU's order (big-endian: bytes X R G B), in
  fast RAM, at the logical size. Its depth value is `DEEP` (32), beside `CHUNKY` (8) and the planar 1-4.
- **Why 32 bits inside for every card** (also a 16-bit one): blending and anti-aliased text need 8 bits a gun; one
  format means one copy of each drawing routine (small); the conversion to 16 bits happens once, at the push, where
  the 16-pen path already converts. It costs memory: 1024 x 768 is 3 MB (16 bits inside would be 1.5 MB). Section
  17 weighs it; the decision stays 32 because the minimum machine has 16 MB and a 16-bit inside doubles the code.
- **Kept copies** (smart refresh, D38) of partly covered windows are deep too; their budget grows from 2 MB to a
  setting (`zenith-keep`, default an eighth of the free fast RAM at the server's start, at least 1 MB, at most 8 MB);
  past it a window is simple refresh, as today.
- **Fills** (`dp_fill`) of 32 pixels or more across use `move16` on a 68040/68060 (2027-01-01): a copyback cache reads
  each line in before `move.l` writes over it, `move16` only writes it. In memory only, never on the card. On Emu68 as
  a 68060 of 50 MHz, in its simulator, 32,768 pixels: rows of 639 took 86 lines of 64 us and take 50, rows of 64 94
  and 72, rows of 32 94 and 83. A comparison, not a real machine's time; not measured on a real 68040/68060.
- **The push** (`dp_put`, deep.c): at the end of each pass of the main loop the damage rectangles (up to 16, merged
  as today) are converted into the card's format:
  - A8R8G8B8: a straight long copy (`move.l`); the other 32-bit orders (the
    PiStorm's picture is B8G8R8A8) swapped in registers and written as one long a pixel, a run of one colour converted
    once (2027-01-01: until then four byte writes and a look at the format a pixel. On Emu68 as a 68060 of 50 MHz, in
    its simulator, 32,768 pixels: 762 lines of 64 us before; 177 of one colour and 206 of a picture with this and
    D37 3's caches on. A comparison, not a real machine's time); 24-bit three bytes;
  - `move16` for the push was tried and is slower (2027-01-01, the same simulator, 32 pixels at a time turned in a cached
    buffer and sent as lines, 32,768 pixels): one colour 211 lines against 169, a picture 233 against 209. The writes to
    the card alone take 89, so the loop above is not far from what that CPU can do; what is left is to push less;
  - 16 bits (R5G6B5, R5G5B5, their PC orders): packed per pixel (shifts and masks; a 64 KB table is not worth it);
  - **8 bits (fallback):** a fixed palette (a 6 x 6 x 6 cube, 24 greys and the 16 classic pens) with a 4 x 4 ordered
    dither; text and frames on plain colours land on exact palette entries (the themes' colours are chosen there
    for the 8-bit fallback, section 9.3). The partner's other choice for 8 bits: run the classic desktop.
  - The pointer is drawn into the pushed rows as today (D61), as an ARGB picture of up to 32 x 32 from the theme
    (blended into the row buffer; the screen's bitmap never holds it).
  - D66's scale stays as today for classic sessions: a logical row enlarged into the row buffer. Zenith's own
    session sets the scale to 1x and enlarges itself (4.7).
- **Card writes are the limit on Zorro II.** A Picasso II on Zorro II takes the CPU's writes at a few MB/s
  (to be measured on real hardware; no real card here). A window of 400 x 300 at 16 bits is 240 KB: about a tenth
  of a second. So: damage only; a window drag is an outline on Zorro II (D38's `DRAG_OUTLINE`, chosen by the card's
  bus), whole on Zorro III and the Pi; the card's BitBLT for moves on the card is a later, measured step (section 16).

### 4.4 What classic clients get on a deep screen

- Pens 0-15 are turned into RGB through the **classic palette** (the theme's 16 colours) when drawn: `O_FILL`,
  `O_TEXT` fg/bg, planar images (`DPY_IMAGE`), D57's canvases. A palette change (`DPY_WM_STYLE`, `DPY_PALETTE`) means
  the windows are drawn again (EV_EXPOSE), not re-pushed as with the pens' bitmap: themes change rarely.
- `O_XLINE` (invert a pen's planes): XOR of the pixel with the pen's RGB (all pens: 0xFFFFFF). Outline drags XOR too.
- The hello tells them depth 4 as on today's card, so nothing in a classic program changes.

### 4.5 New requests and orders (protocol v1 grown at its end)

All new numbers are claimed in `docs/claims.md` and frozen in `docs/frozen-interfaces.md` **in one commit of their
own** before the code that uses them (stage 2's first commit), with a self-review against the frozen list. An older
server answers an unknown request `-EINVAL` and skips an unknown order by its length (D38), so the kit tests
`DPY_CAPS` once and falls back to the classic look on an older or a chipset server.

| Number | Name | What |
|---|---|---|
| request 25 | `DPY_CAPS` | a[0] `struct dpycaps *` -> 0: `size`, `flags` (`DPYCAP_RGB` 1 RGB orders drawn exactly, `DPYCAP_ALPHA` 2 alpha images and fills, `DPYCAP_AAFONT` 4 grey fonts, `DPYCAP_SHARED` 8 shared images), `bits` (the card picture's), `w`, `h` (logical), `scale`, `fonts` (the font table's room), `imgmax` (a client's image bytes allowed). First size 24 |
| request 26 | `DPY_IMAGE_NAME` | window manager only: a[0] one of its images, a[1] a name (at most 31 bytes): any client may draw it from now on (a theme's frame parts, common icons). Names replaced at a theme change |
| request 27 | `DPY_IMAGE_FIND` | a[0] a name -> the shared image's id (`-ENOENT`); drawn with `O_IMAGE`/`O_RIMAGE`/`O_NINE` like an own one |
| request 28 | `DPY_FONT_FREE` | a[0] a font id from `DPY_FONT`: this client is done with it |
| request 29 | `DPY_TEXTW` | a[0] font, a[1] UTF-8 text, a[2] its bytes -> its width in pixels (code points past 255 included) |
| request 30 | `DPY_WM_STYLE2` | window manager only: a[0] `struct dpystyle2 *`: frames from pictures (section 4.6) |
| request 31 | `DPY_POINTER2` | window manager only: a[0] a shared image (ARGB, at most 32 x 32), a[1] hot x << 8 \| hot y: the desktop's pointer on a deep screen |
| request 32.. | (32-47 are the window manager's since v1) | not used |
| request 48 | `DPY_DND` | (stage 9) a[0] `struct dpydnd *`: start a drag of data (a MIME-like type and a list of paths) from a press; the target gets `EV_DROP` |
| order 7 | `O_RFILL` | x, y, w, h, argb high, argb low: a fill in 0xAARRGGBB (A 255 opaque, else blended) |
| order 8 | `O_RTEXT` | x, y, font, fg high, fg low, bg high, bg low, attr, nbytes, bytes: text in RGB; bg's alpha 0: no background (blended over what is there) |
| order 9 | `O_RIMAGE` | id, sx, sy, w, h, dx, dy, alpha: an image (ARGB or planar) with a global opacity |
| order 10 | `O_NINE` | id, left, top, right, bottom (the insets), dx, dy, dw, dh: a nine-part picture stretched to a rectangle (the middle row and column repeated) |
| `DPY_IMAGE` flag | `IMG_ARGB` 2 | the image is `depth` 32: rows of w x 4 bytes, premultiplied 0xAARRGGBB; the server keeps a copy in fast RAM |
| event | `EV_SCREEN` code `DPYS_THEME` 2 | the theme changed: find the shared images again, ask `DPY_CAPS`, draw again |
| event 12 | `EV_DROP` | (stage 9) a drop on a window: x, y, and a handle to read its data with `DPY_DND` |
| event 13 | `EV_ENTER` | a[ ] the pointer entered (arg 1) or left (arg 0) a window: hover states without motion events everywhere |

Rules kept from D38: every pointer checked with `SYS_peer`; every order's length and places checked; an image's
bytes counted against `imgmax` (default 4 MB a client, `-ENOMEM` past it); shared images are owned by the window
manager and live until it replaces them (a client drawing a stale id draws nothing, never another image: ids are
never reused within a server's life).

### 4.6 Frames from pictures, shadows and rounded corners

`DPY_WM_STYLE2`'s `struct dpystyle2` (first size to be fixed in stage 4): the insets (left, right, top, bottom,
title height), the title's font and RGB colours (active, inactive), and shared image ids: the frame (active,
inactive) as nine-part pictures, the title bar's gadgets (close, minimise, zoom: normal, hover, pressed), the
shadow as a nine-part picture with its offsets. Pictures with alpha give rounded corners and soft shadows.

**Painting with see-through parts.** displayd paints damage back to front, each pixel once, from each window's visible
region (D38). A window's frame now has an *overlay band*: its shadow and the corners' see-through pixels. The
painter paints the opaque regions as today, then, back to front, each window's overlay band clipped to the damage
and to what no higher window's opaque region covers, blending its pictures over what is already there. A shadowed
pixel is so written twice, every other pixel once. A move's damage includes the old and new shadow.

### 4.7 Scale on big screens

D66 enlarges the whole picture (nearest pixel): right for classic programs, blurry-free but blocky. Zenith wants
crisp text at 2x, so the Zenith session sets the server's scale to 1x and the kit scales its metrics (the theme's
grid unit, font sizes, `@2x` pictures) by the user's `zenith-scale` (1, 1.5, 2). Classic windows then look small on
a big screen; a per-window enlargement (`WF_DOUBLE`, the server doubling one window's drawing) is a later item
(section 16) if the partner finds it needed.

### 4.8 Fonts in the server

- **A font table** of 32 fonts (16 until D94), shared by every client; a client holds at most 12 of them (refcounted; `DPY_FONT` by name and size, `DPY_FONT_FREE`):
  Amiga bitmap fonts (`/usr/share/fonts/amiga/`, as D38 reads them) and smooth TrueType ones.
- **Smooth TrueType** comes from a second cache kind: `ttf2font -a` writes `/var/cache/fonts/NAME/SIZE.aa` (format
  `ZAF1`, frozen in stage 3: a header, the metrics, a code point table, each glyph's box, bearing, advance and its
  coverage at 4 bits a pixel). As D51 does today, displayd runs `ttf2font` when the file is missing or stale; the
  rasteriser stays out of the server (D51's split, kept).
- **Text on a known background** (every label, list, menu, title: `O_RTEXT` with an opaque bg): the 16 mixes of fg
  and bg are made once per order; each pixel is one table look-up. As fast as sharp text.
- **Text over pictures** (bg alpha 0: icon labels on the wallpaper): per pixel a blend with the coverage. Rare.
- Code points past 255: the AA cache holds the Latin, Greek and Cyrillic blocks and the common symbols the .ttf
  has (up to 1,024 glyphs a size, 7.3); a missing glyph falls back to the 8 x 8 font, as today.

## 5. Fonts: the pipeline

1. **Grey rasteriser** (display/ttf/ttf.c grown): the outline is drawn with the existing scan converter at 4 x 4 the
   size (horizontally and vertically), each pixel's coverage the count of its 16 sub-samples (0-16, stored 0-15).
   Square pixels on cards (`TTF_XR` 1 for `-a`; the chipset's 1.875 stays for 1-bit). No hinting (as D51), but the
   **vertical metrics are snapped** (baseline and x-height on whole pixels) so the text sits on a line.
2. **Gamma:** coverage goes through a table to alpha (a mild 1.4 curve made once), which keeps thin stems from
   looking washed out on light themes and bloated on dark ones; one table a theme (light or dark, its file says).
3. **Cache** `SIZE.aa` beside D51's `SIZE`: one size of Go Regular at 14 lines is about 30 KB (estimate; measured in
   stage 3).
4. **Shipped fonts:** Go Regular (already shipped, BSD-3), plus Go Medium, Go Bold and Go Mono from the same family
   and licence (cut to the blocks above). UI 14, small 12, title 14 Medium, heading 20, mono 14 (section 9.2).
5. **Amiga bitmap fonts** are first-class: any `/usr/share/fonts/amiga/` font may be the UI, title or terminal font
   (the Heritage theme defaults to a bitmap font when the user has copied one; the shipped default is Go).

## 6. Pictures: the pipeline

- **One picture library**, `display/img/` (no system calls, built on the PC for tests, as `pic.c` and `fb.c`):
  `png.c` (stage 1), `jpeg.c`, `bmp.c`, and D50's `pic.c` (ILBM, GIF) moved there in the commit that first shares it
  (one copy, `show` links it from there). One result type: rows of 8-bit RGBA, or the decoder's own row callback for
  big pictures.
- **PNG** (W3C/ISO 15948, read from the specification): every colour type and bit depth (1-16), `PLTE`, `tRNS`,
  Adam7 interlace, the five filters, CRC checked per chunk, zlib through miniz's tinfl (the copy gzip and zup use).
  Limits: 4096 x 4096, 16 MB decoded, the IDAT stream never longer than the file; a damaged file gives a reason and
  frees what it took.
- **JPEG** (ITU T.81, our own): baseline and progressive Huffman, 4:4:4 / 4:2:2 / 4:2:0, restart markers, an
  integer IDCT; **scaled decoding** (1/2, 1/4, 1/8 in the IDCT: 1/8 is the DC value alone) for thumbnails and for
  pictures larger than the screen. Arithmetic coding, 12-bit and lossless are refused with a reason.
- **BMP**: 1, 4, 8, 24, 32 bits, RLE4/RLE8, bottom-up and top-down.
- **Amiga `.info` icons:** the planar images (1-2 states; the 4-colour and the MagicWB 8-colour palettes), OS 3.5's
  `FORM ICON` (`FACE`, `IMAG`, colour icons), NewIcons in the tool types. The parser shares its core with ZINE's
  icon.library (`user/zine/libs/icon.c`) where that core has no system calls (checked in stage 9; else one copy is
  made shareable first).
- **To the server:** premultiplied ARGB (`IMG_ARGB`); a picture shown larger than the screen is decoded scaled.

## 7. Icons and themes

### 7.1 The icon set

- A folder per set: `/usr/share/zenith/icons/NAME/SIZE/ITEM.png`, sizes 16, 24, 32, 48, 64 (and 96, 128 for 2x).
  ITEM names are ours and plain: `folder`, `folder-open`, `file`, `text`, `picture`, `sound`, `module`, `archive`,
  `program`, `script`, `disk`, `floppy`, `cd`, `usb`, `network`, `trash`, `home`, `settings`, `terminal`, ... (the
  list is part of the theme format, frozen as it ships).
- The session decodes the common ones once and publishes them as shared images (`DPY_IMAGE_NAME`
  `icon/32/folder`), so each program does not hold its own copy.
- A type's icon: the file's kind by its first bytes (the `files` rule, D48) and only then its name; `.info` beside a
  file wins when the user has chosen "Amiga icons" in settings.

### 7.2 The theme format

A theme is a folder, `/usr/share/zenith/themes/NAME/` (a user's in `~/.config/zenith/themes/NAME/`):

```
theme            settings lines (one-system: "setting value", # comments)
parts/*.png      frame-active, frame-inactive, shadow, button-{normal,hover,pressed,disabled}, field, field-focus,
                 check-{off,on}, radio-{off,on}, scroll-track, scroll-thumb, menu, panel, tooltip, gadget-*-{n,h,p}
parts@2x/*.png   the same for a 2x scale (optional; else the 1x ones enlarged)
pointer.png      32 x 32 at most, ARGB, with "pointer-hot X Y" in theme
wallpaper.png|jpg
```

`theme` holds:
- `name`, `dark yes|no` (the gamma table, the 8-bit palette's bias), `icons SET`;
- **colours** by role, `#RRGGBB` or `#AARRGGBB`: `window`, `text`, `text-dim`, `accent`, `accent-text`, `select`,
  `select-text`, `field`, `field-text`, `border`, `panel`, `panel-text`, `title-active`, `title-inactive`,
  `title-text`, `title-text-inactive`, `danger`, `ok`, `warn`, `shadow`, `desktop`, and `classic` (the 16 pens for
  classic and guest programs);
- **metrics** in grid units or pixels (since D108 `unit`, `control`, `pad`, `gap`, `row` and `scrollbar` are least sizes: the
  kit derives them from the UI font, docs/d108-ui-rework.md 4): `unit 4` (the grid), `control 6` (a control's height in units: 24 pixels),
  `pad 2`, `gap 2`, `radius 4` (0: square), `border 1`, `title 7`, `scrollbar 3`, `frame-insets L T R B`, the nine-part
  insets of each part (`inset button 4 4 4 4`), `bevel none|raised|sunken` and `style flat|bevel` for parts missing;
- **fonts**: `font-ui go 14`, `font-bold go-medium 14`, `font-title go-medium 14`, `font-mono go-mono 14`,
  `font-small go 12`, `font-head go-medium 20` (a name is an Amiga font first, then a .ttf, as D51).

**Missing parts are drawn from the colours** (flat rectangles, a 1-pixel border, `radius` with a pre-made corner mask),
so a theme can be a single `theme` file, and a broken picture never stops the desktop (the reason goes to the log).
**Switching live:** settings writes the user's choice; the session reads the new theme, publishes its parts under the
same names, sends `DPY_WM_STYLE2`; the server sends `EV_SCREEN` `DPYS_THEME`; each program finds the parts again and
draws again. Measured target: under half a second at 1024 x 768 on an 040.

## 8. The widget kit (`libzt`)

### 8.1 What it is

`display/zt/` (working prefix `zt_`): a small C library over libdisplay, linked into each Zenith program. It reads the
theme (one shared parser, also used by the session and settings), opens fonts, finds the shared parts, lays out and
draws widgets, and routes events. Budget: 24 KB of 68k code at -Os, 4 KB of data a program.

### 8.2 Widgets

window, box (row/column with the grid's gaps), label, button (icon and/or text), toggle/check, radio, text field
(one line, UTF-8, the system's line-editing keys), text area (the editor's view, stage 13), list (virtual: only
visible rows exist), grid of icons (virtual), tree (folders), scroll bar, slider, progress, tabs, menu (through the
panel, 8.3), tooltip, dialog (message, question, file chooser built on the files widgets), separator, image view
(zoom, pan). Hover and press states for every control from the parts (`EV_ENTER`, motion only while inside).

### 8.3 Menus

One menu system, as Zenix's: a program's menus go through `DPY_MENU` (D38/D57) and the **panel** shows the focused
window's menus at the top of the screen; the right button anywhere in a Zenith window opens them there as on the
Amiga (configurable: a menu button in the window's title instead). Guest (Amiga) programs' menus work the same way,
unchanged. Context menus (a right click on a file) are a pop-up window of the kit.

### 8.4 Code sharing

There is no shared-library format (D13 section 9: stage 2 decided later). So `libzt` is linked statically with
`--gc-sections` (each program takes what it uses) and every Zenith program is built **ZEX2** (D13: one copy of its
code for all its windows/processes). Six programs open at once carry the kit six times (about 150 KB): acceptable on
the minimum machine; when D13's library stage is built (its note names "the text UI" as the kind of library that
needs it), libzt is the second candidate. Not part of this design.

### 8.5 Drawing model

A widget draws only itself into one `DPY_DRAW` batch per change (background, then content); the server applies a
batch before it pushes the damage, so a change is never seen half drawn and needs no client double buffer. Expose
events redraw the widgets they touch. Text width comes from the font metrics the kit asks once (`DPY_FONT_INFO`,
`DPY_TEXTW` for text past 255).

## 9. The look

Beauty is a requirement equal to speed (the partner). The rules below are what each theme and program is checked
against (the screenshot review, section 15).

### 9.1 The grid

- One unit of 4 pixels at 1x. Everything is placed on it: paddings 8, gaps 4/8/16, controls 24 high (6 units), list
  rows 24 (icons 16) or 32 (icons 24), title bars 28, the panel 32, icons in the grid view 48 with a label of two
  lines below, a cell 96 x 88.
- Text baselines sit on the unit too: labels are centred on the control by the font's cap height, not its box.
- Alignment: labels left, numbers right, one column of label edges per dialog; dialogs' buttons bottom right, the
  default one last and in the accent colour.

### 9.2 Type

| Role | Font | Size (lines) |
|---|---|---|
| body, lists, fields | Go Regular | 14 |
| small (status, captions) | Go Regular | 12 |
| titles, buttons, panel | Go Medium | 14 |
| headings (settings pages) | Go Medium | 20 |
| terminal, editor | Go Mono | 14 |

### 9.3 Colours of the three themes

The 8-bit fallback palette holds each theme's main colours exactly.

**Daylight** (clean, light; flat with a hint of depth; radius 6, soft shadow):

| Role | Colour |
|---|---|
| desktop | `#5B7A99` (a slate blue wallpaper colour; the shipped wallpaper a soft gradient) |
| window / field | `#F4F5F7` / `#FFFFFF` |
| text / text-dim | `#1E2329` / `#6B7480` |
| accent / accent-text | `#2F6FDB` / `#FFFFFF` |
| select / select-text | `#D6E4FB` / `#1E2329` |
| border | `#C9CED6` |
| title-active / inactive | `#E9ECF0` / `#F4F5F7`, text `#1E2329` / `#8A929C` |
| panel | `#F4F5F7` at 94 % over the wallpaper's picture (pre-blended at theme load, not per frame) |
| ok / warn / danger | `#2E9E5B` / `#D99A1E` / `#D2453C` |

**Heritage** (an Amiga flavour, original: the 1990s desktop's blue, white, black and orange mood; bevelled, square
frames, no shadow, a striped active title as a nod; nothing copied):

| Role | Colour |
|---|---|
| desktop | `#4A6FA5` (a mid blue; wallpaper: a fine original dither pattern) |
| window / field | `#B4B8C0` (a cool grey) / `#C8CCD2` |
| text / text-dim | `#000000` / `#4A4E56` |
| accent / accent-text | `#E8892A` (orange) / `#000000` |
| select / select-text | `#4A6FA5` / `#FFFFFF` |
| bevel light / dark | `#FFFFFF` / `#000000` (1-pixel raised and sunken edges) |
| title-active / inactive | `#4A6FA5` with `#3B5A88` stripes / `#B4B8C0`, text `#FFFFFF` / `#000000` |
| ok / warn / danger | `#3C8A4A` / `#E8892A` / `#B3302A` |

**Undercity** (dark and gritty: near-black, hard edges, radius 0, no soft shadow but a 1-pixel hard dark edge, one
cold accent and one hot warning; a faint grain texture in the panel and frame pictures, pre-made):

| Role | Colour |
|---|---|
| desktop | `#0B0D10` (wallpaper: original rain-on-concrete noise, dark) |
| window / field | `#14171C` / `#0E1014` |
| text / text-dim | `#C9D1D9` / `#6E7681` |
| accent / accent-text | `#1FB8A6` (a cold teal) / `#05080A` |
| select / select-text | `#1D3B3A` / `#E6F1F0` |
| border | `#2A2F37` |
| title-active / inactive | `#1A1E24` with a 2-pixel accent line at its top / `#111418`, text `#E6EDF3` / `#5A626C` |
| ok / warn / danger | `#3FB950` / `#D29922` / `#E5484D` (the hot one, used sparingly) |

### 9.4 Icons

Original, made for Zenith: a 32-pixel master on a 2-pixel grid, simple geometric shapes, one light source from the
top left, a 1-pixel darker outline, two tones per object plus the accent for state; drawn as vectors in a small
description file and rendered to PNG at each size by a build tool (`tools/mkicons.py`), with hand-checked 16-pixel
versions. Three tints follow the themes (Undercity's outlines lighter). The vector sources are in the repository, so
every icon is ours and re-renderable.

### 9.5 Judging it

Each theme's screenshot set (desktop with three windows, the files grid, a dialog, a menu open, settings) is made by
the tests at 1024 x 768 and kept in the test's output folder; the main session shows them to the partner. A review
checklist: grid alignment (every edge on the unit, checked by the test's pixel probes on known widgets), text
contrast (WCAG AA 4.5:1 for body text, computed from the theme file by the test), one accent per view.

## 10. The session: `zenith`

One program (the window manager role, as `zdesk` has it): window placement, focus, raising, the nine workspaces and
the keys file (zdesk's model and keys file's format, so a user's habits carry over), frames through
`DPY_WM_STYLE2`, the theme and its shared images, the wallpaper (a `WK_DESKTOP` window drawing a picture scaled to the
screen once, pushed by damage only), the **panel** (top: the Zenith menu (programs, places, settings, log out), the
focused program's menus, a window list, the clock, a notification indicator), the **launcher** (a key, type a few
letters: programs from `/usr/share/zenith/apps/*.app` files, one-system settings lines: `name`, `exec`, `icon`,
`types`), **notifications** (`zenith-notify TEXT` and a port `zenith`, claimed in stage 6: a small card at the top
right for 5 seconds; one at a time, queued), desktop icons of drives (optional). It refuses to start on a server
without `DPYCAP_RGB` ("zenith: needs a graphics card at 15 bits or more; the Zenix desktop (zdesk) runs here").
Started like zdesk: from a login (`zenith`) or by dlogin's session line (`/etc/zdesk/session` naming it).

## 11. The programs (scope, in build order)

Names use one prefix set in one place (the Makefile's `ZENITH := zenith`); programs are `zenith-NAME`, packages
`zenith-NAME`, data under `/usr/share/zenith/`, settings `~/.config/zenith/`.

1. **`term` grown** (stage 11): on a server with `DPYCAP_AAFONT` it draws with `O_RTEXT` in the theme's mono font and
   RGB; the 256-colour and true-colour codes kept as RGB (on the classic server mapped to 16 as today). One terminal.
2. **`zenith-files`** (stage 9): a window with a folder tree (left, collapsible), a grid of icons or a list (name,
   size, date, kind), thumbnails for pictures (decoded scaled, JPEG at 1/8; cached as small PNGs in
   `~/.cache/zenith/thumbs/`, keyed by path, size and time), drag and drop between its windows and onto other
   programs (`DPY_DND`/`EV_DROP`: copy, Shift move, Alt link), open-with by kind (`.app` files' `types`), copy and
   delete by the system's commands (D48's rule, one copy of that code), a progress window, Amiga `.info` icons shown,
   mounts and USB sticks in the tree. Folders read in batches (D49). `files` (D48) stays for the classic desktop.
3. **`zenith-view`** (stage 10): PNG, JPEG, GIF, IFF ILBM (also HAM, EHB: through `pic_row`), BMP; fit, 1:1, zoom
   in steps with the wheel or keys, drag to pan, next/previous in the folder, a slideshow (seconds a setting),
   rotate in 90-degree steps; a picture larger than the screen decoded scaled. `show` stays for the classic desktop
   and its own screens.
4. **`zenith-settings`** (stage 12): pages for theme (live preview), fonts (each role, from Amiga and TrueType
   fonts, a sample line), wallpaper (pictures with thumbnails, fit/fill/centre/tile, a colour), screen (the card's
   modes through screenprefs' engine: one engine, D62), scale, mouse (mouseprefs' file), keys. Test/Use/Save/Cancel
   with AmigaOS's meanings, as the other preferences.
5. **`zenith-edit`** (stage 13): a plain text editor: UTF-8, undo/redo, find/replace, line numbers, the colours of
   D64's highlighting for the languages `edit` knows, tabs of several files, large files read in pieces. `edit` and
   the terminal editors stay.
6. **`zenith-play`** (stage 14): modules through modplay's core (D56's formats), WAV/8SVX/AIFF through `snddec.c`, a
   playlist, the module's instruments and patterns as a view; Paula is the output (8 bits; the 14-bit trick later).
   **MP3: measured before promised.** A fixed-point decoder (our own, or a licence-compatible one such as a
   GPL/LGPL fixed-point decoder recorded in the licence list) must decode 1 second of 44.1 kHz stereo in under a
   second; estimate: a 68060 at 50 MHz yes, a 68030 at 50 MHz only at 22 kHz mono (half the work: decode at
   reduced rate). Stage 14 measures on the 060 and in an exact 030 emulation (labelled); the partner decides.
   **Video:** CDXL and IFF ANIM (op 5, 7, 8) at their own small sizes are realistic on an 030 with a Zorro III
   card; nothing else is promised.

## 12. Memory budget and the minimum machine

At 1024 x 768, Zenith session, three programs open (estimates; stage 2-9 measure and replace them):

| Part | Memory |
|---|---|
| deep screen | 3.0 MB |
| kept copies (budget) | up to 2.0 MB at 16 MB fast RAM |
| displayd-zenith code and data | 0.2 MB |
| shared theme parts and common icons | 0.3 MB |
| font table (4 smooth sizes, 2 bitmap) | 0.2 MB |
| session (panel, wallpaper picture at screen size: 3 MB at 32 bits, or 1.5 kept at 16) | 0.3 MB + wallpaper |
| files with thumbnails | 0.4 MB |
| view with a 1024 x 768 photo | 3.2 MB |
| terminal | 0.15 MB |
| **total** | **about 10-13 MB** |

**Minimum: a 68030 (or better) with 16 MB of fast RAM and a graphics card with a Zenix driver at 15/16/24/32 bits
(or a D43 hand-over card), at 800 x 600 or 1024 x 768.** Recommended: a 68040/060 with 32 MB. The PiStorm (its
VideoCore, 16 or 32 bits) meets both; its speed figures are Emu68's and not those of a 68k (CLAUDE.md). The wallpaper
is a solid colour or a pattern below 24 MB. (As built, 2026-12-24: the session never made a screen-sized picture of
the theme's wallpaper: a gradient is one column of pixels stretched, a tile one small picture. What costs memory is
the theme's art over the wallpaper's bottom (Daylight's: 344 KB in the server), and that is left out, and never
read, when less than 14 MB of fast RAM are free as the session starts: a 16 MB machine; one of 24 MB has about 18 MB
free then. On such a machine the source pixels of a theme's tile are given back once the server has it, and read
again when the screen's size changes; elsewhere they are kept, so a new size does not read the theme again. A picture the user chooses in Settings is as large
as the screen on any machine: the user's choice. Nothing checks the 16 MB minimum: the session starts on less.)

## 13. Packages and sizes

| Package | Holds | Budget on disk |
|---|---|---|
| `zenith` | displayd-zenith, `/etc/svctab.d/zenith`, the session, `zenith-notify`, settings, the three themes, the icon set, Go Medium/Bold/Mono | 900 KB |
| `zenith-files` | the file manager | 80 KB |
| `zenith-view` | the picture viewer | 80 KB |
| `zenith-edit` | the text editor | 70 KB |
| `zenith-player` | the media player (D78, docs/d78-media.md; named `zenith-play` here first; MP3 a separate `zenith-mp3` if feasible) | 70 KB |

The base system grows only by the svctab drop-in reading in `boot` (about 300 bytes) and, in `ttf2font`, by the grey
output (about 1.5 KB; `ttf2font` is loaded only to make a cache).

## 14. Performance targets (measured per stage; emulator figures labelled; real-hardware figures dated)

| Action | Target, 68030/50 + Zorro III card | 68040/060 |
|---|---|---|
| a key into a field to its glyph on the card | under 20 ms | under 10 ms |
| a menu opening | under 60 ms | under 30 ms |
| a new window shown (files, a folder of 100 entries) | under 300 ms | under 150 ms |
| a list scrolled one row | within a frame | within a frame |
| a theme switch at 1024 x 768 | under 1 s | under 0.5 s |
| a window drag | outline on Zorro II; whole window at 25 fps or better on Zorro III | 50 fps |
| a JPEG thumbnail (a 1600 x 1200 photo at 1/8) | under 0.5 s | under 0.2 s |

Costs counted by `DPY_STAT` (grown with deep counters: pixels blended, bytes pushed to the card) so the tests check
the *amount* of work for an action, which is the same in an emulator as on hardware.

## 15. Tests

| Part | Test | What is compared |
|---|---|---|
| deep drawing, push, dither | `tools/deep-host-test.sh` (PC; stage 1) | every primitive against a plain model, pixel for pixel; each card format's bytes; nothing written outside |
| PNG | `tools/png-host-test.sh` (PC; stage 1) | every colour type, bit depth, interlace, `tRNS`, made by Python's PIL and zlib, decoded exactly; damaged and hostile files refused with a reason |
| JPEG, BMP, .info | host tests (stages 9-10) | against PIL's decode within 2 levels a gun (JPEG), exactly (BMP); scaled decode against PIL's reduce |
| grey fonts | `ttf-host-test.sh` grown | coverage sums per glyph against the 1-bit raster within a tolerance; the cache file's format; stale stamps |
| the classic path unchanged | every existing desktop test (dpy, rtg 32/16/pi, card, zdesk, zine-guest, dlogin, show, files) run on both builds | pixels; the base build's size unchanged (`usize-test`) |
| the deep server | `tools/zenith-test.sh` (FS-UAE: `dpytest -fb` pretend cards at 32 and 16 bits, the pretend Pi; stage 2 on) | RGB fills, blended fills, ARGB images, nine-part pictures, smooth text, shared images, a theme switch, the overlay band of a shadow, pixels read back with `dpytest peek` |
| the Picasso II+ | `tools/card-test.sh` grown (stage 7) | the desktop at 16 bits on the emulated card, Zenith's screenshots |
| the drop-in | `tools/svc-test` case (stage 2) | `/etc/svctab.d/zenith` names the server; a missing program skipped; the base line without it |
| the look | `zenith-test.sh look` | each theme at 1024 x 768: screenshots kept (`OUT/zenith-THEME-*.png`), probes on widget edges (grid), contrast computed from the theme files |
| programs | one FS-UAE script each (stages 9-14) | the window's pixels at known places after keys and clicks (`CON_INPUT`), files on the disk after a drop |

## 16. Build order (stages, my own hours)

| Stage | What | Hours |
|---|---|---|
| 1 | Foundation, host-only, no ABI: `deep.c` (deep bitmap: fill, blended fill, copy, smooth mask, ARGB image, nine-part, pens to RGB, push to every card format with the pointer, 8-bit dither) and `display/img/png.c`, with their PC tests | 8 |
| 2 | The `ZENITH` build of displayd; `/etc/svctab.d/` in boot; the protocol additions (claims + frozen commit first); classic clients on the deep screen; `zenith-test.sh` | 14 |
| 3 | Grey fonts: `ttf2font -a`, `ZAF1`, the font table, `O_RTEXT`, `DPY_TEXTW`; Go Medium/Bold/Mono | 9 |
| 4 | Frames from pictures, the overlay band (shadows, round corners), `DPY_WM_STYLE2`, the theme parser, the ARGB pointer | 11 |
| 5 | `libzt`: widgets, layout, theme drawing with the flat fallback; a widget gallery program for the tests | 16 |
| 6 | The `zenith` session: window manager, panel, launcher, notifications, wallpaper | 16 |
| 7 | The Picasso II's 16-bit mode in `card/cirrus.c`; the emulated card at 16 bits in the tests | 6 |
| 8 | The three themes and the icon set: artwork (original, from vector sources), screenshots for the partner | 14 |
| 9 | `zenith-files` (with drag and drop's protocol, thumbnails, .info icons) | 18 |
| 10 | `zenith-view`, JPEG and BMP, the picture library shared with `show` | 12 |
| 11 | `term`'s deep path | 4 |
| 12 | `zenith-settings` | 9 |
| 13 | `zenith-edit` | 12 |
| 14 | `zenith-play`; the MP3 measurement and, if the partner says yes, the decoder | 12 (+10) |
| 15 | Audit, sizes, the hardware session (the PiStorm) | 6 |
| | **Total** | **about 167 (177 with MP3)** |

Stages 1-6 are the usable desktop (about 74 hours); each stage is merged and tested before the next (one helper at a
time). Later, measured first: the card's BitBLT for moves on Zorro II, `WF_DOUBLE` for classic windows at 2x, D13's
library stage for libzt, the 14-bit sound output.

## 17. Self-review

| # | Finding | Fix in this revision |
|---|---|---|
| 1 | The first draft put the deep code into the one `displayd` (about 8-12 KB more for every desktop, also the stock A1200's) | a second build (`ZENITH`), the precedent of `displayd-nortg`; the base build's size checked equal |
| 2 | A second build needs a way to be started: svctab is a config file (never overwritten) and packages have no scripts | `/etc/svctab.d/` drop-ins: the package owns its file; an older boot ignores the folder (safe) |
| 3 | 32 bits inside costs twice the memory of 16 on a 16-bit card | kept: one copy of every routine, exact blending; the 16 MB minimum holds; if stage 2's measurements on the Pi at 1920 x 1080 (8 MB) hurt, a 16-bit inside is a stage-2 option with its own measured cost |
| 4 | Smooth text per pixel would be slow on an 030 | text on a known background uses 16 premixed colours (a look-up a pixel); per-pixel blending only over pictures |
| 5 | The rasteriser in the server would grow it and run the FPU-less maths in the server's loop | D51's split kept: `ttf2font -a` writes a cache; the server reads coverage |
| 6 | Shadows and round corners break "each pixel once" painting | an overlay band painted after the opaque regions, clipped; shadows twice, all else once |
| 7 | Theme parts uploaded by every program waste memory | shared images owned by the window manager, found by name |
| 8 | Ids of shared images could point at a new image after a theme switch | ids never reused in a server's life; a stale id draws nothing |
| 9 | Zorro II's write speed makes whole-window drags slow | outline drags on Zorro II by default, damage only; the card's BitBLT a measured later step |
| 10 | D66's whole-picture scale blurs nothing but makes Zenith blocky at 2x | Zenith sets 1x and scales its metrics, fonts and `@2x` parts; classic windows small at 2x is an open item |
| 11 | Menus: in-window bars would make two menu systems (guests use the panel) | one system, `DPY_MENU`, shown by the panel; right button anywhere as on the Amiga |
| 12 | The widget kit duplicated in each program | static with `--gc-sections`, programs ZEX2; D13's library stage later, measured |
| 13 | MP3 promised without measurement | measured in stage 14; the partner decides; video only CDXL/ANIM |
| 14 | 8-bit cards (the Picasso II's default today) | the deep path dithers to a fixed palette that holds the themes' colours; the partner may prefer the classic desktop at 8 bits (question 3) |
| 15 | A client could exhaust fast RAM with images | `imgmax` a client (4 MB default), `-ENOMEM` past it; the screen and kept copies budgeted |
| 16 | D60 (full protection): the deep screen and images are the server's own fast RAM, the card's picture its granted pages (as D65 today) | no new kernel door; the tests run the `mmu` setup on the deep server too (stage 2) |
| 17 | `files`, `show` and `term` exist: new programs beside them would be side paths | `term` grows a deep path (one terminal); `show`'s decoders move into the shared library; `files` and `show` stay as the classic desktop's (they run on Zenith too); Zenith's file manager and viewer are new windows over the same libraries and the same open rule |
| 18 | The ttf2font change touches the base package | about 1.5 KB to a program run only to make a cache; said in section 13 |

## 18. Stage 1, as built (2026-12-13, branch `d70-design`, on the PC)

Built host-only, as the plan's stage 1 says: nothing is linked into a program yet, no number is claimed, no frozen
interface changes, and the base `displayd.zx` is byte for byte the one built before (105,732 bytes, compared).

- **`display/server/deep.c`, `deep.h`** (the deep bitmap): `dp_fill`, `dp_blend`, `dp_xor`, `dp_copy`, `dp_glyph`,
  `dp_mask` (with `DP_NOBG`), `dp_mixinit`/`dp_mixset`/`dp_cov` (4-bit coverage; on a known background the 16-mix
  table, else a blend), `dp_from_rgba`, `dp_image` (global opacity), `dp_nine`, `dp_planar` (pens to RGB), `dp_pal8`,
  `dp_index8` and `dp_put` (every Picasso96 format the server draws, the ARGB pointer of up to 32 x 32, D66's scales,
  the 8-bit fallback). The rounding rule `dp_mul` (round(x k / 255) without a divide) is exact for every pair; red
  and blue are blended in one 32-bit multiply. No 64-bit multiply or divide (objdump checked: `mulsl`, `divull`
  32-bit forms only). **Size (68k, measured):** 7,672 bytes at -O2, 4,590 at -Os. Picasso96's format numbers moved
  from fb.c into fb.h so both files use one list (no code change).
- **`display/img/png.c`, `png.h`** (the PNG decoder): as section 6; rows unfiltered as they are inflated (never the
  whole compressed stream in memory); every chunk's CRC and the zlib Adler-32 checked; a file cut inside the picture
  gives the rows it has and `PNG_CUT`; an index past the palette is opaque black. **Size (68k, -Os, measured):** 4,008
  bytes of code and a 1 KB CRC table, plus miniz's tinfl (7,752 bytes, the code gzip and zup link). Work memory:
  the inflater, its 32 KB window and two rows.
- **Tests (the PC, AddressSanitizer and UBSan), in `tools/check.sh`'s host list:**
  - `tools/deep-host-test.sh`: 6,229 checks, every operation against a plain model pixel for pixel (6,000 random
    operations on a 157 x 61 bitmap), the rounding rule for all 65,536 pairs, the 8-bit palette (pens exact, every
    palette colour exact, the dither's mean within 9 of the colour), 1,200 pushes into 13 formats at 6 scales with and
    without the pointer and the row buffer, the bytes around the card's rectangle untouched: passed.
  - `tools/png-host-test.sh`: `tools/mkpngs.py` writes 400 pictures with its own encoder (every colour type and depth,
    random filters per row, Adam7, IDAT split at random places and empty ones, tRNS of every kind, palettes shorter
    than the depth allows, indices past them), 6 written by PIL, 13 damaged files each refused with its own reason
    (signature, IHDR not first, CRC, too big, memory, kind, missing palette, filter, unknown critical chunk, no IDAT,
    split IDAT, Adler-32); then 20,000 mutations (bytes flipped, CRCs made right again half the time, cut short):
    3,593 checks passed, no crash, no memory kept.
- **The system's tests** (FS-UAE, fast mode, 2026-12-13): dpy-test, rtg-test, zdesk-test, zine-guest-test, zup-host-test,
  zpkg-test and rtg-host-test passed; card-test's `mmu` part timed out at boot once with six emulators running and
  passed on its own run (all three parts), with displayd's image byte for byte unchanged.
- **Found while building:** the 8-bit fallback's grey ramp first missed the cube's own greys (51, 102, 153, 204), so
  those exact colours were dithered; the ramp now holds both (30 levels). Section 17's item 15 gains a rule for stage
  2: an `IMG_ARGB` upload is checked (each gun at most its alpha) or clamped, since `over` assumes it (a bad pixel
  would only change colours, never write outside, but the server must not trust it).

## 19. Questions for the partner (each with what is done meanwhile)

1. **The three looks:** the colours in 9.3 are a first proposal; the screenshots of stage 8 are the moment to say
   yes or change them. Meanwhile: as written.
2. **Names of the themes** (Daylight, Heritage, Undercity) and the programs' names (`zenith-files` ...): working names,
   one place to change. Meanwhile: as written.
3. **8-bit cards:** Zenith dithered at 8 bits, or the classic desktop there? Meanwhile: dithered (it costs nothing
   extra to keep both). Answered (the main session, for the partner): dithered; built in stage 7 (23.2).
4. **MP3:** wanted only if it plays in real time on the partner's machines? Meanwhile: measured in stage 14.
5. **The menu place:** the panel at the top with the right button (Amiga-like, proposed) or a menu bar inside each
   window? Meanwhile: the panel.

## 20. Stages 2 and 3, as built (2026-12-13, branch `d70-stage2`)

### 20.1 The protocol (claimed and frozen first)

Commit "Zenith's protocol numbers claimed and frozen": `DPY_CAPS` 25 (`struct dpycaps`, 24 bytes), `DPY_FONT_FREE` 28,
`DPY_TEXTW` 29, `DPY_FONT`'s a[2] `DPYFN_LOAD`/`DPYFN_SMOOTH` (the shared font table, ids 2-17), `DPYFF_SMOOTH`,
`IMG_ARGB`, `O_RFILL` 7, `O_RTEXT` 8, `O_RIMAGE` 9. Reserved for stages 4-5, frozen when built: 26, 27, 30, 31,
`O_NINE` 10, `DPYS_THEME` 2, `EV_ENTER` 13, `DPYCAP_SHARED`. Not claimed: `DPY_DND` 48, `EV_DROP` 12 (stage 9).
Correction to 4.5: a server answers an unknown request `-ENOSYS` (displayd's rule since D38; the window manager's
client gets `-ENOENT`, measured), not `-EINVAL`: a client takes any error from `DPY_CAPS` as "no RGB".

### 20.2 The drop-ins: the two reviews

Two reviewers were given section 4.2 and the code only (boot.c, svc_line, svc_sys, svctab, zf_reserved, init's
/etc/daemons reader, the frozen rules). Both found the base mechanism sound (registering a port again replaces its
program and nice; boot reads svctab before init) and the section incomplete. Their findings and what was done:

| Finding (reviewer) | Done |
|---|---|
| a drop-in could replace `disk`, `fs` (the root's server restarts with the wrong program: a panic) or `net` (A, B) | refused by name: `disk`, `fs`, `fs.*`, `net` |
| a drop-in adding ports would fill the kernel's 12 service slots (mounts then fail) (B); allow new ports (A) | the stricter choice: only a port already registered (svctab's) is changed; adding one is a later growth |
| zup's `NAME.zup-new`, `NAME.new`, `NAME.save` and editors' backups would be read (`.save` kept Zenith on after a removal) (A, B) | only names of 1-15 letters, digits, `-`, `_` (run-parts' rule); others said and skipped |
| readdir order is not name order (A, B) | unsigned byte order, a pass a file (no list kept), at most 8 files, the 9th said |
| "missing program" undefined; `@` built-ins privileged (A, B) | `/` paths only; the first word must be a plain file with an execute bit |
| anyone who can write the folder gets a root program at boot (A, B) | folder and files root's, not writable by group or others (init's /etc/daemons rule) |
| a FIFO or a link to a tty would block pid 1 for ever (B) | lstat first: plain files only, links not followed |
| a file over 2 KB is cut silently, a cut line can register (A, B) | a drop-in over 2 KB is not read; svctab's own cut is said and its partial line dropped (in zup's reader; boot's reader unchanged: no room) |
| a nice of 200 wraps to -56 (B) | -20..19, else the line is skipped |
| a live `zup -r zenith` leaves the kernel naming a removed program until a reboot (B) | zup applies svctab and the drop-ins again after a live transaction |
| messages on console 1 only (zdesk covers it) (B) | also into the kernel's log (`dmesg`) |
| recovery when the program exists but fails (A, B) | the kernel gives `display` up after 5 ends in 60 s and init falls back to the text login; the user comments the line out (the drop-in is a config file, kept through updates) or removes the package (man/init.txt) |
| a package may own only its own drop-in (B) | mkzup refuses any other path under `/etc/svctab.d/` |
| the cost is more than 300 bytes (A: 300-450, B: 600-900) | measured: boot and the kernel 0 bytes (unchanged); init +2,728 bytes, zup +3,380 on disk |

Tests: `tools/svc-test.sh td` (FS-UAE): every rule above, the last line's nice seen in `ps`, the messages in `dmesg`.

### 20.3 The Zenith build (stage 2)

- **Two builds, one source.** `make` builds `displayd-zenith.zx` from the same files with `-DZENITH` and `deep.c`
  (Makefile `DPYDZOBJS`); every Zenith line is inside `#ifdef ZENITH`. `displayd.zx` and `displayd-nortg.zx` are byte
  for byte the ones built from `main` before this branch (`cmp`, 2026-12-13: 105,732 and 80,616 bytes), and
  `tools/zenith-test.sh` checks that the base server's symbols hold none of Zenith's functions.
- **The deep screen.** On a card record or a driver's picture of 15-32 bits (`deep_next`), `scr` is a `DEEP` (32)
  bitmap in fast RAM; every `bm_*` drawing function has a deep branch (pens through `pen_rgb[16]`, made from the
  palette by `deep_pens`), kept copies are deep (their budget 4 MB instead of 2), the push is deep.c's `dp_put` with
  the pointer made ARGB from its two planes. `O_XLINE` on a deep screen xors with pen 0's colour xor the pen's (white
  if they are equal), so a cursor shows the pen's colour over pen 0 and goes away when drawn again. A change of the
  pens' colours on a deep screen draws every window again (`win_screen`: the kept copies held the old colours).
  8-bit pictures (the Pi's CLUT, the Picasso II's driver) stay on the pens' path: the 8-bit dither (4.3) is not wired
  yet (stage 7, with the Picasso II's 16 bits).
- **The requests and orders** of 20.1 in `displayd.c` and `win.c`: `DPY_CAPS` (RGB, alpha and smooth fonts only on a
  deep screen), `IMG_ARGB` uploads (each gun clamped to its alpha, 1-2048 x 1-2048, 4 MB a client and 8 MB for all, from malloc: a process has 16 memory regions),
  `O_RFILL`, `O_RTEXT`, `O_RIMAGE` (skipped on a screen that is not deep, as the base server skips them), `O_IMAGE` of
  an ARGB image blended; the font table's requests (20.4).
- **libdisplay** grew `dpy_caps`, `dpy_fontload`, `dpy_fontfree`, `dpy_rtextw`, `dpy_rfill`, `dpy_rtext`, `dpy_rimage`,
  `dpy_image_argb` (unused by today's clients: `--gc-sections` keeps them out of their files).
- **The package `zenith`** (tools/mkzup.py): `/sbin/displayd-zenith`, `/etc/svctab.d/` and the drop-in
  `/etc/svctab.d/zenith` as a config file, depending on `desktop`; never staged on an image.
- **deep.c changed once:** `dp_cov` on a known background leaves a pixel of no coverage as it is (the text's box is
  filled first), so a glyph's empty corner never covers its neighbour's ink (found while building the font path;
  the PC test's model follows).

### 20.4 Smooth fonts (stage 3)

- **`ttf.c`'s `ttf_grey`:** the outline's lines times 4 (shifted to the ink's first column so they stay in 16 bits),
  then the same `crossings()` as the 1-bit picture: 4 sample rows and 4 sample columns a pixel, coverage 0-16 stored
  0-15; no dropout rule (a thin stroke is faint). `ttfont.c`'s `ttf_zaf` lays a size out as D51 does (the baseline on a
  whole line), square pixels, and writes ZAF1 (`display/ttf/zaf.h`, frozen in its own commit). `ttf2font -a`.
- **Checked on the PC** (`tools/ttf-host-test.sh`): 22 sizes 6-48 written and passed by the reader's check; each
  glyph's coverage within 12 % of the 1-bit ink in all (measured 0 %); against FreeType's unhinted grey at 14 and 24
  lines the coverage differs by 9 % and 5 % of FreeType's ink; 3,000 damaged files refused or read inside.
- **The server's font table** (font.c): 16 fonts shared by every client; a client holds a font once; the Amiga font
  of a name wins (bitmap, D38's reader), else the TrueType one, smooth when asked on a deep screen (`ttf2font -a`
  run when the cache is missing or stale, as D51), else in one bit (D51's cache). `font_rrun` draws any font in RGB:
  bitmap fonts (the 8 x 8, the desktop's font, the table's) through a 1-bit mask (`dp_mask`), smooth ones glyph by
  glyph (`dp_cov`): on an opaque background the box is filled once and each covered pixel is a look-up in the 16
  mixes, over a picture each covered pixel is blended. A code point the smooth font lacks is the 8 x 8's.
- **Gamma:** one table for now (`gamma_aa`, 1/1.2); the light and dark tables of section 5 come with the themes.
- **Measured:** the cache's files for go are 14 KB at 12 lines, 16.5 KB at 14, 27 KB at 20, 35 KB at 24, 55 KB at 32
  (191 glyphs: the shipped go.ttf is cut to Latin-1 and a few symbols, so no Greek or Cyrillic yet); `ttf2font -a`
  takes 4.1 s at 12 lines and 10.6 s at 32 on the emulated 68020 (an emulator's figure; once a size).

### 20.5 The first visible proof, the review, the cost

- **The proof** (`tools/zenith-test.sh`, FS-UAE, an A1200 with a 68EC020 and 8 MB of fast RAM): the test image
  gets `/sbin/displayd-zenith` and the drop-in as the package gives them; `zenproof` (display/test/zenproof.c, not a
  command of the system) makes a pretend card, becomes the window manager and draws `tools/zenscene.py`'s scene on
  the desktop's window: a gradient wallpaper, a translucent panel, two windows with soft shadows (grey + alpha PNGs)
  and rounded corners (pictures with 16 samples a pixel), a folder list (palette PNGs with tRNS, RGBA PNGs), smooth
  Go Regular at 12, 14, 20, 24 and 32 lines on plain colours and over pictures, a picture at two opacities, glass.
  The card's bytes are dumped and compared with the model in `tools/zenscene.py` (written from deep.h's formulas,
  the pictures read by PIL, the fonts from the image's own ZAF1 files): **every one of the 480,000 pixels equal, at 32 bits (A8R8G8B8) and
  at 16 (R5G6B5)**, the pointer's 20 x 20 left out (2026-12-13). The screenshots are the card's own pixels at true
  size (`OUT/zenith-800x600-32.png`, `-16.png`).
- **Memory found on the way:** a process has 16 memory regions (`NREG`); the first build took each deep bitmap from
  `SYS_memalloc` and ran out after five pictures ("no memory" with megabytes free): deep bitmaps now come from
  malloc, which packs them. In the 8 MB test machine the pretend card itself sits in fast RAM (1.9 MB at 800 x 600 x
  32), so the scene is 800 x 600 at both depths; a real card's memory is its own.
- **Classic programs on the deep screen:** `tools/rtg-test.sh` with `ZENIX_ZENITH=1` (the same 60 checks, every
  peeked pixel of the classic client's windows, at 32 and 16 bits and on the pretend Pi) passed with displayd-zenith.
- **The independent code review** (a reviewer given the diff only) found two bugs and some risks, all fixed: the
  8 x 8 stand-in in a smooth run drew outside its clip's rows; libdisplay placed the second 200-byte piece of a
  smooth text by the 8-pixel width past 255; a glyph whose ink reaches left into a clip from a pen right of it was
  skipped; one client could take all 16 fonts (now 8 a client, -ENOSPC) and smooth sizes under 4 spawned ttf2font
  in vain; ARGB pictures had no limit for all clients together (now 8 MB, and `imgmax` says what is left); a smooth
  size that cannot be made now falls back to the 1-bit font, and a glyph that cannot be drawn is left out instead of
  failing the size; a palette change on a switch to a deep screen drew everything twice; zup re-registered services
  after every live transaction (now only when one changed svctab or a drop-in); a program path past 80 bytes was
  checked truncated; the pointer's ARGB picture was rebuilt for every band (now cached); `DPYFN_LOAD` without a name
  answered font 1. Found by the proof's model and fixed: where two glyphs' boxes overlap, the second's mix replaced
  the first's ink; a covered pixel that is not the background is now blended over (`dp_cov`), so the table is only a
  shortcut and the result is exact.
- **Sizes (68k, measured, files on disk):** displayd-zenith.zx 127,004 bytes against displayd's 105,732 (+21,272,
  +20 %); in memory 165,444 against 138,252 (the code, the 5 KB RGB text mask, the font table); the base displayd,
  displayd-nortg and boot unchanged byte for byte, the kernel unchanged. ttf2font 26,648 against 23,796 (+2,852:
  `-a`, `ttf_grey`, `ttf_zaf`); init 16,984 against 14,256 (+2,728) and zup 65,948 against 62,568 (+3,380) for the
  drop-ins; zenproof (a test program, not shipped) 28 KB.
- **Text speed** (FS-UAE's 68EC020 at 14 MHz, the E-clock; **an emulator's figures**, the same machine for all, a
  line of 43 glyphs of Go 14 drawn and pushed to an 800 x 600 card, each line its own batch; "net" subtracts an
  empty batch's round trip, 2.1 ms, and divides by 43):

  | Text, Go 14 unless said | Base displayd (pens), 32 bits | Zenith, 32 bits | Zenith, 16 bits |
  |---|---|---|---|
  | sharp 8 x 8 (`O_TEXT`, a terminal's) | 1.17 ms a glyph | 0.96 | 1.27 |
  | sharp, the desktop's font (`O_TEXT`, D51's 1 bit: today's desktop text) | 1.32 | 1.23 | 1.99 |
  | sharp, the table's 1-bit font in RGB (`O_RTEXT`) | - | 1.26 | 2.00 |
  | **smooth on a plain background** (`O_RTEXT`, the 16 mixes) | - | **0.72** | **1.13** |
  | smooth over a picture (`O_RTEXT`, bg alpha 0: a blend a covered pixel) | - | 1.47 | 1.73 |

  So smooth text on a plain background (labels, lists, menus, titles: nearly all text) costs less than today's
  sharp desktop text (0.72 against 1.32 ms on the same 32-bit card: its box is filled once and only covered pixels
  are written, where the 1-bit path writes every pixel of every row), and smooth text over a picture costs about as
  much (1.47). Each figure includes the push into the card; at 16 bits the push's packing costs more. The 68EC020 at
  14 MHz is far below Zenith's minimum (a 68030 with 16 MB, section 12): these are the emulator's relative figures,
  for the comparison only; a real 030/060 with a card is to be measured.

### 20.6 What is left (stages 4 onward, and from these two)

- **The 8-bit fallback** (the dither of 4.3) is in deep.c but not wired: an 8-bit card picture stays on the pens'
  path (stage 7, with the Picasso II's 16-bit mode).
- **Gamma by theme** (light and dark tables) and the frames, shadows, shared images, pointer and theme events of
  stage 4 (`DPY_IMAGE_NAME`, `DPY_IMAGE_FIND`, `DPY_WM_STYLE2`, `DPY_POINTER2`, `O_NINE`, `DPYS_THEME`: numbers
  reserved); `EV_ENTER` (stage 5).
- **The kept-copy budget** is a fixed 4 MB on a deep screen; the `zenith-keep` setting (4.3) is not built.
- **Fonts:** the shipped go.ttf is cut to Latin-1 and a few symbols, so the smooth cache holds no Greek or Cyrillic
  yet; Go Medium, Bold and Mono (5.4) are not added. Code points past 255 a smooth font lacks are the 8 x 8's.
- **Scale:** D66's scale enlarges the deep screen too (the pens' rule); Zenith's own 1x-and-crisp scaling (4.7) is
  a later stage.
- **zenith-test's size:** 800 x 600 at both depths in the 8 MB test machine (the pretend card is in fast RAM);
  1024 x 768 runs on a real card or the Pi.
- **Real hardware:** none of this has run on a real card or on the PiStorm.

## 21. Stages 4 and 5, as built (2026-12-14, branch `d70-stage4`)

### 21.1 The protocol (frozen first)

Commit "frames, shadows, themes and the kit's protocol frozen (before the code)": `DPY_IMAGE_NAME` 26 and
`DPY_IMAGE_FIND` 27 (shared images by name, `DPYIMG_NAME` 32), `DPY_WM_STYLE2` 30 with `struct dpystyle2` (76 bytes,
`DS2_CENTRE`), `DPY_POINTER2` 31, `O_NINE` 10 (`NINE_HOLLOW`), `EV_SCREEN`'s `DPYS_THEME` 2 and `EV_ENTER` 13, all
behind `DPYCAP_SHARED` 8 (docs/frozen-interfaces.md). Choices made there against 4.5-4.6's sketch:

- **`O_NINE` has an opacity word** (11 words), whose bit 8 `NINE_HOLLOW` leaves the middle out (a focus ring, a
  frame), and it draws only ARGB images (a planar one: nothing).
- **The frame is opaque but for its four corner squares** (`rtop`, `rbot`, each at most the inset on its side, so a
  corner never reaches the inside); the frame's picture is written as it is there (one write a pixel, no blend). The
  corners and the shadow are the **overlay band**.
- **A stale shared id draws nothing** and is no error; an id once named is never given to another image while the
  server runs (a bitmap of 8 KB: 65,536 ids), so "never another image" holds even after the 16-bit counter wraps.
- **The gamma is a theme's number** (tenths, 1.0-3.0) and the server holds the 21 tables, made once by a script
  (`font.c`): no floating point in the server. 1.2 (the stage-3 table, unchanged) without a manager's.
- **Every `DPY_WM_STYLE2` sends `DPYS_THEME` before the exposes**, and drops the kept copies (every program draws
  its inside in the new theme). The manager's end puts `DPY_WM_STYLE`'s frames back and tells everyone again.
- **`EV_ENTER` goes to every window's program** (no flag): a classic program ignores an event type it does not know
  (checked: zine's guest, lua, zdesk, show switch on the type).

### 21.2 The server (displayd-zenith only)

- **Painting with an overlay band, revised from 4.6.** 4.6 had the painter blend the band after the opaque regions.
  That breaks as soon as a program draws into a window lying under another's shadow (its drawing would replace the
  shadow, and a blend-again would darken the pixels it did not touch) or scrolls with `O_COPY` (copying the shadow
  along). Built instead: **the screen's bitmap never holds a shadow or a see-through corner.** The visible regions
  are cut only by the opaque parts, every program draws as before, the kept copies stay plain; the band is blended
  **at the push** (`deep_put`, draw.c): a band of at most 32 lines that meets an overlay is copied into a scratch
  buffer (a screen's width x 32 lines, 100 KB at 800 pixels), each window's shadow and corners are blended there back
  to front where no higher window's opaque part is (`ovls`, worked out in `calc_vis` with the visible regions), and
  the scratch goes to the card. The pointer is drawn the same way already (D61). Cost: only damaged rows that meet a
  band are blended, and each such pixel once per push; a change's damage (`paint`'s rectangle) is pushed whole, so a
  shadow that moves is redrawn where it was and where it is.
- **Frames from pictures** (`frame_paint2`, win.c): the frame's picture as a nine-part (`dp_nine2`, `DPN_COPY`) over
  the frame but its inside; the title in the manager's font (a smooth font of the table, the theme's `font-title`),
  centred or after the left gadgets, cut to whole characters (`font_rfit`), blended over the bar; the gadgets in three
  states. Without a picture: the flat colour. `win_at` knows the title bar's height and the gadgets' pictures.
- **Gadgets under the pointer and pressed** (`hover`, displayd.c): the frame part under the pointer is followed on
  the deep screen and its gadget drawn in its hover or pressed picture; only its rectangle is painted again.
- **`EV_ENTER`**: the window whose inside holds the pointer is followed at each move; the old one is told it was
  left, the new one entered (not during a drag or a manager's pointer grab).
- **The theme's pointer** (`DPY_POINTER2`): up to 32 x 32 ARGB, copied (4 KB), its hot spot used for the card's
  picture and the kernel's; a guest window's own pointer still wins; the manager's end gives the classic one back.
- **`dp_nine2`** (deep.c): the nine-part with the modes `DPN_COPY` and `DPN_HOLLOW`, and a fast path for one source
  column (a nine-part's edges and middle are usually one pixel wide: a fill, or one blend value, a run), checked by
  `tools/deep-host-test.sh` (both modes against the model).
- **Images**: 256 of them in the Zenith build (48 in the base: a theme's parts and its icons besides the programs').

### 21.3 The theme folder

`/usr/share/themes/NAME/` (a user's own `~/.config/zenith/themes/NAME/` first; not 7.2's
`/usr/share/zenith/themes`: a package's paths are at most 55 bytes). Shipped: `daylight`,
`heritage`, `undercity`, drawn by `tools/mkthemes.py` (every picture from shapes and numbers, noise from a fixed seed;
the script and its output are committed: `display/zt/themes/`). The user's choice: `~/.config/zenith/settings` (else
`/etc/zenith`): `theme NAME`, `scale 1|1.5|2`.

- `theme`: one-system settings lines. `name` (shown), `dark yes|no`, `gamma 1.0-3.0`; the colours by role
  (`#RRGGBB`): `desktop window text text-dim accent accent-text select select-text field field-text border panel
  panel-text title-active title-inactive title-text title-text-inactive danger ok warn shadow group`; `classic` and 16
  colours (the pens of classic programs and guests); metrics: `unit` (pixels), `control`, `pad`, `gap`, `row`,
  `scrollbar` (units), `radius` (pixels); the frame: `frame L T R B`, `title` (the bar's lines), `corners TOP BOTTOM`,
  `title-centre yes|no`, `title-pad`, `shadow L T R B` (the shadow's extent; a line whose value starts with `#` is the
  colour), `gadget close|min|zoom left|right N`, `gadget-y`; fonts: `font-ui|bold|title|mono|small|head NAME SIZE`
  (the table's names: an Amiga font first, then the .ttf); `pointer-hot X Y`; `wallpaper gradient #TOP #BOTTOM` or
  `wallpaper tile FILE.png`; for each part `inset NAME L T R B` (its nine-part insets at 1x) and `outset NAME N` (drawn
  N pixels round its control: a focus ring).
- `NAME.png` in the folder and `2x/NAME.png` (scale 2; `@` is not allowed in a package's paths): the 52 parts listed in `zt_partname` (display/zt/theme.c): the
  frames, shadows and gadgets, buttons (normal, hover, pressed, disabled, default and its states), fields, the list,
  the group card, menus, the focus ring, check boxes and radio buttons with their hover pictures, the scroll bar, the
  slider, the progress bar, tabs, rows. A missing part is drawn from the colours (a fill and a 1-pixel edge).
- `pointer.png` (and `2x/pointer.png`), `wallpaper.png` for a tile.

The format is frozen when the package first ships the themes (stage 8 adds the icon set and may still grow it).

### 21.4 The widget kit, libzt

`display/zt/` (zt.h, zt.c, theme.c), linked into each program: the widgets of 8.2 that stages 4-5 need: boxes (rows,
columns, a group card), labels, headings, buttons (default, disabled), check boxes, radio buttons (groups), one-line
text fields (UTF-8, the cursor kept in view, Left/Right, Ctrl-E/K/U, Backspace, Del, Return; Ctrl-A chooses the whole
text, which typing replaces: section 31), lists (virtual: a
callback gives row i; rows, a selection, its own scroll bar with a thumb to drag and pages), a scroll bar, sliders,
progress bars, tabs (pages as children), separators, spare room. Layout on the theme's grid: a box stacks its
children with the gap, `ZWF_GROW` children share the spare room, `ZWF_FILL` take the box's breadth; the window's
margin is two pads. Hover (motion while inside, `EV_ENTER` when left), pressed (only while the pointer is on it),
keyboard focus (Tab and Shift-Tab, Space, Return for the default button, arrows in lists, sliders and tabs; a focus
ring from the theme). Text: the theme's six fonts from the server's table, smooth; on a plain background with an
opaque background (the server's fast path), on pictures blended. Menus: `zt_menu` gives the window's menus to the
server (`DPY_MENU`), picks come back to `w->menu`; the panel that shows them is stage 6's. A theme change
(`DPYS_THEME`): the theme read again, the parts found, the fonts loaded, every window laid out (a window that needs
more room asks for it) and drawn. Scale (D66, 4.7): the theme's metrics and fonts times 1, 1.5 or 2, the `2x/`
pictures at 2; the frames, shadows and gadgets stay at 1x on every scale for now (`struct dpystyle2`'s gadget
places reach 127 pixels: a 2x frame needs a later, grown struct). On a server without `DPYCAP_SHARED` the kit draws flat with the
nearest pens and the desktop's font.

### 21.5 The proof, the costs, the sizes

- **The proof** (`tools/zt-test.sh`, FS-UAE: an A1200 with a 68EC020 and 8 MB of fast RAM, a pretend card of 800 x 600
  at 32 bits; `ZT_BIG=1` the same at 1024 x 768 on an A4000 with a 68020 and 32 MB of Zorro III RAM): `ztgallery`
  (display/test/ztgallery.c, not a command of the system) is the window manager and a kit program at once. **The check
  scene**: two windows without titles, the front one active, an empty button in each, on the plain desktop, dumped
  with the pointer away, the front button under the pointer, pressed (focus ring), let go, again after a full
  redraw, then after live switches to Heritage and Undercity: every pixel of the card equals `tools/ztmodel.py`'s
  model (numpy, written from deep.h's formulas and the frozen rules, reading the theme's own files), the pointer's
  40 x 40 left out. Also checked: `EV_ENTER` (the pointer leaves the window in one step: only `EV_ENTER` can unhover
  the button), menus (the kit's `DPY_MENU`, read back as the panel will with `DPY_WM_MENUGET`, a pick back as
  `EV_MENU`), every theme switch naming its parts and the kit finding them. **The gallery**: three windows with every
  widget, a dump per theme (the screenshots).
- **Found by the model and fixed**: a theme value `#RRGGBB` was read as a comment (every colour was Daylight's
  built-in one); `shadow` (a colour and the shadow's extent) was taken for the colour; `outset` read the wrong word
  (focus rings drawn inside their control); Undercity's frame picture had no middle row (its sides undrawn: a
  frame without a middle row or column is now refused by the publisher, the flat colour instead); numpy masks added
  together passed 1 where two edges met (white corner pixels in two themes).
- **The independent code review** (a reviewer given the diff and the design only) found, all fixed: an 8-bit
  `DPY_CARD` left frames from pictures on and undrawable (the server now turns them off and tells everyone; a
  manager's `DPY_WM_STYLE2(0)` is taken on any screen); gadget places overflowed the frozen 0-127 at 2x and the title
  font was scaled twice (frames, shadows and gadgets now stay at 1x on every scale); a kit callback closing its own
  window was used after free (windows are freed after the pass's events); one program as kit and manager freed the
  title font it held once (the kit never frees the manager's font); a theme the server refused left programs with
  unnamed pictures (the publisher checks the frame's numbers first and puts the old names back on a refusal); a theme's
  `row 0` divided by zero (the grid's numbers clamped); widgets on a hidden tab page drew over the shown one; style
  pictures were not checked as the manager's (now checked, their ids never given again, and a freed one redraws the
  frames flat); the manager's end during an outline drag; a name read past unmapped memory; a failed image left
  image 1's names cleared; image numbers ran out for good after about 1,200 theme switches (the stale shared numbers
  are now given again then, said in the log); `EV_ENTER` and the gadgets only followed the pointer, not windows
  changing under it (now after every change too); slider and progress values unclamped; a font held when its
  metrics failed; the pointer's old place when its picture shrank. Also `-EBUSY` (a drag) and the restored drag of
  `DPY_WM_STYLE2(0)` added to the frozen text.
- **Costs (FS-UAE's A1200, 68EC020 at 14 MHz, 8 MB, 800 x 600 x 32 pretend card; the E-clock's time in fast mode:
  an emulator's figures, for comparison only; 14 MHz is far below Zenith's minimum, a 68030 at 50 MHz):** moving
  the Files window (262 x 332 with its frame) by 8 pixels: about 2.6 s in Daylight (soft shadows), 1.1 s in
  Heritage (no shadow), 1.5 s in Undercity (a hard 1-3 pixel edge); raising a window (and the focus change: two
  windows' frames and shadows): about 4.1 s; drawing the three windows' insides again: 1.6 s each time (434 glyphs);
  a theme switch with three windows open: 24-28 s (52 PNGs decoded and uploaded, everything drawn again). Where the
  time goes (`make UDIAG=-DZT_PROFILE`: displayd-zenith says, at each `DPY_STAT` reset, the E-clock ticks of its
  pushes, of the overlay blends within them, of painting and of frames): in a raise 53 % of the push is blending
  the shadows (about 100,000 shadow pixels a raise, two multiplies each), the rest copying and converting the damage;
  painting and frames are under 10 %. Changed after measuring: a shadow over a plain run blends once a colour. Tried and
  taken back: pushing only the overlay band's pieces a change touched (not its whole damage rectangle) left part of
  the desktop unpushed after a theme switch in the gallery (the cause not found within this stage; the whole damage
  is pushed, as tested). To do, measured
  first: a cheaper shadow blend (a table per alpha step, or the band drawn into the card's row buffer instead of a
  scratch copy), and on a 68030 the outline drag (`drag` in `struct dpystyle2`) as the default.
- **Sizes (68k, -Os, measured):** the kit `zt.c` 12,955 bytes of code (3 KB of data: the theme and six fonts'
  widths), the theme reader `theme.c` 7,966 (the window manager's publishing 1,410 of them; a program that only
  reads the theme does not link the PNG decoder and inflate: 12 KB); ztgallery (the kit, the PNG decoder, inflate,
  libdisplay, keys.c, libz) 54 KB. displayd-zenith 140,584 bytes against 127,004 after stage 3 (+13.6 KB: shared
  images, frames, overlays, gadgets, the pointer, the gamma tables; in memory 206 KB against 165 KB: 256 image slots,
  the 8 KB of burned ids, the overlay regions); the base displayd and displayd-nortg byte for byte main's (cmp). The
  three themes: 1.2 MB of PNGs in the repository and the package (1x and 2x; stage 8 may cut it).
- **Memory (measured in the gallery, three windows):** ztgallery 94 KB (its code 54 KB), displayd-zenith 5.0 MB at
  800 x 600 (the deep screen 1.9 MB, the pretend card 1.9 MB it owns in the test, kept copies, the theme's pictures);
  at 1024 x 768 6.8 MB (both 3 MB).

### 21.6 What is left

- **The session (stage 6)**: the panel that shows `DPY_MENU`'s menus (the kit hands them over, checked; nothing shows
  them yet on Zenith), the wallpaper, launcher, notifications; `ztgallery` stands in as the window manager in the
  tests. Context menus as a kit pop-up window are not built.
- **Frames at 2x**: `struct dpystyle2`'s gadget places reach 127 pixels, so frames stay at 1x on every scale; a 2x
  frame needs a grown struct (a later frozen addition).
- **Widgets of 8.2 not built in these stages**: text area, grid of icons, tree, tooltip, dialogs, image view,
  a horizontal scroll bar (lists scroll vertically).
- **The themes are first drafts** (stage 8: polish, the icon set, the 8-bit palette's choices); the theme folder's
  format is frozen when the package first ships it.
- **Speed**: the shadow blend and the band-only push (21.5); a window's expose redraws whole widgets that meet it.
- **Real hardware**: none of this has run on a real card or on the PiStorm.

## 22. Stage 6, as built (2026-12-14, branch `d70-stage6`)

### 22.1 Speed first (21.5's follow-ups)

The partner's words for Zenith were "fast, modern, and beautiful"; stages 4-5 measured a window move with soft shadows
at 2.6 s and a theme switch at 24-28 s on FS-UAE's 14 MHz 68EC020. Profiled first (`make UDIAG=-DZT_PROFILE`:
displayd-zenith says the E-clock ticks of its pushes, the overlay blends in them, painting, frames and requests, and
how many blends it computed of how many pixels it visited; the publisher says its file reads, decodes, uploads and
names), then changed where the time was:

**Before and after** (FS-UAE's A1200, a 68EC020 at 14 MHz, 8 MB, an 800 x 600 x 32 pretend card; the E-clock's time
in fast mode, ztgallery's bench of 21.5 and the session's test: **an emulator's figures**, for comparison only; 14
MHz is far below Zenith's minimum, a 68030 at 50 MHz; nothing here is measured on hardware):

| Action (ztgallery bench unless said) | Stages 4-5 | Stage 6 |
|---|---|---|
| move the Files window 8 px, Daylight (soft shadows, gradient wallpaper) | 2.67 s | **1.80 s** (-33 %) |
| the same in Heritage (no shadow, a tile) | 1.07 s | **0.89 s** |
| the same in Undercity (a hard edge, a tile) | 1.53 s | **1.45 s** |
| raise and focus another window | 4.13 s | **2.58 s** (-37 %) |
| draw the three windows' insides again | 1.61 s | 1.61 s (the kit's drawing: not changed) |
| theme switch to Heritage, first time (52 parts decoded) | 24.5 s | **11.6 s** (-53 %) |
| theme switch to Undercity, first time | 27.7 s | **17.1 s** (-38 %) |
| theme switch, the parts from the cache (zt-test's full run) | - | **9.0 s** |
| session (zsession-test): theme switch until the program has its new theme and has drawn | - | 9.5 s first time, 8.8 s from the cache |
| session: start (connect, publish the theme, the kit's theme) | - | 15.6 s first time (11.1 s of it decoding the parts) |
| session: a menu drawn (open, the server's drawing included) | - | 70-180 ms |
| drag on a 68020/030 | the whole window | an outline (the session's default there) |

The profile of a move after the changes: of the push's time about 40 % is the overlay band's blending (some
950,000 shadow pixels visited in 16 moves, 17 % of them computed, the rest from the memo or a run), the rest the copy
and conversion of the damage; of a theme switch, the programs' own redrawing and the server's full push. Tried and
taken back: a table of products for the blend (three look-ups instead of two multiplies): slower in FS-UAE's A1200
(its fast RAM is slow to read; ovl 9.0 against 8.0 million E-clock ticks in 16 moves), so not kept on an emulator's
word; 48 damage rectangles instead of 16: no change once rectangles merge by waste.

What changed, each measured before it stayed:
- **A theme switch drew everything three times.** The publisher sends `DPY_WM_STYLE` (the classic pens) before
  `DPY_WM_STYLE2`: the first drew every window again, its palette change drew them again (`win_screen`), and the
  second drew them a third time, each with every program's exposes. Now, while frames come from pictures,
  `DPY_WM_STYLE` only sets the pens and defers the redraw to the `DPY_WM_STYLE2` that follows (or half a second, if
  none comes: `restyle_at`). No protocol change.
- **The kit gave its fonts back before asking for the new theme's:** a font both themes use dropped out of the
  shared table and was read from its cache file again. Now the new set is asked for first (an old font the new theme
  does not name is given back before, so the 8 a client may hold are not exceeded).
- **52 file opens a program per theme read:** the kit opened every part's PNG for its size. The theme file now says
  each part's size (`size NAME W H [W2 H2]`, written by tools/mkthemes.py); a theme without the lines is read as
  before. The kit's theme read went from 1.9 s to 1.0 s at the session's start.
- **The publisher's decodes** (tinfl and the PNG filters, about 5 s for Daylight's 52 small parts on the 68020;
  measured on the PC too: the work is the inflate and Paeth, not memory) are kept: `~/.cache/zenith/NAME.1x` (or
  `.2x`) holds the parts' premultiplied pixels, one file read instead of 52 decodes, made again when the theme's file
  or folders change (their inode, time and size: a package update replaces them). Not a format anything else reads.
- **The overlay band is pushed alone.** A change used to push its whole damage rectangle again for the shadows'
  sake, and a focus change pushed both windows' whole rectangles: every unchanged inside was copied, blended and
  converted again. Now only the band's pieces are pushed, where they are now and where they were before the change
  (`oovls`, kept by `before()`). This is the change 21.5 took back: the lost pixels then were the old shadow's places
  (a shadow that moved or went: nothing painted there, so nothing pushed); with the old pieces pushed too the theme
  switch, the check scene and the session's model checks all pass.
- **Damage rectangles merge by waste:** past 16 two rectangles merge into the pair that wastes least; the measure
  was the box's growth, so a rectangle that continues another exactly (a frame's side and its shadow's strip) never
  merged with it until the list was full, and then whole boxes merged. Now the area beyond the two is the measure
  (zero joins at once).
- **Fewer blends.** A per-column memo in `stretch()` (a shadow's sides and corners, not stretched across: the same
  picture pixel over the same background as the row above takes that row's result; a plain run already blended once
  per colour), exact to the bit (`tools/deep-host-test.sh`).
- **The wallpaper's gradient is one stretched picture:** a picture one pixel wide and the screen's height, drawn
  with `O_NINE` (each row one fill in the server) instead of a fill order per line: one order an expose instead of
  up to 600 (ztgallery's bench desktop draws it the same way now).
- **Outline drags on a slow CPU:** the session's setting `drag auto|outline|whole`; auto is an outline on a 68020 or
  68030 and the whole window on a 68040, 68060 or Emu68 (the kernel's ZINE_INFO, as zdesk's bar reads it).
- **Not done, measured or weighed:** asm for the blend (most visited shadow pixels are no longer blended: the loop's
  memory traffic is the cost, which asm would not remove on this emulated machine; worth a measurement on a real
  030); a cache of the blended band (a screen's memory); a longer expose wait at a theme switch (the server shows
  after 60 ms even when programs take seconds to draw on a 68020; on the minimum 68030 they answer sooner).

### 22.2 The login drop-ins (`/etc/dlogin.d/`, the main session's decision)

A package cannot edit `/etc/dlogin` (a config file) and `/etc/svctab.d` only replaces a service's program, so the
session is offered at the login screen by a drop-in folder of dlogin's own: `/etc/dlogin.d/NAME` holds `session
LABEL = PROGRAM` lines added after `/etc/dlogin`'s (at most 4 in all), walked by the same code as `/etc/svctab.d`
(libz's `dropin_walk`: names, order, owner, size, links); a label already listed or a program that is not there is
skipped and said. Frozen in its own commit first (docs/frozen-interfaces.md). The package zenith owns
`/etc/dlogin.d/zenith` (`session Zenith = /bin/zenith`; mkzup refuses any other path there). Typing `zenith` at a
text login stays the other way in. Cost: dlogin +2,492 bytes (the walker and the reader), init +104 and zup +140
(the walker's split).

### 22.3 The session (`display/zenith/`, `/bin/zenith`, man/zenith.txt)

- **The window manager** is zdesk's model on libzt: placing below the panel, focus, raise, minimise, zoom, nine
  workspaces, frames by `DPY_WM_STYLE2` through the kit's publisher; the keys file is zdesk's format read by zdesk's
  own reader, moved out of its conf.c into `display/zdesk/wmkeys.c` (one parser): `~/.config/zenith/keys`, else
  `/etc/zdesk/keys`, so the same keys work in both desktops; the action `launcher` is new (Amiga+R when no line names
  it).
- **The panel** (a `WK_BAR` window at the top, the grid's 32 lines): the Zenith menu, the focused program's menus,
  a button for each window of the workspace (a click focuses it; on the focused one it minimises it), the workspaces
  in use, the clock. **Menus** (8.3, question 5: the panel): one engine for the Zenith menu and every program's
  (`DPY_MENU`'s grammar: disabled items, check marks, separators, shortcuts, sub-menus), the Zenith menu written in
  the same grammar; by a click on a title, by holding the right button anywhere (let go on an item), or by the
  keyboard (the keys file's `menu`). Drawn in the theme: the menu part, the menu-select part, smooth text. zdesk's
  bar.c engine was the model (its hold, sticky and keyboard rules); the drawing is the theme's.
- **The launcher:** a kit window (a field, a list): letters typed filter the programs of
  `/usr/share/zenith/apps/NAME.app` (`name`, `exec`, `icon` lines: the package ships Terminal, Files, Screen settings,
  Mouse settings), Up/Down choose, Return runs, Esc closes; nothing listed: what was typed runs as a command line. The
  kit's text field now passes the keys it has no use for (Up, Down, Esc) to its window.
- **The Theme sub-menu** switches the theme live (the kit's setting written with the user's other lines kept).
- **Log out** asks every window to close (the programs ask about unsaved work themselves; what stays open after two
  seconds is listed with "Stay" and "Log out anyway": `leave.c`, 2026-12-24), gives the frames back and leaves;
  dlogin's greeter comes back.
- Notifications (`zenith-notify`, the port `zenith`) and desktop icons are not built (not asked for this stage).

### 22.4 The proof

`tools/zsession-test.sh` (FS-UAE: an A1200 with a 68EC020 and 8 MB of fast RAM, a pretend card of 800 x 600 at 32
bits, the image given Zenith as its package does): ztgallery in its new client mode (`-s`) starts `zenith -v` and
opens its three windows as an ordinary program; then by keys and the mouse: the screen in Daylight, Heritage and
Undercity (switched by the Zenith menu's Theme sub-menu from the keyboard) and with the Zenith menu open, each
compared with `tools/zsmodel.py` pixel for pixel where the model draws: the wallpaper (the gradient's rounding, the
tile), every window's frame, gadgets, shadow and see-through corners over it (tools/ztmodel.py's model from the
formulas, the wallpaper under it), the panel's line and margins; about 340,000 pixels a screen (the windows' insides,
titles, the panel's text and an open menu are skipped). Then a program's menu picked through the panel by the
keyboard (EV_MENU reaches it), the right button held over the desktop and let go on Terminal, the launcher, the
theme back to Daylight from its cache, Log out. `tools/dlogin-test.sh` checks the drop-ins' rules.

### 22.5 Sizes and memory (68k, measured)

- **displayd-zenith** 141,688 bytes on disk against 140,476 after stage 5 (+1,212: the band's old pieces, the
  deferred restyle, the memo, the merge rule); the base displayd and displayd-nortg byte for byte main's (`cmp`).
- **zenith** 77,416 bytes on disk (in memory 97 KB before its heap; code: the window manager 6.6 KB, the panel and
  menus 8.8 KB, the launcher 2.2 KB, the wallpaper 1 KB, at -Os; the rest libzt, the PNG decoder and inflate,
  libdisplay, libz). Its biggest data: a program's menus' text (4 KB, DPY_MENUBIG), the Zenith menu (1.9 KB), 48
  launcher entries (7 KB).
- **The menus' text reader** `display/lib/menutext.c` (472 bytes), shared by zdesk's bar and the panel.
- **The cache** `~/.cache/zenith/daylight.1x` about 120 KB (30,000 pixels at 4 bytes), heritage 32 KB.
- **Base programs:** dlogin 28,732 bytes against 25,876 (+2,856: the drop-ins and the walker), zdesk 54,104 against
  53,532 (+572: its keys reader split, the menu reader shared, the verify fix), init +168 and zup +208 (the walker).
- **The theme files** grew by their size lines (about 2 KB each); the PNGs are unchanged byte for byte.

### 22.6 The review

An independent reviewer was given the branch's code (not these conclusions). Found and fixed:
- **Bugs:** a new screen mode was not followed (the panel's width and height, the gradient's height: now
  `screen_changed`, also after a theme change); the Zenith menu's buffer could drop items silently (sized from its
  limits now, a limit hit is said); a click on "Zenith" while a program's first menu stayed open closed it instead of
  switching (the same bug in zdesk's bar, fixed there too); `MENUPICK_VERIFY` and `MENUPICK_NULL` were not paired
  when the menus moved from a guest's menu to the Zenith menu (D57 15.9; zdesk's bar too: now one "verified" window,
  told NULL whenever its menus stop showing); in the launcher, Down in the list started the program (a kit list's
  callback is its every change: Return runs now); the test did not check the regression 21.5 had (a moved and a
  minimised window are now dumped and compared without a theme switch between).
- **Risks:** the settings writer could overrun its buffer on a long theme name, rewrote an unreadable file without
  its lines and kept a second theme line (now: names of at most 23 bytes, only a missing file is "none", later theme
  lines dropped, written beside and renamed); the cache could stay cut or stale (now every record checked and the
  file's end, written beside and renamed, stamped before the decodes; a picture changed in place in a user's theme
  is said in the manual); a `size` line was trusted after its picture failed (the picture's own size wins, a part not
  published is drawn from the colours); the launcher leaked its widgets at every opening (made once now); the
  panel's menu reading was a copy of zdesk's (now one reader, `display/lib/menutext.c`); zenith skipped the user's
  `~/.config/zdesk/keys` and zdesk took `launcher` lines silently (both fixed; the action is in the frozen list); the
  session's new files' freezing was not said (docs/frozen-interfaces.md); `dropin_walk` returned silently on a long
  folder name; a tiny tile made thousands of orders (the desktop colour past 4,096 tiles); the menu's shortcuts were
  written as text though keys are the user's (left out); themes past 8 and the user's own were not listed (both).
- **Kept as they are, with the reason:** dlogin links wmkeys.c only for its line splitter (measured: +8 bytes, the
  linker drops the rest); the keyboard-menu steps in the test wait a fixed 2 s for the session's grabs (a slow run
  fails, never passes falsely); the model takes window places from the program's own report (the placing rule is not
  modelled: the pixels at those places are).

### 22.7 What is left

- **Speed:** the theme switch is still seconds on a 68020 (the screen and every window drawn again, each program's
  widgets, the publisher's uploads); the expose wait could hold the push until the programs have drawn; the session's
  start decodes the theme once per user (then the cache).
- **Notifications, desktop icons, the icon set** (stage 8), context menus as kit pop-ups.
- **Frames at 2x** (21.6), widgets not built (21.6).
- **Real hardware:** none of this has run on a real card or on the PiStorm.

Stage 6: 2026-12-14, verified (FS-UAE pixel tests against a model, PC tests; emulator timings labelled).

## 23. Stage 7, as built (2026-12-14, branch `d70-stage7`)

No protocol, number or frozen interface is new in this stage: the Picasso II's 16-bit picture uses what D65 froze
(`CARD_MODES`' bits mask, `CARD_DESK`'s bits and its format 4, `CARD_PAL` up to 256 pens, `/etc/screen`'s
`desktop-card WxHx16`), so no protocol commit came first. The base `displayd` and `displayd-nortg` are byte for byte
main's (`cmp`); the base system changes only in the Picasso II's driver file.

### 23.1 The Picasso II at 16 bits (`card/cirrus.c`, `/lib/card/picasso2.card`)

- **The mode** as cirrusfb sets it for this board: SR07 0x27 (16 bits, linear memory) in place of 0x21, the pitch
  twice the width (CR13, CR1B bit 4), the CRTC timing and the clock (VCLK3) the same as at 8 bits. The hidden DAC
  register 0xC1 (5-6-5; written only when it changes: 0 again for an 8-bit picture, the consoles' included). Linux's
  cirrusfb writes 0xA0 for a Zorro board (marked "FIXME" there) and calls the result 5-6-5; QEMU's model inside
  FS-UAE reads 0xA0 as 5-5-5 and 0xC1 as 5-6-5, which is also the value the other Cirrus drivers use for 5-6-5:
  0xC1 is taken. **Not checked on a real Picasso II** (none here).
- **The pixel order** is the chip's: R5G6B5PC (Picasso96's format 4), the low byte first; FS-UAE shows it right.
- **Where it fits:** the desktop's picture stays in the second half of the card's memory, so 16 bits is offered
  where twice the pixels fit there: with 2 MB 640 x 480 and 800 x 600 (`CARD_MODES` gives those sizes the bits mask
  8 | 16; 1024 x 768 stays 8 bits); with 1 MB none (8 bits, and Zenith's dither, 23.2). The consoles stay 8 bits.
- **The palette:** the desktop's palette now holds 256 colours (the consoles' keep their 19); at 16 bits it is not
  written (the DAC is bypassed). A switch between the pictures compares their depths too (a different depth is a
  mode set, never only the start address).
- **Who uses it:** the classic desktop when `/etc/screen` says `desktop-card 800x600x16` (or screenprefs' Card
  desktop); displayd-zenith by itself: with a driver and no `desktop-card` size it takes the deepest picture the
  driver offers at its default size (16 bits on a 2 MB Picasso II; on the Pi, 32 if its driver lists it).
- **Size:** picasso2.card 9,784 bytes against 9,320 (+464: the bits, the 256-colour palette, the hidden DAC).

### 23.2 Zenith at 8 bits: the deep screen dithered (the partner's answer to 19.3)

- displayd-zenith now takes the deep screen on every card picture, 8 bits included. At 8 bits the push dithers each
  pixel into the fixed palette stage 1 built (`dp_pal8`: the 16 pens, a 6 x 6 x 6 cube, 24 greys and the cube's own
  six): a pen's exact colour is that pen, any other colour a 4 x 4 ordered (Bayer) dither between the two nearest
  levels of each gun (of the grey ramp for a grey). The palette is written through `CARD_PAL` (256 pens) whenever
  the pens change. A screen zenixboot handed over at 8 bits (Picasso96's palette, not ours) stays refused, as before;
  a test's pretend card at 8 bits is accepted (its palette is the server's own).
- **Cheap on a 68030:** the rule (index8, kept as the reference) needs three divides and a grey-ramp search a
  pixel. The push uses tables instead (1.3 KB, made once: a gun's lower level and how many of the 16 thresholds
  take the upper one), finds a pen's colour by a 64-slot hash, and keeps the colours met lately (256 of them) with
  their 16 indices (4 rows x 4 columns) as they are needed: a shadow's or a glyph's edge changes colour every pixel,
  but the same colours come again row after row. A run of one colour is worked out once and written four pixels a
  long word. `tools/deep-host-test.sh` compares every pixel with the plain rule: all 256 greys and gun values
  against every threshold, runs up to 55, pens that repeat a colour, pens changed between pushes (a stale cached
  index caught by its own check).
- **What it looks like:** the shadows and the smooth text's edges show the dither's pattern; flat surfaces in the
  themes' colours (none is a cube colour) are dithered too, the pens exact. Screenshots: 23.4.

### 23.3 Speed, continued: where a theme switch's time still went

Profiled as in 22.1 (`make UDIAG=-DZT_PROFILE`), with more counters: the card's pixels pushed and the push's bands,
the band hook's ticks, each drawing order's ticks (`displayd: prof orders ...`), and the kit's own (`zt: kit prof`:
the theme's load, split into the server's caps, the theme file, the shared images found and the fonts; the layout;
the drawing; the flushes). What the profile said, on FS-UAE's 14 MHz 68EC020 (**an emulator's figures**):

- **A theme switch pushed 3.4 screens** (1.6 million pixels at 800 x 600): the frames and the wallpaper as soon as the
  server had painted them, then each window again as its program drew it. Now the server holds the push after a
  `DPY_WM_STYLE2` until every window it exposed has had its program's next `DPY_DRAW` (a window closed meanwhile does
  not count), at most 8 s (`HOLD_MAX`; a program that does not draw is not waited for longer), and pushes the screen
  once. The pointer still moves meanwhile (its own small pushes). No protocol change.
- **A 16 x 16 wallpaper tile was 1,875 drawing orders a screen** (Heritage): each a parse, an image look-up and a clip
  against the desktop's visible pieces; 1.25 of the switch's 1.7 million ticks of drawing were the tile. The kit's
  new `zt_tile_upload` (the session's wallpaper and ztgallery's) repeats a small tile to at least 128 x 128 once at
  upload: 30 orders. The pixels are the same (whole tiles, from the same origin).
- **The push of a 32-bit card was libz's memcpy**, which compares its end with memory every long: a row is now copied
  by an eight-long `move.l (a0)+,(a1)+` loop (inline asm, in deep.c only: libz is the main session's), -23 % on the
  push. Fills (a window's background, a frame's middle, a nine-part's single-colour run) are an eight-long loop too:
  a redraw of the gallery's three windows went from 1.62 s to 1.09 s.
- **An opaque picture pixel is written without reading what is under it** (`dp_image`): a wallpaper tile is all
  opaque.
- **52 shared-image names were checked a byte at a time** (`name_in`: a `SYS_peer` call per byte, about 20 a name, for
  each `DPY_IMAGE_NAME` and `DPY_IMAGE_FIND`): one call for the 32 bytes a name may take, a byte at a time only near
  the end of the client's memory. The kit's finds went from 0.37 to 0.11 million ticks a switch.
- **Not changed, measured:** the kit reading the theme file (0.13-0.22 million ticks a program: about 150 lines); the
  publisher's uploads (0.2-0.4); the first decode of a theme's parts (1.4-1.8 million: then the cache); the overlay
  band's blending in a move (6.1 of 14.5 million ticks for 16 moves: 22.1's analysis stands).

**Before and after** (ztgallery's bench in zt-test, the same scene as 22.1's table; FS-UAE's A1200, a 68EC020 at 14
MHz, 8 MB of fast RAM, an 800 x 600 pretend card; **an emulator's figures**, for comparison only):

| Action (ztgallery bench unless said) | Stage 6 | Stage 7 |
|---|---|---|
| move the Files window 8 px, Daylight (soft shadows, gradient wallpaper) | 1.80 s | **1.53 s** |
| the same in Heritage (no shadow, a 16 x 16 tile) | 0.89 s | **0.59 s** |
| the same in Undercity (a hard edge, a tile) | 1.45 s | **1.07 s** |
| raise and focus another window | 2.58 s | **2.24 s** |
| draw the three windows' insides again | 1.61 s | **1.05 s** |
| theme switch to Heritage, the parts from the cache (zt-test's full run) | 9.0 s | **4.9 s** (-46 %) |
| theme switch to Undercity, the parts from the cache | - | 9.4 s |
| session (zsession-test): theme switch until the program has drawn, Heritage first time / Daylight from the cache | 9.5 s / 8.8 s | 8.8 s / **6.7 s** |
| move, 16 bits (R5G6B5PC) / 8 bits dithered, Daylight | - | 2.48 s / 4.15 s |
| redraw the three windows, 16 bits / 8 bits | - | 1.53 s / 2.04 s |
| session at 16 / 8 bits: a theme switch from the cache | - | 12.5 s / 12.2 s |

**The push at 16 and 8 bits** (the same 16 moves of the Files window, 4.6 million pixels pushed; the push alone,
without the shadows' blending; an emulator's figures): 32 bits 2.5 us a pixel (3.3 before the copy loop), 16 bits
(R5G6B5PC) 5.9 us, 8 bits dithered 11.6 us. At 16 bits a run of one colour is packed once and written two pixels a
long; at 8 bits the dither is by tables (23.2). Three ways of writing the 8-bit dither (a pixel at a time, by runs
with the colour cache, the tables in one record a value through a register) measured the same on this emulated
machine, while an empty dither (zeros written) took a third of the time: the dither's cost there is real but its
cause on FS-UAE's A1200 is not understood (its fast RAM is slow to touch, 22.1); to be measured on a real 68030.

### 23.4 Tests

- `tools/zt-test.sh`: the check scene again on a card of 16 bits in the Picasso II's order (R5G6B5PC: Daylight, the
  button hovered and pressed) and on an 8-bit one (Daylight, then Undercity): every pixel, at 8 bits every palette
  index, against `tools/ztmodel.py`'s model (its `dither8` written from 4.3's rule, checked against deep.c's
  `dp_index8` on 20,000 colours); a move and a redraw at 16 and 8 bits measured (`benchd.txt`); `ZT_PARTS=push`
  runs only those.
- `tools/zsession-test.sh`: the session twice more after the 32-bit run, on a pretend card of 16 bits (R5G6B5PC) and
  one of 8 bits, Daylight and Undercity in each by the Theme menu, compared with `tools/zsmodel.py`'s model (each
  run's own log: a scene described by an earlier run's lines was this test's own first failure).
- `tools/card-test.sh`: `card` sets the classic desktop to 800 x 600 x 16 live on the emulated Picasso II+ (displayd's
  line, `DPY_CARD`, the colour on FS-UAE's screen, `--list` offering 16 bits at 800 x 600 and not at 1024 x 768; the
  consoles back at 8 bits after the server is killed); the new part `zenith` (an A1200 with a 68020, 4 MB of fast RAM
  and 16 MB on Zorro III, no MMU: the test reads the card's memory) runs the session on the emulated card: at 800 x
  600 x 16 by displayd-zenith's own choice, then at 8 bits as `/etc/screen` says, Daylight and Undercity in each; the
  card's memory dumped and compared with the model, FS-UAE's screenshots kept. `tools/check.sh` splits it as its own
  part.
- `tools/card-host-test.sh`: the CRTC words at 16 bits (only the pitch changes). `tools/deep-host-test.sh`: the 8-bit
  push against `dp_index8` (every grey, every gun value at every threshold, runs up to 55, repeated pens, the cache
  after the pens change), runs in every format's push, the opaque image path.

**Screenshots** (true size, the card's pixels): `zs-daylight-800x600-16.png`, `zs-undercity-800x600-16.png`,
`zs-daylight-800x600-8.png`, `zs-undercity-800x600-8.png` (zsession-test, copied to `ZT_SHOTS`); card-test's
`zenith-d16-*.png`, `zenith-d8-*.png` (the emulated card's memory) and FS-UAE's own screenshots of it. At 8 bits the
Daylight gradient shows the cube's coarse steps as a faint purple and teal pattern: correct for the palette, not
pretty (23.7).

### 23.5 Sizes and memory (68k, measured)

- **picasso2.card** 9,784 bytes on disk against 9,320 (+464); in the kernel 10,060 bytes against 9,320 (+740: the
  desktop's palette of 256).
- **displayd-zenith** 145,008 bytes on disk against 141,688 (+3,320); its memory before its heap 219,208 against 214,932
  (+4,276, mostly code); at 8 bits 10 KB more from its heap (the dither's tables and colour cache, made at the first 8-bit
  push).
- **zenith** 77,712 bytes against 77,416 (+296) (`zt_tile_upload`); ztgallery (a test program) grew by its card dump.
- **displayd and displayd-nortg byte for byte main's** (`cmp`), and vc4.card.

### 23.6 The review

An independent reviewer was given the branch's code (not these conclusions). It found nothing that writes outside
a buffer or the card, and confirmed the plain displayd and displayd-nortg objects identical, the dither tables and
cache equal to `dp_index8`, the asm's constraints. Found and fixed:
- **The driver's "same mode" shortcut** compared a picture with the other picture, not with what was last set on the
  chip: a desktop changed from 16 to 8 bits while hidden could be shown with only its start address written (the
  chip still at 16 bits). The pitch and depth last written are kept beside the timing now.
- **No memory for the deep screen at 8 bits** (4 bytes a pixel against 1): displayd-zenith then takes the pens'
  bitmap as the base server does, instead of falling back to the chipset.
- **The pointer froze during a held push:** a held pass now shows the pointer alone; a hold is started only on a
  card (it could have stayed set, polling, without one).
- `fill32` returns on a count of 0 or less (the asm loop would have run 2^29 times); the 256-colour palette is no
  longer on displayd's 8 KB stack; `zt_tile_upload` falls back to the plain tile when the bigger picture is refused.
- **A test claimed more than it checked:** card-test's zenith part compared the card's memory, not what the chip
  shows. It now also compares FS-UAE's screenshot with the memory read through the same format (16 bits widened, 8
  bits through the palette): the mode, the hidden DAC and the 256 colours (more than 99 % of the pixels within 8 a gun;
  the DAC has 6 bits).
- **Kept as they are, with the reason:** the hidden DAC's 0xC1 against cirrusfb's 0xA0 (23.1: to be tried first on a
  real card); at a theme switch on an 8-bit card the new pens reach the DAC before the held push (the old picture's
  pen pixels change colour for the hold's time; a cosmetic moment), and every pen change sends all 256 colours (1 KB of
  register writes, rare); repeated theme switches renew the hold (each is a full redraw).

### 23.7 What is left

- **Real hardware:** the Picasso II's 16-bit mode (the hidden DAC's value above all) and both depths' speed have run
  only in FS-UAE.
- **The 8-bit look:** the stage-1 palette dithers the themes' soft colours into visible hue noise (Daylight's
  gradient); a palette with the theme's own ramps (the classic pens are already the theme's) would look better, at
  the cost of a palette per theme. The partner's call after the screenshots.
- **The 8-bit push's cost** on the emulated machine (23.3) is not understood; measure on a real 68030 first.
- **The theme switch** is still seconds on the 14 MHz 68020: the kit's theme read and draw per program, the
  publisher's uploads, the push itself. The hold makes it one push.

Stage 7: 2026-12-14, verified (FS-UAE pixel tests against a model, PC tests; emulator timings labelled; nothing on a
real card).

## 24. Stage 8, as built (2026-12-14, branch `d70-stage8`)

The partner's words for Zenith were "fast, modern, and beautiful", and the three looks are judged from this stage's
screenshots. Built: the themes polished, an icon set for each theme, a wallpaper picture for each, an 8-bit palette made
of each theme's own colours, and more speed work. One protocol item is new, frozen in its own commit first
(`DPY_WM_PAL8`, 24.3).

### 24.1 The themes (tools/mkthemes.py; every picture drawn from shapes, numbers and fixed seeds)

- **Wallpapers.** A theme's gradient may now have 2-4 colours (`wallpaper gradient #A #B [#C [#D]]`, evenly from the top
  row to the bottom one), and a new line `wallpaper-art FILE.png` names a picture laid along the bottom of the screen,
  repeated across. The session composites the art once a theme (and screen size) over the gradient or tile under it
  and uploads it opaque, so an expose costs the server a copy, never a blend. Daylight: a deep blue to a pale horizon
  and hills behind hills in haze (512 x 168). Heritage: a navy to Workbench-blue sky, a floor of squares running to a
  glowing orange horizon, a demo's oldest stage drawn our own way (512 x 128). Undercity: the concrete tile, darker,
  with slow stains and slanted rain, under the city's edge at night: two layers of towers, a few lit windows, antennas
  with red lights, one hot pink sign, teal and magenta haze, rain over all (384 x 208; a multiple of the tile's 128,
  so the composite is as wide as the art).
- **Frames and colours.** Daylight's shadow is a little tighter (extent 14 10 14 18 against 18 14 18 24, a blur of 6
  against 7.5: a quarter fewer pixels to blend, the alpha past the old edges under 1.2/255). Undercity's active title
  bar is brushed and scratched metal (grain stretched along the bar, fine scratches, darker at its foot) with the cold
  accent line ending in a short hot one at its right (the frame's right inset grows to 25, so the hot line is never
  stretched). The dim text of all three and the inactive titles were made lighter or darker until they read: every
  text colour now has a WCAG contrast of 4.5 or more on its background, inactive titles 3 or more (checked by
  `tools/themes-host-test.sh`). The panel writes "Zenith" in its text colour after the theme's mark (the accent as
  text was 1.3:1 on Heritage's grey).
- **The theme format grows** (not frozen yet, frozen when the package first ships): `wallpaper gradient` with 2-4
  colours, `wallpaper-art`, `icons NAME` (another theme's icons), `pal8`, `pal8+`, `pal8-limit` (24.3), the folder
  `icons/16`, `icons/32`, `icons/64`.

### 24.2 The icons (tools/mkicons.py)

- 32 icons, the list frozen with the theme format (`zt_iconname`): places and drives (home, folder, folder-open, disk,
  floppy, cd, ram, network, trash), kinds of files (file, text, picture, sound, module, archive, program, script,
  font, package, config, document) and programs (terminal, files, settings, screen, mouse, editor, viewer, player,
  search, zenith, info). Each is one description on a 32-unit grid (rounded rectangles, polygons, circles, lines),
  rendered in each theme's own style: Daylight flat and light with a soft vertical shading, an edge of the object's
  own colour and a faint drop shadow; Heritage four-colour-like flat fills with a hard black edge and no smoothing
  (the 64-pixel ones are the 32 doubled, pixels kept); Undercity dark glass with neon edges in the cold teal, hot
  colours sparingly, a faint glow. Sizes 16 and 32 at 1x, 32 and 64 at 2x.
- **Shared by name:** the window manager's publisher decodes them with the parts (the same cache file) and names them
  `icon/16/NAME` and `icon/32/NAME`; any program finds one with the kit's `zt_icon(name, size)` (found once a theme,
  drawn with `zt_icon_draw`). The launcher shows each program's icon (the `.app` file's `icon` line), the panel the
  theme's `zenith` mark, and the kit has a grid of icons with their names (`zt_grid`, ZW_GRID: arrows, Return, a
  double click; stage 9's file manager will build on it) and icons in lists (`w->icon`). `zt_window_at` asks for a
  window's place (the screenshots' layout).

### 24.3 The 8-bit palette from the theme's own colours (`DPY_WM_PAL8`)

At 8 bits stage 7's palette (16 pens, a 6 x 6 x 6 cube, greys) dithered Daylight's soft gradient into purple and
teal noise. Now each theme lists **ramps**: runs of its own colours in order (`pal8` lines; tools/mkthemes.py builds
them from the theme's colours with every flat colour a stop, steps of 5-40 levels between), at most 112 entries;
the publisher sends them with `DPY_WM_PAL8` after the frames. The card's palette is then 0-15 the pens, 16.. the
entries, 128-252 a 5 x 5 x 5 cube. The rule (deep.c's `index8t`, the model `tools/pal8.py` written from these words):
a pen's exact colour is that pen; else the nearest entry e (squared distance, the lowest on a tie); its nearer
neighbour on its ramp is B; the colour's projection on e-B gives dc of L (|B - e|^2); if the colour lies within the
limit (`pal8-limit`, 16-22 in the themes) of that segment, the 4 x 4 threshold t takes B when 32 dc > (2t + 1) L,
else e; a colour far from every ramp is dithered in the cube per gun as before. So flat surfaces are exact, gradients
and smooth text's edges dither only between two near colours of one hue, and no hue noise is left.

- **Fast enough:** the nearest entry is searched among a cell's candidates (the colour cube cut into 32 x 32 x 32
  cells of 8 levels; a cell's list is made when first met and holds the entries that can be nearest to a colour in
  it, 1-4 mostly: exact, the lowest index still wins a tie), and a colour's 16 indices are made at once and kept in
  the colour cache, grown from 256 to 2,048 entries (256 thrashed: Daylight's screen has some 5,200 colours). On the
  PC with the session's Daylight screen: 59,280 slow look-ups in three full pushes with 26 candidates each before,
  21,398 with 3.5 after. At 8 bits only: 64 KB of cells, 16 KB of lists, 64 KB of cache.
- Checked: `tools/deep-host-test.sh` compares the push (cells, cache, pens changed, ramps changed and taken away) with
  `index8t` for every pixel, and writes 3,600 colours with their 16 indices for `tools/pal8.py` to check (the C rule
  against the model: none differ); the FS-UAE tests compare every palette index of the session's screen at 8 bits in
  all three themes with the model.

### 24.4 Speed (FS-UAE's A1200, a 68EC020 at 14 MHz, 8 MB of fast RAM, an 800 x 600 pretend card; **an emulator's figures**)

| Action (ztgallery bench) | Stage 7 | Stage 8 |
|---|---|---|
| move the Files window 8 px, Daylight (soft shadows, gradient) | 1.53 s | **1.43 s** |
| raise and focus another window | 2.24 s | **2.02 s** |
| draw the three windows' insides again | 1.05 s | 1.07 s |

The profile of the 16 moves: the push's time 13.7 million E-clock ticks (14.6 with stage 7's whole-band scratch
copy, `UDIAG=-DOVL_WHOLE` keeps that way to compare), of it the shadows' blending 5.05 million (37 %): 780,000 shadow
pixels visited (950,000 in stage 7: the tighter shadow), 190,000 of them computed. What changed:
- **the tighter Daylight shadow** (24.1): 18 % fewer pixels visited;
- **only the columns that meet an overlay** go through the scratch copy and the blend (deep_put: a band's runs of
  columns that meet some window's overlay pieces, joined when less than 16 apart; the columns between, a window's
  inside beside its shadow's sides, pushed straight): -6 % of the push;
- tried and taken back: blending plainly (no memo) the rows whose background changed from the row above (a gradient):
  1 %, not worth the code.
Shadow blending is now about a third of a move's push; what is left is the visit itself (each shadow pixel read,
compared and written, on an emulated machine whose fast RAM is slow to touch): a real 68030 is the measurement to
make before more work there.

**The first decode of a theme** grew with the icons and the art: Daylight's first publish 45 s on this emulated
14 MHz 68020 (decoding 24 s of it), Heritage 44 s, Undercity 63 s; from the cache file afterwards 5-7 s, as before.
Everything is decoded before `DPY_WM_STYLE2` (the server holds the screen until the programs, the session's desktop
too, have drawn), so the switch still shows once. Smaller pictures or a faster PNG row path are the levers if the
partner's 68030 finds the first start slow.

### 24.5 Found while building

- **A region of 24 pieces was too few for Zenith's desktop.** With rounded corners each window's outline is three
  rectangles; behind four windows and the panel the desktop's visible region needed more than 24 pieces, the rest was
  dropped (displayd says so once), and the dropped pieces were never drawn: strips of unpainted wallpaper under
  shadows. `RMAX` is 64 in the Zenith build (24 in displayd and displayd-nortg, byte for byte main's); a region is
  516 bytes, about 50 KB more in displayd-zenith's tables (the painter's three regions static, not on its 8 KB stack).
- **The publisher decoded the wallpaper after `DPY_WM_STYLE2`:** the server held the screen for its 8 s limit while
  the session, still decoding, could not draw its desktop; the dumps caught the old theme. All decodes now come first.
- **ztgallery's wait for the session's theme** (20 s) was shorter than a first decode now: 120 s.

### 24.6 Tests

- `tools/themes-host-test.sh` (new, in the host list): mkthemes.py draws all three themes again and every picture's
  pixels and every theme file must equal the committed ones; contrast (WCAG) of every text colour on its background;
  at most 112 palette entries and every flat colour of the theme exactly in its palette; every icon at 16, 32 and 64
  pixels; every package path within 55 bytes.
- `tools/deep-host-test.sh`: the theme palette (24.3).
- `tools/zsession-test.sh`: the gallery's fourth window, Places, shows every icon of the theme in the kit's grid; the
  screen compared with `tools/zsmodel.py` (now with the 2-4 colour gradient and the art) in all three themes, at 16
  bits, and at 8 bits in all three themes (Heritage added) through the theme palette; the launcher with its icons
  dumped (`zs-launcher-800x600.png`).
- `tools/zt-test.sh` and `tools/card-test.sh`: their 8-bit checks now go through the theme palette (tools/ztmodel.py's
  pens carry the theme's ramps).
- `tools/card-test.sh` zenith: the dump after a theme switch at 8 bits waits 30 s, not 3: the session draws its panel
  and desktop again some 10 s after a switch on the emulated card (24.9).
- The battery before handing over (fast mode, 2026-12-14): zt-test, zsession-test, zenith-test, dpy-test,
  dpy-mmu-test, rtg-test, card-test, zdesk-test, ttf-test, dlogin-test, zine-guest-test (310 checks), zup-host-test,
  zpkg-test and every host test passed (card-test's `mmu` part timed out once under a load of 16 and passed on its own;
  card-test's and zsession-test's first failures are 24.5's and the test fixes above).

### 24.7 Sizes (68k, measured)

- **displayd-zenith** 149,652 bytes on disk against 145,008 after stage 7 (+4,644: the theme palette's rule and its fast
  path, the column runs, the larger regions' code); its tables in memory grow by the regions (about 50 KB) and, at 8
  bits only, 144 KB of palette cells and colour cache. displayd and displayd-nortg byte for byte main's (`cmp`).
- **zenith** 83,548 bytes against 77,712 (+5,836: the icons, the art composite, the palette's lines, the grid widget,
  zt_window_at); at run time the decoded art kept for a screen change (Daylight 344 KB, Undercity 320 KB) and the
  icons in the server (32 x (256 + 1,024) pixels, 164 KB).
- **The themes:** 464 KB of PNG (Daylight 184 KB, Heritage 49 KB, Undercity 231 KB; 288 KB of it the icons, 46 KB
  the art) against 128 KB; the package zenith 602 KB (tgz) against the 900 KB budget. The cache file grows with the
  icons and the art (Daylight about 630 KB).

### 24.8 The review

An independent reviewer was given the branch's code (not these conclusions). It confirmed displayd and
displayd-nortg unchanged, the `DPY_WM_PAL8` handler's checks, the cell search giving exactly the reference's nearest
entry (ties included), every integer range, the C rule equal to tools/pal8.py, the column runs covering each band's
column once, and the gradient and art composite equal to the model's. Found and fixed:
- **the palette's cell tables under memory pressure:** a failed allocation of one of the two could leak the other at
  every row (each is now tried on its own);
- **a refused theme kept the new theme's wallpaper pictures** for the session's next screen change: they are decoded
  into the publisher's own variables and handed over only when the frames are taken;
- **a picture over 2,048 pixels a side made the cache invalid at every publish** (the reader refuses such a record):
  such a picture is not kept in the cache; the cache's buffer grows by half, not double;
- **the stack:** with regions of 64 pieces the painter's three regions (1.5 KB) are static in the Zenith build (it is
  never re-entered);
- **a gradient on a screen lower than its stops** gave a black row: the stop's colour now (desk.c, ztgallery, the
  model);
- **the grid's hover** keeps at most 250 cells shown (its hover is a byte);
- **the palette's change counters** are 32 bits (8 could wrap unseen);
- **a test claimed more than it checked:** ztgallery now says how many of the 32 icons it found at both sizes and
  zsession-test requires all 32 in every run.
Kept, with the reason: the decoded art is kept by the session for a screen change (344 KB at most; a re-decode would
cost the first publish's seconds again); the 2,048-entry colour cache is allocated on the first 8-bit push even
without ramps (64 KB, only on 8-bit cards); an icon folder's 2x pictures follow the theme's own 2x folder.

### 24.8b Towards Zenith on the chipset (approved later, docs/decisions.md 2026-12-14)

Nothing in this stage closes that door; what a chipset build would need from the artwork:
- **Palette-indexed variants (16 and 256 colours):** the theme already lists its own colours as ramps (`pal8`), and
  mkthemes.py/mkicons.py draw every picture from shapes, so a 256- or 16-colour variant is a re-render with each
  layer's colour snapped to the theme's ramps (or, for 16, to its `classic` pens) instead of a quantization of the PNGs.
  Heritage's icons are already flat fills with a hard edge (no smoothing): its style is the model for a 16-colour set.
- **What is harder:** the Daylight and Undercity icons and all three wallpaper pictures rely on alpha (soft edges, a
  drop shadow, a glow, the art's haze); on the chipset they need a 1-bit mask, so those styles would get a flat
  variant (mkicons.py's Heritage path: binary masks) rather than a conversion. The art pictures are wide (384-512
  pixels) and tall: a chipset wallpaper would be the gradient (a copper list) and a smaller or no picture.
- **640 x 256 (non-square pixels):** the icon grid is 32 units and renders any square size, but a lores-interlace or
  hires 640 x 256 screen has pixels twice as tall as wide: icons there want half the height (16 x 8, 32 x 16). The
  drawing code takes one scale today; a separate y scale is a small change in mkicons.py's `Icon` (k for x and y), and
  the theme's folders would need a name for a non-square size (`icons/32x16/`), which the kit's names (`icon/16/NAME`)
  can grow to without changing today's.

### 24.9 What is left

- **The partner's verdict** on the three looks (19.1) and the names (19.2), from the screenshots.
- **Speed on real hardware:** every figure here is FS-UAE's; a 68030 with a card is the measurement that matters (the
  first decode of a theme, the shadow's visits, the 8-bit push).
- **The session after a theme switch at 8 bits** draws its panel and desktop again only some 10 s later on the
  emulated 14 MHz card (its kit's theme read, the art composite, the 8-bit pushes): to profile on a 68030.
- **Icons at 48** (9.1's grid size) and hand-tuned 16-pixel versions: the 16s are the same drawings rendered small.
- Notifications, icons on the desktop, frames at 2x (21.6) remain.

Stage 8: 2026-12-14, verified (FS-UAE pixel tests against a model, PC tests; emulator timings labelled; nothing on a
real card).

## 25. Stage 9, as built (2026-12-14, branch `d70-stage9`)

The partner's words: "fast, modern, and beautiful". Built: first the speed regression stage 8 left (a theme's first
start), then drag and drop's protocol (frozen in its own commit first, with its self-review), then `zenith-files`.

### 25.1 Speed first: a theme's pictures decoded ahead (`pack.1x`)

Stage 8 measured a theme's first publish at 45 s (Daylight), 45 s (Heritage) and 63 s (Undercity) on FS-UAE's 14 MHz
68EC020, 24 s of it decoding PNGs, the rest premultiplying and writing the 630 KB cache file; 5-7 s from the cache
afterwards. Profiled again before changing anything (`make UDIAG=-DZT_PROFILE`, zsession-test): the decode was
16.8 million E-clock ticks of Daylight's 45 s, the cache's making and writing most of the rest.

- **The cure is not decoding at all.** Each shipped theme carries `pack.1x` (display/img/zpk.h): its 1x pictures (the
  52 parts, the pointer, the 64 icons at 16 and 32, the wallpaper's tile and art) premultiplied and packed by a small
  QOI-like byte coder (a run, an index of 64 recent pixels, two difference codes, literals; no inflate: a few
  operations a pixel), stamped with the FNV-1a hash of the theme file it was made with. tools/mkthemes.py writes it
  from the committed PNGs (premultiplied exactly as theme.c's loader does), so the PNGs stay the source and a theme
  without a pack (a user's own, or any theme at 2x) takes stage 6's path (decode, then `~/.cache/zenith/`). A pack
  whose hash is not its theme file's is not used and the log says so.
- **Its cost:** 264 KB for the three themes (Daylight 91 KB, Heritage 26 KB, Undercity 148 KB): about the PNGs' own
  size. Nothing is written to the user's disk any more for a shipped theme (the 630 KB cache is gone).
- **Measured** (zsession-test with the profile; FS-UAE's A1200, 68EC020 at 14 MHz, 8 MB, 800 x 600 x 32: **an
  emulator's figures**):

| | Stage 8 | Stage 9 |
|---|---|---|
| Daylight's first publish | 45.1 s | **4.9 s** |
| Heritage's first publish | 44.8 s | **4.3 s** |
| Undercity's first publish | 62.8 s | **4.5 s** |
| of it decoding (Daylight) | 23.6 s | 0.7 s |
| a switch back to a theme used before | 5.8 s (the cache) | 5.5 s (the pack) |
| the session's start (connect to running) | 53.3 s | **12.8 s** |

  What is left of a publish is the uploads to the server (1.2 s), the theme file and palette read, the title font and
  the server's redraw of every frame. The session's start besides it: the kit's own theme read (3.6 s: every program
  pays it; to look at next) and the desktop's art composite, which no longer divides three times a pixel.
- **"Decode icons only when first drawn" was weighed and not built:** icons are the manager's shared images, named
  for every program; a program cannot name an image (DPY_IMAGE_NAME is the manager's), so a lazy icon would be a
  private copy in each program, or a new message to the session. With the pack the icons decode in a fraction of the
  0.7 s; nothing is gained.
- **Tests:** themes-host-test decodes every pack on the PC under ASan/UBSan and compares every pixel of every
  picture with png.c's decode premultiplied (3 x about 117 pictures) and runs 3,000 mutations a theme (refused or
  kept inside their pictures); zsession-test checks that every theme came from its pack (no cache file made).

### 25.2 Drag and drop (`DPY_DND`, `EV_DROP`, `WF_DROP`)

Claimed and frozen first (docs/frozen-interfaces.md, D70 stage 9), answered only by displayd-zenith:

- **A drag starts from a press the client holds:** `DND_START` (a `struct dpydnd`: a type of 1-23 printable bytes,
  up to 16 KB of data, a picture of 32 x 32 at most, its place from the hot spot, a count, `DNDF_MANY`) is refused
  unless the left button is down in one of the client's windows (the server's own record of the press, `grab_w`), so
  no program can start a drag behind the user's back. The data is copied into the server; the press becomes the drag's
  (no release goes to the window). Esc, the right button, `DND_CANCEL` or the source's end cancel it.
- **The picture:** the drag's picture at 85 % (a second copy offset behind it for `DNDF_MANY`) under the theme's
  pointer, composed once into a 48 x 48 ARGB picture (the pointer's largest size grew from 32 to 48, `DP_PTRMAX`; a
  pointer pushes only its own size, so a 32 x 32 theme pointer costs nothing more), allocated only while a drag is
  under way. Its look is the server's, not frozen.
- **Targets say they are:** a window with `WF_DROP` hears `DROP_OVER` (once a pass of the server's loop, never per
  pointer record) and `DROP_LEAVE`, and `DROP_DROP` where it is let go; any other window is no target (the drag is
  cancelled there, so a classic program never sees an event it does not know). The source hears `DROP_END` with the
  target's window id (0: cancelled).
- **Reading the data:** `DND_GET` with the handle, only by the source's client or the target's, and only for the last
  drag (one copy kept, freed when the next starts or its source leaves). The type `paths` is absolute paths, each
  ended by a newline. What a drop does is the target's: zenith-files copies (Shift moves, Alt links); Zenith's desktop
  (the session's `WK_DESKTOP` window) opens the files through `zenith-files -o` (one copy of the rule that picks a
  program); `term` types the paths into its program, each quoted for the shell.
- **Not built:** spring-loaded folders (a hover that opens one), a drag onto the panel's window buttons, types other
  than paths.

### 25.3 `zenith-files` (display/zfiles/, /bin/zenith-files, docs/man/zenith-files.txt)

- **One window drawn by the program itself** in the theme's way (the kit's parts, icons and smooth text; `zt_fill`,
  `zt_part`, `zt_text`, `zt_icon_draw`), its dialogs (rename, a new folder, questions, the keys' help) the kit's own
  windows. Not the kit's widgets for the main window: a file view needs its own cells, hit tests and partial
  redraws (a cursor move draws two cells, not the view). Layout from the window's size on the theme's grid: the path
  bar (a control's height and a unit round it), the status line (the small font and two units), places at the left
  only from 120 units across (480 pixels at 1x), the view: icons in cells of 22 x 16 units (88 x 64), or a list of
  the theme's rows (name, then size from 80 units across, date and kind from 130).
- **The path bar:** back, forward and up as the theme's buttons with arrows drawn from fills (no glyph a font may
  lack), the folder's parts (the home folder shown as Home), the first ones left out with ".." when they do not
  fit, a click on a part goes there; the filter field; the view's button.
- **Big folders:** `list_open` reads the first 512 records at once, the rest 256 a pass of the loop (the window
  answers meanwhile and shows them a few times a second), then sorts once: folders first, then the name without
  case, a 32-bit key of the name's first four bytes deciding most compares, a merge sort with a heap buffer (no
  recursion on the 16 KB stack). The filter is a list of indexes (entries never move after the sort). NAME.info
  files are paired with NAME through a hash of the names (not n x n). 20,000 entries and 512 KB of names at most
  (the status line says when there were more).
- **Only what is on view is drawn;** a cursor move draws the two cells; a scroll or a change draws the view (the
  server's own clip). Thumbnails and Amiga icons are looked for one a pass, only for the entries on view, at most 32
  held (the server's image table is shared by every program; the ones far from the view are given back).
- **Thumbnails:** a PNG of at most 2 MB and 2048 x 2048 is decoded by a helper process (`zenith-files -T SRC OUT
  SIZE`: the window never waits for a big picture's inflate), reduced by a box average (premultiplied while summed:
  no colour bleeds from clear pixels) to fit 32 x 32 (64 at 2x), written to `~/.cache/zenith/thumbs/` under a name of
  the file's path, size and time, then read by the window. **Not the design's small PNGs:** Zenix has no PNG
  encoder in the programs; the cache is 8 bytes of header and the raw premultiplied pixels (4 KB a thumbnail).
- **Amiga icons:** NAME.info's first image (the DiskObject, an optional DrawerData, the Image and its planes, as
  ZINE's icon.library reads them: the RKRM's layout with the NDK's numbers), pen 0 clear, Workbench 2's four colours
  and MagicWB's next four, each row twice (a hires screen's tall pixels on a square-pixel card), fitted into 48 x 32.
  Every length is checked against the file (at most 64 KB, 256 x 128, 8 planes). NewIcons and OS 3.5 colour icons
  are not read.
- **Opening:** a folder is shown; a program (ZEXE, a hunk file, `#!`) runs in its folder; else the first
  `/usr/share/zenith/apps/*.app` whose new `types` line names the file's kind or extension; else files' rules (text
  in less in a terminal, IFF and GIF in show). `-o PATH...` does the same and ends (the desktop's drops).
- **File operations:** copy, move and delete run `cp -rv`, `mv -v`, `rm -rv` (files' rule: the system's commands,
  one copy of that code), at most 200 paths and 7 KB of words a command, their standard output and error on one
  pipe read between events; each line of a file done counts (`'a' -> 'b'`, `removed 'x'`), against the files found
  by a walk first (100,000 at most, 24 levels); the first error line is said. Esc stops it (SIGTERM). A name already
  in the target is not replaced without the kit's question; a folder never goes into itself (compared as the kernel
  resolves paths, links included). Links, rename and a new folder are system calls.
- **The trash** is freedesktop.org's: `~/.local/share/Trash/files` and `info/NAME.trashinfo` (`Path=` with `%XX` for
  bytes outside 0x21-0x7E, `DeletionDate=`), `TOP/.Trash-UID` on another filesystem, so a rename does it at once.
  **Found:** Zenix's ext2 refuses to rename a folder into another folder (`EXDEV`, as mv.c says); such an item is
  moved by `mv -v` one by one, with the progress, and its `.trashinfo` taken back when the move fails. In the trash,
  Delete asks and removes for good; Restore reads `Path=` back.
- **The clipboard** is a file, `~/.cache/zenith/clipboard` ("copy" or "cut", then the paths), so every window shares
  it; a cut is pasted once.
- **Keys:** display/keys.h's one format and parser (`~/.config/zenith-files/keys`, written with the built-in keys
  when missing; `-K` prints them; F1 or Help shows them in a kit window), 32 actions; a letter without a key of its
  own goes into the filter (search as you type).
- **Menus** through the panel (`DPY_MENU`): File, Edit, View, Go, Trash.
- **A folder changed by another program** (or by a drop into this window from another) is read again: its time is
  looked at every two seconds while idle, and at once when the window gets the focus.

### 25.4 640 x 256 and a palette (the chipset later, docs/decisions.md 2026-12-14)

- **Layout:** nothing in the program assumes a size: the places go below 480 pixels, a window under 300 lines opens
  as a list (5 rows of 24 at 640 x 256 below the panel), the path bar drops its first parts. Checked at 640 x 256 on
  a pretend card (the session, a 630 x 186 window: places, the list, then icons) and **on the chipset itself**: the
  same program under zdesk on the A1200's 640 x 256 PAL screen with tall pixels and 16 pens (FS-UAE's screenshots).
- **16 pens:** without Zenith's drawing the kit draws with the nearest pens; zenith-files gives every text the colour
  under it (a text with no background is drawn on pen 0 by the classic server: grey boxes behind every name, found
  by the chipset run), and draws small fallback pictures of a file and a folder from fills when no icon is there.
  On a deep screen a text on a plain colour takes the server's fast path the same way.
- **What the chipset build will still need:** icons at a palette's colours (24.8b), a y scale for tall pixels
  (`icon/32x16/NAME`), the trash and thumbnails as they are.

### 25.5 Tests

- `tools/zfiles-test.sh` (FS-UAE, the A1200 with a 68EC020 and 8 MB, in check.sh's list): test folders made by
  tools/mkzftest.py (files, a PNG, an Amiga tool with its .info, a folder of 3,000 entries); ztgallery -s drives the
  session (its new `run`, `click`, `drag` commands); the proof of each action is the files on the disk afterwards
  (debugfs) and the program's -v lines: a drag from one window onto another copies; a drop on a folder's icon copies
  into it; Ctrl-X and Ctrl-V move; F2 renames through the kit's dialog; Ctrl-K makes a folder; the filter as letters
  come; Del moves to the trash with a right `.trashinfo`; Ctrl-C and Ctrl-V copy with the Amiga icon (the progress
  2 of 2); a drop on a terminal types the path quoted; a drop on the desktop opens; the big folder read in steps,
  Shift-Right to its last entry, its filter; every layout said fits its window; screenshots in Daylight (icons, the
  list), Heritage, Undercity (live switches), the big folder, 640 x 256 (list and icons) and the chipset (16 pens).
  **Not tested:** Shift or Alt held at a drop (move, link): the kernel's key injection (`CONI_RAW`) lets every
  modifier go at the end of each call, so a test cannot hold one across the mouse's release.
- `tools/themes-host-test.sh` (the packs), `tools/zsession-test.sh` (no cache made; the launcher's Files is
  zenith-files), `tools/zup-host-test.sh` (the package zenith with zenith-files still reproducible).
- **The battery before handing over** (fast mode, 2026-12-14, after the review's fixes): zt-test, zsession-test,
  zfiles-test (17 checks), zenith-test, dpy-test, dpy-mmu-test, rtg-test, card-test, zdesk-test, ttf-test,
  dlogin-test, zine-guest-test (310 checks), zup-host-test, zpkg-test and every host test passed (zsession-test's and
  zup-host-test's first failures were this stage's own test changes: a count of the publish lines, and the new
  program missing from the reproducibility check's copy).

**Screenshots** (true size; `ZT_SHOTS`): `zf-daylight-icons.png`, `zf-daylight-list.png`, `zf-heritage.png`,
`zf-undercity.png`, `zf-big-folder.png`, `zf-640x256-list.png`, `zf-640x256-icons.png`, `zf-chipset-list.png`,
`zf-chipset-icons.png` (FS-UAE's own, of the chipset).

### 25.6 Sizes and memory (68k, measured)

- **zenith-files** 104,428 bytes on disk (its code: main.c 25.6 KB, ops.c 5.7 KB, list.c 3.7 KB, pics.c 3.5 KB at -Os;
  the rest libzt, the PNG decoder and inflate for its thumbnail helper, libdisplay, keys.c, libz): over 13's budget of
  80 KB for the package (the thumbnail helper's PNG decoder and inflate are 12 KB of it). Its data: 512 KB of names
  and 20,000 entries of 26 bytes at most, grown as a folder needs; 32 pictures held in the server at most (4 KB
  each at 32 x 32).
- **displayd-zenith** 152,756 bytes on disk against 149,652 after stage 8 (+3,104: drag and drop); its memory before
  its heap +2.4 KB; the drag picture (9 KB) only while a drag runs. displayd and displayd-nortg byte for byte the
  branch point's (`cmp`).
- **zenith** 86,756 against 83,548 (+3,208: the pack's decoder 1.2 KB at -O2, the publisher's pack path, the
  desktop's drop). **term** 39,764 against 39,332 (+432: drops).
- **The themes' packs** 264 KB in the package (above); no cache file for a shipped theme in the user's home (Daylight's
  was 630 KB).

### 25.7 The review

An independent reviewer was given the branch's code (not these conclusions). It ran the pack decoder on 20,000
damaged copies under ASan/UBSan (nothing outside), found nothing that lets a client crash the server or make it write
outside, and confirmed the encoder and decoder agree, the peer checks, the closing and leaving cases, and the child
handling. Found and fixed (commit "the independent review's findings fixed"):
- **in zenith-files:** a name with `'` could run a command when opened through an `.app`'s exec line; a name with a
  line break broke `DND_PATHS`' rule (two lines: another path copied or moved); one refused `DND_START` ended dragging
  in the window for good; a wide Amiga icon or any icon at 2x was over the server's 32 x 32 drag picture (every drag
  at 2x refused); a question opened over another lost its paths; rename acted on the cursor when OK was pressed, not
  on the file it asked about; paste and drop limits were silent; a drop on the Trash place copied without a
  `.trashinfo`; long mount paths were cut; the trash's free-name loop could replace an earlier trashed item (a cut
  name or 1,000 tries); restore left the Amiga icon behind, delete-for-good in the trash left the `.trashinfo` files;
- **in term:** a dropped name with control bytes (Ctrl-U, Return) could run a command in the shell;
- **in the session:** files let go "on nothing" (the desktop) opened every one, programs included: now one file is
  opened, never a program;
- **in the server:** a screen coming to the front during a drag (Amiga+N, a program's own screen) let the drop land
  wherever the pointer was afterwards: a screen in front cancels it, every key is the drag's while it runs, and the
  manager's pointer grab and window drag answer -EBUSY; a stale tail in a shorter type; the data kept after its source
  left; four divisions a pixel in the drag picture's blend;
- **in the tests:** the desktop check passed on a failed start; the layout check did not see the status line and
  passed with no input.
Kept, with the reason: the pack is stamped by its theme file only (a user's copy with changed pictures: the manual
says to remove its pack); the count before a copy runs before the window answers again; emptying the trash empties
the home trash only (another filesystem's `.Trash-UID` stays: said in the manual).

### 25.8 What is left

- **Real hardware:** nothing of this stage has run on a real card or the PiStorm; every time here is FS-UAE's.
- **Shift and Alt at a drop** (move, link) are not tested: the kernel's key injection lets modifiers go after each
  call (25.5). A test hook that holds a modifier, or a real keyboard run on hardware.
- **Thumbnails** of JPEG, IFF and GIF wait for stage 10's picture library; **zenith-files** is over its 80 KB budget.
- **A program's start:** zenith-files opens its window and draws a small folder in 5.8 s on FS-UAE's 14 MHz 68020, of
  it 3.4 s the kit's theme read, mostly loading the theme's six fonts when no other program holds them yet (0.5 s
  when they are in the server's table); on the chipset's server 0.8 s; a folder of 3,000 entries is read and sorted in
  13 s, the first 1,000 shown after 4.9 s (**an emulator's figures**, far below Zenith's 68030 minimum). The fonts'
  load is the next speed item, measured first.
- **Not built:** a rubber band to select, spring-loaded folders, undo, the trash of other filesystems emptied, the
  classic `files` (D48) sharing this listing (its own is smaller and fixed: 4,096 entries).
- **The chipset build** (24.8b, 25.4): icons at a palette's colours and a y scale for tall pixels.
- **The partner's verdict** on the file manager's look, from the screenshots.

Stage 9: 2026-12-14, verified (FS-UAE: zfiles-test, zsession-test and the battery; PC: themes-host-test with the
packs; emulator timings labelled; nothing on a real card).

## 26. Stage 10, as built (2026-12-14, branch `d70-stage10`)

The partner's words: "fast, modern, and beautiful". Built: the decoders as programs of their own and their stream
(frozen in its own commit first, with its self-review), the picture library shared with `show`, JPEG and BMP, the
viewer `zenith-view`, and thumbnails of every format in `zenith-files`; first, the program start stage 9 left.

### 26.1 The decoders' stream (`ZIM1`, display/img/img.h; frozen first)

Zenix has no shared libraries (D13's library stage is not built), and the partner's rule is "load on demand,
plugins". So each format's decoder is a small program, `/lib/img/NAME` (`jpeg`, `png`, `bmp`, `ilbm`, `gif`), built
from `display/img/imgdec.c`, its decoder and the box reducer: a program opening a JPEG starts `/lib/img/jpeg` and
pays nothing for the other formats; the decoder's work memory is given back when it ends; a damaged or hostile file
can end only the decoder (on a machine with an MMU, D41/D60: it cannot touch the viewer at all). The cost is a
process start a picture and a pipe (4 KB a pass of the kernel's ring) between the two, small against a decode.
The command line and the stream are in docs/frozen-interfaces.md (D70 stage 10); the tags and the program names in
docs/claims.md. The viewer, the thumbnails and `show` read the stream through one reader, `display/lib/imgload.c`.

**Self-review of the stream (before any code used it):**

| # | Question | Answer in the format |
|---|---|---|
| 1 | Can it grow? | The header says its own length (a reader skips what it does not know); options and flags only at the end; an older decoder refuses an unknown option with status 2, so a newer program sees the refusal and does not misread. |
| 2 | Is the decoder trusted? | No: it is a program reading a hostile file. The reader checks every number (sizes 1-4096, the part inside the whole, the header and a reason at most 4 KB, the text printable) and never trusts the row count past the header's. |
| 3 | A damage found after the rows began? | "ZIME" after the rows: the rows given stay (a cut file shows what it has), the reason is said. |
| 4 | Big pictures and memory? | The decoder makes the picture the size asked (`-s` fit, `-z` exact) and, with `-c`, only a part: a viewer asks for the part on view of a picture too large for memory; nothing larger than 4096 x 4096 ever crosses the pipe. |
| 5 | Pixel format? | A R G B premultiplied, the display server's IMG_ARGB as it stands in memory on the 68k: rows go to the server without a conversion. |
| 6 | Byte order? | Big-endian throughout, said in the format. |
| 7 | Deadlock? | The decoder only writes (no input), its errors on its standard error (the caller's); the reader reads until the end (a full pipe only waits). |
| 8 | Which decoder? | The file's first bytes (`img_kind`), never its name: a renamed file opens. |
| 9 | Shared across packages? | The decoders ship in the package desktop (with `show`, which reads JPEG, PNG and BMP through them); Zenith's programs are in the package zenith, which needs desktop: two packages, updated apart, so the format is frozen. |

### 26.2 Speed first: a program's start

Stage 9 measured 3.4 s of `zenith-files`' 5.8 s start in the kit's theme read and put it on loading the theme's six
fonts. Measured again first (`make UDIAG=-DZT_PROFILE`, the kit's own counters; FS-UAE's A1200, a 68EC020 at 14 MHz,
the E-clock: **an emulator's figures**):

- **The fonts were not it.** With the session running, the theme's fonts are already in the server's table (the
  session holds all six): asking for them costs 0.12 s. Stage 9's test started the program while the session was
  still starting, and the two shared the CPU; a `sys_yield` took up to 0.6 s then.
- **On a quiet system** the kit's theme read was 0.51 s: the theme file 0.18 s, the fonts 0.12 s, and finding all
  52 parts (`DPY_IMAGE_FIND`, a request each) 0.17 s. **Tried and taken back:** finding each part when first drawn
  cut the read to 0.33 s, but zsession-test then saw the panel keep the old theme's colours after a switch, in two
  of three runs (finding again at the switch the parts drawn before did not cure it; finding all at once did). The
  likely cause is a redraw coming late for the server's hold of the screen at a theme switch (stage 7), which would be
  a server bug that slower programs show too: **to look at next**, with a test that delays a client's redraw.
- The rest of a window's start is the system's work for a new window: the session placing and focusing it, the
  server drawing its frame and shadow and the panel's button (stage 6 measured a raise and focus at 2.6 s on this
  machine). Not the program's, and not changed here.
- Not done, weighed: a pre-built font cache in the package (the fonts are held by the session anyway); a cache of
  the parsed theme (0.18 s; a file of its own to keep fresh for 0.1 s); one request finding all the parts (a
  protocol change for 0.17 s, after the hold above is understood).

### 26.3 The picture library (display/img/)

- **One decoder set, shared with `show`:** `pic.c` (IFF ILBM with HAM6, HAM8, EHB and 24 planes; GIF) moved from
  display/show/ to display/img/ (one copy: `show` links it from there and still uses its planes for a screen of its
  own); beside it `png.c` (stage 1), the new `jpeg.c` and `bmp.c`, `imgrows.c` (PNG, ILBM and GIF given as rows, an
  Amiga picture's size in square pixels: a lores pixel about as wide as a non-interlaced line is tall, hires half,
  super-hires a quarter, interlaced lines half as tall), `imgscale.c` (the reducer) and `imgkind.c` (the format by the
  first bytes). No system calls in any of them: the PC's test builds the same files.
- **Each format a program** (26.1): `/lib/img/jpeg` 30 KB, `png` 26 KB, `bmp` 18 KB, `ilbm` and `gif` 20 KB on disk
  (sizes in 26.9), in the package desktop. `show` reads JPEG, PNG and BMP through them (at most 1024 x 1024, as a
  24-bit picture in its window; `PIC_ARGB`), `zenith-view` and `zenith-files` everything.
- **JPEG** (`jpeg.c`, written from ITU-T T.81): baseline and extended sequential Huffman and progressive, 8-bit
  samples, 1, 3 or 4 components (grey, YCbCr or RGB by JFIF and Adobe's marker and the components' names, Adobe CMYK
  and YCCK), any sampling factors 1-4, restart markers, several sequential scans (a component a scan). The IDCT is the
  even/odd split with Loeffler, Ligtenberg and Moschytz's 12 multiplies, its constants derived again here
  (sqrt(2) cos(k pi / 16) sums, 13-bit fixed point; two passes, 16 x 16 multiplies: a 68020's fast ones); a column or
  row with only its DC is one value. **Scaled decoding:** at 1/2, 1/4 and 1/8 the same transform at 4, 2 and 1 points
  on the coefficients it needs (the samples halfway between the 8 the full one would give); chroma that is
  subsampled is made at the luma's size by its own larger transform (a 4:2:0 picture at 1/2: luma 4 x 4, chroma 8 x 8)
  so it needs no upsampling; else the chroma is repeated (box). **Progressive** keeps its coefficients until the end:
  at 1/1 all 64 a block, at 1/2, 1/4, 1/8 only the 16, 4 or 1 the smaller transform uses, plus a bit a coefficient
  (what the refining scans must know): 136, 40, 16 or 10 bytes a block, so a 1600 x 1200 4:2:0 photo (45,000
  blocks) needs 6.1 MB at 1/1 and 0.45 MB at 1/8; the decoder says the smallest scale its 6 MB allow (`minshrink`). Entropy decoding: a 9-bit table for the codes, and an 11-bit
  table of whole coefficients (code, run and value) and of EOB and ZRL, so most of a photo's coefficients cost one
  look-up, the bits held in registers for a block. Built with `-fwrapv`: a damaged stream's huge coefficients wrap in
  the sums (wrong pixels, defined behaviour). Refused with a reason: arithmetic coding, 12-bit, lossless,
  hierarchical, DNL, larger than 8192 x 8192.
- **BMP** (`bmp.c`, from Microsoft's documentation): 1, 4, 8, 16, 24, 32 bits, the OS/2 header, V4 and V5 headers
  (an alpha mask), bit fields, RLE8 and RLE4, bottom-up and top-down; a 32-bit picture without an alpha mask is opaque.
  Uncompressed rows are read straight from the file.
- **The reducer** (`imgscale.c`): smaller by half or more, each pixel the average of the area it covers (8-bit
  weights that add up to exactly 256 for every pixel made, so white stays white; the sums fit 16 bits: 16 x 16
  multiplies); smaller by less than half both ways, the two nearest pixels each way weighed (nearly the area's average
  there, a third of the work); larger, pixels repeated; premultiplied on the way; only the part asked for is computed
  (a tile). The same size: premultiplied and reordered only.
- **`-q`** (a reader on a slow CPU): a JPEG given at its scaled decode's own size when that is less than half as
  large again as the size asked, the server stretching it (no averaging: a third of a fitted photo's time on the
  68020); `zenith-view` uses it on a 68020 or 68030 unless its setting `smooth yes` says otherwise.

### 26.4 `zenith-view` (display/zview/zview.c, /bin/zenith-view, docs/man/zenith-view.txt)

- **One window drawn by the program in the theme's way** (as zenith-files): the picture's area on a dark backdrop
  (the theme's text colour in a light theme, its field colour in a dark one, black in full screen), the status line
  (the name, the size, the zoom, the place in the folder, a progress bar while decoding) with seven buttons drawn from
  fills (previous, next, zoom out, zoom in, fit, turn, info: no glyph a font may lack), and the info panel at the right
  (format, mode, size, square-pixel size, the file's size and date, the size decoded at, the time it took). The
  picture's area is laid out from the window's size: at 640 x 256 the panel is left out below 110 units.
- **No copy of the picture in the program.** The decoder makes the picture the size it is shown at; its rows go into
  tiles of at most 512 x 64 pixels (`IMG_ARGB`, 128 KB) given to the server as each 64 rows come (a strip buffer of
  64 rows), each drawn at once: the picture appears while it decodes. A tile is drawn with `O_RIMAGE` at 1:1 and with
  `O_NINE` (no insets: a stretch, nearest pixel) at any other zoom: zooming shows the picture at once, the server's
  work. When the program is idle for 0.4 s, a base that is clearly (5 %) not the best for the size shown is decoded
  again at that size ("sharper"), once for a size.
- **The room:** the server's room for one client's pictures (`dpycaps.imgmax`, 4 MB) and half the free fast RAM
  less 1 MB, asked at each picture; the first decode is asked to fit the area and that room (`-m`). Shown larger
  than the room can hold whole (a 1600 x 1200 photo at 100 % is 7.7 MB), the base takes what the view leaves and the part on
  view is decoded at the shown size into the rest (**the detail**: `-z W H -c X Y W H`; the decoder leaves the
  columns and rows outside the part undone and stops after its last row); moved past it, the next detail follows when
  idle. A detail is asked for only when it covers the whole view; one the server refuses a tile of is given up and
  the room found remembered. A tile the server refuses (no memory) decodes the picture again at half the size (at most 3 times).
- **Zoom** in steps (3 % to 800 %; keys, the buttons, a double click for 100 % at the point and back), the point under
  the view's centre kept; **pan** by dragging or the keys: the server moves what is on view (`O_COPY` inside the
  picture's area) and only the strip that came into view is drawn; **turning** in 90-degree steps decodes again and
  turns the rows as the tiles are made (no copy); **fit** follows the window (a resize, full screen, the info panel).
- **Next and previous** in the folder (the names that end like a picture, in name order; the file's first bytes
  decide); a drop of a file opens it; **full screen** asks the window manager for the whole screen and hides the
  status line; a **slideshow** steps every `slideshow` seconds (the settings file) once a picture is decoded; Esc
  leaves full screen, then the slideshow, then the program.
- **Keys** from `~/.config/zenith-view/keys` (display/keys.h's format and parser, written when missing, `-K`), 20
  actions; F1 shows them in a kit window. **Menus** in the panel: Picture, View, Turn, Slideshow.
- **On the classic desktop** (no `DPYCAP_ALPHA`) it starts `show` with the picture and ends.
- **Decoding never stops the window:** the loop waits on the display's port and the decoder's pipe together
  (`sys_evwait`), reads what has come and goes on; the status line's progress is drawn twice a second at most.

### 26.5 Thumbnails of every format in `zenith-files`

The thumbnail helper of stage 9 (`zenith-files -T`, PNG only, its own copy of the PNG decoder and inflate) is gone:
`zenith-files` starts the picture's decoder itself (`imgl_start`, fit to the thumbnail's size: a JPEG decoded at
1/8, a large PNG averaged) and reads its stream a piece a pass of its loop (the window never waits; the loop wakes
every 10 ms while a decoder runs), then writes the cache file as before (`ZTH1`, `~/.cache/zenith/thumbs/`). JPEG,
PNG, BMP, IFF ILBM and GIF up to 24 MB get thumbnails; `zenith-files` is 8.6 KB smaller (its own PNG path left
it). Pictures open in `zenith-view` (its `.app` file's `types`).

### 26.6 640 x 256 and a palette

The viewer lays out from its window: at 640 x 256 the picture's area is what the window leaves below the status line
(the test's 630 x 186 window: 630 x 154), the info panel only from 110 units across; the buttons keep their size. On
a server without Zenith's pictures (the chipset's, 16 pens) the viewer hands the picture to `show`, which dithers it
into the pens (and now reads JPEG, PNG and BMP through the same decoders). The chipset build of Zenith (24.8b) will
need the tiles dithered to the screen's palette by the server; nothing in the viewer assumes a deep screen beyond
`DPYCAP_ALPHA`.

### 26.7 Tests

- `tools/img-host-test.sh` (PC, in check.sh's host list; needs PIL, numpy and libjpeg-turbo's `djpeg`/`cjpeg`): test
  pictures made from numbers (tools/mkzvtest.py's scene: a sky, a sun, hills, a checker floor, fine lines, grain);
  JPEG in 4:4:4, 4:2:2, 4:2:0, 4:4:0, 3:1, grey, progressive, optimised, quality 100, 1 x 1 and odd sizes, restart
  markers (also progressive), one scan a component, RGB by Adobe's marker and by the components' names: **at full size
  every one equals libjpeg-turbo's accurate integer decode with box upsampling (`djpeg -dct int -nosmooth`): 0 levels
  off**; at 1/2, 1/4, 1/8 against the full decode's k x k averages (mean within 3 levels, 99 % within 32; the 3:1
  file 5 and 48); a JPEG's parts (the decoder skipping what a tile does not need) exactly the whole's pixels; BMP in
  every depth, RLE8, RLE4, 16-bit 5-5-5 and 5-6-5, 32-bit with an alpha mask, top-down, the OS/2 header, exactly (and
  read the same by PIL); PNG exactly against PIL; mkpics.py's 102 ILBM and GIF cases exactly; the reducer against a
  model of its arithmetic (box, linear, repeat), whole and in tiles, a 6000-wide picture, white staying white; damaged
  files refused with their reasons; then damaged copies of each format decoded under AddressSanitizer and UBSan (3,000
  a JPEG, BMP and PNG file, 300 a ILBM/GIF case).
- `tools/zview-test.sh` (FS-UAE, in check.sh's list): the A1200 (68EC020, 8 MB; a pretend card of 640 x 480, then
  640 x 256), pictures from tools/mkzvtest.py (a
  rendered dusk over mountains and a lake, the test scene, mkpics.py's HAM6 and GIF, a BMP, a PNG with see-through
  edges); ztgallery -s drives the session and the viewer by keys; tools/zview-check.py compares the pretend card with
  the same decoders built on the PC: a PNG shown at 100 % (and again after the window was drawn again), the 1600 x 1200
  photo fitted, 100 % (in the 640 x 256 run, the detail of the part on view decoded at full size: the 640 x 480 run
  leaves an 8 MB machine too little room, and the viewer says the detail was given up), turned a quarter right (after the
  sharper decode), a progressive JPEG and an IFF HAM6 fitted: every pixel the decoder's; next and previous through
  the folder; every format by its own decoder; the tiles within the server's room; 640 x 256 (the photo fitted, the
  info panel). Screenshots (`ZT_SHOTS`) in Daylight, Heritage and Undercity.

### 26.8 Speed (FS-UAE's A1200, a 68EC020 at 14 MHz, cycle exact, 8 MB; **an emulator's figures**, far below Zenith's 68030 minimum; nothing measured on hardware)

The decoders alone (`time /lib/img/NAME ... > /dev/null`, `UDIAG=-DZT_PROFILE` for the parts):

| Picture | First built | After the work below |
|---|---|---|
| 1600 x 1200 JPEG (4:2:0, q 88) to 100 x 75 (1/8: a thumbnail) | 12.1 s | 11.6 s (of it Huffman of the whole file 9.6 s) |
| the same fitted to 624 x 468 (1/2, then averaged) | 57.0 s | 47.0 s (blocks 19.4 s, colours 6.7 s, averaging 16 s) |
| the same at 800 x 600 (1/2, no averaging: `-q`'s case) | 30.9 s | 30.8 s |
| 240 x 160 PNG | 5.4 s | 5.4 s |
| 160 x 120 GIF, 320 x 64 HAM6 IFF | 0.7 s, 1.9 s | |

What changed, each measured: the averaging of a reduction under half by two taps each way and 16 x 16 multiplies
(the box's 8 multiplies a source pixel and byte-wise clearing were 27 s of the first 57); the coefficient table
(one look-up for 99.5 % of a photo's coefficients, counted on the PC), the bits in registers, 16 x 16 dequantising,
pairs sharing chroma in the colour conversion, a JPEG part's columns and rows outside a tile left undone. What did
not move the 68020's figure: the entropy loop is already short (about 25 instructions a coefficient); this
emulated machine's fast RAM is slow to touch. The 68020 is not Zenith's minimum: a 68030 at 50 MHz is several times
faster; real-hardware figures are the next step (26.11).

In the viewer (zview-test, 420 x 300 window): the window open and the first picture shown 2.7 s; a 240 x 160 PNG
7.7 s; the photo fitted at 357 x 268 (1/2, averaged) 30 s; a progressive 640 x 480 JPEG 33 s; the HAM6 IFF 1.8 s,
the BMP 3.8 s, the GIF 1.9 s.

### 26.9 Sizes and memory (68k, measured)

- **zenith-view** 71,612 bytes on disk (the viewer 19 KB of code at -Os, imgload 3 KB; the rest libzt, keys.c, libdisplay,
  libz); within 13's budget of 80 KB. Its memory besides the code: a strip of 64 rows of the base (a 437-wide base:
  112 KB), a tile buffer (128 KB at most), the detail's strip while one decodes; the picture itself is in the
  server (tiles, counted against the client's 4 MB).
- **The decoders** (package desktop): jpeg 33,872, png 27,600, bmp 20,180, ilbm 21,612, gif 21,608 bytes (each with
  the reducer, the stream writer and its part of libz; 16 KB of output buffer in BSS). A JPEG's work memory: its rows
  of a row of blocks, or a progressive file's kept coefficients (26.3).
- **zenith-files** 96,056 against 104,428 (-8,372: the PNG helper and its decoder gone, the stream reader in);
  **show** 44,576 against 40,108 (+4,468: the stream reader and the 24-bit path); **zenith** 86,908 against 86,756
  (+152: the CPU test moved into libzt).
- **displayd and displayd-nortg byte for byte main's** (`cmp`); displayd-zenith unchanged (152,756).

### 26.10 The review

An independent reviewer read the library and the decoders (built crafted files and ran them under the sanitizers),
then the clients. Found and fixed:
- **in jpeg.c:** sampling factor 3 at a scaled size (no 3- or 6-point transform: read uninitialised values; now the
  box); components named R, G, B without Adobe's marker decoded as YCbCr; Adobe YCCK not inverted before K; the
  progressive memory estimate ignoring that chroma made at the luma's size enlarges every component's kept
  coefficients (11 MB for an estimated 4.5); no limit on scans (each a full pass: a hang on a 68k: now 1,000); the
  components of an interleaved scan taken in the frame's order, not the scan's;
- **in bmp.c:** an RLE move could carry x past the row and, in a large file, wrap to a negative index (a wild write);
  a height of INT_MIN negated;
- **in imgscale.c:** the linear positions overflowed 32 bits past about 33 million (a 6000-wide picture);
- **in imgdec.c and imgload.c:** `-q` could exceed 4096; the stream's header was checked for range but not against
  what was asked, so a client allocating by its request could be overrun (now refused); a refused stream's decoder
  was waited for without being stopped;
- **in zenith-view:** a failed tile buffer allocation could overrun the strip (now the half-size retry); a failed
  detail was asked for again on every pass (remembered now; a detail past 4096 not asked); the loop stayed on its
  fast wake after the first zoom; a cut-short picture's missing rows showed the previous picture; base tiles
  stretched past `O_NINE`'s 4096 were not drawn (the zoom is held below that now); a 64-bit divide;
- **in zenith-files:** the loop woke every tick while a thumbnail decoded (it waits on the pipe now); a thumbnail's
  buffer kept after the folder changed;
- **in the tests:** every file built with `-fwrapv` (only jpeg.c is): the sanitizers could not see signed overflow
  elsewhere; the crafted cases are in img-host-test now.
Kept: a rotate or a sharper decode gives the old tiles back before the new decode (a failed decode shows its reason
and no picture); a restart marker's number is not checked (the decoder resynchronises anyway).

### 26.11 What is left

- **Speed on the 68020:** a 1600 x 1200 photo still takes tens of seconds on FS-UAE's 14 MHz 68020 (26.8): the
  Huffman decoding of the whole file (also at 1/8: thumbnails) and the IDCT dominate. Next: the entropy loop and the
  IDCT's column pass in assembly (measured first on a real 68030, the minimum); chroma at 1/2 by the 4-point transform
  and repeating instead of the 8-point one on a slow CPU; progressive JPEGs' coefficients decoded straight to the
  scale. Nothing here has run on a real 68k: the figures are an emulator's.
- **Real hardware:** none of this stage has run on a real card or the PiStorm.
- **Not built:** a checkerboard under see-through pictures, colour profiles and
  EXIF orientation (a JPEG is shown as stored), animated GIFs (the first image), IFF PBM/ACBM/DEEP, show's own screen
  for a decoder program's picture (24-bit: the window), full screen without the window's frame (the window manager
  gives the whole screen to the window's inside only as far as its frame allows).
- **The chipset build** (24.8b): the tiles dithered to a palette by the server; until then the classic desktop
  hands pictures to `show`.
- **The partner's verdict** on the viewer's look, from the screenshots.

Stage 10: 2026-12-14, verified (FS-UAE: zview-test, the card's pixels against the same decoders on the PC; PC:
img-host-test; emulator timings labelled; nothing on a real card or a real 68k).

## 27. Stage 11, as built (2026-12-14, branch `d70-stage11`)

The partner's words: "fast, modern, and beautiful"; the terminal is where the partner spends the Amiga's time online
(telnet to Amiga boards), so Amiga text art must look right: fonts with touching rows, no row spacing added.

### 27.1 The protocol (claimed and frozen first)

Two additions, in docs/claims.md and docs/frozen-interfaces.md (D70 stage 11) before any code used them:

- **`DPY_CLIP` 50, the session's clipboard** (copy and paste between programs: there was none). The server holds one
  clipboard for all its clients (fast RAM, at most 64 KB), a type and the bytes; `CLIP_SET` replaces it, `CLIP_GET`
  reads it (the whole length always said, so a client can ask again with room). Only on Zenith's server: the base
  displayd stays byte for byte main's; a classic server answers -ENOSYS and the terminal keeps a clipboard of its own.
- **OSC 7730, a program's console rules in a terminal window.** telnet's BBS modes set the console's rules
  (`CON_RULES`: wrap at once, ESC[2J homes, bold is bright, iCE colours, the CGA palette, LF without CR, 8-bit text).
  In a window its standard output is a pseudo-terminal and the call fails, so ANSI art wrapped and coloured wrong.
  telnet now sends the rules as a control string the terminal reads; the console and the classic term swallow it as
  any OSC.

**Self-review (before any code used them):**

| # | Question | Answer |
|---|---|---|
| 1 | Can they grow? | `struct dpyclip` has a size (first 32) and room in `type` for other kinds; new `CLIP_*` operations at the end. OSC 7730 grows by bits; a terminal ignores bits it does not know. |
| 2 | Hostile clients? | The server copies at most 64 KB through `peer` checks; a bad type or size is refused; any client of the desktop may read it, as on every desktop (the session's user's programs). A rule bit only changes how that window draws the program's own text. |
| 3 | Memory without an MMU? | One buffer, malloc'd at set, the old one freed only after the new one is in (a failed set keeps the old). |
| 4 | Older and newer parts meeting? | An older server: -ENOSYS (the terminal's own clipboard). An older terminal: the OSC swallowed (the screen as before this stage). A newer telnet on the console: the call works and nothing is sent. |
| 5 | One system? | One clipboard in the one server; the rules are the console's own bits and meanings (D20 4.3), not a second set. |

### 27.2 Speed and correctness first (26.2's and 26.11's left-overs)

**A theme switch's hold of the screen (displayd-zenith).** Stage 10 took back libzt's lazy part lookup because
zsession-test then saw the panel keep the old theme's colours. Traced with a debug build (each `EV_EXPOSE` the hold
waits for, each `DPY_DRAW` that ends a window's wait): the server held the screen until every exposed window's next
`DPY_DRAW`, but the session answered exposes that were queued *before* the switch (in the old theme's colours) after
the switch's `DPY_WM_STYLE2` and before it read the `DPYS_THEME` event. Those draws ended the hold, the screen was
pushed with the old panel, and the real redraw came 2-3 s later, after the test's dump. A faster program (the lazy
lookup) only made it likelier. The fix: the server notes each client's ring count just past its `DPYS_THEME` record
and counts a window's draw for the hold only once that client's tail has passed it (read from its ring, through
`POST_READ` under full protection); a full ring (records lost) waits for nothing; `HOLD_MAX` still caps the wait. With
it libzt finds each part when first drawn again: the kit's theme read 0.51 -> 0.33 s (stage 10's emulator figure).
zsession-test passed three runs out of three (it failed in the first run with the lazy lookup alone). displayd and
displayd-nortg are byte for byte main's: the hold is the Zenith build's only.

**JPEG in 68020 assembler** (`display/img/jpeg68k.S`): a sequential block's DC and AC coefficients (the 9- and 11-bit
tables, the bits in registers for the block, jpeg.c's `fill` and slow ways called for the rest) and the IDCT at 8 and
4 points, the same arithmetic as the C (the 16 x 16 `muls.w`, the rounding, the wrapping; the clamp table's +128
folded into the rounding constant gives the same index after the mask, also when a damaged block's sum wraps). The C
stays the reference: the PC's build and img-host-test use it (still 0 levels off libjpeg-turbo), `-DJPEG_C` builds it
on the 68k. In both: a block is not cleared at 1/8 (only its DC is read, always written) and a block's place in the
rows is stepped (three 32-bit multiplies a block before). `tools/jpeg68k-test.sh` decodes 9 pictures with both on
FS-UAE's 68020 and compares the streams byte for byte (equal), and times them (**an emulator's figures**):

| Picture | C (stage 10) | Assembler |
|---|---|---|
| 1600 x 1200 photo at 1/8 (a thumbnail) | 10.75 s | 9.02 s |
| the same fitted to 624 x 468 (1/2, averaged) | 47.2 s | 44.4 s |
| the same at 800 x 600 (`-q`) | 30.6 s | 28.2 s |
| 640 x 480, 4:4:4, q 95, full size | 26.8 s | 24.9 s |
| 640 x 480, 4:2:2, q 100 (large coefficients) | 28.8 s | 25.8 s |
| 640 x 480 grey | 9.02 s | 8.53 s |

Less than hoped: on this emulated A1200 the time is the decoder's memory traffic, not its instructions. A thumbnail's
45,000 blocks cost about 2,800 cycles each, and the assembler's inner loop (about 20 instructions a coefficient, in
the 68020's 256-byte instruction cache) did not move that much; stage 7 measured this machine's "fast RAM" at about
36 cycles a pixel for a long copy. A real 68030 (Zenith's minimum) with its data cache and burst fills is the figure
that counts; nothing here has run on one.

### 27.3 `zenith-term` (display/term/zterm.c, /bin/zenith-term, docs/man/zenith-term.txt)

**One terminal, two faces.** 11.1 planned term's deep path inside term. Built instead as a program of its own in the
package zenith over the same cell model (display/term/model.c: the kernel's term.c, unchanged), because everything
Zenith adds (tabs, fonts, the theme, the clipboard, keys, selection) would cost every classic and demo-floppy user
(goal 4: the base unchanged in size). What both share is written once: the parser (model.c), the keys sent to the
program and the drops typed (display/term/tio.c, new: term's own copies moved there). On the classic desktop
zenith-term starts term. The session's Terminal (menu, keys, the launcher's `.app`) runs zenith-term.

- **The model, grown for tabs** (display/term/model.c; kernel/term.c only got `#ifndef` guards, the kernel image is
  byte for byte the same): a tab is one of the model's consoles (1-9; `m_tab` the one shown, `con_cur`, so only it
  draws; `m_write_to` feeds the others' grids); zenith-term builds it with 1,000 lines of scrollback a tab (`HLINES`,
  its high-row slots 16 bits wide) and grids 128 columns wide (`tcols`), term with 200 and 80 as before. New readers:
  a display row of the scrollback view (`m_view_row`), a line's text (`m_text`, UTF-8), the cursor, the rules
  (`m_rules`, the console's `rules_set`). **Fixed on the way:** `m_rows` changed the model's row count without new
  grids, so a term window made taller than it began wrote past its grids (no MMU: another program's memory). It now
  makes every tab's grids again (`term_regrid`, the console's own two steps; the cursor's row kept on the screen, the
  rows above it into the scrollback); refused for want of memory, the old size stays.
- **Drawing.** A cell run (one colour, one font, consecutive cells) is one `O_RTEXT` with an opaque background: the
  server fills the box and writes only covered pixels (stage 3's fast path), so a row is a handful of orders. A
  font whose Latin-1 glyphs are not all one cell wide (a proportional Amiga font) is drawn a cell at a time. Rows are
  as tall as the font: Go Mono 14 gives 7 x 14 cells, the 8 x 8 Topaz 8 x 8; nothing is added between rows.
- **Box lines and blocks as shapes** (U+2500-257F, 2580-259F) in every font but the 8 x 8 (whose own glyphs, the
  console's, already tile): blocks, halves, eighths and quadrants as fills of exact cell fractions; the shades as the
  mix of their two colours (25, 50, 75 %); box lines as light, heavy or double strokes from the cell's middle to its
  edges (arcs as corners, dashes as lines). A TrueType font's own box glyphs do not reach its line height; these do,
  so a board's art joins up in any font.
- **Colours.** Each theme's `term-palette` (16 colours, 0 the background, 7 the text), `term-cursor`, `term-select`
  and `term-font` (tools/mkthemes.py; the packs' stamps follow the theme files): Daylight an ink-dark slate with soft
  colours, Heritage a deep Amiga blue with the Amiga's own 8 x 8 Topaz and an orange cursor, Undercity near-black with
  the cold teal and the hot red. A theme file without them gets the VGA's colours. Bold is the bright colour (boards
  draw it so; `bold-bright no` gives the server's bold). The board's VGA colours while its rules say `CONR_CGAPAL`.
- **Boards in a window (OSC 7730, 27.1).** telnet's Amiga and PC modes set the console's rules; over a pty the call
  fails, so telnet now sends them as OSC 7730 when its output is a terminal, and zenith-term applies them to that
  tab's model (`rules_set`: wrap at once, ESC[2J homes, bold bright, iCE, the VGA's colours, LF alone, 8-bit Latin-1
  text). The PC font is not loaded in a window: CP437 comes as UTF-8 (telnet's fallback) and its box lines and blocks
  are drawn as shapes. The 8 x 8's Latin-1 glyphs are the ROM's Topaz: Amiga boards' art looks as on the Amiga.
- **Tabs** (up to nine, a pty and a program each): the bar (the theme's tab parts) appears with the second tab; a
  program's end closes its tab; output to a tab not shown goes into its grids only.
- **Scrollback, fast.** The view moves by copying what stays (`O_COPY`) and drawing only the lines that came into
  view; output while the view is back keeps the view on its lines; the title says how far back it is. A screen's
  scrolling during output is term's: a burst is one copy and the rows it left, at most every 4 ticks (jump scroll).
- **Selection, copy and paste.** The left button selects (a drag; a double click a word), the selection is copied to
  the session's clipboard when the button is let go (`DPY_CLIP`, 27.1; and by RA+C); the middle button or RA+V
  pastes it as typed (a newline is Return), into the pty as it takes it (a paste of 64 KB never blocks the window).
- **Keys** from `~/.config/zenith-term/keys` (written when missing; `-K` prints them): the keys format's names with
  the right Amiga key (`<RA-t>`; the left is the session's), parsed by `keys_mods` and the one raw-key table, now in
  display/lib/keys.c (`keys_raw`, moved out of zdesk/wmkeys.c, which uses it too). Every other key goes to the
  program. Menus in the panel: Terminal, Edit, View (fonts, 80 x 25, 80 x 32, the keys window).
- **Sizes.** 80 x 25 by default (a board's screen; `size CxR` in the settings), at most what the screen holds: at
  640 x 256 in the 8 x 8 that is 77 x 22. No resize steps: the server keeps a window's steps from the size it has, and
  the tab bar or a font change alters what is not cells, so the rows shrank by one at each theme switch with steps; a
  size the cells do not fill is the margin's colour.

### 27.4 Tests

- `tools/zterm-test.sh` (FS-UAE, in check.sh's list): the A1200 (68EC020, 8 MB) with Zenith installed, a pretend card
  of 800 x 600 at 32 bits (and 640 x 256); text made by `tools/mkansi.py` (ours: a ZENIX logo in full blocks with
  shaded edges, half blocks, a double-line frame, light and heavy box lines, the 16 colours, text; a shell's coloured
  listing; an Amiga board's Latin-1 bytes; 2,000 numbered lines). ztgallery drives the session and the terminal by
  keys and the mouse; `tools/zterm-check.py` compares the dumped card with the cells mkansi wrote: every cell of the
  80 x 25 board screen (blocks and halves exact, shades the mix, box lines through the middle to the edges, letters in
  their colour) in Go Mono 14 (Daylight), Topaz 8 (Heritage's), Undercity, under the tab bar, and at 640 x 256 (76 x 21
  of it in the 8 x 8); the logo's stem one unbroken line over seven rows (rows touch) in both fonts; the Amiga board's
  bytes one cell each in 8-bit mode (a UTF-8-looking pair stays two cells); a second tab by its key; the font a size
  larger and back, 80 x 32 and 80 x 25 by their keys; a line selected by the mouse, copied to the clipboard, pasted
  into `cat`, written to a file: the same text; the scrollback a line back (the rows one row lower, pixel for pixel:
  the copy), two pages back (the title), and forward to the end: every pixel as before; 2,000 lines through cat
  timed in zenith-term (both fonts) and term. Screenshots (`ZT_SHOTS`) in the three themes.
- `tools/jpeg68k-test.sh` (FS-UAE, in check.sh's list): 27.2.
- zsession-test now checks that the Terminal item starts zenith-term; zup-host-test packs it; term-test (the parser
  on the PC) unchanged and passing.

### 27.5 Speed (FS-UAE's A1200, a 68EC020 at 14 MHz, cycle exact, 8 MB; **an emulator's figures**)

- 2,000 lines of 84 characters through `cat` (each wraps to two rows: 4,000 rows scrolled), the final build, each run
  alone: zenith-term in Go Mono 14 106 s, in Topaz 8 108 s (twice each, within 1 s); the classic term on the same deep
  server 195-209 s. A build before the review measured 72-85 s in the full test; not reproduced alone (the figures
  depend on when the presents fall). Counted in a debug build (of the variant below that redraws every row): about 150
  presents for the 4,000 rows, ~20 rows each, ~1.1 text orders a row, about 46 ms a row of 80 Topaz glyphs in the server:
  drawing the burst's rows is the time, the parser (m_write) a tenth of it. Redrawing every row at a burst instead of
  the copy was slower (135-143 s), so the copy stays for any number of lines. A burst is shown at most every 4-40
  ticks (a quarter of the time drawing, term's rule).
- The scrollback: a page back is one `O_COPY` of what stays plus the rows that came into view; 49 lines back (more
  than a screen) is the whole view drawn once.
- A window's start: 2.8 s to the first picture with Go Mono 14 already drawn by ttf2font (7.5 s the first time on a
  system: ttf2font draws the size once and caches it), 2.1 s in Topaz 8.

### 27.6 Sizes and memory (68k, measured)

- **zenith-term** 98,152 bytes on disk (its own code 26 KB at -O2 and the cell model with the console's parser
  26 KB as compiled, before the link drops what is unused; libzt, libdisplay, keys, libz); in the package zenith with Go Mono (`display/ttf/go-mono.ttf`, 43,504
  bytes, cut as Go Regular is, the same BSD-3 licence: display/ttf/gofont.LICENSE). Memory a tab: its grids (128
  columns x rows x 3 + the row table: 9.7 KB at 25 rows) and, once it scrolls, its scrollback of 1,000 lines of 128
  columns (256 KB, allocated whole on the first scroll; a line with characters past U+00FF takes a 128-byte row more
  from a pool). Nine tabs that all scrolled: 2.3 MB. A scrollback that cannot be had is said once and the tab goes on
  without it; a tab's grids that cannot be had end the program with a line (the parser's panic), never a hang.
- **term** 39,764 -> 43,172 bytes (+3,408: the grids made again on a resize, the fix in 27.3, and tio.c);
  **telnet** +296 (OSC 7730); **zdesk** +380 and **zenith** +1,032 (the raw keys' table now in keys.c with F1-F10,
  `-`, `=`, `,`, `.`; the session's Terminal runs zenith-term); **dlogin** unchanged.
- **displayd-zenith** 152,756 -> 153,820 (+1,064: the clipboard, the hold's ring check). **displayd and
  displayd-nortg byte for byte main's** (`cmp`); the kernel image byte for byte main's (kernel/term.c's guards only).
- **/lib/img/jpeg** 33,872 -> 34,128 (+256: the assembler in, the C's block loop and two IDCTs out on the 68k).

### 27.7 The review

An independent reviewer read the changes (the server's hold and clipboard, the assembler against the C, the model,
zterm.c, telnet, keys, the theme parser) and found no divergence between the assembler and the C (offsets, the ABI,
the slow ways' arguments, the clamp index's wrap checked by hand). Its findings, all fixed:
- a background tab's answer to ESC[6n (a board's ANSI detection) was typed into the shown tab's program: answers go
  to their own tab now (`m_answer(tab, ...)`);
- an OSC 7730 took effect for the text before it in the same read: the output is now written up to each control
  string's end, then the string acts (the rules for the text that follows, as frozen);
- a paste while scrolled back left the view stale and the title "lines back": it returns to the end first;
- only a one-line scroll was seen as a scroll: the parser joins a write's scrolls into one (`m_move(0, k, rows - k)`),
  so the view drifted while scrolled back and lost the one-copy scroll: any k now, and the view kept by the
  scrollback's growth;
- the parser's out-of-memory panic was an endless loop: it now says so and ends; a failed scrollback is said once;
- the last character of a full 128-column line of 3-byte characters was cut from a copy; a selection past the
  clipboard's 64 KB is said;
- a selection's line numbers move once the scrollback is full and output scrolls: it is dropped then;
- `DPY_CLIP` answered on a screen that was not deep (the frozen text says a `DPYCAP_SHARED` server): -ENODEV now, as
  `DPY_DND`; `CLIP_GET` checks the struct's size; `dpy_clip_set` refuses a type longer than 15 bytes;
- a ring that lost records after the theme's record dropped the hold's wait for that client: only when the theme's
  record itself was lost;
- on the classic desktop the hand-over to term passed `--` and stripped `-v`/`-f` from the command's own words;
- a long drop could be cut in the middle of a quoted name by the 512-byte key buffer (term had it too): a drop is
  typed in one piece (zenith-term: as a paste, any length);
- pasted text could type ESC and control characters into the program: only Tab and text (a newline as Return).
Kept: the scrollback's 1,000 lines a tab (256 KB when used; Zenith's minimum machine has 16 MB) and its stub's "fast
RAM" answer (Zenith needs fast RAM).

### 27.8 What is left

- **Real hardware:** nothing of this stage has run on a real card, a real 68030 or the PiStorm; the JPEG
  assembler's speed is to be measured on a real 68030 (the emulated A1200's memory hides it).
- **Not built:** mouse reporting to programs, 256 and true colours as RGB (shown as the nearest of 16, as on the
  console), bracketed paste, a bell, a search in the scrollback, a scroll bar (the title says how far back), bold
  and italic font faces (bold is the bright colour, or the server's bold), the PC font (CP437 comes as UTF-8 in a
  window; in the 8 x 8 its glyphs are the console's Unicode supplement's), more than 128 columns.
- **The partner's verdict** on the terminal's look, from the screenshots.

Stage 11: 2026-12-14, verified (FS-UAE: zterm-test's cells and pixels, jpeg68k-test's streams, zsession-test three
times; PC: img-host-test, term-test, themes-host-test); emulator timings labelled; nothing on real hardware.

## 28. Stage 12, as built (2026-12-14, branch `d70-stage12`)

The partner's words: "fast, modern, and beautiful". Stage 12 is `zenith-settings`, and first the speed of text for every
Zenith program (27.5 left it the terminal's main cost). The main session added the keyboard (2026-12-14): the keymap
was the kernel's Swedish one, fixed; a hard-coded keymap is a real gap for everyone else, so it is loadable now.

### 28.0 Sharp on the PiStorm's HDMI (the partner's hardware findings, first)

The partner ran Zenith on the PiStorm A1200 (vc4.card, an HDMI monitor of 1600 x 1200). Two faults, one cause each:

- **Smudged text and icons:** the desktop ran at a size other than the HDMI's own, and the HVS stretched it by a
  factor that was not whole (its kernel is nearest-neighbour, hvslist.c: at 1.8 or 2.4 some pixels come out wide,
  some narrow). displayd-zenith now takes the **output's own size** (the driver's `UCMF_NATIVE` mode, its deepest
  bits) when no `desktop-card` line is saved, if the deep screen leaves fast RAM to spare (4 bytes a pixel and 3 MB;
  1600 x 1200 x 32: 7.7 MB in fast RAM, the picture in the Pi's own memory); else, or refused, the driver's default as
  before. The Display pane marks the HDMI's own size "sharpest", whole halves and thirds of it "sharp" (offered on the
  Pi, where any size is the driver's: 800 x 600 at 2x is crisp), any other "stretched".
- **Pixel-doubled text and pointer at 1600 x 1200:** the classic desktop's whole-picture scale (D66, `desktop-scale
  auto`: the largest whole scale leaving 640 x 400) made the screen 800 x 600 and the server doubled every pixel.
  Zenith scales itself (4.7): the session now sets the server's scale to 1x at its start (`DPY_SCALE`) and puts it back
  at its end, as zdesk puts back its mode; libzt's scale is **automatic** from the screen's width when the settings say
  `scale auto` or nothing: 1x up to 1440 pixels across, 1.5x up to 2048 (1600 x 1200 and 1920 x 1080), 2x above; the
  user's `scale 1|1.5|2` wins. Classic programs on the Zenith desktop are then drawn 1:1 (small on a big screen:
  `WF_DOUBLE`, a per-window doubling, stays a later item, 4.7).

The plain displayd is unchanged (both fixes are the Zenith build's and the session's). Verified on pretend hardware
only (28.5): a pretend card of 1600 x 1200 with `desktop-scale` auto, and the VideoCore driver on a pretend Pi at
1600 x 1200, 1920 x 1080 and 1280 x 720; the partner's machine is the real test.

### 28.2 The protocol (claimed and frozen first)

In docs/claims.md and docs/frozen-interfaces.md (D70 stage 12) before any code used them:

- **`CON_KEYMAP`, `SYS_console` op 17** (kernel/keymapproto.h): `KMAP_GET` (any process) answers the keymap and the
  key repeat in effect, `KMAP_SET` (root) takes a whole keymap (four layers of the 64 positional raw keys, Caps Lock's
  keys, a name) and/or the repeat (delay and rate in hundredths). One keymap for the machine, as AmigaOS's input
  preferences: the consoles and the desktop read the same keyboard.
- **`/etc/keymap`** (`keymap NAME`, `repeat-delay MS`, `repeat-rate N`; the comment in the kernel had said "/etc/keymap
  later") applied at every start by the new `/bin/keymap -b`, which init runs after `mount -a` when the file sets
  something; **`/usr/share/keymaps/NAME.keymap`**, a text format of the same tables (tools/mkkeymaps.py makes sv, us,
  gb, de; the Swedish one is checked against the kernel's built-in table at every run).
- **Zenith's settings grown** (`~/.config/zenith/settings`; not frozen until the package ships, as its other lines):
  `accent`, `wallpaper`, `font-ui`, `font-mono`, `shadows`, `start`; and **the session reads them again on `SIGHUP`**
  (zdesk's way: `screenprefs` sends zdesk `SIGHUP` for its theme), so `zenith-settings` changes the desktop live
  without a new message.

**Self-review (before any code used them):**

| # | Question | Answer |
|---|---|---|
| 1 | Can they grow? | `struct ukeymap` has a size (first 284) and flags: a later field (dead keys, more raw keys) goes at its end with a new flag; an older kernel refuses an unknown flag (-EINVAL), so a newer `keymap` sees it. The files are `setting value` lines: new words at the end. |
| 2 | Hostile callers? | `KMAP_SET` is root's only; the struct is checked for size, flags and ranges and copied whole into the kernel (no pointer kept); a byte of a layer is any Latin-1 byte, as the built-in tables' (0x80-0x9F is dropped at the key, D28 10). A broken keymap file is refused by `/bin/keymap` with the line, and the keymap stays. |
| 3 | Memory without an MMU? | One kernel copy (264 bytes of bss), the same table the built-in one is: no allocation. |
| 4 | Older and newer parts meeting? | An older kernel answers op 17 -EINVAL: `keymap` says "this kernel has no loadable keymap", the built-in one stays. An older init ignores `/etc/keymap` (the built-in keymap, as before). An older session would end on SIGHUP (its default action): `zenith-settings` and the session ship in the one package zenith, so they are always of one version. |
| 5 | One system? | The keymap's tables are the kernel's own layout and meaning (kernel/kbd.c); the settings file is the one the session already reads; SIGHUP is zdesk's existing way to say "your settings changed". |

### 28.1 Speed first: text for every Zenith program (displayd-zenith only)

**Measured first** (`ZT_PART=speed tools/zterm-test.sh`, with `UDIAG=-DZT_PROFILE` the server's profile; FS-UAE's
A1200, a 68EC020 at 14 MHz, cycle exact, 8 MB; **an emulator's figures**): 2,000 lines of 84 characters through `cat`
took 105.7 s in Go Mono 14 and 105.6 s in Topaz 8. Of the server's time, `O_RTEXT` was 36.5 M E-clock ticks (Go Mono) and
44.8 M (Topaz), the scroll's `O_COPY` 7.4 M and 4.9 M, the push 18.2 M and 11.1 M. A micro-benchmark on the same
machine (scratch, not kept) gave the costs that decide everything there: an unrolled long fill 4 cycles a pixel, a long
copy 11, a byte through a 16-entry table 24, a long read 15 a loop: **reading memory is what costs**.

- **A glyph's ready runs** (font.c `sp_get`, deep.c `dp_spans`, `dp_spanrun`): each Latin-1 glyph of a table font (and
  the 8 x 8 Topaz) is turned once into its rows' stretches of ink: "row, x + 64, length" and a byte a pixel (the
  coverage times 4: the offset of its colour among the run's 16 mixes). A run of text fills its box once (as before)
  and writes only the ink: no nibble unpacked, no empty pixel visited, a bitmap font's runs plain fills (68k asm: 14
  instructions a run, 2 a pixel); a smooth glyph's ink through the table (3 instructions a pixel). The rule that keeps
  it **the old way's to the pixel**: a pixel is written straight where no glyph drawn before it can have ink (right of
  the previous glyph's ink, left of its own advance); elsewhere it looks first, as the old `dp_cov` did everywhere (the
  background: the mix; else blended over the ink there). A glyph whose ink reaches past a whole neighbour, a code point
  past 255, a missing glyph, bold bitmap text: the old way for that run. Text without a background (labels over
  pictures) goes the same way, every pixel blended. The first try, a whole cell a glyph through the table (no fill),
  was *slower* (Go Mono 123 s): every pixel read a byte and a table long.
- **The glyphs looked up once a run** (their runs, ink columns and advance in the font's tables, no call a glyph):
  the lookups had become the largest part (10.8 M of Topaz's 21 M).
- `dp_mask` (the old way's bitmap fallback): four pixels of a mask nibble from a table of the two colours.
- **The scroll's copy** in the deep bitmap with the unrolled long copy (libz's memmove compares its end every long):
  7.4 M -> 5.1 M ticks.
- **zenith-term's showings count the server's time:** the cost of a showing was the terminal's own (a few ticks), so a
  slow server was asked to draw every 4 ticks and drew most of the time; while much output comes (over 512 bytes a
  pass) a round trip before a showing now waits for the last one, and the gap (a quarter of the time drawing, at most
  60 ticks) follows what the server really spent. A typed key's echo keeps the short gap.

| 2,000 lines through `cat` (emulator) | before | after |
|---|---|---|
| zenith-term, Go Mono 14 | 105.7 s | 74.1 s |
| zenith-term, Topaz 8 | 105.6 s | 68.5 s |
| a glyph's `O_RTEXT` time, Go Mono 14 | 262 ticks | about 135 |
| a glyph's `O_RTEXT` time, Topaz 8 | 322 ticks | about 78 |

What is left of the 74 s is the push (the card's copy of every changed pixel, ~19 M ticks) and the parser, pty and
cat (~20 s); a scroll moves the whole window on the card, and without a blitter of the card's in the server that is a
copy of every pixel. **displayd and displayd-nortg are byte for byte main's** (`cmp`): every change is in deep.c or under
`#ifdef ZENITH`, so the classic desktop is exactly as fast as before.

### 28.3 The session and the kit

- **Settings live:** zenith reads `~/.config/zenith/settings` again on `SIGHUP` and publishes the theme again; every
  program reads it at `DPYS_THEME`. libzt's `zt_prefs_read` is the one reader of the file (theme, scale, drag, accent,
  wallpaper, font-ui, font-mono, shadows, start), `zt_settings_lines` the one writer (the named lines replaced, the
  rest kept, written beside and renamed).
- **The accent:** the colour roles take it (accent-text black or white by its lightness), and the publisher recolours
  the theme's *parts* (never icons or wallpaper): a pixel within 64 a gun of the theme's own accent keeps its offset
  from it, moved to the new one, so hover and pressed shades follow.
- **Shadows off:** the frames' style without the shadow pictures. **Fonts:** font-ui and font-mono replace the theme's
  (sizes at 1x, 1-32 lines).
- **The wallpaper:** a colour, or a picture through the decoder programs (imgload) while the session runs on: fill
  (a first start reads the picture's size, then the decoder makes it exactly the size that covers the screen and gives
  its middle), fit, centre or tile; tiles of 64 rows uploaded as they come; the theme's wallpaper until the first rows.
- **The mouse file** (zdesk's rule: the user's, else the system's) applied at the start, given back at the end;
  **start lines** run after the desktop is up.
- **Found on the way:** a signal woke `zt_step`'s wait with -EINTR and the kit took it for the server's end: the
  session left on its first SIGHUP. `zt_step` now takes -EINTR as no event (every Zenith program had it).

### 28.4 zenith-settings (display/settings/settings.c, /bin/zenith-settings, docs/man/zenith-settings.txt)

One window: a sidebar (a search box, then the panes with their icons), the pane's heading, its rows at the right, a
status line. The rows are the program's own drawing in the theme's parts (segmented choices, spin values, sliders,
swatches, check boxes, fields, buttons; the theme cards drawn from each theme's colours), scrolled when the pane is
taller than the window (640 x 256: 616 x 172). Every change takes effect at once and is kept; "Undo this pane's
changes" puts back the Appearance and Mouse panes as they were when the window opened (D70 11.4 had planned AmigaOS's
Test/Use/Save/Cancel; the partner asked for modern: live changes, an undo, and the display's revert). One engine each:
screenprefs for the card's sizes (`-l`, `-y desktop-card`, root's `-s`), `/bin/keymap` for the keyboard, mouseprefs'
file through mousefile.c and cfgfile, the session's settings file through libzt. Typed letters search the panes'
names, words and rows: the matching rows of every pane together, each under its pane's name, usable there. Keys from
`~/.config/zenith-settings/keys` (`-K`). The launcher's Mouse and Screen entries became one "Settings".

screenprefs (found on the partner's PiStorm): a one-shot command (`-y desktop-scale 1`, `desktop-card`) read every font's
contents file and warned "80 font sizes past the list's 127 are not shown" on a machine with many fonts; only the form
and the window read the fonts now, and their list grows (every size of every font). Two `screenprefs -y` run through
sudo from terminal windows stayed blocked for ever after the session logged out (a call to a display server going
away is not taken back while it is being served): a command with -y now ends by SIGALRM's own action after 60 s. And screenprefs (and pidisplay) looked for a process called `displayd` to know the desktop runs: under Zenith's
`displayd-zenith` every desktop setting said "the desktop is not on the card"; both names count now (found by the
settings' Display test on the emulated Picasso II).

### 28.5 Tests

`tools/zsettings-test.sh` (FS-UAE, in check.sh's list; `tools/zsettings-check.py`):
- the A1200 with a pretend card of 800 x 600 x 32: the theme by its cards (Heritage, Undercity), the accent (blue: 400
  pixels of it before, its swatch; 3,281 after: buttons, rings, the frames), the wallpaper's colour (the desktop's
  pixels), each in the settings file and each read again by the session (SIGHUP) and the program's own theme; the
  keymap German through `/bin/keymap -s` (`/etc/keymap`, `CON_KEYMAP`'s answer) and the key where a Swedish keyboard
  has y typed z into the pane's field; the mouse's speed in `/etc/zdesk/mouse`; the search; a wallpaper picture
  filling the screen (the session's decoders); screenshots in three themes and at 640 x 256;
- the emulated Picasso II+: the Display pane's next size left unanswered (the size before back by itself after 15 s),
  then kept (root: `/etc/screen`'s desktop-card line);
- a pretend card of 1600 x 1200 with `desktop-scale` auto: the session's 1x and the kit's automatic 1.5x;
- the VideoCore driver on a pretend Pi (CARDTEST kernel; `dpytest -pi WxHxMB` grown by the picture memory's size) at
  1600 x 1200, 1920 x 1080 and 1280 x 720: the HDMI's own size taken by default, marked the sharpest.
tools/keycodes.py (the desktop tests' typed text) read kernel/kbd.c's tables and lost its Swedish one when they became
files: it reads `/usr/share/keymaps/NAME.keymap` now (the same codes, compared). Before merging: zsettings-test,
zterm-test, zview-test, zfiles-test, zt-test, zsession-test, zenith-test, show-test, screenprefs-test, dpy-test,
dpy-mmu-test, rtg-test, card-test, zdesk-test, ttf-test, dlogin-test, zine-guest-test, kbd-test and the host tests
(zup-host-test, zpkg-test, img-host-test, term-test, themes-host-test, deep-host-test ...) pass; zfiles-test's place of
a second window (411 as asked, or 408 when the server placed it before the session was up: timing) takes either.
`tools/deep-host-test.sh` grew `dp_spans` and `dp_spanrun` against a model (straight and looked-at pixels, clipping,
solid runs); the pixel models of zenith-test and zterm-test check the text end to end.

### 28.6 Sizes and memory (68k, measured)

- **displayd-zenith** 153,872 -> 161,060 bytes (+7.2 KB: the runs' making and drawing, the 8 x 8 as a table font, the
  nibble table, the output's own size). Memory: a font's runs as its glyphs are drawn (Go Mono 14's Latin-1: about 8
  KB; at most 48 KB a font), 2 KB for the 8 x 8's bitmap; 4 KB + 4 KB of scratch for making runs. **displayd and
  displayd-nortg byte for byte main's.**
- **zenith-settings** 90,668 bytes (new; its code at -Os, libzt, libdisplay, cfgfile, mousefile, imgload for a
  picture's kind). **keymap** 16,372 (new, base package `sysutils`). **zenith** 87,828 -> 99,176 (+11.3 KB: the
  wallpaper picture through imgload, the mouse file, SIGHUP, start lines, the scale); zenith-term +1.9 KB, zenith-files
  and zenith-view +1.5 KB (libzt's settings reader and writer, the accent). **init** +152, **screenprefs** +156,
  **dpytest** +88. **The kernel** 245,312 -> 245,476 bytes (the US table left for a file; the loaded table 264 bytes of
  bss), 284 bytes left on the RAM floppy.
- A wallpaper picture costs the session its tiles in the server (4 bytes a pixel of the screen: 1.9 MB at 800 x 600)
  while it is shown.

### 28.7 The review

An independent reviewer read the changes (the kernel's op, keymap, the server's runs against the old path, the asm, the
terminal's timing, libzt, the session, the settings program) and checked: the classic displayd's sections byte-identical
to main's, the asm's registers and counts, the keymap op's checks, the search's row moves. Its findings, all fixed:
- **a use-after-free:** a run looked up glyphs and kept pointers into the font's pool of runs; a new glyph later in the
  same run could move the pool, and zmalloc's free writes its links into the old block: garbage runs drawn unclipped.
  Offsets are kept during the lookup, pointers made after it;
- text without a background drew a glyph whose every pixel is full coverage ("solid") in the last opaque run's colour
  (the mix table copied, its entry 15 not set);
- a glyph's ink more than 127 pixels right of its pen wrapped in a signed byte (a crafted font): such a glyph is drawn
  the old way;
- the wallpaper's first rows were lost (the rows that came with the header in the same read, before the tile's buffer
  was made): the buffer is made in the header's callback;
- the Display pane never updated which size is in effect: after keeping one, the first could not be chosen again and
  a revert went to the wrong size;
- smaller: a picture path with spaces or over 100 bytes (refused now), indented `start` lines, font sizes the server
  cannot load at 2x (1-32 now), the theme's wallpaper not shown while a picture loads, a tiled picture drawn again for
  every tile, a key's echo waiting for the output's gap (the round trip only while over 512 bytes a pass come),
  "Asking the time servers" never drawn before sntp's wait, a static assert for the keymap table's layout.
Kept: the settings program waits for screenprefs, keymap and sntp (each short; sntp up to its 10 s); the session's
`reap` may collect a wallpaper decoder imgload then signals (its pid reused only after 32,000 starts).

### 28.8 What is left

- **Real hardware:** the PiStorm fixes (28.0) are for the partner's machine to confirm (pretend Pi and pretend card
  only here); nothing of this stage ran on a real 68030 or a real Zorro card. The text figures are an emulator's.
- **Speed:** a scroll still pushes the whole window (a card's own blitter, or a copy within the card's memory where
  reading it is cheap as on the Pi, would save that); the parser's share (~20 s of 74) is untouched.
- **At 1.5x and 2x** the window frames and their gadgets stay 1x (21.3: the frame's numbers are the theme's pixels)
  and the 16-pixel icons are 1x up to 1.5x: crisp but small on a 1600 x 1200 screen.
- **Not built:** time zones (Zenix keeps UTC), sound settings (none exist), editing the network's interfaces (shown,
  edited in /etc/network/interfaces), adding users (useradd), a picture chooser for the wallpaper (a path is typed),
  `WF_DOUBLE` for classic programs on a big screen (they are drawn 1:1 under Zenith now), the keymaps' dead keys,
  AmigaOS's gb and d keymaps checked against ours.
- **The partner's verdict** on the look (the screenshots) and on live changes with an undo instead of Test/Use/Save/
  Cancel.

Stage 12: 2026-12-14, verified (FS-UAE: zsettings-test's files, pixels and the kernel's answers; zterm-test, zenith-test
and the other desktop tests' pixel models; PC: deep-host-test's runs against a model); emulator timings labelled;
nothing on real hardware.

## 29. No flicker: damage only, one batch a change (2026-12-14, branch `d70-stage13`)

The partner, on the PiStorm at 1600 x 1200 x 32: "zenith-settings flickers: changing one item redraws the whole window
or many items". 8.5 had promised "a widget draws only itself into one DPY_DRAW batch per change ... never seen half
drawn". Measured first (`ZS_PART=flicker tools/zsettings-test.sh`; the server's new count of the pixels pushed onto the
card; the Mouse pane at 800 x 600, the window 680 x 460 = 312,800 pixels; FS-UAE's A1200 with a pretend card, but the
*amount* of work is the same on hardware), three causes:

1. **A change was several batches.** libdisplay's order queue is 2 KB and sent when full; displayd pushes what changed
   at the end of each pass of its loop, so a big change (a background fill, then rows of text) could be pushed half
   drawn: a frame of background between two batches is the flicker an eye sees.
2. **zenith-settings drew everything on every key, click and hover** (`dirty = 3`: the sidebar and the content), and the
   kit joined EV_EXPOSE's rectangles into one box.
3. **A pointer's new picture pushed the whole screen.** displayd-zenith's `set_palette` (called by `mouse_image`, at every
   change of the pointer's shape: a frame's edge, a busy pointer) ended in `fb_all()`: 480,000 pixels at 800 x 600, 1.9
   million (7.7 MB) at 1600 x 1200, on a hover.

**The fix (design, kept within 8.5; no new protocol for drawing):**
- **One change, one batch:** `dpy_batch(bytes)` lets a program's queue grow (malloc, doubling) up to DPY_DRAW's 64 KB
  before it is sent; libzt asks for 64 KB at `zt_open`, so every Zenith program's change reaches the server whole and is
  applied before its push. Classic programs keep 2 KB (nothing changes for them, nor for the stock A1200).
- **Damage as rectangles:** `struct zt_dmg` (libzt: up to 8 rectangles, two joined only when their box draws no more than
  both) and `zt_dmg_draw(win, dmg, fn)`: each rectangle drawn with the window's clips kept inside it
  (`dpy_clip_base`, libdisplay: a program's own `dpy_clip` calls are intersected with it, "none" means the base), so a
  part drawn again touches, and pushes, nothing else. The kit's windows keep their EV_EXPOSE damage this way;
  `zt_draw_part` draws a list's row or a grid's cell alone; a list's or a grid's choice and hover draw the two rows
  involved (the whole list only when it scrolled); a widget's damage includes the theme's largest part outset (focus
  rings).
- **zenith-settings draws what changed:** the state each row, each pane of the sidebar, the search box and the status
  line are drawn from is kept as a number (a hash: the row's place, label, text, value, focus, hover, the field's text
  and cursor, the clock's second) after each drawing; before the next, the parts whose number changed are damaged. A
  new pane, a scroll or a search draw the content whole (as they should).
- zenith-files: a click that selects one entry draws three cells (the old selection, the cursor, the new), as the keys
  already did; exposes in zenith-files and zenith-view are drawn through `zt_dmg` (clipped); the panel's expose is
  clipped to its rectangle. zenith-term already drew by cells.
- **displayd-zenith:** when a pointer's picture changes and the pens did not, only the pointer's place is pushed.

**Measured (emulator figures; pixels pushed onto the card for one action, the Mouse pane, the window 312,800 pixels):**

| action | before | after |
|---|---|---|
| the focus onto the first row (Right) | 312,800 (the window) | 56,080 (the pane's row, the setting's row) |
| the focus one row down | 312,800 | 32,000 |
| one choice changed (Buttons) | 792,800 (the window and the whole screen) | 16,144 |
| the pointer over a row (hover) | 768,600 (the screen and more) | 21,544 |
| the pointer over the next row | 739,952 | 40,656 |
| batches a change | 1-2 | 1 |

At 1600 x 1200 every "before" figure is about four times larger, which is what the partner saw. The test
(`zsettings-test.sh`'s part `flicker`, in its default run) fails when one change pushes a quarter of the window or more.

**Two more from the partner's PiStorm (release 2026121412):**
- **Esc closes zenith-settings** when there is nothing to cancel (a search, a field being edited, the display's revert
  come first), as zenith-view already did; zenith-files the same (an operation, the filter, the selection first). The
  key is the keys files' `cancel` (configurable).
- **`wasabi ui list/click` sees a Zenith frame's gadgets:** displayd-zenith draws the frames, so it answers a new
  `DPY_REMOTE` op `RM_GADGETS` with `WS_UI` lines (close, minimize, maximize, the title bar, the size corner, with the
  kinds an AmigaOS window's system gadgets have in Wasabi: `close`, `button`, `zoom`, `drag`, `size`), and wasabid adds
  them as G lines to every shown window, so `wasabi ui click close --window Settings` works for any Zenith window,
  also one without `WF_UI`. Tested by tools/host/wasabi-test.sh (the pretend desktop and the owner's real client).

**Claimed and frozen** (docs/claims.md, docs/frozen-interfaces.md "D70 29"): `DPY_STAT`'s a[1] bit 3 (17 counters: pixels
and rectangles pushed), `RM_GADGETS` 10, and the keys files' new names (`<S-F1>`..`<S-F10>`, `<M-Up>`.. Alt with the
arrows, `<C-S-Up>`.., `<S-Tab>`: the editor's, any program may use them). displayd (the base build) is byte for byte
main's (`cmp`).

**Sizes (68k, bytes):** displayd-zenith 163,632 -> 165,340 (+1,708: the counters, the pointer-only push, RM_GADGETS);
zenith-settings 92,948 -> 97,592 (+4,644: the state numbers, the damage); zenith-files +3,208, zenith-view +3,112,
zenith-term +2,672, zenith +2,756 (libzt's damage rectangles, part drawing, libdisplay's batch and base clip, the
keys' names). Memory: a Zenith program's order queue grows to at most 64 KB while a change is drawn (kept for the
next).

**What is left:** the kit's widgets are still drawn whole inside their damage (a long list's text is sent and clipped,
not skipped); zenith-files' multi-selection and scrolling draw its view whole; real hardware (the partner's PiStorm) is
the test of the eye.

## 30. Stage 13: the text editor `zenith-edit` (design first; 2026-12-14, branch `d70-stage13`)

11.5 planned "a plain text editor: UTF-8, undo/redo, find/replace, line numbers, the colours of D64's highlighting
... large files read in pieces". The partner's order of work (docs/decisions.md, 2026-12-14) puts it first, "with
syntax highlighting as plugins loaded on demand (one small file per language)", and asked for: fast and modern, the
three themes, scale 1/1.5/2, the user's fonts, open/save/save as, new, tabs of several files, unlimited undo/redo,
the desktop clipboard, incremental find and replace, go to line, line numbers, the current line marked, word wrap, tab
width and spaces, UTF-8 with Latin-1, several MB opened quickly with only the visible lines laid out, mouse selection
with double and triple clicks, Shift with the arrows, configurable keys, recent files, drops from Files, opening from
Files by a double click, the window's size and files remembered; then (the partner, 2026-12-14) **Build and Run**:
`make` (a Makefile in the file's folder or a parent up to $HOME), else `tcc` for a lone .c, `lua`, `sh`; the output in
a pane; `FILE:LINE:` lines a list of errors to jump to; Run in the pane or in a terminal window. Where this bends
11.5: D64's highlighting is the terminal `edit`'s compiled-in tables; the partner asked for loadable rule files, so
zenith-edit has its own small rule format (30.3) and `edit` is unchanged.

### 30.1 Parts (display/edit/, one program `/bin/zenith-edit`, the package zenith)

| file | what |
|---|---|
| `buf.c` | the text: a **gap buffer** (the file read whole into one block, the gap where the typing is) with a **line table that is a gap array too** (line starts before its gap absolute, after it counted from the text's end, so typing moves nothing and the table's gap moves with the cursor's line); undo and redo as a log of inserts and deletes (unlimited, in memory; typed letters joined into one step) |
| `syn.c` | the syntax rules: one file a language read when a file of it opens; a line coloured from the state at its start (inside a comment or a string of several lines), states kept every 32 lines |
| `edit.c` | the window: tabs, the view (only the rows on screen laid out; wrapped rows only for the lines shown), the bars (find and replace, go to line), the output pane, keys, mouse, menus, the clipboard, drops, the session file, Build and Run |
| `display/zt/choose.c` | **the kit's file chooser** (8.2's "dialog ... file chooser"; none existed): a kit window with the folder's list, a name field, Cancel and Open/Save; any Zenith program may use it (`zt_choose`) |

### 30.2 Drawing (29's rules)

Each row on screen has a number made from what it shows (the text's bytes, the selection's part, the cursor, the
current line, the matches, the colours' state); after a change only rows whose number changed are drawn, all in one
batch. Scrolling by a few rows copies what stays (`O_COPY`) and draws the new rows. The cursor blinks by drawing its
own row (a 1-2 pixel bar, at most every half second, not while typing; since 2026-12-24 for ten seconds after the
last key or click, then it stays on and the program sleeps: the loop woke four times a second for ever before). Text is drawn in runs of one colour (`O_RTEXT`
on the row's background: the server's fast path).

### 30.3 Syntax files (`/usr/share/zenith-edit/syntax/`)

`index` holds one line a language: its name, then what picks it: `.EXT` endings, `NAME` whole file names (`Makefile`),
`/PATH` prefixes of the full path (`/etc/screen`, `/etc/dlogin.d/`), `#!WORD` the first line's interpreter. Only
the language's own file `NAME` is read, when a file of it is opened (one read, a few hundred bytes). The rules, one
`setting value` line each (`#` comments):

```
title WORDS              # its name in the status line ("68k assembler")
keywords WORD...         # (several lines add up) styles: keyword, type, special for the three lists
types WORD...
specials WORD...
line-comment TOKEN       # to the end of the line
span STYLE OPEN CLOSE [ESCAPE]     # within a line (strings: span string " " \)
region STYLE OPEN CLOSE [ESCAPE]   # over lines (block comments, here-strings, fenced code); at most 4
line-start STYLE PREFIX  # a line beginning with PREFIX in column 1 (diff's + and -, Markdown's #)
preproc TOKEN            # a line whose first non-space is TOKEN (C's #)
numbers yes|asm          # asm: $hex, %binary, #immediates too
first-word STYLE         # the line's first word (configuration files: the setting's name)
label STYLE              # a word in column 1 (assembler labels, Makefile targets: before a ':')
word-chars CHARS         # more characters of a word than letters, digits and _
ignore-case yes
```

Styles are the theme's `syntax-keyword`, `-type`, `-comment`, `-string`, `-number`, `-preproc`, `-special`, `-add`,
`-delete` (tools/mkthemes.py, each theme its own, the field colour behind them), `editor-line` (the current line) and
`editor-gutter` (the numbers). Shipped: c (C and C++, headers), sh, asm (68k: zas and vasm/Devpac forms), markdown,
make, python, lua, diff, zenix (the system's `setting value` files: /etc/screen, Zenith's settings, dlogin.d, svctab,
keys files). A language file a user adds goes into `~/.config/zenith-edit/syntax/` with its own
`index` line (read first).

### 30.4 Files and formats (not frozen until the package ships, as Zenith's other settings)

- `~/.config/zenith-edit/settings`: `tab-width 1-16`, `spaces yes|no`, `wrap yes|no`, `line-numbers yes|no`,
  `current-line yes|no`. The font is the theme's mono font (zenith-settings' `font-mono`: one setting for the terminal
  and the editor).
- `~/.config/zenith-edit/session`: `window W H`, `file PATH LINE` (the tabs open when it last closed), `current N`.
- `~/.config/zenith-edit/recent`: the last 12 files, newest first.
- `~/.config/zenith-edit/keys`: the keys file (display/keys.h), `zenith-edit -K` the defaults.
- Text: UTF-8; a file that is not valid UTF-8 is read as Latin-1 and written back as Latin-1 (a character it cannot
  hold refuses the save with a reason); CR LF kept as it was; a missing last newline kept missing; a NUL byte refuses
  the file (not text). Saving writes NAME beside it and renames (the old file stays whole if the disk fills), the
  mode kept.

### 30.5 Build and Run

F7 Build: in the file's folder, `make` when a Makefile is there or in a parent up to $HOME (run in that folder),
else by the file's language: C `tcc -o NAME FILE`, shell `sh -n FILE` (a syntax check), 68k assembler `zas FILE`; Lua
is run, not built. The output (both streams, through a pipe, read
while the window answers) fills the pane at the bottom; lines `FILE:LINE:` (and `FILE:LINE:COL:`) become errors, F8
and Shift-F8 the next and previous, a click on one opens its file at the line. F5 Run: the program (C: build first if
the file is newer than the program; `make run` for a Makefile; `lua FILE`; `sh FILE`) in the pane, stdin empty, Esc
or F5 again stops it; Shift-F5 runs it in a zenith-term window (`zenith-term -e`), for programs that read keys. A
build or a run is one process group, ended (SIGTERM, then SIGKILL after 2 s) when stopped or when the editor closes.

### 30.6 Sizes and tests

Budget (13: 70 KB) for the program alone, the kit and libz as in every Zenith program on top; measured at the end.
`tools/zedit-test.sh` (FS-UAE, the same rig as zsettings-test): open, type, undo and redo, find and replace, save
(the file on the disk compared), a syntax-coloured screenshot per theme (C, with known pixels of the keyword, comment
and string colours checked), a 2 MB file's open time and a scroll's pushed pixels, Build with an error, F8 to its
line, the fix typed, Build again, Run's output in the pane, the frame's close gadget through RM_GADGETS.

### 30.7 As built (2026-12-15, branch `d70-stage13`)

Built as 30.1-30.6 say, with what the partner asked for while it was built (modern in look and behaviour, small and
instant; Build and Run):
- **The window:** tabs at the top with a toolbar at their right (New, Open, Save, Find, Replace, Build, Run as the
  theme's icons; a tooltip under the one the pointer rests on, drawn inside the window and taken away by damage);
  the find, replace and go-to-line bars under the text (not windows), the found text marked everywhere on the screen,
  the selection as what to find (selected in the field: typing replaces it); the output pane; the status line (line,
  column, the language's title, UTF-8/Latin-1, CR LF, tabs or spaces and their width, wrap). A right click in the text
  opens a small menu (Undo, Cut, Copy, Paste, Select all, Find) drawn in the window (`WF_RMB`). The menus are in the
  panel (File with Recent, Edit, View with check marks, Build).
- **Keys** (all in `~/.config/zenith-edit/keys`): the usual Ctrl-S/O/N/W/Q/Z/Y/X/C/V/A/F/H/R/G and Ctrl-Tab; an
  Amiga keyboard has no Home, End or Page keys, so Alt with the arrows does those. Two key names were missing for that
  and are added to every keys file's names (29: `<C-Tab>`, `<C-h>` as its own key; `<M-...>`, `<C-S-...>`, `<S-F1>`..).
- **Inline errors:** a build's `FILE:LINE:` lines are marked in the gutter of their lines with the message after the
  line's end; F8/Shift-F8 and a click in the pane go to them.
- **Drawing (29):** every row's state is a number; a key, a blink or a hover draws only its rows. A cursor move:
  30,816 pixels pushed (two rows and the status line; the window 252,000). The blink is kept out of every other row's
  number (in it, every row was drawn at every blink: found by the test's count).
- **Load speed** (FS-UAE's 68020 at 14 MHz, an emulator's figures): a 2 MB text of 28,341 lines took 21.0 s first,
  then 9.3 s (one pass finding the lines and what needs decoding, instead of a decoding pass and two counting passes),
  then 6.3 s (four bytes at a time in C: the scan 5.5 s -> 2.5 s), then 5.4 s (that loop in 68k: 1.7 s); the rest
  is the disk's read (3.6 s). A small file opens in about 0.5-0.7 s, almost all of it the first read from the disk.
- **Start:** 3.4 s from start to the window drawn (an emulator's 14 MHz 68020), of which the kit's theme and fonts
  are about 2.5 s, as for every Zenith program.

| Measured (emulator) | |
|---|---|
| zenith-edit file | 111,892 bytes (the editor's own code 48 KB: window 41.0 KB, buffer 2.7 KB, syntax 4.6 KB; the kit's file chooser 2.4 KB; the rest libzt, libdisplay, libz) |
| syntax files | 9 languages and the index, about 5 KB together; one read when a file of it opens |
| memory | the file's size + 4 KB, its line table (4 bytes a line), the undo log; 18 KB of bss |
| 2 MB file, 28,341 lines | 6.3 s with the C scan (read 3.7 s, lines 2.5 s); 5.4 s with the 68k loop (read 3.6 s, lines 1.7 s: eight instructions for four bytes) |

Not built (said, with the reason): a side panel of the folder's files (the Open window and the tabs cover it; a
second list costs a few KB in every start), a font setting of its own (the theme's
mono font, zenith-settings' `font-mono`), Shift with the Alt keys (no such key names), smooth (animated) scrolling
(no animations for their own sake: rows are copied by the server instead). Tested: tools/zedit-test.sh (15 checks),
tools/edit-host-test.sh (the text against a model, every language's lines).

## 31. Zenith on the PiStorm's RTG, measured (2026-12-22, branch `rtg-a1200-check`)

The partner's order (2026-12-22): "Zenith on RTG awesome first". Zenith 0.2.148 on the partner's PiStorm A1200
(Emu68, the VideoCore at 1600 x 1200 x 32, Daylight) driven through wasabid: each action's time is from the input
sent to the first and the last change of a checksum of the affected rectangle, polled about every 10 ms from a second
connection (so 20-30 ms of each figure is the injection and the polling). **Emu68's figures, not a 68k's.**

| action (several runs) | time |
|---|---|
| the Zenith menu opens / its sub-menu on hover | 60-80 ms / 30 ms |
| Settings: the window / drawn whole; closed | 250 / 300 ms; 70 ms |
| a terminal: the window / drawn | 170 / 217 ms |
| Files on /bin (230 entries): the window / drawn | 114 / about 175 ms |
| Editor, Calculator, System Monitor, Calendar, Help, Pictures, Web: drawn | 0.50, 0.20, 0.27, 0.26, 0.38, 0.21, 0.71 s |
| a typed key's echo in zenith-term | 50 ms, steady |
| dragging a window (whole window): 50 moves at 50 Hz | 50 screen changes, the last with the last move |
| minimise / restore from the panel / maximise | 30-110 / 63-90 / 110 ms (settled about 250 ms) |
| the focus to another window (a click) | 70-90 ms |
| Files: a cursor move, a page, first/last; 40 held-key steps | under 15 ms each; every step drawn |
| a theme switch Daylight -> Heritage -> Daylight, three programs open | 0.35-0.5 s |
| web pages, the fetch included: example.com, text.npr.org, lite.cnn.com, news.ycombinator.com, Wikipedia's Amiga article | 1.2, 2.5, 2.6, 5.2, 16 s |
| scrolling a web page by a key | about 26 ms |

Nothing everyday took over 100 ms. What looked wrong or failed, each fixed here (fix when found):

1. **zenith-edit left most of its window undrawn** for a file with a long line (a one-line HTML file of 2,948 bytes: no
   rows below it, no gutter, no status line). A run of text was sent whole; libdisplay cut it into orders of 200 bytes,
   each placed after the last, and the pieces past x 4095 are outside the server's range (win.c `s16ok`), so the
   server refused that order **and every order after it in the batch**. Now libdisplay sends no piece of a text past
   4095 and steps over pieces left of -2048 (only their widths counted, in short steps), and the editor sends only
   what the window shows of a run (and skips what is left of it when scrolled sideways). zedit-test opens a 2,977-byte
   line and checks the window's pixels at the line's start and its end.
2. **A menu opened by a click took no keys:** Esc and the arrows went to the window under it. A menu left open by
   letting go on its title now takes the menu keys as one opened by the keyboard (panel.c; zsession-test: Esc closes it).
3. **Every program started from the menus kept a `sh -c` parent** for its whole life: Zenix has no exec, so the
   shell waited (62 KB a program; with Zenix's 32 processes it also took a slot each). The session starts a command
   of plain words (no character a shell would act on) directly, found through $PATH; anything else still goes through
   sh (zsession-test: zenith-term's parent is zenith).
4. **Windows crept left at every theme switch** (the terminal: 39, 36, 23, 20, 15): a program that resizes with the
   theme (the terminal's cells) had its frame re-aligned so its inside starts on 8 pixels, and the frames' widths
   differ between themes. A new size alone now keeps the place, and a deep screen (no planes) does no 8-pixel
   alignment at all, which also put a maximised window 7 pixels in from both edges (displayd win.c; zsession-test:
   the terminal's x the same after Heritage and back).
5. **A maximised terminal stopped at 128 columns** (1158 of 1600 pixels): the grids were a fixed 128 wide. They are
   as wide as the screen holds in the start's font now (at most 252: kernel/term.c keeps a column in a byte), so a
   640-pixel screen's terminal takes less memory than before and a 1600-pixel one about 40 % more for its grids.
6. **zenith-web left its finished tlspipes as zombies** (four after a few pages): they were collected only while
   fetches ran. With Zenix's 32 processes the desktop could then start nothing ("resource temporarily unavailable"
   from ps, wc, xargs). The main loop now collects them once a second and closes idle connections past their 60 s.
7. **Hacker News's rank sat a line above its title:** NetSurf gave the empty lines around a block inside an `<a>` (the
   vote arrow) a line's height; CSS 2.1 9.4.2 makes them zero height (patch 0042, browser-host-test's hnrow.html).
8. **Ctrl-A in the address field** went to the start of the line: in every kit field it now chooses the whole text,
   drawn as chosen, which typing, Backspace or Del replaces (Shift-Left still goes to the start). Ctrl-L in zenith-web
   and zenith-web-remote chooses the whole address too, as Firefox's.

Verified on the A1200 with test programs from /tmp (the editor, the terminal, the browser): 1, 5 (a maximised window
1600 pixels wide), 6 (no tlspipe left a few seconds after the pool's time), 7. The others with the FS-UAE tests named.

**Left, with causes:**
- **SVG pictures are drawn torn** (Wikipedia's logo, word mark and tagline: fragments of the letters). Not the number
  parsing (sscanf's `%f` on Zenix reads the compact path syntax as glibc does, checked); zplot.c fills each sub-path on
  its own (no non-zero rule across them: a letter's hole is filled) without smoothing, and the fragments say path data
  is lost between libsvgtiny and the plotter: the next browser round compares the plotter's path orders with the file.
- **A space after a link is lost** in Hacker News's titles ("Starship Caught(space.com)").
- zenith-settings' own text fields (its rows) have no Ctrl-A choice (they are the program's own drawing, not the kit's).
- ~~Zenix's 32 processes are few for a desktop~~ (fixed 2026-12-23, branch kernel-procs: 64 process slots with fast
  RAM, 32 without, zenixboot `PROCS=n`; architecture.md 6).
- A terminal that gets a smaller font later shows no more columns than its grids (as wide as the start's font allowed).
- ~~**Keys typed right after Amiga+Space can miss the menu while the session is busy:**~~ (fixed 2026-12-23, branch
  kernel-procs: the session's menu key carries `DPYK_HOLD`; the server holds the keys after it until the session's
  next `DPY_WM_GRAB`, at most three seconds; zsession-test types Amiga+Space, Up and Return in one burst). As it was: the keyboard menu took its keys
  (a grab) only once the session has handled Amiga+Space; keys that reach the server before go to the window. Seen in
  zsession-test on the emulated 14 MHz 68020 just after two theme switches with a terminal open (the menu's Up and
  Return went to the terminal); the server would have to hold keys after a grab-starting key until the manager answers.
- ~~**The Zenith menu closed when the focused window went away**~~ (fixed 2026-12-28): the program's menus change then, which
  closes an open one of them; it closed Zenith's own too, and the next keys went to another window. Zenith's own stays open now.

## As a slower processor (2027-01-02)

What Zenith's windows, menus and terminal take on a PiStorm set to a 68060 of 50 MHz, and the work that came of it (a window sent to the
card once, with its contents; the panel drawn only where it changed), is in docs/d136-bench.md section 9.
