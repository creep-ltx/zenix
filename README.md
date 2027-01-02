# Zenix

**A Unix-like operating system for the Amiga, with a desktop of its own. It runs on a 68020 and needs no MMU.**

![Zenith, the desktop: the file manager, the word processor and a terminal](docs/images/desktop.png)

Zenix boots on the Amiga itself and owns the whole machine: no AmigaOS underneath, no Linux, no emulator. It has real
processes, a shell, users and permissions, a network and hundreds of commands and programs, and it can live next to
AmigaOS on the same disk.

| It needs | |
|---|---|
| **Processor** | 68020, 68030, 68040 or 68060. An FPU or an MMU is used when there is one |
| **Memory** | made for a stock A1200 with 4 MB of fast RAM; the text system also starts on a bare A1200 |
| **Kickstart** | 2.04 or later, only to load the kernel |
| **Graphics** | the Amiga's own chipset, a Picasso II, or a PiStorm's HDMI |

> **Status:** Zenix runs on real Amigas, an A1200 with a PiStorm32-lite and one with a 68060 card, and is tested on
> emulated ones from a stock A1200 up. It changes every day, and there is no ready-made download yet: you build it from
> the source.

## A tour

### Two desktops

**Zenith** (above) is the desktop for graphics cards and the PiStorm, with smooth fonts and themes. **zdesk** is the
one for the Amiga's own chipset. Both have movable windows, menus, nine workspaces and shortcuts you can change.

![Nine of Zenith's themes](docs/images/themes.png)

*Nine of the thirteen themes. A theme is a folder with a text file and pictures, so you can
[make your own](docs/zenith-themes.md).*

### Office and web

| | |
|---|---|
| ![A spreadsheet with a chart, and the home budget](docs/images/office.png) | ![The web browser](docs/images/web.png) |
| **Zenith Office:** a word processor, a spreadsheet, a database and a home budget. Files from Word, Excel and LibreOffice open and save, and all of it prints to PDF. | **Zenith Web:** NetSurf's engine with HTTPS, tabs, CSS and JavaScript that is loaded only when a page needs it. |

### Amiga programs

![HippoPlayer, an Amiga program, in a window on Zenith](docs/images/amiga.png)

**ZINE** runs AmigaOS programs on Zenix. Programs with windows, like HippoPlayer here, run beside everything else on
the desktop. Demos and games that take the whole machine get it, and Zenix carries on when they end.

### The text console

![The shell on the text console](docs/images/console.png)

Ten consoles on Amiga+F1 to F10, each with its own login, in colour, with UTF-8 and scrollback. This is all of Zenix
without a desktop, and it is enough for a small machine.

## What is in it

**The system**

| | |
|---|---|
| **Kernel** | Pre-emptive, with 32 priorities, signals, shared code and fast messages. Disks, filesystems, network, sound and display are separate servers |
| **Memory protection** | On by default on a 68030, 68040 or 68060 with an MMU: a program sees only its own memory. Without an MMU a crashing program is stopped and its memory freed |
| **Filesystems** | ext2 and ZenixFS (copy-on-write) for Zenix itself. FAT, exFAT, Amiga OFS and FFS, and NFS to share files. PFS3 and CD-ROMs, read-only |
| **Network** | TCP/IP over an A2065, an NE2000 PC Card, a plipbox, the PiStorm's Ethernet or a serial cable. Network cards are found and set up at boot |
| **Sound** | A sound server for Paula; WAV, 8SVX and AIFF; MOD, MED, S3M and XM modules |
| **Disks and USB** | IDE and CF, floppies, the A3000's SCSI, the PiStorm's SD card and USB sticks |
| **Packages** | `zpkg` installs, updates and removes signed packages, and an update can be taken back |
| **AmigaOS beside it** | A boot menu, and one command in each system to restart into the other |

**On the desktop**

| | |
|---|---|
| **Everyday** | Files, terminal, text editor, picture viewer, PDF viewer, calculator, archives, screenshots, help |
| **Internet** | Web browser, mail, IRC, calendar with CalDAV, file transfer over SFTP and FTP |
| **Office** | Write, Sheet, Base and Budget, with English and Swedish spelling |
| **Media** | A player for video and sound, an editor for icons and bitmap fonts |
| **System** | Settings, software, a system monitor, a theme editor, Amiga programs |

**In the shell**

| | |
|---|---|
| **The shell** | In the style of bash: job control, history, completion, functions, scripts |
| **Commands** | The usual Unix ones, `awk`, `sed`, `grep`, `find`, `tar` and `less` among them, each with a manual page |
| **Full-screen programs** | The editors `edit` and Sumi, the file manager Ahiru, the monitor `ctop`, a Markdown viewer |
| **Internet** | `ssh`, `sftp`, `ftp`, `wget`, mail, IRC, and `telnet` for bulletin boards, with Zmodem and the right fonts |
| **Programming** | A C compiler, assembler, linker, debugger and `make` that run on the Amiga, and Lua |
| **Games** | Tetris, Adventure and other BSD games, Frotz for text adventures, a light-cycle duel |

The complete list, with how each part was tested, is in [docs/features.md](docs/features.md). What is missing is in
[docs/limits.md](docs/limits.md).

## How it fits together

```
   sh   ls   zenith   zenith-web   mail   ...         programs
    |    |     |          |          |                system calls, every pointer checked
 +-----------------------------------------------+
 |  kernel: scheduler, memory, messages, files,  |
 |  pipes, consoles, drivers                     |
 +-----------------------------------------------+
    |         |         |         |          |        messages
  disks   filesystems  network  sound     display     servers, each a process of its own
```

A message carries a pointer, not a copy, and a server works at the priority of whoever is waiting for it.
[Why it works this way](docs/why.md) explains the big decisions in plain words.

## Try it

You need Linux with the `m68k-elf` cross compiler (gcc and binutils), Python 3, e2fsprogs and `fakeroot`. To run it in
an emulator you also need FS-UAE and your own Kickstart ROM. The Makefile finds `m68k-elf-gcc` on your PATH or in
`~/opt/m68k-elf/bin`; if yours is elsewhere, give `make TOOLPREFIX=/path/to/bin/m68k-elf-`.

```sh
make              # build/zenix.adf (boot floppy) and build/zenix.hdf (root disk)
make run          # start it in an FS-UAE window
make packages     # the desktops, Office, the browser and the rest, as packages
```

For a PiStorm, `tools/mkdualcard.sh` makes an SD card image with a boot menu, room for AmigaOS, and Zenix:
[docs/pi-first-boot.md](docs/pi-first-boot.md).

> **Before you put it on a network:** root logs in by itself on console 1 and nobody has a password. Set them with
> `passwd` and remove `/etc/autologin`. Without an MMU, permissions guard against mistakes, not against a program
> written to cheat.

## Read more

| | |
|---|---|
| [Features](docs/features.md) and [limits](docs/limits.md) | What it can do, and what it cannot |
| [Commands](docs/commands.md) | Every command, with its manual page |
| [How it works](docs/how-it-works.md) | From power-on to the prompt, a pipe, a crash |
| [Architecture](docs/architecture.md) and [source tree](docs/source-tree.md) | Every part and where it lives |
| [Making Zenith programs](docs/zenith-dev-guide.md) and [themes](docs/zenith-themes.md) | For the desktop, in C or Lua |
| [Next to AmigaOS](docs/vs-amigaos.md) and [next to Unix](docs/vs-unix-linux.md) | How it compares |
| [Roadmap](docs/ROADMAP.md) and [design decisions](docs/DESIGN.md) | Where it is going, and why |

All documents: [docs/README.md](docs/README.md).

## Licence

Zenix's own code is GPL-2.0-only ([LICENSE](LICENSE)). Everything taken from other projects keeps its own licence;
each is pinned to one version, and its licence text is in the tree at the place named and on the installed system
in `/usr/share/licenses/` (in the package that carries the code).

<details>
<summary><b>Everything Zenix includes from other projects, with its version and licence</b></summary>

| Work | Where | Version | Licence | Its text |
|---|---|---|---|---|
| picolibc (the C library) | `libc/picolibc` | 1.8.10 | BSD 2- and 3-clause and older permissive licences, file by file; Ryu's float conversion (Apache-2.0 or Boost-1.0) used under Boost-1.0 | `libc/picolibc/COPYING.picolibc` |
| lwIP (TCP/IP) | `net/lwip` | 2.2.1 (77dcd25) | BSD-3-Clause | `net/lwip/COPYING` |
| BearSSL (TLS) | `crypto/bearssl` | commit 7bea48e | MIT | `crypto/bearssl/LICENSE` |
| Monocypher | `crypto/monocypher` | commit f5f0a19 | BSD-2-Clause or CC0-1.0 | `crypto/monocypher/LICENCE` |
| OpenSSH's Blowfish and bcrypt_pbkdf | `crypto/openssh` | V_10_6_P1 (4cdb6b6) | BSD-3-Clause, ISC | `crypto/openssh/LICENCE` |
| NetSurf (the browser's engine) | `ports/netsurf/upstream/netsurf` | 3.11 | GPL-2.0-only, some files MIT | `ports/netsurf/upstream/netsurf/COPYING` |
| NetSurf's libraries: libcss, libdom, libhubbub, libparserutils, libwapcaplet, libnsutils, libnsgif, libnsbmp, libsvgtiny | `ports/netsurf/upstream/lib*` | as in NetSurf 3.11 | MIT | `COPYING` in each folder |
| netsurf-switch's QuickJS back end and canvas | inside `ports/netsurf` (its patches) | commit 93d00ff | GPL-2.0-only | the files' headers |
| QuickJS-ng (JavaScript) | `ports/netsurf/upstream/quickjs` | 0.19.0 | MIT | `ports/netsurf/upstream/quickjs/LICENSE` |
| Lua | `ports/lua` | 5.4.9 | MIT | `ports/lua/upstream/LICENSE` |
| TinyCC (the C compiler) | `ports/tcc` | mob branch, commit f830a16 | LGPL-2.1; `include/stdatomic.h` is not taken (Apache-2.0 with LLVM exception) | `ports/tcc/upstream/COPYING` |
| pdpmake (make) | `ports/pdpmake` | 2.0.4 | public domain (the Unlicense) | `ports/pdpmake/upstream/LICENSE` |
| Frotz (the Z-machine) | `ports/frotz` | 2.55 | GPL-2.0-or-later | `ports/frotz/upstream/COPYING` |
| "All Things Devours" (a story file) | `ports/frotz/stories` | | public domain | `ports/frotz/stories/README` |
| Twelve BSD games | `ports/bsdgames` | NetBSD 10.2 | BSD 3-clause and 2-clause | `ports/bsdgames/LICENSE` |
| miniz (inflate, deflate) | `user/miniz` | a cut-down copy | MIT | `user/miniz/LICENSE` |
| Motorola's M68060 Software Package and M68040 FPSP | `user/zine/msp` | as in Linux 7.3 | Motorola's own licence (use, change and distribute with the notice kept) | `user/zine/msp/NOTICE`, `060/README`, `040/README` |
| The Go fonts | `display/ttf/go*.ttf` | cut down | BSD-3-Clause (Bigelow & Holmes) | `display/ttf/gofont.LICENSE` |
| Zenix Symbols font (from DejaVu Sans 2.37 and Noto Sans Symbols 2) | `display/ttf/zenix-symbols.ttf` | cut and renamed | Bitstream Vera's licence, OFL-1.1 | `display/ttf/zenix-symbols.LICENSE` |
| Mozilla's certificate list (the TLS roots) | `tools/certdata` | | MPL-2.0 | `tools/certdata.COPYING` |
| Linux's 8x8 console font | `tools/font_8x8.c` | Linux, 2026-10-27 | GPL-2.0 | `tools/font_8x8.COPYING` |
| The Raspberry Pi CM4 device tree (a test file, not shipped) | `tools/testdata` | Emu68's release | GPL-2.0 | `tools/testdata/README` |
| The author's own programs from other repositories: Ahiru, ctop, Sumi, Maki, Markdown, the text-UI library, the Zmodem engine, `user/regex.c` | `ports/ahiru`, `ports/ctop`, `ports/sumi`, `ports/maki`, `ports/markdown`, `ports/tui`, `user/xfer`, `user/regex.c` | the commit in each `README` | MIT | `upstream/LICENSE` in each, `user/xfer/LICENSE`, the file's head |

</details>

`archive/` is the author's older code (MIT, `archive/README`), kept for reference and not built. The optional package
`openmui` is built from a separate repository at build time (AROS Public License) and is not in this tree;
the same holds for `installerlg` (InstallerLG by Ola Söder, github.com/sodero/InstallerLG, AROS Public License)
and for `scummvm` (ScummVM 2.5.1, scummvm.org, GPL version 2 or later; Zenix's part of it is `ports/scummvm`).
`tools/docs-check.sh` keeps this table whole: it fails when a folder of `ports/`, `crypto/` or `libc/` is not named
in it.
