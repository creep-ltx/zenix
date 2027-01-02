# Command reference

Zenix has 187 programs (the `UAPPS` list in the Makefile; servers and test programs included), each with a manual
page in `docs/man/NAME.txt`; a few more pages are for names that start the same program (`gunzip`, `zcat`, `chgrp`,
`more`, `pkill`, `ifup`, `ifdown`, `unlzx`). The pages use the exact format that Zenix's own `man` reads (plain text of at most 78 columns, a
`NAME(section)` header, `NAME`, `SYNOPSIS`, `DESCRIPTION`, `OPTIONS`, `EXAMPLES`, `EXIT STATUS`, `SEE ALSO`); the
root disk gets them in `/usr/man` (below). `man -k` reads the line after `NAME` ("name - summary").

Every command follows one command line (docs/audit-2026-11-23-one-system.md section 3, written once in libz:
`zopt`, `zoptget`, `zisopt`): `--help` writes its usage to the output (status 0), `--version` its name and the
system's version (status 0), an unknown option is refused with `NAME: unknown option X` and the usage on the error
stream (status 2), and `--` ends the options; the pages do not repeat this. Where the arguments are data (`echo`,
`true`, `false`: only `--help` or `--version` alone) or another program's (the ports, which answer `--help` and
`--version` from their SYNOPSIS), the page says so. Checked for every program in `/bin` by `rootfs/tests/conv.sh`
(`tools/cmds2-test.sh`).

The pages are written by reading each program's source (`user/*.c`): options, defaults, limits and exit codes are
what the code does, not what the usual Unix tool does. Each NOTES section lists where a command is smaller than its
Unix namesake. Whether a command is tested: features.md (the text tools and the shell are compared with GNU bash and
tools by `tools/cmds-test.sh` and `tools/cmds2-test.sh`). This index was checked against the Makefile on
2026-10-23 (`tools/docs-check.sh` does it on every commit); the pages are kept in step with each change, and were
spot-checked against the code that day.

## Files and directories
| Command | Summary |
|---|---|
| [ls](man/ls.txt) | list files (`-aAldRFhtrS1`) |
| [cat](man/cat.txt) | copy files to output (`-nbsE`) |
| [cp](man/cp.txt), [mv](man/mv.txt), [rm](man/rm.txt) | copy, move, remove |
| [mkdir](man/mkdir.txt), [rmdir](man/rmdir.txt), [touch](man/touch.txt) | make/remove directories, create files |
| [ln](man/ln.txt), [readlink](man/readlink.txt) | hard and symbolic links |
| [chmod](man/chmod.txt), [chown](man/chown.txt) ([chgrp](man/chgrp.txt)), [stat](man/stat.txt) | permission bits, owner and group, file information |
| [tree](man/tree.txt) | a directory as a tree |
| [find](man/find.txt), [xargs](man/xargs.txt), [du](man/du.txt), [df](man/df.txt) | search a tree, space used, space free |
| [pwd](man/pwd.txt), [basename](man/basename.txt), [dirname](man/dirname.txt) | paths |
| [tar](man/tar.txt), [gzip](man/gzip.txt) ([gunzip](man/gunzip.txt), [zcat](man/zcat.txt)) | archives and compression |
| [unlha](man/unlha.txt) ([unlzx](man/unlzx.txt)) | list, test and unpack LhA and LZX archives (DESIGN D33) |

## Text
| Command | Summary |
|---|---|
| [grep](man/grep.txt) | search (POSIX extended expressions) |
| [sed](man/sed.txt) | stream editor |
| [awk](man/awk.txt) | pattern scanning and text processing language (POSIX awk) |
| [make](man/make.txt) | maintain programs from a makefile (pdpmake 2.0.4, POSIX make, public domain, `ports/pdpmake`; DESIGN D52) |
| [lua](man/lua.txt) | the Lua 5.4 scripting language (Lua 5.4.9 from lua.org, `ports/lua`; DESIGN D52) |
| [zld](man/zld.txt) | link ELF objects and archives into a Zenix program, the same bytes as the PC's ld + mkzexe.py (ours; package devel; DESIGN D52) |
| [zas](man/zas.txt) | assemble 68k assembly (GNU as's syntax) into an ELF object, the same bytes as the PC's GNU as (ours; package devel; DESIGN D52) |
| [tcc](man/tcc.txt) | the C compiler: TinyCC with Zenix's 68k code generator, gcc's calling rules, links with zld (`ports/tcc`; package devel; DESIGN D52) |
| [zdb](man/zdb.txt) | the debugger: start a program stopped or stop one of your own, breakpoints by name, steps, registers, memory, the call chain; a crash read back from the kernel log (ours; package devel; DESIGN D54) |
| [sort](man/sort.txt), [uniq](man/uniq.txt), [cut](man/cut.txt), [tr](man/tr.txt), [tee](man/tee.txt) | filters |
| [head](man/head.txt), [tail](man/tail.txt), [tac](man/tac.txt), [rev](man/rev.txt), [nl](man/nl.txt), [wc](man/wc.txt) | parts, reversed, numbered, counts |
| [fold](man/fold.txt), [expand](man/expand.txt), [paste](man/paste.txt), [comm](man/comm.txt) | wrap, tabs, merge, compare sorted |
| [base64](man/base64.txt), [md5sum](man/md5sum.txt) | encoding and checksum |
| [diff](man/diff.txt), [cmp](man/cmp.txt), [hexdump](man/hexdump.txt) | compare, dump |
| [echo](man/echo.txt), [printf](man/printf.txt), [seq](man/seq.txt), [yes](man/yes.txt), [expr](man/expr.txt) | generate and calculate |
| [less](man/less.txt) / [more](man/more.txt), [edit](man/edit.txt), [sumi](man/sumi.txt), [maki](man/maki.txt), [markdown](man/markdown.txt) | pagers and editors (ported: sumi the editor with tabs and colours for code, maki the pager with colours, pipes and directories, markdown the Markdown viewer and editor; `ports/`) |
| [zdesk](man/zdesk.txt), [term](man/term.txt) | Zenix Desktop (DESIGN D38): the floating window manager with its bar, workspaces and icons, typed after logging in as startx; the terminal window |
| [zenith](man/zenith.txt) | Zenith's session (DESIGN D70 stage 6; the package `zenith`): the window manager of the desktop on a graphics card, its panel (menus, windows, clock), launcher and themes |
| [zenith-files](man/zenith-files.txt) | Zenith's file manager (DESIGN D70 stage 9; the package `zenith`): icons or a list with the theme's icons, thumbnails of JPEG, PNG, BMP, IFF and GIF pictures and Amiga icons, places, a path bar, a filter as you type, copy, move, rename, the trash and delete with progress, drag and drop between windows, configurable keys |
| [zenith-view](man/zenith-view.txt) | Zenith's picture viewer (DESIGN D70 stage 10; the package `zenith`): JPEG (baseline, progressive), PNG, BMP, IFF ILBM (HAM, EHB) and GIF through the decoder programs `/lib/img/NAME`; fit, zoom, pan, the next and previous picture, turning, full screen, a slideshow, an info panel, configurable keys |
| [zenith-term](man/zenith-term.txt) | Zenith's terminal (DESIGN D70 stage 11; the package `zenith`): the console's parser drawn in smooth TrueType or the Amiga's 8 x 8 Topaz with touching rows, box lines and blocks as exact shapes, the theme's 16 colours, tabs, a 1,000-line scrollback scrolled by copying, copy and paste through the session's clipboard, boards' console rules (OSC 7730), configurable keys |
| [zenith-settings](man/zenith-settings.txt) | Zenith's settings (DESIGN D70 stage 12; the package `zenith`): panes for the appearance (theme, accent, wallpaper, fonts, scale, shadows), the display's sizes with a revert, the keyboard, the mouse, the date and time, sound, network, users, startup programs and the machine; a search over every setting; each change live and written into the file the system's own tools use; configurable keys |
| [zenith-edit](man/zenith-edit.txt) | Zenith's text editor (DESIGN D70 stage 13; the package `zenith`): tabs, a toolbar, unlimited undo, the desktop's clipboard, find and replace in a bar as you type, go to line, line numbers, word wrap, syntax colours from one small rule file a language (read when used), several MB opened at once, Build and Run (make, tcc, sh, zas, lua) with errors marked on their lines, recent files, the last files reopened, configurable keys |
| [zenith-new](man/zenith-new.txt) | a new Zenith program's folder from the template: main.c (or main.lua with -l), a Makefile (build, run, debug, install), a launcher entry (DESIGN D74; the package `zenith-dev`) |
| [zenith-lua](man/zenith-lua.txt) | Lua with the Zenith kit: the module `zt` (windows, widgets, a canvas, events, timers, the clipboard, the file chooser, messages), so a small desktop program is one .lua file (DESIGN D74; the package `zenith-dev`) |
| [zenith-debug](man/zenith-debug.txt) | the debugger in a window over zdb: the source with breakpoints in the margin, continue, pause, next, step, finish, the calls, the variables and registers, the program's output, a crash opened at its line (DESIGN D74; the package `zenith-dev`) |
| [zenith-calc](man/zenith-calc.txt) | Zenith's calculator (DESIGN D71; the package `zenith`): an expression with its result as you type, decimal numbers (0.1+0.2 is 0.3), a programmer's mode (four bases at once, bits, 8-64-bit words), a tape, the clipboard, configurable keys |
| [zenith-monitor](man/zenith-monitor.txt) | Zenith's system monitor (DESIGN D71; the package `zenith`): the processor's estimated use and the network's traffic as graphs, chip and fast memory, the processes (sort, search, end after a question), the disks' use, configurable keys |
| [zenith-shot](man/zenith-shot.txt) | Zenith's screenshots (DESIGN D71; the package `zenith`): the screen, a window or a region, a delay, saved as PNG in `~/Pictures`, copied, Amiga+Help for the screen at once; the server's reads for the desktop's user give the pixels |
| [zenith-software](man/zenith-software.txt) | Zenith's software and updates (DESIGN D71; the package `zenith`): zpkg's installed, available and updated packages with a search and details, install, remove, check for updates, update all with zpkg's output as it comes, sudo's password in the window |
| [zenith-mdview](man/zenith-mdview.txt) | Zenith's Markdown viewer (DESIGN D71; the package `zenith`): headings, emphasis, lists and tasks, quotes, code, tables, pictures, links between documents with Back, find, configurable keys |
| [zenith-help](man/zenith-help.txt) | Zenith's help and fonts (DESIGN D71; the package `zenith`): the manual pages and documents laid out with links and a search, every TrueType and Amiga font in samples, installing a font file |
| [zenith-look](man/zenith-look.txt) | Zenith's look set by the user (DESIGN D112; the package `zenith`): the fonts, spacing, frames' styles, lists, colours, title bars and top bar of every program or of one, written at once and followed by every running program; Undo, Defaults; the look saved as a theme of its own |
| [zenith-archive](man/zenith-archive.txt) | Zenith's archives (DESIGN D71 12.2; the package `zenith`): tar, tar.gz, gz, zip, LhA and LZX opened folder by folder with a search; extract all or the marked (asked where, inline), drag members out to Files, drop files in to add, remove; new zip, tar, tar.gz and gz archives; the same work on its command line (-l, -x, -c, -a, -d) |
| [zenith-connect](man/zenith-connect.txt) | Zenith's network places (DESIGN D71 12.3; the package `zenith`): remembered NFS exports, connected on ~/Network/NAME through mount (sudo's password asked in the window), shown in Files' sidebar |
| [zenith-mail](man/zenith-mail.txt) | Zenith Mail (DESIGN D77; the package `zenith-mail`): folders, messages and a reading pane (one pane below 800 pixels), compose with attachments, the first-run account form, the password in the keyring; mail's account and core |
| [zenith-irc](man/zenith-irc.txt) | Zenith's IRC client (DESIGN D77; the package `zenith-irc`): several networks, a tree with unread and highlight counts, mIRC colours, the members, a first-run form, passwords in the keyring |
| [zenith-transfer](man/zenith-transfer.txt) | Zenith Transfer (DESIGN D79; the package `zenith-transfer`): your folder and a server's side by side, SFTP (through ssh), FTP and FTPS, copy by buttons, Return or dragging, folders whole, rename, delete, new folders; the password from the keyring with "Remember"; Esc cancels |
| [zenith-calendar](man/zenith-calendar.txt) | Zenith Calendar (DESIGN D80; the package `zenith-calendar`): month, week and day views in the clock's time zone, events added, changed and deleted, CalDAV accounts and subscriptions synced through calsync, import and export, passwords in the keyring |
| [zenith-sheet](man/zenith-sheet.txt) | Zenith Sheet, the spreadsheet (DESIGN D127; the package `zenith-sheet`): formulas with Excel's syntax and 111 functions on exact decimals, only what changed computed again, several sheets, formats and looks, filters, charts, undo without limit, its own documents (`.zsheet`), Excel's and LibreOffice's (`.xlsx`, `.ods`) and CSV, configurable keys |
| [zenith-budget](man/zenith-budget.txt) | Zenith Budget, the home budget (DESIGN D127 6.2; the package `zenith-budget`): accounts, categories and items in them, transactions and transfers, a budget a category and month with the outcome as bars, the year in a table, recurring items entered when due, a bank's CSV statement read with rules that are learnt, undo without limit, its own document (`.zbudget`), a month or a year as a sheet (`.zsheet`, `.xlsx`, `.ods`) or a PDF, configurable keys |
| [zenith-pixel](man/zenith-pixel.txt) | Zenith's icon and font editor (DESIGN D134; the package `zenith-pixel`): PNG pictures up to 128 x 128 with transparency and AmigaOS bitmap fonts, point by point, with the mouse or the keys; pen, fill, line, box, oval, flip, turn, size and scale, steps back, a character's width and step, a line of text in the font; configurable keys |
| [zenith-base](man/zenith-base.txt) | Zenith Base, the database (DESIGN D127 19; the package `zenith-base`): tables of text, number, date, yes/no, choice, long text and link fields in one always-saved file (`.zbase`, safe against power cuts), a table view and a form, sorting by indexes, queries built from the cells and kept by name, totals, find, undo, CSV and sheets in and out, PDF, three templates, configurable keys |
| [zenith-write](man/zenith-write.txt) | Zenith Write, the word processor (DESIGN D127; the package `zenith-write`): pages as they print, named styles, looks of letters and paragraphs, lists, headers and footers, pictures, tables, find and replace, undo without limit, spelling in Swedish and English, its own documents (`.zwrite`), Word's and LibreOffice's (`.docx`, `.odt`), Markdown and plain text, PDF, configurable keys |
| [zenith-player](man/zenith-player.txt) | Zenith Player (DESIGN D78; the package `zenith-player`): ZMV videos (Zenix's own format, made on a PC by `tools/zmconv`) from a file or an http:// stream, WAV/8SVX/AIFF; play/pause, seek, volume, 2x and full screen; the sound is the clock, late pictures dropped; `-B` decodes and times every picture |
| [zenith-web](man/zenith-web.txt) | Zenith Web, the web browser (DESIGN D82; the package `zenith-web`): NetSurf's engine with a Zenith window; file://, http:// and https:// pages with CSS and pictures, links, back and forward; tabs, bookmarks, history, downloads, forms, cookies kept, HTTP logins through the keyring, gzip, a keys file and menus; JavaScript (QuickJS-ng, the package `zenith-web-js`) as a part read at the first page with scripts, the setting or F6 (D82 steps 1 to 3, D120) |
| [zenith-web-js](man/zenith-web-js.txt) | The old name of Zenith Web with JavaScript (D120; the package `zenith-web-js`): starts `zenith-web -j`, kept for a while |
| [zenith-web-options](man/zenith-web-options.txt) | Zenith Web's options window (DESIGN D110; the package `zenith-web`): tabs for the home page, search, https first, downloads, languages, text sizes, zoom, pictures; each change kept at once and the browser told; Undo; fits 640 x 256 |
| [zenith-web-remote](man/zenith-web.txt) | Zenith Web's external rendering (DESIGN D119; the package `zenith-web`): a render server on a PC or NAS (zenith-render, Firefox) draws the page, this shows the changed parts and sends the input back; links and text fields local; the same window, keys, bookmarks and settings, handed the pages by zenith-web (setting `render`, F7); also on the chipset's screen |
| [zenith-pdf](man/zenith-pdf.txt) | Zenith's PDF viewer (DESIGN D71 12.5; the package `zenith`): Zenix's own renderer (embedded TrueType text, a stand-in for other fonts, smooth paths, pictures, JPEG), fit width or page, zoom, a pages sidebar, find, a page field |
| [zenith-amiga](man/zenith-amiga.txt) | Amiga Programs (DESIGN D88; the package `zenith`): ZINE's catalogue (the Amiga menu file) listed and filtered; a guest started in a window, a program that takes the whole machine after a question; any AmigaOS program file picked; a game's disk images added; each program's settings |
| [files](man/files.txt) | Zenix Desktop's file view (DESIGN D48): a folder in a window, Ahiru's keys (configurable) and the mouse; opens files in a terminal window (pictures in `show`), copies, moves, renames and deletes after asking |
| [show](man/show.txt) | Zenix Desktop's picture viewer (DESIGN D50): IFF ILBM (EHB, HAM6, HAM8, 24-bit, every resolution) and GIF, and JPEG, PNG and BMP through the picture decoders (D70 stage 10), in a window, dithered into the desktop's colours, shrunk to fit or at the real size, or (`-s`, `s`) on a screen of its own in its own mode and colours (D55); next and previous in the folder; keys configurable |
| [screenprefs](man/screenprefs.txt), [conprefs](man/conprefs.txt), [deskprefs](man/deskprefs.txt) | the screen's settings with Test, Use, Save and Cancel and a 10-second fall-back (DESIGN D62): the video standard (PAL, NTSC), the console's mode, colours and Unicode font (root's), the desktop's mode (super-hires on AGA), depth, font and colours, a graphics card's size, a card's consoles and desktop with a Zenix driver (D65; D63's Pi picture); a window on the desktop, a form on a console, or a command (`--list`, `console hires-lace`, `desktop superhires`); conprefs and deskprefs are other names of it |
| [keymap](man/keymap.txt) | the keyboard's keymap and key repeat (DESIGN D70 stage 12, `CON_KEYMAP`): what is in effect, `-l` the keymaps of `/usr/share/keymaps` (sv, us, gb, de), load one, set the repeat, `-s` into `/etc/keymap` (applied at every start) |
| [pidisplay](man/pidisplay.txt) | the PiStorm's Raspberry Pi video (DESIGN D63): the HDMI's size and frame rate, the monitor, the modes the desktop can take (`--list`), the display list shown (`--dump`), a test picture for 5 seconds (`test WxHxBITS`), the consoles' picture back (`console`); through the kernel's card driver when it is loaded (D65) |
| [gfxcard](man/gfxcard.txt) | `/sbin/gfxcard`, run by init at boot (DESIGN D65): a graphics card's driver (`/lib/card/*.card`: the Picasso II/II+, the PiStorm's VideoCore) into the kernel, then the consoles onto the card (`/etc/screen`'s `console-card`) |
| [mouseprefs](man/mouseprefs.txt) | the mouse's preferences with Test, Use, Save and Cancel (a window): speed, acceleration, swapped buttons, the double-click time with a test, the pointer (files and a 16 x 16 editor) |
| [ttf2font](man/ttf2font.txt) | a TrueType font drawn once a size into an AmigaOS bitmap font (the desktop runs it for a `.ttf` it has no size of), or the console's Unicode font |
| [ahiru](man/ahiru.txt) | a file manager in three columns: previews, marks, copy, move, delete, archives and disk images as folders, tabs, find (`ports/ahiru`) |
| [zine](man/zine.txt) | runs an AmigaOS program under ZINE, Zenix's own small AmigaOS (DESIGN D29; being built: real demos run in FS-UAE); an executable AmigaOS program also runs by its name |
| [ctop](man/ctop.txt) | a monitor in the way of btop: memory, disks, the network's rates and every process in four boxes (`ports/ctop`) |
| [cu](man/cu.txt) | a terminal on another computer through the serial port (DESIGN D12) |
| [man](man/man.txt) | these manuals |

## The system
| Command | Summary |
|---|---|
| [sh](man/sh.txt) | the shell |
| [ps](man/ps.txt), [dmesg](man/dmesg.txt), [conmirror](man/conmirror.txt), [beep](man/beep.txt), [play](man/play.txt), [modplay](man/modplay.txt), [lsusb](man/lsusb.txt), [input](man/input.txt), [free](man/free.txt), [uptime](man/uptime.txt), [uname](man/uname.txt), [date](man/date.txt), [hwclock](man/hwclock.txt), [sleep](man/sleep.txt) | system state and time; hwclock the battery clock (local time or UTC, DESIGN D121) |
| [nice](man/nice.txt), [renice](man/renice.txt) | run a command at a priority, change a running one's |
| [kill](man/kill.txt), [pgrep](man/pgrep.txt) ([pkill](man/pkill.txt)), [time](man/time.txt), [timeout](man/timeout.txt), [watch](man/watch.txt), [cal](man/cal.txt), [mktemp](man/mktemp.txt), [realpath](man/realpath.txt) | processes, timing, calendar, temporary files, real paths |
| [env](man/env.txt), [printenv](man/printenv.txt), [which](man/which.txt), [whoami](man/whoami.txt), [id](man/id.txt), [hostname](man/hostname.txt), [clear](man/clear.txt), [true](man/true.txt), [false](man/false.txt) | small utilities |
| [login](man/login.txt), [su](man/su.txt), [passwd](man/passwd.txt), [sha256sum](man/sha256sum.txt) | users: logging in on a console, switching user, passwords, checksums |
| [keyring](man/keyring.txt), [keyringd](man/keyringd.txt) | the saved passwords (DESIGN D75): their state, list, add, remove, a repair; the service that holds their keys |
| [useradd](man/useradd.txt), [userdel](man/userdel.txt), [gpasswd](man/gpasswd.txt) | add and remove users, group members (root) |
| [bootconf](man/bootconf.txt) | the boot menu's settings from Zenix: the countdown, the default, what a mouse button held at power-on starts; a newer menu program (root) |
| [sudo](man/sudo.txt) | run one command as root: members of the group wheel, with their own password |
| [lsblk](man/lsblk.txt), [dd](man/dd.txt), [fdisk](man/fdisk.txt), [mkfs.ext2](man/mkfs.ext2.txt), [fsck.ext2](man/fsck.ext2.txt), [mkfs.zenixfs](man/mkfs.zenixfs.txt), [fsck.zenixfs](man/fsck.zenixfs.txt), [sync](man/sync.txt), [reboot](man/reboot.txt) (bootamigaos, halt, poweroff, shutdown) | disks |
| [zinstall](man/zinstall.txt) | put Zenix on a hard disk, CF or SD card, from the install floppies or an existing Zenix (DESIGN D35) |
| [zup](man/zup.txt) | install the root half of an update (`/sbin/zup`, DESIGN D15); one package at a time for zpkg (`-f`, `-r`, D22) |
| [zpkg](man/zpkg.txt) | the package manager: `-Syu`, `-S`, `-R`, `-Q`, `-U`, signed lists and packages over HTTP; writes a system update onto the boot partition itself (DESIGN D22) |
| [zpkg-new](man/zpkg-new.txt) | zpkg in a live package of its own, for a system whose zpkg cannot write system updates (2026103000): `zpkg-new -Syu` once (D22 4.5) |
| [demo](man/demo.txt) | not a command: the demo floppy (DD and HD): what is on it, how it loads, what it never writes (DESIGN D25) |
| [colors](man/colors.txt) | not a command: the one table of colours (`/etc/colors`, `ZENIX_COLORS`), its names and defaults, and the `--color` rule every colouring program follows (DESIGN D64) |
| [random](man/random.txt) | not a command: `/dev/random` and `/dev/urandom`, the kernel's random numbers, and the seed file (DESIGN D19) |
| [rescue](man/rescue.txt) | not a command: what to do when the disk check at boot cannot repair the root (the four choices boot offers, step by step) |
| [fatd](man/fatd.txt) | not a command: a FAT mount's server (`/sbin/fatd`, DESIGN D30), started by the kernel for `mount -t fat`; its manual is mount's |
| [ffsd](man/ffsd.txt) | not a command: an OFS or FFS mount's server (`/sbin/ffsd`, DESIGN D31), started by the kernel for `mount -t ffs`; its manual is mount's |
| [zfsd](man/zfsd.txt) | not a command: a ZenixFS volume's server (`/sbin/zfsd`, DESIGN D19 step 1, D34), started by the kernel for `mount -t zenixfs`; built into the ZenixFS root's kernel |
| [pfs3d](man/pfs3d.txt) | not a command: a PFS3 mount's server, read-only (`/sbin/pfs3d`, DESIGN D32), started by the kernel for `mount -t pfs3`; its manual is mount's |
| [exfatd](man/exfatd.txt) | not a command: an exFAT mount's server (a USB stick), read and write (`/sbin/exfatd`, DESIGN D47, D67), started by the kernel for `mount -t exfat`; its manual is mount's |
| [iso9660d](man/iso9660d.txt) | not a command: an ISO 9660 mount's server (a CD-ROM), read-only (`/sbin/iso9660d`, DESIGN D44), started by the kernel for `mount -t iso9660`; its manual is mount's |
| [mount](man/mount.txt), [umount](man/umount.txt) | mounting more than the root filesystem (its server is a service: the kernel's fsd, zfsd, or nfscd for a NAS's folder over NFS, DESIGN D23)|
| [eject](man/eject.txt) | write everything out and unmount a disk (a USB stick: `eject`, `usb0` by default) and say when it is safe to remove (DESIGN D67) |

## The network
| Command | Summary |
|---|---|
| [ifconfig](man/ifconfig.txt) ([ifup](man/ifup.txt), [ifdown](man/ifdown.txt)) | the network's interfaces: show them, bring them up and down, an address; `/etc/network/interfaces` |
| [route](man/route.txt) | show the routes, set or remove the default gateway |
| [ping](man/ping.txt) | ICMP echo, no root needed |
| [netstat](man/netstat.txt) | the network's connections and listening sockets (`-tuwla`) |
| [host](man/host.txt) | look a name up (`/etc/hosts`, then DNS) |
| [telnet](man/telnet.txt) | a terminal to another computer over the network: Amiga and PC boards, Unix hosts, Zmodem, a phone book (DESIGN D20) |
| [irc](man/irc.txt) | an IRC client for the terminal: channels and private messages in windows, TLS, SASL, a reconnect, configurable keys (DESIGN D58) |
| [mail](man/mail.txt) | an e-mail client for the terminal: IMAP or POP3 and SMTP over TLS, MIME and HTML read, attachments saved, replies in your editor, configurable keys, the password from the keyring; `mail -s` for scripts (DESIGN D59) |
| [sftp](man/sftp.txt) | copy files over SSH (OpenSSH's commands: ls, cd, get, put, mkdir, rm, rename, lcd, lls...; a progress line; batches with -b); through ssh -s, the keyring's password (DESIGN D79) |
| [ftp](man/ftp.txt) | copy files over FTP, passive mode, explicit FTPS with -s; the same commands as sftp (DESIGN D79) |
| [rz, sz](man/rz.txt) | receive and send files with Zmodem over standard input and output (DESIGN D20) |
| [ssh](man/ssh.txt) | a secure shell on another computer (OpenSSH's sshd): keys, known hosts, ~. (DESIGN D21) |
| [ssh-keygen](man/ssh-keygen.txt) | make the Amiga's ssh key; fingerprints, public key lines, known_hosts entries removed (DESIGN D21) |
| [wget](man/wget.txt) | fetch files over HTTP and HTTPS: certificates checked, redirects, -c resume (DESIGN D21) |
| [calsync](man/calsync.txt) | sync the calendars (DESIGN D80; the package `zenith-calendar`): CalDAV servers found by themselves (iCloud, Nextcloud), sync-tokens, ETags, subscriptions, `import` and `export` of .ics files; the keyring's password; for the terminal and cron |
| [sntp](man/sntp.txt) | set the clock from the network, the certificate time's floor (root; DESIGN D21) |
| [netd](man/netd.txt) | not a command: the network server (`/sbin/netd`, DESIGN D19), started at the first socket call |
| [dlogin](man/dlogin.txt) | not a command: the graphical login (`/sbin/dlogin`, DESIGN D38 revision 3), started by init on console 1 with /etc/console's `login graphical` |
| [sndd](man/sndd.txt) | not a command: the sound server (`/sbin/sndd`, DESIGN D40, port `audio`), started by the first call (play, modplay) |
| [usbd](man/usbd.txt) | not a command: the USB server (`/sbin/usbd`, DESIGN D46, port `usb`): a Pi 4's or CM4's USB port under Emu68, hubs, keyboards and mice; started by `lsusb`, kept running by `lsusb --hold` |
| [displayd](man/displayd.txt) | not a command: the display server of Zenix Desktop (`/sbin/displayd`, DESIGN D38), started by the desktop's first program |
| [a2065](man/a2065.txt) | not a command: the Commodore A2065 Ethernet board's driver (`/sbin/net/a2065`), started by netd |
| [genet](man/genet.txt) | not a command: the Ethernet driver of a Raspberry Pi CM4 or Pi 4 under Emu68 (`/sbin/net/genet`), started by netd |
| [ne2000](man/ne2000.txt) | not a command: the driver of an NE2000 PC Card (the Netgear FA411) in the A600/A1200's slot (`/sbin/net/ne2000`), started by netd |
| [plipbox](man/plipbox.txt) | not a command: the driver of a plipbox, Ethernet through the parallel port (`/sbin/net/plipbox`), started by netd |
| [nfscd](man/nfscd.txt) | not a command: an NFS mount's server (`/sbin/nfscd`, DESIGN D23), started by the kernel for `mount -t nfs`; its manual is mount's |
| [wasabid](man/wasabid.txt) | not a command: the remote control daemon (`/sbin/wasabid`, DESIGN D24), the Wasabi protocol on TCP 1236; off until root writes `/etc/wasabid.conf`, kept running by init through `/etc/daemons` |

## Games
In the games package (`zpkg -S games`; roadmap block 7 item 7, "fun"; DESIGN D52 section 8, "As built: the games").

| Command | Summary |
|---|---|
| [frotz](man/frotz.txt) | play interactive fiction: Z-machine stories, with All Things Devours (public domain) (Frotz 2.55, GPL 2+, `ports/frotz`) |
| [gridrun](man/gridrun.txt) | a light-cycle duel on the desktop, with sound and music: a Lua script over the zenix module (ours) |
| [zintro](man/zintro.txt) | the Zenix intro: a logo, copper bars, stars, a turning shape and a scroller on a screen of its own, with a module of our own through sndd (DESIGN D55) |
| [scummvm](man/scummvm.txt) | ScummVM 2.5.1: old adventure games from their own files, here Beneath a Steel Sky (DESIGN D140; the package `scummvm`) |
| [zenix-lua](man/zenix-lua.txt) | Lua's `zenix` module in /bin/lua: a window, pictures, keys and mouse, samples and modules through sndd, time (ours) |
| [adventure](man/adventure.txt), [wump](man/wump.txt) | Colossal Cave; hunt the Wumpus (NetBSD's, BSD licence, `ports/bsdgames`) |
| [robots](man/robots.txt), [worm](man/worm.txt), [tetris](man/tetris.txt), [hangman](man/hangman.txt) | the terminal games, over Zenix's own small curses (NetBSD's) |
| [rain](man/rain.txt), [worms](man/worms.txt) | screen toys (NetBSD's) |
| [fortune](man/fortune.txt), [banner](man/banner.txt), [number](man/number.txt), [arithmetic](man/arithmetic.txt) | a message from the night city (Zenix's own fortunes), big letters, numbers in words, a sums quiz (NetBSD's) |

## Internals and test programs
[bench](man/bench.txt) (how fast the processor, the FPU, the memory and Zenix are; the package `bench`, D136);
[deskbench](man/deskbench.txt) (how fast the desktop answers: windows, menus, the terminal, in milliseconds; also in `bench`, D136 9);
[init](man/init.txt), [boot](man/boot.txt), [diskd](man/diskd.txt) (the built-in start-up programs);
[hello](man/hello.txt), [spin](man/spin.txt), [crash](man/crash.txt), [badptr](man/badptr.txt),
[msgping](man/msgping.txt), [msgpingd](man/msgpingd.txt), [termtest](man/termtest.txt),
[priotest](man/priotest.txt), [svctest](man/svctest.txt), [sigtest](man/sigtest.txt), [ptytest](man/ptytest.txt), [gcontest](man/gcontest.txt), [dpytest](man/dpytest.txt),
[socktest](man/socktest.txt), [socktestd](man/socktestd.txt) (the socket layer and its test server, DESIGN D19),
[nettest](man/nettest.txt) (the network over the loopback, D19), [cryptotest](man/cryptotest.txt) (the crypto library's known answers and times, D21).
[dbgtest](man/dbgtest.txt), [dbgcheck](man/dbgcheck.txt) (the debugger's test programs, D54; on the test images only, not in `UAPPS`).

## Run on AmigaOS, not on Zenix
[zenixboot](man/zenixboot.txt) starts Zenix from files on a hard disk, CF or SD card partition, so that no floppy is
needed (not one of the 187 programs: it is an AmigaOS program on the AmigaDOS boot partition).
[bootmenu](man/bootmenu.txt) is the boot menu of a disk with AmigaOS and Zenix on it (the SD card of
`tools/mkdualcard.sh`): it boots a chosen AmigaOS partition or runs zenixboot.

## How the pages get onto the system
`docs/man/` is the one place for manual pages. `tools/mkroot.sh` copies every `docs/man/*.txt` to `/usr/man` on the
root disk it builds; for a program that has no page there, `tools/mkman.py` still makes a minimal one from the
comment at the top of the program's source. The small RAM-disk image (`zenix-ram.adf`, the install/test floppy) is
built with `NOMAN=1` and carries no manual pages. `man -k` reads only the first 2 KB of each page.

## Keeping this in step with the code
Adding or changing a command means changing its page in the same commit. The rule and the check
(`tools/docs-check.sh`) are described in `../CLAUDE.md`.
