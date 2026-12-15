/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-edit, Zenith's text editor (DESIGN D70 stage 13, docs/d70-zenith.md 30): the text (buf.c), the syntax rules
 * (syn.c) and the window (edit.c). */
#pragma once

typedef unsigned u32;
typedef unsigned char u8;
/* (libz has no memchr) */
static inline const char *e_chr(const char *p, int c, unsigned n)
{
    for (; n; n--, p++)
        if (*p == (char)c)
            return p;
    return 0;
}

/* ---- the text: a gap buffer with a line table that is a gap array too (30.1) ---- */
struct uop {                            /* one step of the undo log */
    u32 pos, n;                         /* where, how many bytes */
    u32 off;                            /* the bytes' place in the log's store */
    u32 cur;                            /* the cursor before it */
    u8 ins, join;                       /* 1 an insert, 0 a delete; join: undone with the step before it */
};
struct ebuf {
    char *t;                            /* the text, the gap at [gs, ge) */
    u32 cap, gs, ge;
    u32 *ls;                            /* the line starts: [0, lgs) absolute, [lge, lcap) counted from the end */
    u32 lcap, lgs, lge;
    struct uop *u;                      /* the undo log: [0, nu) done, [nu, nall) undone (redo) */
    u32 nu, nall, ucap;
    char *us;                           /* the log's bytes */
    u32 nus, uscap;
    u32 saved;                          /* nu when last saved (~0: never the same) */
    int typing;                         /* the last step may take the next typed letter */
};
u32 eb_len(const struct ebuf *b);
u32 eb_lines(const struct ebuf *b);
static inline char eb_at(const struct ebuf *b, u32 p) { return b->t[p < b->gs ? p : p + (b->ge - b->gs)]; }
u32 eb_start(const struct ebuf *b, u32 line);       /* a line's first byte */
u32 eb_end(const struct ebuf *b, u32 line);         /* its end (before its newline) */
u32 eb_line(const struct ebuf *b, u32 pos);         /* the line of pos */
int eb_init(struct ebuf *b, u32 room);              /* empty -> 0, -ENOMEM */
#define EB_HIGH 1
#define EB_NUL 2
#define EB_CR 4
/* the text t (n bytes, a block of cap from malloc, kept) -> 0; flags: EB_* of what it holds */
int eb_take(struct ebuf *b, char *t, u32 n, u32 cap, int *flags);
void eb_free(struct ebuf *b);
/* the edits (the log written unless nolog); -> 0, -ENOMEM */
int eb_insert(struct ebuf *b, u32 pos, const char *s, u32 n, u32 cur, int typed);
int eb_delete(struct ebuf *b, u32 pos, u32 n, u32 cur);
void eb_copy(const struct ebuf *b, u32 pos, u32 n, char *out);
char *eb_flat(struct ebuf *b);                      /* the text in one piece (the gap moved to the end) */
void eb_join(struct ebuf *b);                       /* the next step undone with the last (a replace's two halves) */
int eb_undo(struct ebuf *b, u32 *cur);              /* -> 1 done (the cursor in *cur), 0 nothing to undo */
int eb_redo(struct ebuf *b, u32 *cur);
static inline int eb_dirty(const struct ebuf *b) { return b->nu != b->saved; }

/* ---- syntax (syn.c, 30.3) ---- */
enum { SY_TEXT, SY_KEYWORD, SY_TYPE, SY_COMMENT, SY_STRING, SY_NUMBER, SY_PREPROC, SY_SPECIAL, SY_ADD, SY_DELETE, SY_N };
struct syn;
/* the language for a file (its path, its first line): from the index -> loaded rules, 0 none (plain text) */
struct syn *syn_for(const char *path, const char *first, int nfirst);
const char *syn_name(const struct syn *s);
const char *syn_title(const struct syn *s);     /* its name to show ("title" in its file) */
void syn_free(struct syn *s);
int syn_multi(const struct syn *s);                 /* it has regions over lines (states matter) */
/* a line's colours: style per byte into st (n bytes of text t), from the state at its start -> the state at its end */
int syn_line(const struct syn *s, const char *t, int n, int state, u8 *st);
