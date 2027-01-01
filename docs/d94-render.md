# D94: rendering like Firefox: a measured harness, the gap list, the fixes

Branch `d94-render`, 2026-12-18. The browser (`zenith-web`, `zenith-web-js`: NetSurf 3.11, docs/d82-browser.md) is
compared with Firefox page by page and element by element, and the biggest gaps that real sites hit are fixed first.

## 1. In plain words

The partner: "Everything that doesn't behave as a modern day browser honestly bothers me. Incorrect rendering and so
on." So the browser is now measured against Firefox on 20 small pages that use what real sites use (text, boxes,
flex, grid, positioning, floats, tables, forms, lists, pictures, backgrounds, units, media queries, transforms,
overflow, shrink-to-fit, a typical front page). The first round fixed the text size (every text was drawn 13.5 %
too small), the default text size, CSS units, flex boxes' margins and order, line heights, the browser's own style
sheet (form fields, block margins), placeholders, gradient backgrounds and the "12,345.6 kr" that wrapped beside
a button. On average the share of elements placed
and sized as Firefox does went from 36 % to 56 % (zenith-web) and 62 % (zenith-web-js); sizes alone from 60-61 %
to 77 % and 80 %.

## 2. The harness (`tools/browser-render.sh`)

- **The pages**: `tools/tests/browser/render/*.html`, generic, each element of interest with an `id`.
- **Zenix's side**: NetSurf's core and libraries as Zenix builds them (ports/netsurf), the PC's headless front ends
  (`tools/host/browser-host.c`, without and with JavaScript; built by `tools/browser-host-test.sh` with `HOST_OUT`).
  With `ZFONTS=display/ttf` the host measures text exactly as zplot.c does on Zenix: the Go fonts at the server
  sizes `zfont.h` picks, each character's advance in whole pixels as ttf2font makes it, at `SCALE` the measuring at
  the drawn size divided back. `BOXES=1` prints each element's border box in CSS pixels (an inline element: its
  font's content area, as Firefox's `getBoundingClientRect` gives it).
- **Firefox's side**: `tools/browser-render-ff.cjs` (puppeteer-core from `NODE_PATH`, not part of Zenix; headless,
  a profile of its own) loads each page, gives every element the Go font of its kind (monospace: Go Mono; 600 and
  bolder: Go Medium) with no kerning or ligatures, hides the scroll bar, and dumps `getBoundingClientRect` of every
  element with an id, and a full-page screenshot.
- **The score** (`tools/browser-render.py`): an element matches when its left, top, width and height are each
  within max(3 px, 5 %) of Firefox's. "boxes" counts full matches, "sizes" width and height only (an error above
  shifts everything below: both are said). "pixels" compares Firefox's screenshot with the host's drawing orders
  painted in the same fonts, as 8 x 8 tiles (a tile differs when its mean colour is more than 40 off): text
  antialiasing washes out, a missing background, gradient, rounded corner or shadow does not. Box positions were
  chosen as the main score because they are exact and font-agnostic once both sides use the same font; a pixel
  diff of text is noise. Out: `OUT/report.txt` (every element, ff vs zj), `OUT/NAME.side.png` (Firefox | Zenix).
- Run: `NODE_PATH=.../node_modules tools/browser-render.sh OUT [page...]` (`SCALE=150` for a 1.5x desktop).

## 3. The gaps and the scores

Before = main (D93) measured with the same harness; after = this branch. "boxes / sizes" per page, zenith-web
(no JavaScript) and zenith-web-js:

| page | zenith-web boxes | sizes | zenith-web-js boxes | sizes |
|---|---|---|---|---|
| backgrounds | 100 → 100 % | 100 → 100 % | 100 → 100 % | 100 → 100 % |
| box | 74 → 89 % | 89 → 95 % | 74 → 89 % | 89 → 95 % |
| flex | 1 → 51 % | 55 → 88 % | 1 → 81 % | 58 → 93 % |
| floats | 14 → 57 % | 57 → 86 % | 14 → 57 % | 57 → 86 % |
| forms | 0 → 6 % | 29 → 65 % | 0 → 6 % | 29 → 65 % |
| grid | 0 → 0 % | 11 → 11 % | 0 → 0 % | 18 → 18 % |
| images | 50 → 50 % | 92 → 92 % | 50 → 50 % | 92 → 92 % |
| inlineblock | 32 → 59 % | 59 → 95 % | 32 → 59 % | 59 → 95 % |
| lists | 70 → 90 % | 75 → 100 % | 70 → 100 % | 75 → 100 % |
| media | 100 → 100 % | 100 → 100 % | 100 → 100 % | 100 → 100 % |
| overflow | 71 → 71 % | 86 → 86 % | 71 → 71 % | 86 → 86 % |
| paint | 100 → 100 % | 100 → 100 % | 100 → 100 % | 100 → 100 % |
| position | 57 → 79 % | 64 → 86 % | 57 → 79 % | 64 → 86 % |
| shrink | 4 → 83 % | 9 → 87 % | 4 → 83 % | 9 → 87 % |
| site | 9 → 30 % | 17 → 43 % | 9 → 87 % | 17 → 87 % |
| tables | 31 → 41 % | 34 → 45 % | 31 → 41 % | 34 → 45 % |
| textmisc | 6 → 6 % | 62 → 62 % | 6 → 6 % | 62 → 62 % |
| transforms | 0 → 0 % | 67 → 67 % | 0 → 0 % | 67 → 67 % |
| typography | 3 → 80 % | 77 → 97 % | 3 → 80 % | 77 → 97 % |
| units | 7 → 27 % | 7 → 27 % | 7 → 47 % | 27 → 47 % |
| **mean** | **36 → 56 %** | **60 → 77 %** | **36 → 62 %** | **61 → 80 %** |

Pixels (tiles): mean 92 → 94 % (zenith-web) and 92 → 95 % (zenith-web-js; backgrounds 76 → 84 % from gradients).
At the 1.5x desktop scale (`SCALE=150`: the host draws 1.5x, Firefox's viewport is the same CSS width) the means
are 55 / 76 % and 60 / 80 %: text measured at the drawn size and divided back lays out as at 1x, so the PiStorm's
1600 x 1200 desktop gets the same layout (form fields included).

"paint" and "backgrounds" score 100 % on boxes because rounded corners, shadows, opacity and gradients do not move
boxes: their gap is in the pixels column.

The gap list, ranked by how often real sites hit it (fixed ones marked):
1. **Text size** (fixed): a server font's size is its height in lines, which fits the Latin-1 extent: a 16-line Go
   has a 13.8-pixel em, so every text was drawn 13.5 % small, and sizes snapped to seven steps.
2. **Default text size** 14 pixels, not 16 (fixed); NetSurf's 90 dpi made ems and rems 6 % small (fixed).
3. **The browser's own style sheet** (fixed): body line-height 1.33, form fields in the page's text size, block
   margins unlike every other browser's.
4. **Flex** (fixed): a flex box's own margins lost; `order` ignored; `flex-basis` with border-box counted padding
   twice (three cards could not share a row).
5. **Line height and baseline** (fixed): `normal` was 1.3 em (62 pixels at 48, Firefox 57), text sat at 0.75 of
   its line.
6. **Units** (fixed): vh/vw swapped, each unit rounded to whole pixels first.
7. **Placeholders** (fixed): never shown.
8. **Shrink-to-fit flex boxes** (fixed): a flex row's gaps were not counted in its widths, so a flex item that is
   itself a flex box was too narrow and its last item wrapped ("12,345.6 kr" beside a PDF button on two lines;
   the shrink page's `head` row now matches Firefox element for element).
9. **Gradients** (fixed in zenith-web-js: the mean colour; zenith-web still drops the declaration).
10. **Grid** (left): zenith-web-js approximates it as a wrapping flex box; zenith-web lays it out as blocks.
11. **calc() with mixed units** (left): libcss 0.9.2 has no calc; zenith-web-js folds one unit only.
12. **Rounded corners, shadows, opacity** (left): libcss 0.9.2 parses none of them.
13. **Text details** (left): letter-spacing, word-spacing, text-overflow: ellipsis, word-break / overflow-wrap,
    justify, quotes.
14. **Tables' automatic column widths** (left): NetSurf shares the spare width differently (Qty 143 px, Firefox 109).
15. **Transforms** (left): none (a centred `translate(-50%, -50%)` dialog lands off centre).
16. **Forms' details** (left): a select's arrow room, a textarea's cols/rows, the space between two fields.
17. **display: flow-root, aspect-ratio, object-fit** (left).

## 4. What was fixed, and where

- `ports/netsurf/zenix/zfont.h` (new), zplot.c: the font whose em is the CSS size; every line up to 24, then
  every second to 40, every fourth to 64 (each size costs the server one ttf2font run, cached on disk).
- zweb.c: `font_size` 120 (16 pixels), `nscss_screen_dpi` 96.
- **The display server's font table** (display/server/font.c `NTF`) 16 → 32 fonts, and the share one client may
  hold (`TF_PERCL`, dpyd.h) 8 → 12. Found in FS-UAE, not by the PC harness: the kit holds 6 fonts in every client,
  so the browser got 2 sizes of its own; the third (the body text's 18 lines on js.html, after a 13.3-pixel field
  and a 32-pixel heading) was refused and zplot.c drew it silently in the kit's 14-line font. At 1.5x the table
  itself was full (the desktop's and the kit's scaled fonts): 4 slots were left, so the report page's 6 sizes were
  given back and loaded again at every drawing, and a refused one drew in a kit font larger than its box. Now the
  browser holds the kit's 6 and up to 6 of its own (OWNFONTS), and zplot.c gives back its least recently used own
  font and asks again when the server refuses one. tools/zenith-test.sh's DPY_CAPS check says 32.
- **The cost of more sizes**: each new size is a ttf2font run in the server the first time, then a file in
  /var/cache/fonts. Measured in FS-UAE (68020): 15 lines 4.8 s, 17 lines 8.5 s, 38 lines (Go Medium) 14.3 s. Pages
  bring more distinct sizes than the old seven steps, so a fresh disk pays a few of these once per size.
- Zenix patch 0015 (libcss unit.c, layout.c, layout_flex.c, redraw.c): units, a flex box's margins, `order`, the Go
  font's normal line height (ascent and descent each rounded up after rounding to 64ths: 20 at 16, 57 at 48) and its
  baseline (half the leading above the ascent).
- Zenix patch 0016 (default.css, layout.c, layout_flex.c, form_internal.h, box_textarea.c, form.c, redraw.c):
  Firefox's UA defaults, 13-em text fields, placeholders, border-box flex-basis.
- Zenix patch 0017 (layout.c, layout_flex.c): column-gap between flex items in both browsers (0010 had it in
  zenith-web-js only; zenith-web has no `gap:` shorthand, libcss 0.9.2 parses only column-gap), and a flex row's
  gaps counted in its minimum and maximum widths.
- zcssvar.c (zenith-web-js only): a gradient background as the mean colour of its opaque stops.

**Sizes** (68k, -Os, .zx, against main built the same way): zenith-web 1,152,364 → 1,154,512 bytes (+2,148),
zenith-web-js 2,108,180 → 2,111,664 (+3,484); displayd-zenith's table 16 more entries of static data. The style sheet (`/usr/share/zenith-web/default.css`, shipped with
the program) changed too: a build without it draws with 3.11's.

## 5. Tests

- `tools/browser-host-test.sh`: 130 PASS (after the move to 96 dpi in the host too, as zweb.c).
- `tools/browser-render.sh`: the table above.
- `tools/browser-test.sh` in FS-UAE (68020, fast mode): `ZWEB_ONLY=js` 48 PASS, `ZWEB_ONLY=scale` 8 PASS
  (*verified* 2026-12-18).
- `tools/zenith-test.sh` (the display server): 13 checks; its DPY_CAPS check expected flags 15, but the server has
  said 31 since DPYCAP_PIXELS (16) came: corrected with the table's 32.

## 6. FS-UAE results

- Five places the browser test clicks were read off D93's drawings (js.html's button, the report's PDF button at
  1x and 1.5x, jsform's field and button at 1.5x); with 16-pixel text they moved and were measured again from this
  round's screenshots. `clickin` adds the first window's inside corner, (40, 78), also at 1.5x where the window
  sits elsewhere.
- At 1x the report page's "12,345.6 kr" stands on one line beside its PDF button (it wrapped before), the stats'
  labels and numbers, the badge and the week row as in Firefox. At 1.5x the same, every text at its size (after
  the font table's change; before it, sizes were given back and loaded at every drawing).
- Each new font size costs a ttf2font run on a fresh disk (section 4); after that the cached file loads at once.

## 7. Next round

In order: real CSS grid tracks in the core (fixed, fr, minmax, auto-fit, spans, areas: a layout of its own in
layout_flex.c's manner; libcss needs the grid properties first), mixed-unit calc() kept to layout time, rounded
corners (border-radius parsed by libcss and drawn by zplot.c as spans), letter-spacing and text-overflow, the
table column widths, translate() for positioned boxes, then the gradient in zenith-web.

## 8. Round 2 (D98, branch d98-render2, 2026-12-18): grid, mixed calc(), rounded corners

All three live in zenith-web-js only, on one idea: libcss 0.9.2 cannot parse grid, calc() of mixed units or
border-radius, so the CSS rewrite (zenix/zcssvar.c, zenith-web-js's) writes what libcss does understand and
carries the rest to the layout in properties NetSurf computes but never draws:
- **counter-reset / counter-increment names** carry a grid container's and an item's declarations
  (`zg:1`, `zgc:<columns>`, `zgr:`, `zga:<areas>`, `zgar:`, `zgac:`, `zrg:<row gap>`, `zji:`; items `zic:`, `zir:`,
  `zia:`, `zjs:`; the characters escaped into one identifier). libcss cascaded named counters as "inherit" (the
  value was never set), so no element had counters at all: fixed in patch 0021.
- **the `content` string** carries mixed calc()s and the radius: `content:"zc w=calc(100% - 40px)|br=8px"`.
  `content` is drawn only for ::before/::after, so a rule for a pseudo-element gets no carrier (its stand-ins stay).
  The property itself gets a stand-in length whose fraction is 7/1024 (`760.0068359375px`): the layout takes the
  carrier only when it finds that mark, so a later rule that sets the property plainly still wins.
- A later rule's counter-reset or content for the same element replaces an earlier one's: the grid container is
  recognised by its template too, and `gap:` with one value carries nothing (column-gap serves both axes).

**Patch 0021, grid** (layout_flex.c, `layout_grid`, zenith-web-js's copy only): tracks (lengths, %, fr, auto,
min-content, max-content, minmax(), fit-content(), repeat() with a count, auto-fill, auto-fit), line names,
grid-template-areas, items by line numbers (negative too), spans, area names and line names, auto placement row by
row (sparse), column sizing (fixed, content up to the limits, fr with inflexible tracks, auto tracks stretched),
the items laid out at their areas' widths, rows from their heights (fixed, auto, minmax, fr and stretched auto rows
in a container of a set height), gaps, justify-content for the tracks, justify-items/-self and align-items/-self.
Also mapped: `place-items`, `place-self`, `start`/`end`/`normal` in align-items/-self and justify-content.
Not done: subgrid, dense packing, grid-auto-flow: column, tracks sized by items spanning several intrinsic tracks,
baseline alignment. A new page `grid2.html` (card lists, named lines, a dashboard of areas, max-content/min-content,
fit-content, spans, a grid inside flex, negative lines).

**Patch 0022, calc()** (layout_internal.h, layout.c, layout_flex.c): width, height, min/max sizes, margins and
paddings (their shorthands are split into sides) and flex-basis; the evaluator (+ - * /, parentheses, calc, min,
max, clamp; px % em rem vw vh vmin vmax pt ch ex) works against the containing block's width. Percentages of a
height and left/right/top/bottom are not done (the stand-in is used).

**Patch 0023, rounded corners** (redraw.c): the first radius of border-radius (or a corner's), 50 % of the border
box's width for circles; a plain background colour drawn as a rounded polygon (6 steps a quarter circle), a uniform
solid border as a rounded ring around it or alone. Pictures as backgrounds, borders of mixed styles and clipping
the content to the curve are not done.

**Scores** (boxes / sizes, zenith-web-js; zenith-web unchanged): grid 0 → 100 % / 18 → 100 %, grid2 (new) 15 →
100 % / 90 → 100 %, units 47 → 93 % / 47 → 93 %, the mean over all pages 62 → 71 % boxes, 80 → 87 % sizes; the
paint page's pixels 96 → 97 % (the rounded boxes, the circle, the rounded border). The modern corpus's grid and
calc checks pass now (taken off XFAIL in tools/browser-host-test.sh).

**Sizes** (68k .zx, against main's release build): zenith-web-js 2,125,336 → 2,146,616 bytes (+21,280: grid ~10
KB, calc ~8 KB, rounded corners ~2 KB, the rewrite's carriers); zenith-web 1,155,552 → 1,157,124 (+1,572: the
mark test at each length of layout_find_dimensions and the rounded-corner hook's pointer test, both pointers NULL
in zenith-web). Inline elements (a `<span>` badge) keep square corners.

**Tests**: tools/browser-host-test.sh 130 PASS (the grid and calc checks of the modern corpus off XFAIL; polygons
printed with their bounding boxes, `pbox`, which the badge/button checks read); tools/browser-test.sh in FS-UAE
(68020, fast mode) js 48 PASS, scale 8 PASS, the report page's PDF button drawn rounded (*verified* 2026-12-18).

**Next round**: letter-spacing and text-overflow: ellipsis; the `gap:` shorthand in libcss (zenith-web); table
column widths; translate() (a carried offset at redraw); box-shadow and opacity as cheap approximations; grid and
calc for zenith-web (the rewrite hook in both builds: about 25 KB) if the partner wants them there.

## 9. Round 3 (D100, branch d100-render3, 2026-12-18): the real properties in libcss, both browsers

Round 2's carriers (grid in counter-reset/-increment names, calc() and radii in the `content` string, a 7/1024
mark on lengths) would have misdrawn pages that use counters or content themselves, and lived in zenith-web-js
only. They are gone: **Zenix patch 0024 teaches libcss the properties.**
- `parse/properties/zenix.c` (ahead of the usual handlers in language.c): grid-template-columns/-rows/-areas,
  grid-template, grid-auto-columns/-rows/-flow, grid-column/-row(-start/-end), grid-area, justify-items,
  justify-self, row-gap, gap/grid-gap (the column part is column-gap's own length), place-items/-self/-content,
  border-radius and its four corners, and the keywords start, end, normal, left, right, self-start, self-end of
  align-items/-self/-content and justify-content. The grid, row-gap and radius values are kept as their text: 17
  new CSS_PROP_* opcodes, an interned string a property in the computed style (`css_computed_zx()`), cascaded,
  "inherit"ed and compared like every other property (select/properties/zenix.c; the arena compares the
  pointers, which interning makes equal for equal text).
- calc(), min(), max(), clamp() in any length (parse/properties/utils.c): the expression is interned once in a
  table (zcalc.c, at most 1,024) and the length holds its index with a new unit, CSS_UNIT_CALC. unit.c works it
  out: `css_unit_calc2device_px()` against a percentage base (layout_find_dimensions, offsets, text-indent, table
  widths, flex-basis), the other conversions with percentages as 0, font-size against the parent's size and the
  viewport the last layout had. Fixed-width checks of the min/max pass treat a calc() width like a percentage.
- NetSurf: a grid box is a flex box (css/utils.h) that layout_flex.c lays out as a grid (round 2's code, reading
  the properties); redraw.c draws the four radii.
- Proof of no clash: `tools/tests/browser/render/clash.html` puts counters (counter-reset/-increment, counter() in
  ::before) and ::before/::after content on grid containers and items, calc() and rounded boxes: 100 % as Firefox in
  both browsers.

**Zenix patch 0025**, both browsers: letter-spacing and word-spacing (plot_font_style_t carries them; zplot.c and the
PC host measure every character with them and draw a spaced run a character at a time); transform's translate(),
translateX(), translateY() move the box and its contents as relative positioning does (scale and rotate not
drawn); box-shadow's first outer shadow as one fill mixed with what is under the box (a blur widens it by half and
halves its opacity); text-overflow: ellipsis cuts a clipping box's text at its content edge by characters with
"…"; inline backgrounds (badges) get their rounded corners. libcss keeps transform, box-shadow and text-overflow
as text like 0024's properties. New render page `spacing.html`.

**Scores** (21 pages of round 2; boxes / sizes): zenith-web 53 / 74 % → 73 / 87 %, zenith-web-js 71 / 87 % →
74 / 87 %; transforms 17 → 67 % (both); grid, grid2 0 → 100 % in zenith-web; units 27 → 80 % (zenith-web: no
var() there). clash.html 100 %, spacing.html 78 % (the badges' measured widths: the harness's inline boxes leave
out their padding, the drawing is right). The modern corpus has no known failure left (XFAIL empty).

**Sizes** (68k .zx, against release 2026121810): zenith-web 1,157,124 → 1,187,244 bytes (+30,120: libcss's parser
and properties ~7 KB, calc ~4 KB, grid ~10 KB, radii, shadow, spacing, translate, ellipsis ~9 KB); zenith-web-js
2,146,616 → 2,152,524 (+5,908: the carriers' rewrite code went, 0025 came).

**Tests**: tools/browser-host-test.sh 130 PASS; FS-UAE: section 10.

**Next**: table column widths, word-break/overflow-wrap, opacity, scale()/rotate() (drawing), a real blur.

## 10. Round 3 in FS-UAE

tools/browser-test.sh (68020, fast mode) on the final build: js 48 PASS, scale 8 PASS (*verified* 2026-12-18). The
report page draws its PDF button and its "+4h OT" badge (an inline box) with rounded corners, its grid and its
flex rows as in Firefox.

## 11. Round 4 (D102, branch d102-render4, 2026-12-18): tables, breaking words, opacity, scale, real-world pages

**Zenix patch 0026**, both browsers:
- **Table column widths as Firefox's automatic layout** (layout.c): each column's minimum and preferred width,
  given width and percentage found as Firefox does (once a cell gives its column a width, the preferred width is
  the largest given one; a cell's given width is its border box's), `<col>` and `<colgroup>` widths first (their
  style selected again at layout: box_construct.c `box_style_of`, after `nscss_invalidate_node_data`, or libcss
  asserts on a second selection; `width=""` on them through hints.c), then cells of one column, then spanning cells
  by their span; a span's widths and the table's width shared out in Firefox's four steps (all at minimum,
  percentage columns at theirs, given ones at theirs, all at preferred; above that auto columns grow by their
  preferred widths). An auto table is min(available, preferred) wide, its preferred width large enough for each
  percentage column's share. `table-layout: fixed` with a given width: the `<col>`s' and first row's widths, the
  rest equally. NetSurf 3.11 shared the spare width its own way (Qty 143 pixels where Firefox gives 109).
- **Breaking words**: libcss keeps `word-break` and `overflow-wrap` (`word-wrap`) as text, inherited (a clean
  style's NULL takes the parent's, the root's initial is "normal"). A word that does not fit on its own line breaks
  where the line ends for overflow-wrap: break-word/anywhere and word-break: break-all/break-word (the last three
  also make one character the minimum width). **Lines break after a hyphen between letters and after a slash
  before a letter or digit**, as Firefox's line breaker does (found by measuring: "long-|distance",
  "example.com/|path"; the front ends' split and the core's minimum width use the same rule). **Soft hyphens**:
  no width (zplot.c, the PC host), drawn as nothing, as "-" where a line ends; hubbub gives each `&shy;` a text
  node of its own, so NetSurf's break between boxes takes it; one inside a text node is a break point too.
- **opacity**: a box with opacity below 1 is drawn, with all it holds, through plotters that mix each colour
  with the colour under the box (nested ones multiply); pictures are drawn unmixed. **Opacity 0 is drawn as 1**:
  NetSurf runs no transitions or animations, and fade-ins start at 0, so content would stay hidden for good; found
  by the host test's droppoint.se check (its theme button has `opacity: 0` until `html.js .theme-toggle` gives 1;
  the class is there when the scripts have run, yet the button's style stays at 0 here: a stale style, not yet
  understood; a small page doing the same works).
- **transform**: `scale()` (scaleX/scaleY when both agree; a flip's size only) draws the box and its contents at
  that scale about its centre (NetSurf's redraw scale: fonts at the scaled size). `rotate()` turns only the box's
  background colour and solid borders (polygons about its centre, past its own clip: diamonds, chevrons made of two
  borders, rotated badges); text and pictures in it stay unturned: turning glyphs would need a rotated font
  renderer, too costly for now.
- **Text fields in flex and grid boxes** are flex items again (box_construct.c: their converter made an
  `<input>` an inline block after the blockification, so a search field with `flex: 1` never grew; buttons stay
  inline blocks: as blocks they lost their contents).
- **A grid container's min-height** fills like a height (fr and auto rows stretch: a dashboard's full-height
  sidebar).

**The harness**: an inline element's box now ends at its right padding and border (Firefox's
getBoundingClientRect; the badges of spacing.html were the harness's error); a scaled box is reported where it is
drawn. **New pages**: tables2 (width attributes, colspan wider than its columns, nested tables, fixed layout,
percentages), wrap (break-word, anywhere, break-all in a cell, soft hyphens, inherited overflow-wrap, a long URL in
a flex row), and five real-world-like ones written for this round: rw-news (header and nav in flex, an ellipsis
ticker, a 2fr/1fr lead, a card grid), rw-docs (a sidebar in flex, code, kbd, a note, an options table, pre),
rw-blog (a centred article, an avatar, blockquote, a gradient figure, tag pills), rw-shop (a search bar in flex,
filters, an auto-fill grid of product cards with badges and prices), rw-dash (a grid app with min-height, stat
cards, bars, a table with pills, a progress bar).

**Scores** (boxes / sizes, zenith-web | zenith-web-js; before = main, the same harness and pages):

| page | zenith-web boxes | sizes | zenith-web-js boxes | sizes |
|---|---|---|---|---|
| backgrounds | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| box | 89% → 95% | 95% → 100% | 89% → 95% | 95% → 100% |
| clash | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| flex | 81% → 81% | 93% → 93% | 81% → 81% | 93% → 93% |
| floats | 57% → 57% | 86% → 86% | 57% → 57% | 86% → 86% |
| forms | 6% → 6% | 65% → 65% | 6% → 6% | 65% → 65% |
| grid | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| grid2 | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| images | 50% → 50% | 92% → 92% | 50% → 50% | 92% → 92% |
| inlineblock | 59% → 59% | 95% → 95% | 59% → 59% | 95% → 95% |
| lists | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| media | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| overflow | 71% → 71% | 86% → 86% | 71% → 71% | 86% → 86% |
| paint | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| position | 79% → 79% | 86% → 86% | 79% → 79% | 86% → 86% |
| rw-blog | 63% → 63% | 89% → 89% | 63% → 63% | 89% → 89% |
| rw-dash | 69% → 100% | 73% → 100% | 69% → 100% | 73% → 100% |
| rw-docs | 41% → 41% | 68% → 91% | 41% → 41% | 73% → 95% |
| rw-news | 73% → 73% | 100% → 100% | 73% → 73% | 100% → 100% |
| rw-shop | 80% → 90% | 95% → 100% | 80% → 90% | 95% → 100% |
| shrink | 83% → 83% | 87% → 87% | 83% → 83% | 87% → 87% |
| site | 87% → 87% | 87% → 87% | 87% → 87% | 87% → 87% |
| spacing | 78% → 100% | 78% → 100% | 78% → 100% | 78% → 100% |
| tables | 41% → 97% | 45% → 100% | 41% → 97% | 45% → 100% |
| tables2 | 76% → 100% | 76% → 100% | 76% → 100% | 76% → 100% |
| textmisc | 6% → 94% | 62% → 94% | 6% → 94% | 62% → 94% |
| transforms | 67% → 83% | 67% → 83% | 67% → 83% | 67% → 83% |
| typography | 80% → 80% | 97% → 97% | 80% → 80% | 97% → 97% |
| units | 80% → 80% | 80% → 80% | 93% → 93% | 93% → 93% |
| wrap | 0% → 0% | 27% → 73% | 0% → 0% | 27% → 73% |
| **mean** | 71% → 79% | 84% → 93% | 71% → 79% | 85% → 93% |

What is left on these pages: wrap's boxes all sit a few pixels low after its first box (a URL line Firefox fits
in 160 pixels with fractional advances, ours with whole pixels does not: a font measure, not layout); rw-docs and
rw-blog likewise (lines a pixel taller, inline code wrapping differently); rw-blog's gradient in zenith-web (pixels
79 %: zenith-web drops gradients); forms (6 %) and images (50 %) unchanged.

**Sizes** (68k .zx, against main built the same way): zenith-web 1,187,244 → 1,198,244 bytes (+11,000: the table
layout ~4 KB, word breaking and soft hyphens ~2.5 KB, the opacity plotters ~1.5 KB, scale and rotate ~2 KB, libcss
two properties and the flex/grid fixes); zenith-web-js 2,152,524 → 2,163,744 (+11,220).

**Tests**: tools/browser-host-test.sh 130 PASS; FS-UAE: section 12.

**Next**: why droppoint.se's theme button keeps a stale `opacity: 0` (then draw opacity 0 as hidden where no
animation or transition is involved), rotated text (a rotated glyph run in zplot.c), opacity for pictures (the front end mixing a bitmap),
`outline` (focus rings: NetSurf draws none), dashed and dotted borders as Firefox draws them, `::marker`/quotes
(`open-quote` is not generated), forms' details (the 6 % page), gradients in zenith-web, a real blur.

## 12. Round 4 in FS-UAE

tools/browser-test.sh (68020, fast mode): `ZWEB_ONLY=js` 48 PASS on the build before the last commit (opacity 0
drawn as 1, buttons left inline blocks in flex: both small, host-tested), `ZWEB_ONLY=scale` 8 PASS on the final
build (*verified* 2026-12-18).

## 13. Round 5 (D104, branch d104-render5, 2026-12-18): class changes, opacity 0, turned text, generated content, the baseline

**Zenix patch 0027**, both browsers:
- **A class a script changes restyles** (libdom core/attr.c): libdom made an element's class list (what
  selectors match) only when its class attribute was first added, so after a first `classList.add()` or
  `className = …` every later change was invisible to CSS. Found from droppoint.se's theme button: theme-init.js
  adds `light` to <html> in <head>, ui.js adds `js` at the end, and `html.js .theme-toggle { opacity: 1 }`
  never matched (the styling itself was right: the box tree is built after both scripts). Every page that toggles
  classes (menus, tabs, dark mode) hit it. Now the list is remade on every change. A host check
  (`tools/tests/browser/jsclass.html`: `html.js` after `html.light`, `.open` added later, opacity 0) fails on
  main and passes here.
- **Opacity 0 hides** again (round 4 drew it as 1 because of the stale classes). CSS animations are not run: an
  element that only an animation brings from opacity 0 stays hidden (transitions are fine: the class change that
  starts one restyles to its end state).
- **rotate() turns the whole box**: a plotter wrapper turns every point about the box's centre: fills as
  polygons, lines, paths (their matrix), pictures upright at their turned centres, each character of a text
  upright with its middle on the turned line. Turning the glyphs themselves needs the display server (a turned
  font or bitmap); vertical labels read as stacked letters, rotate(180deg) text as unflipped letters in reverse
  order. Clips inside a turned box are the parent's.
- **Faded pictures** (a faded copy of the bitmap, up to 512 x 512), **outline** (a ring outside the border box,
  past the box's clip; drawn solid whatever its style), **dashed and dotted borders** as Firefox draws them
  (dashes 3 widths long, dots a width square, gaps as long, both ends on a dash; dots are square, Firefox's round).
- **::before and ::after content**: NetSurf 3.11 generated no text at all (only the empty block of the clearfix
  hack). Now strings, attr(), counter()/counters() (counter-reset and counter-increment in document order, one value
  a name, decimal only), open-/close-quote (the quotes property, else “ ” then ‘ ’), as an inline box with its text
  and end (padding, background), an inline block, or a block (also floats, absolutely positioned ones, flex items),
  on block and inline elements (not on empty inline ones, e.g. icon <i>s, whose icon fonts we lack anyway).
- **Vertical alignment on the baseline** (layout_line): every box's baseline on the line's, the block's strut in
  every line (its line height and font; not in quirks mode for a line without text), an inline block's baseline at
  its last line (a form field's at its text), a picture's bottom margin edge on the baseline (Firefox's gap under
  a picture in a line), top, bottom, middle, text-top, text-bottom, super, sub and lengths; a text straight in a
  block ignores the block's own vertical-align (a cell's middle). Upstream put inline blocks and pictures at the
  line's top: every row of form fields was 2 pixels off and 2 short.
- **Drop-down lists**: Firefox's 24-pixel room on the right with an arrow drawn in it (NetSurf's select:after
  never ran: a select is a replaced box).
- **Gradients in both browsers**: libcss keeps a background's gradient as its text (`background-gradient`, cleared
  by any other background declaration); redraw.c draws linear-gradient() as up to 48 bands across its direction
  (angles, "to" sides and corners, stops at % or px or spread evenly, see-through stops mixed with what is under),
  radial and conic ones as their stops' mean colour. zcssvar.c (zenith-web-js) no longer turns a gradient into
  one colour. Also a see-through background colour (rgba) is mixed with what is under it, and the CSS text libcss
  keeps for Zenix's properties now keeps a hash token's "#" (box-shadow's #hex colours were misread).

**Scores** (boxes / sizes / pixels of zenith-web, then boxes / sizes of zenith-web-js; before = main with round 4):

| page | zw boxes | zw sizes | zw pixels | zj boxes | zj sizes |
|---|---|---|---|---|---|
| backgrounds | 100% → 100% | 100% → 100% | 76% → 92% | 100% → 100% | 100% → 100% |
| box | 95% → 95% | 100% → 100% | 100% → 100% | 95% → 95% | 100% → 100% |
| clash | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| flex | 81% → 81% | 93% → 93% | 97% → 97% | 81% → 81% | 93% → 93% |
| floats | 57% → 57% | 86% → 86% | 99% → 99% | 57% → 57% | 86% → 86% |
| forms | 6% → 41% | 65% → 71% | 97% → 97% | 6% → 41% | 65% → 71% |
| generated | new 50% | new 88% | 98% | new 50% | new 88% |
| grid | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| grid2 | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| images | 50% → 58% | 92% → 92% | 95% → 96% | 50% → 58% | 92% → 92% |
| inlineblock | 59% → 73% | 95% → 100% | 97% → 97% | 59% → 73% | 95% → 100% |
| lists | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| **mean** | 79% → 82% | 93% → 94% | 97% → 98% | 79% → 83% | 93% → 95% |
| media | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| overflow | 71% → 71% | 86% → 86% | 100% → 100% | 71% → 71% | 86% → 86% |
| paint | 100% → 100% | 100% → 100% | 99% → 99% | 100% → 100% | 100% → 100% |
| paint2 | new 100% | new 100% | 99% | new 100% | new 100% |
| position | 79% → 79% | 86% → 86% | 100% → 100% | 79% → 79% | 86% → 86% |
| rw-blog | 63% → 63% | 89% → 95% | 79% → 97% | 63% → 63% | 89% → 95% |
| rw-dash | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| rw-docs | 41% → 41% | 91% → 91% | 93% → 93% | 41% → 41% | 95% → 95% |
| rw-news | 73% → 73% | 100% → 100% | 97% → 97% | 73% → 73% | 100% → 100% |
| rw-shop | 90% → 95% | 100% → 100% | 96% → 97% | 90% → 95% | 100% → 100% |
| shrink | 83% → 83% | 87% → 87% | 94% → 94% | 83% → 83% | 87% → 87% |
| site | 87% → 87% | 87% → 87% | 99% → 99% | 87% → 87% | 87% → 87% |
| spacing | 100% → 100% | 100% → 100% | 99% → 99% | 100% → 100% | 100% → 100% |
| tables2 | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% | 100% → 100% |
| tables | 97% → 97% | 100% → 100% | 100% → 100% | 97% → 97% | 100% → 100% |
| textmisc | 94% → 100% | 94% → 100% | 100% → 100% | 94% → 100% | 94% → 100% |
| transforms | 83% → 100% | 83% → 100% | 100% → 100% | 83% → 100% | 83% → 100% |
| transforms2 | new 100% | new 100% | 100% | new 100% | new 100% |
| typography | 80% → 91% | 97% → 100% | 97% → 98% | 80% → 91% | 97% → 100% |
| units | 80% → 80% | 80% → 80% | 97% → 97% | 93% → 93% | 93% → 93% |
| wrap | 0% → 0% | 73% → 73% | 95% → 95% | 0% → 0% | 73% → 73% |

- **Canvas sizes** (the partner's cracktro at 1.5x: laid out 640 x 512 CSS pixels, drawn 960 x 768 into a
  942 x 600 page, cut off at the bottom): the page fits its canvas to \`innerWidth\`/\`innerHeight\` and
  \`devicePixelRatio\`, which were the drawn window (942 x 600) and 1. Now they are CSS pixels and the page's scale
  (also \`screen\` and the width media queries use), as Firefox at 1.5x. And a script-drawn canvas's width/height
  attributes are its intrinsic size, kept in ratio when CSS gives one dimension (they were presentational hints:
  \`width: 160px\` on a 320 x 256 canvas gave 160 x 256); its margins no longer collapse through it. Without
  JavaScript (zenith-web) a canvas shows its fallback content as HTML says, so it has no size of its own there.
  Pages: canvas.html (zenith-web-js 33 → 100 %), a host check jscanvasfit.html at 1.5x (main reports an 800 x 600 window and
  dpr 1 for an 800-pixel window at 1.5x and fits a 640 x 512 canvas into its 533 x 400 CSS pixels).

New pages: generated.html (breadcrumb separators, a required-field star, a NEW badge, an attr() tooltip, a
clearfix, numbered headings, nested quotes), transforms2.html (a vertical label, a chevron of two borders, a
diamond, a tilted card, a corner ribbon), paint2.html (dashes, dots, outlines, a dashed rule, a faded picture).

Left: textarea's cols/rows (Firefox 320 x 68 for cols=30 rows=3, ours 245 x 45: its formula not yet matched),
the text-width rounding (Zenix's server fonts advance in whole pixels; Firefox's are fractional, so a line of
text is a pixel or two wider here: wrap and rw-docs; rounding the measure down would make drawn text overlap,
so this stays until the fonts carry fractional advances), background-size/-position shorthands with "/" and
offsets (libcss 0.9.2 drops the declaration), repeat-x, CSS animations.

**Sizes** (68k .zx, against main with rounds 4 and D103, built the same way): zenith-web 1,198,260 → 1,211,112
bytes (+12,852: generated content ~3.5 KB, the baseline ~2 KB, gradients ~3 KB, the turning plotters ~2 KB,
outline, dashes, faded pictures, the select's arrow, canvas sizes); zenith-web-js 2,165,132 → 2,176,560 (+11,428:
zcssvar.c's gradient code went). The style sheet changed too (select's padding, its ::after rule gone).

**Tests**: tools/browser-host-test.sh 134 PASS (the class and canvas-fit checks new); FS-UAE: section 14.

## 14. Round 5 in FS-UAE

tools/browser-test.sh `ZWEB_ONLY=js` (68020, fast mode) on the final build, rebased on main with D103: 48 PASS
(*verified* 2026-12-18; also 48 PASS on the build before the canvas change).

## 15. Round 6 (D106, branch d106-render6, 2026-12-18): animations, backgrounds, icons, flex, real page types

**Zenix patch 0031**, both browsers:
- **Animations end where they hold.** CSS animations are not run, so an element fading in from opacity 0 stayed
  hidden. Every style sheet's text is now kept whole until it is read (zenith-web too; was zenith-web-js only, for
  its var() rewrite), and css.c adds to each rule whose animation ends held (animation-fill-mode forwards or both,
  a finite count) its @keyframes' last keyframe (100% or to); without a fill the end state is the element's own
  style already, and a transition's end state is the style its class change gives (round 5's class fix).
  Element.animate() with fill forwards/both leaves its last keyframe's values in the element's style. Real
  animation in zenith-web-js is left for later (it would need a timer-driven restyle; cheap only for opacity).
- **Backgrounds libcss 0.9.2 could not read**: the same text pass writes "background: … position / size …" as the
  shorthand plus background-size, and positions with offsets from their sides ("right 10px top 5px") as calc();
  libcss keeps background-size and reads calc() in background-position; redraw.c sizes the picture (cover, contain,
  lengths, percentages, auto in ratio) and places calc() positions against the area less the picture. A plain
  background now also clears an earlier gradient (round 5's "none" was thrown away with its declaration).
- **Icons**: an empty inline element with generated content (an icon <i>, a status dot) gets it and its end, and an
  empty inline-block pseudo element (an icon sized and coloured by CSS) is made.
- **Textarea cols/rows** as Firefox sizes them (cols of its font's character and 14 pixels, rows of its line height
  and 2; they were presentational hints). The harness's Firefox draws textareas at 16.67 px (its forced family
  loses the monospace size scaling), so its forms page still differs there.
- **Outlines** dashed and dotted as borders are; dots of 3 pixels and more round (the harness paints discs now).
- **Flex as CSS sizes it**: "flex: 1 0 0%" was dropped by libcss (a number after the grow is the shrink now); the
  flex base size stays as the basis gives it (upstream raised it to the content's minimum, so equal columns came
  out by their content: a landing page's three features wrapped); the automatic minimum (min-width auto) holds only
  the hypothetical and resolved sizes, so "min-width: 0" lets a file list shrink beside a fixed sidebar;
  min-/max-width compared with the outer size. A table's given width is its border box's (padding inside).

**Scores** (pages that changed; boxes / sizes / pixels of zenith-web, then boxes / sizes of zenith-web-js; before =
main with round 5):

| page | zw boxes | zw sizes | zw pixels | zj boxes | zj sizes |
|---|---|---|---|---|---|
| anim | 71% → 100% | 86% → 100% | 92% → 100% | 71% → 100% | 86% → 100% |
| backgrounds | 100% → 100% | 100% → 100% | 92% → 100% | 100% → 100% | 100% → 100% |
| flex | 81% → 100% | 93% → 100% | 97% → 100% | 81% → 100% | 93% → 100% |
| forms | 41% → 41% | 71% → 71% | 97% → 99% | 41% → 41% | 71% → 71% |
| icons | 0% → 100% | 18% → 100% | 99% → 100% | 0% → 100% | 18% → 100% |
| paint2 | 100% → 100% | 100% → 100% | 99% → 100% | 100% → 100% | 100% → 100% |
| rw-landing | 39% → 89% | 56% → 94% | 94% → 98% | 39% → 89% | 56% → 94% |
| rw-repo | 29% → 90% | 67% → 95% | 96% → 100% | 29% → 90% | 67% → 95% |
| **mean** | 73% → 80% | 88% → 92% | 97% → 98% | 76% → 83% | 91% → 95% |

New pages: anim, icons, and four real-world types written for this round: rw-wiki (a wiki article: floated infobox,
contents box, references in two columns), rw-repo (a code host's repository page: tabs, a file list, an about
sidebar, a readme), rw-hn (a link list in tables, Verdana sizes in pt), rw-landing (a bootstrap-style landing page:
navbar, gradient hero with an animated heading, three feature columns, pricing cards). Worst left: rw-hn 19 %
(rows a few pixels taller: an empty spacer row, cell text in pt sizes; positions shift down the list), rw-wiki 61 %
(`columns: 2`: no multi-column layout), forms 41 % (the harness's textarea font, checkboxes 13 vs 14 pixels).

**Not built, designed** (items 6 and 7 of the round):
- **Turned glyphs need the display server.** O_RTEXT's attr word uses bits 0-2 (TA_UNDER, TA_INV, TA_BOLD; an older
  server reads `attr & 7`), so a turn can ride in its upper bits without a new message: bit 3 TA_TURN, bits 8-16
  the angle in degrees; an older server draws the text upright (what zenith-web does now). font_rrun would, for a
  smooth font (alpha glyphs), map each destination pixel of a glyph's turned bounding box back into the glyph
  (nearest sample; the pen advancing along the turned baseline from (x, y)) and blend as now; bitmap fonts the same
  with their 1-bit masks. About 100 lines in display/server/font.c, the bits claimed in docs/claims.md and the frozen
  O_RTEXT entry grown in docs/frozen-interfaces.md, a DPYCAP bit so zplot.c knows to send it, and zplot.c sending
  one run with the angle instead of a run per character. Left for its own step: it changes a frozen message and
  the display server, and zplot.c is D103's area too.
- **Fractional text widths.** The server fonts' advances are whole pixels (ttf2font rounds each glyph's), so a line
  measures and draws a pixel or two wider than Firefox's fractional advances; measuring narrower would make drawn
  text overlap. The sound way is both together: ttf2font keeps each advance in 1/64 pixel (the font file's advance
  table grows a fraction byte: a new font version, older files read as now), O_RTEXT's pen moves in 1/64 and each
  glyph is drawn at its rounded position, and zplot.c's measure sums the same fractions (rounding only the run's
  total up). Then layout and drawing agree with each other and with Firefox to under a pixel a line. Not built:
  it changes the font file format (frozen) and the server's text drawing.

**Sizes** (68k .zx, against main with round 5): zenith-web 1,211,112 → 1,219,392 bytes (+8,280: the sheet text pass
for animations and backgrounds ~3 KB, background-size ~1.5 KB, textarea, outline dashes, round dots, flex, icons);
zenith-web-js 2,176,560 → 2,185,268 (+8,708). default.css unchanged.

**Tests**: tools/browser-host-test.sh 137 PASS; FS-UAE: section 16.

## 16. Round 6 in FS-UAE

tools/browser-test.sh `ZWEB_ONLY=js` (68020, fast mode) on the final build: 48 PASS (*verified* 2026-12-18).

## 17. Round 7 (D107, branch d107-render7, 2026-12-19): columns, text in fractions of a pixel, turned glyphs, running animations, five real page types

**Zenix patch 0032**, both browsers unless said:
- **Multi-column layout** (layout.c `layout_multicol`): `columns`, `column-count`, `column-width`, `column-gap`
  (normal: 1 em). The content is laid out once at one column's width, cut into pieces (each in-flow child block
  whole, each line of an inline container) and dealt into the columns, balanced (the shortest height that fits them
  all); a margin at a column's end is cut, as Firefox's. A box in columns starts a formatting context. Not done: a
  child block split across columns (Firefox breaks it: `break-inside: avoid` gives the same layout), column rules
  drawn, `column-span`.
- **Line heights**: a line height is rounded, not cut (1.6 x 15 pixels came out of the fixed point as 23.99: every
  line a pixel short), and a fractional one (22.5) is spread over the lines of a formatting context (22, 23, 22, ...)
  as Firefox's fractional positions land; text down to 5 pt (NetSurf's floor was 7.5, Firefox has none); a table with
  collapsing borders has no padding (CSS 2.1 17.6.2).
- **Text inputs content-box** as Firefox (buttons, search fields, checkboxes and radios border-box), select and
  textarea `line-height: normal`, buttons' padding as Firefox's (5 pixels a side), buttons are flex items (flex: 1
  grows an "Add to cart"). **White space after an inline block or a picture is kept** (NetSurf dropped it: a
  checkbox's label touched it), an inline block sits on its last line's baseline (a tall one with text at its top
  no longer pushes its neighbours down), an absolutely placed child takes no width in its line (a badge on a button).
- **Margins**: they collapse through a line holding only floats (an infobox between a heading and its paragraph),
  the floats placed below the margins so far; a block picture and a block with `clear` stop the collapsing; a block
  whose first child clears keeps its floats below its own margin (the clearfix); a box with a bottom border or
  padding holds its last child's bottom margin (NetSurf put it after the box: a card a margin short, its next
  sibling a margin low).
- **width: fit-content, max-content, min-content** (libcss keeps the word; the block's intrinsic widths).
- **libcss keeps** `display: flow-root` (a block that holds its floats: display-flow), `aspect-ratio` (blocks, flex
  and grid items), `inset` (top/right/bottom/left as margin's four sides are read), the `animation` properties; a
  `calc()` height with a percentage takes the containing block's height (`calc(100% - 48px)`).
- **No line break where there is no space**: `<code>a b</code>,` does not break before the comma; the line ends at
  the last space, hyphen, slash or soft hyphen before it. A block with `white-space: nowrap` keeps all its line's
  boxes on one line (a mail list's cells).
- **Quotes**: `<q>` gets its quote marks (and is not italic), a box without a background of its own shows no shadow
  through it (the shadow drawn outside its border box).
- **Turned glyphs** (section 15's design, built): a turned box's text goes to the front end as one run with its angle
  (`plot_text_turn`, when the front end says `plot_text_turns`); zplot.c sends one O_RTEXT with `TA_TURN` and the
  angle when the server has `DPYCAP_TURN`, and displayd-zenith maps each pixel of each glyph's turned box back into
  the glyph (display/server/deep.c `dp_covturn`, nearest sample, blended as smooth text is). An older server draws
  the run upright (it reads `attr & 7`). The 8 x 8 stand-in and bitmap fonts are drawn upright.
- **Fractional text widths** (section 15's design, built): ttf2font -a keeps each advance's fraction in 1/64 pixel
  in the record's spare byte 13 (ZAF1 flag `ZAFF_FRAC`, `ZAF_VER` 2: old files still load, their stamp makes the
  server draw the size again once); `DPY_FONT_FRAC` gives a client the 256 fractions; `TA_FRAC` moves the server's pen
  in 1/64 pixel, each glyph at the pen rounded. zplot.c measures with the same sums, and **stretches each size to its
  CSS size's widths** (`TA_FRAC`'s bits 7-15: the server's sizes are whole lines, so 13.33-pixel text was drawn in a
  12.98-pixel em, 2.6 % narrow; the glyphs stay the font's, their advances are the CSS size's). Then a line measures
  and draws as Firefox's to under a pixel: wrap 0 → 91 %, rw-hn's 10pt text. The PC host measures the same way
  (`ZFRAC=0` turns it off there, `ZWEB_FRAC=0` on Zenix). Claimed in docs/claims.md, frozen in
  docs/frozen-interfaces.md (all additive).
- **Running animations in zenith-web-js** (css.c, its JS copy only): opacity and transform (translate, scale,
  rotate) between an @keyframes' frames, at the time since the element was first drawn, with delay, iteration count
  (infinite too), fill mode, alternate/reverse and the timing functions (ease, linear, ease-in/-out, cubic-bezier,
  steps); applied at each redraw through `box_anim_hook` (no restyle, no layout: the box is drawn faded, offset,
  scaled or turned) and its area drawn again every 80 ms (12.5 frames a second at most) while one runs and is on the
  screen. Other properties of a keyframe are not animated (patch 0031 still gives the end state). `ZWEB_ANIM=0` turns
  them off. zenith-web pays a pointer test at each box.

**Scores** (boxes / sizes / pixels of zenith-web, then boxes / sizes of zenith-web-js; before = main, the same harness;
the harness's Firefox now keeps a generic monospace family's 13-pixel size, and an inline element's own text on a
later line counts in its box, as Firefox's getBoundingClientRect):

| page | zw boxes | zw sizes | zw pixels | zj boxes | zj sizes |
|---|---|---|---|---|---|
| columns (new) | 0% → 100% | 14% → 100% | 63% → 100% | 0% → 100% | 14% → 100% |
| floats | 57% → 100% | 86% → 100% | 99% → 100% | 57% → 100% | 86% → 100% |
| forms | 41% → 94% | 71% → 94% | 99% → 100% | 41% → 94% | 71% → 94% |
| generated | 50% → 88% | 88% → 94% | 98% → 100% | 50% → 88% | 88% → 94% |
| images | 58% → 100% | 92% → 100% | 96% → 99% | 58% → 100% | 92% → 100% |
| inlineblock | 73% → 95% | 100% → 100% | 97% → 100% | 73% → 95% | 100% → 100% |
| position | 79% → 100% | 86% → 100% | 100% → 100% | 79% → 100% | 86% → 100% |
| rw-blog | 63% → 100% | 95% → 100% | 97% → 99% | 63% → 100% | 95% → 100% |
| rw-docs | 41% → 95% | 91% → 95% | 93% → 98% | 41% → 100% | 95% → 100% |
| rw-forum (new) | 50% → 100% | 86% → 100% | 95% → 100% | 50% → 100% | 86% → 100% |
| rw-hn | 19% → 94% | 81% → 100% | 96% → 100% | 19% → 94% | 81% → 100% |
| rw-landing | 89% → 94% | 94% → 100% | 98% → 98% | 89% → 94% | 94% → 100% |
| rw-mail (new) | 33% → 100% | 33% → 100% | 97% → 100% | 33% → 100% | 33% → 100% |
| rw-news | 73% → 100% | 100% → 100% | 97% → 100% | 73% → 100% | 100% → 100% |
| rw-product (new) | 81% → 100% | 81% → 100% | 84% → 99% | 81% → 100% | 81% → 100% |
| rw-repo | 90% → 95% | 95% → 95% | 100% → 100% | 90% → 95% | 95% → 95% |
| rw-search (new) | 71% → 100% | 100% → 100% | 97% → 100% | 71% → 100% | 100% → 100% |
| rw-wiki | 61% → 100% | 83% → 100% | 93% → 100% | 61% → 100% | 83% → 100% |
| shrink | 83% → 91% | 87% → 91% | 94% → 94% | 83% → 91% | 87% → 91% |
| site | 87% → 100% | 87% → 100% | 99% → 99% | 87% → 100% | 87% → 100% |
| tables | 97% → 100% | 100% → 100% | 100% → 100% | 97% → 100% | 100% → 100% |
| typography | 91% → 97% | 100% → 100% | 98% → 98% | 91% → 97% | 100% → 100% |
| wrap | 0% → 91% | 73% → 91% | 95% → 100% | 0% → 91% | 73% → 91% |
| **mean, round 6's 40 pages** | 80% → 94% | 92% → 96% | 98% → 99% | 83% → 97% | 95% → 99% |
| **mean, all 45** | 76% → 95% | 89% → 97% | 97% → 99% | 79% → 98% | 91% → 99% |

After the table was made: shrink 91 → 100 % (fit-content, max-content) and rw-repo 95 → 100 % (the last child's
margin inside a padded box) in both browsers; at the 1.5x desktop scale (`SCALE=150`) the 45 pages' means are 75 → 93 %
(zenith-web) and 77 → 96 % (zenith-web-js) boxes.

New pages: columns (a list in two columns, text in three, boxes by column-width, paragraphs with a gap, links in
`columns: 3 140px`) and four real-world types: rw-forum (a phpBB-style thread: header and nav of floats, pagination,
posts as floated body and profile, a quote, a code box, a signature), rw-search (a results page: a search box in
flex with a shadow, tabs, a grid of results and a panel), rw-product (a shop's product page: a gallery of
aspect-ratio thumbnails, a price, a select, a quantity and an "Add to cart" in flex, a specs table), rw-mail (a
webmail: a bar, folders beside a list in a `calc(100% - 48px)` app, a fixed-layout table of nowrap cells with
ellipses). The worst real-world type at the start of the round was rw-hn (19 %), then rw-mail (33 %, written here):
both are 94-100 % now.

Left: overflow (71 %: an `overflow-x: auto` box keeps room for its scroll bar, Firefox's overlay bars take none),
generated (an ↗ glyph the Go fonts lack), units in zenith-web (var() is zenith-web-js's), a child block split across
columns, column rules, other animated properties (colours, sizes: they need a restyle).

**Sizes** (68k .zx, against main built the same way): zenith-web 1,219,392 → 1,229,048 bytes (+9,656: columns ~1.5
KB, the line, margin and break fixes ~3.5 KB, fractional measuring and the turned run in zplot.c ~1.5 KB, libcss's
ten properties ~1.5 KB, aspect-ratio, flow-root, inset, fit-content); zenith-web-js 2,185,268 → 2,204,428 (+19,160:
the same and the animation engine ~9.5 KB); displayd-zenith 172,880 → 177,512 (+4,632: TA_TURN, TA_FRAC,
DPY_FONT_FRAC); ttf2font
26,792 → 26,844 (+52). **Font files: the same size** (the fraction sits in a byte that was 0: go 12 lines 13,997
bytes, 15: 18,284, 24: 35,247, 48: 115,032 before and after, *verified* with the PC's ttf2font code). The style sheet
changed (inputs content-box, buttons' padding, select/textarea line height, q's quotes).

**Cost on the 68020** (FS-UAE, fast mode, zenproof's bench: an emulator's figures, not a real machine's): a line of 43
smooth glyphs on a plain background 417.6 µs a glyph, with TA_FRAC 487.7 (+17 %) and stretched 506.8 (+21 %); at 16
bits 920.4 → 1,013.6 (+10 %) and 1,017.6; a run turned 30 degrees over what is there 1,411.6 (32 bits) and 2,144.0
(16 bits) µs a glyph, 1.4x a smooth run over a picture (994.5 / 1,483.6). The fractional pen moves glyphs off the
whole-pixel grid, so fewer of a glyph's columns are written straight (the D70 stage 12 runs' fast columns).

**Tests**: tools/browser-host-test.sh 142 PASS (new: jsanim.html, CSS animations run in zenith-web-js: a fade hidden
at its start and shown at its end, a slide part way in at 1.3 s, a delayed one hidden, endless ones drawn; none run
without JavaScript; the host's `REDRAW=ms`); tools/deep-host-test.sh (turned coverage at 0 and 90 degrees against the
model, nothing outside the turned box at any angle, the sine table); tools/ttf-host-test.sh (every Latin glyph's
fraction as the font's exact advance); tools/zenith-test.sh (DPY_CAPS flags 127, DPY_FONT_FRAC's fractions, TA_FRAC and
TA_TURN runs drawn and timed; every pixel of both scenes still the model's).

**Next**: on the PiStorm, turned and fractional text drawn by the real server (only FS-UAE so far); the TA_FRAC
pen's cost (+17 %: give the off-grid columns their straight writes back); a symbols font beside Go for the glyphs
pages use and Go lacks (↗ ⌕ ☐ ›, drawn by the 8 x 8 now); transitions and animations of colours and sizes (a restyle
on the timer, costly: measure first); a child block split across columns and column rules; `position: sticky`,
`filter`, `text-shadow`, `object-position`; overflow's scroll bar as an overlay (Firefox's take no room: a decision
for the partner); more real page types (a forum's index of boards, a webshop's cart and checkout form, a docs site
with a sticky sidebar).

## 18. Round 7 in FS-UAE

- tools/browser-test.sh (68020, fast mode): `ZWEB_ONLY=js` 48 PASS and `ZWEB_ONLY=scale` 8 PASS (*verified* 2026-12-19
  on the build with columns, fractions, turned text and animations; two click places moved to the buttons' middles:
  Firefox's narrower button padding). tools/zenith-test.sh: every check PASS, the scenes' pixels unchanged.
- **Turned glyphs, drawn by displayd-zenith** (a one-off run: zenith-web on a page of boxes turned 30, -90, 180 and 45
  degrees): each label drawn as one turned run, smooth, along its box. The first try drew them upright and cut:
  NetSurf's knockout plotter (zplot.c sets `option_knockout`) defers text, so the angle, kept in a global during the
  call, was gone when the text was drawn; the PC host draws without knockout. The angle now rides in the font
  style's flags (`PLOT_FONT_TURNED`), and the host test draws a turned page through the knockout plotter.
- **Running animations in zenith-web-js** (a turning square, a pulsing badge, a slide-in): they run. Two areas
  redrawn at two moments left seams (a badge half faded, a square's old corners), so each frame is now one area
  holding every animated box.
- Seen once, not again in three runs of the same build: zenith-web stuck at "Fetching. Processing" on a file:// page,
  then, when its session ended, a stream of "free() of a pointer malloc did not give out" and a kernel panic (vector
  46). The run also started a second ztgallery session in the same boot, which hung the same way in another run
  without any page of this round; main was not run that way. Left to look at with the next FS-UAE round.

## 19. Round 8 (D109, branch d109-render8, 2026-12-19): the round-7 crash, long heads, Tailwind 4, stale error pages, frame costs

The partner's PiStorm reports, in order.

**1. The round-7 hang and kernel stop (section 18).** Read from the run's serial log and the kernel of that build:
- zenith-web never finished turn.html ("Fetching. Processing") and freed one pointer once per pass of its loop (one a
  second while idle: 574 times in 9 minutes, `free()` and `malloc_usable_size()` of 0x4086895c). The pointer is 4- but
  not 8-aligned: a zpool block (zpool.c: 4-byte steps), whose slab had already gone back, so zpool did not know it and
  the allocator refused it. That is a block freed twice. Inside a live slab, the same double free was never
  noticed: the block went on the slab's freed list twice and was given out twice later, so two owners wrote into one
  block.
- Nothing ended the gallery session's programs: zenith, the browser (still looping) and their display server outlived
  ztgallery, and the next session's command hung behind them.
- The kernel stopped with TRAP #14 (vector 46) in supervisor mode at code 0x1742E of that kernel: the low word, 0x4E4E,
  of the absolute address in `jsr port_poll` in ev_wait_items. The CPU ran from two bytes inside an instruction,
  which no kernel path does: a return address on a kernel stack was changed. Without an MMU (FS-UAE's 68020) any
  program writing through a stale pointer can do that; the browser was doing exactly that at the time.
- Fixed: zpool.c marks a freed block (its second half word, then the slab's freed list confirms), so a block freed
  twice or a place inside a block is reported with its caller (`zenith-web: free(0x...): freed already, called from
  main+OFFSET: ignored`, an offset for addr2line on the .uelf) and ignored, the lists kept whole; zmem.c does the
  same for an unaligned pointer outside the pool (no allocator gives one out). Cost: a half-word store and compare a
  free. ztgallery's new `endall` ends every program its `session` and `run` started (their process groups: SIGTERM,
  SIGKILL after 2 s); the browser test scripts of this round use it.
- Reproduced? Not the stop. One boot with four gallery sessions after each other (zenith-web on turn.html, then
  rw-forum and rw-news, then zenith-web-js on anim2 and zenith-web on grid2, then turn.html again; each ended with
  `endall`) ran clean: no bad free, no panic, every display server stopped at its session's end (*verified* in
  FS-UAE, 68020, 24 MB fast). A fifth session (zenith-web-js on a local copy of prisjakt.nu: 1.3 MB of HTML, 1.8 MB
  of scripts) stopped the machine: no serial output and Zenith's clock stood still 13 minutes after the page began;
  not a panic (no red screen, no kernel text). Left for the next round (it needs the kernel's view: a key to print
  the process table, or the debugger, while it stands).
- zpool.c's slab header is its struct's size rounded to 8 (16 on the 68k as before; 24 with the PC's 64-bit pointers,
  where the first block overlapped it: found by the new host check).

**2. github.com: "the server's answer was too large".** Its head is 5.9 KB, its Content-Security-Policy line alone
4,458 bytes; net/http/http.c took 4 KB of head and 4 KB a line. A client may now set `hmax` (the head's limit);
zenith-web sets 64 KB (fetch_http.c `HEADMAX`). Above 4 KB a header line too long for the line buffer is dropped
whole when it is not one the parser reads (Content-Length, Transfer-Encoding, Connection, Content-Range, Location:
those still end the answer with HTTP_E2BIG). zpkg, wget and calsync keep the 4 KB.
**The stale error page on prisjakt.nu** (the partner's photo: the address prisjakt.nu, the status "Connecting to
www.prisjakt.nu...", the JavaScript memory bar, and github's error page): NetSurf keeps the page shown until the new one
is ready; prisjakt's page with its scripts takes minutes on the 68k, so github's error stood under the new address.
Now an error page shown when another load starts is drawn blank and its title goes (the window and tab show the
address being loaded) until the new page or the load's end.

**3. prisjakt.nu without JavaScript.** A Next.js page built with Tailwind 4: every utility class sits in
`@layer utilities { ... }`, which libcss 0.9.2 dropped whole (an unknown at-rule), so no utility applied: the logos
took their width attributes (707 pixels), the mobile and the desktop headers both showed (`md:hidden`, `hidden
md:flex`). Zenix patch 0033: `@layer` and `@supports` blocks apply (a media rule for every medium; an @supports whose
condition says "not" applies nowhere), an at-rule inside a group is read (Tailwind's responsive classes are @media
inside @layer), hover/pointer/forced-colors/prefers-reduced-motion answer as a desktop with a mouse, and a picture's
intrinsic width in a flex row comes from its height and ratio. A new page, tailwind4.html, has these patterns:
zenith-web 0 → 50 % boxes (its SVG pictures are not decoded: no SVG in zenith-web), zenith-web-js 0 → 100 %.
Side by side with Firefox (the PC host, the local copy without scripts): the header, the hero and the search are
still far from it: the page's colours are var()s (zenith-web has no var()), its pictures come from https hosts,
and an element hidden by `clip-path: inset(50%)` (sr-only) is drawn (no clip-path); these are the next round's.
**prisjakt.nu with JavaScript**: on the PC (64-bit QuickJS: its values are twice the 68k's) the local copy's
scripts peak at 8.0 MB and end holding 2.4 MB; the live page loads more (lazy chunks, analytics) and the PiStorm
reported the 8192 KB cap. The cap now follows the machine: `script-memory auto` (the default; a saved 8192, the old
default, reads as auto) is a quarter of the fast RAM free at the start, 8 to 32 MB: a 4 MB A1200 keeps 8 MB (its
memory ends first), the PiStorm gets 32 MB. On the 68020 in FS-UAE the same copy did not finish (above).

**4. The cracktro's frame rate.** Measured in FS-UAE (68020, fast mode: an emulator's figures) with ZWEB_ANIMLOG (new:
every 5 s
where the time went) on a local copy (never committed): of 261 s, the scheduler's jobs (the cracktro's JavaScript)
211 s (81 %, putImageData 2.3 s of it), the drawing 49.7 s (19 %), almost all of it the frame's upload (3.3 s a
frame: the 320 x 256 canvas scaled to its 545 x 436 box in the program, 950 KB sent, converted by the server);
15 frames, one per 17 s. On the PiStorm, about 100 times faster, that is 5 frames a second, as reported: the
scripts are four fifths of it (each frame writes 82,000 pixels from JavaScript, with Math calls per pixel in the
reflection), so the browser can win at most a fifth.
- Done: a picture drawn at another size is sent at its own size and stretched by the server (O_NINE without corners:
  nearest pixel, the window's clip; no protocol change): no copy in the program and a third of the bytes. Measured the
  same way: the upload 3.3 → 1.0 s a frame, the
  server's stretch 2.3 s (its nearest-pixel blend: the next place to win), a frame 15.4 → about 14 s, the pictures
  the server holds 928 → 320 KB. ZWEB_NOSTRETCH=1 draws the old way.
- Done: the scheduler gives the window its events after 100 ms of jobs (64 animation frames in a row kept Esc and
  the close gadget waiting 18 minutes on the 68020).
- Proposed (a design note first, it touches the display protocol): canvas frames by a DPY_PIXELS-like request (one
  pass from the program's memory into the card, as video does, with a 32-bit format and integer scales), and the
  blitter for fills and copies on the chip screen (displayd's own drawing, through the kernel's checked chips, D69);
  neither helps the four fifths spent in QuickJS: that needs faster scripts (QuickJS's typed-array paths) or a
  page written for the machine.

**5.** zld groups: `--start-group ... --end-group` (and `-( -)`) searched again while a pass left new undefined
symbols, as GNU ld's lang_group_statement; zld-links.py passes them; tools/zld-host-test.sh: every one of its 254
links byte for byte, zenith-web and zenith-web-js included. Not done this round: the symbols font, position: sticky,
text-shadow, filter, object-position.

**Scores** (49 pages, boxes / sizes / pixels, zenith-web then zenith-web-js): mean 93/95/99 → 94/96/99 and 96/97/99 →
98/99/99; tailwind4 0/0/87 → 50/80/96 and 0/0/87 → 100/100/98; no other page changed (anim's pixels ± 1, its
timing). The harness counts an element Firefox does not draw (display: none, all zero) with no box here as a match.

**Sizes** (68k .zx, against D108's build of main this afternoon): zenith-web 1,229,164 → 1,233,368 bytes (+4,204:
@layer/@supports and the nested at-rules ~1 KB, the media features ~0.6 KB, the stretch path, the stale page, the
pool's checks, the frame profile ~1 KB, the 64 KB head), zenith-web-js 2,204,544 → 2,208,688 (+4,144); zld 46,684 →
47,164 (+480); ztgallery's endall about 300 bytes. The style sheet is unchanged.

**Tests**: tools/browser-host-test.sh 144 PASS (new: zpool's double free and inner pointer, reported and ignored,
its lists whole); tools/host/zpkg-test.sh all passed (new: a 4.5 KB policy line with a 64 KB head dropped and the rest
read, also a byte at a time; a long Location still refused; a head over 64 KB refused; without hmax 4 KB as before);
tools/zld-host-test.sh 254 of 254 program links byte for byte; tools/browser-render.sh 49 pages (above); FS-UAE: four
gallery sessions in one boot (above), the cracktro profiled before and after, tools/browser-test.sh `ZWEB_ONLY=js` 48 PASS (as round 7; no bad free said).

**Next round**, in order: the machine that stopped on prisjakt.nu with scripts (FS-UAE, 68020: find what each process
waits on while it stands; then the 68k's JavaScript peak for that page); var() in zenith-web (Tailwind sites' colours
are all variables), `clip-path: inset(50%)` (the sr-only skip links drawn), SVG pictures in zenith-web (the shop's
logo); the server's stretch of an opaque picture without blending (2.3 s of a cracktro frame), then a design note for
canvas frames straight from the program's memory (DPY_PIXELS with a 32-bit format) and the blitter on the chip
screen; layers' order (unlayered rules over layered ones) and a nested @media's outer condition; from round 7: the
symbols font, position: sticky, text-shadow, filter, object-position. The harness's headless Firefox answers
hover: none (no pointer), so tailwind4's hover rule is drawn differently there on purpose (a desktop has a mouse).

## 20. Round 9 (D111, branch d111-render9, 2026-12-19): the shop page's stop, var() and SVG without JavaScript, layers, the opaque stretch

**1. The machine that stopped on prisjakt.nu with scripts (section 19).** The kernel had no way to say who waits on
what, so it got one (*verified* in FS-UAE, tools/prio-test.sh): the serial hook **0x1d p prints the process table**
(each process's state, level, CPU ticks, the port it calls or serves and the message, its event bits, its ticks to
wake, its user PC and the kernel text addresses on its kernel stack), and a **watchdog** prints it once by itself when
one process has been in kernel code for 10 s without a switch (docs/architecture.md, "Serial"). The text also goes to
the kernel log, which a reset keeps. The reproduction (FS-UAE, 68020, 24 MB fast, zenith-web-js on the local copy, a
table every 45 s):
- The machine did not stand still this time; the browser was killed at the same place in two runs: vector 4 at pc
  0x2a, from `llcache_handle_abort` through `fetch_abort` with a freed fetch (`hlcache_migrate_ctx`, the "unacceptable
  type" path after a DONE without headers). **The cause** (read from the code): NetSurf's `fetch_start` starts the
  fetcher before it hands the fetch to llcache (`&object->fetch.fetch` is its out-pointer); Zenix's HTTP fetcher
  failed at once inside its start when a host name did not resolve (`fail()` from `conn_start`) and sent FETCH_ERROR
  then; llcache cleared `object->fetch.fetch`, then `fetch_start` set it, and `hf_poll` freed the fetch: llcache kept a
  dangling pointer, and the next abort of that object jumped through the freed fetch's table. Without the kernel's
  catch that is a jump to anywhere: the likeliest cause of round 8's stop (the page has dozens of https pictures on
  hosts the emulator cannot resolve). Fixed in fetch_http.c: a failure inside `hf_start` is said at the next poll.
  The same run went on to the end (2.4 hours of the machine's time, the table every 45 s, nothing stuck).
- **libcss freed a parent's bloom filter** after a selection failed for memory (found with the PC host's new
  `MEMCAP`, an allocation cap with NetSurf's caches emptied after a failure as zweb.c does, under AddressSanitizer:
  "bad free" at a 16 MB cap on the same page): a node data never set on its node still holds the parent's filter
  (or the static empty one) and was destroyed with it. Zenix patch 0034 clears it first. A new host test runs a
  styled page out of memory at 10 points in both front ends (the old libcss fails it at two of them); it also found
  **libdom's HTML document** unreferencing its element-name table uninitialised when its first allocation failed
  (patch 0034 sets it first). A sweep of 53 caps (1.3-2.6 MB, both front ends) is then clean.
- The script memory for that page on the 68020: with 13.9 MB free at the start the page's DOM and styles took the
  memory first (16.5 MB held at the end, 543 KB free): the scripts were refused ("549 of 1536 KB free"), the page
  drawn without them. The browser's memory, not the 32 MB script cap, is the limit there; the PiStorm has more.
  Chip RAM ran down to 5 KB in that state (the allocator takes chip when fast is gone); nothing failed for it.

**2. zenith-web gets var() and SVG** (the partner's list): the CSS rewrite hook (zcssvar.c, D90) and NetSurf's SVG
handler with libsvgtiny (an archive of its own, libnssvg.a) are in both programs (Zenix patch 0034 moves the hooks
out of the ZWEB_JS copies). The rewrite learned, for both: **escaped class names** (`.\[--x\:var\(--y\)\]`: its
parenthesis was taken for a group and the rest of the sheet became one value: prisjakt's colours were all lost),
**@property initial values** (`--tw-translate-y: 0`), the **individual `translate`, `scale` and `rotate`
properties** (written as a transform; Tailwind 4's `-translate-x-[120%]` skip link drew over the header), and a
variable set by rules other than the root's, used where the root lacks it when every such rule gives one value (a
ring colour set by an element's own class). `clip-path: inset(50%)` needed nothing: the sr-only box is 1 x 1 with
`overflow: hidden` and draws nothing; the skip link was the translate. **4. Layers and nested media**: the rewrite
writes every rule at the top level, its media conditions joined (`@media A { @media B }` -> `A and B`; @supports as
libcss reads it), the layers first in the order their names appear, rules outside a layer last (CSS: those win).

**3. The server's stretch of an opaque picture** (deep.c `stretch`): a picture row whose shown pixels are all opaque
is written without a blend, and a screen row that shows the same picture row as the one above is a row copy (256 rows
onto 436: 180 copies). tools/deep-host-test.sh draws opaque pictures too now. Measured as in round 8 (the cracktro's
local copy, ZWEB_ANIMLOG, FS-UAE 68020 fast mode: an emulator's figures): the server's stretch of a frame 2.3 ->
1.13 s; the upload stays 0.97 s, the scripts about 5.1 s and 5.7 s of the two halves of a frame. The design note for frames straight from
the program's memory and the blitter on chip screens: docs/d111-canvas-frames.md (proposed, not built).

**Scores** (49 pages of round 8, boxes / sizes / pixels, zenith-web then zenith-web-js): mean 94/96/99 -> 96/97/99 and
98/99/99 -> 98/99/100; tailwind4 50/80/96 -> 100/100/98 (zenith-web), units 80/80/97 -> 93/93/100 (zenith-web);
no page fell. New page tailwind4b (a Tailwind 4 theme: variables in @layer theme, an escaped class with var(),
@property, translate, sr-only, layer order, nested media): 70/80/100 both (left: an input's `size` width and the
static place of an absolute box in a label). Side by side on the local prisjakt.nu copy without scripts (not
committed): the cards, prices and colours now draw; the header and the hero are still missing (next round).

**Sizes** (68k .zx against D109's build): zenith-web 1,233,404 -> 1,292,184 bytes (+58,780: libsvgtiny and the SVG
handler about 40 KB, zcssvar.c about 17 KB; the rule "zenith-web stays small" (decisions 2026-12-18) gives way here to
the partner's list, said here); zenith-web-js 2,208,688 -> 2,214,968 (+6,280: the rewrite's flattening, layers and
the rest); displayd-zenith 177,512 -> 177,668 (+156); kernel.bin 249,240 -> 250,600 (+1,360: the table and the
watchdog).

**Tests**: tools/browser-host-test.sh 145 PASS (new: memory running out at 10 points); tools/deep-host-test.sh 13,368
checks (opaque pictures stretched); tools/prio-test.sh in FS-UAE 31 PASS (the table); tools/browser-render.sh 50
pages (above); FS-UAE: the prisjakt.nu copy with scripts to the end without a kill (above), the cracktro profiled
(below).

**Not done this round**: the symbols font, position: sticky, text-shadow, filter, object-position (round 7's list).

**Next round**, in order: prisjakt.nu without scripts: the header and the hero still missing and the page 4,550
pixels wide (one element's width runs away); the page's memory on a 24 MB 68020 (the DOM and styles take 16.5 MB, so
the scripts never start: what the zenith-web-js page keeps that zenith-web's slimming lets go); whether zenith-web's
58 KB of SVG should load on demand (the partner's call); `DPY_PIXELS` for canvas frames (docs/d111-canvas-frames.md,
after the partner's go); tailwind4b's two left (an input's `size` width, the static place of an absolute box inside a
label); then round 7's list above.

## 21. Round 10 (D113, branch d113-render10, 2026-12-19): SVG on demand, canvas frames from the program's memory, the chip screen, the shop's front page

The main session's list, in order.

**1. zenith-web's SVG support loads on demand** (the partner's rule: modular, load on demand). NetSurf's SVG handler
and libsvgtiny are a part of their own, `/lib/zenith-web/svg` (38,072 bytes; a new small format, ZPT1, made by
`tools/mkpart.py`, docs/architecture.md "ZPT1"), read the first time a page has an SVG picture or an inline `<svg>`.
zenith-web registers a stand-in handler for the SVG types; its first `create` reads the part, checks it, relocates it
against a table of the program's own addresses (79 names: libdom, libwapcaplet, the C library, libgcc's float
functions), flushes the caches (`guest(GUEST_CACHE)`) and hands over to the real handler, which takes the stand-in's
place. A part made for another build of the program is refused by its list's hash; a missing or damaged part is said
once (the bar: "SVG pictures are not shown: ...") and the page goes on without its SVG pictures. zenith-web-js keeps
SVG linked in (scripts make inline SVG all the time). The package zenith-web carries the part and libsvgtiny's licence
(moved from zenith-web-js; zenith-web takes the file from it). *Verified* in FS-UAE (tools/browser-test.sh
`ZWEB_ONLY=js`): the part read once, by the start that showed the SVG page, at none of the earlier pages; its
pictures drawn.

**2. Canvas frames by `DPY_PIXELS`** (docs/d111-canvas-frames.md, approved; section 4 there says what was built):
the request grew to 40 bytes with `PIXF_ARGB32`, a drawn size and a clip (`DPYCAP_PIXELS32`); zplot.c sends a
picture NetSurf has changed twice or more (a canvas) that way: the server stretches it from the browser's memory
onto the screen in one pass, nothing uploaded, nothing kept in the server. `ZWEB_NOPIXELS=1` draws the old way.
Measured on the cracktro's local copy (never committed) as round 9 measured it (FS-UAE, 68020, 8 + 16 MB, fast mode,
ZWEB_ANIMLOG, the page left at its start screen, 13 minutes each: an emulator's figures), D111's build against this
one: a drawn frame's display cost 2.1 s (the upload 0.95 s in the browser, then the server's stretch 1.13 s) ->
1.19 s (one `DPY_PIXELS` call: the server reads and stretches the frame while the browser waits), -43 %; the page's
scripts unchanged (679 and 682 s of 799 and 787), so a frame every 7.9 -> 7.6 s (-4 %: the scripts are nine tenths
of it); the server holds no 320 KB picture for the canvas.

**3. The chip screen**: `DPY_PIXELS` (both formats) is answered on a planar screen in chip RAM by the base displayd
and by displayd-zenith without a card: the nearest pens, the planes written by the CPU into a chip bitmap of the
server's, the blitter copying it into the window's visible parts and its kept copy (`CON_BLIT` records with full
memory protection). docs/d111-canvas-frames.md section 4.

**4. prisjakt.nu without scripts** (the local copy, never committed; side by side with Firefox on the PC host). The
page was 4,550 pixels wide, its header and hero missing. Five causes, fixed in Zenix patch 0035:
- **The runaway width**: the page's column (`flex flex-col`) gave each stretched item its content's minimum width
  (the deals' row of cards, 1,600 pixels, which scrolls in Firefox), and the line took the widest, so every item of
  the column was 1,600 wide and the page with them. A stretched column item now takes the column's width.
- **The header under the page**: the page's background is a `fixed inset-0 -z-10` box after the header in the source;
  NetSurf drew it in its place, over the header. A positioned box with a negative z-index is now drawn first by its
  stacking context (the root, a positioned box with a z-index, a box with opacity below 1).
- **Every margin and padding of the browser's own sheet kept**: Tailwind's preflight `*, :after, :before,
  ::backdrop { margin: 0; ... }` was dropped whole for `::backdrop`, which libcss does not know (the body's 8 pixels,
  every list's padding). A selector naming a standard pseudo-element libcss does not know is now left out of its list
  and the others kept (a vendor's pseudo-element or anything else still drops the rule, as CSS says).
- **The cards squeezed to a sixth**: a flex item's automatic minimum (min-width: auto) was read through
  `css_computed_min_width`, which keeps "auto" only for an element that is itself a flex container: list items in a
  flex row shrank below their cards. libcss gives the value as written (`css_computed_min_width_given`).
- **The hero's heading word by word**: a flex item's given width (a 120-pixel `<object>` whose picture is not there)
  counted 0 in its row's sizes; it now counts its width.
Left on that page: its pictures come from https hosts the PC's host does not fetch (Firefox's side has them), the
Assistent tab's highlight, the header's buttons 20 pixels further right.

**5. That page's memory with scripts** (round 9: on a 24 MB 68020 the page's DOM and styles left 549 KB, the scripts
were refused). Measured on the PC (tools/host/browser-host.c's new `MEMSITES=1`: the live bytes by the allocating
caller; 64-bit, so the 68k's figures are smaller): with its scripts run the page held 18.7 MB, of it 3.2 MB the
fetched sources in llcache (the HTML 1.3 MB, the CSS, and 1.8 MB of scripts), 2.5 MB of boxes (641 blocks of 18
boxes against 138 without scripts: the page's scripts add content; a rebuild frees the old tree), 1.5 MB of DOM strings,
1.4 MB of attributes, 1.5 + 0.9 MB of QuickJS. Done: an external script's source is let go once it has run, or when
the page's scripts are not run (Zenix patch 0035, script.c): llcache frees it at its next clean. The page then held
17.0 MB on the PC (-1.7 MB; the 1.8 MB of scripts are bytes, the same on the 68k). On the 24 MB 68020 (FS-UAE, the
same copy, 20 minutes of the emulated machine): the "scripts not run" refusal is gone, the scripts start (JavaScript
2.8 MB at the most), but memory still runs out during the load (a 112 KB request first; 542 KB free at the end,
16.6 MB held) and the page is drawn without some of its parts, as the bar says. Not done (the next round): the HTML's
1.3 MB source (kept for the page's life: saving and printing read it), and what else the 68k holds there.

**6. Round 7's list**: **text-shadow** (libcss keeps it as text, inherited; the first shadow drawn as the text again
in its colour at its offset, under the text; a see-through colour mixed with the background; a blur not drawn).
**position: sticky** with a top: laid out as before (static, right while the page is not scrolled); drawn, while
the page is scrolled past it, moved down to stay that far below the view's top, at most to its containing block's
end, and after its siblings (zweb.c tells the redraw where the view's top is); a click on it where it is drawn
reaches it (html_mouse_action maps the point into the laid-out box). **position: fixed**: its containing block is
now the view (the page's width, the window's height; it was its nearest positioned ancestor, so a `fixed inset-0`
background was the whole page tall), and it is drawn with the view while the page is scrolled (a banner at the
bottom stays there; a negative z-index still first). **object-fit** (contain, cover cut to its box, none,
scale-down) **and object-position** (keywords, percentages, pixels) for pictures (the render page images 99 -> 100 %
pixels). Not done: the symbols font, filter; tailwind4b's two (an input's `size` width: Firefox's is 12 pixels wider
at size 20; the static place of an absolute box inside a label, a 1 x 1 sr-only box).

**The harness**: the PC's front ends now run in the C locale (tools/browser-render.sh, tools/browser-host-test.sh):
a Swedish locale read an SVG path's "8.81" as 8, so the host drew no icon with a decimal point (Zenix reads numbers
as C does). tools/host/browser-host.c learned `WIDE=N` (each box wider than N whose parent is not, with its
ancestors; `WIDE=-1`: every box with its minimum and maximum) and `MEMSITES=1` (the live bytes by allocating
caller at the end of the load); its "path" lines carry the fill and every corner (curves in 8 steps), and
tools/browser-render.py paints filled SVG paths (even-odd) into the picture (before, icons counted as missing:
tailwind4's pixels 98 -> 100 %). New page tailwind4c (the shop's patterns above, written for the harness).

**Sizes** (68k, against D111's build): zenith-web 1,292,184 -> 1,267,280 bytes (-24,904: the SVG part out, the
stand-in, the table and patch 0035 in) and its part 38,072 bytes, read only by a page with SVG; zenith-web-js
2,214,968 -> 2,221,980 (+7,012: patch 0035); displayd-zenith 177,668 -> 181,108 (+3,440: `PIXF_ARGB32` and the chip
screen's path); displayd 108,400 -> 110,764 (+2,364: the chip screen's path); libzt unchanged (99,856).

**Scores** (48 pages, boxes / sizes / pixels): every page of round 9 as it was (anim's pixels +-1, its timing) but
images (pixels 99 -> 100 %, object-fit) and tailwind4 (pixels 98 -> 100 %, the harness's SVG paths); tailwind4c (new) 0/43/79 with D111's build, 89/100/96 now, both
browsers. The means: zenith-web 95/97/99, zenith-web-js 97/99/99 (round 9's figures with the PC's front ends in the
C locale).

**Tests**: tools/browser-host-test.sh (new: position: sticky drawn scrolled and a click reaching its field, position:
fixed sized by the view and moving with it; see the counts in the commit); tools/browser-render.sh 48 pages
(above); tools/zld-host-test.sh 255 of 255 program links byte for byte (zld-links.py passes a part's link over); FS-UAE:
tools/browser-test.sh `ZWEB_ONLY=js` 215 PASS, none failed (the SVG part read once, at the SVG page, its pictures
drawn; one earlier run lost the spa page's PASS title to timing, the next passed), tools/player-test.sh (`pix32check`
3 steps, 45,450 pixels, 0 wrong, 6 of 6 bad requests refused; `pixplanar` 3 steps, 42,588 pixels, 0 wrong; the
sndd/WAV check and "the frames reached the card" fail on main's build too in this 8 MB machine, the no-ranges stream
showed 4 frames where 5 are asked, main's 7: memory and timing at the end of a full session), the cracktro measured
(above). The out-of-memory sweep of browser-host-test failed in three of five
full runs at one cap (browser-host-js at 1,800 KB: an abort, no sanitizer report) and never alone (108 runs): it
needs the test's own home folder (what the earlier checks leave there moves the allocations). With that folder kept
(KEEP=1) it failed every time: **libdom's `_dom_element_create_classes`** counted a class name before interning it,
so after a failed interning (no memory) its clean-up unreferenced an unset slot (an assertion). Zenix patch 0035
counts it after; the same command then passes at every cap from 1,700 to 1,900 KB.

**Next round**, in order: prisjakt.nu with its scripts on the 24 MB 68020
(they start now, memory still runs out during the load); the HTML source held for the page's life; the blitter's merge
passes for c2p on the stock A1200 (docs/d111-canvas-frames.md 3.2), measured there; round 7's last two: the symbols
font, filter; tailwind4b's input `size` width; a fixed or sticky box inside a scrolled box (only the page's scroll
moves them now).

## 22. Round 11 (D114, branch d114-render11, 2026-12-20): the shop's memory with its scripts, the blitter's c2p, filter, logical properties

The main session's list, in order. **The prisjakt.nu copy is a new snapshot**: the folder of local copies
(~/.cache/zenix-check) was deleted during the round by another helper's clean-up, so the page was fetched again
(2026-12-20, the same build of its scripts: 38 files, 1,820,165 bytes of scripts, 1,301,269 bytes of HTML; never
committed). Round 10's figures for it are from the old copy.

**1. prisjakt.nu with its scripts on the 24 MB 68020.** Where the memory goes was measured on the PC with
tools/host/browser-host.c's `MEMSITES=1`, now also *at the load's peak* (the sites copied each time the live bytes
pass the last copy by 64 KB: `peak`, `psite` lines), and with tools/browser-host-test.sh's new `HOST_M32=1`: the two
front ends for a 32-bit PC without the sanitizers, pointers and QuickJS's values as on the Amiga (the 64-bit build's
figures were 1.5-2.5 times the 68k's). The page, its scripts run, the caches cleaned (a 32-bit PC; the host's own
fonts, 3 MB, in both columns):

| | round 10's build | this round |
|---|---|---|
| at the load's peak | 22,540 KB | 16,314 KB (-6.2 MB) |
| at its end | 14,175 KB | 12,191 KB (-2.0 MB) |
| JavaScript at the most | 7,697 KB | 6,356 KB |

What was held at the peak and what was done (Zenix patch 0037 unless said):
- **The page's HTML source** (1.3 MB, item 2): below.
- **The parser's input buffer** (3 MB at the peak: libparserutils appends a whole chunk before it reads any, and a
  file arrives in one chunk of 1.3 MB, doubled to 2 MB; its UTF-8 buffer doubled to 2 MB for one 723 KB token):
  the parser is fed 32 KB slices, and its UTF-8 buffer grows only when less than a quarter is free (1.1 MB left, the
  one token's).
- **Inline scripts' text twice**: NetSurf kept a second copy of every inline script's text for the page's life
  (never read again: no longer kept), and the page's 723 KB inline payload (Next.js' `self.__next_f.push`) stays in
  the document after it ran: a script's text of 16 KB or more is emptied once it has run (zenith-web-js; what it made
  lives in its objects; a script reading an old script's text sees it empty).
- **QuickJS kept every function's source** for `Function.prototype.toString()`, each function its own copy, so a
  bundle was held once for each level of nesting while it was compiled (2.1 MB of the peak): a function's source is
  kept when it is at most 2,048 bytes (a longer one's toString() is "function f() { [native code] }"; the host's
  measure for 0 / 512 / 2,048 / 8,192 / all: 15.98 / 16.37 / 16.77 / 17.10 / 18.06 MB at the peak). And `js_exec`
  copied each script only to add a NUL (the 418 KB chunk): llcache keeps a NUL after a source and the script is
  compiled in place.
- **A queued fetch's answer state** (fetch_http.c, both programs): 5.5 KB made at `setup`, which NetSurf calls for
  every queued fetch (113 pictures: 620 KB); now made when the fetch starts.
- JavaScript's own peak is live data, not garbage: running QuickJS's collector 16 times as often did not move it.

On the 68020 (FS-UAE, 8 MB fast + 16 MB Zorro III, `zenith-web-js -v` on the local copy, 25 minutes of the machine's
time; an emulator's figures): round 10 (old copy): "Memory ran out", a 112 KB request refused first, 542 KB free at
the end, JavaScript at the most 2,890 KB (the scripts cut short). With this round's first part (the source, the
slices, the inline texts): memory still ran out once (a 689-byte request), 1,812 KB free at the end, JavaScript at
the most 7,031 KB: the scripts now run. With all of it: **no request refused in the 25 minutes**, 624 KB free at the
end, JavaScript at the most 7,023 KB, 16.8 MB held; the page was not done in 25 minutes (its scripts run on). A
55-minute run went on without a refusal in the browser, but displayd's helper ttf2font could not draw new font sizes
smooth (no memory; drawn one bit, as before). The scripts' own 7 MB is now the limit on 24 MB: the PiStorm has room.

**2. The HTML source held for the page's life**: llcache.c `llcache_handle_release_source` (new) lets a fetched
object's source go once its only user has read it all (the object leaves the cache: fetched again when asked for);
html.c calls it when the parse is complete, and streams the source (`llcache_handle_force_stream`) as soon as the
encoding is certain (the HTTP header's or the page's meta): the parse never starts again from the source after that.
Nothing in Zenix's front ends reads a page's source after the parse (print() saves the DOM).

**3. The blitter's merge passes for c2p** (docs/d111-canvas-frames.md section 4, "The blitter's merge passes"): on a
4-plane chip screen the CPU packs 4 pens a word by a table and two blitter passes (eight blits a frame, queued:
`blit_c2p4`) make the planes. ztgallery's new `pixtime` (FS-UAE, 68020, 8 MB fast, the chipset's 640 x 256 screen,
an emulator's figures; the stock A1200 still to measure): a 320 x 256 32-bit frame 2.20 -> 0.87 s, stretched to
400 x 300 2.75 -> 1.10 s (-60 %, against the CPU's bit loop of D113); `pixplanar` 3 steps, 42,588 pixels, 0 wrong.

**4. filter** (libcss keeps it as text; redraw.c): grayscale, sepia, saturate, hue-rotate, invert, brightness and
contrast as one colour matrix on every colour and picture the box and its contents draw (patch 0026's plotters; an
outer filter after an inner one; opacity() as opacity; blur() and drop-shadow() not drawn). New render page `filter`:
pixels 91 % (round 10's build) -> 100 %. **The symbols font is not done**: Go lacks the arrows, checkboxes, stars and
dingbats pages use; a fallback font (a subset of DejaVu Sans, renamed as its licence asks) merged into ttf2font's
smooth fonts would add its glyphs' pictures to every size displayd keeps (the browser loads six or more): which
glyphs and how much memory is the partner's call (proposed, next round).

**5. tailwind4b**: a text field's width as Firefox's (layout.c `layout_input_width`: its size, 20 without one,
characters of 0.6 em, and the font's widest advance less 4 pixels, Go's 1.09375 em; also for a field shown as a
block, which filled its line, and a textarea shown as a block; `size` no longer a width hint: it was size ex, and
size *pixels* for email, url, tel and number); a positioned inline box keeps its static place at its line's top (the
baseline alignment had moved the sr-only 1 x 1 box with overflow hidden to the baseline). tailwind4b 70/80/100 ->
100/100/100 in both browsers.

**6. fixed and sticky inside scrolled boxes** (redraw.c): a sticky box inside a scroll container (an ancestor with
overflow other than visible, not the root's or the body's) is held below that box's inside top as drawn; a fixed box
is not moved by the scroll of the boxes it sits in and not cut by their overflow (drawn in the redraw's own clip).
browser-host's new `SCROLLBOX="ID DY"` scrolls a box (after a first drawing: NetSurf makes scroll bars as it draws).

**prisjakt.nu without scripts** (side by side on the PC): the header's buttons sat 20 pixels off and the
announcement banner was 20 pixels short (everything below it moved up): Tailwind 4 writes px-*, py-* and mx-auto as `padding-inline`,
`padding-block` and `margin-inline`, which libcss does not know (the page's sheets: 79 such declarations). zcssvar.c
(both programs) writes the logical properties as a left-to-right page has them (padding, margin and inset; -block,
-inline, -start, -end; one or two values; a var(); !important kept): the header's buttons and the banner now where
Firefox has them. **The Assistent tab's highlight**: the selected
tab's pill is a `-z-10` span inside a `relative isolate` button; `isolation` was unknown, so the pill was drawn under
the whole page: libcss keeps `isolation` (and a filter and a transform) and they make a stacking context. A card's
corner drawn black: an SVG with a `fill-*` class: libcss keeps `fill` (inherited) and zsvg.c writes it on an <svg>
without a fill attribute; an SVG attribute `fill="var(--x)"` takes the page's variable (also one naming another: the assistant icon's
colours). The page's scores (new copy;
Firefox runs its scripts, so most of the page differs on purpose): sizes 16/19 -> 14/28 % (zenith-web/-js). The
"Nyhet!" badge (absolute, 19 pixels above its tab button) was cut away: the browser's own sheet gave buttons
`overflow: hidden` (Firefox's are visible: now so); and a button's content is centred in its height as Firefox's (the
44-pixel tabs' text sat at their top; the header's menu icon too). **Colours written #RGBA and #RRGGBBAA** were
dropped by libcss (3 and 6 digits only): Tailwind 4 writes transparent as `#0000` (its preflight's textarea
background, bg-transparent; 97 such colours in the shop's sheets): the search field drew the browser's white over its
grey row, and the selected tab's fill was lost; libcss reads them now (patch 0037). Left: the search field's text 12 pixels low, the
"Skapa konto" button 10 pixels high, the hero's animated logo (an https <object>).

**Sizes** (68k, against D113's build): zenith-web 1,267,280 -> 1,277,144 bytes (+9,864: patch 0037's layout, filter,
stacking contexts and llcache parts about 6 KB, zcssvar.c's logical properties and zsvg.c's fill about 2 KB; hue-rotate's
sine computed here, not libm's: sinf and cosf would have cost 5 KB more), its SVG part 38,072 (unchanged);
zenith-web-js 2,221,980 -> 2,231,972 (+9,992); displayd 110,764 -> 111,896 (+1,132: the blitter's c2p);
displayd-zenith 181,108 -> 182,232 (+1,124); libzt unchanged (99,856). The 4-plane c2p takes a second chip bitmap of
the frame's size while frames are drawn (at most 160 KB, freed with the first).

**Scores** (49 pages: round 10's 48 and the new `filter`, boxes / sizes / pixels): every page as it was but
tailwind4b 70/80/100 -> 100/100/100 (both browsers) and rw-shop's pixels 97 -> 98 % (anim's pixels +-1, its timing);
filter (new) 100/100/91 with D113's build, 100/100/100 now. The means: zenith-web 95/97/99 -> 96/97/99,
zenith-web-js 97/99/99 -> 98/99/99. No page fell.

**Tests**: tools/browser-host-test.sh 156 PASS, none failed (new: #RGBA and #RRGGBBAA colours, a scrolled box's sticky header and fixed box
(SCROLLBOX), filter's functions, logical properties, isolation, an SVG's CSS fill, a 17 KB inline script emptied
once run and toString() of short and long functions, a badge above its button and the button's text centred; the
vendored tree equals netsurf-vendor.sh's with patch 0037); one earlier full run failed "every test page drawn the
same with the slimming" on inline.html (a title line missing from one drawing, the machine loaded; not seen in 120
runs of that page alone, and the next three full runs passed); tools/browser-render.sh 49 pages (above);
tools/zld-host-test.sh 53 PASS, 255 of 255 program links byte for byte; FS-UAE: ztgallery pixplanar and pixtime
(item 3), zenith-web-js on the prisjakt.nu copy (item 1), tools/browser-test.sh `ZWEB_ONLY=js`: every check passed but
"the modern-web page spa: all 10 of its checks passed (its title)", which round 10's build fails the same way in the
same run (the test types the next address while the slow spa page is still loading: its wait for green ends at once
on the page before's green); two earlier runs also lost the canvas page: the spa page, still loading, wrote its
address over the first letters typed into the address field (zweb.c no longer writes over what the user is typing),
after which the canvas page passed. The whole of tools/browser-test.sh (all
its boots: step 1 and 2, the scripts, the partner's sites on 64 MB, too little memory) on this round's build before
the button, colour and address-field fixes: every check passed but the canvas page, lost to that same address race.

**Next round**, in order: the symbols font (the partner's call on which glyphs and the memory, item 4 above);
prisjakt.nu with scripts: the scripts' own 7 MB on a 24 MB 68020 (what React keeps: measure the heap by kind with
QuickJS's own counts), and whether the page finishes on the PiStorm; the shop's search field's text (12 pixels low) and
the "Skapa konto" button (10 high); filter's blur and
drop-shadow; the blitter's c2p measured on the stock A1200 (and 8 planes on AGA).

**After merging main (D110, 2026-12-20)**: D110 took patch number 0036 (the form-submit hook for saved logins), so
this round's patch is 0037 (`0037-render11.patch`); netsurf-vendor.sh applies both and makes the vendored tree byte
for byte. Run again on the merged branch: tools/browser-host-test.sh 176 PASS, none failed (D110's checks with this
round's); tools/browser-render.sh 49 pages as above (anim's timing only); FS-UAE tools/browser-test.sh `ZWEB_ONLY=js`
every check passed (the spa page's title too, this time), tools/webopt-test.sh 21 PASS, tools/weblogin-test.sh 13 PASS,
none failed; the whole tools/browser-test.sh (all its boots) every check passed.


## 23. Round 12 (D116, branch d116-render12, 2026-12-20): the symbols font, the shop's layout time and script memory, blur and drop-shadow

The main session's list, in order. Zenix patch **0038** (`ports/netsurf/patches/0038-render12.patch`) holds this
round's changes to NetSurf; its head says each. The prisjakt.nu copy is round 11's (never committed).

**1. The browser test's race.** tools/browser-test.sh's step 3 waited for the spa page's green while dom-basics'
green was still on the screen, so it typed the next address while spa still loaded. The modern-web harness now
passes a page in the colour its `<html data-ok>` names (or `?ok=RRGGBB` in the address): spa.html turns #20a050,
browser-check.py waits for that and checks its screenshot for it. The run of `ZWEB_ONLY=js` on the first try of this
round, with the address's `?ok=` alone, showed spa passing in dom-basics' green: **a loading page's scripts read the
page before's address**. The QuickJS back end took location and document.URL from the window, whose current content
is still the old page until the new one is ready (`browser_window_access_url`); so `location.search` of spa was
dom-basics' `?...&ok=30c030` (and dom-basics never saw its `?trace`, the page before it had none). A router reading
location during the load routes the old address. Now they come from the document's own content (qjs_dom.c
`qjs_doc_url`, patch 0038; a script element's src is joined to the document's base); a new host check follows a link
to a second page and reads its own `location.search` and `document.URL` (round 11's build: the first page's).

**2. The symbols font** (the partner's decision: about 100-150 glyphs, free licence, loaded on demand).
`display/ttf/zenix-symbols.ttf` ("Zenix Symbols", 22,912 bytes) is 164 glyphs of DejaVu Sans 2.37 cut by
tools/mksymfont.py (fontTools): arrows (the ones Go lacks: ↔ ↕ ↖-↙ ↩ ↪ ↺ ↻ ⇄ ⇆ ⇐-⇕ ⇦-⇩ ➔ ➘-➚ ➜ ➤ ⟵-⟷ ⬅-⬇), checks
and crosses (✓ ✔ ✕ ✖ ✗ ✘ ☐ ☑ ☒), stars and asterisks (★ ☆ ✦ ✧ ✪ ✯ ✱ ✳ ✶ ✿ ❀), the menu bar ☰, ≡ ⋮ ⋯ and
the maths pages use as icons, shapes (■ □ ▪ ▫ ▬ ▮ ▲-◅ ◆ ◇ ◈ ◊ ○ ◎ ● ◉ ◐ ◑ ◢-◥ ◯ ⬤), keys (⌂ ⌃ ⌄ ⌘ ⌥ ⌦ ⌫ ⏎ ⏏), ℹ №
and misc symbols and dingbats (☀ ☁ ☂ ☃ ☎ ☏ ☛ ☞ ☠ ☢ ☹ ☺ ☻ ♀ ♂ ♠-♦ ♥ ♪ ♫ ⚐ ⚑ ⚙ ⚠ ⚡ ⚪ ⚫ ✂ ✆ ✉ ✎ ✏ ✐ ✒ ❤ ❮ ❯
❰ ❱). Bitstream Vera's licence (DejaVu's changes are public domain) asks a changed font to be renamed: it is, and
`display/ttf/zenix-symbols.LICENSE` ships in the package zenith-web (`/usr/share/licenses/zenix-symbols`). Wanted but
not in DejaVu Sans (left out): the media controls ⏩-⏺, ⓘ, ❌ ❎ ❓ ❗ ➕ ➖ ➗ ⬛ ⬜ ⭐ ⭕ (emoji in other fonts).
- **Only when needed**: the font's code points are compiled into both browsers (`zsymtab.h`, 328 bytes; zsym.h's
  `zsym_in` looks for the UTF-8 lead byte 0xE2 first). The font and **the TrueType part that draws it**
  (`/lib/zenith-web/ttf`, 8,724 bytes: ttf2font's reader and rasteriser, display/ttf/ttf.c, a part loaded as the SVG
  part is: zpart.c, moved out of zsvg.c and shared) are read at the first character of a page's text that the font
  has; a page without one reads neither.
- **A glyph at a size only when first shown** (zplot.c): its advance comes from the font's metrics at the text's em
  (no drawing); its coverage (ttf.c's 4 x 4 samples, a byte a pixel) is made when it is first drawn at that size and
  kept with its picture in the server, in the text's colour, until 48 others came after it. Not every size displayd
  keeps, and nothing in displayd changed.
- **Memory** (read from the code and the files): the font 22,912 bytes and the part 8,724 bytes (once, for the
  program's life: a part's memory is never given back); the glyph table 1,152 bytes; each glyph's coverage w x h
  bytes (at 16 lines ✓ 8 x 8 = 64 bytes, ☰ 11 x 10 = 110; all 164 at 16 lines would be 15.5 KB); each glyph's picture in the
  server w x h x 4 bytes a colour; while a glyph is drawn the first time, 48 KB of work and 6 KB for its samples
  (given back at once). In FS-UAE (68020, the whole tools/browser-test.sh): the script page's heading (✓ ☰ at 38
  lines) read the font (22,912 bytes) and the part (8,364 bytes in memory) in both browsers and drew ✓ 17 x 18 and
  ☰ 25 x 24 (306 and 600 bytes of coverage); the test's deep page, whose nested lists' markers NetSurf
  writes as ▪ and ○ (list-style square and circle: until now the 8 x 8 box), drew them at 18 lines (72 and 156
  bytes); pages without such characters read neither.
- The PC's render harness measures and paints them the same way (browser-host.c with ZFONTS; browser-render.py draws
  the characters from the font). New render page `symbols`: 88/88/99 % with round 11's build, 94/94/99 % now
  (Firefox takes ⋮ ⋯ from another font, and ⏸ is not in ours).

**3. "Keep full script source"**: docs/d110-web-options.md 12.10 (the setting `script-source`, the Scripts tab's
tick; QuickJS's cap became the variable `zqjs_source_max`).

**4. prisjakt.nu with scripts: where the time and the memory go.** Measured on the PC with the 32-bit front ends
(tools/browser-host-test.sh `HOST_M32=1`), the copy loaded with its scripts:
- **The time is the layout, not the scripts.** A gprof build: of 9 s, 37 % in `css_unit_len2device_px` (270
  million calls), 10 % `layout_flex` (4.2 million calls), 6 % `layout_block_context`; the page was laid out 5 times.
  The scripts: 130 ms of compiling and 2 ms of running in all (the PC's QuickJS). The cause: a flex item stretched
  to its line's height was laid out again (`layout_flex__place_line_items_cross`), and every level of nested flex
  rows did so for its items: 2^depth layouts of the innermost boxes. Now an item is laid out again only when its
  cross size changed, and in a row not at all when it is a plain block (overflow visible) whose children's layout
  cannot depend on its height (no in-flow child, picture or inline block with a percentage height, min-height or
  max-height, no positioned child). The page's drawing orders are byte for byte the same; its load on the PC
  **8.7 -> 1.1 s**.
- **The memory.** QuickJS's own counts (the PC's new `JSMEM=1`) and the allocation sites at the peak (`MEMSITES=1`
  with the new `MEMDEPTH=N`, the caller N frames up: zjs.c's allocator hid QuickJS's callers) and a measure of each
  script (its compile and its run): the page's async chunks (Turbopack) each push a function returning its modules;
  the 11 KB runtime that takes them ran last (scripts run in document order), so every chunk's compiled modules
  waited for it, those the page never uses too: 5.1 MB of JavaScript before it ran, 2.4 MB after. NetSurf now runs
  the ready async scripts **smallest first** (an async script may run whenever it arrives, by the HTML spec): the
  runtime runs before the big chunks and each chunk's unused modules go as it comes. And the source kept for
  toString() is cut at **256 bytes** (round 11: 2,048). The peak is now the compiling of the 408 KB chunk. A 650,000-
  character payload (Next.js' flight data, self.__next_f) is held as one 16-bit string, 1.3 MB, as long as the page.
  JavaScript at its most (32-bit PC): **6,356 -> 5,133 KB** (the order 5,475, the cap 5,133); the whole load's peak
  13.3 -> 12.0 MB.
- **On the 68020** (FS-UAE, 8 MB fast + 16 MB Zorro III, `zenith-web-js -v`, script-time 600, 25 minutes of the
  machine's time; an emulator's figures): the copy over HTTP (tools/browser-servers.py) was asked for only the page
  and its first style sheet in 25 minutes, with this round's build and with round 11's alike (a 7-minute run), while
  the PC's front end asks for all 41 files over HTTP, also from a server that sends 4 KB pieces 2 ms apart; from the
  disk (file://, as round 11 measured) nothing was logged after the JavaScript runtime was ready, the browser held
  about 15 MB at the end (1,399 KB free; round 11: 624 KB) and the page was not done. Where the 68020's time goes
  in that load is not known yet: next round's first item (the kernel's process table, the serial hook 0x1d p, and a
  -v line for each script compiled and each layout).

**5. The shop's last offsets** (side by side, the copy without scripts; new render page `fields2` with the patterns):
the search field is a one-row textarea with `min-h-[48px] h-[48px] py-[12px]` and box-sizing border-box: NetSurf
applied min-height (and max-height) to the content box, so the field was 72 pixels and its text 12 pixels low;
min-height and max-height are now the border box's with border-box (layout_find_dimensions and
layout_apply_minmax_height). The search button, absolute at `bottom: 4px` in the field's padded flex box, was
placed from the content box: an absolute box in a flex container is placed from the padding box, as in a block.
"Skapa konto": the feature list above it had `line-height: var(--tw-leading, var(--text-body-small--line-height))`
and Tailwind 4 sets `* { --tw-leading: initial }`; a custom property set to initial is the guaranteed-invalid value,
so var() takes its fallback (zcssvar.c; it took "initial", line-height normal: 17 pixels a line, not 22). And a
`<button>` shown as a block, flex or grid box is block-level and as wide as its content (it was an inline block
whatever its display). fields2: 38/75/99 -> 88/88/100 % in both browsers; the shop's search text and button now
where Firefox has them (sizes 14/28 -> 16/28 %, pixels 78/72 -> 79/72 %: Firefox runs the page's scripts).

**6. filter's blur() and drop-shadow()** (redraw.c). The first version drew a blurred fill as four steps of its colour
inside its edge; the partner, from the side by side: not a blur (Firefox spreads it outside the box, about 3 x the
radius, smoothly, and softens what is inside). Now blur(S) is three box blurs of d pixels, d as the Filter Effects
spec gives for a standard deviation S (3 S sqrt(2 pi) / 4: close to a Gaussian, reaching 3 d / 2 past the edge), each
pass a running sum, so it costs the pixels' whatever the blur. A fill is a picture of the rectangle blurred
(separable: a profile across and one down, blurred three times each, the pixel their product), at most 128 x 128
pixels (a bigger blur made at a fraction of the size and stretched: it holds no detail), in its colour with the
opacity as alpha, the last four kept; a picture is copied with room for the blur and blurred premultiplied (at most
48 source pixels round it, the last four copies of at most 128 x 128 kept: 256 KB); the clip is widened by the reach.
Text is not blurred (that would need its glyphs drawn off-screen): faded below 3 pixels of blur, left out from 3,
where Firefox leaves a faint smear. drop-shadow(X Y S COLOUR) draws the box and what it holds first in the shadow's
colour, moved and blurred the same way (a picture's shadow is its alpha blurred in that colour). The render harness
now paints a picture's own pixels (browser-host.c's `BMPPIX=1`, set by tools/browser-render.sh; before, a picture was
its first pixel's colour, so a blurred picture with its clear border read as white). New render page `filter2`:
pixels 95 % (round 11's build) -> 100 %.

**Sizes** (68k, against this branch's start, round 11's build after D114's merge): zenith-web 1,296,468 ->
1,308,448 bytes (+11,980: the symbols' measuring and drawing and their table ~3 KB, the part loader ~1 KB, filter's
blur and shadow ~5.5 KB, layout ~1 KB, the async order ~0.5 KB), zenith-web-js 2,251,580 -> 2,264,796 (+13,216),
zenith-web-js-fpu 2,215,016 -> 2,226,288 (+11,272); the new parts and files: /lib/zenith-web/ttf 8,724, zenix-symbols.ttf 22,912;
displayd unchanged (nothing changed there). With the rasteriser linked in (this round's first build) the browsers
were 8 KB bigger.

**Scores** (52 pages: round 11's 49 and the new symbols, fields2, filter2; boxes / sizes / pixels): every page as it
was (anim's pixels +-1, its timing); symbols (new) 88/88/99 -> 94/94/99, fields2 (new) 38/75/99 -> 88/88/100,
filter2 (new) 100/100/95 -> 100/100/100 (both browsers). Means: zenith-web 96/97/99, zenith-web-js 98/99/100. No page
fell.

**Tests**: tools/browser-host-test.sh 181 PASS, none failed (new: the symbols' advance with and without the font,
script-source's toString(), the shop's field and buttons (min-height with border-box, an absolute box in a padded
flex box, a flex <button> block-level, var() past initial), blur's steps and a drop-shadow, a loading page's own
location; round 11's filter check now expects blur's steps; the vendored tree equals netsurf-vendor.sh's with patch
0038); tools/host/zset-test.sh 122 passed; tools/browser-render.sh 52 pages (above); tools/zld-host-test.sh 53 PASS;
FS-UAE: the whole tools/browser-test.sh (all its boots) on the build before the location fix and the real blur: 137
PASS, one FAIL, the spa page's screenshot in its own colour (spa passed, but its `?ok=` was read from the page before:
the location bug above); then on the final build tools/browser-test.sh `ZWEB_ONLY=js` 52 PASS (the spa colour too),
tools/webopt-test.sh 21 PASS, tools/weblogin-test.sh 13 PASS, none failed.

**Next round**, in order: prisjakt.nu on the 68020 (where its time goes there: the kernel's process table by the
serial hook 0x1d p during the load, and why only the page and its first style sheet are asked for over HTTP);
QuickJS's compiling (a 408 KB chunk costs ~8 times its size while it compiles: the peak now); the blitter's c2p
measured on the stock A1200 (round 11's); Firefox's fonts for ⋮ ⋯ and the media controls (⏸ is not in DejaVu Sans:
Noto Sans Symbols 2, OFL, has them) if pages show them.


## 24. Round 13 (D117, branch d117-render13, 2026-12-21): the 68020's stall on prisjakt.nu, bohuslaningen.se, SVG sprites, compile memory

Zenix patch **0039** (`ports/netsurf/patches/0039-render13.patch`) holds this round's changes to NetSurf, libhubbub
and QuickJS; its head says each.

**1. prisjakt.nu on the 68020: the stall** (FS-UAE, 8 MB fast + 16 MB Zorro III, `zenith-web-js -v` on the copy over
HTTP, the kernel's process table by the serial hook `0x1d p` every minute; an emulator's figures). The tables showed
zenith-web-js asleep (an event wait) with its CPU ticks unchanged from one table to the next, and a tlspipe child
waiting too: the browser was not busy, it was blocked. fetch_http.c's `tls_step` read tlspipe's first lines with
`read()` on a blocking pipe whenever the fetch was in its TLS state; with nothing in the pipe (a handshake with a
picture server the emulator could not finish) the whole browser waited until the helper said something, for ever.
Now it reads only what `poll()` says is there, and TLS_MS's limit (240 s) ends a handshake that never answers. With
that, the copy's own 40 files were all fetched (round 12's build: 2 in 25 minutes). Also found and fixed on the way:
- **Name lookups held the browser**: `zconnect_begin` looks a name up and waits for netd's answer (lwIP retries for
  about 15 s when no server answers), for every fetch. A fetch now asks netd itself (SOCK_RESOLVE on a datagram
  socket, readable when the answer is in: kernel/netproto.h) and goes on in `hf_poll`; each host's answer (or
  failure) is kept for its other fetches (10 minutes, a failure 2 minutes); a second fetch of a name being looked up
  waits for the first's answer.
- **TLS fetches could take every fetch slot**: NetSurf's dispatcher now starts at most 2 https fetches at once
  (patch 0039, `ZFETCH_TLS_MAX`): each handshake takes the 68020 for minutes, and the page's own style sheets and
  scripts waited behind the pictures' handshakes.
- `-v` now says each fetch's start and end and, every 20 s while fetches run, each one's state and age and how many
  wait to start (the address without its query: a form sent with GET carries what was typed).
- Still slow, not stuck: the 608 KB page took 205 s to arrive and parse, and its scripts then run; the 68020 had not
  drawn it at the end of a 15-minute run.

**2. bohuslaningen.se** (the partner's A1200; a local copy, never committed):
- *Without JavaScript, one letter a line*: only at 1200 CSS pixels and wider (75rem). The site's styled-components
  write `}/*!sc*/\n@media screen and (min-width:75rem){.lbcmeA{width:calc(100% - var(--outsider-ad-width))}}`; the
  comment before the at-rule hid it from zcssvar.c, which copied the block as it was, var() and all: the main column
  was 0 pixels wide. Comments before a rule's prelude are now skipped.
- *With JavaScript, "Aj då – Ett oväntat fel"*: React's hydration threw "cannot set property '__reactFiber$..' of
  undefined". Three engine faults: libhubbub (this release) did not know `<source>` and `<track>` as void elements,
  so a `<picture>`'s first `<source>` took the rest of the picture inside it and React found no node where it
  expected one; `innerHTML = "<script></script>"` made no element (the fragment parser put a leading script, style
  or link in its head, and only the body's children were taken); and QuickJS wrote before its label array when a
  label could not be made (out of memory at the script cap: a heap overflow found with AddressSanitizer), now a
  clean out-of-memory error. The page's scripts then run without an error on the PC; they hold about 24 MB at their
  most on a 32-bit PC (React's state for the whole page), more than a 24 MB 68020's automatic cap gives them.
- *Logo and icons*: SVG sprites (`<use href="#icon-search"/>` naming a `<symbol>` elsewhere in the page), which
  libsvgtiny does not draw. zsvg.c writes the named `<symbol>`'s children in place of the `<use>`, in a group that
  maps its viewBox onto the use's box (100% of the outer viewport by default, scaled evenly and centred). An `<svg>`
  without width and height (the logo) had no size at all, so CSS's width: 100% in a shrinking box gave 0: it now
  takes the default object size, 300 wide, in its viewBox's shape.
- *The shaded "Bohusläningen Krim" bar*: `background: var(--corp-color-400)`, set per body class for each of the
  publisher's 32 sites (`.site-BN { --corp-color-400: ... }`). zcssvar.c rewrites a sheet when it is converted,
  before `<body>` exists; html.c now gives the front end a look at the page's text before it is parsed
  (`html_zpeek_hook`), zcssvar.c takes the classes of `<html>` and `<body>` from it, and a rule naming only those
  classes sets the page's own values, as a :root rule does.
- Left as they are: the header's buttons and the "Senaste nytt" list are made by the site's JavaScript; the lead
  photo is on an https host the PC's harness cannot fetch.

**3. The media controls** (⏩ ⏪ ⏭ ⏮ ⏯ ⏴-⏺) and ⬛ ⬜ ⭐ ⭕, which DejaVu Sans lacks: 16 glyphs of Noto Sans Symbols 2
(SIL Open Font License 1.1, its text in display/ttf/zenix-symbols.LICENSE) copied into the symbols font by
tools/mksymfont.py, scaled to its 2048 units an em: 180 glyphs, 24,028 bytes (+1,116). The render harness's Firefox
now takes the characters the Go fonts lack from the same font (it picked a system font that differed from run to
run: the symbols page's ⏸ 8 or 13 pixels wide); the symbols page 94/94/99 -> 100/100/100.

**4. QuickJS's compiling** (round 12: a 408 KB chunk briefly costs ~8 times its size, the shop page's peak). Measured
on the 32-bit PC: at the end of that chunk's parse its 1,935 function definitions held 0.76 MB of definitions, 1.04
MB of byte code in 1.28 MB of buffers, 254 KB of labels, 164 KB of variables. A function's buffers are now trimmed to
what they use when its parse ends (they stay until the whole script is compiled): the shop page's JavaScript at its
most 5,133 -> 4,920 KB. Compiling a nested function before its parent's parse ends would cut more, but its closures
are resolved against scopes not yet complete: not done.

**Scores** (52 pages, boxes / sizes / pixels, against round 12's final run): every page as it was but symbols
94/94/99 -> 100/100/100 (the pinned reference font) and anim's pixels +-1 (its timing). Means: zenith-web 96/97/99,
zenith-web-js 98/99/100. No page fell. bohuslaningen.se's copy at 1400 pixels (not one of the 52; Firefox runs its
scripts): sizes 16 -> 61 %.

**Tests**: tools/browser-host-test.sh 184 PASS, none failed (new: <source> void in a <picture> and innerHTML's
leading <script>, a comment before an @media, <use> of a <symbol> and an <svg>'s default size, a variable set by the
body's class; the vendored tree equals netsurf-vendor.sh's with patch 0039); tools/browser-render.sh 52 pages;
tools/zld-host-test.sh 53 PASS. FS-UAE on the final build (c0f0f101; then the check below): tools/browser-test.sh
`ZWEB_ONLY=js` 52 PASS, tools/webopt-test.sh 21 PASS, tools/weblogin-test.sh 13 PASS; the whole tools/browser-test.sh
138 PASS, none failed, after its "no fetch failed" check learnt to pass over -v's new fetch progress lines (the run
before that change: 137 PASS, that check the one FAIL).

**Sizes** (68k, against round 12's final build): zenith-web 1,308,448 -> 1,314,988 bytes (+6,540: the name
lookups and fetch states ~2 KB, inline SVG's <use> and sizes ~2 KB, the body-class peek ~1 KB, the innerHTML head
and parser ~1 KB), zenith-web-js 2,264,796 -> 2,271,800 (+7,004); the symbols font 22,912 -> 24,028 bytes.

**Next round**: prisjakt.nu on the 68020 is no longer stuck but still slow (the 608 KB page took 205 s to arrive
and parse; its layout and scripts after that): measure where a 68020's time goes now; bohuslaningen.se's scripts
(24 MB on a 32-bit PC: React's state for the page) against the 68020's cap; QuickJS: compiling nested functions
before the script's end (the rest of the compile peak).

## 25. Round 14 (branch browser-r14, 2026-12-23): SVG drawn whole, the space after a link, TLS on a 68020

Zenix patches **0043** (SVG's fill rule and line ends, compact arc flags) and **0044** (the space before an inline's
text); their heads say each.

**1. SVG drawn torn** (found on the A1200: Wikipedia's logo, wordmark and tagline as fragments and dots). The cause
was the plotter, not the numbers or libsvgtiny: a path reached zplot.c whole (the PC's front end counted every
sub-path of the wordmark's 1,781 floats), and zplot.c filled each sub-path on its own as a polygon of at most 64
corners, each curve as 8 straight steps: a letter's outline (a W of 40 curves, 320 corners) was cut at its 64th corner
and drawn as a fragment, and a letter's hole was a sub-path of its own, filled over the letter. Now:
- `ports/netsurf/zenix/zpath.c` fills a whole path as one shape: every point through the matrix once (the only
  floats), whole numbers in 1/256 pixel after; curves split in halves until each piece is within a fifth of a pixel
  of straight; the edges of all sub-paths in one table cut to the clip (a part left or right of it stands in as an
  upright edge on that side, so the winding stays right); four samples down each pixel row, each edge's crossing exact
  across; the nonzero rule (SVG's default) or evenodd decides what is inside; each row given out as runs of equal
  coverage. A server that blends (DPYCAP_ALPHA) gets the edges' pixels in 16 steps of the colour's alpha (whole runs
  stay one fill), another a pixel at least half covered.
- Strokes are filled the same way: each straight piece a band of the stroke's width (scaled by the drawing's matrix:
  Lucide's 2-unit strokes in a 24-unit icon drawn 16 pixels wide are 1.33 pixels, as Firefox draws them), round joins
  at the corners, and round ends where `stroke-linecap: round` (Lucide's dots: a line 0.01 long) else butt ends.
- Patch 0043: libsvgtiny reads `fill-rule` and `stroke-linecap` (attribute and style, inherited), NetSurf's SVG handler
  passes them in the style's `fill_type`/`stroke_type` (it left `stroke_type` unset), a linear gradient's pieces are
  drawn in whole pixels (no seams between them), and an arc's two flags are read one character each ("a1 1 0 011-1",
  path optimisers' form: `%f` read "011" as one number and the rest of the path was lost).
- zpath.c is the SVG part's (`/lib/zenith-web/svg`, loaded with a page's first SVG; its entry hands `zpath_draw` to
  zplot.c), at -O2: the program grows 1,032 bytes, the part 11,280 (both against main's c0de3505).
- The PC's headless front end draws with the same code and prints the runs (`span X0 Y X1 COVERAGE COLOUR`), which
  tools/browser-render.py paints (before, the harness filled the corner lists in Python, which is why it never showed
  the A1200's fault). Against Firefox (headless, a page with Wikipedia's wordmark and tagline at 240 and 234 pixels;
  a local copy, not committed): on average 1.3 and 2.3 levels of 255 off per pixel, no pixel more than 64 off in the
  wordmark, 2 in the tagline; against rsvg-convert 1.4 and 2.1.

**2. The space after a link** (Hacker News: "Starship Caught(space.com)", the site written
`<a ...>Caught</a><span class="sitebit comhead"> (<a ...>`). NetSurf moves a text's leading space to the box before
it, which layout reads as the space after that box; before a `<span>`'s text that box is the span's start, and layout
never reads a space there. Patch 0044 gives the space to the nearest box before that layout does read (a text, an
inline's end, a replaced box), unless that one already ends with a space (the rule of CSS 2.1 16.6.1: spaces collapse
across inline boxes). The title's "(" moved from x 107 to 111 on the PC's front end (13-pixel title, 8-point site).

**3. TLS waiting for the random pool.** A fresh image has no seed file, and the kernel credits only key presses, SLIP
frame ends, the floppy's index and the Pi's RNG200 (D19); tlspipe then waits in `/dev/random` and zenith-web's 240 s
ran out with "the handshake took too long".
- The browser now says it in the status line ("Waiting for the random pool before TLS with HOST: type on the
  keyboard (about 130 keys) to fill it"; since D126 "TLS with HOST waits for the random pool: type about 130 keys or
  move the mouse for 2 minutes") and, when the time runs out, the error page says the pool is still empty and what to do
  (fetch_http.c: tlspipe's `info` line about the pool marks the connection).
- The render test's site boot writes a seed to `/dev/random` first, as browser-test, weblogin-test, wget-test and the
  other TLS tests already did.
- More entropy sources, considered and not built in this round (approved 2026-12-23 and built as D126: (a) with a test
  of the movement, (b) and (c) mixed in without credit; [d126-entropy.md](d126-entropy.md)): (a) the mouse: D19 mixes its counters but credits nothing because they are sampled on the
  tick (the same crystal as the beam position). The *amount* a hand moves is not the crystal's, though: a cautious
  credit of an eighth of a bit for each tick in which the counters changed, at most two bits a second, would fill the
  pool in about two minutes of moving the mouse. (b) Network frames' arrival: not credited (a remote machine times
  them, and on a stock A1200 the receive interrupt is sampled by the same crystal). (c) The CPU's own clock against
  the beam (jitter entropy): on a stock A1200 the 68EC020 runs from the system crystal, so there is nothing to
  measure; an accelerator with its own crystal (the 1260's 50 MHz) does drift against it, but it needs a health test
  that turns itself off on a locked machine. For a headless machine the honest answer stays the seed file (D19:
  `/var/lib/random-seed`, rewritten when the pool is first seeded and at a reboot), or root writing a seed to
  `/dev/random`.

**4. The 14 MHz 68020's TLS handshake** (D124's note: 70-135 s with a seed, servers gave up). `cryptotest time` now
times a handshake's arithmetic (an emulated stock A1200, FS-UAE at its own speed: an EMULATOR's figures):

| Operation (cryptotest time) | BearSSL (constant time) | round 14 (variable time) |
|---|---|---|
| X25519 (c25519_m15), one multiplication; a handshake makes two | 4.9 s | (the same) |
| ECDH P-256 / P-384, one multiplication | 10.0 s / 54.4 s | (the same) |
| ECDSA P-256 verify | 18.1 s | 10.1 s |
| ECDSA P-384 verify | 109.1 s | 54.4 s |
| RSA-2048 verify (e 65537) | 7.2 s | 3.7 s |
| RSA-4096 verify (e 65537) | 34.6 s | 14.4 s |
| SHA-256, SHA-384, ChaCha20-Poly1305 | 30, 11, 16 KB/s | (the same; ChaCha20-Poly1305 40 KB/s since 2027-01-01, D21) |

So a chain with a P-384 or RSA-4096 signature in it took minutes. What was done:
- **Verification in variable time.** BearSSL's code is constant-time throughout, which signing needs and verifying
  does not (the signature, the hash and the key are public). `zc_ec_vt` (crypto/zc/zc_ecvt*.c, zc_shamir.h) is
  BearSSL's own curve code compiled again with an ECDSA `muladd` by Shamir's trick: one pass over both multipliers two
  bits at a time with the 15 sums made first (P-384: 384 doublings and at most 192 additions, not 768 and 384).
  `zc_rsa_public` (zc_rsavt.c) does e = 65537 in 17 Montgomery multiplications, not the constant-time window's 59.
  BearSSL's files stay unchanged (crypto/bearssl/README); the TLS client and the chain check use the new code.
  Checked on the PC against BearSSL's results (120 random sums on three curves, 24 RSA keys) and Wycheproof's
  vectors.
- **Sessions kept across helpers.** The browser starts a tlspipe per connection, and BearSSL's session cache lived
  in the helper. `tlspipe -r` takes the session the caller kept for the host and port on its input and says the new
  one before `ok` (never in its arguments, which `ps` shows); zenith-web and wget keep them in memory for their run.
  A server that keeps sessions by ID then skips the key exchange and the certificates.
- **Verified intermediates kept.** After a chain is accepted, tlspipe says the SHA-256 of the leaf's issuer when that
  certificate was itself verified (not an anchor); later helpers take such a certificate as an anchor
  (`zc_x509_set_known`), so another site under the same intermediate costs one signature, not two. Only the leaf's
  issuer, only when its hash matches, and only certificates this run saw verified up to a real anchor; a forged
  intermediate with a known one's name is refused (crypto-test.py anchors).
- Not done: OCSP was never fetched (D21 8.2), so there was nothing to turn off. The ClientHello still lists P-384 and
  P-521 for the key exchange: servers pick X25519 first, and a server that only takes P-384 still works on the 060.
  BearSSL does not resume by session tickets, which many servers prefer to IDs.

Measured on whole handshakes (tools/tls-speed-test.sh: wget in FS-UAE at stock speed against the PC's test servers):

| wget https://, the chain | before | after |
|---|---|---|
| RSA-2048 leaf under an RSA-2048 intermediate | 57.8 s | 43.6 s |
| ECDSA P-256 leaf under a P-256 intermediate | 102.3 s | 74.9 s |
| RSA-2048 leaf under an RSA-4096 root's intermediate | 95.0 s | 58.2 s |
| ECDSA P-256 leaf under a P-384 intermediate and root | failed after 242.7 s | 208.1 s |
| two connections to one server (the second resumed) | 116.2 s (not resumed: a helper each) | 45.9 s (the server counted the resumption) |
| two servers under one intermediate | | 81.6 s (two full: 87.2 s) |

What is left: about 35 s of every full handshake is neither the signatures nor X25519's two multiplications (two
4.9 s); the test now also times a plain http fetch and the helper's start, to find it next round. P-384 is still
about a minute a signature; a 68k assembler i15 Montgomery multiply (D21 3.6's plan) is the next step there.

**Found (the audit of 2026-12-24, userland-01, -02, -18; every figure FS-UAE's stock A1200):** that sum was wrong in
three places. (1) The key exchange was not X25519: the ClientHello offered P-256 first and the test servers took it,
16.6 s (10.07 for the multiplication, 6.56 for the public key) where X25519 is 9.8 s. (2) The idle A2065's polled
driver stretched everything that computes by 1.197: 5 to 7 s of a handshake. (3) `cryptotest time` checked a
signature with r = s under the generator as key, 12% (P-256) and 7% (P-384) easier than a real one. The 43.5 s of the
RSA chain are: three RSA-2048 checks 11.2 s, the P-256 key exchange 16.6 s, the idle network 5.5 s, and about 10 s of
honest rest (the handshake hashed three ways, the certificate parser, records, wget and the helper's start 1.3 s,
TCP). Since then: X25519 is offered first, the idle driver makes no transfer calls, and cryptotest times real
signatures and each curve's public key. The 16-bit multiply of D21 3.6 step 2 does not help (userland-03: 3 to 9%, and
wrong answers); a stock A1200 stays at 20 to 30 s for a new server whatever is done. Not measured again yet after
these changes.

**5. zenith-settings' fields** take the kit's field keys (2026-12-23): Ctrl-A chooses the whole text (drawn as
chosen; typing, Backspace or Del replaces it), Del, Ctrl-B/F/E/K/U and Amiga-X; the search takes Ctrl-A too.

**Tests**: tools/browser-host-test.sh 197 PASS, none failed (new: SVG fills, holes by both rules, compact arc flags,
150 corners, strokes and round ends, every pixel against rsvg-convert; the space before an inline's text; the random
pool's message and error; sessions handed across helpers); tools/host/crypto-test.sh vectors, wycheproof, openssl,
anchors all passed (new: the variable-time arithmetic against BearSSL's; known intermediates, a forged one).
FS-UAE: tools/browser-test.sh (`ZENIX_FAST=1`) 141 PASS after two of its checks were mended (tlspipe -r's new -v
lines are no failed fetches; the low-memory boot's second run is found by ztgallery's own `run /bin/sudo:` line: the
check looked for a whole command line ztgallery never says), the real tlspipe -r handing its session and verified
intermediate back; tools/zsettings-test.sh 45 PASS (the field typed "ac", Ctrl-A, z: "Typed: z");
tools/crypto68k-test.sh on the 020 (the table above); tools/tls-speed-test.sh at stock speed (the table above);
tools/wget-test.sh at stock speed 29 PASS (wget now hands tlspipe -r its sessions); tools/weblogin-test.sh 13 PASS
(saved logins over https, the browser's -r path). Not run: the render set against Firefox (no puppeteer-core on this
PC: browser-render.sh says SKIP), tools/webopt-test.sh, the A1200.

**Found, not fixed** (for the next round): in FS-UAE the icon jssvg.html's script makes (Lucide's way:
createElementNS, `replaceWith`) is not drawn after the page is done (round 13's screenshot shows the same; the PC's
front end with JavaScript draws it): browser-test only counts the two inline pictures' colours, so it passed.
**Not a fault** (2026-12-24): the test loads that page right after turning "Always use JavaScript" off, so its script
never runs; with scripts (F6) the icon is drawn on the 68020 too. browser-test now does both and counts the icon's own
colour: none without scripts, its line with them.

**Sizes** (68k, against main's c0de3505): zenith-web 1,331,728 -> 1,332,760 (+1,032), its SVG part 38,072 ->
49,352 (+11,280: zpath.c and patch 0043), tlspipe 105,360 -> 109,920 (+4,560: the
variable-time curves and RSA, sessions and known intermediates), wget 26,252 -> 27,368 (+1,116), zenith-settings
74,560 -> 75,608 (+1,048).
