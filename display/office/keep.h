/* SPDX-License-Identifier: GPL-2.0-only */
/* The office programs' unsaved work kept (DESIGN D127 22): a document with changes that are in no file is written now and
 * then to a file of the user's own beside its real one, never over it; a program that ended without saving (a crash, a
 * power cut, a reset) leaves that file, and the next start offers it. One set of words for Write, Sheet and Budget. */
#pragma once
#include "libz.h"
#include "zt.h"

struct kept {                           /* one left behind */
    char file[340];                     /* it */
    char path[256];                     /* the document's own file ("": it had none; or see same) */
    unsigned when;                      /* UTC, when it was kept */
    unsigned n;                         /* the document's bytes in it */
    int same;                           /* its own file is as it was then */
};
extern int keep_minutes;                /* the least time between two (the setting "autosave"; 0: never) */
int keep_setting(const char *k, const char *v);         /* the settings file's line, if it is this one's -> 1 */
void keep_start(const char *prog);
/* Every pass of the program's loop: edits is the document's state's number, changed that it is in no file. Written once the
 * hands rest -> 0, 1 written, -errno the first time it cannot be */
int keep_tick(int changed, unsigned edits, const char *path, int (*pack)(unsigned char **));
int keep_wait(void);                    /* the ticks until keep_tick has something to do, -1 nothing */
int keep_now(const char *path, int (*pack)(unsigned char **));  /* (the display is gone: the last chance) */
void keep_drop(void);                   /* saved, or let go on purpose: the file goes */
/* The ones left behind, asked about in the program's bar, the newest first: Get it back, Throw away, Later. take makes
 * the document of the n bytes d (its own format) the open one, path its file's name ("": Untitled) and it changed -> 0,
 * or says why not itself -> -1; unless asks first when the open document has changes (the program's own question) */
struct keep_ui {
    struct zt_w *bar;
    int (*take)(const char *path, unsigned char *d, unsigned n);
    void (*unless)(void (*f)(void));
    unsigned (*edits)(void);
    void (*done)(void);                 /* the bar is gone again: the keys to the document (0: nothing) */
};
void keep_ask(const struct keep_ui *u);
/* the parts of it (tools/keep-host-test.c) */
int keep_find(struct kept *k);          /* the newest one left behind and not asked about yet -> 1 */
unsigned char *keep_read(const struct kept *k);         /* its document (malloc's), 0: zerrno */
void keep_own(const struct kept *k);    /* taken over: this program's own from now on */
