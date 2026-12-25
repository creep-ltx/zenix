/* SPDX-License-Identifier: GPL-2.0-only */
/* Markdown laid out for Zenith (mdr.c; DESIGN D71 4.5 and 5, docs/d71-zenith-tools.md): the file parsed once into
 * blocks (headings, paragraphs, list items and task boxes, quotes, code, tables, rules, pictures, and the manual
 * pages' definitions), laid out for a width in the theme's fonts into pieces of text and rectangles with their places;
 * drawn by walking only what is in view. zenith-mdview's and zenith-help's one renderer. */
#pragma once
#include "zx.h"
#include "../imgload.h"

#define MD_DEF '\x01'                   /* a line "\1TERM\2TEXT": a definition (the manual pages' option lists) */
#define MD_DEFSEP '\x02'

struct md_blk;
struct md_pc;
struct md_rc;
struct md_pic {
    char path[ZPATH_MAX];
    int w, h, state;                    /* its size as shown; 0 not started, 1 decoding, 2 done, 3 failed */
    int tiles[32], ntiles, th;          /* uploaded strips (ids), their height */
    unsigned *strip;
    int sy, sn;
    struct imgload L;
};
struct md_doc {
    char *pool;                         /* the blocks' text */
    u32 npool, cpool, parsed;           /* (parsed: the pool's end after parsing; a layout adds after it) */
    struct md_blk *b;
    int nb, cb;
    struct md_pc *p;                    /* laid out: pieces of text, rising y */
    int np, cp;
    struct md_rc *r;                    /* laid out: rectangles (backgrounds, rules, bullets, boxes, pictures) */
    int nr, cr;
    char **link;                        /* the links' targets */
    int nlink;
    struct md_pic pic[8];
    int npic, picnow;
    int width, height;                  /* laid out for; its height */
    char dir[ZPATH_MAX];                /* the file's folder (links and pictures are relative to it) */
    char find[64];                      /* marked in the text ("" none) */
    int fpc, foff;                      /* the current match: its piece, its byte in it (-1 none) */
    int failed;                         /* out of memory: what is there is cut short */
    int hl, hlpc;                       /* the link chosen by the keyboard (-1 none), its first piece */
};
/* the text (len bytes; copied) parsed -> the document (malloc'd), 0 out of memory */
struct md_doc *md_parse(const char *text, u32 len, const char *dir);
void md_free(struct md_doc *d);
int md_layout(struct md_doc *d, int width);     /* -> its height in pixels */
/* the part sy .. sy + h of the document drawn at x, y of window win on bg (the page's colour) */
void md_draw(struct md_doc *d, int win, int x, int y, int w, int h, int sy, unsigned bg);
int md_link_at(struct md_doc *d, int x, int y); /* a link at the document's x, y -> its index, -1 */
const char *md_link(struct md_doc *d, int i);
int md_anchor(struct md_doc *d, const char *name);   /* "#name": a heading -> its y, -1 */
/* the next (dir 1) or previous (-1) match of d->find after the current one -> its y, -1 none */
int md_find_next(struct md_doc *d, int dir);
int md_matches(struct md_doc *d);
/* the next (1) or previous (-1) link chosen (d->hl) -> its y, -1 none */
int md_link_next(struct md_doc *d, int dir);       /* how many pieces hold the text looked for */
/* the pictures: the next decoded a step at a time -> 1 something changed (laid out again when a size came) */
int md_pics_left(const struct md_doc *d);     /* pictures still to read (md_pics_step has work) */
int md_pics_step(struct md_doc *d);
int md_pics_fd(struct md_doc *d);       /* the decoder's pipe to wait on, -1 none */
void md_pics_stop(struct md_doc *d);
char *md_text_of(struct md_doc *d, int y, int lines);   /* (the tests) the text of the pieces from y on */
