# The display server's pixel paths: measured and made faster (dpy-speed, 2026-12-20)

What a pixel costs in the display server on a 68020, where the time went, and what was changed. Every number here
is **an emulator's figure** (FS-UAE's cycle-exact A1200, a 68EC020 at 14 MHz with 8 MB of Zorro II fast RAM, or 4 MB
beside the Picasso II+), never a hardware claim. The pictures are unchanged: zenith-test compares every pixel of the
32-bit and 16-bit cards with its model, deep-host-test and rtg-host-test every changed loop with theirs.

## How it is measured

`tools/dpyspeed-test.sh` (in `tools/check.sh`, one boot a part): `zenproof`'s `pbench 10` draws each operation ten
times, each in its own batch (so each also pushes its pixels to the card), and says pixels a second; `bench 10` times
lines of text. Parts: `32` and `16` (displayd-zenith on a pretend card of 800 x 600 in fast RAM, A8R8G8B8 and
R5G6B5), `card` (the emulated Picasso II+ at 800 x 600 x 16, R5G6B5PC, Zenix's own driver), `planar` (the base
displayd on the chipset's screen, the blitter). `DPY_PROF=1` builds displayd-zenith with `UDIAG=-DZT_PROFILE`, whose
profile (E-clock ticks: drawing, the push, each order kind) is printed at each step.

## Where the time went (the profile, before)

- **The 16-bit push** converted each pixel with a search for a run of one colour and a branch a pixel: about 9 E-clock
  ticks (12.7 us, ~180 cycles) a pixel of a picture, 1.7 ticks a pixel of a fill. A 32-bit card's push is a copy
  (0.7 ticks a pixel).
- **See-through fills** (`O_RFILL` with alpha): two multiplies a pixel (`muls.l` and `mulu.w`, ~157 cycles a pixel).
- **See-through pictures** (`O_RIMAGE` with alpha < 255): five multiplies a pixel (fade, then over), ~19 ticks a pixel.
- **Smooth text over a picture**: the ink's premultiplied shade made again for every pixel (two multiplies).
- **The base server on a card** (D43): a glyph's and a mask's bit shifted anew for every pixel; a planar picture read
  its planes' bytes again for every pixel. **On the chipset without the blitter**: a fill chose its byte's mask and
  operation for every byte, an unaligned copy went a bit at a time.

## What changed (display/server/deep.c, fb.c, draw.c)

- 5-6-5 push: two pixels converted in registers and written as one long; a pair of the last pair's colour written as
  it was, a run of it only stores.
- See-through fill: a 256-entry table of `x * (255 - a) / 255` (dp_mul's rounding) for the fill's alpha, the row in
  68k assembler (three look-ups and an add a pixel); built only for areas of 256 pixels or more.
- See-through picture: an opaque source pixel through two such tables (the fade and the background's share); other
  pixels as before.
- Text: the ink's 16 shades premultiplied once for the colour (dp_cov over a picture, dp_covturn, and the runs'
  fallback pixels).
- fb.c: glyph and mask bits shifted along the row; a planar picture's plane bytes read once for their eight pixels.
- draw.c: the CPU's fill writes the bytes between the edges whole; the CPU's unaligned copy builds each destination
  byte from the two source bytes around it (checked once on the PC against the old bit loop, 200,000 random copies
  including rows moving onto themselves; not timed here: these paths run only while the blitter is the kernel's).

## The numbers (kpixels a second, 10 runs each; text in us a glyph)

| Operation | 32 bits before | after | 16 bits before | after | Picasso II+ before | after |
|---|---|---|---|---|---|---|
| fill 400 x 300 | 745 | 748 | 374 | 436 | 374 | 436 |
| see-through fill | 80 | 157 | 71 | 135 | 71 | 135 |
| copy (scroll) 400 x 300 | 542 | 543 | 289 | 340 | 287 | 336 |
| picture 200 x 150, opaque | 256 | 256 | 63 | 133 | 58 | 120 |
| picture, alpha 128 | 34 | 71 | 25 | 56 | 24 | 53 |
| smooth text, plain background | 416 | 400 | 926 | 630 | 989 | 664 |
| smooth text over a picture | 963 | 751 | 1500 | 1005 | 1524 | 1040 |
| sharp text (O_RTEXT) | 378 | 386 | 845 | 680 | 870 | 719 |

(Before: main at 2026122004, the same test.) Each figure includes the push to the card; the profile's split of the
16-bit picture (the push 9 -> 3.4 ticks a pixel) and of the see-through fill (8 -> 4.7) is from `DPY_PROF=1` runs.
On the chipset (the base displayd, the blitter) fills ran at 3,660 and copies at
2,840 kpixels a second, unchanged (the blitter's paths were not touched).

## Left as it is

- The 32-bit push is a long copy already; a 16-bit fill's push is now bounded by the memory (two reads and a write a
  pair of pixels).
- Smooth text on a plain background was already table-driven (D70 stage 12); what is left there is the push.
- An opaque picture's own loop (a compare and a store a pixel) was not worth assembler.

Sizes: displayd-zenith 181,148 -> 182,488 bytes (deep.c +760 bytes of code and +592 of tables: the two 256-byte
look-ups and the text's shades), displayd 110,812 -> 111,336 (fb.c +80, draw.c +362).
