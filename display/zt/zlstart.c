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

/* D72 2.5: the kit's interface's version marks. Every time an exported struct or data layout grows, a new
 * __zl_abi_N is defined here and appended to libzt.exports; crt0-zl.S names the newest one, so a program built
 * against that kit is refused on an older library ("library too old") even when it calls only older functions. */
const unsigned char __zl_abi_1 = 1;
/* D73 (docs/d73-zenith-clock.md 7): zt_iconname grew by nine icons (ZI_N 32 -> 41) */
const unsigned char __zl_abi_2 = 2;
/* D77 (docs/d77-zenith-mail.md 3): zt_w grew (a table's cell font) and zt_iconname (mail) */
const unsigned char __zl_abi_3 = 3;
/* D77 (docs/d77-zenith-irc.md): zt_iconname grew by the icon chat (zenith-irc) */
const unsigned char __zl_abi_4 = 4;
/* D78 (docs/d78-media.md 5): dpy_pixels exported (DPY_PIXELS, a new request): a program using it needs this library */
const unsigned char __zl_abi_5 = 5;
/* D108 (docs/d108-ui-rework.md 5): zt_theme grew by margin, bar and status (against D74's freeze: D112 put it back; a
 * library since keeps the three values after zt_th's storage for programs built against this mark) */
const unsigned char __zl_abi_6 = 6;
/* D112 (docs/d112-zenith-prefs.md 5): zt_theme back at its frozen size, zt_lk exported (margin, bar, status) */
const unsigned char __zl_abi_7 = 7;
/* D122 (docs/d122-workbench-themes.md 3.4-3.5): zt_lk grew (the panel's menus and title, the scroll bars' arrows) */
const unsigned char __zl_abi_8 = 8;
/* D124 (docs/d124-remote-full.md 10): the canvas flag ZWX_OWN honoured (the kit never fills such a canvas first): a
 * program that sets it on an older library would see its picture wiped at the kit's redraws */
const unsigned char __zl_abi_9 = 9;
const unsigned char __zl_abi_10 = 10;   /* D127: the sheet grid (ZW_SHEET), zt_w.ext */
