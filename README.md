# Zenix

**A Unix-like operating system for the Amiga. Real processes, a real shell, a real filesystem, on a 68020 with no MMU.**

Zenix boots on the Amiga itself and owns the whole machine: no AmigaOS underneath, no Linux, no emulation layer. It
borrows Kickstart only long enough to load its kernel, then switches AmigaOS off and runs its own scheduler, memory
manager, disk servers and ten text consoles.

```
 Zenix - a small Unix-like system for the Amiga
 68020+, no MMU needed. Type help.

zenix:~# uname
Zenix 0.2 m68k (68020+, no MMU)
zenix:~# echo "hello from $(uname | cut -d' ' -f1)"
hello from Zenix
```

> **Status (2026-10-24): runs on a real Amiga.** It boots on an A1200 (PiStorm32-lite, Emu68, Kickstart 3.2.3) from
> its SD card, with no floppy, next to AmigaOS on the same card, through a boot menu. Every change is tested first on a
> set of emulated Amigas (FS-UAE), then on the real one. It is young (started 2026-10-22), changing
> every day, and not yet released.

## Why it's interesting

- 🧠 **No MMU needed.** Any Amiga with a 68020 or better can run it, a stock A1200 included. Programs are relocated as they
  load, and a crashing program is killed and its memory freed while the rest keep running.
- 🛡️ **Full memory protection where there is an MMU, on by default.** On a 68030, 68040 or 68060 with a working MMU,
  every process sees only its own memory, its code read-only, and what it is given on purpose: the system's servers
  and drivers too, each seeing only the exact bytes of the requests it is serving, the device it claimed and memory
  shared with it. A stray read or write ends that process with a message naming whose memory it hit, and the kernel
  and other programs stay safe (the display server still reaches chip RAM through the blitter). `zenixboot MMU=OFF`
  (or the left mouse button held at boot) turns it off; an LC or EC 68040/68060, which only its MMU's own
  instructions tell apart, gets it with `MMU=ON` ([docs/d60-full-protection.md](docs/d60-full-protection.md),
  [docs/d41-memory-protection.md](docs/d41-memory-protection.md)). A 68020, a CPU without an MMU or the PiStorm runs
  exactly as before.
- ✉️ **Built on messages, like Exec and QNX.** The disk and the filesystems are separate servers. A call to one passes
  a pointer, not a copy, so reading a file copies the data exactly once.
- ⚖️ **Fair and responsive.** 32 priority levels with `nice`, 50 ms time slices, and priority inheritance: a server
  always works at the speed of whoever is waiting for it.
- 💾 **Talks to the rest of the world.** Its filesystem is ext2, which Linux reads, writes and checks. It reads Amiga
  RDB and PC partition tables and keeps AmigaOS partitions untouched. Plus ZenixFS, its own copy-on-write filesystem.
- 🖥️ **A proper Unix at the keyboard.** A bash-like shell with job control, history and completion, 184 programs with
  manual pages, users and permissions, ten consoles on Amiga+F1 to F10, an ANSI/VT100 terminal with scrollback.
- 🌐 **On the network, even a stock A1200.** TCP/IP (lwIP) as a server loaded only when a program opens a socket;
  BSD sockets, `ping`, `ifconfig`, `route`, `netstat`; SLIP over a null-modem cable to a Linux PC, which shares its
  network through `zenix-slirp` (no root needed): [docs/network-serial.md](docs/network-serial.md).
- 🔁 **Lives next to AmigaOS.** A boot menu picks the system; `bootzenix` in AmigaOS and `bootamigaos` in Zenix
  switch between them with one command.

## How it fits together

```
   sh   ls   grep   edit   less   cu   ...                  programs (user mode, loaded anywhere in RAM)
     \    |     |    /                                       system calls (TRAP #0), every pointer checked
 ┌──────────────────────────────────────────────────────┐
 │ kernel: scheduler · memory · message ports · files,   │
 │ pipes, tty · console (Copper + blitter) · drivers     │
 └──────────────────────────────────────────────────────┘
     |               |                 |              |      messages, zero-copy
   fsd (ext2)    zfsd (ZenixFS)    diskd (disks)   netd (TCP/IP)   servers (user mode)
```

The full picture is in [docs/architecture.md](docs/architecture.md). The reasons behind it (why no `fork`, why
messages, why ext2, why it boots through Kickstart) are in [docs/why.md](docs/why.md).

## Try it

You need the `m68k-elf` cross toolchain (gcc and binutils), Python 3, e2fsprogs and `fakeroot`; for the demo floppies
also libdeflate (its library, for `make demo`'s packer). For the tests you also need FS-UAE and your own Kickstart ROMs.

```sh
make              # build/zenix.adf (boot floppy) and build/zenix.hdf (root disk)
make run          # boot it in an FS-UAE window
make check        # every test, host and emulator (about 4 hours: 238 minutes when last measured, 2026-11-17)
```

For a PiStorm SD card, `tools/mkdualcard.sh` builds a card image with the boot menu, an AmigaOS partition and Zenix.
See [docs/pi-first-boot.md](docs/pi-first-boot.md).

> ⚠️ **Not locked as shipped.** Root logs in by itself on console 1 and nobody has a password. Set them with `passwd`
> and remove `/etc/autologin`. And without memory protection (no MMU, or `MMU=OFF`), permissions guard against
> mistakes, not against a program written to cheat ([docs/limits.md](docs/limits.md)); even with it, the system's
> servers and root stay trusted (d41 section 2).

## Read more

| | |
|---|---|
| [Why it works this way](docs/why.md) | The thinking behind each big decision, in plain words |
| [Architecture](docs/architecture.md) | Every part, how it works and where it lives |
| [How it works](docs/how-it-works.md) | Walk-throughs: power-on to prompt, a pipe, a crash |
| [Source tree](docs/source-tree.md) | What each folder and file is |
| [Features](docs/features.md) · [Limits](docs/limits.md) | What it can do, what it can't (yet) |
| [Commands](docs/commands.md) | All 184 programs, each with its manual page |
| [Roadmap](docs/ROADMAP.md) · [Design decisions](docs/DESIGN.md) | Where it's going, and what was decided |
| [Next to AmigaOS](docs/vs-amigaos.md) · [Next to Unix](docs/vs-unix-linux.md) | How it compares |

All documents: [docs/README.md](docs/README.md).

## Licence

Zenix's own code is GPL-2.0-only ([LICENSE](LICENSE)). Everything taken from other projects keeps its own licence;
each is pinned to one version, and its licence text is in the tree at the place named and on the installed system
in `/usr/share/licenses/` (in the package that carries the code).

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
| QuickJS-ng (JavaScript) | `ports/netsurf/upstream/quickjs` | 0.17.0 | MIT | `ports/netsurf/upstream/quickjs/LICENSE` |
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

`archive/` is the author's older code (MIT, `archive/README`), kept for reference and not built. The optional package
`openmui` is built from a separate repository at build time (AROS Public License) and is not in this tree.
`tools/docs-check.sh` keeps this table whole: it fails when a folder of `ports/`, `crypto/` or `libc/` is not named
in it.
