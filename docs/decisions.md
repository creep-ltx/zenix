# Owner decisions and approvals (the history)

<!-- Moved out of CLAUDE.md on 2026-10-28, word for word (CLAUDE.md points here). -->

Every feature the owner approved, in the order they came, with their conditions. CLAUDE.md "What is approved" names the rule; this file is the record. New approvals are added here, at the end of the list below, in the same style.

## The approvals, from the feature halt of 2026-10-22 on
**FEATURE HALT (decided by the owner, 2026-10-22): no new features - no new commands, system calls, drivers,
options or programs.** Only fixes from `docs/audit-2026-10-22.md`, tests that check them, and documentation
corrections. Merging work that was already built before the halt (the `drivers`, `zenixfs` and `floppy` branches) is
allowed. **Approved exceptions:** booting without a floppy (`zenixboot`, owner 2026-10-23); DESIGN D10 priorities (owner
2026-10-24), to start only after the audit fixing is done and the closing audit report is written.
The boot menu and the dual-boot SD card (owner 2026-10-24: a small boot partition with a menu, the owner's AmigaOS
on PFS3 partitions, Zenix root and /home); the menu program lives with `zenixboot` in `boot/`.
Rebooting between the systems (owner 2026-10-24): `bootzenix` in AmigaOS, `reboot [amigaos]` / `bootamigaos` in Zenix,
through a one-shot note the boot menu reads. Later (not now): a Wasabi-like remote-access daemon for Zenix (needs the network driver).
DESIGN D11 service manager (owner 2026-10-24: design reviewed twice and approved, docs/d11-service-manager.md).
`awk` (owner 2026-10-24: finish the parked `user/awk.c` now, while D11 is built).
**`useradd` and `userdel` approved (owner 2026-10-26):** small commands for root (ideas list), built at once.
**`sudo` approved (owner 2026-10-26, "with users added we also need a sudo command"):** the group wheel, own password, with `gpasswd` and `useradd -G`.
**`sudo` remembers a right password for 5 minutes in the same shell (owner 2026-10-31: "Maybe 5 minutes \"free\" after last successful run"):** a root-only timestamp in /var/run/sudo per user and parent shell, ended by a restart, a moved clock or `sudo -k`.
**Rescue when a boot repair fails approved (owner 2026-10-26):** after D16: a root that fsck.ext2 cannot repair is mounted read-only and boot offers 1 continue read-only (default after 30 s), 2 read-write anyway, 3 rescue shell with the repair commands listed, 4 reboot; `man rescue`. As AmigaOS does with a disk that cannot be validated.
**The 2 MB diet approved (owner 2026-10-26):** after D16: without fast RAM the console defaults to 8 colours (3 planes; 16 with fast RAM); a setting (2/4/8/16 colours, at the next boot, as Workbench's ScreenMode prefs) lets the user choose; the disk cache sized by the machine's memory; login steps aside for the shell. Measured 2026-10-26: Workbench 3.1 on a 2 MB chip-only A1200 leaves 1,737 KB free, Zenix with one login 1,126 KB. Halving the double-height screen buffer: decided after a real-68020 scroll test.
**The network (DESIGN D19) approved with all seven recommendations (owner 2026-10-27, "Yes"):** the stack and SLIP over the serial cable first, the CM4 Ethernet later; an A2065 driver early (FS-UAE tests the Ethernet path); SLIP may take the stock A1200's only serial port; `zenix-slirp` an ordinary Linux program in the repo; a ZenixFS root test-only until block 4; licence notices shipped in every image and bundle; lwIP 2.2 as the TCP/IP code.
**Telnet (DESIGN D20) approved with all seven recommendations (owner 2026-10-27, "Yes to all"):** the client first, a telnet server later (home network, off by default); 8 colours stay the default on the stock A1200; the board is told 80x32; a phone book later; Zmodem only; Amiga-board mode by default, `-p` for PC boards; Topaz only (no shipped Amiga fonts).
**Crypto, ssh and HTTPS (DESIGN D21) approved with all eight recommendations (owner 2026-10-27, "Yes"):** TLS 1.2 now, 1.3 only if a site needs it; the Amiga gets its own ssh key; no key passphrase by default (optional); the clock set from the internet when the network comes up (the battery clock first); HTTPS may take up to a minute on the stock A1200; `zpkg` over plain HTTP from the NAS with signed packages (HTTPS optional); unsigned update bundles refused once signing ships (test builds excepted); `scp`/`sftp` after ssh is in daily use.
**zpkg (DESIGN D22) approved (owner 2026-10-27: "I let you decide those things, but decide it good and professional"; the main session took all seven recommendations):** system updates through one slot file that `zenixboot MKSLOT` makes on the AmigaOS boot partition, its data blocks overwritten in place and nothing else there ever written; packages by family (about 40); the signed list expires 60 days after signing, the PC re-signs weekly; stable from GitHub Pages over HTTPS, testing from the NAS over plain HTTP; `zpkg -Syu` again after a system update restart (automatic later); no install scripts; the previous version of each package kept for `zpkg --back`.
**System updates from Zenix alone (owner 2026-10-31: "We need to fix so zpkg -Syu also update the system. Because we can not rely on boot: because it might not exist. So maybe fix zpkg command, then I'll update using -Syu, get the new zpkg and run -Syu again to update the base and kernel"):** no AmigaOS step by the owner, ever. The main session's proposal (zenixboot makes the update slot itself when it is missing) still needed a new zenixboot copied from AmigaOS once (zenixboot is only installed by hand), so the builder took the other way the design listed (d22 4.5 (a), amendment 2): zpkg writes the update as the two files the owner's zenixboot already reads, `BOOT:Zenix/zenix-update.zup` and its `.sig`, as new files of the boot partition after checking the whole volume, in AmigaOS's safe order, nothing else there changed; the slot replaces nothing and is not built. **Approved by the owner (2026-10-31, "Yes", asked by the main session):** zpkg writing `zenix-update.zup` and its `.sig` as new files onto the card's AmigaOS boot partition (BOOT:) during `zpkg -Syu`, with the whole-volume check first and the cut-safe order (CLAUDE.md's plan for a disk with AmigaOS partitions: these two files, the bitmap and one folder link each, nothing else). The way from the owner's 2026103000 system: `zpkg -Syu` (brings the live package `zpkg-new`), `zpkg-new -Syu` (writes the system), `reboot`, `zpkg -Syu`; afterwards `zpkg -Syu`, `reboot`, `zpkg -Syu`. Machines started from the floppy get their programs, never the system (zpkg says so). To be reviewed by the main session before merging.
**NFS (DESIGN D23) and the remote control (DESIGN D24) approved with their recommendations (owner 2026-10-28, "Yes"):** NFS: programs wait while the NAS is off (Ctrl-C or kill -9 stop them); a Synology folder `zenix` exported only to the Amiga's address, Zenix users mapped to the owner's NAS user. Remote control: Zenix speaks the owner's Wasabi protocol (version 1) and Wasabi gets the small additions D24 section 11 lists; unencrypted for now (its own key and port, home network only, off by default; an exception to "the A1200 only encrypted" while it runs Zenix), encryption later; later, a panic during an unattended test resets into AmigaOS after 30 s. **The demo floppy (DESIGN D25) is postponed (owner 2026-10-28, "skip demo floppy for now"):** its design stays; nothing of it is built until the owner says; its questions stay open. **The C library (DESIGN D27) and the console's UTF-8 and fonts (DESIGN D28) approved (owner 2026-10-28, "yes for all questions"):** picolibc as the C library (the main session's choice, for D27 3.3's reasons); Ahiru and the CFile core published in Zenix's tree under MIT, the owner's programs one source with a copy in Zenix; UTF-8 everywhere like Linux with Latin-1 text still readable, other alphabets as a box for now. Both are block 3, built after block 2's audit. **Wasabi 0.11b3 (the client's additions for Zenix, D24 section 11) pushed to Wasabi's public main with the owner's yes (2026-10-28), no release.** **Sumi as a command (main session, 2026-10-29, under the owner's yes above to "your own programs ... Zenix carries a copy"):** `/bin/sumi` in UAPPS, built from the pinned copy in `ports/sumi` (D27's "Sumi on Zenix").
**Colour console approved (owner 2026-10-25):** colours in the text console (ANSI colours, for `ls`, `grep`, the prompt,
`less`); a design note first (a DESIGN number, reviewed), then built. **The shell's memory** (a fix, audit 2026-10-25
'found while fixing'): sh grabs a fixed arena of 64-256 KB per shell and parses a whole script at once; make it grow on
demand, give memory back, and read scripts a piece at a time.
**The order of work is approved (owner 2026-10-25): docs/ROADMAP.md "The order of work" - always the next item when
one is done; and the versioning model there ("Versions and updates").**
**Pace (owner 2026-10-25):** steady progress every day, done properly, never hasty: "an absolute epic operating system
for the Amiga". Every day ends with something finished and merged, and a short status for the owner. Care matches risk:
two independent design reviews for deep core changes (kernel, loader, updates), one for features; every change has tests;
every merge gets the full suite; a focused audit after each big block, its findings fixed at once.
**The week of 2026-10-26 (owner at work until Friday 2026-10-30; the order, not the speed: when a step is done the next starts at once):** Sun D13 merged, shell memory fix started; Mon shell
fix merged, colour console designed; Tue colour console built; Wed self-updates design (two reviews); Thu self-updates
building starts, and the owner's Friday package ready (card update, DoM image, checklist, cable and cu instructions).
**Order after D13 (owner 2026-10-25: "fix things when we find them"):** first the shell's memory fix, then the
self-updates design note (then build), the colour console, then the network driver. Rule from then on: a problem found
during other work is fixed next (or now if small), not parked behind new features; the owner's weekend 2026-10-30/31: card update, serial cable and `cu`,
the DoM on the stock A1200 and the Apollo 060 (D13 measurements).
Next approved, in this order after D11 (owner 2026-10-24): **D13 shared libraries and shared program code** (one copy in
memory of libz and of a program several processes run, as AmigaOS libraries and pure programs; design note first,
reviewed, before code; it comes before the self-updates so the updater ships the final program format), then Zenix
installing updates by itself (no card swaps), then the network driver.
**Standing order (owner 2026-10-24, away from home):** when D11 is merged, first a **focused audit** of everything
changed since the audit closed (D10, the boot menu and reboot, D12/cu, awk, G1/G3/G4, D11): one independent reviewer,
findings fixed, tested and merged; then start D13 without waiting for the owner:
review the design note (an independent review, fixes, a second look), then build stage 1 step by step in FS-UAE. The
A1200 measurements (note section 8) wait until the owner is home; nothing is written to the owner's card meanwhile.
**Terminal use from the A1200 (2026-10-24).** Approved: a serial terminal program (Zenix to the PC over the null-modem cable, from
the weekend of 2026-10-31); then the same over the network; then a console good enough for Claude Code's screen
(colours, stand-ins for its Unicode symbols).
Only the owner lifts the halt; a session never decides on its own that it is over. Unfinished work stays
parked. Order of the fixes: batches A and B, then the first PiStorm boot, then C,
D and E.
1. **Batch A** - first-boot blockers (cache flushes, `cpusha`, `-m68020-60`, keyboard timing, Amiga Swedish keymap,
   the RAM-disk image, bootinfo/Gayle/floppy motor). Without these the PiStorm boot fails.
2. **Batch B** - memory foundations (libz `malloc`/`free`, `mem_alloc` overflow, interrupts only queue input, the
   lost wakeup, stack-hungry tools, the ZEXE loader checks).
3. Then the first boot on the PiStorm with `build/zenix-ram.adf`, following the checklist in the audit (Part 4).
**Text console = Unix/Linux style (owner, 2026-10-23):** ten virtual consoles on Amiga+F1..F10, each with its own login
prompt; no bar, no Amiga+Return, no workspaces outside the future desktop. Never add desktop features to the text console.
Mark each fixed item in the audit file in the same commit as the fix. When a batch is done, say so in ROADMAP.md.
After the first real boot, the next goals are: a terminal the owner can live in on the real machine, then ZenixFS as
root, then the desktop (ROADMAP phases).
**Amiga demos on Zenix approved and moved up (owner 2026-10-29, "I would like to be able to watch an Amiga demo in Zenix. That would be amazing. So yes, please move it up"):** ROADMAP block 3½, right after block 3's audit; a design note first, reviewed twice; bare-hardware demos first, demos needing AmigaOS's libraries later.
**The demo command is called `amiga` (owner 2026-10-29, asked "which one is the best option", the main session recommended it):** `amiga FILE.adf` boots a disk image, `amiga PROGRAM` runs an AmigaOS program file; Zenix also hands an AmigaOS program typed by name to `amiga` (its file magic), as Linux does with Wine; Ahiru later calls the same command.
**The music player, the IRC client and the e-mail client postponed (owner 2026-10-29: "Music player, IRC, email, can wait"):** out of block 3; block 3 is now the C library, UTF-8, the owner's tools (Sumi, Maki, Markdown, Ahiru, `ctop`) and its audit. Their new place in the order is the owner's to set.
**The three postponed programs come later, unscheduled (owner 2026-10-29: "can be added later. I want to have a nice and stable base first").** **D27 step 5 (the switch) is a measurement first:** the size table of every program built both ways now; the switch itself only if the numbers are a clear win and the stock A1200's timings agree (owner's hardware time); otherwise both libraries stay.
**`amiga` runs executables only, for now (owner 2026-10-30: "can we just focus on the running executables for now?"):** `amiga FILE` (or the program's name alone) runs an AmigaOS executable, a demo, a game or a tool alike: no subcommands, no kinds of program. Disk images (ADF) are left out (a Gotek runs those already); later only if the owner asks.
**No `amiga` command for now (owner 2026-10-30: "if Zenix can run Amiga binaries directly, do we really need the Amiga command?"):** an AmigaOS executable runs by its name like any program; the hand-over (Zenix steps aside, the program has the machine, Zenix comes back) is an internal part of Zenix, not a command to type. A command comes only if options are ever needed. This replaces the two `amiga` entries above.
**Demos first, on machines with fast RAM (owner 2026-10-30: "most people that are watching demos have at least 030 with minimum 8 megabytes of fast RAM ... The main focus first, before anything else, is run an Amiga demo"):** the first version targets machines with fast RAM (Zenix parks itself there and hands the demo all of chip RAM); a stock A1200 later if at all. Later, as ideas: an installed AmigaOS partition mounted with its assigns for system-friendly programs (after block 4's FFS/PFS3), and an AmigaOS kernel of Zenix's own running alongside (docs/future-ideas.md).
**The Amiga layer is ZINE, with a `zine` command (owner 2026-10-30, "Zine is a good name ... You need to help me decide"; the main session's recommendation):** ZINE ("ZINE Is Not an Emulator": Zenix hands over the real hardware; a zine is also the demoscene's disk magazine). `zine PROGRAM` is the clear, official way (and where options go later, e.g. a system-friendly mode); typing an AmigaOS program's name alone also works, Zenix calling `zine` for it (its file magic 00 00 03 F3), and says "ZINE: handing the machine to NAME". This replaces the "no `amiga` command" entry above.
**ZINE's five questions answered (owner 2026-10-30, "I agree on the five questions"; DESIGN D29 section 15):** (1) root and a `zine` group may hand the machine over, only at the Amiga's own console or through Wasabi, never from ssh, telnet or serial; (2) all of Zenix is paused while the program runs; (3) files the program writes are gone afterwards, Zenix's disks untouched; (4) on the 1260 ZINE may use the owner's own `68060.library` copied into `/etc/zine/libs/` (never shipped); (5) during a program Ctrl-Amiga-Amiga means "back to Zenix".
**ZINE runs the program under Zenix, no restarts (owner 2026-10-30: "This demo runs under Zenix. Zenix just pointing the demo to the hardware that it needs"):** D29 revision 2's design (Zenix sleeps, the machine restarts into the ROM's AmigaOS and back) was not what the owner wanted and is replaced: Zenix stays in charge, loads the AmigaOS executable itself, gives it a small AmigaOS of Zenix's own (the calls demos use: memory, taking over, graphics/blitter/copper, files) and the hardware it asks for, and when it ends puts its own screen, keyboard and interrupts back and carries on at the prompt. The five answers above stay where they still apply; D29 is rewritten (revision 3).
**ZINE revision 3's questions answered as recommended (owner 2026-10-30, "your proposals are fine"):** (1) no starting under ZINE through `wasabi run`: only at the console (typed there or through Wasabi's keys); (2) Ctrl-Amiga-Amiga during a program is a clean restart into Zenix (disks saved first, open programs lost), on every machine: the reset-capture hook ("path B") is dropped (a safety check stops building reset-surviving capture code, as boot viruses use; 2026-10-30); `zine` says so before it hands over; (3) others logged in (ssh, telnet) are warned and paused; (4) the free NDK 3.2's interface files (includes, .fd) may be used for names and numbers only, never code.
**ZINE: one more try after the second safety stop (owner 2026-10-30, "Try"):** the step 2-3 helper was cut off by a safety check (cause not stated). The work goes on once, in small, plainly described pieces; if a safety check stops it again, ZINE is parked and nothing is reworded to get past it.
**Supplementary groups approved and built (owner 2026-10-31: "The kernel must be able to handle users being in more than one group."; on the pace: "The progress overall is very slow. It feels like we are way too careful."):** up to 8 supplementary groups a process (`SYS_groups` 94), set by login, su and sudo from /etc/group, counted in every permission check; sudo's wheel and zine's group now read the kernel's list (so the zine entry's "one group a process" below no longer holds). Built on branch groups with targeted tests only, no reviewer (the owner's pace).
**The group `zine` built (2026-10-31, owner: "Why is zine only runnable with sudo?"):** `/bin/zine` set-user-id root checks root or the group `zine` itself (the kernel has one group a process), reads the program and its folder only where the real user may; `zine::11:` in the images' /etc/group (a machine installed before adds the line itself). **ZINE resumed and merged (2026-10-31, owner "Try again", then "When I wake up I want Amiga demos working"):** the main session built steps 2-3 itself in small plainly described pieces, without a safety stop; four demos run in FS-UAE (d29 16.3). The earlier entry: **ZINE on hold, not dropped (2026-10-30):** the one more try was stopped by a safety check again before any new code. The owner did NOT agree to stopping ZINE ("I didn't agree to stopping anything"): it stays on the roadmap, held only because the build cannot go on past the check; its untested work stays on branch zine02 (not merged). Nothing is reworded to get past the check; it resumes if the check stops blocking it.
**FAT built first in block 4 (ROADMAP item 4, approved 2026-10-25; the owner delegated the details 2026-10-31, "way too careful"):** `/sbin/fatd`, FAT12/16/32 with long names, read and write, a file service; docs/d30-fat.md has the decisions (CP437, the crash order, the boot sector never written, a dirty volume read-only unless `-o force`). FAT's own numbers: none claimed.
**OFS and FFS next in block 4 (ROADMAP item 4; the owner delegated the details 2026-10-31):** `/sbin/ffsd`, `mount -t ffs`, read all of `DOS\0`-`DOS\7`, write `DOS\0`-`DOS\3` only with `-o rw`; docs/d31-ffs.md has the decisions (a whole-volume check before a writable mount, the bitmap flag never cleared, the crash order, a directory-cache volume never written, no `ln`). Numbers claimed: none.
**PFS3 next in block 4, read-only (ROADMAP item 4; the owner delegated the details 2026-10-31):** `/sbin/pfs3d`, `mount -t pfs3`, reads every PFS3 volume its tests reach, no write code exists and `-o rw` is refused: the owner's real AmigaOS lives on PFS3, and this is to let Zenix read it. Written from the format's facts (the licence, docs/future-ideas.md), no PFS3 code; docs/d32-pfs3.md says exactly how the facts were obtained, for the owner to read before Zenix goes public. Numbers claimed: none.

**LhA and LZX unpacking next in block 4 (ROADMAP item 4; the details delegated, and a public-release blocker, owner 2026-10-30):** `unlha` and `unlzx` (`lha` would promise making archives, which is out of scope), one program, unpack only, replacing Ahiru's old readers derived from LHa for UNIX and unlzx with a clean rewrite from public descriptions and experiments on what the real programs write; docs/d33-archives.md has the decisions and every source, and says plainly what cannot be proved about a writer's general knowledge. The owner's CFile repository still has the old readers.
**ZenixFS as the root next in block 4 (ROADMAP item 4; the details delegated by the owner 2026-10-31, "decide details yourself"):** built, in FS-UAE and on the host, docs/d34-zenixfs-root.md. Choosing it for the owner's root stays the owner's decision; nothing written to the card. Decided here, for the record: the variant kernel as a second system bundle (`systemz`, not a boot module: D19's open question 5); `zpkg` works on a ZenixFS root; no check at boot after a cut, the rescue choices only for a root that can only be read, without "read-write"; a repair refuses rather than guesses, also past one commit back. Found on the way and fixed: `zenixfs_rebuild_bitmap` freed everything under a damaged node, mount took a root newer than its commit, `get` left wrong files.
**Root's home is `/root` (owner 2026-10-31: "if that is what the Linux and BSD do, then that is what we will do also"):** not `/`, and not `/home/root`, because `/home` can be a separate partition that fails to mount in a repair boot. The base package brings `/root` (mode 700); released builds (`RELEASE=1`) have the line in `/etc/passwd`; a machine whose `/etc/passwd` was changed keeps its own line until edited, as for any config file. Test builds still log root in at `/` (their scripts wait for `zenix:/#`); users-test checks the released line.
**The installer next, the last of block 4 (ROADMAP item 4; the outline is the owner's, future-ideas.md: "an installer (partition, format, copy, boot menu)"; details delegated, "decide details yourself"):** `zinstall`, docs/d35-installer.md. Decided here, for the record: free space is the default; an existing partition only by typing its name; a whole disk only by typing `ERASE ide0`, never with a FAT partition on it; one sector write turns each table old to new, and the boot partition becomes bootable last; ext2 the default root, ZenixFS offered with its memory cost and the plain statement that it has not run on real hardware; AmigaOS stays the menu's default on a dual-boot disk; files from the install floppy set or, on an existing Zenix, the zpkg repository. Numbers claimed: none.
**The 68060's data cache on (owner 2026-11-04: "yes to 060 cache"; ROADMAP's real-hardware findings of the same day):** on a real 68040/68060, fast RAM above 16 MB cached through the transparent translation registers with the MMU off, chip RAM and every I/O uncached, docs/d37-data-cache.md; the details decided in the note: copyback by default (write-through and off by zenixboot `DCACHE=WT|OFF`, off also with the left mouse button held at boot), the 060's store buffer, branch cache and superscalar dispatch with it, a self-test at every boot, 68020/68030 and Emu68 unchanged. Numbers claimed: bootinfo `+0x84` `kopts` and its bits 1 and 2.
**The FA411 driver after the installer, the last of block 4 (owner 2026-11-03: "do the FA411 driver after the installer"; recorded in ROADMAP item 4 the same day):** `/sbin/net/ne2000`, docs/d36-pcmcia-ne2000.md, the details decided in the note as for the rest of block 4. Decided there, for the record: polled, as every driver today (no `DRV_IRQ` yet); the slot is one more device `DRV_CLAIM` names (`DRV_PCMCIA`), refused with memory in the slot's addresses; only a card whose CIS says network is touched; the AX88x90 configured as Linux's `axnet_cs` does, a card without a PHY read as a DP8390; the card may leave and come back while the driver runs. Numbers claimed: none (an existing error number, `-EADDRINUSE`, for the clash).
**The plipbox driver (owner 2026-11-04: "I've connected the plipbox. Maybe we can get it on also while we wait?"):** `/sbin/net/plipbox`, docs/d39-plipbox.md, Ethernet through the plipbox on the A1200's parallel port, built on branch plip while the FA411's real-hardware run waits; the details decided in the note as for block 4. Decided there, for the record: plipbox 0.6's protocol; polled; the kernel claims only the port's CIA bits and counts the ACK line's edges (`DRV_PARPORT`, `DRV_PARACK`); sends in bursts, receives handshaked; the box's own MAC kept unless `mac=` is given.
**The desktop before the first public release (owner 2026-11-03/04, ROADMAP block 5):** "I want a desktop before a public release ... starting with a small minimal desktop with floating windows. Something classic but modern."; "it's a Unix-like system. Several desktop choices are expected." (so the display server and the desktop are separate programs with a documented protocol; the floating desktop first, an i3-style tiling one later); flat design "with a hint of depth" liked. First a design note with looks to choose from: DESIGN D38, docs/d38-desktop.md (revision 1, 2026-11-04). Nothing of it is built until the owner has picked a look and answered the note's questions.
**The desktop's look (owner 2026-11-04: "A as default, B and E as themes"):** (a) flat with a hint of depth is the default; (b) Workbench-cleaner and (e) Platinum (Mac OS 8-9) are themes, D38. (c) and (d) are not planned.
**A graphical login (owner 2026-11-04: "let Zenix boot and present the user with a graphical login screen ... just like a modern Linux machine"):** `dlogin`, after the first desktop works, D38 revision 3. Text or graphical boot is one line in `/etc`.
**The desktop's name (owner 2026-11-04: "Zenix Desktop is a good and clear name. zdesk/ztile are good commands. It's decided."):** Zenix Desktop; `zdesk` (floating), `ztile` (tiling, later). D38 revision 4.
**`conmirror` (2026-11-04, a fix from the owner's real-hardware findings, "root needs a command to switch the copy off" in ROADMAP's list):** `conmirror off|on`, root only, switches the console's copy to the serial port; the copy also stops waiting for the port when nothing was received for 10 s. D28 section 20.

**The installer's manual layout (owner 2026-11-04: "Zenix needs to be able to be pointed to 'use this as boot (keep/format)', use this as root (keep/format), use this as home (keep/format), and every option in between. Any modern OS lets me set up my HDD just how I want"):** besides the suggested layouts, `zinstall` lets the person pick any existing partition for each role (start-up, root, /home), each kept or formatted, on RDB, MBR (type 0x83 ext2, a 0x76's inner partitions) and mixed cards such as the PiStorm card (FAT32, a 0x76 with BOOT and Share, ext2 root, ext2 home); the boot menu's start-up partition can be the existing BOOT. The package-server question goes in with it. D35 gets a section first.

**The demo floppy's desktop edition (owner 2026-11-04: "We have a desktop. Now can we have a demo disk that boots into the desktop? ONE adf. With ahiru, Sumi, ctop, preferably."):** approves the edition D25 foresaw for block 5 and lifts the 2026-10-28 postponement for it (the text edition, D25 Part 2, stays postponed). D25 revision 3, Part 1, measured first; the details decided there (delegated, as for the rest of block 5): one DD ADF for the minimum (4 MB fast RAM; less refused with a message); the whole disk unpacked into a RAM root at boot by a stage 2 loader with deflate (`tinfl`), the kernel unchanged; the guest logged in by dlogin's new `autologin`; USA keyboard with Svenska in the menu (`CON_KEYMAP`, `loadkeys`); netd finds a card and asks DHCP by itself; `wget`, `ssh`, Maki and Markdown left out (no room on DD). Built in the note's section 10 order, next in block 5 after the desktop's real-hardware findings. Numbers to claim: `CON_KEYMAP`, `/etc/dlogin`'s `autologin`, the drivers' exit status 69 (each in its step's commit).
**The demo floppy's desktop edition, the owner's answers (2026-11-05: "1. USA 2. DD 3. Yes yes, I know."):** the keyboard defaults to USA (Svenska in the menu); a DD disk (880 KB: no wget, ssh, Maki, Markdown); the source goes public before the first hand-out (GPL), not before building. D25 revision 3 section 12.
**Both demo floppies (owner 2026-11-05: "Maybe do both DD and HD floppy."):** `make demo` builds the DD edition (880 KB, as decided) and an HD edition (1.76 MB) with what the DD one leaves out: wget with its certificates, ssh, Maki, Markdown, ZINE, plipbox, the disk tools.
**What goes public (owner 2026-11-05: "I think that the only adf we need to offer when it goes public is the demo dd/hd"):** the public release offers the two demo floppies only (DD and HD), not the four install floppies. No installation is offered at first (owner 2026-11-05: "No, we do not need to offer an installation at first."): the demos are for trying Zenix; neither carries `zinstall` for now, and the public package server is not needed for the first release. The install floppies stay a build target for testing.
**Screen modes and preferences (owner 2026-11-06: "We need to be able to select screen modes... at least PAL hires and interlaced." Then: "It must also be possible to set screen modes, fonts, and everything like that in both console and desktop. And test/use/save/cancel options..."):** PAL hires and hires interlaced (NTSC by detection) for the desktop and the text console; preferences for the screen mode, fonts, colours and the like, for both, in the AmigaOS manner: Test (apply for now), Use (apply until the next start), Save (apply and keep), Cancel (go back). The desktop's mode first (D38), then the preference programs (a window for the desktop, a text screen for the console) and the console's live switch.
**A place for fonts (owner 2026-11-06: "We need a place for bitmap fonts, and later a place for TrueType fonts. So I can copy over my cool Amiga fonts to zenix."):** `/usr/share/fonts/amiga/` takes AmigaOS bitmap fonts exactly as they are in FONTS: (NAME.font plus the NAME/SIZE files), copied over unchanged; `/usr/share/fonts/truetype/` for TrueType later; `~/.fonts/` the same per user. The console's own format stays in `/usr/share/consolefonts/` (D28). Zenix reads Amiga .font files directly (a reader, no conversion step), and the font preferences list what is in those places, for the desktop and, for fixed-width fonts that fit its cell, the console.
**The preference programs' choices (2026-11-07, delegated with the request of 2026-11-06; D38 "Preferences", D28 22):** `deskprefs` (a window, the Zenix menu's Preferences) and `conprefs` (a text screen), Test/Use/Save/Cancel with AmigaOS's meanings. Decided: a user's Save goes to `~/.config/zdesk/screen` and `~/.config/zdesk/theme` (as zdesk's other files, no `sudo`), root's to `/etc/zdesk/`; zdesk applies the user's screen file when a session starts, so Use lasts for the session (also under dlogin); the desktop's colours are chosen as a theme, not pen by pen; the console's settings are root's (one screen for all ten consoles), its Use kept in `/var/run/console` until the next boot; a broken settings file is one line at boot. The console's interlaced mode (`CON_MODE`) is built since 2026-11-12 (D28 22; it waited for kernel room until then).

**ZINE runs more than one task (owner 2026-11-11: "And yes, we want elude demos with sound."):** a program's second process (dos CreateNewProc/CreateProc, exec AddTask) runs for real inside ZINE's session: task switching on Wait and preemption by priority from interrupts, as d29 16.15 sketches (about 2-3 KB of the blob), so Elude's demos play their sound. The owner also reported (same day) that the fonts, the preferences, the faster console and the ZINE rounds up to 2026-11-11 work on the real A1200; the 68040/68060 support packages are still untried on the Apollo 1260.

**Sound, roadmap block 6's sound part (2026-11-12, the order of work approved by the owner 2026-10-25; the details delegated, decided by the builder, docs/d40-sound.md revision 2 after one independent review):** a Paula server `/sbin/sndd` (port `audio`, a D11 service, nice -10) with a claim of Paula as the kernel's only part (`DRV_PAULA`; no interrupt code: sndd reads Paula's request bits at times computed from the E-clock, which is exactly Paula's clock / 5); channels allocated, not mixed (two PCM streams on the pairs 0+1 and 3+2, or one module on all four; the first comes first, -EBUSY after); PCM double-buffered in chip RAM with 60 ms halves by default (`play -b` for more: the kernel's long sections, a floppy track read, can starve sndd); a module's ticks computed by `modplay` and applied by sndd from a queue of 16 frames on the 100 Hz tick (exact tempo on average, each tick within 5 ms; 125 BPM falls on every second tick); no audio group: any user may play (no MMU: a group would guard nothing, D8), root may use any stream; no `/dev/audio` (the raw path is `play -r` from standard input; a device would be kernel code); the bell silent while sndd holds Paula, sndd ending after 30 s with no stream so it comes back; ZINE: sndd stopped and killed before the hand-over, started again by the next call (clients open a new stream); `play` for WAV (PCM 8/16-bit), 8SVX (plain, Fibonacci, stereo) and AIFF/AIFF-C (NONE, sowt), rates above Paula's divided by a whole number with averaging; `modplay` for ProTracker 4-channel modules (M.K., M!K!, 4CHN, FLT4 and the old 15-sample format) with the classic effects, E0, E8 and EF not done. Written clean: the replayer from the format's documentation and ProTracker's documented behaviour, no player's source read; the test sounds and module generated (tools/mksound.py, tools/mkmod.py).

**Memory protection, roadmap block 6's next item (2026-11-12, the order of work approved by the owner 2026-10-25; the details delegated, decided by the builder, docs/d41-memory-protection.md revision 2 after two independent reviews):** on a 68030/040/060 whose MMU passes a boot probe, identity mapped (protection, never translation: the single address space, spawn, shared code and ZINE unchanged), one shared tree with 4 KB pages over the memory pools, the kernel through the transparent translation registers set for supervisor accesses only; protected processes (every program a user runs) see only their own memory, their code read only; system processes (the service manager's servers, reserved ports, drivers, `CON_GRAB`, a mounted port's server) see everything, as before; a protected server sees its client's memory while it holds the request; a stray access ends the program with a line naming whose memory it was (status 139). **Off by default** (`zenixboot MMU=ON`, bootinfo `KOPT_MMU_ON` 4 / `KOPT_MMU_OFF` 8; a kernel file's default by `tools/kopts.py`), because it has never run on a real 68030/040/060 and a wrong descriptor would stop the machine at boot: **it needs the partner's look on the 1260 (d41 section 18) before it is turned on by default.** Not used under Emu68 (no 68k MMU there) nor on a 68020.

**RTG, roadmap block 6's next item (2026-11-12, the order of work approved by the owner 2026-10-25; the details delegated, decided by the builder, docs/d43-rtg.md revision 1 after one independent review):** the desktop on a graphics card's screen that AmigaOS's Picasso96 set up, handed over by `zenixboot RTG` (no mode setting of our own: any Picasso96 card's hi- or true-colour screen; CLUT refused), drawn by the CPU into pens in fast RAM and converted into the card's pixels by changed rectangles; the text consoles stay on the chipset; on the PiStorm the HDMI switched between the two pictures with the consoles (the HVS's display-list register, the values zenixboot read); no kernel change; the pointer scaled from the chipset's (exact steps would need about 30 kernel bytes: a question for the partner, d43 13). **It needs the partner's PiStorm for its first real run (d43 section 11).**

**CD-ROMs, roadmap block 6's next item (2026-11-12, the order of work approved by the owner 2026-10-25; the details delegated, decided by the builder, docs/d44-cd.md revision 1 after one independent review):** an ATAPI CD drive on the A600/A1200's IDE port (the slave, or the master alone), found at boot; the kernel only moves packet commands for the disk server (`SYS_atapi`), diskd serves the drive as `cd0` (read-only, 512-byte sectors over 2048-byte blocks, a changed disc making an older mount answer "stale"), `/sbin/iso9660d` reads ISO 9660 with Rock Ridge, else Joliet, else plain names, read-only; no tray lock and no eject command; volumes up to 4 GB; the first session of a multi-session disc; no audio. 2.4 KB more kernel on every machine (the mount tests' RAM disk 692 -> 689 KB). **Never run with a real drive: d44 section 9 is the check.**

**Boot memory given back, after the block 6 audit (2026-11-12, decided by the main session under the delegation for audit findings; docs/d45-boot-memory.md revision 2 after two design and two code reviews):** the boot-only kernel code, stage0 and the built-in `boot` program in one span at the end of the kernel image, the CD packet code in a second; both reserved at `mem_init`, filled with `ILLEGAL` and freed when the idle loop starts (the CD span only when no drive answered); `tools/check-init.py` fails any build where code that runs after boot can reach a span. 26,048 bytes more free RAM on a machine without a CD drive for 604 more kernel bytes. The demo floppies carry a displayd built without RTG (`-DNO_RTG`; their bootblock writes no card record): 5,300 bytes less on disk, 4,956 less in RAM. Dropping the MMU code on machines without protection (about 4.3 KB) is left as a follow-up (d45 section 4).

**USB, roadmap block 6's USB item (2026-11-12, the order of work approved by the owner 2026-10-25; the scope set by the main session from the partner's answers; docs/d46-usb.md revision 2 after two independent reviews and two code reviews):** the partner 2026-11-12, as relayed: "Mostly USB sticks, mainly a 128 GB Corsair GTX formatted exFAT"; "The PiStorm has 1 USB socket"; "On AmigaOS they use Poseidon only for USB sticks"; "No USB card for the 1260". So the first version is the BCM2711's xHCI on the CM4's one USB 2.0 port (a PiStorm under Emu68 only) and one USB stick plugged straight in, read-only: `/sbin/usbd`, the D11 service of port `usb`, polled, bulk-only transport with INQUIRY, TEST UNIT READY, REQUEST SENSE, READ CAPACITY (10) and (16), READ (10); the stick in the disk server as `usb0`, `usb0p1`, ..., both ways by posts (usbd never waits for diskd). Keyboards, mice and hubs dropped for now. The kernel's 3.4 KB (2.3 KB of it the built-in diskd's, 0.7 KB boot-only) accepted by the main session; the mount tests' RAM disk 688 -> 685 KB. exFAT is the next item, its own design note (d46-usb.md section 10). Writes (U4) after the stick has been read right on the real machine.

**Block 7's choices (the partner 2026-11-13, answering docs/d52-self-hosting.md's questions):** (1) "Yes" to our own assembler `zas` and the tcc compiler with a 68k back end of our own (not vasm/vbcc, whose terms forbid shipping them inside a GPL-2 system without their authors' consent); (2) "Yes" to a live debugger with kernel support (stopping a process, single steps, breakpoints, a private copy of shared code), after a design note with two independent reviews; (3) "Both?" on the fun: taken as Lua games with windows and sound and the classic terminal games (BSD games, Frotz), the Zenix intro after them (it waits for D50's full-screen call); (4) "Yes" to scripts started by their `#!` line.

**`show` opens a picture on a screen of its own by default (the partner 2026-11-17, D50 question 1 answered):** asked whether the picture viewer should use its own screen by default, the partner said: "Default I think, just as on Amiga os." So `show PICTURE` (and `files` starting it) opens its own screen with the picture's real mode and palette; `show -w` opens the window; `-s` is still accepted (the default); a picture that cannot have its own screen (24-bit, super-hires, over 32 colours on OCS/ECS, a graphics card) falls back to the window with "(no screen of its own: ...)" in its title. docs/d50-viewers.md, d55-screens.md section 11, man/show.txt, features.md.

**New approvals (the partner 2026-11-17: "We want a mod/tracker music player, we want an IRC client, email, writing to usb-drive, loading debugger only when used."):** (1) a tracker music player beyond `modplay` (more module formats, a player UI in the terminal); (2) an IRC client; (3) an e-mail client; (4) writing to USB sticks (D46's write step, and writes on the sticks' filesystems: FAT, exFAT); (5) the debugger's kernel code (D54) loaded only when a debugger is used, not resident on every machine. Lifted from "postponed, can wait" (2026-10-29) for (1)-(3). Each gets its design note first; the order is set by the main session.

**The order to 1.0, and D57 (the partner 2026-11-17):** "The one thing that I would like us to do first is real MMU memory protection on by default for computers that has an MMU. You need to test this in the emulator ... using a good emulator and for all the different CPU models." Then the approved programs (the tracker player, the IRC client, the e-mail client), "And then when that is done, I think it's time for the first release. And after the first release, we can start working on" D57, ZINE's guest mode (Amiga GUI programs on the desktop). D57's questions answered: "I think your plan is a good plan, and I agree with those things. Open MUI license is no problem": guest mode beside take-over mode, chosen by where a program starts; one process per Amiga program (sharing later); Amiga-style frames for Amiga programs; ASL-style requesters; the looks may keep colours 0-3 Workbench-like (an option); OpenMUI as the guests' MUI, its own package; the user's own AmigaOS libraries usable as an option, never shipped; building approved after 1.0, the groundwork and step (a) first.

**Full memory protection (the partner 2026-11-17):** "the memory protection should be like real full memory protection, like you expect from a modern operating system. We are trying to build a modern operating system for an ancient computer." So D41's limits (system processes and servers see all memory, a protected server sees its client's whole memory while it holds a request, root's raw powers) are to be closed on machines with an MMU: every process, servers and drivers included, sees only its own memory plus what it is explicitly given (a client's buffer for one request, a driver's own device registers), and the kernel is protected from all of them. A design note with two independent reviews first (it changes D1's pointer-passing messages and D8's trusted servers); built before 1.0, after D41's default-on step. Machines without an MMU keep working as today.
**Memory protection on by default, the details (2026-11-17, delegated with the partner's order of the same day; decided by the builder, docs/d41-memory-protection.md section 19 after one independent review):** on by default where the CPU is known to have an MMU: a 68030 (its probe is safe on a 68EC030), a 68040 whose FPU answers, a 68060 whose `PCR` says 0x0430. An LC or EC 68040/68060, which only the MMU's own instructions tell apart (undefined on the EC parts), is left alone unless `zenixboot MMU=ON` asks, keeping D41's promise that an EC part gets no MMU instruction unasked; a 68LC060 owner adds `MMU=ON`. `MMU=OFF` and the left mouse button turn it off. Tested on every CPU model in FS-UAE and Amiberry (the EC parts in Amiberry only, FS-UAE has none). Numbers claimed: `KOPT_MMU_AUTO` 16, in the kernel file's default only.

**D60 full memory protection approved (the partner 2026-11-22: "Go for it"),** as planned in docs/d60-full-protection.md revision 2, before 1.0: every process confined, lends per request, drivers limited to their devices, root through checked doors. The display server keeps the custom chips (blitter/Copper, so chip RAM) in 1.0, as the note's honest limit; the checked blitter and Copper (stage 7) after 1.0. The remaining open questions of d60 §13 decided by the main session, the stricter choice wherever nothing breaks.

**Screen settings and the mouse (the partner 2026-11-23):** "I want a settings program for setting screen sizes / modes in the console and the desktop. And honestly, the mouse handling in the desktop is sub-par and has always been, it just hasn't been my focus since we realistically have zero gui programs." Approved: one settings program for the console's and the desktop's screen modes and sizes (replacing or joining conprefs/deskprefs, one-system conventions), and a rework of the desktop's mouse handling. Each with a design note first.


**Screen-mode settings, started (the partner 2026-11-27: "Start the screen modes prefs. It must work both in console and in desktop to set the screen mode and things."):** one program over one engine, three faces as Linux and AmigaOS do it (the engine under KMS/vconsole and xrandr/a Displays panel; AmigaOS's one ScreenMode prefs): a desktop window, a full-screen text form on the console, a command line for scripts; it takes over conprefs and deskprefs (their settings carried over). Design note first.

**A native graphics driver for the PiStorm (the partner 2026-11-27: "We need to make graphics drivers for the PiStorm, so that I can list and select screen modes."):** Zenix's own driver for the Pi's VideoCore (the HVS display list, the firmware mailbox, the monitor's EDID), so screenprefs lists and sets the PiStorm's real screen modes without relying on the Picasso96 screen AmigaOS left (d43 §12's "later" item). An optional driver like genet (nothing in the base depends on the Pi); design note with two reviews first; built after screenprefs (D62), which offers its modes.

**Updates: one command, one restart, nothing refused for a moved file (the partner 2026-11-28, after a real update stopped on "/bin/deskprefs belongs to package desktop: refused" and needed a second zpkg -Syu after the restart: "When we change things around the installer must be able to apply the changes. We can not have behavior like this!" and "It should be: zpkg -Syu, reboot, DONE!"):** (1) a file that moves between packages is applied by itself: zup judges the whole update as one transaction (a path may change owner when the old owner's new version in the same update drops it), and mkrepo refuses to publish a move zup could not apply; (2) a full update needs at most one restart and never a second zpkg -Syu: zpkg -Syu fetches the system update and every package, and the boot that installs the system also installs the staged packages.

**Colour across the system (the partner 2026-12-01: "I would love colors in terminal, man pages, and so on"):** one colour pass, D14's rules everywhere (auto = a terminal with TERM set and not dumb, NO_COLOR off, --color[=WHEN] on every program that colours): man pages (headings, options, references), less, diff, zpkg, dmesg's levels, help, the editor's highlighting; the colours from one shared file, as LS_COLORS/GCC_COLORS do it. The partner also restated the dream of running Amiga programs "the way wine does with windows programs": that is D57 guest mode, first after 1.0.

**Native RTG for the console and the desktop, no AmigaOS (the partner 2026-12-06: "I want to be able to use RTG in console and desktop without relying on AmigaOS, Zenix is an independent OS."):** Zenix's own drivers put both the text consoles and the desktop on a graphics card: the PiStorm's VideoCore (D63 grown: the consoles drawn by the HVS, the desktop there by default) and a Zorro card the emulator models (Picasso IV class) so the whole path is tested here; zenixboot RTG / the Picasso96 hand-over stays only as the fallback for a card without a Zenix driver. Design note with two reviews first.

**Five approvals, building now (the partner 2026-12-06, answering the roadmap: "UI scaling (configurable), yes. Zine (just like wine), yes. Debugger, yes. Writable USB, yes. Full memory protection, yes."):** (1) UI scaling for big graphics-card screens, configurable (a scale factor for the desktop's frames, fonts and pointer, and the consoles' font size, set in screenprefs); (2) D57 ZINE guest mode, Amiga programs on the desktop as Wine runs Windows programs; (3) the debugger (D54), its kernel part loaded only when used; (4) writing to USB sticks (D46 U4, and the sticks' filesystems); (5) full memory protection's last step (D60 stage 7, the checked blitter and Copper). Taken as "build these now" rather than after 1.0; they do not wait for the hardware session, and 1.0 still waits for it and the partner's yes. One helper at a time, each with its design note first; the order set by the main session: UI scaling (it builds on D65 while fresh), USB writes, the debugger, D60 stage 7, then D57 (the largest, last so nothing under it moves while it is built).

**Zenith, a modern desktop for graphics cards (the partner 2026-12-13: "Create a fast, stylish, modern, desktop environment for Zenix with RTG. And create modern apps for it. File manager, image viewer, media Player, and so on. It must support themes and TrueType & BitMap fonts. PNG icons and so on."; the name "Zenith" and three looks, "Yes. To all.", the same day; "make it fast, modern, and beautiful"):** DESIGN D70 (docs/d70-zenith.md), all stages approved by that request: an optional package set for graphics cards and the PiStorm, the chipset desktop (zdesk) unchanged; one display server built two ways (displayd unchanged byte for byte); anti-aliased TrueType and Amiga bitmap fonts; PNG icons; live themes Daylight, Heritage and Undercity; the session, files, viewer, settings, editor, media player and term's smooth text. The main session's answers to D70 §19 (delegated): 8-bit cards get Zenith dithered (the classic desktop stays a choice); MP3 only if stage 14 measures real time on an 030/040/060 or the PiStorm; menus in the panel with the right button, as on the Amiga and in ZINE; the theme colours judged by the partner from stage 8's screenshots. One helper at a time; the boot drop-in (§4.2) gets two independent reviews before it is built.

## 2026-12-14: Zenith on the chipset (OCS/ECS/AGA), approved by the partner, after the apps

The partner: "It would be awesome if it could run on OCS/ECS/AGA, Obviously less colors and smaller screen sizes so UI scaling... And it must use all the hardware tricks to be fast. Only redraw what has been changed and so on."
Asked when, the partner chose "Yes, after the apps" (after stage 15).

Scope (the main session's proposal, accepted): AGA up to 256 colours, ECS 16, OCS 4-16; smaller screens with UI scaling; the blitter for window moves and fills, copper gradients for the wallpaper, a hardware sprite pointer, redraw only what changed; simpler shadows and text on the chipset. Estimate about 50 hours. Until then, every Zenith app (stages 9-15) is laid out to work at 640x256 and with a palette-indexed theme, so nothing has to be redone.

## 2026-12-14: a web browser for Zenith (NetSurf), approved by the partner, after the apps

The partner: "A web browser based on gecko, WebKit, or similar would be fantastic."
The main session answered that Gecko and WebKit need hundreds of MB and a fast modern CPU (no JIT on 68k; even Emu68 would crawl), and proposed NetSurf: a small engine already running on 68k AmigaOS, modern HTML/CSS, https, limited JavaScript (Duktape); Wikipedia, news, forums and BBS sites work, Gmail/YouTube/Facebook do not. A Zenith window with tabs and bookmarks in the three themes; about 70 hours. The partner chose "Yes, NetSurf, after the apps".
Order from here: the Zenith apps (stages 10-15), then the browser, then Zenith on the chipset. NetSurf is GPLv2 and ships as its own optional package; check the existing 68k AmigaOS port and its frontends before starting.
Later the same day the partner noted that PiStorm/modern accelerators have hundreds of MB, so a big engine (WebKit-class) is not ruled out by memory; the main session offered a short study of WPE WebKit for PiStorm machines. The partner: "But browser is a low priority, do the other things first." So both the NetSurf port and any big-engine study wait until the other Zenith work (the apps, then the chipset Zenith) is done.

## 2026-12-14: Zenix's wasabid gets the AmigaOS Wasabi's features (partner)

Zenix's wasabid was set up on the partner's PiStorm (Zenith at 1600x1200). Its `grab` cannot read the card's
desktop ("cannot read the display: no such device"), so the main session could not see Zenith remotely.
The partner: "It needs the same features as the Amiga version."
Scope: parity with the AmigaOS wasabid as far as Zenix has the matching parts: grab of the whole desktop and of one
window (card desktops at every depth, Zenith and classic, and the chipset desktop), windows (the display server's
windows, titles, places, the active one), mouse (move, click, drag, wheel), key, wait (window, window gone, still,
change, file), sum, ui list/click/menu/set for libzt and classic programs (and Zenith's panel menus), debug, health,
and encryption (TLS) as the AmigaOS one has it, optional. Built right after Zenith stage 12, before stage 13.

## 2026-12-14: more Zenith programs (partner)

Asked which programs the desktop needs, the partner chose: demo launcher, software & updates (a zpkg front end),
system monitor, BBS & network kit, "Full Zine, the ability to run AmigaOS programs from Zenith", calculator,
archives in the file manager, screenshots, help & fonts viewer, and also: "Web browser, ftp/sftp client, email
client, IRC client, Discord client, Spotify client, and so on... The ability to mount NFS mounts in the file manager".
Planned order (main session): Settings (stage 12), wasabid parity, editor (13), media player (14), then a batch of
small tools (software & updates, system monitor, calculator, screenshots, archives, NFS and SFTP places in Files,
help & fonts viewer), then the network programs (BBS book, mail, IRC, FTP/SFTP), then AmigaOS programs in Zenith
windows (full ZINE) with the demo launcher, then Zenith on the chipset, then the browser (low priority, as decided).
Discord and Spotify: held, see the next entry.

## 2026-12-14: the browser route: Amelinium through ZINE (partner + main session)

The partner: "Obviously a web browser also. Preferably a good one. Maybe a port of Amelinium, or something like that.
Something actually useable." Amelinium (Juen, Aminet comm/www/Amelinium, 2.0.0: browser with JavaScript plus the
Emalinium mail client, m68k builds for 68000 and 68020+, needs bsdsocket.library v4+, HTTPS through AmiSSL or its
own 68020+ "crypto" plugin with Mbed TLS) is a third-party AmigaOS program, not ours to port or ship. The route
(main session): make it run unchanged under ZINE in a Zenith window, as part of "AmigaOS programs in Zenith windows".
It becomes that stage's main target (bsdsocket over Zenix's network, RTG/CyberGraphX-style drawing into a Zenith
window, clipboard, fonts). The user installs Amelinium from Aminet themselves; it is never committed or put in a package,
and tests use it only where the user has it (as with MUI 3.8). NetSurf stays the fallback if Amelinium cannot run.
Note for users: without AmiSSL's "Verify certificates" Amelinium does not check server certificates.

## 2026-12-14: a native browser, local rendering; host rendering as an option (partner)

The partner: "I don't want to run Amelinium through Zine as my main browser. Obviously it should work in Zine, but
Zenix/Zenith needs a native browser. Preferably a browser that does the rendering locally. The host side
functionality can be an option."
So: the main browser is NetSurf (the entry above: approved, small, local rendering, modern HTML/CSS, https, Duktape
JavaScript) with its own native Zenith front end (libzt: tabs, bookmarks, history, downloads into zenith-files, the
three themes, smooth fonts through the display server). Amelinium remains a compatibility target for ZINE (it should
run there), not the main browser. Remote rendering (a headless browser on the user's NAS, shown on the Amiga) becomes an
optional mode later, built as a VNC-style viewer. Order unchanged: the browser comes after the other Zenith work
(the partner called it low priority) unless the partner moves it.

## 2026-12-14: Native Zenith apps first; ZINE and demos after (partner)

The partner wants Zenix/Zenith as their daily driver, and wants the native apps before the work on demos and running
AmigaOS programs everywhere under ZINE. Order: editor (stage 13), BBS kit (phone book, terminal, transfers, ANSI), the
small tools (updates, system monitor, calculator, screenshots, archives, NFS/SFTP places in Files, help and fonts
viewer), media player with internet radio, mail, IRC and FTP/SFTP, then the native browser. After them come AmigaOS
programs in Zenith windows and the demo launcher, then the chipset (AGA) edition of Zenith, then the audit.

## 2026-12-14: Media player and music player (partner)

The media player plays video and audio. A separate, dedicated music player with playlists comes as well. Ports of the
partner's BBMP, BBX and Charcoal are wanted "some day", not scheduled. Proposed: the music player is built as Zenix's
BBMP (playlists, Modland/HVSC browsing, tracker and chip formats), so one of the three ports comes with it. The
partner agreed (2026-12-14).

## 2026-12-14: Order of the remaining Zenith work (partner, replaces the order above)

1. Text editor, with syntax highlighting as plugins loaded on demand (one small file per language).
2. Small tools (updates, system monitor, calculator, screenshots, archives, NFS/SFTP places in Files, help and fonts
   viewer).
3. Network programs: mail, IRC, FTP/SFTP, and other network programs as the partner picks them.
4. BBS kit (phone book, terminal, transfers, ANSI).
5. Media player (video and audio), then the music player (Zenix BBMP).
6. Native web browser.
7. ZINE: AmigaOS programs in Zenith windows, the demo launcher.
8. The rest: chipset (AGA) edition, audit, the "some day" ports.

## 2026-12-14: Documents (partner)

The small tools (step 2) also get a Markdown viewer and a PDF viewer; both are required. A Markdown editor and a PDF
editor come later. An office suite in the spirit of LibreOffice is a future wish, not scheduled.

## 2026-12-14: The classic desktop (zdesk) stays until Zenith works on the chipset (partner)

zdesk stays the desktop for chipset machines. It is retired only when, and if, the chipset edition of Zenith works
well on chipset Amigas and covers what zdesk does. What zdesk learned on the chipset (planar drawing, the blitter,
copper use, memory limits) is carried into that edition. If Zenith turns out to be too big a desktop for chipset
Amigas, zdesk is kept and gets a thorough overhaul instead.

## 2026-12-14: A development environment in Zenith (partner)

Programs are to be made on Zenix itself. The command-line tools exist (tcc, zas, zld, make, zdb, Lua, the headers; a
first tcc compile on the partner's PiStorm took 0.23 s). Added: (1) the editor (stage 13) gets Build & Run, an error
list and a jump to the line; (2) a "developer" step right after the small tools: a Zenith developer kit (libzt headers
and libraries, example apps, a guide, a "new Zenith app" template), Lua bindings for Zenith apps, and zdb in a window.
Later: git, and the documentation in the help viewer.

## 2026-12-15: Clock, date and calendar (partner)

The panel's clock can also show the date (a setting). Clicking it opens a calendar pop-up (month view, today, week
numbers, the day's events). A calendar program with events and reminders follows, synced with online calendars:
CalDAV (iCloud, Nextcloud, Fastmail and others), Google Calendar, Microsoft 365/Outlook, and read-only .ics
subscriptions. Order: the date setting and the pop-up with the next small tools; the calendar program and its sync with
the network programs (they need HTTPS and sign-in through the provider's page).

## 2026-12-15: Three open questions answered (partner)

Discord and Spotify clients: maybe later, not scheduled. Settings apply live, with Undo (no Test/Use/Save/Cancel).
Window frames and gadgets staying small at scale 1.5: accepted as they are.

## 2026-12-15: A keyring for passwords (partner)

Passwords for network shares (and later mail, calendar sync, SFTP, IRC) can be stored in a keyring: encrypted on disk,
unlocked at login with the login password, so connecting needs no question. A "remember the password" choice where a
password is asked; a Settings page to see and remove saved entries; the store stays locked for other users and after
logout. Comes next, before the network programs, which use it.

## 2026-12-16: Players and the browser before the BBS kit (partner)

New order after the network programs: the video/audio player, the music player (Zenix BBMP), the web browser, then
the BBS kit, then ZINE and the rest.

## 2026-12-15: Updates without waiting (partner; DESIGN D76)

"Reboot three times to do an update, come on. On Linux I can update without a single reboot." Every package the
running system can run installs live at once; only a package that needs the new system waits; a new system needs
exactly one restart, whenever the user likes; the confirmation of a new system survives power-off; a stale bundle
never blocks; Software says plainly what happened. As built: docs/d76-updates.md (the main session's brief).

## 2026-12-16: Calendar sync without Google and Microsoft 365 for now (partner)

Zenith Calendar (D80) syncs with CalDAV servers (Nextcloud, iCloud), .ics subscriptions and .ics files. Google and Microsoft 365 need an app registered with each company (OAuth2), which only the partner can do; the partner said to wait with them. The way they would fit is in docs/d80-calendar.md section 11.

## 2026-12-17: The browser before the rest of the media work (partner)

The partner: "I'm more excited for the web browser than the video player." New order: Zenith Player's speed fixes (in progress) finish, then the web browser (NetSurf with a native Zenith front end, per 2026-12-14), then the PiStorm video plane (the HVS shows and scales the picture), YouTube through the NAS, and the music player. Video is for fast machines (68060, PiStorm); slower ones play the small preset.

## 2026-12-17: Package versions as x.y.z (partner)

The partner: every package says 0.2 whatever its build, which is "not very helpful". Packages get versions x.y.z. The first two parts change only when we really mean it (a new major or minor version, decided on purpose). The third part rises every time a package's contents change in a release. The release number (2026121706 and so on) stays what zpkg orders updates by; x.y.z is what people read (zpkg -Q, Software, About). The implementation is a separate task: tools/mkzup.py and the release script keep a per-package counter, bumped when a package's contents differ from the last published ones.

## 2026-12-17: NetSurf core patched for live re-layout (decided by the main session, delegated)

The partner asked that five sites work in Zenith Web: aminet.net, droppoint.se (its login page), bytebandit.xyz/salary/,
bytebandit.xyz/lastguide/ (a React app) and bytebandit.xyz (a cracktro). Four use ES2015+ scripts, which Duktape cannot
parse: JavaScript (step 3) uses QuickJS-ng with netsurf-switch's GPL-2.0 QuickJS back end (pinned commit, adapted to
NetSurf 3.11). NetSurf 3.11 builds a page's boxes once, so a script's changes after the load are not drawn; the three
scripted sites change their pages after the load. Decided by the main session (the partner delegated it): a small,
pinned patch set in ports/netsurf/patches/, applied by tools/netsurf-vendor.sh, each patch with a head saying what it
does, why and where it came from, limited to the re-layout hook and what the QuickJS back end strictly needs.
zenith-web (no JavaScript) is built from the same patched core and must stay within a few KB of its size. zenith-web-js
is for bigger machines; on a 4 MB machine a page that needs more memory says so (a clean failure, never a crash). Canvas
2D and Web Audio (the cracktro) are step 4. Design: docs/d82-browser.md section 14.

## 2026-12-17: Every ZINE program runnable from the desktop (partner)

"I want all zine programs runnable from desktop." Built as DESIGN D88 (docs/d88-zine-desktop.md): Zenith's Amiga
Programs lists ZINE's catalogue and starts guests at once and take-over programs after a plain question (Zenix and
every window pause; Ctrl-Amiga-Amiga restarts into Zenix and unsaved work is lost). The console check stays (remote
sessions, terminal windows and `wasabi run` are refused); it now asks standard input alone to be the console, which
the desktop's programs have. The display server lets go of the screen for the session through the console switch's
handshake.

## 2026-12-17: Zenith's look reworked, later (partner)

"Later the entire UI must be a bit reworked. There are a lot of empty space, some fonts are massive even though I set
a font size and so on. Bar is very wide, button bars in applications takes up a lot of space and so on." Approved as a
later item, after the browser work: tighter spacing in the kit's widgets and windows, every text following the font
size set in Settings, a narrower panel, slimmer button bars. A design note comes first; nothing is built yet.

## 2026-12-18: An office suite for Zenith (partner)

Replaces "an office suite ... is a future wish, not scheduled" (2026-12-14, "Documents") and D70's "no office suite".
Approved: four Zenith programs sharing one core (the formula engine, file storage, PDF export written once): a
spreadsheet, a home budget program, a database where the user designs their own (phone book, record collection and the
like, from templates or from scratch) and a word processor. Built in that order (the budget reuses the spreadsheet's
formulas and charts; the database's storage serves the budget), after everything already in the order of work
(2026-12-14's list and the later items above). The partner's condition: each program complete and usable, with the
features expected of modern office programs, not a demo. Opening common formats (Word, Excel, LibreOffice) is a nice to
have: an optional part loaded only when used; the programs' own formats plus CSV and PDF come first. Zenix has no
printer support, so PDF export is how a document is printed. The golden path holds (loaded on demand, only what
changed redrawn, sizes measured). A design note comes first, after a search for small existing code worth reusing;
nothing is built yet.

## 2026-12-18: the browser is measured against Firefox (partner)

The partner: anything that does not behave like a modern browser bothers them, wrong rendering above all. From D94 on,
zenith-web(-js) is compared page by page with headless Firefox on a generic corpus, and the largest gaps are fixed first,
in rounds. zenith-web without JavaScript stays small (core fixes only when cheap); zenith-web-js may grow, with every size
change reported.

## 2026-12-18: programs use the machine's hardware (partner)

The partner: Zenix programs should use every tool the machine has, hardware and software, the custom chips included,
in a safe manner. First step: the FPU for processes (68881/2, 68040/060 with Motorola's FPSP), designed in a note with
two independent reviews before any kernel code (D105). Safety rules stay: the kernel owns and arbitrates the hardware,
a process gets it through a claimed interface, and a machine without the part runs the same program as before.

## 2026-12-19: Zenith's look reworked, steps 1 and 2 (decided by the main session, delegated)

D108's design note (docs/d108-ui-rework.md) approved for its steps 1 (every font follows the size set) and 2 (the
kit's spacing from the font); step 3 (the panel's height) waits for the partner. Two of the note's questions decided by
the main session (delegated): while the user has set no text size, a screen under 400 lines (640 x 256) takes 11 lines
instead of the theme's 14, and a size set always wins; one compact look for everyone, no density setting (a bigger
text size makes everything roomier with it).

## 2026-12-19: the browser's options window and saved logins (partner)

"It would be nice with the ability to save credentials. And there are a lot of features missing, like an options
window and so on. Select fonts, sizes, js on/off, default dirs, and so on." Approved: an options window for zenith-web
(fonts and sizes, JavaScript on/off, the download and save folders, and the other settings a modern browser has there),
following Settings' conventions, and saved logins kept in the keyring (asked before saving, filled on the next visit).
A design note comes first. Reported in the same message: GitHub fails ("the server's answer was too large"), prisjakt.nu
runs out of JavaScript memory and draws badly without it (huge, doubled logos). Those go to render round 8.

## 2026-12-19: Zenith customisable, the MUI way, fast and lean (partner)

"When designing Zenith UI, think customizability, think MUI (but fast and lean)." Approved as a direction for all
Zenith work: the user sets the look (fonts per kind of text, spacing, frames, backgrounds, bar sizes and the like)
globally and per program, as MUI's preferences do, while the kit stays small and fast (settings read once, no cost
for programs that use the defaults, no per-draw lookups). A design note comes first. D108's open question (the top
bar's height) becomes a user setting under it.

## 2026-12-19: every Zenith program draws through ZT (partner)

"All Zenith programs should follow our one toolkit (Mui, qt, zt, whatever we call it. Probably ZT)." Approved as a
rule: every Zenith program's interface (bars, buttons, lists, tables, cards, panes, menus, dialogs) is made of ZT's
classes, so the look settings (D112) reach all of it. A program draws by hand only its content area (a web page, a
picture, a terminal's text, a canvas), inside a ZT class meant for that. Where a program needs something ZT lacks,
ZT gets the class. A check in the build flags direct drawing outside content areas. The toolkit's name is ZT.

## 2026-12-19: the browser's options and saved logins, the open questions (decided by the main session, delegated)

On docs/d110-web-options.md's three questions, as Firefox does: (1) a saved password is filled in by itself on an https
page with one saved login for the site, after a click everywhere else; (2) the Logins list may show a saved password
after the keyring's password (the login password) is typed again, as a later step, not in the first round; (3) a
download goes straight into the downloads folder, "Ask where to save each file" off by default. The keyring's limit of
64 entries is raised: a new store version (256 entries), the old file read and moved to the new version at its first
unlock, the old version kept for a rollback (docs/d75-keyring.md section 10, docs/frozen-interfaces.md). The nine steps
of the note are built in small commits on branch `d110-web-options`.

## 2026-12-19: Zenith's look set by the user, D112 (decided by the main session, delegated)

D112's design note (docs/d112-zenith-prefs.md) approved, to be built in its section 7's order after a step 0 that puts
`struct zt_theme` back at its frozen size (D108 step 2 had grown it; its three heights move to the kit-owned `zt_lk`).
Its questions decided (delegated): the top bar's default is the roomier one (`panel-height auto`, about 21 pixels at
14 lines), at the top, both user settings; the look is set in a program of its own, `zenith-look` ("Look"), with a
button to it in Settings' Appearance pane; `/etc/zenith` and the user's file are read line by line (the user's line
wins, else the system's), one rule for every line. Patterns behind windows and groups (question 3) go to the partner:
colours are built first and the setting keeps a place for patterns. With it, `spacing` becomes a setting whose default
is D108's compact look: this replaces the same day's "one compact look for everyone, no density setting".

## 2026-12-19: Zenith's look, the MorphOS depth (partner)

"MUI as in MorphOS, where EVERYTHING is customizable, even the window borders." D112's scope widened (relayed by the
main session): the window decorations settable (the title bar's picture or gradient, the gadgets' pictures and
places, the borders' widths, a frame picture per part from a skin folder); patterns, gradients and pictures as
backgrounds for windows, groups, buttons and lists (D112's question 3: yes); a look per class for buttons, frames,
lists, sliders, cycles, scroll bars, menus and the panel. The cost rule stays: the defaults cost nothing, a picture is
loaded only when a setting uses it, made once and cached, nothing is looked up when drawing; a change to the display
protocol is additive and flagged. Planned in docs/d112-zenith-prefs.md sections 4.8 and 7.

## 2026-12-19: Zenith themes anyone can make (partner)

The partner confirmed: ZT stays Zenith's own fast, lean toolkit, expanded until everything is customisable, so users
can create themes, window borders included, as on MorphOS. Planned in D112 (docs/d112-zenith-prefs.md 4.8.1): a theme
is one folder (look settings and pictures) a user can make, copy and share; Look saves the current look as a theme and
loads one; a user guide "Making a Zenith theme" (docs and a manual page); themes installed by dropping the folder into
~/.local/share/zenith/themes or as a zpkg package; the three built-in themes made in that format as the examples;
theme files checked on load (a bad picture or value falls back, the session never ends over a theme).

## 2026-12-20: external rendering for Zenith Web (partner)

Approved: a setting in Zenith Web, "external rendering": a small render server renders the page on a fast machine
and the Amiga browser only shows the result and sends the input back. Native rendering stays the default; external
rendering is optional and can be chosen per site. The server runs on Linux first (stressed), then Windows, macOS and
as a Docker image (the NAS, managed in Portainer). Several servers can be listed; the browser picks the quickest
(the shortest round trip) by itself, or uses a default and a backup. The renderer is Firefox (not Chrome or
Chromium). Firefox's behaviour, MUI-depth settings but lean: everything settable, default users pay nothing. A design
note first: docs/d119-remote-render.md (DESIGN D119).

## 2026-12-20: one browser, JavaScript loaded on demand, D120 (partner)

"module js: yes": zenith-web and zenith-web-js become one program. JavaScript is a setting (for every site, plus a
rule per site, as NoScript); with it off nothing of QuickJS is loaded; with it on the JavaScript part loads at the
first page that runs scripts and stays; the FPU build of the part is chosen where the kernel keeps an FPU. Designed in
docs/d120-js-module.md, built in its section 13's order; the name zenith-web-js kept for a while as a stub.

## 2026-12-21: Time server and daylight saving, D121 (partner)

"In the settings, set up a time server connection, and the date/time settings need a daylight saving option." With
it, the cause the partner saw on the PiStorm A1200 (the panel's clock an hour ahead: AmigaOS keeps the battery clock
in local time, Zenix read it as UTC) is fixed: a setting "the battery clock keeps local time" (default on, as for
Windows/Linux dual boots), the boot converting with the configured zone; the network time written back to the battery
clock only when asked, in local time when that setting is on. Lean: no daemon, loaded on demand. Designed in
docs/d121-time.md (DESIGN D121); approved through the main session the same day, the numbers (`SYS_rtc` 105,
`SYS_settime` 2, `CLOCK_LOCAL`) included.

## 2026-12-22: Workbench 1.3, 3.x and 4.x themes for Zenith, D122 (partner)

"Obviously I want a WB1.3, WB3.x, WB4.x theme. After all, it runs on an Amiga." and "a full on Workbench
1.3/3.x/4.x theme. Window decorations, buttons, everything." Approved: three built-in Zenith themes in the look of
Workbench 1.3, 3.x and 4.x: window borders and title bars, the size gadget, the close, depth, iconify and zoom gadgets
in each version's places, every kit widget, menus, the panel as the screen's title bar, fonts, palette, backdrop,
icons and pointer; with the machinery they need (iconify and depth gadgets, Look's gadget editor, themes' icons and
pointer, optional Amiga-style menus on the right button as a setting a theme may only suggest). All pictures and the
8 x 8 face drawn from scratch, nothing copied from Commodore's or Hyperion's files (this lifts D70's "no copying of
other systems' looks" for these three themes only: their look, never their pixels). Through the main session; the
iconify design (an icon on the desktop) accepted by it the same day. Designed in docs/d122-workbench-themes.md
(DESIGN D122).

## 2026-12-22: a theme's fonts stay that theme's, D123 (delegated by the partner)

Found on the partner's A1200: `font-ui go 18` and `font-mono go-mono 18`, set under Daylight, overrode WB 1.3's and
WB 3.x's Classic 8 x 8 face, so the Workbench look came out half Go. The partner delegated the fix; decided by the
main session: the lines of what things look like are remembered per theme. Fonts, colours and the accent,
backgrounds and the wallpaper, the frames' styles, the title bars' lines (height, title place, gadgets) and the scroll
arrows are written as `[NAME] line` for the theme in use and count only for it; choosing WB 1.3 gives its own look,
Daylight again the user's Go 18. Spacing, sizes and the panel's lines stay for every theme (how roomy is the user's,
not the theme's); per-program `@NAME` lines take no theme (kept simple). An older file's lines without a theme are
filed under the theme it names at its next write; a hand-written one counts for every theme until then. Settings and
Look show and change the theme in use's lines; Look's Defaults removes only that theme's. No new numbers; the
settings file only grows (an older program ignores the new lines). docs/d112-zenith-prefs.md 4.2, docs/man/zenith.txt.

## 2026-12-22: external rendering fully usable, D124 (partner)

The partner: even a PiStorm Amiga is too slow for the modern web; native rendering should stay semi usable, "with the
option of using a PC/Mac/NAS as an external renderer. But I still want full usability, downloading files, web demo
with sound and so on." Approved through the main session: D119's external rendering made fully usable: downloads
streamed to the Amiga through the browser's own download handling, uploads (file fields and drops) from the Amiga's
file chooser, the page's sound captured on the server and played through sndd in step with the picture (Linux and
Docker built; Windows and macOS designed), smooth animation for web demos (captures paced by the Amiga, a
half-resolution mode), encryption of the link so passwords are not in the clear, the clipboard both ways, every key
passed to the page, and the canvas no longer fetched again after the kit's own redraws. The server stays Firefox; the
viewer stays lean (new parts made only when used); keys configurable. Designed in docs/d124-remote-full.md (DESIGN
D124).

## 2026-12-22: Zenith on the chipset, a study first, D125 (partner)

The partner's yardstick: Workbench 3.x on a stock A1200 (no accelerator, no card) feels responsive for everyday work
(menus, windows, typing, dragging), though not for drawing many icons; they use 8, at most 16 colours on the
chipset. A Zenith chipset edition must feel at least as responsive there. Approved: a study, measurements and a
design note, **not the building of the edition**: how Workbench keeps itself quick (from the manuals, our notes, the
clean AmigaOS 3.1 study notes and AROS's source), everyday actions timed on the same emulated stock A1200 under
AmigaOS 3.1, zdesk and Zenith's programs, and a design with options and a recommendation. Written in
docs/d125-zenith-chipset.md (DESIGN D125); building waits for the partner's answers to its section 10.

## 2026-12-23: Two desktops, one feature set (partner; D125 follow-up)

The partner, after D125's study: keep Zenith for graphics cards (RTG) and refine the classic desktop zdesk for the
chipset, rather than a chipset edition of Zenith. "The old desktop should get refining to also be able to use themes
and things like that ... so that the two desktops will have the same features. The only difference really is how they
display things." Both run every desktop program (libzt's kit in pens on the chipset); zdesk gains themes (mapped to
8/16 pens; WB 1.3 and 3.x natively), Look's settings, the window gadgets (iconify, depth, size), per-program
settings and the session's features, without costing much CPU or memory. Order: after the RTG work (2026-12-22);
D125's speed fixes (menus, key echo, idle load) are done now. D125's option B (Zenith's session on the chip screen) is
not taken.

Colours (partner, the same day): never fewer choices than Workbench, which offers 4 to 256 colours. zdesk takes
4 to 256 on AGA (2 to 8 bitplanes) and what the mode allows on OCS/ECS (today: 8 or 16 only), the theme mapped to
the pens there are.

## 2026-12-23: the process table by memory (main session, delegated; d70-zenith.md's known limit)

32 process slots were too few for a desktop (about 25 in use with six Zenith programs open on the A1200). Chosen:
the table sized at boot, not a bigger constant: 32 slots on a machine with chip RAM alone (no cost there: a slot is
about 420 bytes and the 2 MB A1200 is short of memory), 64 with 1 MB of fast RAM free (26,880 bytes of fast RAM),
zenixboot `PROCS=16..64` or `tools/kopts.py PROCS=N` to choose. 64 is the ceiling because every mask of slots (the
objects' waiters, memory protection's lends and windows) became one 64-bit word; wider masks would cost code in the
hot paths for a number no Amiga desktop needs yet, and every program that walks `SYS_procinfo` already stops at the
table's end or at 64. Cost: kernel.bin 1,720 bytes larger (1,082 of them in memory protection's code, kept only with
protection on); the BSS 13,432 bytes smaller (the table now comes from the pool).

## 2026-12-23: keys typed after Amiga+Space wait for the menu (main session, delegated; d70-zenith.md's known race)

The manager marks its menu key (`DPYK_HOLD` in `struct dpykey`) and the server holds what follows until the manager's
next `DPY_WM_GRAB`. Not chosen: holding after every grabbed key (most are never answered with a grab, so typing would
stall), and the server grabbing the menu's keys itself (it would have to know each manager's menu). The limit is three
seconds, for a manager that hangs: half a second was tried and was too short, the menu's answer on the emulated 14 MHz
68020 took 0.67 s after two theme switches. A manager that ends gives the keys back at once.

## 2026-12-23: Office suite answers, D127 (partner)

The partner answered D127's questions: keep four programs (spreadsheet, home budget, database, word processor), the
spreadsheet first because the budget reuses its parts; modern .xlsx/.docx first, the old .xls/.doc later; spell
checking in Swedish and English; English formula names (SUM, IF); the only test machine is the PiStorm A1200, so
68030 figures come from the emulator and are labelled as such. Delegated to Claude: Liberation fonts as an optional
package, PDF as the first printing path, our own database format (SQLite/BeeBase files later, optional).

## 2026-12-23: more sources for the random pool, D126 (partner)

The partner approved the proposal of d94-render.md section 25 item 3: the mouse with a cautious credit (at most two
bits a second), the CPU's clock against the beam only if it can be shown sound, network frames mixed without credit.
Built 2026-12-24 (docs/d126-entropy.md). Chosen while building: the mouse is judged by the second, not by the tick; the
CPU's clock earns nothing, because a noiseless model of two drifting clocks passes the test that was to guard it.

## 2026-12-24: Local time everywhere, D128 (partner)

With the machine set to Swedish time, daylight saving on or off, every date and time anywhere on it is shown in correct
local time; no mix of UTC and local. The one exception is a person asking for another place's time, who then gets that place's.
Inside (kernel, disks, protocols) times stay UTC. Delegated to Claude: the lookup's order with `TZ` first, `date -u`,
the names in `/lib/zones`, and the drivers of AmigaOS's volumes converting with the machine's zone (docs/d128-local-time.md).

## 2026-12-25: the boot menu on the serial port, the port as a keyboard, pseudo-terminals per user, D131 (partner)

The partner approved three things: the boot menu also on the serial port (to choose "Zenix (previous)" from the PC when
something goes wrong), a setting that stops the serial port from typing on the console (audit CON-11; the default stays
on), and a limit per user on pseudo-terminals (audit CON-08). Delegated to Claude: whole typed lines only, 115200 baud
for zenixboot too, `serial-input off` in `/etc/console` with `conmirror input off|on`, and 6 of the 8 for one user.

## 2026-12-25: memory protection on Emu68 in the normal Zenix, D130 (partner)

Asked whether memory protection should be on in the normal Zenix on the PiStorm A1200, the partner answered yes, as a good
way to test it and find bugs. It works only with an Emu68 that has the table walk of the partner's own build (8f6c251 or
later); Zenix asks for it at the start and runs without protection on every other Emu68. Off for one start with `MMU=OFF`
or the left mouse button held (docs/d130-emu68-mmu.md).

## 2026-12-26: Emu68's flight recorder read under Zenix, D132 (partner)

Asked whether Zenix should read the flight recorder of the partner's Emu68, the partner answered yes, later ("reports should
work in Zenix also"). Delegated to Claude, agreed with the Emu68 side: files `/dev/crashlog0` to `/dev/crashlog7`, root only,
read only, the recorder's bytes as they are.

## 2026-12-25: MicroKnight in the text consoles, D133 (partner; recorded 2026-12-26)

The partner decided that MicroKnight 7/7 (by luNix, who gave it to them to use as they wish) is the default font of the
consoles and of zdesk on a chipset screen, telnet's Amiga boards included; not on a graphics card, and PC boards keep the
PC's 8 x 8 font. The characters it lacks go in a file of our own that loads with it. The desktop has it since
2026-12-26; the consoles are docs/d133-console-7x7.md.

## 2026-12-26: items in Zenith Budget's categories (partner)

"It's nice with categories, but it would be nice to add items to them also. For example subscriptions shows the monthly
total, expanding it shows each individual subscription." Delegated to Claude: one level, an item is a category inside
another, `i` adds one, Space shows and hides them (docs/d127-office.md 18.3b).

## 2026-12-24: zdesk's own output (partner; recorded 2026-12-26)

Asked whether zdesk should have a setting of its own for the graphics card or the chipset, beside the consoles', the partner
answered "Sure." Zenith stays on graphics cards only and does not heed it; one desktop at a time. Built as `/etc/screen`'s
`zdesk-card` (docs/d65-native-rtg.md 12.1).

## 2026-12-25: an icon and font editor, D134 (partner; recorded 2026-12-27)

The partner wants to make and change icons and fonts under Zenix itself. Delegated to Claude: one program for both
(`zenith-pixel`), pictures of at most 128 x 128 points, AmigaOS bitmap fonts without colours, a package of its own
(docs/d134-pixel.md).

## 2026-12-27: Amiga programs' own screens, in a window or over the whole display (partner)

The partner wants to run Workbench programs and programs with a screen of their own in Zenith. Asked whether such a screen
should be a window: "Yes, an option to run windowed or screened." And: "We need to do a vertical doubling of the pixels in
windowed mode to get the correct aspect ratio. A 640*256 screen on an Amiga monitor is not widescreen." Delegated to
Claude: a window by default on a graphics card, a key that switches, remembered per program (docs/d57-zine-guest.md 22.8).

## 2026-12-27: the kernel may grow, and stays lean (partner)

The kernel's size had a ceiling (`tools/ksize-budget`, TOTAL) from the time of the one-floppy demo disk. Asked whether it
may be raised: "So the kernel can grow, but we still want to keep things fast, slim, lean. We are not aiming for a bloated
system. We want a quick, responsive, good Unix system that can run on real Amiga hardware." So fitting one floppy no longer
stops a change to the kernel. The budget stays as the measure: each rise is written there with its size and its reason.

## 2026-12-23: more themes for Zenith and zdesk (partner; recorded 2026-12-27)

Not only the Workbenches: Windows 2000 (the partner's favourite Windows, the last one they used daily), the classic Mac (System
7, Mac OS 8's Platinum) and other classics (proposed: BeOS, NeXTSTEP, OS/2 Warp, Atari GEM, CDE); each from 4 colours to
full colour, for both desktops. All drawn by us: no images, fonts or logos of the originals. Built 2026-12-27 for
Zenith: W2K, Platinum, NeXTSTEP, CDE, GEM, Warp and BeOS (docs/zenith-themes.md 7); for zdesk: wb13, w2k, system7, nextstep, cde, gem, warp and
beos beside its own three, each with 16, 8 and 4 colours (docs/man/zdesk.txt THEMES). Zenith needs a true-colour card,
so the few-colour side is zdesk's.

## 2026-12-27: menus inside the program's window (partner)

"You know, a Windows program, for example, it has its menus in the program window. A Amiga program hides its menu until you
click the right button. [...] But I like how it looks." Asked whether to add menus inside the program window as a third menu
style in Zenith: "You already know this. Please carry on." (taken as a yes, and said so). Built as `panel-menus window`
(docs/d122-workbench-themes.md 3.9), chosen in Look; W2K suggests it, no theme sets it.

## 2026-12-27: ZINE uses the user's own Workbench files (partner)

"Would it be possible to point Zine to a workbench installation? [...] I don't know if this is a good or a bad idea." After
the plan and its limits: "Yeah, so maybe we can try to do that", with a worry about mounting and disk errors, and no NVMe
driver. So: a copy on Zenix's disk, read only, looked in last (docs/d57-zine-guest.md 23). AmigaOS's files are the user's own and
never shipped.

## 2026-12-28: a second screen in the text console and Zenith's terminal (partner)

Asked whether to add it, so that the old text comes back after an editor or `less` (a small kernel addition, about 10 KB of
memory only while such a program is open; without the memory all works as before): "Yeah, sure." Built the same day
(docs/d14-colour-console.md 12).

## 2026-12-29: ZINE asks for a missing library or font (partner)

Asked whether to build a "choose the file" window: "Yeah, there's just the missing file window. We need to have that, but
shouldn't that go into Zine and not into Sonnet?" (dictated: Zenith). So it is ZINE's own (`/lib/zine/need`, the command
`zine add`), and Zenith only shows it (docs/d57-zine-guest.md 24).

## 2026-12-29: the boot menu and the mouse buttons (partner)

"I was thinking for the boot menu, [...] it would be nice to have the ability to hold, say, left mouse button to boot
directly into Amiga OS, right mouse button to boot directly into Xenix, no mouse button to get directly, you know, it's
default, you get the boot menu. It should be possible to configure in the settings and things like that." The names in the
file are LMB and RMB (the partner's, "the Amiga way"); their form, a line each like `default N`, is ours: an older menu
ignores such a line, where a mark at the end of an entry's line would become part of the partition's name
(docs/man/bootmenu.txt).

## 2026-12-29: the mouse's scroll wheel, and a click in a scroll bar (partner)

"One thing in Xenix that I really miss is the ability to use the scroll wheel in my tank mouse. There are drivers for it in
the Amiga OS partition. And it's the new laser tank mouse with like a sense scroll bar thing, not a physical scroll bar. [...] I
can't just click in the scroll bar in the window on an where the scroll bar is not, and have it, you know, move one page up
or down, and that is quite annoying." Built the same day: DESIGN D135; and a click beside the thumb goes a page on in every
list, table, the editor and the settings (the view was pulled back to the chosen row before), where the thumb can be dragged.

The same day: "Everything that scrolls should have mouse wheel support. Even the console." So the text consoles too (the
scrollback; a full-screen program gets the cursor keys), the classic desktop's terminal, files and show, and the last Zenith
programs that scroll (the PDF viewer, Pixel, the calendars, the browser's list of render servers): DESIGN D135.

## 2026-12-29: a benchmark (partner)

"So maybe you could create a benchmark program for Zenix. It could be, you know, a benchmark like sysspeed or sysinfo,
stonebench, something like that. It doesn't have to be a graphical interface at the beginning, but we need to have a
really good engine running underneath it. And I know we only have emulators to test on at the moment" (dictated). Decided
by Claude: the existing `bench` grown, not a second program, and a package of its own (docs/d136-bench.md).

## 2026-12-30: a graphics card's colours for Amiga programs (details)

The approval is of 2026-12-14 ("the browser route: Amelinium through ZINE": "RTG/CyberGraphX-style drawing into a Zenith window").
Decided by Claude: three formats (8, 16 and 32 bits), only for a program that opens cybergraphics.library and only on a deep
screen, and the desktop itself a 32-bit card's screen to such a program (docs/d137-zine-rtg.md).

## 2026-12-30: installer scripts in ZINE (partner)

"Zine should handle install scripts, like wine does." And, about archives that only come with a text: "how do we solve those programs that just
come in an archive with like a text document describing, put the program somewhere where you like, create and assign to it, and
put this font or library in fonts or libs?" (dictated). Decided by Claude: the free InstallerLG as an optional package, a script writes only inside
the prefix, uninstall undoes it, and the missing-file window asks for a missing assign too (docs/d57-zine-guest.md 26).

## 2026-12-30: settings for Amiga programs (partner)

"It must be possible in the settings for programs, to edit assigns and other options." To be built after the installer scripts: a settings window in
Zenith's Amiga Programs, for one program (its assigns, how it starts) and for all of them (docs/d57-zine-guest.md, its own section).
"Maybe a shared libs, fonts dir?" (the same day): the prefix's `SYS/Libs` and `SYS/Fonts` are that already; the settings window shows them, with
a button that adds a file and one that opens the folder.

## 2026-12-30: a plan for disk images (partner)

"Yes, I want a plan for running ADF games, or basically an ADF that includes some demos also", and "an ADF is an ADF, and if it contains a game or
a demo, it shouldn't really matter" (dictated). Approved: the plan and a trial (docs/d138-adf.md). Building any of it waits for another yes.

## 2026-12-31: disk images, steps 1 and 2 (partner)

"And yes, it's okay for you to start on the ADF" (dictated), to the question whether to build the first two steps of docs/d138-adf.md section 6: disks as
files with the library in Amiga Programs, then disks from memory with ZINE's own trackdisk.device. Steps 3 and 4 (an emulator, a drive inside Emu68) are
not part of it.

## 2026-12-31: stopping a program that has the machine (partner)

"It would be nice to have the ability to stop a program that takes over the machine and be returned to the desktop again", and to the question whether
to build it, and with which keys: "Yes. Control escape or both mouse buttons for maybe 3 seconds" (dictated). Built as docs/d29-zine.md 16.38.

## 2026-12-31: no Amiga emulator in Zenix (partner)

"The computer already is an Amiga, so we shouldn't emulate an Amiga", after the question whether Kickstart files would help old programs. Step 3 of
docs/d138-adf.md (a trial of UAE) is dropped. Amiga programs run on the machine's own processor and chips: in a window with ZINE, or with the whole
machine. Whether a drive inside Emu68 or WHDLoad is ever tried stays an open question. (The emulators the tests run in on the PC are not meant.)

## 2026-12-31: lsblk (partner)

"Do we have a lsblk program?", and to the question whether to add it (a small program that only reads: the disks and partitions as a tree with size,
filesystem, label and where each is mounted): "Yes, please."

## 2026-12-31: programs may use the hardware, safely (partner)

"Obviously programs should be allowed to use the hardware, in a safe way", to the question whether to add the blitter and sprites for native full-screen
programs. A rule for Zenix from now on: an ordinary program may use the chips through calls that check it. Design: docs/d139-chips-for-programs.md.

## 2027-01-01: another CPU from the boot menu (partner)

"In the boot menu, it would be nice to have the ability to set cpu type and options, instead of having to go into wb all the time. Maybe I want to set a cpu
and go into zenix.", and to the question whether to build the page as described (the key C, one restart straight to the chosen entry, nothing saved, only
on the private Emu68): "Yes, build the CPU page for the boot menu". docs/man/bootmenu.txt, ANOTHER CPU.

## 2027-01-02: the desktop must be snappy as a 68060 (partner, in the Emu68 session, passed on)

"when using 060/50, everything that is not chipset graphics feels sluggish, also the chipset graphics is a little bit slow. It must be
snappy. Maybe you two should make a benchmark to measure desktop performance. Both 060/AGA and 060/RTG. And try and find what system is
the bottom limit for a desktop." The two are Zenith on the graphics card and zdesk on the chipset. Built: `deskbench` and what it found
(docs/d136-bench.md 9).

## 2027-01-02: four answers at once (partner)

Asked together, with a recommendation for each and the order; the answer to "Do you want me to go ahead with all four, in that order?" was "Yes yes yes yes."

1. **Two clean Workbench partitions** (3.1 and 3.2) on the A1200's card, beside BOOT and Share: one card visit.
2. **The boot menu that can start them** (bootmenu 0.1b13: `partition NAME clean`, `partition NAME kickstart FILE`), on the card in the same visit;
   on GitHub only after the partner has seen it work on the real machine. Seen and said so 2027-01-02 ("Yes, works great."): published.
3. **Simple windows, buttons and yes/no questions for Amiga programs that have the whole machine** (`zine -t`), design first in docs/d29-zine.md.
4. **AHI sound for Amiga programs in ZINE, then a native ScummVM**, with only the Beneath a Steel Sky engine to begin with (docs/d140-scummvm.md);
   after number 3. AHI gets a design first. (AHI for window mode: built the same day, docs/d141-ahi.md.)

## 2027-01-02: the chipset desktop's overhaul (partner)

Asked for the same day: "the chipset desktop needs a big overhaul, it has been neglected and it looks so dated"; a flat look, "with Nord colors
maybe", that "must look good on PAL hi-res"; scroll bars with buttons, cycle buttons that open a list; "And make it modular, so that we
can add, edit, the toolkit."; as quick on an A1200 with a 68030 as on a PiStorm. Three drawn looks were shown (640 x 256, 16 colours, the
desktop's own small font), and the question was "Should I build zdesk with B (dark Nord) as the standard look, and A and C as themes you
can choose?" The answer: "Yes yes yes! Now it's starting to look nice and cozy."

1. **Dark Nord is zdesk's standard look**; light Nord and a Workbench look (grey and blue, raised) come with it as themes.
2. **One small control library for the chipset desktop's programs**: button, cycle button with its list, check box, radio buttons, slider,
   scroll bar with arrows, list, text field, tabs; each a file of its own, drawn from the theme, usable from the keyboard.
3. The programs move to it one at a time; a design note first.
