# D111: canvas frames from the program's memory, and the blitter on chip screens (design note, not built)

Status: *proposed* (2026-12-19, render round 9, docs/d94-render.md section 20). Nothing here is built. Hardware use is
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
