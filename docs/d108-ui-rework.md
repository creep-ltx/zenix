# D108: Zenith's look reworked - denser, every text at the size set, a thinner panel, slimmer button bars

Revision 1, 2026-12-19, branch `d108-ui-rework`: the design before any code. The partner's words (docs/decisions.md
2026-12-17, "Zenith's look reworked"): "Later the entire UI must be a bit reworked. There are a lot of empty space,
some fonts are massive even though I set a font size and so on. Bar is very wide, button bars in applications takes up
a lot of space and so on." Approved scope: tighter spacing in the kit's widgets and windows, every text following the
font size set in Settings, a narrower panel, slimmer button bars; a design note first. Facts marked *read* come from
this branch's code; *measured* from this branch's build in FS-UAE (an emulator's pictures, no speed figures).

Zenith's spirit holds: a modern desktop, not bloated; small; snappy; only what changed drawn again; three themes; the
scales 1, 1.5 and 2. The goal for density is AmigaOS 3.x / MUI 3.8 on a 640 x 256 or 640 x 512 screen, 80 columns
first.

## 1. In plain words

- Today every size in Zenith is a fixed number of pixels: a button is 24 pixels high, a list row 24, the gaps 8, a
  window's edge 16, the panel 32, a tool's header 36, whatever font is chosen. With the default 14-line font that is
  about twice MUI 3.8's spacing; with a smaller font set in Settings nothing shrinks but the text.
- Only two of the seven fonts follow the size set in Settings (the text and the fixed-width font). Buttons, window
  titles, headings (20 lines), small print and italics keep the theme's sizes. That is "massive even though I set a
  font size".
- After D108 all sizes come from **one number, the text size**: a few kit constants derived from the font's height
  give every height, gap and margin, in every program alike. Every font follows the size set (headings a little
  bigger than it, small print a little smaller).
- At the default size (14 lines): buttons 20 high, rows 18, gaps 4, window edges 6, the panel 21 instead of 32, a
  tool's header 24 instead of 36, a window's title bar about 22 instead of 30. A 640 x 256 screen shows about 9 list
  rows in a window instead of 5; at a text size of 11, about 13.
- The work is in small steps (section 8), each visible on its own: the fonts first, then the kit's spacing, the panel,
  the title bars, the tools' shared header, and the hand-drawn programs one by one.

## 2. What was measured (the before pictures)

The panel and eighteen Zenith programs, each started alone in a Zenith session on a pretend card at 640 x 256, 640 x 512 and
800 x 600 in Daylight, and once more at 640 x 512 with the Settings text size at 11 (`font-ui go 11`,
`font-mono go-mono 11`). The script is kept outside the repository with the pictures (the main session has the paths);
the same script makes the after pictures. Files `TAG-NAME.png`, TAG one of `small` (640 x 256), `pal` (640 x 512),
`big` (800 x 600), `f11` (640 x 512 at size 11); NAME one of `desk`, `menu`, `files`, `settings`, `term`, `edit`,
`mail`, `irc`, `view`, `player`, `transfer`, `calendar`, `calc`, `help`, `mdview`, `monitor`, `software`, `archive`,
`connect`, `web`.

What the pictures show (*measured*, 2026-12-19):

- **The panel** is 32 pixels of a 256-line screen (an eighth); its menu titles stand 32 pixels apart, a window's
  button is 144 pixels whatever its title ("sh" or "Settings"); the Zenith menu's rows are 24 high with 20 pixels at
  each side.
- **Title bars** are 30 pixels in Daylight at every size.
- **Kit windows**: the browser's toolbar is four 80-pixel buttons (the least width, for "Back") with 16-pixel margins
  and 8-pixel gaps, 24 high; mail's account form at 640 x 512 does not fit: its Save and Cancel buttons are cut off at
  the screen's bottom (headings at 20 lines, rows 32 apart, 16-pixel margins and an 8-pixel card padding).
- **zenith-files at 640 x 256**: a path bar of 32 and a status line of 20; four rows of 24 show; the Places sidebar
  takes 144 of the window's 480 columns.
- **zenith-settings at 640 x 256**: the pane shows its heading, one line of text and the first row of theme tiles; a
  sidebar of 168 pixels; five sidebar rows of 24.
- **zenith-edit at 640 x 512**: tabs 28, the status line 20, the text in Go Mono 14 at 7 pixels a character (80
  columns are 560 pixels: they fit a 640 screen once the gutter, margins and frame are not wider than 80).
- **zenith-monitor at 640 x 512**: its cards' text overlaps (the Memory card's "System" row under "Shared code"): the
  cards' heights from `ZF_HEAD` + `ZF_BOLD` + 4U do not leave room for three rows at this height. A bug, fixed in
  step 6 with the monitor (and said to the main session now).
- **At text size 11** (`f11-*`): the UI text shrinks and nothing else does: the panel's "Zenith" and clock, the window
  titles, the headings ("Welcome to Mail", 20 lines), the buttons' labels, every row, gap and margin keep their size,
  and the small print (12 lines: files' "Places" and "4 items") is now *bigger* than the body text. Mail's account
  form still does not fit 640 x 512. The pictures show exactly the mismatch the partner describes.
- **At 640 x 256** the calculator's window runs past the screen's bottom, and mail's account form shows three of its
  fields.

## 3. Where the sizes come from today (*read*)

### 3.1 The kit (libzt)

| Where | What | Today (1x / 1.5x) |
|---|---|---|
| display/zt/theme.c:292-296, 375-381 | `unit`, `control`, `pad`, `gap`, `row`, `scrollbar`: the theme file's units (Daylight, Heritage, Undercity all `unit 4`, `control 6`, `pad 2`, `gap 2`, `row 6`, `scrollbar 3`/`4`), never from the font | 4, 24, 8, 8, 24, 12 / 6, 36, 12, 12, 36, 18 |
| display/zt/theme.c:298-303 | the seven fonts' sizes: ui 14, bold 14, title 14, mono 14, small 12, head 20, italic 14 (the themes' lines say the same) | at 1.5x 21, 21, 21, 21, 18, 30, 21 |
| display/zt/theme.c:461-470 | the user's `font-ui` and `font-mono` replace only `ZF_UI` and `ZF_MONO` (and the terminal's font): **bold, title, small, head and italic ignore the size set in Settings** | |
| display/zt/theme.c:1066 | the window title's font: the theme's `font-title` (14), not the user's size | |
| display/zt/zt.c:529 | a kit window's margin `2 * pad` | 16 / 24 |
| display/zt/zt.c:435 | every control `control` high | 24 / 36 |
| display/zt/zt.c:459-460 | a button: bold text + `4 * pad`, at least `20 * unit` | text + 32, at least 80 / text + 48, 120 |
| display/zt/zt.c:455 | a heading `ZF_HEAD` + unit | 24 / 36 |
| display/zt/zt.c:418 | tabs `control + unit` | 28 / 42 |
| display/zt/zt.c:420-421 | a grid cell `22 * unit` wide, `2u + icon 32 + u + small + 2u` high | 88 x 64 |
| display/zt/zt.c:465-469 | a field 40u, a list 50u x 6 rows, a slider 40u wide | 160, 200 x 146, 160 |
| display/zt/zt.c:485 | a separator `2 * unit + 1` | 9 / 13 |
| display/zt/ztw.c:24, 401 | a table's header and rows `row` | 24 / 36 |
| display/zt/ztw.c:410-412 | the inline bar `control + 2 * unit` | 32 / 48 |
| display/zt/choose.c:168-169 | the file chooser's list 100u x 60u | 400 x 240 |

### 3.2 The panel (display/zenith/panel.c, *read*)

| Where | What | Today (1x) |
|---|---|---|
| :267-272 `panel_hcalc` | the panel's height `zt_px(8)`, at least the font + 8 | 32 (48 at 1.5x) |
| :128 `pad()` | `2 * pad` | 16 |
| :151 | the first item at `pad() + 4`, the menus' titles `2 * pad()` apart | 20 in, 32 between titles |
| :156, 175 | the name "Zenith" and the clock in `ZF_BOLD` (14 whatever the size set); the workspaces in `ZF_SMALL` | |
| :202 | a window's button `zt_px(36)` wide whatever its title, `panel_h - 1 - 2u` high | 144 x 23 |
| :343 | a menu's row `max(row, ui + 4)` | 24 |
| :344, 460, 560 | a menu's side room `pad() + 4` | 20 each side |
| :357-358, 388 | a menu item's shortcut gap 24, the sub-menu mark 20, shortcuts in `ZF_SMALL` | |

### 3.3 The window frames

The title bar is the theme's frame picture: `frame 1 30 1 6` and `title 29` (Daylight), `frame 4 24 4 4` and
`title 22` (Heritage), `frame 1 27 1 1` and `title 26` (Undercity) (display/zt/themes/*/theme, made by
tools/mkthemes.py:156, 316, 447 with `S(30)`, `S(24)`, `S(27)`). The frames are "1x at every scale"
(display/zt/theme.c:1031 `m = 1`): at 1.5x the title bar keeps 29 pixels and its font is `font-title` at the scale.
The built-in frame of displayd (display/server/displayd.c:542-549) grows with the UI font; the theme's does not.

### 3.4 The tools' shared parts (display/ztools/zx.c, *read*)

| Where | What | Today (1x) |
|---|---|---|
| calc.c:64 and the same line in help, mdview, monitor, pdf, software, archive, connect | the header `control + 3 * U`, one line under it | 36 + 1 |
| zx.c:337, 359, 369-384 | a button and a segment: `ZF_BOLD` text + `6 * U` (bold: not the size set) | text + 24 |
| zx.c:489, 526-554 | the inline bar `control + 2U`, its field 40U, its text at 4U | 32, 160, 16 |
| zx.c:631, 652, 682, 691-696 | the table's rows and header `row`; the header in `ZF_SMALL` | 24 |
| zx.c:639-645 | columns in U (the flexible one at least 12U) | |
| calc.c:635, help.c:802, mdview.c:369, monitor.c:726, pdf.c:635, software.c:684, archive.c:1232, connect.c:467, shot.c:717 | the windows' first sizes written `N * 4`: not even the unit | 600 x 496 ... 760 x 560 |

### 3.5 The hand-drawn programs (*read*; the 1x values)

- **zenith-files** (display/zfiles/main.c): path bar `CTL + 2U` = 32 (:37), back/forward/up squares of 24 (:154-162),
  Places sidebar 36U = 144 (:39), filter field 48U/32U/24U = 192/128/96 (:60), status `small + 2U` = 20 (:38), list
  rows 24, the date column fixed 32U = 128 in `ZF_UI` (:350-366), crumbs in `ZF_BOLD` (:183-202), grid cells 88 wide
  with names in `ZF_SMALL` (:53-54, 371-373), the list chosen below 75U = 300 high (:47).
- **zenith-settings** (display/settings/settings.c): sidebar 42u/34u/30u = 168/136/120 (:1283), its search box 24
  (:1308), a control row `CTL + 2u` = 32 (:1276), the label column up to 36u = 144 and a margin of 4u = 16 (:1289),
  the pane's heading `HEAD + SMALL + 5u` (:1278, :1575), the buttons `ZF_BOLD + 8u` (:1555-1560), theme tiles
  `16u + small + 3u` high (:1270), status `small + 2u` (:1301).
- **zenith-term** (display/term/zterm.c): tabs `control` = 24 high with `ZF_UI` labels (:842, :531; a big UI font is
  cut), the margin 2 (:141). Its font is the terminal's own (`term-font`, the user's `font-mono`): right.
- **zenith-edit** (display/edit/edit.c): tabs `control + U` = 28 (:667) with `ZF_UI` labels (:916), seven tool
  buttons 26 apart (:851), the find bar 32 or 60 (:669) with a fixed 64-pixel label column (:956) and `ZF_BOLD`
  buttons (:978-981), status `small + 2U` (:668), the output pane 8 small lines (:670), a context menu 40U = 160
  wide (:887).
- **zenith-view** (display/zview/zview.c): the bottom bar `control + 2U` = 32 (:88) with seven 24-pixel buttons
  (:90, :275), the info pane 64U/48U = 256/192 (:89), the name in `ZF_HEAD` (:373).
- **zenith-mail** (display/zmail/): a kit toolbar of nine buttons (zmail.c:1099-1111: text + 32, at least 80 each:
  wider than 640), the folder list 44U = 176 (:1128), the From column 44U = 176 (:1131), the reader's subject in
  `ZF_HEAD` (:498), its margin 8U = 32 (:496), header keys in `ZF_BOLD` (:590), unread rows in `ZF_BOLD` (:284);
  the editor's labels 18U = 72 (zmcomp.c:482), the account form's labels 28U = 112 (zmform.c:133).
- **zenith-irc** (display/zirc/zirc.c): the tree 22 % between 30U and 52U = 120-208 (:339-341), the members 40U = 160
  (:343), the topic `bold + 16` (:347), nicks and network names in `ZF_BOLD` (:386, :451).
- **zenith-calendar** (display/zcal/): a kit toolbar of five buttons, a segment and a heading (zcal.c:1076-1085), the
  grid's weekdays and events in `ZF_SMALL` (:375-440), the week's hour rows `2 * small + 2U` (:473).
- **zenith-transfer** (display/ztransfer/ztransfer.c): two connect rows and a toolbar of six kit buttons (:904-940),
  the path fields `w/2 - 128` (:264).
- **zenith-player** (display/zplayer/zplayer.c): one kit row of three buttons and two sliders (:1314-1325), the
  overlay in `ZF_HEAD` (:800).
- **zenith-web** (ports/netsurf/zenix/zweb.c, the window only, not the page): four kit buttons and the address field
  (:1426-1433), the tab strip `control` = 24 with `ZF_SMALL` labels (:1438, :337-382), the status a small label.
  The browser's page drawing is another helper's work and is not touched.
- **The tools:** calc's tape 64U/48U = 256/192 (calc.c:65), its result in `ZF_HEAD` (:345); help's sidebar 60U/44U =
  240/176 (help.c:417); monitor's cards with `ZF_HEAD` figures (monitor.c:169, 273); pdf's seven header buttons and a
  136-pixel thumbnail column (pdf.c:133-144); software's detail pane 45-50 % of the window (software.c:364) with a
  `ZF_HEAD` title; archive's 28-pixel crumb strip under its header (archive.c:486); shot's 16-pixel margins
  (shot.c:232-258); mdview's bold words in `ZF_BOLD` (mdr.c:496), so they do not follow the size set.
- **Small pop-ups:** the clock's calendar (display/zenith/cal.c:72-95: margin 12, `ZF_BOLD` titles, `ZF_SMALL`
  weekdays), the launcher (launch.c:163-165: 6 rows, 320 wide).

Fonts loaded privately, and right to be: the terminal's (zterm.c:107), help's font preview (help.c:358), the
browser's page fonts (zplot.c:382).

## 4. The rule: a few kit constants from the font

`F` is the UI font's height in lines as the kit loads it: the user's `font-ui` size, else the theme's, times the
scale (`sc()`: 14 at 1x, 21 at 1.5x, 28 at 2x). One step `s` is derived from it, and everything else from `F` and `s`:

```
s        = max(2, (F + 2) / 4)          the step: 14 -> 4, 11 -> 3, 8 -> 2, 18 -> 5, 21 -> 5, 28 -> 7
unit     = s                            zt_px()'s unit: programs' own sizes in units follow the font
control  = F + s + 2                    buttons, fields, cycles, a segment
row      = F + s, at least 18 with icons of 16 (a list's or a table's row, a menu's item)
gap      = s                            between two widgets in a box
pad      = s                            inside a group's card
margin   = (3 * s + 1) / 2              a window's inside to its first widget
bar      = control + s                  a header bar, a path bar, a viewer's bar, an inline bar, a find bar
status   = small + s                    the status line
scrollbar= max(10, F - 2)
```

Fonts (each role from `F`, the theme naming only the face): `bold`, `title`, `italic` = F; `small` = max(9, F - 2);
`head` = (9 F + 3) / 7 (14 -> 18, 11 -> 14, 21 -> 27); `mono` = the user's `font-mono` size, else F.

The targets in pixels (logical pixels; the desktop scale of D66, which enlarges the picture on a card, multiplies
these again):

| | today 1x | **F 14 (default)** | F 11 | today 1.5x | **1.5x (F 21)** |
|---|---|---|---|---|---|
| step `s` / unit | 4 | **4** | 3 | 6 | **5** |
| control (button height) | 24 | **20** | 16 | 36 | **28** |
| row (list, table, menu) | 24 | **18** | 14 (18 with icons) | 36 | **26** |
| gap / pad | 8 / 8 | **4 / 4** | 3 / 3 | 12 / 12 | **5 / 5** |
| window margin | 16 | **6** | 5 | 24 | **8** |
| button: text + / least width | 32 / 80 | **16 / 48** | 12 / 36 | 48 / 120 | **20 / 60** |
| tabs | 28 | **22** | 18 | 42 | **30** |
| separator | 9 | **5** | 4 | 13 | **6** |
| header bar (tools, files, view, edit's find) | 36 + 1 / 32 | **24 + 1** | 19 + 1 | 54 + 1 / 48 | **33 + 1** |
| status line | 20 | **16** | 12 | 26 | **24** |
| scrollbar | 12 | **12** | 10 | 18 | **19** |
| panel height | 32 | **21** | 17 | 48 | **29** |
| window title bar (Daylight) | 30 | **22** | 18 | 30 | **30** |
| heading font | 20 | **18** | 14 | 30 | **27** |
| small font | 12 | **12** | 9 | 18 | **19** |
| bold, title, italic fonts | 14 | **14** | 11 | 21 | **21** |

Compared with MUI 3.8 (its default settings, knowledge base `amiga/mui-38-default-settings.md`: buttons the font +
4, window spacing 4/3, group spacing 6/3): Zenith stays a little roomier (F + s + 2 instead of F + 4) because its
controls are pictures with rounded corners and a focus ring; at a text size of 8 or 11 it is MUI's density.

**A 640 x 256 screen** (Daylight, one window under the panel, a header bar, a status line): today 32 + 30 + 37 + 20 =
119 pixels of furniture, 137 left for 5 rows of 24. After: 21 + 22 + 25 + 16 = 84, 172 left for 9 rows of 18; at
F 11, 17 + 18 + 20 + 12 = 67, 189 left for 13 rows of 14.

**Widths in text, not pixels.** Sidebars and fixed columns become widths in `s` (so they follow the font) and
smaller: Places 28s (112 at F 14, today 144), settings' sidebar 34s / 28s (136 / 112, today 168 / 136), help's 44s
(176, today 240), the viewer's info pane and calc's tape 48s (192, today 256), mail's folder list and From column
36s (144, today 176), software's detail pane at most 60s (240, today half the window), irc's tree 26s-40s and members
32s. The windows' first sizes in the tools (`N * 4`) become `N * U`. A grid cell stays tied to its 32-pixel icon:
`32 + 14 s` wide (88 at F 14, 74 at F 11).

**Button bars that do not fit** (mail's nine, pdf's seven) at 640: the kit's hbox gets one rule, no per-program
code: when a box of buttons is wider than its room, its buttons lose their least width first (text + 2s each), then
the ones at the end move into a "More" button's menu (the program's menu already has every action). Mail at 640 x 256
then shows Back ... Forward and More.

## 5. What changes in which interfaces

Read against docs/frozen-interfaces.md (D74 froze libzt's exports, the meaning of each exported function, and the
layouts of `zt_w`, `zt_win`, `zt_theme`, `zt_prefs`: they grow only at their end).

- **Values, not layouts (no ABI change):** `zt_th.unit`, `control`, `pad`, `gap`, `row`, `scrollbar` keep their
  meaning ("pixels at the scale") and get new values from the font; `zt_px(n)` stays "n units", the unit now `s`.
  Every program on the kit (the developer kit's examples and any third-party program too) becomes denser with no
  rebuild. **Flagged:** a program that drew a picture of its own sized in units (none of ours: the icons and the
  theme's parts are pixel-sized) would shrink with them. Said in the developer guide's next revision.
- **Additive, at the end of `struct zt_theme`** (with `__zl_abi_6` appended to display/zt/libzt.exports):
  `short margin, bar, status;` - the derived heights the hand-drawn programs and zx.c need, so the formula lives in
  one place (theme.c), not in each program. No new function.
- **The theme file** (display/zt/themes/*/theme; its format "not frozen yet, frozen when the package zenith first
  ships", frozen-interfaces.md D70 stages 4-5): the metric lines `unit`, `control`, `pad`, `gap`, `row` are no longer
  written by tools/mkthemes.py; a theme that still names them gets them as **least** sizes (never smaller than the
  formula's), so an older or a user's theme keeps working. New optional line `title-band Y0 Y1` (below). The font
  lines keep their faces; their sizes become the size at which the theme was drawn (used only when the user set none).
- **The settings file** (`~/.config/zenith/settings`): no new line. `font-ui NAME SIZE` keeps its form and now sets
  every role's size; `scale` unchanged.
- **The title bar:** the frame pictures are made again by tools/mkthemes.py with a 22-pixel title band at 1x (Heritage
  20, Undercity 21), and `frame`/`title` lines to match. So that the title bar also follows another text size, the
  session (zt_theme_publish, the client side) makes the frame picture's ARGB pixels taller or shorter before it uploads
  them: the rows `Y0..Y1` of the theme's `title-band` line are the stretchable middle of the title bar (plain colour in
  all three themes: Daylight's flat bar, Heritage's stripes repeat every 2 rows, Undercity's brushed grain), repeated or
  dropped to reach `title font + s + 4`, and `DPY_WM_STYLE2`'s `top`, `title` and `gady` follow. **No server change:**
  `struct dpystyle2` and `DPY_WM_STYLE2` are used with values in their frozen ranges.
- **The display protocol:** unchanged. **The kernel:** untouched. **The browser:** only zweb.c's tab strip height and
  font (its window, not its rendering; told to the browser helper before it is done).
- **The pixel-exact tests:** tools/zsmodel.py and tools/ztmodel.py draw the session's and the kit's expected pixels
  from today's numbers; zsession-test, zt-test, zfiles-test and others name widget coordinates (zfiles-test.sh:31-35's
  cells at `19 + 88 c`). They change with each step, in the same commit, from the same formulas (the models get the
  formula, not new constants).

## 6. Things decided here (delegated)

- One compact look for everyone, from the text size: no separate density setting (a bigger text size is the roomy
  look). Unless the partner wants a choice (question 2).
- The theme's metric lines as least sizes, not as the rule: the font decides.
- Bold and title fonts at the same size as the text (as AmigaOS: one screen font), headings 9/7 of it.
- The "More" overflow for button bars, in the kit, not per program.

## 7. Size and speed

The kit's formula is a few lines in theme.c (no new code path, the same layout passes); the frame picture's stretch is
a row copy at a theme's publish (about 1,600 x 60 pixels, once). Expected growth: libzt.1 under 400 bytes, zenith
under 300; each hand-drawn program smaller or equal (constants replaced by fields). Sizes measured and said in each
step's commit; no speed claims from FS-UAE.

## 8. The order of work (small steps, each visible on its own; my hours)

1. **Every font follows the size set** (theme.c: the roles from `F`; the title font too). Visible at once: buttons,
   titles, headings, small print shrink with Settings' size. Tests: the models' fonts. (2 h)
2. **The kit's spacing from the font** (theme.c's formula, the three new fields, zt.c/ztw.c/choose.c using `margin`,
   least widths, tabs, separators). Visible in every kit window: mail, irc, calendar, transfer, player, the browser's
   toolbar, dialogs, the file chooser. zt-test's and zsession-test's models. (4 h)
3. **The panel**: 21 high, menu titles 3s apart, window buttons as wide as their titles (between 16s and 30s), menus'
   rows `row` and side room 2s, the clock and the name in the UI font. (2 h)
4. **Title bars**: mkthemes.py's frames with the 22-pixel band, the `title-band` line, the stretch at publish. (4 h)
5. **The tools' shared parts** (zx.c): `bar`, buttons and segments in the UI font with 4s, the table's `row`, the
   tools' `N * 4` sizes in units; all ten tools denser at once. ztools-test's checks. (3 h)
6. **The hand-drawn programs, one commit each:** files (path bar, sidebar, columns), settings (sidebar, rows, label
   column), edit and term (tabs in `control + 2`, labels fitted; edit's find bar), view (bar, info pane), then mail's
   reader, irc, calendar's grid, help, calc, monitor, pdf, software, archive, shot, the clock's pop-up. (1-2 h each,
   about 14 h)
7. **The button bar's overflow into More** (the kit's hbox), then mail and pdf at 640. (3 h)
8. **The after pictures** with the same script, beside the before ones, for the partner; the developer guide
   (docs/zenith-dev-guide.md) says the new rule. (1 h)

About 33 hours in all. Steps 1-3 alone answer most of the partner's words (the fonts, the panel, the kit's spacing).

## 9. Questions for the partner

Answered 2026-12-19 by the main session (delegated; docs/decisions.md): 1 as proposed, 2 one look. 3 waits for the
partner, and with it step 3 (the panel keeps its sizes until then).

1. On a 640 x 256 screen, should Zenith pick a smaller text size by itself (11 instead of 14), or always use the size
   set in Settings? (Proposed: by itself while no size is set; a size set always wins.)
2. One compact look for everyone, or a "Compact / Roomy" choice in Settings? (Proposed: one look; a bigger text size
   makes everything roomier with it.)
3. "Bar is very wide": the top bar becomes 21 pixels instead of 32 and its window buttons as long as their names. Is
   that what you meant, or should it be as thin as Workbench's screen title bar (one line of text, about 15 pixels at
   size 11)?

## 10. As built

### 10.1 Step 1: every font follows the size (2026-12-19)

display/zt/theme.c: after the user's settings, `F` is the UI font's size (the user's `font-ui` size, else the theme's;
11 lines at the scale instead while the user set none and the screen is under 400 lines); bold, title and italic take
`F`, small `F - (F + 3) / 7`, head `(9 F + 3) / 7`, mono `F` unless the user set `font-mono`'s size. The theme's font
lines name the faces. The window titles follow through `zt_theme_publish`'s title font. docs/man/zenith.txt says the
rule. zt-test: its caps check expected 15, the server says 31 since D78's `DPYCAP_PIXELS` (a stale check, fixed).

### 10.2 Step 2: the kit's spacing from the font (2026-12-19)

- display/zt/theme.c: after the fonts, `s = max(2, (F + 2) / 4)`; `unit` s, `control` F + s + 2, `row` F + s (at least
  the 16-pixel icon + 2), `pad` and `gap` s, `scrollbar` max(10, F - 2), each at least the theme's line when it has one;
  the new `margin` (3 s + 1) / 2, `bar` control + s, `status` the small font + s. The three themes and
  tools/mkthemes.py no longer write `unit`, `control`, `pad`, `gap`, `row` (nor `scrollbar`, but Heritage's wider 16).
- display/zt/zt.h: `struct zt_theme` grows at its end by `margin`, `bar`, `status`; `__zl_abi_6` (zlstart.c,
  libzt.exports); docs/frozen-interfaces.md says it.
- display/zt/zt.c, ztw.c: a window's margin `margin` (16 -> 6), a button at least 12 units (80 -> 48), tabs
  `control + 2`, a separator `unit + 1`, a grid cell the 32-pixel icon + 14 units wide (88 at 14 lines), the inline
  bar `bar`.
- display/zenith/panel.c keeps its own sizes (the old 4-pixel unit at the scale, `PU`) until step 3.
- The hand-drawn programs read `zt_th.control`, `row`, `pad` and `U` already, so they become denser with the kit
  (a tool's header 36 -> 32, a path bar 32 -> 28 at 14 lines); their own sizes follow in steps 5 and 6.
- display/ztools/monitor.c (found in the before pictures): a card is at least as tall as the memory card's lines and
  the memory card draws only the lines inside it, so a low window clips the cards instead of drawing one over the next.
- The themes' `pack.1x` made again (tools/mkthemes.py: the pack carries the theme file's hash; only the packs and the
  metric lines changed, the pictures are the same).
- Tests (FS-UAE fast mode, 2026-12-19): zt-test 35 PASS (every pixel of the check scenes as the model's: the frames
  did not change); zsession-test 23 PASS (its click on the Controls window moved inside the now smaller window);
  zfiles-test 17 PASS (the layouts it expects: the view at 0,28, and at 640 x 256 the places 108 wide and 7 list rows
  instead of 5); zsettings-test 44 PASS. ztools-test ran past this run's 90-minute limit after its last picture; its
  41 checks read from the serial log pass, the four that read files from the image (lost with the limit) were not
  checked.
- Sizes (this branch's start against step 2 and the monitor fix, measured): /lib/libzt.1 98,296 -> 98,536 bytes
  (+240), zenith 64,104 -> 64,120 (+16), zenith-monitor 32,420 -> 32,500 (+80).
- After pictures (the same script and names as section 2's): at 640 x 512 mail's account form fits with its buttons;
  the browser's toolbar is 20 high with buttons as wide as their words; the monitor's cards no longer overlap; at
  640 x 256 (11 lines by itself) files shows 7 list rows instead of 5. Still to come in later steps: the panel (step 3,
  the partner's), the title bars (step 4), the tools' first window sizes (calc still runs past a 256-line screen,
  step 5).

### 10.3 Step 5: the tools' shared parts (2026-12-19)

- display/ztools/zx.c: a tool's header is the kit's bar (`zx_head_h`, 36 -> 24 at 14 lines; calc, help, mdview,
  monitor, pdf, software, archive, connect), the inline bar too (`zx_bar_h`, 32 -> 24); a button and a segment are their
  words + 4 units (24 -> 16 pixels of padding).
- The tools' first and least window sizes are written at the 4-pixel unit (`150 * 4`): zx_connect makes them follow
  the kit's unit, and a least size is never more than the screen leaves (16 pixels across, 48 down). The calculator's
  least height was 240 on a 256-line screen: its window ran past the bottom; now it fits and lays its keys out in what
  it gets.
- The tools' own widths in units, smaller: help's sidebar 60/44 -> 44/36 units, calc's tape 64/48 -> 48/40, pdf's
  thumbnails 34 -> 28, software's details at most 60 units (the list takes the rest).

### 10.4 Step 6: the hand-drawn programs (2026-12-19, first round)

- zenith-files: the path bar the kit's bar (28 -> 24), the status line the kit's, the Places sidebar 36 -> 28 units,
  the filter 48/32/24 -> 40/28/20 units, an icon cell the kit's grid cell (the icon + 14 units).
- zenith-settings: the sidebar 42/34/30 -> 34/30/26 units, a control row the kit's bar (32 -> 24).
- zenith-edit: tabs `control + 2`, the find bar one row the kit's bar, its label column as wide as "Replace" (was a
  fixed 64 pixels), its buttons' words + 4 units; the status line the kit's.
- zenith-view: the bottom bar the kit's bar (32 -> 24), the info pane 64/48 -> 48/40 units.
- zenith-mail: the folder list and the From column 44 -> 36 units. zenith-irc: the tree 30-52 -> 26-40 units, the
  members 40 -> 32.
- zenith-term: no change needed: its tabs are `control`, which follows the font since step 2 (labels no longer cut).
- Tests (FS-UAE fast mode, 2026-12-19, steps 5 and 6 together): zfiles-test 17 PASS (its layouts: the view at 0,24,
  at 640 x 256 the places 84 wide and 8 list rows), zedit-test 15, zsettings-test 44, zview-test 23, zirc-test 22,
  ztools-test 49 (all). zmail-test: the same 20 PASS and 10 FAIL as at this branch's start (sending through tlspipe
  runs out of memory on the 8 MB machine; not D108's).

### 10.5 Step 7: a row of buttons wider than its room (2026-12-19)

display/zt/zt.c, for every kit row (`zt_hbox`) of two or more buttons, with no change to programs: when the row is
wider than its room, its buttons first give up their least width (their words and two pads); if it is still too wide,
the kit adds its own **More** button at the row's end (made once, `ZWX_KIT`) and moves the row's buttons into it from
the last one back (`ZWX_OVER`: given no room, not drawn, not focused, not hit). More opens a menu under itself: a
frameless `WK_OVERLAY` window (in front, given the keys) with a card of buttons, one for each button that had no room,
disabled ones disabled; a pick calls the hidden button's own callback, Esc, More again or a press in another of the
program's windows closes it. zt.h names the two `xflags` bits (kit-internal values in a field that already exists: no
layout change). Mail's nine-button toolbar at 640 pixels shows its first buttons and More.

Tested (2026-12-19, steps 6 and 7 together, FS-UAE fast mode): zt-test 37 PASS (ztgallery `more`: seven buttons in a
300-pixel window; Back .. Forward shown, Delete and Check in More; More clicked, its first item calls Delete's callback,
not Check's; the overlay check after it finds no menu left open), zsession 23, zsettings 44, transfer 37, zirc 22,
zdev 16, zfiles 17, ztools 49, browser 134 PASS; zmail, calendar and player with the same failures as before D108
(tlspipe's memory, the 1970 clock, the no-ranges stream). zt-test's caps check now tests the bits it knows (the
server says 127 since D107).

### 10.6 Step 6, second round (2026-12-19)

zenith-shot's window margins the kit's margin (16 -> 6 at 14 lines); zenith-monitor's cards 12 -> 8 apart and from the
edge; the Markdown viewer's (and help's) gap between blocks and a code block's padding 12 -> 8; zenith-settings' label
column at most 30 units (144 -> 120) and its pane's margins 16 -> 12; zenith-mail's reader the kit's margin (16 -> 6).
