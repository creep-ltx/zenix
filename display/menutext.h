/* SPDX-License-Identifier: GPL-2.0-only */
/* The menus' text (DPY_MENU, display/proto.h's grammar: "Title\tItem\tItem\nTitle...", the bytes MNU_*): one reader
 * for the desktops' bars that show a program's menus, zdesk's and Zenith's panel (display/lib/menutext.c) */
#pragma once

struct mitem {                  /* an item: its flags, label, shortcut and sub-items */
    const char *lab, *key, *sub;
    int llen, klen;
    unsigned char off, chk, ckd, bar;
};
int mnu_seglen(const char *s);                          /* bytes up to the next \t, \n or the end */
const char *mnu_title(const char *menus, int m);        /* the m-th menu's title (its items after it), 0 past the last */
const char *mnu_parse(const char *s, struct mitem *it); /* the item at s -> where it ends */
int mnu_item(const char *menu, int i, struct mitem *it);    /* item i of the menu at its title -> 1, 0 past the last */
int mnu_sub(const struct mitem *it, int j, struct mitem *o);    /* sub-item j of it -> 1, 0 past the last */
