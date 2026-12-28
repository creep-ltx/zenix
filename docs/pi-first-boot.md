# First boot on a PiStorm A1200 (Raspberry Pi 4 / CM4 under Emu68)

How to start Zenix on a PiStorm the first time, and what to look at if it does not come up. Zenix runs on this
machine (booted from its SD card since 2026-10-23). Everything it prints while it starts is also kept in the kernel
log (`dmesg`) and shown on the screen, so no serial cable is needed.

## Try it from a floppy image
This changes nothing on any disk.
1. `make build/zenix-ram.adf` (the kernel plus a small root filesystem that the bootblock loads into RAM, so no disk is
   needed to get a shell). Put the image where the Gotek / GoDrive reads it.
2. Boot the Amiga from it. Zenix needs a 68020 or better (Emu68 counts).
3. The text console shows the boot messages, then on console 1 the autologin warning and the shell prompt (the image
   logs root in on console 1 by itself, `/etc/autologin`). If they scrolled by: `dmesg`, or Amiga+Up. Amiga+F2 ..
   Amiga+F10 show consoles 2-10, each with its own `zenix login:` prompt (log in as `root`, no password); Amiga+F1
   goes back. The floppy LED should go off before the kernel's messages (the bootblock stops the motor). Before the
   text appears the whole screen changes colour at every boot step (below): if it stops on a colour, that colour says
   where.

## The SD card: AmigaOS and Zenix side by side
`tools/mkdualcard.sh` makes an image of a whole card with a boot menu ([man/bootmenu.txt](man/bootmenu.txt)):
AmigaOS stays one key away, and Zenix has its own root and `/home` partitions.
1. You need two images of your own: `FAT.img`, the Emu68 boot partition (Emu68, `config.txt`, your Kickstart), and
   `AMIGA.img`, an Amiga RDB disk whose first partition is a small FFS partition named `BOOT`, followed by your
   AmigaOS partitions (`tools/rdbtool` from amitools makes one).
2. `tools/mkdualcard.sh zenix-card.img FAT.img AMIGA.img` (the header of the script lists the sizes it takes).
3. Write it to a spare card: `sudo bash tools/write-card.sh /dev/sdX --whole zenix-card.img` (`lsblk` shows the
   card's name). **Everything on the card is replaced.** The script refuses a disk that is not removable or not
   1-64 GB, shows the card and waits 5 seconds.
4. Put the card in the Amiga, take any disk out of the Gotek, and switch on. The boot menu offers AmigaOS or Zenix.
   Zenix's colours are then the ones below, with blue while `zenixboot` reads the kernel
   ([man/zenixboot.txt](man/zenixboot.txt)). If zenixboot finds a problem it says so on the AmigaOS screen and stops
   there.

## If it freezes: screen colours, then the previous-boot log
No serial cable is needed. Until the display is up, every boot step paints the **whole screen** one colour; a
freeze leaves the colour of the last step reached. (Before the first Zenix colour, Kickstart's own colours come and
go: dark and light grey at power-on, and its insert-disk picture. A Zenix colour only appears once the floppy has
started loading.)

| Screen | Where it stopped | What it likely means |
|---|---|---|
| **blue** | 1. bootblock: loading the kernel from the floppy (or zenixboot reading its files) | The floppy read hangs (Gotek, image) or takes very long. |
| **cyan** (light blue-green) | 2. kernel loaded; stage0 reads the Pi's tables, the memory list is collected | stage0 or Emu68's device tree (a guru here means the OS was still alive: stage0). |
| **magenta** (purple-pink) | 3. AmigaOS switched off; the kernel is copied to its home | The copy or the jump to the kernel (cache flush, A2). |
| **yellow** | 4. the kernel runs, relocating itself | Relocation, or the cache flush after it. |
| **orange** | 5. relocated; about to start the kernel's C code | The start of `kmain`, the kernel stack. |
| **green** | 6. log and serial port, hardware tables, ROM font | Printing the Pi / Zorro tables, the ROM font. |
| **brown** | 7. exception vectors and the memory manager (self-test) | Memory map from AmigaOS, or the memory self-test. |
| **pink** | 8. memory is fine; switching the instruction cache on | The cache (A1: `cpusha`). |
| **white** | 9. starting the display | Copper list, bitplane, chip RAM for the screen. |
| black with grey text | 10. the display is up | From here **the text** says where it is: the boot log is on the screen. |
| **grey** (after one of the above) | no display: no ROM font found or no chip RAM | Zenix carries on, but only on the serial port. |
| **the whole screen red** | the bootblock failed | No memory, or a floppy read error. |
| **a colour on top, red below** | the kernel stopped on an error at that step (a panic, an exception in the kernel) | The step is the top colour. Orange over red is also "this CPU is a 68000". |
| **white text on dark red** | a kernel panic after the display was up | The last lines on the screen say why. |

**After a freeze or a panic, do this:**
1. Take a photo of the screen (the whole screen: the colour, or the text).
2. Press **Ctrl + Left Amiga + Right Amiga** together (a warm reset). The Gotek still holds the floppy image, so
   Zenix boots again.
3. When the text appears, look for the lines between `=== previous boot (N) ended here ...` and
   `=== end of the previous boot's log ===`: the last 20 lines the frozen boot wrote, each marked `> `. Take a photo
   of them (Amiga+Up scrolls back if they went by). The first line also says whether it ended with a kernel panic.
4. At the prompt, `dmesg -p` shows the whole previous log, `dmesg` this boot's.

The log lives in the top 16.5 KB of chip RAM, which a warm reset does not clear (seen on the PiStorm A1200). If the
next boot says `klog: no log from a previous boot (power-on, or the memory was cleared)` right after a warm reset,
chip RAM did not survive it on your machine; please report that line. After a power-off the log is always gone. `klog: ... damaged (checksum)` means part of it was overwritten.

## What the boot messages should say
| Line | Means |
|---|---|
| `cpu: 68040 (attnflags f)` (or similar) | Emu68 reports a 68040-class CPU. |
| `pi: Emu68, BCM2711 (Pi 4/CM4)[, cache range opcodes], peripherals at 0xf2000000` | The device tree was read. If this says "not running under Emu68", stage0 did not find `devicetree.resource`. |
| `pi: emmc ... mailbox ... gpio ... genet ... gic ...` | The addresses the drivers will use. Expect emmc near 0xf234xxxx, mailbox near 0xf200b880, gpio 0xf2200000. |
| `zorro: N: manufacturer 6d73 product 33 ...` | Emu68's own boards (and RAM) as AmigaOS configured them. |
| `emmc: controller at ..., mailbox at ...` then `base clock`, `SD clock`, `card ready`, `card address`, `sectors`, `sector 0: ...` (`MBR partition table`, `Amiga RDB` or `unknown (first bytes ...)`) | The SD card driver, stage by stage. **The last line that appears shows how far it got.** |
| `ide: no drive found on the A1200/A600 port` | Expected when there is no IDE disk. Zenix read the Gayle ID first (0xD on an A1200; `ide: no A600/A1200 Gayle (Gayle id N)` would mean it saw something else, and then no IDE port is touched). Usually the status reads 0xFF and this comes at once; if the empty port reads 0 instead, a line `ide: ... status 0, waiting up to 10 s for a drive to start` comes first and the boot waits those 10 s (a slow disk may need them; please note whether it happens). Zenix then tries the SD card, then the A3000's SCSI. Gayle's interrupt sources were switched off first; `ide: stray IDE interrupt` later would mean they were not. |
| `kbd: reset warning ...` (in the previous boot's lines after Ctrl+Amiga+Amiga) | Your keyboard sends the reset warning: Zenix synced the disks before the reset (`... synced in N ms`). No such line is fine: not every keyboard sends it (Zenix does nothing then). |

## Then look at the disk
- `fdisk list` shows `ide0` (the whole SD card: its size in sectors) and its partitions.
- **Do not run `mkfs.ext2`, `fdisk init/add/del` or any write command on `ide0` or its partitions** unless you mean
  it: the card holds Emu68, the Kickstart ROM and your AmigaOS partitions. Booted from the floppy image, Zenix writes
  nothing to the card: the root is the RAM disk.
- `dmesg | grep emmc` prints just the SD driver's lines.

## What to report back
A photo or the text of `dmesg`, plus: did the prompt appear, did `fdisk list` show the card, and the last `emmc:` line
if something failed. If the machine hangs before any text: the colour of the screen (table above), and after a
warm reset the photo of the "previous boot" lines and whether the `klog:` lines say the log survived.

The SD card driver runs at the safe 25 MHz mode (about 12 MB/s at most); what is and is not verified is in
[limits.md](limits.md).
