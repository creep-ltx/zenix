# D87: zenith-web on an 8 MB Amiga

Branch `d87-slim`, 2026-12-17. The goal: aminet.net's front page opens in zenith-web on an A1200 with 8 MB of fast
RAM. After D85 (docs/d85-browser-memory.md) the page had 6.2 MB in use and 11.7 MB held from the kernel on the 68k,
and on the 8 MB machine of tools/browser-aminet-test.sh (`AMINET_MEM=8mb`) memory ran out while it was built.

## 1. In plain words

Two things were in the way, and neither was what we expected first. Half of the page's boxes were pairs NetSurf makes
for every `<font>` and `<a>` (a start box and an end box) although such an element draws nothing of its own; those
pairs now go as soon as the element is built, when the drawing stays exactly the same. And the memory the slimming
let go of while the boxes were made stayed in small-block slabs pinned by a few blocks that live on, so the boxes could
not use it; the parser now tells the pool what it makes, so what dies early is kept apart from what stays. With the
border of a box kept apart too (almost no box has one) and the parser's copy of the page let go before the boxes are
made, the page's peak fell from 6.7 to about 4 MB in use.

## 2. Where it stood (measured)

On the 68k (FS-UAE, a 68020, warp mode; `zenith-web -v`), the commit before this branch:

| Machine | In use when drawn | Held | Result |
|---|---:|---:|---|
| 8 MB fast + 16 MB Zorro III (the default) | 6,190 KB | 11,672 KB | drawn in 357 s (emulated) |
| `8mb`: 8 MB fast + 4 MB Zorro III holding the pretend card | - | 5,330 KB at the failure | memory ran out: "a request of 65805 bytes failed ... 0 regions were left", 229 KB free |

**The budget on the 8 MB machine.** zenith-web starts with 4,316 KB free and holds 1,542 KB (its image, stack, the
reserve); opening its window takes 1.6 MB more from the display server (a window's copy at 4 bytes a pixel on the
pretend card, display/server/draw.c), so 2,711 KB are free when the page starts. At the failure it held 5,330 KB: the
page's heap could reach about 4.0-4.3 MB there, and failed for want of a kernel region with 229 KB still free.

**Where the memory went** (tools/browser-memprof.sh on the PC, section 4; the page drawn, in use 6.25 MB, peak 6.68 MB,
the same numbers as the 68k's): boxes 3.7 MB (13,792 of 268 bytes); the parser's copy of the page 256 KB (alive at
the peak: the parser went only after the boxes were made); DOM attributes, text and elements ~1.8 MB at the peak; the
source in the cache 317 KB. The page needed 7,424 KB of free memory in the model (section 4): 0.75 MB more than its peak
in use, almost all of it the pool's slabs part-used by blocks that live on (3.17 MB of slabs for 2.09 MB of blocks).

## 3. The steps, in the order tried (each measured, kept only if it paid)

The partner's list was: the allocator's slack (give a region's tail back), the boxes' side tables, the low-memory
reserve and the pool's slabs. Measuring first changed the order: the slack that decides the 8 MB machine is not the
regions' untouched tails (when memory is short a chunk is as big as the biggest free piece and its tail is the heap's
own room) but the pool's part-used slabs, and the box tree's size is mostly its INLINE/INLINE_END pairs.

Figures: the PC model's least free memory the page loads in ("fits"), and the PC's peak in use (32-bit build, priced
as Zenix's allocator prices blocks); the 68k's figures are in section 6.

| Step | Fits in | Peak in use | Kept |
|---|---:|---:|---|
| Before (D85) | 7,424 KB | 6,684 KB | |
| A. The parser let go before the boxes are made (without scripts) | 7,296 KB | 6,407 KB | yes |
| B. The pool's slabs given back at once when empty (per-slab free lists) | 7,296 KB | 6,407 KB | yes (see below) |
| C. Inlines that draw nothing lose their two boxes | 5,760 KB | 4,836 KB | yes |
| D. An element's own text and its box-less children dropped when it is done | 5,760 KB | 4,302 KB | yes |
| E. A freed block of the next two classes up before a new slab | 5,696 KB | 4,328 KB | yes |
| F. Zones: what the parser makes that dies early in slabs of its own | 5,056 KB | 4,338 KB | yes |
| G. Borders apart: a box without any shares one set | 4,864 KB | 4,015 KB | yes |
| H. An image's attributes let go like any element's | 4,608 KB | 3,651 KB | yes |
| I. The box arena's chunk the size of a freed slab | 4,352 KB | 3,618 KB | yes |

**A. slim-early** (patch `slim-early.patch`, html.c): NetSurf kept the HTML parser (and hubbub's buffer holding the
whole page, 256 KB for Aminet) until the box tree was made, for scripts' `document.write`. Without scripts it is let go
in `html_finish_conversion`, before `dom_to_box`.

**B. zpool.c's slabs** keep their own freed blocks (were one list a class, so an empty slab was found only by walking
every freed block at a trim) and a class's slabs with room are on a list; a slab whose last block is freed goes back
to the allocator at once unless it is its class's only slab with room. Alone it did not move the fit (the slabs were
part-used, not empty); it is what lets F's slabs go back during the build, and the pool now holds 131 KB after the
page is closed instead of 3.1 MB.

**C. slim-inline** (patch `slim-inline.patch`, box_construct.c; zenith-web without JavaScript only, set by zslim.c):
when an inline element's subtree is done and its box draws nothing of its own (position static, baseline, no
background, border, padding, margin or text decoration, no id, gadget, object, scroll bars or generated content), its
boxes all in the current inline container, the box and the INLINE_END box it would get go. Read in layout.c and
redraw.c: a non-replaced inline adds only its margins, borders and padding to a line (line heights count text and
replaced boxes only), and its background, borders and decoration span its boxes; the INLINE_END box also carries the
space after the element. So: the element's selection results go to a box that shares its style (text boxes use their
parent's style), or the pair stays; the space after it goes to its last box, which must be a text or an inline's end
(layout drops a space after a replaced box, which first changed Aminet's column widths), must not have a space yet and
must plot with the same font. Aminet: 13,792 boxes become 7,570.

**D.** (zslim.c) When an element is done: its own text (unless it is an inline: NetSurf asks it right after whether it
has children), the text just before it (the white space between a table's rows, whose parent, the table's body, is
done last), and its child elements left with no box (dissolved by C, or not shown) and no children, out of the tree
(libdom's new `dom_node_zslim_drop`: no mutation events, freed when the last reference goes). Not the elements code may
still hold (zslim.c's keep list; link, meta, base, title). The peak fell; the fit did not until F.

**E.** (zpool.c) Little: the freed blocks are mostly in classes the build no longer asks for.

**F. Zones** (libdom's hubbub binding: `dom_hubbub_alloc_hint`, patch slim-libdom; zslim.c; zpool.c's
`zpool_zone_set`): the parser says what it makes next (an element and its tag, a text, an element's attributes), and
zenith-web takes text, the attributes of inline elements and table cells, and the inline elements from zone 1, the
rest from zone 0. Before, one `<td>` element (it keeps its box) between its dropped `<font>`s pinned a slab of freed
blocks, and each table row's class attribute and the white space between rows (let go only when the table's body is
done) pinned two or three blocks a slab; now zone 1's slabs empty while the boxes are made and the boxes get that
memory.

**G. slim-boxside** (patch `slim-boxside.patch`, box.h, box_manipulate.c, layout_internal.h, layout.c, table.c; both
programs): struct box's four borders (48 bytes on a 32-bit build) are a pointer: to `box_border_none` (shared, never
written) for a box whose borders are all 0 wide, else to four of its own. They are written only through
`box_set_border` (layout_find_dimensions computes into a local set; table.c's cell borders likewise; an inline's end
takes its right border); the three callers that kept the pointer load it again. A box with all borders 0 wide draws
none, so the styles and colours it would have had are never read (redraw_border.c). 268 bytes become 224 a box.

**H.** (zslim.c) D85 kept an `<img>`'s attributes (no reason recorded). Read in NetSurf 3.11: they are read while
its styles are selected (css/hints.c: width, height, border, align, hspace, vspace) and while its box is made
(box_special.c: src, alt, usemap); afterwards the box's copies are used (object, title, usemap). So an image's
attributes go when its parent is done, like any element's, from zone 1.

**I.** (patch slim-boxside, box_manipulate.c) The arena's chunk held 14 boxes (3,140 bytes at 224 a box); the pool
hands 4 KB blocks back as its slabs empty, so each reused one left ~950 bytes unused. A chunk now holds as many as fit
in 4,088 bytes (18).

**J. Reload on a machine without room for the page twice** (zweb.c; patch slim-early's `hlcache_clean_unused`):
NetSurf keeps the page shown until the reloaded one is ready, so a reload needs the page twice; Aminet's first load
fitted on the 8 MB machine and the test's Ctrl+R then ran out. Ctrl+R, F5 and the Reload button now take D85's way
(the low-memory bar's Reload: about:blank first, then the page) when less memory is free than the open pages hold
(what the program holds now less what it held at its start). That way had two faults, found here: NetSurf destroys a
page no window shows only at its next cache clean, 20 s later, so the page was loaded again before its memory was
free and failed; and the second step's "done" could start it again (an endless round of about:blank, 600 loads in the
test). The page is now destroyed at once (`hlcache_clean_unused(CONTENT_HTML)`) and the step is cleared before the
load. Only the page: its decoded pictures stay for the page loaded again (a first try destroyed every unused content,
and every picture of the reloaded page failed, as decoding one runs /lib/img's program, which found no memory free).

## 4. How it was measured

`tools/browser-memprof.sh PAGE [KB | fit | sites]` (new; d85 named it but it was not in the tree): NetSurf's files as
zenith-web builds them, for a 32-bit PC, the page loaded by tools/host/browser-host.c with tools/host/memtrace.c in
place of the C library's allocator writing every call to a trace; tools/host/zweb-replay.c replays the trace through
zmem.c's reserve, zpool.c and user/zmalloc.c with the kernel's regions imitated (16 regions, 16-byte headers), and with
a memory limit, one range placed as kernel/mem.c places blocks. "fit" searches the least memory the page loads in
without a failed request (64 KB steps); "sites" adds up the bytes in use at the peak and when drawn by call chain.

## 5. Not done

- **A region's tail given back (step 1 of the list: a kernel call to shrink a region).** Measured in the model: it
  does not change what the page needs (when memory is short zmalloc takes a chunk as big as the biggest free piece,
  and its tail is the heap's own room until the page is built). Where it would pay is after a page is let go: on the
  8 MB machine zenith-web then holds 6.1 MB for 0.5 MB in use (each chunk keeps some block that lives on), so the
  picture decoder (/lib/img's program, a process of its own) finds 221 KB free and every picture of the reloaded page
  is left out (the bar says so, step K). Giving back each region's tail past its last block in use would return
  about 1.5 MB of the model's 4.2 MB at that moment (tools/host/zweb-replay.c `ZW_TAILS=1`). It needs a new system
  call (a frozen interface), kernel code and its review, and a heap that grows again into new regions (16 a process);
  proposed as the next step, not built here.
- **The box's other rare fields** (scroll bars, list marker, gadget, objects, frame, image map, background, id: 44
  bytes a box, ~300 KB on Aminet after C). About 650 uses across NetSurf, several of the names shared with other
  structs: not worth the risk once the page fitted.
- **The source in the low-level cache** (317 KB on Aminet): NetSurf keeps it while the page is shown (view source,
  save); left as it is.

## 6. As built (68k)

FS-UAE, a 68020, warp mode, `zenith-web -v` (emulated times, not a real Amiga's); a copy of aminet.net's front page
(235 KB, 311 rows, 14 pictures). "Held" is what `ps` shows, the program's image and stack included.

| | Before (D85) | After |
|---|---:|---:|
| 8 MB machine: first load | memory ran out, NetSurf's error page | drawn: 3,682 KB in use, 6,125 KB held, 221 KB free, 326 s |
| 8 MB machine: Reload (Ctrl+R) | - | drawn again (the page let go first): 3,525 KB in use; its pictures left out, the bar says so |
| PC model: least free memory the page loads in | 7,424 KB | 4,352 KB |
| PC model: peak in use | 6,684 KB | 3,618 KB |
| Boxes (Aminet) | 13,792 of 268 bytes | 7,570 of 224 bytes |
| zenith-web.zx | 1,146,096 bytes | 1,150,252 bytes (+4,156) |
| zenith-web-js.zx | 1,972,400 bytes | 1,975,192 bytes (+2,792: slim-boxside, slim-early's cleaner and the Reload are in both) |

**6.1 The default machine** (8 MB fast + 16 MB Zorro III, the test's default; the same copy of the page):

| | Before (D85) | After |
|---|---:|---:|
| Aminet: in use when drawn | 6,190 KB | 3,648 KB |
| Aminet: held when drawn | 11,672 KB | 7,368 KB |
| Aminet: load to drawn (emulated 68020) | 357 s | 330 s |
| Aminet: Reload (memory enough: the old page kept meanwhile) | 15,169 KB held | 11,676 KB held, 305 s |

**K. Pictures left out say so** (zimage.c, zweb.c): a picture /lib/img could not decode for want of memory was only
in the -v log; the bar now says "Too little memory to show N of this page's pictures" when the page is done.

## 7. Tests

tools/browser-host-test.sh (PC: ASan, UBSan): every test page and a fresh copy of Aminet drawn exactly the same with
and without the slimming, at two widths; a new page, tools/tests/browser/inline.html, has the inlines C must dissolve
and those it must keep (spaces before, after and inside, links around pictures, nested fonts, backgrounds, borders,
padding, margins, ids, titles, relative position, sub and sup, generated content, `white-space: pre`, table cells).
tools/browser-aminet-test.sh with `AMINET_MEM=8mb` and the default machine; tools/browser-test.sh; tools/zmalloc-test.sh.
