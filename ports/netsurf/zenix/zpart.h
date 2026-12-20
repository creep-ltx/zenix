/* SPDX-License-Identifier: GPL-2.0-only */
/* A part of zenith-web loaded on demand (tools/mkpart.py's ZPT1; docs/d94-render.md sections 21 and 23): the SVG
 * handler (zsvg.c) and the TrueType rasteriser of the symbols font (zplot.c). zpart.c reads one, checks it against
 * the program's import table (made by mkpart.py --table from the part's list of names), relocates it and gives its
 * entry. */
#ifndef ZPART_H
#define ZPART_H

struct zpart_imports {
    const unsigned long *n, *hash;      /* the table's length and its list's hash */
    char *const *tab;                   /* the addresses of the program's names the part uses */
};
/* path read, checked and relocated -> its entry (the part's memory is never given back: code that ran may keep
 * pointers into it), or 0 and *why ("cannot be read", "was made for another build of zenith-web", ...); with -v the
 * place it was loaded at */
void *zpart_load(const char *path, const struct zpart_imports *imp, const char **why);

#endif
