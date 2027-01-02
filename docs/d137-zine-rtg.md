# D137. Graphics-card screens and windows for Amiga programs (ZINE)

Built 2026-12-30. Approved as a part of the browser route (`decisions.md`, 2026-12-14: "RTG/CyberGraphX-style drawing into a
Zenith window"); the details are decided by Claude.

## 1. What was missing

A program that wants more than 256 colours asks `cybergraphics.library` for a mode, opens a screen in it (or looks whether the
Workbench is one), and draws by graphics.library, by `WritePixelArray`, or into the pixels themselves between `LockBitMap` and
`UnLockBitMap`. In ZINE the library was there (d57 23.34) but had no modes, and every BitMap was planar: colours became the
nearest pens. SDL programs and DiamondBOX stopped there, and the browser route needs it.

## 2. What is offered, and when

- **Only on Zenith's deep screen**, when the display service takes the pixel formats of section 5. On the chipset and in the
  classic desktop nothing changes: no modes, as on an Amiga without a card. Whole-machine mode (`-t`) is not touched.
- **Only once the program has opened `cybergraphics.library`.** The drawing code is in that library's file: a program that
  never opens it pays one compare a drawing call and no memory, and sees no new modes.
- **Modes:** 320x200, 320x240, 320x256, 400x300, 512x384, 640x400, 640x480, 640x512, 800x600, 1024x768 and 1280x800, each
  with 8, 16 and 32 bits (`PIXFMT_LUT8`, `PIXFMT_RGB16`, `PIXFMT_ARGB32`; big-endian), after the chips' own in the display
  database, named "Card: 800 x 600, 16 bits". The IDs are `0x50000000 | size << 16 | format << 8` (size from 1).
- A screen is shown as every custom screen is (d57 22.8): in a window or over the whole display, the same key switches. Its
  pixels are square; one narrower than 480 is shown twice as large, one larger than the desktop smaller.
- `BestCModeID` takes the smallest mode at least as large as asked in the depth asked (15 gives the 16-bit one, 24 the 32-bit
  one); none large enough: the largest. `BestModeID` gives one for a depth over 8.
- **The depth of a 32-bit pixel is 32** (`CYBRMATTR_DEPTH` "returns bits per pixel"). SDL looks for that; with 24 it makes a
  palette of 16 million colours.
- **The desktop is a 32-bit card's screen for such a program**: the public screen's BitMap and `GetVPModeID` say so, and its
  windows have canvases of 32 bits. The public screen's BitMap has no pixels to give (`LockBitMap` answers 0); a window's
  has, at the address its place on the screen would have.

## 3. The chunky BitMap

`struct BitMap` with `Planes[0]` the pixels, the other planes 0, `BytesPerRow` a row's bytes, `Depth` 8, 16 or 32, and the mark
in `pad`: `0xC000 | palette << 4 | format`. A planar BitMap with rubbish in `pad` has a second plane, so the two cannot be
taken for each other. `GetBitMapAttr` does not say `BMF_STANDARD`. The palettes (one a screen, a fifth for the desktop and all
other BitMaps) are the library's and stay until the program ends, so a BitMap that outlives its screen has its colours.

**The hand-over** (`user/zine/zcx.h`, a private interface of files shipped together): the places that write planes ask once, after
the clip is known, and give the work to the library: fill, pattern, bits (a one-plane picture in two pens: text, templates),
dot, get, blit and scale. A pen becomes its colour when it is drawn, as on a card: a later `SetRGB32` does not change pixels
already there, except with 8 bits. Layers, borders, gadgets and menus need nothing: they draw by these calls.

- **Blit:** in the same format rows are copied; another format is converted. From planar through the colours; to planar the pen
  whose colour it is, else the nearest. Minterms other than a copy work on the pixels' values.
- **The write mask** counts with 8 bits only. **`ReadPixel`** gives the pen whose colour it is, else the nearest.
- **`AllocBitMap`** makes a chunky one for a chunky friend (`BMF_MINPLANES`), for a depth over 8, or for `BMF_SPECIALFMT` with
  one of the three formats.

`zscreen.library`: a chunky screen is one plane whose pixel is 8, 16 or 32 bits wide; its row copies take their place and
width times that, which keeps windows, the title bar, the direct window (d57 22.13) and the ScreenBuffers as they were. A
program that has never had an address is not looked at for what it wrote by itself (d57 23.19).

## 4. cybergraphics.library (41.2)

- Modes: `IsCyberModeID`, `BestCModeIDTagList`, `AllocCModeListTagList`, `FreeCModeList`, `GetCyberIDAttr`;
  `CModeRequestTagList` is asl's screen mode window.
- `GetCyberMapAttr`: the truth for a chunky BitMap; for a planar one as before.
- `LockBitMapTagList` gives the pixels' address and layout, `UnLockBitMap` marks everything as drawn (`UBMI_UPDATERECTS` too).
  While a BitMap is locked its screen is not shown half drawn. `DoCDrawMethodTagList` calls the hook with the window's part.
- The arrays (`Write/ReadPixelArray`, `WriteLUTPixelArray`, `ScalePixelArray`, `FillPixelArray`) and single pixels: exact colours on
  a chunky BitMap, by `BltBitMapRastPort` so the clipping is graphics.library's; on a planar one as before.
- `ExtractColor`. `CVideoCtrlTagList` does nothing.

## 5. The display request

`DPY_PIXELS` has three more formats, all in the 40-byte form, stretched and clipped as `PIXF_ARGB32`, never blended:
`PIXF_RGB32` 3 (0x..RRGGBB, the top byte ignored: programs leave rubbish there), `PIXF_RGB16` 4 (5-6-5, big-endian, rows
even) and `PIXF_LUT8` 5 (`pal`: 256 longs). `DPYCAP_PIXFMT` 256 says the server has them. Only a deep screen takes them;
elsewhere -EINVAL. The picture is read where the program drew it: no second copy, where a planar screen needs one of 4 bytes a
pixel.

## 6. Memory and speed

A 640 x 480 screen takes 300 KB, 600 KB or 1.2 MB, a 32-bit window 4 bytes a pixel instead of a half: fast memory, and only for these
programs. Nothing on a stock machine. In the files (packed): the runtime 3.8 KB more, displayd-zenith 2.7, zscreen.library 1.9;
cybergraphics.library, loaded when it is asked for, 5.3 to 17.3 KB. No speed was measured on a real Amiga.

## 7. What it showed

- DiamondBOX (a paint program) runs on a 16- or 32-bit screen. Bubbles, StoneBench, AMIgotchy, BlackJack3, AmigaMap, SAB, DataM II, mathX and
  PlayFKiss draw their windows in exact colours.
- **`NP_Arguments`** (biniax): a new process gets its arguments in a0 and d0, as a copy that is its own; ZINE gave it 0.
- biniax then opens its window and waits: it needs `ahi.device` (the package `ahi` since 2027-01-02, d141-ahi.md; not tried again), which guest mode did not have (its sound task computes for ever without it).
- **asl's screen mode window** listed at most 16 modes: 48 now.

## 8. Checks

`tools/zine-card-test.sh`: the guest program `gcgx` in Zenith. In each format the same drawing (fills, lines, patterns, text in every
mode, ellipses, scrolls, blits) on a planar and a chunky BitMap gives the same pens, pixel by pixel; blits both ways; the arrays, the
lock, windows over each other, a second ScreenBuffer, a friend that outlives its screen; then a window on the desktop; and each
format looked at on the glass. `tools/player-test.sh` (`ztgallery`: the formats against the same picture in ARGB32: size, clip,
stretch, refused values). `ghello` in `tools/zine-guest-test.sh` (the arguments).
