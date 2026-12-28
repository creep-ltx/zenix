# Limits: what is missing and what is not known

Read from the source; last checked against the code 2026-10-25. This is the home of the hard numbers: other documents
point here instead of repeating them.

## The no-MMU limit (permanent unless an MMU mode is added)

Any program can read or write any memory and touch the hardware. Zenix **contains visible crashes** (exceptions
kill only the faulting process; its memory is freed; the kernel validates every pointer passed to a system call;
a magic word in every memory block's header catches overruns of the heap; a guard pattern at the bottom of every
stack, checked at every task switch, system call and tick, kills a process whose stack overflowed - after the fact:
what it wrote below the stack before the check stays written, at most one frame for a program making system calls,
up to one tick (10 ms) of work for one that does not; there is no guard page). It does **not** isolate programs
from each other. A buggy program that writes through a valid-looking pointer can corrupt another process, a server
or the kernel and bring the system down. Users, groups and file permissions (DESIGN D8, built) give accounting and
protection against honest mistakes, not against a program written to cheat - the same trust level as AmigaOS.
The documentation must keep saying this.

**The exception: memory protection (DESIGN D41, built 2026-11-12, on by default since 2026-11-17).** On a 68030, 68040
or 68060 with a working MMU (an LC or EC 68040/68060 only with `zenixboot MMU=ON`; d41 section 19), every program a
user runs sees only its own memory (its block, its regions, its
code read only): a stray read or write ends it with a line naming whose memory it was, and nothing else is damaged.
Still unprotected then: the kernel itself; a program's own memory (its stack
overflowing into its own BSS, as above); and a protected server's clients while it holds their requests. Programs can
no longer share memory by passing an address to each other, nor a protected server hand a client's pointer on to
another protected server. The rounding of every protected block to whole 4 KB pages costs memory (d41 section 15).
Since DESIGN D60 stage 1 (2026-11-22, d60 "As built") every protected process has its own translation tree, which
leaves these: a protected server keeps a client's view after the reply while that client's next request waits at its
port, and until its next switch to user mode otherwise (D41 kept it until the next switch to another program); the
code of a shared program whose file everyone may read is global in the 040/060's ATC, so another process may read it
through a kept entry (the file is readable by everyone; a `chmod o-r` stops it for programs started afterwards, not
for those running); a server's tree keeps the tables of its clients' memory until it ends (at most a page table per
256 KB of RAM, 0.1% of RAM); when no memory is left for a table, the allocation that needed it fails (0), and a
process whose tree cannot be made is stopped at its first access with the protection line.
Since D60 stage 2 (2026-11-22) a server receives a copy of each message in its inbox, and a protected one only
windows onto the buffers of the kernel's requests it holds. Their limits (d60 "As built", stage 2): 8 windows a
request, 8 bounce pages a window (a buffer in the client's code is copied page by page, so a `write` of more than
about 7 pages of a program's constants to a protected server fails with -ENOMEM), 32 bounce pages a server, and for
all servers together 32 windows and 64 bounce pages at once; past one the request is answered -ENOMEM. A program's own
request to an old server (its port not `PEER_EXACT`) that could not debug its client is answered -EACCES. A slot
handed to a system call is refused (-EFAULT).
Since D60 stage 3 (2026-11-23) there are no system processes: the servers, drivers, `init` and the services are
confined too. Since stage 4 (2026-11-23) the sound server and the plipbox driver hold no register page (`DRV_AUDIO`,
`DRV_PARXFER`). Since D60 stage 7 (DESIGN D69, 2026-12-07) the display server holds no register page either: its
blits and Copper lists go through the kernel, which checks them against its own chip RAM, so no process can make the
blitter or the Copper write (or read into its memory) chip RAM it does not own, nor stop the machine's interrupts or
DMA through them. What stays (d69 section 10): the screen can show any chip RAM, never to a process (a pointer the
lists do not reload runs on through memory, a modulo moves it, a pointer checked when written may show a block freed
later; the pointer rule catches accidents only); a sound server built before D60 holds the chips' page by 5.8's
old-server rule until `MMU=STRICT`, and so does an old display server, only on a boot that brought an update, until
the first checked grab; the display server can use up the blitter's and the Copper's time; every blit and Copper change costs CPU time in
the kernel's checks (emulator figures, d69 section 17.3, against before D69: a window's move 9% shorter on Amiberry's
68040 and 2% longer on its 68030, a raise 3% and 4% longer; zintro, its screen changed every frame and its music on, at
46 frames a second against 50 on FS-UAE's 68040); a screen's colours reach its shown buffer up to two ticks after
`SS_COLOURS` unless a flip shows the other buffer first (d69 17.3); a
record blits at most 32,768 words and a call carries at most 32; a Copper list change the Copper may see half done
waits for the next frame's first lines (0.8 ms of window a frame: a big list in a reachable arena takes some frames,
and on a busy machine a missed window stops the Copper once, the picture restarting mid-frame); 6 arenas a grab, 256 KB in all; the display server's bitmaps have
8 bytes of padding on each side under a checked grab. The kernel itself trusts nothing in chip RAM. `CON_GRAB` is the display service's alone with protection on, but root can name the program of the `display`
service (`svctest reg`) or debug displayd (`zdb`), as root can replace /sbin/displayd: root's way to the chips is
through the service manager's door, not raw. Paula takes a channel's pointer and length at a block's end, so in the
few bus cycles between the kernel's writes of a pair it could take a half-written one (read only, at most 128 KB
anywhere); the kernel's waits for Paula (`DRV_AUDIO`, up to 50 ms) and for a plipbox (yielding every 32 polls) run
in the kernel. With the fast RAM full, the kernel's own allocations fail rather than use chip RAM. The plipbox's
`DRV_PARXFER` has no test against a box in an emulator (FS-UAE has none: the host test runs its line on a model); with 8 KB pages (`DIAG=-DMMU_PAGE8`) a PC Card driver gets none of Gayle's
card pages (they share 8 KB with the IDE's interrupt latch), so it cannot run; a service may ask for any range of
its client (it is the system's own code), a server any user runs only for what its client declared; a network driver
or a disk server built before D60 does not work with full protection (it neither shares the frame pool nor uses the
RAM disk's copy form; an old filesystem, display, sound or USB server does, through the old lend). The tables:
grants 32 in all (shared regions taken may use 20 of them: 12 stay for claims and the display's grab), `SYS_shm` 8
offers and 8 holds a process and 24 in all, `SYS_callv` 4 buffers, a request's
windows 8 (those of a request that share a page become one).
Fresh memory (audit 2026-12-24 K2-01): with protection on, a region `SYS_memalloc` gives, a driver's DMA memory and
a bounce page are cleared, and the rest of the last page of each of a program's blocks is; until then a process saw
what the last owner (another user's program, the kernel's heap) had left there: protection held for addresses, not
for contents. The cost is 1,024 long words written a page, only on machines with an MMU: about 0.4 ms a page on a
25 MHz 68030 and 0.05 ms on a 50 MHz 68060 (estimates), so 25 ms or 3 ms for one of `malloc`'s 256 KB chunks (a
big region is cleared 64 KB at a time, better processes run in between); a
program's start pays for at most three pages more (its zeroed memory and stack were always cleared). Without
protection nothing is cleared (every byte of the machine is readable there anyway; the 14 MHz A1200 pays nothing).
Memory is not cleared when it is freed: what a program left is gone when the next process is given it, not before.
Since stage 5 (2026-11-23): ZINE's check after a session (the kernel's code and read-only data against a sum, its
records for consistency, every tree made again) finds damage; it cannot promise there is none (a record rewritten
into another consistent state passes), and on the damaged path the kernel's own code still runs to reset the machine.
`MMU=D41` is the way back, not a mode to keep: its system processes see all memory and may hand any process's memory
to a system call. A process that sets its uid away from root keeps the update bundle's pages (read only) until its
next switch.
Since stage 6 (2026-11-24, the speed pass, d60 section 23): a service that answers by `SYS_replyrecv` keeps the
pages of a window it mapped as they are while it waits in that call (2 windows a service, 32 pages each; a bigger one
is taken down as before); its next request takes them over only when it is the same client's, so the service never
runs with a page it was not given for the request it holds. A service lending on another service's window maps the
part pages that window maps whole as they are: the inner one sees the whole part page of its client's client. A
slot of a server's inbox past a request's copies holds bytes of the earlier requests that server served (no longer
zero; a refused request's copies are cleared). Measured in the emulators against section 9.4's budget the cost of a
request stays over it (d60 23.2): the judge is the 1260.
Never run on a real 68030/040/060 yet; not on the stock A1200 (a 68EC020 has no MMU) nor under Emu68.

What the permissions do cover (audit D): a user cannot kill, stop or take over the terminal of another user's or a
system process, cannot set the clock, cannot talk to the filesystem or disk server directly (the servers answer only
the kernel and root; the names `fs`, `fs.*`, `disk` and `net` are reserved for root), cannot open another user's console
(`/dev/ttyN`: root, or the console one is on), and `su`, `tar x`, `find -delete`, here-documents and `mktemp` do not hand one user's
files or environment to another (architecture.md section 14). What they cannot cover: a program written to cheat
can still overwrite a message after the kernel stamped it, or any memory at all.

**The shipped images are not locked.** They come with root logged in automatically and no passwords: root, user
and guest have empty passwords and `/etc/autologin` names root, which logs root in on console 1 (the tests rely on
it; the other consoles ask for a name). `login` prints a one-line
warning while this is so. Set the passwords with `passwd` and remove `/etc/autologin` before trusting the system.

A second consequence: **servers are trusted code.** A hung filesystem server blocks every client waiting on it.

**Shared code (DESIGN D13) at this trust level.** One copy of a ZEX2 program's code is run by all its processes, and
nothing but good behaviour keeps a program from writing into it: the kernel refuses to write there for a system call
(`user_ok_wr`), but a program writing through a stray pointer changes the code its other processes run. The checksum
finds that at the next start (a fresh copy is loaded) and when a process running it faults (the log names the
processes still running the damaged copy); those go on running it - nothing can stop them without an MMU. **Raw
messages** a program sends itself (`SYS_call`) carry pointers the servers write through without a check (msgpingd,
diskd's `DISK_INFO`/`DISK_LIST`, root's raw filesystem requests): a program that sends raw messages (bench, badptr,
dd, fsck.ext2, fdisk, msgping, mount, msgpingd, mkfs.ext2, priotest, svctest) must stay ZEXE until the servers check
pointers.

## Not done yet (the plan: ROADMAP.md)

- Real hardware. Everything is verified in FS-UAE only. Emulator timing is not CPU timing, so **no speed claim is
  made**; the TRAP cost, message cost and cache effects are unmeasured on a real 68020+.
- Disk access on the user's own A1200 (a PiStorm): its disk is the Pi's SD card behind Emu68's drivers, which
  die when Zenix kills AmigaOS. Done in code (`kernel/emmc.c`, stage0 device-tree handover; see architecture.md
  section 3), **verified on the A1200 2026-10-23/24** (the root and /home mounted from the card; the mailbox fix of
  2026-10-24, audit-2026-10-22.md); the SD controller is modelled from the SD Host Controller and SD
  Physical Layer specifications, so clocks, the mailbox calls and card-detect are unverified.
  Partition tables: an RDB or a PC MBR (primary entries; verified in FS-UAE with disk images). The Emu68 boot card
  holds Emu68 and the Kickstart ROM in its FAT partition: `mount -t fat` can write there, so never do without a plan. Not done: extended
  partitions, GPT, the 50 MHz high-speed mode, eMMC. Until then: RAM-disk root from the floppy.
- Signals (DESIGN D16) have no SIGSEGV/SIGBUS handlers (a fault ends the program, 139), no POSIX session ids (a
  tty's session leader only, DESIGN D20 7.2); SIGQUIT, SIGTTIN and SIGTTOU are never generated (SIGHUP at a pty's
  hang-up and SIGWINCH at its size change are); `poll` takes at most 32 items, `select` 32 descriptors; a signal
  frame needs 84 bytes of stack and leaves 512 bytes above the stack guard, or the process is killed.
- The display server (DESIGN D38, man/displayd.txt): one desktop, on one console; 32 windows (64 when more than 12 MB of fast RAM are free as the server starts), 32 client programs (each one's record made when it connects), 48 images (544 in Zenith's server: 288 kept for the window manager's theme, 128 a program, 256 for all programs);
  screens of their own (D55): 4, one a program, 1,024 Copper instructions a list (at most 4,032 Copper moves once
  translated), 160 KB of displayd's chip RAM for their lists, 4 held plane regions;
  a window's visible part at most 24 rectangles (more: the change is painted whole and its windows asked to draw);
  kept copies of covered windows 256 KB of chip RAM; a program's images 64 KB of chip RAM; two fonts: the 8 x 8 and
  the desktop's (one AmigaOS bitmap font, D38 "Fonts": at most 64 lines tall, glyphs at most 64 pixels wide, kerning
  within 64, its glyphs at most 64 KB once converted, its file at most 256 KB and its .font 64 sizes; terminals 8 x 8); zdesk:
  32 windows, 48 keys, 16 menu programs and 16 icons, 12 bar modules; term: 80 columns, 4 to 29 rows;
  a program's event ring 64 records, its order queue 2 KB.
- TrueType fonts (DESIGN D51, man/ttf2font.txt): TrueType outlines only (no CFF OpenType, no `.ttc`; a variable font's
  default style), the characters 32-255 on the desktop, sizes 4-64 lines, a glyph at most 64 x 64 pixels and an
  advance of 255 (a wider one left out and said), 1,024 points a glyph, 2,048 lines and 4,096 crossings a glyph once drawn, a `.ttf` at most 4 MB;
  256 parts and 16,384 points a glyph with its parts, a size's glyphs at most 64 KB (refused past it);
  black and white, no hinting, no kerning pairs, drawn for hires pixels (twice as wide in interlace); the cache
  (`/var/cache/fonts`) system-wide, filled by displayd only; the console's font 8 x 8, at most 4,096 glyphs.
- `/proc`; more than 8 supplementary groups a process (`NGROUPS`; login, su and sudo say so and keep the first 8);
  a shadow password file (`/etc/passwd` is
  world-readable; the hashes are 1000 rounds of salted SHA-256, a number chosen for a 14 MHz 68020, not measured on
  hardware: the keyring's Argon2i protects the passwords saved in it far better than this protects the login password
  that opens it, audit 2026-12-24 userland-10); user and group ids are 16 bits.
- Shared libraries, but for one: `/lib/libzt.1`, Zenith's kit, which every Zenith program binds at load (D72, ZEXL: one copy of its code in memory). Every other program is static.
- USB (D46): only a Pi 4's or CM4's own USB 2.0 port under Emu68 (the BCM2711's xHCI, `otg_mode=1`); one USB stick
  plugged straight in (no hubs), read and written (D67; read-only when write-protected), 512-byte sectors, LUN 0, 64 KB
  a request, one request at a time, polled; each request has diskd's deadline (5 s a read, 12 s a write, 20 s a flush):
  one that misses it is an I/O error and the next waits for its late answer; while diskd waits for the stick, every
  other disk's request waits too; a mount kept across a restart of diskd is stale; no keyboards or mice, no USB 3, no
  Amiga USB card; not yet run on a real PiStorm (docs/d46-usb.md 6.2).
- Sound (D40): two sound streams or one module at a time (the channels are allocated, not mixed); a server's queue of
  16 frames, a bank of at most 1 MB; a module's tick within about 5 ms of its time; floppy activity can starve the
  server (docs/d40-sound.md section 6) for the floppy's short busy waits: a step's 3 ms, the 15 ms settle, and a
  whole track's 220 ms when it is written (the drive's write gate must close on time). (Until the audit of 2026-12-24, DRV-05, every floppy wait was a busy
  loop in the kernel: a track's 200 ms, a motor's 800 ms, a weak sector's seconds with nothing else running. Now the
  motor's start and a track's reading are slept through a tick at a time; a long seek gives the others a turn at
  every eighth step. Verified in FS-UAE: `tools/floppy-test.sh`; writes on a real drive still to be checked.)
- A graphical programs API, a mouse pointer (the mouse is only read, `input`; untested), a
  network card (the network runs over the loopback and SLIP; drivers from D19 step 7), DHCP (step 6), USB, RTG. The floppy driver is experimental: DD disks only (an HD drive or disk is not recognised), no drive-type
  ID, never run on a real drive or a Gotek.
- Display server (the terminal and the consoles are inside the kernel; workspaces and a bar come with the desktop),
  index server for `locate`/`fzf`.
- ext2: a journal (an ext3 volume mounts read-only, ext4 is refused), moving a directory to another parent (`mv`
  copies it; ZenixFS moves it), triple-indirect blocks, files over 4 GB. ZenixFS: what zenixfs.md lists as not done.
- ZenixFS as the root: verified in FS-UAE (DESIGN D34) and run on the real A1200 (2026-11-04: the A1200 with the Apollo 1260's CF card, d37's
  measurement; the partner's PiStorm card has a ZenixFS root and /home, reported), and only with the kernel `kernel-zfs.bin`
  (the shipped one has no ZenixFS server built in). A ZenixFS mount needs `/sbin/zfsd` on the root, and its restart reads that file from the root.
- Kernel is single-CPU by design. Priorities have no ageing and no CPU-time share (DESIGN D10, "Not taken").
- 68000 support (not a target).
- Booting without a floppy (`zenixboot`): Kickstart 1.3 is not a target (it refuses; 1.3 also cannot boot an RDB
  partition by itself). Started from a running Workbench it switches AmigaOS off as it is: unwritten files are lost,
  and DMA that the Pi side keeps doing for an Emu68 network or USB driver is not stopped. Whether an RTG card gives the
  monitor back to the chipset is not verified. The boot partition must be FFS/OFS that the Kickstart ROM mounts by
  itself, with no FileSysHeader in the RDB: verified for DOS\3 and DOS\1 (plain FFS, what the images use: the type
  every FFS ROM registers) with Kickstart 3.1, 3.2 and 2.05 in FS-UAE. Emu68's own SD driver (`brcm-emmc.device`)
  mounts the RDB inside a 0x76 partition and looks a partition's type up in the RDB's FileSysHeaders, then in
  `FileSystem.resource` (read from the strings in its binary, not its source); that it boots this partition is not
  yet seen on the PiStorm. The SD
  card image's FAT partition is empty (tools/write-card.sh fills it or keeps the card's).

## Hard numbers worth knowing

- ZINE's guest mode (DESIGN D57, steps 0, (a) to (g), docs/d57-zine-guest.md 12-20): a guest has at most 16 tasks, 8
  windows (a requester is one), 4 requesters at once, 32 timer requests waiting, 16 local variables, 32 assigns of up
  to 12 folders, paths of 255 bytes, its arenas and big blocks of their own in 15 of its 16 memory regions (the 16th kept for the
  loader's moment; when 4 are left, big blocks share larger ones; a request past them fails as on a full Amiga, said once); the main task's stack is 32 KB. exec, dos, graphics, intuition, utility,
  gadtools, layers, keymap and the six math libraries answer `OpenLibrary` (icon and locale from `/lib/zine/libs` on
  demand, others from the prefix's `LIBS:`; at most 96 libraries in all), timer.device `OpenDevice` (its clock in 10 ms
  steps, the E-clock reported as PAL's), console.device only as unit -1 (`RawKeyConvert`: no console windows, no `CON:`); asl and
  diskfont from `/lib/zine/libs` (step (d)), BOOPSI's classes, commodities (step (e): brokers kept, nothing delivered to them), iffparse (8 entry and exit handlers and 8 collected chunk kinds a handle; handlers hold for the whole parse, whatever their IFFSLI position), workbench (16 AppIcons at once; AppWindows and AppMenuItems kept, nothing dropped or picked), datatypes (ILBM pictures only, at most 1 MB a file and 8 planes), rexxsyslib (no ARexx interpreter) and clipboard.device (units 0-255, a clip of at most 1 MB, 4 units in a sequence at once, posts answered at once) from there at their first use, reqtools not; a call guest mode lacks stops the guest (status 3). A clip region is drawn through
  its first 64 rectangles, an area fill through its first 1,024 edges (said once); 16 folders are read by `ExNext` at
  once (a seventeenth drops the oldest's list); catalogs only for the language in `ENV:Language` (at most 256 KB a catalog). Menus: one pick a message (no multi-select; `MENUVERIFY` is sent but the menus do not wait for its answer, so a `MENUCANCEL` does not stop them), at most 4,096 bytes of menu text (cut at a whole item, said once), picture items shown as "?". BOOPSI
  gadgets' methods nest at most 4 deep (said); an IDCMPUPDATE message carries at most 256 tags (said); strgclass edits one line of at most 1,024 characters
  without undo; an exclusive pen (`ObtainPen` with `PEN_EXCLUSIVE`) is refused (the desktop's colours are fixed). Sizes (2026-12-07, step (b)): `/lib/zine/guest` 124,408 bytes on the disk; ggad's guest 258 KB with its window
  open on the stock A1200 with 4 MB fast (chip 1,655 KB and fast 2,985 KB free with the desktop and ggad). Step (c):
  `/lib/zine/guest` 147,000 bytes, icon.library 3,424 and locale.library 5,972 (loaded only when opened); VClock's
  guest 341 KB (chip 1,666 KB and fast 2,622 KB free with the desktop, a terminal and VClock). Step (d): `/lib/zine/guest` 151,260 bytes; asl.library 12,772, diskfont.library 10,268, icon.library 5,420 and locale.library 9,308 (each loaded only when opened); `/lib/zine/prefix` 24,956 (run only by `zine install`, `uninstall` and `list`). Custom screens (step (f), 20): 4 a guest, one shown at a time (the front one; a second D55
  screen of the same guest is closed with displayd and opened again at its `ScreenToFront`), 16 windows on them in all, no screen dragging, widths other than 320/640 show their left 320/640 pixels, the bar and titles in topaz 8, `ChangeScreenBuffer` and copper lists (`UCopList`) not there, a fallback desktop window shows a screen in the desktop's colours; fonts from `FONTS:` through diskfont.library (a window's own font stays topaz 8); asl's file requester lists at most 1,000 entries (said in the list), its font requester's palettes at most 16 colours (step (g)); console windows (`CON:`/`RAW:`, 19.4): 4 a guest (each a pty of the 8 and a term), a cooked line 255 bytes, 512 bytes of typed input kept a window (more waits in the pty), 20 to 80 columns and 4 to 32 rows, no line history or cursor inside the line, no raw event reports (`CSI n {`) or console packets; a name is found without case only where each part of the path has the same length as written; a program from zdesk's Amiga menu that ends with an error shows at most its last 512 bytes, 6 lines, in the notice, and 8 such programs are watched at once (a ninth's errors go to zdesk's output only); `ZINE_GTRACE` stops the guest when a traced vector is reached through an old one a `SetFunction` gave back; `zine install` takes at most 512 entries and 16 MB unpacked an archive, the Amiga menu 31 entries, eight tools without icons an install; overlaid programs are refused ("zine -t"); pens are the desktop's own (a program that assumes pens 0-3 are the Workbench's colours looks right
  only with a look that keeps them so). No 68040/060 FPU emulation in a guest; a 68040 whose AttnFlags lack the FPU
  gets no FPU state kept. Interrupts (22): the vertical blank and CIA-A's timer B only, the timer for one guest at a
  time, 700 a second at most under protection; audio.device gives its channels (to one opener) but does not play by
  itself. Without memory protection a guest can poke the chips like any program (D8), and at a reset
  by a keyboard without the reset warning its ExecBase may be at address 4 (the ROM then needs a checksum the runtime
  never gives it); with protection address 4 is always 0 (a guest sees a page of its own there: audit 2026-12-24
  ZINE-03, 4 KB a guest). Sizes (2026-12-07, FS-UAE): kernel.bin +1,336 bytes for K1-K3; `/lib/zine/guest` 57,660
  bytes on the disk, 86 KB in memory before the program; gwin's guest 164 KB with its window open on the stock A1200
  with 4 MB fast (chip 1,690 KB and fast 3,050 KB free with the desktop and gwin), `zine` waiting beside it 66 KB.

- The kernel's memory (DESIGN D45): `kernel.bin` 193,948 bytes; of its image, 25,328 bytes of boot-only code and data,
  752 of CD-drive code and 2,928 of memory protection's runtime code are given back to the pool after the boot (the
  CD's kept when a drive answered, the MMU's while protection is on), so a running kernel holds about 28.4 KB less
  than its image and BSS; a span that finds no free range slot (16) stays. A graphics card's requests (D65, about
  2.4 KB) are a span of their own, kept only where a board a card driver may serve is found. A card driver itself
  (`/lib/card/NAME.card`, 8-12 KB) is kernel memory only on a machine with its card; one a boot, at most 64 KB.

- Without memory protection (a 68020, an EC030, an Emu68 without the partner's table walk: d130-emu68-mmu.md) a program that writes outside its memory is found only when
  it hits something the kernel checks: a stack's guard words, or a memory block's header. A damaged header is
  rebuilt and the program ended where the kernel can be certain (architecture.md 5, audit 2026-12-24 K-02);
  otherwise the system stops with "mem: heap corrupt" and the names it knows. What else the program overwrote is
  not found.
- A program's stack: the kernel guards the main stack only (its guard words and bounds, checked at every system
  call, tick and switch). A program may run on stacks in memory it asked for (coroutines, a thread library: allowed
  since the audit of 2026-12-24, K-03; before, it was ended as "overflowed its user stack"); such a stack has no
  guard of the kernel's. No `sigaltstack`: a handler runs on the stack the program is on.
- The serial port is a second keyboard of the console shown, with no login of its own (audit 2026-12-24 CON-11):
  bytes received there are typed into that console, 0x1d and a digit switches consoles, and while the copy is on
  (the start value; root's `conmirror off` stops it) everything the shown console prints goes out of the port. It
  is the tests' cable and a rescue line; on a machine whose serial port is wired to something it is also a way in
  for whoever is at the other end. `/etc/console`'s `serial-input off` (init(8), from the next start) or root's
  `conmirror input off` (now) turns the input side and the 0x1d hook off (DESIGN D131); between the kernel's start and
  init's reading of the file the port still types and the hook still works, but what was typed is dropped then. The
  copy going out, the kernel log and programs on `/dev/ttyS0` are not changed by it.
- The boot menu on the serial port (DESIGN D131) asks for no password either: whoever is at the other end of the
  cable can choose an entry, as whoever is at the keyboard can. `serial no` in S:BootMenu.conf turns it off.
- Kept for root (audit 2026-12-24 K-04, K-05; docs/d129-process-memory.md 10): a user who is not root is refused
  memory that would leave less than the reserve free (1/64 of the memory, 48 to 256 KB; `/etc/limits` `reserve KB`),
  has at most three quarters of the process slots (`processes N`), and never gets the last 4 process slots, 8 open
  files, 2 ordinary message ports or the last pseudo-terminal; one user owns at most 6 of the 8 pseudo-terminals
  (`USER_PTYS`, audit CON-08), his sessions included, so another user still finds one. There is no limit on the memory one user's processes
  hold together beyond that, none on CPU time, and none of this stops root's own programs from taking everything.
- 64 processes with fast RAM, 32 without (zenixboot `PROCS=16..64` overrides; architecture.md 6), 40 message ports (12 held for services, 28 ordinary: one a desktop program), 64 open files, 16 fds per process, 1,024 memory regions per process, 8 mounts
  (the root included), 1 KB environment, argv of at most 256 arguments / 8 KB (-E2BIG beyond, also for a script's list with its interpreter's words added; `xargs` splits into runs that leave room for those: 253 / 7,808 bytes), a script's `#!` line of at most 127 bytes with one argument, one level of interpreter (DESIGN D53), paths of
  at most 255 bytes, in a system call and once made absolute (the working directory included when anything but the
  root is mounted; the working directory's own text too; -ENAMETOOLONG beyond, never cut; also where a link's target
  plus the rest of a path would be longer, DESIGN D26; architecture.md section 7, "Paths"), names in a folder of at most
  63 bytes (`udirent`: a longer one - on a volume written elsewhere - is listed by its start, `~` and a number, and that name opens, renames and removes it: ext2 and ZenixFS by the inode number in hexadecimal since audit 2026-12-24 FS-08, FFS, PFS3 and ISO 9660 as said below; no name over 63 bytes can be made), a mount point of at
  most 47,
  40 symbolic links followed in one path once anything but the root is mounted (and always by `chdir`, `mount` and
  `realpath`; -ELOOP beyond; with only the root mounted the server's own rule: 8 nested), link targets of at most 255
  bytes (-ENAMETOOLONG), pipes of 4 KB, 10 virtual consoles, 8 pseudo-terminals (`NPTY`; -EAGAIN when all are in
  use, or a user has his 6; a 2 KB output ring each, a window size of at most 32767 x 32767), 80 columns x 32 text rows on PAL (25 on
  NTSC; interlaced, `mode hires-lace`: 64 and 50; with a 7 x 7 font, DESIGN D133, 91 x 36, NTSC 28, interlaced twice
  that), on a graphics card with a Zenix driver (DESIGN D65) the card's
  size over 8 x 8 pixels, at most 128 x 100 (`COLS_MAX` 128, `TROWS_MAX` 128; a change of columns copies the
  scrollback, or drops it without the memory for the copy), 200 scrollback lines per console (100 without fast RAM; 32 KB and 16 KB each: a character and a colour byte per cell, allocated when the
  console first scrolls), a cooked tty line of 511 characters (bytes: a Swedish letter is two, DESIGN D28; a key past that rings the bell, and at its end the whole line is refused with
  "tty: the line was too long": nothing of it is handed on, also when the shell's editor took over halfway).
- UTF-8 in the console (DESIGN D28, architecture.md section 11): the font draws box lines, blocks, braille, CP437's
  symbols, Claude Code's marks and Western letters (Latin Extended letters as their base letter: `ł` as `l`, the
  accents lost); Greek and Cyrillic text, other scripts and colour emoji are the box (a wide one the wide box; an
  add-on font later if wanted). Characters beyond U+FFFF keep their width and are the box. Zero-width characters
  (combining accents, joiners, variation selectors) are not stored: a letter written with a separate accent (NFD
  text, macOS file names) shows without it. Backspace over a Tab moves back one column; over a zero-width character
  it removes it with nothing visible changing; right after a character in the last column (the wrap pending)
  Backspace's echo lands one column left, as on Linux's console (a wide character there: one column too many). Widths are Unicode 15.0's (the C library's tables): a few symbols
  newer than that, and emoji written with a variation selector (`❤️`), may take another width in a Linux terminal.
  The font: at most 4,096 glyphs in 255 half-pages, 98,848 bytes, 8 x 8 only, Latin-1 always Topaz's; one for every
  console. A console that shows a character above U+00FF takes 2,560 bytes more (5,120 interlaced), and 80 bytes for each of its
  scrollback lines with such characters (at most 16,200); with no memory for them such characters show as `?`.
- The screen (DESIGN D14, D28 20, architecture.md section 11): a ring of twice the screen's rows in chip RAM with
  fast RAM (PAL: 40 KB at 1 bitplane, 80 KB at 2, 120 KB at 3, 160 KB at 4), one and a half times without (PAL: 30,
  60, 90, 120 KB), NTSC's 25 rows less, twice all of it interlaced (D28 22: 320 KB at 4 planes with fast RAM); 7 KB more for the glyphs with more than one plane; up to 32 scrolls (16
  without fast RAM) within one frame before a scroll waits for the vertical blank; by default 4 planes
  only on AGA with fast RAM, 3 on OCS/ECS with fast RAM and on every machine with 2 MB of chip RAM and no fast RAM,
  else 1; `/etc/console` chooses 2, 4, 8 or 16 colours (4 planes only on AGA), at init's start, if the chip RAM is
  there. A console's loaded font (DESIGN D20, `CON_FONT`): one per console, PSF1 of exactly 256 glyphs of 8 x 8 (no
  512-glyph fonts, no Unicode table, no other height), 2 KB plus 8 KB with more than one plane while it is loaded.
- Services (DESIGN D11, architecture.md section 9): 12 entries; a program and its arguments of at most 6 words in 79
  characters (the text is copied into 80 bytes with its end); at most 10 services beside diskd and the root, but the
  8 mounts include the root, so at most 7 mounted filesystems besides it; a registration
  waits up to 2 s for a slot or a name being given back; a started server has 30 s to open its port; the start after the 2nd, 3rd and 4th end within 60 s waits 1, 2
  and 4 s, and the 5th end within 60 s gives a service up; loads nest at most two deep; a server's saved table is at most 512 bytes (diskd's is 426); a restarted filesystem server takes at most 160 open
  inode numbers from the kernel (more than the 64 open files and 32 program loads there can be).
- FAT (DESIGN D30, `docs/d30-fat.md`): 512-byte sectors only; 64 open files a mount, 16 chains waiting for a commit (more
  forces one), a 24-sector cache; a long name over 63 bytes of UTF-8 is listed by its 8.3 name; a FAT mount's options at
  most about 30 characters (the service text); no `fsck.fat` on Zenix. On a read-only device (a write-protected USB stick) FAT is mounted read-only and `-o rw` is refused.
- OFS and FFS (DESIGN D31, `docs/d31-ffs.md`): only DOS\0-DOS\3 with 512-byte blocks are written; files under 2 GB; 64 open files a mount, 16 removed entries waiting for a commit (more
  forces one), a cache of 24 blocks at 512 bytes (8 at 2 KB and over); a long name over 63 bytes of UTF-8 is listed by its start and block number; comments are not shown; options at
  most about 30 characters (the service text).
- LhA and LZX (DESIGN D33, `docs/d33-archives.md`): 512 MB unpacked by default, at most 4000 MB (`-L`); archives under 2 GB; names to 255 bytes of UTF-8; 64 extended headers a member; memory at most 73 KB + 2.5 KB; filenotes shown to 79 bytes.
- PFS3 (DESIGN D32, `docs/d32-pfs3.md`): read-only; files under 4 GB (a larger one is listed, and answers `EFBIG` at open); 64 open files a mount; a cache of 16 reserved blocks at 1 KB (8 at 2 KB and over) and one data block; a long name over 63 bytes of UTF-8 is listed by its start and anode; comments and `.deldir` are not shown; options at most about 30 characters (the service text). Real volumes have deep trees, and the system's path limit above counts here: a name deeper than 255 bytes from the root is reached only from a working directory near it, not by `cp -r` or `find`, which say "file name too long" and go on.
- exFAT (DESIGN D47, `docs/d47-exfat.md`; writing D67, `docs/d67-usb-writes.md`): files of 4 GB or more are listed with the size 4294967295 and answer `EFBIG` at open (they can be removed and renamed); no file grows past 4 GB - 1; TexFAT volumes (two FATs) are read-only; a volume left dirty is read-only unless `-o force`, which never clears someone else's mark; a set with a vendor allocation or an unknown critical entry is never changed (at most 32 entries a set changed); no fsck for exFAT on Zenix; a power cut can leave a file under both names of a rename, lost space, or a new set torn across two sectors (never followed); volumes up to 2 TB (Zenix's 32-bit sectors); 64 open files a mount; a cache of 24 sectors and a window of 16 (20 KB); case folded for lookups in Latin, Greek and Cyrillic only (a new name's hash uses the volume's up-case table; a name differing from another only in the case of another script's letters is a second file); a name over 63 bytes of UTF-8 is listed by its start and inode number; inode numbers wrap every 32 GB of the volume (two files may show one number in `stat`, never two open ones); a file open across a restart of `exfatd` answers "stale file handle" until closed; the volume label, creation and access times are not shown; a set with an unknown critical entry is listed, not opened; options at most about 35 characters (the service text).
- CD-ROMs and ISO 9660 (DESIGN D44, `docs/d44-cd.md`): read-only; ATAPI drives on the A600/A1200's Gayle port only (not the A4000's port, SCSI or the PC Card slot); volumes up to 4 GB (a DVD with more is refused); 2048-byte logical blocks only; the first session of a multi-session disc; files in several extents or interleaved are listed but answer "not supported"; a name over 63 bytes of UTF-8 is listed by its start and inode number; Rock Ridge's owners, times (`TF`) and device files not read (owners from `-o uid=,gid=`, the record's date); no audio CDs; no tray lock or eject command; options at most about 35 characters (the service text). A drive becoming ready is waited for up to 10 s at an open of `cd0` (the disk server answers no one meanwhile); a READ that finds the disc spun down waits in the kernel (polled, as an IDE disk's spin-up from standby: the machine pauses for it, up to 30 s). A disc changed under a mount answers "stale file handle" until `umount` and mount again (a disc swapped while `iso9660d` was down after a crash is not noticed). Directories at most 16 MB.
- NFS (DESIGN D23, architecture.md section 9 "nfscd"): 8 NFS mounts at most (nfs0 .. nfs7, within the 7 mounts);
  `HOST:/EXPORT` at most 62 characters with no options (the service text); files below 4 GB, offsets below 2 GB;
  names up to 63 bytes listed; the kernel's 8 supplementary groups a request (for a root program's own request: 16 a
  user, 32 users with groups, read at nfscd's start); the
  small profile (chip RAM only, or under 2 MB of fast RAM free): 4 KB reads and writes, 64 files in the handle table,
  a 16 KB data cache, 32 KB of unsaved written data, 8 requests at once plus 8 waiting in nfscd; the large: 32 KB,
  256 files, 32 requests; a heap cap of 160 KB (small) or the cache and 1 MB (large); counts in `df` capped below
  4 TB; 8 unlinked open files kept under `.nfs` names at once (more are removed at once).
- Updates (DESIGN D15, architecture.md section 3, "Updates"): a bundle of at most 16 MB and 64 parts, 16 packages,
  8 dependencies a package, 1024 changes in one install (so tools/mkzup.py makes no package of more than 1000 files and
  directories), paths in a package of at most 55 bytes (with `.zup-new`
  63, the manifest's rule for every zup), a manifest or a journal of at most 1 MB. zenixboot: the trial ends after 3 starts without a sign
  of trouble; its question waits 10 s; boot gives zup 20 minutes.
- Priorities (DESIGN D10, architecture.md section 6): 32 levels; nice -20..19 (a value outside is taken as the nearest
  end); a 50 ms slice; the built-in servers at nice -10; priority inheritance passes along a chain of at most 8 servers.
- The shell: no fixed count of arguments, glob matches, words, pipeline stages, `for` items or positional
  parameters, and no limit on a script's length (it is read and run a command at a time). They grow in its arena,
  which starts at 8 KB and takes more from the kernel while a command needs it (chunks of at least 16 KB, each
  four times the last, so the 16 memory regions a process may have reach several MB), given back when the
  command is done; when the kernel has no more: "sh: out of memory" and that shell ends (status 2); a word of at most 4095 characters (longer is an error, status 1; an expanded here-document has no limit: it is built in the arena);
  at most 8 here-documents on one line, 16 nested alias expansions, 64 `local` variables in the running functions,
  128 variables, 48 aliases and 48 functions, 200 history lines; a typed line of 478 characters (the line editor: a
  key past that rings the bell, and Enter then does not run the line but says "sh: the line was too long", status
  2; a recalled history line cut to 478 the same; longer commands go on over several lines with a final backslash,
  at most 2047 bytes).
- awk: a `printf`/`sprintf` field width or precision of at most 4096 ("field width too large", status 2).
- Kernel stack 4 KB per process; user stack 16 KB by default, 24 KB for `sh`, 32 KB for `gzip`, `edit` and `markdown`, 32 KB for `make` (a chain of 100 targets uses 9.5 KB, 100 nested macros 10.1 KB: about 100 bytes a level, so some 300 levels; measured with the probe build, tools/make-test.sh), 128 KB for `lua` (its
  limit of 100 nested C calls measured against it, DESIGN D52 9), 4 KB for
  `boot` and `init`, 8 KB for `diskd` (the last three live for ever and use under 700 bytes: DESIGN D18; the
  Makefile's `STACK_*`, written into each program's header). The lowest 16 bytes of each stack are the guard
  pattern (architecture.md section 6). Measured with `-fstack-usage`
  (2026-10-23): the largest single frames are `man` 6.1 KB, miniz's Huffman table builder 5.6 KB (gzip), `fsck.ext2`
  main 5.4 KB (`mkfs.ext2` main was 8.5 KB; 0.3 KB since its two 4 KB blocks are static, 2026-10-25); the directory walkers use 72-170 bytes per directory level (they used
  1.4-2.7 KB: `tar c` 2724, `diff -r` 2580, `chown -R` 2460, `cp -r` 1732, `mv` 1696, `du`/`rm -r`/`grep -r`/`find`
  about 1430).
- A login session (the shell and its work area; the login steps aside once the shell runs, DESIGN D18) needs about
  78 KB (measured 2026-10-26 in FS-UAE as the drop in `free` when a second console logs in on a 2 MB chip-only A1200:
  110 KB while the login stayed, 170 KB before malloc's first chunk went from 32 KB to 4 KB and the shell's two 4 KB
  expansion buffers moved to its arena; 293 KB before the shell memory fix of 2026-10-25): a machine with 1 MB of
  chip RAM and no fast RAM has room for four (three before D18); on the next console login says "cannot start
  /bin/sh: out of memory" or init "cannot start /bin/login: out of memory" (the matrix checks both; that message was
  lost before 2026-10-25, init never flushed it).
- Shared code (DESIGN D13, architecture.md section 4): at most 8 segments (`NSEG`) at a time; a ninth program with
  shared code runs as a private copy. A ZEX2 program's address table is at most 32 KB (16-bit offsets: a larger one
  is a link error).
- Memory per process: at most 1,024 regions at a time (`SYS_memalloc`, `NREG_MAX`; 16 until 2026-12-24, DESIGN D129:
  a program asks `SYS_memalloc(0, MEMA_NREG)`, which answers 0 on a kernel with the old limit), each at most 64 MB;
  a big program's code and stack count as two of them. On a kernel with the old limit `malloc`
  (docs/d27-c-library.md "The allocator") keeps blocks in chunks that grow with the request (4 KB, then 1.41 times
  more for each region it holds, at most 4 MB a chunk) and gives a block of 8 KB or more a region of its own while it
  holds fewer than 10; past that big blocks go into the chunks too, so a program runs out of memory, not of regions,
  first (in the PC's test 16 regions hold over 11 MB of 100-byte blocks); then `malloc` answers NULL. A program file is at most 16 MB (`ZEXE_FILE_MAX`; 256 KB until
  2026-11-13), may ask for at most 16 MB (image + BSS) and a stack of 4 KB to 1 MB.
- The debugger (DESIGN D54, docs/d54-debugger.md; zdb): at most 4 processes debugged at once on the whole system
  (`NDBG`; a fifth attach or start is -EAGAIN), 16 breakpoints a process (`NBP`; zdb holds 16 too), only in the
  program's image, at most 4 KB a peek or poke (`DBG_MEMMAX`); no single steps on Emu68 (it takes no trace exception);
  the crash's frames line at most 8 return addresses; zdb reads symbols only (no line numbers, no disassembler), and
  its `bt` follows the frame pointer (gcc at -O2 keeps none: `-fno-omit-frame-pointer`, tcc always does).
  Its kernel part (D68) is loaded at the first use and stays until the next start (about 3.6 KB of kernel memory);
  only the file built with the running kernel is taken; not on the ZenixFS test kernel (kernel-zfs.bin).
- Paths: the directory tools report a joined path longer than a system call takes (255 bytes) instead of cutting it, and
  one the kernel refuses once made absolute. What a path costs (measured 2026-10-31, `tools/ksize-budget`, -fstack-usage;
  all on the 2 MB stock A1200 too): 3,072 bytes of RAM for the working directories (96 in each of the 32 process slots then),
  always; kernel.bin 904 bytes smaller (the path calls share one copy-in), so 2,168 bytes more in memory all told; all
  programs together 2,812 bytes more on disk; `wasabid` 1.5 KB more of its own (paths in 4 connections), `nfscd` 96 bytes
  more (the export) and 96 a request held. On the 4 KB kernel stack, only during a call: a rename through a link across
  mounts takes 1,400 bytes up to the server's message (1,408 with the old limits), an open 1,372 (1,384), `umount`
  through a link 1,632 (1,496), `mount` 1,624 (1,320), a read or write 112 less than before; each nested start of a server (at most
  two) 1,064 (1,076). The walks use the buffer the path was copied into, so a path costs one buffer a call, not three.
- Sockets (DESIGN D19, architecture.md section 11): 32 kernel sockets for the whole machine, the last 4 only for root
  (-ENFILE beyond); each is also one of the 64 open files and one of a process's 16 fds; a buffer is checked and
  sent at most 64 KB a message (a blocking stream send loops, a datagram over 64 KB is -EMSGSIZE); an address at most
  28 bytes (the true length is still returned), an option's value at most 64; `SO_RCVTIMEO`/`SO_SNDTIMEO` in ticks
  (10 ms), at most about 248 days (a longer one is cut to that). Without `net` registered (no `/sbin/netd`) every
  socket call is -ENETDOWN.
- The network server, netd (DESIGN D19 step 4, man/netd.txt): IPv4 only, no raw IP sockets, no firewall; its buffers
  are fixed at its start by the machine: below 2 MB of free fast RAM (the stock A1200) 8 TCP connection ends (a
  loopback connection takes two; TIME_WAIT ones are given up first when full), 4 listening sockets, 8 UDP and ICMP
  sockets, a 1,932-byte window, a 4 KB send buffer each, 8 datagrams or 4 KB queued per UDP socket, 24 KB of buffers
  in all; with more, 32 ends, 8 listeners, 16 UDP sockets, 16 KB windows and send buffers, 200 KB in all; from
  16 MB free the same with 40 KB windows, 64 KB send buffers and at most 1 MB in all. A socket
  over a limit is refused at once (-ENOBUFS). The users other than root together hold at most all TCP ends but 2
  and all UDP sockets but 4 (6 and 4 on the stock A1200), so root's servers always find one. At most 8 requests a turn; `/etc/hosts` at most 64 names and 16 KB (so
  `/etc/resolv.conf`), 2 name servers; a lookup answers at most 4 addresses; `netstat` shows at most 64 rows.
  `fcntl(F_SETFL, O_NONBLOCK)` works on sockets only (pipes and terminals: -EINVAL); a pipe is non-blocking only when
  made so (`sys_pipe2(fds, O_NONBLOCK)`, both ends).
- The C library (DESIGN D27, block 3 steps 1-4; programs built on it so far: `/tests/libctest`, `libctestpure`,
  `/tests/tuitest`): paths at most 255 bytes
  (`PATH_MAX` 256), names 63, 16 descriptors (`OPEN_MAX`); `open`'s and `mkdir`'s mode is set by a `chmod` after the
  call (the system calls take none: not atomic); `stat` gives one time (the modification's) for all three; the
  files' times are whole seconds (so `make` finds a target made in the same second as its prerequisite out of date, man/make.txt; the clocks themselves have microseconds since D96), `utimensat` only with `AT_FDCWD` and no flags, one time (the modification's) and whole seconds, `realpath` of an existing name of at most 255 bytes, the sleeps' and `poll`'s timeouts 10 ms ticks (rounded up, and one tick more: never shorter than asked, up to 10 ms longer; D97), `clock()`
  is wall time since the start; `lseek` past 4 GB `EOVERFLOW`; `readdir`'s `d_type` the server's type or the record's stat (DESIGN D49), `DT_UNKNOWN` from a server that gives neither (nfscd on a NAS without READDIRPLUS); the
  environment at most 63 variables and 1 KB; `printf` without a float build prints `%f` as `*float*`; with it a precision beyond a number's
  shortest exact digits gives those digits (picolibc's Ryu engine): `%.17g` of 0.1 is `0.1`, not glibc's
  `0.10000000000000001`, and the subnormal 2^-1074 is `5e-324` at `%.14g` (round-trip safe, not C's exact
  expansion; found by Lua, DESIGN D52 9); no `fork`,
  `exec`, `mmap`, `sbrk`, threads; `O_CLOEXEC` is 0 (a spawned program gets only descriptors 0-2 anyway), `O_SYNC`
  and `O_NOCTTY` are not defined. The terminal (D27 5.4): `ICANON`, `ECHO` and `ISIG` all on is the kernel's cooked
  mode, any of them off its raw mode (with `ICANON` the C library edits the line: erase, kill, ^D, at most 511
  characters; ^Z and ^\ are bytes there, only ^C signals in raw mode); `VMIN` 1 and `VTIME` 0 only (else `EINVAL`);
  the other bits (`ICRNL`, `IXON`, `OPOST`, the speeds ...) are kept and answered back but change nothing: in raw mode
  Return is `\r`; `tcgetattr` answers what the process set last (cooked at its start); `TIOCGWINSZ` is the
  terminal's size (a console's never changes; a pty's does, with `SIGWINCH`). Processes: `posix_spawn`'s file actions only for the child's descriptors 0-2 (others
  `EINVAL`), at most 8 opens; `envp` set around the spawn; only `POSIX_SPAWN_SETPGROUP` (done right after the spawn);
  `waitpid` for one pid or any (-1; 0 and other groups `EINVAL`), a status as the shell's `$?` (`WIFSIGNALED` never
  true: a program a signal ended shows 128 + the signal as its exit status); `system` ignores `SIGINT` and `SIGQUIT`
  while it waits from the moment the caller runs again after the spawn (the child inherits ignored signals and
  `SYS_spawn` cannot give it the defaults): a signal sent before that still reaches the caller. `glob`: `*`, `?`, `[...]`, a backslash, the flags but `GLOB_BRACE`, `GLOB_TILDE`,
  `GLOB_ALTDIRFUNC`, `GLOB_LIMIT` (`GLOB_ABEND`). `regcomp`: `user/regex.c`'s syntax, 9 groups reported, `REG_NEWLINE`
  only for `^` and `$`, `REG_NOTEOL` `REG_INVARG`. `getgrnam`'s members at most 127 bytes. `fcntl`, `ioctl` and the
  sockets as libz's (below and above: `O_NONBLOCK` on sockets and `pipe2` only).
- The linker, zld (DESIGN D52 section 5, man/zld.txt): the two built-in layouts only (no linker scripts, no `-r`, no
  shared libraries); ELF32 68k objects with RELA relocations; no section groups (COMDAT) and no common symbols
  (`-fno-common`); the relocations gcc's 68k code uses (`R_68K_32`, `PC32/16/8`, in ZEX2 also `GOT32O/16O/8O` and
  `PLT32/16/8`); at most 32 address-table entries reached with 8-bit offsets and 8192 with 16-bit ones (ld's own limits); archives need GNU
  ar's symbol index. It holds the used objects' symbols and relocations and the whole program image in memory.
- The assembler, zas (DESIGN D52 section 6, man/zas.txt): GNU as's syntax only (not Motorola's), no C preprocessor (a
  `.S` file needs cpp first), no debugging information (`.loc`, `.cfi_*` and `.debug_*` sections read and dropped), no
  common symbols, no section groups, no subsections (`.text 1`), no listing, no packed-decimal immediates; macros nest
  and include at most 100 deep, `.if` 64 deep, `.pushsection` 16 deep, an expression 24 levels of parentheses or signs,
  `.set` aliases 100 deep; a macro takes 32 parameters, a line 64 values (`.float`, `.globl`, `.uleb128`...; data
  directives any number), `.rept` at most 100,000 times, `.skip`/`.fill` 256 MB, a section 1 GB; a numbered local
  label's first 20 digits count; a mnemonic of at most 23 characters, a directive's name 23, an `.include` name 255,
  an `-I` path with the name 512; a decimal number for `.double` and the like up to 600 32-bit words (`number too
  large`). Each limit, when hit, is an error. The source, its included files, the symbols and the sections' bytes stay
  in memory, and the source is read again for every pass (at most 100, then it stops: the sizes do not settle).
- The C compiler, tcc (DESIGN D52 section 7, man/tcc.txt): long double is double (8 bytes; gcc's is 12: long doubles
  passed between tcc's and gcc's code are wrong); no C11 atomics (the `__atomic_*` builtins' helper library is not
  built), no `-run`, no bounds checking or backtraces, no shared libraries; inline asm knows a subset of the 68k
  instructions (no FPU, no MIT syntax, no relaxation); no optimiser (its code is about 1.6 times gcc -Os's size). Its
  parser stops a compile with "nested too deeply for tcc's stack" once the stack's use passes 48 KB of its 64 KB
  (`STACK_tcc`): about 135 levels of brackets, fewer of nested calls or initializers. A program linked by `tcc -o`
  is a plain ZEXE program (no shared code). It holds a whole file's code and symbols in memory: about 1.2 MB for a 2,200-line file (d52 section 7). A
  program it builds is bigger than gcc's (about 1.6 times: Lua 387 KB against gcc's 244 KB).
- The text-UI library (roadmap block 3, `ports/tui/README`; the owner's tui.library linked in, used by
  `/tests/tuitest`, `sumi`, `maki`, `markdown` and `ahiru`): UTF-8 output and the C library's widths since the console's UTF-8
  (DESIGN D28; `make TUI_UTF8=0` the Latin-1 build), no composing of a separate accent onto its letter; no mouse, no pastes, no resize events; `TuiSignal` bit 8 (the
  terminal's input, which the AmigaOS layer's `Wait` polls), `TuiWait`'s extra signals at most 8 descriptors; a grid of at most 400 x 200 cells; 64 events queued (upstream drops the one
  past that); about 80 KB of memory while a terminal is open on 80 x 32 (two grids of 6-byte cells, 31 KB, which the
  allocator keeps for reuse after closing until the program ends).
- Sumi (`ports/sumi/README`, man/sumi.txt): no mouse and no clipboard shared with other programs; settings only with
  `HOME` set; a path of at most 255 bytes; saving through a link replaces the link; about 116 KB of its own and 87 KB of
  shared code with one file open on 80 x 32.
- Maki (`ports/maki/README`, man/maki.txt): no mouse; a long search not stopped by Ctrl+C (a key); settings only with
  `HOME` set; a path of at most 255 bytes; about 202 KB of its own and 63 KB of shared code with one file open on
  80 x 32.
- Markdown (`ports/markdown/README`, man/markdown.txt): no mouse, no pictures, no browser, no clipboard shared with
  other programs; containers inside containers to 24 levels (a 32 KB stack); a link going up a folder (`../x`) opens
  the wrong file; settings only with `HOME` set; a path of at most 255 bytes; about 242 KB of its own and 136 KB of
  shared code with one file open on 80 x 32.
- Ahiru (`ports/ahiru/README`, man/ahiru.txt): inside the terminal only (no screen or window of its own); no mouse,
  picture previews, sound, ARexx, shared clipboard, background copies or drives for disk images; lha, lzx and zip
  archives read only; AmigaOS's protection letters on the status row; g/ and dt (an AmigaOS path's root and trashcan)
  do nothing; names compared without case; settings only with `HOME` set; a path of at most 255 bytes; folder walks to
  20 levels (the core's MAXDEPTH); about 392 KB of its own and 223 KB of shared code with a folder open on 80 x 32.
- SLIP (DESIGN D19 step 5): 115,200 baud only (Zenix's serial port, D12), static addresses only (no DHCP over SLIP),
  MTU at most 1006, one serial port; while it is up the port is the network's (no `cu`, the kernel log not on the
  wire). The kernel's receive ring is 1 KB (89 ms of SLIP): when netd cannot read for longer (a busy program at its
  level) bytes are lost and counted in `dmesg`, and TCP sends them again. At most 4 interfaces with the loopback;
  `/etc/network/interfaces` holds at most 4 stanzas (the rest reported); only the default route can be set
  (`route`); `ping` sends at most 1,400 data bytes, at most 5 a second for users.
- The network's drivers (DESIGN D19 step 7, architecture.md section 11): 4 claims on the whole machine, one DMA region
  a claim of at most 4 MB, a quiesce program of at most 8 steps (no reads, no tests, no jumps); a driver has at most
  32 receive buffers of 1,536 bytes (frames of at most 1,514 bytes: an MTU of 576 to 1,500), at most 16 entries of
  each kind in one transfer, a frame to send in at most 4 pieces; netd keeps at most 32 frames queued or out with a
  driver (16 for a DMA one) and drops the next (TCP sends it again). Drivers are polled (no interrupts yet, D19 5.4).
  A driver that ends 5 times in 60 s is given up until `ifup`; `ifup IFACE` waits at most 10 s for its driver to
  attach. One search domain, used only for a name without a dot.
- Random numbers (DESIGN D19 9.3, architecture.md section 3): a read or write of `/dev/random` or `/dev/urandom` moves
  at most 4,096 bytes (a short count, as Linux); `/dev/random` waits for 256 credited bits (on a fresh machine that
  is 256 key presses and releases, or 128 s of moving the mouse, which earns at most 2 bits a second, or the seed file
  at the next start); a sample ring of 32 entries (a full one drops
  samples, which then earn nothing); the generator takes a new key from the pool at most once a minute once seeded.
  The seed file is written at every start, at the pool's first seeding and by `reboot`, not at the reset warning
  (the kernel syncs there, it does not write files). The floppy's index pulse is credited only when the driver saw it in a busy
  poll (a write's since the audit of 2026-12-24: a read's wait sleeps a tick at a time, and a pulse
  found at a tick has the tick's time, so it is mixed in for nothing). The sources' real behaviour on the A1200 and the RNG200 are not yet verified there.
- Timer tick 100 Hz to within the E-clock's resolution (latch 7093 on PAL, 709,379 Hz: 99.997 Hz; 7158 on NTSC,
  715,909 Hz: 100.001 Hz); the high-resolution clock (`SYS_hrtime`) is CIA-B's two timers chained, an E-clock count
  that wraps after about 1.7 hours (`bench` converts it with the PAL rate).
  The wall clock does not call 100 ticks a second (it did until the audit of 2026-12-24, DRV-10, and lost 2.5 s a
  day on PAL): it counts each tick's real length in E-clock counts, so it is as exact as the machine's crystal; one
  second in about 340 has 99 ticks (PAL) or 101 (NTSC). `sleep` and the timers still count ticks.
- The kernel is never preempted (audit 2026-12-24 K-11; by design, architecture.md 6): a long system call holds
  every other process until it ends or blocks. The long ones: loading a program whose zeroed memory is megabytes
  (the loader clears it in one go), a `read` of `/dev/zero` into a big region, a blit or Copper write of the
  display server's, and the floppy's busy waits (a written track's 220 ms, else at most about 30 ms since DRV-05).
  A process stuck in the kernel for 10 s is reported with the process table (kdump).
- Error numbers: the kernel and the servers return negative errno values (architecture.md section 7). Still a bare
  -1: `SYS_mountinfo` past the end, `ipc_recv` on a bad port, `port_create`/`port_find`, the internal
  block allocators of ext2.c. `zwhy` shows no text for -1 (EPERM, 1) for that reason: the caller's own words appear.
- Input rings between the interrupts and `kwork`: 128 keyboard codes, 1024 serial bytes; a tty queue holds 1024
  bytes of typed input that no program has read yet. Anything dropped is counted on the kernel log.
- Serial send ring: 4 KB, drained at about 11.5 KB/s (115200 baud) by Paula's transmit interrupt (level 1, one
  interrupt a byte or two while it sends: audit 2026-12-24 DRV-03; before, only the idle loop drained it, so a program
  that kept the CPU all but stopped the sending). FS-UAE's serial port never raises that interrupt: there the idle
  loop still does it, so this is verified on the PC against a model and must be seen on a real Amiga. Until the port has received a byte since boot,
  console output that does not fit is dropped (counted on the kernel log); after that the console waits for it.
- Keyboard: 500 ms repeat delay, 33 repeats per second until `/etc/keymap` says otherwise (50-2500 ms, 2-100 a
  second, D70 stage 12); keymaps `sv` (built into the kernel), `us`, `gb`, `de` in `/usr/share/keymaps`, any other in
  the same text format (the raw keys 0x00-0x3F only); the accent keys that AmigaOS
  treats as dead keys (acute, grave, circumflex, tilde, diaeresis) type the spacing character, there is no
  composition with the next letter.
- Disks: IDE only on an A600/A1200 Gayle (Gayle ID 0xD) and the A4000's port; LBA drives only (a CHS-only drive, as in
  some early A600/A1200s, is refused with a message); PIO polling, up to 256 sectors per command on the Gayle port (one on the A4000's). A drive is given up to
  10 s to start (status 0) and 30 s for any one wait: a drive that never answers holds the boot that long. The A3000's
  SCSI waits once per target ID (250 ms selection timeout) and does not wait for slow drives to spin up.
- The reset warning (Ctrl+Amiga+Amiga) gives init at most 8 s to sync the filesystems; only keyboards that send the
  warning give that time at all (the HRM: not every model). After it, disk writes are refused until the reset.
- Kernel log: 8 KB, kept in the top 16.5 KB of chip RAM (two 8 KB slots: this boot's and the previous one's). The
  previous-boot log needs chip RAM to survive the reset: it is lost after a power-off, and on the PiStorm it is not
  yet known whether a warm reset keeps it. It holds the last 8 KB of the previous boot; the next boot shows its last
  20 lines. A boot that stops before the display only shows its colour (no text) until the next boot. With little chip
  RAM (the kernel or the RAM disk in the top 16.5 KB) the log is not kept there at all.

## The browser (zenith-web; docs/d82-browser.md section 21)

What a page may take, so that a hostile or broken one cannot hold the machine (audit 2026-12-24):

- One page, picture, style sheet or script's answer: the setting `page-max` (auto: a quarter of the fast RAM free at the
  start, 2-32 MB), unpacked. The pictures of a page together have no limit but the memory (the low-memory path).
- Scripts: `script-time` a run (10 s, promises included); `script-memory` a tab, its frames with it (auto: 8-32 MB);
  24 script engines at once in all tabs (a frame past them runs none); 2000 timers a page; 72 KB of stack.
- Frames: 24 a page, 48 in all tabs, 4 inside each other. Tabs: 16.
- Nesting: 120 boxes inside each other are drawn, 512 elements are kept nested by the parser, 24 groups in an SVG.
- `localStorage`: 512 KB a site; the number of sites is not limited, nor is the cookies' file.
- Fetches: 4 at once, 2 a server. A server that says nothing for 60 s, or after 5 minutes has sent less than 16 bytes
  a second, is given up. Not limited: a slow server above that rate, which holds one of the 4.
- Downloads: 8 at once, any size. **A page can start them without a question** when `download-ask` is off (hidden
  frames whose files are not pages), so it can fill the downloads folder's disk; the status line and the bar show it.
- `print()` asks once for each key or click; `window.open()` is not tied to one (the setting `popups`; 16 tabs at most).

## Traps found while building it (details in `Knowledge/amiga/zenix-m0-m3-findings.md`)

- Deep recursion in the shell looked like silent garbage because stacks had no guard (now a guard pattern, checked
  at task switches and system calls).
- The 68020 allows odd-address word/long access, so a "crash test" must use `illegal`.
- Relocation tables must skip debug sections.
- Masking all interrupts for a PIO sector made the serial receive interrupt lose characters; mask levels 1-2 only.
- The boot tables at `0x1000` are in exec's private low chip RAM: the bootblock may only put them there after the
  OS is dead (a 408-byte hwinfo written into a 512-byte block while AmigaOS lived gave a random guru).
- FS-UAE crops the top of the screen; use `DIWV=0x38` for screenshot builds only.
