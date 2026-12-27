# D122: three Workbench themes for Zenith (1.3, 3.x, 4.x) and the machinery they need

Revision 1, 2026-12-22, branch `d122-wb-themes`. The partner's words (docs/decisions.md 2026-12-22): "Obviously I
want a WB1.3, WB3.x, WB4.x theme. After all, it runs on an Amiga." and "a full on Workbench 1.3/3.x/4.x theme. Window
decorations, buttons, everything." Facts marked *read* come from this branch's code; *proposed* is this note's design;
*built* and *verified* are said where they are.

## 1. In plain words

- Three new built-in themes: **WB 1.3** (blue, white, black and orange, four colours, square one-pixel edges, the
  close gadget left, the depth gadgets right), **WB 3.x** (grey with 3D bevels, the familiar eight colours, close,
  zoom and depth), **WB 4.x** (the softer look of the later Amigas: gradients, rounded gadgets, close, iconify, zoom,
  depth). Each has its own window frames and gadgets, every kit widget, menus, a panel that looks like the screen's
  title bar, fonts, colours, a backdrop, icons and a mouse pointer.
- All pictures, the icons, the pointers and the 8 x 8 font are **drawn here from shapes and numbers**
  (tools/mkthemes.py, tools/mkicons.py, tools/mkclassicfont.py): the look of each Workbench, not its pixels. Nothing
  is copied, extracted or traced from Commodore's or Hyperion's files, ROMs or fonts.
- What the theme format lacked is added, small, and costs nothing for a user of another theme:
  - two more title-bar gadgets: **depth** (to the front, or to the back when it is in front, as on the Amiga) and
    **iconify** (the window becomes an icon on the desktop; a double click on it brings the window back), and a
    **size gadget** picture in the frame's bottom right corner;
  - Look's **gadget editor**: which gadgets show, on which side, in which order; the user's choice over the theme's;
  - **Amiga-style menus**: the panel shows a title and the menus appear only while the right button is held (a
    setting, off by default; the WB themes *suggest* it, they never set it);
  - **scroll bar arrows**: two arrow buttons at the end of every kit scroll bar (a look line the WB themes carry);
  - a bitmap face of any size: an Amiga font without the size asked for gives its nearest size (the WB themes'
    8 x 8 face at every text size).
- A theme may now *suggest* behaviour (`suggest LINE`): Look shows the suggestions and a button that writes them into
  the user's settings. A theme's own look lines stay defaults under the user's; behaviour is never forced.

## 2. What existed (*read*)

| What | Where | For the WB themes |
|---|---|---|
| Frames from a nine-part picture, three gadgets (close, minimise, zoom) with three states, places from either edge | `struct dpystyle2` (display/proto.h, 76 bytes, frozen first size), display/server/win.c `frame_paint2` | depth and iconify missing; no size gadget picture (a 12 x 12 corner is the size area) |
| A theme's pointer (`pointer.png`, `pointer-hot`) and icons (`icons/16,32,64`, `icons OTHER`) | display/zt/theme.c `zt_theme_publish`, `DPY_POINTER2` | already there: the WB themes only draw their own |
| Look lines in a theme (format 2), the user's lines win | theme.c `look_line`, `look_under` | `gadgets left|right` only moves all three gadgets to one side |
| The right button held anywhere opens the menus at the panel; the panel shows the menu titles always | display/zenith/panel.c `menu_hold` | the Amiga's way (titles only while held) missing |
| Scroll bars: a track and a thumb | display/zt/zt.c, ztw.c | no arrow buttons |
| Fonts: an Amiga bitmap font of the exact size, else TrueType, else the desktop's font | display/server/font.c `DPYFN_LOAD`, zt.c | a bitmap face at another size falls back to the desktop's font |
| The 8 x 8 Topaz the server holds is the machine's own ROM font, read at boot | display/server/font.c `font_init` | not ours to ship or to draw from: the themes get a face of their own |
| `struct zt_theme` frozen (D74), `ZP_N` inside it | display/zt/zt.h | new gadget pictures cannot be new `ZP_*` parts: they live in theme.c's publisher only |

Zenith runs only on a graphics card (D70: "not on the chipset"); the WB themes are Zenith themes, so the stock A1200
without a card keeps the Zenix desktop (zdesk) as before. Nothing below runs there.

## 3. Design (*proposed*)

### 3.1 The server: two more gadgets and a size gadget (displayd-zenith only)

- `struct dpystyle2` grows at its end (its `size` says how much; an older server takes the first 76 bytes, an older
  manager's 76 bytes leave the new fields 0, nothing changes for it): `gad2[15]` (iconify, depth, front, back, size:
  each normal, under the pointer, pressed; 0 none) and `gadx2[4]` (iconify's, depth's, front's and back's places, as
  `gadx`). Its new size: `DPYSTYLE2_D122` 110. Front and back are Workbench 1.3's pair (one way each); depth is the
  later Workbenches' single toggle.
- The size gadget is drawn in the frame's bottom right corner (its picture's own size, right and bottom aligned); its
  rectangle is the size area (`FP_SIZE`) instead of the 12 x 12 corner. Without a picture: the corner as before.
- Hover and press states, the title's room between gadgets and wasabid's gadget list (`RM_GADGETS`: `depth` 6,
  `iconify` 7, `front` 8, `back` 9) cover the new gadgets as the old ones.
- A click on them goes to the window manager as `EV_WM_FRAME` with the part `FP_DEPTH` 7 (claimed by D57 for
  `WS_FRAME`; now also a manager's frame part), `FP_ICONIFY` 8, `FP_FRONT` 9 and `FP_BACK` 10 (new).
- `DPY_WM_STACK` a[1] 2 (new): to the back if the window is the front shown window of its layer, else to the front
  (the server knows the order: `win_front`, as `WS_FRAME`'s `FP_DEPTH` does for a guest).

### 3.2 The session: depth and iconify

- Depth: `DPY_WM_STACK` a[1] 2; front and back: a[1] 0 and 1; the keyboard focus stays where it was (Intuition's
  way).
- Iconify (decided here, delegated): the window is hidden (`HIDE_MINIMISE`, the panel shows it dimmed as a minimised
  one) and **an icon appears on the desktop**, as an AppIcon on the Workbench: the program's icon (its `.app` file's,
  else `program`) with the window's title below, in a column from the desktop's top right corner downwards (where
  AmigaOS puts AppIcons), in the order iconified. A double click on it (or the panel's button, or Amiga+Tab) brings
  the window back and removes the icon. No new program, no file: the icons are the session's own drawing on its
  desktop window.
- Keys: the actions `iconify` and `depth` in the keys file; when no line names them, `<A-i>` iconifies and `<A-d>`
  works the depth of the focused window (as the launcher's and the calendar's defaults).

### 3.3 The theme format: gadgets, their order, suggestions

- Pictures `gad-iconify-n|h|p.png`, `gad-depth-n|h|p.png`, `gad-front-*`, `gad-back-*`, `gad-size-n|h|p.png`; lines
  `gadget iconify|depth|front|back left|right X` (as close, min, zoom) and `gadget-gap N` (the room between gadgets when the user orders them, default 2).
  Read and uploaded by the publisher only (theme.c), named `zt/gad-...` as the other parts; `struct zt_theme` is not
  touched (D74).
- A user's look line `window-gadgets LEFT... | RIGHT...` (for example `close | iconify zoom depth`; names `close`,
  `iconify`, `min`, `zoom`, `depth`, `front`, `back`): the gadgets shown, their side and their order, left to right on each side. A
  gadget the theme has no picture for is left out; one not named is hidden; `theme` (or no line) keeps the theme's
  places. The places are laid out from the theme's outermost gadget place on each side, each gadget's picture width
  plus `gadget-gap` apart. `gadgets left|right` (D112) still moves the theme's places when no `window-gadgets` line
  is there.
- `suggest LINE...`: a setting the theme proposes (any settings line, `panel-menus held` for example). Never applied
  by the theme's load; Look lists them and its button "Use the theme's suggestions" writes them as the user's lines.

### 3.4 The panel as the screen's title bar

- `panel-menus always|held` (`window`: 3.9) (a global setting, default `always`): `held` shows `panel-title` (a global look line,
  default the session's "Zenith"; the WB themes suggest "Workbench Screen" style titles of their own wording) where the
  menu titles were, and the focused program's menu titles only while the right button is held (the menus themselves
  as today). The keyboard's menu key still opens them.
- The panel's height, colours, font and background come from the look lines a theme carries (`panel-height`,
  `colour-panel`, `background-panel`, `font-ui`), as D112 built them.

### 3.5 The kit: scroll bar arrows

- `scroll-arrows yes|no` (a look line, per program too; default `no`): every kit scroll bar (lists, tables, the
  stand-alone scroll bar, the document view) ends with two arrow buttons (the button pictures with a triangle drawn
  in the text colour), each a scroll bar's width square: up/left and down/right together at the bottom or right end,
  as Workbench 2 and later have them. A press scrolls one row (a list or a table) or three lines (a document
  view).

### 3.6 Fonts

- The server: `DPYFN_LOAD` of an Amiga font whose contents file lacks the size asked for, and no TrueType of the
  name, gives the contents file's nearest size (the smaller one on a tie) instead of an error. The font's own height is
  in the answer, so the kit lays out by it.
- **Classic**, a new 8 x 8 bitmap face drawn here (tools/mkclassicfont.py: our own glyphs on an 8 x 8 grid, two-pixel
  stems, rows touching, as a classic Amiga screen font is), shipped as an AmigaOS bitmap font
  `/usr/share/fonts/amiga/classic.font` with `classic/8`, with every character of ISO 8859-1 (since 2026-12-28; before,
  only ASCII, the Nordic and German vowels and the e with an acute). The WB 1.3 and 3.x themes use it for every role; WB 4.x uses
  Go (a modern sans, as the later Workbench uses).

### 3.7 The themes (tools/mkthemes.py, tools/mkicons.py)

| | WB 1.3 | WB 3.x | WB 4.x |
|---|---|---|---|
| Folder, name | `wb13`, "WB 1.3" | `wb3`, "WB 3.x" | `wb4`, "WB 4.x" |
| Colours | 4: blue `#0055AA`, white, black, orange `#FF8800` (and a light blue-grey for dim text: none of the four reaches 4.5 contrast on blue) | 8: greys `#AAAAAA` family, black, white, blue `#6688BB`, and four more of our own choosing | soft greys and blues with gradients |
| Frame | a white outline, white title bars, the active one with two dotted blue stripes (the title on its own white, `title-textbg`) | 3D bevels, active title and borders blue, inactive grey | a 24-line gradient title bar (blue, darker at the top; inactive light grey), round top corners, a dark outline, the title centred |
| Gadgets | on the bar's white between blue lines: close (a square with a dot) left; to front (an outlined square behind a filled one), to back right; size bottom right | an etched line apart from the title, black outline glyphs: close a small white box, zoom a frame with a white box in its corner, depth a grey box behind a white one; size a white triangle | no box: glyphs of squares with a dark outline and a light shaded fill (close, iconify, zoom, depth), a light patch under the pointer; size a shaded triangle |
| Widgets | flat 1-pixel edges, orange for the default | bevelled raised/sunken, ridge string fields | soft gradients, rounded |
| Font | Classic 8 | Classic 8 | Go |
| Pointer | a red/black/white arrow of our own (4 colours) | a red-ish arrow, its own shape | a soft dark arrow with a light edge |
| Backdrop | the plain blue | grey with a subtle pattern of our own | a gradient |
| Icons | four colours, flat, pixel edges | eight colours, pixel edges | soft, smooth |
| Suggested | `panel-menus held` | `panel-menus held` | none |

Each theme's look lines: `scroll-arrows yes`, `panel-height`, `title-height` where the look needs it.

### 3.8 Size and cost

A user of another theme pays: the server's two extra gadget checks a frame drawn (a picture id of 0 skips them), 20
bytes of `st2`, the session's iconify code (a few hundred bytes), the kit's arrow test (one byte tested per scroll
bar drawn). The themes are files on disk in the `zenith` package (measured in section 5), read only when chosen.

### 3.9 The menus in the window (2026-12-27)

`panel-menus window` is the third choice: each program's menu titles in a row under its own title bar, as Windows has
them (W2K suggests it). The programs know nothing of it: they give their menus as always (`DPY_MENU`) and the server
draws the row as a part of the frame.

- **The server** (displayd-zenith): `struct dpystyle2` grows at its end to `DPYSTYLE2_MROW` 136 bytes: `mrow` (the row's
  height, 0 none), `mpad`, `mfont`, `mrgb[5]`. A framed window with menus has a frame `mrow` higher; the first menus of a
  window already shown move its inside down, its size kept (less only when the frame would be taller than the room). A
  click on the row is `EV_WM_FRAME` with `FP_MENU` 11. `DPY_WM_MENUROW` 54 gives the manager the row's place and its
  titles', and says which title is drawn as open; while one is, the pointer over another title is told too.
- **The session**: the panel shows the Zenith menu alone while the focused window has a row. A click on a title opens its
  menu under it (above it without room), the pointer over the next title that one, a second click closes it; the right
  button held anywhere and the keyboard's menu key work as before, their titles the row's.
- **What cannot have it:** an Amiga program's window that draws its own Intuition frame (`WK_GUEST`). Its menus stay in the
  panel. A window too narrow for its titles cuts them off at its edge; the keyboard still reaches the menus.
- **Cost:** nothing while the setting is not `window` (one test a frame). With it, the settings' change makes the theme's
  pictures again once.

### 3.10 The title bar as a tab (2026-12-27)

`struct dpystyle2`'s flag `DS2_TAB` 4 (a theme's `title-tab yes`; BeOS): the title bar is a tab at the frame's top left, as wide
as its gadgets, its title and `tpad` between them ask for, at most the frame. The window covers the tab and the frame
under it: what is beside the tab is not its own (the window under it shows and gets the clicks). The tab is the
frame picture's top rows drawn at the tab's width, so its right inset is the tab's right end; the gadgets counted from
the right count from the tab's. A new title changes the width: the windows under it are painted where it shrank.
Dragging, the size corner and the row of menus are as before.

## 4. Tests

- `tools/wbthemes-test.sh` (FS-UAE through the cage rig, an 800 x 600 card and 640 x 256): each WB theme published,
  the gadgets' places read back through `RM_GADGETS`, a depth click (the window goes back, then front), an iconify
  click (hidden, an icon drawn on the desktop at its place, a double click brings it back), `window-gadgets` from
  the settings (places change), `panel-menus held` (no menu titles until the right button), the scroll arrows (a click
  scrolls a list one row). Screenshots of each theme with Settings, Files, a terminal and a dialog.
- Host: tools/themes-host-test.sh grows the WB themes' files; tools/mkclassicfont.py `--check`.
- The existing zt-test, zsession-test, ztools-test, zsettings-test run unchanged (their themes are untouched).

## 5. As built (2026-12-22)

- Stage 1 (the machinery) as section 3 says, with these changes found while building: Workbench 1.3's two
  one-way gadgets (front, back) beside the depth toggle; `size-fixed yes` (a theme drawn for its bitmap face's size
  keeps it on a 640 x 256 screen, where D108's rule would take 11 lines); a theme's `name` of several words ("WB
  1.3"; it was cut at the first space); the Theme menu shows the themes' names and holds 12, Settings' theme cards
  12; the kit's file chooser keeps its list within a third of the screen (at 640 x 256 its Name field and buttons
  were off the screen); `tools/zenith-install.sh` grows a test image with under 12 MB free before the themes (the six
  themes no longer fit the 20 MB build image: debugfs failed quietly and `/lib/libzt.1` was missing).
- After the partner's look at the first screenshots: the gadgets, the title bars and the borders drawn again after
  studying screenshots of Workbench 1.3, 3.1 and AmigaOS 4.1 (their proportions, shapes and colours; our own pixels,
  nothing traced or copied); `DS2_TEXTBG` and `title-textbg` added for 1.3's striped bar; a wide bitmap face's texts
  in Settings and the panel sized to the font or cut with "..".
- Stage 2: the three themes by tools/mkwbthemes.py (imported by tools/mkthemes.py; the older three unchanged byte for
  byte), the Classic face by tools/mkclassicfont.py. WB 1.3 needed a fifth colour, a light blue-grey for dim text: no
  pen of the four reaches 4.5 contrast on its blue.
- Sizes (68k, against the merge base): displayd-zenith 164,012 -> 165,004 bytes (+992), the base displayd 99,444 ->
  99,464 (+20: the stack request's toggle), libzt.1 114,272 -> 117,376 (+3,104: the look lines, the gadget
  publisher, the arrows), zenith 53,472 -> 56,628 (+3,156: depth, iconify and its icons, the held menus), zenith-look
  15,388 -> 18,824 (+3,436: the gadget editor, the suggestions). On disk (the zenith package): wb13 74 KB, wb3 74 KB,
  wb4 307 KB, Classic 2 KB. A user of another theme pays only the code above.
- Tests: `tools/wbthemes-test.sh` (50 checks, FS-UAE fast mode, 2026-12-22: each theme's gadgets where it puts them,
  to back and to front, depth by its gadget and by Amiga+D, iconify and the icon's double click, `window-gadgets
  |close,depth`, `panel-menus held`; screenshots of each theme with the gallery's widgets, and with Settings, Files, a
  terminal and the archiver's Open dialog at 800 x 600 and 640 x 256); `tools/themes-host-test.sh` (the artwork, the
  contrast, the palettes, the Classic font); zt-test, zsession-test, zsettings-test passed with the changes. Not
  tested by a check: the scroll arrows' clicks (seen in the screenshots), Look's gadget editor and suggestions (built,
  not driven by a test). **Never on a real card.**
