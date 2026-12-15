/* SPDX-License-Identifier: GPL-2.0-only */
/* The start of a program that takes the kit from the shared library (DESIGN D72, user/crt0-zl.S): libz's _zstart
 * with main passed in, since the library cannot name the program's main. */
#include "libz.h"

extern char **_zargv;
void _zlstart(int (*m)(int, char **), int argc, char **argv) __attribute__((noreturn));
void _zlstart(int (*m)(int, char **), int argc, char **argv)
{
    _zargv = argv;
    _zexit(m(argc, argv));
}
