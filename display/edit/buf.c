/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-edit's text (docs/d70-zenith.md 30.1): a gap buffer, a line table that is a gap array (the starts before its
 * gap absolute, after it counted from the text's end, so an edit at the cursor's line moves no entry), and the undo
 * log. No system calls: built on the PC for tools/edit-host-test.sh too. */
#ifdef HOST
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#else
#include "libz.h"
#endif
#include "edit.h"

u32 eb_len(const struct ebuf *b) { return b->cap - (b->ge - b->gs); }
u32 eb_lines(const struct ebuf *b) { return b->lgs + (b->lcap - b->lge); }
static u32 ls_get(const struct ebuf *b, u32 i)
{
    return i < b->lgs ? b->ls[i] : eb_len(b) - b->ls[i + (b->lge - b->lgs)];
}
u32 eb_start(const struct ebuf *b, u32 line) { return line < eb_lines(b) ? ls_get(b, line) : eb_len(b); }
u32 eb_end(const struct ebuf *b, u32 line)
{
    return line + 1 < eb_lines(b) ? ls_get(b, line + 1) - 1 : eb_len(b);
}
u32 eb_line(const struct ebuf *b, u32 pos)
{
    u32 lo = 0, hi = eb_lines(b);       /* the last line whose start <= pos */
    while (hi - lo > 1) {
        u32 m = (lo + hi) / 2;
        if (ls_get(b, m) <= pos) lo = m; else hi = m;
    }
    return lo;
}
/* the line table's gap at index i (entries [0, i) absolute) */
static void lgap(struct ebuf *b, u32 i)
{
    u32 len = eb_len(b);
    while (b->lgs > i) {                /* entries move behind the gap: counted from the end */
        b->lgs--;
        b->lge--;
        b->ls[b->lge] = len - b->ls[b->lgs];
    }
    while (b->lgs < i && b->lge < b->lcap) {
        b->ls[b->lgs] = len - b->ls[b->lge];
        b->lgs++;
        b->lge++;
    }
}
static int lroom(struct ebuf *b, u32 more)
{
    if (b->lge - b->lgs >= more)
        return 0;
    u32 nc = b->lcap + more + b->lcap / 2 + 256, tail = b->lcap - b->lge;
    u32 *n = malloc(nc * 4);
    if (!n)
        return -ENOMEM;
    memcpy(n, b->ls, b->lgs * 4);
    memcpy(n + nc - tail, b->ls + b->lge, tail * 4);
    free(b->ls);
    b->ls = n;
    b->lge = nc - tail;
    b->lcap = nc;
    return 0;
}
static void gap_to(struct ebuf *b, u32 p)
{
    if (p < b->gs) {
        u32 k = b->gs - p;
        memmove(b->t + b->ge - k, b->t + p, k);
        b->gs -= k;
        b->ge -= k;
    } else if (p > b->gs) {
        u32 k = p - b->gs;
        memmove(b->t + b->gs, b->t + b->ge, k);
        b->gs += k;
        b->ge += k;
    }
}
static int troom(struct ebuf *b, u32 more)
{
    if (b->ge - b->gs >= more)
        return 0;
    u32 nc = b->cap + more + b->cap / 4 + 4096, tail = b->cap - b->ge;
    char *n = malloc(nc);
    if (!n)
        return -ENOMEM;
    memcpy(n, b->t, b->gs);
    memcpy(n + nc - tail, b->t + b->ge, tail);
    free(b->t);
    b->t = n;
    b->ge = nc - tail;
    b->cap = nc;
    return 0;
}
int eb_init(struct ebuf *b, u32 room)
{
    char *t = malloc(room ? room : 4096);
    return t ? eb_take(b, t, 0, room ? room : 4096, 0) : -ENOMEM;
}
/* the text t (n bytes in a block of cap): its lines found in one pass, which also says (flags) what decoding it needs:
 * EB_HIGH a byte past 127, EB_NUL a NUL, EB_CR a CR (the loop is the load's cost: 2 MB on a 14 MHz 68020) */
int eb_take(struct ebuf *b, char *t, u32 n, u32 cap, int *flags)
{
    memset(b, 0, sizeof *b);
    u32 lc = n / 24 + 256, k = 0;
    u32 *ls = malloc(lc * 4);
    if (!ls)
        return -ENOMEM;
    int fl = 0;
    ls[k++] = 0;
    const u8 *p = (const u8 *)t, *e = p + n;
    while (p < e) {
        if (!((unsigned long)p & 3) && p + 4 <= e) {    /* (aligned: four bytes at a time while none is a control
                                         * byte or past 127; docs/d70-zenith.md 30.7 has the times) */
#if defined(__mc68000__) && !defined(HOST)
            const u8 *last = e - 4;     /* (68k: 8 instructions for 4 bytes, the load's hot loop, measured) */
            __asm__ volatile("1: move.l (%0),%%d0\n\t"
                             "move.l %%d0,%%d1\n\t"
                             "sub.l %2,%%d1\n\t"
                             "or.l %%d0,%%d1\n\t"
                             "and.l %3,%%d1\n\t"
                             "jne 2f\n\t"
                             "addq.l #4,%0\n\t"
                             "cmp.l %1,%0\n\t"
                             "jls 1b\n"
                             "2:"
                             : "+a"(p) : "a"(last), "d"(0x0E0E0E0Eu), "d"(0x80808080u) : "d0", "d1", "cc");
#else
            typedef u32 __attribute__((may_alias)) ul;
            while (p + 4 <= e) {
                u32 x = *(const ul *)p;
                if (((x - 0x0E0E0E0Eu) | x) & 0x80808080u)
                    break;
                p += 4;
            }
#endif
        }
        if (p >= e)
            break;
        u8 c = *p++;
        if (c > '\r' && c < 0x80)
            continue;
        if (c == '\n') {
            if (k == lc) {
                u32 nc = lc * 2;
                u32 *q = realloc(ls, nc * 4);
                if (!q) { free(ls); return -ENOMEM; }
                ls = q;
                lc = nc;
            }
            ls[k++] = (u32)(p - (const u8 *)t);
        } else if (c >= 0x80) fl |= EB_HIGH;
        else if (!c) fl |= EB_NUL;
        else if (c == '\r') fl |= EB_CR;
    }
    if (lc - k < 256) {                 /* (room for new lines at the table's gap) */
        u32 *q = realloc(ls, (k + 256) * 4);
        if (!q) { free(ls); return -ENOMEM; }
        ls = q;
        lc = k + 256;
    }
    b->ls = ls;
    b->lcap = lc;
    b->t = t;
    b->cap = cap;
    b->gs = n;
    b->ge = cap;
    b->lgs = k;
    b->lge = lc;
    if (flags) *flags = fl;
    return 0;
}
void eb_free(struct ebuf *b)
{
    free(b->t);
    free(b->ls);
    free(b->u);
    free(b->us);
    memset(b, 0, sizeof *b);
}
void eb_copy(const struct ebuf *b, u32 pos, u32 n, char *out)
{
    if (pos < b->gs) {
        u32 k = b->gs - pos < n ? b->gs - pos : n;
        memcpy(out, b->t + pos, k);
        out += k, pos += k, n -= k;
    }
    if (n)
        memcpy(out, b->t + pos + (b->ge - b->gs), n);
}
char *eb_flat(struct ebuf *b)
{
    gap_to(b, eb_len(b));
    return b->t;
}
/* ---- the log ---- */
static int log_add(struct ebuf *b, int ins, u32 pos, const char *s, u32 n, u32 cur, int typed)
{
    b->nall = b->nu;                    /* (a new step: what was undone cannot come back) */
    if (b->saved > b->nu && b->saved != ~0u)
        b->saved = ~0u;
    struct uop *l = b->nu ? &b->u[b->nu - 1] : 0;
    if (typed && b->typing && l && l->ins && l->pos + l->n == pos && l->off + l->n == b->nus && n < 8) {
        if (b->nus + n > b->uscap) goto grow;
        memcpy(b->us + b->nus, s, n);
        b->nus += n;
        l->n += n;
        return 0;
    }
grow:
    if (b->nus + n > b->uscap) {
        u32 nc = b->uscap + n + b->uscap / 2 + 1024;
        char *q = realloc(b->us, nc);
        if (!q) return -ENOMEM;
        b->us = q;
        b->uscap = nc;
    }
    if (b->nu >= b->ucap) {
        u32 nc = b->ucap * 2 + 64;
        struct uop *q = realloc(b->u, nc * sizeof *q);
        if (!q) return -ENOMEM;
        b->u = q;
        b->ucap = nc;
    }
    struct uop *o = &b->u[b->nu++];
    o->pos = pos, o->n = n, o->off = b->nus, o->cur = cur, o->ins = (u8)ins, o->join = 0;
    memcpy(b->us + b->nus, s, n);
    b->nus += n;
    b->nall = b->nu;
    b->typing = typed;
    return 0;
}
void eb_join(struct ebuf *b) { b->typing = -1; }
/* ---- the edits themselves ---- */
static int ins(struct ebuf *b, u32 pos, const char *s, u32 n)
{
    u32 nl = 0;
    for (u32 i = 0; i < n; i++)
        nl += s[i] == '\n';
    if (troom(b, n) || lroom(b, nl))
        return -ENOMEM;
    u32 line = eb_line(b, pos);
    lgap(b, line + 1);
    gap_to(b, pos);
    memcpy(b->t + b->gs, s, n);
    b->gs += n;
    for (u32 i = 0; i < n; i++)         /* (the new lines' starts: absolute, before the table's gap) */
        if (s[i] == '\n')
            b->ls[b->lgs++] = pos + i + 1;
    return 0;
}
static void del(struct ebuf *b, u32 pos, u32 n)
{
    u32 line = eb_line(b, pos), len = eb_len(b);
    lgap(b, line + 1);
    while (b->lge < b->lcap && len - b->ls[b->lge] <= pos + n)
        b->lge++;                       /* (lines that began inside the cut) */
    gap_to(b, pos);
    b->ge += n;
}
int eb_insert(struct ebuf *b, u32 pos, const char *s, u32 n, u32 cur, int typed)
{
    if (!n)
        return 0;
    if (pos > eb_len(b))
        pos = eb_len(b);
    int join = b->typing == -1;
    if (log_add(b, 1, pos, s, n, cur, typed) < 0)
        return -ENOMEM;
    if (join && b->nu > 1) b->u[b->nu - 1].join = 1;
    return ins(b, pos, s, n);
}
int eb_delete(struct ebuf *b, u32 pos, u32 n, u32 cur)
{
    u32 len = eb_len(b);
    if (pos >= len || !n)
        return 0;
    if (n > len - pos)
        n = len - pos;
    char *t = malloc(n);
    if (!t)
        return -ENOMEM;
    eb_copy(b, pos, n, t);
    int join = b->typing == -1;
    int r = log_add(b, 0, pos, t, n, cur, 0);
    free(t);
    if (r < 0)
        return r;
    if (join && b->nu > 1) b->u[b->nu - 1].join = 1;
    b->typing = 0;
    del(b, pos, n);
    return 0;
}
int eb_undo(struct ebuf *b, u32 *cur)
{
    if (!b->nu)
        return 0;
    b->typing = 0;
    for (;;) {
        struct uop *o = &b->u[--b->nu];
        if (o->ins)
            del(b, o->pos, o->n);
        else if (ins(b, o->pos, b->us + o->off, o->n) < 0) {
            b->nu++;                    /* (no memory to put it back: stays done) */
            return 0;
        }
        *cur = o->cur;
        if (!o->join || !b->nu)
            return 1;
    }
}
int eb_redo(struct ebuf *b, u32 *cur)
{
    if (b->nu >= b->nall)
        return 0;
    b->typing = 0;
    do {
        struct uop *o = &b->u[b->nu];
        if (o->ins) {
            if (ins(b, o->pos, b->us + o->off, o->n) < 0)
                return 0;
            *cur = o->pos + o->n;
        } else {
            del(b, o->pos, o->n);
            *cur = o->pos;
        }
        b->nu++;
    } while (b->nu < b->nall && b->u[b->nu].join);
    return 1;
}
