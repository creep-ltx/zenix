/* SPDX-License-Identifier: GPL-2.0-only */
/* What docx.c and odt.c share (wzip.c): a document built paragraph by paragraph, looks given as what a file sets,
 * members of the zip file read and written whole, what was left out. Everything read is untrusted. */
#pragma once
#include "wfile.h"
#include "zdocint.h"

/* what a file sets of a run's looks and of a paragraph's format (the rest comes from the style it is based on) */
struct rp { unsigned mask; struct wcs c; char font[32]; };     /* mask: WM_* */
struct pp { unsigned mask; struct wpf f; };                    /* mask: WF_* */
void rp_over(struct rp *to, const struct rp *from);     /* from's set fields laid over to's */
void pp_over(struct pp *to, const struct pp *from);

struct wbuild {
    struct wfilejob *j;
    struct filejob fj;                  /* zdoc.c's (the path, why, the steps) */
    struct wdoc *d;
    struct zin z;
    struct sb t;                        /* the paragraph's text so far */
    struct wrun *r; int nr, cr;         /* its runs */
    int tb, row, col;                   /* the table cell paragraphs go into (tb 0: none) */
};
int wb_open(struct wbuild *b, struct wfilejob *j);      /* the zip file, a new document -> 0, -errno */
void wb_close(struct wbuild *b, int keep);
int wb_cs(struct wbuild *b, const struct rp *r);        /* the character style for looks (all fields used) */
void wb_text(struct wbuild *b, const char *s, int n, int cs);
int wb_para(struct wbuild *b, int ps, const struct wpf *f);    /* the paragraph ends -> 0, -ENOMEM */
void wb_left(struct wbuild *b, int what);               /* WL_* */
unsigned wb_colour(const char *s);      /* "FF0000", "#ff0000" -> 0x01RRGGBB; auto: 0 */
/* a member whole (pictures; at most 8 MB) -> its bytes (malloc's), 0 */
u8 *wb_member(struct wbuild *b, const char *name, unsigned *len);
int wb_picture(struct wbuild *b, const char *member, int w, int h);     /* a picture member as an object -> the character style that shows it, -1 */
int wb_style(struct wbuild *b, const char *name, int kind);     /* a named style's number (made when new; WD_STYLES full: 0, said) */
void wb_hf_text(char *o, int cap, const char *s, int n);        /* a header's text put to its part */
/* writing */
void wf_words(struct wfilejob *j);      /* left's words */
const char *wf_face(const struct wdoc *d, int font);    /* a font's name for a file */
int wf_obj_kind(const struct wobj *o);  /* 1 PNG, 2 JPEG, 0 another */
int wf_esc(struct zout *o, const char *t, int n);       /* text as XML has it */

int docx_read(struct wbuild *b);
int docx_write(struct wfilejob *j, struct zout *o);
int odt_read(struct wbuild *b);
int odt_write(struct wfilejob *j, struct zout *o);
