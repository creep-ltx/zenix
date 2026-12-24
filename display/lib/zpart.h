/* SPDX-License-Identifier: GPL-2.0-only */
/* A part of a program loaded on demand (tools/mkpart.py's ZPT1; docs/d94-render.md sections 21 and 23, docs/
 * d127-office.md 5.1): zenith-web's SVG handler, its rasteriser and its JavaScript, Zenith Office's PDF writer.
 * zpart.c reads one, checks it against the program's import table (made by mkpart.py --table from the part's list of names), relocates it and gives its
 * entry. The file is read as it is placed (D120): the image straight into the part's memory, the relocations a
 * piece at a time, so a load holds the part's memory and 4 KB more, never the file twice. */
#ifndef ZPART_H
#define ZPART_H

struct zpart_imports {
    const unsigned long *n, *hash;      /* the table's length and its list's hash */
    char *const *tab;                   /* the addresses of the program's names the part uses */
    unsigned long max;                  /* (D120) the largest file taken, 0: 512 KB (the JS part: 3 MB) */
};
/* path read, checked and relocated -> its entry (the part's memory stays: code that ran may keep pointers into it),
 * or 0 and *why ("cannot be read", "was made for another build of this program", ...); zpart_log, when set, is told
 * the place it was loaded at */
void *zpart_load(const char *path, const struct zpart_imports *imp, const char **why);
/* (D120) the memory path's part would take (its header's image and BSS), 0 when it is not a part that fits imp, with
 * *why as zpart_load says it: read before a big part's load, for the memory check */
unsigned long zpart_mem(const char *path, const struct zpart_imports *imp, const char **why);

/* (D127) a "leaf" part's memory given back: one that has run and left nothing behind, no pointer into it kept by
 * anyone (an exporter: called, done). entry: what zpart_load gave; anything else is left alone */
void zpart_unload(void *entry);
extern void (*zpart_log)(const char *path, void *at, unsigned long mem, unsigned long entry);

#endif
