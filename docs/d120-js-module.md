# D120: one browser, JavaScript as a part loaded on demand (design note)

Status: revision 1, 2026-12-21, branch `d120-js-module` (from main `46a5385c`). Approved by the partner on 2026-12-20
("module js: yes", docs/decisions.md). Facts marked *read* come from this branch's code; *measured* figures come from a
trial link of this branch's objects (m68k, -Os, `m68k-elf-size`), nothing run yet; *proposed* is the plan. Emulator
figures, when they come (section 11), will be labelled as such.

## 1. In plain words

- **Today** there are two browsers: `zenith-web` (1.31 MB on disk, no JavaScript) and `zenith-web-js` (2.27 MB:
  the same browser with QuickJS, plus an FPU build of it, `/usr/lib/fpu/zenith-web-js`). With "Always use JavaScript"
  on, zenith-web closes and starts the other one, and F6 ("Reload with JavaScript") closes every tab and opens them
  again in the other program. The partner dislikes having two browsers.
- **After D120** there is one browser, `zenith-web`. JavaScript is a **setting**: on or off for every site, with
  exceptions per site (as NoScript does). The JavaScript engine is a **part** of the browser, a file
  (`/lib/zenith-web/js`, about 1 MB) that the browser reads into memory **only when a page that may run scripts is
  opened**, and then keeps. With JavaScript off, the browser is today's zenith-web: none of QuickJS's code or memory is
  loaded, and the program is a few KB bigger at most.
- Switching JavaScript on happens **inside the window**: F6 turns scripts on or off for the site shown and reloads the
  page; the tabs stay where they are and nothing closes. The first time a page needs scripts, the part is loaded
  (a second or two on a 68020, about what starting zenith-web-js took).
- On an Amiga where the kernel keeps an FPU for programs (D105), the browser loads the FPU build of the part
  (`/usr/lib/fpu/zenith-web/js`) instead. The browser itself stays an ordinary soft-float program.
- `zenith-web-js` stays for a while as a tiny program that starts `zenith-web -j` (JavaScript on for every site for
  this run), so scripts, launchers and habits that name it keep working.
- Memory with JavaScript on is **lower than today's zenith-web-js** (about 200 KB less: section 7), because the
  program's stack stays 128 KB and SVG stays a part of its own.

## 2. What differs between the two builds today (*read*)

netsurf.mk builds one core and one set of libraries, and links them twice. What is only in one of the two:

| What | zenith-web | zenith-web-js |
|---|---|---|
| NetSurf's `js.h` (13 functions: `js_initialise` .. `js_event_cleanup`) | upstream's stand-in `javascript/none/none.c` (does nothing, turns the option off) | netsurf-switch's QuickJS back end (`quickjs.c`, `qjs_dom.c` with runtime.js, `qjs_native.c`, `qjs_module.c`, `qjs_canvas.c`), NetSurf's script content handler (`javascript/content.c`, registered by the back end's `js_initialise`), the canvas (`html/canvas.c`) |
| QuickJS-ng | - | `quickjs.c`, `libregexp.c`, `libunicode.c`, `dtoa.c` (own flags: `-fno-strict-aliasing`, `QJS_LE_TYPED_ARRAYS`, ...) |
| the front end's JavaScript files | - | `zjs.c` (runtimes counted and capped, time limit, bytecode cache), `zpopup.c` (window.open, print), `zwebaudio.c` + `zaudio.c` + `sndlib.c` (Web Audio to sndd) |
| `zweb.c` | built plain | built again with `ZWEB_JS` (27 `#ifdef`s: section 2.1) |
| `css.c` | the core's | its own copy with `ZWEB_JS`: running CSS animations (`zak_*`, patch 0032, 8.3 KB of code) |
| `layout_flex.c` | the core's | a second copy, **identical** today (`cmp`: same object; patch 0010's flex gap went into both browsers with 0017) |
| page slimming `zslim.c` (D85, D87) | yes: a page without scripts drops what NetSurf no longer reads | no: scripts read the DOM |
| SVG | the part `/lib/zenith-web/svg` (ZPT1, D113) | linked in (`libnssvg.a`) |
| the stack (`STACK_*`) | 128 KB | 320 KB (QuickJS's 160 KB limit and a layout on top) |
| `nsoption enable_javascript` | false | true |

The core files that `select.c` and the CSS rewrite once took only with `ZWEB_JS` (d90-modern-web.md) are common now:
patches 0017 and 0034 moved them into both browsers; only `css.c`'s animations remain.

### 2.1 zweb.c's `ZWEB_JS` blocks (*read*)

The program's name and `OTHER`; the page's heap (`bw->jsheap`) read for `zjs_stop` and `zjs_page_new`; canvas and GC
times in the -v figures; `jscap_kb` (D109's script memory); the hand-over's memory check; `js_set`/`js_switch_ask`
(the hand-over asked); `zweb_js_running` (Esc in a long script), `js_again`, `js_events` (the bar after a stopped
script, a title a script set); the JavaScript menu (Stop scripts / Reload without, or Reload with); the option
`enable_javascript`; `zjs_cap`, `zjs_limit`, `zqjs_source_max` set from the settings; the memory line; `zslim_install`
and `zslim_page` (off with scripts); the start-up hand-over (to zenith-web-js, or the soft build to the FPU build); the
label "JavaScript" in the tab bar; QuickJS's clocks `qjs_platform_mono_us`/`qjs_platform_wall_us`.

### 2.2 Per page, NetSurf decides once (*read*)

`html.c` line 551: `c->enable_scripting = nsoption_bool(enable_javascript)` when an HTML content is made; everything
after (the parser's script elements, `dom_event.c`, `box_construct.c`, `box_special.c`) follows that flag. The window's
heap is made by `js_newheap` when a window is made (browser_window.c 3214), a page's thread by `js_newthread` at
`CONTENT_MSG_GETTHREAD`. So "scripts per site" is one hook at line 551, and "load the part when a page needs it" is the
same hook: it runs before any script of that page is parsed.

## 3. The shape: a ZPT1 part, the program's core common

**Mechanism: the ZPT1 part** (tools/mkpart.py, zpart.c; d94-render.md 21), as SVG and the symbols font already are.
libzt's ZEXL/ZLB1 shared library (D72) was weighed and not taken: it is for code several programs share, needs an
export ABI that is frozen once published (`__zl_abi_N`), and a library's imports from the program are limited to the
allocator; the JS part uses 176 of the program's names (malloc, libdom, libcss, NetSurf's core, the front end).

**The part** (`/lib/zenith-web/js`) holds: QuickJS-ng; the back end and the script content handler; `html/canvas.c`;
`zjs.c`, `zpopup.c`, the Web Audio files; the CSS animations (moved out of `css.c` into `zenix/zanim.c`, section
5.4); **libm** and **libgcc** (pure functions: a part's own copy is safe, and the FPU part needs FPU ones). Everything
else it names (the allocator, stdio, libdom, libcss, NetSurf's core, the front end's functions) is the program's,
through the import table.

**The program** (`/bin/zenith-web`) is today's zenith-web plus:

- `zenix/zjsmod.c` in place of `none.c`: the `js.h` functions as stand-ins that pass each call to the part once it is
  loaded (and do what none.c does until then), the per-site rule, the part's loading;
- `zjsimp.c`, the import table generated from the part's list of names (about 700 bytes);
- the parts of zweb.c that today only zenith-web-js has (the bar after a stopped script, Esc in a long script, the
  menu), now one build, with no hand-over to JavaScript any more;
- the few functions of the libraries that only the part calls (libdom's event accessors, the fragment parser,
  `html_rebuild_*`, `mktime`, `difftime`): the table keeps them from `--gc-sections`.

`zweb.c` is built once. `ZWEB_JS` and `NS_JSCORE_SRCS` go away from netsurf.mk; `zenith-web-js.uelf` is no longer
linked. The PC's host tests (tools/browser-host-test.sh) keep their two headless builds, which are not ZPT1 programs:
they compile the same front-end files once without and once with the JavaScript sources (section 10).

### 3.1 The part file and its loader

- The format stays ZPT1 (not frozen: shipped with matching program builds, refused by the names' hash otherwise,
  frozen-interfaces.md). **The JS and SVG parts share one import list?** No: each part has its own list and table
  (`zsvgimp`, `zttfimp`, `zjsimp`); the soft and the FPU JS parts share **one** list, the union of both parts' names,
  so one table in the program fits both files.
- **zpart.c learns to stream** (*proposed*): today it reads the whole file into one block and copies the image into a
  second (twice the part's size for a moment: 2 MB for the JS part). It will read the 32-byte header, allocate the
  image's memory, read the image straight into it, then the relocations in 4 KB pieces. The part's memory is one
  block (about 880 KB), never given back (code that ran may keep pointers into it: as today).
- `zpart_load` takes the largest file it accepts as an argument (the SVG and TrueType parts keep 512 KB; the JS part
  3 MB).
- The memory check before the load: the part's memory (header) plus `zjs_start_kb` (1,536 KB, what a page's scripts
  need to start) must be free, or the bar says "JavaScript needs about N KB of memory; M KB are free" and the page is
  shown without scripts. A part missing or refused (another build) is said once in the bar ("JavaScript needs the
  package zenith-web-js", "... was made for another version of zenith-web: zpkg install zenith-web-js"), and pages go
  on without scripts.

### 3.2 The part's interface

The part's entry returns one table (`struct zjs_part`, `zenix/zjsmod.h`), checked by a version word and its size:

| Program -> part (the table) | What |
|---|---|
| `ver`, `size` | `ZJSP_VER` 1, `sizeof (struct zjs_part)`: a part from another build is refused before the names' hash is even reached |
| `fpu` | 1 in the FPU build (said with -v and in the options window) |
| `initialise`, `finalise` | `js_initialise` (registers the script content handler), `js_finalise` |
| `newheap`, `destroyheap`, `newthread`, `closethread`, `destroythread` | the `js.h` heap and thread calls |
| `exec`, `exec_module`, `set_importmap`, `fire_event`, `handle_new_element`, `event_cleanup` | the `js.h` page calls |
| `stop`, `page_new`, `event`, `bytes`, `peak` | zjs.c: Esc/Stop, a tab's new page, the last stop's reason for the bar, the -v figures |
| `anim_record`, `anim_hook`, `anim_forget` | the CSS animations (css.c's and the box redraw's hooks, section 5.4) |

| Part -> program (imports by name, the table `zjsimp`) | What |
|---|---|
| the C library's stateful functions | malloc and its kind (the wrapped allocator, zmem.c: one heap and its low-memory path), stdio, files, time, `errno`, `getenv`, `strtol`... |
| libdom, libcss, libwapcaplet, NetSurf's core | the DOM, the computed styles, content and fetch calls, `browser_window_*`, `nsurl_*`, `corestring_*`, `nsoptions` |
| the front end | `zweb_log`, `zweb_info`, `zweb_status`, `zweb_schedule`, `zweb_free_kb`, `zweb_js_running`, `zweb_offer_tab`, `zweb_open`, `zweb_clock_us`, `zweb_set`, `zcssvar_get` |
| the limits the settings set (now defined in zjsmod.c, so they are set before the part loads) | `zjs_cap`, `zjs_limit`, `zjs_stack`, `zjs_start_kb`, `zqjs_source_max`; the -v counters `zweb_canvas_us`, `zqjs_gc_us`, `zqjs_gc_n` |

The window's heap: NetSurf makes it with every window, before any part is loaded. The stand-in's `js_newheap` returns a
small record of its own (`struct zjsh`: the timeout and the part's heap, 0 until the first page with scripts), and
`js_newthread` makes the real heap at the first page that runs scripts. `zjs_stop`/`zjs_page_new` in zweb.c go through
the stand-in, which hands the part its real heap.

### 3.3 Floating point across the line (the FPU part)

On m68k with `-m68881` a function **returns** a float or double in FP0, without it in D0/D1; arguments travel on the
stack in both (d105-fpu.md 8.3). The program is soft-float, the FPU part is not, so:

- No function the FPU part imports may return a float or a double. The part's list today has two: `strtod` (taken into
  the part with libm, from the FPU C library) and `browser_window_get_scale` (float): the part gets a shim of its own
  (`zjsabi.c`, in both builds) that calls the program's `zweb_bw_scale_bits` (the float's bits as an integer) instead.
- **A build check** (`tools/mkpart.py --no-float-returns AUX...`): the part's sources are compiled with `-aux-info`
  (gcc's prototypes of every function each file sees, as D105's libzt check 8.4 d), and every imported name whose
  prototype returns `float`, `double` or `long double` fails the build.
- The other way (the program calling the part): the table's functions and the callbacks the part hands to NetSurf
  (content handler, scheduler, DOM event listeners) take and return no float (*read*); the check reads the table's
  prototypes in zjsmod.h the same way.
- The loader, for the FPU part only, calls `fpu(FPU_ON)` (system call 104, op 1) before the part's entry; the entry
  sets FPCR to 0x80 itself (as crt0-zl's FPU start does). If `FPU_ON` fails (no FPU, FPSP not loaded), the soft part
  is loaded instead and -v says why. The choice before reading a byte is today's `js_fpu()`: `fpu(FPU_INFO)` usable,
  `ZENIX_NOFPU` not set, and the FPU file there.
- tools/check-fpu.py `--fpu` runs on the FPU part's ELF, tools/check-68020-60.sh on both.

## 4. JavaScript on and off: the setting and the per-site rule

- **`javascript yes|no`** in `~/.config/zenith-web/settings` keeps its meaning for every site without its own rule
  (default no, as today).
- **The site rules**: `~/.config/zenith-web/script-sites`, lines `HOST yes` or `HOST no` (# comments; a line for
  `example.com` covers `www.example.com`, as D119's `render-sites` does; the most specific line wins). Written by the
  browser; shown and edited in the options window's Scripts tab (a list with Remove, as the Logins tab).
- **`-j`** on the command line: scripts on for every site for this run (what `zenith-web-js` means today); **`-J`**:
  off for every site for this run.
- The decision is made when a page's HTML content is made (2.2), from the page's own address. A frame or a pop-up
  follows its own address's rule.
- **In the window** (the JavaScript menu, keys unchanged): **F6** "Scripts on this site" (a tick): the site's line is
  written (the opposite of the default, or removed when it equals the default) and the page reloads; **Shift+F6**
  "Always use JavaScript" (a tick): the setting; "Stop scripts" (Esc while one runs, as today). The bar after a script
  was stopped offers "Run them again" and "Reload without JavaScript" as today; the second now writes the site's rule.
- The options program's Scripts tab: "Use JavaScript on every site" (the setting), the site list, the limits as today.
  "Not installed" (no part): the tick is disabled with the line "Needs the package zenith-web-js".
- **The hand-over to JavaScript goes**: `ask_handover`, `js_switch_ask`, the start-up spawn of zenith-web-js and the
  soft-to-FPU spawn. D119's hand-over to `/bin/zenith-web-remote` (handover 3) stays as it is.

## 5. What changes in the core and the front end

### 5.1 Patch 0041 (ports/netsurf/patches/0041-js-module.patch; 0039 is D117's, 0040 D118's)

- `html.c`: `c->enable_scripting` from a front-end hook `html_scripting_hook(nsurl *)` when set, else the option.
- `css.c`: the animation code (`zak_*`) moves to `zenix/zanim.c` (in the part); `css.c` calls three hook pointers
  (`nscss_anim_record`, set with `box_anim_hook`/`box_anim_forget` when the part loads). A sheet parsed before the part
  was loaded has no running animations (its end states still apply, patch 0031): the page is reloaded whenever scripts
  are switched on, so this shows only on a page whose scripts the user never turns on, as today in zenith-web.
- `box_construct.c`: `box_construct_dissolve_inlines` (D87) applies only to a page without scripts.
- `qjs_native.c`'s `nat_flush_layout` (a script reading a box's place lays the page out at once): skipped, with one -v
  line, when less than 48 KB of stack is left below it (section 6).

### 5.2 Page slimming per page

`zslim_install` stays; its hooks (`slim_after`, `zslim_page`) return at once for a content with `enable_scripting`.
The parser's allocation hints (zone 1 for what slimming lets go early) cannot see the content; they stay on for every
page: with scripts, a zone-1 block simply lives longer (a little more memory in partly used slabs, no harm). Measured
in step 4.

### 5.3 zweb.c

One build: the program name is `zenith-web` always; `OTHER`, the JavaScript hand-over and the FPU spawn go; the
`ZWEB_JS` blocks become ordinary code that asks the stand-in whether the part is loaded (`zjs_loaded()`); the tab bar's
"JavaScript" label shows only on a tab whose page runs scripts.

### 5.4 The CSS animations in the part

zanim.c is css.c's `ZWEB_JS` block moved as it is (patch 0032's `zak_record`, `zak_hook`, `zak_forget` and their
state), compiled into the part. The program's css.c keeps patch 0031's end states and calls the record hook when it
is set.

## 6. The stack: 128 KB, not 320

The stack is part of a program's one block of memory and its size is fixed in the program's header; the kernel kills a
program whose stack pointer leaves it (proc.c's guard), so the part cannot bring a stack of its own. Keeping
zenith-web-js's 320 KB would cost every user 192 KB with JavaScript off. So the stack stays **128 KB** and:

- QuickJS's limit (`zjs_stack`, `JS_SetMaxStackSize` below where a runtime is made) goes from 160 KB to **72 KB**.
  Measured before (d82-browser.md 17, FS-UAE 68020): the deepest real use was lastguide's React load, click and login
  at 53 KB of the whole stack, droppoint.se 15 KB; a script deeper than the limit gets QuickJS's "Maximum call stack
  size exceeded", as now with 160.
- A script that reads a box's place makes NetSurf lay the page out at once, inside the script: 7-17 KB on ordinary
  pages, 60 KB on the deep test page. The layout is skipped (the script reads the last layout's places) when less than
  48 KB is left (5.1), so a deep script on a deep page cannot run the stack into the guard. (Since 2026-12-25 the page's
  own nesting decides, 16 KB + 640 bytes a nested box: docs/d82-browser.md section 21; 48 KB was less than a deep page
  takes, audit desktop2-11.)
- The -v stack report (zmem.c) keeps measuring the deepest use; step 4's tests record it for the script pages.

## 7. Sizes and memory (*measured* from a trial link; final figures in section 11)

| | today | D120 |
|---|---|---|
| `/bin/zenith-web` image (code + data) / with BSS | 1,179,834 / 1,471,442 B (file 1,309,088) | +4.7 KB with the import table and the libraries' extra functions (1,153,158 + 30,316 / 1,476,106); zweb.c's JavaScript parts add an estimated 2-4 KB |
| `/bin/zenith-web-js` | 2,075,542 / 2,371,678 B (file 2,272,048) | a stub of about 2 KB |
| `/usr/lib/fpu/zenith-web-js` | about 2.07 MB | gone (the FPU part instead) |
| `/lib/zenith-web/js` | - | image 881,368 B (code 694,048, data 187,320), BSS 1,932; the file about 1.05 MB with its relocations |
| `/usr/lib/fpu/zenith-web/js` | - | about the same, less the soft-float helpers |
| stack | 128 KB / 320 KB | 128 KB |
| **memory, JavaScript off** | 1,471 + 128 = **1,599 KB** | about **1,605 KB** |
| **memory, JavaScript on** (program + stack, before pages) | 2,372 + 320 = **2,692 KB** | 1,605 + 883 = **about 2,488 KB** (SVG's 38 KB more once a page has an SVG picture) |
| on disk, all three installed | 1.31 + 2.27 + 2.27 = 5.85 MB | 1.32 + 1.05 + 1.0 = about 3.4 MB |

The part's 176 imported names; the import table 704 bytes. The pages' own memory (QuickJS's runtimes, the DOM) is the
same as in today's zenith-web-js.

## 8. The old name zenith-web-js

`/bin/zenith-web-js` becomes a stub (`zenix/zwebjs.c`, a plain libz program, about 2 KB) that spawns
`/bin/zenith-web -j ARGS...` and ends with D18's hand-over exit (`sys_exit_handing`), so a shell sees the job end when
the browser does. Its manual page says it is kept for a while for old scripts and will go in a later release. (A link
would need no program, but Zenix's packages carry files, not links, and the browser would have to read its own
name.)

## 9. Packages

| Package | Today | D120 |
|---|---|---|
| `zenith-web` | /bin/zenith-web, zenith-web-options, the SVG and TrueType parts, resources | the same; zenith-web now the only browser |
| `zenith-web-js` (depends on zenith-web) | /bin/zenith-web-js | **/lib/zenith-web/js** (the part) and the stub /bin/zenith-web-js; QuickJS's licence |
| `zenith-web-js-fpu` (depends on zenith-web-js) | /usr/lib/fpu/zenith-web-js | **/usr/lib/fpu/zenith-web/js** |

A part made for another build of zenith-web is refused (the names' hash and `ZJSP_VER`): after `zpkg -S zenith-web`
alone, JavaScript says "zpkg install zenith-web-js" until the part is updated too (zpkg's dependencies are minimum
versions only; the release builds the three packages together, as today).

## 10. Tests (*proposed*)

- **tools/browser-host-test.sh** (PC, ASan): its two headless builds stay; the JS build now takes `zanim.c` instead of
  the `ZWEB_JS` css.c copy, `zjsmod.c`'s limits, and the per-site hook; a check that a site rule `HOST no` gives a page
  with `enable_scripting` false while the global setting is yes, and the reverse.
- **tools/host/zset-test**: the `script-sites` file: parse, most specific wins, set/remove, refused lines.
- **tools/host/zpart-test** (new, PC): the streaming loader against mkpart's files: good, wrong hash, damaged header
  and relocations, a file over the limit, truncated relocations; the memory it allocates (one block of the part's size).
- **tools/browser-test.sh** (both `ZWEB_ONLY=js` and the full run, and `sites`, `low`, `scale`), **webopt-test**,
  **weblogin-test**, **browser-jsstart-test**, **browser-anim-test** (D118), **render-test** (D119, once on main) and the
  render set: on `zenith-web` (with `-j` where they ran zenith-web-js), unchanged checks otherwise.
- **New: tools/webjsmod-test.sh** (FS-UAE 68020): (a) zenith-web with JavaScript off opens a page with scripts: the
  scripts do not run, the -v log has no "part /lib/zenith-web/js loaded", and the process's memory (`sys_meminfo`'s
  figure in the -v memory line, and `/proc`'s open files if the part file were held) stays at the no-JS figure;
  (b) F6 on that page: the part is loaded once ("part ... loaded"), the page reloads and its scripts run (the page
  writes PASS into its title); (c) a second page with scripts loads nothing more; (d) Shift+F6 off and a new page: no
  scripts, the part stays; (e) the FPU part is chosen on an FPU machine and the soft part with `ZENIX_NOFPU=1`.
- tools/ksize-budget (the kernel does not change), tools/check-fpu.py on the FPU part, `usize-test`.

## 11. Measuring (FS-UAE 68020, emulator figures, labelled)

Start time to the welcome page and the -v memory lines with JavaScript off, with it on (the part loaded at the first
page), compared with today's zenith-web and zenith-web-js on the same machine; the time the part's load takes; the
deepest stack use on the script test pages.

## 12. Claimed and frozen (docs/claims.md, docs/frozen-interfaces.md, in the commit that uses them)

The part paths `/lib/zenith-web/js` and `/usr/lib/fpu/zenith-web/js`, `struct zjs_part` with `ZJSP_VER` 1
(package-internal, as ZPT1), Zenix patch 0041, the file `~/.config/zenith-web/script-sites` and its line format, the
options `-j` and `-J`, the stub `zenith-web-js -> zenith-web -j`. Nothing new in the kernel.

## 13. The order of work (my own hours)

| Step | What | Hours |
|---|---|---|
| 1 | zpart.c streaming + its PC test; mkpart's float-return check | 2 |
| 2 | the part: zanim.c, zjsabi.c, the entry, netsurf.mk's part rules (soft and FPU), patch 0041 | 4 |
| 3 | zjsmod.c (stand-ins, the heap record, loading, the FPU choice), zweb.c one build, zslim per page | 4 |
| 4 | the settings: script-sites, -j/-J, the menu and bar, the options window's Scripts tab (after D119 is on main) | 3 |
| 5 | the stub, packages, manual pages, the tests moved to zenith-web, webjsmod-test | 4 |
| 6 | FS-UAE runs, figures, the knowledge base | 3 |

About 20 hours.

## 14. As built (2026-12-21)

All steps are built (commits from `0ea62798` on). Step 4 after D119 reached main: `script-sites` is read and written by
zset.c next to D119's `render-sites` (the same host and covering rules, `zset_host`); F6 writes the site's own line
(or takes it away when the setting and the names above it already give that), the menu ticks "Scripts on this site"
from the rule, and the options window's Scripts tab says how many sites have a rule ("Forget them" removes the file).
A list with Remove, as the Logins tab, does not fit: the kit's table is six rows at least and the tab has six rows at
640 x 256, so pop-ups and script source share a row and the count takes the freed one.

- **Files:** `zenix/zjsmod.c` and `zjsmod.h` (the stand-ins and the table), `zjspart.c` (the entry), `zjsabi.c` (the
  float shim), `zanim.c` and `zanim.h` (css.c's animations), `zwebjs.c` (the stub), `zwebkeys.h` (zenith-web's
  actions and keys, also read by zenith-web-options through `zoptkeys.c`), patch `0041-js-module.patch`, and
  `slim-zscripts.patch`, which sorts after the slim patches whose code it changes (the box_construct.c hunk could
  not live in 0041). `tools/zweb-files.sh` puts the browser on a test image; `tools/browser-jsmod-measure.sh`
  measures it.
- **The FPU part's names** came out identical to the soft part's (179): libgcc and libm are inside each part.
- **Float imports** found by the check: `difftime` (QuickJS's Date), moved into the part with libm and strtod.
- **zlogin.c** fired the input and change events of a filled login only in the PC's test build (`ZWEB_JS` there,
  never on the Amiga, where zlogin.o was built once without it); they now fire in every build.
- **The options window**'s Scripts tab says which build runs and the keys the browser's keys file binds to
  `javascript_reload` and `javascript` (F6, S-F6 by default), on the same line, so the tab keeps its rows at 640 x 256.

**Sizes (m68k, -Os):**

| | before (main `46a5385c`) | D120 |
|---|---|---|
| /bin/zenith-web file / image / with BSS | 1,309,088 / 1,179,834 / 1,471,442 | 1,318,012 / 1,187,016 / 1,479,796 (+8.9 KB file, +7.2 KB image, +8.4 KB in memory) |
| the same after main's D119 was merged (main `2026122102`: 1,312,780 / 1,182,950 / 1,474,686) | | 1,324,068 / 1,192,196 / 1,485,108 (+11.0 KB file, +9.0 KB image, +10.2 KB in memory: with step 4's site rules) |
| /bin/zenith-web-js | 2,272,048 (image 2,075,544, mem 2,371,680) | 6,208 (the stub) |
| /lib/zenith-web/js | - | 962,708 (image 894,420, mem 897,932; 15,056 own relocations, 1,004 to the program) |
| /usr/lib/fpu/zenith-web/js | about 2.27 MB (the whole FPU program) | 940,288 (mem 878,928) |

Memory with JavaScript on, before pages: 1,445 + 877 + 128 (stack) = about 2,450 KB, against 2,316 + 320 = 2,636 KB
for zenith-web-js (the figures of the FS-UAE runs are in section 15).

## 15. Measured in FS-UAE (an emulated 68020, 8 MB fast + 16 MB Zorro III; emulator figures, no hardware claim)

`tools/browser-jsmod-measure.sh` (2026-12-21, against main `2026122102`'s two programs): each run starts a browser with
js.html from the disk and waits until the page is drawn (its scripts' timer block with JavaScript), then quits.

| run | drawn after (ms) | held at start (KB) | fast RAM free at done (KB) | in use (KB) | JS heap (KB) | part load (ms) |
|---|---|---|---|---|---|---|
| before: zenith-web, scripts off | 44,610 (the first start of the boot: the fonts' first drawing) | 1,726 | 13,444 | 326 | | |
| D120: zenith-web, scripts off | 17,740 | 1,737 | 13,433 | 327 | | |
| before: zenith-web-js, bytecode not cached | 92,450 | 2,798 | 10,917 | 1,440 | 964 | |
| before: zenith-web-js, cached | 36,050 | 2,798 | 10,917 | 1,199 | 722 | |
| D120: zenith-web -j, cached | 36,970 | 1,737 | 11,680 | 2,074 | 721 | 1,619 |

- **JavaScript off:** 11 KB less free memory than before (the program's growth), nothing of QuickJS loaded (browser-test
  checks it: no part read, no JavaScript figure in the memory lines).
- **JavaScript on:** 763 KB more free memory than with zenith-web-js on the same page (the 128 KB stack instead of 320,
  SVG as its part, no second copy of NetSurf's core), and 0.9 s slower to the drawn page (the part's 1.6 s read and
  placing, against a smaller program to start). The script engine's own heap is the same (721 / 722 KB).
- The run "zenith-web -j with no bytecode cached" came out identical to the cached one: the cache (shared by both
  builds: the same QuickJS and runtime.js) was not removed by the script's `rm` step. The first page with scripts of a
  boot (browser-jsstart-test, welcome.html) took 127 s with runtime.js compiled, as before.
- FS-UAE 68020 + 68881 (browser-jsstart-test 881): the FPU part chosen and loaded in 1,582 ms; the welcome page's
  runtime made.
- The deepest stack use on the script pages of browser-test: 16,888 bytes of 128 KB.

**Tests (2026-12-21):** browser-host-test 183 PASS; zset-host-test 171 checks, zpart-host-test 13, zrdec-host-test and
render-host-test PASS; browser-test ZWEB_ONLY=js 52 PASS (JavaScript off: the part never loaded; F6: loaded
mid-session, once, the scripts ran; the site rules; the setting at the next start); webopt-test 22, weblogin-test 13,
browser-anim-test 3, browser-jsstart-test 020 and 881 PASS. render-test and the jsstart test's 040 boot fail on main as
well (the render server never answers; the 040 boot's IDE disk stops answering): not D120's, the main session's list.
