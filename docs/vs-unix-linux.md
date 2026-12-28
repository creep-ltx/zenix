# Zenix compared with Unix and Linux

Statements about Unix, Linux, Minix, QNX and Fuzix are from general knowledge; Zenix statements are read from the
source (last checked 2026-12-28). Not benchmarked against any of them.

## What Zenix keeps from Unix

- The **user experience**: a tree rooted at `/`, files/directories/links, pipes and redirects, a shell with
  scripting and job control, a text userland (`ls cat grep sed sort find tar gzip diff ...`) with standard flags
  and standard output formats, `man`, `/etc/motd`, `$USER`, `$PATH`-style environment, exit statuses, `^C` and
  `^D`.
- **Everything is a file descriptor**: files, pipes, sockets, terminals, `/dev/null`, `/dev/zero`, `/dev/tty`.
- **The process model's skeleton:** `spawn` + `wait` + exit status, per-process cwd, environment and fd table,
  zombies until reaped (one nobody will wait for is freed by the kernel).
- **ext2** as the on-disk format, so a Zenix disk can be mounted on Linux and fsck'd with `e2fsck`; the Zenix
  `mkfs.ext2` and `fsck.ext2` are checked against the host tools.
- **BSD sockets** and a **POSIX-flavoured libc** (incomplete; larger programs use a port of picolibc).

## What is different - and why

| | Unix / Linux | Zenix |
|---|---|---|
| Hardware | MMU required (Linux: separate no-MMU uClinux port) | MMU not required: one address space, addresses are physical |
| Process creation | `fork` + `exec` | `spawn` only. `fork` needs address translation (a copy would otherwise need different addresses) |
| Memory protection | Per-process virtual memory; a wild write is a segfault | On a 68030, 68040 or 68060 with an MMU each process sees only its own memory and a wild write kills it. Without an MMU, pointers are checked at system calls only |
| Kernel structure | Monolithic (Linux) with loadable modules | Small kernel + servers behind synchronous message ports (filesystems, disk, network, display, sound, USB); the tty, the pipes and the disk drivers are in the kernel |
| Kernel concurrency | Preemptive kernel, locks, RCU, per-CPU data | Kernel never preempted: single thread of control, no locks; sleeping = blocking in `schedule()` |
| System calls | Hundreds, `int 0x80`/`syscall` | About a hundred (architecture.md section 7), `TRAP #0` |
| Syscall into the filesystem | Function call into a VFS inside the kernel | Message to a user-mode server; the client blocks, the server writes straight into the client's buffer |
| IPC | Pipes, sockets, signals, SysV/POSIX IPC, shared memory, futexes | Pipes, sockets, signals, kernel messages and shared memory regions; no futexes, no threads |
| Signals | `sigaction`, handlers, masks | Linux's numbers and defaults, `sigaction`/`signal`/`sigprocmask`, `SA_RESTART`, `alarm`, SIGCHLD/SIGPIPE, process groups and a foreground group per console (^C/^Z to a whole pipeline), `poll`/`select` (DESIGN D16); no handlers for faults, no POSIX session ids, no `sigaltstack` |
| Users/permissions | uid/gid enforced by the kernel with MMU backing | Built (D8): real and effective uids, set-user-id programs, permission checks in the filesystem servers, `login`/`su`/`passwd`; without an MMU no security boundary against a program written to cheat |
| Memory allocation | Virtual memory, demand paging, swap, overcommit | Physical blocks, no paging, no swap; fragmentation is managed by allocation policy; every block has an owner |
| Executables | ELF (shared objects, dynamic linking) | ZEXE: an image + relocation table, mostly linked statically; shared code for a few programs and one shared library for the desktop; no general dynamic linking |
| Scheduling | CFS/EEVDF, priorities, nice, multicore | Strict priorities (nice -20..19 on 32 levels), round robin within one on a 100 Hz tick, priority inheritance through servers, one CPU, no CPU-time shares |
| Time | 64-bit time, NTP | Seconds since 1970 in an unsigned 32-bit number; the Amiga's battery clock and `sntp` |
| Terminals | tty layer, ptys, termios, virtual consoles (Alt+F1..) | Ten virtual consoles /dev/tty1..10 (Amiga+F1..F10) with a login each, pseudo-terminals, a controlling tty per process, partial termios (raw / no-signal flags); ANSI/VT100 interpreted in the kernel |
| Networking, graphics, sound | Full | TCP/IP (lwIP) with BSD sockets; its own display server and two desktops; a sound server for Paula. No X11 or Wayland |

## Closest relatives

- **Linux without an MMU (uClinux).** Same hardware assumption, but Linux inherits the `fork` problem
  (`vfork` only), needs relocatable "FLAT" binaries and is sensitive to memory fragmentation. It was tried on the
  Amiga before Zenix and rejected as slow and fragile. Zenix is smaller and was designed around that machine.
- **Fuzix.** A Unix for small machines (8-bit design, also ported to the Amiga by the project). Zenix is
  32-bit-first and message-structured; code from Fuzix could be taken because both are GPLv2.
- **Minix 3 and QNX.** Zenix's *architecture* is closest to these: a small kernel, filesystems and drivers as
  user-mode servers, **synchronous** send/receive/reply messages. They rely on an MMU to isolate the servers; Zenix
  isolates them where the CPU has one, and must trust them where it has none.
- **AmigaOS** shares more with Zenix than Linux does at the level of mechanics - see vs-amigaos.md.

## Practical consequences for porting software

- Programs that use `read/write/open/spawn/pipe`, BSD sockets and the libc subset port easily: most commands were
  written for Zenix, and larger programs (Lua, tcc, NetSurf's engine, lwIP, BearSSL) are ported.
- Programs that use `fork`, `mmap`, threads or dynamic loading do not run as they are.
- There is no `/proc`; `ps`, `free` and `uptime` use dedicated system calls (`procinfo`, `meminfo`).

## Licence

Zenix is **GPL-2.0-only**, so Linux and Fuzix code can be reused (DESIGN.md D9).
