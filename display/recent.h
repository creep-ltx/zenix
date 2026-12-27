/* SPDX-License-Identifier: GPL-2.0-only */
/* The files a program had open last (display/lib/recent.c), for its menu's File, Recent: ~/.config/PROG/recent, a whole
 * path a line, the newest first. */
#pragma once
#include "display.h"
#include "proto.h"
#define RECENT_N 12                     /* kept; a menu shows the first ten */
void recent_load(const char *prog);
int recent_add(const char *path);       /* now the newest, the file written -> 1: the menu is another one */
const char *recent_at(int i);           /* 0: no such */
int recent_items(char *o, int cap);     /* the sub-menu's text -> its length; it ends before a path that does not fit (the picks' numbers are the list's) */
/* For a program whose menu begins "File\tNew..\tOpen...\t": Recent is put after Open (item 2) of window win's menu */
int recent_see(const char *path, int win, const char *menus);   /* every pass of the loop: another document's path is added -> 1 */
void recent_menu(int win, const char *menus);
const char *recent_pick(const struct dpyev *e, int win);        /* the event is a pick there: the path, "" none; 0: another event */
