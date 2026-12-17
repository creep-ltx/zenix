# D82: the web browser (`zenith-web`): NetSurf with a native Zenith front end

Revision 3, 2026-12-17: the design (sections 1-10, branch `d82-browser`) before the code; what was built and measured
in step 1 follows in section 11; step 2's design (branch `d83-web2`) in section 12, as built in section 13; step 3's
(JavaScript, branch `d84-webjs`) in section 14. The
partner's decisions: docs/decisions.md 2026-12-14 "a web browser for Zenith (NetSurf)", 2026-12-14 "a native browser,
local rendering; host rendering as an option" and 2026-12-17 "The browser before the rest of the media work". Facts
marked *read* come from NetSurf 3.11's source and this branch's code, *measured* from this branch's build; FS-UAE
figures are an emulator's, never a real machine's speed.

## 1. In plain words

- **`zenith-web` is a web browser in a Zenith window.** The page is laid out and drawn on the Amiga itself by
  NetSurf's engine (HTML 4/5 parsing, CSS 2.1 with parts of CSS 3: floats, tables, flexbox, `position`, web fonts
  no), the picture drawn by Zenith's display server with its smooth fonts, in the three themes.
- **Step 1 (this branch):** one window: back, forward, reload, stop, the address field, the page scrolling, links
  that work, `file://`, `http://` and `https://` pages with their CSS and pictures (PNG, JPEG, GIF, BMP).
- **Step 2:** tabs, bookmarks, history, downloads into zenith-files, the keyring for site logins, keys file, the
  menus, forms that post. **Step 3:** JavaScript (Duktape), loaded only when the user turns it on (section 8).
- **Later and optional:** rendering on the NAS (a headless browser there, its picture shown here, VNC-like). Not
  built now (decisions 2026-12-14).
- **What it will not do:** Gmail, YouTube, Facebook and other sites built as JavaScript programs. Wikipedia, news
  sites, forums, documentation, the Amiga sites and BBS pages work (NetSurf's own reach, *read* from its site and
  bug list).

## 2. Existing work first

- **NetSurf 3.11** (2023-12, the newest release; `netsurf-all-3.11.tar.gz`, 9,080,781 bytes, sha256
  `4dea880f...44b7b`, in ports/netsurf/README): C99, its own libraries, GPL-2.0 core (some files MIT), MIT
  libraries. Front ends: GTK, framebuffer (libnsfb), AmigaOS 4 and 3 (`frontends/amiga`, one source for both), RISC
  OS, Atari, BeOS, Windows, monkey (a headless test front end).
- **The AmigaOS 3 build** (*read*: `frontends/amiga`, `os3support.c`, `memory.c`): clib2's slab allocator, Intuition
  windows, diskfont/bullet fonts, datatypes for pictures, AmiSSL and libcurl for the network, a low-memory hook that
  empties NetSurf's caches. Its users ask for a 68060 and 64 MB or more; 68020/030 machines are called "very slow"
  (the Aminet readme and the NetSurf forum threads say so; not measured here). None of its code is usable on Zenix
  (Intuition, exec, AmiSSL), but it shows which knobs matter: the memory cache's size, the image cache, the slab
  allocator for many small blocks, JavaScript off by default.
- **The framebuffer front end** (libnsfb, its own widget toolkit `fbtk`, FreeType or a built-in bitmap font) draws
  pixels itself. Zenix has a display server with smooth text, themes and a widget kit: the front end is Zenix's own,
  as the partner asked ("its own native Zenith front end"), and libnsfb is not used.
- **The monkey front end** shows the least a front end must give (its `main.c`, `plot.c`, `layout.c`: about 1,000
  lines); Zenix's host test (section 9) is built on the same idea.

## 3. What is built from NetSurf, and how

| Part | Taken | Why |
|---|---|---|
| NetSurf core: content, fetchers (about:, data:, file:, resource:), handlers (HTML, CSS, text, images), desktop, utils | yes, unchanged | the engine |
| libwapcaplet, libparserutils, libhubbub, libdom (its hubbub binding only), libcss, libnsutils | yes, unchanged | strings, charsets, the HTML5 parser, the DOM, CSS |
| libnsgif, libnsbmp | yes | GIF (animated) and BMP/ICO (favicons) in the process; upstream fuzzes them |
| PNG, JPEG | **no libpng/libjpeg**: Zenith's own decoders, `/lib/img/png` and `/lib/img/jpeg` (D70 stage 10) | one decoder a format in the system; a hostile picture from the web can only end its decoder process, never the browser |
| libcurl, OpenSSL | **no** (section 6) | too big; Zenix has its HTTP core and one TLS path |
| Duktape, nsgenbind | not in step 1 (section 8) | JavaScript is step 3 and loaded on demand |
| libnslog | no | upstream's `NSLOG` without it is a no-op unless asked |
| libnspsl (public suffixes for cookies) | not in step 1 | 636 KB of source; step 2 decides with the cookie work |
| libutf8proc (international domain names) | no | ASCII host names until a user needs more (idna.c's own fallback) |
| libsvgtiny, librosprite, libnsfb, librufl, libpencil | no | SVG later; the others are other platforms' |

- **Pinned copy:** `tools/netsurf-vendor.sh TARBALL` copies the parts above, unchanged, into
  `ports/netsurf/upstream/<library>/` (headers, sources, `COPYING`; no tests, no build systems) and makes
  `ports/netsurf/gen/` with upstream's own generators: libparserutils' charset aliases and hubbub's entities (their
  perl scripts), libcss's 119 property parsers (its C generator, built on the PC), hubbub's element table (upstream
  runs gperf; the script writes the same table sorted and searched by name without regard to case), the English
  messages (upstream's `split-messages.pl`). The build needs no perl, python or gperf: the generated files are in the
  repository, made once a release. 8.9 MB of upstream source, 1 MB generated (*measured*).
- **No patch.** What Zenix needs is set from outside: `ports/netsurf/zenix/override/` is ahead of upstream in the
  include path, so its `utils/config.h` includes upstream's and turns off what Zenix's C library lacks (`mmap`,
  `fstatat`/`dirfd`/`unlinkat`, `uname`'s header, IPv6), and its `content/fetchers/curl.h` turns upstream's call
  `fetch_curl_register()` into Zenix's own HTTP fetcher's (section 6). `ports/netsurf/zenix/shim/` gives the headers
  libdom installs on other systems and a small `zlib.h` (the messages file is read plain).
- **What the C library lacks** (found by compiling everything, 2026-12-17): `iconv` (NetSurf's `utils/utf8.c`
  converts form data and saved text): a small one in the port, UTF-8 with ISO-8859-1/15, Windows-1252 and ASCII
  (pages themselves are decoded by libparserutils' own codecs); `uname` (the user agent: "Zenix"); zlib's gz calls.
  Nothing else: picolibc's string, time, regex (CUtils'), `strptime`... were enough.
- **The build** (`ports/netsurf/netsurf.mk`, included by the Makefile): every library's `.c` compiled with the C
  library's headers, `-Os -ffixed-a5`, upstream's warnings off (`-w`); the core with upstream's lists and switches
  (`WITH_BMP WITH_GIF`, no curl, no JavaScript, no PDF export). The program is a ZEXL bound to `/lib/libzt.1` as
  zenith-lua is (libc-zl.a, `crt0-zl.o`, the kit's imports), so the kit's code is shared with every Zenith program.
  Everything -Os first; the layout and the plotters are profiled before any file goes -O2.

## 4. The front end on libzt and the display server

- **The window** (zt): a toolbar (back, forward, reload/stop, the address field), the page as one `zt_canvas`, a
  vertical scroll bar drawn in the theme's parts (`ZP_TRACK`, `ZP_THUMB`), the status line (a label: the link under
  the pointer, "Loading...", errors). The toolbar's buttons are the kit's, so the three themes apply. Step 2 adds
  the tab bar (`zt_tabs`) above, the menus (`zt_menu`), the keys file.
- **The loop:** the program's own, as zenith-irc's: `poll` on the display port, the fetchers' descriptors and the
  scheduler's next deadline; then `zt_step(0)`. NetSurf's scheduler (`misc.schedule`) is a sorted list in
  `zweb.c` run from the loop.
- **Drawing (NetSurf's plotter table to display orders):** `browser_window_redraw` runs inside the canvas's paint
  callback, clipped to the damaged rectangle, the page offset by the scroll position.

| NetSurf plotter | Zenith |
|---|---|
| `clip` | `dpy_clip` (inside the canvas's damaged part) |
| `rectangle` filled | `dpy_rfill` (0xAARRGGBB) |
| `rectangle` / `line` outlined, dotted, dashed | 1-pixel `dpy_rfill`s (horizontal and vertical); a slanted line as runs of fills |
| `polygon` (border corners, form arrows) | scan-converted on the client into horizontal `dpy_rfill` spans |
| `disc`, `arc` (list bullets, radio buttons) | spans and points, as the polygon |
| `path` (SVG only) | not used in step 1 (no SVG) |
| `bitmap` | the picture uploaded once a size as an ARGB image (`dpy_image_argb`, scaled on the client by the picture library's box reducer) and drawn with `dpy_rimage`; tiled backgrounds repeat the order |
| `text` | `dpy_rtext` with the page font (section 5), background "none" |

  The server has no line or polygon orders; web pages are mostly rectangles and text, so spans cost little. If a page
  shows it does (rounded corners in big numbers), a span order is a server change for step 2.
- **Pictures:** a NetSurf bitmap is 32-bit RGBA in the program (upstream's convention, `bitmap_set_format` asks for
  premultiplied A8R8G8B8, the server's `IMG_ARGB`); it is uploaded when first drawn, the server's copy freed when
  NetSurf frees the bitmap or the image cache purges it. The server allows 8 MB of ARGB pictures for all clients
  (D70 review): the browser keeps its share small by uploading only what is drawn.
- **Classic screen (no deep card):** Zenith's front end needs `DPYCAP_SHARED` (zt's own rule); on the chipset the
  program says it needs the Zenith server. Chipset Zenith (the next roadmap step) brings it there.

## 5. Fonts

- The display server's font table (D70 4.8): TrueType fonts drawn smooth, 16 in the table, at most 8 a client. The
  kit already holds the theme's (Go 12, Go 14, Go Medium 14 and 20, Go Mono 14).
- **Page fonts map onto the Go family:** sans-serif, serif, cursive, fantasy: Go; bold (weight 600 or more): Go
  Medium; monospace: Go Mono; italic: Go Italic when the system has it, else Go. **Sizes snap to a ladder** (10, 12,
  14, 16, 20, 26, 32 lines at 1x, times the user's scale): each new size is one `ttf2font -a` run (4-11 s on a 68020,
  then cached on disk for every program), so a page with twenty sizes would be slow once and hold the table full.
  The browser holds at most 6 fonts of its own; the least recently used is freed (`dpy_fontfree`) when a seventh is
  needed.
- **Measuring stays in the program:** `struct dpyfont`'s `adv[256]` gives every Latin-1 width (Swedish's å, ä, ö
  included) without a message to the server; code points past 255 are measured with `DPY_TEXTW` (one round trip a
  run). NetSurf's `layout.width`, `position` and `split` walk UTF-8 over those tables.

## 6. The network

- **NetSurf's curl fetcher is not built.** Zenix's own fetcher (`ports/netsurf/zenix/fetch_http.c`) registers for
  `http` and `https` through the same call: the socket through the one connect helper (`zconnect_begin`/
  `zconnect_end`, the one time limit), TLS through the one TLS path (`/lib/tls/tlspipe`, TLS 1.2 with the system's
  anchors: the conventions' "TLS only through the shared tlspipe"), the response through the HTTP core's parser
  (`net/http/http.c`: status, `Content-Length`, chunked bodies; every header line handed to NetSurf). Requests are
  written by the fetcher (GET, POST with NetSurf's encoded form, NetSurf's extra headers such as `If-None-Match`,
  `Referer`, the cookies from `urldb_get_cookie`); `Set-Cookie`, `Location`, 304 and 401 are reported as curl's
  fetcher reports them.
- **Why not libcurl:** about 400 KB on 68k for what NetSurf uses, plus an SSL library; it would be a second HTTP
  client and a second TLS stack in one system. The cost of the choice: HTTP/1.1 only, no gzip yet (the kit's
  exported `tinfl_decompress` makes `Content-Encoding: gzip` cheap in step 2), no proxies.
- **TLS on a 68020 is slow:** a handshake takes up to a minute (wget's measurement). So the fetcher keeps a
  finished `https` connection open for the next request to the same host (keep-alive, at most 4 idle, closed after
  60 s); the first page of a site pays one handshake, its pictures and CSS none. Step 1 builds the pool for both
  schemes; at most 4 fetches at once (NetSurf's `max_fetchers`).

## 7. Memory and size

- **The minimum Zenix is made for** is a stock A1200 with 4 MB of fast RAM. A web browser cannot live in what is
  left there: NetSurf's DOM, box tree and caches for one ordinary page take megabytes (section 11 measures). **The
  browser asks for 8 MB of fast RAM or more**; step 2 makes it say so at the start when less is free (section 11:
  with too little, NetSurf drops a page's style sheets without a word). The partner's machines: the 060 with 64 MB and the PiStorm are where it is
  meant to be used; the stock A1200 + 8 MB is the floor that is tested.
- **NetSurf's knobs set for Zenix** (its options, `nsoption`): the memory cache 1 MB (upstream 12 MB), the image
  cache 1 MB, no disc cache (`no_backing_store`), at most 4 fetches, 2 per host. The front end frees decoded
  pictures that are not on screen (the image cache does), and NetSurf's low-memory path runs when `malloc` fails.
- **Size:** measured in section 11; the parts that grow it (JavaScript, SVG, PSL) are separate decisions.
- **Load on demand:** the program is started only when the user opens it; picture decoders are processes started
  per picture; TLS is the helper started per connection; JavaScript is a second build (section 8).

## 8. JavaScript (step 3)

- NetSurf's JavaScript is Duktape (about 90,000 lines in one file) plus bindings generated by nsgenbind from WebIDL;
  upstream links it into the browser. Zenix has no shared libraries beyond the kit's, so **load on demand means a
  second program**: `zenith-web` without JavaScript (the default, smaller, faster) and `zenith-web-js` with it, in
  its own package `zenith-web-js`. The setting "JavaScript on" (step 3's settings page) makes the launcher start the
  second one; a page can also be reloaded "with JavaScript" in it. With JavaScript off NetSurf shows `<noscript>`.
- nsgenbind is a host tool (bison, flex): run once a release by the vendor script, as the other generators.

## 9. Tests

- **On the PC** (`tools/browser-host-test.sh`): the same core and libraries built for the PC with a small headless
  front end (`tools/host/browser-host.c`, in the way of upstream's monkey: plotters that write what is drawn, every
  character half its size wide), the test pages loaded from files, the recorded drawing compared with what
  the pages say (texts at their places, floats beside, table cells in rows, the flex items in one line, the Swedish
  letters as UTF-8). Built with AddressSanitizer and UBSan: the upstream code meets a new C library and a new front
  end.
- **In FS-UAE** (`tools/browser-test.sh`): an A1200 with a 68020, 8 MB of fast RAM and 16 MB on Zorro III (the
  pretend card's 2.5 MB live in fast RAM, which a real card's do not: section 11), the A2065 network (slirp) and a
  pretend card of 1024 x 640; the PC serves the test pages over HTTP and one over HTTPS with a test CA made at the run
  (as `tools/zmail-test.sh`); zenith-web opens a `file://` page, the HTTP pages (CSS layout: floats, flexbox,
  tables, pictures, Swedish text), follows a link, goes back and forward, scrolls, and loads the HTTPS page;
  screenshots `zweb-*.png` and the program's `-v` lines checked (each page's title, its links, "done" for every
  fetch, the memory it took).

## 10. The order of work

1. Step 1 (this branch): sections 3-7 and 9 for one window; the host test; the FS-UAE test.
2. Step 2: tabs, bookmarks, history (NetSurf's own hotlist and global history, shown in Zenith's lists), downloads
   into zenith-files (NetSurf's download table), the keyring for HTTP logins (`misc.login`), the keys file, menus,
   forms posted, `gzip`, the settings (home page, fonts' sizes, images on/off), the span order if pages need it.
3. Step 3: JavaScript as the second program (section 8); SVG if pages need it.

## 11. As built (step 1)

Built 2026-12-17 on branch `d82-browser`; *measured* with this branch's build and in FS-UAE (an emulator: no speed is
claimed).

**What works** (`tools/browser-test.sh`, all 33 checks passed; screenshots `zweb-*.png`): a `file://` page, the HTTP
test page (its style sheet, a float with the text beside it, three flex items in a row, a table with a coloured
cell, PNG, JPEG and GIF pictures, Swedish letters), a link followed by a click, Back, the page scrolled to its end
(Ctrl+Down), an HTTPS page with the run's test CA typed into the address field. The same page's layout is checked
on the PC from NetSurf's drawing orders under ASan and UBSan (`tools/browser-host-test.sh`, 16 checks, among them
zsys.c's iconv).

**Sizes** (68k, -Os, `-fno-jump-tables`):

| | bytes |
|---|---|
| `/bin/zenith-web` on disk (ZEXL file) | 1,196,760 (511,392 gzip -9: the package) |
| its image: code / read-only data / data / BSS | 764,286 / 295,348 / 28,892 / 243,608 |
| of which the libraries (libcss, libdom, hubbub, parserutils, wapcaplet, nsutils, nsgif, nsbmp): code+data | 710,297 |
| of which NetSurf's core | 671,651 (BSS 197,226) |
| the biggest single items | hubbub's entity table 209,358 (read-only); the knockout's arrays 188,928 (BSS) |

**Memory** (the program's `-v` lines; the process's own memory as the kernel counts it):

| when | held | |
|---|---|---|
| at start (NetSurf initialised, before the window) | 1,390 KB | |
| with its window | 1,546 KB | |
| after the `file://` page | about 2.0 MB | 0.5 MB for NetSurf's style sheets and a small page |
| after the HTTP test page (5 files, 3 pictures) | about 2.6 MB | |
| at the end (5 pages visited, the memory cache's 1 MB filled) | 3,803 KB | |

The pictures' copies in the server: 27 KB for the test page.

**Found on the way:**
- With 8 MB of fast RAM and the pretend card in it (2.5 MB at 1024 x 640 x 32), 444 KB were free when the browser
  had started and 183 KB after the first page: NetSurf then **drew the page without any style sheet** (no error
  shown: the CSS contents could not be made). With the card's memory off the 8 MB (as on a real machine) about 3 MB
  are free: enough for small pages, not for big ones. Step 2: the low-memory warning at the start and NetSurf's
  low-memory path (its caches emptied when `malloc` fails).
- **The server's clip must follow NetSurf's.** A text order set the server's clip to its box; the fills after it
  (clipped only on the client) were cut to that old clip: boxes one pixel wide. Now every NetSurf `clip` sets the
  server's.
- upstream registers curl's fetcher only `WITH_CURL`; the flag is given to `content/fetch.c` alone (elsewhere it
  would pull in curl's date parser).
- A body that ends exactly at the end of a read: the HTTP core answers `HTTP_END` only when asked again with no
  bytes; the fetcher asks (else a kept-alive connection waits for its time limit).
- mkzexe's a5 check read a switch's inline jump table as an instruction using a5: `-fno-jump-tables`.

**Left for step 2:** tabs, bookmarks (NetSurf's hotlist), the history list, downloads into zenith-files, the
keyring for logins (`misc.login`), the keys file and menus, `gzip`, cookies saved (`urldb_save_cookies`), form text
fields' caret (`place_caret`) and the pointer shapes, the low-memory warning, the stack measured on deep pages (64 KB
now), a profile of layout and drawing on the 68020 before any file goes -O2, smaller fixed tables (hubbub's entities,
the knockout's arrays), the text's baseline in tall line boxes (it sits a little low), the page fonts' measured
widths past Latin-1. JavaScript (section 8) is step 3.

## 12. Step 2: the design

Branch `d83-web2`, 2026-12-17, before the code (as built: section 13). Upstream stays unpatched: everything below is
the front end's own files (`ports/netsurf/zenix/`) and NetSurf's tables.

- **Memory first.** At the start, with the window open, less than 2 MB free is said in the window's bar (a warning:
  "pages may lack their styles or pictures"). The program keeps a reserve (128 KB, one block); `malloc`, `calloc` and
  `realloc` are wrapped at the link (`--wrap`, NetSurf's sources unchanged): a request that fails gives the reserve
  back and is tried once more. The loop then does NetSurf's low-memory work outside the allocator: the low-level
  cache emptied (`llcache_clean(true)`), the pictures' server copies dropped, the bar says "Memory ran low: the caches
  were emptied; this page may lack parts (Reload)", and the reserve is taken again. A page is never silently drawn
  without its style sheets.
- **Tabs.** Each tab is a `gui_window` with its own `browser_window`, scroll place, title and address text. A tab bar
  (a canvas drawn with the theme's tab parts) shows when two or more are open. Ctrl+T opens one (the home page,
  the address field focused), Ctrl+W closes one (the last closes the program), Ctrl+Tab and Ctrl+Shift+Tab go round;
  a middle click on a link and `target="_blank"` open a tab (NetSurf's `GW_CREATE_TAB`). At most 16.
- **Bookmarks** in `~/.config/zenith-web/bookmarks`: one `URL<Tab>title` line each, in the order added. Ctrl+D adds
  the page, Ctrl+B shows them in a list window (Return or a double click opens one, Del removes it). NetSurf's
  hotlist (a tree view drawn by NetSurf) is not used: a plain list in the kit's look is smaller and the file stays
  readable.
- **History.** The back list is NetSurf's, per tab (Back, Forward, Alt+Left/Right). The pages visited go into
  `~/.config/zenith-web/history` (`TIME<Tab>URL<Tab>title` lines, the newest last, at most 500 kept). Ctrl+H shows
  them, newest first, in the same list window. While the address field is typed in, the newest visited page whose
  address (without `http://`, `https://` and `www.`) starts with the text is shown in the status line; Tab takes it.
- **Downloads.** NetSurf's download table: a file NetSurf does not show (or a link saved with Shift+click) is written
  to `~/Downloads/NAME` (the folder made when missing; NAME NetSurf's, `-1`, `-2` ... added when taken). The status
  line counts the bytes ("Downloading NAME: 120 of 400 KB"); when done the bar says so with a button "Show in Files"
  (`/bin/zenith-files ~/Downloads`). A failed or stopped download removes its part file.
- **Menus and keys.** The panel's menus (Page: New tab, Close tab, Address, Reload, Stop, Quit; Go: Back, Forward,
  Home, History; Bookmarks: Add, Show) and a keys file `~/.config/zenith-web/keys` in the desktop's one format
  (display/lib/keys.c, written with the defaults when missing; `-K` prints them), every key an action.
- **Forms.** NetSurf's text fields get the keys while its caret is in one (`browser_window_key_press`: the typed text
  as Unicode from the key's UTF-8, so å, ä, ö and others; Backspace, Del, the arrows, Home/End; Return submits). The
  caret is drawn by the front end (`place_caret`: a bar in the field, taken away at `GW_EVENT_REMOVE_CARET`). GET and
  POST go through the fetcher (step 1).
- **Cookies** kept across starts: `~/.config/zenith-web/cookies`, NetSurf's own format (`urldb_load_cookies` at the
  start, `urldb_save_cookies` at the end), the file made mode 600 before it is written.
- **HTTP logins.** NetSurf asks the front end (`misc.login`): a bar in the window with the user name, the password, a
  "Remember the password" check box and Log in / Cancel. Remembered passwords live in the keyring (user/zkr.c,
  service `web`, the user name, the host `HOST:PORT`), never in a file of the browser. At a login request the keyring
  is asked first (once per host in a run, so a wrong saved password asks the user). The fetcher sends
  `Authorization: Basic` from NetSurf's urldb, as curl's fetcher does.
- **gzip and deflate.** Requests say `Accept-Encoding: gzip, deflate`; the body is inflated as it comes, through the
  kit's `tinfl_decompress` (no new code: libzt exports it) and a 32 KB window; `Content-Encoding` and
  `Content-Length` are not passed on to NetSurf.
- **Polish.** The text's baseline in tall line boxes, the widths of characters past Latin-1 (a bigger remembered
  table), the stack measured on deep pages (the stack's untouched words counted at the end, with -v), and the two
  big fixed tables if a smaller form is cheap. **Pointer shapes** need the display server to take a pointer picture
  for a normal window (today only a guest window's, `WS_POINTER`): a server change, decided apart.

## 13. As built (step 2)

Built 2026-12-17 on branch `d83-web2`; *measured* with this branch's build and in FS-UAE (an emulator: no speed is
claimed). Upstream is still unpatched: everything is in `ports/netsurf/zenix/` (zweb.c, zstore.c, zdl.c, zauth.c,
zmem.c, zinflate.c), the link's `--wrap` and the generated entity table.

**What works** (`tools/browser-test.sh`: 71 checks passed, run in fast mode, 15 minutes; `tools/browser-host-test.sh`:
24 checks): everything of section 12 but the pointer shapes. The FS-UAE test after step 1's pages: a cookie set; the
page bookmarked (Ctrl+D); a second tab (Ctrl+T) with a gzip-coded page, Ctrl+Tab back, Ctrl+W; a GET form; a text
field clicked and "Räksmörgås åäö" typed (the caret drawn) and sent by Return as POST (checked on the PC server, UTF-8
urlencoded); a 100,000-byte download compared byte for byte; a Basic login asked in the login bar and remembered in
the keyring; a deep page. The second start: the bookmark opened from the list window and the cookie sent with it
(cookies file mode 600); the address completed from the history (Tab); the login taken from the keyring with no
question; the history window. A second boot with too little memory (8 MB of fast RAM holding the pretend card: 280 KB
free at the start) shows the warning, and while index.html loads the low-memory path runs (the caches emptied at every
failed request, the bar said once a page) and the bar says the page lacks parts. On the PC: zinflate.c (gzip with
every optional header field, zlib and raw deflate, fed in pieces of 1-3000 bytes; a cut and a damaged stream refused)
and the re-packed entity table (named entities past 0xFFFF).

**Sizes** (68k, -Os):

| | step 1 | step 2 |
|---|---|---|
| `/bin/zenith-web` on disk | 1,196,760 | 1,131,160 (517,730 gzip -9) |
| its image: code / read-only data / data / BSS | 764,286 / 295,348 / 28,892 / 243,608 | 784,778 / 206,344 / 29,016 / 250,424 |
| the image and its BSS in memory (mkzexe's "mem") | 1,332,152 | 1,270,564 |
| hubbub's entity table | 209,358 | 116,310 (10 bytes a node) |
| the stack | 64 KB | 128 KB (below) |

The features cost about 26 KB of code; the entity table gave back 93 KB. BSS grew by 6.8 KB (the shared table of
widths past Latin-1, 4 KB; the keys' bindings); bookmarks and history are on the heap, grown as needed.

**Memory** (`-v`): 1,526 KB held at the start (1,390 in step 1: zmem.c's 128 KB reserve and the stack's second 64 KB,
less the smaller table), 1,674 KB with the window, 3.8 MB at the end of the test's long first session (five tabs'
worth of pages, the 1 MB memory cache full). The stack: 7-17 KB on ordinary pages; 59,988 bytes on the deep test page
(100 nested blocks, 20 nested tables, 30 nested lists): with 64 KB a slightly deeper page would have hit the kernel's
stack guard, so the stack is 128 KB now.

**Found on the way:**
- A login bar hidden with the keyboard focus in one of its fields kept the keys: Ctrl+L and Ctrl+Q went into the
  hidden field. Hiding it gives the focus back to the page.
- `display/lib/keys.c` named Alt+Left `<M-Right>` and Ctrl+Shift+Left `<C-S-Right>` (and the other way round): the
  names table and `keys_code` disagreed. Fixed for every program (zenith-edit's line-start and select-word keys).
- The keymap gives Ctrl+H as 8, so `<C-h>` never reached a program (taken for Backspace); `keys_code` now answers
  `KM_CH` for it (the Backspace key itself is raw 0x41).
- The page canvas must grow and shrink (ZWF_GROW): with a fixed one the tab bar and the bars pushed the status line
  out of the window. A canvas grows by default, so the tab bar's canvas has ZWF_GROW taken away: one row as high as
  a control (24 pixels at 1x), each tab as wide as its title (at most 160 pixels, "..." when cut) with a close mark.
- NetSurf loads its own login page (about:query/auth) behind `misc.login`; while the login bar is up the page is not
  drawn, so the bar is the only form; Cancel goes back to the page before.
- A page whose title arrives after its load ended kept the previous page's title in the history: a title is taken
  only with the address it came with, and a late one fills the visit's empty title.
- The test session at the emulator's stock speed took 2 h 45 min; in fast mode 15 min.

**Not done in step 2:**
- **Pointer shapes over links and text:** the display server takes a pointer picture only from a guest window
  (`WS_POINTER`); a normal window's needs a server change (a decision for the main session).
- **Text low in tall line boxes:** NetSurf draws a text box's baseline at 3/4 of its line box (redraw.c), so in a
  48-pixel line the text sits about 8 pixels low. The front end gets only the baseline, not the box: fixing it means
  changing upstream (a report to NetSurf), which this port does not do.
- **The knockout arrays (189 KB of BSS):** their sizes are fixed in knockout.c with no way to set them from outside;
  knockout off would save them at the cost of drawing every covered box. Left as is.
- A form's file field is still sent empty (a file chooser for it).
- The profile of layout and drawing on a real 68020 before any file goes -O2.

## 14. Step 3: JavaScript, the design

Branch `d84-webjs`, 2026-12-17, before the code (as built: section 15). JavaScript is part of the approved browser
(decisions 2026-12-14: NetSurf "with Duktape JavaScript"), built after steps 1 and 2 as section 10 orders (the
partner confirmed "the browser, then JavaScript" to the main session). Upstream stays unpatched. Facts marked *read* are from NetSurf 3.11's source
(`content/handlers/javascript`, `content/handlers/html/dom_event.c`, `interaction.c`), *tried* from a first PC build
of the bindings under ASan (64-bit pointers: the 68k's figures will be smaller, section 15 measures them).

**In plain words.** JavaScript is a second program, `zenith-web-js`, in its own package (`zenith-web-js`, which needs
`zenith-web`). `zenith-web` stays as small as it is. The JavaScript menu in both: "Reload with JavaScript" (F6) hands
the page shown to `zenith-web-js`; there "Reload without JavaScript" hands it back; "Always use JavaScript" is a check
mark kept in the settings (on: Web always starts with JavaScript). A script that runs too long is stopped (10 s, or Esc
after its first second), and a page's scripts may hold only so much memory.

- **What is built.** Duktape 2.7 as NetSurf ships it (`content/handlers/javascript/duktape/`: `duktape.c`,
  `duk_config.h`, NetSurf's `duk_custom.h`), NetSurf's glue `dukky.c` and script content handler `content.c`, and the
  bindings nsgenbind makes from NetSurf's `netsurf.bnd` and WebIDL: 225 C files, one an interface. nsgenbind is built
  from the release's own source by `tools/netsurf-vendor.sh` (bison and flex on the PC, only there) and its output kept
  in `ports/netsurf/gen/duktape/`, as the other generators' (the `#line` directives with the release's paths, not
  the PC's). `generics.js` and `polyfill.js` become C arrays there (upstream: `xxd -i`). Everything at -Os, the a5
  rule as the rest (Duktape's errors are longjmps: zenith-lua's `setjmp`/`longjmp` without a5,
  `ports/lua/zenix/zlsetjmp.S`, are linked in).
- **Two programs, one front end.** The core and the libraries are the same objects for both; `javascript/none/none.c`
  (upstream's stand-in) is linked into `zenith-web` only. `zweb.c` is compiled twice, the second time with `ZWEB_JS`
  (the menu's other items, Esc during a script, the bar after a stop, the "JavaScript" mark in the toolbar);
  `zjs.c` is the second program's alone. Every other front-end file is shared.
- **Size (tried, 68k -Os, a first link):** about 1.9 MB on disk for `zenith-web-js` against 1.13 MB: Duktape 363 KB
  of code, the bindings and the glue 535 KB. That is the cost of the second program only; `zenith-web` does not
  change. The bindings cover every interface of NetSurf's WebIDL (canvas, media, workers ... answer as stubs);
  trimming the list would mean a Zenix-made WebIDL, a change of what upstream builds: not done.
- **Memory.** One Duktape heap a tab (NetSurf makes it with the browser window); each page gets a thread with its
  window object and the interfaces' prototypes. The PC build holds about 570 KB for a small page (64-bit). Duktape
  allocates through `dukky.c`'s functions, which call `malloc`: the wrapped one (section 12), so memory that runs out
  in a script empties NetSurf's caches and shows the bar like any other part of a page. On top, a cap a heap: `dukky.c`
  is compiled with `duk_create_heap` named `zjs_create_heap` (a `-D` switch, upstream's text unchanged), which hands
  Duktape `zjs.c`'s allocator: every block counted with the allocator's own size (`malloc_usable_size`, libc-zl's),
  and a request past the cap (the setting `script-memory`, 1024 KB at first; section 15 sets it from the
  measurement) refused. Duktape then collects its garbage, tries once more and throws `RangeError: alloc failed` into
  the script; the page goes on and the bar says a script wanted more than JavaScript may hold. *Tried:* below the
  heap's own start (the prototypes) NetSurf's error path frees a half-made object and fails (`dukky_node___fini` of a
  null node): the cap must stay well above what a page's thread takes at its start; the reserve of section 12 covers
  a real shortage there.
- **Time.** Duktape asks the program every 256 K instructions (its interrupt counter) whether to stop
  (`DUK_USE_EXEC_TIMEOUT_CHECK`, NetSurf's `dukky_check_timeout`, compiled as `zjs_check_timeout`: `zjs.c`'s). A
  script that has run `script-time` seconds (10, upstream's limit) in one go is stopped, and so are the page's later
  scripts (its timers, its handlers): on a 68020 a runaway `setInterval` would otherwise take the window for ten seconds
  at every turn. After a script's first second the front end writes "A script has run for N s: Esc stops it" in the
  status line and reads the window's keys there; Esc stops it at once (other events of those seconds are dropped and
  the window drawn again after). Stop (Esc in the window, the toolbar's button) stops a page's scripts too. The bar
  after a stop: "Run them again" (reload) and "Reload without JavaScript". A new page in the tab runs its scripts
  again. The desktop itself never waits for the browser (other programs run on: Zenix's scheduler); only this window
  is busy until the check.
- **Hand-over.** `zenith-web` reads the settings (`~/.config/zenith-web/settings`: `javascript yes|no`,
  `script-time`, `script-memory`, the desktop's `setting value` lines) first; with `javascript yes` it starts
  `/bin/zenith-web-js` with its own arguments and ends, before NetSurf or the window is made. A hand-over from the menu
  saves the cookies, ends downloads only when none runs (else it says so and stays), closes the window, ends NetSurf
  and then starts the other program with `-H` (do not follow the setting) and the addresses (the tab shown, or every
  tab with `-t N` for the one shown). The two never hold their memory at once. The keys file, bookmarks, history,
  cookies and keyring logins are the same files for both. When `zenith-web-js` is not installed the menu says
  "JavaScript needs the package zenith-web-js".
- **What NetSurf's JavaScript does (read, then tried on the PC):** scripts while the page loads
  (`document.write`, `getElementById`, `textContent`, `innerHTML`, `createElement` ...) change what is drawn; timers
  (`setTimeout`, `setInterval`), handlers (`onclick` attributes, `addEventListener`) and `location.href` work.
  **After the load NetSurf 3.11 builds no new boxes**: a change to the page is drawn only in the title, form fields'
  values and `<style>` elements (`dom_event.c`); `element.style` is a stub, there is no `XMLHttpRequest`, no
  `form.submit()`, and a click's `preventDefault` does not stop a form being sent. That is upstream's reach, not the
  front end's; the tests are written to it.
- **Asm:** none unless profiling on the 68020 shows a hot loop (Duktape's executor is the candidate); no guess.
- **Tests.** The PC (`tools/browser-host-test.sh`): the same pages through the headless front end built a second time
  with JavaScript: `document.write`, `getElementById` with `textContent` and `innerHTML`, a timer and a button's click
  handler (the title and a field), a form checked by its script, a runaway loop stopped by the time limit (and the
  page drawn after it), Esc, the cap, and the page without JavaScript showing `<noscript>`. FS-UAE
  (`tools/browser-test.sh`, fast mode): `zenith-web-js` on the PC server's script pages (the same), the form sent by
  its script after a good name (the server's log), the runaway loop stopped with the bar shown, the switch from
  `zenith-web` (F6) and back, the setting kept across a start; the memory at start, after a typical page and after
  the script-heavy page in `-v`; screenshots `zwebjs-*.png` at 1024 and 800 pixels wide.
