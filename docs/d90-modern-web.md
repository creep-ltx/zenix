# D90: the modern web in `zenith-web-js`: a test corpus, its fixes, canvas 2D and Web Audio

Branch `d90-canvas`, 2026-12-18. The partner (2026-12-18, relayed by the main session): "come up with a lot of modern
day web tests for the browser and make it handle things. Maybe even being able to run the ByteBandit.xyz web demo."
Part A is the corpus and the fixes it asked for (sections 1-6); part B is browser step 4, canvas 2D and Web Audio for
that demo, approved in D82 (docs/d82-browser.md section 14, "Step 4") and designed here before the code (sections
7-13). Everything is built in `zenith-web-js` only: `zenith-web`'s program is main's (section 5).
*Verified* = a test checks it (the PC's `tools/browser-host-test.sh`, FS-UAE's `tools/browser-test.sh`), *read* = from
the source named, *proposed* = designed, not built.

## 1. In plain words

- **The corpus** is eight test pages of our own (`tools/tests/browser/modern/`, 165 checks), each checking itself in
  its script and writing PASS or FAIL into the page (and its title, and the page turns green #30c030 or red): what today's
  sites use, from JavaScript's syntax to the DOM, events, forms, fetch, storage, history, CSS layout and a small
  React-like app with a hash router. The same pages pass 165 of 165 in Firefox (checked while writing them: the pages
  are right, not tuned to our browser).
- **Before:** `zenith-web-js` passed 119 of the 165. **After:** 162 (rebased on main with D89's patch 0008, which
  fixed a listener on an event's target running twice; 155 before that rebase). The three left are CSS that
  NetSurf's engine has no layout for (section 6).
- **The worst finding** was not a missing feature: every DOM string with a letter past ASCII lost its end in
  JavaScript (`createTextNode("Göteborg").data` was `"Götebor"`; an `onclick="..."` with å did not compile). Every
  Swedish site was hit.
- **CSS custom properties** (`--x` and `var()`), `calc()`, `gap` and grid, which almost every new site uses and
  libcss 0.9.2 does not know, are now rewritten before libcss reads a style sheet (section 4): colours and spacing that
  vanished come back, and a grid of cards becomes a wrapping row instead of one long column.

## 2. The corpus (`tools/tests/browser/modern/`)

| Page | What it checks |
|---|---|
| `es-syntax.html` | ES2015-2023 syntax, each piece compiled on its own (`new Function`) so one unknown piece fails one check: let/const, arrows, templates and tags, destructuring, spread, classes with private fields and static blocks, generators, async iterators, `?.`, `??`, logical assignment, BigInt, regex flags (named groups, `d`, `s`, `u`), Proxy/Reflect |
| `es-builtins.html` | Promise (all, allSettled, any, race, finally), microtasks before timers, async ordering, Map/Set/WeakMap/WeakRef, JSON with replacer and reviver, ES2023 arrays, strings, regex lookbehind and Unicode properties, Date, Intl (numbers, currency, dates, plural rules, relative time, collator), typed arrays, TextEncoder, structuredClone |
| `dom-basics.html` | querySelector/All with :not/:nth-child/attributes, closest/matches, classList, dataset, attributes, innerHTML/textContent/outerHTML/insertAdjacentHTML, append/prepend/before/after/replaceWith, DocumentFragment, `<template>`, live collections, style and custom properties, getComputedStyle, getBoundingClientRect |
| `dom-events.html` | bubbling, capture, stopPropagation/stopImmediatePropagation, once, delegation, click(), preventDefault/defaultPrevented, CustomEvent, EventTarget, keyboard/mouse events, DOMContentLoaded/load order, MutationObserver, IntersectionObserver, ResizeObserver, requestAnimationFrame, setTimeout order and arguments, setInterval, performance.now, focus events |
| `forms-url.html` | form.elements, values and defaults, select and radio groups, FormData, constraint validation, reset, submit/requestSubmit, input/change events, URL and URLSearchParams, URI encoding |
| `net-storage.html` | fetch (JSON, text, arrayBuffer, a missing file, a bad address, AbortController), Request/Response/Headers, XMLHttpRequest, localStorage, sessionStorage, history.pushState/replaceState/back with popstate, location.hash with hashchange, navigator, cookies |
| `css-layout.html` | flex (grow, wrap, gap, justify/align, column), grid (fr, repeat), custom properties, calc(), media queries, position fixed/absolute/sticky, transform, box-sizing, auto margins, max-width, display none, rem/em, inline-block, offset sizes, CSS.supports — measured from script with getBoundingClientRect |
| `spa.html` | a small React-like library written in the page (h(), a keyed patch, batched state), a hash router, a fetch-driven list with selection and filtering, an error shown, top-level await and import() in a module |

`harness.js` (ES5, so it runs where a page's own checks may not parse) runs the checks: `T.test`, `T.seq` (steps of
one story, in order), `T.syntax`. A page's checks are counted from its file, so a page whose script dies scores none.

**Tests.** `tools/browser-host-test.sh` (the PC) runs every page in the headless front end built with JavaScript and
reads each page's result; checks that fail for a known reason are listed there with it (XFAIL), any other failure fails
the test, and a listed one that passes says so. `tools/browser-test.sh` (FS-UAE, a 68020) opens two of the pages in
`zenith-web-js` (dom-basics and spa, `?slow=60` stretching their time limits (a fetch step of spa.html once took over 70 s there), `&trace` naming each check in the title
while it runs) and checks their titles and green pages. The harness runs one check a task: on the 68020 a page's
checks in one go ran into the 10 s script limit.

## 3. The score

| Page | before (main before D89) | after, before the rebase | after (on main with D89) |
|---|---:|---:|---:|
| es-syntax | 29/29 | 29/29 | 29/29 |
| es-builtins | 24/28 | 28/28 | 28/28 |
| dom-basics | 20/22 | 22/22 | 22/22 |
| dom-events | 10/20 | 16/20 | 20/20 |
| forms-url | 9/17 | 14/17 | 17/17 |
| net-storage | 14/17 | 17/17 | 17/17 |
| css-layout | 13/22 | 19/22 | 19/22 |
| spa | 0/10 | 10/10 | 10/10 |
| **all** | **119/165** | **155/165** | **162/165** |

*Verified* on the PC (64-bit, ASan, `tools/browser-host-test.sh`). The 7 checks between the last two columns
needed D89's patch 0008 (a listener on an event's target ran twice; `onclick` properties).

## 4. What was fixed (Zenix patch 0010, `ports/netsurf/patches/0010-modern-web.patch`, and `zenix/zcssvar.c`)

In the order of how common the feature is on real sites:

1. **Strings past ASCII** (qjs_dom.c): `qjs_ds_to_js` and five matches by name, class, id and inline handler used
   libdom's length in characters as a length in bytes.
2. **Custom properties, var(), calc(), gap, grid** (`zcssvar.c`, through a hook in css.c and select.c): a style
   sheet's whole text, and a `style` attribute's, is rewritten before libcss reads it:
   - `var(--x[, fallback])` takes the rule's own `--x` (Tailwind's way), else the page's root definitions (`:root`,
     `html`, `:host`, `*`, `body`; outside `@media` or in one that holds at the window's width, never dark-scheme or
     print; a later one wins), else the fallback, else the declaration is left out. An approximation of the cascade:
     a variable set on `.card` for its children is found only if nothing at the root has the name.
   - `calc()`, `min()`, `max()`, `clamp()` are folded when their terms have one unit (`calc(var(--gap) * 2)`);
     mixed units (`calc(100% - 40px)`) go to the layout since D98 (patch 0022: a stand-in length and the expression in
     the rule's content string, docs/d94-render.md section 8); min/max/clamp of mixed units take their first
     absolute length (`min(100%, 600px)` is 600px).
   - `gap: R C` becomes `column-gap: C`, which the flex layout takes between items and lines (layout_flex.c).
   - `display: grid` becomes a flex box whose grid declarations are carried as counter names; since D98 (patch
     0021, docs/d94-render.md section 8) layout_flex.c lays it out as a real grid from them (until then a wrapping
     flex box gave the children an estimated share).
   - The table: at most 2,048 names and 192 KB of text, made at first use; full, it starts again.
   - getComputedStyle(el).getPropertyValue('--x') reads it.
3. **Events**: capture listeners in the capturing phase, `once`, `signal`, handleEvent objects,
   stopImmediatePropagation between one node's listeners, preventDefault only on a cancelable event, and the window
   hearing what bubbles from the document (a page's `addEventListener('click')` or `('keydown')` on window had never
   run: the cracktro starts that way).
4. **Forms**: elements by name and id, RadioNodeList, `form.NAME`, defaults kept apart from a script's value (libdom
   keeps the value in the attribute), reset, constraint validation with `invalid` events.
5. **History and location** for single-page apps: an in-page session history (pushState, replaceState, back, forward,
   go, popstate, hashchange; a link to `#x` is an entry); back past the first entry is the browser's back.
6. **Live collections**, characterData mutations, setTimeout's extra arguments, IntersectionObserver and
   ResizeObserver reporting real states after layout and every change (a lazy loader then fetches only what is
   seen), getComputedStyle before the first layout (inline style and tag defaults, not "display: none"),
   offsetParent.
7. **Intl** for English, Swedish, German and French (numbers, currency, percent, compact; dates by their options;
   plural rules; relative time; lists; a collator that sorts letters before case, also `localeCompare`).
8. **import() from runtime.js** (`__ns.moduleImport`): the cached bytecode of runtime.js has no file name
   (`JS_WRITE_OBJ_STRIP_DEBUG`, patch 0004) and QuickJS refused every dynamic import.

## 5. Sizes and memory (68k, -Os)

Part A alone, on the main of 2026-12-18 before D89:

| | main | part A |
|---|---:|---:|
| `zenith-web` ZEXL image | 1,039,560 | 1,039,560 (the same program: its css.c, select.c and layout_flex.c are 3.11's) |
| `zenith-web-js` ZEXL image | 1,804,764 | 1,852,428 (+47.7 KB) |
| `zenith-web-js` in memory (mkzexe's "mem") | 2,057,324 | 2,105,008 |

Both parts, rebased on main with D89: `zenith-web` 1,040,804 bytes, the size of main's, its code main's but for two
`assert()` line numbers in layout_flex.c (the `ZWEB_JS` lines move them); `zenith-web-js` 1,807,664 -> 1,924,096
(+114 KB: part A 48 KB, canvas and Web Audio 66 KB), in memory 2,060,224 -> 2,176,728.

`zenith-web-js` builds its own copies of css.c, select.c and layout_flex.c with `ZWEB_JS` (netsurf.mk
`NS_JSCORE_SRCS`), linked as objects ahead of `libnscore.a`; `zenith-web`'s copies are unchanged. Of the 47.7 KB:
runtime.js's source 31 KB (it is kept as text in the program and compiled once to bytecode, D82 section 15),
zcssvar.c 11.8 KB, the natives and the hooks the rest. The custom-property table and a style sheet's text kept for the
rewrite (freed when it is read) are on the heap.

**zenith-web without the rewrite:** custom properties help pages without JavaScript as much; putting `zcssvar.c` and
the three files in `zenith-web` would cost it about 15 KB. That is the partner's choice, not done here. (Done in D111,
render round 9, which the partner asked for: the rewrite and SVG are in both programs; docs/d94-render.md section 20
has the cost.)

## 6. What still fails, and why

Nothing in the corpus since D100 (grid, mixed calc() and translate() are libcss's and the layout's now:
docs/d94-render.md section 9).

Also known and not in the corpus: scale/rotate transforms and animations, `position: sticky` sticks nowhere (laid out as
relative), web fonts, container queries, `:has()`, the cascade of custom properties set below the root.

## 7. Step 4: what the cracktro needs (read from its source, 2026-12-18)

The partner's page (`~/Projects/Cracktro` on the PC, the same files as bytebandit.xyz's: index.html, cracktro.js,
crt.js, modplayer.js, data.js; never copied into this repository):

- **Canvas:** one 320 x 256 `<canvas>`; `getContext('2d')`, `createImageData(320, 256)`, a `Uint32Array` over the
  ImageData's buffer written pixel by pixel each frame, `putImageData(image, 0, 0)`; `canvas.style.width/height` set
  to whole multiples (the window's size: 640 x 512 in a 1024 x 640 window). No paths, no text, no drawImage.
- **The CRT look** (`crt.js`) is WebGL2 (`getContext('webgl2')`, three shaders). Without WebGL2 the page itself
  falls back to "plain pixels" (`try { new CRT() } catch`), and says so on its start screen. Zenix has no WebGL and
  gets none (section 10).
- **Sound:** `new AudioContext()` on the first click or key (on `window`), `ctx.sampleRate`,
  `ctx.createScriptProcessor(2048, 0, 2)`, `onaudioprocess` filling `outputBuffer.getChannelData(0)` and `(1)`
  (Float32Array), `node.connect(ctx.destination)`, `ctx.resume()`. The replayer (modplayer.js) mixes four channels
  per sample in JavaScript at the context's rate.
- **Timing:** `requestAnimationFrame` with its timestamp, `performance.now()`; the refresh rate is measured from the
  timestamps' median and the scroller steps by whole pixels a frame.
- **Other:** `atob`, `Uint8Array.from`, `classList.toggle`, `URLSearchParams(location.hash)`, `devicePixelRatio`,
  `innerWidth/innerHeight`, `resize` and `keydown` on window, `requestFullscreen` (F key; not needed).

## 8. Canvas 2D

- **Taken from netsurf-switch** (commit 93d00ff, GPL-2.0 as NetSurf, its authors' copyright kept): its
  `html/canvas.c` (a software rasteriser: paths, fills, strokes, gradients, clip rectangles, `drawImage`,
  `get/putImageData`, a straight-alpha RGBA buffer per canvas) and `javascript/quickjs/qjs_canvas.c` (the
  CanvasRenderingContext2D class over it). runtime.js already holds its JavaScript side (ImageData, gradients,
  `getContext`, the canvas's width and height). Copied by `tools/netsurf-vendor.sh` like the rest of its back end and
  adapted to 3.11 by a Zenix patch.
- **NetSurf 3.11 already has the plumbing** (*read*): `<canvas>` is a replaced box sized by its width and height
  attributes (box_special.c `box_canvas`, css/hints.c) when scripting is on, and redraw.c plots a `struct bitmap` kept
  as the node's user data (`__ns_key_canvas_node_data`). So no box or layout change: canvas.c keeps its RGBA buffer
  and, when a drawing changed it, converts it into that bitmap (the front end's format, A R G B premultiplied) at most
  once a frame and asks for the box's area to be drawn again (the node's box, `__ns_key_box_node_data`).
- **Drawn by Zenith as a picture**: zplot.c's `p_bitmap` uploads the bitmap at its drawn size (`dpy_image_argb`) and
  draws it (`dpy_rimage`), as every picture. A changed canvas is uploaded again (the bitmap's `modified`). At 2x the
  cracktro's frame is 640 x 512 x 4 = 1.3 MB through the display server a frame: fine on the 060 and the PiStorm.
- **putImageData fast path:** the cracktro's frame is one full opaque putImageData; it is copied straight into the
  RGBA buffer (no compositing).
- **Text** (`fillText`) needs a font rasteriser into the buffer, which netsurf-switch has in its front end (not in
  3.11's tables): not drawn in step 4 (measureText works, through the layout's widths). The cracktro draws its text
  with its own bitmap font.
- **Memory caps:** a canvas at most 2048 x 2048 and 4 MB of pixels; all canvases of a page at most 8 MB together; a
  canvas that would pass that keeps 0 x 0 and the script's drawing does nothing (never a crash). The cracktro: 320 x
  256 x 4 = 320 KB RGBA, 320 KB bitmap, the page's ImageData 320 KB, the server's copy 1.3 MB.

## 9. Web Audio

- **A small subset in runtime.js**, what JavaScript players use: `AudioContext` (and `webkitAudioContext`) with
  `sampleRate`, `currentTime`, `state`, `resume()`, `suspend()`, `close()`, `destination`;
  `createScriptProcessor(size, inputs, outputs)` with `onaudioprocess` and an `outputBuffer` of `getChannelData(n)`;
  `createBuffer`, `createBufferSource` (`start`, `stop`, `loop`, `playbackRate`, `onended`), `createGain`
  (`gain.value`), `decodeAudioData` for WAV only; `connect`/`disconnect`. Nodes are mixed in JavaScript
  (sources and gains into the destination, script processors' output added). No filters, panners, analysers or
  worklets (an `AnalyserNode` gives silence rather than failing).
- **Native side** (qjs_native.c, Zenix's patch): `__ns.audioOpen()` opens the platform's stream and answers its rate;
  a timer every 20 ms asks the platform how many frames it can take without waiting; while enough, it calls the page's
  mixer (`__ns_audio_pull(n)`, under the script time limit) and writes the floats. The platform's part is three
  functions in the front end (`qjs_platform_audio_open/room/write/close`): **zaudio.c** on Zenix, the PC's host test
  its own (counting the samples and summing them).
- **zaudio.c on Zenix**: one sndd PCM stream (`snd_open(rate, SNDF_STEREO, 64, 100)`: 8-bit signed, channels 0
  left and 1 right, two halves of 100 ms in chip RAM). Like the player (D78), the sound's position is the E-clock
  time since the first write (`sys_hrtime`) at sndd's real rate; "room" is what fits up to two halves ahead, so
  `snd_write` never blocks the window. Floats are clipped to -1..1 and become bytes (x 127). The rate is 11,025 Hz
  since D103, section 16 (22,050 Hz before; the page sees the real rate sndd gives). A page that cannot get the channels (in use) gets a
  context whose sound goes nowhere, and the bar says so once.
- **What a 68020 can do:** nothing of this at full rate. modplay.c mixes in Paula's hardware; modplayer.js mixes
  4 x 22,050 samples a second in JavaScript, about 300,000 bytecodes a second for the mixer alone; QuickJS on a
  14 MHz 68020 runs perhaps 100,000-300,000 simple bytecodes a second (D82 section 15's times). The sound will stutter
  on a 68020 and is meant for the 060 and the PiStorm; the measure decides (section 12).

## 10. The CRT effect's cost

The CRT look is WebGL2: three fragment shaders over 1024 x 640 output pixels, each reading 5-9 texture samples (a
blur in two passes, curvature, scanlines, the mask and the bezel's reflection) — about 30 million texture reads a
frame. On a 060 at 50 MHz a software version would take seconds a frame; on the PiStorm's JIT perhaps 0.5 s. **Not
built:** no WebGL in Zenix, and the page shows its own plain-pixel look without it (which is how an Amiga showed it).

## 11. requestAnimationFrame

rAF runs its callbacks from one 20 ms timer (50 Hz, the PAL frame; a later frame if the last one's drawing is still
being uploaded), all callbacks of a frame with one timestamp, and not while the tab is not shown. The cracktro then
measures 50 Hz and steps its scroller 2 pixels a frame, as on a PAL Amiga. When a frame's script takes longer than
20 ms, the next frame simply comes later (the timer is set after the callbacks ran): a slow machine drops frames
instead of queueing them.

## 12. Tests

- **PC** (`tools/browser-host-test.sh`): `canvas.html` (fillRect, paths, a clip, putImageData and getImageData, a
  pixel read back at known places), drawn by the headless front end, its bitmap's pixels checked; `audio.html` (a
  ScriptProcessor making a 441 Hz square wave): the host's platform functions count the frames and check the values.
- **FS-UAE** (`tools/browser-test.sh`, 68020): the canvas page's screenshot (its colours at known places) and the
  audio page: `play -S` while it plays (sndd's state: one stream, channels 0 and 1 on, its period).
- **The cracktro** only locally (never in a test: the partner's code and music), screenshots in the session's
  scratch folder: does it draw, does it animate (two frames differ), does sound reach sndd.

## 13. The order of work

1. Part A (this note's sections 1-6): the corpus, the fixes, the tests. Built.
2. Canvas: netsurf-switch's files vendored, the 3.11 patch, the bitmap conversion and redraw, the tests.
3. Web Audio: runtime.js's nodes, the native pump, zaudio.c, the tests.
4. rAF pacing; the cracktro run locally; the measures written into section 14. All four built (section 14).

## 14. As built (step 4), 2026-12-18

Built as sections 8-11 say, with three more patches' worth of findings. *Verified* on the PC
(`tools/browser-host-test.sh`, ASan) and in FS-UAE (`tools/browser-test.sh`, an emulated 68020 in fast mode: no speed
is claimed from it).

- **Patch 0011** (`ports/netsurf/patches/0011-canvas-webaudio.patch`): netsurf-switch's canvas.c, canvas.h and
  qjs_canvas.c on 3.11 as section 8; the back end installs the canvas and the front end's natives; Web Audio in
  runtime.js; requestAnimationFrame as section 11; and two fixes found on the way: `document.title = ...` now sets the
  `<title>` element's text (libdom's own setter never reached the window: a page's script title stayed the old one),
  and a page whose `<meta charset>` comes after its first 512 bytes keeps its scripts on the document that is drawn
  (the parser starts again with a new document; until now the scripts worked on the first one, also on main).
- **Patch 0012: typed arrays little-endian on every CPU.** The first FS-UAE run gave canvas.html's putImageData pixel as
  255,128,0,128 for 128,0,128,255: QuickJS keeps a typed array's 16/32/64-bit elements in the CPU's byte order, and the
  web is written for little-endian machines (the cracktro writes `0xff000000 | b << 16 | g << 8 | r` through a
  Uint32Array over ImageData.data). With `QJS_LE_TYPED_ARRAYS` every place that reads or writes an element swaps it on
  the 68k (get/set paths, fill, indexOf/includes, sort); `QJS_TA_SWAP` forces the swap on the PC, where
  `typedarrays.html` must then still read every value right and see only its byte layout flipped (checked).
- **Front end:** `zenix/zwebaudio.c` (the page's natives, the 20 ms pump), `zenix/zaudio.c` (one sndd stream, the
  E-clock's count of what played, never a waiting write), `user/sndlib.c` linked into zenith-web-js;
  `tools/host/browser-host-audio.c` is the PC test's sound (it counts frames, both channels and the wave's crossings).
- **An event a script made** (`new Event`, `createEvent`) stayed in the back end's wrapper map for ever, with all it
  held: the audio page's runtime grew from 1.8 to 8 MB in a minute on the 68020 and the next page had no memory left.
  Such an event is mapped only while it is dispatched now (the PC test checks the audio page stays under 1.5 MB), and
  onaudioprocess gets a plain object and buffers made once.
- **With no sound to be had** (another program has the channels) the context runs on the wall clock and renders
  nothing; the page goes on silently.

**Sizes** (68k): section 5; of step 4's 66 KB canvas.c's rasteriser and qjs_canvas.c about 50 KB, Web Audio's
JavaScript and the natives the rest.

**Memory for the cracktro** (section 8's caps): the canvas's RGBA 320 KB and its bitmap 320 KB, the page's ImageData
320 KB, the display server's copy at 2x 1.3 MB.

**The false "needs more memory than JavaScript may hold" (D92, 2026-12-18):** on the 68k (FS-UAE's 68020 and the
PiStorm) the cracktro and lastguide filled the 8 MB cap within seconds. QuickJS's string iterator never stepped, so
`for (c of string)`, `[...string]`, `Array.from(string)` and `Uint8Array.from(string, fn)` ran until the cap. The
cracktro's `Uint8Array.from(atob(font), ...)` stopped holding an array of 160,064 one-character strings. The cause:
`js_string_iterator_next` passes its `uint32_t idx` to `string_getc` as an `int *`. On m68k-elf `uint32_t` is
`unsigned long`, so under strict aliasing GCC may assume that store never changes `idx`. After D90's changes to
quickjs.c it inlined the call and dropped `it->idx = idx`, as objdump shows. The fix: quickjs.c is built with
`-fno-strict-aliasing` (netsurf.mk `NS_QJS_FLAGS`; zenith-web-js 864 bytes smaller). The PC is not affected
(`uint32_t` is `unsigned int` there). typedarrays.html checks string iteration in a guarded loop. **Verified** in FS-UAE
with a test page: before the fix the iterator returned 'a' over and over until the cap. After the fix, objdump shows
the store again; the FS-UAE run of the fixed build was still pending at the commit.

## 15. A canvas animation's speed (D95, 2026-12-18, Zenix patch 0020)

The partner's PiStorm (release 2026121805) showed the cracktro as a black screen, with its music playing a fraction
of a second every 5 s or so. A timing build in FS-UAE's 68020 (fast mode: emulated milliseconds, the CIA's clock)
split a frame of the start screen as follows (before: main with D92; after: this section's changes):

| Part of a frame | before | after |
|---|---|---|
| The page's own JavaScript (its requestAnimationFrame callback) | about 6-7 s | 4.8-6.7 s |
| The canvas copied into the front end's bitmap (canvas.c) | 1.55 s | 0.29 s |
| The picture scaled to its CSS size (zplot.c, 320 x 256 to 500 x 400) | in 2.25 s with the next | 0.46 s |
| The display server's copy of it (dpy_image_argb) | | 1.80 s |

So the 68020 draws about one frame in 8 s: the page's JavaScript, soft-float and interpreted, is most of it, and
nothing in the browser makes a 68020 run this cracktro. Its sound (a ProTracker player in JavaScript at 22 kHz)
needs more time than the 68020 has, too. What was changed:
- **The clock** (the biggest fault, every machine): Zenix's `gettimeofday` had whole seconds (until D96), and NetSurf's
  monotonic clock (libnsutils' time.c) and QuickJS's `Date.now()` and `performance.now()` read it. A page's clock moved
  once a second. The cracktro works out the screen's rate from requestAnimationFrame's times: most steps were 0 ms,
  the rate came out infinite, and its picture's clock never moved. Now zweb.c's `zweb_clock_us` reads
  CLOCK_MONOTONIC, to the microsecond since D96 (SYS_ticks 3; D95 counted the E-clock in zweb.c itself);
  `nsu_getmonotonic_ms` is zweb.c's (linked before the library) and QuickJS takes `qjs_platform_mono_us` and
  `qjs_platform_wall_us` (patch 0020, `QJS_PLATFORM_CLOCK`).
- **canvas.c** writes the canvas into the bitmap in the front end's format (A R G B premultiplied) in one pass with no
  divide; an opaque pixel is one long turned by a byte (`ror.l #8`). NetSurf's generic conversion divided a pixel.
- **zplot.c's scaling** steps through the source columns once and copies a row that repeats the row above, no divide
  a pixel; and the server's copies may take the screen's size (it was 3 MB: a canvas shown at 2x on the PiStorm's 1.5x
  desktop is 1440 x 1152, 6.6 MB, and was then not drawn at all, which may be the black screen). With `-v`:
  "pictures: N uploads in M ms": a canvas animation's frames.
- **Sound:** runtime.js's graph hands one input on as it is and copies a ScriptProcessorNode's buffers with
  `set()`, no JavaScript loop a sample; zwebaudio.c fills the whole lead at a tick (for at most 400 ms); zaudio.c
  opens the stream again with halves twice as long after the page was late twice, up to 800 ms (1.6 s ahead), so a
  machine whose frames are slow keeps its sound without gaps at the cost of latency. With `-v`: "audio: the page
  was late: N ms of silence".
- **QuickJS's interpreter loop** (`JS_CallInternal`) is built at -O2 in the -Os build (`QJS_HOT_O2`, 12 KB).

Sizes (68k): zenith-web-js 2,122,080 bytes, 13,900 more than main's 2,108,180 (12 KB of it the -O2 interpreter loop);
zenith-web 1,153,532, 1,168 more (the clock, the scaling).

**Open:** a real FPU would help most. Every JavaScript number is a double done in software (`-msoft-float`), and the
PiStorm's Emu68 has an FPU. Using it needs the kernel to keep a process's FPU state (today only ZINE guests'), which
is a kernel decision.

**Open:** es-syntax.html on the emulated 68020: its inline script took 21 s to compile and a run was stopped at 42 s
by the time limit before any check started (each of its checks takes about 0.1 ms on the PC); not found yet, so the
FS-UAE sample uses dom-basics.html instead.


## 16. The cracktro on the PiStorm: a black canvas, and the sound first (D103, 2026-12-18, Zenix patch 0030)

Measured on the partner's PiStorm (Emu68, release 0.2.139, desktop 1600 x 1200 at 1.5x) with -v logs and screen
grabs. These are **PiStorm figures** (Emu68's JIT), not a real 68k's.

- **Why the canvas was black: a picture freed before the orders that draw it.** zplot.c draws a picture with
  `dpy_rimage`, an order that waits in libdisplay's queue until the next `dpy_flush`, while `dpy_image_free` and
  `dpy_image_argb` are calls the server answers at once. A canvas that changed frees its old picture
  (`b_modified` -> `up_free`) before the queue holding the last frame's `rimage` was sent; the server then finds that
  order's picture gone, skips it as stale (win.c `O_RIMAGE`, `dpy_image_draw`'s stale case) and only the page's
  black background fill reaches the screen. Smaller test pages happened to flush in between and showed. Fix:
  `up_free` sends the queue (`dpy_flush`) before it frees the picture. Everything before it was right (the page's
  pixels, the canvas's bitmap and the uploaded picture were checked: a dump of the upload showed the logo, the bars
  and the scroller).
- **Where a frame's time goes after the click** (the plain page, sound on): the page's own frame (its
  requestAnimationFrame callback) takes about 0.4 s of script; the start screen before the click 0.04 s. Scaling and
  sending a 960 x 768 picture about 45-50 ms. The ProTracker player in JavaScript renders about 11,000-16,000 frames
  a second of its own time (it varies with the music), so at 22,050 Hz it cannot keep up even alone. All of it is
  QuickJS with soft-float doubles; the FPU (section 15's "Open") is still the big win.
- **The sound first.** (1) Script sound plays at 11,025 Hz on Zenix (zaudio.c `RATE`, the page's
  `AudioContext.sampleRate`), half the work for the page's mixer. (2) Patch 0030: requestAnimationFrame waits while
  the sound's lead is under half full (`__ns.audioBehind`, zwebaudio.c, from zaudio.c's `zaudio_lead`), 100 ms at a
  time and at most 2 s, so pictures drop rather than sound. (3) zwebaudio.c's pump comes back at once while the lead
  is low and may then render for up to 1 s a tick (else 0.4 s). With -v: "audio: N ticks in M ms (the longest wait),
  F frames rendered in S ms of script" every 10 s.
- **PiStorm before and after** (about 40 s each after the music started; silence is what zaudio.c counts as "the page
  was late"):

| Build | rate | pictures a second | silence |
|---|---|---|---|
| release 0.2.139 (partner's log) | 22,030 Hz | 0.8-1.1, **black** | 82 % of the time |
| + the flush fix | 22,030 Hz | 1.6, drawn | 70 % |
| + the sound first | 22,030 Hz | 1.4 | 59 % |
| + 11,025 Hz | 11,015 Hz | 0.3-1.4 (frames wait for the sound) | about 30-40 % |

  The sound still breaks up on the PiStorm: at 11 kHz the mixer needs about 70-100 % of the machine and gets about
  60 %. What is left is QuickJS's speed (soft-float), not the browser's plumbing.
- **Tests:** `tools/browser-host-test.sh` runs `soundfirst.html` (a ScriptProcessorNode and a frame counter) as
  usual and with the host's sound behind (`AUDIOBEHIND=1`): its frames must wait. The headless host also learnt
  `BMPDUMP` (a drawn picture as PPM files, with its lit and clear pixels), `KNOCKOUT=1` (NetSurf's reordering on, as
  zplot.c) and `INVALIDATE=1` (the areas the core asks to be drawn again), and its scheduler runs only the jobs due
  when it starts (a page whose timer set itself again at 0 kept it there for ever). The black canvas cannot happen in
  the host (no display server); it was verified on the PiStorm with grabs (the cracktro drawing, VU meters moving).
- **Size** (68k): zenith-web-js's image 1,972,152 bytes, 1,168 more than before D103 (the pump's figures, the lead,
  the waiting frame); zenith-web a few bytes (the flush).
- **Not done (another helper's area):** the page lays its canvas out at 640 x 512 CSS pixels, drawn 960 x 768 into a
  942 x 600 page area, so its lower part is cut off and the page scrolls.
