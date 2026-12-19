# D112: Zenith's look set by the user - global and per program, the MUI way, fast and lean

Revision 1, 2026-12-19, branch `d112-zenith-prefs`: the design before any code (phase 1: this note only). The
partner's words (docs/decisions.md 2026-12-19, "Zenith customisable, the MUI way, fast and lean"): "When designing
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

**Tier B: frames, buttons, lists, scroll bars**

| Line | Values | | Becomes |
|---|---|---|---|
| `button-style picture\|flat\|line\|plain` | `picture` | P | buttons: the theme's pictures; a fill and an edge (today's fallback); only an edge on the window's colour; nothing until the pointer is over it (toolbar style) |
| `frame-field`, `frame-list`, `frame-group` `picture\|flat\|line\|none` | `picture` | P | the same choice for fields, lists and groups (cards) |
| `scrollbar N` | the rule's (F - 2, at least 10) | P | the scroll bars' width, 6..32 |
| `scrollbar-style picture\|flat\|thin` | `picture` | P | `thin`: no track, a narrow thumb of half the width |
| `window-margin N` | the rule's (3s+1)/2 | P | a window's inside to its first widget (MUI's window spacing) |
| `group-gap N` | the rule's `s` | P | between widgets in a box (MUI's group spacing) |
| `menu-row N` | the rule's row | G | the panel's menus' rows |

**Tier C: only if the partner wants them after seeing A and B (question 3)**

| Line | Values | | Becomes |
|---|---|---|---|
| `background-window`, `background-group` `theme\|#RRGGBB\|pattern NAME` | `theme` | G for patterns, P for colours | a colour is tier A's `colour-window`/`colour-group`; a pattern is a small tile picture (`/usr/share/zenith/patterns/NAME.png` or the user's `~/.config/zenith/patterns/`) published once by the session as a named image |
| `title-align centre\|left` | the theme's `title-centre` | G | the title's place |
| `gadgets right\|left` | the theme's | G | the close, minimise, zoom gadgets mirrored |
| `tooltip-delay N` | tenths | P | when the kit grows tooltips |

Not settable, on purpose: the theme's pictures one by one (a theme is the place for that: copy it to
`~/.config/zenith/themes/` and run tools/mkthemes.py's way), the font roles' number (fixed, section 5), the window
title bar per program (the frame is the window manager's, one for all: a per-program frame would be a server change
and a frame picture per program in chip or fast RAM), a cycle gadget's popup (the kit has none: segments and radios;
when one is added its setting comes with it).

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
| tier C patterns | a tile picture each (1-4 KB), in the server only when chosen |

## 7. The order of work (small steps, each visible on its own; my hours)

1. **One reader, the per-line rule, `zt_lk`, the session's sum and resend; `spacing`, `row-spacing`, the font roles'
   lines.** A line typed into the settings file and `kill -HUP` of the session shows in every open program. Tests
   below. (5 h)
2. **The panel (D108 step 3) with `panel-height`, `panel-position`, `panel-buttons`, `menu-row`.** (4 h; the bottom
   place 2 h more once its area rule is read)
3. **Title bars (D108 step 4) with `title-height`.** (4-5 h)
4. **Colours per role and the `@NAME` lines; `zt_look_as`.** (3 h)
5. **Frames and buttons (`button-style`, `frame-*`), scroll bars, `window-margin`, `group-gap`.** (3 h)
6. **`zenith-look`**: Text, Spacing, Top bar, Windows, Colours first, then Frames, Lists and Programs; Settings'
   button, the session's `look` action; its manual page, docs/commands.md, docs/features.md. (10 h)
7. **The pictures for the partner** (D108's script: the default look, a dense look, a roomy look, one program with
   its own) and the developer guide's section on the look. (1 h)
8. **Tier C**, only after the partner has seen 1-7 and asked for it (question 3). (4 h)

About 32 hours for 1-7. Steps 1-3 alone give the partner the fonts, the spacing and the bars.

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
   (Proposed: colours now; patterns only if you want them after seeing the rest.)
