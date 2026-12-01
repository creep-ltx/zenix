# D64: colour across the system

Approved by the partner 2026-12-01 (docs/decisions.md, "Colour across the system": "I would love colors in terminal,
man pages, and so on"). One colour pass over the programs a user reads every day, done the way Linux does it: man
pages in colour through the pager (man-db with `less -R` and groff's colours), `diff --color`, coloured messages
(GCC_COLORS), the kernel log (`dmesg`'s colours), syntax colours in the editor. Built on branch `colour`, 2026-12-01.
No kernel change, no new system call or message: user programs, libz and one file in `/etc`.

## 1. In plain words

On a terminal, `man ls` shows its headings, options, the command's name and the references to other pages in
colour; `diff`, `zpkg`, `dmesg`, the shell's `help` and `edit` (C, shell scripts, Lua and Makefiles) are in colour
too. Into a pipe or a file nothing changes: the bytes are what they were. `NO_COLOR=1` turns colour off everywhere.
The colours are one table: change one line in `/etc/colors` (the system's) or `ZENIX_COLORS` (one user's, one
shell's), and every program follows.

## 2. The one rule (D14's, now in every program that colours)

- `--color[=WHEN]` and `--colour[=WHEN]` on every program that colours, parsed by libz's `color_arg`: `always`
  (`yes`, `force`), `never` (`no`, `none`), `auto` (`tty`, `if-tty`). The default is `auto`, as `ls` and `grep` have it
  since D14 (a deliberate difference from GNU, whose own default is never and whose distributions turn auto on with
  aliases). `--color` alone is `auto` (GNU grep's and diff's meaning) except in `ls`, where it is `always` (GNU ls's).
- `auto` is libz's `color_auto(1)`: the output is a terminal, `TERM` is set and not `dumb`, `NO_COLOR` is not set to
  something (no-color.org).
- `NO_COLOR` turns the default off; an explicit `--color=always` still colours (no-color.org: "per-instance
  command-line arguments should override"; GNU's tools do the same). That keeps a test or a script able to ask for
  the bytes.

## 3. One table of colours: `/etc/colors` and `ZENIX_COLORS`

Every colour has a **name** and its value is an SGR parameter list (what goes between `ESC [` and `m`): digits and
`;`, at most 15 characters. A program asks libz's `zcolor(NAME, DEFAULT, OUT)` for the bytes that turn it on
(`ESC [ VALUE m` in OUT, at most `ZC_MAX` = 20 bytes with the end); an empty value means "no colour" for that name.

The value comes from the first of these that has the name with a usable value:

1. **`ZENIX_COLORS`**, the user's: `NAME=VALUE` items separated by `:`, as `GCC_COLORS` and `LS_COLORS` are written
   (`ZENIX_COLORS='heading=01;36:option=33'`), set in `~/.shrc` or for one command (the shell's `help` reads the
   shell's own variable).
2. **`/etc/colors`**, the system's: `NAME VALUE` lines with `#` comments (the one-system settings format); read only
   when a program colours, its first 1 KB (the shipped file is about half that).
3. **the built-in default**, in one header, `user/zcolors.h` (each name with its default as one macro, so a program
   carries only its own). The `/etc/colors` Zenix ships lists every name with its default, commented out, so it is the
   list to change; a test checks it against `zcolors.h`.

A value with anything but digits and `;`, or longer than 15, is ignored there (the next place is asked): no escape
sequence other than a colour can come from the environment or the file. A name without a value (`heading=` or a line
`heading`) is no colour.

**The names and their defaults** (frozen: names only grow; the defaults were chosen for both the console's palette,
D14, where blue is lighter than VGA's and 8 colours show bright as bold, and the desktop's `term`):

| Name | Default | Used by |
|---|---|---|
| `error` | `01;31` | zpkg's errors and refusals, dmesg's error lines |
| `warning` | `01;35` | dmesg's warnings (GCC's warning colour) |
| `ok` | `01;32` | zpkg's "done" lines |
| `name` | `01;37` | package names (zpkg), the command in a man page's SYNOPSIS, `man -k`'s names |
| `heading` | `01;33` | man's headings and title line, the shell's `help` |
| `option` | `32` | options in man pages (`-l`, `--color`) |
| `ref` | `36` | references to other pages (`ls(1)`) |
| `subsys` | `33` | dmesg's part names (`ide:`, `[kernel]`) |
| `header` | `1` | diff's `---`/`+++` lines (GNU diff's `hd`) |
| `added` | `32` | diff's added lines (`ad`) |
| `removed` | `31` | diff's removed lines (`de`) |
| `hunk` | `36` | diff's `@@` and `2c2` lines (`ln`) |
| `match` | `01;31` | grep's matches (GNU grep's `mt`) |
| `fname` | `35` | grep's file names (`fn`) |
| `lineno` | `32` | grep's line numbers (`ln`) |
| `sep` | `36` | grep's separators (`se`) |
| `dir` | `01;34` | ls: directories (GNU ls's `di`) |
| `link` | `01;36` | ls: symbolic links (`ln`) |
| `exec` | `01;32` | ls: executable files (`ex`) |
| `comment` | `36` | edit: comments |
| `string` | `32` | edit: strings and characters |
| `number` | `35` | edit: numbers |
| `keyword` | `01;33` | edit: keywords, a Makefile's targets and directives |
| `preproc` | `01;35` | edit: C's `#` lines, a shell's or Makefile's `$` variables |

The defaults of the GNU names are GNU's own bytes, so `ls`, `grep` and `diff --color=always` stay byte for byte what
GNU gives with its variables unset (cmds-test compares them). ls's four permission warnings (set-user-id `37;41`,
set-group-id `30;43`, sticky `37;44`, other-writable `34;42`/`30;42`) stay fixed: they are warnings, not taste.

**Why a name table and not one variable per program** (`LS_COLORS`, `GREP_COLORS`, `LESS_TERMCAP_*`): Linux grew
one per program and they disagree in format; one system has one. **Why words** (`heading`, not `hd`): the file is
read by people, as GCC_COLORS's `error=`, `warning=`.

## 4. Each program

- **man** reads the page and, when colour is on (`--color`, D14's rule on its output), writes it coloured into a pipe
  to `less` (`less -P"man NAME"`: the status line names the page): the title line and the headings (a line starting
  with a capital and with no small letter) in `heading`; in SYNOPSIS the first word of a line indented four places
  (the command) in `name`; an option (`-x`, `--word`, after a space, `[`, `|`, `(` or `,`, up to a space or one of
  `,[]|()="'`, a final `.` left out) in `option`; `word(N)` in `ref`. The pages stay plain text
  (`docs/man/*.txt`, unchanged): the format already marks these things by its conventions (the one-system section
  order, four-space indents, `name(N)` references), so no markup is added and a page reads the same with colour off.
  Without colour man gives less the file as before. `man -k` colours the names.
- **less** already passed colour codes through (zero width, as `less -R`); `-R` and `-r` are accepted as such, and
  `-PTEXT` puts TEXT in the status line in place of the file's name (GNU less's `-P` without its `%` and `?` codes).
  `LESS_TERMCAP_*` and overstrike (`b\bb` bold, `_\bx` underline, groff's old ways) are not read: Zenix's pages carry
  no overstrike, man colours them directly.
- **diff** `--color[=WHEN]`: GNU diff's layout and bytes: `header` on `---`/`+++` lines (unified), `hunk` on `@@` and
  normal-format command lines, `removed` on `-`/`<` lines, `added` on `+`/`>` lines, each closed by `ESC [ 0 m`;
  context lines, `---` between `<` and `>`, "Only in" and `diff -r` lines plain (GNU's).
- **zpkg** `--color[=WHEN]`: a message that says something failed or was refused in `error`, one that says the work
  is done ("N packages installed", "everything is up to date", "ready on the boot partition") in `ok`; in lists
  (`-Q`, `-Ss`/`-Sl`, `-Qu`, `-Si`/`-Qi`) the package names in `name`. Which messages are which is marked where each
  message is written (a first character the printer takes off), never guessed from the words.
- **dmesg** `--color[=WHEN]`: the kernel's log has no levels (unlike Linux's), so: the part name at a line's start
  (`ide:`, `kbd:`, `[kernel]`: a word of at most 12 letters, digits, `-`, `_`, `.` then `:`) in `subsys`; a line whose
  text has `error`, `fail`, `panic`, `overflow`, `did not`, `no answer`, `corrupt` or `bad ` in `error`, one with `warn`
  in `warning`.
- **sh's `help`**: its three headings in `heading`, by D14's rule on the output (a builtin takes no `--color`; `help`
  has no options). The shell's own error messages stay plain: bash, zsh and dash colour none, they go to the error
  stream mixed with programs' messages, and every byte of the shell is resident on the stock A1200 (section 5).
- **edit**: syntax colours by the file's name or first line: C (`.c`, `.h`), shell (`.sh`, `#!...sh`), Lua (`.lua`,
  `#!...lua`), Makefiles (`Makefile`, `makefile`, `GNUmakefile`, `.mk`). Comments, strings, numbers, keywords and C's
  `#` lines; C's `/* */` and Lua's `--[[ ]]`/`[[ ]]` across lines (a state per line, kept from the first line an edit
  touched, so a keystroke recolours only what follows it on the screen). Colours only where D14's rule says (as its
  status line); `edit --color=never FILE` turns them off. The colours are cell attributes beside the selection's, so the
  screen still sends only changed rows.
- **ls, grep** take their colours from the table too (`dir`, `link`, `exec`; `match`, `fname`, `lineno`, `sep`), with
  GNU's values as the defaults.

**Not here (and why):** `sumi`, `maki`, `markdown`, `ahiru` and `ctop` are the owner's programs whose source is pinned
upstream and never changed here (D27 9); they keep their own colours and do not read `NO_COLOR` or `/etc/colors` (a
question for their upstream). The shell's prompt keeps D14's default (`PS1` is the user's to set, as in bash).
`--help` texts stay plain (every program would carry the code).

## 5. Costs

libz gains `zcolor` (with `zcolor_from`, `zcoloropt`, `zcolor_on`): one copy in each program that colours, about
0.7 KB with the parser (libz is static; D13 shares it only for pure programs). `/etc/colors` is read into a 1 KB
buffer on the stack at each call, so no program carries static memory for it (a shell would carry it in every
process). The shell is pure and resident, so its growth is the stock A1200's free memory, which must not drop
(CLAUDE.md): the help's colour (about 1.1 KB of shared code) is paid for in the shell itself, by compiling five cold
functions at -Os (the builtins' dispatcher `run_builtin`, `trap`, brace expansion's two, Tab's directory listing:
no prompt, line editor, expansion or pipeline code among them). Measured in section 7.

## 6. Tests

- `tools/cmds-test.sh` (`rootfs/tests/cmds.sh`): `diff --color=always` (normal and unified) byte for byte against GNU
  diff; ls and grep as before (now through the table); `ZENIX_COLORS` and an empty value; man, dmesg, zpkg with
  `--color=always` give escape bytes, auto into a file none (these against the expected escape counts, `tools/tests/`).
- `tools/colourtools-test.sh` (FS-UAE, the A1200 with fast RAM): on the console (a terminal) `man`, `diff`, `dmesg`
  give the colours by default and none with `NO_COLOR=1` or `--color=never` (the serial port's raw bytes between
  markers); screenshots of man, less, diff, zpkg and edit for the partner.
- `tools/check.sh` cmds-test, cmds2-test, con-test, mounttest, edit-regress, colour-test.

## 7. As built (2026-12-01, FS-UAE)

**Sizes** (program files, bytes, `main` at 1ff2c21 against this branch):

| Program | Before | After | Growth | Where it lives |
|---|---|---|---|---|
| ls | 25,524 | 26,860 | +1,336 | RAM and mount floppies |
| grep | 29,100 | 30,004 | +904 | mount floppy |
| dmesg | 2,828 | 6,956 | +4,128 | RAM and mount floppies (`--color` and the table: it had none of D14's code) |
| man | 6,296 | 11,348 | +5,052 | disk only (the pages' colouring, the pipe) |
| less | 30,840 | 30,980 | +140 | disk |
| diff | 19,196 | 23,104 | +3,908 | disk |
| zpkg | 117,228 | 120,380 | +3,152 | disk |
| edit | 50,104 | 56,852 | +6,748 | disk (the four languages) |
| sh (pure: text) | 93,697 | 92,411 | **-1,286** | resident (data +20 bytes per shell) |

ssh's shared code grew 112 bytes (gcc placed a shared copy of libz's inline `sys_open`/`sys_read` differently). The
kernel is unchanged. The RAM floppy's free blocks 97 -> 89, the mount tests' floppy 62 -> 54 (`RAMDISK_K` and
`RAMDISK_MOUNT_K` unchanged). **Free memory** with one login on the stock A1200 (2 MB chip, FS-UAE, `free`): 1,352 KB
before, 1,353 KB after (the shell's -1.3 KB).

**Found and fixed on the way:** `less` showed the erase-to-end-of-line that `grep --color` writes after each colour
(`ESC [ K`) as `^[[K`; it is now taken as zero width and dropped (less draws its rows itself).

**Tests** (2026-12-01/02, `tools/check.sh` in fast mode, colour-test at stock speed): zup-host-test, zpkg-test,
usize-test, docs-check, cmds-test, cmds2-test, con-test, mounttest, edit-regress, colourtools-test, colour-test: all
passed. One code review (no serious findings; two small ones fixed: a line cut by `/etc/colors`' 1 KB is not read, a
man line longer than 159 bytes keeps its section).
