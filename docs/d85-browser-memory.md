# D85: a leaner zenith-web (classic Amigas)

Branch `d85-webslim`, 2026-12-17. The partner's question: "how come IBrowse and AWeb run on classic Amigas and we
can't?" zenith-web (NetSurf 3.11, docs/d82-browser.md) held 16.9 MB from the kernel for aminet.net's front page
(11.1 MB in use); NetSurf on a 32-bit PC uses 9.9 MB for it. The goal: that page in about 4-5 MB, so it opens on an
8 MB machine, a smaller page proportionally less; and a shorter layout (398 s on an emulated 68020 in FS-UAE).

## 1. In plain words

IBrowse and AWeb keep little more than what they draw. NetSurf keeps three copies of a page: the HTML source, the
document tree a script could change (the DOM: every element, every attribute as a node with a text node under it,
every run of text twice), and the box tree it lays out and draws. Each is made of tens of thousands of small blocks,
and every block costs Zenix's allocator 8 more bytes and a rounding. Zenix keeps NetSurf's engine (CSS, tables,
flexbox, JavaScript in zenith-web-js) but stops paying for what a page shown without JavaScript never reads again,
makes the copies that stay smaller, and gives the small blocks a cheaper home.

## 2. Where the memory goes (measured)

`tools/browser-memprof.sh` builds the same NetSurf files for the PC as 32-bit code (pointers as on the Amiga) with an
allocator that records each block's call chain, loads a page, and after it is drawn adds up the live blocks by where
they were made, priced as Zenix's allocator prices them (8-byte header, 16-byte steps up to 256 bytes, 8 above).
Aminet's front page (a copy of 2026-12-17, 235 KB, 309 rows in its tables), before (*verified*, PC, 32-bit):

| What | Blocks | Bytes asked | On Zenix |
|---|---:|---:|---:|
| struct box (talloc, 320 bytes each with talloc's 48-byte header), 13,793 boxes | 13,793 | 4,413,760 | 4,524,104 |
| DOM attributes: the attribute node, a text node under it, its "#text" name, the value string | 36,465 | 1,502,358 | 2,042,040 |
| DOM element nodes | 7,244 | 614,874 | 758,624 |
| libcss's node data, bloom filters, selection state (per element) + their user-data entries | 24,319 | 510,700 | 875,480 |
| DOM strings: attribute names/values from the parser | 21,860 | 315,990 | 571,280 |
| DOM strings: text (two per text node: the parser's and the node's) | 23,068 | 262,640 | 563,568 |
| DOM text nodes | 5,767 | 438,292 | 507,496 |
| the HTML source in the low-level cache, its snapshots | ~2,400 | ~350,000 | ~380,000 |
| everything else (box text, links, URLs, caches) | | | ~1,200,000 |
| **Total** | **156,387** | **9,305,160** | **11,432,032** |

The allocator's own cost is 2.1 MB of that (11.43 - 9.31). On Zenix the heap then held 16.9 MB (its last chunks
grow by the heap's size so far; docs/d27-c-library.md).

## 3. Existing work first

Searched (2026-12-17): NetSurf's own mailing list and trees, its Atari, RISC OS and AmigaOS front ends, the forks
named in docs/d82-browser.md (netsurf-switch, VitaSurf, netsurf-symbian). None slims the DOM or the box tree; the
RISC OS front end only works around its dynamic areas, the AmigaOS one only sets cache sizes (the same knobs Zenix
already set, section 7 of d82). libdom's attribute-as-text-node is DOM Level 2's model; today's DOM standard has no
children under an attribute, which is what makes section 4's first change safe for JavaScript too.

## 4. The changes (each measured, kept only if it pays)

Core changes are patches of their own, `ports/netsurf/patches/slim-*.patch`, applied after the JavaScript patches
(000N-*.patch, branch d84-webjs) by tools/netsurf-vendor.sh, each with a head saying what, why and the measured gain;
written so that they touch other lines than d84's. Everything that throws away DOM data is done only when JavaScript
is off (zenith-web); zenith-web-js keeps the whole DOM (scripts read it).

1. **libdom, for both programs** (patch slim-libdom): a string is one block, its characters after its header (now
   two blocks); an attribute keeps its value as a string in the attribute node itself, not in a text node under it
   (WHATWG DOM: Attr has no children); every text node shares one "#text" name (now a new string each). Proposed
   gain ~1.5 MB on Aminet.
2. **After the page is built, without JavaScript** (front end, zweb.c): libcss's per-element selection data (node
   data, bloom filter) is freed: it only speeds up selecting styles for the next elements, and NetSurf 3.11 never
   selects again for a page without scripts (if it did, libcss makes the data again: a missing entry is "none yet").
   Proposed ~0.9 MB.
3. **Smaller boxes** (patch slim-box): struct box's fields at the sizes they need (type and flags in bytes, border
   style and colour packed, list/column counters in 16 bits) and talloc's header aligned to 8 bytes on the 68k
   instead of 16. Proposed ~0.6 MB. Not done: moving rarely used fields into a side table (it changes every file that
   touches a box, against d84's patches).
4. **A small-block pool for NetSurf** (front end, zmem.c, wrapping free too): blocks up to 128 bytes from 4 KB pages
   by size class, no header per block (the page knows the size); pages in 64 KB groups whose addresses are noted in
   a bit map, so free() knows its own blocks from the C library's and libzt's. Proposed ~1.2 MB and fewer calls into
   zmalloc. user/zmalloc.c stays as it is for every other program.
5. **Zenix's allocator when memory is short** (user/zmalloc.c, all programs): a refused chunk was halved until one
   fitted, so on a busy machine the 16 regions filled with ever-smaller chunks and a 64 KB request failed with 3.4 MB
   free (zenith-web on 24 MB, d84). Now a chunk taken while memory is short is as big as the biggest free piece
   (found with a few tries), so the regions are not used up by crumbs.
6. **If still over 5 MB, without JavaScript:** text nodes and the attributes of elements no later code reads (not
   form controls, lists, the head) are dropped after the page is built, inside libdom (no mutation events: d84's
   re-layout listens to them).

What the page needs after it is built, without JavaScript (read in NetSurf 3.11): redraw, links, titles, targets,
ids, images, find, selection and copy read the box tree; forms read their controls' DOM nodes and attributes; list
numbering reads `ol`/`li` and the node-to-box user data; the canvas reads its node's user data; mouse events are sent
to the box's element node. Those stay.

## 5. Layout time

Profiled in FS-UAE (an emulated 68020; emulator times are labelled so, never claimed for a real Amiga) by phase with
-v, and on the PC with perf on the 32-bit build for where the instructions go. Results in section 7.

## 6. Tests

tools/browser-host-test.sh (PC) and tools/browser-test.sh (FS-UAE, ZENIX_FAST=1) pass; new: a copy of Aminet's front
page (fetched with curl into the test's temp folder at run time, never committed; SKIP without network) loads on an
8 MB machine with no low-memory bar, and its screenshot looks as before.

## 7. As built (2026-12-17)

**First, two bugs the partner saw on the PiStorm** (own commits, released ahead):
- "Memory ran low" on aminet.net with 1.8 GB free, zenith-web holding 19.7 MB: the allocator had used all 16 of the
  kernel's regions (reproduced in FS-UAE with 256 MB: a 320-byte request failed with 243 MB free). Its chunks doubled
  from the 10th region on, about 16 MB in all, and the page's trace (recorded on the PC, replayed through
  user/zmalloc.c) needed 16 regions at its peak: one region held by a big block was one too many. Fixed in zmalloc:
  the last 3 regions take twice the heap; when memory is short, a chunk is as near the biggest free piece as 4 KB,
  not halved until one fits (which used the regions up in crumbs: 64 KB refused with 3.4 MB free on 24 MB).
- Reload after that bar gave an empty about:query/fetcherror page: NetSurf keeps the page shown until the new one is
  ready, so the reload needed the page twice and failed, and NetSurf's error page also came up empty. The bar's
  Reload now lets go of the page first (about:blank, caches emptied), then loads it; Reload on an error page loads
  the page that failed. -v says how many regions were left when a request failed.

**The slimming**, each step measured on the PC (32-bit build of the same files; the bytes priced as Zenix's
allocator prices them; aminet.net's front page, a copy of 2026-12-17, 235 KB, 309 rows, 13,793 boxes):

| Step | In use after the page is drawn | Blocks | Peak |
|---|---:|---:|---:|
| Before | 11.43 MB | 156,387 | 11.63 MB |
| slim-libdom: one-block strings, shared "#text", attribute values in the attribute | 10.06 MB | 109,916 | 10.26 MB |
| zslim.c after the page: libcss's node data | 9.41 MB | 91,643 | 10.25 MB |
| zslim.c after the page: attributes and text nothing reads | 7.57 MB | 59,004 | 10.31 MB |
| slim-box: boxes from an arena, smaller fields | 6.76 MB | 46,199 | 9.45 MB |
| slim-box's hook: the children of each built element slimmed as the boxes are made | 7.00 MB | 52,277 | 7.42 MB |
| zpool.c: small blocks from 4 KB slabs (the allocator's view, trace replayed: held at the peak) | 7.28 MB | 1,911 | 8.75 MB held |

(The hook's line ends a little above the line before it: the slimming during the build leaves holes the page's
later blocks partly fill; what matters is the peak, 2 MB lower. The pool's line is the allocator's own count: 1,911
blocks of it, the rest in slabs; a replay of the same page through user/zmalloc.c without the pool held 16.1 MB at
its peak, with it 8.75 MB.)

Every slimming keeps the drawing: tools/browser-host-test.sh draws each test page and a fetched copy of Aminet with
and without it, laid out again at another width after it, and compares every drawing order (ASan, UBSan).

**Layout time.** On the PC the whole page (parse, styles, boxes, layout, drawing) takes 0.3 s with the start-up;
gprof over 30 runs finds no part above 7% (unit conversions, the block layout, style selection and composition, DOM
attribute lookups, the tokeniser): the 68020's 398 s (FS-UAE, emulated) are that same work at ~1/1000 of the
speed, not one slow part. Less allocation (the pool, the arena, fewer DOM blocks) is the part of it this step
changes; see the 68k table below.

**On the 68k** (FS-UAE, a 68020 with 8 MB of fast RAM and 16 MB on Zorro III, warp mode, the same copy of Aminet;
`zenith-web -v`; times are the emulated machine's, not a real Amiga's; "before" is d84-webjs's measurement of the same
page, 2026-12-17):

| | Before | After |
|---|---:|---:|
| Aminet: in use after drawing | 11.1 MB | 6.2 MB (53,385 blocks) |
| Aminet: held from the kernel | 16.9 MB | 11.7 MB |
| Aminet: load to drawn (emulated 68020) | 398 s | 336 s |
| Aminet: Reload (the old page held meanwhile) | failed on the PiStorm | 321 s, 15.2 MB held |
| A small page (tools/tests/browser/index.html; PC, priced as Zenix) | 319 KB, 3,440 blocks | 290 KB (no pool) / 344 KB (pool) |
| Program (zenith-web.zx image) | 1,023,100 bytes | 1,027,528 bytes |

(Held is more than in use because the allocator's chunks grow by the heap's size and the pool's slabs keep holes
where the page's DOM was; it is what `ps` shows.)

**What is left** to reach 4-5 MB held: the box tree is now the biggest part (13,793 boxes, 3.7 MB): its rarely used
fields (object, iframe, gadget, column table, scroll bars, list marker, link target and title) in a side table would
take ~70 bytes a box, but every file that touches a box changes (against d84's patches). The DOM's element nodes
(0.76 MB) stay because the boxes point at them (forms, lists, events). The allocator holds ~1.8x what the page uses
at the end; a heap that could give a chunk's untouched tail back (a kernel call to shrink a region) would close
most of that gap.

**The 8 MB check** (tools/browser-aminet-test.sh, AMINET_MEM=8mb: 8 MB of fast RAM and 4 MB more for a 16-bit
pretend card and the desktop's screen copies, as a real A1200's display is in chip RAM) **does not pass yet**: at
zenith-web's start 4.3 MB are free besides the 1.5 MB it holds, and Aminet needs ~6.2 MB in use: memory runs out
while it is built, and NetSurf's error page ("Error occurred fetching page") and the bar say so. Pages a tenth its
size open there (the test pages of tools/browser-test.sh: 0.3-0.6 MB in use each). It passes since D87
(docs/d87-browser-memory.md): 3.7 MB in use.
