/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-edit's syntax rules (docs/d70-zenith.md 30.3): one small file a language, read only when a file of it is
 * opened; the index (`index`: a language a line, with what picks it) is read when a file is opened. A line is coloured
 * from the state at its start (0, or 1 + the region it is inside). No system calls but the files' reading (zslurp):
 * built on the PC for tools/edit-host-test.sh too. */
#ifdef HOST
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
char *zslurp(const char *path, unsigned max, unsigned *len);
#else
#include "libz.h"
#endif
#include "edit.h"

#ifndef SYN_DIR
#define SYN_DIR "/usr/share/zenith-edit/syntax"
#endif
#define NWORD 512                       /* the word table's room (a power of 2) */
#define NSPAN 8
#define NREG 4
#define NLS 8
struct tok { char s[8]; u8 n; };
struct syn {
    char name[16], title[24];
    char *pool;                         /* the words, 0-terminated */
    unsigned npool, cpool;
    unsigned short word[NWORD];         /* a hash of the words: their offset + 1 in pool, 0 none */
    u8 wstyle[NWORD];
    struct { struct tok o, c; char esc; u8 style; } span[NSPAN], reg[NREG];
    int nspan, nreg;
    struct { struct tok p; u8 style; } ls[NLS];
    int nls;
    struct tok lcom, pre;
    u8 numbers;                         /* 1 yes, 2 assembler's */
    u8 firstword, label, icase;         /* styles (0 none) */
    char wchars[12];
};

static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static unsigned hash(const char *s, int n, int ic)
{
    unsigned h = 5381;
    for (int i = 0; i < n; i++)
        h = h * 33 + (unsigned)(ic ? low((u8)s[i]) : (u8)s[i]);
    return h & (NWORD - 1);
}
static int wordeq(const char *w, const char *s, int n, int ic)
{
    for (int i = 0; i < n; i++)
        if (!w[i] || (ic ? low((u8)w[i]) != low((u8)s[i]) : w[i] != s[i]))
            return 0;
    return !w[n];
}
static void word_add(struct syn *y, const char *w, int n, int style)
{
    if (n <= 0 || n > 40)
        return;
    if (y->npool + (unsigned)n + 1 > y->cpool) {
        unsigned nc = y->cpool * 2 + 512;
        char *p = realloc(y->pool, nc);
        if (!p) return;
        y->pool = p;
        y->cpool = nc;
    }
    if (y->npool + (unsigned)n + 1 >= 65535)
        return;
    for (unsigned h = hash(w, n, y->icase), k = 0; k < NWORD; k++, h = (h + 1) & (NWORD - 1))
        if (!y->word[h]) {
            memcpy(y->pool + y->npool, w, (unsigned)n);
            y->pool[y->npool + (unsigned)n] = 0;
            y->word[h] = (unsigned short)(y->npool + 1);
            y->wstyle[h] = (u8)style;
            y->npool += (unsigned)n + 1;
            return;
        }
}
static int word_style(const struct syn *y, const char *s, int n)
{
    for (unsigned h = hash(s, n, y->icase), k = 0; k < NWORD && y->word[h]; k++, h = (h + 1) & (NWORD - 1))
        if (wordeq(y->pool + y->word[h] - 1, s, n, y->icase))
            return y->wstyle[h];
    return 0;
}
static int style_of(const char *w)
{
    static const char *const nm[SY_N] = { "text", "keyword", "type", "comment", "string", "number", "preproc",
                                          "special", "add", "delete" };
    for (int i = 0; i < SY_N; i++)
        if (!strcmp(w, nm[i]))
            return i;
    return -1;
}
static int tok(struct tok *t, const char *w)
{
    int n = (int)strlen(w);
    if (n < 1 || n >= (int)sizeof t->s)
        return -1;
    memcpy(t->s, w, (unsigned)n + 1);
    t->n = (u8)n;
    return 0;
}
/* the words of a line, at most 10 (the line changed in place) */
static int words(char *l, char **w)
{
    int n = 0;
    while (*l && n < 64) {
        while (*l == ' ' || *l == '\t') l++;
        if (!*l || (*l == '#' && n == 0)) break;
        w[n++] = l;
        while (*l && *l != ' ' && *l != '\t') l++;
        if (*l) *l++ = 0;
    }
    return n;
}
static struct syn *load(const char *dir, const char *name)
{
    char p[160];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    char *f = zslurp(p, 32768, 0);
    if (!f)
        return 0;
    struct syn *y = calloc(1, sizeof *y);
    if (!y) {
        free(f);
        return 0;
    }
    snprintf(y->name, sizeof y->name, "%s", name);
    for (char *l = f, *e; *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        char *w[64];
        int n = words(l, w), s;
        if (n < 2)
            continue;
        if (!strcmp(w[0], "title")) {   /* (the words as one: shown in the status line) */
            int k = 0;
            for (int i = 1; i < n && k < (int)sizeof y->title - 1; i++)     /* (k may pass the end: the sum of what
                                                                             * snprintf would have written) */
                k += snprintf(y->title + k, sizeof y->title - (unsigned)k, "%s%s", i > 1 ? " " : "", w[i]);
        } else if (!strcmp(w[0], "ignore-case")) y->icase = !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "keywords") || !strcmp(w[0], "types") || !strcmp(w[0], "specials")) {
            int st = w[0][0] == 'k' ? SY_KEYWORD : w[0][0] == 't' ? SY_TYPE : SY_SPECIAL;
            for (int i = 1; i < n; i++) word_add(y, w[i], (int)strlen(w[i]), st);
        } else if (!strcmp(w[0], "line-comment")) tok(&y->lcom, w[1]);
        else if (!strcmp(w[0], "preproc")) tok(&y->pre, w[1]);
        else if (!strcmp(w[0], "numbers")) y->numbers = !strcmp(w[1], "asm") ? 2 : !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "word-chars")) snprintf(y->wchars, sizeof y->wchars, "%s", w[1]);
        else if (!strcmp(w[0], "first-word") && (s = style_of(w[1])) > 0) y->firstword = (u8)s;
        else if (!strcmp(w[0], "label") && (s = style_of(w[1])) > 0) y->label = (u8)s;
        else if (!strcmp(w[0], "line-start") && n >= 3 && y->nls < NLS && (s = style_of(w[1])) > 0 &&
                 !tok(&y->ls[y->nls].p, w[2]))
            y->ls[y->nls++].style = (u8)s;
        else if ((!strcmp(w[0], "span") || !strcmp(w[0], "region")) && n >= 4 && (s = style_of(w[1])) > 0) {
            int r = w[0][0] == 'r';
            if (r ? y->nreg >= NREG : y->nspan >= NSPAN)
                continue;
            int k = r ? y->nreg : y->nspan;
            if (tok(r ? &y->reg[k].o : &y->span[k].o, w[2]) || tok(r ? &y->reg[k].c : &y->span[k].c, w[3]))
                continue;
            (r ? y->reg : y->span)[k].esc = n >= 5 ? w[4][0] : 0;
            (r ? y->reg : y->span)[k].style = (u8)s;
            if (r) y->nreg++; else y->nspan++;
        }
    }
    free(f);
    return y;
}
/* the index: a language a line, "NAME pattern..." (.EXT, a whole name, /PATH prefix, #!WORD the interpreter) */
static int matches(char *l, const char *path, const char *base, const char *first, int nfirst, char *lang)
{
    char *w[64];
    int n = words(l, w);
    if (n < 2 || strlen(w[0]) > 15)
        return 0;
    const char *ext = strrchr(base, '.');
    for (int i = 1; i < n; i++) {
        const char *p = w[i];
        int ok = 0;
        if (p[0] == '.')
            ok = ext && ext != base && !strcmp(ext, p);
        else if (p[0] == '/')
            ok = !strncmp(path, p, strlen(p));
        else if (p[0] == '~' && p[1] == '/')     /* (a part of a home's path: ~/.config/zenith/settings) */
            ok = strstr(path, p + 1) != 0;
        else if (p[0] == '#' && p[1] == '!') {
            int k = (int)strlen(p + 2);
            const char *s = first;
            if (nfirst > 2 && first[0] == '#' && first[1] == '!') /* the interpreter's last word: /bin/sh, env lua */
                for (int j = 2; j + k <= nfirst; j++)
                    if (!memcmp(first + j, p + 2, (unsigned)k) && (first[j - 1] == '/' || first[j - 1] == ' ') &&
                        (j + k == nfirst || first[j + k] == ' ' || first[j + k] == '\n' || first[j + k] == '\r' ||
                         (first[j + k] >= '0' && first[j + k] <= '9')))
                        ok = 1;
            (void)s;
        } else
            ok = !strcmp(base, p);
        if (ok) {
            strcpy(lang, w[0]);
            return 1;
        }
    }
    return 0;
}
static int pick(const char *dir, const char *path, const char *base, const char *first, int nfirst, char *lang)
{
    char p[160];
    snprintf(p, sizeof p, "%s/index", dir);
    char *f = zslurp(p, 16384, 0);
    int found = 0;
    for (char *l = f, *e; l && *l && !found; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        found = matches(l, path, base, first, nfirst, lang);
    }
    free(f);
    return found;
}
struct syn *syn_for(const char *path, const char *first, int nfirst)
{
    const char *base = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    char lang[16], ud[128];
    const char *h = getenv("HOME");
    snprintf(ud, sizeof ud, "%s/.config/zenith-edit/syntax", h ? h : "");
    if (h && pick(ud, path, base, first, nfirst, lang)) {
        struct syn *y = load(ud, lang);
        if (y) return y;
    }
#ifdef HOST
    const char *sd = getenv("SYN_DIR") ? getenv("SYN_DIR") : SYN_DIR;
#else
    const char *sd = SYN_DIR;
#endif
    return pick(sd, path, base, first, nfirst, lang) ? load(sd, lang) : 0;
}
const char *syn_name(const struct syn *s) { return s ? s->name : "text"; }
const char *syn_title(const struct syn *s) { return !s ? "Plain text" : s->title[0] ? s->title : s->name; }
void syn_free(struct syn *s)
{
    if (s) {
        free(s->pool);
        free(s);
    }
}
int syn_multi(const struct syn *s) { return s && s->nreg; }

static int isw(const struct syn *y, int c)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0x80 ||
           (c && strchr(y->wchars, c));
}
static int at(const char *t, int n, int i, const struct tok *k)
{
    return k->n && i + k->n <= n && !memcmp(t + i, k->s, k->n);
}
/* from i inside a span or region whose close is c (escape e): the end (after the close, or n) */
static int to_close(const char *t, int n, int i, const struct tok *c, char e, int *closed)
{
    *closed = 0;
    while (i < n) {
        if (e && t[i] == e && i + 1 < n) {
            i += 2;
            continue;
        }
        if (at(t, n, i, c)) {
            *closed = 1;
            return i + c->n;
        }
        i++;
    }
    return n;
}
int syn_line(const struct syn *y, const char *t, int n, int state, u8 *st)
{
    memset(st, SY_TEXT, (unsigned)n);
    if (!y || n <= 0)
        return state;
    int i = 0, cl;
    if (state > 0 && state <= y->nreg) {        /* inside a region from the lines before */
        int r = state - 1;
        i = to_close(t, n, 0, &y->reg[r].c, y->reg[r].esc, &cl);
        memset(st, y->reg[r].style, (unsigned)i);
        if (!cl)
            return state;
        state = 0;
    }
    if (i == 0) {
        for (int k = 0; k < y->nls; k++)
            if (at(t, n, 0, &y->ls[k].p)) {
                memset(st, y->ls[k].style, (unsigned)n);
                return 0;
            }
        int s = 0;
        while (s < n && (t[s] == ' ' || t[s] == '\t')) s++;
        if (y->pre.n && at(t, n, s, &y->pre)) {
            int e = n;                  /* (to a line comment, which keeps its colour) */
            for (int j = s; j < n; j++)
                if (at(t, n, j, &y->lcom)) { e = j; break; }
            memset(st + s, SY_PREPROC, (unsigned)(e - s));
            i = e;
        } else if (y->label && isw(y, (u8)t[0])) {
            int e = 0;
            while (e < n && isw(y, (u8)t[e])) e++;
            if ((e < n && t[e] == ':') || y->numbers == 2)
                memset(st, y->label, (unsigned)e);
            i = e;
        } else if (y->firstword && s < n && isw(y, (u8)t[s])) {
            int e = s;
            while (e < n && !(t[e] == ' ' || t[e] == '\t')) e++;
            memset(st + s, y->firstword, (unsigned)(e - s));
            i = e;
        }
    }
    while (i < n) {
        int c = (u8)t[i];
        int done = 0;
        for (int r = 0; r < y->nreg && !done; r++)
            if (at(t, n, i, &y->reg[r].o)) {
                int e = to_close(t, n, i + y->reg[r].o.n, &y->reg[r].c, y->reg[r].esc, &cl);
                memset(st + i, y->reg[r].style, (unsigned)(e - i));
                if (!cl)
                    return r + 1;
                i = e;
                done = 1;
            }
        if (!done && at(t, n, i, &y->lcom)) {  /* (after the regions: Lua's --[[ is a region, -- a line comment) */
            memset(st + i, SY_COMMENT, (unsigned)(n - i));
            return 0;
        }
        for (int k = 0; k < y->nspan && !done; k++)
            if (at(t, n, i, &y->span[k].o)) {
                int e = to_close(t, n, i + y->span[k].o.n, &y->span[k].c, y->span[k].esc, &cl);
                memset(st + i, y->span[k].style, (unsigned)(e - i));
                i = e;
                done = 1;
            }
        if (done)
            continue;
        if (y->numbers && ((c >= '0' && c <= '9') || (y->numbers == 2 && (c == '$' || c == '%') && i + 1 < n &&
                                                       isw(y, (u8)t[i + 1]))) && (i == 0 || !isw(y, (u8)t[i - 1]))) {
            int e = i + 1;
            while (e < n && (isw(y, (u8)t[e]) || (t[e] == '.' && e + 1 < n && t[e + 1] >= '0' && t[e + 1] <= '9')))
                e++;
            memset(st + i, SY_NUMBER, (unsigned)(e - i));
            i = e;
            continue;
        }
        if (isw(y, c) && !(c >= '0' && c <= '9')) {
            int e = i + 1;
            while (e < n && isw(y, (u8)t[e])) e++;
            int s = word_style(y, t + i, e - i);
            if (!s && strchr(y->wchars, '.')) {    /* (asm: move.l in move's colour) */
                const char *d = e_chr(t + i, '.', (unsigned)(e - i));
                if (d && d > t + i)
                    s = word_style(y, t + i, (int)(d - t - i));
            }
            if (s)
                memset(st + i, s, (unsigned)(e - i));
            i = e;
            continue;
        }
        i++;
    }
    return state;
}
