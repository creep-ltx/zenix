# The source tree

What each folder holds and where to start reading. How the parts work together is in [architecture.md](architecture.md),
why they work that way in [why.md](why.md). Last checked against the code: 2026-12-25; `tools/docs-check.sh` fails
when a top-level folder, a folder of `ports/` or a folder of `display/` is not named here.

```
zenix/
├── boot/        the AmigaOS side: what runs before Zenix owns the machine
├── kernel/      the kernel: C and 68k assembler
├── user/        the servers, the shell and the commands that run on Zenix
├── display/     the two desktops (zdesk and Zenith), the display server, the kit and every windowed program
├── card/        the graphics card drivers the kernel loads (DESIGN D65)
├── usb/         the USB server (DESIGN D46)
├── zenixfs/     the ZenixFS library, its host tools and tests
├── net/         the network (DESIGN D19): lwIP, its Zenix port, netd's core, telnet's and ssh's cores
├── crypto/      the crypto library (DESIGN D21): BearSSL, Monocypher, OpenSSH's bcrypt, Zenix's zc/
├── libc/        the standard C library (DESIGN D27): picolibc's files and Zenix's port
├── ports/       programs and libraries from elsewhere, each a pinned copy with Zenix's layer (the table below)
├── games/       Zenix's own games and the games package's data
├── remote/      the PC's render server for the browser's external rendering (Go; DESIGN D119)
├── rootfs/      files copied onto the Zenix root disk (/etc, test scripts)
├── link/        linker scripts (kernel, programs, stage0)
├── tools/       image builders, the emulator rig and every test
├── fsuae/       FS-UAE configurations (the A1200 setups and the test matrix)
├── docs/        all documentation, and the manual pages in docs/man/
├── archive/     old code kept for reference, not built (archive/README)
└── Makefile     builds everything; `make check` runs every test
```

## boot/: getting from AmigaOS to Zenix

| File | What it is |
|---|---|
| `bootblock.S` | The floppy's 1 KB bootblock: loads the kernel with Kickstart's help, collects the machine's facts, jumps in |
| `zenixboot.c`, `zenixboot-start.S` | The same from a hard disk, CF or SD card: an AmigaOS program the boot partition's Startup-Sequence runs |
| `handoff.S` | The hand-over both paths share: switch AmigaOS off, copy the kernel to its home, jump |
| `stage0.c` | Under Emu68: reads the Pi's device tree so the kernel can find the SD card and the Pi's hardware |
| `genet-stop.h` | stage0's stop of the CM4's Ethernet DMA that AmigaOS may leave running (shared with `tools/genet-test.c`) |
| `handoff-c.S`, `xhci-stop.h`, `bootmem.h`, `dtapi_amiga.h` | Helpers of the C boot programs: calling AmigaOS from C, the stop of a USB controller AmigaOS left running (DESIGN D46), the memory list, the device tree's interface |
| `demoboot.S`, `demoload.c`, `demoload-start.S`, `demoscreen.c`, `demounpack.c` | The demo floppy's bootblock and stage 2 (DESIGN D25): a screen with a bar, the packed kernel and RAM disk read and unpacked |
| `bootmenu.c`, `bootmenu-start.S` | The boot menu (AmigaOS or Zenix), and `bootzenix`, which reboots straight into Zenix |

## kernel/: the kernel

| Area | Files |
|---|---|
| Start and boot order | `start.S` (first instructions, relocation, vectors), `main.c` (`kmain`: the boot order, the 100 Hz tick) |
| Processes and scheduling | `proc.c` (spawn, exit, wait, the scheduler, priorities) |
| Memory | `mem.c` (chip and fast RAM, an owner for every block), `seg.c` (shared code segments), `cache.c` (the CPU's caches, DESIGN D37) |
| Memory protection (DESIGN D41, D60, D69) | `mmu.c`, `mmu.h` (the MMU of a 68030, 68040 or 68060: on by default where there is one, never translating), `chips.c` (the checked blitter and Copper) |
| Events and signals (DESIGN D16) | `event.c`, `signal.c` |
| Services and modules | `svc.c` (servers started on demand, DESIGN D11), `dbg.c` (the debugger's resident part; the rest is the module `dbgmod.c`, `/lib/zdb/dbg.kmod`, DESIGN D54 and D68), `card.c` (a graphics card's driver loaded into the kernel, DESIGN D65; the drivers are in `card/`), `zine.c` and `gfpu.S` (ZINE's kernel part, DESIGN D29 and D57), `fpsp040.S`, `fpsp060.S`, `fpsp.h`, `fpspmod.c` (a real 68040's and 68060's missing FPU instructions, the modules `/lib/fpu/*.kmod`, DESIGN D105) |
| Messages | `ipc.c` (named ports, synchronous zero-copy calls, priority inheritance) |
| The network's kernel part (DESIGN D19) | `sock.c` (sockets: the calls to netd and the waiting), `drv.c` (the network's drivers: claims, DMA memory, quiesce, their blocks to netd), `netproto.h` (the protocol), `random.c` (the entropy pool) |
| System calls | `syscall.c` (the TRAP #0 table, every pointer checked), `errno.h` |
| Files | `vfs.c` (open files, pipes, the mount table, devices), `ext2.c` (the ext2 code the `fsd` server runs) |
| Terminal and screen | `tty.c` (line discipline, consoles, pseudo-terminals), `row7.c` (the 7 x 7 cells, D133), `term.c` (the ANSI/VT100 parser), `gfx.c` (Copper and blitter drawing), `gcon.c` (a console handed to the display server, DESIGN D38), `confont.c` (the console's widths and Unicode font, DESIGN D28) |
| Input | `kbd.c` (keyboard, keymaps, console keys), `input.c` (mouse and joystick) |
| Disks | `blk.c` (picks the disk), `ide.c` (Gayle and A4000 IDE), `emmc.c` (the Pi's SD card), `a3000.c` (A3000 SCSI), `floppy.c` |
| Other hardware | `crashlog.c` (Emu68's flight recorder, D132), `serial.c` (serial port, kernel log, `/dev/ttyS0`), `rtc.c` (battery clock), `audio.c` (the bell) |
| Shared definitions | `kernel.h` (system call numbers, limits), `clock.h` (the wall clock behind `SYS_time`), `fsproto.h` and `diskproto.h` (the server protocols), `hw.h`, `hwinfo.h`, `diag.h` (boot colours) |
| Built-in servers | `embed.S` puts `diskd`, `fsd` and `boot` inside the kernel image (and `zfsd` in `kernel-zfs.bin`, the kernel for a ZenixFS root, D34; the shipped system has it as `/sbin/zfsd`, DESIGN D19) |

## user/: programs and servers

- **Servers:** `diskd.c` (disks and partitions), `fsd.c` (ext2), `zenixfsd.c` (ZenixFS), `boot.c` (starts init),
  `init.c` (logins on the consoles), `msgpingd.c` (the message benchmark's partner). Other servers: `fatd`, `ffsd`,
  `pfs3d`, `exfatd`, `iso9660d` (filesystems), `nfscd` (in `net/nfs/`), `sndd` (sound), `usbd` (in `usb/`), `keyringd`,
  `wasabid`, `gfxcard` (loads a graphics card's driver), `socktestd` (tests).
- **The C library:** `libz.c`, `libz.h`, `usys.h` (system call wrappers), `socket.h` (the BSD socket calls, DESIGN D19), `crt0.S` (program start-up). Zenix's
  own small library, which every program built so far uses; the files it shares with the standard C library (DESIGN
  D27): `zshare.h`, `zmalloc.c` (the allocator), `zenv.c` (the environment), `zout.c` (the buffered output),
  `zerrtab.c` (the error texts), `zsig.c` (signals), `zpoll.c` (`poll`, `select`), `zsock.c` (sockets), `zhelp.c`
  (paths, directories, colours), `zpw.c` and `zpw.h` (the passwd and group parser; `pw.c` keeps the editing),
  `zpty.c` (pseudo-terminals: `posix_openpt`, `ptsname`, `openpty`, `setsid`; DESIGN D20 7.2);
  `socket.h` is the sockets' one header for both. `libctest.c`: the standard C library's test program
  (`/tests/libctest`, and its ZEX2 build `/tests/libctestpure`); `tuitest.c`: the text-UI library's (`ports/tui`,
  `/tests/tuitest`).
- **The standard C library is in `libc/`, not here (DESIGN D27, docs/d27-c-library.md):** `picolibc/` picolibc 1.8.10, only the files
  built (`sources.mk`, `picolibc.h`, its licences, README); `zenix/` Zenix's port (the system layer, the streams,
  the start and exit, `strerror`, `dprintf`, directories, the 64-bit division, termios, `posix_spawn` and the
  waits, users, `glob`, `regcomp`) and `zenix/include/` the headers with Zenix's numbers (also `pty.h` and the
  pseudo-terminal calls `stdlib.h` adds to picolibc's).
  Built into `build/libc.a` and `build/libc-pure.a`.
- **ZINE's cores (DESIGN D29, docs/d29-zine.md 16.1):** `user/zine/`: `hunk.c` (the hunk check and loader), `zvol.c` (the
  in-memory volume), `zplan.c` (the memory planner), `lvo.c`/`lvo.h` (the library offset names, made by
  `tools/zine-tables.py`), `amigaofs.h` (the structure offsets), `zcore.h` (what they share); plain C for `/bin/zine`,
  the blob and the PC.
- **The shell:** `sh.c`.
- **Commands:** one file per program, `NAME.c`, each with a manual page in `docs/man/NAME.txt`. The list:
  [commands.md](commands.md).
- **Cores of single programs, plain C that the PC tests build too:** `wget/` (wget's plan, DESIGN D21 step 7),
  `zpkg/` (the package manager's index, resolver and boot partition, DESIGN D22; `bootpart.c` finds the partition for `bootconf` too), `zinstall/` (the installer's, DESIGN D35: `table.c`
  what a disk holds and what may be done, fuzzed on the PC, `ffsw.c` a fresh FFS boot volume, `bootkeep.c`;
  `user/zinstall.c` is the dialogue).
- **Taken from other projects:** `miniz/` (for `gzip`) and `regex.c` (from CUtils), both MIT; `xfer/` (DESIGN D20 5:
  the Zmodem engine from CTerm, MIT, notice `xfer/LICENSE`, with Zenix's download rules in `rzrules.c`; for `rz`/`sz`,
  `rz.c`, which telnet starts by itself); `zine/msp/`: Motorola's M68060 Software Package and M68040 Floating Point
  Software Package (Motorola's licence, notice `zine/msp/NOTICE`; from the Linux kernel's tree) for ZINE's CPU support
  packages (`zine/zsp060.S`, `zsp040.S`, d29 16.14).

## display/: the desktops and their programs

Two desktops share one protocol: Zenix Desktop (zdesk, the classic chipset, DESIGN D38) and Zenith (graphics cards,
DESIGN D70). `proto.h` is the display protocol (frozen), `display.h` libdisplay's calls; the other headers at the top
(`keys.h`, `menutext.h`, `mousefile.h`, `screenfile.h`, `places.h`, `prefswin.h`, `imgload.h`) belong to the files of
the same name in `lib/`.

| Folder | What it is |
|---|---|
| `server/` | displayd, the display server, in two builds (classic and `displayd-zenith`): `displayd.c` the clients, the requests and the input, `win.c` the windows, regions, frames and kept copies, `draw.c` the blitter's and the CPU's drawing, `font.c` Topaz, the Unicode supplement and the desktop's font, `amifont.c` the AmigaOS bitmap font reader, `screen.c` a client's own screen (D55), `fb.c` chunky drawing for a card (D43), `deep.c` Zenith's 32-bit bitmap (D70), `hvslist.c` the Pi's video scaler (D63) |
| `lib/` | the client library `libdisplay.c`, linked into each client, and the small shared parts: the keys file (`keys.c`), menu text, the mouse and screen settings files, places, the preferences window, the picture loader (`imgload.c`), exact decimals (`zdec.c`, `zdecfn.c`: zenith-calc and Office), parts loaded on demand (`zpart.c`: the browser and Office) |
| `zdesk/` | Zenix Desktop's window manager: `zdesk.c` the windows, workspaces and keys, `bar.c` the bar, menus and blocks, `desk.c` the icons and About, `conf.c` the settings and themes (`rootfs/etc/zdesk/`) |
| `term/` | the terminal windows: `term.c` (zdesk's) and `zterm.c` (zenith-term, D70 stage 11), both over `model.c`, which builds the console's `kernel/term.c` into them unchanged |
| `files/`, `show/`, `prefs/`, `dlogin/`, `intro/` | Zenix Desktop's programs: the file view (D48), the picture viewer (D50), `mouseprefs` and `screenprefs` (D61, D62), the graphical login (D38 revision 3), the Zenix intro (D55) |
| `drv/` | `pidisplay.c`: what the Raspberry Pi's video scaler shows, for people and screenprefs (D63) |
| `img/` | the picture decoders (JPEG, PNG, BMP, IFF ILBM, GIF), each built as a program of its own, `/lib/img/NAME` (D70 stage 10); `jpeg68k.S` the 68k inner loops; `zpk.c` the themes' pack file |
| `ttf/` | the TrueType reader and rasteriser (D51), `ttf2font.c`, and the fonts shipped: the Go fonts (`gofont.LICENSE`) and `zenix-symbols.ttf` (`zenix-symbols.LICENSE`) |
| `zt/` | libzt, Zenith's kit (D70 8, D72): `zt.c` the widgets, windows and loop, `ztw.c` the table, segments, inline bar and canvas, `choose.c` the file chooser, `theme.c` the themes' reader, `ztsheet.c` the sheet grid (linked into the programs that show one), `libzt.exports` what `/lib/libzt.1` gives; `themes/`, `sample-themes/` and `fonts/` the themes and the classic font (made by `tools/mkthemes.py`, `mkwbthemes.py`, `mkclassicthemes.py`, `mkclassicfont.py`) |
| `zenith/` | Zenith's session (D70 10): `zenith.c` the window manager, `panel.c`, `desk.c`, `launch.c`, the clock and its calendar pop-up (`zclock.c`, `cal.c`, `calday.c`, `ics.c`, D73); `apps/` the launcher's entries |
| `settings/`, `edit/`, `zfiles/`, `zview/` | Zenith's settings (D70 stage 12), text editor (`edit/syntax/` its colour rules), file manager and picture viewer |
| `ztools/` | Zenith's small tools (D71, D88, D112), one file a program over the shared `zx.c`: calculator, monitor, screenshots, software, Markdown viewer, help, archives, network places (`connect.c`), PDF viewer (`pdf*.c`), Amiga Programs, the look; `zdefl.c` and `pngw.c` the 68k's deflate and PNG writer; `pix.c` and `pixel.c` the icon and font editor (D134, a package of its own) |
| `zmail/`, `zirc/`, `zcal/`, `zplayer/`, `ztransfer/` | Zenith Mail and Zenith IRC (D77), Calendar (D80), Player (D78), Transfer (D79); their protocol cores are in `net/` |
| `office/` | Zenith Office (D127), below |
| `dev/` | the developer's side (D74): `zdebug.c` (zenith-debug), `zenith-new` and its `template/`, `examples/` |
| `test/` | test clients: `dpytest.c`, `zltest.c`, `ztgallery.c`, `zenproof.c` |

**Zenix Desktop in detail (DESIGN D38):** `proto.h` (the display protocol, frozen), `display.h` (libdisplay's calls), `dblit.h` (a program's blits, D139; `lib/dblit.c`, linked by the programs that blit), `server/` (displayd: `displayd.c` the clients, the requests and the input, `win.c` the windows, regions, frames and kept copies, `draw.c` the blitter's and the CPU's drawing, `font.c` Topaz and the Unicode supplement and the desktop's font, `amifont.c` the AmigaOS bitmap font reader), `lib/libdisplay.c` (the client library, linked into each client), `test/dpytest.c` (the test client), `zdesk/` (the window manager: `zdesk.c` the windows, workspaces and keys, `bar.c` the bar, menus and blocks, `desk.c` the icons and About, `conf.c` the settings and themes), `term/` (the terminal window: `term.c`, and `model.c`, which builds the console's `kernel/term.c` into it unchanged). Its settings and themes: `rootfs/etc/zdesk/`.

**`display/office/`, Zenith Office (DESIGN D127, docs/d127-office.md "As built"):** the core each program links what it uses of: `fx.h` (all its calls), `fxcomp.c` (formulas to byte code and back), `fxeval.c` (the machine), `fxfn.c` (the functions), `recalc.c` (who reads whom, what is computed when), `book.c` (sheets, cells, undo), `numfmt.c` (numbers and dates as text), `filter.c` (rows not shown, filters), `chart.c` (what a document keeps of a chart), `iff.c`, `bookio.c` (the documents, CSV); `sheet.c`, the program zenith-sheet; its part `/usr/lib/zenith-office/pdf`: `print.c` (a sheet on pages), `pdfw.c` (PDF written); its part `/usr/lib/zenith-office/files` (`zdoc.h`): `xlsx.c`, `ods.c` (Excel's and LibreOffice's files read and written), `zdoc.c` (what they share: the zip file, an XML reader, other programs' formulas, what is left out) with Ahiru's zip reader; its part `/usr/lib/zenith-office/filter`: `filtui.c` (a filter's question); its part `/usr/lib/zenith-office/chart` (`chart.h`): `chdraw.c` (charts drawn, on screen and paper), `chedit.c` (made and moved), `chartui.c` (their window); its part `/usr/lib/zenith-office/functions` (`fxmore.def`, the list; `fxmore.h`, `fxin.h`): `fxmore.c` (how they count), `fxfin.c` (money and days), `fxstat.c` (statistics), `fxeng.c` (mathematics, bases, units). `budget.c`, the program zenith-budget, with `bgt.c` (its document: accounts, categories, transactions, budgets, recurring items, rules, undo, `FORM ZBGT`), `bgtcsv.c` (a bank's statement read, CSV written) and its part `/usr/lib/zenith-office/budget` (`bgtout.h`): `bgtout.c` (a month or a year built as a book of Sheet's, written by Sheet's parts). Shared with other programs: `display/lib/zdec.c`, `zdecfn.c` (exact decimals: zenith-calc too), `display/lib/zpart.c` (parts loaded on demand: zenith-web too), `display/zt/ztsheet.c` (the sheet grid, linked into the programs that show one). Zenith Base: `zdb.c` (a store of pages: cache, journal, counted B+trees), `zbase.c` (tables, records, indexes, queries, totals, CSV), `base.c` (the program), `basex.c` (its part `/usr/lib/zenith-office/sheets`).

The browser's front end is not here but with its engine: `ports/netsurf/zenix/`.

## card/, usb/: drivers outside the kernel's own folder

| Folder | What it is |
|---|---|
| `card/` | the graphics card drivers (DESIGN D65, docs/d65-native-rtg.md), kernel modules in `/lib/card/`: `cirrus.c` (the Picasso II and II+), `vc4.c` (the Raspberry Pi 4's VideoCore under Emu68), `con.c` and `con.h` (the consoles on a card, linked into every driver), `start.S` |
| `usb/` | usbd, the USB server (DESIGN D46, docs/d46-usb.md): `usbd.c` the server, `core.c` the root ports, enumeration and USB sticks, `xhci-core.c` and `xhci.h` the CM4's xHCI controller, `usbproto.h` its protocol |

## net/: the network (DESIGN D19, docs/d19-network.md)

| Folder | What it is |
|---|---|
| `lwip/` | lwIP 2.2.1 (BSD-3, `COPYING`): only the files netd builds or tests, unchanged but for the local patches in `lwip/patches/`; `lwip/README` names the version, the files and the patches |
| `port/` | Zenix's port of lwIP: `lwipopts.h` (the configuration), `arch/cc.h`, the counted heap and the limits set by the machine (`port.c`), ChaCha20 and the SipHash ISNs (`rand.c`), the checksum and the copy in 68020 assembler (`m68k.S`), stand-in C headers for the Zenix build (`shim/`) |
| `drv/` | the network's drivers, user processes netd starts as `/sbin/net/NAME` (`drv.h`: what they share): `a2065.c` (the Commodore A2065, polled), `genet.c` (the CM4's Ethernet under Emu68, polled; the chip and its PHY in `genet-core.c` and `genet.h`, shared with the PC test against a model of the chip, `tools/genet-model.h`), `ne2000.c` (an NE2000 PC Card in the A600/A1200's slot, polled; the slot, the CIS and the chips in `ne2000-core.c` and `ne2000.h`, shared with the PC test against a model, `tools/ne2000-model.h`), `plipbox.c` (a plipbox on the parallel port, polled; the line protocol in `plipbox-core.c` and `plipbox.h`, shared with the PC test against a model of the box, `tools/plipbox-model.h`), `fake.c` (the driver protocol's test driver, test images only) |
| `telnet/` | telnet's core (DESIGN D20): the protocol with RFC 1143's options (`proto.c`), the BBS and Unix stream filter (`filter.c`), the key translation (`keys.c`), the CP437 tables (`cp437.c`); `telnet.h` is its interface; plain C with no system call, shared by `user/telnet.c` and the PC tests (`tools/host/telnet-test.sh`) |
| `ssh/` | ssh's core (DESIGN D21 4): the transport with strict key exchange, the packets, the logins, the session channel, OpenSSH's key files, known_hosts, the config subset and the text cleaner; `ssh.h` is its interface; no system calls, shared by `user/ssh.c`, `user/ssh-keygen.c` and the PC tests |
| `netd/` | netd's core: sockets, SLIP and loopback, names, the configuration files, the limits (`netd.h` is its interface); plain C with no system call, so netd's main program and the PC tests use the same files. `main.c` is netd's main program on Zenix (`/sbin/netd`): the operating system layer and the message loop |
| `http/` | HTTP/1.1's client core (DESIGN D21 step 7, D22): URLs, requests, the response parser, chunked bodies, redirects and resume (`http.c`, `http.h`); no system calls, shared by wget, zpkg, the browser's fetcher and the PC tests |
| `sntp/` | the SNTP client's core (D21): the packets, the guard against a hostile reply, `/etc/sntp` (`sntp.c`, `sntpconf.c`) |
| `irc/` | irc's core (DESIGN D58, D77), shared by `user/irc.c` and zenith-irc: the protocol, the windows and the text cleaner (`irc.c`), the paced send queue and the connection's states (`ircnet.c`) |
| `mail/` | mail's core (DESIGN D59), shared by `user/mail.c` and zenith-mail: MIME, charsets, HTML made text and dates (`mime.c`), IMAP, POP3 and SMTP (`proto.c`), a message written (`compose.c`) |
| `fx/` | the file-transfer cores (DESIGN D79), shared by `ftp`, `sftp` and zenith-transfer: FTP and FTPS (`ftp.c`), SFTP over ssh's channel (`sftp.c`), the listings (`list.c`) |
| `cal/` | calsync's core (the calendar's sync): CalDAV and its XML (`dav.c`), iCalendar (`ical.c`), the sync's rules (`sync.c`) |
| `nfs/` | the NFSv3 client's core (`nfscd` is its server process): ONC RPC (`rpc.c`), the calls (`proto.c`, `ops.c`, `write.c`), the handle table (`table.c`) |
| `wasabi/` | wasabid's core (the remote-control daemon, off as shipped): the protocol and the key (`core.c`, `pure.c`), TLS 1.3's glue (`tlsio.c`), files, runs, the desktop, the screen and the machine's facts (`files.c`, `run.c`, `desk.c`, `screen.c`, `info.c`) |

## crypto/: the crypto library (DESIGN D21, docs/d21-crypto-ssh-https.md)

| Folder | What it is |
|---|---|
| `bearssl/` | BearSSL at 7bea48e (MIT): only the files used, unchanged (`README`): TLS 1.2, X.509, RSA, ECDSA, AES, SHA-2, ChaCha20, Poly1305, X25519 |
| `monocypher/` | Monocypher at f5f0a19 (CC0 chosen): Ed25519, ChaCha20, Poly1305, X25519 |
| `openssh/` | OpenSSH's `blowfish.c` and `bcrypt_pbkdf.c` (key passphrases), unchanged, with two shim headers |
| `zc/` | Zenix's own: wiping, the random generator, X25519 with the all-zero check, ssh's packet framing and key derivation, the signature file, the X.509 wrapper and trust anchors |

The Makefile builds them into `build/libcrypto.a` (and a pure copy for `ssh`), linked with `--gc-sections` into
`cryptotest`, `ssh` and `ssh-keygen`.

## ports/: from elsewhere, with Zenix's layer (DESIGN D27 section 9)

One folder each: `upstream/` the other project's files, pinned to one commit and never changed (refreshed by a
script in `tools/`), its licence with them; `zenix/` Zenix's own layer beside them (GPL-2.0-only); a `README` naming
the source, the commit, what the layer does and how to update.

| Folder | What it is |
|---|---|
| `tui/` | the text-UI library (roadmap block 3): tui.library (MIT, AmigaLibs), `upstream/` from `tools/tui-vendor.sh`; `zenix/core.c` compiles upstream's `core.c` unchanged with its terminal half given over termios, `poll` and `TIOCGWINSZ`, `zenix/glue.c` the old `tui_*` names, `zenix/sigfd.c` the descriptors behind `TuiWait`'s extra signals (none; `ports/common` gives a program's own), `zenix/include/` the AmigaOS names over the C library. Built into `build/libtui.a`; its test program is `user/tuitest.c` (`/tests/tuitest`, `tools/tui-test.sh`). `README` has the rest |
| `common/` | the AmigaOS layer of the ported terminal programs (Sumi, Maki, Markdown), one for the three: `include/amigados.h` and the AmigaOS header names upstream includes, `dos.c` (files, locks, dates, protection bits, packets, the reply ports' signals for the text-UI library's wait) over the C library, compiled once per program with the settings names it maps; `ports/common/README` has the choices |
| `sumi/` | Sumi, a text editor (roadmap block 3, MIT, TextTools), `/bin/sumi`: `upstream/` from `tools/texttools-vendor.sh`, compiled unchanged over `ports/common`; linked with `libtui-pure.a` and `libc-pure.a` as a program with shared code; `ports/sumi/README` has the source, the commit, the choices and how to update |
| `maki/` | Maki, a pager (MIT, TextTools), `/bin/maki`: as Sumi (`ports/maki/README`) |
| `markdown/` | Markdown, a Markdown viewer and editor (MIT, TextTools), `/bin/markdown`: as Sumi (`ports/markdown/README`) |
| `ahiru/` | Ahiru, a file manager (MIT, CFile), `/bin/ahiru`: as Sumi, over `ports/common` and the text-UI library; its LhA and LZX readers are Zenix's own (`user/arcread.c`, DESIGN D33) |
| `ctop/` | ctop, a btop-like monitor (MIT, CUtils), `/bin/ctop` |
| `lua/` | Lua 5.4.9 (MIT), `/bin/lua` (DESIGN D52) |
| `pdpmake/` | pdpmake 2.0.4 (public domain, the Unlicense), `/bin/make` (DESIGN D52) |
| `tcc/` | TinyCC (LGPL-2.1) with a 68k back end of Zenix's own in `zenix/`, `/bin/tcc` (DESIGN D52) |
| `scummvm/` | Zenix's part of ScummVM 2.5.1 (DESIGN D140): its backend in `zenix/`, a patch, the tables of its sound chip; ScummVM itself is fetched at build time and is not here |
| `frotz/` | Frotz 2.55 (GPL-2.0-or-later), the Z-machine interpreter, `/bin/frotz`, with one public-domain story in `stories/` (games package) |
| `bsdgames/` | twelve games from NetBSD 10.2 (BSD), in the games package |
| `netsurf/` | NetSurf 3.11 and its libraries (GPL-2.0, MIT) with QuickJS-ng (MIT): the engine of `zenith-web` (DESIGN D82); `zenix/` is the Zenith front end, `patches/` what the build copy is changed by, `gen/` the files upstream's generators write, `netsurf.mk` its part of the Makefile |

Every imported work, its version and its licence: the table in [README.md](../README.md), "Licence".

## games/, remote/, zenixfs/

| Folder | What it is |
|---|---|
| `games/` | Zenix's own for the games package: `gridrun.lua` (a light-cycle duel, in Lua), `fortunes` (fortune's lines) and `words` (hangman's), all written for Zenix |
| `remote/` | zenith-render, the render server of the browser's external rendering (DESIGN D119 and D124, docs/d119-remote-render.md): a Go program for a PC, which draws pages with a headless Firefox and sends the picture to `zenith-web-remote`; not part of the Zenix image |
| `zenixfs/` | ZenixFS (DESIGN D34): `zenixfs.c` and `zenixfs.h` the library that both the server `user/zenixfsd.c` and the PC's tools build, `host/` its disk on the PC, `tools/` the PC's tools (`zenixfs-tool`, `zenixfs-fuse`, `zenixfs-carve`), `tests/` |

## tools/: building and testing

| What | Files |
|---|---|
| The gate | `check.sh` (`make check`: every test, a table at the end) |
| Images | `mkzexe.py` (ELF to ZEXE), `mkadf.py`, `mkroot.sh`, `mkdisk.py`, `mkrdb.py`, `mkmbr.py`, `mkcard.py`, `mkdualcard.sh` (the dual-boot SD card), `write-card.sh` (writes a card safely), `mkcardpkg.sh` (the card package), `mkdom.sh` (the DoM image), `write-root.sh` and `cardroot.py` (a new root onto the dual card's partition 3, the user's settings carried) |
| The emulator rig | `fsuae_conf.py` (writes a configuration), `run-test.sh`, `serial-tap.py` (types a script into the serial port and waits for answers), `shot.py` (screenshots) |
| Emulator tests | `*-test.sh` and the scripts they type, in `tools/tests/` |
| Host tests | `host/` (the disk and ext2 servers built for the PC; the network's tests, `host/net-test.sh`: lwIP's unit tests, netd on the PC against `zenix-slirp`, the fuzzer; `host/zine-test.sh`: ZINE's cores, their tables against the RKRM text (`zine-tables.py`) and their fuzzers), `*-test.c` (drivers against software models of the hardware) |
| The PC's end of the SLIP line | `host/zenix-slirp/` (`zenix-slirp`: SLIP to libslirp, no root; needs libslirp and GLib); `slip-test.sh` and `slip-host.py` (Zenix in FS-UAE on the line, the PC's test servers; `eth-test.sh` uses the same servers behind FS-UAE's A2065) |
| Rules | `docs-check.sh` (the documentation stays in step with the code), `check-68020-60.sh` (no instruction a 68060 lacks) |
