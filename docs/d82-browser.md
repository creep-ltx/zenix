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

Branch `d84-webjs`, 2026-12-17, before the code (as built: section 15). Revision 2 of this section, the same day: the
partner asked that five sites work (below); revision 1 (Duktape with NetSurf's own bindings, upstream unchanged) was
built and measured first, and its findings are kept at the end of this section. JavaScript is part of the approved
browser (decisions 2026-12-14); the core patch below is recorded in decisions 2026-12-17 "NetSurf core patched for
live re-layout" (decided by the main session, delegated). *Read* = from the source named, *tried* = built and run
on the PC (64-bit) or in FS-UAE.

**The five sites (the partner's requirement):** aminet.net (plain HTML, 235 KB front page, no scripts: step 2 shows
it; the test now checks it: the front page, a search, a readme), droppoint.se (a PHP login page, 8 classic scripts),
bytebandit.xyz/salary/ (a 37 KB script: arrows, `let`/`const`, `async`/`await`, 21 `fetch` calls, `localStorage`),
bytebandit.xyz/lastguide/ (a React app built by Vite: one 525 KB ES module with arrows, `?.`, classes, `async`,
`fetch`, `localStorage`) and bytebandit.xyz (a cracktro: canvas 2D, a .mod player through Web Audio, a CRT effect).
Steps: **3** the engine, the DOM, events, timers, promises, `fetch`/`XMLHttpRequest`, `localStorage`,
`history.pushState` and module scripts, so that salary, the droppoint.se login page and lastguide load and can be used;
**4** canvas 2D and Web Audio for the cracktro (designed below, not built now).

**In plain words.** JavaScript is a second program, `zenith-web-js`, in its own package (`zenith-web-js`, which needs
`zenith-web`), for bigger machines (as the video player is): `zenith-web` stays as small as it is. The JavaScript menu
in both: "Reload with JavaScript" (F6) hands the page shown to `zenith-web-js`; there "Reload without JavaScript" hands
it back; "Always use JavaScript" (Shift+F6) is a check mark kept in the settings. A script that runs too long is
stopped (10 s, or Esc after its first second), a page's scripts may hold only so much memory, and a page that needs
more memory than is free says so instead of failing.

- **Why not Duktape (tried, revision 1).** Duktape 2.7 is ES5.1 (with a few ES2015 parts): it cannot parse `let`,
  `const`, arrows, classes, `async`/`await`, `?.` or `import`, and every one of the four scripted sites uses them.
  Built for 68k it was 363 KB of engine and 535 KB of NetSurf's generated bindings (zenith-web-js 2.16 MB on disk), its
  heap 422 KB after a page's start (FS-UAE). **QuickJS-ng** (0.17.0, MIT, ES2023 with modules, async functions,
  generators, `BigInt`; maintained) is 535 KB of code on 68k -Os (tried: `quickjs.c`, `libregexp.c`,
  `libunicode.c`, `dtoa.c`; no threads: the release's own no-thread platform switch, `__DJGPP`, which keeps out
  pthreads and C11 atomics). Its runtime has a memory limit (`JS_SetMemoryLimit`), its own allocator hooks and an
  interrupt handler: the cap and the time limit need no trick.
- **Existing work first (searched GitHub, 2026-12-17).** `etonedemid/netsurf-switch` (NetSurf at git HEAD, GPL-2.0, the
  port's own files "free software ... version 2") has a complete QuickJS-ng back end for NetSurf's `javascript/js.h`:
  `quickjs.c` (the engine's glue, a wall-clock deadline), `qjs_dom.c` (hand-written DOM bindings over libdom, 89 KB of
  source), `qjs_native.c` (timers, `fetch` and `XMLHttpRequest` over NetSurf's fetchers, storage, history),
  `qjs_module.c` (ES modules, import maps, dynamic `import()`), `qjs_canvas.c`, and `runtime.js` (134 KB: the web
  platform written in JavaScript over those natives: events, `Promise` jobs, `MutationObserver`, `localStorage`...),
  plus a box-tree rebuild in the core (`html/rebuild.c`). `Phorepoc/netsurf-symbian` builds that fork with quickjs-ng
  0.17.0. `Breezyslasher/VitaSurf` (GPL-2.0) has its own QuickJS-ng bindings and 80 patches to upstream, re-layout
  among them (its patch 0022). Nobody runs QuickJS on an unpatched 3.11, and none of them targets a small machine.
  **Taken:** netsurf-switch's back end at commit `93d00ff098eba19c9a655da9a8ceeda3c9a1eae5` (2026-12-07; tarball sha256
  `157a196d...05a17143`), its copyright kept, adapted to 3.11 by Zenix's patches (below), without `qjs_canvas.c`
  and the media parts (step 4).
- **NetSurf's core is patched, a little (read, then tried).** NetSurf 3.11 builds a page's boxes once: after the load
  a script's changes are drawn only in the title, form fields and `<style>` elements (`dom_event.c`). salary
  (`fetch`, then `innerHTML`), droppoint.se's login (its scripts work after `DOMContentLoaded`) and lastguide (React
  renders after its module ran) all change the page after the load: on unpatched 3.11 they stay blank or stale,
  whatever engine runs them. So `ports/netsurf/patches/` holds a pinned patch set, applied by `tools/netsurf-vendor.sh`
  to the copy it makes (the release tarball itself stays as it is; each patch's head says what it does, why, and where
  it came from), only what re-layout and the back end strictly need:
  1. **re-layout:** netsurf-switch's `html/rebuild.c` (the box tree built again from the DOM after a script changed
     it, at most every 40 ms and never closer than twice the last rebuild's time, so a script's animation cannot starve
     the window), the fields it keeps in `html_content`, the hook in `dom_event.c` (a change to the rendered part of the
     document schedules it), and `html.c`'s (a style sheet that changes after the layout restyles instead of being
     ignored; `DOMContentLoaded` before the boxes are made and `load` after the page is done, as browsers fire them).
     Without its media, canvas, web-font and shadow-DOM parts.
  2. **module scripts:** `script.c` runs `<script type="module">` (deferred, as browsers do) and `importmap` through
     two calls added to `js.h` (`js_exec_module`, `js_set_importmap`); `nomodule` scripts are skipped.
  3. **form events:** `input` and `change` fired at a control the user changed, `submit` fired at a form before it is
     sent and its `preventDefault()` honoured (droppoint.se's login checks its fields in script).
  The back end's calls that 3.11 lacks (libdom's fragment parser, libcss's raw computed values and media queries, the
  script scroll position) are answered in the back end's own adapted copy, not by more core patches. **zenith-web is
  built from the same patched core:** the hooks cost it a few KB (measured in section 15) and run no script.
- **Two programs, one front end.** As revision 1: the core and libraries are the same objects; `javascript/none` is
  linked into `zenith-web` only; `zweb.c` is compiled twice (`ZWEB_JS`: the menu's other items, Esc during a script,
  the bar after a stop, "JavaScript" in the toolbar); `zjs.c` is the second program's alone.
- **Memory.** QuickJS's runtime takes its blocks from `zjs.c`'s allocator functions (`JSMallocFunctions`), which call
  the program's wrapped `malloc` (section 12): memory that runs out empties NetSurf's caches and shows the bar. A
  runtime is capped (`JS_SetMemoryLimit`, the setting `script-memory`, set from section 15's measurement of lastguide);
  past it the script gets QuickJS's out-of-memory error, the page stays as far as it got and the bar says "This page
  needs more memory than JavaScript may hold here (N KB)" with "Reload without JavaScript". On a machine with too
  little free memory the same bar comes before the page's scripts run (the free memory is looked at when a page's
  script thread is made): **a clear message, never a crash**, on a 4 MB machine. The time QuickJS takes to parse
  `runtime.js` at every page is measured; if it is large it is compiled once to bytecode at build time (QuickJS-ng's
  `JS_WriteObject`, read with `JS_ReadObject`) — decided by the measurement, not guessed.
- **Time.** QuickJS's interrupt handler (called every few thousand bytecodes) is the back end's deadline, with Zenix's
  limit (`script-time`, 10 s) and Esc after the first second (the status line says so; the window's keys are read
  there). A stopped page's later scripts (timers, handlers, promise jobs) stay stopped until the tab shows another page
  or "Run them again". Stop (Esc) stops a page's scripts too. The desktop never waits for the browser.
- **Hand-over, settings, keys, menus:** as revision 1 (section 14 below and the man page): `~/.config/zenith-web/
  settings` (`javascript yes|no`, `script-time`, `script-memory`), `zenith-web` hands its start to `zenith-web-js`
  with `javascript yes`, F6 hands the page over and back (`-H`, `-t N`, several URLs), cookies saved first; the two never
  hold their memory at once.
- **Storage:** `localStorage` in `~/.config/zenith-web/storage/` (mode 700), a file a site (mode 600, as the cookies),
  `local-SCHEME-HOST-PORT.json`, named in C from the page's origin; at most 512 KB a site (past it `setItem` throws
  QuotaExceededError). Written whole through a rename, a second after a change and when the page goes; a save reads
  the file first, so two tabs of a site keep each other's keys. The files go with the cookies (Clear cookies, the
  setting `cookies session`). Pages from the disk share `local-file.json`. (*verified* 2026-12-25; until then nothing
  was kept: audit desktop2-04, `zenix/zjsstore.c`, patch 0048.) `sessionStorage` in memory, a page's own.
- **Step 4: canvas 2D and Web Audio** (the cracktro; built 2026-12-18 as docs/d90-modern-web.md sections 7-14 say). Canvas: netsurf-switch's `qjs_canvas.c` and
  its `html/canvas.c` draw into an ARGB bitmap (paths, fills, `drawImage`, `getImageData`), which Zenith shows as any
  picture (`dpy_image_argb`, uploaded when changed; at most one upload a frame, timed by `requestAnimationFrame` from
  the program's loop at the display's frame rate). Web Audio: a minimal `AudioContext` (a `ScriptProcessorNode` and
  `AudioBuffer`s, what a .mod player in JavaScript uses) mixed in the program and played through the sound server
  (D78's stream, 8-bit Paula or 16-bit at the card's rate), the JavaScript side filling buffers ahead. A 68020 will not
  keep a JavaScript .mod player and a CRT effect at full rate: step 4 measures what does, on the 060 and the PiStorm.
- **Asm:** none unless profiling on a 68020 shows a hot loop (QuickJS's interpreter loop is the candidate); no guess.
- **Tests.** The PC (`tools/browser-host-test.sh`, the headless front end built a second time with QuickJS and the
  patched core, ASan and UBSan): `document.write`, the DOM, a timer and a click handler (now drawn after the load:
  the re-layout), a form checked by its script, the time limit, Esc, the memory cap, `<noscript>` without JavaScript;
  then copies of salary, the droppoint.se login page and lastguide (their files fetched with curl at the run into the
  test's folder, never committed: the partner's code), each checked from its drawing (salary's form and numbers,
  droppoint's login fields, lastguide's first screen). FS-UAE (`tools/browser-test.sh`, fast mode): step 2's path with
  Aminet's front page, a search and a readme (copies fetched at the run), the script pages, the three sites from the
  PC's server, the hand-over both ways, the setting; the memory at start, after a typical page and after lastguide;
  screenshots `zwebjs-*.png`. A second boot with a 4 MB-class memory shows the message, not a crash. A live run
  against the real sites is optional (the emulator may have no internet); nothing is logged in to or sent there.

**Revision 1's facts (Duktape, upstream unchanged; built, measured, then replaced):** two programs and the hand-over
worked in FS-UAE (zenith-web 1,135,152 bytes, zenith-web-js 2,160,624; at the start of a page 3.4 MB held, Duktape's heap
422 KB); scripts while a page loads (`document.write`, `textContent`, `innerHTML`) were drawn, timers and handlers ran
but their changes showed only in the title and form fields; the time limit and Esc stopped a runaway loop; Duktape's
allocator through the wrapped `malloc` with a cap worked. NetSurf's error path frees a half-made object and fails when
its heap cannot even make a page's prototypes (`dukky_node___fini` of a null node): the reason a cap must sit above
what a page needs to start.

## 15. As built (step 3)

Built 2026-12-17 on branch `d84-webjs` as section 14 (revision 2) says; *measured* with this branch's build, in FS-UAE
(an A1200 with a cycle-exact 68020, run in fast mode: the emulated time is a stock 68020's, so the times below are what
a 14 MHz 68EC020 takes; still an emulator, not a real machine) and on the PC (64-bit, ASan).

**What works.** `zenith-web-js` runs ES2023 scripts (QuickJS-ng 0.17.0 then, 0.19.0 since 2026-12-25: section 21) through netsurf-switch's back end on NetSurf
3.11 with Zenix's four patches: `document.write` while a page is parsed, the DOM (`getElementById`, `textContent`,
`innerHTML`, `className` ...), timers, click handlers, `location.href`, module scripts, and **pages drawn again after a
script changes them** (patch 0001: a timer's and a click's changes are on the screen, `zwebjs-js.png`,
`zwebjs-click.png`). The partner's sites as copies from the test's server: lastguide (React) draws its first screen
(on the PC; on a 68020 see below), salary its login view, droppoint.se its login form; Aminet's front page, a search
and a readme show in both programs. F6 hands the page to the other program and back (the window keeps its place),
Shift+F6 keeps "Always use JavaScript" in the settings and the next start of Web follows it; a runaway loop is stopped
by the time limit and by Esc with the bar saying so; a runtime is held to `script-memory`; with too little memory a
page's scripts are not started and the bar says so, and F6 refuses to switch when zenith-web-js would not fit.

**Sizes** (68k, -Os; zenith-web before step 3: main's build of 2026-12-17):

| | zenith-web before | zenith-web now | zenith-web-js |
|---|---|---|---|
| on disk (ZEXL file) | 1,132,564 | 1,139,748 | 1,923,568 (902,145 gzip -9: the package) |
| code / read-only data / data / BSS | 785,826 / 206,416 / 29,016 / 250,460 | 791,150 / 207,290 / 29,024 / 250,484 | 1,297,438 / 301,832 / 163,484 / 251,206 |
| the image and its BSS in memory | 1,271,720 | 1,277,948 | 2,013,960 |
| the stack | 128 KB | 128 KB | 320 KB (QuickJS's 160 KB and a layout on top) |

zenith-web grew by 7.2 KB: the four core patches 3.1 KB (the twelve changed core files 72,903 -> 76,001 bytes with the
new rebuild.c), the JavaScript menu, settings and hand-over 4.1 KB. zenith-web-js's own parts: QuickJS-ng 535 KB
(quickjs.c 452 KB, libunicode 54 KB, libregexp 22 KB, dtoa 7 KB), the back end 183 KB (qjs_dom.c 162 KB with
runtime.js's 134 KB of JavaScript, qjs_native.c 11 KB, qjs_module.c 8 KB), zjs.c 1.5 KB.

**Memory and time on a 68020** (`-v`: the program's memory as the kernel counts it, the QuickJS runtimes' own count;
the time from a page's start to its end, emulated 68020 time; FS-UAE with 8 MB of fast RAM and 16 MB on Zorro III,
the sites with 64 MB):

| when | zenith-web | zenith-web-js |
|---|---|---|
| at the start | 1,533 KB | 2,436 KB (QuickJS 0 KB) |
| with its window | 1,681 KB | 2,688 KB (36 KB) |
| welcome.html (no scripts of its own) | 2,497 KB, 8.6 s | 6,293 KB (763 KB), 33.0 s with runtime.js's bytecode from the cache; 53.6 s compiling it |
| js.html (the script test page; the first page of a start) | 2,738 KB, 17.0 s | 4,385 KB (875 KB), 99.6 s (runtime.js compiled, its 101 KB of bytecode written) |
| js.html again (bytecode in memory) | | 35.6 s |
| jsheavy.html (1,000 objects, JSON, a regular expression, 100 rows made in the DOM) | | 10,205 KB (2,171 KB), 73.6 s |
| lastguide (React, a 525 KB module, 686 KB of CSS; 64 MB machine) | | 14,301-17,967 KB (4,138-4,145 KB at its end), 574-641 s, of which 254 s compiling the module |

On the PC (64-bit, so larger) lastguide's runtime peaked at 6.0 MB and held 4.2 MB once React had drawn its first
screen; salary 1.4 MB, droppoint.se's login 1.2 MB, a plain page 0.9 MB. **A stock A1200 with 4 MB of fast RAM cannot
run zenith-web-js** (its image, stack and first page take about 6 MB; zenith-web itself wants 8 MB, section 11): it
fails cleanly there (below). **zenith-web-js is a 68060 / PiStorm program**: on a 68020 small scripts work but every
page costs about 25 s more than without JavaScript (runtime.js's start), and a React app takes minutes.

**The small machine.** The browser test's second boot (8 MB of fast RAM with the pretend card's 2.5 MB in it: about
1.5 MB free with Zenith running, a 4 MB A1200's state) checks that JavaScript fails cleanly: F6 in zenith-web says
"JavaScript needs about N KB of memory; M KB would be free" and nothing closes; zenith-web-js started there either
cannot be loaded (the kernel refuses the program) or shows its page without scripts with the bar "Too little memory
for this page's scripts". No crash.

**The patches** (ports/netsurf/patches, applied by tools/netsurf-vendor.sh to the pinned copy; each one's head says
what, why and from where): 0001 live re-layout (225 lines changed), 0002 module scripts (77), 0003 form events (53),
0004 the QuickJS back end on 3.11 and Zenix's hold on scripts (232). The vendor script, run again on the three
archives, gives the committed tree byte for byte (checked).

**Found on the way:**
- **NetSurf 3.11 builds its boxes once** (section 14): every scripted site of the partner's needed re-layout, which
  is a core patch; Duktape (revision 1) could not parse their scripts at all.
- **QuickJS compiles a script without interrupting it**: lastguide's 525 KB module compiled for 254 s on the 68020
  with no chance to stop it, and the time limit (which counted from before the compile) then stopped React before
  it ran. A script's time now counts from its first interrupt; the compile is said with `-v`.
- **runtime.js at every page** (netsurf-switch compiles its 134 KB of JavaScript into each new page) cost ~45 s a
  page on the 68020: compiled once now, the bytecode kept in memory and in `~/.cache/zenith-web` (QuickJS-ng's bytecode
  is the machine's own: made on the Amiga, never on the PC). The first page of the first start still pays.
- **Typing rebuilt the page** (patch 0001's hook saw the user's typing as a script's change): the field lost its
  caret after the first key. The typing's DOM update is marked as a sync now (patch 0003), keeping an outer sync's
  mark (else a script's `value =` recursed until the stack ran out: caught by ASan on the PC).
- **Half-clear CSS colours were drawn solid** (zplot.c dropped NetSurf's alpha: salary's `rgba(0,0,0,0.5)` overlay
  was a black block), and **the kit's info bar cut long text without "…"** (ztw.c, every program's bar).
- The hand-over keeps the window where it was (`-at X Y`, as other Zenith programs take it), and the bar's word about
  a page's scripts goes when the tab loads another page.
- Test traps: the screenshots filled the 96 MB test image (320 MB now); ztgallery's pretend card cannot be made under
  an emulated 68030/040/060's MMU protection, so the sites run on the 68020 with a 600 s script time; ztgallery waits
  for a page's own colour at a place of the screen (`waitpixel`: it cannot read another program's window title in a
  Zenith session) where a 68020's times vary.

**Not done in step 3 (left):**
- **Speed on a 68020:** zenith-web-js is a 68060 / PiStorm program. A profile of QuickJS on a real 68020 (the
  interpreter loop, soft-float numbers) comes before any assembler; none was written (section 14: no guessing).
- **Aminet's front page needs about 11 MB** (235 KB of HTML, ~1,000 table rows, 163,000 blocks; NetSurf on a 32-bit
  PC: 9.9 MB, of which the boxes 4.4 MB, DOM text 1.0 MB, attributes 0.6 MB). It failed on every machine until
  2026-12-17 (the allocator's heap topped out near 13 MB, and a shrinking `realloc` kept NetSurf's 64 KB fetch buffers:
  29.9 MB in use), fixed in user/zmalloc.c (commits 37d90ae5, 2510f5a1, f4132711, 114efa26; docs/d27-c-library.md).
  With 64 MB it shows in 398 s on a 68020 (16.9 MB held). On the test's 24 MB machine with the desktop it can still run
  out (a 64 KB request refused with 3.4 MB free: the 16 regions are used up in ever smaller chunks), and the bar says
  so; an 8 MB machine cannot hold it. `-v` now says each page's bytes in use,
  and a measuring build (`ZWEB_MEMPROF=1`, zmem.c) says the live bytes of the 40 biggest callers.
- A rebuild keeps iframes' first layout (a page with iframes is not laid out again); no `<audio>`/`<video>`; canvas and
  Web Audio came with step 4 (docs/d90-modern-web.md); `getComputedStyle` has no transform/pointer-events; `matchMedia` knows
  width, screen and the light scheme only.
- Keys and clicks made while a script runs longer than 2 s are dropped (only Esc and the close gadget are looked for):
  the kit has no way to put an event back. (Two items once open here are fixed in section 16.)
- lastguide and salary need their servers' APIs (PHP on one.com) to be used past their first screen; the test serves
  copies of their pages only, and nothing is sent to the real sites.

## 16. Step 3, the second round (2026-12-17)

What the main session asked after the first report, each *verified* on the PC (`tools/browser-host-test.sh`) and in
FS-UAE (`tools/browser-test.sh`, 68020):

- **Esc in a running script.** It worked all along: the test pressed Esc too late. ztgallery's `sleep` counts ticks
  (1/100 s), so the step's "sleep 5000" waited 50 s, long after the 10 s limit had stopped the loop (found by logging
  every process's state and CPU ticks from inside the running script: the display server and ztgallery ran, nothing
  was starved). The step now presses Esc 4 s after the page is drawn. The close gadget is looked for too: it stops the
  script and ends the program. Events are read from the display's ring without waiting (`zweb_js_running`), from a
  script's second second on.
- **A title a script sets.** NetSurf 3.11 keeps a new `<title>` in the content (`content__set_title`) but tells the
  window only when the page is laid out again; jsform.html changes only its title and a form field, so whether the
  title showed depended on whether something else asked for a layout. The front end now compares each tab's title with
  the content's after every pass with JavaScript and passes a change on (zweb.c `js_events`).
- **Salary's login box** sat at the top left: its overlay is `position: fixed; top/right/bottom/left: 0; display:
  flex; justify-content: center; align-items: center`. NetSurf 3.11's flex layout has no `justify-content` (only auto
  margins share free space), and an absolutely placed flex box got its height from top and bottom only after its
  items were placed, so `align-items: center` had no room. Patch 0005 adds both (layout_flex.c, layout.c). On the PC
  the box is centred both ways in an 800x600 window.
- **DropPoint's icon button.** Lucide makes its icons as inline `<svg>` from script; 3.11 makes no boxes for SVG.
  Patch 0006 adds a hook for elements box_special.c does not know; zenith-web-js's zsvg.c takes `<svg>` there and
  writes it out as a data:image/svg+xml picture (an attribute "currentColor" as the element's text colour), drawn by
  NetSurf's SVG handler with libsvgtiny (3.11's release, MIT; its colour table made by the vendor script instead of
  gperf). Zenix does not build libdom's XML parser, so libsvgtiny reads the picture with the HTML parser (patch 0006,
  `SVGTINY_HUBBUB`). zplot.c draws paths (moves, lines, curves in 8 steps; filled pieces of up to 64 corners and
  strokes). `<img src="x.svg">` works in zenith-web-js too. Not drawn: gradients past their first colour, stroke ends
  and joins, clip paths, filters, SVG text styles.

**Sizes** (68k): zenith-web 1,141,552 bytes on disk (+1.8 KB: patch 0005, the path plotter, the hook's pointer);
zenith-web-js 1,969,608 (+46 KB: libsvgtiny 30 KB, zsvg.c 2.2 KB, NetSurf's svg.c 1.5 KB, the rest the C library's
maths that SVG's arcs call). An icon costs its picture's text and a small content.

**Also found:** mkzexe's a5 check read the jump table of the C library's `gai_strerror` (user/zsock.c) as an
instruction once zenith-web-js's code moved (a false alarm that could stop any ZEXL program's build); that function is
built without a jump table now. ztgallery's `sleep` is in ticks: every "sleep" in tools/browser-check.py is 1/100 s.

**The PiStorm hang (patch 0007, 2026-12-17).** zenith-web-js never drew a page on the partner's PiStorm and spun
(ready, Esc and the close gadget ignored), while every test passed. Found with diagnostic builds run there: it hung in
QuickJS-ng's JS_NewContext, in find_own_property's walk of a new shape's property table. hash_atom computes the index
as `(atom * 0x61C88647) >> (1 + clz(mask + 1))`, compiled as `muls.l #0x61C88647,Dm` and `lsr.l Dn,Dm`; Emu68's JIT
keeps the product's upper 32 bits in its host register and its `lsr.l Dn` shifts them in: index 311 (the 64-bit
product shifted) for a 16-entry table instead of 7, and the walk followed leftover text past the table for ever (in
FS-UAE the result is right, and fresh memory is zeros anyway). Patch 0007 masks the three such indexes in QuickJS to
their tables' sizes (hash_atom, get_shape_hash; the compiler's variable table written with a left shift): the same
results on a correct CPU. tools/browser-jsstart-test.sh starts zenith-web-js with no address (its welcome page; no
test opened it before) on a 68020 and on a 68040 with its FPU and 1 GB, and checks in the built program that every
right shift of such a hash is masked, which FS-UAE alone cannot catch. The fault is Emu68's: any program with a 32-bit
multiply followed by a right shift by a register count can meet it (knowledge base `amiga/emu68-*`).


## 17. Logins by script (2026-12-18)

On the partner's PiStorm the logins of salary, lastguide and droppoint.se failed in zenith-web-js: salary's page came
back with empty fields (the `-v` log: the page's own address loaded again, a native submission). Each site's login
was rebuilt on the PC from copies of its front end and its own PHP back end against a throwaway database with fake
users (never on the live sites), with the headless front end of `tools/browser-host-test.sh` now speaking HTTP through
zenith-web's own fetcher (`fetch_http.c`; `tools/host/net/usys.h` stands in for Zenix's connect helper) and a user's
steps (`STEPS`: click, type, Return). *Verified* there; the causes, each fixed in patch 0008 or in Zenix's own files:

- **An assigned `onsubmit` was never called** (salary: `form.onsubmit = async (e) => { e.preventDefault(); ... }`).
  The back end gives a node a libdom listener only for `addEventListener` and `on...` attributes; a property was a
  plain value nobody read, so the form went out natively. Nodes now have `on<type>` accessors (runtime.js) that
  register the type with libdom (qjs_dom.c's `__ns_listen`, taken away from the page).
- **Every listener on an event's target ran twice** (droppoint.se's and lastguide's logins were posted twice):
  libdom 3.11's dispatch put the target in its own list of ancestors, so its listeners ran in the target phase and
  again while bubbling. And an event made without bubbles bubbled. Both fixed in libdom's node.c.
- **A form a script made had no form owner** (lastguide: React makes its form with createElement and appendChild).
  The parser sets the owner only for what it parses, and the page's forms were gathered once, at its conversion:
  the button and Return did nothing. A control now belongs to the `<form>` around it, and a form made later joins the
  page's forms (forms.c, box_special.c).
- **React's controlled fields fired input at each other for ever:** a script's `value = ...` (and a new widget's
  first text) went through the widget's "text modified" message, which patch 0003 turned into an input event. Input is
  fired now only for the user's own typing (box_textarea.c).
- **A disabled button** (lastguide's, until both fields have text) was still clicked and Return still sent the form
  natively; now a disabled control is not clicked, and Return sends nothing while the form's default button is
  disabled (HTML's implicit submission; the `disabled` attribute read when it is used: a script changes it).
- **`new DocumentFragment()` threw "Illegal constructor"** and stopped lastguide's app after the login (Radix's
  Select); it and `new Comment()` make nodes now.
- **The fetcher** (fetch_http.c) sent its own `Content-Type` and `Accept` as well as a script's (two Content-Type
  headers: some servers refuse or misread the body); a script's own header now replaces the default. A 401 without
  `WWW-Authenticate` (a site's JSON "not logged in") failed the script's fetch as a login request; it is an answer
  like any other now (salary and lastguide ask "who is logged in?" that way at every start).
- **A cookie with a Path on a server's non-default port** was filed under port 0 and never sent back (urldb.c); found
  by the test's server, which runs on a free port (the real sites use 443, where it worked).

**Tests** (`tools/browser-host-test.sh`, generic pages and a pretend site, `tools/browser-login-server.py`, no site
code): an onsubmit property's login with Return and with a click; a submit listener posting FormData and going on with
`location.replace`; a React-style form made by script (root listeners, controlled fields, a disabled button,
`new DocumentFragment()`, a Path cookie with SameSite=Strict); a wrong password's 401 reaching fetch. Each checks from
the server's log that the login was posted once with one Content-Type, never also sent natively, and that the session
cookie came back, and from the drawing that the user's name is shown.

**Sizes** (68k): zenith-web 1,146,136 -> 1,147,612 bytes (+1.4 KB: the core's parts of patch 0008, the fetcher's
header check and the key rule), zenith-web-js 1,972,532 -> 1,975,712 (+3.1 KB).

**On the PC the stack limit** (`ZJS_STACK`, 160 KB below where a page's runtime was made) was too small for React's
click handling under AddressSanitizer, whose frames are several times a 68k's: the headless front end sets 1 MB
(`ZJS_STACK` in its environment, KB). **On a 68020 (FS-UAE) 160 KB is plenty** (*measured*): lastguide's load, its
React click and input handlers and its login used 53 KB of zenith-web-js's 320 KB stack at the deepest (droppoint.se
15 KB), and no script met QuickJS's "Maximum call stack size exceeded". `-v` now says a script's console text
(`js console: ...`: such an error shows there as "event handler error"; patch 0008's `qjs_platform_console`), and the
stack's deepest use for zenith-web-js too (zmem.c looked for its guard only 256 KB down; its stack is 320 KB).

**The second round, from FS-UAE (68020):** salary logged in there at once, droppoint.se's fields took no keys:
- **NetSurf hides the caret at every reformat** (browser_window.c, `CONTENT_MSG_REFORMAT`: "hide, don't remove") and
  nothing shows it again until the field's text changes; zenith-web sent keys to the page only while a caret was
  shown. droppoint.se changes its page when a field is clicked (a re-layout), so the field kept the focus but lost the
  keys. zweb.c now also sends them while the caret is only hidden (`browser_window_get_editor_flags`:
  `BW_EDITOR_CAN_PASTE`). The headless front end follows the same rule now (it used to send keys regardless, which is
  why the PC passed), and jsformdata.html changes its page at every click.

**In FS-UAE (68020, fast mode), all three logins** (*verified* 2026-12-18; the sites' copies served from the PC with
their own PHP and a throwaway database, fake users; a one-off run, not part of the tests: the partner's code stays out
of the repository): salary logged in by Return and drew its overview with the numbers; droppoint.se posted its form
by script once and went on to index.php ("Welcome back, ..."); lastguide posted its login (one POST, 200) after its
React fields were typed into, then its app's first render passed the 10 s script limit on the 68020 (a 68020 takes
minutes for lastguide anyway: section 15; the PiStorm is the machine for it). After both rounds: `tools/browser-host-test.sh` 86 PASS,
`tools/browser-test.sh` (FS-UAE, all its boots) 115 PASS.

## 18. A month summary, new windows and printing (2026-12-18)

The partner's salary tracker in zenith-web-js on the PiStorm, logged in (section 17), showed three faults. Each pattern
is copied with made-up figures into `tools/tests/browser/jsreport.html` (no site code or data in the repository);
Zenix patch 0013 and the front end's `zpopup.c` fix them.

- **The month summary stacked, label run into number ("GROSS39,975.3").** Two causes. The grid
  (`display: grid; grid-template-columns: repeat(auto-fit, minmax(100px, 1fr)); gap`) was NetSurf 3.11's block until
  D90 (since D90 zenith-web-js rewrites a grid as a wrapping flex row, `zcssvar.c`: four columns now). The label: each
  stat is `display: flex; flex-direction: column` holding a `<span>` and a `<strong>`, and NetSurf 3.11 blockifies
  only inline-block and inline-flex children of a flex box (box_construct.c), so both inlines went into one anonymous
  run of text, one flex item. CSS blockifies every child of a flex box: patch 0013 makes an inline element a block
  there, each its own flex item, so the column puts the label above the number. This one is in the core:
  zenith-web gets it too (its grid stays a block: one stat under the other, each label above its number).
- **Badges and small buttons cut at top and bottom: fixed in section 19 (D93)**; the cause, found by reading:
  the copy's badge (`font-size: 0.7rem; padding: 2px 6px`) and button (`padding: 0.2rem 0.5rem`) paint whole on the
  PC (every fill and text inside NetSurf's clip, checked) and in FS-UAE at 1x (zwjs-report.png), also when the
  script builds them with innerHTML as the site does. What differs on the PiStorm is the screen: the kit scales
  itself by the screen's width (`zt_autoscale`: 1.5x above 1440 pixels, 2x above 2048), and zplot.c's `font_for`
  multiplies the page's font sizes by that scale while NetSurf lays the page out at 1x (its `scale` option stays
  100): an 11 px badge is drawn with an 18 px font in a line box of 14 px plus 2 px padding, so the text reaches past
  its background and the clip of the line, at the top and the bottom. The fix is the page drawn at the kit's
  scale as a whole: NetSurf's `scale` option (browser_window.c takes it for every new window, and handles the mouse,
  extents and redraw at that scale) set to the kit's, and `font_for` no longer scaling (NetSurf passes the scaled
  size when it draws); a fragment's scroll position (unscaled in 3.11's `frag_scroll`) needs zweb.c's `set_scroll`
  to scale it. Not done in this round: it changes every page on a big screen and needs an FS-UAE run at 1.5x and the
  partner's eye.
- **The PDF button did nothing.** Its script (`event.stopPropagation(); printMonth(id)`: an awaited fetch, then
  `w = window.open('', '_blank'); w.document.write(html); w.document.close(); w.print()`) stopped at
  `w.document`: runtime.js's `window.open` returned null. Now `window.open('')` (or `about:blank`) returns a window
  whose `document.write`/`writeln`/`open`/`close` collect the HTML; `close()` (or `print()` first) hands it to the
  front end (`__ns.openPage`), which writes it to `~/.cache/zenith-web/window-N.html` (N 1 to 8, in turn) and opens
  that in a **new tab** from the scheduler, after the script has returned (never a browser window made inside a
  running script). A new tab, not a second window: zenith-web is one window with tabs (section 12), and the page
  that opened it stays in its own tab, so Back is not needed; Ctrl+W goes back to it. A file, not a `data:` URL:
  the address, the history file and `-v` would carry the whole page otherwise. `window.open(url, '_blank')` opens the
  address in a new tab (`__ns.openURL`); `_self`/`_top`/`_parent` go there in the same tab as before.
  **print()** (the new window's or the page's own): Zenix has no printing, so `__ns.savePage` saves the page as
  `~/Documents/TITLE.html` (`~` without a Documents folder; the title's letters, digits, `.` `_` and UTF-8 letters,
  anything else one `-`; `TITLE-1.html` and on when taken, `O_EXCL`: never over a file) and the window's bar says
  where ("Zenix cannot print: the page is saved as ~/Report-March-m3.html"), as downloads do. No PDF writer.

**Changed 2026-12-25** (audit desktop2-12, patch 0049, *verified* on the PC): `print()` writes nothing by itself. The
bar asks "No printing here: save HOST's page as ~/Documents/NAME.html?" (Save, No), once for each key or click of the
user's however often a script calls it (30 calls in a loop left 30 files). What is saved is still the page as the
script has made it (`outerHTML`), not NetSurf's copy of the source: a report made by a script would be empty there.
The page written into `window.open('')` is shown as `window:N` by a small fetcher in `zpopup.c`, no longer as a
`file:` page: it has the origin, the base address and the script rule of the page that wrote it (`html_opener_hook`),
as in other browsers. Its text still waits in `~/.cache/zenith-web/window-1.html` to `-8.html` (now mode 600), removed
when the browser ends.

**Tests.** `tools/browser-host-test.sh` (122 PASS; the host's front end now says NetSurf's clips with `CLIPS=1`, and
`open`/`bar` lines): the four stats in one row, each label above its number (also without JavaScript), the badge's
and the button's fills and texts inside their clips, the click not passed to the header, the new tab's page, the
saved file whole, a second print beside the first, the written page drawn. `tools/browser-test.sh` (FS-UAE, 68020)
opens jsreport.html, clicks PDF, waits for the new tab, closes it: the screenshots zwjs-report*.png.

**Sizes** (68k files): zenith-web 1,151,772 -> 1,151,776 bytes (+4), zenith-web-js 2,102,740 -> 2,108,052 (+5.2 KB:
runtime.js's window and print, zpopup.c).

## 19. The page at the desktop's scale (D93, 2026-12-18)

The partner's PiStorm desktop is 1600 x 1200, so the kit runs at 1.5x (`zt_autoscale`); section 18's cut badges came
from page fonts drawn at 1.5x in a page laid out and drawn at 1x. Now the page is scaled as a whole, NetSurf's way:

- zweb.c sets NetSurf's `scale` option to the desktop's (`zt_th.q * 50`: 100, 150 or 200 percent); every browser
  window takes it when made (browser_window.c), and NetSurf lays the page out in CSS pixels (the window's width
  divided by the scale) and draws boxes, borders, text and pictures at the scale; it divides the mouse's places and
  scales the caret itself.
- zplot.c's `font_for` no longer multiplies by the desktop's scale: NetSurf hands the drawing the size times the
  scale. The layout's measuring (`width`, `position`, `split`) uses the same font the drawing will use (the size
  times the scale) and divides its widths by the scale, rounded up: what is measured is what is drawn, and one set of
  fonts serves both (measuring at 1x sizes and drawing at 1.5x ones needed twice the fonts, past the browser's six:
  the first 1.5x run in FS-UAE drew a heading's "Formulär" with gaps around the "ä").
- Zenix patch 0014: 3.11 passed a fragment's place (`#name`), the history's place and a content's own scroll request
  to the front end in CSS pixels while its scroll offsets are the drawn page's: multiplied by the scale now
  (`browser_window_set_scroll_content`); the history keeps its place divided by the scale; a script's
  scrollX/scrollY and scrollTo() are CSS pixels both ways. Pictures are scaled by zplot.c's upload as before.
- Both programs: zenith-web and zenith-web-js share zweb.c, zplot.c and the core.

**Tests.** `tools/browser-host-test.sh` 130 PASS: the report page at 1.5x (`SCALE=150`, a 1200-pixel window: 800 CSS
pixels) has every fill and text at 1.5 times its 1x place and size, the badge and the button inside their clips,
the PDF button hit by a click at its drawn place; the script form's field clicked at 1.5 times its place, typed into
and sent; a 48 x 48 picture drawn 72 x 72. `tools/browser-test.sh` gains `ZWEB_ONLY=scale` (FS-UAE, 68020, the user's
settings "scale 1.5"): the form typed into and sent, the picture, the report page and its PDF button by clicks at the
drawn places, screenshots zwjs-s15-*.png: 7 PASS (*verified* 2026-12-18); the JS part at 1x (`ZWEB_ONLY=js`): 48 PASS.
Form controls' own text (a field's "ab") is drawn by NetSurf's form code at its own size and looks small beside
1.5x body text; not changed.

**Sizes** (68k files): zenith-web 1,151,776 -> 1,152,364 bytes (+588), zenith-web-js 2,107,356 -> 2,108,180 (+824).

## 20. Rendering like Firefox (D94, 2026-12-18)

Measured against Firefox page by page with a harness of its own, and the first gaps fixed (the text size, the
default style sheet, units, flex, line heights, placeholders, gradients): docs/d94-render.md. The note above that
form controls' text looks small at 1.5x was the text size: every text was drawn 13.5 % small (section 3 there).

## 21. Limits against hostile pages (the audit of 2026-12-24)

- **One page's size** (desktop2-05, patch 0050): 370 KB of gzip became 64 MB in memory. `content/fetch.c` counts what a
  fetch hands on, unpacked, and ends it past the setting `page-max` (auto: a quarter of the fast RAM free at the start,
  2 MB at least, 32 MB at most) with "it is larger than N KB, the most the setting page-max allows" on the error page.
  It holds for whatever asks: a page, a picture, a style sheet, a script's `fetch()` and its modules. A download has no
  limit, packed or not: `fetch_http.c` hands on the first bytes of a packed body alone and the rest at its next poll,
  when NetSurf has said whether it is one (28 KB of gzip can be 8 MB, unpacked in one go before). *verified* on the PC.
- **Nesting** (desktop2-02, -03, -11, -15, patches 0047 and 0051). The stack is 128 KB. Boxes: 120 inside each other,
  deeper contents left out; drawn, a box is 744 bytes (`html_redraw_box` 584, `html_redraw_box_children` 88, their
  arguments), laid out at most 560 (a grid in a grid; 900 before 0051 split `layout_flex`), both from gcc's
  `-fstack-usage` and the code: 89 KB at the limit. *Verified* in FS-UAE (68020): the deep test page with grids and flex
  boxes nested past the limit takes 82,552 of the 130,172 bytes at the deepest. The document's own tree has no such limit when a script makes it,
  so nothing calls itself once a level of it: libdom lets a subtree go, clones it and collects its text by loops,
  and so does the back end's `getElementsByTagName`. The HTML parser makes the 513th open element its neighbour's
  sibling, as Firefox and Chrome do. A script that reads a box's place has the page laid out on the script's stack:
  only with 16 KB and 640 bytes for each of the page's nested boxes left (`box_nest`; an ordinary page's 25 boxes need
  32 KB, less than the 48 KB asked before; a page at the limit 91 KB), else it reads the last layout's places.
- **Cookies for everybody** (desktop2-07, patch 0052). Without libnspsl (636 KB, section 3) `evil.co.uk` could set a
  cookie for every `.co.uk` site. `urldb.c` refuses such a domain by a table of 1 KB: `co`, `com`, `org`, `net`, `ac`,
  `gov` and their kind under any country's two letters, and the national and hosting names met most (`github.io`,
  `netlify.app`, `blogspot.*` ...), each checked against publicsuffix.org's list. What the table lacks is still
  taken. Two letters under a country are not refused by rule: `dn.se` is a site.
- **Small ones** (desktop2-09, -10). A name's lookup stopped by the user frees its place, so the next try asks netd again
  (it waited 25 s and failed); the keyring's password for a web login goes to a host by itself once, the last 16 hosts
  remembered in a ring (the 17th was tried for ever).
- **Frames, timers, slow servers** (desktop2-13, patch 0053, `zjs.c`, `fetch_http.c`): the numbers and what is left
  without a limit are in docs/limits.md, "The browser". `script-memory` holds a page's and its frames' scripts
  together (each frame had it whole).
- **QuickJS-ng 0.19.0** (desktop2-08, 2026-12-25; 0.17.0 before). 0.18 and 0.19 fix memory errors a script can reach
  (contexts made without memory, WeakMap, JSON, RegExp, Array.find after an interrupt, typed arrays), and seed the
  hash tables per run. Zenix's patches carried over: of 67 changes four had to be done by hand. New for them: the
  collector's object list has a hash of its own, masked as the others (0007: Emu68); 0040's own opcode for
  `obj[key] = val` is gone, since the engine converts the key once by itself now (after the value, as the language has
  it); the interrupt handler and `JS_LoadModule` changed (0054). An out-of-memory error can no longer be caught by the
  script. The seeds come from the clock (Zenix's build has no other source in the engine). On a 32-bit PC nine small
  loops ran as fast as before, within 5 %.
