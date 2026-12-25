/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* The version of Zenix (DESIGN D15, docs/d15-self-updates.md): the one place it is written. The number orders versions
 * (YYYYMMDDNN: the date and a count within the day; a bundle, a package and the kernel all carry it, and an update
 * never installs a lower one); the string is what people read (uname). The kernel reports both (SYS_update INFO),
 * tools/mkzup.py reads them from here for the packages and checks that the kernel in a bundle carries the bundle's
 * number (the "ZVER" record in the kernel image, kernel/syscall.c). A test build may set its own:
 * make BUILD=/tmp/x ZVNUM=2026102701 ZVSTR=0.2-test (a build directory of its own: not tracked as a dependency). */
#ifdef ZENIX_VNUM_SET
#define ZENIX_VNUM ZENIX_VNUM_SET
#else
#define ZENIX_VNUM 2026103000u
#endif
/* The series (DESIGN D86, docs/d86-package-versions.md): x.y of every version string, changed only on purpose. A
 * release's system string is x.y.z (ZVSTR from tools/mkrepo.py nextsys); a program that prints its version prints the
 * series, never ZENIX_VSTR, so that a new system string leaves its bytes (and its package) unchanged. */
#define ZENIX_SERIES "0.2"
#ifdef ZENIX_VSTR_SET
#define ZENIX_VSTR ZENIX_VSTR_SET
#else
#define ZENIX_VSTR ZENIX_SERIES
#endif
/* The system interface level (DESIGN D76, docs/d76-updates.md): what a package outside the base group may use of the
 * system (the system calls and their structures, the servers' protocols, the C library's view of them). Raised by one
 * whenever those headers change (tools/abi.py: kernel/abi.sum holds the level and their checksum; its check fails until
 * the level is raised). The kernel carries it in its version record ("ZABI"); tools/mkrepo.py makes a changed
 * package depend on the oldest system of at least this level, so it installs live on such a system. Never lowered. */
#define ZENIX_ABI 10u
