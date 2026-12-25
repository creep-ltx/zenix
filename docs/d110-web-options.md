# D110: the browser's options window and saved logins (design note)

Revision 2, 2026-12-19, branch `d110-web-options`: revision 1 was the design before any code; the main session's
answers are in section 11 and what was built, step by step, in section 12 (steps 0-9 built; 10-12 later). The
partner's words (docs/decisions.md 2026-12-19, "the browser's options window and saved logins"): "It would be nice
with the ability to save credentials. And there are a lot of features missing, like an options window and so on.
Select fonts, sizes, js on/off, default dirs, and so on." Approved there: an options window for zenith-web following
Settings' conventions, and saved logins kept in the keyring (asked before saving, filled on the next visit); a design
note first. Facts marked *read* come from this branch's code (main at `b5ceb9b0`); sizes and hours are *proposed*
(estimates), to be measured in each step. Nothing was built or run for this note.

## 1. In plain words

- **An options window** (menu Page > Options..., key Ctrl+O) with five tabs: **General** (home page, search engine,
  downloads folder, language), **Pages** (fonts and their sizes, zoom, pictures), **Scripts** (JavaScript on/off and
  its limits, pop-ups), **Privacy** (cookies, clearing history, cookies and the cache), **Logins** (saving passwords,
  the saved logins with Remove). A change takes effect at once and is kept, as in Settings; each tab has Undo.
- **Saved logins:** when a page's login form is sent, a bar asks "Save the password for example.com?" with
  **Save**, **Never for this site** and **Not now**. On the next visit the form is filled in (on a secure https page
  with one saved login by itself; otherwise the bar offers "Fill in as alice"). The passwords live only in Zenix's
  keyring (D75), never in a file of the browser, never in a log.
- The window is small and separate: a program of its own (`zenith-web-options`, about 16 KB) started only when it is
  opened, so the two browsers (each about 2 MB) do not grow by the window's code.

## 2. What Firefox offers, and what Zenix takes

Firefox's Settings (General, Home, Search, Privacy & Security), read against what matters on a 68k Amiga with NetSurf's
engine. "NetSurf" = an `nsoption` of NetSurf 3.11 already exists (upstream `desktop/options.h`, *read*); "zweb" =
Zenix's front end has it already; "new" = to be written.

| Firefox | Taken? | Where it lives today | Notes |
|---|---|---|---|
| Default font and size | **yes** | NetSurf `font_size` (zweb sets 120 = 12 pt, D94) | size 8-24 pt |
| Serif / sans / monospace fonts | **yes** | NetSurf `font_sans`, `font_serif`, `font_mono` (unused: zplot.c names `go`, `go-medium`, `go-mono` itself) | the TrueType fonts in `/usr/share/fonts/truetype/` (D51); today only the Go family ships, so the choice shows when more fonts are installed |
| Minimum font size | **yes** | NetSurf `font_min_size` (zweb 50 = 5 pt, D107) | off, 7, 9, 10, 12 pt |
| Default zoom | **yes** | NetSurf `scale` (zweb sets the desktop scale, D93) | the user's zoom times the desktop's scale |
| JavaScript on/off | **yes** | zweb's `javascript yes|no` (the hand-over to zenith-web-js) | section 4 |
| JavaScript per site | later | - | only as "no scripts on this site" inside zenith-web-js (4.3) |
| Script time and memory limits | **yes** | zweb's `script-time`, `script-memory` | Firefox has no such page; ours exist already |
| Downloads folder, ask where to save | **yes** | zdl.c writes `~/Downloads` (fixed) | new: the folder and "ask each time" (zt_choose) |
| Home page | **yes** | NetSurf `homepage_url` (zweb: `about:welcome`) | a field and "Use the page shown" |
| Search engine (typing words in the address field) | **yes** | none: zweb.c's `go()` turns any text into `http://TEXT` | new: words without a dot go to the search address; NetSurf's `search_url_bar` is not used (its providers file is a front end's) |
| HTTPS-only / https first | **yes** | none: a typed `example.com` becomes `http://` | new: "Try https first" (on by default): `https://` first, `http://` only after the bar asks |
| Cookies: keep / until closed | **yes** | zstore.c saves NetSurf's cookie file at the end | "until the browser closes": not saved, the file removed |
| Cookies per site, block third-party | later | NetSurf's urldb has no third-party rule | a site list needs urldb's iterator; not in this round |
| Clear history / cookies / cache | **yes** | zstore.c (history file), urldb, NetSurf's memory cache | three buttons |
| Cache size | **yes** | NetSurf `memory_cache_size` (zweb 1 MB) | 256 KB-4 MB: on a 4 MB machine this matters |
| Pictures on/off, animations | **yes** | NetSurf `foreground_images`, `background_images`, `animate_images` | a big saving on a small machine |
| Block pop-ups | **yes** | zpopup.c opens `window.open` as a tab (zenith-web-js) | "Pages may open new tabs" |
| Language | **yes** | fetch_http.c sends `Accept-Language: en, *;q=0.1` (fixed) | NetSurf `accept_language`; a field ("sv, en") |
| Block adverts | **yes** | NetSurf `block_advertisements` with its `adblock.css` (shipped, *read*) | one tick box, costs nothing |
| Send the address of the page before (Referer) | **yes** | NetSurf `send_referer` | Privacy tab |
| Do not track | no | NetSurf `do_not_track` | sites ignore it; not worth a row |
| Proxy | no | NetSurf `http_proxy*` | fetch_http.c has no proxy code; later if asked |
| Colours / dark pages | no | Zenith's themes | zcssvar.c ignores `prefers-color-scheme: dark` |
| Sync, containers, DRM, updates, tracking lists | no | - | not for this machine (updates are zpkg's) |
| Primary password | no | - | the keyring is opened by the login password (D75) |

## 3. Where the settings are stored

- **One file, the one that exists:** `~/.config/zenith-web/settings` (zweb.c `settings_read`/`settings_save`, *read*;
  both programs read it; unknown lines are skipped already). Zenix's rule (audit 2026-11-23 section 3): `setting value`
  lines with `#` comments, `~/.config/NAME/`. No `/etc/zenith-web` for now (a system default is not needed; the
  built-in defaults are the system's). The file is package-internal (package `zenith-web`), not frozen; it only grows.
- **The lines** (existing three first; every value range-checked, a wrong one keeps the default and `-v` says so):

```
javascript yes|no            (exists)            font-size PT          8-24, 12
script-time SECONDS          (exists) 1-600, 10  font-min-size PT      0 (off), 7-12, 0
script-memory KB             (exists) 64-16384   font-sans NAME        a TrueType name, go
home URL                     about:welcome       font-serif NAME       go
search URL-WITH-%s           (5.1's choices)    font-mono NAME        go-mono
https-first yes|no           yes                 zoom PERCENT          50-300, 100
downloads PATH               ~/Downloads         pictures yes|no       yes
download-ask yes|no          no                  animations yes|no     yes
language TEXT                en                  adverts block|show    show
popups yes|no                yes                 cookies keep|session  keep
referer yes|no               yes                 cache KB              256-4096, 1024
logins-save yes|no           yes                 logins-fill auto|ask  auto
script-source yes|no         no (D116, 12.10)
page-max KB|auto             auto (audit desktop2-05: docs/d82-browser.md 21; in the file only, not in the window)
```

- **The never list:** `~/.config/zenith-web/logins-never`, one `HOST:PORT` a line (mode 600). It names sites, never a
  user or a password; it is not in the keyring, because the keyring's 64 entries are shared by every program (7.2).
- **Who writes it:** the options program (and the existing Shift+F6 / menu tick of zweb.c, which keeps writing the
  `javascript` line, rewriting the file with every line it read, unknown ones kept: today `settings_save` writes only
  its three lines and would drop the new ones: fixed in step 1). Written through `settings.new~` and rename, as now.
- **How the browser learns of a change:** the browser starts the options program with a pipe on its standard output
  and polls that pipe in its loop (it already polls the display's port and the fetchers). The options program writes
  one line per event: `settings` (the file changed: read it again), `clear history`, `clear cookies`, `clear cache`,
  `logins` (the keyring's web entries changed). The clearing runs in the browser, which holds the cookies and the
  cache in memory (a file removed by another process would be written back at the browser's end). Run by hand or
  from a second browser, the options program only writes the file; a browser whose window becomes active again reads
  the file when its time stamp changed. The pipe's lines are package-internal.
- **What applies at once:** fonts, minimum size, zoom, pictures (every tab laid out again: `browser_window_schedule_reformat`),
  home, search, https-first, language, referer, adverts (from the next page), cache (at once: NetSurf's llcache
  limit), pop-ups, script time and memory (zjs.c's `zjs_limit`, `zjs_cap` are plain variables: the next script).
  JavaScript on/off changes the program: section 4.

## 4. JavaScript on/off and the two programs

- *Read:* `zenith-web` has no JavaScript; `javascript yes` in the settings makes it hand its start to `zenith-web-js`
  (zweb.c `OTHER`, `ask_handover`): the cookies saved, NetSurf ended, the other program started with the tabs'
  addresses (`-H`, `-at X Y`). D105's chooser picks `/usr/lib/fpu/zenith-web-js` where the kernel keeps an FPU for
  processes and that file exists (zweb.c `js_fpu`), else `/bin/zenith-web-js`.
- **The tick box "Use JavaScript"** writes `javascript yes|no` and tells the browser (`settings`). The browser then
  shows its bar: "JavaScript is on from the next start. Switch now? [Switch now] [Later]" (Switch now = today's
  `ask_handover(1)`: every tab moves, with its memory check). It never switches by itself under the user's typing.
- **Not installed:** when neither `/bin/zenith-web-js` nor the FPU build is there, the tick box is disabled with the line
  "Needs the package zenith-web-js (Software)". The tab says which build runs: "JavaScript: the FPU build" (D105) or
  "the standard build", read from the browser's own name when started by it (an argument `-p PID NAME`).
- **Per site (later, step 10):** inside zenith-web-js only, a list `scripts-off HOST` (lines in the settings): such a
  site's pages are loaded with NetSurf's `enable_javascript` false for that page (it is read when a page's content is
  made). Turning scripts *on* for one site inside zenith-web would mean a hand-over per site: not offered.

## 5. The window

### 5.1 How it looks (D108's dense spacing, the Zenith kit)

A kit window (libzt: `zt_tabs`, `zt_check`, `zt_segment`, `zt_slider`, `zt_field`, `zt_button`, `zt_table`,
`zt_infobar`), so D108's sizes come with it: at the default text size (F 14) a control is 20 high, a gap 4, the
window margin 6, tabs 22, a table row 18 (docs/d108-ui-rework.md section 4).

**640 x 256 budget:** the panel 21 and a title bar 22 leave 213 lines; margins 2 x 6 and the tabs 22 leave 179; a
bottom row (the tab's Undo and an info bar that takes no room while empty) 24 leaves **155 lines = 6 rows of 24**
per tab. Width: the window at most 620 wide; labels in a column of 28 s (112 at F 14), the controls beside. At text
size 11 (F 11) every tab has room to spare. At the 1.5x desktop scale the screen is at least 1440 wide (zt_autoscale),
so 256 lines never meet 1.5x.

```
General                                     Pages
 Home page   [about:welcome      ] [This page]  Text        [Go       ] [-] 12 pt [+]
 Search with [DuckDuckGo|Wikipedia|Other]       Serif       [Go       ]
             [https://duckduckgo.com/html/?q=%s] Fixed width [Go Mono  ]
             [x] Try https first                Smallest    [Off|7|9|10|12]
 Downloads   [~/Downloads        ] [Choose...]  Zoom        [75|90|100|110|125|150|200] %
             [ ] Ask where to save each file                [x] Pictures  [x] Animations  [ ] Hide adverts
 Language    [en                 ]

Scripts                                     Privacy
 [x] Use JavaScript (the standard build)       Cookies     [Keep|Until the browser closes]
     needs the package zenith-web-js (if not)   Clear       [History] [Cookies] [Cache]
 Time a script may run   [5|10|30|60] s        Cache       [256 K|512 K|1 M|2 M|4 M]
 Memory for scripts      [2|4|8|16] MB         [x] Tell sites which page sent me (Referer)
 [x] Pages may open new tabs (pop-ups)
 [ ] Keep full script source                   (D116, 12.10)

Logins
 [x] Offer to save passwords   [x] Fill in by itself on secure sites
 +-----------------------------+---------------+
 | Site                        | User          |    4 rows visible at 640 x 256 (header 18 + 4 x 18)
 +-----------------------------+---------------+
 [Remove] [Remove all]          Never saved: 3 sites [Show...]
```

- The font button is an Amiga-style cycle: a click steps to the next installed font, Shift-click back (a `zt_button`
  whose text changes; the kit has no cycle widget and none is added). The size is two small buttons and the number.
- Search's "Other" shows the field for an address with `%s`; the first two fill it (DuckDuckGo's HTML page and
  Wikipedia's search both work without JavaScript).
- "Choose..." opens the kit's chooser (`zt_choose`, save mode, the name field holding "(this folder)"): the folder of
  the path chosen is taken. A real folder mode for the chooser would be a libzt export (D108's area, `__zl_abi_N`):
  not needed for this.
- "Clear" buttons ask first in the window's info bar ("Remove the whole history? [Remove] [Cancel]").
- Keys: the kit's (Tab between controls, Space/Return to press, Left/Right in a segment), Ctrl+Tab between tabs,
  Esc or `q` closes, F1 the manual page's text; `~/.config/zenith-web-options/keys` and `-K` as every program.
- **Opening it:** the menu Page gets "Options..." and the keys file the action `options` (default `<C-o>`); the
  launcher needs no entry (it is the browser's window). Settings' Passwords page stays as it is (it lists every
  service, `web` and `web-form` among them).

### 5.2 A separate program, not compiled into the browser

`/bin/zenith-web-options` (package `zenith-web`), a kit program like zenith-settings. Why:

- The window's code would be compiled into **both** browsers (zweb.c is built twice), and stay resident in a 2 MB
  program on a 4 MB machine all the time, for a window opened once a month. As its own program it costs RAM only
  while open (libzt is shared, D72), and once on disk. Zenix's rule: load on demand.
- The browser keeps only: reading the new lines (it reads the file already), the pipe (one descriptor in its poll),
  starting the program, and the clear actions.
- The memory check: if too little memory is free to start it, the bar says how much is needed (as `ask_handover` does).

## 6. Saved logins

### 6.1 Finding a login form (when it is sent)

- **The hook:** a new NetSurf patch (number agreed with D109, which owns the patches now; a few lines) calls a front-end
  function `zweb_form_sent(form, page_url, action_url)` at the user's submit, in both builds: for a native submission
  in `form_submit()` (content/handlers/html/form.c, *read*), and in zenith-web-js also when the form's `submit` event
  is dispatched by the user's action (Return in a field, a click on its button), **before** the page's script runs, so
  a script that calls `preventDefault()` and posts with `fetch` (salary's login, d82-browser.md 17) is caught too.
- **Which fields** (Firefox's rule): the form has exactly one password field with text (`GADGET_PASSWORD`); the user
  name is the field with `autocomplete="username"`, else the last text or e-mail field before the password field;
  `autocomplete="off"` is ignored for logins (as Firefox). Two or three password fields (a sign-up or a password change)
  are not offered in this round (said in the manual page). A password over 127 bytes or a user name over 63 (the
  keyring's limits, D75 3) is not offered ("too long for the keyring").
- **Form-less logins** (a button with a click handler and no `<form>`, React apps): later (step 11), by the same rule
  when a page with one filled password field navigates or calls `fetch` with a POST after a click.

### 6.2 Asking

- After the submit, the window's bar (zweb_info, 3 buttons): **"Save the password for alice at example.com?"**
  [Save] [Never for this site] [Not now]. When the keyring already has that user for the site with another password:
  "Update the saved password for alice at example.com?" [Update] [Not now]. Same password: nothing is asked.
- The bar stays through the page change after the submit and goes at the next page after that, or when answered.
- Not asked: the setting `logins-save no`; the site in `logins-never`; the keyring locked or stale (below); a
  password in a GET form (6.5).
- The password is held only from the submit until the answer, in one buffer wiped (`zc_wipe`-style, as zauth.c's
  `wipe`) at the answer, at the next page after that, or when the tab closes.

### 6.3 The keyring entries (no new request)

The client API (`user/zkr.h`, *read*) has what is needed: `zkr_put`, `zkr_get`, `zkr_del`, `zkr_list`, `zkr_state`. No
new request, no store change.

| Service | User | Host | Who |
|---|---|---|---|
| `web` (exists) | the user name | `HOST:PORT` | zauth.c: HTTP logins (Basic), the login bar's "Remember" (*read*) |
| `web-form` (**new**) | the form's user name | `HOST:PORT` of the page that has the form, for https | the browser, this note |
| `web-form-http` (**new**) | the same | `HOST:PORT`, for an http page | the same |

- The port is written always (`443`, `80`, or the address's own), as zauth.c's `hostkey` does, so two sites on one host
  stay apart. The scheme is in the service name, so a password saved on an https page is never filled into an http
  one. Filling the other way (an http login offered on the https page of the same host, the site moved to https) is
  allowed, as in Firefox.
- A host whose `HOST:PORT` is over 63 bytes is not offered.
- Several users for one site are several entries (the keyring's key is service, user and host).

### 6.4 Filling in on the next visit

- When a page has finished loading (and in zenith-web-js again after its scripts made a form: at the first focus of a
  password field), the browser looks for a login form (6.1's rule) and lists the keyring's entries for its host
  (`zkr_list`, filtered; the password is fetched with `zkr_get` only when it is filled).
- **By itself** (`logins-fill auto`, the default): on an https page, one saved user, the form's action on the same host
  and the form in the top page (not a frame from another site): the user name and the password are put in.
- **Offered** (all other cases): the bar "Fill in as alice" [alice] [bob] [Not now] (two users as buttons; more:
  the first two and "Other..." opening the options window's Logins tab).
- **As typed:** the values go in through the same path as the user's typing (box_textarea's text change and, in
  zenith-web-js, the input event that patch 0008 fires for the user's own typing), so a page's script (React's
  controlled fields) sees them. Nothing is sent: the user presses the button.
- The password is wiped from the browser's buffer once it is in the field (the page's field holds it, as when typed).

### 6.5 Security

- **Never logged:** no password, ever. `-v` names the host and the event ("login form at example.com:443: asked",
  "saved", "filled") but not the user name. zauth.c's existing lines name the user (`keyring: the password of %s for
  %s`): changed to the host only in step 6, for one rule.
- **Never in a file of the browser:** only the keyring holds passwords. Two leaks closed with it: a password form sent
  with GET would put the password into the address, and so into `history` and the address field's completion:
  such an address is not written to the history and the bar says "This site sends the password in the address" (no
  save offered). And the login page's address with a query is stored as it is today (it has no password).
- **http:** saving on an http page is allowed (as Firefox), but the bar says "This page is not secure: the password is
  sent unencrypted" and the default button is Not now; such a login is filled only on a click, never by itself. An
  https page whose form is sent to an http address: not saved, the bar says why.
- **A locked keyring** (an autologin or an empty login password, D75 4: nothing unlocked): no question; once per run
  the bar says "Passwords can't be saved: the keyring is locked (log in with a password)". **Stale** (the password
  changed elsewhere): "Open the keyring in Settings > Passwords first". Reading saved logins fails the same way:
  nothing is filled, the page works as without.
- **Without memory protection** every program can read every other's memory (D75 6, said openly); the browser holds a
  password only while asked or filling.
- **The options window's list** shows site and user, never a password (as Settings' Passwords page). Whether it may
  show a password after the login password is typed again is question 2.

### 6.6 The Logins tab

`zkr_list`'s lines whose service is `web`, `web-form` or `web-form-http`, in a table (Site, User; the site's `:443`
and `:80` left out, http ones marked "(http)"); Remove (`zkr_del`) and Remove all (asked first); the never list with
"Show..." (a small list with Remove). After a change the browser is told (`logins`), so it forgets what it listed.
The two tick boxes are `logins-save` and `logins-fill`. (As built after D112's kit jobs, docs/d112-zenith-prefs.md
11.11: the kit's own table, three rows high with `zt_rows`, Del removing the chosen login.) The tab shows "12 of 64 passwords in the keyring" (every
program's together, 7.2).

## 7. Interfaces touched

### 7.1 The list (frozen ones flagged)

| Interface | Change | Frozen? |
|---|---|---|
| The keyring's port and protocol (`user/krproto.h`), the store file | **none** | frozen (D75): untouched |
| The keyring's services `web-form`, `web-form-http` | new; and `web` (in use since D82 step 2, *read*: zauth.c) is claimed too, it never was | claimed in docs/claims.md in step 6's commit; frozen when shipped (as `mail`, `sftp`, `caldav`) |
| libzt (exports, `zt_w`, `zt_win`) | none: only existing widgets and `zt_choose` | frozen (D74): untouched |
| NetSurf's copy | one new patch: the submit hook (6.1) and the fill helper | not a Zenix interface; **D109's area**: number and timing agreed with it |
| `zplot.c` (fonts by name from the settings) | `go`/`go-medium`/`go-mono` become the settings' names (a bold face: `NAME-medium` or `NAME-bold` when installed, else the face itself) | not frozen; **D109's area (rendering)**: done after D109 merges, or by D109 |
| `fetch_http.c` | `Accept-Language` from the setting | not frozen; ports/netsurf: told to D109 |
| `~/.config/zenith-web/settings` | new lines (3) | package-internal, grows only |
| `~/.config/zenith-web/logins-never` | new file | package-internal |
| zenith-web's keys file | the action `options` | package-internal |
| `/bin/zenith-web-options`, its keys file, its man page | new program | its name and options frozen when shipped |
| the pipe's lines (3) | new | package-internal |
| `Makefile` (a new program in the browser's package), `docs/commands.md`, counts in `docs/` | new program | **shared files: the main session's** (CLAUDE.md "Sessions") |

### 7.2 The keyring's 64 entries (a limit to know, not to change here)

D75 3: a store holds at most 64 entries and a 16 KB body, for every program together, and the limits are part of the
frozen store (a reader of version 1 refuses more). A web user with many sites will reach 64. This round lives within
it: the Logins tab shows the count; a save into a full keyring says "The keyring is full (64 passwords): remove some
in Options > Logins" (`zkr_put`'s answer). **Revision 2:** raised to 256 by store version 2 (step 0, docs/d75-keyring.md 10).

## 8. Sizes (*proposed*, 68k, -Os; measured in each step)

| Part | Where | Estimate |
|---|---|---|
| `zenith-web-options` | its own program (kit, zkr client) | 14-18 KB on disk; resident only while open (zenith-settings is 67,940 bytes with ten panes, D75 9) |
| settings lines, pipe, clear actions | both browsers | about 1.5 KB each |
| saved logins: hook, rule, bar, fill | both browsers (zlogin.c, the patch) | about 4-5 KB each |
| the keyring client `zkr` | both browsers | already linked for zauth.c's HTTP logins (*read*: `#include "zkr.h"`): no growth |
| search, https first, language | both | under 0.5 KB each |
| fonts by name | zplot.c | under 0.3 KB; but each other font is a ttf2font cache per size (D51): the server's fonts' memory grows only when a page uses it |

Speed: nothing on the page's path changes, but the login rule runs once per page load (a walk of the page's forms:
microseconds) and a keyring call only where a login form is found (one `zkr_list`: a round trip to keyringd and a
decryption of a 16 KB body at most; the Argon2i cost is at unlock only, D75 9).

## 9. The order of work (small steps, each visible; my hours)

| Step | What | Visible as | Hours |
|---|---|---|---|
| 1 | The browser reads the new lines (start, window active, pipe); `settings_save` keeps unknown lines; fonts sizes, minimum, zoom, pictures, animations, home, cache, language, referer, adverts applied; man page | the settings file edited by hand changes the browser | 3 |
| 2 | `zenith-web-options`: General and Pages tabs (without font faces), Undo, the menu item and key, the pipe | the window at 640 x 256 | 5 |
| 3 | Search words in the address field, https first | typing "amiga 1200" searches | 2 |
| 4 | Downloads folder and "Ask where to save" (zdl.c, zt_choose) | a download asks | 2 |
| 5 | Scripts tab: JavaScript on/off with "Switch now", time, memory, pop-ups | the tick switches browsers | 2 |
| 6 | Saved logins: the patch (with D109), the rule, the bar, the keyring (`web-form*` claimed, `web` claimed), zauth.c's log lines | "Save the password?" after a login | 5 |
| 7 | Filling in (by itself, offered, as typed) | the next visit is filled | 4 |
| 8 | Privacy tab (cookies keep/session, the three Clear buttons) and the Logins tab (table, Remove, never list) | the lists | 4 |
| 9 | Font faces (after D109 merged zplot.c's work) | another TrueType font for pages | 2 |
| 10 | (later) scripts off per site in zenith-web-js | - | 2 |
| 11 | (later) form-less logins | - | 3 |

Steps 1-9: about 29 hours. Each step its own commit with its tests and its man page lines.

## 10. Tests

**On the PC (host tests, no emulator):**

- `tools/host/web-settings-test`: zweb.c's settings reader and writer built natively (as krstore.c is): every line,
  every range edge, a wrong value kept as the default, unknown lines kept through a save, the `javascript` tick not
  dropping the new lines.
- The login rule on the headless front end (`tools/browser-host-test.sh`, which already speaks HTTP through the real
  fetcher and plays `STEPS`, d82-browser.md 17) with `tools/browser-login-server.py`'s throwaway site and fake users:
  forms with one, two, three password fields; `autocomplete="username"`; a field order trap; a script login with
  `preventDefault` + fetch (salary's shape); a GET form; an https page posting to http. Checked: which ones ask, what
  the keyring receives.
- The keyring in those tests: a host stand-in for `zkr` built on the real `krstore.c` in process (the format of
  tools/host/keyring-test), so the entries are real store entries. After every run: **the password string is searched
  for in every file under the fake home except the store, and in the `-v` log: must not be found.** Locked and stale
  stand-ins: nothing asked, the bar's line checked.
- Filling: the second visit's POST at the login server carries the saved user and password (the server checks it);
  on http nothing is filled until the step clicks the bar's button.

**In FS-UAE (fast mode, headless, the slots of tools/run-test.sh; not in this phase):**

- `tools/browser-test.sh` grows: Ctrl+O opens the window; the kit's `-v` widget places at 640 x 256 and at text size 11
  checked (no control outside the window, six rows a tab), a screenshot of each tab for the partner; the font size
  changed in the window and the page laid out again (the `-v` font lines).
- A login on the PC's login server through the emulator's network, as a user who logged in with a password
  (tools/keyring-test.sh's setup): Save; the browser restarted; the form filled; Settings' Passwords lists `web-form`;
  Remove in the Logins tab; the next visit asks again. As an autologin user: the locked line, nothing saved.
- JavaScript tick on the standard build: the hand-over happens only on "Switch now" (`-v`: the program started).

## 11. Questions for the partner, and the answers

Asked in revision 1; answered by the main session (delegated, as Firefox does: docs/decisions.md 2026-12-19):

1. **Filling in passwords** by itself or on a click? **By itself on an https page with one saved login for the site; a
   click everywhere else** (as 6.4).
2. **Seeing a saved password** in the Logins list? **Yes, after the login password is typed again, as a later step**
   (step 12 below), not in the first round.
3. **Downloads** asked each time or straight into the folder? **Straight into the downloads folder; "Ask where to
   save each file" off by default.**

The keyring's limit (7.2) is **raised**: store version 2, 256 entries (docs/d75-keyring.md section 10), built first
(step 0 below).

Decided here (delegated): a separate options program; https first on by default; logins saved per site and scheme as
`web-form` / `web-form-http`; forms with several password fields not handled in this round; the never list as a file.

## 12. Revision 2: the steps as built

Added to section 9: **step 0**, the keyring's store version 2 (256 entries, 32 KB; docs/d75-keyring.md 10), and
**step 12** (later), showing a saved password after the login password is typed again. What each step built and
measured is said below, step by step.

### 12.0 Step 0: the keyring's store version 2 (2026-12-19)

Built as docs/d75-keyring.md section 10 says. Sizes (this branch's build against main's, bytes): `/sbin/keyringd`
38,596 -> 39,184, `/bin/keyring` 16,660 -> 16,996, `zenith-settings` 67,940 -> 68,380 (its list on the heap, the
note about rows that do not fit). Tests: tools/host/keyring-test.sh (49 + 22 checks, the independent reader) and
tools/keyring-test.sh in FS-UAE (fast mode, 33 checks, PASS): a version 1 store of 64 entries made on the PC for the
user's password, opened at the login and listed, its 65th entry saved, the store then version 2 and `store.v1` the
version 1 file.

### 12.1 Step 1: the browsers read the settings (2026-12-19)

- `ports/netsurf/zenix/zset.c` (and `zset.h`): the one table of 24 settings with their kinds, ranges and defaults
  (the defaults parsed by the same code as the file); `zset_read`, `zset_set` (one line replaced, every other line,
  comments and lines of other versions kept; written through `settings.new~` and a rename; a file past 8 KB refused,
  never cut), `zset_edit` (the same on a text, for the test), `zset_search_url`, `zset_downloads`. Built into both
  browsers through Lua's libz shim (as zkr.c), and later into zenith-web-options with libz.
- zweb.c: `settings_read`/`settings_save` are zset's now (the JavaScript tick writes only its own line: the old
  `settings_save` wrote three lines and dropped every other). NetSurf's options come from the settings
  (`set_options`): text size, smallest size, zoom (the page's scale in halves: the desktop's times 100, 150 or 200 per
  cent: zplot.c's measuring follows halves only, so 125 is not offered), pictures and backgrounds, animations, adverts
  (NetSurf's adblock.css), Referer, the home page, the language (fetch_http.c's `Accept-Language`), the memory cache
  (from the next start: NetSurf sets its limit once). The window being chosen again reads the file when its time
  changed (`settings_changed`): the options set, every tab loaded again from the cache when the look changed (the
  zoom through `browser_window_set_scale`), and a JavaScript change asks "Switch these tabs now?" (never by itself).
- Cookies "until the browser closes" (`cookies session`): the file is removed at the end instead of written, and at a
  start that is not a hand-over; a hand-over still saves them for the other program.
- Sizes: `zset.o` 4,979 bytes of code in each browser (more than the 1.5 KB estimated: the table and its checks).
- Tests: tools/host/zset-test.sh (113 checks, ASan and UBSan; `zset-host-test` in tools/check.sh); both browsers
  build; tools/browser-host-test.sh passes (143 checks).

### 12.2 Step 2: zenith-web-options (2026-12-19)

- `ports/netsurf/zenix/zoptions.c`, `/bin/zenith-web-options` (package `zenith-web`; built with libz and the browsers'
  own zset.c): a kit window of tabs (`zt_tabs`), each control naming its setting; a change is written at once with
  `zset_set` (one line) and, when the browser started it (`-p`), said on its output, a pipe the browser polls in its
  loop (`options_read`: "settings", later "clear history", "clear cookies", "clear cache", "logins"). Undo puts back
  the tab's settings as the window opened; a field's text is taken at Return (or when the window closes), checked
  by the file's own rule (`zset_edit`), a wrong one refused with the reason. Each tab's first control has the keys
  when the tab is chosen (Ctrl+Tab), so the window is used from the keyboard.
- The browser: the menu Page has "Options...", the keys file the action `options`, default **Ctrl+O** (the design's
  Alt+O cannot be bound: the keys parser knows Alt only with the arrows, display/keys.h), `-u` the page shown (for
  "This page").
- Layout at 640 x 256 (measured, FS-UAE): the window 600 x 183 (the kit's sizes after D108); the bar sits in the
  bottom row between Undo and Close, so a message never pushes the buttons out of the window (the first run showed
  that: the bar above them took 22 lines the window did not have).
- Test: tools/webopt-test.sh (FS-UAE, 640 x 256 pretend card): Ctrl+O from zenith-web, every tab's controls inside the
  window (their places from `-v`), the text size, smallest text, zoom and pictures changed by keys and told to the
  browser, which lays its page out again, Undo, "This page", Esc; screenshots of every tab.

### 12.3 Step 3: search and https first

- zweb.c `go()`: typed text that is words (a space, or neither a dot, a colon nor "localhost") goes to the search
  address (`zset_search_url`: the words encoded, spaces as +); a name without a scheme is tried as https:// when
  https-first is on. When that page fails (NetSurf's about:query/fetcherror for the address made), the bar says no
  secure page came and offers "Try http://" (never by itself).

### 12.4 Step 4: the downloads folder and "Ask where to save"

- zdl.c: the folder is the setting's (`~` the home). With download-ask the kit's chooser (`zt_choose`, save mode)
  asks while the file already comes in: the answer moves it (a rename, or a copy and a removal across disks; never
  over another file: then it stays in the folder and the bar says why); Cancel stops it and removes it; a download
  finished before the answer waits for it. One chooser at a time: a second download meanwhile goes into the folder.

### 12.5 Step 5: the Scripts tab, pop-ups

- The tab: "Use JavaScript" (disabled when /bin/zenith-web-js is missing; a line says whether the FPU build runs here,
  asked as zenith-web asks: fpu(FPU_INFO) and /usr/lib/fpu/zenith-web-js), the script time (5 s to 10 min) and
  memory (2 to 16 MB) as segments, pop-ups. The browser's own "Switch these tabs now?" (step 1) follows a change.
- zpopup.c: with popups no, window.open's tab is held back and the bar offers "Open it" (`zweb_offer_tab`).

### 12.6 Steps 6 and 7: saved logins

- Zenix patch **0036** (`ports/netsurf/patches/0036-login-capture.patch`; taken as 0034, renumbered when main's D111
  and D113 took 0034 and 0035): box_textarea.c
  (Return in a field) and interaction.c (a submit button) call the front end's `zweb_form_sent(form, page, bw,
  native)` **after** the form's submit event: native when the browser sends it, else a script cancelled it and posts
  the fields itself. Calling it after the event (the design said before) lets the GET rule apply only to forms the
  browser really sends: the first host run showed a script's login form without a method (GET by default, cancelled
  by its script) wrongly refused as "sent with GET".
- `ports/netsurf/zenix/zlogin.c`: the rule of 6.1 (one password field; the user field `autocomplete="username"` or
  the last text field before it; the values from the DOM), the bar of 6.2 (Save / Never for this site / Not now;
  Update / Not now), the keyring entries of 6.3 (`web-form`, `web-form-http`, the host `HOST:PORT`), the refusals of
  6.5 (GET: also kept out of the history by `zstore_hide_next`; https to http; a locked or stale keyring said once;
  too long for the keyring; the never list `logins-never`, mode 600). Filling (6.4) when the page shown has loaded:
  by itself on https with one saved login of the site (`logins-fill auto`), else offered in the bar (two users as
  buttons); the values as typed: the field's text, its DOM value and, in zenith-web-js, the input and change events.
  `-v` lines name the site and what happened, never a user or a password; zauth.c's HTTP-login lines name no user
  either now.
- Sizes (m68k, -Os): zlogin.o 5,472 bytes of code and 517 of data; with step 1's zset.o (5,056) and the smaller parts
  (the options pipe, the clear actions, search, the downloads asked, pop-ups held back) zenith-web's image grew from
  1,119,136 to 1,126,064 bytes and zenith-web-js's from 2,026,364 to 2,033,256 before main was merged (about 7 KB
  each, the 6.5 KB estimated in section 8 plus zset's table).
- Tests (PC, tools/browser-host-test.sh with zlogin.c, the bar and a stand-in keyring, tools/host/zlogin-host.c): a
  plain form (tools/tests/browser/login.html) over HTTP: Save asked and the page called not secure, the keyring entry
  `web-form-http` / alice / `127.0.0.1:PORT`; the next visit offers alice, the click fills the form, the server gets the
  saved user and password; another password: Update; Never for this site, then not asked; a GET form refused and its
  address kept out of the history; a locked keyring said once, nothing offered; a script's login (onsubmit cancels,
  fetch posts) noticed; no password in any file of the home or in the log lines, no user in the login lines.
- Tests (FS-UAE, tools/weblogin-test.sh: the real keyring, keyringd and tlspipe, a test CA): user logs in (the
  keyring opens) and saves a site's login with `keyring add web-form alice rsa.test:PORT`; zenith-web opens the
  https login page and fills it in by itself ("filled"), the button sends it and the server gets alice and the
  keyring's password; an http login page typed into: the bar asks (Save / Never for this site / Not now, "This page
  is not secure"), Save is clicked, `keyring list` shows both entries; no password in the serial log or the kernel's.

### 12.7 Step 8: the Privacy and Logins tabs

- Privacy: cookies kept or only until the browser closes, Clear history / cookies / cache (asked in the bar; sent to
  the browser: `zstore_clear_history`, `zstore_clear_cookies` through urldb's iterator, `llcache_clean`; off when the
  window was not opened by a browser, which holds them), the memory cache's size, Referer.
- Logins: the two ticks, a list of the keyring's web entries (site without its scheme's own port, "(http)" and
  "(page login)" marked; never a password), Remove, Remove all (asked), the never list's count with Forget, and
  "N saved here; M of 256 passwords in the keyring" (or the keyring's state). zenith-web-options: 20,064 bytes.

### 12.8 Step 9: the fonts' faces (after main was merged: D109's zplot.c)

- zplot.c `face()`: the page's sans-serif (and cursive, fantasy) text in font-sans, serif in font-serif, monospace in
  font-mono; bold NAME-medium or NAME-bold when that file is installed, else NAME; a face whose .ttf is missing is
  Go's (said once with -v). The names are looked up once a setting (a file's look, `access`), not a text run. A
  changed face gives the browser's fonts back (`zplot_free_fonts`) and the tabs are laid out again. zfont.h's sizes
  are Go's em (its Latin-1 extent): another face is drawn at the same lines, its own widths measured.
- The Pages tab: a row "Fonts" of three buttons (Text, Serif, Fixed); a click steps to the next face of
  /usr/share/fonts/truetype (its -medium, -bold, -italic files left out). Zenix ships Go and Go Mono only, so today
  the choice is those two; any other TrueType file put there shows up.
- The merge with main took D109's `script-memory auto` (0: a quarter of the fast RAM free, 8-32 MB; 8192, the old
  default, read as auto) into zset.c's table: a number setting may have a word for 0. The Scripts tab offers Auto, 4,
  16, 32 and 64 MB.

- 640 x 256, found in FS-UAE: the window manager opens the window with its inside at line 58, so the inside may be
  198 lines at most. The kit's table and list are six rows high at least (ztw.c, zt.c): the Logins tab drew its list
  as a canvas of four rows (a line with the keyring's count, three logins; Up, Down, Del, a click) and put its two
  ticks and three buttons in one row; the tallest tab is then General (seven rows) and the window 450 x 188 at the
  test's text size. tools/webopt-test.sh checks the inside against 198 lines.

### 12.9 What is left (later steps, not built)

- Step 10, scripts off per site inside zenith-web-js; step 11, form-less logins; step 12 (decision 2), showing a
  saved password after the login password is typed again. Forms with several password fields (a sign-up, a password
  change) are not saved; a form a script makes after the load is not filled.
- The infobar's buttons cannot be pressed from the keyboard (the kit's ZW_INFOBAR takes no focus): the login
  question needs the mouse. A kit change for D108's owner, said to the main session.
- The login patch was renumbered 0034 -> 0036 at the merge (main's D111 and D113 had taken 0034 and 0035 meanwhile).

### 12.10 D116: "Keep full script source"

- Round 11 (docs/d94-render.md section 22) made QuickJS keep a function's source for `Function.prototype.toString()`
  only when it is at most 2 KB (Zenix patch 0037: every function held its own copy, 2.1 MB of the shop page's peak).
  A page that reads a long function's text back (rare: some frameworks' feature tests) then sees
  `function f() { [native code] }`. D116 lowered the default cap to 256 bytes (QuickJS's `zqjs_source_max`: the
  shop page's JavaScript at its most 5,475 -> 5,133 KB on a 32-bit PC; docs/d94-render.md section 23). The setting **`script-source yes|no`** (default no; zset.c's table) and the Scripts
  tab's tick "Keep full script source" remove the cap: zweb.c sets QuickJS's `zqjs_source_max` (Zenix patch 0038 made
  the constant a variable) to no limit when the settings are read, at the start and after a change, so it applies to
  the next script compiled. tools/host/zset-test.c checks the line; tools/browser-host-test.sh checks a 2.4 KB
  function's toString() with the setting on (its source) and off (native code). *verified* (the PC tests).
