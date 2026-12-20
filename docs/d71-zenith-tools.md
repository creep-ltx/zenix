# D71: Zenith's small tools, batches 1 and 2

The partner's order (docs/decisions.md 2026-12-14, "Order of the remaining Zenith work", step 2, and "Documents"):
the small tools after the editor. Batch 1 is six programs: a calculator, a system monitor, screenshots, software and
updates, a Markdown viewer, help and fonts. Later batches (not here): archives in Files, NFS and SFTP places in Files,
the PDF viewer. Revision 1, 2026-12-14, branch `d70-tools`: the design (sections 1-10), then the programs as built
(section 11 on). Batch 1 built on the same branch (section 11). Revision 2, 2026-12-15, branch `d71-tools2`: batch 2 (the
screenshot's speed, archives, network places in Files, the PDF viewer), its design in section 12, as built in 13.

The partner's two reminders for this batch, binding on every tool:
- **Modern in look and behaviour:** layouts of a desktop app of today (a header with the main actions, a sidebar
  where there are places, tabs where there are views, a search field), generous spacing on the theme's grid, standard
  keys (Ctrl+C, V, Z, F, Q, W; every key in the program's keys file), empty states that say what to do, progress and
  errors inline (a bar in the window), never a modal requester, the window's size remembered. The same layout in
  every theme: Heritage gives the classic look, not a classic layout.
- **Modern, not bloated:** tens of KB of 68k code each, a start in a blink, no background service, no animation for
  its own sake, nothing linked beyond libz, libdisplay and libzt (and the decoder programs, started on demand). A
  nicety that costs real size or speed is left out and said in section 11.

## 1. In plain words

| Program | What it does |
|---|---|
| `zenith-calc` | a calculator: a typed or clicked expression (precedence, brackets) with its result as you type; a programmer mode (hexadecimal, decimal, octal and binary at once, AND/OR/XOR/NOT, shifts and rotations, 8/16/32/64-bit words, signed or not); a tape of past results; copy and paste through the desktop's clipboard |
| `zenith-monitor` | the machine at a glance: how busy the processor is (a graph), chip and fast memory, the network's traffic (a graph), the disks' use, the uptime; the processes (sortable columns, a search, end one after a confirmation in the window) |
| `zenith-shot` | screenshots: the whole screen, a window, or a region dragged out; a delay; saved as PNG in `~/Pictures` under a name you can change, or copied; a desktop key takes one at once |
| `zenith-software` | software and updates over zpkg: installed and available packages with their descriptions and a search, install and remove, "Check for updates" and "Update all" (`zpkg -Syu`) with the output shown as it comes, and "restart to finish" when zpkg says so |
| `zenith-mdview` | a Markdown viewer: headings, emphasis, lists, quotes, code blocks, tables, links (a local `.md` opens in the window, with Back; an address is shown and copied), pictures through the decoder programs, find; opens `.md` from Files |
| `zenith-help` | help: the manual pages (`/usr/man`) and documents (`/usr/share/doc`) with a search, links between pages, drawn by the viewer's renderer; a Fonts view: every TrueType and Amiga bitmap font, samples at several sizes, install a font file |

## 2. Where they fit (read from the code)

- **One window drawn by the program, the kit's pieces where they fit.** zenith-view, zenith-files and zenith-settings
  draw their own windows with libzt's drawing (`zt_fill`, `zt_part`, `zt_text`, the theme's colours and fonts) and
  take the kit's widget windows for small things (zenith-view's keys list). libzt's list has one text a row; a table
  (columns, a header to sort by), a header bar, a sidebar, a canvas are not kit widgets yet. The tools share these
  as **one small local module** (section 3), never a copy a program, and section 11 names the kit change that would
  replace it (the other helper owns libzt now: no change to `display/zt`, `display/server`, the themes or the other
  programs from this branch).
- **Packaging:** each program is `/bin/zenith-NAME` in the package `zenith`, as every Zenith program so far (D70 13
  planned packages a program; as built they are one package, and the launcher's `.app` files are that package's
  folder). Each has a launcher entry (`display/zenith/apps/NAME.app`, which is also the panel's Programs menu), file
  types where they open files (`types` in the `.app`: Markdown for the viewer, fonts for help), a manual page, and a
  test (section 9).
- **Icons:** the theme's icon set is data drawn by `tools/mkicons.py` (D70 24.2) and its names are libzt's
  `zt_iconname` (`ZI_*`). A new icon name is a kit change; the tools take the nearest existing icons (calc: `program`,
  monitor: `screen`, screenshots: `picture`, software: `package`, Markdown: `document`, help: `info`) and section 11
  asks for their own (`calculator`, `monitor`, `camera`, `software`, `help`) in the icon set.
- **Settings and keys:** `~/.config/zenith-NAME/keys` (the one keys format, `display/lib/keys.c`, `-K` prints the
  defaults) and `~/.config/zenith-NAME/settings` (`setting value` lines; the window's size kept there at the end:
  `window W H`).

## 3. The shared module: `display/ztools/`

Linked into each tool (static, `--gc-sections`: a tool keeps what it calls). Not a library of the system; the kit
change in section 11 moves what proves itself into libzt.

- **`zx.c` / `zx.h`, the frame** (gone since D112, docs/d112-zenith-prefs.md 10.4 A: the tools are made of the
  kit's classes; zx.c keeps the settings file, the verbose lines and zenith-irc's text helpers): a program's one window (`zx_open`: the remembered size, `WF_MOTION`, the menus), a
  header bar (title, buttons on the right), a sidebar (rows with icons, a search field at its top), tabs (segmented,
  in the header), buttons and toggles drawn from the theme's parts with hover and press, a **table** (columns with
  widths in units, right-aligned numbers, a header to sort by, a selected row, the rows a callback gives, virtual:
  only rows in view are drawn), a scroll bar, a one-line field (the kit's line editing keys: left/right, Home/End,
  Backspace, Del, Ctrl+A/E/U/K, paste), an **inline bar** (a message, an error or a question with buttons, at the top
  of the content, never a requester), a status line, a progress bar. Damage is kept as a set of rectangles of named
  parts (header, sidebar, content, bar, status): an event marks the part it changed and the pass draws only those,
  each one `DPY_DRAW` batch (D70 8.5).
- **`zrun.c`, a command and its output:** a program started with a pipe for its output (both streams) and one for its
  input, read in the program's own loop (`sys_evwait` on the display's port and the pipe, as zenith-view waits for its
  decoders): every line handed to the program as it comes, the end and its status. When the line read so far is
  sudo's question (`[sudo] password for NAME: `) the program shows its password field in the inline bar and writes
  the answer into sudo's input, then forgets it (cleared in memory).
- **`mdr.c`, Markdown laid out:** section 5.
- **`pngw.c`, a PNG written:** rows in, a PNG out (`IHDR`, `IDAT` chunks of at most 32 KB as miniz's tdefl gives them,
  `IEND`; a CRC table of 1 KB made once). tdefl is gzip's own compressor (`user/miniz/miniz_tdef.c`): no second
  deflate. Its state (about 300 KB) is allocated for the save and freed after.

## 4. The programs

### 4.1 zenith-calc

- **Standard:** one line holds the expression as typed (digits, `+ - * / %`, `^`, brackets, `sqrt`, a unary minus),
  the result is shown below it as it is typed (in the dim colour) and set when Return or `=` is pressed; the
  expression and its result then go on the **tape** (a list at the right, or below on a narrow window). A click on a
  tape line puts its result into the expression. Buttons: a keypad in a grid on the 4-pixel grid (digits plain,
  operators in the window colour, `=` in the accent), `C`, Backspace, brackets, `±`, `%`, `√`, `x²`, `1/x`.
- **Numbers:** decimal, not binary: a sign, 18 digits and a power of ten (64-bit integers through libgcc), so 0.1 + 0.2
  is 0.3 and a result is shown with up to 16 significant digits, then in E notation. No floating point library
  (Zenix's programs have none; soft-float doubles would cost about 6 KB and binary rounding). Division by zero and
  overflow say so in the result line ("Cannot divide by zero").
- **Programmer:** a 64-bit integer; the word size (8, 16, 32, 64 bits) and signed/unsigned choose how it is cut and
  shown; the four bases are shown together (binary in groups of four, over two lines at 64 bits), the input base
  chosen by clicking one (or `Ctrl+H`, `Ctrl+D`, `Ctrl+O`, `Ctrl+B`); operators `& | ^ ~ << >>`, `rol`, `ror`, `mod`
  in the expression; the keypad gains A-F. A click on a bit of the binary row flips it.
- **Keys:** the keyboard types into the expression; Return or `=` evaluates; Esc clears; Ctrl+C copies the result
  (`CLIP_TEXT`), Ctrl+V pastes a number (or an expression) from the clipboard; Ctrl+L clears the tape; Ctrl+M (or a
  header toggle) switches the mode; F1 the keys. The mode, word size and base are kept in the settings.

### 4.2 zenith-monitor

- **Views (tabs in the header):** Overview, Processes, Disks.
- **Overview:** four cards on the grid: Processor (a graph of the last 60 seconds and the figure now), Memory (chip
  and fast as bars with used/total, the shared code and what sharing saves), Network (a graph of received and sent
  bytes a second, each interface's totals), System (the uptime, the CPU and machine as the kernel names them, the
  processes, the clock).
- **How busy the processor is:** first an estimate (10 times a second the processes' states, a sample busy when a
  process other than the monitor was ready to run). Since fix-idle-slip (2026-12-20) the kernel's own idle count
  replaces it as planned here: D72's `cpu` in `struct uproc`, slot 0 the ticks at which the idle process ran. The
  figure is the share of the last second's ticks at which it did not run; the 320 calls a second of the estimate are
  gone (one `SYS_procinfo` a second), and "estimated" is no longer written under it.
- **What a second costs (fix-idle-slip, measured in FS-UAE, the 68EC020 with 4 MB of fast RAM and a 16-bit Picasso
  II+, Zenith at 800 x 600):** the overview used to be drawn whole each second (the memory and system cards filled,
  both graphs moved by a copy): the display server then pushed about 250,000 pixels a second to the card and the
  machine was 9% idle with nothing else running (the kernel's idle count over 10 s). Now only what changed is drawn:
  a figure or line whose text changed (cleared only as far as its text reached), a memory bar whose length changed,
  and in each graph the rows of a column between its old and new heights. The same machine is 80% idle with the
  monitor open, and that 20% is what the monitor itself costs (`tools/idle-test.sh`; emulator figures).
- **Memory:** free chip and fast from `SYS_meminfo`; the totals from the kernel log's `mem:` line (the way ports/common's
  `AvailMem(MEMF_TOTAL)` reads them); a process's memory from `struct uproc` (`mem`, `shared`). The kernel does not
  say how much of a process's memory is chip or fast: the table shows its total (section 11).
- **Network:** `SOCK_IFLIST` through a socket (ifconfig's way), the counters' difference a second.
- **Disks:** `SYS_mountinfo` and `SYS_statfs_mount` (df's way): the mount, its device, a bar of the used part, used,
  free and total.
- **Processes:** a table (name, PID, state, memory, shared code, nice), sorted by a click on a column's header (a
  second click turns the order), a search field filtering by name; the selection kept by PID across samples; "End
  process" (Del, or the header's button) asks in the inline bar ("End sh (PID 42)?" End / Cancel) and sends SIGTERM,
  and SIGKILL with "Force" when it is still there after 2 seconds. The kernel's own rule says who may.
- **Cost:** sampling is once a second (states 10 times), the window draws only what changed: the graphs' new column
  and their figures, a table row whose text changed. Nothing is sampled while the window is minimised; on the
  Processes view the graphs are not drawn but still sampled (cheap).

### 4.3 zenith-shot

- **The window:** three choices in a segmented control (Screen, Window, Region), a delay (0, 2, 5, 10 s), "Take
  screenshot" (the accent). After a shot: a preview scaled to the window, the file's name in a field
  (`Screenshot YYYY-MM-DD HH.MM.SS.png`, the time of the shot), Save (to `~/Pictures`, made when missing), Copy, Open
  (zenith-view), New. Saving says where in the inline bar; a failure says why there.
- **Window:** the window under the pointer after the delay, or the one focused before zenith-shot's own window, frame
  included (`RM_WINS`'s frame rectangle). **Region:** the screen as it is, shown dimmed in a window without a frame
  over the whole screen below the panel (`WK_GUEST`: no server frame); a drag marks the region (its size shown), the
  release takes it, Esc cancels. The panel's band cannot be chosen this way (the panel stays in front: section 11).
- **From the desktop's key:** `zenith-shot -s` takes the whole screen at once, saves it and shows a small window for
  4 seconds (the name, Open, Copy), then ends; `-r` starts the region choice at once; `-w` takes the focused window.
  The session gets a default key when its keys file has no line running zenith-shot: **Amiga+Help** (the Amiga has no
  Print key; the Help key is in the same place on its keyboard), and **Shift+Amiga+Help** for a region. Both are
  ordinary `run` lines of the keys file (`<A-Help> run zenith-shot -s`): the user changes them there.
- **The pixels:** the display server's existing remote-control path, `DPY_REMOTE` `RM_PIXELS` (D24 parity: the
  screen's pixels as `0x00RRGGBB`, the overlays blended, no pointer; `RM_WINS` for windows), in pieces of at most
  `DPYR_PIXMAX` bytes. It answers only root (it was made for wasabid). So that a user can take a screenshot of their
  own desktop without a change of the server's rule in this branch: **section 6**.
- **The clipboard:** `DPY_CLIP` holds at most 64 KB (`DPY_CLIPMAX`). Copy puts the PNG there with the new type
  **`png`** when it fits (section 8); a larger one is saved first and the file's path goes on the clipboard as text,
  said in the bar ("Copied the file's path: the picture is larger than the clipboard's 64 KB"). Section 11 asks for a
  larger clipboard or a clipboard by file.

### 4.4 zenith-software

- **Sidebar:** Installed, Available, Updates (with a count), and a search field (filters names and descriptions).
  **Content:** a table (name, version, state) with the description of the selected one below it (`zpkg -Si NAME` for
  available ones, `zpkg -Qi` for installed ones), and its action button: Install, Remove (an inline confirmation), or
  Update. The header: "Check for updates" and "Update all".
- **Through zpkg alone:** the lists are zpkg's own output, read through `zrun`: `zpkg -Q` (installed), `zpkg -Ss`
  with no word (every package of the stored list with its whole description), `zpkg -Qu` (updates); the actions are
  `zpkg -Sy`, `zpkg -Syu`, `zpkg -S NAME`, `zpkg -R NAME`. zpkg stays the one place that knows packages; the window
  parses lines, never its files.
- **Privileges as today:** zpkg's changes are root's. Root runs zpkg itself. Another user runs `sudo zpkg ...`
  (sudo's own rule: members of wheel, their own password, remembered 5 minutes): sudo reads the password from its
  standard input (zpw.c `read_secret`), so the window answers sudo's question from an inline password field
  (section 3, `zrun`). No new privilege path, no stored password. A user outside wheel gets sudo's own refusal in the
  bar ("NAME is not in the group wheel ...").
- **Progress:** zpkg prints a line a step; the window shows the last line in the bar with a progress bar that moves
  a step for each package of the plan, and the whole output in a log view (a "Details" toggle). The end: "Everything
  is up to date", the packages installed, or zpkg's last error. **A restart:** when zpkg's output says "to finish:
  reboot", the bar says "Restart to finish the update" with a Restart button (`sudo reboot`, or `reboot` for root).
- **Empty states:** no stored list yet: "No package list yet. Check for updates fetches it." with the button.

### 4.5 zenith-mdview (a program of its own)

zenith-view is a picture viewer (and is being changed by the other helper now); a document viewer is its own window,
its own keys and a renderer zenith-help shares. So: `zenith-mdview FILE`.

- **The partner's Markdown (ports/markdown) was read first.** Its renderer (`md.c`, 82 KB of source) lays Markdown
  out into a grid of character cells for a terminal (`RCell`: a code point and pen colours, rows wrapped to a width in
  columns, boxes drawn with line characters), on AmigaOS's types and tui.library's boxes. Zenith draws proportional
  smooth text, so its layout (widths in pixels, several fonts, pictures in pixels) is a different job; the parsing
  could be shared only by splitting upstream's file, which stays the partner's and unchanged (its README's rule).
  So `mdr.c` is a new, small parser and layout for Zenith, following the same subset as the partner's tool (its
  README's list: headings, emphasis, lists, task lists, quotes, code blocks, tables, links, pictures, rules).
- **The model:** the file is parsed into blocks (heading 1-6, paragraph, list item with its level and marker or
  check box, quote level, fenced or indented code, table with alignments, rule, picture); a block's inline text into
  runs (plain, bold, italic, code, link, strike). Layout wraps runs at spaces to the window's width in the theme's
  fonts (`zt_textw`): headings in the head and bold fonts, body in the UI font, code in the mono font on the field
  colour, quotes with an accent bar, tables with column widths from their cells (shrunk to the width, cells wrapped),
  pictures scaled to the width. The layout is lines with their y; drawing walks only the lines in view; a resize lays
  out again (measured: section 11).
- **Links:** a click on a link: a local `.md` (relative to the file) opens in the same window, Back (Alt+Left, BS)
  goes back; `#anchor` scrolls to the heading; an address (http, https, mailto) is shown in the bar with "Copy
  address" (there is no browser yet). Hover shows the target in the status line.
- **Pictures:** a local picture through the decoder programs (imgload, as zenith-view: `/lib/img/NAME`), decoded at
  the width it is shown, uploaded in strips of 64 rows; a picture appears when decoded, the text does not wait. A
  remote one is a line naming it.
- **Find:** Ctrl+F opens a field in the header; matches are marked, Return goes to the next, Shift+Return the one
  before.
- **Keys:** arrows, Page Up/Down, Space, Home, End scroll; Ctrl+F and F3 find; Ctrl+C copies the link under the
  pointer or the address in the bar (a text selection with the mouse is left out: section 11); Ctrl+R reads the file
  again; q, Ctrl+W, Ctrl+Q close.
- **From Files:** `display/zenith/apps/markdown.app` with `types md markdown` (zenith-files opens by the `.app`
  files' `types`).

### 4.6 zenith-help

- **Sidebar:** Manual pages, Documents, Fonts; a search field above the list of pages. Manual pages are
  `/usr/man/NAME.txt` (where `tools/mkroot.sh` and zpkg put `docs/man/*.txt`), listed with the NAME line's summary;
  Documents are `/usr/share/doc/**/*.md` and `.txt` (none ship yet: the empty state says so). The search matches
  names first, then the summaries.
- **A manual page through the same renderer:** the page's text is turned into the Markdown model, not shown as raw
  columns: a line in capitals at the left margin is a heading; a line of the form "TERM  text" (two spaces or more
  after a term that starts within the first 8 columns) is a definition (the term in mono, the text wrapped beside
  it); other indented lines join into paragraphs; lines indented 8 or more after a blank line that read as code (an
  example) stay preformatted. A reference `NAME(N)` becomes a link to that page.
- **Fonts:** a list of every font: TrueType (`/usr/share/fonts/truetype/*.ttf`) and Amiga bitmap fonts
  (`/usr/share/fonts/amiga/NAME.font`, their sizes from the folder `NAME/`); the chosen one shown with a sample line
  ("The quick brown fox ...", digits, the Latin-1 letters) at 12, 14, 18, 24 and 32 lines (smooth for TrueType through
  `DPYFN_SMOOTH`; a bitmap font at each size it has), an editable sample text. **Install a font file:** a path field
  (or a file dropped on the window, `DND_PATHS`): a `.ttf` is copied into `/usr/share/fonts/truetype/`, an Amiga
  `.font` with its folder into `/usr/share/fonts/amiga/`; root copies itself, another user through sudo as in 4.4
  (`sudo cp`). The fonts the samples loaded are freed when another font is chosen.

## 5. The Markdown layout (mdr.c), the shared renderer

- **Parse once, lay out often:** blocks and runs in one allocation pool a document (strings are offsets into the
  file's own text, which is kept); a layout is an array of lines (y, height, the block, the first run and offset)
  made for a width. Drawing a line: its runs from the offset, cut at the width. A 100 KB file is about 2,000 lines;
  the layout is said and measured (section 11).
- **Fonts:** the theme's (`ZF_UI`, `ZF_BOLD`, `ZF_HEAD`, `ZF_MONO`, `ZF_SMALL`); headings 1-2 in the head font, 3-6
  in bold; italic has no font of its own in a theme (a kit change, section 11), so it is drawn in the dim colour; bold
  italic in bold.
- **Limits that say so:** nesting of lists and quotes to 8 levels (deeper is drawn at 8), a table to 16 columns, a
  line to 4 KB; a file over 4 MB is refused with the reason in the bar.

## 6. A user's screenshot: the grab helper (a privilege path, so a section of its own)

`DPY_REMOTE` is root's (displayd.c `remote()`: `m->uid != 0` is refused). The rule a user's screenshot needs is the
server's own rule for clients: a program may talk to the desktop when it runs as the desktop session's user
(`session_uid`, set by dlogin's `DPY_SESSION` or the first client) or as root. So:

- **`/lib/zenith/grab`**, a small program installed **set-user-id root** (mode 4755, root's), started only by
  zenith-shot through a pipe. It takes `info` (prints RM_INFO's size and depth and `RM_WINS`' windows as text lines)
  or `X Y W H` (writes the rectangle's pixels, rows of `0x00RRGGBB`, big-endian, to its standard output).
- **Its checks, in order:** it runs only as set-user-id (effective root); the real user is root: go on. Else (1) the
  server answers `RM_INFO` with a desktop shown (`RMI_SHOWN`) and a window manager; (2) **the real user may be a
  client of that desktop:** grab starts itself again (`sys_spawn`) with `-check`, that copy sets its user to the real
  one (`sys_setuid`, real and effective) and says hello to the display server (`dpy_open`): the server's own check
  (`-EACCES` for another user's program) decides, and the copy says bye at once; only its exit status 0 lets the
  parent go on. (3) The rectangle is checked against the screen. Nothing else is read: no window's contents of
  another console, no screen of a program's own (`RMI_SCREEN` is refused: "a program's own screen is in front"), no
  pointer.
- **What it cannot do:** it writes no file, takes no option from the environment, opens nothing but the display
  server's port, and ends after one request. Its pixels go only to its standard output, which is its caller's pipe.
- **Why not a change of the server here:** the server is being changed by another helper now; the right fix is
  small and belongs there (section 11: `RM_PIXELS` and `RM_WINS` for the session's user's own clients), after which
  grab is removed and zenith-shot calls the server itself. Until then the helper is the whole cost: one small file.
- **The tests** run grab as a user of the session (the pixels come back) and as another user (refused, said).

## 7. Speed and size (budgets; measured in section 11)

| Program | Budget (68k, the file) | Start (stock A1200 in FS-UAE, an emulator's figure) |
|---|---|---|
| zenith-calc | 60 KB | under 1 s |
| zenith-monitor | 64 KB | under 1 s |
| zenith-shot (+ grab) | 72 KB (+ 12 KB) | under 1 s |
| zenith-software | 64 KB | under 1 s, the lists after zpkg answers |
| zenith-mdview | 72 KB | a 20 KB file shown under 1 s |
| zenith-help | 80 KB | under 1 s |

The kit and libdisplay are about 45 KB of each (zenith-view is 76 KB): the tools' own code is the rest. Each is a
plain ZEXE program like the other Zenith programs (D70 8.4: ZEX2 for the kit is a later, measured step).

## 8. Interfaces (claimed in docs/claims.md and docs/frozen-interfaces.md first)

- **The clipboard type `png`** (a whole PNG file as the clipboard's bytes, at most `DPY_CLIPMAX`): claimed, frozen
  as a name and a meaning.
- **`/lib/zenith/grab`'s command line and output:** internal to the package zenith (one package ships both ends),
  not frozen.
- **The new launcher entries** (`calculator.app`, `monitor.app`, `screenshot.app`, `software.app`, `markdown.app`,
  `help.app`) and their `types`; the tools' keys and settings files: not frozen until the package zenith first ships,
  as the other Zenith programs' files (frozen-interfaces D70 stages 6-12).
- **The session's default screenshot keys** (section 4.3): lines of the existing keys format, no new action name.

## 9. Tests

`tools/ztools-test.sh` (FS-UAE, the A1200 with a pretend card of 800 x 600 x 32 as zsettings-test; its parts
`ZX_PART=calc|monitor|shot|software|mdview|help`, all by default; checks in `tools/ztools-check.py`):
- **calc:** an expression typed (`12*(3+4)-5/2`) and its result (81.5) from the program's verbose line and the
  tape; 0.1+0.2 = 0.3; programmer mode: `0xFF & 0x0F << 4`, 8-bit signed wrap, the four bases; Ctrl+C puts the result
  on the clipboard (read back by `ztgallery`'s clipboard line);
- **monitor:** the processes table lists `zenith` and `ztgallery`; sorted by memory; a `sleep 999` started and ended
  from the window (its PID gone); the memory figures equal `free`'s; the disks row of `/`;
- **shot:** `zenith-shot -s` as root and as the session's user: the PNG in `~/Pictures` decoded on the PC equals the
  card's dump (pixel for pixel, no pointer); a region and a window; grab as another user refused;
- **software:** against a package repository on the test image (`file://`-style mirror the zpkg tests already use)
  the lists, a search, an install and a remove through the window (root), and the sudo password path as `user`;
- **mdview:** a test document (every block kind, a picture, a table, a link to a second file) laid out; the second
  file opened by a click; find;
- **help:** a manual page opened from the search (its heading drawn), a link `ls(1)` followed; the Fonts view's
  samples; a `.ttf` installed (root).
- **Screenshots** of each tool in Daylight, Heritage and Undercity, and at 640 x 256, kept in the output folder
  (`ZT_SHOTS`).
- The host tests: `tools/ztools-host-test.sh` (the PC): the calculator's numbers against Python's `decimal`, the PNG
  writer's files read by PIL, the Markdown parser's blocks for a set of inputs.

## 10. Order of work (my hours)

1. Design, claims, the shared module, pngw and the host tests (6)
2. zenith-calc (4)  3. zenith-monitor (6)  4. zenith-shot and grab (6)  5. zenith-software (6)
6. mdr.c and zenith-mdview (8)  7. zenith-help (5)  8. the FS-UAE test, screenshots, sizes, the review (6)

## 11. Batch 1 as built (2026-12-15, branch `d70-tools`)

### 11.1 What was built (against sections 1-6)

- **The six programs and the helper** as designed, each `/bin/zenith-NAME` in the package `zenith`, a launcher entry
  (`display/zenith/apps/`: Calculator, System Monitor, Screenshot, Software, Markdown with `types md markdown`, Help
  with `types ttf font`), a manual page, its keys file (`-K`) and settings (the window's size kept).
- **The shared frame** `display/ztools/zx.c` (about 10 KB of 68k code): the window and loop, the settings file,
  header segments, buttons, a table (columns, sort header, hover, scroll bar, virtual rows), fields over libz's line
  editor, the inline bar (messages that time out, questions with buttons, a password field), progress, the theme's
  mono font fixed width (`zx_mono`, see 11.4). `zrun.c` (a command's output whole, streamed, or as a job with sudo's
  question answered), `pngw.c`, `mdr.c`, `calcnum.c`.
- **Departures from the design, each with its reason:**
  - zenith-shot keeps no whole picture where it need not: `-s` streams the helper's rows straight into the PNG file
    and a thumbnail (an 800 x 600 grab is 1.9 MB; the 8 MB test A1200 had 1.1 MB of fast RAM free, and the first
    version's growing buffer failed there); the region's dimmed screen is uploaded as strips while it streams, and
    after the drag only the region is read again (the screen behind the region's window is drawn again first, so a
    change in those 0.6 s, the clock, is taken). The window's "Screen" keeps the picture (for its preview, Save and
    Copy) and, when that memory is not there, saves it straight into its file instead and says so.
  - The region's window (`WK_GUEST`) was placed at 0,0 by the session in the test (the panel stays in front of it):
    the drawing maps window to screen coordinates by the window's inside origin either way.
  - zenith-mdview and zenith-help follow links by keyboard too (Tab chooses the next link, Return follows it, as a
    browser does); the tests use that.
  - The monitor never starts the network server for a look (a socket call would start `netd`, D11): it looks for
    `netd` in the process list first. Ended processes not yet waited for (zombies, state 5) are left out of the list.
  - The PNG's zlib header and Adler-32 are written by pngw.c: Zenix's miniz build defines `mz_adler32` as nothing
    (user/miniz/miniz.h), so tdefl's zlib mode wrote a wrong check (found by reading the PNG back with PIL).

### 11.2 Tests

- `tools/ztools-host-test.sh` (the PC, ASan and UBSan): 400 random sums, differences, products and quotients of
  decimals equal Python's `decimal` at 16 digits; 16 fixed cases (0.1+0.2, powers, percent, mod, errors); 12 cases
  of the programmer's words (8/16/32/64 bits, signed, rotations, shifts); PNGs of 1 x 1, 17 x 5 and 800 x 600 read
  back by PIL equal; the Markdown test document's text, links, table, tasks, code, anchor and find; 60 random
  documents of Markdown's signs laid out (this found an overflow in `md_text_of`, fixed).
- `tools/ztools-test.sh` (FS-UAE, the A1200 with 8 MB, a pretend card of 800 x 600 x 32 in Daylight, Heritage and
  Undercity, then 640 x 256; in `tools/check.sh`'s list): each tool driven by keys and its verbose lines and dumps
  checked (11.5 lists the results).

### 11.3 Sizes (68k, the files; the tools' own code is text of their objects at -Os)

| Program | File | Its own code | Budget (7) |
|---|---|---|---|
| zenith-calc | 83,636 | 21.4 KB (calc 12.4, calcnum 9.1) | 60 KB |
| zenith-monitor | 76,208 | 13.2 KB | 64 KB |
| zenith-shot | 89,020 | 17.9 KB (shot 14.7, zrun 1.8, pngw 1.4; miniz's tdefl about 9) | 72 KB |
| zenith-software | 75,808 | 14.6 KB (software 12.8, zrun 1.8) | 64 KB |
| zenith-mdview | 84,784 | 21.3 KB (mdview 7.9, mdr 13.4) | 72 KB |
| zenith-help | 101,536 | 32.0 KB (help 16.7, mdr 13.4, zrun 1.8) | 80 KB |
| /lib/zenith/grab | 8,848 | 1.9 KB | 12 KB |

Plus the shared frame (zx.c, up to 10.6 KB, less after `--gc-sections`). **Every program is over its budget by
12-22 KB:** the budget took libzt, libdisplay and libz as 45 KB; they are about 50-55 KB of each file (the theme
reader alone is 16 KB), with 64-bit division from libgcc in the calculator. The tools' own code is 13-32 KB. The
fix is the kit as a shared library (D70 8.4, D13's library stage): six tools open at once then carry it once.

### 11.4 Kit and server changes wanted (not made here: libzt and the server belong to another helper now)

1. **`RM_PIXELS` and `RM_WINS` for the desktop session's user** (displayd `remote()`: `m->uid != 0` refused): then
   `/lib/zenith/grab` and its set-user-id are removed and zenith-shot asks the server itself.
2. **A table widget, a header bar with segments, an inline bar and a canvas in libzt** (the frame zx.c builds them
   from the kit's drawing; zenith-files and zenith-settings have their own copies of the same pieces).
3. **The themes' `font-mono` is a proportional font** in Daylight (`font-mono go 14`; `term-font go-mono 14`): code
   in a document is not aligned. zx_mono loads Go Mono itself while the theme's mono font is proportional (one more
   font in the server's table); the theme files (tools/mkthemes.py) should name `go-mono`.
4. **Icons:** `calculator`, `monitor`, `camera`, `software`, `help` in the icon set (`zt_iconname`); the tools use
   `program`, `screen`, `picture`, `package`, `info` meanwhile.
5. **An italic font role** (`ZF_ITALIC`): italic is drawn in the dim colour.
6. **A larger clipboard or one by file** (`DPY_CLIPMAX` 64 KB): a screenshot larger than that is copied as its path.
7. **The kernel's CPU accounting** (a time a process in `struct uproc`, an idle count): done by D72 (`cpu`, slot 0 the
   idle count); the monitor reads it since fix-idle-slip (section 4.2).
8. **A frameless window kind above the panel** (`WK_OVERLAY`) for the region picker.

### 11.5 Results and speed (FS-UAE's A1200, a 68EC020 at 14 MHz, 8 MB; **an emulator's figures**, Zenith's minimum is a 68030 with 16 MB)

| | Daylight / Heritage / Undercity (800 x 600) | 640 x 256 |
|---|---|---|
| start, the window shown (the first start of all: 3.5 s, the keys file written; the Markdown viewer's first: 10.9 s, Go Mono's cache made by ttf2font) | calc 2.0-2.8 s, monitor 2.6-3.4 s, shot 1.1-1.5 s, software 1.9-2.6 s, mdview 2.7-3.5 s, help 3.5-4.3 s | 1.5-2.8 s |
| zenith-software's lists (zpkg -Q, -Ss, -Qu: 47 manifests read) | 14.4 s after the window | the same |
| the test document laid out (621 bytes, 540 pixels high) | 0.15-0.33 s | |
| zenith-shot -s, the screen saved (the helper's pipe and the PNG; the PNG's part) | Daylight 41 s (31 s), Heritage 38 s (24 s) with 4 probes; Undercity 426 s (388 s) with 4 probes, 232 s (224 s, 493 KB instead of 128 KB) by runs | 12.8 s (9.5 s) by runs |
| a region of 300 x 180 saved | 2.8-3.1 s | |

**The PNG's deflate is the slow part** (miniz's tdefl in C on a 68020: about 6-20 KB of pixels a second). Kept: runs
only (TDEFL_RLE_MATCHES), the fastest of the compressing modes measured, at the cost of a larger file for a noisy
wallpaper. Faster would be a deflate written for the 68k, or a stored (uncompressed) PNG as a setting for slow
machines: neither built (11.6). The other figures are the kit's (a libzt program's start is mostly the theme read and
the fonts asked for) and zpkg's.

All checks pass (FS-UAE, 2026-12-15: 31 checks in the three themes and at 640 x 256; the PC: ztools-host-test).

### 11.6 What is left

- **Not tested in FS-UAE:** installing and removing through zenith-software against a package repository (the zpkg
  tests' repository needs the network namespace and the A2065: the window was checked against `zpkg -Q`, `-Qi`, an
  empty stored list and `-Sy`'s error); sudo's password question answered from the window (the desktop in the tests
  is root's, so zpkg runs without sudo; `zrun.c`'s question test is read from sudo's source, `user/zpw.c`); grab let in
  for a desktop session's user other than root (refused for another user: tested).
- **Speed:** the screenshot's PNG (11.5); the kit's start (11.4: a shared libzt would also shorten it).
- **Left out, as the partner allowed for size:** tooltips, context menus, a text selection in the Markdown viewer, a
  wheel (Zenix has no wheel events), animations; the tape of the calculator is not kept; the monitor shows no chip/fast
  split a process.
- **Kit and server changes:** 11.4. **Later batches:** archives, NFS and SFTP places in Files, the PDF viewer.
- **Real hardware:** nothing of this ran on a real card.

## 12. Batch 2: the design (revision 2, 2026-12-15, branch `d71-tools2`)

The partner's order for batch 2: (1) the screenshot's save speed, (2) archives, (3) network places in Files, (4) the
PDF viewer. The two reminders at the top bind here too. As in batch 1, `display/zt`, the display server, the themes and
the other programs' drawing belong to another helper now: the new programs use libzt's API and the frame `zx.c`;
zenith-files gets one small, self-contained hook (12.3), made last on a fresh main.

### 12.1 The screenshot's PNG: a deflate for the 68k (`display/ztools/zdefl.c`)

Batch 1 measured (11.5) miniz's tdefl at 6-20 KB of pixels a second on the emulated 14 MHz 68020: an 800 x 600 screen
took 31 s (Daylight) to 388 s (Undercity's noisy wallpaper) for the PNG alone. tdefl is a general compressor (hash
chains, lazy matching, a dynamic code each block, 300 KB of state); a screen is mostly runs, repeated rows and a tiled
wallpaper. So a compressor of its own, written from RFC 1951, for that data and that processor:

- **Matching:** a hash of the next four bytes into 8,192 slots that keep only the last position (no chains to walk:
  one probe); before the hash, the last match's distance is tried again (a row like the one above: the distance is the
  row; a tiled wallpaper: the tile's width; a flat area after the Sub filter: 1 or 3). A match is compared four bytes at
  a time (the 68020 reads a longword at any address), up to 258; positions inside a match are not hashed (only its
  last, so the next row's match can start there). No lazy matching (tried on the PC: larger files for screens).
- **Noise:** after 256 positions in a row without a match the step grows (1 byte in 2, ... up to 1 in 32 looked up),
  the bytes stepped over go out as literals: a photo or a noisy wallpaper costs little more than storing it.
- **Codes:** level 1 writes the fixed Huffman codes straight out (one pass, nothing kept); level 2 keeps 8K symbols,
  counts them and writes a block with its own codes (lengths by the minimum-redundancy method of Moffat and
  Katajainen, then cut to 15 bits); level 0 stores. The default is 2; zenith-shot's setting `png-level 0|1|2`.
- **Around it:** the Sub filter on the 68k computes the three bytes' differences of a pixel at once (no carry between
  the bytes) and stores them as one longword; the Adler-32 is unrolled; one CRC-32 table for PNG, gzip and zip.
- **Memory:** 64 KB of input (32 KB of history), 32 KB of hash, 32 KB of symbols (level 2), 8 KB of output: about
  140 KB while it works (tdefl: 300 KB), nothing after.
- **Where else:** zenith-archive's gzip and zip writing (12.2). gzip's own command keeps tdefl (its `-9` wants the
  better ratio; the system's gzip is the main session's file).
- **Measured, not guessed:** `tools/png68k-test.sh` (FS-UAE, the A1200 with a 68EC020): two 800 x 600 screens made
  from the themes' pictures, written by zdefl at each level and by batch 1's tdefl; every zdefl PNG read back by PIL
  must be the screen pixel for pixel. Asm only if a measured loop needs it (13.1 says).

### 12.2 zenith-archive

- **What it opens:** tar (ustar and GNU long names; the old v7 header), tar.gz / .tgz, a lone .gz, zip (stored and
  deflate; encrypted members listed and refused), LhA (-lh0-, -lh1-, -lh4- .. -lh7-) and LZX. **No second reader:**
  LhA and LZX are Zenix's own readers of D33 (`user/arcread.h`: `lha_list`/`lha_extract`, `lzx_list`/`lzx_extract`,
  shared by unlha and Ahiru), zip is Ahiru's core reader (`ports/ahiru/upstream/core/zip.c`, MIT, already built into
  Ahiru), all through the same `struct arcsrc`/`arcsink` interface (`core/arc.h`); gzip's inflate is miniz's tinfl (as
  `gzip -d`). Only tar and gz are new readers, written to the same interface (`display/ztools/arcz.c`).
- **What it writes:** zip (deflate by zdefl, stored when that is not smaller), tar, tar.gz and .gz (one file) — new or
  added to. **LhA and LZX are read only**: Zenix has no LhA or LZX compressor (an LhA writer would be -lh5-'s encoder,
  a few KB; left for a later batch and said in the window: "LhA and LZX archives are read only: add makes a .zip").
- **The window:** a header (the archive's name, Extract, Add, a search field), a path bar inside the archive (its
  folders as places: a click goes in, Backspace up), a table (name with the kind's icon, size, packed, date; sorted by
  a click on a column), the selection with Shift and Ctrl as in Files. An empty window (no archive) says "Open an
  archive, or drop files here to make one" with New and Open buttons.
- **Extract:** the selection or everything, into a folder asked in the inline bar (a field with the archive's folder,
  "Extract" / "Cancel"; the default a folder named after the archive beside it, made when missing). A name leading out
  (`..`, an absolute path, a device name), a link, or a member over the space said by the readers' rules is refused
  and listed, never written; an existing file is never overwritten without the bar's question (Replace / Skip / Cancel).
  The progress is inline (a bar under the header: the member's name, done of total bytes), Esc cancels between blocks.
- **Drag out:** the selection dragged to Files (or the desktop) is extracted first into
  `~/.cache/zenith-archive/drag/N/` (with the bar's progress; while the button is held) and the drag is the paths of
  those files (`DND_PATHS`): Files copies them as from any folder. The cache is emptied at the next start.
- **Drop in:** files dropped on the window are added: zip and tar(.gz) are written again as a new file beside the old
  (the old members copied as they are, without unpacking for zip; through the stream for tar.gz), then renamed over it
  (never half a file); a .gz holds one file (adding says so); LhA/LZX: a .zip of the same name is offered.
- **From Files:** `display/zenith/apps/archive.app` with `types tar tgz gz zip lha lzh lzx` (Files opens by the
  `.app` types). **Extract here / to folder from Files:** Files has no context menu or action list yet (its menus are
  the window's; a right-click is the desktop's menu): the command line does it — `zenith-archive -x ARCHIVE [DIR]`
  (a small window with the progress, no questions: existing files are kept and said) and `zenith-archive -c NEW.zip
  FILE...`; section 13 asks for an "Open with / actions" list in Files, which would run them.
- **Keys:** Ctrl+O open, Ctrl+N new, Ctrl+E extract, Ctrl+A select all, Ctrl+F search, Return/double click open a
  folder (or a file: extracted to the cache and opened with its program), Backspace up, Del remove from the archive
  (zip, tar), F1 keys, Ctrl+W/Q close. All in `~/.config/zenith-archive/keys`.
- **Limits:** 20,000 members a listing (the table's `MAXENT`, said past it); a member's name 255 bytes; tar.gz is read
  as a stream (a listing reads it once, an extract once more: a 1 MB tar.gz on a 68020 is a few seconds each, said).

### 12.3 Network places in Files (NFS) and `zenith-connect`

- **What exists (read):** Zenix's NFS client is D23's `nfscd` (`mount -t nfs HOST:/EXPORT DIR`, a mount the kernel
  lists); Files already shows every mount as a place with the network icon. `mount` is root's (the kernel's rule).
  There is an ssh client (D21, `net/ssh`: transport, keys, known hosts, channels) and no SFTP (12.4).
- **The remembered places:** `~/.config/zenith-files/places`, lines `nfs NAME HOST:/EXPORT [OPTIONS]` (and later
  `sftp NAME USER@HOST[:PORT]/PATH`), `#` comments. No password is in it: NFS (AUTH_SYS) has none, and sudo's question
  is answered in the window each time (sudo keeps it 5 minutes, its own rule).
- **`zenith-connect`, a small program of its own** (the dialog Files would otherwise grow): the remembered places in a
  table (name, address, state: connected or not), Add (fields: kind, name, address, options), Remove, Connect,
  Disconnect, Open (in Files). Connect makes `~/Network/NAME` (the user's own folder: no privilege needed) and runs
  `mount -t nfs HOST:/EXPORT ~/Network/NAME` as root through `zrun_root` (root: itself; another user: `sudo`, the
  password asked in the inline bar, as zenith-software). Disconnect is `umount` the same way. Errors from mount's own
  words go to the bar. `zenith-connect -c NAME` connects one at once and ends (the window only for a question).
- **The hook in zenith-files (small, self-contained, done last):** the places list reads the places file after the
  mounts: a remembered place that is mounted is the mount's row (named by the place's name); one that is not is a dim
  row with the network icon; a click on it runs `zenith-connect -c NAME` and reads the places again when it ends; a
  last row "Connect to server..." runs `zenith-connect`. About 40 lines in `places_read` and the click, nothing else.
- **NFS over the Internet** is not offered (NFS has no encryption): the window says so under the address field.

### 12.4 SFTP: the design and the plan (not built in this batch)

No SFTP client exists (D21 put `scp`/`sftp` after ssh is in daily use; the partner approved both). A place in Files
needs SFTP as a filesystem, as nfscd is NFS's:
- **`/sbin/sftpfsd`** (a filesystem server like nfscd, `fs.sftpN`): ssh's transport and a session channel with the
  subsystem `sftp` (draft-ietf-secsh-filexfer-02, version 3, what OpenSSH serves), the FS messages mapped to SFTP's
  OPEN/READ/WRITE/CLOSE, OPENDIR/READDIR, STAT/LSTAT/FSTAT, SETSTAT, MKDIR/RMDIR/REMOVE/RENAME, READLINK/SYMLINK, with
  nfscd's caches (attributes, names) and request slots. Mounted by `mount -t sftp USER@HOST:/PATH DIR`.
- **Authentication without a stored password:** the user's ssh key (D21: `~/.ssh/id_ed25519`, no passphrase by
  default) is the normal way; a password is asked in zenith-connect's bar and handed to sftpfsd once through its
  start message, never written. The host key is checked against `~/.ssh/known_hosts`; an unknown key is asked in the
  bar with its fingerprint.
- **Who:** the server runs as the user who mounts (the key is theirs): the mount needs root today, so sudo starts it
  with the user's id (a mount option `uid=`), or the kernel learns user mounts (a later, separate design).
- **Size and plan:** about 15-20 KB of 68k code over the ssh library (shared code, D13), 6-8 hours with the tests
  (an OpenSSH server in a network namespace, as `tools/ssh-test.sh`, and the core fuzzed on the PC). A first step that
  is small and safe: an `sftp` command (get/put/ls) over the same core, then the server. Not built here: it is a new
  filesystem server and a privilege question (the key's owner), which the main session should place.

### 12.5 zenith-pdf: the approach

**Licences, read from the projects' own files (2026-12-15):**
- **MuPDF:** its `COPYING` is the GNU Affero GPL version 3, and its README: "either version 3 of the License, or (at
  your option) any later version", commercial licences from Artifex. AGPL-3.0-or-later code cannot be combined with
  Zenix's GPL-2.0-only: **ruled out**.
- **Poppler:** its `README.contributors` asks for "GPLv2 and later" contributions; the code it grew from, Xpdf, says
  (`README-XPDF`) "GPL, version 2 or 3 ... NOT licensed under any later version", so a GPL-2-only program could take
  those parts; but the PC's package names GPL-3.0-or-later parts besides, and Poppler is C++ (several MB, FreeType,
  a C++ runtime): far over a tool's size even where the licence fits. **Ruled out by size** (and the mixed parts).
- So **a small renderer of our own**, written from the PDF 1.7 specification (ISO 32000-1), GPL-2.0-only.

**The renderer (`display/ztools/pdf*.c`), in the order built:**
1. **The file:** the `startxref`, classic xref tables and xref streams (PDF 1.5), object streams, incremental updates
   (the newest wins), a broken xref rebuilt by scanning for `N G obj` (common in the wild). Objects parsed lazily into
   a pool; indirect references resolved with a depth limit; every length and offset checked (untrusted input).
2. **Streams:** FlateDecode (miniz's tinfl, already in every Zenith program through the PNG decoder) with the PNG
   predictors, ASCIIHex, ASCII85, RunLength; DCTDecode handed to `/lib/img/jpeg` (the picture decoders' programs,
   as zenith-view); LZW. Others (JBIG2, JPX, CCITT): the picture's place drawn grey and said in the status line.
3. **Pages:** the page tree (inherited Resources, MediaBox, CropBox, Rotate), the content streams (an array joined).
4. **Graphics:** the content operators' interpreter: the state stack (q/Q), the CTM (16.16 fixed point: no floating
   point library in Zenix's programs), paths (m l c v y h re), fills (nonzero and even-odd) by a scanline filler with
   4 x vertical anti-aliasing into the page's ARGB buffer, strokes as polygons (width, joins mitred or bevelled, no
   dashes at first), DeviceGray/RGB/CMYK colours (ICCBased by its alternate N), clipping by rectangles (a path clip as
   its bounding box at first: said), Form XObjects, Image XObjects (8-bit, 1-bit and indexed; scaled nearest).
5. **Text:** BT/ET, Tf, Td/TD/Tm/T*, Tj/TJ/'/", Tc/Tw/Tz/TL/Ts, the font's widths. Embedded TrueType
   (FontFile2) drawn through the TrueType renderer Zenith already has (display/ttf, the server's glyph rasteriser)
   where its API takes a font from memory; else (Type1/CFF embedded, or the standard 14 not embedded) the theme's
   sans and mono fonts at the size, placed by the PDF's widths, so the layout stays right even when the shapes are not.
   ToUnicode and the standard encodings give the text for find and copy.
6. **The window:** the page fitted to the width (default) or whole, zoom (50-400 %), a thumbnails sidebar (the
   pages drawn small, on demand, kept), page up/down, Home/End, a page field ("3 / 12"), find (Ctrl+F: the text
   layer's matches marked, Return next), a cache of the last 3 pages drawn at the zoom. Inline bar for errors and
   encrypted files ("encrypted PDFs are not supported" at first; RC4/AES with an empty user password later).
7. **Speed:** a page is drawn in strips of 64 rows (the window shows the first strip at once), the next page drawn while
   the user reads (in the program's idle, never a background process).

**What is left out at first, said in the window and in 13:** shading patterns (drawn as their average colour),
transparency groups and soft masks, blend modes, Type3 fonts, annotations and forms (drawn as their appearance
streams later), encryption, JBIG2/JPX, dashes and path clips.

### 12.6 Interfaces (claimed first in docs/claims.md and docs/frozen-interfaces.md)

- No new system call, message or port. The new files and lines, **not frozen yet, frozen when the package zenith
  first ships** (as batch 1's): the launcher entries `archive.app` (`types tar tgz gz zip lha lzh lzx`), `connect.app`,
  `pdf.app` (`types pdf`); `~/.config/zenith-archive|zenith-connect|zenith-pdf/` (`keys`, `settings`); zenith-shot's
  setting `png-level`; **the places file `~/.config/zenith-files/places`** (its line format, 12.3), shared by Files and
  zenith-connect; `zenith-archive -x|-c` and `zenith-connect -c` (the command lines Files runs); the drag cache
  `~/.cache/zenith-archive/`.

### 12.7 Tests

- `tools/png68k-test.sh` (12.1). `tools/ztools-host-test.sh` grows: zdefl at each level against Python's zlib (random
  data, runs, text, 0 and 1 bytes, 1 MB), PNGs read by PIL; the archive readers and writers against the PC's tar,
  gzip, zip/unzip and lha where present (made from files the test writes: never a downloaded archive); the PDF parser
  and renderer on PDFs the test writes itself (a small writer in the test: text, a path, an image, xref streams,
  object streams); a **fuzz step** for every parser: tar, gz, zip, the PDF objects and content streams (random
  mutations of the test's own files, under ASan and UBSan, a fixed number of rounds).
- `tools/ztools-test.sh` grows parts `archive`, `connect`, `pdf` (FS-UAE as batch 1, the three themes and 640 x 256,
  a screenshot each): archive: a zip and a tar.gz made on the PC opened, a member extracted and compared, files added
  and the archive listed again by `unzip -l` on the PC; connect: a place added and removed, the places file checked;
  pdf: a page of the test's PDF drawn, its text found, page 2 shown. NFS mounting itself is D23's test
  (`tools/nfs-emu-test.sh` needs the network namespace): connect is checked up to the mount command it runs.

### 12.8 Budgets (68k, the file) and the order of work (my hours)

| Program | Budget | Start |
|---|---|---|
| zenith-shot (zdefl instead of tdefl) | no bigger than batch 1's 89 KB | as batch 1 |
| zenith-archive | 96 KB (the kit's ~55, the readers ~25) | the window under 1 s after the kit; the listing as read |
| zenith-connect | 72 KB | as batch 1's tools |
| zenith-pdf | 128 KB | a text page within a few seconds on a 68020 |

Order: zdefl and its tests (4), zenith-archive (8), zenith-connect and the Files hook (4), zenith-pdf as far as it
goes (12+), the FS-UAE parts and screenshots (4).

## 13. Batch 2 as built (2026-12-15, branch `d71-tools2`)

### 13.1 The screenshot's PNG (zdefl)

- **Built as 12.1 says**, plus what the 68020 measurements asked for: a row like the one above (compared as
  longwords) is not filtered again: `zdefl_repeat` copies its bytes in the window and writes them as matches of the
  row's distance without a search, and the Adler-32 moves on from the row's two sums in O(1); a new row is filtered
  straight into the compressor's window (`zdefl_room`/`zdefl_commit`: no row buffer, no copy) with its check sums made
  in the same pass; the window slides by multiples of 4 (libz's `memmove` copies bytes when the ends are not
  aligned); the level-1 and level-2 loops are made separately by the compiler (no level test inside).
- **Levels and sizes (the PC, the same screens):** level 1 is ~12% larger than level 2 and a little faster; level 2
  is smaller than zlib -1 and within ~20% of zlib -6 (Undercity's screen: zdefl-2 158 KB, zlib-1 199 KB, zlib-6
  130 KB, batch 1's tdefl by runs 349 KB). A lazy level was tried and dropped (larger files).
- **Memory:** 64 KB of window, 32 KB of hash, 32 KB of symbols (level 2): ~140 KB while saving (tdefl: ~300 KB).
- **zenith-shot's size:** 89,248 bytes (batch 1: 89,020; zdefl 11 KB of code against tdefl's 9).

### 13.2 zenith-archive

- **Built as 12.2 says.** `display/ztools/arcz.c` (12 KB of code) gives one interface over the kinds: D33's LhA and
  LZX readers, Ahiru's zip reader (the same objects unlha and Ahiru build), tar (ustar, GNU long names, pax `path`)
  and gz read here, a tar.gz read through an inflating source (a read behind starts the stream again; a listing
  inflates it once). Writers: zip (deflate by zdefl; stored for small or already packed files; flag 11 for UTF-8
  names), tar (GNU long names past 100 bytes), tar.gz, gz. Adding or removing writes a new file beside the old one
  (zip members copied packed, without inflating) and renames it over.
- **The window** (`archive.c`, 23 KB) lists folder by folder, searches, sorts, marks (Space, Ctrl+click), opens a
  member with its program (taken out into `~/.cache/zenith-archive/open`), drags marked members out (taken out into
  `~/.cache/zenith-archive/drag` while the button is held: a big member makes the drag start late; "drag again" is
  said when the button was let go first), takes dropped files in. Extract, add, remove and new run as its own command
  line in a child (`-x`, `-a`, `-d`, `-c` with `-P` progress lines), read with `zrun`: the window keeps answering and
  Esc stops the child.
- **From Files:** the `.app` types open archives in the window. Files has no context menu or "actions" list, so
  "extract here" from Files is the window's Extract (or `zenith-archive -x`); 13.5 asks for an actions list.
- **Left out:** LhA and LZX writing (no compressor in Zenix), encrypted zips, ZIP64, renaming members, ownership in
  tar, a second member of a multi-member .gz.

### 13.3 zenith-connect and Files' network places

- **Built as 12.3 says:** `display/lib/places.c` (2 KB) reads and writes `~/.config/zenith-files/places` (comments
  kept, a bad line skipped); zenith-connect (9 KB of its own) adds (the name from the export's last part, made
  unique), connects (`mount -t nfs` through `zrun_root`: root itself, others through sudo with the password in the
  bar), disconnects, forgets, opens in Files; `-c NAME` connects at once. A mount made elsewhere shows within 2 s.
- **The Files hook:** 40 lines in `display/zfiles/main.c`: the places file read after the mounts (a connected place
  takes its mount's row and name; one not connected is a dim row; "Connect to server..." last), a click on those runs
  zenith-connect, the places read again when Files gets the focus back, no drop onto a place that is not connected.
- **SFTP:** not built (12.4: a filesystem server over the ssh library, ~15-20 KB, and a privilege question for the
  main session); zenith-connect says so when given an sftp address.

### 13.4 zenith-pdf

- **Licences:** 12.5 (MuPDF AGPL-3.0-or-later: ruled out; Poppler: mixed GPL parts and too big). Zenix's own
  renderer: `pdfobj.c` (13 KB: lexer, xref tables and streams, hybrid files, /Prev chains, object streams, the
  rebuild by scanning for `N G obj`, the filters Flate+predictors, LZW, ASCIIHex, ASCII85, RunLength, the page tree
  with inherited boxes, resources and /Rotate), `pdfdraw.c` (23 KB at -Os: the content interpreter, fonts, colours,
  images, Form XObjects, text collection), `pdfrast.c` (3.5 KB: paths at 4 x 16 samples a pixel, a glyph cache,
  images), the window `pdf.c` (12 KB). Numbers are 16.16 fixed point (no floating point library).
- **Text:** simple and Type0 (Identity-H/V, CIDToGIDMap, W arrays) fonts; embedded TrueType (FontFile2) drawn smooth
  by display/ttf's rasteriser (`ttf_grey`), a subset without a usable cmap read by glyph number (or its (3,0) table);
  Type1, CFF and the standard 14 drawn in Go (or Go Mono for fixed-pitch fonts) placed by the PDF's widths. The text
  for find from ToUnicode, else the encoding (WinAnsi, MacRoman, Differences with glyph names).
- **Found on the way:** display/ttf/ttf.c lost glyphs reached through idRangeOffset (fixed, its own commit).
- **The window:** a page at a time, fit width / page / zoom, a sidebar of page pictures made in idle time (64 kept),
  a page field, find across pages with the matches marked, the next page's display list read ahead. A page is a
  display list once; the rows in view are drawn in strips of 32 rows and sent to the server.
- **On the PC** the cairo test page is within 1.2 of 255 of poppler's (blurred mean difference); hand-made PDFs
  within 0.2.
- **Left out (said in the status line when a page has them):** Type3 fonts, shadings, patterns (grey), soft masks and
  groups, blend modes, JPX/JBIG2/CCITT, dashes, caps and joins (square), path clips (their box), turned text (drawn
  level), annotations, 16-bit images, non-Identity CMaps, encryption, text selection.

### 13.5 Kit, server and system changes wanted (not made here)

1. **An "actions" list in zenith-files** (a right-click menu or an Open-with list from the `.app` files): "Extract
   here" and "Make an archive" would run `zenith-archive -x` / `-c`; today the window does it.
2. **A larger drag payload or drag by reference:** dragging archive members out needs them taken out first; a
   `DND_PATHS` type with a "make it when dropped" callback would avoid the wait.
3. **libz's memcpy/memmove by longwords when the ends are not aligned** (the 68020+ allows it; a PNG row is 3w+1
   bytes): zdefl copies by itself meanwhile.
4. **libzt.1 to export `tinfl_decompress`** (the library holds tinfl for the PNG reader): zenith-archive and
   zenith-pdf link a copy of their own (8 KB each). (The kit as a shared library, D72, made both 40 KB smaller.)
5. **User mounts or a mount helper** for SFTP places (12.4), and an SFTP client (D21's approved `sftp`).
6. **An italic and a serif font in the themes** (batch 1's 11.4 5): zenith-pdf's stand-in for Times is sans.

### 13.6 Tests, sizes and speed

- **The PC** (`tools/ztools-host-test.sh`, ASan and UBSan): zdefl at each level on empty, 1 byte, 1 MB of zeros,
  random, text and mixed data inflated by Python's zlib; PNGs with rows repeated read back by PIL and their zlib check
  verified; archives made by Python's tarfile/zipfile/gzip, 7z and LHa for UNIX (`ZT_LHA`) listed and extracted
  byte for byte, links refused, the writers' zip/tar/tar.gz/gz read by Python, unzip and tar, copies across kinds,
  hostile names (`..`, `/abs`, `dev:`) never written outside; PDFs made by pycairo, Ghostscript and by hand (xref
  table, broken offsets, an incremental update, Flate, an inline image, /Encrypt refused) drawn and their text found,
  pycairo's within 1.2 of 255 of pdftoppm's; **fuzzing**: 150 mutated copies of every test archive and every test PDF
  (300 while developing) under the sanitizers: it found an undefined shift of a signed operator byte and inline-image
  dicts with keys that are not names, both fixed.
- **FS-UAE** (`tools/ztools-test.sh` parts `archive`, `connect`, `pdf`; the A1200 with 8 MB, a pretend 800 x 600
  card): a zip listed, a folder entered, everything extracted (the child's progress read), a file added and the zip
  read again (and by Python afterwards: old members as they were), a tar.gz listed; two places added, a mount run
  and its failure shown (no NAS in the test), a place forgotten and the places file checked; the written PDF opened,
  find going to page 2, zoom, pycairo's embedded TrueType page read (1,237 glyphs). `tools/png68k-test.sh`: zdefl's
  PNGs on the 68020 read back by PIL pixel for pixel. Runs (2026-12-15): Daylight with all nine tools, 47 checks;
  Heritage and 640 x 256 with shot, archive, connect and pdf, 24; Undercity the same, 25; after D72 (the tools as
  ZEXL programs) Daylight again, 24; zfiles-test, zsession-test, zenith-test and zt-test (35) pass on the rebased
  branch.

| Program | File (68k) | Its own code | Start, window shown (FS-UAE, an emulator's figure) |
|---|---|---|---|
| zenith-shot | 44,876 (ZEXL) | + zdefl 11 KB (tdefl's 9 KB gone) | as batch 1 |
| zenith-archive | 103,456 (ZEXL) | archive 23 KB, arcz 12 KB, zdefl 11 KB, readers 27 KB, its own tinfl 8 KB | 2.5-2.8 s (a zip listed in 30 ms, a tar.gz in 176 ms) |
| zenith-connect | 26,984 (ZEXL) | 9 KB + places 2 KB | 2.2 s |
| zenith-pdf | 91,080 (ZEXL) | pdf 12, pdfobj 13, pdfdraw 23, pdfrast 3.5, ttf 10 KB, its own tinfl 8 KB | 8.9 s with the first page drawn (page read 0.4 s, drawn 5.8 s); a page of 1,237 TrueType glyphs: read 4.1 s, drawn 8.0 s |

(Since D72 the tools are ZEXL programs bound to /lib/libzt.1: the kit, libdisplay and libz are shared; the start
times were measured before, with the kit linked in.)

**The screenshot's PNG, 800 x 600, zenith-shot -s (FS-UAE's A1200 68EC020 14 MHz, 8 MB: an emulator's figures):**
Undercity 22.5 s in all, 20.1 s of it the PNG (batch 1: 232 s and 224 s), 133 KB; Daylight 13.9 s, 9.2 s the PNG, 31
KB (batch 1: 41 s and 31 s; 10.8 s before the row filter was fused into the compressor); Heritage 10.6 s, 7.5 s the
PNG, 13 KB (batch 1: 38 s and 24 s). Not yet "a few seconds" for a noisy
screen: the 68020's per-byte work (filter, check sum, the match loop) is now the cost; the next step is assembler
for the fused filter and the literal path (13.7). On the 4 MB emulated machine `png68k-test` is slower (its 1.44 MB
screen partly in chip RAM).

**A page of PDF is slow to draw on a 68020** (5-8 s for a page of text at 110 %): every 32 rows are made from the
display list, blended and sent; tiles kept in the server, or a coarser first pass, would make scrolling quicker
(13.7). The display list itself is quick (0.3-4 s).

### 13.7 What is left

- The PNG on a 68020: assembler for the fused filter + Adler and for the literal path; a "repeat" for rows equal to
  one further up (a tiled wallpaper repeats every tile).
- zenith-pdf: the 13.4 list; faster scrolling (tiles); text selection and copy; a dark page for Undercity (the page
  is white in every theme, as a document is).
- zenith-archive: LhA writing, multiple-file selection in the chooser, Files' actions list (13.5).
- SFTP places (12.4), user mounts.
- **Not run on a real Amiga.**
