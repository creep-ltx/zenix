# Frozen interfaces

<!-- Moved out of CLAUDE.md on 2026-10-28, word for word (CLAUDE.md points here). -->

Read this before changing any system call, struct, message, file format or `/etc` file a program reads; every review checks changes against it. New frozen items are added here (in the same commit as the code).

Updates install a new kernel before the programs (docs/d15-self-updates.md 2 and 4), so an older program always meets
a newer kernel and newer servers. So these never change meaning; they only grow, at the end:
- **Append-only:** system call numbers and their argument meanings; error numbers; message types and their argument
  meanings (`kernel/fsproto.h`, `kernel/diskproto.h`). Never reused, never changed. A new argument goes where every
  older caller passed 0, or into a new number (claimed in the table above first).
- **Structs the kernel or a server writes into a program's memory** (`ustat`, `uproc`, `ustatfs`, `udirent`,
  `umountinfo`, `diskinfo`, the `SYS_meminfo` words) grow only at the end, and the caller passes its buffer size and
  gets at most that many bytes: `SYS_stat`/`lstat`/`fstat`/`readdir`/`procinfo`/`statfs`/`mountinfo` take it in their
  third argument, `SYS_meminfo` in its second; size 0 (every program built before D15) gets the struct's first size,
  a frozen constant, never `sizeof` (`kernel/kernel.h` `*_FIRST`: `ustat` 28, `udirent` 72, `umountinfo` 88,
  `uupdate` 32, `uproc` 32, `ustatfs` 20, `SYS_meminfo` 16; `tools/usize-test.sh`), a size below that is -EINVAL;
  `DISK_INFOSZ`/`DISK_LISTSZ` take it in `a[2]` (the old `DISK_INFO`/`DISK_LIST` write the first 80 bytes). The structs servers answer in (`ustat`, `udirent`, `ustatfs`)
  are frozen at their size in the message protocol: a bigger one needs a new message type. libz passes `sizeof`.
- **Frozen:** the program start contract (the stack at entry, `a5`); the ZEXE and ZEX2 formats (the loader keeps both
  for ever); the bootinfo layout; the klog area and boot-note layout and the klog flags (zenixboot and bootmenu
  against the kernel); the `/etc` formats base programs read (svctab, fstab, passwd, group); the service manager's
  `SVC_*` numbers and limits (`SVC_TEXT` 80, `SVC_SAVED` 512, `SVC_MIDREQ`, exit status 86 for a damaged table), the
  port names (`disk`, `fs`, `fs.*`) and the built-in `@name` programs (`@zfsd` is an alias to `/sbin/zfsd` since D19 step 1); the tty mode bits (`TTY_RAW`, `TTY_NOSIG`),
  `O_*` flags and mode bits (`O_NONBLOCK` 0x800 and `S_IFSOCK` 0140000 since D19), the spawn limits (argument count and bytes), exit and wait status conventions (139 for a
  fault, `waitcon`'s console status, login's `ST_HANDED` (bit 30) plus the handed shell's pid, D18); the boot note's kinds (1 AmigaOS, 2 Zenix, 0x11-0x19 the boot menu's entry 1-9, from the menu to itself: a menu or kernel that does not know them clears the note) and `SYS_reboot`'s arguments (REBOOT_HALT 0x100 since 2026-11-04); D15's own formats (the
  bootinfo bundle fields, the update note, the state file, the bundle header and manifest, zup's journal and undo logs).
- **One accepted change of meaning (audit3 B7, 2026-10-26):** `uproc.mem` counts a process's memory regions
  (`memalloc`) and a private code copy since D13; before, only its load block (image, data, stack). Accepted once,
  not repeated: every program is built and shipped together with the kernel (no released program reads `mem` with
  the old meaning; `ps` and `free` show it), and it still means "the memory this process owns". Any later change is
  a new field.
- **One accepted change of meaning (audit block 2 B2-5, 2026-10-29):** init's policy for `/etc/daemons`: status 75
  ("start me again at once") counts toward the five ends in 60 s only when the daemon ran less than 5 s; before, every
  75 counted, so five RESTARTs of wasabid in a minute lost it until the next boot. Accepted once, not repeated: init and
  every daemon ship together with the kernel, and no released daemon depends on the old count (a restart loop is still
  given up). Any later change is a new status or a new word in the file.
- **One accepted change of meaning (DESIGN D28, branch utf8, 2026-10-29):** the bytes a console shows and the keys it
  sends are UTF-8 instead of Latin-1, also for every program built before D28. Accepted once, not repeated: the
  programs that depend on it (`telnet`, `sh`'s line editor, `edit`, `less`, `ls`) change in the same release (D28
  steps 2-5 ship together, and the `telnet` package requires that base), the 8-bit mode (a `CON_FONT`, or the new
  rule `CONR_8BIT`) keeps the old meaning for whoever asks for it, and the Latin-1 fallback keeps old Latin-1 text
  readable. Any later change is a new rule bit.
- **One accepted change of meaning (DESIGN D68, branch dbgdemand, 2026-12-06, the partner's "loading debugger only
  when used"):** `SYS_debug` (100) ops 1-14 answer -ENOSYS until the debugger's kernel part is loaded (op 15
  `DBG_LOAD`); before, they always worked. Accepted once, not repeated: zdb and dbgcheck are the only callers and ship
  together with the kernel (base, the same release), and the new zdb asks first and loads only on -ENOSYS, so it works
  on a kernel from before D68 too. Any later change is a new op.
- **D28 (the console's UTF-8 and fonts, branch utf8, 2026-10-29):** `SYS_console` op 4 `CON_UFONT`: exactly 4 in the
  op word (a descriptor there: -EINVAL), root only (-EPERM), a2 the ZCF1 data and a3 its size (a2 0 drops the font:
  every character above U+00FF the box, the widths unchanged), -ENODEV without a display, -EINVAL for a3 above
  98,848 (refused before anything is allocated) or any check, -EFAULT, -ENOMEM (nothing changes); the checks (magic
  `ZCF1`, header size 32, flags 0, width and height 8, the reserved fields 0, 3-4,096 glyphs, 0-255 half-pages, the
  total size equal to a3 and to 32 + 512 + 256 P + 8 G, index bytes 0 and 1 zero, none above P and no two naming
  one half-page, every entry 0, 32-126, 160-255 or below 256 + G); kept when its setter ends (the system's, not a session's). The ZCF1 format
  (`tools/mkconfont.py`, all big-endian): the 32-byte header (offsets 0 magic, 4 header size, 6 flags, 8 width, 9
  height, 10 glyph count, 12 half-page count, 14 reserved, 16 total size, 20-31 reserved), then the 512-byte index (a
  byte per 128-code-point half-page of the BMP: 0 none, else 1 + its number), the half-pages (128 16-bit entries: 0
  no glyph, 32-126 or 160-255 Topaz's glyph of that Latin-1 byte, 256 + n glyph n), the glyphs (8 bytes, a byte a row, bit 7 the
  left pixel); glyphs 0, 1, 2 the box and the wide box's halves; entries for U+FFFE/U+FFFF ignored; any later meaning
  needs a flags bit. `CONR_8BIT` 128 (`CONR_ALL` 255): 8-bit mode with the console's Topaz, owned and dropped as the
  other rules, kept by `ESC c`; a `CON_FONT` implies the same mode; in it nothing is decoded, the keyboard sends the
  keymap's Latin-1 bytes, and a cell above 0xFF draws as '?' (unchanged). `CON_READ`'s a3 1 (`CONRF_CELL4`): cells
  of 4 bytes (the 16-bit value big-endian: up to 0xFF the stored byte, else the code point, 0xFFFE a character beyond
  U+FFFF, 0xFFFF a wide character's right half; then `CONA_*`, then the colour), `csize` 4; a3 0 as before (the low
  byte; `A_HI` never shown in the attribute byte), other values -EINVAL. The path
  `/usr/share/consolefonts/zenix-8x8.zcf` (full images and the base package) and `/etc/console`'s
  `font auto|none|NAME` (NAME a plain name: `/usr/share/consolefonts/NAME.zcf`; no line or no file: auto). The
  console's UTF-8 rules as documented behaviour (D28 section 4: nothing decoded inside an escape sequence, a byte that
  is not part of a character one cell of its Latin-1 glyph or the box, C1 controls written as UTF-8 ignored, U+FFFE
  and U+FFFF stored as U+FFFD) and its widths (picolibc's `wcwidth` in a non-CJK locale, section 9).
- **D20 7.2 (pseudo-terminals, D38 step 1, branch desk, 2026-11-04):** `SYS_ttyctl` 95 (fd, op, arg; -ENOTTY for a
  descriptor that is no terminal, -EBADF, -EINVAL for another op) and its ops: `TTYC_GWINSZ` 1 (arg `struct
  uwinsize *`, written: rows, columns, 0, 0; a console's is the screen's), `TTYC_SWINSZ` 2 (a pty's, on either end,
  rows and columns 1..32767 else -EINVAL, a console -EINVAL; a change sends SIGWINCH to the slave's foreground),
  `TTYC_OWNER` 3 (root, else -EPERM; a pty, a console -ENOTTY; arg a uid up to 65535), `TTYC_SCTTY` 4 (arg 0, a
  console (root only, else -EPERM) or a pty's slave; -EPERM when another living process leads it, -EIO when hung up;
  the old pty is freed if nobody names it any more); `struct uwinsize`
  (Linux's `struct winsize`, 8 bytes); `SYS_ttyinfo`'s meaning, "this process's tty's size", now a pty's for a process
  on one; the names `/dev/ptmx` and `/dev/pts/N`; a slave's `st_ino` its tty number `NCONS + 1 + N` (11 and up,
  never 1..10) and a master's `0x100 + N`; `isatty` true on both ends; a master's read -EIO when no slave is open and
  nothing is left, its `poll` POLLHUP then (also before the first slave open: unlike Linux, decided 2026-11-04 after
  the reviews, `openpty` opens both first), its write -EIO when no slave is open and no living process names the pty
  (no wait for a reader that will not come), its `poll` POLLOUT only when a printable byte fits; the hang-up's SIGHUP then SIGCONT, a hung-up slave's read 0 and write -EIO;
  LF written to a slave reaching the master as CR LF; libz's and the C library's `ioctl` numbers (Linux's).
- **D57 19.2 (a pty's mode by its descriptor, branch d57-steph, 2026-12-08):** `SYS_ttyctl`'s op `TTYC_MODE` 5 (arg the
  `TTY_*` bits, `TTY_RAW` 1 and `TTY_NOSIG` 2, others -EINVAL; the descriptor a pty's slave, a master or a console
  -EINVAL; a pty gone or hung up -EIO; the answer the mode it had, 0..3). The same rules as `SYS_ttymode`: the
  half-typed line kept on the switch to raw, the caller the mode's owner (cooked again when it ends). Anyone holding
  the slave may set it.
- **D38 step 2 (a console in graphics mode, branch desk, 2026-11-04):** `SYS_console` ops 8 `CON_GRAB` (root, else
  -EPERM; with full memory protection the display service only, the change of meaning of D60 stage 4 below; the op word's descriptor a console; a2 `struct ucongrab`, first size `UCONGRAB_FIRST` 24: size, the Copper
  list and sprite 0 (the caller's chip RAM, even; the list ends 0xFFFF 0xFFFE within 4,096 moves, else -EINVAL;
  outside: -EFAULT), the sprite's height 1..255 and hot spot, back the screen's width and height, the text console's
  depth and `GCHIP_*`; -EBUSY when a console is grabbed, -ENODEV without a display; answers a new descriptor) and 9
  `CON_GACK` (the grab's descriptor; a2 the release's number; -EINVAL for none or an older one, -EBADF); the
  descriptor's reads (whole 16-byte records, -EINVAL for less room; waits unless `O_NONBLOCK`), its `poll` (POLLIN),
  its last close giving the console back; `struct ugevent` (type, code, qual, x, y, ch[4], time) and its record types
  1-5 with their fields' meanings; the `GQ_*` values (AmigaOS's `IEQUALIFIER`); the switch's contract (the release
  asked on Amiga+F*n*, the 1 s deadline, after which the kernel draws with the CPU until the release is answered or
  the server ends, a late `CON_GACK` of that number answering 0; `GEV_ACQUIRE` on return, every key then counting as
  up; the kernel writing sprite 0's two control words in the vertical blank with HSTART 0x80 at the first pixel, so
  the server's list keeps FMODE's sprite bits 0); the grab ending with the descriptor's last close or the server's
  end; `SYS_memfree` -EBUSY for a region holding the grab's list or sprite; `SYS_memalloc`'s second argument
  `MEMA_CHIP` 1 (its other bits ignored, as all of it was before); `MEMA_LOW` 2 (d29 16.19, branch zine9,
  2026-11-12: the region ends below 16 MB; with `MEMA_CHIP` too it is chip RAM, which always is; 0 when no such piece
  is free).
  `CON_MOUSE` 10 on the grab's descriptor (a2 THRESHOLD 0..127 | MULTIPLIER 1..8 << 8: in a frame the counts beyond
  THRESHOLD count MULTIPLIER times; 0x100 none, the grab's start; -EINVAL out of range, -EBADF not the grab's).
  D61 (the mouse, branch mouse, 2026-11-23): `CON_MOUSE`'s a3, 0 before (every caller passed 0): not 0, a `struct
  umouse` in the caller's memory, first size `UMOUSE_FIRST` 20 (size, gainx, gainy, mult, thresh, shift, w, h, x, y,
  hotx, hoty; the ranges in kernel/kernel.h; -EFAULT, -EINVAL; x, y negative keep the place), a2 then 0 (-EINVAL
  otherwise); with it the `ugevent` records' x and y
  are in the units it names, until the grab ends; without it (a2's form) the units stay hires pixels and frame lines.
- **D38 step 3 (the display server, branch desk, 2026-11-04):** `SYS_peer` 96 (msg a request the caller serves, else
  -EINVAL; `PEER_CTTY` 1 the client's controlling tty; `PEER_RD` 2 and `PEER_WR` 3 with `struct upeermem` {addr,
  len}: 0 or -EFAULT; `PEER_PORT` 4, arg a port: 0 if the client owns it, else -EPERM); `SYS_post` 97 (`POST_BUF` 1: the port's owner, else -EPERM; `struct upostbuf` {addr, size,
  from}, size 0 none; `POST_WRITE` 2: only the owner of the window's `from` port, else -EPERM; `struct upost` {off,
  src, len}, -EINVAL past the window, -EFAULT when the window is no longer its owner's memory, len 0 only wakes;
  -ECONNRESET for a port that is gone); `POLLRDBAND` 0x80 on a port (reported once a post); `struct ucongrab`'s
  `topaz` at offset 24 (`UCONGRAB_TOPAZ` 28: 1,792 bytes, Latin-1 32-255); the `/etc/svctab` line of `display`; the
  display protocol `display/proto.h` version 1 whole: the port name `display`, the request and event numbers and
  their arguments, `struct dpyhello` (first size 44), `dpyring`, `dpywin` (68), `dpyinfo` (64), `dpyimage` (16),
  `dpykey` (8), `dpystyle` (64), `dpyev` (16 bytes), the drawing orders' words (op << 8 | length, unknown ones
  skipped by length), `DPYR_LOST`, `WK_*`, `WF_*`, `WST_*`, `WS_*`, `HIDE_*`, `DRAG_*`, `FP_*`, `TA_*`, `IMG_MASK`.
- **D38 steps 5-6 (zdesk and term, branch desk, 2026-11-04):** the protocol's `DPY_MENU` 12 (a window's menus,
  "Title\tItem...\nTitle...", at most `DPY_MENUMAX` 512 bytes), `DPY_WM_MENUGET` 43, `DPY_WM_MENUPICK` 44,
  `DPY_WM_PGRAB` 45, `EV_MENU` 9, `EV_WM_MENU` 40, and O_XLINE's fifth word, the pen; `CON_INPUT`'s kind `CONI_MOUSE`
  2 (records of 3 bytes: dx, dy as signed counts, the buttons held until the next record; a part record -EINVAL);
  the `/etc/zdesk/` formats (`theme`, `keys`, `bar`, `menu`, `icons`, `themes/NAME.theme`, docs/man/zdesk.txt) and
  their key and action names.
- **D38, the A1200's first findings (branch desk, 2026-11-04):** `DPY_WM_MOUSE` 47 (a[0] the acceleration, as
  `CON_MOUSE`), `DPY_STAT` 14 (a[0] six counters: blits, pixels, glyphs, batches, damage painted, copies onto the
  screen; a[1] bit 0 resets; bit 1 (2026-11-05): twelve, six more after them: a whole drag's moves and their E-clock
  ticks, shows of the drawn screen and their ticks, ticks waited for the beam, shows late for it), a `WK_BAR` window of a width asked (0: the screen's, as before); `/etc/zdesk/mouse`
  (`acceleration none|low|high`); `struct uzine_info`'s `machine` at offset 28 (`UZINE_INFO_MACHINE` 32 bytes or
  more; `UZI_EMU68` 1: the 68k is Emu68's) and its attn's 68060 bit (0x80) set by the kernel on a CPU with a PCR.
- **D61 (the mouse, branch mouse, 2026-11-23):** `DPY_MOUSE` 21 (a[0] a `struct dpymouse`, first size 86: size,
  speed 10-800 percent, mult 100-800 percent, thresh 0-127, flags (`DPYMF_SWAP` 1), dclick 10-300 ticks, hotx, hoty
  0-15, colour[3], image[32] as sprite 0's words, x, y; a[1] `DPYMO_SET` 0 or `DPYMO_GET` 1; -EINVAL, -EFAULT; any
  client of the session); `EV_BUTTON`'s `arg` 2 on a double click's second press (0 otherwise, as before);
  `DPY_STAT`'s a[1] bit 2 (15 counters); `DPY_WM_MOUSE` kept (its multiplier as whole times); the `/etc/zdesk/mouse`
  format grown (`speed`, `acceleration none|low|medium|high|custom`, `threshold`, `multiplier`, `buttons`,
  `doubleclick`, `pointer`; the old `acceleration none|low|high` lines keep their meaning) and the pointer file
  `/etc/zdesk/pointers/NAME.pointer` (`hot X Y`, `colours RGB RGB RGB`, 16 rows of `. o w x`).
- **D38 revision 3 (dlogin, branch desk, 2026-11-04):** `DPY_SESSION` 13 (root's client and root's caller only, on the
  grabbed console, else -EBUSY; a[0] the uid, at most 65535: clients of other non-root uids are dropped), `DPY_WM_BYE` 46 (the manager leaves the role);
  `/etc/console`'s `login text|graphical`; `/etc/dlogin` (`session LABEL = PROGRAM`, PROGRAM an absolute path or
  `text`, at most 4; `theme NAME`); `login -s PROGRAM` (root only, after `-f`).
- **D38 "Screen modes" (branch modes, 2026-11-06):** `DPY_MODE` 15 (a[0] `DPYM_HIRES` 0, `DPYM_LACE` 1 or `DPYM_ASK`
  0xFF; the answer the mode now, -EBUSY, -ENOMEM, -EINVAL), `EV_SCREEN` 10 (w, h the screen's size, arg the mode),
  libdisplay's `dpy_mode`; `/etc/zdesk/screen` (`mode hires|hires-lace|auto`, `#` comments; read by displayd at its
  start).
- **D38 "Fonts" (branch fonts, 2026-11-07):** `DPY_FONT_INFO` 16 (a[0] the font: 0 the 8 x 8, `DPYF_UI` 1 the
  desktop's; a[1] `struct dpyfont`, first size 304: id, height, baseline, xsize, flags `DPYFF_PROP` 1 and
  `DPYFF_BUILTIN` 2, other (the width past 255), name[32], adv[256]; -EINVAL another font), O_TEXT's font word (0
  the 8 x 8, 1 the desktop's font, another number the 8 x 8; the text's box x .. x + its width, y .. y + the font's
  height), `DPY_FONT` with a[0] 0 (the desktop's font); libdisplay's `dpy_font`, `dpy_textw`, `dpy_textf`;
  `/etc/zdesk/screen`'s `font NAME SIZE` and `font builtin`; `/usr/share/fonts/amiga/` holding AmigaOS bitmap
  fonts as they are (`NAME.font`, `NAME/SIZE`: the AmigaOS formats, read, not ours).
- **D38 "Preferences" and D28 22 (branch prefs, 2026-11-07):** `DPY_FONT_SET` 17 (a[0] 32 bytes, the name ended
  by a 0, all 32 readable, or 0 for the 8 x 8; a[1] the size 1-255; the answer 0, -ENOENT, -EINVAL, -ENOMEM, -EBUSY), `EV_SCREEN`'s
  code `DPYS_FONT` 1 (the desktop's font changed; 0 a mode, as before), libdisplay's `dpy_fontset`; a user's
  `~/.config/zdesk/screen` (the lines of `/etc/zdesk/screen`, applied by zdesk at a session's start),
  `~/.config/zdesk/theme.use` (the session's theme, one word, read before `theme`, removed at a session's start and
  end), zdesk's `SIGHUP` (its theme read again); `/var/run/console`
  (the console's session settings: `/etc/console`'s `colours` and `font` lines, removed by init at boot);
  `deskprefs [-v]`, `conprefs [-q]` (its line `conprefs: colours N|auto, font NAME`).
- **D28 22, the console's mode (branch pubprep, 2026-11-12):** `SYS_console` op 11 `CON_MODE` (no descriptor; a2
  `CONM_HIRES` 0, `CONM_LACE` 1, `CONM_ASK` 0xFF; answers the mode shown; -EPERM a non-root set, -EBUSY a display
  server has the screen, -ENOMEM, -EINVAL); a console's size follows it (32 or 64 rows PAL, 25 or 50 NTSC, SIGWINCH
  to each console's foreground); `/etc/console`'s `mode hires|hires-lace|auto`, written by conprefs' Save and Use
  (`/var/run/console`); `conprefs -q`'s line grows at its end: `, mode hires|hires-lace` (when the kernel has
  `CON_MODE`). `CON_GRAB`'s width and height stay the frame's (640 x 256 or 200) in either mode.
- **D25 revision 3 (the demo floppy, branch demo, 2026-11-05):** `/etc/dlogin`'s `autologin NAME SESSION` (SESSION a
  label of its `session` lines; never root; once while `/tmp/.dlogin-autologin` does not exist); `login -s PROGRAM`'s
  PROGRAM may carry arguments split at spaces (at most 7 words in 127 bytes). Not frozen: the demo disk's layout and
  table (`boot/demounpack.h`, only its own loader reads it).
- **D27 steps 0-1 (the C library, block 3, 2026-10-29):** the error numbers `EDOM` 33, `EOVERFLOW` 75, `EILSEQ` 84 (and
  `ENOTSUP` as a second name of `EOPNOTSUPP` 95); the C library bakes the system-call, error and signal numbers and
  `O_*` flags into every program built on it (DESIGN D27 section 6: already frozen, nothing new beyond the three).
- **D16 (events and signals, 2026-10-26):** the signal numbers and their default actions (Linux's); the 128 + n wait
  statuses; the signal frame (`struct sigframe`, first size `SIGFRAME_FIRST` 84: size, d0-d7, a0-a7, PC, condition
  codes, signal, blocked mask) and `sigreturn`'s contract (the frame's address in a0 to the entry (since
  2026-12-27 the tick count in d1, D57 22.15), back in d1; only
  the condition codes taken; returns the frame's d0); `struct usigaction` (first size `USIGACT_FIRST` 20: size,
  handler 0/1/other, mask, flags, entry) and `sigaction`'s answer (0 default, 1 ignored, 2 caught); `SA_RESTART`
  (Linux's value); `struct upollfd` (Linux's `pollfd`), the `POLL*` bits (Linux's values) and `POLLPORT` 0x4000;
  `SIG_BLOCK`/`SIG_UNBLOCK`/`SIG_SETMASK` 0/1/2; `uproc.pgid` at the end of `uproc`; a process in the kernel's
  event wait reported by `procinfo` as state 3 (waiting for a child) or 4 (I/O), never a new number; `ST_STOPPED`
  0x114 for every stop; `PRIO_PGRP` stays -EINVAL. The kernel's event bits (`EV_*`) are internal.
- **D19 (the network, 2026-10-27):** `kernel/netproto.h`: the `SOCK_*` op numbers and which request fields each
  uses, `struct usockreq` (first size `USOCKREQ_FIRST` 32; the request size in `SYS_sock`'s op word, 0 = 32), the
  `NET_*` messages (a[0] the socket's name, a[1] a `struct netreq`; the reply's a[2] bits, a[3] epoch; `NET_CLOSE`
  a no-start call), `struct netreq`, `SYS_netsrv`'s ops and `struct unetready`, the Linux constants there (`AF_INET`,
  `SOCK_*`, `SOL_SOCKET`, `SO_*`, `MSG_*`, `FIONREAD`, `FIONBIO`); the random seed file's format (`user/randseed.h`:
  `ZRS1`, flags, 32 bytes) and root's write to `/dev/random` crediting it.
  Since steps 4-5: `struct unetstat` (first size 40), `unetif` (64), `unetifreq` (32), `uroute` (32); `FIONBIO` with a
  null value pointer answers the O_NONBLOCK flag; the `/etc/network/interfaces` subset (D19) and `/etc/hosts`,
  `/etc/resolv.conf`; `/dev/ttyS0`'s truthful POLLOUT (1 KB of the send ring free) and O_NONBLOCK reads/writes (the
  planned exception to D16 rule 11 for this one device); boot's `net` -> `/sbin/netd` at nice 0.
  Since 2026-11-04 (the card probe, D19 6.3): `NETIFREQ_BOOT` 4 (UP of every auto interface and the probe, netd may
  stop after it; an older netd answers -EINVAL and `ifup` asks UP); the interfaces file's word `noprobe [DRIVER...]`.
  Since steps 6-8: `SYS_drv`'s `DRV_*` ops 1-7, `DRVC_CLEAN` 1 / `DRVC_INVAL` 2; `struct udrvattach` (first size 180)
  and `udrvxfer` (872), each stating its own size; `udrvstep`/`udrvquiesce` (8 steps, `DRVS_WRITE` 1, `DRVS_RMW` 2);
  `DRV_MAXBUF` 32, `DRV_BATCH` 16, `DRVA_DMA` 1, `DRVA_LINK` 2; the NETDRV message layout (a[0] the driver's pid, a[1]
  the block, a[2] its size); `HWINFO_FIRST` 408 (the hardware table grows only at its end); `unetif`'s growth (`hwaddr`
  where `reserved` was; past the first size `lease`, `dhcp_server`, `rx_drop`; `NETIF_ETHER` 16, `NETIF_DHCP` 32);
  `SYS_drv`'s -EPERM (anyone but netd's children) and -ECONNRESET (no netd); the driver contract `/sbin/net/NAME IFACE
  ARGS` with a pipe as standard input for the doorbell.
  Since step 9: `/sbin/net/genet` in `NETDRVS` and its `driver` line words `cache=kernel`, `cache=user`, `noselftest`;
  (the warm start, branch t12) `hwinfo.genet_stop` (the next reserved word) and its `GSTOP_*` bits 1-32, and
  `HWINFO_DRYRUN` ("ZHWD") in the hwinfo magic from a caller that may return to AmigaOS (zenixboot CHECK): stage0
  writes no hardware then.
  Since D36 (branch ne2000, 2026-11-03): `DRV_CLAIM`'s base `DRV_PCMCIA` 0xA00000 (the PC Card slot, its window
  `DRV_PCMCIA_SIZE` 0x50000) and its answers -ENODEV (no A600/A1200 Gayle) and -EADDRINUSE (memory in 0x600000-0xA4FFFF);
  `/sbin/net/ne2000` in `NETDRVS` (its driver line takes no words).
  Since D39 (branch plip, 2026-11-04): `DRV_PARACK` 8 (the parallel port's claim: the ACK line's falling edges since
  boot, bit 31 clear; -EPERM for another claim) and `DRV_CLAIM`'s base `DRV_PARPORT` 0xBFE101 (the parallel port: its
  quiesce steps only bytes at 0xBFE101, 0xBFE301, and `DRVS_RMW` of bits 0-2 at 0xBFD000, 0xBFD200; CIA-A's FLG
  interrupt on while claimed); `/sbin/net/plipbox` in `NETDRVS` and its driver line words `mac=XX:XX:XX:XX:XX:XX` and
  `noburst`.
  Since D40 (branch sound, 2026-11-12): `DRV_CLAIM`'s base `DRV_PAULA` 0xDFF0A0 (Paula's four channels), taken only by
  the process the service manager runs for port `audio` and answered before the network gate (-EPERM for anyone
  else); every other op keeps the gate, so -EPERM and -ECONNRESET above read "anyone but netd's children, except
  `DRV_CLAIM` of `DRV_PAULA`"; the claim's stop (the four volumes 0, the channels' DMA off) at its end and before
  ZINE, the bell silent while it is held; netd's end does not end it.
- **D40 (sound, branch sound, 2026-11-12):** the port name `audio` (reserved: only root creates it) and its
  `/etc/svctab` line (`audio -10 /sbin/sndd`); the sound protocol `user/sndproto.h` whole but `SND_STATE`: the
  request numbers `SND_OPEN` 1 .. `SND_PAUSE` 9 with their arguments and answers, the handle `(start << 8) | slot`
  (a handle of an earlier sndd answered -ECONNRESET), `SNDF_STEREO` 1, `SNDF_FRAMES` 2, `struct sndinfo` (first size
  32, `SNDI_NTSC` 1; grown by D118 to `SNDINFO_D118` 48 with `room`, `ahead`, `half`, `late`, answered when asked
  for 48 bytes or more, docs/d40-sound.md 5), `struct sndch` (24 bytes) and `struct sndframe` (first size 100, passed in `SND_FRAMES`' a[3]),
  `SNDC_TRIG` 1, `SNDC_PER` 2, `SNDC_VOL` 4, `SNDC_LOOP` 8, `SNDC_STOP` 16, `SND_SILENT` 0xFFFFFFFF, the limits
  `SND_BANKMAX` 1 MB, the periods (PCM 124 up, frames 113-4,095), lengths 2-131,070; `SND_STATE` 10 and `struct
  sndstate` are the tests' and may change. The commands `play` (`-v -m -q -b -r -u -2 -R -S`, exit 0/1/2) and
  `modplay` (`-v -l -q`, its keys).
  Since the quiet card probe (2026-11-05, D19 6.3): the driver line word `probe`, taken by every shipped driver
  (genet, a2065, ne2000, plipbox; netd's card probe gives it): nothing is logged until the hardware is there.
- **D20 (telnet's console, step 1, 2026-10-27):** `SYS_console`'s op word `op | (fd + 1) << 8` (0 above the op: no
  descriptor, only `CON_COLOURS` and D28's `CON_UFONT`; ops are 1-255; D24's ops 5-7 take a descriptor too); `CON_FONT` 2 (a2 PSF1 data, a3 its size; a2 0 drops it; PSF1 mode 0, height 8,
  2,052 bytes; meaning "8-bit mode: each byte one glyph of this font, no UTF-8 while loaded"), `CON_RULES` 3 (a2 bits,
  a3 mask, 0 asks, answers the bits before); the `CONR_*` bits 1-64 and their meanings; the target rules (a console,
  the caller's own in its foreground, or root's) and the errors -EBADF, -ENOTTY, -EPERM, -ENODEV, -EFAULT, -EINVAL,
  -ENOMEM; font and rules dropped when their last setter ends, kept by `ESC c`; the PC font's file format (PSF1) and
  path `/usr/share/consolefonts/cp437-8x8.psf` (full images and the base package).
- **`SYS_time` (audit 2026-10-26 F8, 2026-10-27):** its 32 bits are **unsigned** seconds since 1970 (UTC), good until
  2106 (the bits never changed; every caller reads them as `u32`), and they never jump back when the tick count wraps
  (`kernel/clock.h`); `SYS_settime` takes the same unsigned number. `SYS_ticks`'s argument (audit F9, 2026-10-27): 0
  the 100 Hz tick count (wraps after 497 days), 1 the whole seconds since boot (unsigned, the clock's own count),
  2 who set the time this boot (D21 8.3, branch clock, 2026-10-28): the bits `CLOCK_RTC` 1 (the battery clock at
  boot) and `CLOCK_NET` 2 (`SYS_settime` with its second argument 1); 3 (D96, 2026-12-18) the microseconds into the
  current second of both clocks (`SYS_time`'s and argument 1's: they change second together), 0-999,999; others -EINVAL. `SYS_settime`'s second argument
  (0 for every older caller): 0 clears both bits (a hand-set time), 1 "from a checked source" adds `CLOCK_NET`,
  others -EINVAL; 2 (D121, 2026-12-21) the battery clock's boot time corrected from local time (once a boot, while the
  bits are `CLOCK_RTC` alone; keeps it, adds `CLOCK_LOCAL` 4; else -EALREADY). `SYS_rtc` 105 (D121) with `struct
  urtc` (16 bytes: `n[13]` the digits in kernel/rtcdigits.h's order, `h24`, `pm`, `kind` `RTCK_MSM6242` 1 /
  `RTCK_RP5C01` 2), ops `RTC_READ` 0 and `RTC_WRITE` 1. `/lib/zones` (D128: lines `RULE<tab>NAME<tab>NAME...`, a line
  starting with `-` read but not offered, `#` comments) and the lookup's order `TZ`, `~/.config/zenith/settings`,
  `/etc/zenith`, `/etc/clock`; `struct zc_rule` and `struct ztz_found` (user/ztz.h, passed to libzt.1's exports). `/etc/clock` (D121: `time-zone`, `daylight-saving
  auto|on|off`, `battery-clock local|utc`). `/var/lib/clock` (`zenix-clock 1 SECONDS`) and `/etc/sntp` (D21 8.3;
  D121 added the words `sync on|off`, `every HOURS` 0-168, `write-battery-clock yes|no`); the anchors file
  `/etc/ssl/anchors` (`ZTA1`, D21 8.1) and the folder `/etc/ssl/local/` for PEM roots.
- **D20 steps 4-5 (Zmodem and the phone book, branch m4, 2026-10-27):** `SYS_pipe`'s second argument (0 for every
  older caller): 0, or `O_NONBLOCK` for both ends (Linux's `pipe2`; an empty read -EAGAIN, a write what fits or
  -EAGAIN), any other bit -EINVAL; `rz`/`sz`'s standard input and output contract (lrzsz's; `sz` a link to `rz`); the
  phone book `~/.phonebook` (`NAME HOST [PORT] [amiga|pc|unix] [ice]`, `#` comments, unknown words ignored with a
  word). Not frozen: `rz -T`'s standard-error form (telnet and rz ship together), the options.
- **D21 steps 2-3 (cryptotest, ssh, branch m4, 2026-10-27):** ssh's files are OpenSSH's (`~/.ssh/id_ed25519` and
  `.pub`, `~/.ssh/known_hosts`, root's `/etc/ssh/ssh_known_hosts`), followed, not ours to freeze; ssh's exit status
  (the remote command's, 255 its own) as OpenSSH's.
- **`SYS_klog`'s `KLOG_OLDEST` (audit F10, branch m4, 2026-10-27):** bit 0x40000000 in the offset answers the offset
  of the oldest character the ring holds (0 before a wrap; with `KLOG_PREV` the previous boot's); offsets below it read
  from it, as always.
- **D26 (symbolic links across mounts, 2026-10-28):** `UMSG_LINKS` 8 and its meaning; the `FS_LINKED` answer
  -(1024 + bits), `FSL_A1` 1, `FSL_LAST` 2, the reserved -1024 .. -1279; TEXT's form (absolute T + rest, or the link's
  directory without its leading `/` + T + rest; NUL-terminated, at most `FS_PATHMAX`); the table of which argument
  each request may rewrite (`fsl_ok`, `kernel/fsproto.h`). A server without the bit follows links as before.
- **D37 (the 040/060 data cache, branch `cache`, 2026-11-04):** bootinfo `+0x84` `kopts`, `KOPT_DCACHE_OFF` 1 and
  `KOPT_DCACHE_WT` 2 (zenixboot `DCACHE=OFF|WT|CB`); 0, what every older loader leaves, means the defaults.
- **The process table's size (branch kernel-procs, 2026-12-23):** bootinfo `kopts` bits 24-31, `KOPT_PROCS`: the
  process slots asked for, 16 .. 64 (zenixboot `PROCS=N`; also in the kernel file's default long, `tools/kopts.py
  PROCS=N`; the loader's wins); 0, what every older loader leaves, means by memory (32 without fast RAM, 64 with it).
  `SYS_procinfo` stays -EINVAL from the table's end on (programs find the end that way, never by a number); the boot
  line's start `proc: N process slots`.
- **D41 (memory protection, branch `mmu`, 2026-11-12):** bootinfo `kopts` `KOPT_MMU_ON` 4 and `KOPT_MMU_OFF` 8 (both:
  off), zenixboot's `MMU=ON|OFF`; the kernel file's default options, a long after the eight bytes `ZKOPTDEF` (its bit
  4: on wherever the probe passes; bit 16, `KOPT_MMU_AUTO`, since 2026-11-17 in every build: on where the CPU is known
  to have an MMU; neither: off; `tools/kopts.py MMU=ON|OFF|AUTO`: a kopts.py older than 2026-11-17 clears bit 4 only,
  so its `MMU=OFF` leaves a newer kernel file on AUTO; use the tool of the same tree); the boot line's start `mmu: memory protection on:` and the fault line's
  `memory protection:` (programs and tests read them: `crash write`, `tools/mmu-test.sh`); exit status 139 for a
  protection fault, as for every fault. No system call, message, struct or file format changes.
- **D60 stage 2 (the kernel's records, the inbox, windows; branch `d60s2`, 2026-11-22; docs/d60-full-protection.md
  sections 5, 12 and 19), a growth of D1's meaning, while memory protection is on:** `SYS_recv` and `SYS_replyrecv`
  return a *copy* of the message in the server's own memory (its inbox: 1 KB slots in pages counted as its memory, never
  freed by `SYS_memfree`), not the client's; the copy's `next`, `server` and the `client` word read 0. Every call that
  names a request (`SYS_reply`, `SYS_replyrecv`, `SYS_peer`, `NETSRV_REPLY`) takes that copy's address; an address
  that is not a slot of the caller's inbox holding a request in flight is -EINVAL (a second reply too, while the slot
  is not given to a newer request: a slot is given again only after the others of the inbox, round robin; there is no
  generation number). The reply carries back `result` and `a[0]`..`a[3]` from the copy, nothing else (an argument the
  kernel rewrote to point at a copy in the slot gets its own value back); the kernel never reads the client's message
  after `call()`, so rewriting it in flight changes nothing. For the kernel's own requests (`FS_*`, `NET_*`) the small
  buffers it declares (paths, `ustat`, `udirent`, the cookie, `ustatfs`, `fsinfo`, `fsrdx`, the `netreq` and its
  address, lengths and value) are copies in the slot, the arguments (and the `netreq`'s own pointers) rewritten to
  them; a server that writes them is answered through the copy-back at its reply. A program's own request to a
  protected server is given D41's lend of the whole client only when the server could debug it (`SYS_debug`'s rule);
  otherwise it is answered -EACCES at once. A request that cannot be given (no slot, copy or window) is answered
  -ENOMEM. The pointer checks are two kinds (internal, but what a server may hand a system call grows): "own" (the
  caller's memory: SYS_call's message, envset, POST_BUF, CON_GRAB, ...) and "for this call" (also a window of a request
  the caller holds; `read`, `write`, the `usize` structs, the socket calls); the inbox is neither (a slot's copy handed
  to a system call is -EFAULT). Without protection nothing changes: the message is the client's, as before.
- **D60 stage 3 (every server confined; branch `d60s3`, 2026-11-23; docs/d60-full-protection.md 5.5, 5.8, 7.4, 12
  and "As built"), growths, while memory protection is on unless said:** no process is a system process any more (the
  service manager's servers, a reserved port's creator, a mount's server, a driver after `SYS_drv`, the display
  server after `CON_GRAB` used to see all memory); what a server sees of a client is the kernel's declared buffers,
  what the client declared and what a server trusted to ask asked for. `SYS_shm` 101 (`SHM_OFFER` 1, `SHM_TAKE` 2,
  `SHM_DROP` 3, `SHM_INFO` 4, `SHMF_RO` 0x80000000 in the pid argument, `struct ushm` 16 bytes, fixed (SHM_INFO takes no size: a
  bigger struct needs a new op); at most 8 offers made, 8 received and 8 holds a process; the owner's `SYS_memfree` of a region someone holds, or its end, hands the memory to a holder;
  without protection ops 1-3 answer 0 and change nothing, `SHM_INFO` -EINVAL, and the owner's `SYS_memfree` frees: a
  program that runs everywhere has its holders drop first). `SYS_callv` 102 (port, message,
  `struct ucalldecl` {n 0-4, `struct ucallbuf` {addr, len, flags `CALLB_RD` 1 | `CALLB_WR` 2}}; each buffer the
  caller's memory or a window it holds, never its message: -EINVAL, -EFAULT; without protection `SYS_call`, the list
  not read). `SYS_peer` `PEER_EXACT` 5 (msg 0, arg a port the caller owns, else -EPERM; a port's mark is cleared when
  a service's port goes back to held); `PEER_RD`/`PEER_WR` answer as before, and with protection on also lend the
  range until the reply to a server trusted to ask (a process the service manager started for a service, or one that
  could debug the client), while any other server gets 0 only within what the client declared and -EFAULT otherwise
  (also -ENOMEM when no window can be made, and -EFAULT for a range overlapping the client's own message). A program's request to a port without the mark (an old server) gets D41's
  lend of the whole client by `SYS_debug`'s rule, else -EACCES, as in stage 2. `SYS_post` `POST_READ` 3 (`struct
  upost`: at most 16 bytes (4,096 since D141) from the window at `off` into `src`, the poster's own memory; -EINVAL past that). `SYS_meminfo`
  size 20 gives a fifth word (0 no protection, 1 D41's, 2 full; a smaller buffer gets the four as before).
  `SYS_blk_ram` with a2 non-zero: a2 sectors from sector a1 (bit 31: write) to or from buffer a3 (with protection on
  only, else -EINVAL; the info form unchanged). With protection on the buffers of `SYS_blk_read`/`write`, `SYS_fd_rw`
  and `SYS_atapi` (its `buf`, `len` bytes) are checked as the caller's memory or a window (-EFAULT): they were the disk
  server's trust. `user/usys.h`'s `sys_port_create` marks every port it makes `PEER_EXACT`. Without protection nothing
  else changes.
- **D60 stage 4 (the drivers and the chips; branch `d60s4`, 2026-11-23; docs/d60-full-protection.md 6 and "As
  built"), growths, while memory protection is on unless said:** `SYS_drv` op 9 `DRV_AUDIO` (a: the `DRV_PAULA`
  claim, -EPERM for any other caller; b: `struct udrvaudio`, fixed 76 bytes: n 0-16, 16 `{u16 reg, u16 val}` (reg the
  offset from 0xDFF000), wait (INTREQ's bits 7-10 only), limit (E-clock ticks, at most 50 ms' worth); the registers
  AUDxLCH+AUDxLCL as a pair (with the AUDxLEN after them one step), AUDxLEN, PER, VOL, DAT, DMACON bits 0-3 and 15,
  INTENA's and INTREQ's 7-10 and 15, ADKCON's 0-7 and 15, anything else -EINVAL; every pair as each step leaves it
  the caller's own chip RAM and a channel turned on only with such a pair, else -EFAULT, nothing written; the answer
  DMACONR & 15 | INTREQR & 0x0780 | (VPOSR & 0x7FFF) << 16, read after the writes and the wait; the waited bits that
  are set then cleared) and op 10 `DRV_PARXFER` (a: the `DRV_PARPORT` claim; b: `struct udrvparx`, fixed 24 bytes:
  op `PARX_SEND` 1, `PARX_RECV` 2, `PARX_UNSTICK` 3, `PARX_ON` 4, `PARX_OFF` 5; flags in `PARXF_BURST` 1 (any other
  bit -EINVAL), out `PARXF_WEDGED` 2, `PARXF_ACKS` 4 and the stage `PXS_*` 1-10 in bits 8-15; buf (a send: len 14-1514
  and 3 bytes more, the size word written in front and the pad after; a receive: room for len, at most 1518) the
  caller's own memory or a region it took; len; deadline at most 50 ticks; acks out; the answer the bytes received,
  0, -ETIMEDOUT, -EMSGSIZE, -EINTR (killed, or the claim ended, at a yield), -EBUSY (an earlier transfer still ending),
  -EINVAL, -EFAULT). Both ops answer -EOPNOTSUPP without full memory protection (the sound server and the plipbox
  driver then drive the registers themselves, as before). With protection on, `DRV_CLAIM` of `DRV_PARPORT` maps no
  CIA page and `DRV_CLAIM` of `DRV_PAULA` no register page for a server whose port is `PEER_EXACT` (an old one, 5.8,
  keeps the custom chips' page); the kernel's own blocks never come from chip RAM while there is fast RAM (an
  allocation the fast RAM cannot give fails, -ENOMEM, internal). An old (pre-stage-4) plipbox driver does not work
  with full protection (stage 5's update-path list).
- **D60 stage 5 (the special cases; branch `d60s5`, 2026-11-23; docs/d60-full-protection.md 7.2, 7.3, 12 and "As
  built"), while memory protection is on unless said:** bootinfo `kopts` bit 32 `KOPT_MMU_STRICT` and bit 64
  `KOPT_MMU_D41` (also in the kernel file's default long, `tools/kopts.py MMU=STRICT|MMU=D41`, which set their bit and
  clear the other's; `MMU=ON|OFF|AUTO` clear both); zenixboot's `MMU=` takes one word, `ON`, `OFF`, `STRICT` or
  `D41`: neither of the last two turns protection on by itself (the kernel's default decides). `D41` wins over
  `STRICT`. With `STRICT` a program's request to an old server (a port not `PEER_EXACT`) is -EACCES whatever
  `SYS_debug`'s rule says, an old sound server's `DRV_CLAIM` of Paula maps no register page and an old poster gets no
  window's pages (stage 3's sentence on old servers holds without `STRICT`). With `D41` the processes D41 section 7
  named are system processes again (they see all memory), a program's request to a marked port gets the whole-client
  lend where `SYS_debug`'s rule allows and its declared buffers otherwise, and `SYS_meminfo`'s fifth word is 1. The
  boot line ends `(a tree per process; MMU=STRICT)` or `(...; MMU=D41)` (its start, which the tests read, is
  unchanged). The update bundle (D15) is shown, read only, only to a root process that asked `SYS_update` `UPD_INFO`,
  until `UPD_RELEASE` or its end (D41: every uid 0 process); every zup asks first, older ones included. `ZINE_GO` may
  not return: when the kernel's code or records are found changed after the session the machine is reset (the
  previous boot's reason `KLOG_END_ZINE_DAMAGED` 4); the kernel log's lines `mmu: memory protection paused for
  ZINE`, `mmu: memory protection back on, the kernel checked` and `mmu: after ZINE: Zenix's memory is damaged (WHAT)`.
- **One accepted change of meaning (D60 6.3, approved by the partner 2026-11-22, a deliberate security change):**
  with full memory protection `CON_GRAB` is the display service's alone (the process the service manager started for
  port `display`): any other process, root included, gets -EPERM (the kernel log says so once). Before, any root
  process could grab a console and with it the custom chips, whose blitter writes all chip RAM. Accepted once, not
  repeated: displayd is that service in every release, and the test grabber (`gcontest`) is used only where there is
  no MMU (tools/gcon-test.sh) or to check the refusal (tools/mmu-test.sh). Without protection nothing changes.
- **D43 (RTG, branch `rtg`, 2026-11-12):** the hardware table grows at its end: `struct hwfb` (32 bytes) at offset 408
  (`HWFB_OFF`, after `board[]`): magic `HWFB_MAGIC` "ZFB1", base, width, height (u16), bytes a row, Picasso96's
  `RGBFormat` number (u8), bytes a pixel (u8), flags (u16: `HWFB_HVS` 1, `HWFB_TEST` 2), the Pi's register address and
  its two values (`hvs`, `dl_rtg`, `dl_chip`); written by zenixboot after stage0, never by the kernel; `DRV_HWINFO` still
  copies at most the first 408 bytes. zenixboot's switch `RTG`. The display protocol's `DPYM_RTG` 2 (`DPY_MODE`'s
  answer on a card's screen, which no request changes). No system call, message or error number changes.
- **D44 (CD-ROMs, branch `cd`, 2026-11-12):** `SYS_atapi` 98 (the disk server only, else -EPERM): `struct uatapi`
  (`kernel/diskproto.h`, first size `UATAPI_FIRST` 28: the 12-byte packet, buffer, `len`, `skip`, `err` back), data from
  the drive only, bytes `[skip, skip + len)` of the transfer kept (`len` and `skip` even, else -EINVAL; the buffer anywhere), the answer the bytes the
  drive sent or -ENODEV (no CD drive), -EIO (`err` the ATA error register, 0 when a wait ran out or the drive sent nonsense: then it was given DEVICE RESET); `struct diskinfo`'s
  caps bit `DISKCAP_RO` 8 and the device name `cd0` (its sectors 512 bytes, `DISK_WRITE` -EROFS, more than 128 sectors -EINVAL, the
  mounting server's reads -ESTALE after the disc changed); diskd's saved table's medium number 6 (the CD drive); `/etc/fstab`'s and mount's type
  `iso9660` and its options (`uid=`, `gid=`, `fmode=`, `dmode=`, `norock`, `nojoliet`, `ro`; `rw` refused); `fsinfo.type`
  `iso9660`; the program text `/sbin/iso9660d DEV -id START,SIZE [-o OPTIONS]`; its inode numbers (half the record's byte
  position on the volume). No message type or error number is new.
- **D47 (exFAT, branch exfat, 2026-11-13):** `/etc/fstab`'s and mount's type `exfat` and its options (`uid=`, `gid=`,
  `fmode=`, `dmode=`, `ro`; `rw` refused); `fsinfo.type` `exfat`; the program text `/sbin/exfatd DEV -id START,SIZE
  [-o OPTIONS]`; the answer for a file of 4 GB or more (size 4294967295, `EFBIG` at open, as pfs3d's). No message type,
  struct or error number is new.
- **D48 (the file view, branch files, 2026-11-13):** the keys file `~/.config/files/keys` (Ahiru.keys's format: `KEYS
  ACTION [ARGUMENT]`, the key names in `<>`, `[main]`, `none`) and its action names; `files`' options (`-v`, a folder);
  zdesk's menu and icon lines name `files`. No message type, struct or error number is new.
- **D50 (the picture viewer, branch view, 2026-11-13):** the keys file `~/.config/show/keys` (files' format, D48) and
  its action names (`next prev first last zoom dither left right up down help quit none`); `show`'s options (`-v`,
  `-n`, `-f`, a picture); the keys files' parser is one (`display/lib/keys.c`) for `files` and `show`. No message type,
  struct or error number is new.
- **D49 (directories in batches, the device in `stat`, branch readdir, 2026-11-13):** `SYS_readdirs` 99 (fd, buffer,
  size: size 104 `UDIRX_MAX` .. 65,535, its bits 16-31 reserved for request flags (0 today, else -EINVAL), the buffer
  4-aligned and the caller's (-EINVAL, -EFAULT); answers the bytes of whole records, 0 at the end, the server's
  -errno, -ENOSYS when the directory's server lacks the request (nothing written, the position kept); the position
  shared with `SYS_readdir`). `FS_READDIRS` 27 (a0 the inode, a1 the position, a2 the buffer, a3 `struct fsrdx`
  {size, next}: the records written, `next` the position after them; an error after one record or more answers
  those). The record `struct udirx` (`kernel/udirx.h`): size (u16), type (u8, `udirent`'s numbers, ext2's file
  types), flags (u8: `UDX_STAT` 1), ino, next, a `struct ustat` of 28 bytes, the name (1-63 bytes, a 0, zeros to
  size); the growth rule: a reader steps by size (at least 44, a multiple of 4, inside the answer) and ignores flags
  it does not know and bytes after the name's 0; a longer record only when a request's flags ask for it.
  `UDX_STAT`'s meaning: st is what the server's `FS_LSTAT` gives for this entry, as `fstatat(dirfd, NAME,
  AT_SYMLINK_NOFOLLOW)` (the caller's search right on this directory checked, those above at the open); never on
  `.`, `..` or a name the server cut; a name that is a mount point keeps the directory underneath's (libz takes it
  out). `stat`, `lstat`, `fstat` with a size of 32 or more (`USTAT_SIZE`): the device at offset 28, the mount's
  instance number (never reused while the system runs; the root's 1), 0 for the kernel's own devices and sockets;
  the servers still write 28 bytes (`struct ustat` in the protocol is unchanged). `udirent`'s type from zfsd is
  ext2's numbers (1, 2, 7) as every other server's (it gave the library's 4, 8, 10: a fix). `cp`'s and `mv`'s refusal
  "'A' and 'B' are the same file" (status 1, GNU's text).
- **D22 (zpkg, 2026-10-28):** `UPD_F_TRIAL` 2 in the bootinfo and `uupdate` flags; the manifest line `takes OTHER`;
  zup's journal line `live 1 NAME` and the live-only operations `S`, `M`, `X`; `/var/cache/zpkg/live/` and
  `/var/lib/zpkg/lock` (a pid and a newline, linked whole from `lock.PID`); zpkg's `/etc/zpkg.conf` (the words
  `channel`, `server`, `hold`, `cache`; others ignored), `/var/lib/zpkg/deps` (a name a line) and `sync/CHANNEL.index`
  with its `.sig`; zpkg's built-in keys by build kind (D21 6.3); `zup -f`/`-r`'s command line is between programs of one base version
  and not frozen (docs/d22-zpkg.md section 10).
- **D22 amendment 2 (the system update from Zenix, 2026-10-31):** zpkg writes exactly the names every zenixboot reads,
  `Zenix/zenix-update.zup` and `zenix-update.zup.sig` (frozen by D15 and D21 6.2), as new files of the one FFS
  partition with a `Zenix` folder holding a kernel; the package `zpkg-new` (`/bin/zpkg-new`, `depends base
  2026103000`) and `zpkg-new` as a package program's name in zup's and zpkg's lock rule; `sysutils`'s dependency on
  it in the repository's lists (tools/mkzup.py `BOOTSTRAP`, `BOOTSTRAP_DEP`; both go together when the owner says).
- **D22 amendment 3 (one command, one restart, 2026-11-28):** the stage file `/var/lib/zpkg/stage` (text: `zpkgstage 1`,
  `system VNUM`, `down 1` (from -Syuu), `want NAME`, `file NAME POOLFILE`; other words ignored), written by zpkg and by zup after a system
  install, read by `zpkg --staged`; init's call `/bin/zpkg --staged` when that file exists; the marker `zupset 1` in
  `/sbin/zup` (zup knows rule M: tools/mkrepo.py reads it from a system bundle in the pool).
- **D21 step 5 (signatures, branch sig5, 2026-10-28):** the detached `.sig` (80 bytes: `ZSG1`, format 1, algorithm
  1 Ed25519, two zero bytes, the key id, the signature) and its labels with their digests (`Zenix bundle signature v1`
  over SHA-256 of a bundle's header bytes 0-63 and its table; `Zenix package index v1` over the whole list); its life
  beside the bundle on BOOT:Zenix/ (`zenix-update.zup.sig`, copied as `.sig.part` and renamed before the bundle;
  renamed with it to `zenix-update.bad.sig`, `.done.sig`, `.rejected.sig`); zenixboot's state-file key
  `sigdigest HEX` (the 64-hex digest that verified; older zenixboots ignore it); which key a build trusts (`make
  RELEASE=1`: only `tools/keys/zenix-release-*.pub`, the channels `stable` and `testing`; a test build: only the TEST
  key, the channel `test`); zenixboot's argument `UNSIGNED_OK` (test builds only; a release build ignores it).
- **D24 steps 1-2 (the remote control, branch wasabi1, 2026-10-28):** `/dev/kmsg` (root by the effective id, opened
  write only; `O_RDONLY`/`O_RDWR` -EINVAL, anyone else -EACCES; its writes go into the kernel log as a service's output does);
  `/etc/daemons` (`NAME NICE PROGRAM [ARGUMENTS]`, svctab's layout and limits, at most 4 lines, root's and writable by
  nobody else) and init's policy for its lines (D11's numbers, status 0 a stop, 75 "start me again at once",
  counted only after a run under 5 s since B2-5, output and errors to `/dev/kmsg`); `/etc/wasabid.conf`'s words (`key`, `port`, `allow`, `name`) and its
  refusals (root's regular file, mode 600, at most 2 KB, decision 4 of d24-remote.md); wasabid's TCP port 1236, its
  discovery answer, its exit statuses (0 a stop, 1 could not start, 75 start again) and arguments (`--init`,
  `--trial`, `--port`). The Wasabi protocol itself is the Wasabi project's (its PROTOCOL.md), followed, not ours.
- **D24 step 3 (the console ops, branch wasabi3, 2026-10-29):** `SYS_console` ops 5 `CON_READ`, 6 `CON_LINE`, 7
  `CON_INPUT` in D20's op word, root only by the effective id (-EPERM before the descriptor's checks), on any console's
  descriptor (-EBADF, -ENOTTY); for `CON_READ`, `CON_LINE` and the text kind a console never used is -ENXIO with
  nothing allocated (raw keys act as the real keyboard). The structs' `size` is written back as the bytes the kernel
  filled. `CON_READ`: a2 a `struct uconread`
  (first size `UCONREAD_FIRST` 28: the caller's size, cells pointer and size; rows, cols, cursor row and column, the
  change counter, `CONRD_*` flags 1 shown, 2 an 8-bit font, 4 scrolled back, 8 the cursor shown, the cell size 3), a3 0
  (any other value -EINVAL: room for later forms); the cells row by row, 3 bytes (the stored byte, `CONA_*` 1 inverse,
  2 underline, 4 bold, the colour byte with the rules' bright colours in), whole cells only, answering the bytes
  written. `CON_LINE`: a2 the display line (below the height, else -EINVAL), a3 a `struct uconline` (first size
  `UCONLINE_FIRST` 56: size, pens pointer and size; width, height, depth, the generation, 16 palette words 0x0RGB as
  the Copper shows them, unused entries 0); a pen a pixel in whole groups of 8, the answer the pens written; -ENODEV
  without a display, -ENXIO for a console not shown. Only "a line of pens" is frozen, never the planes' layout.
  `CON_INPUT`: a2 the bytes, a3 the count (at most 256) | kind << 16; kind 0 raw key codes into the keyboard path
  (the shown console, whatever console the descriptor names; 0x78 and 0xF8-0xFF refuse the whole call with -EINVAL;
  at its end the modifiers it pressed and did not release are released and a key it left down does not repeat), kind
  1 text into that console's tty as the serial line's bytes (no 0x1d hook), stopping before a byte the queue could not
  keep (^C, ^Z, ^U and backspace always taken); a raw call may also stop early on a busy machine; the answer the bytes
  taken. The structs grow only at their end, each stating its own size.
- **D23 step 1 (the cancel mark, branch nfs12, 2026-10-28):** `UMSG_CANCEL` 4 (set by the kernel only, for a client
  killed while it waits and on every call a killed process makes after; never for a caught signal, never on
  `proc_exit`'s calls or `FS_CLOSE`; never cleared; a server may answer -EINTR, the call is never restarted; `FS_QUIT`
  is carried out marked or not, a bounded `FS_SYNC` ignores it, diskd ignores it); `POLLPRI` 2 on a port
  ("a message sent to it was cancelled since you last saw POLLPRI"; reported only when asked for, and the report takes
  it as seen); `FS_SYNC`'s a0 (1 "bounded": answer within 2 s; any other value as 0) and `vfs_sync`'s order (network mounts,
  by `fsinfo.type` `nfs`, last); `ESTALE` 116.
- **D23 step 2 (nfscd, branch nfs12, 2026-10-28):** `/etc/fstab`'s type `nfs` with `HOST:/EXPORT` and mount's NFS
  options (`hard`, `soft`, `timeo=`, `retrans=`, `ro`, `sync`, `actimeo=`); the service names `fs.nfs0` .. `fs.nfs7`
  and the program text `/sbin/nfscd nfsN HOST:/EXPORT [CODES]` with its codes (`h s tN rN o y aN l`, append-only);
  nfscd's saved record (`NFS1`, the root's handle and fileid, at most 77 bytes).
- **D23 step 3 (writes, branch nfs34, 2026-10-28):** `SO_LINGER` 13 at `SOL_SOCKET` with `struct linger` (Linux's
  `{l_onoff, l_linger}`, 8 bytes; shorter -EINVAL): `{1, 0}` closes by an abort (a reset, the port free at once); a
  longer linger is answered by `getsockopt` but never waited for. Not frozen: the `.nfs` stand-in names.
- **D29 ZINE step 2 (`SYS_zine` 93, branch zine02, 2026-10-30):** ops `ZINE_INFO` 0 and `ZINE_GO` 1; `struct uzine_info`
  (28 bytes first: size, layout, attn, chip_total, chip_free, fast_total, fast_free) and `struct uzine_go` (32 bytes
  first: size, blob, blob_size, vol, vol_size, blk, blk_size, flags 0); both only grow at the end, the caller passes
  its size (kernel/zine.h). Not frozen: the kernel-blob interface after them (one build; a blob of another layout is
  -ENOEXEC).
- **D29 16.23 (branch zine14, 2026-11-13):** `SYS_zine` op `ZINE_MAP` 2 (root's) with `struct uzine_map` (20 bytes
  first: size, fd, first, n, ext) and `struct uzine_ext` {lba, count}, `UZINE_HOLE` 0xFFFFFFFF; answers the runs
  filled (0 past the end), -ENODEV (the session has no reader: not the IDE drive), -ENOSYS (the server lacks
  `FS_BMAP`), -EPERM, -EBADF, -EINVAL, -EFAULT. `FS_BMAP` 28 (a0 the inode, a1 its first 512-byte sector, a2 u32 pairs,
  a3 their room): runs of sectors on the server's device, each following the one before in the file, holes
  0xFFFFFFFF, the last ending at the file's last sector; 0 at or past the end; -EINVAL not a regular file; -ENOSYS a
  server without it. The kernel-blob interface's layout became 2 (`struct zine_args ide`; not frozen).
- **D29 12.1, running by name (branch zine04, 2026-10-31):** a file a program spawns that has the x bit and starts with
  the longword `0x000003F3` (AmigaOS's `HUNK_HEADER`) is run as `/bin/zine PATH ARGS...` (argv[0] "zine"); without
  `/bin/zine` the spawn is -ENOEXEC (the kernel log names the file). Such a file may be larger than 16 MB (Zenix
  programs are refused above that, -EFBIG; the limit was 256 KB until 2026-11-13: it only grows). Since the same day the
  loader also refuses more relocations than half the image's bytes (ZEXE: `image_size / 2`; ZEX2: the two lists
  together, `data_size / 2`): each names its own even word, so no linker writes such a file.
- **Audit block 3 B3-12 (`SYS_envset`, 2026-10-30):** a block whose last byte is not 0 is refused with -EINVAL
  (checked on the kernel's own copy; the old environment kept); a block of 0 bytes still empties it. An addition only:
  every caller in the tree ends its block with a 0, and before, such a block was taken and every child's `strlen` ran
  past it.
- **Supplementary groups (owner 2026-10-31, branch groups):** `SYS_groups` 94 with `GROUPS_GET` 0 (a2 a buffer of
  16-bit ids, a3 its room; 0 counts; a smaller room than the list -EINVAL) and `GROUPS_SET` 1 (a2 the ids, a3 the count,
  at most `NGROUPS`; root only, -EPERM); `NGROUPS` 8 (it may only grow); the list inherited on spawn and kept by
  setuid, setgid and set-user-id programs. `UMSG_GROUPS` 16 in `struct umsg`'s kflags, set by the kernel only, and
  `struct umsg_groups { u16 n, g[NGROUPS]; }` right after `struct umsg` in memory (`UMSG_GROUPS_AT`); `struct umsg`
  itself is unchanged, so a program's own `SYS_call` and older servers are as before. `id`'s `groups=` field (after
  `euid=`), Linux's form.
- **D30 (FAT, branch fat, 2026-10-31):** `/etc/fstab`'s type `fat` and mount's FAT options (`uid=`, `gid=`, `fmode=`,
  `dmode=`, `ro`, `rw`, `force`); `fsinfo.type` `fat`; the program text `/sbin/fatd DEV -id START,SIZE [-o OPTIONS]`.
- **D30 read-only mode (branch fatro, 2026-11-13):** added only: fatd reads `DISKCAP_RO` and then mounts read-only; `-o ro` writes nothing (no clean mark, FSInfo or date) and every change answers `-EROFS`; on a `DISKCAP_RO` device `mount` accepts type `fat` (as `iso9660` and `exfat`) and refuses `-o rw` (mount's and fatd's own message). No option, message type or error number is new; a writable device is as before.
- **D31 (OFS, FFS, branch ffs, 2026-10-31):** `/etc/fstab`'s type `ffs` and mount's FFS options (`uid=`, `gid=`, `fmode=`,
  `dmode=`, `ro`, `rw`, `blocksize=`, `reserved=`); `fsinfo.type` `ffs`; the program text `/sbin/ffsd DEV -id START,SIZE [-o OPTIONS]`.
- **D32 (PFS3, branch pfs3, 2026-10-31):** `/etc/fstab`'s type `pfs3` and mount's PFS3 options (`uid=`, `gid=`, `fmode=`, `dmode=`, `ro`, `blocksize=`; `rw` is refused); `fsinfo.type` `pfs3`; the program text `/sbin/pfs3d DEV -id START,SIZE [-o OPTIONS]`.
- **D33 (LhA and LZX, branch lha, 2026-11-01):** the commands `unlha` and `unlzx`, their commands `l`, `t`, `x`, options `-f`, `-q`, `-d`, `-L` and exit statuses (0, 1, 2).
- **D34 (ZenixFS as the root, branch zroot, 2026-11-01):** `FS_HEALTH` 26 (root only; bit 0: the server can only read; a server without it: -ENOSYS); `zfsd`'s word `-fsck`; `zpkgindex`'s header line `systemz VNUM VSTR FILE SIZE SHA256 min MIN`, its file `zenixz-VNUM.zup` (an older zpkg ignores it: other header words are growth); `fsck.zenixfs`'s `-y` and exit statuses (0, 1, 2); `mkroot.sh`'s `ROOTFS=zenixfs`. The format of ZenixFS volumes is unchanged (version 1).
- **Paths (owner's PFS3 work, branch paths, 2026-10-31):** `FS_PATHMAX` 256 (it was 160; it may only grow): a path given to a system call, an absolute path and the working directory's text at most 255 bytes, -ENAMETOOLONG beyond; `PATH_MAX` and `ZPATH_MAX` 256 (older programs: 64, and they keep working). No message or struct changed: `FS_PATHMAX` is the size of the two sides' buffers, and D26's TEXT is at most the server's own number, inside the kernel's. The rule that lets a server use the larger number is D15's, the kernel never older than the root, with the one exception architecture.md section 7 names. `getcwd`'s -ERANGE stands for a caller's smaller buffer. `udirent`'s 64-byte name and `umountinfo`'s 48-byte path are unchanged.
- Not on the list: the kernel's internal file kinds. libz is linked into each program, so it needs no rule of its
  own.
- **D35 (the installer, branch install, 2026-11-03):** `/etc/hostname` (one line, 1-63 of `a-z 0-9 -`; login shows it in its prompt and sets `$HOSTNAME`, `hostname` prints it); `zinstall`'s options `--list`, `--undo [FILE]`, `--hostname NAME`, `--root-password-file FILE`, `--user NAME`, `--user-password-file FILE`, `--user-name TEXT`, `--no-user`; `zpkg --fetch DIR [--zfs]`; the copy `/var/lib/zinstall/table-before` (`ZTB1`, read only by the same build's `--undo`). Grown (D35 3b, branch inst2, 2026-11-05): `zinstall`'s options `--startup`, `--root`, `--home` (`keep:NAME`, `format:NAME`, `none`) and `--server URL|none`.
- **D46 (USB sticks, branch usb, 2026-11-12):** the port `usb` (the service `/sbin/usbd`); `DISK_USBHELLO` 11 and the posted record `struct urec` between usbd and diskd (they only grow at the end); the quiesce step `DRVS_WAIT` 3; the hardware table's `xhci` entry; the device names `usb0`, `usb0pN`; `lsusb`'s options `-v` and `--hold`. Details in docs/claims.md and docs/d46-usb.md.
- **D67 (writing to USB sticks, branch usbwrite, 2026-12-06):** `struct urec`'s kinds `UR_WRITE` 2 and `UR_FLUSH` 3, `UR_ADD`'s `result` bits `UR_WRITABLE` 1 and `UR_REFRESH` 2 (an old usbd sends 0: read-only to a new diskd; an old diskd ignores them), the requests' `a` as diskd's deadline (0: none, D46's limits); `FS_HEALTH`'s bits `FSH_DIRTY` 2 and `FSH_WPROT` 4 (fatd, exfatd); `struct usbdevinfo`'s `flags` (its first size stays 68), `USBDEV_WP`; the command `eject [--color[=WHEN]] [DEVICE]` and its line `DEVICE: everything is written; it is safe to remove`; exfatd's options `rw` and `force`. The exFAT volumes written follow Microsoft's specification (no Zenix format). Details in docs/claims.md and docs/d67-usb-writes.md.
- **D51 (TrueType fonts, branch ttf, 2026-11-13):** `/usr/share/fonts/truetype/NAME.ttf` as a source of
  `font NAME SIZE` (after `/usr/share/fonts/amiga/`); the cache `/var/cache/fonts/NAME/SIZE` and `NAME.font` (AmigaOS's
  formats) and its stamp, the file's last 28 bytes: `HUNK_DEBUG` (0x3F1), 4, `ZTTF`, the .ttf's size, its time,
  `TTF_STAMP_VER << 16 | SIZE` (a new renderer raises the version: its files are made again), `HUNK_END`; the command
  `ttf2font` (`-q`, `-o DIR`, `-n NAME`, `-c`, sizes 4-64, exit statuses 0, 1, 2).
- **D53 (scripts by their `#!` line, branch shebang, 2026-11-13):** a file a program spawns that has the x bit and
  starts with the bytes `#!` runs as `INTERPRETER [ARG] PATH ARGS...`: the interpreter's path as written on the first
  line (no `$PATH` search; relative to the caller's working directory), at most one argument (the rest of the line,
  inner spaces kept, spaces and tabs at its end removed), the path the spawn was given, then the original arguments
  after `argv[0]`. The line (from `#!` to the newline) is at most 127 bytes; a longer one, or one with no interpreter,
  is -ENOEXEC, never cut. A carriage return is not removed. The interpreter must be a Zenix program (a script or an
  AmigaOS program there: -ENOEXEC). The list keeps spawn's limits (-E2BIG). Set-user-id: neither the script's bit nor
  its interpreter's is honoured. The process's name is the script's file name. A script may be of any size. A file with
  no program header, no `HUNK_HEADER` and no `#!` stays -ENOEXEC. These may only become more permissive (a longer line,
  more levels), never change meaning.
- **D54 (the debugger, branch debugger, 2026-11-13):** system call 100 `debug(op, pid, arg)` and its ops 1-14 with
  their argument meanings (`kernel/dbgproto.h`); `DBGW_*` 1-9; the structs `udbgregs`, `udbgstop`, `udbginfo` (each
  starting with the caller's size, 0 the first size: 76, 24, 28; they grow only at the end) and `udbgmem` (12 bytes);
  `DBG_CONT`/`DBG_STEP`'s argument a signal (0 none). The rules: only one's own processes (same effective and real id,
  not `nodebug`: a set-user-id start, an unreadable file, a `setuid`), root any; never pid 0/1, a process without a
  parent, a system process, `priv`; a program started under the debugger stopped at its entry (`DBGW_EXEC`, PC = the
  entry) with a private copy of shared code and without its set-user-id; the breakpoint is `ILLEGAL` (0x4AFC), only in
  the image; `SIGINT` to a traced process stops it for the debugger; a fault stops it, then it ends as before (139);
  `sigreturn` keeps the trace bits; a stray trace exception is harmless; the debugger's death detaches what it
  attached to and kills what it started; a target's end is reported once by `DBG_WAIT` (`DBGW_EXIT`). The crash lines
  `[kernel] pid N regs: base B code C sr S pc P d0..d7 X*8 a0..a7 X*8` and `[kernel] pid N frames: K R1 .. RK` (zdb
  reads them; not for root's or a `nodebug` process): words may be added at the end of each, never moved. `zld -M`'s map is `nm -n`'s format.
- **D68 (the debugger's kernel part on demand, branch dbgdemand, 2026-12-06):** `SYS_debug` op 15 `DBG_LOAD` (d2 the
  file's length, d3 the caller's copy of it): 0 loaded, or already loaded; -ENOSYS a kernel without a part; -ENOEXEC
  not the part this kernel was built with (its length or its BLAKE2s-256); -EFAULT, -ENOMEM; ops 1-14 -ENOSYS until a
  load (the accepted change above); an unknown op (0, 16 and up) -EINVAL with the part or without, whatever the pid
  (before D68 such an op with a pid not traced by the caller answered -ESRCH: no program asks for one). The path
  `/lib/zdb/dbg.kmod` (`DBG_KPART`, in base). The crash lines stay with the part absent. Not frozen: the file's format
  (`ZKMD`, the relocation rule) and `struct dbgops` (the kernel and its part are one build, pinned by the hash).
- **D55 (screens of their own, branch intro, 2026-11-14):** the display protocol's `DPY_SCREEN` 18 (a[0] `struct
  dpyscr`, first size 36: size, w, h, depth, flags, planes, bytes, pstride, bpr, ncop, ncol, pad, palette; `DPYSF_LACE`
  1, `DPYSF_HAM` 2, `DPYSF_EHB` 4, `DPYSF_SCROLL` 8, `DPYSF_BACK` 16, `DPYSF_MOTION` 32; the answer the vertical-blank
  count from which it shows, or -EINVAL, -EFAULT, -EBUSY, -ENODEV, -ENOMEM, -ENOSPC), `DPY_SCR_SET` 19 (a[0] `SS_PALETTE`
  1, `SS_COPPER` 2 (-EINVAL with the instruction's index in a[3], -1 the fetch), `SS_PLANES` 3, `SS_FRONT` 4,
  `SS_COLOURS` 5 (the next count `CO_COLOUR`s from an instruction, others passed over; -EINVAL with a[3] the colours
  set)), `DPY_SCR_CLOSE` 20; `struct dpycop` (8 bytes: op, a, b, c) with `CO_WAIT` 1, `CO_COLOUR` 2, `CO_PLANE` 3,
  `CO_MOD` 4, `CO_SCROLL` 5 and their checks (docs/d55-screens.md section 5; a list refused today may be accepted by a
  later displayd, never the other way); `DPYSCR_COPMAX` 1024 at least; a screen's events with `win` 0; libdisplay's
  `dpy_screen`, `dpy_scr_set`, `dpy_scr_close`, `dpy_vwait`, `dpy_vcount`. The kernel's `SYS_console` op 12
  `CON_VBLANK` (no descriptor, any process: a2 the count to wait for, bit 31 only asks; the count now, 31 bits; at
  most 100 ms; -EINTR not restarted; -ENODEV without a display) and op 13 `CON_HOLD` (the grab's descriptor and
  process: a2 a pid and a3 the base of a chip RAM region that pid's memalloc gave -> its size; a2 0 lets go; `NHOLD` 4
  at least; a held region's memfree -EBUSY; its owner's end hands the block to the grab's process); the grab's record
  `GEV_GONE` 6 (x the hold's slot, ch the base big-endian), the wheel's `GEV_KEY`s 0x7A up and 0x7B
  down, a step each, never bit 7, ch 0 (D135), and a record of type 0 that says nothing (readers skip it:
  an unread `GEV_GONE` whose block was let go becomes one).
- **D58 (the IRC client, branch irc, 2026-11-17):** `irc`'s settings file `~/.config/irc/config` (`SETTING VALUE` a
  line, `#` comments; the settings `server port tls nick user realname password sasl quit charset scrollback
  reconnect bell autojoin highlight`, the last two up to 8 words; an unknown setting is an error), its keys file
  `~/.config/irc/keys` (files' format, D48) with the action names of docs/man/irc.txt; the command's options
  (`-c -n -p -t -K`); `/lib/tls/tlspipe HOST PORT`'s contract (the socket its descriptor 2, the plain text on 0 and
  1, its first line `ok`, `ok clock DATE` or `error TEXT`, `info TEXT` lines before it, exit 0/1/3), shared with the
  e-mail client (D59; it was `/lib/irc/tlspipe` until D59 moved it into the package `tls`, before any release).
- **D77 (Zenith IRC, branch d77-irc, 2026-12-16):** `zenith-irc`'s networks file `~/.config/zenith-irc/networks`
  (blocks of `SETTING VALUE` lines, `#` comments, each block from `network NAME`; the settings `server port tls nick user
  realname login account autojoin highlight charset connect`; never a password), its settings `scrollback quiet
  alt-numbers members window`, its keys file's action names (docs/man/zenith-irc.txt), the options `-v -at -size -K`,
  and its keyring entries (service `irc`, the user the account, the host the server). irc's core (net/irc/irc.h)
  grew at the ends of its structs only: `keepfmt`, `away`, `sasl_ok`, a window's `unread` and `hilite`, the line kind
  `IRC_K_EVENT` 7.
- **D59 (the e-mail client, branch mail, 2026-11-17):** `mail`'s settings file `~/.config/mail/config` (`SETTING VALUE`
  a line, `#` comments; the settings `imap pop tls port user password passcmd smtp smtp_tls smtp_port smtp_user
  smtp_password smtp_passcmd from sent folder editor limit plain_auth`; `tls`/`smtp_tls` take `on`, `starttls`, `off`;
  an unknown setting is an error; refused when others may change it, or read it while it holds a password), its keys
  file `~/.config/mail/keys` (files' format, D48) with the action names of docs/man/mail.txt; the command's options
  (`-c -f -s -K`) and `mail -s SUBJECT ADDRESS...` reading the text from standard input; the package `tls` owning
  `/lib/tls/tlspipe`; `keys_tty` in display/keys.h (a key from a terminal: the codes of the shared parser).
- **Audit 2026-11-23 OS-5 (the Unicode font on demand, branch wins, 2026-11-24):** `CON_UFONT` with a2 0 and a3
  `CONUF_LAZY` (1): no font now (one loaded stays), init asked at the first cell above U+00FF to be drawn (a2 0 with any
  other a3 still drops the font); `SYS_wait`'s `WAIT_CONSOLE` result `ST_CONSOLE` + 0 (0x200): init loads the font
  (given only after a `CONUF_LAZY`, so an older init never sees it).
- **D133 (consoles of 7 x 7 cells, branch console7, 2026-12-26):** `CON_UFONT` grown: ZCF1 with width and height 7
  (both, or -EINVAL): glyphs of 8 bytes, bits 7-1 the pixels, bit 0 and the last byte 0, index bytes 0 and 1 name
  half-pages, U+0020-U+007E and U+00A0-U+00FF each a glyph of its own, the space blank, no entry 32-255; every console
  without a `CON_FONT` is then 91 columns of 7-line rows (`SIGWINCH`), one with a `CON_FONT` 80 columns of 8 x 8 from
  before the call returns until the font goes; -EBUSY while a graphics card has the consoles (a card taking them drops
  such a font), `ST_CONSOLE` + 0 given then and when they come back. An older kernel answers -EINVAL. `CON_LINE` and
  `CON_GRAB` keep their meaning (the lines shown are the rows' times the cell's height; the frame 640 x 256 or 200).
- **D133 7a (the terminal windows, 2026-12-26):** the font word `DPYF_CELL` 255 in `DPY_FONT_INFO` (loads the consoles'
  7 x 7 font; -EINVAL when they are 8 x 8, and from an older server: use font 0) and O_TEXT (before it was loaded: the
  8 x 8), never a table's id; `DPY_WM_PLACE`'s a[3] `DPYPL_NEAR` 1 (the size to the nearest step; an older server
  ignores a[3]).
- **D62 (the screen's settings, branch screen, 2026-11-27):** `CON_MODE`'s a2 grown: a mode \| `CONM_PAL` 0x10 or \|
  `CONM_NTSC` 0x20 (root; the answer the mode \| the standard's bit; -ENODEV the other standard on an OCS Agnus,
  -EINVAL both bits), `CONM_INFO` 0xFE (any process: the mode \| the standard's bit \| `CONMI_AGA` 0x100,
  `CONMI_SHRES` 0x200, `CONMI_BEAM` 0x400, `CONMI_NTSCX` 0x800; an older kernel answers -EINVAL to root, -EPERM to
  others: how a program tells); `DPY_MODE`'s `DPYM_SHRES` 3, `DPYM_SHRES_LACE` 4 (AGA), a[1] the depth (0 as it is, 3,
  4; with a[1] not 0 the answer is the mode \| the depth << 8; `DPYMD_ASK` 0xFF only asks), `EV_SCREEN`'s `x` the
  depth (0 from an older server), libdisplay's `dpy_mode2`; `/etc/screen` and `~/.config/screen/screen` (`video
  auto|pal|ntsc`, `console hires|hires-lace`, `console-colours auto|2|4|8|16`, `console-font auto|none|NAME`,
  `desktop hires|hires-lace|superhires|superhires-lace`, `desktop-depth auto|2|3|4` (2 since 2026-12-24; an older zdesk or displayd says it is unknown and takes its own), `desktop-font NAME SIZE|builtin`,
  `rtg front|WIDTHxHEIGHT[xBITS]`, `#` comments; a line of a kind the file lacks falls back to the older files:
  `/etc/console`'s `colours`, `font`, `mode`, `/etc/zdesk/screen` and `~/.config/zdesk/screen`'s `mode`, `font`);
  `/var/run/console`'s `video` line (grown at its end); `screenprefs [-v] [-T|-W]`, `-l` (its lines: `video STD (...)`,
  `console MODE WxH CxR [*]`, `desktop MODE WxH depth 3[,4] [*]`, `rtg ...`), `-q`, `-K`, `[-s] [-y] video|console|
  desktop ...`, `-s rtg ...`; `conprefs` and `deskprefs` other names of it with their frozen options; the keys file
  `~/.config/screenprefs/keys`'s actions; zenixboot's `RTGMODE=WxH[xBITS]` (implies `RTG`).
- **D63 (the PiStorm's own graphics, branch pigfx, 2026-11-28):** `struct hwdisp` (136 bytes: u16 width, height; u32
  flags `HWD_SIZE` 1, `HWD_EDID` 2; the EDID's 128 bytes) at `HWDISP_ADDR` (0x1100 + 440, after the hardware table,
  not in `struct hwinfo`, which is closed at 440 bytes: a field it needs later goes after `hwdisp`, at 576), written by
  the kernel at boot on a Pi; `HWFB_PI` 4 (with `HWFB_TEST`: a test's pretend Pi,
  its picture memory's size in `dl_rtg`); the HVS's list memory words Zenix uses (0x800 the blank list, 0x801 "ZCON"
  0x5A434F4E and 0x802 the console's list, 0x808 the kernel, 0x820 and 0x840 lists A and B, 0x900 the palette);
  `DPY_CARD` 22 (a[0] a `struct dpycard`, first size 16: size, flags (`DPYCF_LIVE` 1, `DPYCF_PI` 2), w, h, bits,
  pad, ow, oh, pad2; a[1] `DPYC_SET` 0 or `DPYC_GET` 1; an older server answers -EINVAL: no card size of its own),
  libdisplay's `dpy_card`; `/etc/screen`'s `pi off|WIDTHxHEIGHTxBITS` (BITS 8, 16, 32); screenprefs' `[-s] [-y] pi ...`,
  its `-l` lines `pi off [*]` and `pi WxHxBITS (live|next start) [*]`, `-q`'s `, pi ...` at the line's end on a Pi
  only; `pidisplay -l|--list` (its lines `output WxH HZ`, `monitor NAME`, `preferred WxH`, `memory ADDR BYTES`, `mode
  WxH BITS... [native] [preferred]`: new words only at a line's end), `-d|--dump [WORD]`, `test WxHxBITS`, `console`.
- **D64 (colour across the system, branch colour, 2026-12-01):** `/etc/colors` (`NAME VALUE` lines, `#` comments, the
  first 1 KB read) and `ZENIX_COLORS` (`NAME=VALUE` items separated by `:`), a VALUE being SGR parameters (digits and
  `;`, at most 15; an empty one no colour); the 24 names and their meanings (docs/d64-colour.md section 3, man
  colors): `error warning ok name heading option ref subsys header added removed hunk match fname lineno sep dir link
  exec comment string number keyword preproc` (names only grow; the defaults may change); `--color[=WHEN]` on `diff`,
  `man`, `dmesg`, `zpkg` and `edit` (with ls's and grep's: `always|yes|force`, `never|no|none`, `auto|tty|if-tty`);
  `less`'s `-PTEXT`; libz's `zcolor`, `zcolor_from`, `zcoloropt`, `zcolor_on`.
- **D65 (native RTG, branch nrtg, 2026-12-06):** `SYS_console` op 14 `CON_CARD` (kernel/cardproto.h): a2 a `struct
  ucard` (64 bytes, `UCARD_FIRST`: size, flags `UCARDF_*` 1-32, data, len, w, h, bits, first, cols, rows, ow, base,
  bpr, vram, oh, dw, dh, format, pad, name[20]; every u32 4-aligned), a3 the request `CARD_INFO` 0 .. `CARD_SHOW` 9
  (the op word's descriptor the grab's for `CARD_DESK` and `CARD_PAL`); `struct ucardmode` (8 bytes: w, h, bits
  `UCMB_*`, flags `UCMF_*` 1-16, pad); `DPY_CARD`'s flag `DPYCF_DRIVER` 4; `/etc/screen`'s `console-card
  off|auto|WIDTHxHEIGHT` and `desktop-card off|auto|WIDTHxHEIGHT[xBITS]` (the `pi` line read as desktop-card's older
  spelling, taken out by screenprefs' Save); screenprefs' `[-s] [-y] console-card ...` and `desktop-card ...`, its `-l`
  lines `console-card off|auto [*]`, `console-card WxH CxR [*]`, `desktop-card off [*]`, `desktop-card WxHxBITS
  (live|next start) [*]` (the `pi` lines kept on a Pi), `-q`'s `, console-card ..., desktop-card ...` before D63's `, pi
  ...`; `gfxcard` (no argument) and its line `gfxcard: NAME, N KB: the consoles at WxH, CxR` (or `... on the
  chipset`); `/lib/card/NAME.card` as the place of drivers and their `ZCRD` header's place and first words (magic,
  layout); the HVS list words 0x860-0x88F (list C, the consoles' palette). Not frozen: `struct cardenv` and `struct
  cardops` (a kernel and its drivers, one update; `CARD_LAYOUT` refuses a mismatch). `pidisplay test` and `console` keep
  their meaning, through `CON_CARD` while the kernel's driver holds the HVS. `CON_MODE` and `CON_COLOURS` answer as
  before; with the consoles on a card a setting changes the chipset's screen only.
- **D66 (UI scaling, branch uiscale, 2026-12-06):** `struct ucard` grown to 68 bytes (`UCARD_CELL`): `cellw`, `cellh`,
  `pad3` (`CARD_CON` in: the consoles' cell, 0 x 0 auto, 8x8, 8x16, 16x16, 16x32; a smaller size: 8 x 8; `CARD_INFO`
  out: the cell in use); the request `CARD_GEOM` 10 (any process, size 68: the text a size and cell give, nothing
  changed); `DPY_SCALE` 23 (a[0] 0 asks, `DPYSC_AUTO` 0xFF, or the scale in halves 2, 3, 4, 6, 8; the answer the scale
  in halves `| DPYSCF_AUTO` 0x100); `EV_SCREEN`'s `y` (the scale in halves, 0 from an older server); `struct dpyhello`
  grown to 48 bytes (`DPYHELLO_SCALE`: `scale`, `pad`); libdisplay's `dpy_scale` and `dpy_scaleset`; `/etc/screen`'s
  `console-cell auto|8x8|8x16|16x16|16x32` and `desktop-scale auto|1|1.5|2|3|4` (the latter in a user's
  `~/.config/screen/screen` too); screenprefs' `[-s] [-y] console-cell ...` and `desktop-scale ...`, its `-l` lines
  `console-cell auto (CELL) CxR [*]`, `console-cell CELL CxR [*]`, `desktop-scale auto [(N) WxH *]`, `desktop-scale N
  WxH [*]`, `-q`'s ends `, cell CELL` and `, scale N` after D63's `, pi ...`; `console-card WxH CxR`'s CxR is now the
  text at the cell in effect; gfxcard's line ends `, CELL cells` (`gfxcard: NAME, N KB: the consoles at WxH, CxR, 8x16
  cells`).
- **D69 (the checked blitter and Copper, D60 stage 7, branch d60st7, 2026-12-07; kernel/chipsproto.h):** `SYS_console`
  op 15 `CON_BLIT` (the descriptor of a checked grab: a2 an array of `struct ublit`, 40 bytes fixed: con0, con1, afwm,
  alwm, apt, bpt, cpt, dpt, amod, bmod, cmod, dmod, adat, bdat, cdat, size; a3 the count 0..`UBLIT_MAX` 32 \|
  `CONB_WAIT` 0x100, the other bits 0 (-EINVAL); each record checked and started in order, a refused one ends the call; a record of more than `UBLIT_AREA` 32,768 words, line mode, an odd
  pointer or modulo -EINVAL; a channel outside one block of the caller's own chip RAM -EFAULT; -ETIMEDOUT, -EINTR;
  -EOPNOTSUPP without protection, -EBADF not a checked grab's descriptor) and op 16 `CON_COPPER` (a2 `COPA_INFO` 0,
  `COPA_NEW` 1, `COPA_FREE` 2, `COPA_WRITE` 3, `COPA_ENTRY` 4, `COPA_BEAM` 5, `COPA_POKE` 6 (`struct ucoppoke`: n
  1..`UCOPP_MAX` 1,024, then n `{u32 dst; u16 val, pad}`, data words of instructions valid alone, written at once); `struct ucopinfo` 16 bytes: size, stub0,
  stub1, line; `struct ucopw`: n 1..`UCOPW_MAX` 8, then n `{dst, src, words}`, at most `UCOPW_WORDS` 8,192 words a
  call, written in their order; `struct ucopent` {entry0, entry1}; `NARENA` 6, `COPA_MAXBYTES` 64 KB; the rules of what
  an arena may hold, docs/d69-checked-chips.md 5.3, only grow stricter where a register is dangerous). `CON_GRAB`'s
  `cop` 0 asks for a checked grab (full protection; -EINVAL without, where it was -EFAULT); **a change of meaning,
  accepted under the partner's "Full memory protection, yes" (2026-12-06)**: with protection on (not `MMU=D41`) a grab
  with a list of its own is -EPERM but on a boot that brought an update bundle, before its first checked grab.
  `SYS_drv` op 11 `DRV_HOLD` (the disk server; a the DMA memory of the `usb` service's claim, b 1 hold, 0 let go;
  -EPERM, -ENOENT, -EBUSY). A graphics card driver file's ZEXE header `+28`: the length of its code and constants (0:
  not given; the kernel sums them for ZINE's check).
- **D105 (the FPU for processes, branch d105-fpu, 2026-12-18; docs/d105-fpu.md 5, 12):** `SYS_fpu` 104, `fpu(op, a,
  b)`: `FPU_INFO` 0 (-> the kind `FK_*` 0-5 in bits 0-7, `FPUI_USABLE` 0x100, `FPUI_NEEDSP` 0x200), `FPU_ON` 1 (-> 0,
  -ENODEV, -EAGAIN, -ENOMEM; a second call 0), `FPU_LOAD` 2 (a: the part's file in memory, b: its length; -> 0, also when it is loaded already, -ENODEV, -ENOSYS (a kernel built without it), -ENOEXEC, -ENOMEM, -EFAULT; the files `/lib/fpu/fpsp040.kmod` and `fpsp060.kmod`, one build with the kernel: their format is not frozen). `FPU_INFO` with a = 1: the exceptions the part took. An FPU process's state is kept across
  every switch, signal and ZINE session; an FPU fault (vectors 48-55, 60, an FPU instruction this CPU lacks, a 68060's
  FPU instruction without `FPU_ON`) is a fault as before (killed, 139): D16's "faults have no handlers" holds.
  `struct sigframe` is unchanged. An FPU build's start code: `FPU_ON` before any FPU instruction, FPCR `0x80`, a refusal
  "PROG: this build needs an FPU (REASON)" and exit 126. `GUEST_ON`'s answers unchanged.
- **D57 (ZINE's guest mode, branch d57guest, 2026-12-07; docs/d57-zine-guest.md 12.3, 12.5):** `SYS_guest` 103,
  `guest(op, a, b)`: op `GUEST_ON` 1 (a: the long for address 4; -> the boot's AttnFlags, -EINVAL, -ENOMEM), op
  `GUEST_CACHE` 2 (-> 0; any process). A guest's SIGILL frame (only after `GUEST_ON`, only for vectors 4, 8, 10, 11, and since
  2026-12-27 2: a write to DMACON, a sprite's register or a colour, to be stepped over; since 2026-12-29 5, 6, 7: a division by
  zero, CHK, TRAPV, the PC the next instruction's):
  `struct sigframe` grown by `vec` at 84, `size` `SIGFRAME_GUEST` 88; every other frame stays 84 and D16's "faults
  have no handlers" holds for every process that is not a guest. The display protocol: `DPY_CANVAS` 24 (a[0] the
  window, a[1] `struct dpycanvas *`: `size`, `data`, `pstride`, `bpr`, `depth`, `x`, `y`, `w`, `h`, first size 24;
  -> 0, -ENOENT, -EINVAL, -E2BIG, -EFAULT, -ENOMEM; since 2026-12-27 `map`, 16 bytes at 24, read when `size` is
  `DPYCANVAS_MAP` 40 or more: the desktop's pen of each of the picture's, all 0 for none) and the window kind
  `WK_GUEST` 4 (no frame of the server's).
- **D57 22 (a guest as a music player, branch guest-hippo, 2026-12-27; docs/d57-zine-guest.md 22):** `SYS_guest`'s ops
  `GUEST_ALLOW` 3 (root only; -> 0, -EPERM; kept by the children), `GUEST_CHIPS` 4 (a 1: the custom chips' registers
  may be written, 0: only read; -> 0, -EPERM, -ENOMEM; without protection 0 and nothing changed), `GUEST_TIMER` 5 (a:
  CIA-A timer B's period in E-clocks, 1000 to 65536; 1: the timer as the program set it itself; 0: off; 2, since
  2026-12-30: the program writes its registers itself, Zenix leaves it alone until the guest ends; -> 0, -EPERM
  not a guest, -EBUSY another guest's, -EINVAL). `SIGVTALRM` 26 (Linux's number, default action: ends the process) is
  the timer's signal. A guest's caught SIGALRM and SIGVTALRM may run their handler in the middle of a system call that
  waits for a server; there only `exit`, `hrtime`, `alarm`, `sigprocmask`, `sigreturn` and `guest` work, every other
  call answers -EBUSY, the frame's registers and PC are 0. A guest's view: with protection on, a page of its own at
  $BFD000, $BFE000 and $DC0000, and $DFF000-$DFF1FF to read (not with `MMU=STRICT`).
- **D57 23.21 (a guest's blitter in software, 2026-12-28; docs/d57-zine-guest.md 23.21):** `SYS_guest`'s op `GUEST_BLIT` 6
  (a: a `struct gblits` in the guest's memory at an even address, 0: none; -> 0, -EINVAL). `struct gblits`, 248 bytes:
  `n` the writes noted, `fa` the address of the last access error, then up to 30 pairs `a` (the size, 1, 2 or 4, in the top byte,
  the address below it) and `d` (the value). The guest empties it by writing 0 to `n`. With it set, a write to
  $DFF040-$DFF07F is noted and dropped, and vector 2 given at one that starts a blit (BLTSIZE, BLTSIZH), when 28 are
  noted, or where the CPU runs the instruction again (then nothing is noted; `fa` says where).
- **D57 23.33 (a guest's writes to Paula's registers, 2026-12-28):** `GUEST_CHIPS` with a 2: the chips' page only read, and a
  write to $DFF0A0-$DFF0DF, or to the sound's bits of DMACON, INTREQ and ADKCON, done by the kernel (-> as for 1). Where the CPU runs the
  instruction again, and for a 68040's MOVEM, the guest gets vector 2 and asks `SYS_guest`'s op `GUEST_PAULA` 7 (a: the
  address, the size, 1, 2 or 4, in the top byte; b: the value; -> 0, -EPERM without `GUEST_CHIPS` 2).
- **D57 23.38 (the clock without a system call, 2026-12-29):** `SYS_guest`'s op `GUEST_TICKS` 8 (a: a long at an even address in
  the guest's own data block, 0: none; -> 0, -EINVAL). The kernel writes the ticks (`SYS_ticks`) there at once and at each tick
  that finds the guest running.
- **D57 step (b) (D2: menus with sub-items and check marks, the guest's own frame; branch d57b, 2026-12-07;
  docs/d57-zine-guest.md 13.2):** `DPY_MENU`'s text may hold the bytes `MNU_OFF` 1, `MNU_CHECKIT` 2, `MNU_CHECKED` 3,
  `MNU_BAR` 4 before a label (`MNU_OFF` also before a title) and `MNU_KEY` 5 (the shortcut's text) and `MNU_SUB` 6 (a
  sub-item, repeated) after it; a text without them means what it meant; the limit `DPY_MENUBIG` 4096 bytes
  (`DPY_MENUMAX` 512 stays, the first limit). `EV_MENU`'s `arg`: the item in the low byte, the sub-item + 1 in the high
  byte (0 for the item itself). `DPY_WIN_SET` what `WS_FRAME` 3 (a[2] `FP_TITLE`, `FP_SIZE` or `FP_DEPTH` 7; a
  `WK_GUEST` window the left button was last pressed in, once a press, -EINVAL else; 1 instead of 0 since 2026-12-27: let
  go already, the client gets that release; `FP_DEPTH`: to the back if the window is the front
  shown one of its layer, else to the front) and `WS_FLAGS` 4 (a[2] the `WF_*` flags); the window flag `WF_RMB` 2 (no
  `EV_WM_CLICK` for a right press on it); the event `EV_MOVED` 11 (x, y the frame's new place; only to the client of
  a `WK_GUEST` window).
- **D57 step (c) (branch d57-stepc, 2026-12-07; docs/d57-zine-guest.md 14.2):** `DPY_WIN_SET` what `WS_PLACE` 5 (a[2]
  `x << 16 | y`, the frame's wanted top left, signed; a[3] `w << 16 | h` the inside's wanted size, 0 the present one: with a window manager it gets `EV_WM_SIZE` with that place and the present
  inside, else the server places it; `EV_MOVED` to the client) and `WS_STACK` 6 (a[2] 0 to the front, 1 to the back of
  its layer; the focus kept); both only for a `WK_GUEST` window of the caller's (-EINVAL else, -ENOENT not the
  caller's). `zine -w PROGRAM [FILE...]` (the guest started as Workbench starts a tool, a `WBStartup` message).
- **D57 step (d) (branch d57-stepd, 2026-12-07; docs/d57-zine-guest.md 15.2):** `DPY_WM_MENUPICK`'s menu 255 with
  item `MENUPICK_NULL` 0xFFFF (the focused window's menus closed without a pick) and `MENUPICK_VERIFY` 0xFFFE (its
  menus about to show): passed on as `EV_MENU` (code 255, arg as given) only to a `WK_GUEST` window's client, 0 and
  nothing done for any other window. `zine install ARCHIVE [NAME]`, `zine uninstall NAME`, `zine list` (zine's manual
  page). The guest prefix's layout (12.4) grows by `SYS/Locale` (the assign `LOCALE:`, with `Catalogs/LANG/`) and
  `FONTS:` as two folders (the prefix's `SYS/Fonts`, then `/usr/share/fonts/amiga`); an install's list
  `Installed/NAME` in the prefix (`KIND PATH` lines, KIND `f` a file, `d` a folder, `l` a library in `SYS:Libs`, `k` a file that was there already and was kept, `m` a
  line of the Amiga menu file; `#` comments); zdesk's `~/.config/zdesk/amiga` in the `menu` file's format (`LABEL =
  COMMAND`), shown as the Zenix menu's "Amiga" sub-menu.
- **Settings of Amiga programs (2026-12-30; docs/d57-zine-guest.md 27):** `zine set [-l] PROGRAM [assign NAME: FOLDER...|none | stack BYTES|none | screen
  window|full|none | start window|shell|machine]` and what it prints (`assign ...`, `stack N`, `screen WAY`, `start WAY` lines); `zine assign NAME: FOLDER...`
  with several folders; the prefix's file `programs`: `[PATH]` sections with `assign NAME: FOLDER...` and `stack N` lines, `#` comments, an unknown line
  passed over with a word. A line of the Amiga menu file belongs to its program's path. The variable `ZINE_PARENT` is between ZINE's own parts, not frozen.
- **Sets of disks (2026-12-31; docs/d138-adf.md 8):** `zine install [-g] DISK.adf... [NAME]`, `zine [-g | -c | -l] DISK.adf...`, `zine -g SET`, `zine -t SET [PROGRAM [ARGS...]]`; in the prefix
  `Work/NAME/disks` (`disk NUMBER KINDS VOLUME` lines in order, KINDS `files`, `adf` or `files,adf`, VOLUME in UTF-8 to the line's end, `-` none; `start
  files|disk`; `#` comments; a line whose first word is not known is skipped), the disks' folders `1`, `2`, ... and `NUMBER.adf`. `start disk`: from disk 1's boot block. Amiga+F1 to F10 (Shift: 11 to 20) put a disk into
  DF0: then. At most 20 disks (it was 12). Ctrl+Esc or both mouse buttons for 3 seconds stop a program that has the machine (d29 16.38). ZINE's volume (`zvol.h`) and `diskstart -b` are between ZINE's own parts, not frozen.
- **Installer scripts and assigns (2026-12-30; docs/d57-zine-guest.md 26):** `zine install [-c] [-t] [-s SCRIPT] ARCHIVE [NAME]`, `zine assign
  [NAME: FOLDER | NAME: none]`; the package `installerlg` with `/lib/zine/installer/Installer` (the second folder of `C:`); a line `s LABEL` in
  `Installed/NAME`: an entry `;BEGIN LABEL` .. `;END` of the prefix's `SYS/S/User-Startup`; a folder in the prefix's `assigns` file may stand in
  double quotes. The notes `Installed/.log-NAME` and the variables `ZINE_INSTALL` and `ZINE_DISPLAY` are between ZINE's own parts, not
  frozen.
- **D57 step (f) (branch d57-stepi, 2026-12-08; docs/d57-zine-guest.md 20.3):** `struct dpyscr`'s flag `DPYSF_POINTER`
  64: sprite 0 shows the desktop's pointer on that screen (its colours are the screen's 17-19 where the screen sets
  them, else the fixed part's); an older displayd refuses the bit with -EINVAL, as it refuses every unknown flag (a
  client opens again without it). The other flags and checks of D55 unchanged.
- **D57 22.17 (2026-12-27):** `struct dpyscr`'s flag `DPYSF_HAMTOP` 128: an 8-plane HAM screen whose control planes are
  the client's planes 6 and 7 (the chips' 1 and 2); -EINVAL for any other mode, and from an older displayd.
- **D57 21.3 (a pointer's picture of the client's own, branch d57-stepj, 2026-12-08; docs/d57-zine-guest.md 21.3):**
  `struct dpyptr` (76 bytes, first size `DPYPTR_FIRST` 76: `size`, `hotx`, `hoty` (signed bytes, 0..15: the hot spot in
  the picture), `colour[3]` (sprite colours 17-19, 0x0RGB), `pad`, `image[32]` (16 rows of two words, sprite 0's
  layout, as `struct dpymouse`'s `image`)); `DPY_SCR_SET`'s what `SS_POINTER` 6 (a[1] the struct in the client's
  memory, or 0 for the desktop's pointer again -> 0: shown while that screen is in front, with the struct's colours;
  -EINVAL for a screen without `DPYSF_POINTER` or a hot spot out of range, -EFAULT); `DPY_WIN_SET`'s what
  `WS_POINTER` 7 (a[2] the struct or 0 -> 0: a `WK_GUEST` window's pointer while it has the focus and no screen of its
  own is in front, in the desktop's pointer colours, the struct's colours ignored; -EINVAL for another kind of window
  or a hot spot out of range, -EFAULT; -ENOMEM). The struct is read once when given. An older displayd answers both
  with -EINVAL (unknown `what`): a client keeps the desktop's pointer.
- **D57 step (e) (branch d57-stepe, 2026-12-07; docs/d57-zine-guest.md 16.8):** the guest prefix's built-in `LIBS:`
  is two folders, the prefix's `SYS/Libs` then `/lib/zine/openmui/Libs` (the OpenMUI package's place: its
  `muimaster.library` and `OpenMUI/` class files), the first folder holding a name winning, so a user's own
  `muimaster.library` in the prefix is used before OpenMUI's; OpenMUI's class files are `Libs/OpenMUI/NAME.mui` there
  (OpenMUI's own layout, which it opens as `LIBS:OpenMUI/NAME.mui`). An `assigns` line for `LIBS:` replaces both
  folders, as 12.4's rule says for every assign.
- **D57 step (e) part 2 (branch d57-stepf, 2026-12-08; docs/d57-zine-guest.md 17.8):** the optional package `openmui`
  (zpkg's name; not in the base group, never on an image's database unless installed): `/lib/zine/openmui/Libs/
  muimaster.library`, `/lib/zine/openmui/Libs/OpenMUI/*.mui` and its licence `/usr/share/licenses/openmui` (and
  `openmui-legal`), depending on `zine`. The guest prefix's built-in assign `CLIPS:` (T:'s folder `Clipboards`, as
  AmigaOS's `RAM:Clipboards`): clipboard.device's unit N is the file `CLIPS:N` (0-255, the clip's IFF bytes as written).
- **D141 (2027-01-02; docs/d141-ahi.md 3):** the guest prefix's built-in `DEVS:` is two folders, the prefix's `SYS/Devs` then `/lib/zine/ahi`:
  there the package `zine`'s `AHI/zenix.audio` and `AudioModes/ZENIX` (the AHI mode ids 0x005A0001 and 0x005A0002, which a program's
  settings keep), and the optional package `ahi`'s `ahi.device` with its licence `/usr/share/licenses/ahi`.
  The sound protocol grows by `SND_RING` 11 (a PCM stream, the client's port named `snd.PID`, frames a power of two 1,024-32,768 or 0; -EINVAL from an older
  sndd) with `struct sndring` (32 bytes: `head` the client's; `from`, `count`, `start`, `state` sndd's; three words 0) and the two channels'
  bytes after it, as docs/d40-sound.md 5.1 says. `SYS_post` `POST_READ` copies up to 4,096 bytes (-EINVAL past that; 16 before).
  `ZENIX_ABI` is 15.
- **D70 stages 2-3 (Zenith's display server, branch d70-stage2, 2026-12-13; docs/d70-zenith.md 4.5):** the base
  `displayd` answers none of this (an error for the requests: `-ENOSYS`, or `-ENOENT` to the window manager's client,
  as for every unknown request; the orders skipped by their length), so a client asks first (any error: no RGB). `DPY_CAPS` 25 (a[0] `struct dpycaps`, 24 bytes, first size `DPYCAPS_FIRST` 24: `size` (in, the server writes
  at most that many), `flags`, `bits` (the card picture's bits, 0 the chipset), `scale` (halves), `w`, `h` (logical),
  `fonts`, `fontsfree` (the font table), `pad`, `imgmax` (the bytes the client may have now: its own limit or what
  is left of every client's, the smaller), `imgused` (the client's `IMG_ARGB` bytes); -> 0, -EFAULT;
  `DPYCAP_RGB` 1, `DPYCAP_ALPHA` 2, `DPYCAP_AAFONT` 4). `DPY_FONT`'s a[2] (0 the old meaning): `DPYFN_LOAD` 1 (a[0]
  the name, a[1] the size: a font of the server's shared table, the Amiga font of the name first, else the TrueType;
  -> id << 16 | width << 8 | height with id 2 or more, -ENOENT, -ENOSPC (the table full, or the client holds 8
  already), -ENOMEM, -EINVAL, -EFAULT), `DPYFN_SMOOTH` 2 (the
  TrueType font smooth); a client holds a font once however often it asks, until `DPY_FONT_FREE` 28 (a[0] the id ->
  0, -EINVAL not held) or its end; an id no client holds may be given to another font; `DPY_FONT_INFO` answers for a
  held table id (`DPYFF_SMOOTH` 4 in its flags for a smooth one) and -EINVAL for an id not in use; O_TEXT given a
  table id draws in it when it is a bitmap font (since 2026-12-26; before, and for a smooth one, the 8 x 8). `DPY_TEXTW` 29 (a[0] the font, a[1] the text, a[2] its bytes, at most
  `DPY_TEXTMAX` 4096 -> the width; -EINVAL, -EFAULT). `IMG_ARGB` 2 in `struct dpyimage`'s flags (depth 32, rows of w
  premultiplied 0xAARRGGBB longs, a gun above its alpha taken as the alpha, 1-2048 x 1-2048, not with `IMG_MASK`;
  -ENOMEM past `imgmax`; -EINVAL on a server without `DPYCAP_ALPHA`). The orders (colours as two words, high then
  low, of a straight 0xAARRGGBB): `O_RFILL` 7 (x, y, w, h, argb: 7 words), `O_RTEXT` 8 (x, y, font, fg, bg, attr,
  nbytes, the bytes padded to a word: 10 words and the text; fg's alpha 255, other values reserved; bg's alpha 255 the
  text's box filled, 0 none, between blended; a smooth font's ink may reach past the box by its overhang, at most 64; `TA_UNDER`, `TA_INV`, `TA_BOLD` for bitmap fonts only), `O_RIMAGE` 9
  (id, sx, sy, w, h, dx, dy, alpha: 9 words; an ARGB or a planar image at a global opacity); skipped (nothing drawn)
  by a server without `DPYCAP_RGB`. The numbers reserved then for stages 4-5 are frozen in the next item.
- **D70 stages 4-5 (frames, shadows, themes and the widget kit; branch d70-stage4, 2026-12-14; docs/d70-zenith.md
  4.5-4.6, 21):** all answered only by a server whose `DPY_CAPS` says `DPYCAP_SHARED` 8 (displayd-zenith on a deep
  screen); elsewhere the requests answer an error and `O_NINE` is skipped by its length. `DPY_IMAGE_NAME` 26 (window
  manager only: a[0] one of its images or 0, a[1] a name of 1-31 bytes 0x21-0x7E and a 0 (`DPYIMG_NAME` 32) -> 0; a
  name given again names the new image; a[0] 0 removes the name; -EPERM, -ENOENT, -EINVAL, -ENOSPC, -EFAULT); any
  client draws a named image by its id with `O_IMAGE`, `O_RIMAGE` and `O_NINE`; a named image freed (by the manager,
  or at its end) loses its name; an id once named is never given to another image while the server runs, and drawn
  after its image went it draws nothing and is no error. `DPY_IMAGE_FIND` 27 (a[0] a name -> the id, -ENOENT, -EINVAL,
  -EFAULT). `O_NINE` 10 (id, left, top, right, bottom, dx, dy, dw, dh, alpha | `NINE_HOLLOW` 0x100: 11 words; an
  `IMG_ARGB` image, a planar one draws nothing; insets 0 .. the image's size with left + right <= w and top + bottom
  <= h, else -EINVAL; dw, dh 0-4096; corners as they are, edges and middle stretched by the nearest pixel, insets
  shrunk in proportion on a smaller rectangle; blended at the opacity; `NINE_HOLLOW`: no middle). `DPY_WM_STYLE2` 30
  (window manager only: a[0] `struct dpystyle2` (76 bytes, first size `DPYSTYLE2_FIRST` 76: `size`, `flags`
  (`DS2_CENTRE` 1), `left`, `right`, `top`, `bottom` (0-64), `title` (<= top), `rtop` (<= top), `rbot` (<= bottom,
  both 0-32), `gamma` (tenths 10-30, 0 the server's), `font` (`DPYF_UI` or a table id; another: `DPYF_UI`), `gady`,
  `ty`, `title_rgb[2]`, `frame_rgb[2]`, `frame[2]`, `fins[4]`, `shadow[2]`, `sins[4]`, `sext[4]` (0-64), `gad[9]`
  (close, minimise, zoom x normal, hover, pressed), `gadx[3]` (dpystyle's rule), `drag`, `tpad`, `pad`; the meaning of
  each field as proto.h says it; a picture not the manager's nor named: -EINVAL) or 0 (DPY_WM_STYLE's frames and drag
  again) -> 0, -EPERM, -EINVAL, -EFAULT, -ENODEV (not deep; 0 always taken), -EBUSY (a drag); every
  client gets `EV_SCREEN` with code `DPYS_THEME` 2 and then `EV_EXPOSE` for each of its windows (kept copies
  dropped); the frame is opaque but for its corner squares, the shadow and the corners are blended where the screen is
  shown, never into a kept copy or a program's drawing; the manager's end, or a screen no longer deep: DPY_WM_STYLE's
  frames). `DPY_POINTER2` 31
  (window manager only: a[0] an `IMG_ARGB` image of at most 32 x 32 (its own or named) or 0, a[1] the hot spot x << 8
  | y inside it -> 0 (the picture copied), -EPERM, -ENOENT, -EINVAL, -ENODEV; a program's own pointer still wins).
  `EV_ENTER` 13 (to the window's client: arg 1 the pointer entered the window's inside, 0 it left; x, y the place,
  window-relative; not during a drag or a manager's pointer grab).
- **D70 4.2 (the service drop-ins, branch d70-stage2, 2026-12-13; read by init, not boot: the kernel image has no
  room):** the folder `/etc/svctab.d/`, applied by `/bin/init` before anything else it does (after boot registered
  `/etc/svctab`) and by zup after a live transaction that changed `/etc/svctab` or a drop-in; its files' lines in svctab's format (and any later growth of
  that format); the files read in unsigned byte order of their names, only names of 1-15 bytes of `A-Z a-z 0-9 - _`
  (others not read and said), at most 8 (`SVCD_MAX`; the rest said), plain files (not links) of at most 2 KB (a
  longer one not read); the folder and each file root's and not writable by group or others (else not read); a line
  only changes the program and nice of a port already registered (svctab's), never `disk`, `fs`, `fs.*` or `net`;
  its program an absolute path to an existing file with an execute bit; NICE -20..19; the last line for a port wins;
  every line applied and every line, file or name skipped said on console 1 and in the kernel's log (the existence
  of these lines frozen, not their wording). It may only grow by accepting what it refuses today (a new port, a
  built-in `@` program, a word such as `-` to remove a service). An older init ignores the folder, so every drop-in
  must be safe to ignore. A package owns only `/etc/svctab.d/<its name>`, as a config file. `/etc/svctab` itself is
  now also read through libz's `svc_tables` by zup (a nice outside -20..19 skipped there; boot's own reader unchanged).
- **D70 stage 6 (the session's login drop-ins, branch d70-stage6, 2026-12-14; the main session's decision):** the
  folder `/etc/dlogin.d/`, read by `/sbin/dlogin` after `/etc/dlogin` (or after its built-in Desktop and Text console
  when that file names no session): each file's lines are `/etc/dlogin`'s `session LABEL = PROGRAM` (the same rules:
  PROGRAM an absolute path with its arguments or `text`, LABEL at most 21 bytes), its other lines (`#` comments, blank
  lines aside) skipped and said; the files walked by `/etc/svctab.d/`'s rules (libz's one walker): unsigned byte order
  of their names, only names of 1-15 bytes of `A-Z a-z 0-9 - _`, at most 8, plain files (not links) of at most 2 KB,
  the folder and each file root's and not writable by group or others (else not read); a session is added at the end
  of the list, at most 4 in all (`NSESS`; the rest said), never a LABEL already listed, and only when PROGRAM's first
  word (not `text`) is a plain file with an execute bit (a package removed leaves no dead choice); every file, line
  or name skipped said in dlogin's log (the existence of these lines frozen, not their wording). It may only grow by
  accepting what it refuses today. An older dlogin ignores the folder, so every drop-in must be safe to ignore. A
  package owns only `/etc/dlogin.d/<its name>`, as a config file (mkzup checks). Typing the program's name at a text
  login stays the other way in.
- **D70 stage 6 (the session `zenith`, branch d70-stage6, 2026-12-14):** the desktop keys format (`/etc/zdesk/keys`,
  above) grows by the action name `launcher` (Zenith's launcher; zdesk refuses such a line as before: "not used");
  Zenith reads that format from `~/.config/zenith/keys`, else `~/.config/zdesk/keys`, else `/etc/zdesk/keys`. **Not
  frozen yet, frozen when the package zenith first ships** (with the theme folder, 21.3): the launcher's
  `/usr/share/zenith/apps/NAME.app` (`name`, `exec`, `icon` lines), the theme file's `size NAME W H [W2 H2]` lines,
  the settings' `drag auto|outline|whole`, a theme's `pack.1x` (its pictures decoded ahead, display/img/zpk.h, D70
  stage 9); `~/.cache/zenith/NAME.1x|2x` is a cache, never frozen (any other version
  makes it again).
- **D70 stage 8 (a theme's 8-bit palette, branch d70-stage8, 2026-12-14; docs/d70-zenith.md 24):** `DPY_WM_PAL8` 49,
  answered only by a server whose `DPY_CAPS` says `DPYCAP_SHARED` (elsewhere an error, as every unknown request):
  window manager only, a[0] a table of a[1] longs in the manager's memory, a[1] 0-`DPY_PAL8MAX` 112 (0: the server's
  own 8-bit palette again), a[2] the limit 0-255 -> 0, -EPERM (not the manager), -EINVAL (a count past 112, a limit
  past 255, a long with bits other than 0x00FFFFFF and `PAL8_START` 0x01000000), -EFAULT. Each long a colour
  0x00RRGGBB, `PAL8_START` where a ramp (colours in order) begins, the first always; the table is copied, kept on every
  depth, and used whenever the deep screen is shown on an 8-bit card: the 16 pens exactly, then a colour within the
  limit of a ramp dithered between two neighbouring colours of that ramp, any other in a cube of the server's own;
  the manager's end gives the server's own palette back. The card's palette layout and the dither's exact rule are
  the server's (docs/d70-zenith.md 24.3), not frozen: only that the pens and the table's colours are shown exactly.
- **D70 stage 9 (drag and drop, branch d70-stage9, 2026-12-14; docs/d70-zenith.md 25.2):** answered only by a server
  whose `DPY_CAPS` says `DPYCAP_SHARED` (elsewhere an error, as every unknown request). `DPY_DND` 48, a[0] what:
  `DND_START` 1 (a[1] `struct dpydnd` (44 bytes, first size `DPYDND_FIRST` 44: `size`, `flags` (`DNDF_MANY` 1: the
  picture as a small stack), `image` (an `IMG_ARGB` image of the client's or a named one, at most 32 x 32, or 0),
  `dx`, `dy` (its top left from the pointer's hot spot, -32..32), `count`, `pad`, `type[24]` (1-23 bytes of
  0x21-0x7E and a 0), `data`, `len` (0-`DPY_DNDMAX` 16384)) -> the drag's handle 1-65535, -EBUSY (the client holds no
  left button's press in one of its windows, or a drag is under way), -EINVAL, -E2BIG, -ENOENT, -ENOMEM, -EFAULT; the
  data and type copied; no `EV_BUTTON` or `EV_MOTION` goes to any window until the drag ends; it ends at the left
  button's release (over a shown window with `WF_DROP`: dropped there, else cancelled), at Esc or the right button,
  `DND_CANCEL`, or the source's end), `DND_GET` 2 (a[1] a handle, a[2] a `struct dpydnd`: `type`, `flags`, `count`
  and `len` written, at most the struct's own `len` bytes of the data into its `data` -> the data's bytes; -ENOENT
  (not the last drag, or its source left), -EPERM (only the source's client and the client of the window it was
  dropped on), -EFAULT), `DND_CANCEL` 3 (a[1] the handle: the source ends it -> 0, -ENOENT); every one -ENODEV when the screen is not deep. The window flag `WF_DROP`
  4 (the window takes drops). `EV_DROP` 12 (code, arg the handle, qual, x, y window-relative): `DROP_OVER` 1 to a
  `WF_DROP` window's client while the drag is over its inside (at most one a pass of the server), `DROP_LEAVE` 2 when
  it leaves that window or the drag ends elsewhere, `DROP_DROP` 3 when it is let go there; `DROP_END` 4 to the
  source's client on the window the drag began in when the drag ends, `w` the id of the window it was dropped on (0:
  cancelled), `h` 1 when dropped, else 0. The type `DND_PATHS` "paths": absolute paths, each ended by a newline. How a target uses the
  qualifiers is its own (Zenith's file manager: Shift moves, Alt links, else copies). The picture's look while
  dragging is the server's, not frozen.
- **D70 stage 10 (the picture decoders, branch d70-stage10, 2026-12-14; display/img/img.h, docs/d70-zenith.md 26.1):**
  the programs `/lib/img/NAME` (`jpeg`, `png`, `bmp`, `ilbm`, `gif`: the name is what `img_kind` says of the file's
  first bytes), started as `NAME [-s W H | -z W H] [-m N] [-c X Y W H] [--] FILE` (W, H 1-4096: -s the picture at
  its size in square pixels made smaller to fit W x H, never larger; -z made exactly W x H; -m with -s or alone: also
  at most N pixels (16 or more; the memory a reader has room for), the shape kept; -q with -s (grown 2026-12-14, the
  same branch): a JPEG may come at its scaled decode's own size, at most half as large again as the fit, the reader
  stretching it; -c of that only the part X, Y, W x
  H; none: its own size, at most 4096 x 4096), nothing on standard input, the stream on standard output, exit status 0
  (the picture given), 1 (a reason given), 2 (usage). The stream ZIM1, big-endian: "ZIM1", u32 the header's bytes
  (`ZIM_HDR` 92 or more: a reader skips what it does not know), u16 w, h (the rows that follow), u16 fw, fh (the
  file's size), aw, ah (its size in square pixels), x0, y0 (where the rows lie in a picture of) dw, dh, u16 flags
  (`IMGF_ALPHA` 1, `IMGF_CUT` 2, `IMGF_LACE` 4, `IMGF_GREY` 8), u16 the decoder's own shrink (0-3: 1/1 .. 1/8), char
  fmt[8] and mode[48] (0-padded text); then h rows of w pixels of 4 bytes, A R G B premultiplied (a gun never above
  its alpha); then "ZIMD" and a u32 0, or "ZIME", u32 n, n bytes of a reason (the rows given stay; the rest clear).
  Instead of a header: "ZIME", u32 n, n bytes of the reason nothing came. New options and flags only at the end; a
  decoder refuses an option it does not know (status 2), so a newer program asking an older decoder for more sees
  the refusal. The decoders' sizes, their choice of shrink and the reducer's rounding are not frozen (only that the
  rows are the picture made to the size asked). The package desktop ships the decoders: show reads JPEG, PNG
  and BMP through them, and Zenith's programs (the package zenith needs desktop) everything.
- **D70 stage 11 (the terminal, branch d70-stage11, 2026-12-14; docs/d70-zenith.md 27.1):** `DPY_CLIP` 50, answered
  only by a server whose `DPY_CAPS` says `DPYCAP_SHARED` (elsewhere an error, as every unknown request): one clipboard
  for every client of the server, a[0] what, a[1] a `struct dpyclip` (32 bytes, first size `DPYCLIP_FIRST` 32: `size`,
  `pad`, `type[16]` (1-15 bytes of 0x21-0x7E and a 0), `data`, `len`, `serial`). `CLIP_SET` 1: the type and `len`
  bytes (0-`DPY_CLIPMAX` 65536) of `data` copied, the clipboard from now on -> its serial (1 and up, new at each set),
  -E2BIG, -EINVAL, -ENOMEM (the old one kept), -EFAULT. `CLIP_GET` 2: `type`, `len` (the whole length) and `serial`
  written, at most the struct's own `len` bytes into `data` -> the bytes written, -ENOENT (never set), -EINVAL (a `size`
  below 32), -EFAULT; both -ENODEV when the screen is not deep (as `DPY_DND`). The type
  `CLIP_TEXT` "text": UTF-8 text, lines ended by a newline. The clipboard lives as long as the server. A terminal
  window's control string **OSC 7730** (`ESC ] 7730 ; SET ; MASK` then BEL or `ESC \`, SET and MASK decimal): the
  console rules (`CONR_*`, the CON_RULES bits) of the text that follows in that window: the bits in MASK become SET's;
  sent by a program whose `CON_RULES` was refused because its terminal is a pseudo-terminal (telnet's BBS modes), read
  by Zenith's terminal (`zenith-term`), swallowed as any other OSC by the console and the classic `term`. It grows only
  by new bits (a terminal ignores bits it does not know). **Not frozen yet, frozen when the package zenith first
  ships:** the theme file's `term-palette` (16 colours), `term-cursor`, `term-select` and `term-font NAME SIZE` lines,
  `zenith-term`'s settings (`~/.config/zenith-term/settings`, `/etc/zenith-term`) and keys file.
- **D70 stage 12 (the keyboard and Zenith's settings, branch d70-stage12, 2026-12-14; docs/d70-zenith.md 28.2):**
  `SYS_console` op 17 `CON_KEYMAP` (kernel/keymapproto.h; no descriptor: the keyboard's, every console's and the
  desktop's): a2 a `struct ukeymap` (284 bytes, first size `UKEYMAP_FIRST` 284: `size` (in), `flags`, `name[8]`
  (0-terminated), `delay` and `rate` (hundredths of a second: before a held key repeats, 5-250; between repeats,
  1-50), `map[4][64]` (raw keys 0x00-0x3F in the layers plain, Shift, Alt, Shift+Alt; each a Latin-1 byte, 0 the key
  types nothing), `caps[8]` (bit `code & 7` of byte `code >> 3`: Caps Lock acts as Shift on the key)), a3 the request:
  `KMAP_GET` 0 (any process: all of it written, `flags` `KMF_MAP` 1 \| `KMF_REPEAT` 2 -> 0), `KMAP_SET` 1 (root: what
  `flags` names taken, the map copied whole -> 0); -EINVAL (a size below 284, `flags` empty or with other bits, a
  delay or rate out of range, a name without its 0 in its 8 bytes), -EPERM, -EFAULT. Keys 0x40 and up, the modifiers,
  the console keys and the repeat's rules (which keys repeat) stay the kernel's; the boot keymap is the built-in
  Swedish one until a keymap is set. The file `/etc/keymap` (root's; `setting value` lines, `#` comments): `keymap
  NAME`, `repeat-delay MS` (50-2500), `repeat-rate N` (repeats a second, 2-100), applied at every start by `/bin/keymap
  -b` (init runs it after `mount -a` when a line sets something) and written by `keymap -s` and Zenith's settings. A
  keymap file `/usr/share/keymaps/NAME.keymap` (NAME 1-7 of `a-z 0-9 - _`): `name NAME`, `title TEXT`, then `plain`,
  `shift`, `alt`, `shift-alt` (each 64 two-digit hexadecimal bytes, on one line or continued on lines named with a
  `+`: `plain+`) and `caps` (8 bytes); `#` comments. These grow only by new settings and words. The session `zenith`
  reads its settings (`~/.config/zenith/settings`, `/etc/zenith`) again on `SIGHUP` and applies them (theme, scale,
  drag and the lines below), as zdesk its theme. **Not frozen yet, frozen when the package zenith first ships** (with
  the settings' other lines, D70 stage 6): the settings' `accent #RRGGBB|theme`, `wallpaper theme|colour
  #RRGGBB|picture PATH [fill|fit|centre|tile]`, `font-ui NAME SIZE` and `font-mono NAME SIZE` (the theme's fonts
  replaced), `shadows yes|no`, `start COMMAND...` (programs the session starts, at most 8), and `zenith-settings`'
  keys file (`~/.config/zenith-settings/keys`).
- **D70 29 (no flicker in Zenith's programs, branch d70-stage13, 2026-12-14; docs/d70-zenith.md 29):** answered only
  by displayd-zenith (the base build is byte for byte as before): `DPY_STAT`'s a[1] bit 3 (a[0] 17 counters, the two
  new ones after D61's 15: pixels pushed onto the card, the rectangles they came in; reset by bit 0 as the others);
  `DPY_REMOTE`'s op `RM_GADGETS` 10 (root, as the other ops: a[1] a window's id, a[2] a buffer, a[3] its size -> the
  bytes of `WS_UI`-format lines for the frame's gadgets, `KIND X Y W H - ID NAME` with X and Y from the frame's top
  left: `close` 1 `close`, `button` 2 `minimize`, `zoom` 3 `maximize`, `drag` 4 `title`, `size` 5 `size` (the kinds an
  AmigaOS window's system gadgets have in Wasabi); 0 none, -ENOENT, -EFAULT; an older or the base server -EINVAL).
  The keys files (display/keys.h, every desktop program's `~/.config/NAME/keys`) grow by the names `<S-F1>`..`<S-F10>`,
  `<M-Up>` `<M-Down>` `<M-Left>` `<M-Right>` (Alt), `<C-S-Up>` `<C-S-Down>` `<C-S-Left>` `<C-S-Right>`, `<S-Tab>`,
  `<C-Tab>` and `<C-h>` (stage 13: Ctrl-H is its own key, not Backspace's code 8).
  libdisplay's `dpy_batch` and `dpy_clip_base` are the program's side only (no protocol change).
- **D24 parity (wasabid on the desktop, branch wasabid-parity, 2026-12-14; docs/d24-remote.md "Parity with the
  AmigaOS Wasabi"):** the display protocol's `DPY_REMOTE` 51, answered by every server build to a root caller without a
  hello (-EPERM to others; an older server -ENOTCONN), a[0] the op: `RM_INFO` 1 (a[1] a `struct dpyrinfo`, 32 bytes,
  first size `DPYRINFO_FIRST` 32: `size`, `flags` (`RMI_SHOWN` 1 the server's console on the display, `RMI_SCREEN` 2 a
  program's own screen in front, `RMI_DEEP` 4 a deep screen), `con`, `w`, `h` (logical), `depth` (32, 8 or 1-4),
  `scale` (halves), `x`, `y` (the pointer), `buttons` (`GQ_*BUTTON`), `focus` (a window's id), `nwin`, `pad`, `changes`
  (only its inequality means anything), `wm` (the manager's pid)); `RM_PIXELS` 2 (a[1] a `struct dpyrpix`, first size
  `DPYRPIX_FIRST` 20: `size`, `pad`, `x`, `y`, `w`, `h`, `data`, `len`: the rectangle of the desktop's picture as
  0x00RRGGBB longs row by row, at most `DPYR_PIXMAX` 65536 bytes -> the pixels; -EINVAL, -E2BIG, -ENODEV, -EFAULT);
  `RM_WINS` 3 (a[1] entries of exactly `DPYRWIN_SIZE` 84 bytes, a[2] their room -> the count, front first: `id`,
  `kind`, `state` (`WST_*`, `WST_FOCUS`), `flags` (`WF_*`), the frame `fx`, `fy`, `fw`, `fh`, the inside `ix`, `iy`, `iw`,
  `ih`, `pid`, `name[16]`, `title[40]`; a later field takes a new op); `RM_MENUGET` 4 and `RM_MENUPICK` 5 (as the
  manager's `DPY_WM_MENUGET`, `DPY_WM_MENUPICK`, by a window's id); `RM_POINTER` 6 (a[1] x, a[2] y signed logical, a[3]
  the buttons `GQ_*BUTTON`, the qualifiers `GQ_LSHIFT`-`GQ_RAMIGA` and `RMP_MOVE` 0x10000: the pointer put there, the
  buttons held from the next vertical blank until the next call, the qualifiers added to pointer events until the
  next call or 1 s; -ENODEV when the desktop is not shown); `RM_FRONT` 7 (a window to the front with the keyboard, as
  a click: with a manager `EV_WM_CLICK` to it); `RM_UIASK` 8 (`EV_UI` to a `WF_UI` window's program; -EOPNOTSUPP for
  another) and `RM_UIGET` 9 (its answer's bytes, then dropped; -EAGAIN none yet). The window flag `WF_UI` 8 (the program
  answers `EV_UI`); the event `EV_UI` 14 (win: the window to describe); `DPY_WIN_SET`'s what `WS_UI` 8 (a[2] the text,
  a[3] its bytes, at most `DPY_UIMAX` 8192; taken only after an `EV_UI` for that window, else -EINVAL): a line a widget, `KIND\tX\tY\tW\tH\tFLAGS\tID\tLABEL\tVALUE\n` (X, Y
  inside-relative; FLAGS letters `d` disabled, `s` selected or checked, `f` the keyboard's, or `-`; ID the program's own
  number; LABEL and VALUE UTF-8 without tabs or newlines; KIND one of `button`, `toggle`, `radio`, `string`, `list`,
  `row`, `prop`, `tab`, `label`, `progress`, `custom`; a list's rows follow it as `row`, VALUE the index, a box `0 0 0
  0` out of view). New kinds, flags letters and fields only at a line's end (a reader takes the first nine fields and
  shows a kind it does not know as it is). wasabid's additions to the Wasabi protocol (the Wasabi project's PROTOCOL.md
  "Zenix", caps `zenix`): `GRAB`'s flags word bits `WG_REGION` 2 (four i16 x, y, w, h after the word: only that part of
  the picture is sent, its header naming its size) and `WG_QOI` 4 (the client reads QOI: the picture may come as one QOI
  image, "qoif" first, over its DATA frames; offered as caps `grabqoi`); caps `mouse`, `ui`, `pointer`, `grabqoi`, which
  name commands as the Wasabi project defines them. dlogin's record `/var/lib/dlogin.last` (root's, mode 600; written
  by dlogin at each login, read at its start): lines `NAME LABEL` (a user and a session's label), the newest first, at
  most 32; a greeter preselects the first line's session, and a user's own once the name is typed; a line it cannot
  use is skipped.
  wasabid's optional encryption: the folder `/etc/wasabid/` with `amiga.crt` and `ca.crt` (PEM, Ed25519 certificates)
  and `amiga.key` (PEM, PKCS#8 Ed25519, root's, mode 600), as the owner's `wasabi keys amiga NAME` installs them;
  TLS 1.3 (TLS_CHACHA20_POLY1305_SHA256, X25519, Ed25519, a client certificate signed by `ca.crt` required) to a
  client whose first byte is 0x16; caps `tls` while it is on; `/etc/wasabid.conf`'s word `plain yes|no` (plain
  clients too while it is on; 127/8 always). Grows only by new words and files.
- D57 22.6 (2026-12-27): the window flag `WF_NOFOCUS` 16 in `DPY_WIN_NEW` (no keys for the new window while a window of
  the same client has them) and `EV_WM_NEW`'s `arg` bit 0x200, which tells the manager so. An older manager ignores it.
- D57 22.19 (2026-12-27): the window flag `WF_BACK` 64 in `DPY_WIN_NEW` (the new window comes up behind the others, not
  active) and `EV_WM_NEW`'s `arg` bit 0x400 for it; an older server shows it in front.
- D57 23.28 (2026-12-28): the window flag `WF_PART` 128 in `DPY_WIN_NEW` (a part of another window of its program: not on the
  desktop's list of windows) with `EV_WM_NEW`'s `arg` bit 0x800; `DPY_WIN_SET`'s what `WS_OVER` 9 (a[2] the id of a window of
  the same client that this `WK_GUEST` window lies on: raised, lowered, hidden and shown with it; 0 no more; -EINVAL). An older
  server lists the window and answers -EINVAL.
- D57 22.8 (2026-12-27): the window flag `WF_FRAME` 32 (a `WK_GUEST` window with the server's frame; an older server shows
  it without one); `WS_POINTER` for a `WK_OVERLAY` too. The file `~/.config/zine/screens`: lines `default window|full`,
  `key KEY|none` (display/lib/keys.c's names, a qualifier wanted) and `PROGRAM window|full` (the last word is the value: a
  name may hold spaces), `#` comments, at most 4 KB. Grows only by new words.
- **D70 stage 3 (smooth fonts, branch d70-stage2, 2026-12-13; display/ttf/zaf.h):** the file format ZAF1,
  `/var/cache/fonts/NAME/SIZE.aa` (written by `ttf2font -a`, read by displayd-zenith): big-endian; a 32-byte header
  ("ZAF1", its size 32, flags 0, lines 1-64, the baseline's line, the nominal width, glyphs 1-1,024, the file's size,
  the .ttf's size and time, the renderer's version `ZAF_VER` (1; 2 since D107, below), the size asked); 16-byte records rising by code
  point (code point, the coverage's offset, w, h, x0 signed, top, advance, 3 zero bytes); the coverage h rows of
  (w + 1) / 2 bytes, two pixels a byte, the left in the high half, 0-15. A file whose stamp (the .ttf's size and time,
  the version, the size) differs is made again, so the version may change the drawing, never the layout; flags are
  0 (a writer that sets one also raises `ZAF_VER`, so an older reader makes the file again with its own ttf2font).
  `ttf2font -a` (the option; `SIZE.aa` beside D51's `SIZE`, no contents file). Grown by D107 (2026-12-18): the flag `ZAFF_FRAC` 1
  (byte 13 of each record: the exact advance minus the whole one in 1/64 pixel, signed, -32 .. 32; the whole advance
  stays byte 12, rounded as before) with `ZAF_VER` 2; a file of version 1 (flags 0, byte 13 0) still loads, its stamp
  only makes the server draw the size again once (and when the ttf2font there is older, its version-1 file is
  taken as it is). An older server with a newer ttf2font refuses the version-2 files: ttf2font (package desktop) and
  displayd-zenith (package zenith) are updated together.
- **D71 (Zenith's small tools, branch d70-tools, 2026-12-14; docs/d71-zenith-tools.md 8):** the clipboard type
  `png` (`DPY_CLIP`): the clipboard's bytes are one whole PNG file (at most `DPY_CLIPMAX`), set by `zenith-shot`; a
  reader that does not know a type ignores it. **Not frozen** (internal to the package zenith, which ships both ends):
  `/lib/zenith/grab`'s command line (`info`, `X Y W H`, `-check`) and output (the helper was removed in D74: zenith-shot reads the server itself). **Not frozen yet, frozen when the
  package zenith first ships** (with the other Zenith programs' files, D70 stages 6-12): the launcher entries
  `calculator.app`, `monitor.app`, `screenshot.app`, `software.app`, `markdown.app`, `help.app` and their `types`, the
  keys and settings files `~/.config/zenith-calc|zenith-monitor|zenith-shot|zenith-software|zenith-mdview|zenith-help/`
  (`keys`, `settings`), and the session's default screenshot keys (`<A-Help> run zenith-shot -s`, `<S-A-Help> run
  zenith-shot -r`, ordinary lines of the desktop keys format, added only when no line runs zenith-shot).
- **D129 (a program in several blocks, branch fixkern, 2026-12-24; docs/d129-process-memory.md 3 and 7):** additions
  only. A ZEXE or ZEXL file may end, directly after its relocation table (ZEXL: after its imports), with the 16-byte
  split record: `ZSPL` (0x5A53504C), `text_size` (even, from the header's size to `image_size`: the image's first
  `text_size` bytes are code and constants), `nrel_code` (the table's first `nrel_code` entries point into that part,
  the others into the data part), 0 or, since D139, 1: the data part in chip RAM (another value refuses the program, as an impossible `text_size` or `nrel_code`
  does). The header, the image and the table's entries mean what they did; only the table's order is free (it always
  was: no loader depended on it), so a loader that does not know the record loads the file in one block. Where the
  loader puts the parts is not frozen (today: a program of 64 KB or more gets its code and its stack as blocks of
  their own); the start contract is unchanged (entry at the image's first byte, the stack at entry, `a5`), and a
  program may not assume that its stack, its data and its code are neighbours. `SYS_memalloc` with a size of 0 and
  the second argument `MEMA_NREG` (0x100) answers how many regions a process may hold (1,024; 0 from every kernel
  before, where the limit is 16); the limit may only grow. `struct udbginfo` grows by `xcode`, `xsize` at its end
  (36 bytes; 0, 0 for a program in one block): a split program's own code block. The kernel log's line
  `[kernel] pid N split: code ADDR SIZE` before a crash's register line (zdb -c reads it).
- **A console's hang-up (audit 2026-12-24 CON-01, branch fixkern):** `SYS_ttyctl`'s op `TTYC_HANGUP` 6 (root: -EPERM;
  a console's descriptor, arg 0: -EINVAL otherwise; -ENOMEM): SIGHUP then SIGCONT to the processes whose controlling
  tty the console is; they and their descriptors of it are on no terminal afterwards (reads give 0, writes -EIO,
  `/dev/tty` the same, the console's own node -EACCES to a user), the console is as new. A change of behaviour that
  is accepted once: a program left running on a console after its session's end used to keep it. The highest tty
  number (`NTTYS` - 1) is that "gone" terminal: `PEER_CTTY` may answer it.
- **The limits (audit 2026-12-24 K-04, K-05, branch fixkern; docs/d129-process-memory.md 10):** system call 106
  `limit(which, value)`: `LIM_RESERVE` 0 (the KB of memory only root's processes and the kernel may take; 0-65536),
  `LIM_UPROCS` 1 (the processes one user who is not root may have at a time; 1 to the number of process slots); the
  value `LIM_ASK` (0xFFFFFFFF) only asks; the answer is the value now; setting is root's (-EPERM), an impossible
  value or `which` -EINVAL; new `which` numbers may be added. `/etc/limits`: lines `reserve KB` and `processes N`
  (`#` comments; read by init at every start, no file: the kernel's defaults). What a refused user sees is what a
  full machine always answered: 0 from `SYS_memalloc`, -ENOMEM, -EAGAIN (a spawn), -ENFILE, -EAGAIN (a pty), the
  port call's "no free port". The defaults and the tables' kept slots (4 processes, 8 open files, 2 ports, 1
  pseudo-terminal) are not frozen.
- **D74 (the Zenith developer environment, branch d74-dev, 2026-12-15; docs/d74-zenith-dev.md 3.5 and 7):** the developer kit ships, so what D72 kept "not frozen yet" is frozen now: `/lib/libzt.1`'s export list (display/zt/libzt.exports: a line is a slot for ever, append only, a removed function keeps its slot pointing at a stub that says so), the meaning of every exported function, the layouts of the exported data and of the structs a program reaches into (`zt_w`, `zt_win`, `zt_theme`, `zt_prefs`, `zt_dmg`, `zt_col`, `dpyfont`, `dpycaps`, `dpyev`: they grow only at their end and only where the kit allocates them; `zt_theme` and `zt_prefs` keep their size), the version marks `__zl_abi_N`, the widget kinds, font roles and flags of zt.h; a break takes `/lib/libzt.2`. Also frozen: the `PROG.dbg` format (`ZDBG 1`; new line kinds may be added, readers skip kinds they do not know), the paths `/usr/include/zenith/` (the source tree's layout below it), `/usr/lib/zenith/crt0-zl.o` and `libzt.imp.ld` (lines `NAME = 0xE0000000 + slot << 16;`), tcc's `-zenith`, zdb's `-O`, the Lua module `zt`'s names (grow only), the template's Makefile targets (`all`, `run`, `debug`, `install`, `clean`).
- **D72 (the kit as a shared library, branch d72-kit, 2026-12-15; docs/d72-zenith-kit.md 2.3-2.5):** the program
  file `ZEXL` (magic 0x5A45584C: ZEXE's first seven words - its image and relocations - then `+28 nimp` and `+32
  lib[24]`, an absolute path 0-terminated within the field; after the relocations `nimp` pairs of big-endian u32
  (place, slot << 16 | addend & 0xFFFF), the place a whole even word of the image, the addend signed 16-bit, at most
  one a long word of the image) and the library file `ZLB1` (+0 0x4AFC, 0; magic 0x5A4C4231; ZEX2's layout, rules and
  header words +8..+28; `+32 exp_off`, `+36 nexp`: the export table in the shared part, `nexp` big-endian u32 link
  addresses - below `text_size` code or constants, from it the data part - slot i for ever). The start contract of a
  ZEXL program: its image's start is the entry (crt0-zl.S), the stack as for ZEXE, `a5` = the library's data part (its
  table), the program's own code never changes `a5`; a set-user-id ZEXL program is refused (-EPERM); a slot past the
  library's `nexp` refuses the spawn ("library too old"). `struct uproc` grows by `cpu` at its end (36 bytes: the
  100 Hz ticks the process was the running one at; slot 0, idle, the idle count). **Not frozen yet, frozen when the
  developer kit ships** (decisions.md 2026-12-14; until then every user of the library is in the package zenith and
  is built with it): `/lib/libzt.1`'s export list (display/zt/libzt.exports: slots append-only even now, as a build
  aid), the exported data's layouts and the structs a program reaches into (`zt_w`, `zt_win`, `zt_theme`, `zt_prefs`,
  `zt_dmg`, the display's `dpyfont`, `dpycaps`, `dpyev`); a break then takes `/lib/libzt.2`. The layouts' version
  marks `__zl_abi_N` (slots of the same list, one appended whenever an exported layout grows; crt0-zl.S refers to
  the newest) and zdb's `LIBRARY.map` (nm -n's format, beside the library) follow the same rule.
  The display protocol grows (displayd-zenith; docs/d72-zenith-kit.md 5): the window kind `WK_OVERLAY` 5 (no frame or
  shadow, in front of the bars, not the manager's: no `EV_WM_NEW` or `EV_WM_CLICK`, shown where asked with x on the
  8-pixel step, focused when it opens, one a client: -EBUSY; an older server -EINVAL); `DPY_CLIP`'s `CLIP_SET` up to
  `DPY_CLIPBIG` (1 MB; an older server -E2BIG past `DPY_CLIPMAX`, which keeps its meaning) and the type `CLIP_FILE`
  "file" (an absolute path, UTF-8, one line); `DPY_REMOTE`'s `RM_INFO`, `RM_PIXELS` and `RM_WINS` answered to the
  session's user (`DPY_SESSION`'s uid, never 0's greeter) as to root, every other op root's (-EPERM). TrueType:
  `ttf2font -s` (slanted 12 degrees, advances kept) and the server's rule that `NAME-italic` without its own .ttf is
  NAME's slanted (`/var/cache/fonts/NAME-italic/SIZE.aa`); the theme file's `font-italic NAME SIZE` (an older kit
  ignores the line).
- **D71 batch 2 (archives, network places, the PDF viewer, branch d71-tools2, 2026-12-15; docs/d71-zenith-tools.md
  12.6):** no system call, message, port or number. **Not frozen yet, frozen when the package zenith first ships**
  (as batch 1's): the launcher entries `archive.app` (`types tar tgz gz zip lha lzh lzx`), `connect.app`, `pdf.app`
  (`types pdf`); the keys and settings files `~/.config/zenith-archive|zenith-connect|zenith-pdf/`; zenith-shot's
  setting `png-level 0|1|2`; **the places file `~/.config/zenith-files/places`** (lines `nfs NAME HOST:/EXPORT
  [OPTIONS]`, `#` comments, NAME of `[A-Za-z0-9._-]`, at most 23 bytes; mounted on `~/Network/NAME`), read by
  zenith-files and written by zenith-connect; the command lines Files and the window run (`zenith-archive -l|-x|-c|-a|-d`
  with `-P`'s progress lines `P DONE TOTAL`, `D FOLDER`, `E FILES FAILED`; `zenith-connect -c NAME`); the cache
  `~/.cache/zenith-archive/`.
- **D73 (docs/d73-zenith-clock.md, 2026-12-15): the clock's settings and the calendar store.** The settings file's
  lines (`~/.config/zenith/settings`, else `/etc/zenith`, key by key): `clock-date off|short|long`, `clock-order
  dm|md`, `clock-hours 24|12`, `clock-seconds yes|no`, `clock-week yes|no`, `week-start monday|sunday|saturday`,
  `time-zone NAME|POSIX-TZ` (a name of display/zenith/zclock.c's list, IANA or Windows, any case; a POSIX TZ rule;
  a value that is not one of these is ignored and the line before it kept); D121: `daylight-saving auto|on|off`
  (read with its own file's zone; `/etc/clock` last). Programs: `hwclock` with `-r`, `-s`, `-w`, `-v` (and Linux's
  `--show`, `--hctosys`, `--systohc`), its first line's form; `sntp --auto`. The calendar store
  `~/.local/share/calendar/`: `.ics` files (RFC 5545) in it and in one level of folders (a folder a calendar, vdir's
  `displayname` and `color` files beside); readers take what they understand and skip the rest. The desktop keys
  file's action `calendar` (zenith; zdesk says it is not used); the calendar's keys `~/.config/zenith-clock/keys`
  (actions `day`, `week`, `month`, `year` with a count, `today`, `close`, `keys`, `open`). The theme format's icon
  names grow by `calculator`, `monitor`, `camera`, `software`, `help`, `markdown`, `archiver`, `pdf`, `calendar` (an
  older theme lacks them: no icon); libzt's `__zl_abi_2` marks `zt_iconname`'s growth.
- **D76 (updates without waiting, branch d76-update, 2026-12-15; docs/d76-updates.md):** the kernel's version record
  grows at its end by `ZABI` and a big-endian word, the system interface level (`ZENIX_ABI`, kernel/version.h; never
  lowered, a newer system never has a lower one: tools/mkrepo.py refuses it). `kernel/abi.sum` is one line
  `zenixabi 1 LEVEL SHA256` (tools/abi.py). zpkg writes zenixboot's state file (`Zenix/state`, or `state.new` when that
  is the one zenixboot would read) in zenixboot's own frozen format, every line kept but `phase`, which becomes
  `confirmed`; and deletes `Zenix/zenix-update.zup` and its `.sig` when their version is below the running kernel's,
  or equal to it with that base installed, or when a newer system replaces one not installed yet. zpkg -Syu's last
  lines: "N package(s) installed", "N package(s) wait for the new system: restart to finish", "restart to finish the
  system update (Zenix S, V)" (or "(Zenix V)"), "everything is up to date" (Software reads them).
- **D75 (docs/d75-keyring.md, branch d75-keyring, 2026-12-15): the keyring.** Frozen now: the port `keyring` (the D11
  service `/sbin/keyringd`, `/etc/svctab`'s line `keyring 0 /sbin/keyringd`) and its protocol `user/krproto.h`
  (requests `KR_UNLOCK` 1 .. `KR_REPAIR` 9, their buffers and answers as the header says, `KRR_*`, `KRS_*`): requests
  and answers only grow. **Frozen when the first store is written on a real machine (from this merge):** the store
  file `~/.local/share/keyring/store` (docs/d75-keyring.md 3: `ZKR1`, version 1, one lane, Argon2i's memory and passes
  in the header, the wrapped key and the sealed body with their ADs, the body's four NUL-ended strings an entry, the
  limits); a new layout takes version 2 and readers keep version 1 (**D110, 2026-12-19: version 2 is taken**: the same layout with at most 256 entries in a 32,768-byte body, written by every change; version 1 with its 64 entries and 16,384 bytes is still read, made version 2 at the unlock and written so at the next change, the version 1 file kept once as `store.v1`; docs/d75-keyring.md 10; `KR_LIST`'s answer at most 256 x 160 bytes, `ZKR_LISTMAX` in user/zkr.h); `store.old.N` beside it (reset), the lock `store.lock` and the writers' `store.new.PID`. The `keyring`
  command's subcommands and output lines (`list`: SERVICE TAB USER TAB HOST). The entry for sudo's password is
  `sudo` / the user / `$HOSTNAME`. Not frozen yet (package-internal, the package `zenith`): zenith-connect's keys
  action `remember` and the tools' bar tick box (display/ztools/zx.c).
- **D77 (docs/d77-zenith-mail.md, branch d77-mail, 2026-12-16): Zenith Mail.** Frozen now: the keyring's entry for an
  e-mail account's password, `mail` / the settings' `user` / the IMAP (or POP3) server's name (with `smtp_user`: that
  user and the SMTP server's name), read by mail(1) and zenith-mail and written by zenith-mail. mail's settings file
  (D59) is unchanged; zenith-mail's form writes its existing settings only. libzt (D72 2.5): `zt_w.font` and
  `zt_relayout` (with `__zl_abi_3`), the icon name `mail`, and the libz functions newly exported for mail's core and
  connection (`zslurpfd`, `isalpha`, `isdigit`, `recv`, `send`, `zconnect`, `zconnect_begin`, `zconnect_end`). Not
  frozen yet (package-internal, the package `zenith-mail`): zenith-mail's keys actions and `~/.config/zenith-mail/settings`.
- **D79 (docs/d79-transfer.md, branch d79-ftp, 2026-12-16): file transfer.** Frozen now: ssh's options `-s` (the
  command is a subsystem) and `-Z` with its line protocol before the session (`info TEXT`, `hostkey new|other
  FINGERPRINT` answered `yes`, `password PROMPT`, `passphrase FILE`, `kbd 0|1 PROMPT`, an empty answer gives the method
  up; then `ok` and the stream, or `error TEXT` and status 255), which sftp and zenith-transfer speak; `struct ssh`'s
  new caller field `subsystem` (at the end of the caller's part; the struct is linked into each program, not shared);
  the keyring's entries `sftp` / the user / the host and `ftp` / the user / the host, read by sftp, ftp and
  zenith-transfer and written by zenith-transfer; sftp's and ftp's options and batch rules (OpenSSH's). No libzt
  export was added. Not frozen yet (package-internal, the package `zenith-transfer`): zenith-transfer's keys actions and
  `~/.config/zenith-transfer/settings`.
- **D80 (docs/d80-calendar.md, branch d80-cal, 2026-12-16): Zenith Calendar and calsync.** Frozen now: the keyring's
  entry for a CalDAV account's password, `caldav` / the account's `user` / the host of its `url`, read by calsync and
  written by it at zenith-calendar's "Remember the password"; the accounts file `~/.config/calendar/accounts`
  (docs/d80-calendar.md 4.3: `past DAYS`, blocks `account NAME` and `subscription NAME` (NAME of `[A-Za-z0-9_-]`, at most 23
  bytes) with `url`, `user`, `passcmd`, `insecure yes`, `name`; `#` comments; readers skip lines they do not know); the
  store's layout grows by a synced calendar's folder `ACCOUNT-ID` with its state `.caldav` (4.2: `caldav 1`, `kind`,
  `account`, `url`, `readonly`, `ctag`, `token`, `etag`, `modified`, `i HREF ETAG FILE MTIME SIZE` lines; readers skip
  what they do not know) and `.conflicts/`, a subscription's `feed.ics`, an account's `.acct-NAME` (`home URL`), the
  lock `.lock` (a pid): every one a dot name or in D73's layout, so D73's readers are unchanged; calsync's command line
  and `-Z`'s lines (8). Not frozen yet (package-internal, the package `zenith-calendar`): zenith-calendar's keys
  actions and `~/.config/zenith-calendar/settings`.
- **D78 (docs/d78-media.md, branch d78-video, 2026-12-16): Zenith Player and ZMV.** Frozen now: the file format ZMV
  version 1 (docs/d78-media.md 4: the 64-byte header, the keyframe index, the packets `PAL `, `AUD `, `VID `, `END `
  with their layouts and order, the sound codecs PCM8 and IMA ADPCM with the state per packet, the block codes and how
  they draw, a reader skips unknown packets): files made today play for ever; a change takes a new magic or version
  and readers keep version 1. The display request `DPY_PIXELS` 52 and `struct dpypixels` (28 bytes first, grows at
  the end), `PIXF_PAL8`, `DPYPIX_MAX`, `DPYCAP_PIXELS` (displayd-zenith; the base displayd answers it as unknown).
  D113 (docs/d111-canvas-frames.md 4): the struct's growth to `DPYPIXELS_D111` 40 bytes (`dw`, `dh`, `cx`, `cy`, `cw`,
  `ch`; a 28-byte request reads them as 0, and with `PIXF_PAL8` they must be 0), `PIXF_ARGB32` 2 (premultiplied,
  4-aligned rows, scale 1, pal 0), `DPYCAP_PIXELS32` 128; the base displayd answers `DPY_PIXELS` on a chip screen
  (both formats, the nearest pens, alpha not blended) where it answered -ENOSYS. D137 (docs/d137-zine-rtg.md 5): `PIXF_RGB32` 3
  (0x..RRGGBB, the top byte ignored), `PIXF_RGB16` 4 (5-6-5, even rows) and `PIXF_LUT8` 5 (`pal`: 256 longs 0x00RRGGBB), all in
  the 40-byte form and never blended, `DPYCAP_PIXFMT` 256; on a deep screen only, elsewhere -EINVAL. Not frozen: zenith-web's part file
  (`ZPT1`, /lib/zenith-web/svg), made and shipped with the program in one package; a part made for another build of
  the program is refused by the hash of its list of names.
  libzt (D72 2.5): the export `dpy_pixels` with `__zl_abi_5`. Not frozen yet (package-internal, the package
  `zenith-player`): zenith-player's keys actions and options, `tools/zmconv`'s options and presets (the files it makes
  are ZMV version 1).
- **D107 (docs/d94-render.md section 17, branch d107-render7, 2026-12-18): turned text and fractional advances.**
  Frozen now (display/proto.h; displayd-zenith; the base displayd answers none of it, an older displayd-zenith reads
  `O_RTEXT`'s `attr & 7`, so such text is drawn upright and in whole pixels there): `DPY_CAPS`'s flags `DPYCAP_TURN`
  32 and `DPYCAP_FRAC` 64; `O_RTEXT`'s attr `TA_TURN` 8 ((x, y) the baseline's start, the run turned about it by bits
  7-15, degrees clockwise 0-359; a smooth font's glyphs only, no box, underline or swap; a bitmap font upright with its
  box's top at y - its baseline), `TA_FRAC` 16 (the pen in 1/64 pixel by each glyph's exact advance, code points 0-255
  of a smooth font, others whole; each glyph at the pen rounded to the nearest pixel; without `TA_TURN` bits 7-15 a
  stretch s: each advance a64 becomes (a64 (1792 + s) + 1024) >> 11; the box's width the sum rounded up), bits 5-6
  reserved (0); `DPY_FONT_FRAC` 53 (a[0] a table font, a[1] 256 bytes: code points 0-255's fractions, signed 1/64 ->
  0, -EINVAL, -EFAULT). No libzt export was added (clients send it with `dpy_call`); struct dpyfont is unchanged.

- **D108 step 2 (Zenith's spacing from the font, branch d108-ui-rework, 2026-12-19; docs/d108-ui-rework.md 4-5):**
  libzt's `struct zt_theme` grew at its end by `short margin, bar, status` (a window's margin, a header or inline
  bar's height, a status line's height, in pixels at the scale), marked by `__zl_abi_6` (appended to
  display/zt/libzt.exports). That broke D74's freeze of `zt_theme`'s size (programs keep their own copy) and was put
  back by D112 step 0 (the next item). The fields `unit`, `control`, `pad`, `gap`, `row`, `scrollbar` keep their meaning
  (pixels at the scale) with values derived from the UI font; `zt_px(n)` stays n units. The theme file's `unit`,
  `control`, `pad`, `gap`, `row` and `scrollbar` lines are least sizes from now on (the theme format is not frozen yet,
  as D70 stages 4-5 say); the font lines' sizes are used only for `font-ui` when the user set none.
- **D110 (docs/d110-web-options.md, branch d110-web-options, 2026-12-19): the browser's options and saved logins.**
  Frozen now: the keyring's entries for a web page's login, `web-form` (an https page) and `web-form-http` (an http
  page) / the form's user name / the page's `HOST:PORT` (the port always written), written and read by zenith-web and
  zenith-web-js, listed and removed by zenith-web-options; the entry `web` / the user / `HOST:PORT` of an HTTP (Basic)
  login, in use since D82 step 2, frozen with them; the keyring's store version 2 (D75's entry above); the program
  `zenith-web-options` and its options `-v`, `-K`, `-p`, `-u URL`, `-t TAB`. Not frozen yet (package-internal, the
  package `zenith-web`): `~/.config/zenith-web/settings`' lines (they only grow; unknown lines are kept), the file
  `~/.config/zenith-web/logins-never`, the pipe's lines between the browser and zenith-web-options (`settings`, `clear
  history`, `clear cookies`, `clear cache`, `logins`), the keys actions `options` (zenith-web) and `close`, `next_tab`,
  `prev_tab`, `help` (zenith-web-options), and Zenix patch 0036's `zweb_form_sent` (NetSurf's copy is Zenix's own).
- **D112 step 0 (Zenith's look, branch d112-zenith-prefs, 2026-12-19; docs/d112-zenith-prefs.md 2.3, 5):** libzt's
  `struct zt_theme` is back at its D74 size (it ends with `syn[11]`) and never grows again: programs allocate it.
  D108's `margin`, `bar` and `status` are the first fields of the new exported data `struct zt_look zt_lk` (appended
  to display/zt/libzt.exports with `__zl_abi_7`); only the kit allocates `zt_lk`, so it grows at its end, each growth
  with a new `__zl_abi_N`. `zt_theme_read` fills `zt_lk` only when it reads the kit's own `zt_th`, never past a
  program's copy. Meaning of `__zl_abi_6` from now on: a program built against it reads `zt_th.margin`, `bar`,
  `status` right after the frozen struct; the library keeps those three values there (`zt_th`'s storage is 6 bytes
  longer than the struct) for such programs. A program built against `__zl_abi_7` refuses an `__zl_abi_6` library,
  whose theme reader would write those 6 bytes past its smaller copy. Under `__zl_abi_7` too (the branch's later
  steps, docs/d112-zenith-prefs.md 11): `struct zt_look` grows by `sum`, the panel's fields, `style[8]`, `bg[8]`,
  `bgsz[8][2]`; `struct zt_w` by `short rows`, then `mark`, `marked`, `dragout` (a table's marked rows and its drag out) at its end; the exports `zt_bg_draw`, `zt_docview`, `zt_docview_set`,
  `zt_accept_drops`, `zt_rows`, `zt_colname` (the colours' role names), `zt_look_as`, `zt_theme_resend`; `struct zt_look`'s `psum` at its end; the xflags `ZWX_DOC` 16 and `ZWX_PEND` 32; the keys files' names `<M-a>`..`<M-z>`.
- **D122 (the Workbench themes, branch d122-wb-themes, 2026-12-22; docs/d122-workbench-themes.md 3):** `struct
  dpystyle2` grows at its end to `DPYSTYLE2_D122` 110 bytes: `gad2[15]` (iconify, depth, front, back, size; each
  normal, hover, pressed; 0 none) and `gadx2[4]` (iconify's, depth's, front's, back's places as `gadx`; the size
  gadget in the frame's bottom right corner, its rectangle the size area); a manager's `size` of 76 leaves them 0.
  `struct dpystyle2`'s flag `DS2_TEXTBG` 2 (the title on a fill of `frame_rgb`, 2 pixels round it).
  `EV_WM_FRAME`'s parts `FP_ICONIFY` 8, `FP_FRONT` 9, `FP_BACK` 10, and `FP_DEPTH` 7 (also a manager's frame part
  now). `DPY_WM_STACK` a[1] 2: to the back if the window is the front shown window of its layer, else to the front.
  `RM_GADGETS`' lines `depth 6 depth`, `button 7 iconify`, `depth 8 front`, `depth 9 back`. Under `__zl_abi_8`:
  `struct zt_look` grows by `panel_menus`, `sarrows`, `panel_title[32]`. The theme file's lines `gadget
  iconify|depth|front|back left|right X`, `gadget-gap N`, `size-fixed yes|no`, `title-textbg yes|no`, `suggest LINE`, its pictures
  `gad-{iconify,depth,front,back,size}-{n,h,p}.png`; the settings' look lines `window-gadgets LEFT|RIGHT` (names
  `close`, `min`, `zoom`, `iconify`, `depth`, `front`, `back`, comma separated), `scroll-arrows yes|no`,
  `panel-menus always|held`, `panel-title TEXT`; the keys actions `iconify`, `depth`.
- **The menus in the window (branch window-menus, 2026-12-27; docs/d122-workbench-themes.md 3.9):** `struct dpystyle2`
  grows at its end to `DPYSTYLE2_MROW` 136 bytes: `mrow`, `mpad`, `mpad2[2]` (0), `mfont`, `mrgb[5]` (the row, its text, a
  disabled title, the open title's fill, its text); a manager's `size` of 76 or 110 leaves them 0. `DPY_WM_MENUROW` 54
  (a[0] window, a[1] `struct dpymenurow` or 0, a[2] the open title + 1 or 0 -> 0, -ENOENT, -EFAULT); `struct
  dpymenurow`: `x`, `y`, `w`, `h`, `n`, `t[31][2]`, shorts, 134 bytes. `EV_WM_FRAME`'s part `FP_MENU` 11 (arg 0: the
  pointer over another title while one is open). The settings' `panel-menus window` (an older session takes it as
  `always`).
- **The title bar as a tab (branch beos-tab, 2026-12-27; docs/d122-workbench-themes.md 3.10):** `struct dpystyle2`'s flag
  `DS2_TAB` 4 (an older server draws the whole width); the theme file's line `title-tab yes|no`.
- **D123 (a theme's look per theme, branch d123-theme-fonts, 2026-12-22; docs/d112-zenith-prefs.md 4.2):** the
  settings' line `[NAME] LINE` (NAME a theme's folder name, 1-23 bytes, no `/`): LINE one of a theme's (`font-*`,
  `colour-*`, `accent`, `background-*`, `wallpaper`, `button-style`, `frame-*`, `slider-style`, `menu-style`,
  `tab-style`, `scrollbar-style`, `title-height`, `title-align`, `gadgets`, `window-gadgets`, `scroll-arrows`),
  counted only while the theme NAME is read and over the same line without `[NAME]` in its file. A program built
  before it ignores the line.
- **D124 (external rendering made fully usable, branch d124-remote-full, 2026-12-22; docs/d124-remote-full.md 7, 8,
  11):** the render protocol stays version 1 and only grows: a viewer says `CF_D124` (16) in `C_HELLO`'s flags and the
  server answers D124's messages (types 48-57 and 64-70) only then; a seal asked (256 private, 512 all) and a welcome
  without it ends the session (never a silent downgrade); a sealed message has its type's top bit set, its payload is
  RFC 8439's ChaCha20-Poly1305 with the 16-byte tag after it, the nonce 4 zero bytes and that direction's count of
  sealed messages (64 bits, big-endian, from 0), the associated data the 5-byte header, the keys HMAC-SHA256(token,
  "zenith-render seal C" or "S" and S_HELLO's 16-byte nonce); at "private" `S_FRAME`, `S_FILL`, `S_COPY`, `S_PIXELS`,
  `S_END`, `S_AUDIO`, `S_DLDATA` and `C_UPDATA` go unsealed, at "all" nothing. `S_FRAME` grows at its end by `u32` time and `u8` scale,
  `S_PIXELS`' second reserved byte is the scale (for a `CF_D124` viewer only). The settings lines `render-sound`
  (`off pcm adpcm`), `render-volume` (0-64), `render-scale` (1-4), `render-encrypt` (`auto off private all`): an older
  browser ignores them. libzt: the xflag `ZWX_OWN` 64 (a canvas the kit never fills), under `__zl_abi_9`.
- **The RTG check (branch rtg-a1200-check, 2026-12-22; docs/d70-zenith.md section 31):** the kit's xflag `ZWX_ALL` 128
  (a field's whole text chosen by Ctrl-A; Ctrl-A in a kit field chooses all, it no longer goes to the start); Zenix
  patch 0042 (ports/netsurf/patches: empty line boxes zero height); zenith -v's line "zenith: menu closed".
- **kernel-procs (branch kernel-procs, 2026-12-23):** `SYS_drv` op 12 `DRV_TESTFB` (root only, before the drivers'
  gate; a the `struct hwfb` record, b `TESTFB_SET` 0 or `TESTFB_GET` 1; -EPERM, -ENODEV, -EFAULT, -EINVAL, -EBUSY over
  the boot's own card): a test's pretend card (`HWFB_TEST` alone) in the kernel's copy of the hardware table and the
  low one; in such a record `dl_chip` is the pid of the process that asked for it (written by the kernel), to whom the
  display server offers the card it makes read only (`SYS_shm`). The display protocol's `struct dpykey` byte 1 (was
  padding, 0) is `flags`: `DPYK_HOLD` 1, after such a grabbed key the server holds the keys that follow (at most 16,
  in order) until the manager's next `DPY_WM_GRAB` or three seconds, then routes them by the grabs then in force.
- **D127 (Zenith Office, branch office-found, 2026-12-24; docs/d127-office.md, "As built"):** Sheet's document, `IFF
  FORM ZSHT` (display/office/bookio.c): the chunks `HEAD`, `FMTS`, `STYL`, `SHET`, `COLW`, `CELS` (and `CLIP` in the
  clipboard's side file) with their fields' order; unknown chunks are passed over, a later version adds chunks and
  never changes these. In it: the value types `VT_*` 0-4, the errors `E_*` 1-9, the byte code's operations `OP_*` and
  its references' layout, the functions' numbers (their place in `fx_fn[]`, display/office/fxfn.c: only added to at
  the end) and the built-in formats `FMT_*` 0-11 (display/office/fx.h). The keys file's action names of zenith-sheet,
  its settings `tools`, `grid-lines`. (Same branch, 2026-12-24, d127-office.md 16:) the chunks `HIDE`, `FILT` and `CHRT`, a
  filter's kinds `FK_*` 1-3 and its texts (a day `\1yyyy-mm-dd`), a chart's kinds `CH_*` 1-5 (5 points, 2026-12-27: a series' labels are its x), `CF_LEGEND` 1, `CF_STACK` 2 (d127-office.md 26), `CF_AXIS2` 4 (27) and the order of its
  references; the chunks `PAGE` (2026-12-26, 14.8) with its flags `PS_*` 1, 2, 4, `NAMS` (14.9), `RULE` (14.10), `ROWH` (14.11), `MERG` (14.12) and `HCOL` (25), a look's flags `ST_*` (8 wrapped); the function `SUBTOTAL` is number 110, those of display/office/fxmore.def 111 to 233 in its order (2026-12-27; an older Sheet keeps the value of a formula with one, not the formula); the operations `OP_LIST` 37 and `OP_LIFT` 38 (28, the same); the parts' paths `/usr/lib/zenith-office/filter`, `chart` and `functions`. The part's path `/usr/lib/zenith-office/files` and what Sheet names itself in other programs' files ("Zenith Sheet": `docProps/app.xml`'s `Application`,
  `meta:generator`), by which it knows numbers of 18 digits. libzt: the widget kind `ZW_SHEET`, `zt_w`'s
  new last field `ext`, whose struct begins with the grid's `struct zts_ops` (display/zt/ztint.h; grows at its end), and the hooks the
  grid calls: `zt__field_key`, `zt__text_y`, `zt__clip`, `zt__qual`, `zt__arw`, `zt__arrows`, `zt__arrow_at`, under `__zl_abi_10`. The grid
  itself (`zt_sheet...`, display/zt/ztsheet.h) is linked into its programs: a source interface only. `struct dec` (display/lib/zdec.h) is a
  source interface only: no program binds to it.
- **`SYS_umount` and `FS_QUIT` (audit 2026-12-24 FS-04, branch fixfs):** `FS_QUIT`'s answer, which the kernel dropped, now means "0: my last save is on the disk; below 0: it is not"; `SYS_umount` then answers -EIO *after* it has unmounted. An older `umount` prints the error's text and ends with status 1 (the mount is gone either way); an older server answers 0 as before. Nothing else changed.
- **D131 (the serial port, branch d131-serial, 2026-12-25):** `SYS_ttymirror` 37 grew: 2 stops the typing of received bytes
  on the console (and the 0x1D hook), 3 starts it again; 0 and 1 stay the copy's; root only, -EACCES. `/etc/console`'s
  line `serial-input on|off` (init; no line: on). S:BootMenu.conf's lines `serial yes|no` (bootmenu; no line: yes), `LMB` and `RMB`
  `amigaos|zenix|menu|N` (2026-12-29; no line: amigaos, zenix) and
  the menu's typed lines `boot N`, `stop`, `menu` at 115200 8N1 (scripts on another computer send them). Not frozen: the
  menu's texts, `USER_PTYS`.
  `ZENIX_ABI` is 8 (`sys_serialin` in user/usys.h).
- **Audit 2026-12-24 SYS-09 (the copied helpers, branch fixsys-dup):** libzt's export `zcrc32` (appended to
  display/zt/libzt.exports; libz's CRC-32, user/zcrc.c: `unsigned zcrc32(unsigned crc, const void *p, unsigned n)`,
  start with 0, the result fed back in to go on). No layout changed, so no new `__zl_abi_N`: a program that calls it
  is refused by an older library through its slot count (kernel/proc.c). libz's `zcrc32s`, `zb64enc`, `zb64dec`,
  `zb64val` and `zu8cp` (user/zenc.c) and user/usys.h's `sys_concard`, `sys_conkeymap`, `sys_machine` are source
  interfaces only (linked into each program, or inline): no program binds to them. `ZENIX_ABI` is 10 (the three in
  user/usys.h).
- **D21 amendment 1 (the key list, audit SYS-03, branch fixsys-key, 2026-12-24):** the key list file (1-16 records of
  220 bytes: `ZKL1`, format 1, the number of keys 1-4, two zero bytes, the record's number from 1 big-endian, four 32-byte
  key slots with the unused ones zero, then a `.sig` of D21 6.2 with the label `Zenix key list v1` over SHA-256 of the
  first 140 bytes, made by the first key of the list before it) and its rules (only the first key hands over; a record
  replaces the whole list; records the built-in first key did not sign are passed over until the first that applies;
  a file that does not verify means the built-in keys); its places `CHANNEL/keys` in a repository, `/var/lib/zpkg/keys`
  and `Zenix/zenix-keys` on the boot partition (written by zpkg before an update's `.sig`); `zpkgindex`'s header line
  `keys N` (an older zpkg ignores it: growth); zpkg's option `--keys FILE`; the order of the built-in keys (the first
  one hands over: the lowest-numbered `tools/keys/zenix-release-*.pub`).
- **D127 6.2 (Zenith Budget, branch office-budget, 2026-12-24; docs/d127-office.md 18):** Budget's document, `IFF FORM ZBGT`
  (display/office/bgt.c), version 1: the chunks `HEAD`, `ACCT`, `CATS`, `BUDG`, `TXNS`, `RECU`, `RULE`, `BANK`, `GOAL` with their
  fields' order (d127-office.md 18.3), and `ITEM` since 2026-12-26 (after `CATS`: u16 item, u16 its category or 0, u8 its items are
  shown, u8 0; only categories where one of the two is not 0; one level); unknown chunks are passed over, a later version adds chunks and never changes these. In it:
  an account's kinds `BA_*` 0-3, a category's `BC_EXPENSE` 0 and `BC_INCOME` 1, a recurring item's units `BU_*` 1-3, a
  transaction's flags `BT_BANK` 1, `BT_AUTO` 2, `BT_PART` 4; days are Sheet's day numbers, amounts whole numbers of 10^-decimals.
  The part's path `/usr/lib/zenith-office/budget`; the keys file's action names of zenith-budget, its setting `document`.
- **D127 23 (File, Recent, 2026-12-27; display/lib/recent.c):** `~/.config/PROG/recent` of zenith-edit, zenith-sheet, zenith-write, zenith-budget and zenith-base: whole paths,
  one a line, the newest first, at most 12 kept.
- **D127 22 (unsaved work kept, branch office-keep, 2026-12-26; display/office/keep.c):** the files
  `~/.cache/zenith-office/unsaved/PROG-*`: a document, its path, then 8 big-endian longs (process, time, the file's size and time, the
  path's length, the document's length, 0, `ZKP1`); an update must still offer what the version before it kept. The setting
  `autosave` (minutes, 0-60) of zenith-write, zenith-sheet and zenith-budget.
- **D127 19 (Zenith Base, branch office-base, 2026-12-24; docs/d127-office.md 19.2-19.3):** Base's database, a file of 4 KB pages
  (display/office/zdb.c, zbase.c): page 0 (`FORM`, 4088, `ZBAS`, `HEAD`, version 1, 12, pages in use, first free page, free pages, the
  catalog's tree, the file's id, the count of saved steps), every page's last 4 bytes (its checksum), the page kinds 1-4 with their 12 bytes
  in front, a leaf's and an inner page's cells (an inner cell's count of keys under its child), long values' pages; the catalog's keys `T`,
  `Q`, `N` and a number, and what they hold (a table's 48 bytes and 46 a field, a query's 40 bytes and 64 a condition); a record as (u8 field,
  u8 kind, value) with the kinds `ZV_*` 1-5; the field kinds `ZFK_*` 1-8 (8, a calculated field, is kept for later), the conditions `ZO_*`
  1-10; an index's keys (0x10 or 0xF0, the value's sorting form, the record's number). The journal `NAME.zbase-j`: groups of a 32-byte header
  (`ZBJ1`, id, nonce, pages, saved steps, how many pages, checksum) and pages of 4 + 4096 + 4 bytes. `NAME.zbase-l` beside
  it: the number of the process that has it open, one line. A later version raises the version only for
  what an older Base cannot read (it refuses such a file: "made by a later Base"); new field kinds and catalog keys are added, never changed.
  The keys file's action names of zenith-base, its settings `tools`, `decimal-sign`, `cache-pages`, `last`; the part's path
  `/usr/lib/zenith-office/sheets` and its job `struct bxjob` (display/office/basex.h) between one build's program and part only.
- **D127 (Zenith Write, branch office-write, 2026-12-24; docs/d127-office.md 20.7 and 21):** Write's document, `IFF FORM ZWRT`
  (display/office/wio.c): the chunks `HEAD`, `PAGE`, `FONT`, `CSTY`, `PFMT`, `STYL`, `HDFT`, `OBJS`, `TABL`, `TEXT`, `VIEW` with
  their fields' order (d127-office.md 20.7); unknown chunks are passed over, a later version adds chunks and never changes
  these. In it: a character style's flags (1 bold, 2 italic, 4 underline, 8 strike, 16 raised, 32 lowered, 64 an object), a
  paragraph format's alignment 0-3, list kinds 0-2 and flags (1 keep with the next, 2 a new page before), a style's kinds 0-6,
  an object's kind 1 (a picture: the bytes of a PNG or JPEG file), the characters U+0009 (a tab), U+000B (a line break) and
  U+FFFC (an object) in a paragraph's text, the header's and footer's codes `&P`, `&N`, `&D`; all lengths in twips. The
  clipboard's side file `~/.cache/zenith-office/clip-write` (four bytes of the clipboard's serial, then a `FORM ZWRT` whose
  `HEAD` flags have bit 0). The keys file's action names of zenith-write, its settings `ruler`, `tools`, `zoom`, `spelling`; the
  parts' paths `/usr/lib/zenith-office/wpdf`, `wfiles` and `spell`; the user's word list `~/.config/zenith-write/words`; the
  packed dictionaries `/usr/share/zenith-spell/LANG.zsd` and their format ZSD1 (tools/mkspell.py's head comment); the serif font's file names `serif.ttf` and `serif-bold.ttf` in
  `/usr/share/fonts/truetype`. `pdfw.h`'s `pw_image` is a source interface only.
- **D132 (Emu68's flight recorder, branch crashlog, 2026-12-26):** the names `/dev/crashlog0` .. `/dev/crashlog7` (0: the run
  before this one), root's and read only (-EACCES), -ENOENT when there is none; the bytes are the recorder's own (its size
  in the third long, at most 65,536), `fstat` a plain file 0400 with that size.
- **D65 12.1 (zdesk's own output, branch zdesk-out, 2026-12-26):** `/etc/screen`'s line `zdesk-card auto|off`; the client
  names "zdesk" and "zenith" in `struct dpyhello` as what displayd reads for it; screenprefs' `-s zdesk-card auto|off`, its
  `-l` lines `zdesk-card auto [*]` and `zdesk-card off [*]`, and `, zdesk-card off` at the end of `-q`.
- **D134 (the icon and font editor, 2026-12-27; docs/d134-pixel.md):** the keys file's action names of zenith-pixel, its setting `grid`
  (yes, no), and D127 22's and 23's files and `autosave` for it too. A font it saves is AmigaOS's own format, nothing of ours in it.
- **D139 (the chips for programs, 2026-12-31; docs/d139-chips-for-programs.md 12):** `SYS_console` op 15 with fd part 0 (was
  -EBADF): `struct ublit` x n as D69's, a record at most `UBLIT_USER` 4,096 words, for every process; -> 0, k > 0 (the first k started,
  the next refused), -EINVAL, -EFAULT, -ENODEV, -EOPNOTSUPP, -EBUSY, -ETIMEDOUT, -EINTR. Op 18 `CON_JOY` (the grab's descriptor).
  `CON_INPUT`'s kind `CONI_JOY` 3. `struct ucongrab` grown to 32 bytes (`UCONGRAB_BUSY`: `busy`, a long in the caller's data block,
  0 none). `SYS_input`'s fourth word: bit 5 the second button. Display: `DPY_JOY` 55 (a[0] 1) -> `DPYJ_*`; `DPYSF_SPRITES` 256 (an older
  server: -EINVAL; the palette at least 32 colours); `SS_SPRITES` 7 (a[1] eight longs, a[2] 0); `SS_PLANES`' a[2] on such a screen the same
  table, 0 none (on every other screen it is passed over, as before). `SS_COPPLANES` 8 (a[1] first | count << 16, a[2] count longs; -EINVAL
  with a[3] the `CO_PLANE`s found, nothing changed; an older server: -EINVAL). `CO_COLOUR12` 6 in `struct dpycop` and `DPYSF_OVERCARD` 512 (an older
  server: -EINVAL). `CON_CARD`'s request `CARD_GLASS` 11 (the grab's descriptor, w 0 or 1; -EBADF, -EINVAL without a desktop picture). `dpy_blit`, `dpy_sprite_at` and `dpy_joy` are source interfaces.
  `ZENIX_ABI` is 14.
