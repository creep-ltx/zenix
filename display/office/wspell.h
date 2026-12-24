/* SPDX-License-Identifier: GPL-2.0-only */
/* The spelling checker of Zenith Office (DESIGN D127 4.5, docs/d127-office.md 18): a part (tools/mkpart.py's ZPT1,
 * /usr/lib/zenith-office/spell: wspell.c), loaded when spelling is turned on and given back when it is turned off; its
 * entry answers these functions. A dictionary is a Hunspell one packed by tools/mkspell.py, /usr/share/zenith-spell/
 * LANG.zsd, a package a language (zenith-spell-sv, zenith-spell-en). */
#pragma once
#include "libz.h"
typedef unsigned char u8;
typedef unsigned short u16;
#define SPELL_WORD 64                   /* a suggestion's most bytes, with its end */
struct spell;
struct spellapi {
    /* a dictionary file opened; userwords: the user's own list, a word a line (0: none) -> 0 and *why */
    struct spell *(*open)(const char *file, const char *userwords, const char **why);
    void (*close)(struct spell *s);
    int (*check)(struct spell *s, const char *w, int n);        /* 1 right, 0 not known */
    int (*suggest)(struct spell *s, const char *w, int n, char out[][SPELL_WORD], int max);     /* -> how many */
    int (*add)(struct spell *s, const char *w, int n);          /* into the user's list and its file -> 0, -errno */
    unsigned (*mem)(struct spell *s, unsigned *reads);          /* bytes it holds; blocks read from the disk so far */
};
typedef const struct spellapi *(*spell_fn)(void);
#define SPELL_PART "/usr/lib/zenith-office/spell"
#ifndef SPELL_DIR
#define SPELL_DIR "/usr/share/zenith-spell/"
#endif
