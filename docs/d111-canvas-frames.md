# D111: canvas frames from the program's memory, and the blitter on chip screens (design note, not built)

Status: *built* (D113, render round 10, 2026-12-19; section 4 says how, docs/d94-render.md section 21 the figures);
approved by the partner (D111's note, D113's go). First *proposed* in render round 9 (docs/d94-render.md section 20). Hardware use is
pre-approved by the partner (docs/decisions.md, 2026-12-18: programs use the machine's hardware, safely), done through the
kernel and the display server as below. A build needs the partner's go for the protocol change (section 2.4).

## 1. In plain words

A page's canvas animation (the partner's cracktro, a game) draws each frame into a 320 x 256 picture in the browser's
memory. Today that picture is copied to the display server as an image (a new image every frame), and the server
stretches it into its box on the screen. Round 8 and 9 measured where a frame's time goes in FS-UAE on the 68020: four
fifths in the page's own JavaScript, the rest in the browser's upload and the server's stretch. This note proposes the
two things that can still be won on the display side:

1. **On a graphics card (the deep screen):** the server reads the frame straight out of the browser's memory and
   stretches it onto the screen in one pass, as the video player's frames already go (`DPY_PIXELS`, D78). No copy, no
   image in the server, no upload.
2. **On the chipset (a planar screen in chip RAM):** the blitter does what it is good at, through the kernel's checked
   blit records (`CON_BLIT`, D69): fills, copies, and the last passes of turning a chunky frame into planes.

Neither touches the four fifths spent in QuickJS; for that only faster scripts help (QuickJS's typed-array paths) or a
page written for the machine.

## 2. Canvas frames by `DPY_PIXELS` (the deep screen)

### 2.1 Today's path (read from the code, measured in D109 and D111)

`qjs_canvas.c`'s putImageData writes the canvas's bitmap (NetSurf's `BITMAP_LAYOUT_A8R8G8B8`, premultiplied, the
browser's heap). At redraw, zplot.c's bitmap plot sends the bitmap as an `IMG_ARGB` image (`dpy_image`: the program's
copy of 320 x 256 x 4 = 320 KB through the server's request buffer into an image block the server allocates), then one
`O_NINE` order without corners that stretches it onto its 545 x 436 box (D109: the program no longer scales it).
D109 measured per frame (FS-UAE, 68020, fast mode: an emulator's figures): the upload 1.0 s, the server's stretch 2.3 s.
D111 gave the stretch a path for opaque rows (no blend per pixel, a repeated row copied): section 20 of d94-render.md
has the new figure.

### 2.2 The request

`DPY_PIXELS` (52) exists for the video player: `struct dpypixels` with `PIXF_PAL8`, an integer `scale` 1-4, the
client's memory read in place (`sys_peer` checks), drawn into the visible parts and the kept copy, the window's clip
not used. For a canvas it grows, at its end only (docs/frozen-interfaces.md: structs grow, never change):

```
struct dpypixels {           /* the existing 28 bytes, unchanged */
    ...
    unsigned short pad[3];
    /* D111 (size >= DPYPIXELS_D111, 40): */
    unsigned short dw, dh;   /* the drawn size (0, 0: w * scale x h * scale as before); any size up to 4096 */
    short cx, cy;            /* the clip in the window's inside: only cx..cx+cw, cy..cy+ch is drawn */
    unsigned short cw, ch;   /*   (cw 0: no clip, as before) */
};
#define PIXF_ARGB32 2        /* four bytes a pixel, premultiplied 0xAARRGGBB (NetSurf's bitmap as it is) */
#define DPYPIXELS_D111 40
```

- The server checks `size` (an older client's 28 bytes: as now), the format, `bpr >= 4 * w`, `bpr * h` inside the
  caller's memory (`sys_peer`, as for PAL8), `dw`/`dh` at most 4096, and the clip inside the window.
- The drawing is deep.c's `stretch()` reading the client's rows (no image block): with D111's opaque-row path an
  opaque canvas costs one read and one write a pixel, a repeated row one row copy; a row with transparency is blended
  as an `O_NINE` is today. So no new drawing code: `dp_nine2`'s middle part with the client's map as its source.
- **The order of drawing.** `DPY_PIXELS` is a request, not an order of the window's order stream (`O_*`), so it is
  drawn when it arrives, not in its place between the orders. zplot.c must therefore send it between two batches:
  flush the orders so far, send `DPY_PIXELS`, go on. NetSurf's knockout plotter (zplot.c sets `option_knockout`)
  defers plots to draw them in its own order; a canvas is a bitmap plot that knockout already treats as opaque, so
  the flush comes at the knockout's own flush of that bitmap. A canvas under a fixed header: the header is drawn
  after it in the same redraw, so it stays on top; the clip (`cx..ch`) is the plot's clip.
- **The kept copy.** The server keeps every window's picture (for moves and exposes); `DPY_PIXELS` already draws into
  it. Nothing else changes for moves.
- **Capability.** `DPYCAP_PIXELS` says the request exists; a new `DPYCAP_PIXELS32` (128) says the 40-byte form and
  `PIXF_ARGB32` are understood. zplot.c uses it only on a server that says so; otherwise today's path.
- **Claims.** `PIXF_ARGB32`, `DPYPIXELS_D111`, `DPYCAP_PIXELS32` go into docs/claims.md and the struct's new end into
  docs/frozen-interfaces.md in the commit that builds it.

### 2.3 What it should win, and what it costs

- Per frame: the upload (D109: 1.0 s of a ~14 s frame on the emulated 68020) and the server's 320 KB image block (the
  pictures the server holds fell 928 -> 320 KB in D109; a canvas would add nothing).
- The server's stretch stays; its cost is the opaque path's (section 20 of d94-render.md).
- Size: the server's request handler grows by a few hundred bytes (the checks, the clip); zplot.c by the flush and
  the request (about 0.5 KB); libdisplay's `dpy_pixels()` takes the longer struct (it already passes `size`).
- Risk: the server reads the browser's memory while the browser runs on; a frame half written by a script may show
  torn. Today's copy has the same race (it copies at plot time); a script draws between redraws, not during one, so
  in practice the frame is whole.

### 2.4 Tests (when built)

- tools/deep-host-test.sh: `stretch()` from a client map at random sizes, opaque and not, against the model (the D111
  opaque path is already covered).
- tools/zenith-test.sh: `DPY_PIXELS` with `PIXF_ARGB32`, a drawn size and a clip: every pixel against ztmodel.py; an
  older 28-byte struct still drawn as before; bad sizes, clips outside the window and memory not the caller's refused.
- tools/browser-test.sh: the canvas pages (`ZWEB_ONLY=js`) drawn the same; ZWEB_ANIMLOG's upload column 0.

## 3. The blitter on chip screens

### 3.1 Where it applies

Zenith's deep screen lives on a graphics card; the blitter cannot reach a card's memory. The blitter helps where the
screen is planar in chip RAM: the base display server (displayd), the consoles, and Zenith on the chipset when that
is built (d70-zenith.md 24.8b, approved for later on 2026-12-14). The base server already blits through the kernel
(`CON_BLIT`, D69: each blit a 40-byte record the kernel checks against the server's own chip RAM before it starts it;
up to 32 a call): window moves, scrolls and fills are blits today.

### 3.2 What a browser frame would use

On a planar screen a canvas frame is chunky (a byte or four a pixel) and the screen is 4 to 8 planes. The work is
chunky-to-planar (c2p). Two ways, both through the existing record (no new kernel interface):

- **CPU c2p into the server's chip bitmap** (the usual choice on a 68020 or better: the CPU's register shuffles beat
  the blitter's passes there; knowledge base demoscene/copper-and-blitter-techniques.md, *proposed* there too).
- **CPU first pass, blitter last passes** (Luminagia's way: the CPU writes half the data, the blitter's `$CA`
  merge passes do the rest while the CPU computes the next frame). Each pass is one record over the whole frame with
  shifts and masks; the kernel's check costs a few dozen instructions a record, nothing per pixel. On the stock
  A1200 the overlap is the gain: the blitter works while the 68EC020 runs the page's script.

Fills and copies inside the page (a page's background, a scroll of the page by a blit instead of a redraw) are the
other uses; the base server already has them as records.

### 3.3 Safety

Nothing new: only the display server sends records, the kernel checks every byte each record reaches against the
server's own chip RAM, a blit that does not end in 500 ms is reported and refused (D69 4). The browser never touches
the chips: it sends pixels; the server decides how to draw them.

### 3.4 Order

Section 2 first (the deep screen is where the browser runs today, and it is the larger measured cost after the
scripts); section 3 with Zenith on the chipset, as part of that stage, measured on the stock A1200.

## 4. As built (D113, 2026-12-19)

**The request** (display/proto.h, as section 2.2 with two decisions): `struct dpypixels` grew to `DPYPIXELS_D111`
(40 bytes); the server reads the first 28 bytes, and the rest only when `size` says 40 or more (an older client's
fields are zeros). `PIXF_ARGB32` 2 takes `dw`, `dh` (0, 0: the picture's own size; each at most 4096) and the clip
(`cw` 0: none; `cx`, `cy` never negative); its data and rows 4-aligned, `scale` 1, `pal` 0. `PIXF_PAL8` keeps its
meaning and refuses the new fields unless they are 0 (room for later). `DPYCAP_PIXELS32` 128. libzt's `dpy_pixels`
sends the 40-byte form with zeros (`sizeof`); no new export: zenith-web builds the request itself and calls
`dpy_call`, which libzt already exports.

**The deep screen** (displayd-zenith, `win_pixels32` in win.c, `bm_argb` in draw.c): the visible parts and the kept
copy through `each()` inside the client's clip and the window's own (`O_CLIP`'s: the kit's bar over the page stays
on top; a first build replaced the window's clip and drew the cracktro's frames over the bar), each drawn by `dp_nine2` without corners
reading the client's rows in place (deep.c's `stretch`: an opaque row written, a repeated row copied, a row with alpha
blended). A picture not stretched across, a program's window in ZINE for one, is read once, four pixels at a time, instead of once to
see that it is opaque and once to write it (`row1`, 660 bytes): 2.4 times as fast side by side in FS-UAE on the 68020 (855 -> 357 ticks for ten of
640 x 256). A picture kept by D78 12.5 under it is forgotten (`pix_damage`). The sizes: docs/d94-render.md section 21.

**The browser** (zplot.c `p_bitmap`): a bitmap NetSurf has changed twice or more (`modified`: a canvas, an animated
picture) and drawn without repeats goes by `DPY_PIXELS` when the server says `DPYCAP_PIXELS32`: the orders before it
are flushed (`dpy_flush`, as section 2.2 says: the request is drawn when it arrives), the plotter's clip goes with it.
Nothing is uploaded and nothing kept in the server for it. A refused request is said once (-v) and that picture and
the later ones go the old way. `ZWEB_NOPIXELS=1` keeps the old way, for comparison. A picture drawn once (a photo, an
icon) is uploaded as before: kept in the server it costs nothing at the next redraw.

**The chip screen** (section 3, built as a first step): `DPY_PIXELS` is answered on a planar screen in chip RAM by
both servers (the base displayd, and displayd-zenith without a card, which then says `DPYCAP_PIXELS |
DPYCAP_PIXELS32`). `win_pixels_planar` (win.c): each pixel's nearest pen (an 8-bit picture's 256 colours looked up
once a call; a 32-bit picture through a 4,096-entry table by 12-bit colour, made again when the pens change; alpha
is not blended on a chip screen), the planes written by the CPU (16 pixels a word, a row from the same source row as
the one above copied) into a chip bitmap of the drawn size kept by the server between frames (at most 160 KB:
545 x 436 at 4 planes is 119 KB; freed when its window closes or the size changes), and the blitter copies it into the window's visible parts and its kept copy (`bm_copy`'s planar path;
with full memory protection every blit a record the kernel checks, `CON_BLIT`, D69). The server waits for the last
frame's blits before it writes the bitmap again (`blit_idle`). Nothing new in the kernel; the program only sends
pixels. The blitter's merge passes of c2p (section 3.2's second way) were built in D114 (below).

**The blitter's merge passes (D114, 2026-12-20)**: on a 4-plane chip screen the CPU no longer writes the planes bit
by bit. It packs each 4 pens into a word by a 4 x 16 table (nibble k: those pixels' bits of plane k), the 4 words of
each 16 pixels in the bitmap's 4 plane lines (line s: pixels 4s..4s+3), and the blitter makes the planes in two
passes of two blits each over the whole frame (`blit_c2p4`, draw.c): bytes swapped between lines s and s + 2 (a
right shift of 8; the left one as a descending blit), then nibbles between lines s and s + 1 (shift 4), each
`D = A C + ~A B` with A a constant mask from BLTADAT; the first pass into a second chip bitmap of the frame's size
(`pxy`, kept with `pxp`), the second back into the frame's bitmap. Eight blits a frame, queued as records with full
memory protection (`CON_BLIT`, nothing new in the kernel); the server goes on while the blitter works, the next
frame's writes wait in `blit_idle`. Other depths, a line wider than 64 words, or no chip RAM for the middle step:
the CPU's bit loop as before. Measured in FS-UAE (68020, 8 MB fast, the chipset's 640 x 256 screen in 16 pens;
ztgallery `pixtime`, an emulator's figures, the real A1200 still to measure): a 320 x 256 32-bit frame 2.20 -> 0.87 s,
stretched to 400 x 300 2.75 -> 1.10 s (-60 %); ztgallery `pixplanar` reads every pixel back: 0 wrong.

**Tests**: tools/player-test.sh (FS-UAE): ztgallery `pix32check` (the 32-bit form stretched 64 x 48 -> 150 x 101,
again inside a clip, with rows half see-through: every card pixel against the nearest-pixel model and deep.c's blend;
six bad requests refused) and, after the session, `pixplanar` on the chipset's screen (an 8-bit picture of the pens'
colours doubled, a 32-bit one stretched and clipped: every pixel read back through `RM_PIXELS`); the existing
`pixcheck` keeps the 28-byte form's behaviour. The canvas pages of tools/browser-test.sh (`ZWEB_ONLY=js`) draw through
the new path. The figures: docs/d94-render.md section 21.

