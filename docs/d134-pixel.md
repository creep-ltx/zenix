# D134. An icon and font editor for Zenith (`zenith-pixel`)

The partner's wish of 2026-12-25; what it is and is not was delegated to Claude (2026-12-27).

## 1. What it is for

Zenith's icons are PNG files, its low-resolution fonts are AmigaOS bitmap fonts (D71, D133). Until now neither could be
made or changed on the Amiga under Zenix. One program does both, because both are the same work: single points in a small
grid. It is not a paint program: a picture is at most 128 x 128 points.

Not chosen: two programs (the window, the tools, the steps back and the files would be there twice); layers, selections
and brushes (a paint program's); outline fonts (another kind of program; `ttf2font` makes bitmap fonts from them); colour
fonts (refused with the reason); a font's height changed after it was made (every character would have to be drawn again).

## 2. The parts

| File | What it does |
|---|---|
| `display/ztools/pix.c`, `pix.h` | the document: a picture or a font, the tools, the steps back, reading and writing; no system calls, so `tools/pix-host-test.c` builds the same file |
| `display/ztools/pixel.c` | the window: the enlarged picture, the colours, the character map, the keys, the files |
| `display/ztools/pngw.c` | `pngw_open_rgba`: PNG files with transparency (the screenshots' writer had none) |
| `display/server/amifont.c` | `af_load_all`: every character and the one for what is missing (the display server's reader shows fewer) |
| `display/ttf/ttfont.c` | `af_write`: the font file's writer, taken out of `ttf2font` and shared |

Shared with the other programs and not written again: the unsaved work kept (`display/office/keep.c`, D127 22), File, Recent
(`display/lib/recent.c`, D127 23), a file written as NAME.new and put in the old one's place (`iff_save`), the keys file.

## 3. The document

- **A picture** is its points as 0xAARRGGBB, not premultiplied, so that a PNG opened and saved keeps its colours exactly.
  Every PNG the system's reader takes can be opened; it is always written as RGBA.
- **A font** is 256 characters and the one for what the font lacks. A character has a width (its points), how far it is
  moved from the pen (`kern`) and the step to the next character. A new font has the characters 32-126 and 160-255, empty.
- **A step back** keeps the picture, or the one character it changed, packed as runs. At most 100 steps and 256 KB; the
  oldest go first. A step in another character opens that character.
- **Changed** means that the document's state is another than the one in the file: undone back to the saved state, it is
  not changed.

## 4. A font's files

AmigaOS keeps a font as `NAME.font`, which lists the sizes, and `NAME/SIZE`, one file a size. Opening either works; saving
writes the size's file and adds it to `NAME.font` when it is not listed there. A list that names the size already is left as it
is. A list with tags (0x0F02) that must be changed becomes one without them; the tags are not kept.

A width a font's file calls 0 in every measure is a character that is missing, not a blank: the reader was wrong about this in
fonts of a fixed width (found by the editor's host test) and now lets the display server's own 8 x 8 letters stand in.

## 5. Tests

- `tools/pix-host-test.sh`: the tools, 3500 random changes of a picture and of a font undone and done again, PNG files read by the PC's own reader, and
  fonts (the system's and two made for the test) opened, saved and opened again, with AddressSanitizer.
- `tools/pixel-test.sh`: the program in FS-UAE at 800 x 600, 640 x 256 and under zdesk; the files it saved are compared point by
  point on the PC.
