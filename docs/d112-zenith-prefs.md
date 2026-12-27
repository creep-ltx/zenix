# D112: Zenith's look set by the user - global and per program, the MUI way, fast and lean

Revision 1, 2026-12-19, branch `d112-zenith-prefs`: the design before any code. Approved the same day by the main
session (delegated, docs/decisions.md: questions 1 and 2 as proposed, 3 to the partner; a step 0 first, section 7).
The partner's words (docs/decisions.md 2026-12-19, "Zenith customisable, the MUI way, fast and lean"): "When designing
Zenith UI, think customizability, think MUI (but fast and lean)." Approved as a direction: the user sets the look
(fonts per kind of text, spacing, frames, backgrounds, bar sizes and the like) globally and per program, as MUI's
preferences do; the kit stays small and fast (settings read once, no cost for programs that use the defaults, no
per-draw lookups). D108's open question (the top bar's height) becomes a user setting under it.

Facts marked *read* come from this branch's code; *proposed* is this note's design. No emulator was run for it.

## 1. In plain words

- Today a user can change Zenith's theme, accent colour, wallpaper, the text and fixed-width fonts with one size,
  the scale and the shadows (zenith-settings' Appearance). Everything else (how big the top bar is, how a button
  looks, how roomy lists are, a program's own fonts) is fixed by the theme or the code.
- After D112 the user can also set, **for all programs or for one program**: a font for each kind of text, the
  spacing, the room between list rows, how buttons, fields, lists and groups are framed (the theme's pictures, flat,
  a thin line, none), the scroll bars, every colour, and for the desktop as a whole the top bar's height and place
  (top or bottom) and the window title bars' height.
- All of it is plain `setting value` lines in the settings file Zenith already has. A program's own lines start with
  its name (`@zenith-mail font-ui go 11`). A setting nobody changed is simply not in the file, as in MUI.
- A program reads its look **once, when it starts**, in the same pass that reads the file today (it is read twice
  today: this design makes it once). Drawing never looks a setting up: every setting becomes one of the numbers and
  colours the kit already draws from. A change in the new program **Look** reaches every running program at once,
  through the theme broadcast Zenith already has; no program restarts.
- **Skins** (section 4.8, the partner's MorphOS scope): a folder of pictures over the theme can replace every part
  (buttons, fields, scroll bars, menus), the window borders, title bars and gadgets, and put gradients, patterns or
  pictures behind windows, groups, buttons, lists, the panel and menus. They are decoded and uploaded once by the
  session; a user with no skin pays nothing for them.
- A program that uses the defaults pays nothing it does not pay today: a few dozen bytes of the kit's data, no
  extra file, no extra drawing work.

## 2. What exists today (*read*)

### 2.1 Where the look comes from

| Layer | Where | What it sets |
|---|---|---|
| The kit's rule | display/zt/theme.c:472-500 (D108 steps 1-2) | every font role's size from one text size `F`; the step `s` and from it `unit`, `control`, `row`, `pad`, `gap`, `scrollbar`, `margin`, `bar`, `status` |
| The theme | display/zt/themes/NAME/theme (made by tools/mkthemes.py), `pack.1x` (its pictures decoded ahead), `~/.config/zenith/themes/NAME` before `/usr/share/themes/NAME` (theme.c:304-307) | 22 colours, the classic and terminal palettes, the editor's colours, the font faces, `radius`, the frame (`frame`, `title`, `corners`, `title-centre`, `title-pad`, `gadget`, `gadget-y`, `shadow`), the wallpaper, the icons, 52 nine-part pictures (buttons, fields, lists, groups, menus, checks, radios, scroll bars, sliders, tabs, rows, tooltips) |
| The settings | `~/.config/zenith/settings`, else `/etc/zenith` (theme.c:95-160 `zt_prefs_read`) | `theme`, `scale`, `drag`, `accent`, `shadows`, `wallpaper`, `font-ui NAME SIZE`, `font-mono NAME SIZE`, `start`; the clock's lines (display/zenith/zclock.c) |

A part the theme lacks (or a server without pictures) is drawn from colours: a fill and a one-pixel edge, from the
table `flat[]` (display/zt/zt.c:105-118); a part with no flat colours draws nothing (zt.c:158-159).

### 2.2 How a change reaches running programs

zenith-settings writes the file (`zt_settings_lines`, theme.c:173-236: the lines whose first word is a key replaced,
the rest kept, written beside and renamed over) and sends the session SIGHUP (settings.c:447-456). The session
(display/zenith/zenith.c:443-470) reads the settings again, compares them with the ones it published (`prefs_seen`,
a `struct zt_prefs`), and on a difference publishes the theme again (`zt_theme_publish`: pictures from the pack or
the cache, then `DPY_WM_STYLE2`). The server answers every `DPY_WM_STYLE2` by telling every client (`EV_SCREEN` with
`DPYS_THEME`, display/proto.h:216-221, 731) and drawing every window again; every kit program then calls `zt_reload`
(zt.c:1779-1782, 1661-1682): the theme and the settings read again, every window measured and laid out again. So
**the live broadcast already exists**; D112 only has to make the session notice look lines and send it.

### 2.3 Things found while reading (for the main session)

1. **The settings file is read several times.** Every kit program reads it twice at start: `zt_settings` (theme.c:164,
   called by `zt_theme_read` to learn the theme's name) and `zt_prefs_read` again inside `zt_theme_read` (theme.c:452).
   The session reads it two more times on its own (zenith.c:420-441 for `drag`, zclock.c:386 for the clock). D112's
   reader replaces these with one read.
2. **Two rules for the system's file.** `zt_prefs_read` takes the user's file *or* `/etc/zenith`, whole (the first one
   found, theme.c:105-158); the clock's reader and docs/man/zenith.txt say "each line the user's, else the
   system's" (zclock.c:386-401). As soon as Settings writes anything, the system's theme, fonts and accent no longer
   apply. D112 makes it one rule: per line (section 4.2).
3. **`struct zt_theme` grew although D74 froze its size.** docs/frozen-interfaces.md's D74 item: the structs "grow
   only at their end and only where the kit allocates them; `zt_theme` and `zt_prefs` keep their size". Programs
   allocate `struct zt_theme` themselves (zenith.c:396 on the stack, settings.c:279, ztgallery.c:734), and D108 step 2
   added `margin`, `bar`, `status` at its end (`__zl_abi_6`). Every program in the tree was rebuilt, so nothing broke
   here; a program built with the developer kit before `__zl_abi_6` that declares its own `struct zt_theme` and calls
   `zt_theme_read` would have 6 bytes written past it. D112 therefore puts **nothing** new into `zt_theme` or
   `zt_prefs` (section 5); whether D108's growth stays (and the frozen list says so) is the main session's call.

## 3. What MUI does, and what Zenith takes from it

From MUI's public documentation, the knowledge base's black-box notes (`amiga/mui-38-prefs-format.md`,
`amiga/mui-38-default-settings.md`, `amiga/mui-identity-per-program.md`) and OpenMUI's own prefs program
(Zune68 branch `lean`: workbench/prefs/Zune/ pages, workbench/libs/muimaster/prefs.h's `struct ZunePrefsNew`). No MUI
binary or MUI settings file was read for this note.

- **Global settings plus one file per program**: `ENVARC:MUI/«Global».prefs` and `<BASE>.<n>.prefs`; a program's
  file overrides the global one item by item. **Only settings that differ from the default are written** (a file
  with nothing changed is 34 bytes). Read when the application starts.
- **Per class, not per widget**: fonts for each kind of text (normal, list, tiny, fixed, title, big, button), a frame
  spec for each kind of gadget (button, string, list, read-only list, text field, group, slider, gauge, ...),
  a background spec for each (a pen, a pattern, a brush or a picture), the window's inner spacing and the groups'
  spacing, the list's line spacing, the cycle gadget's popup, the scroll bars' look and arrangement, the strings'
  colours, bubble help delays, keys, drag and drop.
- **A prefs program** with pages per class, a small sample on each page, and Test / Use / Save; it can edit the
  global settings or one program's.

What Zenith takes: the layering (global, then per program, only differences stored), the per-class settings, the
prefs program with a sample and a program chooser. What it leaves: arbitrary brushes and image classes per gadget
(memory in the server for each, a decode at every start), the dozens of frame types (Zenith's frames are the theme's
pictures; a few kit-drawn styles cover the rest), a separate font for every class (Zenith's font roles are fixed:
section 5), Test/Use/Save (Zenith's Settings applies at once and has Undo: one system, one way).

## 4. Design

### 4.1 What is settable (*proposed*, in priority order)

Every line is optional; absent means "the default", which is the kit's rule of D108 applied to the theme. A *size*
is in lines (fonts) or pixels at 1x (spacing, heights), multiplied by the scale as today. **G** = global only (drawn
by the session or the server for all programs), **P** = may also be set per program.

**Tier A: the first steps (the partner's own words: fonts, spacing, bar sizes)**

| Line | Values (default first) | | Becomes |
|---|---|---|---|
| `font-ui NAME SIZE` | exists | P | `F`, from which every size follows (D108) |
| `font-mono NAME SIZE` | exists | P | the fixed-width font |
| `font-bold`, `font-title`, `font-head`, `font-small`, `font-italic` `NAME [SIZE]` | the theme's face, D108's size | P | that role's face and, if given, its size (else the rule's: head 9/7 F, small F - (F+3)/7) |
| `spacing N` | `0`, -2..+4 | P | the step `s` = the rule's `s` + N (at least 1): gaps, pads, margins, bars, controls all follow |
| `row-spacing N` | `0`, 0..8 | P | extra lines in a list's, a table's and a menu's row (MUI's list line spacing) |
| `panel-height auto\|N` | `auto` (D108: `control + 1`, 21 at 14 lines, 17 at 11) | G | the top bar's height; at least the UI font + 2 |
| `panel-position top\|bottom` | `top` | G | where the bar is; menus open towards the screen |
| `panel-buttons fit\|fixed` | `fit` (D108: as wide as their titles, 16s-30s) | G | a window's button on the bar |
| `title-height auto\|N` | `auto` (D108 step 4: title font + s + 4, 22 at 14 lines) | G | the window title bars (the frame picture stretched, section 4.6) |
| `colour-ROLE #RRGGBB` | the theme's | P | one of the 22 colours (`colour-window`, `colour-text`, `colour-select`, ...); `accent` keeps its line |

**Tier B: frames, buttons, lists, scroll bars (planned, section 7 steps 4 and 9)**

| Line | Values | | Becomes |
|---|---|---|---|
| `button-style picture\|flat\|line\|plain` | `picture` | P | buttons: the theme's (or the skin's) pictures; a fill and an edge (today's fallback); only an edge on the window's colour; nothing until the pointer is over it (toolbar style) |
| `frame-field`, `frame-list`, `frame-group` `picture\|flat\|line\|none` | `picture` | P | the same choice for fields, lists and groups (cards) |
| `scrollbar N` | the rule's (F - 2, at least 10) | P | the scroll bars' width, 6..32 |
| `scrollbar-style picture\|flat\|thin` | `picture` | P | `thin`: no track, the thumb alone |
| `slider-style`, `menu-style`, `tab-style` `picture\|flat\|line` | `picture` | P (menus G) | the same choice for sliders, the panel's menus and tabs |
| `window-margin N` | the rule's (3s+1)/2 | P | a window's inside to its first widget (MUI's window spacing) |
| `group-gap N` | the rule's `s` | P | between widgets in a box (MUI's group spacing) |
| `menu-row N` | the rule's row | G | the panel's menus' rows |
| `list-stripes yes\|no` | `no` | P | every second row of a list or a table a shade darker |

**Tier C: MorphOS depth, everything customisable (planned, section 7 steps 5-8 and 10; the partner 2026-12-19)**

| Line | Values | | Becomes |
|---|---|---|---|
| `background-CLASS theme\|#RRGGBB\|gradient #RRGGBB #RRGGBB [down\|across]\|pattern FILE\|picture FILE [fill\|centre\|tile]` for CLASS `window`, `group`, `button`, `list`, `field`, `panel`, `menu` | `theme` | G for pictures, P for colours and gradients (4.8) | a class's background; a gradient or a picture is made once into a named image by the session (4.8) |
| `skin NAME` | none | G | a skin folder over the theme: any part's picture, the window decorations, backgrounds (section 4.8) |
| `title-height auto\|N`, `title-align centre\|left`, `gadgets right\|left`, `gadget-gap N` | the theme's (or the skin's) | G | the title bar's height, the title's place, the gadgets' side and spacing |
| `border N` | the theme's frame | G | the window border's width (1-16, sides and bottom; the frame picture's edges stretched) |
| `tooltip-delay N` | tenths | P | when the kit grows tooltips |

Not settable, on purpose: the font roles' number (fixed, section 5), the window decorations per program (the frame
is the window manager's, one for all: a per-program frame would be a server change and a frame picture per program),
a cycle gadget's popup (the kit has none: segments and radios; when one is added its style line comes with it, as
`cycle-style`).

### 4.2 Storage (*proposed*)

- **One file, as today**: `~/.config/zenith/settings` for the user, `/etc/zenith` for the system (the One-system
  convention: `setting value` lines, `#` comments). The look's lines go into it beside the existing ones; Look and
  Settings write it through `zt_settings_lines`, which already replaces a key's lines and keeps the rest.
- **Per program: lines that start with `@NAME`**, NAME the name the program gives `zt_open` (`zenith-mail`,
  `zenith-edit`, a third-party program's own):
  ```
  font-ui go 12
  spacing -1
  @zenith-edit font-ui go 11
  @zenith-edit row-spacing 0
  @zenith-mail button-style plain
  ```
  Why not a file per program, as MUI does: every program would try to open a file at start that almost never exists
  (a failed open and a path lookup each start), and Look would scan a folder to know which programs have their own
  look. In one file the per-program lines cost one string compare per line for programs that skip them, and
  `zt_settings_lines` with the key `@zenith-mail` removes a program's whole look (its "follow the global look").
  The file's read limit grows from 8 KB to 16 KB (`zslurp`'s limit, theme.c:113): about 300 lines.
- **Layers, per line, later wins**: the kit's rule; the theme's own look lines (section 4.5); `/etc/zenith`'s global
  lines; the user's global lines; `/etc/zenith`'s `@NAME` lines; the user's `@NAME` lines. Per line, as the clock
  already reads and the manual already says (section 2.3 item 2): the system's file is read too, so an administrator's
  `/etc/zenith` keeps counting for what the user never set. The existing lines (`theme`, `accent`, ...) follow the same
  rule from then on.
- **Per theme (D123, *built* 2026-12-22, delegated: docs/decisions.md)**: the lines of what things look like (fonts
  `font-*`, colours `colour-*` and `accent`, backgrounds `background-*` and `wallpaper`, frames `button-style`,
  `frame-*`, `slider-style`, `menu-style`, `tab-style`, `scrollbar-style`, title bars `title-height`, `title-align`,
  `gadgets`, `window-gadgets`, and `scroll-arrows`) belong to the theme in use when they were set:
  ```
  theme wb13
  [daylight] font-ui go 18
  [daylight] accent #CC0000
  spacing 1
  ```
  `zt_settings_lines` files such a key or line under the theme in use (or the one the same write sets), and an older
  file's unscoped ones under the theme its `theme` line names, before replacing (display/zt/tscope.h,
  `ts_rewrite`). The reader takes a file's `[NAME]` lines of the theme being read after its lines without one (so
  they win), the other themes' not at all. Lines of how big or where (spacing, row spacing, scroll bar width,
  margins, gaps, the panel's lines, list stripes) stay for every theme; `@NAME` lines take no theme. An older
  program (built before D123) ignores `[NAME]` lines: it shows the theme's own fonts.
- **The parsed look lives in the kit's own data**, `struct zt_look zt_lk` (section 5): a few dozen bytes. Most lines
  are not kept at all: they are applied once, during `zt_theme_read`, to the numbers and colours of `zt_th` that the
  kit and every hand-drawn program already draw from (`control`, `row`, `pad`, `gap`, `margin`, `bar`, `scrollbar`,
  `col[]`, `font[]`).

### 4.3 Reading it once, with no cost per drawing (*proposed*)

- **One reader.** `zt_prefs_read` becomes the only parser of the file: one pass over the user's file and one over
  `/etc/zenith` (each read once, into one buffer freed at the end), filling `struct zt_prefs` (its size unchanged) and
  `zt_lk` together. `zt_theme_read` asks it once and passes the theme's name on, instead of reading the file twice.
  The session's drag and clock readers use the same pass (they are in the same process: one read instead of three).
  A program that knows its name (`zt_open`'s `prog`) keeps only its own `@` lines; other `@` lines are skipped after
  one compare.
- **No lookups when drawing.** Fonts, spacing, rows, margins, scroll bar widths and colours are written into `zt_th`
  before the fonts are loaded; drawing reads `zt_th` exactly as now.
- **Frame and button styles with no new branch in `zt_part`.** `zt_part` (zt.c:137-162) already draws a part without
  a published picture from `flat[]`, and draws nothing when `flat[]` has no colours. A style is applied at load:
  `flat` marks those parts "not published" (their ids 0, as a missing part is today); `line` and `plain` give them
  other `flat[]` colours (`line`: the window's colour inside the edge; `plain`: no edge and no fill for the normal
  state, the hover state's colours kept); `none` gives them none. For that `flat[]` becomes a writable copy in the kit's
  data (52 x 2 bytes) made from the constant table at each load. The drawing path is the same instructions as today.
- **Start cost for a program with the defaults**: the same file reads as today minus one (the user's file once, not
  twice; `/etc/zenith` once, a failed open where it does not exist), a parse of a few hundred bytes with the keys
  found by their first letter, no new file opened, no new picture, no new request to the server. Target: under 1 ms
  on the stock A1200's 68020 for a file of 30 lines, measured with the kit's profile (`ZT_PROFILE`'s theme read,
  `kprof[5]`) on the A1200, never from FS-UAE.
- **Memory**: `zt_lk` (about 40 bytes) and the `flat[]` copy (104 bytes) in each Zenith program's data; the parser's
  code is in the shared `/lib/libzt.1` (D13: once for the whole system).

### 4.4 Live changes (*proposed*)

- Look (and Settings) write the file and send the session SIGHUP, as today.
- The session's reader also adds up a 32-bit check of the look's lines it read (`zt_lk.sum`, every look line's bytes,
  the `@` lines included). In `settings_again` (zenith.c:448-470): when `zt_prefs` changed, it publishes the theme as
  today; when only the look's sum changed, it **sends `DPY_WM_STYLE2` again with the style it has** (no picture read,
  no upload; a `title-height` change first stretches the frame picture again, section 4.6), and the server tells every
  client `DPYS_THEME` as for any style. Every kit program re-reads the file in `zt_reload` and lays its windows out
  again. Panel lines are the session's own: it places its bar again (`DPY_WM_PLACE`) and draws it.
- So a change made in Look shows in every open program within one theme broadcast; a program whose look did not
  change still lays out again (one pass over its widgets; measured today as part of a theme switch).
- No new message, no new event code, no server change.

### 4.5 Themes carry look lines (*proposed*)

A theme may name its own defaults with the same lines (Heritage, Workbench-like, could say `button-style picture`,
`spacing -1`, `panel-height 15`). The theme file gets a first line `format 2`: "this file may carry look lines". An
older kit reading a format-2 theme skips the lines it does not know (theme.c:328-425 already ignores unknown words);
a newer kit reading a theme without `format` takes it as format 1 (no look lines). The user's lines always win over
the theme's. tools/mkthemes.py writes `format 2` and (at first) no look lines: the three themes look as after D108.

### 4.6 The panel and the title bars (D108 steps 3-4 folded in)

- **D108 step 3, the panel**, is built as D108 section 8 says (21 at 14 lines, menu titles 3s apart, window buttons as
  wide as their titles, menus' rows `row` and side room 2s, the clock and the name in the UI font), with its numbers
  from the lines above instead of constants: `panel-height` (`auto` is D108's `control + 1`), `panel-position`,
  `panel-buttons`, `menu-row`. D108's question 3 ("as thin as Workbench's screen title bar?") becomes a setting; what
  the partner answers is its default (question 1 below).
- **A bar at the bottom**: the session places its bar window at `dpy_h - panel_h` (`DPY_WM_PLACE`, as today at 0),
  opens menus and the clock's calendar upwards, and moves the area windows are placed and zoomed in. Where the session
  and the server keep that area is to be read before building (the zoom gadget's rule); if it is the server's, the
  bottom position waits (no server change in this design) and only the height ships.
- **D108 step 4, the title bars**: mkthemes.py's frames with the 22-pixel band and the `title-band Y0 Y1` line, the
  band's rows repeated or dropped at publish (client side, before upload) to reach `title-height` (`auto`: the title
  font + s + 4). The server gets the same `struct dpystyle2` with other numbers in their frozen ranges (`top`, `title`,
  `gady`, all at most 64).

### 4.7 The prefs program: Look (*proposed*)

**Its own program, `zenith-look`**, in the launcher as "Look", started from Settings' Appearance pane by a button
"More look settings", and from the session's keys by a new action `look` (the focused window's program chosen in it;
the session knows a window's program by its process, as Settings finds the session by `sys_procinfo`). Its own
program because it is loaded only when used (Settings, 68 KB today, does not grow), it is MUI's model (a prefs program
that edits the global look or one program's), and `zenith-look NAME` opens it on one program. Question 2 asks the
partner.

The window at 640 x 256 (11-line text, `s` 3: controls 16, rows 14, bars 19, status 12; the window about 620 x 220):

```
+-------------------------------------------------------------------------+
| For: [ All programs        ]  [Choose...]                               |  one bar
|-------------+-----------------------------------------------------------|
| Text        | Text size        [ 11 ]  [-] [+]                         |
| Spacing     | Normal text      [ Go          ] [ 11 ]                  |
| Frames      | Buttons, titles  [ Go Medium   ] [auto]                  |  the category's rows
| Lists       | Headings         [ Go Medium   ] [auto]                  |  (they scroll)
| Colours     | Small print      [ Go          ] [auto]                  |
| Windows     | Fixed width      [ Go Mono     ] [ 11 ]                  |
| Top bar     |-----------------------------------------------------------|
| Programs    | [Button] [Default]  [field______]  [x] Check   | row 1   ^|  the sample, in the look
|             |                                                | row 2   #|  being edited
|-------------+-----------------------------------------------------------|
| Applied to every program.                       [Undo] [Defaults]      |  status
+-------------------------------------------------------------------------+
```

- **Categories** (Tier A first; B and C rows appear as they are built): *Text* (the text size, a face and a size for
  each role), *Spacing* (spacing, window margin, group gap), *Frames* (buttons, fields, lists, groups), *Lists* (row
  spacing, scroll bar width and style), *Colours* (the 22 roles as swatches, each with the theme's colour and a
  "theme's" choice), *Windows* (title bar height; tier C's title place and gadgets), *Top bar* (height, place,
  buttons, menu rows), *Programs* (the programs that have a look of their own: open one, or remove its look).
- **For**: "All programs" or one program; Choose lists the running Zenith programs first, then the installed ones
  (`/usr/share/zenith/apps/*.app`). With one program chosen, the global-only rows (Windows, Top bar) are hidden and
  every row says whether it is the program's own value or follows the global one ("all programs" in the dim colour);
  Defaults then removes that program's lines.
- **The live preview** is twofold: every change is applied at once to every running program (Settings' convention:
  applied and kept, Undo puts back the file as the window found it); and the sample strip at the bottom is the kit's
  own widgets in Look's own window, which follows the look being edited: while one program is chosen, Look takes that
  program's `@` lines as its own (`zt_look_as`, section 5), so the sample shows exactly what that program will look
  like, even when it is not running.
- Keys: the One-system set (`~/.config/zenith-look/keys`, `-K`, `?`/F1, Esc, `q`), typed letters search the rows as in
  Settings. `--help`, `--version`, a usage line with status 2.

### 4.8 Skins: pictures for everything, MorphOS depth (*proposed*; the partner 2026-12-19)

The partner: "MUI as in MorphOS, where EVERYTHING is customizable, even the window borders." A **skin** is a folder
of pictures and lines laid over the theme: whatever it holds replaces the theme's, whatever it lacks stays the
theme's. The cost rule holds: without a `skin` line and without picture backgrounds nothing below is read, decoded
or uploaded.

- **The folder**: `~/.config/zenith/skins/NAME/` before `/usr/share/zenith/skins/NAME/` (as themes:
  theme.c's `~/.config/zenith/themes/` before `/usr/share/themes/`). Chosen with `skin NAME` (a global line);
  `skin none` or no line: the theme alone.
- **What it holds**:
  - `skin`: a text file of `setting value` lines: the theme file's frame lines (`frame L T R B`, `title N`,
    `title-band Y0 Y1`, `corners`, `title-centre`, `title-pad`, `gadget close|min|zoom left|right X`, `gadget-y`,
    `shadow`, `inset PART L T R B`, `outset PART N`) and any look line of 4.1 (its defaults, under the user's lines:
    layer order kit rule, theme, skin, system, user, `@NAME`).
  - Pictures under the part names the kit already knows (`frame-active.png`, `gad-close-n.png` ...,
    `button-normal.png`, `field-focus.png`, `scroll-thumb.png`, `slider-knob.png`, `menu.png`, `tab-active.png`, every
    `zt_partname`): each one there replaces the theme's for every program.
  - New decoration pictures, all optional: `title-active.png`, `title-inactive.png` (the title bar's band, laid into
    the frame picture before upload, 4.6), `border-active.png`/`border-inactive.png` (the sides and bottom), and the
    backgrounds `bg-window.png`, `bg-group.png`, `bg-button.png`, `bg-list.png`, `bg-panel.png`, `bg-menu.png` (a
    `background-CLASS picture` line names which and how: fill, centre, tile).
  - 8-bit RGBA PNG, as the themes' (the MorphOS skins' `.mim` pictures are PNG too, knowledge base
    `amiga/morphos-mui-themes.md`: an importer could take theirs later; not planned).
- **Made once, cached**: the session (the window manager) decodes a skin's pictures when it publishes, as it does a
  theme's, through the same path: the pack (`pack.1x`, made by a host tool for skins that ship, as
  tools/mkthemes.py's `write_pack`) or the cache `~/.cache/zenith/NAME.1x` (theme.c `ztc_*`), whose stamp then also
  covers the skin folder's files. A gradient (`background-CLASS gradient A B down|across`) is drawn once by the
  session into a small picture (16 x 256 down, 256 x 16 across) and stretched by the server (`O_NINE`, insets 0);
  a pattern is made a tile of at least 128 x 128 (`zt_tile_px`, as the wallpaper's).
- **Uploaded and named once**: the session uploads every picture once and names it (`DPY_IMAGE_NAME`): the parts
  under their existing names `zt/PART` (so every program, even an old one, draws the skin's buttons without knowing
  skins exist), the backgrounds as `zt/bg-CLASS` (new names: the image names are free text, no claim). Programs find
  a name when they first draw it (`partid`, zt.c), as now.
- **Window decorations need no protocol change** for what is listed here: `struct dpystyle2` already carries the frame
  pictures (active, inactive) drawn as a nine-part picture, the borders' widths (`left`, `right`, `top`, `bottom`,
  0-64), the title bar's height, the corners, nine gadget pictures and their places (`gad[9]`, `gadx[3]`), the title's
  colours and font. A title bar picture or gradient and border pictures are composed by the session into the frame
  picture before upload. **Flagged, additive, only if a skin needs them (claimed in docs/claims.md when built):** a
  `struct dpystyle2` flag bit `DS2_TILE` 2 (the frame picture's top and side middles repeated, not stretched: a
  patterned title bar at any width) and a longer `struct dpystyle2` (its `size` grows; an older server takes the first
  `DPYSTYLE2_FIRST` bytes) with more gadgets (iconify, depth) and a title text shadow colour. Neither is needed for
  the first skin steps.
- **Backgrounds in the kit, no lookup per draw**: at the theme's load the kit notes, for each class, whether it has a
  background picture (a byte per class in `zt_lk`, found by name once). Where it fills a background today
  (`zt_fill` of the window's, a group's, a list's colour) it draws the named image instead when the byte says so: one
  byte tested, the same as a style. Per program (`@NAME background-window ...`): colours and gradients only; a
  picture per program would be one more upload for one program, so its pictures are the skin's (global).
- **Memory**: each picture is held once, in the display server (fast RAM), counted against the session's `imgmax`
  (`DPY_CAPS`). Look says a skin's size before it is chosen (its pictures' pixels x 4 bytes).

### 4.8.1 A theme is one folder anyone can make and share (*proposed*; the partner 2026-12-19)

The partner confirmed: ZT stays Zenith's own fast, lean kit, grown until everything is customisable, so users make
themes, window borders included, as on MorphOS. So a skin and a theme are the same thing:

- **One folder** `NAME/` holds a `theme` file (format 2: the colours, the frame and gadget lines, every look line of
  4.1, the background lines) and the pictures under the part and decoration names of 4.8. A line `base OTHER` takes
  everything the folder does not say from another theme (a theme of three pictures and ten lines over Daylight is a
  whole theme). `skin NAME` (4.8) becomes the same as `theme NAME` with a base: one mechanism, not two.
- **Where**: `~/.local/share/zenith/themes/NAME/` (the user's, new: dropped in by hand or by a download),
  `~/.config/zenith/themes/NAME/` (today's place, still read), `/usr/share/themes/NAME/` (the system's and packages').
  A theme can also be a zpkg package installing into `/usr/share/themes/` (D22's format, no change).
- **Look saves and loads**: "Save as theme" writes the current look (the settings' look lines, the theme's name as
  `base`, the pictures the user chose copied in) into `~/.local/share/zenith/themes/NAME/`; "Load" lists the folders
  with a preview picture each (`preview.png`, optional; Look makes one by drawing its sample); "Share" is the folder
  itself (an archive of it, zenith-archive's job).
- **The three built-in themes are made in that same format** by tools/mkthemes.py (format 2, their look lines
  written out), so they are the examples a user copies.
- **Checked on load, never trusted**: every line's value is range-checked as today's reader does (theme.c's "a
  hostile theme's numbers kept sane"); a picture that is missing, not a PNG, too big (over 2048 pixels a side or the
  server's image budget) or of the wrong size for its part is left out and that part drawn from the colours; a `base`
  chain is followed at most 4 deep and never in a loop; a theme folder that cannot be read leaves Daylight's colours
  (as now). The session never ends because of a theme: a publish that fails keeps the theme it had.
- **A user guide**, "Making a Zenith theme" (`docs/zenith-themes.md`, installed as `/usr/share/doc/zenith/themes.md`,
  and a manual page `docs/man/zenith-theme.txt`, section 5 style): the folder, every line with its values, every
  picture's name and how it is stretched (nine-part insets, the title band), backgrounds, a worked example (a
  theme of a few lines over Daylight, then one with its own window borders), how to install, share and package one.

### 4.9 The model followed: MUI's, as OpenMUI's clean-room notes describe it (*read*)

The coordinator's instruction (2026-12-19): ZT's settings follow a proven model, MUI's, taken as ideas from OpenMUI's
clean-room notes and design documents (Zune68 branch `lean`: docs/lean/settings-mui38.md, the knowledge base's
`amiga/mui-38-prefs-format.md`, `mui-38-default-settings.md`, `mui-38-frame-thickness.md`, `morphos-mui-themes.md`).
No OpenMUI code goes into Zenix (another base and licence); ZT's own format stays text lines.

| MUI (from those notes) | ZT (this design) |
|---|---|
| `ENVARC:MUI/«Global».prefs` and one file per program `<BASE>.<n>.prefs`, an item there overriding the global one | the one settings file's global lines and its `@NAME` lines (4.2); the system's `/etc/zenith` under the user's |
| only the settings that differ from the default are written | the same: a line exists only when set; Look's Defaults removes lines |
| Use (`ENV:`, this session) and Save (`ENVARC:`, kept) | applied at once and kept, with Undo (Settings' way, 4.7) |
| a **frame spec** per class: type, state, the inner spacing left, right, top, bottom ("202211") | `frame-CLASS STYLE [L R T B]`: the style of 4.1 and, optional, the class's inner spacing in pixels at 1x (the kit's pad otherwise); classes button, field, list, group, slider, cycle, menu, panel, tab |
| an **image spec** for backgrounds: a pen (`2:`), a pattern of two pens (`0:`), a picture file or class (`3:`, `4:`, `5:`), a gradient (`7:` with its direction) | `background-CLASS`: `#RRGGBB` (or a colour role's name: `window`, `select` ...), `gradient A B down\|across`, `pattern FILE`, `picture FILE fill\|centre\|tile`; the kit's built-in "two colours" pattern: `dither A B` (MUI's halfshine look, drawn as a 2 x 2 tile) |
| fonts per kind of text (normal, list, tiny, fixed, title, big, button) | the seven font roles (fixed, section 5); a list's text is `ui`, a button's `bold` |
| window and group spacing, list line spacing, cycle popup position, scroll bar type and arrangement | `window-margin`, `group-gap`, `row-spacing`, `cycle-style` (when the kit has one), `scrollbar-style` and `scrollbar-arrows none\|end\|split` (later: the kit draws no arrows yet) |
| frame thickness auto/thick/thin | follows the scale (the kit's step) |
| MorphOS skins: PNG pictures (`.mim`) per gadget and frame, gradients | skins (4.8): PNG pictures under the part names, gradients drawn once |

**Later idea, not planned:** a bridge for ZINE (D57/D88) that writes OpenMUI's settings from Look's, so MUI programs run
under ZINE take Zenith's fonts, colours, spacing and frames (OpenMUI reads MUI 3.8's prefs format, its notes say:
the bridge would write `ENV:zune/global.prefs` for the guest). It would live in ZINE's tools, read the settings file,
and need nothing from the kit.

## 5. Interfaces (*proposed*; checked against docs/frozen-interfaces.md)

- **libzt, additive only** (new export slots appended to display/zt/libzt.exports, `__zl_abi_7`):
  - `extern struct zt_look zt_lk;` the look in use: allocated by the kit, so it may grow at its end (the D74 rule);
    programs only read it. Its fields: `size`; `sum` (the check of section 4.4); `spacing`, `rowsp`; `bstyle`,
    `fstyle[3]` (field, list, group), `sstyle` (the scroll bars); for the session `panel_h`, `panel_pos`,
    `panel_btn`, `menu_row`, `title_h`. Programs never need it to get the look: it is applied into `zt_th`. It is there
    for Look and the session.
  - `int zt_look_as(const char *prog);` the look of `prog` (0: the global one) from the next `zt_reload` on: Look's
    sample. Nothing else changes for the program.
  - No new function for writing: `zt_settings_lines` already replaces or removes a key's lines (the key
    `@zenith-mail font-ui` replaces that one line; the key `@zenith-mail` removes the program's look).
- **Frozen and therefore not touched**: `struct zt_theme` and `struct zt_prefs` keep their layouts and sizes (section
  2.3 item 3); the font roles `ZF_*` and `ZF_N` (an array of `ZF_N` is inside `zt_theme`: a new role would change its
  layout, a `/lib/libzt.2`); `zt_part`'s and every export's meaning; the part names. `zt_prefs_read` keeps its meaning
  (the user's settings, else the system's) for the fields it has; that a line now comes from `/etc/zenith` when the
  user's file lacks it is the per-line rule of section 4.2, said in docs/man/zenith.txt.
- **The settings file** (`~/.config/zenith/settings`, `/etc/zenith`): grows by the lines of 4.1 and the `@NAME`
  prefix; not frozen yet, frozen when the package zenith first ships (as the D70 stage 12 item says).
- **The theme file**: `format 2` and the look lines (section 4.5); not frozen yet, as D70 stages 4-5 say.
- **The display server and protocol: untouched.** `DPY_WM_STYLE2` sent again with values in its frozen ranges,
  `DPY_WM_PLACE` as today. **The kernel: untouched.** **docs/claims.md: no new number** (no system call, message,
  port or event code).
- **Old programs** (built against `__zl_abi_6`) get the whole look with no rebuild: fonts, spacing, colours and frames
  are applied inside `/lib/libzt.1` to the values they already read.

## 6. Sizes (*proposed*, 68k, to be measured in each step's commit)

| Part | Growth |
|---|---|
| `/lib/libzt.1` (98,536 bytes after D108 step 2) | the reader and the lines about 1.5 KB, the styles 0.5 KB, `zt_look_as` 0.1 KB: under 2.5 KB of shared code |
| each Zenith program's data | `zt_lk` about 40 bytes, the `flat[]` copy 104 bytes |
| `zenith` (64,120 bytes) | D108 steps 3-4 as D108 estimated (under 300 bytes) plus the bottom position, the sum and the style resend: under 1.2 KB |
| `zenith-look` (new) | 20-28 KB `.zx` (Settings' 68 KB holds eleven panes, the keyring and the screen modes; Look is one kind of row); on disk only, loaded when opened |
| backgrounds, skins | in the server only when chosen: a gradient 16 KB (16 x 256 x 4), a pattern tile 64 KB at most (128 x 128 x 4), a skin's pictures their pixels x 4 (Look says it); the session's code for them about 2 KB, the kit's background byte test about 0.3 KB |

## 7. The order of work (small steps, each visible on its own; my hours)

Reordered 2026-12-19 for the partner's MorphOS scope (decisions.md): the steps keep something visible in each, the
cheap settings first, then the pictures.

0. **`struct zt_theme` back at its frozen size** (section 2.3 item 3): D108's `margin`, `bar`, `status` into `zt_lk`,
   `__zl_abi_7`, the library keeping the three values after `zt_th` for programs built against `__zl_abi_6`. (1 h)
1. **One reader, the per-line rule, `zt_lk`, the session's check; `spacing`, `row-spacing`, the font roles' lines,
   `@NAME` lines.** (5 h)
2. **The panel (D108 step 3) with `panel-height`, `panel-buttons`, `menu-row`.** (3 h)
3. **Colours per role** (`colour-ROLE`, global and per program). (2 h)
4. **Frames and buttons (`button-style`, `frame-*`), scroll bars (`scrollbar`, `scrollbar-style`),
   `window-margin`, `group-gap`.** (3 h)
5. **Title bars (D108 step 4) with `title-height`, `title-align`, `gadgets`, `border`.** (5 h)
6. **The panel at the bottom** (`panel-position`; the session's placing area, the menus and the clock's calendar
   upwards). (3 h)
7. **Backgrounds: gradients and patterns** (`background-CLASS`, the session's made-once pictures, the kit's byte per
   class) for windows, groups, buttons, lists, the panel and menus. (5 h)
8. **Themes as folders anyone makes** (sections 4.8, 4.8.1): `base`, the user's themes folder, parts and decorations
   replaced, the checks on load, the pack and cache; the three built-in themes in format 2; one sample theme over
   Daylight with its own borders made by a host tool; the user guide "Making a Zenith theme" and its manual page.
   (8 h)
9. **The rest of tier B**: `slider-style`, `menu-style`, `tab-style`, `list-stripes`. (2 h)
10. **`zenith-look`** (4.7) with every category, Themes among them (each theme's preview and size; Save as theme,
   Load); Settings' button,
   the session's `look` action; its manual page, docs/commands.md, docs/features.md. (12 h)
11. **The cheaper resend** (4.4: `DPY_WM_STYLE2` again without uploads when only look lines changed) and the start
   cost measured on the A1200. (2 h)
12. **The pictures for the partner** and the developer guide's section on the look and skins. (1 h)

About 50 hours. The additive protocol items of 4.8 are built only if a skin needs them, each flagged then.

**Tests** (each step's in its commit; FS-UAE fast mode; no speed claims from it):

- zt-test: a ztgallery scene per step with a settings file carrying look lines; the widgets' rectangles read through
  the kit's EV_UI description (display/proto.h's WS_UI line format) and compared with tools/ztmodel.py, which gets
  the same formulas (spacing, row spacing, the styles' colours), not new constants; a `@ztgallery` line that applies
  and a `@other` line that does not; the per-line rule (a line only in `/etc/zenith` applies, the user's wins).
- zsession-test: the panel's height and place for `auto`, a number and `bottom`; the title bar's height in a frame
  grab; the live path: a look line written and SIGHUP sent while a program runs, the program's layout changed without
  a restart, and the session's log saying "style sent again" (no pictures uploaded).
- zlook-test (new, with step 6): every category's rows; a change written as the right line (and `@NAME` lines for one
  program); Undo puts the file back byte for byte; Defaults removes a program's lines and only them; the sample follows
  `zt_look_as`.
- Start cost: the kit's profile (`ZT_PROFILE`) before and after on the stock A1200, with an empty and a 30-line file
  (the target, under 1 ms, judged there).

## 8. Decided here (delegated) and what it changes

- One file with `@NAME` lines rather than a file per program (section 4.2: no failed open at each start).
- Per-line layering of the user's and the system's file for every line (section 2.3 item 2: one rule, the one the
  manual states).
- No new font role and no growth of `zt_theme`/`zt_prefs`; the look in a kit-owned `zt_lk`.
- Look applies at once with Undo (Settings' way), not MUI's Test/Use/Save.
- `spacing` is a setting with its default at D108's compact look: this replaces the 2026-12-19 delegated decision "one
  compact look for everyone, no density setting" (docs/decisions.md), as the partner's later direction asks; the main
  session records it with this note's approval.

## 9. Questions for the partner

1. **The top bar's default.** It can now be set to any height, at the top or the bottom. What should a new user get:
   thin like Workbench's screen title bar (one line of text, about 15 pixels on a 640 x 256 screen), or a little
   roomier (about 17 there, 21 on a bigger screen)? (Proposed: the roomier one, at the top.)
2. **Where the look is set.** A program of its own, "Look", with a button to it in Settings' Appearance page (like
   MUI's settings program, and it can open on one program), or only as more pages inside Settings? (Proposed: its own
   program.)
3. **Patterns.** MUI lets you put picture patterns behind windows and groups. Zenith can do plain colours for
   everything at no cost; patterns cost a little memory and drawing time. Worth having, or are colours enough?
   (Proposed: colours now; patterns only if you want them after seeing the rest.) **Answered by the partner
   (2026-12-19): yes, and more: "MUI as in MorphOS, where EVERYTHING is customizable, even the window borders"
   (tier C and section 4.8).**

## 10. Every program made of ZT classes (the partner's rule, 2026-12-19)

The partner's rule (docs/decisions.md on main, 2026-12-19): every Zenith program's interface is made of ZT classes;
only content areas (a web page, a picture, terminal text, a canvas) are drawn by hand, inside a ZT class meant for
that. It is also what makes the look reach every program: a setting changes the kit's classes, so a hand-drawn bar
never follows it.

### 10.1 The build check (*built*, step 1 of this section)

`tools/zt-draw-check.py` (host test `zt-draw-check`, in tools/check.sh's host list) finds every function of a Zenith
program that calls a drawing function directly (`zt_fill`, `zt_text`, `zt_text_fit`, `zt_part`, `zt_icon_draw`,
`dpy_rtext`, `dpy_textf`, `dpy_fill`, `dpy_rfill`, `dpy_nine`, `dpy_image`, `dpy_box`) and compares the list with
`tools/zt-draw-allow.list`: `content` (a content area: stays), `todo` (interface still to convert). A function not
listed fails (new hand-drawn interface), a listed one that no longer draws fails too (the list stays true). Today
(*measured*, `--count`): 141 functions draw, 37 of them content, **104 to convert (389 calls)**; the todo entries go
to zero as the programs convert. Not counted: the kit itself (display/zt), the display server and drivers, the tests,
the classic desktop (zdesk).

### 10.2 The inventory (*read*, 2026-12-19; function names from the check's list)

| Program (file) | Hand-drawn interface today | Becomes (ZT class; **new** in bold) | Content that stays |
|---|---|---|---|
| Settings (settings/settings.c, 12 functions, 58 calls) | the sidebar (`draw_side`), each row: labels, spins, segments, sliders, swatches, toggles (`draw_row`, `spin`, `segs`, `slider`, `swatches`, `tri`), the pane's heading (`draw_content`), theme tiles (`theme_cards`), the font sample (`sample`) | LIST with icons and sections; LABEL, **SPIN**, SEGMENT, SLIDER, **SWATCH**, CHECK in HBOX rows; HEAD; **CARD** in a GRID for theme tiles; LABEL in the sample's fonts | none |
| Files (zfiles/main.c, 9 / 44) | the path bar and crumbs (`draw_bar`, `tri`), Places (`draw_side`), the icon and list views (`draw_view`, `draw_cell`, `icon_at`, `view_scrolled`), the status line (`draw_stat`) | **TOOLBAR** with **CRUMBS** and a FIELD; LIST with icons and sections; GRID of icon cells and TABLE; **STATUS** | none |
| Editor (edit/edit.c, 6 / 30 todo) | tabs (`draw_tabs`), the find bar (`draw_bar`), the output pane (`draw_out`), the overlay (`draw_overlay`), the scroll bar (`draw_sbar`), the status line (`draw_status`) | **DOCTABS** (tabs with a close mark), the kit's INFOBAR-like find bar of FIELDs and BUTTONs, a **TEXTVIEW** for the output, a menu card (10.3's **MENU**), SCROLL, STATUS | the text (`draw_row`, `draw_text`) in a CANVAS |
| Terminal (term/zterm.c, 1 / 3) | the tab bar (`bar_draw`) | DOCTABS | the cells (`shape`, `run_flush`, `m_cell`, `margins`, `redraw_all`) in a CANVAS |
| Viewer (zview/zview.c, 3 / 29) | the bottom bar's buttons and their glyphs (`draw_status`, `glyph`), the info pane (`draw_info`) | TOOLBAR of BUTTONs with icons; a TABLE of name/value pairs (or a **PROPS** list) | the picture (`draw_area`, `draw_tile`) in a CANVAS |
| Calendar (zcal/zcal.c, 3 / 27) | the month and week grids (`paint_month`, `paint_week`, `text_in`) | **MONTH** (a month grid of day cells with up to N event lines, shared with the clock's pop-up) and **WEEK** (hour rows) | none |
| The session (zenith/panel.c, cal.c, 15 / 43) | the panel (`panel_draw`, `panel_tick`), its menus (`box`, `draw_item`, `tick`), the clock's calendar pop-up (`draw_all` ... `draw_events`) | **BAR** (the panel: a row of menu titles, BUTTONs and a clock LABEL), **MENU** (a pop-up card of items with marks, keys and sub-menus: also the kit's More menu of D108 step 7), MONTH | the wallpaper (`desk_draw`) |
| IRC (zirc/zirc.c, 5 / 21) | the networks tree (`draw_tree`, `tree_row`), the members list (`draw_members`), the topic (`draw_topic`), the layout (`lay`) | **TREE** (rows with levels, a fold mark, counts), LIST, LABEL; HBOX with a **SPLIT** (a dragged divider) | the chat (`draw_chat`) in a CANVAS |
| Mail (zmail/zmail.c, zmcomp.c, 2 / 13) | the reader's header block and its chips (`paint_reader`), the attachment chips (`paint_att`) | **PROPS** (header names and values), **CHIP** (a small rounded label with an optional close mark) in a flowing HBOX | the message text (part of `paint_reader`, split out) and the editor (`zmcomp.c paint`) in a TEXTVIEW / CANVAS |
| Player (zplayer/zplayer.c) | none (kit rows already) | | the picture (`canvas_paint`, `fs_paint`) |
| Transfer (ztransfer/ztransfer.c) | none (kit rows already) | | |
| The tools' own small kit (ztools/zx.c, 12 / 36) | zx's header bar, buttons, segments, fields, the inline bar, the table, the scroll bar, progress, frames (`zx_bar_draw`, `zx_button`, `zx_seg_draw`, `zx_field_draw`, `zx_table_draw`, `draw_rowi`, `zx_scroll_draw`, `zx_progress`, `zx_frame`, `zx_text`, `zx_ftext`, `zx_textr`) | removed: each tool uses the kit's TOOLBAR, BUTTON, SEGMENT, FIELD, INFOBAR, TABLE, SCROLL, PROGRESS, GROUP. zx.c keeps only the tools' shared non-drawing code | |
| Calculator (ztools/calc.c, 7 / 15) | the display, the bases and bits rows, the keys, the tape (`draw_disp`, `draw_bases`, `draw_bits`, `draw_key`, `draw_keys`, `draw_tape`, `draw_head`) | a **DISPLAY** label (big right-aligned text), LABEL rows, a GRID of BUTTONs, a LIST for the tape, TOOLBAR | none |
| Monitor (ztools/monitor.c, 7 / 16) | cards, their titles and figures, the process and disk tables (`card_title`, `figure`, `draw_figs`, `draw_over`, `draw_procs`, `draw_disks`, `draw_head`) | CARD with HEAD and LABELs, TABLE, PROGRESS for the disks, TOOLBAR | the graphs (`draw_graph`, `graph_col`) in a CANVAS (or a lean **GRAPH** class) |
| Help, Markdown viewer, PDF (help.c, mdview.c, pdf.c: 7 / 16) | headers, the sidebar, the status line (`draw_head`, `draw_side`, `draw_stat`, `draw_status`) | TOOLBAR, TREE (help's contents), LIST (pdf's thumbnails as a GRID), STATUS | the pages (`draw_page`, mdr.c's `md_draw`, help's `draw_fonts`) in a **DOCVIEW** (a scrolled content class: a CANVAS with the kit's scroll bars and find) |
| Software, Archive, Connect (software.c, archive.c, connect.c: 12 / 23) | headers, the details pane, the path strip, tables, footers (`draw_head`, `draw_det`, `wrap`, `draw_path`, `path_part`, `draw_table`, `draw_status`, `draw_foot`) | TOOLBAR, PROPS and a wrapped LABEL, CRUMBS, TABLE, STATUS | none |
| Screenshot (ztools/shot.c, 1 / 5) | its window's buttons (`draw`) | TOOLBAR of BUTTONs | the region chooser over the screen (`region_outline`, `region_tile_area`) |
| The browser's chrome (ports/netsurf/zenix/zweb.c, 2 / 10) | the tab strip (`tb_paint`), the scroll bars (`sb_draw`) | DOCTABS, SCROLL | the page (`paint`, zplot.c) |
| Lua, the developer kit's examples (lzenix.c, lzt.c, zdebug.c, examples) | | | canvases (the Lua drawing API, the source view, the example) |

### 10.3 New ZT classes (*proposed*, lean)

Each is one widget kind appended to zt.h's list (`ZW_*`, frozen: grows only), its own measure, layout and draw code in
the kit, drawn with the parts and styles of the look, and reached by Look like the rest. Sizes are guesses for 68k
-Os code in `/lib/libzt.1`: **TOOLBAR** (a row with the kit's bar height, buttons with icons, a flexible space; 0.4
KB), **STATUS** (the status line: small text, sections; 0.3 KB), **CRUMBS** (a path as buttons with separators,
cut from the left; 0.6 KB), **DOCTABS** (tabs that close, scroll and reorder; 1.2 KB, on today's TABS), **TREE**
(levels, fold marks, counts, a selection; 1.5 KB), **CARD** (a group with a title and an optional picture; 0.3 KB
on GROUP), **PROPS** (name and value rows, values wrap; 0.5 KB), **CHIP** (0.3 KB), **SPIN** (a number with - +;
0.4 KB), **SWATCH** (a colour well; 0.2 KB), **DISPLAY** (one big line, right-aligned; 0.2 KB), **SPLIT** (a
dragged divider between two panes; 0.6 KB), **MENU** (a pop-up card of items, marks, keys, sub-menus: the panel's
menus, context menus, the More menu; 1.5 KB, mostly moved from panel.c and zt.c), **MONTH** and **WEEK** (1.8 KB
together, moved from cal.c and zcal.c, shared by the clock and the calendar), **TEXTVIEW** (read-only wrapped text
with a selection; 1.5 KB), **DOCVIEW** (a CANVAS with the kit's scroll bars, keys and find bar for content drawn by
the program; 0.5 KB), **GRAPH** (a scrolling column graph, optional; 0.4 KB). About 13 KB of kit code, against
the 389 hand-drawn calls (and zx.c's own little kit, which goes) in the programs: the programs shrink by about as
much, and the code is shared once (D13).

### 10.4 The order, interleaved with the look (section 7's numbers in brackets)

Each conversion lands with a look step, so the look reaches that program as it converts; one program a commit, the
check's todo count down each time.

- **A** (after look steps 0-6): TOOLBAR and STATUS; the small tools' zx.c replaced by kit classes (help, mdview, pdf,
  software, archive, connect, calc, monitor, shot: 11 files at once, since zx.c is shared), DOCVIEW for their pages.
- **B** (with look step 7, backgrounds): CARD, PROPS, SPIN, SWATCH; Settings and the monitor's cards.
- **C** (with look step 8, skins): CRUMBS; Files (TOOLBAR, CRUMBS, LIST, GRID, TABLE, STATUS).
- **D** (with look step 9, slider/menu/tab styles): MENU and DOCTABS; the panel's menus and the More menu, the editor's
  and the terminal's tabs, the editor's find bar and output.
- **E**: TREE, SPLIT, CHIP, TEXTVIEW; IRC and Mail.
- **F**: MONTH and WEEK; the calendar and the clock's pop-up; BAR for the panel itself.
- **G**: the viewer's bar and info pane.
- **H, last**: the browser's chrome in zweb.c (DOCTABS, SCROLL), after D110 and D111 are merged (they work in
  ports/netsurf now).
- **I**: Look (section 7 step 10) built of these classes from the start.

Each step's tests: the program's own test (zfiles-test, zsettings-test, ztools-test, ...) with its layouts read from
the kit's EV_UI description (the classes describe themselves, D24), the check's count, sizes before and after.

## 11. As built

### 11.1 Step 0: `struct zt_theme` back at its frozen size (2026-12-19)

- (2026-12-27: `zt_lk.deftext`, a theme's `default-text text`, in what was padding after `status`; no size change.)
- display/zt/zt.h: `struct zt_theme` ends with `syn[11]` again (its D74 size); the new `struct zt_look` (`margin`,
  `bar`, `status` first) and `extern struct zt_look zt_lk`; display/zt/libzt.exports appends `zt_lk` and
  `__zl_abi_7` (display/zt/zlstart.c).
- display/zt/zt.c: `zt_th`'s storage is `struct zt_th6` (the struct and the three shorts after it, `zt_th` an alias
  of it), so a program built against `__zl_abi_6` still reads D108's three heights where it expects them;
  `zt__look_heights` writes them into `zt_lk` and there. display/zt/theme.c calls it only when it reads the kit's own
  `zt_th`: a program's own `struct zt_theme` is never written past.
- The programs read `zt_lk.margin`, `zt_lk.bar`, `zt_lk.status` (ztw.c, zt.c, edit, settings, files, mail, the tools'
  zx.c and shot, the viewer, ztgallery). docs/frozen-interfaces.md says it (the D108 item and a D112 item), the
  developer guide names `zt_lk`.

### 11.2 Step 1: one reader, line by line, the first look lines (2026-12-19)

- display/zt/theme.c `prefs_load`: `/etc/zenith` first, then the user's file, each read once (16 KB at most, as the
  writer), every line applied in turn so the user's wins and a line only the system's file has still counts; the
  user's `start` lines replace the system's. `zt_prefs_read` keeps its meaning and return values (0 the user's file
  read, 1 only the system's, -ENOENT none). `zt_theme_read` reads the settings once (they were read twice: for the
  theme's name through `zt_settings`, then for the fonts), into a block from the heap (no 1.4 KB on the stack).
- The look's lines (section 4.1, tier A's first): `font-bold`, `font-title`, `font-head`, `font-small`,
  `font-italic` `NAME [SIZE]` (a size wins over the rule; none, the rule's), `spacing -2..4` (the step moved, at
  least 1), `row-spacing 0..8`; and with `@NAME ` before them a program's own (`font-ui` and `font-mono` too). The
  name is the one the program gives `zt_open` (`zt__prog`).
- `zt_lk.sum`: a check of every look line read (every program's `@` lines included). The session (zenith.c
  `settings_again`) publishes the theme again on SIGHUP when it changed, as when the theme's settings change; every
  program then reads its look at `DPYS_THEME`. (The cheaper resend of section 4.4, `DPY_WM_STYLE2` without the
  pictures, is not built yet: a look change costs a theme publish from the pack.)
- ztgallery: `look`, `setline`, `etcline`, `reload` (display/test/ztgallery.c's list). tools/zt-test.sh's kit part:
  the heights in `zt_lk` from the step, `spacing -1` and `@ztgallery row-spacing 2` against the formulas,
  `@zenith-other` lines not taken, a line only in `/etc/zenith` taken, the check changed, `@ztgallery font-ui go 11`
  making every role follow.
- Size (measured): /lib/libzt.1 99,936 -> 101,488 bytes (+1,552) for step 1.

### 11.3 Step 2: the panel (D108 step 3) with its settings (2026-12-19)

- display/zenith/panel.c: the unit is the kit's step (`zt_th.unit`, 4 at 14 lines; was the old 4 pixels at the
  scale); the height `panel-height`, else the kit's `control + 1` (32 -> 21 at 14 lines), at least the UI font + 3;
  the side room 2 steps, the menus' titles 3 steps apart (were 16 and 32 pixels); "Zenith" and the clock in the UI
  font (they were bold: not the size set); a window's button as wide as its title, 16-30 steps (was 144 pixels
  whatever the title), or all 30 steps with `panel-buttons fixed`; the menus' rows `menu-row`, else the kit's row (24
  -> 18), their side room 2 steps (20 -> 8). The session says `zenith: panel H high at Y` (-v) for the tests.
- display/zt/theme.c: the lines `panel-height`, `panel-buttons`, `menu-row` (and `panel-position`, read, used from
  step 6) into `zt_lk` (global lines only).
- tools/zsmodel.py takes the panel's height from the session's line; tools/zsession-test.sh's drag onto the Zenith
  menu's Terminal moves to the new row (y 72 -> 52).

### 11.4 Steps 3-4: colours per role; frames, buttons and scroll bars (2026-12-19)

- display/zt/theme.c: `colour-ROLE #RRGGBB` for the 22 roles (`theme`: the theme's again), global then the program's
  own, after the theme's colours and the accent; a light `colour-accent` makes `accent-text` dark unless that is set
  too. Pictures are not recoloured (the accent's recolouring at publish stays the `accent` line's): a colour line and
  `button-style flat` together give a program a look of its own.
- `button-style`, `frame-field`, `frame-list`, `frame-group`, `scrollbar-style` (global and per program): display/zt/
  zt.c's `flat[]` is a copy made at each theme load (`zt__styles`) from the constant table, with a style's colours;
  a styled part's picture is not looked for (`nopic`, tested once when the part is first drawn, `partid`), so it is
  drawn by `zt_part`'s existing colour path: no new test when drawing. `zt_lk.style[]` says the styles in use.
  `scrollbar N`, `window-margin N`, `group-gap N` replace the rule's values.
- Tests: zt-test's kit part (colours: the program's own and another's, `theme` back; styles: by default the
  pictures, `button-style flat` drawn from the colours while the fields keep their picture, `@ztgallery frame-group
  none`, the three sizes).

### 11.5 Step 5, first part: the title bars (D108 step 4) and `title-height` (2026-12-19)

- tools/mkthemes.py writes a `title-band Y0 Y1` line into each theme (Daylight 8 28, Heritage 3 20, Undercity 2 25:
  plain rows of the title bar below its corners); the pictures are the same, the theme files and packs made again.
- display/zt/theme.c: after the parts, the title bar's height is the title font + the step + 4 (22 at 14 lines), or
  `title-height N`, never lower than the close gadget's picture + 2; the frame's top, the title's height, the
  gadgets' line (by half the change) and the frame pictures' top insets and heights follow. The window manager's
  upload (`part_upload`) repeats or drops the band's rows of the two frame pictures (`band_px`); the cache keeps the
  pictures as drawn. At 14 lines: Daylight 30 -> 23 (title 29 -> 22), Undercity 27 -> 23, Heritage as it was (22).
  The server gets the same `struct dpystyle2` with other numbers in its ranges: no protocol change.
- tools/ztmodel.py does the same with the 14-line font (ZT_MODEL_FONT for another), so zt-test's and zsession-test's
  pixel models draw the new frames.
- Tests whose clicks or checks name a place inside a Daylight window follow the 7 pixels: zfiles-test's window places
  (y 70 -> 63), zterm-test's selection drag (y 74 -> 67). Not run in this round (their clicks may name places too):
  ztools-test, zirc-test, zmail-test, calendar-test, transfer-test, player-test, browser-test, zdev-test.
- `title-align centre|left` and `gadgets right|left` (2026-12-20, G; `theme` or no line: the theme's): the title's
  place, and each gadget moved to the other side as far from that edge as it was from its own (Amiga-style: close
  at the left). Read into the published theme (`t->centre`, `t->gadx`), so in `psum`. zt-test: Daylight's title at
  the left and its three gadgets mirrored. Look's Windows page has both.
  (2026-12-24) Mirrored by the publisher now (theme.c `gadgets_side`), which knows the pictures' widths: before,
  only the number changed sides, but it is to a gadget's near edge from the left and its far edge from the right, so
  Daylight's gadgets stood 20 pixels in with `left` and `right` drew the close gadget of Heritage and the WB themes
  past the window's edge. Gadgets the theme has on the chosen side stay; the others follow them. Both lines belong to
  the theme in use (D123). ztools-test chooses Right, Left and Theme's by keys on the Windows page and reads the
  gadgets' places from the server.
- Not yet: `border` (the rest of step 5: the frame picture's edges at another width).

### 11.6 Step 6: the panel at the bottom (2026-12-19)

- `panel-position top|bottom` (global). display/zenith/panel.c: the panel's window at `panel_y` (the screen's bottom
  less its height), its border line on its top edge then, its menus and sub-menus opening above it (`menu_y`), the
  pointer's rows tested against the panel's own (`in_panel`); the clock's calendar (cal.c) above it too.
  display/zenith/zenith.c places, zooms and nudges windows in `area_y0`..`area_y1` (the screen less the panel, above or
  below). A change (SIGHUP) moves the panel at once; windows already open stay where they are.
- tools/zsmodel.py draws the panel where the session says it is; tools/zsession-test.sh sets `panel-position bottom`
  and `panel-height 26`, sends SIGHUP (ztgallery's new `hupsession`), checks the panel 26 high at the bottom and the
  Zenith menu opening right above it, then puts the panel back at the top.

### 11.7 Step 7, first part: background pictures behind windows, groups and the panel (2026-12-19)

- `background-CLASS` for window, group, button, list, field, panel, menu: `theme`, `#RRGGBB` (the class's colour: the
  window's, the group's, the fields' and lists', the panel's), `gradient A B [down|across]`, `dither A B` (two
  colours, a checker of pixels: MUI's halftone backgrounds), `pattern FILE` (tiled), `picture FILE [fill|centre|tile]`.
  Colours may be per program; pictures are the global lines'.
- The window manager (display/zt/theme.c `bg_publish`, in `zt_theme_publish`) makes each picture once when it
  publishes: a gradient as a 16 x 256 (or 256 x 16) picture, a pattern or a dither as a tile of at least 128 x 128
  (`zt_tile_px`), a picture decoded; uploads it, names it `zt/bg-CLASS`, and gives the old one back. Nothing is made
  while no line names a picture.
- The kit (display/zt/zt.c `zt_bg_draw`, a new export): `zt_lk.bg[]` says how each class's picture is laid
  (stretched by the server with O_NINE, tiled from the area's corner, centred) and `zt_lk.bgsz[]` its size (the
  theme's load reads a pattern's or a picture's PNG header for it); the image's id is found when first drawn. A
  window's damaged part and each widget's background are drawn from the picture of the window or of the group the
  widget is in, and text on it is blended (no box). The session's panel draws its picture too.
- Not yet: buttons', lists', fields' and menus' pictures (parsed, said in `zt_lk.bg`; they come as picture parts with
  the themes of step 8), the kit's own widgets of ztw.c (tables, segments, the inline bar) still fill their boxes with
  the class colour over a picture.
- Tests: zt-test's kit part: a gradient behind windows and a dither behind groups, made, named and laid as asked, the
  panel's colour from `background-panel`, and both given back with `theme`; a picture of the kit window with them
  (OUT/zt-kit-backgrounds.png).

### 11.8 Step 8, first part: themes of the user's, `base` (2026-12-19)

- display/zt/theme.c: a theme's folder is the first of `~/.local/share/zenith/themes/NAME`,
  `~/.config/zenith/themes/NAME`, `/usr/share/themes/NAME` (`theme_dir`; the "icons NAME" line too). A `base OTHER`
  line reads the bases' theme files first (at most 3, a name seen again ends the chain) and the theme's own lines
  after them, so they win; a picture, the pointer, the wallpaper's files and the icons the folder lacks come from the
  nearest base that has them (`theme_file`: a stat per picture only for a theme with a base; the system's three have
  none). A picture that is not a PNG (or too big) is left out and that part drawn from the colours, as a missing one.
- tools/zt-test.sh's kit part: a three-line theme over Heritage in the user's folder has all of Heritage's parts and
  its own window colour; one with a broken `button-normal.png` has one part less and loads; one naming itself as its
  base loads.
- A theme file's look lines (4.5) are its defaults: read into a look set of their own and laid under the global
  lines (`look_under`); its `font-*` and `scrollbar` lines keep their theme meaning. zt-test: a theme's
  `scrollbar-style thin` applies, the user's `button-style` still wins.
- The user guide, docs/zenith-themes.md ("Making a Zenith theme").
- Not yet (the rest of step 8): pictures for buttons', lists', fields' and menus' backgrounds; the decoration pictures
  (`title-active.png`, `border-*.png`); the `format 2` line and the built-in themes' look lines written out; a manual
  page for the theme format; the guide installed with the package;
  The Theme menu and Settings list the user's folder's themes too.

### 11.9 Step 8, second part (2026-12-20)

- The buttons' and the menus' background pictures: a button draws the class's picture inside its frame (its part's
  insets, at most a quarter of its height, so a round frame's corners are mostly kept: best with `button-style flat`
  or `line`), the default and disabled buttons keep their frame's look; the panel's menus and sub-menus draw theirs
  behind their items, the items' text blended. Lists', tables' and fields' pictures (2026-12-20): drawn inside their
  frame (one pixel in), under the rows and the text (which the kit draws blended); a disabled field keeps its frame's
  look. zt-test: a dither behind lists, tiled, gone with `theme`.
- The window decorations (2026-12-20): `title-active.png`, `title-inactive.png` are laid over the frame picture's top
  rows (above its top inset: the title bar with its corners), scaled to them; `border-active.png`,
  `border-inactive.png` are repeated over the sides and the bottom; both drawn inside the frame's own alpha
  (premultiplied: round corners stay round), when the frame picture is uploaded (theme.c `deco_lay`, after the title
  band's stretch, so the cache keeps the plain frame). A theme's own or its bases' (`theme_file`). Cost without them:
  two `stat`s per frame picture per publish. No protocol change. zt-test: a theme over Heritage with a one-colour
  title and border picture: the active window's title bar and borders in those colours, none without them.
- The cache's stamp covers the bases (2026-12-20): their theme files and folders folded into two more words
  (`ZTC_ST` 13, the magic "ZTC3": an older cache file is simply made again). A pack (`pack.1x`) is the theme's own and
  holds only its own pictures; a base's pictures come from the base's files or the cache.
- The guide is in the zenith package as `/usr/share/doc/zenith/themes.md` (tools/mkzup.py). The Theme menu
  (display/zenith/panel.c `themes_find`) and Settings (`themes_read`) list the user's themes folder first (built
  with 11.8).
- The sample theme Slate (2026-12-20): `tools/mkthemes.py --sample` draws display/zt/sample-themes/slate (a theme
  file of ten lines over Daylight, title band and border pictures of 8 x 32 and 4 x 4 pixels); the package zenith
  has it in /usr/share/doc/zenith/themes/slate (an example to copy, not a theme in the menu: the built-in themes'
  host checks want whole themes); docs/zenith-themes.md 6 walks through it. themes-host-test draws it again and
  compares; zt-test loads it from the user's folder: all of Daylight's parts and its dark title bars.
- tools/mkthemes.py writes `format 2` into the three themes (theme files and packs made again, pictures unchanged;
  themes-host-test PASS).
- No manual page for the theme format: Zenix's pages are sections 1, 4 and 8 only (docs-check); the guide,
  docs/zenith-themes.md, is the reference.

### 11.10 Conversion A, first two tools: zenith-connect and zenith-mdview of kit classes (2026-12-20)

- The kit gains what they need, small and shared: a **document view** (`zt_docview`, `zt_docview_set`: a canvas with
  the kit's own scroll bar, its thumb dragged and its track paged by the kit, the pointer's passing given to the
  program for a link under it; the xflag `ZWX_DOC`, no new widget kind), and **drops on any kit window**
  (`zt_accept_drops`: `WF_DROP` set with `DPY_WIN_SET WS_FLAGS`, the paths read with `DND_GET` as zx.c did). New
  exports appended (`__zl_abi_7`'s list, unmerged).
- zenith-connect: a toolbar row (its name, Add, Remove, Open, Connect as the default button), a question row (a
  label, a field, the tick box, Cancel and the answer: the address of a new place, "remove?", sudo's password,
  shown and hidden), the kit's inline bar, the table, the empty note and two footer labels. Its keys file, menu,
  verbose lines and the keyring's flow are as before (the program's keys first through `zt_event_hook`). 33,304 ->
  20,700 bytes.
- zenith-mdview: a toolbar row (Back, the document's name, the find field shown on Ctrl+F), the inline bar (an
  address with Close and Copy address), the document view (the page: mdr.c's drawing, the only hand-drawn part, in
  the allowlist as content), a status label. The find runs at each change of the field; the link under the pointer
  shows in the status line; files dropped open.
- Both keep their window size in `~/.config/PROG/settings` (`zx_size_load`, `zx_size_save` in zx.c: no drawing).
- zenith-help (the third): a toolbar row (Back, the page's name, find), the inline bar, a password row for sudo,
  the sidebar (segments Manuals / Documents / Fonts, the search field, the list with icons) and at the right the
  document view (the page) or the fonts' view (a heading, the install row, a note, the sample field and a canvas
  with the samples: content). Typing in the list types into the search; Tab and Return follow the page's links;
  55,628 -> 43,012 bytes.
- zenith-pdf (the fourth): a toolbar row (the document's name, the page field, the seven buttons, find), the inline
  bar, the pages' sidebar (a canvas: the small pages are content) and the page in a document view (its strips drawn
  as before, find's marks over them), a status label; its fit, zoom and sidebar settings and window size kept
  (`zx_kit_app`, zx.c). The buttons Width / Page / Pages no longer show a pressed state; the status line says the zoom.
- zenith-software, zenith-monitor, zenith-calc (2026-12-20): the software manager as segments, the search field,
  buttons, the inline bar with its questions (remove? restart?), a password row, the table and a details card (a
  heading, a label, the action button, a progress bar and a canvas for the package's description and facts or zpkg's
  lines: content); the monitor as segments, the search field and End process, three pages (four cards of labels,
  progress bars and two graph canvases; the sortable process table; a card a mount with labels and a progress bar);
  the calculator as segments, the Tape check box, the expression's field, the result's heading, the bases' labels
  and a segment for the input base, a canvas for the clickable binary row, two keypads of button rows and the tape's
  list. The monitor, merged with main's 1c710b9c (the kernel's idle count; only what changed drawn), draws a label
  only when its text changed, a bar when its value did, and in a graph only the rows of a column that changed
  (`zt_draw_part`); the
  calculator's low-window layout (one line, the bases at the side) is the kit's layout now.
- tools/zt-draw-allow.list: the converted tools' entries gone, their content painters listed: 76 functions to
  convert (was 104). Left of the small tools: archive (it needs a table with marked rows and a drag out of it: kit
  work) and shot (it needs a kit window hidden and shown again at another size: kit work); zx.c's drawing helpers go
  when they are the last users.
- **A table's marked rows and a drag out of it** (kit work for zenith-archive, 2026-12-20): three callbacks at the
  end of `zt_w` (the kit allocates it). `mark(w, row)` is called on Space (the row chosen) or a Ctrl+click, and
  `marked(w, row)` when a row is drawn: marked rows are drawn as chosen; the program keeps the marks. `dragout(w,
  row)` is called once when a pressed row is dragged more than four units with the button held; the program starts
  its own DPY_DND there (the paths it takes out are its business). The kit notes the press in the xflag `ZWX_PEND`.
- zenith-archive (2026-12-20): the header (the archive's name and facts as labels, the search field, New, Add,
  Extract), the inline bar, a question row (a label, a field for a folder or a name, Cancel and the answer's button)
  in place of the bar's own field, the path inside the archive as buttons, the kit's table (icons, colours, sorting,
  marks, the drag out), labels for an empty folder, and a status row with a progress bar for the window's child
  job. Nothing drawn by hand: zt-draw-check 71 functions to convert. 82,652 bytes.
- zenith-shot (2026-12-20): three kit windows, one shown at a time at its own size where the last one was (no kit
  work needed: `zt_close`, then `zt_window_at` with the place read before): the start (headings, the two segments,
  a tip, Take screenshot), the shot (the bar, the picture in a canvas, the name's field, New, Open, Copy, Save) and
  the note after Amiga+Help (the picture small, where it went, Open, Copy). The picture and the region's own window
  over the dimmed screen are content. 36,596 bytes.
- zx.c's drawn frame removed (2026-12-20): no tool opens a zx window now. zx_open, the loop, buttons, segments, the
  field, the bar, the scroll bar, the table and their declarations are gone; zx.c keeps the settings file, the
  verbose lines, the clipboard's text, the keys file and the text helpers zenith-irc still draws with.
  zt-draw-check: 61 functions to convert.

### 11.11 Three kit jobs asked for by the browser's options (2026-12-20)

- **A list or a table shorter than six rows**: `zt_rows(w, n)` (1-60; 0 the kit's six), kept in `zt_w`'s new last
  field `rows` (the kit allocates `zt_w`: it grows at its end). zenith-web-options' Logins list is now the kit's table
  three rows high (Site, User; the keyring's count a label above it; Del removes the chosen login through the
  window's key callback) instead of a canvas drawn by hand: 27,004 -> 26,200 bytes.
- **The inline bar's buttons by the keys**: a bar with buttons and a message takes the window's focus when it asks
  (the last button chosen: the answer), Left and Right move between its buttons, Return or Space presses one, the
  focus goes back where it was when it is answered or hidden. The focus ring shows on the chosen button. The
  browser's "Save the password?" answers from the keyboard.
- **Alt and a letter in keys files**: `<M-a>`..`<M-z>` (display/keys.h `KM_MA` 360-385, claimed in docs/claims.md),
  read by keys_code from the letter's raw key (q..p, a..l, z..m: the same places on every Amiga keymap), so the
  keymap's Alt characters (å, ø ...) do not hide them. The browser can bind `<M-o>` to Options.

### 11.12 Step 9, first part: list-stripes (2026-12-20)

- `list-stripes yes|no` (P): every second row of the kit's lists and tables filled a shade darker (the field colour
  14/256 towards the field's text), under the chosen and hovered rows' parts. `zt_lk.stripes` takes a spare byte of
  `struct zt_look` (no size change). zt-test: the kit says it (`lookstyle ... stripes 1`). Look's Lists page has it.
- `slider-style`, `menu-style`, `tab-style` `picture|flat|line` (P): three more kinds in the kit's style table
  (`ZT_NSTYLE` 8, `zt_lk.style[5..7]`: the byte array had room): the slider's track, fill and knob, the menus' card
  and chosen row, the tabs' bar and tabs drawn from the colours (flat) or as an edge on the window's colour (line),
  the hovered and chosen pieces keeping their fill. No new code in the drawing: the same flat table as the buttons'.
  zt-test: the kit says them. Look's Frames page has the three.

### 11.13 Step 10, first part: zenith-look (2026-12-20)

- display/ztools/look.c (15,952 bytes), made of kit classes only (D112 10.4 I): the categories as a list at the left
  (Text, Spacing, Frames, Lists, Colours, Windows, Top bar, Themes), each one's rows a page at the right (a label and
  a segment or a field; the colours a table of the 22 roles with a field, Set and Theme's; the themes a list with Use
  and a name field with Save as theme), a sample (two buttons, a field, a check box, a list) in a group under them,
  a status line with Undo and Defaults. A segment counts when clicked, a field on Return (empty: the default line
  removed). Each change: `zt_settings_lines` with the row's key, then SIGHUP to the session (as Settings does), so
  every running program, Look too, draws in the new look.
- `zenith-look PROGRAM`: the keys are `@PROGRAM key` (4.2); the session-only rows (title bar, top bar) and the
  Windows, Top bar and Themes categories are hidden; Defaults removes that program's lines only.
- Undo writes back the file as the window found it (beside it and renamed over it); Defaults removes the rows' and the
  colours' lines.
- Save as theme: `~/.local/share/zenith/themes/NAME/theme` with `format 2`, `name`, `base` (the theme in use) and the
  global look lines (fonts, colours, backgrounds, spacing, styles; not the top bar's: the session's own).
- The kit exports the colours' role names (`zt_colname`, libzt.exports; theme.c's one table).
- Settings' Appearance pane: a button "More look settings" starts it; the launcher has Look (display/zenith/apps/
  look.app). The Makefile (the main session's file: three lines, flagged), tools/mkzup.py, tools/zenith-install.sh
  and tools/zup-host-test.sh list it.
- The Programs category: the launcher's programs (each `.app` file's `exec`) and those with `@` lines (marked "a look
  of its own"); a click sets "For" to that program (`zt_look_as`, the global-only rows hidden, the rows read again),
  All programs goes back.
- The session's key action `look` (display/zdesk/wmkeys.c, Zenith's only, as `launcher`): zenith-look for the
  focused window's program (its process name, letters, digits and `-_.` only, through `sh -c`); no key by default.
- The Backgrounds category: a field a class (`background-CLASS`'s value as typed; empty: the theme's), the top bar's
  and the menus' global only.
- Not yet: a theme's preview picture.
- `zt_look_as(PROG)` (a new export): the kit takes PROG's `@` lines instead of its own and reloads; Look calls it
  for `zenith-look PROGRAM`, so its window and sample show that program's look (4.7).
- Test: tools/ztools-check.py's `look` part (a font set and undone, one program's font and its Defaults); not run yet.

### 11.14 Step 11, first part: the cheaper resend (2026-12-20)

- The settings' reader keeps a second check, `zt_lk.psum`, over the global look lines the window manager's pictures
  and frames follow (`title-height`, `font-title`, `colour-*`, `background-*`). On SIGHUP the session publishes the
  theme again (pictures made and uploaded) only when the theme's settings or those lines changed; when only the
  other look lines changed (fonts but the title's, spacing, styles, stripes, the panel's lines, any `@NAME` line) it
  sends the last style again (`zt_theme_resend`, a new export: `DPY_WM_STYLE2` with the same pictures, which the
  server always answers with `DPYS_THEME`), so every program and the panel read the look again without a picture
  made. The log says "the style sent again (no pictures) in N ms".
- zsession-test: the panel's two lines and SIGHUP take that path (its check).
- Not yet: the start cost measured on the A1200 (the second half of step 11).
- Step 12, the developer guide's part (2026-12-20): docs/zenith-dev-guide.md 3 and 4 say the new widgets and calls
  (the document view, `zt_rows`, a table's marks and drag out, `zt_accept_drops`, windows per state) and that the look
  is the user's (`@NAME` lines follow `zt_open`'s name, `zt_theme_hook`, `zt_bg_draw`, blended text, the draw check).
  The pictures for the partner wait for the test runs' screenshots.

### 11.15 zenith-pdf draws its page once a pass (2026-12-20)

- ztools-test's log showed zenith-pdf rendering its first page three times before it was shown (about 6.5 s each in
  FS-UAE) and twice after a find or a zoom. A kit-wide fix (a canvas drawn at the pass's end) broke programs that
  present into a canvas at once (zenith-player's frames, the calendar's views) and was taken out again; zenith-pdf
  now keeps its own flag (`view_dirty`) and draws its page once at the end of a pass, however often a change asks.
- zenith-monitor's graph paints only the columns it is asked for (one a second when the graph moves), not all sixty
  sent to be clipped; idle-test had measured 68 % idle with the monitor open (at least 70 wanted).

### 11.16 Verified (2026-12-20, FS-UAE fast mode)

- ztools-test PASS, 44 checks, with every converted tool (look, help, pdf, calc, monitor, software, archive, shot) in
  the three themes and at 640 x 256, from the tree at 50a0fc35 (before the merge of main and the canvas change).
- zt-test's kit part PASS, 45 checks, on the merged tree at c574d963 (the look's lines, colours, styles with sliders,
  menus and tabs, list stripes, backgrounds behind windows, groups, buttons, lists, title-align and gadgets, the
  user's themes with `base`, a broken picture, a loop, window decorations, the sample theme Slate). Its check part
  (every pixel against the model in the three themes, at 32, 16 and 8 bits) PASS in an earlier run of the same day.
- zsession-test (at 50a0fc35): 23 of 25 PASS, among them the bottom panel and step 11's resend ("the style sent
  again (no pictures) in 553 ms", against about 6 s for a publish); two FAIL: after switching back to Daylight an
  8 x 2 block at the screen's corner (0,0) keeps Undercity's panel colour (32 pixels; 80 at 8 bits). Main passes.
  Narrowed down (2026-12-20, 3-minute runs at low load): the screen's top 1-7 rows, the whole width, are not on the
  card at the dump although the panel window is at 0,0 and drew them (said by RM_WINS and the session's own log).
  "Daylight again" passes when the test waits 3 s instead of 300 ms (a timing race); the 8-bit start's first 4 rows
  stay wrong even after 9.5 s. Bisected to 76b54567 (step 7/8's first part); with that commit's parent theme.c it
  passes, without bg_publish it still fails, with main's session code over this kit it still fails. The number of
  wrong pixels varies run to run (16-112), so the change shifts timing and exposes something in the server's push to
  the card (displayd's held show after a theme change or the D78 kept picture). Open. Repeated runs: main passes
  3 of 3; the branch fails about 7 of 9; the "good" variants of the bisection (the parent's theme.c, theme folders
  only in /usr/share/themes) passed once and then failed too, so the bisection only shows that the step-8 theme
  reader makes it likelier, not that it is the cause.
- Found (2026-12-20, displayd and ztgallery logging, since removed; the main session's reading of the log): the
  screen is right, the dump is early. ztgallery read the card while displayd still pushed a theme change's rows onto
  it, so the first rows (whole screen rows: 4 x 800 bytes at 8 bits, 1-2 rows at 32) came out in the old theme. The
  filesystem was cleared (main's new byte-for-byte tests on ext2, FAT and ZenixFS and rewrite-test pass). Fixed in
  ztgallery: a dump first waits until the card is steady (steady(): the server's show done, two round trips, and the
  card unchanged for half a second, at most about 5 s). Waiting for the show alone fixed the 32-bit case but not the
  8-bit one (the session still drew after it). zsession-test then passed 3 of 3 runs, 25 checks each. The temporary
  known-flake marking in zsession-test is gone again.
- zt-draw-check PASS (61 functions to convert).
- zmail-test fails the same ten checks on main (TLS out of memory on the 8 MB machine: not D112's).
