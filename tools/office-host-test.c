/* SPDX-License-Identifier: GPL-2.0-only */
/* The office core on the PC (DESIGN D127, tools/office-host-test.sh): lines on stdin, answers on stdout. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fx.h"
#include "iff.h"
#include "pdfw.h"
#include "print.h"
#include "zdoc.h"
#include "zdocint.h"
#include "../display/zt/zt.h"
#include "chart.h"

/* the kit's drawing, for charts: each order a line in a file (tools/office-host-test.py makes a picture of it) */
struct zt_theme zt_th;
struct dpyfont zt_font[ZF_N];
struct dpycaps zt_caps;
int zt_rgb;
unsigned short dpy_depth, dpy_w, dpy_h;
static FILE *ops;
void dpy_rfill(int win, int x, int y, int w, int h, unsigned c) { (void)win; fprintf(ops, "f %d %d %d %d %08x\n", x, y, w, h, c); }
void dpy_fill(int win, int x, int y, int w, int h, int pen) { (void)win; fprintf(ops, "f %d %d %d %d ff%06x\n", x, y, w, h, zt_th.classic[pen]); }
void zt_fill(int win, int x, int y, int w, int h, unsigned c) { (void)win; fprintf(ops, "f %d %d %d %d ff%06x\n", x, y, w, h, c); }
void zt_text(int win, int font, int x, int y, unsigned fg, int bg, const char *s, int n) { (void)win; (void)bg; fprintf(ops, "t %d %d %d %06x %.*s\n", font == ZF_BOLD, x, y, fg, n, s); }
int zt_textw(int font, const char *s, int n) { int w = 0; for (int i = 0; i < n; i++) if (((u8)s[i] & 0xC0) != 0x80) w += font == ZF_BOLD ? 7 : 6; return w; }
int chart_ask(struct chartjob *j) { (void)j; return 0; }
int zt_sheet_page(const struct zt_w *w, int *cols) { (void)w; (void)cols; return 20; }
int zt_sheet_row(const struct zt_w *w, int r, int n) { (void)w; return r + n; }
int zt_sheet_down(const struct zt_w *w, int r, int px) { (void)w; return r + (px + (px < 0 ? -10 : 10)) / 20; }
void zt_sheet_scroll(struct zt_w *w, int top, int left) { (void)w; (void)top; (void)left; }
void zt_sheet_at(const struct zt_w *w, int pane, int r, int c, int *x, int *y) { (void)w; (void)pane; *x = 80 * c; *y = 20 * r; }
void dpy_clip(int win, int x, int y, int w, int h) { (void)win; (void)x; (void)y; (void)w; (void)h; }
void dpy_xor(int win, int x, int y, int w, int h) { (void)win; (void)x; (void)y; (void)w; (void)h; }
const struct chartpart *office_chart_start(void);
static void run_draw(const struct book *b, int sh, int n, int w, int h, int mode, const char *file)
{
    static const unsigned light4[4] = { 0xAAAAAA, 0x000000, 0xFFFFFF, 0x6688BB };
    static const unsigned pens[16] = { 0xFFFFFF, 0x000000, 0xAAAAAA, 0x3366BB, 0x666666, 0xDDDDDD, 0xBB3333, 0x33AA55, 0xEEBB22, 0x99BBEE, 0x884499, 0xFF8833, 0x226644, 0x99DDDD, 0x553311, 0x444488 };
    memset(&zt_th, 0, sizeof zt_th);
    zt_th.unit = 4;
    zt_th.col[ZC_FIELD] = mode == 1 ? 0x14161C : 0xFFFFFF;
    zt_th.col[ZC_FIELD_TEXT] = mode == 1 ? 0xE6E6E6 : 0x1E222A;
    zt_th.col[ZC_BORDER] = mode == 1 ? 0x40444C : 0xC9CDD4;
    zt_font[ZF_SMALL].height = zt_font[ZF_BOLD].height = 13;
    zt_rgb = mode < 4;
    zt_caps.flags = mode == 2 ? 0 : DPYCAP_ALPHA;
    dpy_w = 640;
    dpy_h = mode == 4 || mode == 8 ? 256 : 512;         /* (few pens: pixels twice as high as wide) */
    dpy_depth = (unsigned short)(mode == 16 ? 4 : mode == 8 ? 3 : 2);
    for (int i = 0; i < 16; i++) zt_th.classic[i] = mode == 4 ? light4[i & 3] : pens[mode == 8 ? i & 7 : i];
    if (!(ops = fopen(file, "w"))) return;
    const struct chartpart *p = office_chart_start();
    p->theme();
    p->screen(b, sh, b->sh[sh]->ch[n], 1, 0, 0, w, h);
    fclose(ops);
}

static struct dec num(const char *s)
{
    struct dec d;
    int e, neg = *s == '-';
    d.t = 0;
    if (!dec_parse(s + neg, (int)strlen(s + neg), '.', &d, &e) || e) { d.m = 0; d.e = 0; d.neg = 0; return d; }
    if (d.m) d.neg = (unsigned char)neg;
    return d;
}
static int run_dec(void)                /* "OP A B" -> the answer at 18 digits, or "err N" */
{
    char line[400], op[16], a[128], b[128], o[64];
    while (fgets(line, sizeof line, stdin)) {
        b[0] = 0;
        if (sscanf(line, "%15s %127s %127s", op, a, b) < 2) continue;
        struct dec x = num(a), y = num(b);
        int e = 0;
        if (!strcmp(op, "add")) e = dec_add(&x, &y);
        else if (!strcmp(op, "sub")) e = dec_sub(&x, &y);
        else if (!strcmp(op, "mul")) e = dec_mul(&x, &y);
        else if (!strcmp(op, "div")) e = dec_div(&x, &y);
        else if (!strcmp(op, "pow")) e = dec_pow(&x, &y);
        else if (!strcmp(op, "sqrt")) e = dec_sqrt(&x);
        else if (!strcmp(op, "exp")) e = dec_exp(&x);
        else if (!strcmp(op, "ln")) e = dec_ln(&x);
        else if (!strcmp(op, "sin")) e = dec_sin(&x);
        else if (!strcmp(op, "cos")) e = dec_cos(&x);
        else if (!strcmp(op, "atan")) e = dec_atan(&x);
        else if (!strcmp(op, "round")) e = dec_round(&x, atoi(b), 0);
        else if (!strcmp(op, "down")) e = dec_round(&x, atoi(b), 1);
        else if (!strcmp(op, "up")) e = dec_round(&x, atoi(b), 2);
        else if (!strcmp(op, "floor")) e = dec_round(&x, atoi(b), 3);
        else if (!strcmp(op, "ceil")) e = dec_round(&x, atoi(b), 4);
        else if (!strcmp(op, "cmp")) { printf("%d\n", dec_cmp(&x, &y)); continue; }
        if (x.m >= 1000000000000000000ULL) { puts("TOO LONG"); continue; }
        if (e) printf("err %d\n", e);
        else { dec_text(&x, 18, '.', o); puts(o); }
    }
    return 0;
}
static struct book *B;
static int touched;
static void touch(struct book *b, int sh, int r, int c) { (void)b; (void)sh; (void)r; (void)c; touched++; }
static int now(int *d, int *s) { *d = 46380; *s = 45000; return 0; }    /* 2026-12-24 12:30 */
static void hold(struct book *b) { B = b; if (b) { b->touch = touch; b->now = now; } }
static int area(const char *s, struct area *a)  /* [N!]B7[:C9], N the sheet's number */
{
    int sh = 0;
    if (strchr(s, '!')) { sh = atoi(s); s = strchr(s, '!') + 1; }
    int k = fx_parse_area(s, (int)strlen(s), a);
    a->sh = sh;
    return k && !s[k];
}
static char *slurp(const char *p, unsigned *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) { *n = 0; return 0; }
    fseek(f, 0, SEEK_END);
    long z = ftell(f);
    rewind(f);
    char *t = malloc((size_t)z + 1);
    *n = (unsigned)fread(t, 1, (size_t)z, f);
    t[*n] = 0;
    fclose(f);
    return t;
}
static void all(void)                   /* every filled cell: its place, its text to edit, as shown */
{
    static char e[BK_EDITMAX], v[BK_EDITMAX];
    char nm[16];
    for (int s = 0; s < B->nsh; s++) {
        int rows, cols;
        bk_extent(B, s, &rows, &cols);
        printf("sheet %s %d %d\n", B->sh[s]->name, rows, cols);
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                const struct cell *k = bk_cell(B, s, r, c);
                if (!k || (k->v.t == VT_EMPTY && !k->f && !k->style)) continue;
                bk_edit_text(B, k, e, sizeof e);
                bk_shown(B, k, v, sizeof v, 0);
                fx_refname(r, c, nm);
                printf("%s|%s|%s|%d\n", nm, e, v, k->style);
            }
    }
}
static int kind_of(const char *f) { const char *e = strrchr(f, '.'); return e && !strcmp(e, ".ods") ? ZD_ODS : ZD_XLSX; }
static struct filejob job;
file_fn office_files_start(void);
static int other(const char *f, int write)      /* a file of another program read or written -> 0, -errno (job says what) */
{
    memset(&job, 0, sizeof job);
    job.path = f;
    job.kind = kind_of(f);
    job.write = write;
    job.b = write ? B : 0;
    return office_files_start()(&job);
}
static int six(void *ctx, int fl, const char *s, int n) { (void)ctx; (void)fl; int w = 0; for (int i = 0; i < n; i++) w += ((u8)s[i] & 0xC0) != 0x80; return w; }
static unsigned rs = 1;
static unsigned rn(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
/* cells made one and taken apart, copied, moved, lines put in and out, undone and done again, at random: never one over another,
 * and all of it undone is the document it was */
static int one_each(const struct book *b)
{
    for (int s = 0; s < b->nsh; s++)
        for (int i = 0; i < b->sh[s]->nmg; i++) {
            const int *m = b->sh[s]->mg[i];
            struct area a = { s, m[0], m[1], m[2], m[3] };
            if (m[0] < 0 || m[1] < 0 || m[2] < m[0] || m[3] < m[1] || m[2] >= FX_ROWS || m[3] >= FX_COLS || (m[0] == m[2] && m[1] == m[3]) || bk_merges(b->sh[s], &a) != 1) return 0;
        }
    return 1;
}
static void storm(int rounds, int seed)
{
    u8 *p, *q;
    int n = bk_pack(B, &p), m, bad = 0, most = 0, steps = 0;
    rs = (unsigned)seed * 2654435761u + 1;
    bk_forget(B);
#define SOME(a) (a).sh = (int)(rn() % (unsigned)B->nsh), (a).r0 = (int)(rn() % 20), (a).c0 = (int)(rn() % 8), (a).r1 = (a).r0 + (int)(rn() % 5), (a).c1 = (a).c0 + (int)(rn() % 4)
    for (int i = 0; i < rounds && !bad; i++) {
        struct area a, d;
        SOME(a);
        SOME(d);
        unsigned k = rn() % 10;
        if (k == 8) { bk_undo(B); }
        else if (k == 9) { bk_redo(B); }
        else {
            bk_begin(B, "storm");
            if (k < 3) bk_merge(B, &a, 1);
            else if (k == 3) bk_merge(B, &a, 0);
            else if (k == 4) bk_copy(B, B, &a, d.sh, d.r0, d.c0, (int)(1 + rn() % 3) * (a.r1 - a.r0 + 1), (int)(1 + rn() % 2) * (a.c1 - a.c0 + 1));
            else if (k == 5) bk_move(B, &a, d.sh, d.r0, d.c0);
            else if (k == 6) bk_lines(B, a.sh, (int)(rn() & 1), a.r0, (int)(rn() % 7) - 3);
            else { char t[8]; snprintf(t, sizeof t, "%u", rn() % 99); bk_input(B, d.sh, d.r0, d.c0, t); }
            B->err = 0;
            bk_end(B);
        }
        if (!one_each(B)) bad = i + 1;
        for (int s = 0; s < B->nsh; s++) if (B->sh[s]->nmg > most) most = B->sh[s]->nmg;
    }
    while (bk_undo(B)) steps++;
    m = bk_pack(B, &q);
    printf("storm %s, %s, %s\n", bad ? "one over another" : "ok", m == n && !memcmp(p, q, (size_t)n) ? "undone whole" : "not undone", most > 3 && steps > 99 ? "enough of them" : "too few");
    free(p);
    free(q);
}
static int run_sheet(void)              /* commands, one a line: a small Sheet without a window */
{
    static char line[70000], t[BK_EDITMAX];
    hold(bk_new());
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char op[16] = "", a1[512] = "", a2[512] = "";
        struct area a = { 0, 0, 0, 0, 0 }, d = a;
        int used = 0, r = 0;
        if (sscanf(line, "%15s %n", op, &used) < 1) continue;
        char *rest = line + used;
        sscanf(rest, "%511s %511s", a1, a2);
        static const char *const names[] = { "rows", "cols", "clear", "copy", "move", "addsheet", "delsheet", "rename", "fmt", "hide", "unhide",
            "autofilter", "filter", "unfilter", "chart", "unchart", "movechart", "page", "name", "rule", "high", "merge", "apart", "hidecols", "showcols" };
        const char *name = op;
        for (int i = 0; i < (int)(sizeof names / sizeof *names); i++) if (!strcmp(op, names[i])) name = names[i];
        if (!strcmp(op, "set")) {       /* set A1 text */
            char *txt = strchr(rest, ' ');
            if (!area(a1, &a)) { puts("bad place"); continue; }
            bk_begin(B, "typing");
            r = bk_input(B, a.sh, a.r0, a.c0, txt ? txt + 1 : "");
            int r2 = bk_end(B);
            if (r) printf("error %d %s at %d\n", r, fx_errtext, fx_errpos);
            else if (r2) printf("error %d\n", r2);
        } else if (!strcmp(op, "show")) { area(a1, &a); bk_shown(B, bk_cell(B, a.sh, a.r0, a.c0), t, sizeof t, 0); puts(t); }
        else if (!strcmp(op, "edit")) { area(a1, &a); bk_edit_text(B, bk_cell(B, a.sh, a.r0, a.c0), t, sizeof t); puts(t); }
        else if (!strcmp(op, "replace")) {      /* replace A1:C9 WHAT [WITH]: each cell's places, one step */
            int n = 0, bad = 0;
            area(a1, &a);
            char *w = strchr(rest, ' '), *to = w ? strchr(w + 1, ' ') : 0;
            if (to) *to++ = 0;
            bk_begin(B, "replace");
            for (int y = a.r0; w && y <= a.r1; y++) for (int x = a.c0; x <= a.c1; x++) { int k = bk_replace(B, a.sh, y, x, w + 1, to); if (k < 0) bad++; else n += k; }
            r = bk_end(B);
            printf("replaced %d, %d refused%s\n", n, bad, r ? ", error" : "");
        }
        else if (!strcmp(op, "series")) {       /* series A1:A9 [right] */
            area(a1, &a);
            bk_begin(B, "series");
            int n = bk_series(B, &a, a2[0] == 'r');
            printf("series %d%s\n", n, bk_end(B) ? ", error" : "");
        }
        else if (!strcmp(op, "undo")) { const char *w = bk_undo(B); puts(w ? w : "nothing"); }
        else if (!strcmp(op, "redo")) { const char *w = bk_redo(B); puts(w ? w : "nothing"); }
        else if (!strcmp(op, "rows") || !strcmp(op, "cols")) {
            bk_begin(B, name);
            bk_lines(B, 0, op[0] == 'c', atoi(a1), atoi(a2));
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "clear")) { area(a1, &a); bk_begin(B, name); bk_clear(B, &a); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "copy") || !strcmp(op, "move")) {
            area(a1, &a);
            area(a2, &d);
            bk_begin(B, name);
            if (op[0] == 'c') bk_copy(B, B, &a, d.sh, d.r0, d.c0, d.r1 - d.r0 + 1, d.c1 - d.c0 + 1);
            else bk_move(B, &a, d.sh, d.r0, d.c0);
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "sort") || !strcmp(op, "sortdown")) {      /* sort A1:C9 B1 */
            area(a1, &a);
            area(a2, &d);
            bk_begin(B, "sort");
            bk_sort(B, &a, d.c0, op[4] == 'd');
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "block")) {
            char u[16], v[16];
            area(a1, &a);
            bk_block(B, a.sh, a.r0, a.c0, &d);
            fx_refname(d.r0, d.c0, u);
            fx_refname(d.r1, d.c1, v);
            printf("%s:%s\n", u, v);
        } else if (!strcmp(op, "addsheet")) { bk_begin(B, name); bk_sheet_add(B, a1, a2[0] ? atoi(a2) : -1); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "delsheet")) { bk_begin(B, name); bk_sheet_del(B, atoi(a1)); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "rename")) { bk_begin(B, name); bk_rename(B, atoi(a1), a2); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "point")) B->point = a1[0];
        else if (!strcmp(op, "fmt")) {  /* fmt A1 CODE */
            area(a1, &a);
            struct style s = { 0, 0, 0, 0, 0 };
            s.fmt = (u16)bk_mkfmt(B, strchr(rest, ' ') + 1);
            bk_begin(B, name);
            bk_style(B, a.sh, a.r0, a.c0, bk_mkstyle(B, &s));
            bk_end(B);
        } else if (!strcmp(op, "look")) {       /* look A1:B2 FLAGS ALIGN FG BG FORMAT: the cells' looks */
            unsigned fl, al, fg, bg;
            char code[100] = "General";
            sscanf(rest, "%511s %u %u %x %x %99[^\n]", a1, &fl, &al, &fg, &bg, code);
            area(a1, &a);
            struct style s = { (u16)bk_mkfmt(B, code), (u8)al, (u8)fl, fg, bg };
            int n = bk_mkstyle(B, &s);
            bk_begin(B, op);
            for (int c = a.c0; c <= a.c1; c++) for (int q = a.r0; q <= a.r1; q++) bk_style(B, a.sh, q, c, n);
            bk_end(B);
        } else if (!strcmp(op, "high")) { bk_begin(B, name); bk_rowh(B, 0, atoi(a1) - 1, atoi(a2)); bk_end(B); }     /* high ROW LINES */
        else if (!strcmp(op, "merge") || !strcmp(op, "apart")) { area(a1, &a); bk_begin(B, name); r = bk_merge(B, &a, op[0] == 'm'); if (r) { B->err = 0; printf("error %d\n", r); } bk_end(B); }
        else if (!strcmp(op, "merged")) {       /* merged SHEET: the cells that are one */
            const struct sheet *h = B->sh[atoi(a1)];
            for (int i = 0; i < h->nmg; i++) { char u[16], v[16]; fx_refname(h->mg[i][0], h->mg[i][1], u); fx_refname(h->mg[i][2], h->mg[i][3], v); printf("%s%s:%s", i ? " " : "", u, v); }
            puts(h->nmg ? "" : "none");
        } else if (!strcmp(op, "storm")) storm(atoi(a1), atoi(a2));
        else if (!strcmp(op, "heights")) {      /* heights SHEET: the ones set by hand */
            const struct sheet *h = B->sh[atoi(a1)];
            int any = 0;
            for (int i = 0; i < h->nrowh; i++) if (bk_hand(h, i)) printf("%s%d:%d", any++ ? " " : "", i + 1, bk_hand(h, i));
            puts(any ? "" : "none");
        } else if (!strcmp(op, "wrap")) {       /* wrap A1 LETTERS: the cell's lines, between bars */
            int show, n;
            area(a1, &a);
            const struct cell *k = bk_cell(B, a.sh, a.r0, a.c0);
            for (int i = 0; i < k->v.len; i += n) { n = bk_wrap(six, 0, 0, k->v.s + i, k->v.len - i, atoi(a2), &show); printf("%.*s|", show, k->v.s + i); if (n < 1) break; }
            puts("");
        } else if (!strcmp(op, "breaks")) {     /* breaks A1: a ~ in its text is a new line */
            area(a1, &a);
            struct cell *k = bk_cell(B, a.sh, a.r0, a.c0);
            for (char *p = (char *)k->v.s; *p; p++) if (*p == '~') *p = '\n';
        } else if (!strcmp(op, "width")) { bk_begin(B, op); bk_colw(B, 0, atoi(a1), atoi(a2)); bk_end(B); }
        else if (!strcmp(op, "all")) all();
        else if (!strcmp(op, "wksteps")) { printf("%u\n", wk_steps); wk_steps = 0; }
        else if (!strcmp(op, "evals")) { printf("%u %d\n", B->evals, touched); B->evals = 0; touched = 0; }
        else if (!strcmp(op, "nofunctions")) fx_load = 0;
        else if (!strcmp(op, "recalc")) { bk_recalc_all(B, 0); }
        else if (!strcmp(op, "save")) { u8 *p; int n = bk_pack(B, &p); r = n < 0 ? n : iff_save(a1, p, (unsigned)n); if (r) printf("error %d\n", r); else free(p); }
        else if (!strcmp(op, "load")) {
            unsigned n;
            char *p = slurp(a1, &n);
            struct book *b = bk_unpack((u8 *)p, n);
            free(p);
            if (b) { bk_free(B); hold(b); } else puts(bk_why);
        } else if (!strcmp(op, "read") || !strcmp(op, "write")) {        /* another program's file */
            r = other(a1, op[0] == 'w');
            printf("%s %d %s|%s|%d %d\n", op, r, job.why, job.words, job.nformula, job.calc);
            if (op[0] == 'r' && !r) { bk_free(B); hold(job.b); if (job.calc) bk_recalc_all(B, 0); }
        } else if (!strcmp(op, "looks")) {      /* looks A1: what the cell looks like; widths, panes */
            area(a1, &a);
            const struct cell *k = bk_cell(B, a.sh, a.r0, a.c0);
            const struct style *s = &B->style[k ? k->style : 0];
            printf("%d %d %x %x %s\n", s->flags, s->align, s->fg, s->bg, B->fmt[s->fmt]);
        } else if (!strcmp(op, "view")) {
            const struct sheet *h = B->sh[atoi(a1)];
            printf("%d %d %d %d", h->fr, h->fc, h->cr, h->cc);
            for (int i = 0; i < h->ncolw; i++) printf(" %s%d", bk_chid(h, i) ? "-" : "", h->colw[i] & ~CW_HID);
            puts("");
        } else if (!strcmp(op, "freeze")) { B->sh[0]->fr = atoi(a1); B->sh[0]->fc = atoi(a2); }
        else if (!strcmp(op, "csv")) {
            unsigned n;
            char *p = slurp(a1, &n);
            bk_free(B);
            hold(bk_new());
            r = csv_read(B, 0, p, n, (char)csv_guess(p, n));
            printf("csv %d\n", r);
            free(p);
        } else if (!strcmp(op, "csvout")) { char *p; int n = csv_write(B, 0, a1[0] ? a1[0] : ',', &p); if (n >= 0) fwrite(p, 1, (size_t)n, stdout); free(p); }
        else if (!strcmp(op, "hide") || !strcmp(op, "unhide")) { area(a1, &a); area(a2, &d); bk_begin(B, name); bk_hide(B, a.sh, a.r0, d.r0, op[0] == 'h'); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "hidecols") || !strcmp(op, "showcols")) { area(a1, &a); area(a2, &d); bk_begin(B, name); r = bk_hidecols(B, a.sh, a.c0, d.c0, op[0] == 'h'); if (r) printf("error %d\n", r); if ((r = bk_end(B))) printf("error %d\n", r); }
        else if (!strcmp(op, "autofilter")) {   /* autofilter A1:C9: its area as it is taken */
            char u[16], v[16];
            area(a1, &a);
            struct filter *f = calloc(1, sizeof *f);
            bk_begin(B, name);
            if (!bk_filter_area(B, &a, &d)) { free(f); puts("nothing"); }
            else { f->r0 = d.r0; f->c0 = d.c0; f->r1 = d.r1; f->c1 = d.c1; bk_filter(B, a.sh, f); fx_refname(d.r0, d.c0, u); fx_refname(d.r1, d.c1, v); printf("%s:%s\n", u, v); }
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "page")) {        /* page SHEET A1:C9|- FIRST-LAST|- MM FLAGS: how it is printed */
            struct pageset p = { 0, 0, -1, -1, 0, -1, 15, 0 };
            char u[40] = "-", v[40] = "-";
            int mm = 15, fl = 0;
            sscanf(rest, "%*s %39s %39s %d %d", u, v, &mm, &fl);
            if (u[0] != '-') { area(u, &a); p.r0 = a.r0; p.c0 = a.c0; p.r1 = a.r1; p.c1 = a.c1; }
            if (v[0] != '-') { sscanf(v, "%d-%d", &p.h0, &p.h1); p.h0--; p.h1--; }
            p.mm = (u8)mm;
            p.flags = (u8)fl;
            bk_begin(B, name);
            bk_page(B, atoi(a1), &p);
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "rule")) {       /* rule A1:C9 FG BG [CONDITION] */
            unsigned fg = 0, bg = 0;
            int k = 0;
            area(a1, &a);
            sscanf(rest, "%*s %x %x %n", &fg, &bg, &k);
            bk_begin(B, name);
            bk_rule(B, &a, k ? rest + k : "", fg, bg);
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "rules")) {
            const struct crules *k = B->sh[atoi(a1)]->rules;
            for (int i = 0; k && i < k->n; i++) {
                char u[16], v[16];
                fx_refname(k->v[i].a.r0, k->v[i].a.c0, u);
                fx_refname(k->v[i].a.r1, k->v[i].a.c1, v);
                printf("%s%s:%s %s %x %x", i ? ", " : "", u, v, k->v[i].t, k->v[i].fg, k->v[i].bg);
            }
            puts(k ? "" : "none");
        } else if (!strcmp(op, "seen")) {       /* the colours a cell is drawn with */
            struct style w;
            area(a1, &a);
            const struct style *s = bk_look(B, a.sh, a.r0, a.c0, bk_cell(B, a.sh, a.r0, a.c0), &w);
            printf("%x %x\n", s->fg, s->bg);
        } else if (!strcmp(op, "name")) {       /* name 1!A1:C9 [TEXT] */
            area(a1, &a);
            bk_begin(B, name);
            bk_name(B, &a, a2[0] ? a2 : 0);
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "names")) {
            for (int i = 0; i < B->nnm; i++) {
                char u[16], v[16];
                fx_refname(B->nm[i].a.r0, B->nm[i].a.c0, u);
                fx_refname(B->nm[i].a.r1, B->nm[i].a.c1, v);
                printf("%s%s %d!%s:%s", i ? ", " : "", B->nm[i].s, B->nm[i].a.sh, u, v);
            }
            puts(B->nnm ? "" : "none");
        } else if (!strcmp(op, "pages")) {
            const struct pageset *p = B->sh[atoi(a1)]->pr;
            char u[16] = "-", v[16] = "-";
            if (!p) { puts("usual"); continue; }
            if (p->r1 >= 0) { fx_refname(p->r0, p->c0, u); fx_refname(p->r1, p->c1, v); }
            printf("%s:%s %d-%d %d %d\n", u, v, p->h0 + 1, p->h1 + 1, p->mm, p->flags);
        } else if (!strcmp(op, "unfilter")) { bk_begin(B, name); bk_filter(B, atoi(a1), 0); bk_end(B); }
        else if (!strcmp(op, "filter")) {       /* filter SHEET COLUMN list|and|or|top|bottom|toppct|bottompct|clear [text|text...] */
            int sh = atoi(a1), n = 0;
            char *p = strchr(rest, ' '), *q;
            const char *t[64];
            static const char *const kinds[] = { "list", "and", "or", "top", "bottom", "toppct", "bottompct", "clear" };
            strcat(a2, "1");
            area(a2, &a);
            p = p ? strchr(p + 1, ' ') : 0;
            if (!p || !B->sh[sh]->flt) { puts("what filter?"); continue; }
            q = strchr(++p, ' ');
            if (q) *q++ = 0;
            int k = 0;
            while (k < 7 && strcmp(kinds[k], p)) k++;
            for (; q && n < 64; n++) { t[n] = q; if (*q == '@') *q = 1; if ((q = strchr(q, '|'))) *q++ = 0; }
            struct filter *f = fl_dup(B->sh[sh]->flt, a.c0);
            if (k < 7) {
                struct fcol *c = k < 3 ? fl_new(a.c0, k ? FK_COND : FK_LIST, t, n) : fl_new(a.c0, FK_TOP, 0, atoi(t[0]));
                c->both = k == 1;
                c->top = (u8)(k < 3 ? 0 : (k == 4 || k == 6 ? FT_BOTTOM : 0) | (k > 4 ? FT_PERCENT : 0));
                c->next = f->col;
                f->col = c;
            }
            bk_begin(B, name);
            bk_filter(B, sh, f);
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "hidden")) {     /* the sheet's hidden rows, its filter */
            const struct sheet *h = B->sh[atoi(a1)];
            char u[16], v[16];
            for (int i = 0; i < h->nhid; i++) if (bk_ishid(h, i)) printf("%d ", i + 1);
            printf("|");
            if (h->flt) { fx_refname(h->flt->r0, h->flt->c0, u); fx_refname(h->flt->r1, h->flt->c1, v); printf(" %s:%s", u, v); }
            for (const struct fcol *c = h->flt ? h->flt->col : 0; c; c = c->next) {
                fx_colname(c->col, u);
                printf(" %s %s", u, c->kind == FK_LIST ? "list" : c->kind == FK_COND ? c->both ? "and" : "or" : c->top == 1 ? "bottom" : c->top == 2 ? "toppct" : c->top == 3 ? "bottompct" : "top");
                if (c->kind == FK_TOP) printf(" %d", c->n);
                const char *q = c->t;
                for (int i = 0; c->kind != FK_TOP && i < c->n; i++, q += strlen(q) + 1) printf("%s%s%s", i ? "|" : " ", *q == 1 ? "@" : "", q + (*q == 1));
            }
            puts("");
        }
        else if (!strcmp(op, "chart")) {        /* chart A1:D9 F2:K20 KIND FLAGS WAY [title] */
            int kind = 1, fl = 0, way = -1, at = 0;
            sscanf(rest, "%*s %*s %d %d %d %n", &kind, &fl, &way, &at);
            area(a1, &a);
            area(a2, &d);
            struct chart *c = ch_make(B, &a, &d, kind, fl, at ? rest + at : "", &way);
            if (!c) { puts("no numbers"); continue; }
            bk_begin(B, name);
            printf("chart %d, %d series, way %d\n", bk_chart(B, d.sh, -1, c), c->nser, way);
            if ((r = bk_end(B))) printf("error %d\n", r);
        } else if (!strcmp(op, "unchart")) { bk_begin(B, name); bk_chart(B, atoi(a1), atoi(a2), 0); bk_end(B); }
        else if (!strcmp(op, "movechart")) {    /* movechart SHEET!N A1:B2 */
            int sh = atoi(a1), n = atoi(strchr(a1, '!') + 1);
            area(a2, &d);
            d.sh = sh;
            bk_begin(B, name);
            bk_chart(B, sh, n, ch_moved(B->sh[sh]->ch[n], &d));
            bk_end(B);
        } else if (!strcmp(op, "charts")) {     /* every chart: its kind, flags, title, place, series */
            for (int s = 0; s < B->nsh; s++)
                for (int i = 0; i < B->sh[s]->nch; i++) {
                    const struct chart *c = B->sh[s]->ch[i];
                    if (!c) continue;
                    printf("%d!%d %d %d '%s'", s, i, c->kind, c->flags, ch_title(c));
                    for (const u8 *p = ch_code(c), *e = p + c->len; p < e; p += fx_toklen(p)) {
                        if (p[0] == OP_MISS || fx_text(B, p, fx_toklen(p), t, sizeof t) < 0) strcpy(t, "-");
                        printf(" %s", t);
                    }
                    puts("");
                }
        } else if (!strcmp(op, "drawall")) {   /* every chart there is, on a light screen and on 4 pens */
            for (int s = 0; s < B->nsh; s++) for (int i = 0; i < B->sh[s]->nch; i++) if (B->sh[s]->ch[i]) { run_draw(B, s, i, 300, 180, 0, a1); run_draw(B, s, i, 120, 90, 4, a1); }
        } else if (!strcmp(op, "draw")) {       /* draw SHEET!N W H MODE FILE */
            int w = 0, h = 0, m = 0;
            char f[300] = "";
            sscanf(rest, "%*s %d %d %d %299s", &w, &h, &m, f);
            run_draw(B, atoi(a1), atoi(strchr(a1, '!') + 1), w, h, m, f);
        }
        else if (!strcmp(op, "tsv")) { area(a1, &a); char *p; int n = bk_tsv(B, &a, &p); if (n >= 0) { fwrite(p, 1, (size_t)n, stdout); puts(""); } free(p); }
        else printf("what? %s\n", op);
    }
    bk_free(B);
    return 0;
}
static int run_check(const char *f)     /* damaged documents: read, computed, written again; none may crash */
{
    unsigned n;
    char *p = slurp(f, &n);
    struct book *b = p ? bk_unpack((u8 *)p, n) : 0;
    free(p);
    if (!b) { puts(bk_why); return 0; }
    hold(b);
    bk_recalc_all(b, 0);
    u8 *q;
    if (bk_pack(b, &q) >= 0) free(q);
    bk_free(b);
    puts("read");
    return 0;
}
static int run_print(const char *in, const char *out, int land)
{
    unsigned n;
    char *p = slurp(in, &n);
    hold(bk_unpack((u8 *)p, n));
    free(p);
    if (!B) return 1;
    pdf_fn office_pdf_start(void);
    struct pdfjob j = { out, "budget.zsheet - Sheet1", 0, land, 42520, 1, 0, 0, office_chart_start()->draw };
    int r = office_pdf_start()(B, &j);
    printf("print %d, %d pages\n", r, j.pages);
    bk_free(B);
    return 0;
}
static int run_saved(void)
{                                   /* "changed since saved": saved, one step undone, another made: changed (2026-12-29) */
    struct book *b = bk_new();
    int ok2 = b != 0;
#define STEP(t) (bk_begin(b, "x"), bk_input(b, 0, 0, 0, t), bk_end(b))
    if (b) {
        hold(b);
        if (!b->nsh) bk_sheet_add(b, "S", -1);
        STEP("1");
        STEP("2");
        b->saved = b->edits;
        bk_undo(b);
        ok2 &= b->edits != b->saved;
        bk_redo(b);
        ok2 &= b->edits == b->saved;
        bk_undo(b);
        STEP("3");
        ok2 &= b->edits != b->saved;
        bk_undo(b);
        ok2 &= b->edits != b->saved;
        bk_free(b);
    }
    printf("saved state %s\n", ok2 ? "ok" : "WRONG");
    return 0;
}
static int run_fuzz(const char *f, int rounds, int seed)        /* mutated copies of a document, in one process */
{
    unsigned n;
    char *p = slurp(f, &n), *m = malloc(n);
    int ok = 0;
    rs = (unsigned)seed * 2654435761u + 1;
    if (!p || !n) return 1;
    for (int i = 0; i < rounds; i++) {
        memcpy(m, p, n);
        unsigned len = n;
        for (unsigned k = 1 + rn() % 6; k; k--) {
            unsigned at = rn() % n;
            switch (rn() % 4) {
            case 0: m[at] = (char)rn(); break;
            case 1: m[at] ^= (char)(1u << (rn() & 7)); break;
            case 2: m[at] = (char)(rn() & 1 ? 0xFF : 0); break;
            case 3: if (!(rn() & 7)) len = at; break;
            }
        }
        struct book *b = bk_unpack((u8 *)m, len);
        if (!b) continue;
        ok++;
        hold(b);
        bk_recalc_all(b, 0);
        bk_begin(b, "x");
        bk_lines(b, 0, (int)(rn() & 1), (int)(rn() % 20), (int)(rn() % 7) - 3);
        bk_end(b);
        bk_undo(b);
        bk_free(b);
    }
    printf("%d of %d read\n", ok, rounds);
    free(p);
    free(m);
    return 0;
}
/* damaged zip files: bytes changed anywhere, or (in the packed XML) the document unpacked, changed, packed again by the test */
static int run_zfuzz(const char *f, int rounds, int seed, const char *tmp)
{
    unsigned n;
    char *p = slurp(f, &n), *m = malloc(n + 1);
    int ok = 0;
    rs = (unsigned)seed * 2654435761u + 1;
    if (!p || !n) return 1;
    for (int i = 0; i < rounds; i++) {
        memcpy(m, p, n);
        unsigned len = n;
        for (unsigned k = 1 + rn() % 5; k; k--) {
            unsigned at = rn() % n;
            switch (rn() % 4) {
            case 0: m[at] = (char)rn(); break;
            case 1: m[at] ^= (char)(1u << (rn() & 7)); break;
            case 2: m[at] = (char)(rn() & 1 ? 0xFF : 0); break;
            case 3: if (!(rn() & 7)) len = at; break;
            }
        }
        FILE *o = fopen(tmp, "wb");
        fwrite(m, 1, len, o);
        fclose(o);
        if (other(tmp, 0)) continue;
        ok++;
        hold(job.b);
        bk_recalc_all(B, 0);
        bk_free(B);
    }
    printf("%d of %d read\n", ok, rounds);
    free(p);
    free(m);
    return 0;
}
static int run_formulas(int rounds, int seed)   /* random formula texts: compiled, their text compiled again: the same code */
{
    static const char *const bits[] = { "SUM(", "IF(", "IFERROR(", "ROUND(", "A1", "$B$2", "C3:D9", "A:A", "2:4", "1", "2.5", "0.125", "1E5", "\"x\"",
        "\"a\"\"b\"", "+", "-", "*", "/", "^", "&", "=", "<>", "<=", ">", "%", "(", ")", ")", ")", ",", ",", ";", "TRUE", "#N/A", "Sheet1!A1",
        "'My sheet'!B2:C3", "NOFUN(", "name", " ", "$A1", "B$7", "MAX(", "LEFT(", "NOW()", "#REF!", "!", "$", "{", "1:", "'",
        "SUMPRODUCT(", "SUMPRODUCT(", "{1,2;3,4}", "{\"a\",-1.5,TRUE,#N/A}", "{1;2;3}", "COUNTIF(", "INDEX(", "ROW(", "-", "*", ")" };
    static u8 c1[FX_CODE], c2[FX_CODE];
    static char t[40000], u[40000];
    int good = 0, wrong = 0;
    rs = (unsigned)seed * 2654435761u + 1;
    hold(bk_new());
    bk_sheet_add(B, "My sheet", -1);
    for (int i = 0; i < rounds; i++) {
        int k = 0, vol;
        t[0] = 0;
        for (int j = 1 + (int)(rn() % 14); j; j--) k += sprintf(t + k, "%s", bits[rn() % (sizeof bits / sizeof *bits)]);
        int n = fx_compile(B, t, c1, sizeof c1, &vol);
        if (n < 0) continue;
        good++;
        if (fx_check(c1, n, B->nsh)) { printf("check refuses %s\n", t); wrong++; continue; }
        if (fx_text(B, c1, n, u, sizeof u) < 0) { printf("no text for %s\n", t); wrong++; continue; }
        int m = fx_compile(B, u, c2, sizeof c2, &vol);
        if (m != n || memcmp(c1, c2, (size_t)n)) { printf("not the same: %s -> %s\n", t, u); wrong++; }
        bk_begin(B, "x");
        bk_set(B, 0, 20 + (int)(rn() % 5), (int)(rn() % 5), 0, c1, n, 0);
        bk_end(B);
    }
    /* any bytes at all: refused, or run without harm */
    int ran = 0;
    for (int i = 0; i < rounds * 4; i++) {
        int n = 1 + (int)(rn() % 40);
        for (int j = 0; j < n; j++) c1[j] = (u8)(rn() % 3 ? rn() % (OP_END + 2) : rn());
        if (fx_check(c1, n, B->nsh)) continue;
        ran++;
        struct fxctx x = { B, 0, 5, 5, 0, 0, 0, 0 };
        struct val v;
        fx_eval(&x, c1, n, &v);
        fx_text(B, c1, n, u, sizeof u);
        fx_tmp_reset(B);
    }
    printf("%d formulas, %d wrong; %d random codes run\n", good, wrong, ran);
    bk_free(B);
    return 0;
}
static int fout(void *f, const void *p, unsigned n) { return fwrite(p, 1, n, f) == n ? 0 : -EIO; }
static int run_pdf(const char *out, const char *ttf, const char *ttf2)  /* three pages, two fonts */
{
    unsigned n, m;
    char *f1 = slurp(ttf, &n), *f2 = slurp(ttf2, &m);
    FILE *f = fopen(out, "wb");
    struct pdfw *p = pw_new(fout, f, "Prov \xc3\xa5\xc3\xa4\xc3\xb6");
    int a = pw_font(p, (u8 *)f1, n, "Go"), b = pw_font(p, (u8 *)f2, m, "Go Mono");
    for (int i = 0; i < 3; i++) {
        char t[80];
        pw_page(p, PW_A4_W, PW_A4_H);
        pw_fill(p, 50000, 50000, 200000, 30000, 0xD7E3F7);
        snprintf(t, sizeof t, "Sida %d: r\xc3\xa4ksm\xc3\xb6rg\xc3\xa5s (\\)", i + 1);
        pw_text(p, a, 20000, 60000, 72000, 0, t, (int)strlen(t));
        pw_clip(p, 50000, 100000, 100000, 20000);
        pw_text(p, b, 10000, 60000, 112000, 0xC00000, "-1234.50 cut off at the right", 29);
        pw_unclip(p);
        pw_fill(p, 60000, 74000, pw_textw(p, a, 20000, t, (int)strlen(t)), 500, 0);
    }
    int np = pw_pages(p);
    printf("%d pages, end %d\n", np, pw_end(p));
    fclose(f);
    free(f1);
    free(f2);
    return 0;
}
/* the XML reader: a document's outline, the same in pieces of any size; then damaged copies of it */
static struct sb outline, words;
static void x_words(void) { if (words.n) { sb_puts(&outline, "'"); sb_put(&outline, words.p, words.n); sb_puts(&outline, "'"); words.n = 0; } }
static void x_open(struct xml *x, const char *el)
{
    x_words();
    sb_puts(&outline, "<");
    sb_puts(&outline, el);
    for (int i = 0; i < x->na; i++) { sb_puts(&outline, " "); sb_put(&outline, x->at[i].name, x->at[i].n); sb_puts(&outline, "="); sb_puts(&outline, x->a.p + x->at[i].at); }
    sb_puts(&outline, ">");
    x->to = &words;
    if (!strcmp(el, "skip")) x->skip = x->depth;
}
static void x_close(struct xml *x, const char *el) { (void)x; x_words(); sb_puts(&outline, "</"); sb_puts(&outline, el); sb_puts(&outline, ">"); }
static int outline_of(const char *p, unsigned n, unsigned piece)
{
    static struct xml x;
    sb_zero(&outline);
    words.n = 0;
    x.open = x_open;
    x.close = x_close;
    zx_begin(&x);
    int go = 1;
    for (unsigned k = 0; k < n && go; k += piece) {
        unsigned m = n - k < piece ? n - k : piece;
        char *c = malloc(m);            /* (its own memory: a byte past it is seen) */
        memcpy(c, p + k, m);
        go = zx_feed(&x, c, (int)m);
        free(c);
    }
    return zx_end(&x) ? x.err ? x.err : 1 : x.err;
}
static int run_xml(const char *f, int rounds)
{
    unsigned n;
    char *p = slurp(f, &n), *m = malloc(n + 1);
    int r = outline_of(p, n, n), odd = 0;
    puts(outline.p);
    printf("%d\n", r);
    char *all = strdup(outline.p);
    for (unsigned k = 1; k < 40; k++) if (outline_of(p, n, k) != r || (!r && strcmp(outline.p, all))) odd++;
    printf("%d pieces odd\n", odd);
    for (int i = 0; i < rounds; i++) {
        memcpy(m, p, n);
        for (int k = 1 + (int)(rn() % 4); k; k--) m[rn() % n] = (char)(rn() % 3 ? (unsigned char)"<>&/=\"' ;!["[rn() % 11] : rn());
        outline_of(m, n, 1 + rn() % n);
    }
    free(all);
    free(p);
    free(m);
    sb_free(&outline);
    sb_free(&words);
    return 0;
}
fx_part *office_functions_start(void);
int main(int argc, char **argv)
{
    fx_load = office_functions_start;
    if (argc > 1 && !strcmp(argv[1], "dec")) return run_dec();
    if (argc > 1 && !strcmp(argv[1], "sheet")) return run_sheet();
    if (argc > 2 && !strcmp(argv[1], "check")) return run_check(argv[2]);
    if (argc > 1 && !strcmp(argv[1], "saved")) return run_saved();
    if (argc > 4 && !strcmp(argv[1], "fuzz")) return run_fuzz(argv[2], atoi(argv[3]), atoi(argv[4]));
    if (argc > 5 && !strcmp(argv[1], "zfuzz")) return run_zfuzz(argv[2], atoi(argv[3]), atoi(argv[4]), argv[5]);
    if (argc > 3 && !strcmp(argv[1], "formulas")) return run_formulas(atoi(argv[2]), atoi(argv[3]));
    if (argc > 3 && !strcmp(argv[1], "xml")) return run_xml(argv[2], atoi(argv[3]));
    if (argc > 4 && !strcmp(argv[1], "print")) return run_print(argv[2], argv[3], atoi(argv[4]));
    if (argc > 4 && !strcmp(argv[1], "pdf")) return run_pdf(argv[2], argv[3], argv[4]);
    return 2;
}
