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

## 7. As built

(filled in as the work lands)
