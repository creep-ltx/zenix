# D71: Zenith's small tools, batch 1

The partner's order (docs/decisions.md 2026-12-14, "Order of the remaining Zenith work", step 2, and "Documents"):
the small tools after the editor. Batch 1 is six programs: a calculator, a system monitor, screenshots, software and
updates, a Markdown viewer, help and fonts. Later batches (not here): archives in Files, NFS and SFTP places in Files,
the PDF viewer. Revision 1, 2026-12-14, branch `d70-tools`: the design (sections 1-10), then the programs as built
(section 11 on). Batch 1 built on the same branch (section 11).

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

- **`zx.c` / `zx.h`, the frame:** a program's one window (`zx_open`: the remembered size, `WF_MOTION`, the menus), a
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
- **How busy the processor is:** Zenix's kernel counts no processor time (no idle count, no time a process; ctop's
  port says "not known" for the same reason). The monitor estimates it: 10 times a second it reads the processes'
  states (`SYS_procinfo`, 32 slots: about 320 calls a second, measured cost said in section 11) and counts a sample
  busy when a process other than itself is running or ready to run. The share of busy samples over a second is the
  figure, labelled "estimated". Section 11 asks the kernel for the real counts (an idle count in `SYS_ticks`, a time a
  process in `struct uproc`), which then replace the estimate without a change of the window.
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
7. **The kernel's CPU accounting** (a time a process in `struct uproc`, an idle count): the monitor's figure is an
   estimate from the run queue (section 4.2), and in the tests it reads the monitor's own drawing too.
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
