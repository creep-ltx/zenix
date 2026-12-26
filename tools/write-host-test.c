/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write's core on the PC (DESIGN D127, docs/d127-office.md 20; tools/write-host-test.sh): commands on stdin,
 * answers on stdout. `fuzz SEED N` changes a document at random beside a simple model of it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wdoc.h"
#include "wfont.h"
#include "iff.h"
#ifdef WITH_FILES
#include "wfint.h"
#endif
#ifdef WITH_PDF
#include "wprint.h"
wpdf_fn office_wpdf_start(void);
#endif
#ifdef WITH_SPELL
#include "wspell.h"
const struct spellapi *office_spell_start(void);
static struct spell *SP;
#endif

#ifdef WITH_FILES
wfile_fn office_wfiles_start(void);
static int pic_size(const unsigned char *d, unsigned n, int *w, int *h)        /* (write.c's wv_pic_size: a PNG's, a JPEG's pixels) */
{
    if (n > 24 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) { *w = d[18] << 8 | d[19]; *h = d[22] << 8 | d[23]; return *w && *h ? 0 : -1; }
    if (n > 4 && d[0] == 0xFF && d[1] == 0xD8)
        for (unsigned i = 2; i + 9 < n; ) {
            unsigned m = d[i + 1], len = (unsigned)d[i + 2] << 8 | d[i + 3];
            if (d[i] != 0xFF) return -1;
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) { *h = d[i + 5] << 8 | d[i + 6]; *w = d[i + 7] << 8 | d[i + 8]; return 0; }
            if (len < 2) break;
            i += 2 + len;
        }
    return -1;
}
#endif
/* the allocations of everything built here (tools/write-host-build.sh): the Nth from now fails when fail_in is N */
#undef malloc
#undef calloc
#undef realloc
static int fail_in, failed;
extern void *malloc(size_t n);          /* (the C library's own, which the build's -Dmalloc= took the names of) */
extern void *calloc(size_t a, size_t b);
extern void *realloc(void *p, size_t n);
void *t_malloc(size_t n);
void *t_calloc(size_t a, size_t b);
void *t_realloc(void *p, size_t n);
void *t_malloc(size_t n) { if (fail_in && !--fail_in) { failed++; return 0; } return malloc(n); }
void *t_calloc(size_t a, size_t b) { if (fail_in && !--fail_in) { failed++; return 0; } return calloc(a, b); }
void *t_realloc(void *p, size_t n) { if (fail_in && !--fail_in) { failed++; return 0; } return realloc(p, n); }
#define malloc t_malloc
#define calloc t_calloc
#define realloc t_realloc
static struct wdoc *D;
static struct wlay L;
static struct wface face[WFA_N];
static struct wpos cur, anchor;
static unsigned char *slurp(const char *p, unsigned *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *d = malloc((size_t)l + 1);
    *n = (unsigned)fread(d, 1, (size_t)l, f);
    d[*n] = 0;
    fclose(f);
    return d;
}
static int family(const char *n)
{
    return strstr(n, "Mono") || strstr(n, "Courier") ? 1 : strstr(n, "Serif") || strstr(n, "Times") ? 2 : 0;
}
static void fonts(void)
{
    static const char *const file[WFA_N] = { "go.ttf", "go-medium.ttf", "go-mono.ttf", 0, 0, 0 };
    for (int i = 0; i < WFA_N; i++) {
        char p[300];
        unsigned n;
        if (!file[i]) continue;
        snprintf(p, sizeof p, FONTS "%s", file[i]);
        unsigned char *d = slurp(p, &n);
        if (!d || wf_load(d, n, &face[i])) { fprintf(stderr, "font %s\n", p); exit(1); }
        free(d);
    }
}
static void attach(struct wdoc *d)
{
    if (D) { wl_free(&L); wd_free(D); }
    D = d;
    wl_init(&L, D);
    for (int i = 0; i < WFA_N; i++) L.face[i] = face[i].upem ? &face[i] : 0;
    L.family = family;
    cur.p = cur.o = 0;
    anchor = cur;
}

static void dump_doc(FILE *o);
/* ================================================================ the model: a byte and its style, one by one */
struct mp { unsigned char *t; unsigned short *cs; int n; unsigned short ps, pf; };
static struct mp *M;
static int MN;
static unsigned rnd_s;
static unsigned rnd(unsigned n) { rnd_s = rnd_s * 1103515245u + 12345u; return (rnd_s >> 8) % (n ? n : 1); }
static void m_from_doc(void)
{
    for (int i = 0; i < MN; i++) { free(M[i].t); free(M[i].cs); }
    free(M);
    MN = D->np;
    M = calloc((size_t)MN, sizeof *M);
    for (int i = 0; i < MN; i++) {
        const struct wpara *p = D->p[i];
        M[i].t = malloc(p->n + 1u); M[i].cs = malloc((p->n + 1u) * 2);
        memcpy(M[i].t, p->t, p->n);
        for (int o = 0; o < p->n; o++) M[i].cs[o] = p->r[wd_run(p, o)].cs;
        M[i].n = p->n; M[i].ps = p->ps; M[i].pf = p->pf;
    }
}
static int m_same(void)
{
    if (MN != D->np) return 0;
    for (int i = 0; i < MN; i++) {
        const struct wpara *p = D->p[i];
        if (M[i].n != p->n || memcmp(M[i].t, p->t, p->n) || M[i].ps != p->ps || M[i].pf != p->pf) return 0;
        for (int o = 0; o < p->n; o++) if (M[i].cs[o] != p->r[wd_run(p, o)].cs) return 0;
    }
    return 1;
}
static void m_replace(struct wpos a, struct wpos b, const struct wfrag *in)
{
    int n = in->n, k = 0;
    struct mp *N = calloc((size_t)(MN + n + 1), sizeof *N);
    for (int i = 0; i < a.p; i++) N[k++] = M[i];
    for (int i = 0; i < n; i++) {
        const struct wfpara *f = &in->p[i];
        int head = i == 0 ? a.o : 0, tail = i == n - 1 ? M[b.p].n - b.o : 0, len = head + f->n + tail;
        struct mp q = { malloc((size_t)len + 1), malloc(((size_t)len + 1) * 2), len, i ? f->ps : M[a.p].ps, i ? f->pf : M[a.p].pf };
        if (head) { memcpy(q.t, M[a.p].t, (size_t)head); memcpy(q.cs, M[a.p].cs, (size_t)head * 2); }
        memcpy(q.t + head, f->t, f->n);
        for (int o = 0; o < f->n; o++) { int r = 0; while (r + 1 < f->nr && f->r[r + 1].at <= o) r++; q.cs[head + o] = f->r[r].cs; }
        if (tail) { memcpy(q.t + head + f->n, M[b.p].t + b.o, (size_t)tail); memcpy(q.cs + head + f->n, M[b.p].cs + b.o, (size_t)tail * 2); }
        N[k++] = q;
    }
    for (int i = a.p; i <= b.p; i++) { free(M[i].t); free(M[i].cs); }
    for (int i = b.p + 1; i < MN; i++) N[k++] = M[i];
    free(M);
    M = N;
    MN = k;
}
static char *snap(void)                 /* the whole document as bytes: what undo must bring back exactly */
{
    u8 *p;
    struct wpos z = { 0, 0 };
    int n = wd_pack(D, z, 0, &p);
    if (n < 0) { puts("FAIL pack"); exit(1); }
    char *s = malloc((size_t)n * 2 + 1);
    for (int i = 0; i < n; i++) sprintf(s + 2 * i, "%02x", p[i]);
    free(p);
    return s;
}
static struct wpos rpos(void)
{
    struct wpos a = { (int)rnd((unsigned)D->np), 0 };
    a.o = (int)rnd(D->p[a.p]->n + 1u);
    return a;
}
static int fuzz(unsigned seed, int steps)
{
    static const char *const bits[] = { "a", "b", " ", "lorem", "\xC3\xA5", "-", "\t", "xyz ", "W" };
    int pool[6];
    rnd_s = seed;
    attach(wd_new());
    for (int i = 0; i < 6; i++) { struct wcs c = { 0, (u8)(i & 3), (u16)(20 + 2 * i), i == 5 ? 0x01FF0000u : 0, 0 }; pool[i] = wd_cs(D, &c); }
    m_from_doc();
    char *first = snap();
    for (int s = 0; s < steps; s++) {
        unsigned op = rnd(100);
        if (getenv("WDBG")) { printf("-- step %d op %u\n", s, op); dump_doc(stdout); }
        if (rnd(3)) wd_begin(D);
        if (op < 45) {                  /* a stretch replaced by a piece */
            struct wpos a = rpos(), b = rnd(4) ? a : rpos(), e;
            if (wd_cmp(a, b) > 0) { struct wpos t = a; a = b; b = t; }
            if (b.p - a.p > 3) { b.p = a.p; b.o = D->p[a.p]->n; if (a.o > b.o) a.o = b.o; }
            struct wfrag f;
            f.n = (int)(1 + (rnd(5) == 0) + (rnd(9) == 0));
            f.p = calloc((size_t)f.n, sizeof *f.p);
            for (int i = 0; i < f.n; i++) {
                char t[80];
                struct wrun r[12];
                int n = 0, nr = 0, pieces = (int)rnd(5);
                r[0].at = 0; r[0].cs = (u16)pool[rnd(6)]; nr = 1;
                for (int k = 0; k < pieces; k++) {
                    const char *w = bits[rnd(9)];
                    if (k && rnd(3) == 0 && n) { r[nr].at = (u16)n; r[nr].cs = (u16)pool[rnd(6)]; if (r[nr].cs != r[nr - 1].cs) nr++; }
                    strcpy(t + n, w);
                    n += (int)strlen(w);
                }
                if (nr > 1 && r[nr - 1].at >= n) nr--;
                f.p[i].t = malloc((size_t)n + 1); memcpy(f.p[i].t, t, (size_t)n);
                f.p[i].r = malloc(sizeof r); memcpy(f.p[i].r, r, sizeof r);
                f.p[i].n = (u16)n; f.p[i].nr = (u16)nr;
                f.p[i].ps = (u16)rnd((unsigned)D->nst); f.p[i].pf = (u16)rnd((unsigned)D->npf);
            }
            if (wd_edit(D, a, b, &f, &e) == 0) m_replace(a, b, &f);
            wd_frag_free(&f);
        } else if (op < 65) {           /* typed */
            struct wpos a = rpos(), e;
            for (int k = (int)rnd(6) + 1; k > 0; k--) {
                const char *w = bits[rnd(9)];
                int cs = pool[rnd(2)];
                struct wrun r = { 0, (u16)cs };
                struct wfpara fp = { (char *)w, &r, (u16)strlen(w), 1, 0, 0, 0, 0, 0 };
                struct wfrag f = { 1, &fp };
                if (wd_type(D, a, w, (int)strlen(w), cs, &e)) break;
                m_replace(a, a, &f);
                a = e;
            }
        } else if (op < 78) {           /* looks */
            struct wpos a = rpos(), b = rpos();
            if (wd_cmp(a, b) > 0) { struct wpos t = a; a = b; b = t; }
            struct wcs set = { 0, (u8)rnd(64), (u16)(16 + rnd(20)), rnd(2) ? 0x0100FF00u : 0, 0 };
            unsigned mask = rnd(1024);
            if (wd_looks(D, a, b, &set, mask) == 0)
                for (int i = a.p; i <= b.p; i++)
                    for (int o = i == a.p ? a.o : 0; o < (i == b.p ? b.o : M[i].n); o++) {
                        struct wcs c = D->cs[M[i].cs[o]];
                        if (mask & WM_FONT) c.font = set.font;
                        if (mask & WM_SIZE) c.size = set.size;
                        if (mask & WM_COL) c.col = set.col;
                        if (mask & WM_HI) c.hi = set.hi;
                        static const unsigned short bm[6][2] = { { WM_BOLD, WC_BOLD }, { WM_ITALIC, WC_ITALIC }, { WM_UNDER, WC_UNDER }, { WM_STRIKE, WC_STRIKE }, { WM_SUPER, WC_SUPER }, { WM_SUB, WC_SUB } };
                        for (int j = 0; j < 6; j++) if (mask & bm[j][0]) c.flags = (u8)((c.flags & ~bm[j][1]) | (set.flags & bm[j][1]));
                        M[i].cs[o] = (unsigned short)wd_cs(D, &c);
                    }
        } else if (op < 88) {           /* a paragraph's format */
            int a = (int)rnd((unsigned)D->np), b = a + (int)rnd(3), ps = rnd(2) ? (int)rnd((unsigned)D->nst) : -1;
            struct wpf f;
            memset(&f, 0, sizeof f);
            f.align = (u8)rnd(4); f.left = (short)(rnd(4) * 360); f.line = (u16)(100 + rnd(3) * 50); f.list = (u8)rnd(3);
            unsigned mask = (unsigned[]){ WF_ALIGN, WF_LEFT | WF_LINE, WF_LIST, WF_ALL }[rnd(4)];
            if (b >= D->np) b = D->np - 1;
            if (wd_para_set(D, a, b, ps, &f, mask) == 0)
                for (int i = a; i <= b; i++) { M[i].ps = D->p[i]->ps; M[i].pf = D->p[i]->pf; }      /* (the format's number is the store's; its fields are checked below) */
            for (int i = a; i <= b; i++) {
                const struct wpf *g = &D->pf[D->p[i]->pf];
                if (((mask & WF_ALIGN) && g->align != f.align) || ((mask & WF_LEFT) && g->left != f.left) || ((mask & WF_LIST) && g->list != f.list) || (ps >= 0 && D->p[i]->ps != ps)) { printf("FAIL format seed %u step %d\n", seed, s); return 1; }
            }
        } else if (op < 94) {           /* some steps back, and some forward again */
            struct wpos at;
            int n = (int)rnd(4) + 1, did = 0;
            for (int k = 0; k < n; k++) did += wd_undo(D, &at);
            if (rnd(2)) for (int k = 0; k < did; k++) wd_redo(D, &at);
            m_from_doc();               /* (what it should be is checked whole, below) */
        } else {                        /* everything undone is the first document; everything redone the last */
            char *now = snap(), *x;
            int n = 0, m = 0;
            while (wd_undo(D, 0)) n++;
            x = snap();
            if (strcmp(x, first)) { if (getenv("WDBG")) dump_doc(stdout); printf("FAIL undo seed %u step %d: all undone is not the beginning\n", seed, s); return 1; }
            free(x);
            while (m < n && wd_redo(D, 0)) m++;        /* (as many as were undone: more may wait from before) */
            x = snap();
            if (strcmp(x, now) || n != m) { if (getenv("WDBG")) { dump_doc(stdout); printf("n %d m %d\n", n, m); } printf("FAIL redo seed %u step %d\n", seed, s); return 1; }
            free(x); free(now);
        }
        int bad = wd_check(D);
        if (bad) { printf("FAIL check seed %u step %d: wdoc.c line %d\n", seed, s, bad); return 1; }
        if (!m_same()) { printf("FAIL model seed %u step %d (op %u)\n", seed, s, op); return 1; }
        if (rnd(7) == 0) {              /* laid out and put on pages now and then: every byte in one line, pages in order */
            wl_paginate(&L, -1, 1 << 30);
            int pg = 0;
            for (int i = 0; i < D->np; i++) {
                const struct wpara *p = D->p[i];
                int o = 0;
                if (!p->nl || p->page < pg) { printf("FAIL pages seed %u step %d\n", seed, s); return 1; }
                pg = p->page;
                for (int k = 0; k < p->nl; k++) { if (p->ln[k].start != o || p->ln[k].end < o) { printf("FAIL lines seed %u step %d\n", seed, s); return 1; } o = p->ln[k].end; }
                if (o != p->n) { printf("FAIL lines' end seed %u step %d\n", seed, s); return 1; }
                for (int k = 0; k < p->nl; k++) {
                    struct wwalk w; struct wseg sg; int at = p->ln[k].start;
                    wl_walk(&w, &L, p, k);
                    while (wl_seg(&w, &sg)) { if (sg.o != at || sg.n <= 0) { printf("FAIL walk seed %u step %d\n", seed, s); return 1; } at += sg.n; }
                    if (at != p->ln[k].end) { printf("FAIL walk's end seed %u step %d\n", seed, s); return 1; }
                }
            }
        }
    }
    free(first);
    return 0;
}

static void dump_doc(FILE *o)
{
    for (int i = 0; i < D->np; i++) {
        const struct wpara *p = D->p[i];
        const struct wpf *f = &D->pf[p->pf];
        fprintf(o, "%s|a%d l%d.%d i%d,%d,%d s%d,%d,%d f%d", D->st[p->ps].name, f->align, f->list, f->level, f->left, f->right, f->first, f->before, f->after, f->line, f->flags);
        if (p->tb) fprintf(o, " t%d.%d.%d", p->tb, p->row, p->col);
        for (int k = 0; k < f->ntab; k++) fprintf(o, " T%d", f->tab[k]);
        fprintf(o, "|");
        for (int k = 0; k < p->nr; k++) {
            const struct wcs *c = &D->cs[p->r[k].cs];
            int e = k + 1 < p->nr ? p->r[k + 1].at : p->n;
            if (c->flags & WC_OBJ) fprintf(o, "[obj %ux%u %u bytes]", D->obj[c->col - 1].w, D->obj[c->col - 1].h, D->obj[c->col - 1].len);
            else fprintf(o, "[%s %d %d %x %x]%.*s", D->font[c->font], c->size, c->flags, c->col, c->hi, e - p->r[k].at, p->t + p->r[k].at);
        }
        fprintf(o, "\n");
    }
    fprintf(o, "paper %d %d %d %d %d %d %d %d %d %d %s\n", D->su.pw, D->su.ph, D->su.ml, D->su.mr, D->su.mt, D->su.mb, D->su.hd, D->su.fd, D->su.landscape, D->su.first, D->su.lang);
    for (int i = 0; i < 6; i++) if (D->su.hf[i][0]) fprintf(o, "hf%d %s\n", i, D->su.hf[i]);
        }
/* ================================================================ commands */
static char *unesc(char *s)
{
    char *o = s, *r = s;
    for (; *s; s++) {
        if (*s == '\\' && s[1] == 'n') { *o++ = '\n'; s++; }
        else if (*s == '\\' && s[1] == 't') { *o++ = '\t'; s++; }
        else if (*s == '\\' && s[1] == 'v') { *o++ = WD_BREAK; s++; }
        else *o++ = *s;
    }
    *o = 0;
    return r;
}
static void sel(struct wpos *a, struct wpos *b) { *a = anchor; *b = cur; if (wd_cmp(*a, *b) > 0) { *a = cur; *b = anchor; } }
static void lines_out(void)
{
    wl_paginate(&L, -1, 1 << 30);
    for (int i = 0; i < D->np; i++) {
        const struct wpara *p = D->p[i];
        printf("p%d page %d y %d h %d:", i, p->page + 1, p->y, p->h);
        for (int k = 0; k < p->nl; k++) { int pg, y; wl_where(&L, i, k, &pg, &y); printf(" %d-%d/%d/%d/%d/%d", p->ln[k].start, p->ln[k].end, p->ln[k].w, p->ln[k].h, pg + 1, y); }
        printf("\n");
    }
    printf("pages %d\n", D->npg);
}
int main(int argc, char **argv)
{
    static char line[1 << 20];
    (void)argc; (void)argv;
    fonts();
    attach(wd_new());
    while (fgets(line, sizeof line, stdin)) {
        char *a = line + strcspn(line, " \n"), *arg = *a == ' ' ? a + 1 : a;
        *a = 0;
        arg[strcspn(arg, "\n")] = 0;
        struct wpos s0, s1;
        sel(&s0, &s1);
        if (!strcmp(line, "fuzz")) {
            unsigned seed, n, steps;
            int bad = 0;
            sscanf(arg, "%u %u %u", &seed, &n, &steps);
            for (unsigned i = 0; i < n && !bad; i++) bad = fuzz(seed + i, (int)steps);
            if (!bad) printf("ok %u\n", n);
            attach(wd_new());
        } else if (!strcmp(line, "new")) attach(wd_new());
        else if (!strcmp(line, "type")) {
            unesc(arg);
            wd_begin(D);
            for (char *t = arg; *t;) {
                int n = (int)strcspn(t, "\n");
                if (n) { if (wd_type(D, cur, t, n, wd_cs_at(D, cur), &cur)) puts("ERR type"); t += n; }
                if (*t == '\n') {
                    struct wrun r = { 0, (u16)wd_cs_at(D, cur) };
                    const struct wpara *p = D->p[cur.p];
                    int next = cur.o == p->n ? D->st[p->ps].next : p->ps, same = next == p->ps;
                    struct wfpara fp[2] = { { (char *)"", &r, 0, 1, 0, 0, 0, 0, 0 }, { (char *)"", &r, 0, 1, (u16)next, same ? p->pf : D->st[next].pf, p->tb, p->row, p->col } };
                    if (!same) r.cs = D->st[next].cs;
                    struct wfrag f = { 2, fp };
                    wd_edit(D, cur, cur, &f, &cur);
                    t++;
                }
            }
            anchor = cur;
        } else if (!strcmp(line, "at")) { sscanf(arg, "%d %d", &cur.p, &cur.o); anchor = cur; }
        else if (!strcmp(line, "sel")) sscanf(arg, "%d %d %d %d", &anchor.p, &anchor.o, &cur.p, &cur.o);
        else if (!strcmp(line, "del")) { wd_begin(D); wd_edit(D, s0, s1, 0, &cur); anchor = cur; }
        else if (!strcmp(line, "look")) {           /* look MASK FLAGS SIZE COLOUR FONT */
            unsigned mask, flags, size, col;
            char font[64] = "Go";
            sscanf(arg, "%u %u %u %x %63[^\n]", &mask, &flags, &size, &col, font);
            struct wcs c = { (u8)wd_font(D, font), (u8)flags, (u16)size, col, 0 };
            wd_begin(D);
            if (wd_looks(D, s0, s1, &c, mask)) puts("ERR look");
        } else if (!strcmp(line, "style")) {
            int k = wd_style(D, arg);
            if (k < 0) puts("ERR style");
            else {
                wd_begin(D);
                wd_para_set(D, s0.p, s1.p, k, &D->pf[D->st[k].pf], WF_ALL);
                struct wpos a = { s0.p, 0 }, b = { s1.p, D->p[s1.p]->n };
                wd_looks(D, a, b, &D->cs[D->st[k].cs], WM_FONT | WM_SIZE | WM_BOLD | WM_ITALIC | WM_COL);
            }
        } else if (!strcmp(line, "para")) {         /* para MASK ALIGN LIST LEVEL LEFT RIGHT FIRST BEFORE AFTER LINE FLAGS */
            struct wpf f;
            unsigned mask;
            int v[10] = { 0 };
            memset(&f, 0, sizeof f);
            sscanf(arg, "%u %d %d %d %d %d %d %d %d %d %d", &mask, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9]);
            f.align = (u8)v[0]; f.list = (u8)v[1]; f.level = (u8)v[2]; f.left = (short)v[3]; f.right = (short)v[4]; f.first = (short)v[5];
            f.before = (u16)v[6]; f.after = (u16)v[7]; f.line = (u16)v[8]; f.flags = (u8)v[9];
            wd_begin(D);
            wd_para_set(D, s0.p, s1.p, -1, &f, mask);
        } else if (!strcmp(line, "paper")) {
            struct wsetup s = D->su;
            sscanf(arg, "%d %d %d %d %d %d", &s.pw, &s.ph, &s.ml, &s.mr, &s.mt, &s.mb);
            wd_begin(D);
            wd_setup(D, &s);
            wl_reset(&L);
        } else if (!strcmp(line, "hf")) { int k = atoi(arg); char *t = strchr(arg, ' '); if (k >= 0 && k < 6) snprintf(D->su.hf[k], sizeof D->su.hf[0], "%s", t ? t + 1 : ""); }
        else if (!strcmp(line, "undo")) { if (!wd_undo(D, &cur)) puts("nothing"); anchor = cur; if (D->changed_from < 0) { wl_reset(&L); D->changed_from = D->np; } }
        else if (!strcmp(line, "redo")) { if (!wd_redo(D, &cur)) puts("nothing"); anchor = cur; if (D->changed_from < 0) { wl_reset(&L); D->changed_from = D->np; } }
        else if (!strcmp(line, "lines")) lines_out();
        else if (!strcmp(line, "x")) {              /* x PARA BYTE: where the byte stands */
            int p, o, pg, y;
            sscanf(arg, "%d %d", &p, &o);
            wl_paginate(&L, -1, 1 << 30);
            int ln = wl_line_of(D->p[p], o, 0);
            wl_where(&L, p, ln, &pg, &y);
            int x = wl_x(&L, D->p[p], ln, o);
            printf("line %d page %d y %d x %d back %d\n", ln, pg + 1, y, x, wl_at(&L, D->p[p], ln, x));
        } else if (!strcmp(line, "segs")) {         /* a paragraph's pieces, line by line */
            int p = atoi(arg);
            wl_paginate(&L, -1, 1 << 30);
            for (int k = 0; k < D->p[p]->nl; k++) {
                struct wwalk w; struct wseg sg;
                wl_walk(&w, &L, D->p[p], k);
                while (wl_seg(&w, &sg)) printf("%d:%d+%d@%d/%d ", sg.kind, sg.o, sg.n, sg.x, sg.w);
                printf("\n");
            }
        } else if (!strcmp(line, "text") || !strcmp(line, "md")) {
            int n;
            wl_paginate(&L, -1, 1 << 30);
            char *t = wd_to_text(D, line[0] == 'm', &n);
            fwrite(t, 1, (size_t)n, stdout);
            puts("--");
            free(t);
        } else if (!strcmp(line, "words")) { int w, c; struct wpos z = { 0, 0 }; wd_words(D, wd_cmp(s0, s1) ? s0 : z, wd_cmp(s0, s1) ? s1 : wd_end(D), &w, &c); printf("%d words %d characters\n", w, c); }
        else if (!strcmp(line, "find")) {
            struct wpos at; int n;
            if (wd_find(D, arg, cur, 0, 1, &at, &n)) { printf("found %d %d +%d\n", at.p, at.o, n); anchor = at; cur = at; cur.o += n; } else puts("not found");
        } else if (!strcmp(line, "save")) {
            u8 *p;
            int n = wd_pack(D, cur, 100, &p);
            if (n < 0 || iff_save(arg, p, (unsigned)n)) puts("ERR save");
            else free(p);
        } else if (!strcmp(line, "load") || !strcmp(line, "loadtext") || !strcmp(line, "loadmd")) {
            unsigned n;
            unsigned char *d = slurp(arg, &n);
            struct wpos c = { 0, 0 };
            struct wdoc *nd = !d ? 0 : line[4] == 0 ? wd_unpack(d, n, &c, 0) : wd_from_text((char *)d, n, line[4] == 'm');
            free(d);
            if (!nd) printf("ERR %s\n", wd_why);
            else { attach(nd); cur = anchor = c; int bad = wd_check(D); if (bad) printf("FAIL check %d\n", bad); if (wd_cut) printf("cut %d\n", wd_cut); }
        } else if (!strcmp(line, "damage")) {       /* damage FILE SEED COPIES: each read, laid out, written; never a crash */
            char f[300];
            unsigned seed, copies, n, opened = 0;
            sscanf(arg, "%299s %u %u", f, &seed, &copies);
            unsigned char *d = slurp(f, &n), *c = malloc(n + 64);
            rnd_s = seed;
            for (unsigned i = 0; i < copies && d; i++) {
                unsigned m = n;
                memcpy(c, d, n);
                switch (rnd(4)) {
                case 0: for (int k = (int)rnd(4) + 1; k > 0; k--) c[rnd(n)] = (unsigned char)rnd(256); break;
                case 1: m = rnd(n); break;
                case 2: { unsigned at = rnd(n), len = rnd(40); if (at + len > n) len = n - at; memset(c + at, (int)rnd(2) * 255, len); } break;
                default: { unsigned at = rnd(n - 4); unsigned v = rnd(3) ? rnd(70000) : 0xFFFFFFF0u + rnd(16); c[at] = (unsigned char)(v >> 24); c[at + 1] = (unsigned char)(v >> 16); c[at + 2] = (unsigned char)(v >> 8); c[at + 3] = (unsigned char)v; } break;
                }
                struct wdoc *nd = wd_unpack(c, m, &cur, 0);
                if (!nd) continue;
                opened++;
                attach(nd);
                if (wd_check(D)) { printf("FAIL damaged copy %u is not in order (%d)\n", i, wd_check(D)); break; }
                wl_paginate(&L, -1, 1 << 30);
                for (int j = 0; j < D->np && j < 50; j++) for (int k = 0; k < D->p[j]->nl; k++) { struct wwalk w; struct wseg sg; wl_walk(&w, &L, D->p[j], k); while (wl_seg(&w, &sg)) ; }
                u8 *o; int on = wd_pack(D, cur, 0, &o); if (on >= 0) free(o);
                int tn; char *t = wd_to_text(D, 1, &tn); free(t);
            }
            printf("damaged %u opened %u\n", copies, opened);
            free(d); free(c);
            attach(wd_new());
        } else if (!strcmp(line, "clip")) {         /* the chosen stretch as the clipboard's piece, put in at the end of a new document */
            struct wfrag f, g;
            u8 *p;
            wd_copy(D, s0, s1, &f);
            int n = wd_frag_pack(D, &f, &p);
            wd_frag_free(&f);
            attach(wd_new());
            if (n < 0 || wd_frag_unpack(D, p, (unsigned)n, &g)) puts("ERR clip");
            else { wd_edit(D, cur, cur, &g, &cur); wd_frag_free(&g); free(p); }
        } else if (!strcmp(line, "check")) printf("check %d\n", wd_check(D));
        else if (!strcmp(line, "lang")) snprintf(D->su.lang, sizeof D->su.lang, "%s", arg);
        else if (!strcmp(line, "table")) {          /* table ROWS COLS: after the cursor's paragraph, a paragraph after it; the cursor into its first cell */
            int rows = 2, cols = 2;
            u16 cw[64];
            sscanf(arg, "%d %d", &rows, &cols);
            for (int i = 0; i < cols && i < 64; i++) cw[i] = (u16)(L.textw / cols);
            int tb = wd_table_new(D, cols, cw), np = rows * cols + 2;
            struct wrun run = { 0, D->st[0].cs };
            struct wfrag f = { np, calloc((size_t)np, sizeof(struct wfpara)) };
            for (int i = 0; i < np; i++) {
                f.p[i].t = (char *)""; f.p[i].r = &run; f.p[i].nr = 1; f.p[i].pf = D->st[0].pf;
                if (i >= 1 && i <= rows * cols) { f.p[i].tb = (u16)tb; f.p[i].row = (u8)((i - 1) / cols); f.p[i].col = (u8)((i - 1) % cols); }
            }
            struct wpos at = { cur.p, D->p[cur.p]->n };
            wd_begin(D);
            if (tb < 0 || wd_edit(D, at, at, &f, 0)) puts("ERR table");
            free(f.p);
            cur.p++; cur.o = 0; anchor = cur;
        }
        else if (!strcmp(line, "picture")) {        /* picture FILE W H: a picture file put in at the cursor, W x H twips */
            char f[300];
            int w = 1440, h = 1440;
            unsigned n;
            sscanf(arg, "%299s %d %d", f, &w, &h);
            unsigned char *d = slurp(f, &n);
            int k = d ? wd_obj(D, 1, w, h, d, n) : -1;
            free(d);
            if (k < 0) puts("ERR picture");
            else {
                struct wcs c = { 0, WC_OBJ, 22, (unsigned)k, 0 };
                struct wrun r = { 0, (u16)wd_cs(D, &c) };
                struct wfpara fp = { (char *)"\xEF\xBF\xBC", &r, 3, 1, 0, 0, 0, 0, 0 };
                struct wfrag fr = { 1, &fp };
                wd_begin(D);
                wd_edit(D, cur, cur, &fr, &cur);
                anchor = cur;
            }
        }
#if defined WITH_SPELL && defined WITH_FILES && defined WITH_PDF
        else if (!strcmp(line, "nomem")) {          /* nomem DIR: each thing done again and again, the 1st, 2nd, 3rd ... allocation failing, until it gets through */
            static const char *const kinds[] = { "edit", "looks", "format", "setup", "undo", "pages", "pack", "unpack", "text", "piece", "docx", "odt", "todocx", "toodt", "pdf", "spell" };
            char dir[300], f[340];
            sscanf(arg, "%299s", dir);
            unsigned n;
            snprintf(f, sizeof f, "%s/r.zwrite", dir);
            unsigned char *zw = slurp(f, &n);
            for (unsigned kind = 0; kind < sizeof kinds / sizeof *kinds && zw; kind++) {
                int k, got = 0, cuts = 0;
                for (k = 1; k < 6000; k++) {
                    struct wpos c0 = { 0, 0 };
                    fail_in = 0;
                    struct wdoc *nd = wd_unpack(zw, n, &c0, 0);
                    if (!nd) { puts("FAIL nomem: the document"); break; }
                    attach(nd);
                    wl_paginate(&L, -1, 1 << 30);
                    wd_begin(D);
                    struct wpos a = { 2, 3 }, b = { 4, 2 }, e;
                    if (kind == 4) { wd_edit(D, a, b, 0, &e); wd_begin(D); wd_type(D, a, "xy", 2, 0, &e); }
                    struct wfrag piece = { 0, 0 };
                    if (kind == 0) { struct wpos p0 = { 0, 2 }, p1 = { 3, 4 }; wd_copy(D, p0, p1, &piece); }
                    char *before = kind < 5 ? snap() : 0;
                    int r = 0, before_edits = (int)D->edits;
                    failed = 0;
                    fail_in = k;
                    switch (kind) {
                    case 0: r = wd_edit(D, a, b, &piece, &e); break;
                    case 1: { struct wcs cs = { 0, WC_BOLD | WC_UNDER, 31, 0x01123456, 0 }; r = wd_looks(D, a, b, &cs, WM_BOLD | WM_SIZE | WM_COL | WM_UNDER); } break;
                    case 2: { struct wpf pf; memset(&pf, 0, sizeof pf); pf.align = 3; pf.left = 333; r = wd_para_set(D, 1, 5, 1, &pf, WF_ALIGN | WF_LEFT); } break;
                    case 3: { struct wsetup su = D->su; su.ml = 2000; r = wd_setup(D, &su); wl_reset(&L); } break;
                    case 4: if (!wd_undo(D, &e)) r = -1; if (!wd_undo(D, &e)) r = -1; if (!wd_redo(D, &e)) r = -1; break;
                    case 5: wl_reset(&L); r = wl_paginate(&L, -1, 1 << 30) < 0 ? -1 : 0; for (int q = 0; q < D->np; q++) if (D->p[q]->nl) { struct wwalk w; struct wseg sg; wl_walk(&w, &L, D->p[q], 0); while (wl_seg(&w, &sg)) ; } break;
                    case 6: { u8 *o; r = wd_pack(D, cur, 0, &o); if (r >= 0) free(o); } break;
                    case 7: { struct wdoc *x = wd_unpack(zw, n, 0, 0); r = x ? 0 : -1; wd_free(x); } break;
                    case 8: { int tn; char *t = wd_to_text(D, 1, &tn); r = t ? 0 : -1; if (t) { struct wdoc *x = wd_from_text(t, (unsigned)tn, 1); if (!x) r = -1; wd_free(x); } free(t); } break;
                    case 9: { struct wfrag fr, g; u8 *o; r = wd_copy(D, a, b, &fr); if (!r) { int on = wd_frag_pack(D, &fr, &o); wd_frag_free(&fr); r = on < 0 ? on : wd_frag_unpack(D, o, (unsigned)on, &g); if (on >= 0) free(o); if (!r) wd_frag_free(&g); } } break;
                    case 10: case 11: case 12: case 13: {
                        static struct wfilejob j;
                        memset(&j, 0, sizeof j);
                        snprintf(f, sizeof f, "%s/%s.%s", dir, kind < 12 ? "r" : "nm", kind & 1 ? "odt" : "docx");
                        j.path = f; j.write = kind >= 12; j.kind = kind & 1 ? WK_ODT : WK_DOCX; j.d = D; j.picsize = pic_size;
                        if (j.write) { int sk = fail_in; fail_in = 0; FILE *o = fopen(f, "w"); fputs("the old one", o); fclose(o); fail_in = sk; }
                        r = office_wfiles_start()(&j);
                        if (!r && !j.write) wd_free(j.d);
                        if (r && j.write) {             /* a save that said no: the old file is there as it was, nothing beside it */
                            char was[16] = "", nw[350];
                            FILE *o = fopen(f, "r");
                            if (o) { if (!fgets(was, sizeof was, o)) was[0] = 0; fclose(o); }
                            snprintf(nw, sizeof nw, "%s.new", f);
                            if (strcmp(was, "the old one") || !access(nw, F_OK)) printf("FAIL nomem %s %d: a save that failed touched the old file\n", kinds[kind], k);
                        }
                    } break;
                    case 14: { struct wpdfjob j; memset(&j, 0, sizeof j); snprintf(f, sizeof f, "%s/nm.pdf", dir); j.path = f; j.title = "t"; j.l = &L; j.face[WFA_SANS] = FONTS "go.ttf"; j.face[WFA_SANS_B] = FONTS "go-medium.ttf"; j.face[WFA_MONO] = FONTS "go-mono.ttf"; j.date = "x"; r = office_wpdf_start()(&j); } break;
                    default: { const char *why; char out[4][SPELL_WORD]; snprintf(f, sizeof f, "%s/t.zsd", dir); struct spell *sp = office_spell_start()->open(f, 0, &why); r = sp ? 0 : -1; if (sp) { office_spell_start()->check(sp, "husbil", 6); office_spell_start()->suggest(sp, "walkk", 5, out, 4); office_spell_start()->add(sp, "zz", 2); office_spell_start()->close(sp); } } break;
                    }
                    int reached = !fail_in || failed;
                    wd_frag_free(&piece);
                    fail_in = 0;
                    D->nomem = 0;
                    if (wd_check(D)) { printf("FAIL nomem %s %d: the document is not in order (%d)\n", kinds[kind], k, wd_check(D)); break; }
                    /* an edit that said no has changed nothing */
                    if (before && r < 0 && kind < 3) { char *now = snap(); if (strcmp(now, before) || (int)D->edits != before_edits) { printf("FAIL nomem %s %d: said no and changed the document\n", kinds[kind], k); free(now); free(before); break; } free(now); }
                    free(before);
                    if (r < 0) cuts++;
                    /* and it can be laid out and walked after */
                    if (kind == 3 || kind == 5) wl_reset(&L);
                    if (wl_paginate(&L, -1, 1 << 30) != 1) { printf("FAIL nomem %s %d: not laid out after\n", kinds[kind], k); break; }
                    for (int q = 0; q < D->np; q++) if (!D->p[q]->nl || D->p[q]->ln == &wd_noline) { printf("FAIL nomem %s %d: a paragraph without its lines after\n", kinds[kind], k); k = 9000; break; }
                    if (!reached) { got = 1; break; }
                }
                printf("nomem %s: %s after %d allocations, %d said no\n", kinds[kind], got ? "through" : "NOT through", k - 1, cuts);
            }
            free(zw);
            attach(wd_new());
        }
#endif
#ifdef WITH_SPELL
        else if (!strcmp(line, "dict")) {           /* dict FILE [USERWORDS]: a dictionary opened */
            char f[300], u[300] = "";
            const char *why;
            sscanf(arg, "%299s %299s", f, u);
            if (SP) office_spell_start()->close(SP);
            SP = office_spell_start()->open(f, u[0] ? u : 0, &why);
            if (!SP) printf("ERR %s\n", why);
        } else if (!strcmp(line, "spell") && SP) {  /* the words of a line: each right (+) or not (-) */
            for (char *t = strtok(arg, " "); t; t = strtok(0, " ")) printf("%c %s\n", office_spell_start()->check(SP, t, (int)strlen(t)) ? '+' : '-', t);
        } else if (!strcmp(line, "spellfile") && SP) {      /* a file of words, one a line: the wrong ones said, and a count */
            unsigned n, right = 0, wrong = 0;
            char *d = (char *)slurp(arg, &n);
            for (char *t = d ? strtok(d, "\n") : 0; t; t = strtok(0, "\n")) { if (office_spell_start()->check(SP, t, (int)strlen(t))) right++; else { wrong++; printf("- %s\n", t); } }
            unsigned reads, mem = office_spell_start()->mem(SP, &reads);
            printf("right %u wrong %u mem %u reads %u\n", right, wrong, mem, reads);
            free(d);
        } else if (!strcmp(line, "suggest") && SP) {
            char out[8][SPELL_WORD];
            int k = office_spell_start()->suggest(SP, arg, (int)strlen(arg), out, 8);
            printf("%s:", arg);
            for (int i = 0; i < k; i++) printf(" %s%s", out[i], i + 1 < k ? "," : "");
            printf("\n");
        } else if (!strcmp(line, "addword") && SP) printf("add %d\n", office_spell_start()->add(SP, arg, (int)strlen(arg)));
        else if (!strcmp(line, "dictfuzz")) {       /* dictfuzz FILE SEED COPIES TMP: damaged dictionaries opened and asked */
            char f[300], tmp[300];
            unsigned seed, copies, n, opened = 0;
            sscanf(arg, "%299s %u %u %299s", f, &seed, &copies, tmp);
            unsigned char *d = slurp(f, &n), *c = malloc(n + 1);
            rnd_s = seed;
            for (unsigned i = 0; i < copies && d; i++) {
                unsigned m = n;
                memcpy(c, d, n);
                for (int k = (int)rnd(5) + 1; k > 0; k--) {
                    unsigned at = rnd(4) ? rnd(n < 4000 ? n : 4000) : rnd(n);    /* (the head and the tables most of all) */
                    if (rnd(8) == 0) m = at; else if (rnd(2)) c[at] = (unsigned char)rnd(256); else c[at] ^= (unsigned char)(1u << rnd(8));
                }
                FILE *o = fopen(tmp, "wb");
                fwrite(c, 1, m, o);
                fclose(o);
                const char *why;
                struct spell *sp = office_spell_start()->open(tmp, 0, &why);
                if (!sp) continue;
                opened++;
                static const char *const ws[] = { "hello", "Hello", "HELLO", "walked", "unhappily", "xyzzyq", "a", "re-read", "naïve's", "husbil", "sjukhuset", "ö", "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz" };
                char out[4][SPELL_WORD];
                for (unsigned k = 0; k < sizeof ws / sizeof *ws; k++) office_spell_start()->check(sp, ws[k], (int)strlen(ws[k]));
                office_spell_start()->suggest(sp, "helo", 4, out, 4);
                office_spell_start()->close(sp);
            }
            printf("damaged %u opened %u\n", copies, opened);
            free(d); free(c);
        }
#endif
#ifdef WITH_PDF
        else if (!strcmp(line, "pdf")) {            /* the document as a PDF; pagetext N: the words of page N as the layout has them */
            struct wpdfjob j;
            memset(&j, 0, sizeof j);
            j.path = arg;
            j.title = "A test";
            j.l = &L;
            j.face[WFA_SANS] = FONTS "go.ttf"; j.face[WFA_SANS_B] = FONTS "go-medium.ttf"; j.face[WFA_MONO] = FONTS "go-mono.ttf";
            j.date = "2026-12-24";
            wl_paginate(&L, -1, 1 << 30);
            int r = office_wpdf_start()(&j);
            printf(r ? "ERR pdf %d\n" : "pdf %d pages\n", r ? r : j.pages);
        } else if (!strcmp(line, "pagetext")) {
            int pg = atoi(arg) - 1;
            wl_paginate(&L, -1, 1 << 30);
            for (int i = 0; i < D->np && pg >= 0 && pg < D->npg; i++) {
                const struct wpara *p = D->p[i];
                for (int k = 0; k < p->nl; k++) { int q, y; wl_where(&L, i, k, &q, &y); if (q == pg) { fwrite(p->t + p->ln[k].start, 1, (size_t)(p->ln[k].end - p->ln[k].start), stdout); putchar('\n'); } }
            }
            puts("--");
        }
#endif
#ifdef WITH_FILES
        else if (!strcmp(line, "xfuzz")) {          /* xfuzz DIR SEED COPIES TMP NAME...: a document's members (files of DIR), damaged as XML, packed, read */
            char dir[300], tmp[300], names[12][80];
            unsigned seed, copies, opened = 0;
            int nn = 0, used = 0;
            sscanf(arg, "%299s %u %u %299s%n", dir, &seed, &copies, tmp, &used);
            for (char *q = arg + used; nn < 12 && sscanf(q, "%79s%n", names[nn], &used) == 1; q += used) nn++;
            unsigned char *mem[12]; unsigned len[12];
            for (int i = 0; i < nn; i++) { char f[700]; snprintf(f, sizeof f, "%s/%s", dir, names[i]); mem[i] = slurp(f, &len[i]); if (!mem[i]) { printf("ERR %s\n", f); nn = 0; } }
            static const char *const bits[] = { "<w:tab/>", "<w:br w:type=\"page\"/>", "<w:numId w:val=\"99999\"/>", "<w:ilvl w:val=\"-5\"/>", "<w:sz w:val=\"99999999\"/>", "<w:gridCol w:w=\"0\"/>",
                "<w:pgSz w:w=\"1\" w:h=\"99999999\"/>", "<w:ind w:left=\"-99999999\" w:hanging=\"99999999\"/>", "<w:tc/>", "<w:tr/>", "<w:tbl/>", "<w:p/>", "<w:pStyle w:val=\"Nope\"/>",
                "<w:fldChar w:fldCharType=\"begin\"/>", "<w:fldChar w:fldCharType=\"end\"/>", "<w:drawing/>", "<a:blip r:embed=\"rIdP1\"/>", "<w:tbl><w:tr><w:tc><w:p><w:r><w:t>x</w:t></w:r></w:p></w:tc></w:tr></w:tbl>",
                "<w:r><w:t>y</w:t></w:r>", "<w:pPr><w:tabs><w:tab w:pos=\"70000\"/></w:tabs></w:pPr>", "<w:spacing w:line=\"-1\" w:before=\"4000000000\"/>", "<w:tblGrid/>", "<w:sectPr/>", "<w:rStyle w:val=\"Heading1\"/>",
                "<text:tab/>", "<text:s text:c=\"4000000000\"/>", "<text:line-break/>", "<text:p/>", "<text:list><text:list-item><text:p>z</text:p></text:list-item></text:list>", "<text:span text:style-name=\"T1\">q</text:span>",
                "<table:table><table:table-column table:number-columns-repeated=\"70000\"/><table:table-row><table:table-cell><text:p>c</text:p></table:table-cell></table:table-row></table:table>",
                "<draw:frame svg:width=\"99999cm\" svg:height=\"-1cm\"><draw:image xlink:href=\"Pictures/1.png\"/></draw:frame>", "<text:page-number/>", "<table:table-row/>", "<table:table-cell/>",
                "<style:paragraph-properties fo:margin-left=\"-900cm\" fo:text-indent=\"900cm\" fo:line-height=\"0%\"/>", "<style:text-properties fo:font-size=\"0pt\"/>", "<text:note/>", "<text:h text:outline-level=\"99\">h</text:h>" };
            rnd_s = seed;
            for (unsigned it = 0; it < copies && nn; it++) {
                static struct zout o;
                static struct filejob fj;
                static struct wfilejob j;
                memset(&fj, 0, sizeof fj);
                fj.path = tmp;
                if (zo_open(&o, &fj)) { puts("ERR tmp"); break; }
                int victim = (int)rnd((unsigned)nn);
                for (int i = 0; i < nn; i++) {
                    unsigned n = len[i];
                    unsigned char *c = malloc(n + 2000);
                    memcpy(c, mem[i], n);
                    if (i == victim || rnd(4) == 0)
                        for (int k = (int)rnd(4) + 1; k > 0 && n > 8; k--) {
                            unsigned at = rnd(n);
                            switch (rnd(7)) {
                            case 0: c[at] = (unsigned char)rnd(256); break;
                            case 1: n = at; break;
                            case 2: case 3: case 4: {   /* a piece put in after a tag's end */
                                const char *b = bits[rnd(sizeof bits / sizeof *bits)];
                                unsigned bl = (unsigned)strlen(b);
                                while (at < n && c[at] != '>') at++;
                                if (at < n) { at++; memmove(c + at + bl, c + at, n - at); memcpy(c + at, b, bl); n += bl; }
                            } break;
                            case 5: {                   /* a number made enormous, or negative */
                                while (at < n && !(c[at] >= '0' && c[at] <= '9')) at++;
                                if (at + 1 < n && c[at - 1] == '"') { c[at] = rnd(2) ? '9' : '-'; if (c[at + 1] >= '0' && c[at + 1] <= '9') c[at + 1] = '9'; }
                            } break;
                            default: { unsigned l2 = rnd(60); if (at + l2 < n) { memmove(c + at, c + at + l2, n - at - l2); n -= l2; } } break;
                            }
                        }
                    zo_begin(&o, names[i], (int)rnd(2));
                    zo_put(&o, (const char *)c, (int)n);
                    zo_end(&o);
                    free(c);
                }
                if (zo_close(&o)) { puts("ERR tmp close"); break; }
                memset(&j, 0, sizeof j);
                j.path = tmp;
                j.picsize = pic_size;
                if (office_wfiles_start()(&j)) continue;
                opened++;
                attach(j.d);
                if (wd_check(D)) { printf("FAIL damaged copy %u is not in order (%d)\n", it, wd_check(D)); break; }
                wl_paginate(&L, -1, 1 << 30);
                for (int q = 0; q < D->np && q < 40; q++) for (int k = 0; k < D->p[q]->nl; k++) { struct wwalk w; struct wseg sg; wl_walk(&w, &L, D->p[q], k); while (wl_seg(&w, &sg)) ; }
                u8 *pk; int on = wd_pack(D, cur, 0, &pk); if (on >= 0) free(pk);
                if (!(it % 16)) {       /* written as the other kind too */
                    char out[320];
                    snprintf(out, sizeof out, "%s.out", tmp);
                    memset(&j, 0, sizeof j);
                    j.path = out; j.write = 1; j.kind = it & 16 ? WK_ODT : WK_DOCX; j.d = D;
                    office_wfiles_start()(&j);
                }
            }
            printf("damaged %u opened %u\n", copies, opened);
            for (int i = 0; i < nn; i++) free(mem[i]);
            attach(wd_new());
        }
        else if (!strcmp(line, "open") || !strcmp(line, "write")) {     /* another program's document read; ours written as one (by the name) */
            static struct wfilejob j;
            memset(&j, 0, sizeof j);
            j.path = arg;
            j.write = line[0] == 'w';
            j.kind = strstr(arg, ".odt") ? WK_ODT : WK_DOCX;
            j.d = D;
            j.picsize = pic_size;
            if (j.write) wl_paginate(&L, -1, 1 << 30);
            int r = office_wfiles_start()(&j);
            if (r) printf("ERR %s\n", j.why);
            else {
                if (!j.write) { attach(j.d); int bad = wd_check(D); if (bad) printf("FAIL check %d\n", bad); }
                if (j.words[0]) printf("left: %s\n", j.words);
            }
        }
#endif
        else if (!strcmp(line, "dump")) dump_doc(stdout);
        else if (line[0]) printf("ERR command %s\n", line);
        fflush(stdout);
    }
    return 0;
}
