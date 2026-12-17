/* SPDX-License-Identifier: GPL-2.0-only */
/* zslim.c: what a page without JavaScript no longer needs, let go once it is built (DESIGN D85) */
#ifndef ZSLIM_H
#define ZSLIM_H
struct hlcache_handle;
unsigned long zslim_page(struct hlcache_handle *h);
void zslim_install(void);               /* pages are slimmed while their boxes are built, too (patch slim-box's hook) */    /* -> the elements slimmed (0: not an HTML page) */
#endif
