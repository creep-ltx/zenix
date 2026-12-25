# D119: external rendering for Zenith Web (design note)

Revision 1, 2026-12-20, branch `d119-remote-render`. The partner's words (docs/decisions.md 2026-12-20, "external
rendering for Zenith Web"): a setting in Zenith Web, "external rendering": a small render server renders the page on
a fast machine, the Amiga only shows the result and sends the input back; native rendering stays the default, external
rendering is optional and can be chosen per site; the server runs on Linux first, then Windows, macOS and as a Docker
image; several servers can be listed and the browser picks the quickest by itself, or a default and a backup. Facts
marked *read* come from this branch's code (main at `ecc68a2b`) or the named projects' pages; figures marked
*measured* name their test; the rest is *proposed* (estimates, to be measured in the build steps of section 12).

## 1. In plain words

- **What it is.** A PC (or the NAS) runs a small program, the **render server** (`zenith-render`). It runs a real
  Firefox without a window. When Zenith Web shows a page "externally", Firefox on the PC loads and draws the page,
  with all its JavaScript, fonts and video players' frames; the server sends the Amiga only **the parts of the picture
  that changed**, packed in a form a 68020 unpacks with almost no work. Clicks, the wheel and keys go back to Firefox.
- **What the user sees.** The same Zenith Web window: the address field, Back, Forward, Reload, the status line, the
  bookmarks and the history. Links light up and show their address under the pointer at once (the server sends a map
  of the links with each picture), and typing into a text field happens on the Amiga, letter by letter, without
  waiting for the network; the text goes to the page when you press Return or leave the field.
- **When it is used.** Settings, page "Rendering": *On this Amiga* (the default: nothing changes, nothing more is
  loaded), *On a render server for the sites in the list*, or *On a render server for every site*. The menu
  Page > "Render this site externally" adds or removes the site shown from the list, as Firefox's site permissions do.
- **Several servers.** The list holds any number of servers (the PC, the NAS, ...), each with its password (a token).
  Zenith Web asks each one "are you there?" and takes the quickest (the shortest round trip), or, if the user prefers,
  the first one that answers in the list's order (a default and its backups). If the server goes away, the next one
  takes over; if none answers, the bar says so and offers to show the page natively.
- **Why it matters on the Amiga.** The native browser is about 1.1 MB of program and wants 8 MB of fast RAM for
  modern pages; it needs a graphics card's deep screen. The external viewer is a small program of its own
  (about 40 KB, about 150 KB of memory with its buffers) that also runs on the chipset's own screen. So a stock A1200
  with 4 MB of fast RAM and a network card shows every modern site, scripts and all, as Firefox draws it.
- **What it costs.** Nothing for anyone who keeps the default: no code of it is loaded, no setting is read beyond one
  line. On the PC: Firefox and the server, about 300-600 MB of memory while a page is open.
- **What it does not do (first round).** Sound and video sound stay on the PC (silent); downloads are refused with a
  message (a later step); no encryption yet (the home network first; TLS is a later step, section 8).

## 2. Existing work first

| Project | What it does | Licence | Taken |
|---|---|---|---|
| **WRP**, Web Rendering Proxy (github.com/tenox7/wrp, Go, *read* 2026-12-20) | Drives headless Chrome through chromedp; serves an HTML page to old browsers with the page as a GIF/PNG/JPEG and an image map (ISMAP) of the links; a 216-colour web-safe palette undithered for text, dithering for photos; "slice mode" renders once and sends only the rows asked for; a K box sends typed keys; a simple-HTML mode; Up/Dn buttons page through. | Apache-2.0 | **Ideas only.** Apache-2.0 code cannot go into a GPL-2.0-only program (the FSF's list: compatible with GPL-3 only). Ideas used: the link map sent with the picture (our `S_LINKS`, so hovering is local), the different treatment of text and photos (our palette choice per rectangle, section 6), sending only the rows needed when scrolling (our strips after a `COPY`). Not taken: HTML and image maps as the client (Zenix has its own client; an image per click reloads everything), Chrome. |
| **Browservice** (github.com/ttalvitie/browservice, C++ on CEF, *read* 2026-12-20) | Runs Chromium (CEF) off screen, serves the view as JPEG/PNG to an old browser's JavaScript client over long polling; input in the image requests' URLs; several windows, pop-ups as windows, a shared clipboard, downloads confirmed on a button, uploads by a pop-up; the GUI is a plug-in ("vice plugin") so other clients can replace it. Unmaintained since its last release. | MIT | **Ideas only** (the code is C++ on Chromium's CEF; nothing fits a Go server on Firefox). Ideas used: a protocol of its own between the server and a native client (its plug-in split), the user's choice of quality traded against bandwidth (our colours and update rate settings), downloads only after the user confirms (a later step), its security point: the server must be kept up to date because it runs a full browser on the user's behalf (section 8). Not taken: the whole view sent at every change (we send changed rectangles), JPEG (too dear to decode on a 68020). |
| **VNC / RFB** (RFC 6143, *read*) | Rectangles, `CopyRect`, run-length tile codings (Hextile, ZRLE), the client asking for the next update (flow control). | (a protocol) | **Ideas:** our `COPY` is CopyRect; one frame in flight at a time, the client's acknowledgement starting the next (RFB's update request); solid rectangles as one colour. Not taken: RFB itself (a whole desktop, no links or fields, its colour maps are per connection; and Zenix's viewer would still need a browser on the far side). |
| **Opera Mini** (server-side rendering for phones, *read* from its public descriptions) | The server lays the page out, the phone draws a simplified form. | proprietary | The idea that the far side does the work and the client stays small; nothing else (a layout format would need a renderer on the Amiga again). |

**The renderer: headless Firefox through WebDriver BiDi, spoken by the server itself** (the partner: Firefox, not
Chrome). Stock Firefox has carried the WebDriver BiDi protocol (W3C) in its Remote Agent since version 119 (*read*;
the PC has Firefox 160, Debian's ESR 140 has it too). Started as `firefox --headless --remote-debugging-port=0
--profile DIR`, it prints the WebSocket address it listens on; the server connects and drives it. No geckodriver
(a separate program to install), no Playwright (it needs its own patched Firefox build, about 80 MB, and Node or
Python). What BiDi gives, and the server needs: `browsingContext.navigate`, `.reload`, `.traverseHistory`,
`.setViewport` (size and device pixel ratio: the zoom), `.captureScreenshot` (PNG of the viewport, optionally a
clip), `.handleUserPrompt` and the `userPromptOpened` event (alert, confirm, prompt), `browsingContext.load` and
navigation events; `input.performActions` (real mouse and key events: pages' scripts see them as a user's);
`script.callFunction` (the link and field maps, the scroll position, a field's value set as a user's typing would);
`browser.createUserContext` (separate cookie jars, section 8). Nothing the partner asked for needs Chromium. If a
later step finds a gap, it is reported to the main session before any other engine is considered.

**The server's language: Go**, standard library only (a small WebSocket client of its own, about 200 lines: the
standard library has none, and a module from the network would make the build depend on it). `CGO_ENABLED=0` gives
one static file each for Linux (amd64, arm64), Windows and macOS (amd64, arm64); nothing to install but Firefox.
The Docker image bundles Firefox (section 9).

## 3. One browser: where the client lives

Two shapes were weighed (the partner: one browser with settings):

- **A mode inside zenith-web.** The viewer's code would be small, but zenith-web is 1,132,564 bytes on disk (*read*:
  `build/zenith-web.zx`, 2026-12-17) and loads whole (no MMU, no paging): a stock A1200 with 4 MB would load the
  whole NetSurf engine to show pictures. zenith-web also refuses a screen without a card (`zt_rgb`, *read*: zweb.c).
- **A small program of its own, handed the pages as zenith-web hands them to zenith-web-js** (*chosen*):
  `/bin/zenith-web-remote`, in the package `zenith-web`. zenith-web's existing hand-over (*read*: zweb.c
  `ask_handover`, the addresses on the command line, `-H`, `-at X Y` the window's place, the cookies saved first,
  NetSurf ended before the other starts, so the two never hold their memory at once) carries the pages both ways:
  - `render every` in the settings: zenith-web's start hands over at once, before NetSurf or the window start (as
    `javascript yes` does), so the cost is one program load and one settings read. The desktop's launcher can start
    `zenith-web-remote` directly (the same window, the same keys), which skips even that.
  - `render sites`: a page whose host is in the list is handed over when it is opened (typed, a bookmark, or a link
    followed: zweb.c's `gw_set_url`/navigation start, the fetch stopped); in the viewer, a link to a site that is
    not in the list stays external (Firefox follows it) and the bar offers "Show it on this Amiga" (never a switch
    under the user's hands).
  - Menu Page > "Show on this Amiga" in the viewer, and Page > "Render externally" in zenith-web: the tab shown moves.
- The viewer shares the browser's files: the settings (`~/.config/zenith-web/settings`, zset.c), the keys file
  (`~/.config/zenith-web/keys`, the same actions), the bookmarks and the history (`zstore.c`'s files, written in the
  same format; the viewer appends visits). One program to the user: the title "Zenith Web" with "(external)" in the
  status line, the same menus, the same keys.
- **Compatible with JavaScript as a module of one zenith-web (a later task):** the choice external/native happens
  at zenith-web's start and at a navigation, both outside the engine; the viewer never contains JavaScript. When
  zenith-web becomes one program with a JavaScript part, the hand-over target stays `zenith-web-remote` and the
  way back stays `zenith-web` (with or without its part).

## 4. The render server (`zenith-render`)

```
zenith-render [-listen ADDR:PORT] [-token-file FILE] [-firefox PATH] [-data DIR] [-sessions N] [-v] [-version]
zenith-render -ping HOST[:PORT]          (a test: the round trip, as the browser measures it)
zenith-render -client HOST[:PORT] URL    (the PC's test client: one page, the frames counted, a PNG written)
```

- **Listen:** `0.0.0.0:8119` by default (the port is D119's number; any port may be set). The token: from
  `ZENITH_RENDER_TOKEN`, or the file `-token-file` (default `DATA/token`, made with a random token and mode 600 at the
  first start, its text printed once, so the user copies it into the Amiga's list). It refuses to start with no token
  unless it listens only on 127.0.0.1.
- **Data:** `-data` (default `$XDG_DATA_HOME/zenith-render`, `%LOCALAPPDATA%\zenith-render` on Windows,
  `~/Library/Application Support/zenith-render` on macOS, `/data` in Docker): Firefox's profile (cookies, logins
  typed on pages stay, as in a real browser) and the token. No path of a particular PC is in the program.
- **Firefox:** found on PATH, or the usual places (`C:\Program Files\Mozilla Firefox\firefox.exe`,
  `/Applications/Firefox.app/Contents/MacOS/firefox`), or `-firefox`. Started on the first session and kept while
  sessions are open (and 5 minutes after, for a quick return); its profile gets a `user.js` (no first-run pages, no
  updates, no telemetry, downloads refused, media muted, `remote.active-protocols` BiDi only).
- **Sessions:** up to `-sessions` (4) Amigas at once, each its own browsing contexts (its tabs). One Firefox serves
  them all.
- **The picture loop per session** (one goroutine): after any input, and while the page is loading, the viewport is
  captured (`captureScreenshot`, PNG, decoded by Go's `image/png`), compared with what the Amiga shows, and the
  difference sent (section 6) when the Amiga has acknowledged the previous frame; captures follow input after 30,
  120, 300 and 800 ms, then at the client's update rate while the picture keeps changing (an animation), down to
  once every 2 s when nothing changed for 5 s, and stop when nothing changed for 30 s (the rate 0 setting: only
  after input). Changes coalesce: a slow Amiga simply gets fewer frames, never a queue.

## 5. The protocol (version 1; version 2 since 2026-12-24: C_HELLO carries 16 bytes of the viewer's nonce after the proof, docs/d124-remote-full.md section 8)

One TCP connection, the Amiga's. Every message: a 4-byte length (of what follows: the type and the payload, at most
the client's `maxmsg`, and never more than 1 MB), a 1-byte type, the payload. Every number is **big-endian** (the 68k's
own order: no swapping on the Amiga). `s16`/`u16`/`u32` as named; a text is a `u16` length and that many bytes of
UTF-8; coordinates are pixels of the view (the canvas), `s16`. Unknown message types are skipped by their length
(both sides): later versions add types, never change one.

### 5.1 Before the session

| Type | Name | From | Payload |
|---|---|---|---|
| 1 | `S_HELLO` | server, at once | `u32` magic `ZWRS` 0x5A575253, `u16` version (1), `u16` flags (1: a token is needed), 16 bytes nonce (random), text: the server's name |
| 2 | `C_HELLO` | client | `u32` magic `ZWRC` 0x5A575243, `u16` version (1), `u16` flags, 32 bytes proof = HMAC-SHA256(token, nonce `"zenith-render 1"`), `u16` w, `u16` h (the view), `u8` colour mode (0 the server's palette per rectangle, 1 the client's pens), `u16` pens (mode 1: 2-256), pens x 3 bytes RGB, `u32` maxmsg (4,096-1,048,576), `u16` zoom (per cent, 30-300), `u8` update rate (frames a second at most, 0 only after input), `u8` options (1 dither photos, 2 links map, 4 fields map, 8 local typing), text: language (Accept-Language), text: the client's name |
| 3 | `S_WELCOME` | server | `u32` the session's number, `u16` flags (none yet) |
| 4 | `S_REFUSE` | server, then it closes | `u8` reason (1 wrong token, 2 version, 3 too many sessions, 4 bad hello, 5 the renderer failed), text |
| 5 | `C_PING` | client, any time (also before `C_HELLO`) | `u32` id |
| 6 | `S_PONG` | server | `u32` the same id, `u8` sessions now, `u8` sessions at most |

- **The token never crosses the network:** the client proves it knows it (HMAC-SHA256 over a fresh random nonce;
  Zenix has SHA-256 in `user/sha256.c`). A wrong proof: `S_REFUSE` and, after 3 wrong ones from an address within a
  minute, that address waits 30 s before its next hello is read.
- **Ping without the token:** a client may connect, read `S_HELLO`, send `C_PING` a few times and close. That tells
  a stranger only that a render server listens there. The browser's choice of server uses it (section 7).

### 5.2 The client's requests (after `S_WELCOME`)

| Type | Name | Payload |
|---|---|---|
| 16 | `C_OPEN` | text: the address (http: and https: only; anything else refused with `S_ERROR`) |
| 17 | `C_NAV` | `u8` 1 back, 2 forward, 3 reload, 4 stop |
| 18 | `C_SIZE` | `u16` w, `u16` h (the view's new size: the server answers with a whole frame) |
| 19 | `C_POINTER` | `u8` 1 move, 2 press, 3 release, `u8` button (0 left, 1 middle, 2 right), `u16` qualifiers (1 Shift, 2 Ctrl, 4 Alt, 8 Amiga), `s16` x, `s16` y |
| 20 | `C_SCROLL` | `s16` x, `s16` y (the pointer: what scrolls is what is under it), `s16` dx, `s16` dy (pixels) |
| 21 | `C_KEY` | `u32` key (a Unicode character, or 0x10000 + one of: 1 Return, 2 Tab, 3 Backspace, 4 Delete, 5 Esc, 6-9 Up Down Left Right, 10 Page Up, 11 Page Down, 12 Home, 13 End, 14 Insert, 15-26 F1-F12), `u16` qualifiers |
| 22 | `C_TEXT` | text typed into whatever has the page's focus (a field the map does not cover, an editor) |
| 23 | `C_FIELD` | `u16` the field's number (from `S_FIELDS`), `u8` flags (1 Return after it), text: the field's whole new value |
| 24 | `C_ACK` | `u32` the frame shown (the server may send the next) |
| 25 | `C_DIALOG` | `u8` 1 accept, 0 dismiss, text: the answer to a prompt |
| 26 | `C_ZOOM` | `u16` per cent |
| 27 | `C_REFRESH` | `s16` x, y, `u16` w, h: the client lost that part (an expose): the server sends it again |
| 28 | `C_TAB` | `u8` 1 new (text: address), 2 show (`u8` index), 3 close (`u8` index) |
| 29 | `C_BYE` | (none) |

### 5.3 The server's messages

| Type | Name | Payload |
|---|---|---|
| 32 | `S_FRAME` | `u32` id, `u16` view w, h, `u32` scroll x, `u32` scroll y, `u32` page width, `u32` page height (for the client's own scroll bar) |
| 33 | `S_FILL` | `s16` x, y, `u16` w, h, `u8` r, g, b (mode 1: r is the pen), `u8` 0 |
| 34 | `S_COPY` | `s16` source x, y, `u16` w, h, `s16` destination x, y (a scroll: the client moves what it shows) |
| 35 | `S_PIXELS` | `s16` x, y, `u16` w, h, `u8` coding (0 raw, 1 runs, section 6), `u8` 0, `u16` colours n (mode 0: 1-256 then n x 3 bytes RGB; mode 1: 0, the bytes are pens), `u32` the coded bytes' length, the bytes |
| 36 | `S_END` | `u32` id: the frame is complete (the client acknowledges with `C_ACK`) |
| 37 | `S_LINKS` | `u16` n, each: `s16` x, y, `u16` w, h, text: the address (the links visible in the view, at most 512) |
| 38 | `S_FIELDS` | `u16` n, each: `u16` number, `s16` x, y, `u16` w, h, `u8` kind (1 text, 2 password, 3 search, 4 e-mail, 5 address, 6 number, 7 several lines), `u8` flags (1 has the focus, 2 read only), `u16` most characters (0 any), `u8` the text's pixel size, 3 bytes text colour, 3 bytes background, text: the value (a password field's never sent: empty) |
| 39 | `S_STATE` | `u8` flags (1 loading, 2 back possible, 4 forward possible, 8 secure https), text: the address, text: the title |
| 40 | `S_STATUS` | text (a link's address the page shows, "Loading...", a refused download) |
| 41 | `S_DIALOG` | `u8` 1 alert, 2 confirm, 3 prompt, 4 leave the page?, text: the message, text: the prompt's default |
| 42 | `S_ERROR` | `u8` code, text (a page that could not load, a refused address) |
| 43 | `S_TABS` | `u8` n, `u8` shown, n texts: the titles |
| 44 | `S_BYE` | text: why (the server is stopping) |

- A frame is `S_FRAME`, then any number of `S_COPY`, `S_FILL`, `S_PIXELS`, then `S_END`; `S_LINKS`, `S_FIELDS` and
  `S_STATE` come between frames when they changed. **One frame in flight:** the server sends the next only after
  `C_ACK` for the last one. Anything that changed meanwhile goes into the next frame, measured against what the
  client actually shows: a slow Amiga or a slow line gets fewer frames, never a backlog, and never a wrong picture.
- `S_COPY` comes first in a frame and is the scroll: the server reads the page's new scroll position after the
  wheel, moves its own copy of the client's picture the same way, and then sends only what still differs (the new
  strip, a fixed header that stayed put, an animation).
- A `S_PIXELS` rectangle has at most `maxmsg - 32` bytes coded and at most 65,536 pixels (the client's decode
  buffer); bigger areas are split into bands.

## 6. The picture: what the 68020 has to do

**The colour modes.** The client says which one in `C_HELLO`, from its screen (`dpy_caps`):
- **Mode 0, a deep screen (a card, 15/16/24/32 bits):** each `S_PIXELS` carries its own palette of up to 256
  colours and one byte a pixel. The server counts a rectangle's colours: up to 256 are sent exactly (text, buttons,
  most of a page: anti-aliased text on one background has 20-60 colours); a photo is reduced to 256 by median cut
  (and an ordered dither when the option says so). The Amiga hands the bytes and the palette straight to the display
  server's `DPY_PIXELS` with `PIXF_PAL8` (D78, *read*: display/proto.h): no conversion in the viewer at all.
- **Mode 1, the chipset's screen (OCS/ECS/AGA, 2-256 pens):** the client sends its screen's pens (`DPY_PALETTE`,
  12-bit colours) and the server maps every pixel to them (nearest, ordered dither on photos): the bytes are pens and
  the base display server's `DPY_PIXELS` (D113, *read*: it answers on a chip screen, the planes written by the CPU,
  or the blitter's c2p on 4 planes, D114) takes them as an 8-bit picture whose palette is the pens themselves.
- 16-bit or 24-bit pixels on the wire were considered and not chosen: two or three times the bytes on a 10 Mbit/s
  card (or a serial line), and the viewer would convert every pixel, where PAL8 goes to the server untouched.

**The coding.** `S_PIXELS` coding 1 is PackBits-like runs over the bytes: a control byte `c`; `c` 0-127: `c + 1`
literal bytes follow; `c` 129-255: the next byte repeated `257 - c` times; 128 is never sent. Chosen because its
inner loops are the 68020's cheapest (`move.b (a0)+,(a1)+` / `dbf` for literals, a byte fill for runs), it needs no
table or window in memory, and web pages are mostly runs (backgrounds, text's spaces). The server picks raw when the
runs would not pay (a photo). LZ codings (LZ4) were weighed: better on text, but a 68020 pays for every match's copy
setup; the plan measures both on real pages in the host test (step 2) and adds coding 2 only if it wins on bytes
without losing on the decode (an emulator's figures).

**Cost estimates on the stock A1200 (68EC020, 14 MHz; *proposed*, from D78's measurements in FS-UAE):**
- Showing: `DPY_PIXELS` PAL8 on a deep screen costs 1.64 us a pixel in the server's assembler loop (D78 12.5,
  *measured* in FS-UAE). On the chip screen the c2p writes planes: D114 measured a 320 x 256 32-bit frame in 0.87 s
  (*measured* in FS-UAE, an emulator's figure); a PAL8 picture skips the 32-bit look-up.
- Decoding the runs: about 10-15 cycles a byte for literals, 2-4 for runs: about 0.3-1 us a pixel (*proposed*).
- A whole view of 640 x 400 (256,000 pixels, the first frame of a page) about 0.6-0.7 s to show plus about 0.2 s
  to decode; a scroll of a third of it: one blit (`dpy_copy`) and a strip of 85,000 pixels, about 0.25 s; a link
  hovered, a letter typed in a field: no network, no picture (the maps): under a frame's time.
- Bytes: a text page's view about 40-100 KB coded (to be measured; a photo-heavy view 150-250 KB). A PCMCIA NE2000
  (FA411) moves a few hundred KB a second on the A1200, so the first view is a fraction of a second on the wire; a
  serial line (11 KB/s) is usable only with fewer colours and the update rate at 0.
- Memory in the viewer: the program about 40 KB (libzt is shared), the receive buffer `maxmsg` (32 KB by default),
  the decode buffer 64 KB, the link and field maps up to 24 KB: about 150 KB in all, against zenith-web's megabytes.

## 7. Settings, the server list and the choice of server

In `~/.config/zenith-web/settings` (zset.c's table; new lines only, defaults that cost nothing):

| Setting | Values | Default | What |
|---|---|---|---|
| `render` | `native`, `sites`, `every` | `native` | where pages are drawn |
| `render-pick` | `fastest`, `order` | `fastest` | the server with the shortest round trip, or the first that answers in the list's order |
| `render-colours` | `auto`, `16`, `32`, `64`, `128`, `256` | `auto` | at most this many colours a rectangle (fewer: fewer bytes); `auto`: 256 on a card, the screen's pens on the chipset |
| `render-dither` | `yes`, `no` | `yes` | photos dithered |
| `render-zoom` | 30-300 (per cent) | `100` | the page's zoom on the server (below 100: wide pages fit a small screen) |
| `render-rate` | 0-25 (frames a second) | `5` | at most this many pictures a second while a page moves; 0: only after input |
| `render-typing` | `local`, `page` | `local` | text fields typed on the Amiga and sent on Return / leaving, or every key sent to the page |

Two files beside it (`zstore_path`; both lines of words, `#` comments, read once at the start and when the options
window says "settings"):
- `render-servers` (mode 600: it holds the tokens): `NAME HOST[:PORT] TOKEN` a line, in the user's order; the port
  8119 when not given. Up to 16.
- `render-sites`: a host a line (`example.com` covers `www.example.com` and every other name under it); up to 256.

The options window (zenith-web-options) gets a tab **Rendering**: the three choices; the server list (Add, Remove,
Up, Down, and **Test**, which shows each server's round trip in ms or why it does not answer); "Pick the quickest" or
"Use them in this order"; the colours, the zoom, the update rate, local typing; the site list (Remove). All of it
optional reading: a user who never opens the tab pays nothing.

**The choice of server** (the viewer, at its start and whenever its connection breaks): it opens a connection to
every listed server at once (`zconnect_begin`, the one connect helper, its one time limit), sends 3 pings to each
that answers, and takes the median round trip; `fastest` takes the lowest, `order` the first in the list that
answered within 1 s. The others' times are kept for the status line (`-v` says them all). If the connection breaks
during a session, the next one by the same rule takes over and the tab's address is opened there again (the page's
own state, a half-filled form, is lost: said in the bar).

## 8. Security

- **The token:** a long random text made by the server (or set by the user), kept in a mode-600 file on both sides;
  only an HMAC of it over a fresh nonce crosses the network (5.1). No address, name or token of the partner's is in
  the code, the tests or the documents.
- **Not an open proxy:** without the proof the server does nothing but answer pings. Failed proofs slow an address
  down (5.1). The server refuses to listen beyond 127.0.0.1 without a token.
- **Addresses:** only http: and https: are opened; `file:`, `about:` (but `about:blank`), `chrome:`, `resource:`,
  `view-source:`, `data:` and `javascript:` typed or sent by `C_OPEN` are refused, so a client cannot read the
  server's own files. Links inside pages are Firefox's business, as in any browser.
- **Downloads** were refused in the profile in this first round (`browser.download` prefs; the status said so); since D124 (docs/d124-remote-full.md 4) Firefox fetches them into the server's `DATA/downloads` and the server passes them on to the viewer. A later step may pass a
  file on after the user confirms (Browservice's way).
- **What travels in the clear on the first round:** the pictures, the addresses, and what is typed into fields,
  **passwords included**, on the home network. The documents say so plainly; the default listen address and the
  install guide keep the port inside the home network (no port forwarding). TLS (Zenix's tlspipe on the Amiga, Go's
  `crypto/tls` on the server, the token's key pinned) is the next step after the first round works.
- **The server runs a full browser on the user's behalf:** keep Firefox updated (the Docker image: rebuild; the PC:
  the system's updates). Sessions with the same token share the profile's cookies (the user's own logins stay); an
  option `-private` gives every session its own cookie jar that ends with it (`browser.createUserContext`).
- **Limits:** messages at most 1 MB each way, texts at most 8 KB, 4 sessions, 16 tabs a session; a client that sends
  garbage is disconnected. The viewer range-checks every rectangle against its view and every length against its
  buffers (a broken or hostile server can fail a frame, never write outside).

## 9. Installing the server

- **Linux, a user service** (`remote/dist/zenith-render.service`, installed in `~/.config/systemd/user/`): `ExecStart=%h/.local/bin/zenith-render`,
  `Restart=on-failure`, no root. `systemctl --user enable --now zenith-render`; `loginctl enable-linger` keeps it
  running without a login. The token is printed by `zenith-render -show-token`.
- **Docker** (`remote/dist/Dockerfile`, `remote/dist/compose.yaml`): a Go build stage, then Debian's slim image with `firefox-esr` and fonts (DejaVu,
  Liberation, Noto for other scripts), a user without root, the volume `/data`, the port 8119, the token from
  `ZENITH_RENDER_TOKEN` or made in `/data`. Portainer: a stack of the image with one volume and the port.
- **Windows and macOS:** the program file and Firefox installed; started by hand or at login (the install doc says
  how).
- `docs/d119-render-install.md` is the short guide and the PC program's options (it is not a Zenix command, so it has
  no page in `docs/man/`).

## 10. Tests

- `tools/render-host-test.sh` (the PC, no emulator): the server against a local test page (a few links, a text field,
  a scrolled area, a picture), driven by the Go test client: the frame appears and its pixels match Firefox's own
  screenshot (after the palette's rounding, within a tolerance), a click follows a link (`S_STATE`'s address
  changes), typing reaches the field (`C_FIELD`, then the page's value read back), a scroll sends a `S_COPY` and a
  strip; bytes per view and per scroll; the codings' sizes; a wrong token is refused; a ping answers before the hello.
  Go's own unit tests for the coding, the diff and the protocol's parser.
- `tools/render-test.sh` (FS-UAE, a 68020, the deep screen): the server on the PC, the viewer on the Amiga through
  the emulator's network: the page appears (a screenshot compared against the server's frame), a click follows a
  link, typing reaches a field; frame and scroll times and bytes per view measured (emulator figures, labelled so).
  A second run on the chipset's screen (mode 1). It keeps stock speed when run by itself with `ZENIX_FAST=1` (it is
  in check.sh's STOCK list: in warp mode the hello came after 14 s of the viewer's 15, 2026-12-22), and finds the
  page's place on the screen from ztgallery's `clickin` line (the window's inside as the display server has it: D112's
  looks changed the title bar from 30 to 22 pixels, and a fixed place put every tile 7 pixels off); the hover is
  ztgallery's `movein` (a move inside the focused window, as `clickin`).
- `tools/host/` gets a host build of the viewer's decoder against the Go coder's output (a fuzzed stream never writes
  outside the buffer).

## 11. What is claimed (docs/claims.md, with the build's first commit)

The program `/bin/zenith-web-remote` and its options; the settings lines of section 7 and the files `render-servers`
and `render-sites`; the protocol's magics `ZWRS` 0x5A575253 and `ZWRC` 0x5A575243, its version 1 and its message
types 1-6, 16-29, 32-44; the TCP port 8119 (a default, settable); the PC program `zenith-render`; zenith-web's options
`-R` (hand-over to the viewer refused: the user chose native for this page).

## 12. The order of work

1. This note (commit), the summary to the main session.
2. The server on Linux with the Go test client and the host test: BiDi, captures, the diff and coding, the maps,
   input, scroll; the bytes measured on real pages (GET only).
3. The viewer (`zenith-web-remote`) on the Amiga: connect and choose the server, show frames, the maps, local
   typing, scroll, the keys and menus; the hand-over to and from zenith-web; the settings lines and the options tab.
4. The FS-UAE test and its figures.
5. Docker, the systemd unit, Windows and macOS builds, the install guide and the man pages.
6. The side-by-side pictures for the partner (a big site natively, externally and in Firefox).

## 13. Open questions, answered (the main session, 2026-12-20)

1. Passwords in the clear on the home network in the first round: **yes**, but the Rendering tab and the man page say
   so plainly; TLS comes in the next round.
2. Downloads: **refused** in the first round (passed on since D124).
3. Sound: **silent** in the first round.
4. A separate viewer behind zenith-web's hand-over: **yes**, as long as the user only ever sees one browser (the same
   window behaviour, menus, keys, bookmarks, history and settings).
5. Docker: a Dockerfile and a compose file for Portainer, multi-arch friendly, Firefox from the distribution, a user
   without root, the token from an environment variable or a mounted file, port 8119; the main session builds and
   runs the image on the NAS. The systemd user unit reads the token from a file in `~/.config` (mode 600).

## 14. As built (2026-12-20, branch `d119-remote-render`)

Revision 2. What differs from sections 1-13, and what was measured.

**The server** (`remote/`, Go, standard library only; *verified* on the PC by `go test` and
`tools/render-host-test.sh`): `main.go` (options, the token, sessions, the hello), `bidi.go` (Firefox started on a
port the server chooses, WebDriver BiDi), `ws.go` (the WebSocket client), `session.go` (a session: tabs, input,
captures, the maps), `frame.go` and `lz4.go` (the picture), `page.go` (the page's own scripts), `client.go` (the PC's
test client, `-client`, and `-ping`). Changes from the design:
- **Coding 2, the LZ4 block format, was added and the client says which codings it decodes** (`C_HELLO`'s flags: 1
  runs, 2 LZ4; 0 raw only). Measured on the test page's 640 x 400 view: runs 108,647 bytes (0.42 a pixel: anti-aliased
  text breaks them), LZ4 22,088 (0.086). The server picks the smallest of raw, runs and LZ4 per rectangle. LZ4's
  offsets are its format's (low byte first); the decoder is byte loops as the runs' (`zrdec.c`, -O2).
- In mode 0, `C_HELLO`'s pens field carries the colours a rectangle may have (`render-colours`): 16 gives 55 KB
  instead of 70 KB on an 800 x 560 news page.
- Firefox is started with a port of the server's choosing (not port 0 and its printed line: a Windows GUI build may
  not write to a pipe).
- Captures: 30, 120, 300, 800 and 1600 ms after input or an event, every 250 ms while the page loads, then at the
  client's rate while it changes, halving to every 2 s and stopping after 30 s of stillness.
- `ZWR_DUMP=DIR` (tests only) writes Firefox's last picture of each session; `-client ... -ref FILE` compares.

**The viewer** (`ports/netsurf/zenix/zremote.c`, 65 KB on disk with the C library's parts; `zrdec.c`; built by
`netsurf.mk` without NetSurf): as section 3, plus:
- Several URLs open as tabs on the server (`-t N` shows the Nth), as zenith-web's hand-over passes them; one tab is
  shown at a time and Ctrl+Tab steps through them (no tab bar yet).
- The keys file is zenith-web's: both programs know every action (two new: `render_switch`, F7, and `render_site`),
  so a file either writes is the other's.
- The settings and the two lists live in `zset.c` (shared by both browsers and the options program): an enum setting
  may have more than two words now; `zset_servers`, `zset_servers_write`, `zset_host`, `zset_site_listed`,
  `zset_site_set` (*verified* by `tools/host/zset-test.sh`).
- `zstore.c` is built a second time without the cookies (`ZWEB_REMOTE`): the render server's Firefox keeps those.

**zenith-web:** `-R`; `render every`, or a listed start page, hands over before NetSurf starts; a listed site opened
later hands every tab over (`gw_set_url`); Page > "Render externally" (F7) and "Always render this site externally"
(a check mark). A failed start of the viewer starts zenith-web again with `-R`.

**zenith-web-options:** the tab Rendering (section 7), and `-t rendering`.

**Not built (later steps):** TLS; downloads passed on; sound; a tab bar in the viewer; pointer shapes; a kept copy of
the picture on the Amiga (an uncovered part is asked for again, `C_REFRESH`).

**Measured (2026-12-20).** On the PC (`tools/render-host-test.sh`, this PC's Firefox 160): a 640 x 400 capture and
decode 8-28 ms, the diff and coding 1-10 ms; the test page's first view 23 KB, a field's value 3.7 KB back, a scroll
of 300 lines 12.5 KB; the client's picture equal to Firefox's (0 pixels off); 16 pens dithered (mode 1) 8.7 KB. An
800 x 560 news front page (bohuslaningen.se, its consent window over it): 65-70 KB settled, 397 KB in 5 frames while
it loaded (256 colours a rectangle), 318 KB at 16 pens.

In FS-UAE (`tools/render-test.sh` at stock speed, not warp: the test pairs the Amiga with the PC's clock; an A1200's
68EC020 at 14 MHz cycle exact, 8 MB fast + 16 MB Zorro III, the A2065 over slirp, a 1024 x 640 32-bit pretend card;
**an emulator's figures, not a real A1200's**): the round trip to the server 26 ms; the view 648 x 436; the first
whole view (26.8 KB) shown 1.5 s after it began to arrive; a field focused, a letter's echo, Return: 130-165 ms
each; Space (a page down: a copy and a 392-line strip) 1.7-3.1 s; the second page after the link 0.8 s; the whole
session (10 frames: the page, typing, hover, three scrolls, the link) 137 KB. The time is the 020's: decoding and
the display server's 8-bit look-up (1.6 us a pixel, D78), not the network. Under warp mode the slirp network lags
the emulated clock by seconds (a hello took 5-9 s of Amiga time): the choice of server waits up to 15 s.

**The chipset's screen (mode 1), FS-UAE:** a stock A1200 with 4 MB of fast RAM and no card, the session on the
chipset's 640 x 256 screen in 16 pens (`RT_CHIP=1`): the viewer said mode 1 with the screen's 16 pens, the test page
shown (dithered photo, the text in the pens) 1.5 s after its first frame began (an emulator's). The display server
takes `DPY_PIXELS` on a planar screen of at most 4 planes (D113: `scr.depth > 4` is refused), so an AGA screen of
8 planes cannot show external pages yet: the viewer's bar then says the display server cannot show them. The
window is made to fit the screen (at most its width less 16, its height less 60).

**Found and fixed by the FS-UAE runs:** the field map's parser wanted two bytes too many (a field with an empty value
was dropped); a focusable kit canvas was filled and ringed by the kit at every click, so the whole page was asked for
again each time (the canvas now takes no input of the kit's; the pointer is taken in the event hook); a refresh's
tiles were tightened away by the diff (now the model's pixels are made no colour).

**Stale tiles (the main session's review, 2026-12-21):** the first side-by-side showed blocks of the window's colour
behind the news site's cookie dialog. Cause: the window manager shows a new window with an expose of all of it a
moment after it is made; the kit fills the canvas with the window's colour and the viewer asks for the page again
(`C_REFRESH`), but that server still had the refresh bug above, so only the tiles the next frames changed came back.
The earlier check missed it: it compared with Firefox's picture within 24 levels, and the window's colour (244,
245, 247) is within 11 of white. Now the encoder keeps the picture the client shows after its messages (`shown`, the
palette's colours), `ZWR_DUMP` writes it at every frame (`sessionN-frameM-shown.png`), and the tests compare
exactly: `go test` (a dialog fading in over a dimmed page, scrolls between, both modes), `render-host-test` (the
client's picture against it, and the fading dialog of `second.html`), `render-test` (every FS-UAE dump but the one
taken while a field is typed locally, against the server's frame shown before it; any 16 x 16 tile with a pixel off
by more than 2 fails). The viewer also waits for that first expose (at most 2 s) before it asks for the page. Still: every time the kit draws
the canvas again (an expose, a relayout) the page is fetched again (a frame of 25-40 KB, 1.5-3 s on the emulated
020): the kit fills a canvas before its paint, and the viewer keeps no copy. A kit flag for a canvas the kit does
not fill (the program's picture stays) would remove most of these; it is a change to libzt, left to the main
session.
