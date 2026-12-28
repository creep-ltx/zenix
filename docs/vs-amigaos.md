# Zenix compared with AmigaOS

AmigaOS facts below are from general knowledge of Exec, DOS and Intuition (the ROM Kernel Manuals are in the
knowledge base under `manuals/`); Zenix facts are read from this source tree (last checked 2026-12-28). Nothing here
is a speed comparison.

## What they share (and why Zenix was built this way)

- **Same machine model:** chip and fast RAM as separate pools, custom chips driven directly, and no MMU required:
  most Amigas have none. Addresses are physical, as AmigaOS's are.
- **Message passing as the core idea.** Exec's message ports are the model for Zenix's `port_create / call / recv
  / reply`. A message carries pointers, not data (ROADMAP principle 9) - the Amiga's famous speed trick, kept
  deliberately.
- **Servers instead of a fat kernel.** AmigaOS filesystems are handler *processes* reached by DOS packets. Zenix's
  filesystem servers and disk server are the same idea, and so are its network, display, sound and USB servers.
- **Relocating executables.** AmigaOS HUNK files carry relocation tables and are loaded wherever memory is free;
  Zenix's ZEXE does the same with a much simpler format.
- **Preemptive multitasking** with a small kernel and fast context switches.
- **Hardware used natively:** the Copper and the blitter do the display work.

## Where they differ

| | AmigaOS | Zenix |
|---|---|---|
| Role of the OS | Runs on the ROM; applications and the OS coexist | Takes over the whole machine after loading; AmigaOS is one reboot away (a boot menu, `reboot amigaos`) |
| Memory protection | None | On by default on a 68030, 68040 or 68060 with an MMU: a program sees only its own memory. None without an MMU |
| Message semantics | Asynchronous: `PutMsg` returns at once, the receiver `GetMsg`s/`ReplyMsg`s, signals wake tasks | Synchronous call: the client blocks until the reply (QNX/Minix style) |
| Messages and memory | Message is a struct in sender memory; ownership by convention | Same, but the kernel tracks *who owns what* per block |
| Scheduling | Priority-based preemptive, with time slicing among equals | The same rule: priorities (nice -20..19), 50 ms slices among equals; servers inherit their client's priority |
| Kernel preemption | `Forbid()` / `Disable()` let tasks turn off multitasking/interrupts | Kernel code is never preempted: no locks anywhere in the kernel |
| Memory cleanup | A task must free what it allocated; leaks survive a crash | Every block has an owner; death frees everything automatically |
| Crash | A bad pointer or illegal instruction raises a Guru Meditation and usually takes the whole machine | The offending process is killed, the rest continues |
| Program model | `exec` tasks and DOS processes; startup from a CLI or Workbench | Unix: `spawn(path, argv, stdio)`, exit status, `wait` |
| File naming | `DH0:dir/file`, volumes and assigns, case-insensitive | One tree rooted at `/`, case-sensitive, mount-based |
| Filesystems | OFS/FFS/PFS3/SFS, `DosType` in the RDB selects the handler | ext2 and ZenixFS (its own, copy-on-write) for itself; FAT, exFAT, OFS, FFS and NFS mounted to share files, PFS3 and CD-ROMs read-only |
| I/O model | Packets/IORequests to devices; ReadArgs templates; `Wait()` on signals | Everything is a file descriptor: `read/write` on files, ttys, pipes, sockets; signals and `poll` |
| Pipes | Not a core concept (`PIPE:` handler) | Kernel pipes, first-class, `|` in the shell |
| Libraries | Shared libraries opened at run time with a jump table (`OpenLibrary`) | Programs are mostly linked statically; the desktop's programs share one library, and processes running the same shell or login share its code |
| GUI | Intuition, windows, screens, gadgets, ReAction/MUI | A text system on ten consoles (Amiga+F1..F10), and two desktops on top of it: zdesk for the Amiga's chipset and Zenith for graphics cards |
| Drivers/devices | `.device` and `.library` files, loaded on demand, resident modules in ROM | Disk, floppy, keyboard and serial drivers in the kernel; network, USB, sound and display drivers as processes; graphics card drivers loaded from a file |
| CPU | 68000 and up | 68020 and up (a 68000 is refused) |
| Real hardware | Decades of it | Runs on A1200s, with a PiStorm32-lite and with a 68060 card |

## What Zenix gives up, and what it brings back

- **AmigaOS programs are not native.** Zenix is not binary compatible and has no Exec, Intuition or `dos.library` of
  its own. ZINE runs AmigaOS programs: a program with windows runs beside everything else on the desktop, and one
  that takes the whole machine gets it while Zenix waits. Not every program works ([zine](man/zine.txt)).
- **The 68000 and 68010:** Zenix needs a 68020 or better (ROADMAP: 68000 is not a target).
- **Hardware reach:** AmigaOS drivers cover far more Zorro cards, graphics cards and USB devices. Zenix has what
  its authors have written ([features.md](features.md)).
- **Memory:** AmigaOS keeps most of itself in ROM. Zenix's kernel and servers are in RAM, so it is made for an A1200
  with some fast RAM.

## What Zenix gains

- A **Unix environment**: `/`, pipes, a real shell with scripting, small composable tools, `man`.
- **Containment:** a crashing program does not bring down the machine, and its memory comes back automatically; with
  an MMU it cannot write into another program's memory either.
- **A filesystem that Linux can read** and fsck (ext2), and ZenixFS, which stays consistent after a crash by
  committing atomically.
- A kernel that is never preempted, so it has no locks: no `Forbid` bugs, no lock ordering.
- Predictable behaviour: one mechanism per job (messages), no parallel APIs for the same thing.

## The difference that matters most

AmigaOS cannot protect programs from each other, and Zenix on a machine without an MMU cannot either: a wild write can
damage another program. There the difference is what happens next: AmigaOS leaves the damage and the leaked memory,
Zenix cleans up after a program that crashes visibly. On a 68030, 68040 or 68060 with an MMU, Zenix stops the write
itself. What protection does not cover is in [limits.md](limits.md).
