# Making a Zenith theme

A Zenith theme is one folder: a text file named `theme` and, if you like, pictures. You can make one, copy one,
give one to a friend, or package one. This guide says what goes in the folder and what each line does. (The design
behind it: DESIGN D112, docs/d112-zenith-prefs.md. What is not built yet is marked *later*.)

## 1. Where themes live

Zenith looks for a theme called NAME in these folders, the first one found wins:

1. `~/.local/share/zenith/themes/NAME/` - your own themes. Drop a folder here and it is in the Theme menu.
2. `~/.config/zenith/themes/NAME/` - the older place, still read.
3. `/usr/share/themes/NAME/` - the system's themes (Daylight, Heritage, Undercity, WB 1.3, WB 3.x and WB 4.x in
   the look of the Amiga's Workbench, W2K, Platinum, NeXTSTEP, CDE, GEM, Warp and BeOS in that of other classic desktops: section 7) and themes installed as packages.

Choose a theme in Settings (Appearance) or the Zenith menu's Theme menu. The choice is the line `theme NAME` in
`~/.config/zenith/settings`.

## 2. The smallest theme: three lines over another one

```
base heritage
name Evening
window #2B2F36
```

Save that as `~/.local/share/zenith/themes/evening/theme` and choose "Evening". `base heritage` takes everything this
file does not say from Heritage - its pictures, its window borders, its fonts, its colours - and your lines change the
rest. A base may have a base of its own (at most three deep).

## 3. The theme file

One setting a line, `#` starts a comment. Unknown lines are skipped, so a theme made for a newer Zenith still loads.
Every number is checked: a value out of range is ignored, never trusted. The built-in themes start with `format 2`: a
theme that may carry the look's lines (3.5); a file without it is read the same way.

### 3.1 Name and colours

- `name TEXT` - the name shown in the menus. `dark yes|no` - a dark theme. `gamma 1.0-3.0` - how smooth text is drawn.
- Colours, `#RRGGBB`: `desktop`, `window`, `text`, `text-dim`, `accent`, `accent-text`, `select`, `select-text`,
  `field`, `field-text`, `border`, `panel`, `panel-text`, `title-active`, `title-inactive`, `title-text`,
  `title-text-inactive`, `danger`, `ok`, `warn`, `shadow`, `group`.
- `menu-text accent` - the chosen menu item is written in `accent-text`, for a theme whose `menu-select` picture is in
  its accent colour. Without the line it is `select-text`.
- `default-text text` - the default button's words are written in `text`, for a theme whose `default` picture is a
  plain button with a ring (WB 1.3 and the themes of 7). Without the line they are `accent-text`.
- `classic` and 16 colours: the pens of classic (AmigaOS-style) programs.
- `term-palette` and 16 colours, `term-cursor`, `term-select`, `term-font NAME SIZE`: the terminal's.
- `syntax-NAME` and `editor-line`, `editor-gutter`: the editor's colours.

### 3.2 Fonts

`font-ui`, `font-bold`, `font-title`, `font-mono`, `font-small`, `font-head`, `font-italic`, each `NAME SIZE`. The
faces are used as named; the sizes follow the text size the user sets (only `font-ui`'s size counts, as the size
the theme was drawn for).

### 3.3 Window borders and title bars

- `frame LEFT TOP RIGHT BOTTOM` - the border's widths in pixels (TOP includes the title bar), 0-64.
- `title N` - the title bar's height in its picture; `title-band Y0 Y1` - the rows of the title bar picture that may be
  repeated or left out, so the title bar can follow the font's size (plain rows: no corners, no line).
- `corners TOP BOTTOM` - how many pixels of the corners are see-through (rounded corners).
- `title-centre yes|no`, `title-pad N` - the title's place and its room from the gadgets.
- `gadget close|min|zoom|iconify|depth|front|back left|right X` - each gadget's place from that edge (a gadget a
  theme places is shown; one it draws but does not place a user may still add, `window-gadgets` below); `gadget-y
  N` - their line; `gadget-gap N` - the room between gadgets when the user orders them (0-16, 2). Iconify puts the
  window as an icon on the desktop; depth sends it to the back when it is in front, else to the front; front and
  back do one each (Workbench 1.3's pair). (DESIGN D122)
- `title-tab yes` - the title bar is a tab at the frame's top left, only as wide as its title and gadgets need; beside
  it the windows under it show. The frame picture's right inset is then the tab's right end in the title bar's rows, and
  the gadgets at the right count from the tab's right edge. `corners` is 0 at the top (BeOS).
- `shadow LEFT TOP RIGHT BOTTOM` - how far the shadow reaches.
- `title-textbg yes` - the window's title drawn on its own fill of the title bar's colour (`title-active`,
  `title-inactive`), for a patterned bar (WB 1.3's stripes).
- `size-fixed yes` - the theme's text size is kept on a small screen (640 x 256): for a theme drawn for a bitmap
  face's size (WB 1.3 and 3.x: Classic 8).

### 3.4 Pictures

Pictures are PNG files with transparency, at most 2048 pixels a side. Each one is optional: a missing one, or one
that is not a PNG, is drawn from the theme's colours instead. The names:

- the window frame `frame-active.png`, `frame-inactive.png` (stretched as nine parts: see `inset` below), its
  shadow `shadow-active.png`, `shadow-inactive.png`;
- window decorations over the frame pictures, so a theme over another one changes its windows without drawing whole
  frames: `title-active.png`, `title-inactive.png` (laid over the frame picture's top rows, the title bar and its
  corners, scaled to them: a vertical gradient or a band works best, since the middle is stretched along the title
  bar) and `border-active.png`, `border-inactive.png` (repeated over the sides and the bottom); drawn inside the
  frame picture's own shape, so round corners stay round;
- the gadgets `gad-close-n.png`, `gad-close-h.png` (the pointer over it), `gad-close-p.png` (pressed), the same for
  `min`, `zoom`, `iconify`, `depth`, `front` and `back`; `gad-size-n.png` (and `-h`, `-p`): the size gadget, drawn
  in the frame's bottom right corner (right and bottom aligned) and its rectangle the size area (without it the
  corner's last 12 pixels); it is drawn only over the frame, so the frame's right or bottom border should be as wide
  as it;
- the controls: `button-normal`, `button-hover`, `button-pressed`, `button-disabled`, `default`, `default-hover`,
  `default-pressed`, `field`, `field-disabled`, `field-focus`, `list`, `group`, `menu`, `focus`, `check-off`,
  `check-off-hover`, `check-on`, `check-on-hover`, `radio-off`, `radio-off-hover`, `radio-on`, `radio-on-hover`,
  `scroll-track`, `scroll-thumb`, `scroll-thumb-hover`, `slider-track`, `slider-fill`, `slider-knob`,
  `slider-knob-hover`, `progress-track`, `progress-fill`, `tab-bar`, `tab`, `tab-hover`, `tab-active`,
  `row-select`, `row-hover`, `menu-select`, `tooltip` (each `.png`);
- `pointer.png` and `pointer-hot X Y`; the desktop's `wallpaper tile FILE`, `wallpaper gradient A B [C D]`,
  `wallpaper-art FILE`;
- `icons/16/`, `icons/32/`, `icons/64/` with the icons by name (`folder.png`, `terminal.png` ...), or `icons OTHER`
  to use another theme's;
- a `2x/` folder with the same pictures at twice the size, for the 2x scale.

`inset PART LEFT TOP RIGHT BOTTOM` says how a picture is cut into nine parts: the corners stay as they are, the edges
and the middle stretch. `outset PART N` draws it N pixels outside its control (a glow, a focus ring). `size PART W H`
lines (tools/mkthemes.py writes them) save opening each picture to learn its size.

A theme with many pictures starts faster with a `pack.1x` (the pictures decoded ahead; tools/mkthemes.py makes one
for the built-in themes). Remove `pack.1x` from a copy you change: it belongs to the theme file it was made with.

### 3.5 The look's lines

A theme may also carry the look's settings (docs/man/zenith.txt lists them) as its own defaults (`scroll-arrows yes`,
`window-gadgets` and the rest of D122's too): `spacing`,
`row-spacing`, `button-style`, `frame-field`, `frame-list`, `frame-group`, `scrollbar-style`, `window-margin`,
`group-gap`, `panel-height`, `panel-position`, `panel-buttons`, `menu-row`, `title-height`, `colour-ROLE` and the
backgrounds (`background-window gradient #203040 #607080`, `background-group dither A B`, `pattern FILE`, `picture
FILE fill|centre|tile`). A user's own line always wins over the theme's. (In a theme, `font-*` lines name the faces
and `scrollbar N` is a least width in units, as before.)

### 3.6 Suggestions

`suggest LINE`: a setting the theme proposes but never sets itself (behaviour stays the user's), for example
`suggest panel-menus held` (the Amiga's menus on the right button). Look's Themes page lists the theme in use's
suggestions and writes them into the settings with "Use its suggestions". (DESIGN D122)

## 4. Sharing and installing

- **Share**: the folder is the theme. Pack it with zenith-archive (or `lha`, `tar`) and send it.
- **Install by hand**: unpack it into `~/.local/share/zenith/themes/`.
- **As a package** (*later*: a template): a zpkg package that installs the folder into `/usr/share/themes/NAME/`
  for every user.
- The themes Daylight, Heritage and Undercity are made by tools/mkthemes.py in this same format: copy one to start from.

## 5. When something is wrong

Zenith never stops over a theme: a theme file it cannot read leaves the built-in colours, a picture it cannot read
is drawn from the colours, a value out of range is ignored, a `base` that loops or is missing ends the chain there.
Start Zenith's session with `-v` to see what it published and how long it took.

## 6. A worked example: Slate, a theme with its own window borders

The package zenith ships one sample theme, Slate, in `/usr/share/doc/zenith/themes/slate/` (tools/mkthemes.py
`--sample` draws it; its source is display/zt/sample-themes/slate). It is Daylight with dark title bars and a fine
pattern in the window borders, in ten lines and four small pictures:

- `theme`: `format 2`, `name Slate`, `base daylight`, then the colours it changes (`accent`, `title-active`,
  `title-inactive`, `title-text`, `title-text-inactive`) and two look lines it starts with (`button-style flat`,
  `list-stripes yes`; a user's own lines still win);
- `title-active.png`, `title-inactive.png`: 8 x 32 pixels, a vertical gradient with a light top line, laid over the
  title bars (stretched along them);
- `border-active.png`, `border-inactive.png`: 4 x 4 pixels, a diagonal pattern repeated over the sides and the bottom.

Everything else (the frame's shape and its round corners, the buttons, the icons, the pointer, the wallpaper) comes
from Daylight. To use it, copy the folder: `cp -r /usr/share/doc/zenith/themes/slate ~/.local/share/zenith/themes/`,
then choose Slate in Settings or in Look's Themes. To make your own from it, copy it under another name, change the
`name` line, the colours and the pictures.

## 7. The other classic desktops: W2K, Platinum, NeXTSTEP, CDE, GEM, Warp and BeOS

Seven themes in the look of other systems' desktops, a package each (`zenith-theme-w2k` and so on: a theme is some 240 small
files; Daylight, Heritage and Undercity come with Zenith, the Workbenches in `zenith-wb`; docs/decisions.md, 2026-12-23), drawn by
tools/mkclassicthemes.py from rectangles, lines and numbers: no picture, icon, pointer, logo or font of the
originals is in them. The text is Go at 12, the pictures are pixel art doubled for the 2x scale.

| | W2K | Platinum |
|---|---|---|
| Folder | `w2k` | `platinum` |
| After | Windows 2000 | Mac OS 8 |
| Window | a raised edge, borders 4, a title 19 high, blue to light blue from left to right (grey when inactive) | a black outline, borders 6, six pinstripes along an active title, the title centred on its own fill |
| Gadgets | minimise, zoom, close at the right | close at the left; zoom and minimise at the right |
| Controls | two-pixel bevels on warm grey, white sunken fields, a ring round the default button | rounded buttons with a black edge, a double ring round the default one, lavender thumbs, knobs and bars |
| Panel | at the bottom (`panel-position bottom`: a user's own line wins) | at the top |
| Icons | Daylight's drawings, yellow folders | Daylight's drawings, lavender folders |

| | NeXTSTEP | CDE | GEM | Warp |
|---|---|---|---|---|
| Folder | `nextstep` | `cde` | `gem` | `warp` |
| After | NeXTSTEP 3 | the Unix workstations' Common Desktop Environment (Motif) | the Atari ST's desktop, two colours | OS/2 Warp 4 |
| Window | a black line, a black title (light grey when inactive), a sizing bar in three parts along the bottom | a raised border 6 wide with notches at the corners, rose when active, blue-grey when not | black lines, an active title lined across, the title on white | a raised grey border 4 wide, a petrol title in a sunken bar of its own (grey when inactive) |
| Gadgets | minimise at the left; zoom, close at the right | the window menu's bar at the left (it closes); minimise, zoom at the right | close at the left; minimise, zoom at the right | minimise, zoom, close at the right |
| Controls | light and dark grey bevels with a black shadow, four greys only | mitred two-pixel bevels, lozenge radio buttons, a default button in a hollow | black outlines, a thick one round the default button, chosen things white on black | dark-lined raised buttons, a thick black line round the default one, notebook tabs of coloured paper, petrol bars |
| Icons | Heritage's drawings in greys | Daylight's drawings, tan folders | Heritage's drawings in black, white and grey | Daylight's drawings, tan folders |

BeOS (`beos`): a yellow tab as wide as its title (light grey when inactive, `title-tab`) over a grey border 5 wide, close
at the tab's left and zoom at its right as small shaded squares (minimise and the others can be added:
`window-gadgets`), dark-lined grey buttons, the default one in a hollow, blue crosses and focus, Daylight's icons with
amber folders.

W2K, CDE, Warp and BeOS suggest `panel-menus window` (the menus in the program's window, as there). The middle of a frame's picture
is stretched, never repeated: GEM's title is lined with whole lines for that reason, not with dots.

A trick worth knowing: Platinum's stripes end at the gadgets because the frame picture's side insets (`inset
frame-active 23 22 41 6`) are wider than the frame's borders (`frame 6 22 6 6`): only the middle is striped.
