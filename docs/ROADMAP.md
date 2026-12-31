# Zenix: vision, principles and plan

Written 2026-10-22, last checked against the code 2026-12-28. This is the one place for the long-term picture and
the progress of the plan; DESIGN.md holds the numbered decisions, features.md what is built, README.md the short
state. Update them when something changes.

## Vision

A Unix-like operating system for real Amigas (68020 and up, no MMU needed) with the speed of AmigaOS and
the experience of Unix: a shell, pipes, a real filesystem, small programs that do one thing, and a desktop
built on the Amiga's own hardware (blitter, Copper, planar screens). Not Linux, not AmigaOS underneath.

## Principles (how we keep it clean)

1. **Small kernel, servers for everything else.** The kernel does scheduling, memory, messages and
   interrupts. Filesystems, the disk, the display, the network are servers behind named ports.
2. **One way to do a thing.** No parallel mechanisms. If a second way appears, one of them goes.
3. **The standard build contains only what the standard system uses.** Test and development aids (a RAM-disk
   image, benchmarks, test programs) are separate builds or separate files, never in the default image.
4. **Measure before optimising, and measure on real hardware.** Emulator timing is not CPU timing; numbers
   that matter are taken on the real A1200 and written down with the date.
5. **Nothing is done until it is tested.** Every feature has a test in the setup matrix (tools/matrix.sh) or a
   script next to it. Filesystem code is checked with the host's e2fsck.
6. **Real Amiga hardware is the ultimate target; the project's PiStorm A1200 is the first test machine (decided
   2026-10-23/24).** Zenix is tested first on the project's A1200 with a PiStorm32-lite and a CM4 running Emu68, booting from
   the SD card or a GoDRIVE 1200, because that is the machine at hand. But it is built for real Amigas: a 68020-68060 at
   real clock speeds, Gayle IDE/CF, SCSI, real floppies, chip and fast RAM as the boards have it. So: nothing in the base
   system may depend on Emu68 or the Pi (Pi hardware is reached by optional drivers/servers only); speed is judged on real
   68k CPUs (today: what a stock 14 MHz 68EC020 can do), not by Emu68's ~1000 MIPS, which hides slow code; the stock A1200 setups stay in the
   test matrix; booting works the normal Amiga way (floppy, or a hard disk/CF/SD through `zenixboot`), never a custom ROM.
7. **Write it down.** Findings go to the knowledge base, decisions to DESIGN.md, status to README.md.
8. **Unix experience:** standard names, standard behaviour (POSIX where it makes sense), `/` filesystem,
   text tools that pipe.
9. **AmigaOS speed:** messages pass pointers, no copies; one address space; the blitter and Copper do the
   drawing; chip and fast RAM are separate pools.

## Now (2026-12-22)

All seven blocks of the plan are built (FS-UAE; much also on the partner's PiStorm A1200). Since December: the
desktop's browser (NetSurf + QuickJS, JavaScript loaded on demand D120, external rendering D119), Zenith's look and
per-program settings (D112), time server and daylight saving (D121), the Workbench 1.3 / 3.x / 4.x themes (D122).

Before 1.0: the partner's hardware session (the 1260: memory protection, data cache, speed; CD; graphics cards), a full
audit, then the partner's yes. Not finished: ZINE guest mode (D57); paused: the demo
rounds and the demo floppies. Smaller open items and found bugs are fixed next, as always. docs/decisions.md is the
record; the sections below are history.

## Now (2026-12-06)


Done since November: screen-mode settings (D62), the PiStorm display driver (D63), one-command one-restart updates (D22 amendment 3), colour (D64), native graphics-card drivers for the consoles and the desktop (D65). Release 2026120601.

Before 1.0: the partner's hardware session (docs/audit-2026-11-14-full.md, d63 section 12, d65 section 21, `bench mmu` on the 1260), then the partner's yes.

Approved and being built now, one at a time, in this order: UI scaling (configurable), USB writes, the debugger loaded on demand, D60 stage 7 (checked blitter and Copper), D57 ZINE guest mode. Paused: the ZINE demo rounds and the demo floppies. docs/decisions.md is the record; the sections below are history.

## Where we are (2026-10-24)

Phases 1, 3 (most of it) and 4 are built and verified in FS-UAE; phase 2 is done: Zenix runs on the project's A1200
(PiStorm32-lite, Emu68 1.1), booted from the SD card through a boot menu next to AmigaOS. The audit round is closed;
D10 (priorities) and D11 (service manager) are built.

## The text console behaves like Unix/Linux (decided 2026-10-23)
The text console has ten plain virtual consoles, switched with Amiga+F1..F10 (plain F-keys stay free for programs), each
with its own `login` prompt, like Linux's Alt+F1..F6. No bar, no Amiga+Return, no workspaces in the text console: those
are desktop features and come back in phase 5 with the display server. Done as a cleanup in audit batch E (it removes a
wrong turn; it also removes the root shell that Amiga+Return gave at the login prompt). **Done** (2026-10-23, branch
`fix-e`, verified in FS-UAE): `/dev/tty1`..`/dev/tty10`, a login on each (started when a console is first shown, as
Linux's autovt), the whole screen text (32 rows PAL, 25 NTSC), the serial hook 0x1d + digit; architecture.md section 11.

## Feature halt (2026-10-22)
The project halted all new features on 2026-10-22. Until it is lifted, work is only the fixes listed in
`audit-2026-10-22.md` (batches A-E), the tests that check them, documentation corrections and merging the branches
built before the halt. The phases below resume after that.
**Exception approved on 2026-10-23:** booting without a floppy - a small AmigaDOS boot partition whose
Startup-Sequence runs `zenixboot`, an Amiga program that loads the kernel from a file and takes over like the bootblock.
It works on any Amiga that boots from a hard disk, CF or SD card (the PiStorm's SD card through Emu68's driver).

Progress: **batch A (first-boot blockers) is done** (A7, a chip-only A1200 booting the RAM disk, fixed with the installer, 2026-11-01), with the approved first-boot diagnostics (A11 boot colours, A12 previous-boot
log); verified in FS-UAE, not yet on the A1200.
**Batch B (memory foundations) is done** - all seven items (B1-B7), 2026-10-23 on branch `fix-b`,
verified in FS-UAE (`tools/memtest.sh`, keyboard, job-control and matrix tests); not yet on the A1200.
**Batch C (filesystem and disk safety) is done** - C1-C10, 2026-10-23 on branch `fix-c`: verified on the host (`tools/ext2-host-test.sh`,
`tools/disk-host-test.sh`, `make -C zenixfs test`) and in FS-UAE (disk, mount, ZenixFS, ZenixFS-root, command, user and matrix tests);
not yet on the A1200.
**Batch D (permissions as documented) is done** - 2026-10-23 on branch `fix-d`: verified in FS-UAE (users and
ZenixFS-root tests) and on the host (ext2 and disk tests); not yet on the A1200.
**Batch E (correctness in daily use) is done** - 2026-10-23 on branch `fix-e`: the Linux-style consoles, the shell's
leaks and silent caps, the command fixes, the kernel items and errno numbers; verified in FS-UAE (users, keyboard,
matrix, command, job, log, diagnostics, memory, mount, ZenixFS and ZenixFS-root tests) and on the host; what is left
is listed at the end of the audit; not yet on the A1200.
**Batch F (stack guard, `ls`, the hardware hand-off note) is done** - 2026-10-23 on branch `fix-f`: the stack guard,
`ls` without a cap, and every item of the hardware hand-off note that applies (keyboard reset warning and handshakes,
IDE machine detection and timing, floppy write tail, gap, settle times, retries and disk change, clock, A3000 SCSI
timeouts); the floppy test is back in `make check`; verified in FS-UAE and on the host as the audit says per item; not
yet on the A1200.

**The minimum (asked 2026-11-04):** Zenix is made for a stock A1200 with 4 MB of fast RAM; a 2 MB chip-only A1200 is
best effort, not a target (not a hard limit; as lean as possible stays the rule).

## The order of work (approved 2026-10-25)
The phases below say *what*; this says *in which order*. When one item is done, the next starts at once. Real-hardware findings and problems found along the way are
fixed next, ahead of everything here ("fix things when we find them"). A focused audit closes every block; its findings
are fixed at once. Two independent design reviews for deep core changes, one for features.

**The real-world benchmark (asked 2026-11-04: "having the mounted Amiga partitions give a better real world value"):**
`time ls -laR /` on the A1200 with the 1260, the machine's AmigaOS partitions mounted (/mnt/dh0 PFS3 1 GB, /mnt/dh2
PFS3 8 GB), to /dev/null and on the screen, in the text console and in zdesk's term. First figures (release
2026110403, measured): /dev/null 4.36 s; text console 12.8 s; term 2 min 51.8 s. PiStorm (Emu68, not a real-Amiga speed), the fresh ZenixFS SD root without Amiga partitions, release 2026110404 (photos of 2026-11-04): /dev/null 0.08-0.12 s, text console 1.37 s, term 0.32 s (release 2026110403 on the old SD card: console 1.95 s, term 44.8 s). The text console draws at the end of each write (done 2026-11-07 in FS-UAE, d28-console-text.md section 21: all of a write's scrolls one move of the Copper's pointers, at most a screenful drawn, glyphs a long word per plane for four cells, no cell copied on a scroll; emulator figures there, e.g. `ls -laR /` on the stock A1200 with 4 MB of fast RAM 12.17 -> 9.61 s on the screen against 5.97 s to /dev/null); the A1200's figures are next.

**ZINE, open (2026-11-06):** the program's volume is named "ZINE", not after its folder as d29 5.6 says, so a demo that opens `<its disk's name>:data/...` fails. (2026-11-10, branch zine2: a volume name ZINE does not have is now taken as the program's folder when the path is there, d29 16.13; the volume itself is still named "ZINE".)

**ZINE, done (2026-11-11, branch zinetask, d29 16.16; approved 2026-11-11, docs/decisions.md):** a program's second process (dos CreateNewProc, Elude's sound
process) runs: ZINE switches the program's tasks as exec does, and audio.device plays CMD_WRITE (zine-top100-findings.md
"Round 6"). The Top 100's full rerun after rounds 5 and 6 is still to do.

**ZINE, done (2026-11-12, branch zine7, d29 16.17):** the keyboard and the mouse for programs that ask the OS (IDCMP,
console reads, input handlers, keyboard.device, gameport.device), gadtools.library and keymap.library, the screens'
depth order and intuition's View's Copper lists: The Juggler plays its movie, J and deeppan run (zine-top100-findings.md
"Round 7"). Not yet on a real machine.

**ZINE, built (2026-11-12, branch zine8, d29 16.18; not merged):** round 7's 68060 "regressions" explained (early
quits for want of an FPU, which round 5's AttnFlags fixed, counted as working before), lowlevel.library, the DOS list
and GetDeviceProc, CompareDates, user Copper lists, the ZINE block's unused end given to the program, a big plain
program's file not kept beside its hunks, a faster copy and RectFill (zine-top100-findings.md "Round 8").

**Screen modes and preferences (asked 2026-11-06, docs/decisions.md):** the desktop's PAL hires / hires interlaced (NTSC detected), switched live; then preference programs with Test/Use/Save/Cancel for the screen mode, fonts, colours, for the desktop and the text console; the console's live mode/font switch. Fonts: `/usr/share/fonts/amiga/` for AmigaOS bitmap fonts copied as they are (a reader for .font files), `/usr/share/fonts/truetype/` later, `~/.fonts/` per user (docs/decisions.md). **The reader and the desktop's font are built (branch fonts, 2026-11-07, d38-desktop.md "Fonts"):** `font NAME SIZE` in `/etc/zdesk/screen`, read by displayd at its start, for titles, the bar, menus and labels (terminals keep the 8 x 8); **The preference programs are built (branch prefs, done 2026-11-07 in FS-UAE, d38-desktop.md "Preferences", d28-console-text.md 22):** `deskprefs` (the desktop's mode, font and colours, the font changed live by `DPY_FONT_SET`) and `conprefs` (the console's colours and Unicode font), Test/Use/Save/Cancel each checked by `tools/screenprefs-test.sh` (then `prefs-test.sh`); the console's interlaced mode (`CON_MODE`, conprefs' mode line, `/etc/console`'s `mode`) built 2026-11-12 in FS-UAE (branch pubprep, D28 22); next: `~/.fonts/`, the console's fixed-width fonts.

**Test debt (2026-11-06, paid 2026-11-07):** mounttest failed on main (42 of 123 checks, D26 links across mounts and F13 reads through mounts) because root-mount.img had 1 free block left and the tests make about 13 (mount points and files in / and /tmp): "no space left on device". The image now leaves out what it does not use (`LEAN=1` in tools/mkroot.sh: no /etc/zdesk, as there is no desktop on it, and a one-block /lost+found instead of mke2fs's twelve): 26 blocks free, mounttest passes all 123, and it refuses to run below 16 free with a message saying why. lineedit-test's "prompt drawn once" check counted the history suggestion of a later step (the "p" of the es step's `pwd` shows the rest of `printf 'qz-%s\n' ok`, grey on the screen, colourless on the serial copy): not a redraw; the count is now taken in the printf step only.

**Test debt (2026-11-07, paid 2026-11-12, branch pubprep):** libc-size: "hello without streams (oputs)" was 3,008 bytes against its 2,800 budget: zout's write-error message (6544a37, 2026-11-04) brought in `zstrerror` and its table of 62 pointers (372 bytes and 62 relocations); **paid:** the table is one string and a list of bytes now (2,476 bytes, in every program that names an error). colour-test "scrolled back a page": termtest's grab outlasted the script's 8 s, so q and the next typed command came in one read and the command was lost; **paid:** the script waits for termtest's "grabbed", and termtest reads keys one at a time. cu-test "keys typed in cu reach the serial port": the kernel's "serial: nothing received for 10 s" note is said at the end of the first console line after 10 s without input, which is the typed cu line, before cu opens the port; **paid:** the test leaves the kernel's own serial notes out (while a program owns the port none can come). zup-host-test's 3 "split" checks: the test's old install left out a family's own folders under /usr (the desktop's font folders); **paid.** ZINE on a 68040/68060 (2026-11-11, FS-UAE 68060): FPU demos using instructions the 040/060 leave to software crashed with line F; **done 2026-11-11 (branch zine4, d29 16.14):** Motorola's 68060 and 68040 packages emulate them for the session (verified in FS-UAE's 68040 and 68060 with FPUs; not yet on the Apollo 1260). The DD demo floppy was 512 bytes over (2026-11-11); **paid:** 67 KB free, nothing removed (d25 section 10, "Room again"). The console's screen-mode switch (CON_MODE) was 300-800 bytes of kernel room short; **built** (d28 22): the room came from fsd's printf at -Os, the kernel 76 bytes larger with it (1,424 bytes left on the mount tests' floppy, 800 kept).

**Real-hardware findings waiting (the A1200 with the 1260, 2026-11-04), fixed next:** the 040/060 data cache on for fast
RAM through the transparent translation registers, chip RAM uncached (done 2026-11-04, D37: 4.23 s -> 0.95 s on the 1260; boot log was: "data cache off"; `ls -laR /` of 506
lines took 4.26 s, 9.64 s on the screen with the serial cable in: measured; built on branch cache 2026-11-04, DESIGN
D37, docs/d37-data-cache.md: not yet on the 1260); the serial console drops input on long
lines and Zmodem through it stalls at 3 KB; once anything was typed over serial the console's serial copy waits for the 115200-baud port and caps the screen at about 11.5 KB/s (`ls -laR /` on the screen 3.2 s, 0.95 s to /dev/null, the 1260): a cable that stops listening must not slow the screen, and root needs a command to switch the copy off (done 2026-11-04 in FS-UAE, d28-console-text.md section 20: the copy waits only while a byte was received in the last 10 s, `conmirror off` stops it; a terminal that keeps typing on the cable still holds the screen to the port, on purpose: it is listening); netd should start a card it finds with DHCP without /etc/network/interfaces (done 2026-11-05 in FS-UAE: D19 6.3's card probe, the demo floppy's network with it, demo-test n);
the installer asks for a package server; `zpkg -Sl` lines within 80 columns, "newer/older installed", zenix-tests and
zpkg-new kept out of a user's list (done 2026-11-05: --all shows them, man zpkg); halt, poweroff and shutdown (done 2026-11-04); ZINE: dos.library Execute (done 2026-11-04: answered as done, the command named; d29 16.7); zdesk: dragging a window tears and flickers on the A1200 (asked 2026-11-05, the demo floppy: the moved window's contents shown at two places mid-move, "drag whole"): move at most once a frame, the copy timed to the beam (after the raster passes, or in the vertical blank) in the blitter's safe direction, so every frame shows the window whole at one place, as Workbench's outline drag never tears (done 2026-11-05 in FS-UAE: drawn off the screen, shown timed to the beam, d38-desktop.md; with it the text-UI programs follow a terminal window's resize); (future, 2026-11-05) window dragging is slow on the A1200 even tear-free: move the dragged window with the custom chips instead of copying it - AGA dual playfield (the window in playfield 2, placed by pointers, BPLCON1 and the Copper, zero blits a frame, one blit on drop), outline drag as the fallback and perhaps the default (asked 2026-11-06: "painfully slow and I can not go public like that"; done 2026-11-06 in FS-UAE: d38-desktop.md "Dragging with the chips", the outline and the drawn-off-screen drag the fallbacks);  and /bin/zpkg-new is newer, say "run zpkg-new -Syu" (asked 2026-11-04: the old zpkg only said BOOT could not be checked; done 2026-11-05, sysupdate-test m); ZINE: a write to any path kept in memory for the session (done 2026-11-05, d29 16.9); Latex's Ltx-Snigelsaft plays with its SID music on the A1200 (asked 2026-11-04, release 2026110407: RAM: files, Assign, playsid.library loaded from RAM:, d29 16.8); done 2026-11-04 in FS-UAE with a library of ZINE's own: RAM: files, Assign, libraries from LIBS:, DeleteFile, audio.device's channels, d29 16.8; the demo itself still to run on the A1200) and Peek's packets to its overlay handle (done 2026-11-04, runs in FS-UAE); Tab completion lists whole paths (done 2026-11-05: the last part only, as bash); zine from a term window on the desktop (asked 2026-11-04; refused for now: ZINE's way back restores the text display, not displayd's, a D38 change; meanwhile a text console, d29 16.7); the installer's manual layout: any existing partition chosen as start-up, root or /home, each kept or formatted (asked 2026-11-04; the PiStorm card with FAT32, a 0x76 holding BOOT and Share, ext2 root, ext2 home: today it is not recognised); the plipbox at 47 KB/s on the 1260 (looked at 2026-11-05 on the model, d39 7 and 13: no wait between frames there; plipbox's "114 KB/s" is a two-way UDP echo; a received byte takes one CIA access fewer, 11.1 -> 9.0 ms a frame; the driver's end-of-run figures tell the next run where the time goes); diskd's note about the RDB chain on the installed card (with the installer helper).

1. **Foundations finished (the week of 2026-10-26):** D13 shared code; the shell's memory fix; the colour console;
   the self-updates. Audit.
2. **Zenix reaches the world** (done in FS-UAE 2026-10-29, closing audit docs/audit-2026-10-29-block2.md; the real A1200 checks are a weekend's checklist; reported 2026-11-03: telnet to a BBS with downloads works on the real A1200): signals and `select`/`poll`; the network (the CM4's Ethernet driver, TCP/IP as a
   server, DHCP, DNS); `ping`, `telnet` (made for BBSes, daily use: ANSI colours, the PC character set and Amiga
   fonts, the BBS window size, downloads), `wget`, an NFS client; a Wasabi-like remote control (early: it lets the A1200
   be tested remotely); **one small crypto library** (asked 2026-10-26: "I need to be able to SSH into my Linux machine,
   properly"): modern, small and constant-time, e.g. BearSSL (MIT) for TLS and Dropbear's client (MIT) for SSH, with
   Ed25519/X25519/ChaCha20 (fast without an FPU or AES hardware) and a real random source; it also signs `zpkg`'s
   packages; then `ssh` (a proper client, keys, known hosts) and HTTPS for `wget`; `zpkg` with its repository on a
   NAS. A security audit. Then (postponed on 2026-10-28; its desktop edition approved 2026-11-04, block 5) **the Zenix demo floppy**
   (asked 2026-10-25, in the spirit of the 1999 QNX demo disk): one 880 KB Amiga floppy that boots into Zenix with the
   network, `telnet` and a web-page fetcher, to hand to anyone; a second edition with the desktop in block 5. The model (asked 2026-10-26): KolibriOS, a
   desktop, network and programs on one 1.44 MB floppy; as there, the programs are packed on the disk and unpacked
   when they start, which is what makes a desktop edition fit 880 KB.
3. **A terminal you can live in** (done in FS-UAE 2026-10-30, closing audit docs/audit-2026-10-30-block3.md; the public pre-release waits for approval; the LHA/LZX rewrite is built, docs/d33-archives.md): a fuller C library (picolibc, newlib's descendant: D27; steps 0-4 built 2026-10-29); D13 stage 2 (shared libraries) decided; the text-UI
   library (ported 2026-10-29: ports/tui), then Sumi, Maki and Markdown (ported 2026-10-29: ports/sumi, ports/maki, ports/markdown) and `zc`; UTF-8 in the console (D28 steps 1-6 built 2026-10-29, branch utf8); PC (CP437) and other bitmap fonts for the console
   (the PC set comes earlier, with telnet); (asked 2026-10-26) the Ahiru file manager and `ctop` ported (ported 2026-10-30: ports/ahiru, ports/ctop). (Postponed 2026-10-29, "can wait":
   the tracker music player, the IRC client and the e-mail client; later, unscheduled. Lifted 2026-11-17 for all three; the tracker
   player built on branch tracker the same day, D56: docs/d56-tracker-player.md; the IRC client on branch irc the same day, D58: docs/d58-irc.md; the e-mail client on branch mail the same day, D59: docs/d59-mail.md.) Audit; then a first public pre-release (0.1) (asked 2026-11-03: not before a desktop, see block 5),
   once approved.
3½. **Amiga demos on Zenix: ZINE** (steps 1-3 merged 2026-10-31: four demos run in FS-UAE, d29 16.3; on the real PiStorm A1200 demos run with their sound, reported 2026-11-03; the Top 100's third round on branch zine2, 2026-11-10: d29 16.13, docs/zine-top100-findings.md "Round 3", its full rerun still to do) (`zine PROGRAM`, or the program's name) (approved 2026-10-29: "I would like to be able to watch an Amiga demo in
   Zenix. That would be amazing. So yes, please move it up"): a design note first (reviewed twice: it hands the whole
   machine over and takes it back), then built: run an AmigaOS executable with `zine PROGRAM` or by its name (no disk images for now: 2026-10-30), Zenix saves its
   state and steps aside, the demo has the hardware and chip RAM, and Zenix comes back when it ends, as demos return
   to Workbench. Demos on the bare hardware first; demos that need AmigaOS's libraries later. Starts when block 3's
   audit is done. The idea's notes: docs/future-ideas.md "Amiga demos on Zenix".
4. **The Amiga world:** FAT (built 2026-10-31 in FS-UAE: docs/d30-fat.md, `/sbin/fatd`), FFS/OFS (built 2026-10-31 on branch ffs, FS-UAE: docs/d31-ffs.md, `/sbin/ffsd`), PFS3 read-only (built 2026-10-31 on branch pfs3, FS-UAE and against AmigaOS's own volumes: docs/d32-pfs3.md, `/sbin/pfs3d`); LhA/LZX unpacking (built 2026-11-01 on branch lha, FS-UAE: docs/d33-archives.md, `unlha`, `unlzx`, the clean rewrite that settles the public-release blocker); ZenixFS as the root on real hardware (built 2026-11-01 on branch zroot, FS-UAE and the host: docs/d34-zenixfs-root.md; the real A1200's trial is still to be decided, its steps in the note); the
   installer (built 2026-11-03 on branch install, FS-UAE and the host: docs/d35-installer.md; run on the real A1200 2026-11-03/04, not yet from the floppies); (asked 2026-11-03: "do the FA411 driver after the installer") a PCMCIA NE2000 network driver for the
   a Netgear FA411 in the A1200's side slot (`/sbin/net/ne2000`, D19's driver protocol), so the A1200 with the 1260
   reaches the network (built 2026-11-03 on branch ne2000, the PC against a model and FS-UAE's refusals: docs/d36-pcmcia-ne2000.md; run on the A1200 with the 1260 on 2026-11-04, its section 8); (asked 2026-11-04: "Maybe we can get it on also while we wait?") the plipbox on the parallel port (`/sbin/net/plipbox`, built 2026-11-04 on branch plip, the PC against a model of the box: docs/d39-plipbox.md; run on the A1200 with the 1260 on 2026-11-04, its section 13). Audit, with the filesystems fuzzed against damaged disks.
5. **The desktop** (asked 2026-11-03: "I want a desktop before a public release ... starting with a small minimal desktop
   with floating windows. Something classic but modern."): first a design note with a few looks to choose from (pictures,
   a look is picked; written 2026-11-04: docs/d38-desktop.md, four looks in docs/desktop-looks/), then **a minimal desktop with floating windows** as the first step, and the first public pre-release
   after it. (asked 2026-11-03: "it's a Unix-like system. Several desktop choices are expected.") So the display
   server and the desktop are separate programs, as X11 and Wayland's compositors keep them: a documented protocol, and the
   window manager / desktop a program of its own that can be swapped; the floating desktop is the first, an i3-style
   tiling one a second choice, others possible. Then the rest: the display server; a terminal window, workspaces with the i3-style bar, the mouse; the file view,
   viewers, preferences; TrueType fonts (asked 2026-10-26; rendered once per size into bitmap fonts and cached, so a
   68020 without an FPU pays only once; also usable by the console). **The demo floppy's desktop edition** (2026-11-04: "We have a desktop. Now can we have a demo disk that boots into the desktop? ONE adf. With ahiru, Sumi,
   ctop, preferably."; docs/d25-demo-floppy.md revision 3, Part 1: one DD ADF, the whole disk unpacked into memory at
   boot, for the minimum's 4 MB of fast RAM) comes **next in block 5, after the desktop's real-hardware findings**,
   ahead of the file view, viewers, preferences and TrueType, in its section 10's order (the box, the stage 2 loader,
   `make demo`, the session, the keyboard, the network found by itself, `demo-test.sh`, the project's A1200). The leftovers built 2026-11-13 in FS-UAE: the file view `files` (docs/d48-fileview.md), the picture viewer `show` (IFF ILBM incl. HAM and GIF, docs/d50-viewers.md) and TrueType fonts (`ttf2font`, cached as Amiga bitmap fonts, docs/d51-truetype.md); none run on real hardware yet. Audit.
6. **Sound and hardware:** a Paula server, `play`, a MOD player (done in FS-UAE 2026-11-12 on branch sound:
   docs/d40-sound.md, `/sbin/sndd`, `play`, `modplay`; not heard, not yet on the A1200, where the halves' length is to
   be measured against a floppy's track reads); optional memory protection on CPUs with an MMU (built in FS-UAE 2026-11-12 on branch mmu: docs/d41-memory-protection.md,
   on by default since 2026-11-17 where the CPU is known to have an MMU (the partner's order of 2026-11-17, d41 section 19: every CPU model tested in FS-UAE and Amiberry), `zenixboot MMU=OFF`; not yet on a real 68030/040/060, the 1260's first run is its section 18; since then full protection, every server confined: docs/d60-full-protection.md, stages 0-6 built in FS-UAE and Amiberry 2026-11-22/24, its cost judged on the 1260 next, d60 section 23.4); USB (built 2026-11-12/13 on branch usb against a model of the CM4's xHCI and a stick: docs/d46-usb.md, `/sbin/usbd`, one stick read-only as `usb0`, the partner's answers: "USB sticks mostly", one socket; then exFAT read-only, docs/d47-exfat.md, `/sbin/exfatd`, and FAT read-only on sticks; never on a real PiStorm, d46 section 6.2 is the first run), RTG (built in FS-UAE 2026-11-12 on branch rtg against a pretend card: docs/d43-rtg.md, `zenixboot RTG`, the desktop on the screen Picasso96 left; never on a real card, the PiStorm's first run is its section 11), faster IDE (done in FS-UAE 2026-11-12 on branch ide: docs/d42-faster-ide.md, long moves, read-ahead and
   whole-block runs in the filesystems; not yet on the 1260, its section 6 says what to measure),
   CD (built in FS-UAE 2026-11-12 on branch cd: docs/d44-cd.md, an ATAPI drive on the IDE port as `cd0`,
   `/sbin/iso9660d` with Rock Ridge and Joliet; never with a real drive, its section 9 says what to check). Audit (done 2026-11-12: docs/audit-2026-11-12-block6.md; its size savings built as D45, docs/d45-boot-memory.md).
7. **Zenix builds itself, and fun:** assembler, C compiler, `make`, debugger, Lua; games and demos on Zenix. A full
   audit of the whole system, then release 1.0 once approved. (The plan, 2026-11-13: docs/d52-self-hosting.md,
   in the order Lua, `make`, our own linker, the assembler, the C compiler, the debugger, the fun; the partner's
   answers 2026-11-13 in docs/decisions.md. Built in FS-UAE 2026-11-13/14: Lua, `make` (pdpmake), `#!` scripts
   (D53), the linker `zld`, the assembler `zas`, the C compiler `tcc` with our own 68k back end, the debugger `zdb`
   (D54) and programs up to 16 MB; the `devel` package. Next: the fun, then the audit.)

## Versions and updates (approved 2026-10-25)
- **Every part is a package with its own version** (the kernel, `sh`, `awk`, a driver ...); `zpkg -Syu` fetches what
  is new, a fix to one program waits for nothing else.
- **"base" moves as one:** the kernel, the built-in servers, `init` and the C library share system-call and message
  numbers, so they are one package group with one version, always updated together.
- **Rolling, in two channels:** *testing* (every version that passes `make check`; the project's A1200) and *stable* (a
  version that has been in daily use a while without trouble: "beta until daily driven").
- **Dated snapshots** for installing and for release notes ("Zenix 2026.11"), not "version 2" that everyone waits for.
- **Always a way back:** an update keeps the previous version, and the boot menu can start it.
- Everything is 0.x with beta numbers until a release is called 1.0.
The self-updates design (DESIGN, the week of 2026-10-26) and `zpkg` are built on this.

## The plan, in phases (reordered 2026-10-22: a terminal to live in comes before ZenixFS and the desktop)

**Phase 1 - Disk tools** (done, verified in FS-UAE). `fdisk` (the RDB partition table), `mkfs.ext2`, `fsck.ext2`, `df`, `sync`; the disk
server refuses raw access to mounted devices. Tested against scratch disks in the emulator and checked with the
host's `e2fsck`.

**Phase 2 - First real hardware.** Boot from the Gotek/GoDrive with the RAM-disk test image; measure the CPU
side (benchmark); fix what real hardware shows. (The project's A1200 is a PiStorm with an SD card and no IDE disk,
so this uses `zenix-ram.adf` until an SD driver exists.)

**Phase 3 - A terminal you can live in** (mostly built; what is left is in features.md and limits.md). Before
any desktop:
- *Shell:* history, line editing, tab completion, variables and the environment, scripting (`if`, `for`,
  `while`, functions), globbing, aliases, job control, `2>` and here-documents, a profile file. Lessons from
  the csh project (best of bash, zsh and fish).
- *Terminal:* arrow, Home/End and function keys as standard escape codes, scrollback, text styles (bold,
  inverse, underline), colours (DESIGN D14: 16 on AGA, 8 on OCS/ECS with fast RAM), UTF-8 (DESIGN D28).
- *Users:* multi-user with the honest no-MMU limit (DESIGN.md D8): uids, permission checks in the filesystem server,
  `login`, `su`, `chown`, `/etc/passwd`.
- *C library and kernel:* full printf, stdio, `qsort`, `strtol`, time functions, `getenv`, signals, `kill`,
  process groups, `/dev` (null, zero, tty), `/proc`-like info.
- *Commands:* written natively for Zenix, with ideas and the regex engine from CUtils (sed, sort, diff, find, tar,
  gzip, ...; the list is commands.md).
- *Editor and pager:* Sumi and Maki ported (they use tui.library; Zenix gets an equivalent that emits
  standard escape codes), man pages.
- *Network tools later,* when the network server exists.

**Phase 4 - ZenixFS** (built: the library, the server, the tools, the mount table; works as the root in FS-UAE;
what is left is in zenixfs.md). Our own filesystem (docs/zenixfs.md): atomic commit, checksummed metadata, extents,
indexed directories, self-healing. ext2 stays for Linux compatibility.

**Phase 5 - The desktop.** (The workspaces and the i3-style bar are desktop features: they were removed from the kernel
console in audit batch E and come back here, in the display server. The terminal itself never depends on them.) Move the display out of the kernel into a display server with a drawing API
(planar, blitter and Copper); a client library; a terminal program as the first client; the workspace bar;
Ahiru-style file view; mouse. Index server (FuzzyFind) for `locate` / `fzf`.

**Phase 6 - More hardware, as servers.** Network (TCP/IP server), USB, NVMe, RTG graphics, sound (Paula) server,
serial. (Already built into the kernel and to be moved out later: the PiStorm SD card, since run on the PiStorm A1200; the floppy
driver, experimental; the A3000 SCSI.)

**Phase 7 - Polish and release.** Documentation, public repository, release images (the licence is decided:
DESIGN.md D9).

## Wishes (not started, no order)
- **ScummVM** (partner, 2026-12-31: "ScummVM needs to be available for Zenix. Add it to the wishlist"): the free Beneath a Steel Sky and other point and
  click adventures as a native program. It is a large C++ program, and Zenix has no C++ library yet; its size, its memory and its speed on a real
  68k are to be found out first, in a design note, with the oldest engines alone (SCUMM, Sky) as the smallest useful build.
- **A game's own hard disk installer** (from what the partner said of Beneath a Steel Sky's, 2026-12-31): such an installer is a program of the game's, no script. It
  would need a volume that looks like a hard disk to copy to (in a set's session there is none), and what it made there would have to become a line
  in the menu. For games that load from floppies by the hardware it is the only way they can run (d138 9.9). Only an installer that reads its disks through AmigaDOS
  or trackdisk.device can work. None has been tried: no such disk was at hand.

## Open questions

- **The reference machine (partner, 2026-12-22):** Zenix should feel quick, responsive and work really well on a
  68030 at 50 MHz with 16 MB for as long as possible: a goal, not a hard limit (it depends on the features). The base
  system stays fast everywhere; the desktop on top is lean, in a chipset (AGA) and an RTG form. Each release is measured
  on an emulated 030/50 with 16 MB (boot, desktop start, a window, the terminal, a web page) and regressions flagged;
  real-machine figures when there is one. The floor below stays as it is.
- **Minimum requirements: not decided (2026-10-24).** They are set later, depending on how much Zenix
  grows. What is true today: the kernel refuses a 68000/68010 (the code needs a 68020+); everything boots and passes the
  matrix on a stock 68EC020 with 2 MB chip RAM and no fast RAM, and on 1 MB chip-only with two login sessions (one before the shell memory fix of 2026-10-25). Until the
  owner decides, keep it running on those, and say in a change's notes when it costs memory or speed on them.
  **2026-10-26:** the stock A1200 (2 MB chip, no fast RAM) stays a supported machine for as long as it is
  possible without sacrificing Zenix's goals; no sloppiness that pushes it out early. A desktop and all features may
  realistically need 4 MB fast RAM; raising the minimum is still to be decided, brought to them with measurements
  when a feature cannot fit, never done quietly. Big features may need more while the base system keeps fitting.

- ZenixFS name: a Western Digital project already uses "ZenixFS" (RocksDB on zoned SSDs); decide if that matters.
- How much POSIX: `fork` is not possible without an MMU; `vfork`/`spawn` only. Programs that need `fork` are out.
- Journaling: not needed if ZenixFS commits atomically; ext2 gets a clean flag and our fsck.
