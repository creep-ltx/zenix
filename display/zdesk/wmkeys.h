/* SPDX-License-Identifier: GPL-2.0-only */
/* The desktop's global keys (wmkeys.c): one reader of the keys file for zdesk and Zenith's session (DESIGN D70
 * stage 6), so a user's keys carry over */
#pragma once
#include "../display.h"
#define NKEY 48
enum { A_TERMINAL = 1, A_RUN, A_CLOSE, A_MIN, A_NEXT, A_MENU, A_MOVE, A_RESIZE, A_WORKSPACE, A_SENDTO, A_LOGOUT,
       A_ABOUT, A_ZOOM, A_LAUNCH, A_CALENDAR, A_LOOK, A_ICONIFY, A_DEPTH };    /* (A_LAUNCH, A_CALENDAR: Zenith's
                                         * launcher and the clock's calendar (D73); A_LOOK: zenith-look for the
                                         * focused window's program (D112); A_ICONIFY, A_DEPTH: the window's iconify
                                         * and depth (D122); zdesk has none of them) */
struct key { unsigned char code; unsigned short mask, qual; unsigned char action; short a, b; char *cmd; };
extern struct key keys[NKEY];
extern int nkeys;
int wmkeys_load(const char *path, const char *prog);   /* a keys file's lines into keys[] -> 0, -1 (not readable) */
int conf_words(char *l, char **w, int max);     /* a line's words (up to a # comment) -> how many */
