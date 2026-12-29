/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-sheet: Zenith's spreadsheet (DESIGN D127 6.1, docs/d127-office.md; docs/man/zenith-sheet.txt). The window
 * is made of the kit's classes: the tools, the formula's field, the sheet grid (zt_sheet), the sheets' names and a
 * status line; only the cells' contents are drawn here. The sheets, formulas and files are the office core's (fx.h). */
#include "libz.h"
#include "../zt/ztsheet.h"
#include "../keys.h"
#include "../ztools/zx.h"
#include "fx.h"
#include "iff.h"
#include "print.h"
#include "zdoc.h"
#include "filtui.h"
#include "chart.h"
#include "keep.h"
#include "../recent.h"
#include "../lib/zpart.h"
#include <stdarg.h>

#define ME "zenith-sheet"
static const char USAGE[] = "usage: zenith-sheet [-v] [-at X Y] [-size W H] [FILE]\n       zenith-sheet -K\n";
static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose) return;
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}

/* ================================================================ the state */
static struct book *B, *clip;           /* the document; what was copied last */
static int S;                           /* the sheet shown */
static struct sheet *H;                 /* B->sh[S] */
static struct area clip_a;              /* the copied area (its places in the sheet it came from) */
static int clip_cut;                    /* it is moved when pasted (its sheet: clip_a.sh) */
static unsigned clip_serial;
static char path[256];
static char ebuf[BK_EDITMAX];           /* the cursor's cell as text: the field and the cell edited in place share it */
static int editing, typed_in;           /* a cell is edited; begun by typing (the arrows then go to the next cell) */
static int pick_at = -1, pick_n;        /* the reference just picked with the pointer: its place in the text */
static int landscape;                   /* the PDF's pages lie on their side */
static int lines_on = 1, tools_on = -1, status_due = 1, want_sep;
static char left_out[700];              /* what of the opened file is not in the document: said again before it is written over */
static int busy;                        /* a file is read or written: the window is drawn, keys and clicks wait */
static unsigned key_t;                  /* (-v) when a key came: its time to the screen said */

static struct zt_win *win;
#define MORE 5
static struct zt_w *more[MORE];         /* the rest of a message longer than the bar, a line each */
static char more_t[MORE][200];
static struct zt_w *toolbar, *name_l, *form_f, *bar, *grid, *tabs, *stat_l;
static struct zt_sheet G;
static char name_t[24], stat_t[160], title[300];
static const char *tab_name[FX_SHEETS];

static unsigned usec(unsigned t) { return t < 4000000u ? t * 1000u / 709u : t / 709u * 1000u; }     /* the E-clock's ticks */
static void more_off(void)
{
    if (!more[0] || more[0]->flags & ZWF_HIDE) return;
    for (int i = 0; i < MORE; i++) more[i]->flags |= ZWF_HIDE;
    if (win) zt_relayout(win);
}
static void info(int kind, int ticks, const char *fmt, ...)
{
    static char m[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    more_off();
    zt_info(bar, kind, m, 0, 0, 0);
    if (ticks) zt_info_timeout(bar, ticks);
    say("bar %s", m);
}
/* a message of any length: as much as fits beside the buttons in the bar, the rest in lines below it */
static void info_long(int kind, const char *t, const char *const *b, int nb, zt_cb fn)
{
    int room = win->w - 8 * zt_th.unit, line = -1;
    char first[200] = "";
    for (int i = 0; i < nb; i++) { int w = zt_textw(ZF_BOLD, b[i], (int)strlen(b[i])) + 4 * zt_th.pad + zt_th.gap; room -= w < 18 * zt_th.unit ? 18 * zt_th.unit : w; }
    say("bar %s", t);
    for (int i = 0; i < MORE; i++) { more_t[i][0] = 0; more[i]->flags |= ZWF_HIDE; }
    while (*t && line < MORE) {
        if (line == MORE - 1) room -= zt_textw(ZF_UI, " ...", 4);
        int n = 0, cut = 0;
        while (t[n] && n < 190) {       /* whole words */
            int k = n + 1;
            while (t[k] && t[k] != ' ') k++;
            if (k > 190 || zt_textw(ZF_UI, t, k) > room) break;
            cut = n = k;
        }
        if (!cut) for (cut = 1; cut < 190 && t[cut] && zt_textw(ZF_UI, t, cut + 1) <= room; cut++) ;
        while (((u8)t[cut] & 0xC0) == 0x80) cut--;
        snprintf(line < 0 ? first : more_t[line], 200, "%.*s", cut, t);
        if (line >= 0) more[line]->flags &= (u8)~ZWF_HIDE;
        t += cut;
        while (*t == ' ') t++;
        line++;
        room = win->w - 8 * zt_th.unit;
    }
    if (*t) strcpy(more_t[MORE - 1] + (strlen(more_t[MORE - 1]) > 190 ? 190 : strlen(more_t[MORE - 1])), " ...");     /* (a very small window) */
    zt_info(bar, kind, first, b, nb, fn);
    zt_relayout(win);
}
static const char *why(int e) { return e == -ENOMEM ? "not enough memory" : zstrerror(e) ? zstrerror(e) : "failed"; }
static const char *base_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static int changed(void) { return B->edits != B->saved; }
static void show_title(void)
{
    static char t[300];
    snprintf(t, sizeof t, "%s%s - Sheet", changed() ? "*" : "", path[0] ? base_of(path) : "Untitled");
    if (!win || !strcmp(t, title)) return;
    strcpy(title, t);
    dpy_title(win->id, title);
}

/* ================================================================ the cells drawn */
static short latin[96];                 /* the widths of U+00A0-00FF in the UI font (asked once: the server is asked for them) */
static int latin_ok;
static int tw(int f, const char *s, int n)
{
    int w = 0;
    if (f != ZF_UI) return zt_textw(f, s, n);
    for (int i = 0; i < n; i++) {
        u8 c = (u8)s[i];
        if (c < 0x80) { w += zt_font[ZF_UI].adv[c]; continue; }
        if ((c == 0xC2 || c == 0xC3) && i + 1 < n) {
            int k = ((c & 3) << 6 | ((u8)s[i + 1] & 63)) - 0xA0;
            if (k < 0) k = 0;
            if (!latin_ok) { memset(latin, -1, sizeof latin); latin_ok = 1; }
            if (latin[k] < 0) latin[k] = (short)zt_textw(ZF_UI, s + i, 2);
            w += latin[k];
            i++;
            continue;
        }
        return w + zt_textw(ZF_UI, s + i, n - i);
    }
    return w;
}
static int col_w(struct zt_w *w, int c)
{
    (void)w;
    int u = bk_wide(H, c);
    return !u ? 0 : u * zt_font[ZF_UI].adv['0'] / 8 + 2 * zt_th.unit;
}
static int font_of(const struct style *s) { return s->flags & ST_BOLD ? ZF_BOLD : s->flags & ST_ITALIC ? ZF_ITALIC : ZF_UI; }
static int empty_text(const struct cell *k) { return !k || (k->v.t == VT_EMPTY && !k->f); }
static int free_at(int r, int c) { return empty_text(bk_cell(B, S, r, c)) && !(H->nmg && bk_merged(H, r, c)); }   /* a text beside it may go on into it */
static int left_text(const struct cell *k)      /* a text that may go on into the empty cells at its right */
{
    return k && k->v.t == VT_STR && k->v.len && B->style[k->style].align < 2 && !(B->style[k->style].flags & ST_WRAP);
}
/* the row last looked at: which cell's text reaches into (r, c): its column (-1 none), its right end in pixels from
 * the left edge of c. The grid asks from left to right: one look serves a row */
static struct { int r, c, src, end; } sp = { -1, 0, 0, 0 };
static void spill(int r, int c)
{
    if (sp.r == r && sp.c == c) return;
    int src = -1, end = 0, k = c - 1, w = 0;
    if (sp.r == r && sp.c == c - 1 && free_at(r, k)) {
        src = sp.src;
        end = src >= 0 ? sp.end - col_w(0, k) : 0;
    } else {
        for (; k >= 0 && k > c - 40; k--) {
            w += col_w(0, k);
            const struct cell *q = bk_cell(B, S, r, k);
            if (H->nmg && bk_merged(H, r, k)) break;
            if (empty_text(q)) continue;
            if (left_text(q)) { src = k; end = zt_th.unit + tw(font_of(&B->style[q->style]), q->v.s, q->v.len) - w; }
            break;
        }
    }
    if (end <= 0) src = -1;
    sp.r = r, sp.c = c, sp.src = src, sp.end = end;
}
static int joined(struct zt_w *w, int r, int c)
{
    (void)w;
    if (!empty_text(bk_cell(B, S, r, c))) return 0;
    spill(r, c);
    return sp.src >= 0;
}
static int tw_of(void *ctx, int flags, const char *s, int n) { (void)ctx; return tw(flags & ST_BOLD ? ZF_BOLD : flags & ST_ITALIC ? ZF_ITALIC : ZF_UI, s, n); }
static int fbut(int hh);
static int head_of(int r, int c) { const struct filter *f = H->flt; return f && r == f->r0 && c >= f->c0 && c <= f->c1; }      /* (a filter's button lies in it) */
/* ---- rows of several lines: how high one is is found when it is first drawn, and kept (RH_*) until it changes ---- */
static int wraps(const struct cell *k) { return k && k->v.t == VT_STR && B->style[k->style].flags & ST_WRAP; }
static int room_of(int r, int c)
{
    const int *m = H->nmg ? bk_merged(H, r, c) : 0;
    int v = col_w(0, c) - 1;
    for (int i = c + 1; m && i <= m[3]; i++) v += col_w(0, i);
    return v - 2 * zt_th.unit - (head_of(r, c) && v > 3 * fbut(G.rh - 1) ? fbut(G.rh - 1) + 1 : 0);
}
static int tall(struct zt_w *w, int r)
{
    int n = 1, show;
    (void)w;
    if (r < H->nrowh && H->rowh[r] && !(H->rowh[r] & RH_OLD)) return H->rowh[r] & RH_LINES;
    if (r >= G.urows) return 1;
    for (int c = 0; c < H->ncol && n < RH_MAX; c++) {
        const struct cell *k = bk_cell(B, S, r, c);
        if (!wraps(k)) continue;
        const int *a = H->nmg ? bk_merged(H, r, c) : 0;
        if (a && (a[0] != a[2] || a[1] != c)) continue;          /* (one of several rows has their room) */
        int m = 0, room = room_of(r, c), f = B->style[k->style].flags;
        if (room <= 0) continue;        /* (its column is not shown) */
        for (int i = 0; i < k->v.len && m < RH_MAX; m++) i += bk_wrap(tw_of, 0, f, k->v.s + i, k->v.len - i, room, &show);
        if (m > n) n = m;
    }
    bk_rawrowh(H, r, n);                /* (no memory: found again the next time) */
    return n;
}
static void tall_old(struct sheet *h, int r)    /* a row, or all of them (r < 0), to be found again */
{
    for (int i = r < 0 ? 0 : r; i < h->nrowh && (r < 0 || i == r); i++) if (h->rowh[i] && !(h->rowh[i] & RH_HAND)) h->rowh[i] |= RH_OLD;
}
static int light(unsigned c) { return (int)(2 * (c >> 16 & 255) + 5 * (c >> 8 & 255) + (c & 255)) / 8; }
/* a colour the document or a format names, made to be read on what lies behind it in any theme: too near it, it goes
 * half way to white or black */
static unsigned readable(unsigned fg, unsigned bg)
{
    int b = light(bg);
    for (int i = 0; i < 3 && light(fg) - b < 90 && b - light(fg) < 90; i++) fg = (fg >> 1 & 0x7F7F7F) + (b < 128 ? 0x808080 : 0);
    return fg;
}
/* the button of a filter in its headings: an arrow down, on the accent when its column has a condition */
static int fbut(int hh) { int b = hh - 2; return b > 11 * zt_th.unit ? 11 * zt_th.unit : b; }
static void filter_button(int id, int c, int x, int y, int ww, int hh)
{
    y += hh - (G.rh - 1);               /* (a high row: at its last line) */
    hh = G.rh - 1;
    int b = fbut(hh), on = fl_col(H->flt, c) != 0, n = (b / 2) | 1;
    x += ww - b - 1;
    y += (hh - b) / 2;
    zt_fill(id, x, y, b, b, zt_th.col[ZC_BORDER]);
    zt_fill(id, x + 1, y + 1, b - 2, b - 2, zt_th.col[on ? ZC_ACCENT : ZC_GROUP]);
    for (int k = 0; 2 * k < n; k++) zt_fill(id, x + (b - n) / 2 + k, y + (b - n / 2) / 2 + k, n - 2 * k, 1, zt_th.col[on ? ZC_ACCENT_TEXT : ZC_TEXT]);
}
static int draw_text(struct zt_w *w, int r, int c, int x, int y, int ww, int hh, int sel);
static int draw_cell(struct zt_w *w, int r, int c, int x, int y, int ww, int hh, int sel)
{
    if (!head_of(r, c)) return draw_text(w, r, c, x, y, ww, hh, sel);
    draw_text(w, r, c, x, y, ww, hh, sel);
    filter_button(w->win->id, c, x, y, ww, hh);
    return 0;
}
static int draw_text(struct zt_w *w, int r, int c, int x, int y, int ww, int hh, int sel)
{
    static char t[512];
    const struct cell *k = bk_cell(B, S, r, c);
    struct style as, qas;
    const struct style *s = bk_look(B, S, r, c, k, &as);
    int id = w->win->id, pad = zt_th.unit, f = font_of(s), round = s->flags;
    const int *m = H->nmg ? bk_merged(H, r, c) : 0;
    if (s->bg && !sel) zt_fill(id, x, y, ww, hh, s->bg & 0xFFFFFF);
    unsigned bg = s->bg ? s->bg & 0xFFFFFF : zt_th.col[ZC_FIELD], fg = sel ? zt_th.col[ZC_SELECT_TEXT] : s->fg ? readable(s->fg & 0xFFFFFF, bg) :
                  s->bg ? readable(zt_th.col[ZC_FIELD_TEXT], bg) : zt_th.col[ZC_FIELD_TEXT];
    if (m) {                            /* (the lines at its far edges are its last cells') */
        const struct cell *lo = bk_cell(B, S, m[2], c), *ri = bk_cell(B, S, r, m[3]);
        round = (round & ~(ST_LINE_B | ST_LINE_R)) | (B->style[lo ? lo->style : 0].flags & ST_LINE_B) | (B->style[ri ? ri->style : 0].flags & ST_LINE_R);
    }
    if (round & 0xF0) {                 /* lines around it */
        unsigned lc = zt_th.col[ZC_FIELD_TEXT];
        if (round & ST_LINE_T) zt_fill(id, x, y, ww, 1, lc);
        if (round & ST_LINE_B) zt_fill(id, x, y + hh - 1, ww, 1, lc);
        if (round & ST_LINE_L) zt_fill(id, x, y, 1, hh, lc);
        if (round & ST_LINE_R) zt_fill(id, x + ww - 1, y, 1, hh, lc);
    }
    int lines = (hh + 1 - G.rh) / (G.lh ? G.lh : 1) + 1, ty = y + hh - (G.rh - 1) + (G.rh - zt_font[ZF_UI].height) / 2;      /* texts stand at the row's foot */
    if (empty_text(k)) {                /* the rest of a long text at the left */
        if (m) return 0;
        spill(r, c);
        if (sp.src < 0) return 0;
        int src = sp.src, end = sp.end, tx = x;
        const struct cell *q = bk_cell(B, S, r, src);
        const struct style *qs = bk_look(B, S, r, src, q, &qas);
        for (int i = src; i < c; i++) tx -= col_w(w, i);
        zt_text(id, font_of(qs), tx + pad, ty, sel ? fg : qs->fg ? readable(qs->fg & 0xFFFFFF, bg) : fg,
                -1, q->v.s, q->v.len > 1000 ? 1000 : q->v.len);
        return end > ww + 1 && free_at(r, c + 1);
    }
    unsigned col = 0;
    int broken = wraps(k);
    if (head_of(r, c) && (s->align != 1 || broken) && ww > 3 * fbut(G.rh - 1)) ww -= fbut(G.rh - 1) + 1;        /* (beside the button) */
    int room = ww - 2 * pad, n;
    const char *p = t;
    if (broken) {                       /* its lines, as many as the row has */
        int m = 0, show, len = k->v.len;
        p = k->v.s;
        for (int i = 0; i < len && m < lines; m++) i += bk_wrap(tw_of, 0, s->flags, p + i, len - i, room, &show);
        ty -= (m - 1) * G.lh;
        for (int i = 0; m > 0; m--, ty += G.lh) {
            int took = bk_wrap(tw_of, 0, s->flags, p + i, len - i, room, &show), v = s->align > 1 || s->flags & ST_UNDER ? tw(f, p + i, show) : 0;
            int tx = x + pad + (v < room ? s->align == 3 ? room - v : s->align == 2 ? (room - v) / 2 : 0 : 0);
            if (show) zt_text(id, f, tx, ty, fg, -1, p + i, show);
            if (s->flags & ST_UNDER) zt_fill(id, tx, ty + G.lh - 1, v, 1, fg);
            i += took;
        }
        return 0;
    }
    if (k->v.t == VT_STR && B->style[k->style].fmt < FMT_N) {
        p = k->v.s;
        n = k->v.len > 1000 ? 1000 : k->v.len;
        for (int i = 0; i < n; i++) if (p[i] == '\n') { n = i; break; }
    } else n = bk_fit(B, k, tw_of, 0, room, t, sizeof t, &col);
    if (col && !sel && !s->fg) fg = readable(col & 0xFFFFFF, bg);
    int al = s->align ? s->align : k->v.t == VT_NUM ? 3 : k->v.t == VT_BOOL || k->v.t == VT_ERR ? 2 : 1, tx = x + pad, wide = 0;
    if (al != 1 || k->v.t == VT_STR) wide = tw(f, p, n);
    if (al == 3 && wide <= room) tx = x + ww - pad - wide;
    if (al == 2 && wide <= room) tx = x + (ww - wide) / 2;
    zt_text(id, f, tx, ty, fg, -1, p, n);
    if (s->flags & ST_UNDER) zt_fill(id, tx, ty + zt_font[ZF_UI].height - 1, wide ? wide : tw(f, p, n), 1, fg);
    return al == 1 && k->v.t == VT_STR && wide > room + pad && c + 1 < FX_COLS && free_at(r, c + 1);
}

/* ---- charts: they lie over the cells, drawn by a part that is there while the document has one ---- */
extern const unsigned long chartimp_n, chartimp_hash;
extern char *const chartimp_tab[];
static const struct chartpart *(*ch_start)(void);
static const struct chartpart *chp;
static int ch_tried;                            /* loading failed: said once */
static u8 ch_new_look[CH_SHEET];                /* cells of it changed */
static struct area chosen(void);
static void chart_step(const char *what, int i, struct chart *c);
static void chart_choose(int i);
static int chart_at(int i, int pane, int r[4]);
static struct chhost chh = { 0, 0, 0, -1, 0, chart_step, chart_choose, chart_at, chosen, col_w };
static int charts(void) { int n = 0; for (int i = 0; i < H->nch; i++) n += H->ch[i] != 0; return n; }
static int charts_need(void)                    /* the part loaded -> 1 */
{
    static const struct zpart_imports imp = { &chartimp_n, &chartimp_hash, chartimp_tab, 0 };
    const char *w;
    if (chp) return 1;
    if (ch_tried) return 0;
    ch_start = (const struct chartpart *(*)(void))zpart_load(CHART_PART, &imp, &w);
    if (!ch_start) { ch_tried = 1; info(ZTI_ERROR, 0, "No charts: " CHART_PART " %s", w); return 0; }
    chp = ch_start();
    say("the charts' part loaded");
    return 1;
}
/* the functions' part (d127-office.md 24): asked for by the engine in the middle of its work, so what went wrong is said later,
 * from the main loop */
extern const unsigned long functionsimp_n, functionsimp_hash;
extern char *const functionsimp_tab[];
static const char *fn_why;
static fx_part *functions_need(void)
{
    static const struct zpart_imports imp = { &functionsimp_n, &functionsimp_hash, functionsimp_tab, 0 };
    static u8 tried;
    if (tried) return 0;
    tried = 1;
    fx_part *(*start)(void) = (fx_part *(*)(void))zpart_load(FUNCTIONS_PART, &imp, &fn_why);
    if (!start) return 0;
    fn_why = 0;
    say("the functions' part loaded");
    return start();
}
static void functions_told(void)
{
    const char *w = fn_why;
    fn_why = 0;
    if (w) info(ZTI_ERROR, 0, "Some functions answer #NAME?: " FUNCTIONS_PART " %s (the package zenith-sheet brings it)", w);
}
static void charts_go(void)                     /* (from the main loop only: nothing of it runs) */
{
    if (!chp || chh.asked) return;
    for (int s = 0; s < B->nsh; s++) for (int i = 0; i < B->sh[s]->nch; i++) if (B->sh[s]->ch[i]) return;
    zpart_unload((void *)ch_start);
    chp = 0;
}
static int chart_at(int i, int pane, int r[4])  /* where chart i lies as a pane has it: x0 y0 x1 y1 -> 1 */
{
    struct area a;
    if (i < 0 || i >= H->nch || !H->ch[i] || !ch_place(H->ch[i], &a)) return 0;
    zt_sheet_at(grid, pane, a.r0, a.c0, &r[0], &r[1]);
    zt_sheet_at(grid, pane, a.r1 + 1, a.c1 + 1, &r[2], &r[3]);
    r[2]--;
    r[3]--;
    return r[2] > r[0] && r[3] > r[1];
}
static void over(struct zt_w *w, int pane, int x0, int y0, int x1, int y1)
{
    int r[4], id = w->win->id;
    for (int i = 0; i < H->nch; i++) {
        if (!chart_at(i, pane, r) || r[0] >= x1 || r[2] <= x0 || r[1] >= y1 || r[3] <= y0) continue;
        if (charts_need()) chp->screen(B, S, H->ch[i], id, r[0], r[1], r[2] - r[0], r[3] - r[1]);
        else zt_fill(id, r[0], r[1], r[2] - r[0], r[3] - r[1], zt_th.col[ZC_GROUP]);
        if (i != chh.sel) continue;
        unsigned c = zt_th.col[ZC_ACCENT];
        int g = CH_GRIP;
        zt_fill(id, r[0], r[1], r[2] - r[0], 2, c);
        zt_fill(id, r[0], r[3] - 2, r[2] - r[0], 2, c);
        zt_fill(id, r[0], r[1], 2, r[3] - r[1], c);
        zt_fill(id, r[2] - 2, r[1], 2, r[3] - r[1], c);
        zt_fill(id, r[2] - g, r[3] - g, g, g, c);       /* (dragged there: its size) */
    }
}
static void chart_redraw(int i)
{
    int r[4];
    for (int p = 0; p < 4; p++) {
        if ((!(p & 1) && !G.fc) || (!(p & 2) && !G.fr) || !chart_at(i, p, r)) continue;
        int x0 = r[0] < grid->x ? grid->x : r[0], y0 = r[1] < grid->y ? grid->y : r[1], x1 = grid->x + grid->w - zt_th.scrollbar - 1, y1 = grid->y + grid->h - zt_th.scrollbar - 1;
        if (r[2] < x1) x1 = r[2];
        if (r[3] < y1) y1 = r[3];
        if (x1 > x0 && y1 > y0) zt_draw_part(grid, x0, y0, x1 - x0, y1 - y0);
    }
}
static void chart_choose(int i)
{
    int was = chh.sel;
    if (i == was) return;
    chh.sel = i;
    chart_redraw(was);
    chart_redraw(i);
    if (i >= 0) say("chart %d chosen", i);
}
static void extent(void)                        /* how far the scroll bars go */
{
    bk_extent(B, S, &G.urows, &G.ucols);
    if (H->nch) bk_charts_extent(H, &G.urows, &G.ucols);
}

/* ---- what changed is drawn: the book tells every cell ---- */
#define NTOUCH 48
static struct { int r, c; } tq[NTOUCH];
static int ntq, tq_all;
static void touch(struct book *b, int sh, int r, int c)
{
    if (r >= 0 && H->nch && b == B) for (int i = 0; i < H->nch; i++) if (H->ch[i] && !ch_new_look[i]) ch_new_look[i] = (u8)ch_reads(H->ch[i], S, sh, r, c);
    if (sh < b->nsh) tall_old(b->sh[sh], r);
    if ((sh != S && r >= 0) || tq_all) return;
    if (r < 0 || ntq == NTOUCH) { tq_all = 1; return; }
    tq[ntq].r = r;
    tq[ntq++].c = c;
}
static void rows_shown(void)            /* (a step may have moved the sheet's bits) */
{
    G.hid = H->hid;
    G.nhid = H->nhid;
    G.mg = (const int (*)[4])H->mg;
    G.nmg = H->nmg;
    const int *m = bk_merged(H, G.cr, G.cc);
    if (m) {                            /* (the cursor is never under a cell) */
        if (G.ar == G.cr && G.ac == G.cc) { G.ar = m[0]; G.ac = m[1]; }
        G.cr = m[0]; G.cc = m[1];
    }
    G.over = H->nch ? over : 0;
    int any = 0;
    for (int i = 0; i < B->nstyle && !any; i++) any = B->style[i].flags & ST_WRAP;
    for (int i = 0; i < H->nrowh && !any; i++) any = H->rowh[i] & RH_HAND;
    if (!any != !G.tall) tq_all = 1;
    G.tall = any ? tall : 0;            /* (a document without them does not ask) */
}
static void redraw_touched(void)
{
    sp.r = -1;
    extent();
    rows_shown();
    for (int i = 0; i < ntq && G.tall && !tq_all; i++) {        /* a row that needs another height moves the ones below it */
        int r = tq[i].r, was = r < H->nrowh && H->rowh[r] ? H->rowh[r] & RH_LINES : 1;
        tq_all = tall(grid, r) != was;
    }
    if (tq_all) zt_draw(grid);
    else for (int i = 0; i < ntq; i++) {        /* with the empty cells its text may have covered, or covers now */
        int a = tq[i].c, e = a, r = tq[i].r;
        while (e + 1 < FX_COLS && e < a + 40 && empty_text(bk_cell(B, S, r, e + 1))) e++;
        while (a > 0 && a > tq[i].c - 40 && empty_text(bk_cell(B, S, r, a))) a--;
        const struct cell *k = bk_cell(B, S, r, a);
        if (!left_text(k)) a = tq[i].c;
        zt_sheet_cells(grid, r, a, r, e);
    }
    for (int i = 0; i < H->nch; i++) {
        if (ch_new_look[i] && !tq_all) chart_redraw(i);
        ch_new_look[i] = 0;
    }
    ntq = tq_all = 0;
    status_due = 1;
}

/* ================================================================ the cursor's cell: its name, its text */
static void label(struct zt_w *w, char *buf, int cap, const char *t)    /* drawn only when it says something new */
{
    if (!strcmp(buf, t)) return;
    snprintf(buf, (size_t)cap, "%s", t);
    zt_settext(w, buf);
}
/* the field as far as its text goes, or went: the rest of a wide field is most of what a key would draw */
static int field_all;                   /* the kit drew in it (the keys were there): how far is not known here */
static void field_draw(void)
{
    static int was;
    int w = form_f->top ? form_f->w : tw(ZF_UI, ebuf, form_f->len) + 4 * zt_th.unit + 4, m = w > was ? w : was;
    was = w;
    if (field_all || (win && win->focus == form_f)) { zt_draw(form_f); field_all = 0; }
    else zt_draw_part(form_f, form_f->x, form_f->y, m < form_f->w ? m : form_f->w, form_f->h);
}
static void field_show(void)
{
    form_f->len = (unsigned short)strlen(ebuf);
    form_f->cur = editing ? grid->cur : 0;
    if (!editing) form_f->top = 0;
    field_draw();
}
static void cell_show(void)
{
    char a[16], t[40];
    fx_refname(G.cr, G.cc, a);
    int nr = G.ar - G.cr, nc = G.ac - G.cc;
    nr = nr < 0 ? -nr : nr;
    nc = nc < 0 ? -nc : nc;
    struct area ar = { S, G.ar < G.cr ? G.ar : G.cr, G.ac < G.cc ? G.ac : G.cc, G.ar < G.cr ? G.cr : G.ar, G.ac < G.cc ? G.cc : G.ac };
    int named = B->nnm ? bk_name_at(B, &ar) : -1;
    if (named >= 0) snprintf(t, sizeof t, "%s", B->nm[named].s);
    else if (nr || nc) snprintf(t, sizeof t, "%s %dx%d", a, nr + 1, nc + 1);
    else snprintf(t, sizeof t, "%s", a);
    label(name_l, name_t, sizeof name_t, t);
    if (editing) return;
    const struct cell *k = bk_cell(B, S, G.cr, G.cc);
    if (empty_text(k) && !ebuf[0] && !form_f->len) return;
    bk_edit_text(B, k, ebuf, sizeof ebuf);
    field_show();
}
static void moved(struct zt_w *w)
{
    (void)w;
    cell_show();
    status_due = 1;
    if (verbose > 1) say("cursor %s", name_t);
}
static struct area chosen(void)
{
    struct area a = { S, 0, 0, 0, 0 };
    int v[4];
    zt_sheet_area(grid, v);
    a.r0 = v[0]; a.c0 = v[1]; a.r1 = v[2]; a.c1 = v[3];
    return a;
}
static struct area whole(void)          /* and when it is one cell that is one of several: all of those */
{
    struct area a = chosen();
    const int *m = a.r0 == a.r1 && a.c0 == a.c1 ? bk_merged(H, a.r0, a.c0) : 0;
    if (m) a.r1 = m[2], a.c1 = m[3];
    return a;
}
static void status(void)                /* the chosen cells' sum, mean and number */
{
    struct area a = chosen();
    int rows, cols, n = 0, any = 0;
    struct dec sum = dec_of(0);
    char x[160];
    status_due = 0;
    if (editing) {
        label(stat_l, stat_t, sizeof stat_t, ebuf[0] == '=' ? "Return: take it   Esc: leave it   click a cell: its name" : "Return: take it   Esc: leave it");
        return;
    }
    bk_extent(B, S, &rows, &cols);
    if (a.r0 != a.r1 || a.c0 != a.c1)
        for (int c = a.c0; c <= a.c1 && c < cols; c++)
            for (int r = a.r0; r <= a.r1 && r < rows && !bk_chid(H, c); r++) {
                const struct cell *k = bk_cell(B, S, r, c);
                if (!k) { r |= CHUNK - 1; continue; }
                if (bk_ishid(H, r)) continue;
                if (k->v.t != VT_EMPTY) any++;
                if (k->v.t == VT_NUM) { n++; dec_add(&sum, &k->v.d); }
            }
    if (n > 1) {
        struct dec m = sum, d = dec_of(n);
        char t[40], u[40];
        dec_div(&m, &d);
        dec_text(&sum, 12, B->point, t);
        dec_text(&m, 8, B->point, u);
        snprintf(x, sizeof x, "Sum %s   Average %s   Count %d", t, u, any);
    } else if (any > 1) snprintf(x, sizeof x, "Count %d", any);
    else if (H->flt && H->flt->col) {
        int all = H->flt->r1 - H->flt->r0;
        snprintf(x, sizeof x, "%d of %d rows shown", all - bk_nhid(H, H->flt->r0 + 1, H->flt->r1), all);
    }
    else {
        char e[40], l[16];
        fx_colname(cols ? cols - 1 : 0, l);
        if (cols) snprintf(e, sizeof e, "A1:%s%d", l, rows);
        else strcpy(e, "Empty");
        snprintf(x, sizeof x, "%s", e);
    }
    label(stat_l, stat_t, sizeof stat_t, x);
}
static void tabs_show(void)
{
    for (int i = 0; i < B->nsh; i++) tab_name[i] = B->sh[i]->name;
    tabs->nlab = B->nsh;
    tabs->value = S;
    if (win) zt_relayout(win);
}
static void keep_view(void)             /* the grid's place into the sheet */
{
    H->cr = G.cr; H->cc = G.cc; H->ar = G.ar; H->ac = G.ac; H->top = G.top; H->left = G.left; H->fr = G.fr; H->fc = G.fc;
}
static void sheet_show(int n)
{
    S = n < 0 ? 0 : n >= B->nsh ? B->nsh - 1 : n;
    H = B->sh[S];
    G.cr = H->cr; G.cc = H->cc; G.ar = H->ar; G.ac = H->ac; G.top = H->top; G.left = H->left; G.fr = H->fr; G.fc = H->fc;
    extent();
    chh.sel = -1;
    memset(ch_new_look, 0, sizeof ch_new_look);
    rows_shown();
    ntq = tq_all = 0;
    sp.r = -1;
    cell_show();
    tabs_show();
    zt_draw(grid);
    status_due = 1;
}

/* ================================================================ steps */
static int done(void)                   /* a step ends: what it changed drawn, its failure said */
{
    unsigned t0 = sys_hrtime(), n = B->evals;
    int e = bk_end(B);
    unsigned t = usec(sys_hrtime() - t0);
    if (B->evals != n) say("computed %u formulas in %u us", B->evals - n, t);
    redraw_touched();
    cell_show();
    show_title();
    if (e) info(ZTI_ERROR, 0, "Not all of it was done: %s", e == -ENOSPC ? "the last rows or columns are in use" : why(e));
    return e;
}
static int commit(void)                 /* the edited text taken -> 0: it is wrong and stays open */
{
    if (!editing) return 1;
    int had = !(bar->flags & ZWF_HIDE);
    bk_begin(B, "Typing");
    int e = bk_input(B, S, G.cr, G.cc, ebuf);
    if (e == -EINVAL) {
        bk_end(B);
        info(ZTI_ERROR, 0, "%s", fx_errtext);
        grid->cur = (unsigned short)(fx_errpos + 1 > grid->len ? grid->len : fx_errpos + 1);
        zt_sheet_edit(grid, ebuf, sizeof ebuf, 0);
        win->focus = grid;
        return 0;
    }
    editing = 0;
    zt_sheet_edit(grid, 0, 0, 0);
    done();
    if (had && bar->group == ZTI_ERROR && !e) zt_info(bar, 0, 0, 0, 0, 0);
    if (win->focus == form_f) win->focus = grid;
    if (verbose) {
        char a[16], v[80];
        const struct cell *k = bk_cell(B, S, G.cr, G.cc);
        fx_refname(G.cr, G.cc, a);
        bk_shown(B, k, v, sizeof v, 0);
        say("%s '%.80s' shows '%s'", a, ebuf, v);
    }
    return 1;
}
static void leave(void)                 /* Esc: the cell as it was */
{
    if (!editing) return;
    editing = 0;
    zt_sheet_edit(grid, 0, 0, 0);
    if (win->focus == form_f) win->focus = grid;
    if (!(bar->flags & ZWF_HIDE)) zt_info(bar, 0, 0, 0, 0, 0);
    cell_show();
    status_due = 1;
}
static void begin(int fresh)            /* fresh: a letter typed, the old text goes */
{
    if (editing) return;
    if (fresh) ebuf[0] = 0;
    editing = 1;
    typed_in = fresh;
    pick_at = -1;
    zt_sheet_edit(grid, ebuf, sizeof ebuf, 0);
    status_due = 1;
}
static void on_typed(struct zt_w *w)    /* the text edited in the cell: the field shows it too */
{
    (void)w;
    if (!editing) return;
    form_f->len = grid->len;
    form_f->cur = grid->cur;
    if (win->focus != form_f) field_draw();
}
static int on_ended(struct zt_w *w, int how) { (void)w; (void)how; return commit(); }
static void on_open(struct zt_w *w) { (void)w; begin(0); }
static int wants_ref(void)              /* a formula, and the cursor where a value is wanted */
{
    if (ebuf[0] != '=') return 0;
    int i = grid->cur;
    if (pick_at >= 0 && pick_at + pick_n == i) return 1;
    while (i > 1 && ebuf[i - 1] == ' ') i--;
    return i == 1 || strchr("=+-*/^&(,;<>:", ebuf[i - 1]) != 0;
}
static int pr0, pc0;                    /* where the picking began */
static void put_ref(int r, int c, int drag)
{
    char t[40];
    int n;
    if (!drag || pick_at < 0) { pr0 = r; pc0 = c; if (pick_at < 0 || pick_at + pick_n != grid->cur) { pick_at = grid->cur; pick_n = 0; } }
    int r0 = r < pr0 ? r : pr0, r1 = r < pr0 ? pr0 : r, c0 = c < pc0 ? c : pc0, c1 = c < pc0 ? pc0 : c;
    n = fx_refname(r0, c0, t);
    if (r0 != r1 || c0 != c1) { t[n++] = ':'; n += fx_refname(r1, c1, t + n); }
    int len = grid->len, was = pick_n;
    if (len - pick_n + n + 1 > (int)sizeof ebuf) return;
    memmove(ebuf + pick_at + n, ebuf + pick_at + pick_n, (size_t)(len - pick_at - pick_n + 1));
    memcpy(ebuf + pick_at, t, (size_t)n);
    pick_n = n;
    grid->len = (unsigned short)(len - was + n);
    grid->cur = (unsigned short)(pick_at + n);
    zt_sheet_edit(grid, 0, -1, 0);
}
static int on_pick(struct zt_w *w, int r, int c, int drag)
{
    (void)w;
    if (!editing || (!drag && !wants_ref())) return 0;
    put_ref(r, c, drag);
    return 1;
}
static void on_resize(struct zt_w *w, int c, int px)
{
    static int before = -1, col = -1;
    (void)w;
    int cw = zt_font[ZF_UI].adv['0'], pad = 2 * zt_th.unit, u;
    if (px == -1) {                     /* what fits the widest text */
        int rows, cols, most = 0;
        static char t[512];
        bk_extent(B, S, &rows, &cols);
        for (int r = 0; r < rows; r++) {
            const struct cell *k = bk_cell(B, S, r, c);
            if (!k) { r |= CHUNK - 1; continue; }
            if (k->v.t == VT_EMPTY || wraps(k) || (H->nmg && bk_merged(H, r, c))) continue;
            int n = bk_shown(B, k, t, sizeof t, 0), v = tw(font_of(&B->style[k->style]), t, n);
            if (v > most) most = v;
        }
        u = most ? ((most + zt_th.unit + 1) * 8 + cw - 1) / cw : BK_COLW;
        bk_begin(B, "Column width");
        bk_colw(B, S, c, u > 1200 ? 1200 : u);
        done();
        return;
    }
    if (!px) {                          /* let go: one step of the whole drag */
        if (col < 0) return;
        u = H->colw[col];
        H->colw[col] = (u16)before;
        bk_begin(B, "Column width");
        bk_colw(B, S, col, u);
        tq_all = 0;                     /* (drawn while it was dragged) */
        col = -1;
        done();
        return;
    }
    if (c != col) {
        if (c >= H->ncolw) { bk_colw(B, S, c, BK_COLW); tq_all = 0; if (c >= H->ncolw) return; }
        col = c;
        before = H->colw[c];
    }
    u = ((px - pad) * 8 + cw / 2) / cw;
    H->colw[c] = (u16)(u < 4 ? 4 : u > 1200 ? 1200 : u);
    tall_old(H, -1);
    sp.r = -1;
}
static void on_high(struct zt_w *w, int r, int n)       /* a row's height dragged, as a width */
{
    static int before, row = -1;
    (void)w;
    if (n > 0) {
        if (row < 0) { row = r; before = bk_hand(H, r); }
        bk_rawrowh(H, r, (n > RH_MAX ? RH_MAX : n) | RH_HAND);
        G.tall = tall;
        return;
    }
    if (!n && row != r) return;
    n = n ? 0 : bk_hand(H, r);          /* (twice pressed: as its texts need) */
    if (row == r) bk_rawrowh(H, r, before ? before | RH_HAND : 0);
    row = -1;
    bk_begin(B, "Row height");
    bk_rowh(B, S, r, n);
    done();
}

/* ================================================================ files */
/* other programs' documents: their reader and writer is a part of the program, loaded for a file and given back after */
extern const unsigned long filesimp_n, filesimp_hash;
extern char *const filesimp_tab[];
static const char *file_name;
static void file_step(int pct)
{
    char t[120];
    snprintf(t, sizeof t, "%s %.80s: %d%%", busy == 1 ? "Reading" : "Writing", file_name, pct);
    zt_info(bar, ZTI_INFO, t, 0, 0, 0);
    zt_step(0);
}
static int other_file(struct filejob *j)
{
    static const struct zpart_imports imp = { &filesimp_n, &filesimp_hash, filesimp_tab, 0 };
    const char *w;
    file_fn (*start)(void) = (file_fn (*)(void))zpart_load(FILES_PART, &imp, &w);
    if (!start) { snprintf(j->why, sizeof j->why, FILES_PART " %s", w); return -ENOENT; }
    file_name = strrchr(j->path, '/') ? strrchr(j->path, '/') + 1 : j->path;
    j->step = file_step;
    more_off();
    busy = j->write ? 2 : 1;
    int r = start()(j);
    busy = 0;
    zpart_unload((void *)start);
    if (!(bar->flags & ZWF_HIDE)) zt_info(bar, 0, 0, 0, 0, 0);
    return r;
}
static int kind_of(const char *p)       /* by the name: ZD_* */
{
    const char *e = strrchr(base_of(p), '.');
    char t[6];
    if (!e || strlen(e) > 5) return ZD_NONE;
    for (int i = 0; i < 6; i++) { t[i] = (char)tolower((u8)e[i]); if (!e[i]) break; }
    return !strcmp(t, ".xlsx") ? ZD_XLSX : !strcmp(t, ".ods") ? ZD_ODS : ZD_NONE;
}
static void newbook(struct book *b, const char *p)
{
    leave();
    keep_drop();                        /* (the one before it was saved, or let go) */
    bk_free(B);
    B = b;
    S = 0;
    H = B->sh[0];                       /* (touch looks at it) */
    B->touch = touch;
    snprintf(path, sizeof path, "%s", p);
    left_out[0] = 0;
    bk_recalc_all(B, 1);
    sheet_show(0);
    show_title();
}
static int now(int *day, int *sec)
{
    u32 t = zlocal(sys_time());         /* (local time, as the panel shows it: D128) */
    *day = (int)(t / 86400) + 25569;
    *sec = (int)(t % 86400);
    return 0;
}
static int is_csv(const char *p)
{
    const char *e = strrchr(base_of(p), '.');
    return e && (!strcmp(e, ".csv") || !strcmp(e, ".tsv") || !strcmp(e, ".txt") || !strcmp(e, ".CSV"));
}
static void opened_other(const char *p, int kind)
{
    static char t[900];
    unsigned t0 = sys_hrtime();
    int rows, cols;
    struct filejob j;
    memset(&j, 0, sizeof j);
    j.path = p;
    j.kind = kind;
    int r = other_file(&j);
    if (r) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), j.why); return; }
    j.b->now = now;
    want_sep = 0;
    newbook(j.b, p);
    if (j.calc) { bk_recalc_all(B, 0); redraw_touched(); cell_show(); }
    snprintf(left_out, sizeof left_out, "%s", j.words);
    if (left_out[0]) {
        snprintf(t, sizeof t, "Not shown here: %s", left_out);
        info_long(ZTI_WARN, t, 0, 0, 0);
    }
    bk_extent(B, S, &rows, &cols);
    say("opened %s: %d sheets, %d rows, %d columns in %u ms", base_of(p), B->nsh, rows, cols, (sys_hrtime() - t0) / 709u);
}
static void open_file(const char *p)
{
    unsigned n = 0, t0 = sys_hrtime();
    u8 h[40];
    int fd = sys_open(p, O_RDONLY), k = fd < 0 ? 0 : sys_read(fd, h, sizeof h);
    if (fd >= 0) sys_close(fd);
    if (k == sizeof h && h[0] == 'P' && h[1] == 'K' && h[2] == 3 && h[3] == 4) { opened_other(p, !memcmp(h + 30, "mimetype", 8) ? ZD_ODS : ZD_XLSX); return; }
    if (k >= 4 && h[0] == 0xD0 && h[1] == 0xCF && h[2] == 0x11 && h[3] == 0xE0) {
        info(ZTI_ERROR, 0, "%s: Excel's old kind (.xls), or locked with a password: not read here", base_of(p));
        return;
    }
    char *d = zslurp(p, 32u << 20, &n);         /* (as big as one is written: SB_MAX) */
    if (!d) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), zwhy("not opened")); return; }
    if (n >= 12 && !memcmp(d, "FORM", 4)) {
        struct book *b = bk_unpack((u8 *)d, n);
        free(d);
        if (!b) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), bk_why); return; }
        b->now = now;
        newbook(b, p);
        if (bk_left) info(ZTI_WARN, 0, "%d formulas or charts are from a later Sheet: only the values are kept", bk_left);
    } else {
        struct book *b = bk_new();
        int r = -ENOMEM, sep = csv_guess(d, n);
        if (b) { b->now = now; r = csv_read(b, 0, d, n, (char)sep); bk_forget(b); bk_settled(b); b->edits = b->saved = 0; }
        free(d);
        if (r < 0 && r != -E2BIG) { bk_free(b); info(ZTI_ERROR, 0, "%s: %s", base_of(p), why(r)); return; }
        want_sep = sep;
        newbook(b, p);
        if (r == -E2BIG) info(ZTI_WARN, 0, "%s has more than 1048576 rows: the rest was left out", base_of(p));
    }
    int rows, cols;
    bk_extent(B, S, &rows, &cols);
    say("opened %s: %d sheets, %d rows, %d columns in %u ms", base_of(p), B->nsh, rows, cols, (sys_hrtime() - t0) / 709u);
}
static int saved_other(const char *p, int kind)
{
    static char t[900];
    struct filejob j;
    unsigned t0 = sys_hrtime();
    memset(&j, 0, sizeof j);
    j.path = p;
    j.kind = kind;
    j.write = 1;
    j.b = B;
    int r = other_file(&j);
    if (r) { info(ZTI_ERROR, 0, "%s was not saved: %s", base_of(p), j.why); return 0; }
    if (p != path) snprintf(path, sizeof path, "%s", p);
    B->saved = B->edits;
    show_title();
    if (j.words[0] || left_out[0]) {
        snprintf(t, sizeof t, "Saved %s, without: %s%s%s", base_of(p), left_out, j.words[0] && left_out[0] ? ", " : "", j.words);
        info_long(ZTI_WARN, t, 0, 0, 0);
    } else info(ZTI_OK, 300, "Saved %s", base_of(p));
    left_out[0] = 0;                    /* (the file has none of it any more) */
    say("saved %s in %u ms", base_of(p), (sys_hrtime() - t0) / 709u);
    return 1;
}
static int save_to(const char *p)
{
    if (kind_of(p)) { keep_view(); return saved_other(p, kind_of(p)); }
    void *d;
    int n, csv = is_csv(p);
    keep_view();
    unsigned t0 = sys_hrtime();
    if (csv) n = csv_write(B, S, (char)(!strcmp(strrchr(p, '.'), ".tsv") ? '\t' : want_sep ? want_sep : B->point == ',' ? ';' : ','), (char **)&d);
    else n = bk_pack(B, (u8 **)&d);
    int r = n < 0 ? n : iff_save(p, d, (unsigned)n);
    if (n >= 0) free(d);
    if (r) { info(ZTI_ERROR, 0, "%s was not saved: %s", base_of(p), why(r)); return 0; }
    if (p != path) snprintf(path, sizeof path, "%s", p);
    left_out[0] = 0;                    /* (another file: the one it came from is as it was) */
    B->saved = B->edits;
    show_title();
    if (csv) info(ZTI_WARN, 800, "Saved as CSV: this sheet's values, without formulas and looks");
    else info(ZTI_OK, 300, "Saved %s", base_of(p));
    say("saved %s: %d bytes in %u ms", base_of(p), n, (sys_hrtime() - t0) / 709u);
    return 1;
}
static void (*after)(void);             /* what waits for the document to be saved or let go */
static void save(void);
static const char *want_ext = ".zsheet";
static void saved_as(const char *p)
{
    void (*f)(void) = after;
    if (!p) { after = 0; return; }
    char t[256];
    snprintf(t, sizeof t, "%s%s", p, strchr(base_of(p), '.') ? "" : want_ext);
    if (left_out[0] && !strcmp(t, path)) { save(); return; }    /* (over the file it came from: asked) */
    after = 0;
    if (save_to(t) && f) f();
}
/* a PDF: how a sheet is printed. The writer is a part of the program, loaded for it and given back after */
extern const unsigned long pdfimp_n, pdfimp_hash;
extern char *const pdfimp_tab[];
static void pdf_page(int n, int of)
{
    if (of < 2) return;
    info(ZTI_INFO, 0, "Page %d of %d", n, of);
    zt_step(0);
}
static void pdf_to(const char *p)
{
    static const struct zpart_imports imp = { &pdfimp_n, &pdfimp_hash, pdfimp_tab, 0 };
    if (!p) return;
    char t[256], name[120];
    const char *w;
    unsigned t0 = sys_hrtime();
    snprintf(t, sizeof t, "%s%s", p, strstr(base_of(p), ".pdf") ? "" : ".pdf");
    pdf_fn (*start)(void) = (pdf_fn (*)(void))zpart_load(PDF_PART, &imp, &w);
    if (!start) { info(ZTI_ERROR, 0, "No PDF: " PDF_PART " %s (the package zenith-sheet brings it)", w); return; }
    snprintf(name, sizeof name, "%s - %s", path[0] ? base_of(path) : "Untitled", H->name);
    struct pdfjob j = { t, name, S, landscape, 42520, 1, pdf_page, 0, charts() && charts_need() ? chp->draw : 0 };
    int r = start()(B, &j);
    zpart_unload((void *)start);
    if (r) info(ZTI_ERROR, 0, "%s was not written: %s", base_of(t), r == -ENOENT ? "the font Go is not there" : why(r));
    else info(ZTI_OK, 600, "%s: %d page%s", base_of(t), j.pages, j.pages == 1 ? "" : "s");
    say("pdf %s in %u ms", base_of(t), (sys_hrtime() - t0) / 709u);
}
static const char *dir_now(void)
{
    static char d[256];
    if (path[0] && strrchr(path, '/')) { snprintf(d, sizeof d, "%s", path); char *s = strrchr(d, '/'); s[s == d] = 0; return d; }
    const char *h = getenv("HOME");
    return h ? h : "/";
}
static void save_as(const char *ext)    /* 0: the name it has */
{
    char t[220];
    snprintf(t, sizeof t, "%.200s", path[0] ? base_of(path) : "untitled.zsheet");
    want_ext = ext ? ext : ".zsheet";
    if (ext) { char *d = strrchr(t, '.'); strcpy(d ? d : t + strlen(t), ext); }
    zt_choose("Save as", dir_now(), t, 1, saved_as);
}
static void pdf(void)
{
    char t[200];
    snprintf(t, sizeof t, "%s", path[0] ? base_of(path) : "untitled");
    char *d = strrchr(t, '.');
    if (d) *d = 0;
    strcat(t, ".pdf");
    zt_choose(landscape || (H->pr && H->pr->flags & PS_SIDE) ? "PDF of this sheet, on its side" : "PDF of this sheet", dir_now(), t, 1, pdf_to);
}
static void save_now(void)
{
    void (*f)(void) = after;
    after = 0;
    if (save_to(path) && f) f();
}
static void save_answer(struct zt_w *w)
{
    int v = w->value;
    more_off();
    zt_info(bar, 0, 0, 0, 0, 0);
    if (v == 0) save_now();
    else if (v == 1) save_as(".zsheet");
    else after = 0;
}
static void save(void)
{
    static const char *const b[] = { "Save", "Save as Sheet's...", "Cancel" };
    static char t[900];
    if (!path[0]) { save_as(0); return; }
    if (!left_out[0]) { save_now(); return; }
    snprintf(t, sizeof t, "%s loses what Sheet does not keep: %s", base_of(path), left_out);
    info_long(ZTI_WARN, t, b, 3, save_answer);
}
static void ask_answer(struct zt_w *w)
{
    int v = w->value;
    void (*f)(void) = after;
    zt_info(bar, 0, 0, 0, 0, 0);
    if (v == 0) { save(); return; }
    after = 0;
    if (v == 1 && f) f();
}
static void unless_changed(void (*f)(void))     /* f, after the question when there is something to lose */
{
    static const char *const b[] = { "Save", "Do not save", "Cancel" };
    if (!commit()) return;
    if (!changed()) { f(); return; }
    after = f;
    more_off();
    zt_info(bar, ZTI_WARN, "The document has changes that are not saved", b, 3, ask_answer);
}
static void do_quit(void) { quit = 1; }
static void do_new(void)
{
    struct book *b = bk_new();
    if (!b) { info(ZTI_ERROR, 0, "Not enough memory"); return; }
    b->now = now;
    want_sep = 0;
    newbook(b, "");
}
static void opened(const char *p) { if (p) open_file(p); }
static void do_open(void) { zt_choose("Open", dir_now(), 0, 0, opened); }
static char drop_p[256];
static void do_drop(void) { open_file(drop_p); }
static void on_drop(struct zt_win *w, const char *paths)
{
    (void)w;
    snprintf(drop_p, sizeof drop_p, "%s", paths);
    char *n = strchr(drop_p, '\n');
    if (n) *n = 0;
    unless_changed(do_drop);
}

/* the work in no file, kept (keep.h) */
static int keep_pack(u8 **d) { keep_view(); return bk_pack(B, d); }
static int keep_take(const char *p, u8 *d, unsigned n)
{
    struct book *b = bk_unpack(d, n);
    if (!b) { info(ZTI_ERROR, 0, "The unsaved work: %s", bk_why); return -1; }
    b->now = now;
    want_sep = 0;
    newbook(b, kind_of(p) == ZD_NONE && !is_csv(p) ? p : "");     /* (another program's file: what it had besides is not in here) */
    B->saved = ++B->states;             /* (no state has this number: not saved) */
    show_title();
    say("kept work back: %d sheets", B->nsh);
    return 0;
}
static unsigned keep_edits(void) { return B->edits; }
static void keep_done(void) { win->focus = grid; }
static struct keep_ui kui = { 0, keep_take, unless_changed, keep_edits, keep_done };

/* ================================================================ the clipboard */
static char *side_file(void)            /* cells with their formulas and looks, for the office programs */
{
    static char p[300];
    const char *h = getenv("HOME");
    snprintf(p, sizeof p, "%s/.cache", h ? h : "");
    sys_mkdir(p);
    strcat(p, "/zenith-office");
    sys_mkdir(p);
    strcat(p, "/clip");
    return p;
}
static unsigned serial_now(char **text, int *len)       /* the clipboard's serial (0: there is none), its text */
{
    struct dpyclip c;
    memset(&c, 0, sizeof c);
    c.size = sizeof c;
    if (text) { *text = 0; *len = 0; }
    if (dpy_call(DPY_CLIP, CLIP_GET, (unsigned)&c, 0, 0) < 0) return 0;         /* (the chipset's server has none) */
    if (text) {
        if (!strcmp(c.type, CLIP_TEXT) && c.len && (*text = malloc(c.len + 1))) {
            unsigned l;
            char ty[16];
            int n = dpy_clip_get(ty, *text, c.len, &l);
            *len = n < 0 ? 0 : n;
            (*text)[*len] = 0;
        }
    }
    return c.serial;
}
static void copy(int cut)
{
    struct area a = whole();
    char *t;
    int n = bk_tsv(B, &a, &t);
    if (n < 0) { info(ZTI_ERROR, 0, "Not copied: %s", why(n)); return; }
    bk_free(clip);
    if (!(clip = bk_new())) { free(t); info(ZTI_ERROR, 0, "Not copied: not enough memory"); return; }
    clip->point = B->point;
    bk_begin(clip, "");
    struct area u = a;                  /* (whole columns: as far as they are used) */
    int rows, cols;
    bk_extent(B, S, &rows, &cols);
    if (u.r1 >= rows) u.r1 = rows > u.r0 ? rows - 1 : u.r0;
    if (u.c1 >= cols) u.c1 = cols > u.c0 ? cols - 1 : u.c0;
    int e = bk_copy(clip, B, &u, 0, u.r0, u.c0, u.r1 - u.r0 + 1, u.c1 - u.c0 + 1);
    clip->cur = 0;                      /* (its undo is not wanted; its formulas are never computed here) */
    bk_settled(clip);
    int left = u.r1 - u.r0 + 1 - bk_nfiltered(B, &u);   /* (the rows a filter hides were not taken) */
    clip_a = u;
    if (left < 1) left = 1;
    u.r1 = u.r0 + left - 1;
    if (!cut) clip_a = u;
    clip_cut = cut;
    int r = dpy_clip_set(CLIP_TEXT, t, (unsigned)n);
    free(t);
    clip_serial = r > 0 ? (unsigned)r : 0;
    clip->clip = clip_serial;
    clip->sh[0]->cr = u.r0; clip->sh[0]->cc = u.c0; clip->sh[0]->ar = u.r1; clip->sh[0]->ac = u.c1;
    u8 *p;
    int m = e ? -1 : bk_pack(clip, &p);
    if (m >= 0) { char *f = side_file(); if (!iff_save(f, p, (unsigned)m)) sys_chmod(f, 0600); free(p); }    /* (nobody else's to read) */
    if (e) info(ZTI_ERROR, 0, "Not all of it was copied: %s", why(e));
    else info(ZTI_OK, 300, cut ? "Cut: it moves where it is pasted" : "Copied");
}
static void paste(void)
{
    char *t = 0;
    int n = 0;
    unsigned s = serial_now(&t, &n);
    struct book *src = clip, *tmp = 0;
    struct area a = clip_a, to = chosen();
    if (!clip || s != clip_serial) {    /* somebody else's: an office program's cells, else text */
        unsigned m = 0;
        char *d = zslurp(side_file(), 32u << 20, &m);
        clip_cut = 0;
        src = tmp = d ? bk_unpack((u8 *)d, m) : 0;
        free(d);
        if (tmp && tmp->clip == s) {
            const struct sheet *h = tmp->sh[0];
            a = (struct area){ 0, h->cr, h->cc, h->ar < h->cr ? h->cr : h->ar, h->ac < h->cc ? h->cc : h->ac };
        } else {
            bk_free(tmp);
            src = tmp = 0;
            if (!n) { free(t); info(ZTI_ERROR, 300, "The clipboard is empty"); return; }
            if (!(src = tmp = bk_new()) || (n = csv_read(tmp, 0, t, (unsigned)n, '\t')) < 0) {
                free(t);
                bk_free(tmp);
                info(ZTI_ERROR, 0, "Not pasted: %s", tmp ? why(n) : "not enough memory");
                return;
            }
            int rows, cols;
            bk_extent(tmp, 0, &rows, &cols);
            a = (struct area){ 0, 0, 0, rows ? rows - 1 : 0, cols ? cols - 1 : 0 };
        }
    }
    free(t);
    int h = a.r1 - a.r0 + 1, w = a.c1 - a.c0 + 1, nr = to.r1 - to.r0 + 1, nc = to.c1 - to.c0 + 1;
    if (nr % h || nr < h) nr = h;       /* (a chosen area some times as large is filled) */
    if (nc % w || nc < w) nc = w;
    if ((long long)nr * nc > 200000 && (nr > h || nc > w)) { nr = h; nc = w; }     /* (whole columns chosen: once) */
    bk_begin(B, "Paste");
    if (clip_cut && src == clip) { bk_move(B, &clip_a, S, to.r0, to.c0); clip_cut = 0; }
    else { a.sh = 0; bk_copy(B, src, &a, S, to.r0, to.c0, nr, nc); }
    done();
    bk_free(tmp);
    if (h > 1 || src == clip) {
        struct area z = { S, to.r0, to.c0, to.r0 + nr - 1, to.c0 + nc - 1 };
        int over = h > 1 ? bk_nfiltered(B, &z) : 0;
        if (over) info(ZTI_WARN, 800, "Pasted; %d row%s of it the filter hides", over, over == 1 ? "" : "s");
    }
    if (to.r0 + h > 1 || w > 1) { zt_sheet_goto(grid, to.r0, to.c0, 0); zt_sheet_goto(grid, to.r0 + nr - 1, to.c0 + nc - 1, 2); }
}

/* ================================================================ what the keys and menus do */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_SUP, A_SDOWN, A_SLEFT, A_SRIGHT, A_PGUP, A_PGDN, A_PGLEFT, A_PGRIGHT, A_EUP, A_EDOWN,
       A_ELEFT, A_ERIGHT, A_SEUP, A_SEDOWN, A_SELEFT, A_SERIGHT, A_START, A_LAST, A_ALL, A_EDIT, A_ENTER, A_NEXT, A_PREV, A_CANCEL, A_CLEAR,
       A_UNDO, A_REDO, A_CUT, A_COPY, A_PASTE, A_FILLD, A_FILLR, A_SUM, A_NEW, A_OPEN, A_SAVE, A_SAVEAS, A_CLOSE, A_BOLD, A_ITALIC, A_UNDER,
       A_LEFTT, A_MIDDLE, A_RIGHTT, A_GENERAL, A_NUMBER, A_THOUSANDS, A_PERCENT, A_DATE, A_TIME, A_ROWIN, A_COLIN, A_ROWOUT, A_COLOUT,
       A_SHEETIN, A_SHEETOUT, A_SHEETNEXT, A_SHEETPREV, A_FIT, A_FREEZE, A_LINES, A_TOOLS, A_CALC, A_GOTO, A_HELP, A_PDF, A_PDFSIDE, A_FIND, A_FINDNEXT, A_RENAME, A_SORTUP, A_SORTDOWN,
       A_LINET, A_LINEB, A_SHADE, A_PLAIN, A_SAVEXLSX, A_SAVEODS, A_FILTER, A_FILTCOL, A_FILTAGAIN, A_FILTALL, A_HIDE, A_UNHIDE, A_CHART, A_CHNEXT, A_REPLACE,
       A_FG, A_FGRED, A_FGGREEN, A_FGBLUE, A_FGGREY, A_BG, A_BGYELLOW, A_BGGREEN, A_BGRED, A_BGBLUE, A_BGGREY, A_BOX, A_GRID, A_NOLINES,
       A_PRAREA, A_PRALL, A_PRROWS, A_PRSIDE, A_PRPAPER, A_PRFIT, A_PRLESS, A_PRMORE, A_PRSHOW, A_NAMEIT, A_WHENRED, A_WHENYELLOW, A_WHENGREEN, A_WRAP, A_MERGE, A_SERIES, A_HIDECOL, A_SHOWCOL, A_N };
static const char *const actname[A_N] = { "none", "up", "down", "left", "right", "select-up", "select-down", "select-left", "select-right",
    "page-up", "page-down", "page-left", "page-right", "edge-up", "edge-down", "edge-left", "edge-right", "select-edge-up", "select-edge-down",
    "select-edge-left", "select-edge-right", "start", "end", "select-all", "edit", "enter", "next", "previous", "cancel", "clear", "undo", "redo",
    "cut", "copy", "paste", "fill-down", "fill-right", "sum", "new", "open", "save", "save-as", "close", "bold", "italic", "underline",
    "align-left", "align-middle", "align-right", "general", "number", "thousands", "percent", "date", "time", "insert-row", "insert-column",
    "delete-row", "delete-column", "insert-sheet", "delete-sheet", "next-sheet", "previous-sheet", "fit-column", "freeze", "grid-lines", "tools",
    "recalculate", "go-to", "help", "pdf", "pdf-landscape",
    "find", "find-next", "rename-sheet", "sort-up", "sort-down", "line-above", "line-below", "shade", "plain", "save-as-xlsx", "save-as-ods",
    "filter", "filter-column", "filter-again", "filter-clear", "hide-rows", "show-rows",
    "chart", "next-chart", "replace", "text-plain", "text-red", "text-green", "text-blue", "text-grey", "fill-none", "fill-yellow", "fill-green", "fill-red",
    "fill-blue", "fill-grey", "box", "all-lines", "no-lines",
    "print-area", "print-all", "print-rows", "page-side", "page-paper", "page-fit", "margins-narrower", "margins-wider", "page-setup", "name-cells", "red-when", "yellow-when", "green-when", "wrap", "merge", "series", "hide-columns", "show-columns" };
static const char defaults[] =
    "# zenith-sheet's keys (docs/man/zenith-sheet.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# Other keys begin a cell's text. While a cell is edited the line editor's keys hold (Left, Right, Ctrl+A ...).\n[main]\n"
    "<Up> up\n<Down> down\n<Left> left\n<Right> right\n<S-Up> select-up\n<S-Down> select-down\n<S-Left> select-left\n<S-Right> select-right\n"
    "<M-Up> page-up\n<M-Down> page-down\n<M-Left> page-left\n<M-Right> page-right\n<C-Up> edge-up\n<C-Down> edge-down\n<C-Left> edge-left\n"
    "<C-Right> edge-right\n<C-S-Up> select-edge-up\n<C-S-Down> select-edge-down\n<C-S-Left> select-edge-left\n<C-S-Right> select-edge-right\n"
    "<Return> enter\n<Tab> next\n<S-Tab> previous\n<Esc> cancel\n<Del> clear\n<BS> clear\n<F1> help\n<Help> help\n<F2> edit\n<F5> go-to\n"
    "<F6> next-sheet\n<S-F6> previous-sheet\n<F9> recalculate\n<F10> tools\n<C-a> select-all\n<C-c> copy\n<C-x> cut\n<C-v> paste\n<C-z> undo\n"
    "<C-y> redo\n<C-d> fill-down\n<C-r> fill-right\n<C-n> new\n<C-o> open\n<C-s> save\n<C-w> close\n<C-q> close\n<C-b> bold\n<C-u> underline\n"
    "<C-e> sum\n<C-p> pdf\n<C-f> find\n<F3> find-next\n<C-h> replace\n<M-s> sort-up\n<M-i> italic\n<M-g> start\n<M-e> end\n<M-n> general\n<M-t> thousands\n<M-p> percent\n<M-d> date\n<M-r> insert-row\n"
    "<M-c> insert-column\n<M-f> freeze\n<M-l> grid-lines\n<M-x> save-as-xlsx\n<M-o> save-as-ods\n<C-l> filter\n<M-a> filter-column\n<M-h> hide-rows\n<M-u> show-rows\n<M-k> chart\n<F7> next-chart\n<M-w> wrap\n<M-m> merge\n<M-j> series\n<M-b> hide-columns\n<M-v> show-columns\n";
static struct kbind binds[112];
static struct keyset K = { actname, A_N, binds, 0, 112, "" };

/* the end of the filled cells that way, or of the empty ones: Ctrl+arrow */
static void edge(int dr, int dc, int ext)
{
    int r = ext ? G.ar : G.cr, c = ext ? G.ac : G.cc, rows, cols;
    bk_extent(B, S, &rows, &cols);
#define FULL(r_, c_) (!empty_text(bk_cell(B, S, (r_), (c_))))
    int far = dr ? (dr > 0 ? FX_ROWS - 1 : 0) : (dc > 0 ? FX_COLS - 1 : 0), used = dr ? rows - 1 : cols - 1;
    int *p = dr ? &r : &c, d = dr + dc;
    if (*p == far) return;
    int n = dr ? zt_sheet_row(grid, r, d) : zt_sheet_col(grid, c, d), on = FULL(r, c) && FULL(dr ? n : r, dr ? c : n);
    for (;;) {
        int was = *p;
        *p = dr ? zt_sheet_row(grid, r, d) : zt_sheet_col(grid, c, d);  /* (what is not shown is passed over) */
        if (*p == was) break;
        if (*p == far || (d > 0 && *p > used)) { *p = d > 0 && *p > used ? far : *p; break; }
        if (on ? !FULL(r, c) : FULL(r, c)) { if (on) *p = was; break; }
    }
    if (*p == far && d > 0 && on) *p = dr && bk_ishid(H, used) ? zt_sheet_row(grid, used, -1) : !dr && bk_chid(H, used) ? zt_sheet_col(grid, used, -1) : used;
    zt_sheet_goto(grid, r, c, ext);
}
/* the Page menu: how the sheet is printed, said whole after each change */
static void page_set(int a)
{
    static const struct pageset usual = { 0, 0, -1, -1, 0, -1, PS_MM, 0 };
    struct pageset p = H->pr ? *H->pr : usual;
    struct area s = chosen();
    char t[200], u[16], v[16];
    switch (a) {
    case A_PRAREA: p.r0 = s.r0; p.c0 = s.c0; p.r1 = s.r1; p.c1 = s.c1; break;
    case A_PRALL: p.r0 = p.c0 = 0; p.r1 = p.c1 = -1; break;
    case A_PRROWS:                      /* (the same ones again: none) */
        if (p.h1 >= 0 && p.h0 == s.r0 && p.h1 == s.r1) { p.h0 = 0; p.h1 = -1; }
        else if (s.r1 - s.r0 > 19) { info(ZTI_INFO, 500, "Choose the rows first, 20 at most: they begin every page"); return; }
        else { p.h0 = s.r0; p.h1 = s.r1; }
        break;
    case A_PRSIDE: p.flags ^= PS_SIDE; break;
    case A_PRPAPER: p.flags ^= PS_LETTER; break;
    case A_PRFIT: p.flags ^= PS_FULL; break;
    case A_PRLESS: p.mm = (u8)(p.mm <= PS_MMMIN ? PS_MMMIN : (p.mm - 1) / 5 * 5); break;
    case A_PRMORE: p.mm = (u8)(p.mm >= PS_MMMAX ? PS_MMMAX : p.mm / 5 * 5 + 5); break;
    }
    if (a != A_PRSHOW) {
        bk_begin(B, "Page setup");
        int r = bk_page(B, S, &p);
        done();
        if (r) return;
    }
    int n = snprintf(t, sizeof t, "Prints ");
    if (p.r1 < 0) n += snprintf(t + n, sizeof t - (size_t)n, "the whole sheet");
    else { fx_refname(p.r0, p.c0, u); fx_refname(p.r1, p.c1, v); n += snprintf(t + n, sizeof t - (size_t)n, "%s:%s", u, v); }
    if (p.h1 > p.h0) n += snprintf(t + n, sizeof t - (size_t)n, ", rows %d-%d on every page", p.h0 + 1, p.h1 + 1);
    else if (p.h1 >= 0) n += snprintf(t + n, sizeof t - (size_t)n, ", row %d on every page", p.h0 + 1);
    snprintf(t + n, sizeof t - (size_t)n, "; %s %s, %d mm margins, %s", p.flags & PS_LETTER ? "Letter" : "A4", p.flags & PS_SIDE ? "on its side" : "upright", p.mm,
             p.flags & PS_FULL ? "full size" : "fitted to the width");
    info_long(ZTI_INFO, t, 0, 0, 0);
    say("%s", t);
}
static struct area look_a;              /* the cells restyle goes through, and the one it is at */
static int look_r, look_c;
static void restyle(const char *what, void (*fn)(struct style *, int), int arg)   /* the chosen cells' looks */
{
    struct area a = whole();
    if ((long)(a.r1 - a.r0 + 1) * (a.c1 - a.c0 + 1) > 20000) {  /* whole columns: their used cells, with a word */
        int rows, cols;
        bk_extent(B, S, &rows, &cols);
        if (a.r1 >= rows) a.r1 = rows - 1;
        if (a.c1 >= cols) a.c1 = cols - 1;
        if (a.r1 < a.r0 || a.c1 < a.c0) { info(ZTI_INFO, 500, "There are no cells there yet to give a look"); return; }
    }
    look_a = a;
    bk_begin(B, what);
    for (int c = a.c0; c <= a.c1; c++)
        for (int r = a.r0; r <= a.r1 && !B->err; r++) {
            if (bk_filtered(H, r)) continue;
            look_r = r;
            look_c = c;
            const struct cell *k = bk_cell(B, S, r, c);
            struct style s = B->style[k ? k->style : 0];
            fn(&s, arg);
            int n = bk_mkstyle(B, &s);
            if (n < 0) { B->err = n; break; }
            bk_style(B, S, r, c, n);
        }
    done();
}
static void st_flag(struct style *s, int f) { if (f > 0) s->flags |= (u8)f; else s->flags &= (u8)~-f; }
static void st_align(struct style *s, int a) { s->align = (u8)a; }
static void st_fmt(struct style *s, int f) { s->fmt = (u16)f; }
static void st_shade(struct style *s, int on) { s->bg = on ? 0x01D7E3F7 : 0; }
static void st_fg(struct style *s, int c) { s->fg = (unsigned)c; }
static void st_bg(struct style *s, int c) { s->bg = (unsigned)c; }
/* the Colours menu's: dark on paper, and light under dark text (the kit makes a text readable where it is not) */
static const unsigned text_rgb[5] = { 0, 0x01B00020, 0x01187A33, 0x011F4FA3, 0x01696969 }, fill_rgb[6] = { 0, 0x01FFF2C4, 0x01DCEFD6, 0x01F8D4D0, 0x01D7E3F7, 0x01E4E4E4 };
static void st_plain(struct style *s, int x) { (void)x; s->align = s->flags = 0; s->fg = s->bg = 0; }
static void st_lines(struct style *s, int how)  /* 0 none, 1 a box around the chosen cells, 2 around every one: a line between two cells is one cell's only */
{
    if (how != 1) s->flags &= 0x0F;
    if (how && look_r == look_a.r0) s->flags |= ST_LINE_T;
    if (how && look_c == look_a.c0) s->flags |= ST_LINE_L;
    if (how == 2 || (how && look_r == look_a.r1)) s->flags |= ST_LINE_B;
    if (how == 2 || (how && look_c == look_a.c1)) s->flags |= ST_LINE_R;
}
static void flag(const char *what, int f)       /* on, or off when the cursor's cell has it */
{
    const struct cell *k = bk_cell(B, S, G.cr, G.cc);
    restyle(what, st_flag, B->style[k ? k->style : 0].flags & f ? -f : f);
}
static void merge(void)                 /* the chosen cells one, or the ones among them apart again */
{
    struct area a = whole();
    int on = !bk_merges(H, &a), n = 0, rows, cols;
    if (on && a.r0 == a.r1 && a.c0 == a.c1) { info(ZTI_INFO, 400, "Choose the cells first that are to be one"); return; }
    bk_extent(B, S, &rows, &cols);
    for (int c = a.c0; on && c <= a.c1 && c < cols; c++)
        for (int r = a.r0; r <= a.r1 && r < rows; r++) {
            const struct cell *k = bk_cell(B, S, r, c);
            if (!k) { r |= CHUNK - 1; continue; }
            n += !empty_text(k);
        }
    bk_begin(B, on ? "Merge cells" : "Cells apart");
    int e = bk_merge(B, &a, on);
    if (e == -EINVAL || e == -ENOSPC) B->err = 0;
    const struct cell *k = bk_cell(B, S, a.r0, a.c0);
    if (on && !e) {                     /* (a heading over them, most often) */
        struct style s = B->style[k ? k->style : 0];
        if (!s.align) { s.align = 2; if ((e = bk_mkstyle(B, &s)) >= 0) e = bk_style(B, S, a.r0, a.c0, e); }
    }
    if (done() || e) {
        if (e == -EINVAL) info(ZTI_ERROR, 0, "Whole rows or columns cannot be one cell");
        else if (e == -ENOSPC) info(ZTI_ERROR, 0, "A sheet has %d merged cells at most", MG_MAX);
        return;
    }
    if (on) zt_sheet_goto(grid, a.r0, a.c0, 0);
    if (n > 1) info(ZTI_WARN, 800, "One cell has one text: %d other%s went (Undo brings %s back)", n - 1, n == 2 ? "" : "s", n == 2 ? "it" : "them");
    say(on ? "one cell: %s" : "apart: %s", name_t);
}
static void fill(int right)             /* the first row (column) of the area into the rest; one cell: from its neighbour */
{
    struct area a = chosen(), f;
    if (right ? a.c0 == a.c1 : a.r0 == a.r1) { if (right) { if (!a.c0) return; a.c0--; } else { if (!a.r0) return; a.r0--; } }
    f = a;
    if (right) { f.c1 = f.c0; a.c0++; } else { f.r1 = f.r0; a.r0++; }
    if ((long)(a.r1 - a.r0 + 1) * (a.c1 - a.c0 + 1) > 200000) { info(ZTI_ERROR, 0, "That is too large an area to fill"); return; }
    bk_begin(B, right ? "Fill right" : "Fill down");
    bk_copy(B, B, &f, S, a.r0, a.c0, a.r1 - a.r0 + 1, a.c1 - a.c0 + 1);
    done();
}
static void series(void)                /* the empty cells chosen go on as the filled ones before them began */
{
    struct area a = chosen();
    int right = a.r0 == a.r1;
    if (right && a.c0 == a.c1) { info(ZTI_INFO, 600, "Choose the cells with the beginning and the empty ones after them"); return; }
    if ((long)(a.r1 - a.r0 + 1) * (a.c1 - a.c0 + 1) > 200000) { info(ZTI_ERROR, 0, "That is too large an area to fill"); return; }
    bk_begin(B, "Fill series");
    int n = bk_series(B, &a, right);
    if (done()) return;
    if (n == -ERANGE) info(ZTI_WARN, 0, "The numbers or dates end there");
    else if (n < 0) info(ZTI_ERROR, 0, "Fill series: %s", why(n));
    else if (!n) info(ZTI_INFO, 600, "Nothing to fill: the first cell chosen has the beginning, the empty ones come after it");
    say("series: %d", n);
}
static void sum(void)                   /* =SUM( of the numbers above, or at the left ) */
{
    int r = G.cr, c = G.cc, a;
    char t[40];
    const struct cell *k;
#define ISNUM(r_, c_) ((k = bk_cell(B, S, (r_), (c_))) && k->v.t == VT_NUM)
    for (a = r; a > 0 && ISNUM(a - 1, c); a--) ;
    strcpy(t, "=SUM(");
    int n = 5;
    if (a < r) { n += fx_refname(a, c, t + n); t[n++] = ':'; n += fx_refname(r - 1, c, t + n); }
    else {
        for (a = c; a > 0 && ISNUM(r, a - 1); a--) ;
        if (a < c) { n += fx_refname(r, a, t + n); t[n++] = ':'; n += fx_refname(r, c - 1, t + n); }
    }
    strcpy(t + n, ")");
    begin(1);
    strcpy(ebuf, t);
    zt_sheet_edit(grid, ebuf, sizeof ebuf, 0);
    if (n == 5) { grid->cur = 5; zt_sheet_edit(grid, 0, -1, 0); typed_in = 0; }     /* (no numbers near: the area is picked) */
}
static void lines(int col, int out)
{
    struct area a = chosen();
    int at = col ? a.c0 : a.r0, n = (col ? a.c1 : a.r1) - at + 1;
    if (n > 5000) { info(ZTI_ERROR, 300, "Choose fewer rows or columns"); return; }
    static const char *const w[4] = { "Insert rows", "Insert columns", "Delete rows", "Delete columns" };
    bk_begin(B, w[col + 2 * out]);
    if (!col && out && bk_nfiltered(B, &a)) {   /* the rows the filter leaves, from the last one up */
        for (int r = a.r1, e; r >= a.r0 && !B->err; r = e - 1) {
            for (; r >= a.r0 && bk_filtered(H, r); r--) ;
            for (e = r; e > a.r0 && !bk_filtered(H, e - 1); e--) ;
            if (r >= a.r0) bk_lines(B, S, 0, e, -(r - e + 1));
        }
    } else bk_lines(B, S, col, at, out ? -n : n);
    tq_all = 1;
    done();
}
static void add_sheet(void)
{
    char t[24];
    int n = B->nsh + 1;
    do snprintf(t, sizeof t, "Sheet%d", n++); while (bk_sheet_find(B, t, (int)strlen(t)) >= 0);
    keep_view();
    bk_begin(B, "Insert a sheet");
    int r = bk_sheet_add(B, t, S + 1);
    if (!done() && r >= 0) sheet_show(r);
}
static void again(const char *w, const char *how)       /* after undo or redo */
{
    if (!w) { info(ZTI_INFO, 300, "Nothing to %s", how); return; }
    if (S >= B->nsh || B->sh[S] != H) sheet_show(S);
    else {
        int all = tq_all;               /* (sheets named or put in: the tabs too) */
        redraw_touched();
        if (all) tabs_show();
        cell_show();
    }
    show_title();
    if (B->err) info(ZTI_ERROR, 0, "Not all of it: %s", why(B->err));
    else info(ZTI_INFO, 200, "%s: %s", how[0] == 'u' ? "Undone" : "Done again", w);
}
static void show_tools(int on)
{
    toolbar->flags = (u8)(on ? toolbar->flags & ~ZWF_HIDE : toolbar->flags | ZWF_HIDE);
    if (win) zt_relayout(win);
}
/* ---- a question answered in the formula's field: a place, a text to find, a sheet's name ---- */
enum { Q_NONE, Q_GOTO, Q_FIND, Q_NAME, Q_REPLACE, Q_WITH, Q_CELLS, Q_WHEN };
static unsigned when_bg;
static int asking;
static char findt[80];
static void ask_field(int q, const char *text, const char *words)
{
    asking = q;
    snprintf(ebuf, sizeof ebuf, "%s", text);
    form_f->len = form_f->cur = (unsigned short)strlen(ebuf);
    form_f->top = 0;
    form_f->xflags |= ZWX_ALL;
    win->focus = form_f;
    field_all = 1;
    label(name_l, name_t, sizeof name_t, words);
    zt_draw(form_f);
}
static void answered(void)              /* the field shows the cell again */
{
    asking = 0;
    form_f->xflags &= (u8)~ZWX_ALL;
    win->focus = grid;
    cell_show();
}
static int holds(const struct cell *k, const char *what)        /* its shown text has it in it, without case */
{
    static char t[900];
    int n;
    if (empty_text(k)) return 0;
    const char *s = t;
    if (k->v.t == VT_STR) { s = k->v.s; n = k->v.len; }
    else n = bk_shown(B, k, t, sizeof t, 0);
    return bk_textpos(s, n, what, (int)strlen(what), 0) >= 0;
}
static void find_next(void)             /* from the cursor on, row by row, round to it again */
{
    int rows, cols, r = G.cr, c = G.cc;
    if (!findt[0]) { ask_field(Q_FIND, "", "Find"); return; }
    bk_extent(B, S, &rows, &cols);
    if (r >= rows) r = 0, c = -1;
    for (long n = (long)rows * cols; n >= 0; n--) {
        if (++c >= cols) { c = 0; if (++r >= rows) r = 0; }
        if (rows && !bk_ishid(H, r) && !bk_chid(H, c) && !bk_under(H, r, c) && holds(bk_cell(B, S, r, c), findt)) { zt_sheet_goto(grid, r, c, 0); say("found %s", name_t); return; }
    }
    info(ZTI_INFO, 400, "\"%s\" is not on this sheet", findt);
}
/* ---- replacing, a cell at a time or all of them: in the chosen cells, or from the cursor through the whole sheet once */
static char with_t[80];
static struct area rep_a;
static int rep_r, rep_c, rep_cells, rep_bad, rep_some;    /* some: in the chosen cells only */
static long rep_left;                   /* the cells not looked at yet */
static void rep_begin(void)
{
    int rows, cols;
    rep_a = chosen();
    rep_some = rep_a.r0 != rep_a.r1 || rep_a.c0 != rep_a.c1;
    bk_extent(B, S, &rows, &cols);
    if (!rep_some) rep_r = rep_a.r0, rep_c = rep_a.c0, rep_a.r0 = rep_a.c0 = 0, rep_a.r1 = rep_a.c1 = 1 << 30;
    else rep_r = rep_a.r0, rep_c = rep_a.c0;
    if (rep_a.r1 >= rows) rep_a.r1 = rows - 1;
    if (rep_a.c1 >= cols) rep_a.c1 = cols - 1;
    if (rep_r > rep_a.r1 || rep_c > rep_a.c1) rep_r = rep_a.r0, rep_c = rep_a.c0;
    rep_left = rep_a.r1 < rep_a.r0 || rep_a.c1 < rep_a.c0 ? 0 : (long)(rep_a.r1 - rep_a.r0 + 1) * (rep_a.c1 - rep_a.c0 + 1);
    rep_cells = rep_bad = 0;
}
static int rep_find(int *r, int *c)     /* the next one that has it (rows not shown are passed over) */
{
    while (rep_left > 0) {
        *r = rep_r; *c = rep_c;
        rep_left--;
        if (++rep_c > rep_a.c1) { rep_c = rep_a.c0; if (++rep_r > rep_a.r1) rep_r = rep_a.r0; }
        if (!bk_ishid(H, *r) && !bk_chid(H, *c) && !bk_under(H, *r, *c) && bk_replace(B, S, *r, *c, findt, 0) > 0) return 1;
    }
    return 0;
}
static void rep_put(int r, int c)
{
    int n = bk_replace(B, S, r, c, findt, with_t);
    if (n > 0) rep_cells++;
    else if (n < 0) rep_bad++;
}
static void rep_said(void)
{
    if (!rep_cells && !rep_bad) info(ZTI_INFO, 400, "\"%s\" is not in %s", findt, rep_some ? "these cells" : "this sheet");
    else if (rep_bad) info(ZTI_WARN, 0, "Replaced in %d cells; %d stay as they were: they would be wrong formulas", rep_cells, rep_bad);
    else info(ZTI_OK, 400, "Replaced in %d cell%s", rep_cells, rep_cells == 1 ? "" : "s");
    say("replaced '%s' by '%s' in %d, %d refused", findt, with_t, rep_cells, rep_bad);
}
static void rep_step(void);
static void rep_answer(struct zt_w *w)
{
    int v = w->value, r = G.cr, c = G.cc;
    zt_info(bar, 0, 0, 0, 0, 0);
    win->focus = grid;
    if (rep_a.sh != S || !commit()) return;     /* (another sheet meanwhile) */
    if (v < 2) {
        bk_begin(B, v ? "Replace all" : "Replace");
        rep_put(r, c);
        while (v && rep_find(&r, &c)) rep_put(r, c);
        done();
        if (v) { rep_said(); return; }
    }
    rep_step();
}
static void rep_step(void)
{
    static const char *const b[] = { "Replace", "All", "Skip" };
    static char t[220];
    int r, c;
    if (!rep_find(&r, &c)) { rep_said(); return; }
    zt_sheet_goto(grid, r, c, 0);
    snprintf(t, sizeof t, "Replace \"%s\" with \"%s\"?", findt, with_t);
    more_off();
    zt_info(bar, ZTI_INFO, t, b, 3, rep_answer);
    say("replace in %s?", name_t);
}
static void take_answer(void)
{
    struct area a;
    int q = asking, n = (int)strlen(ebuf), k;
    char t[80];
    snprintf(t, sizeof t, "%s", ebuf);
    answered();
    if (q == Q_FIND) { strcpy(findt, t); if (t[0]) find_next(); return; }
    if (q == Q_REPLACE) { strcpy(findt, t); if (t[0]) ask_field(Q_WITH, with_t, "With"); return; }
    if (q == Q_WITH) { strcpy(with_t, t); rep_begin(); rep_step(); return; }
    if (q == Q_NAME) {
        bk_begin(B, "Rename the sheet");
        int bad = n >= 32 || bk_rename(B, S, t);
        if (bad) B->err = 0;
        done();
        if (bad) info(ZTI_ERROR, 0, "Not a sheet's name: 1-31 characters without ! [ ], and no other sheet's");
        tabs_show();
        return;
    }
    if (q == Q_WHEN) {
        a = chosen();
        bk_begin(B, t[0] ? "Colour by a condition" : "No conditions");
        int r = bk_rule(B, &a, t, 0, when_bg);
        if (r == -E2BIG || r == -ENOSPC) B->err = 0;
        done();
        if (r == -E2BIG) info(ZTI_ERROR, 0, "A condition is %d characters at most", CR_TEXT - 3);
        else if (r == -ENOSPC) info(ZTI_ERROR, 0, "A sheet has %d conditions at most", CR_MAX);
        else info(ZTI_OK, 500, t[0] ? "These cells have the colour while %s holds" : "No conditions on these cells%s", t);
        return;
    }
    if (q == Q_CELLS) {
        a = chosen();
        int at = n ? bk_name_find(B, t, n) : -1;
        bk_begin(B, n ? "Name the cells" : "Take the name away");
        int r = bk_name(B, &a, n ? t : 0);
        if (r == -EINVAL || r == -ENOSPC) B->err = 0;
        done();
        cell_show();
        if (r == -EINVAL) info(ZTI_ERROR, 0, "Not a name: a letter first, then letters, digits, _ and . (31 bytes), and not a cell's place such as TAX1");
        else if (r == -ENOSPC) info(ZTI_ERROR, 0, "There are %d names, no more are possible", FX_NAMES);
        else if (!r && at >= 0) info(ZTI_INFO, 500, "%s was other cells: the formulas with it follow", t);
        else if (!r && n) info(ZTI_OK, 400, "In a formula %s is these cells now", t);
        return;
    }
    k = n ? bk_name_find(B, t, n) : -1;
    if (k >= 0) {
        a = B->nm[k].a;
        if (a.sh != S) { keep_view(); sheet_show(a.sh); tabs_show(); }
        k = n;
    } else k = fx_parse_area(t, n, &a);
    if (!k || k != n) {
        static char w[400];
        int m = snprintf(w, sizeof w, "Not a cell, an area or a name");
        for (int i = 0; i < B->nnm && m < (int)sizeof w - 40; i++) m += snprintf(w + m, sizeof w - (size_t)m, "%s%s", i ? ", " : ". The names: ", B->nm[i].s);
        info_long(ZTI_ERROR, w, 0, 0, 0);
        return;
    }
    zt_sheet_goto(grid, a.r0, a.c0, 0);
    if (a.r1 != a.r0 || a.c1 != a.c0) zt_sheet_goto(grid, a.r1, a.c1, 2);
}
static void sort(int down)              /* the chosen rows, or the block around the cursor, by the cursor's column */
{
    struct area a = chosen();
    int key = G.cc;
    const struct filter *f = H->flt;
    if (a.r0 == a.r1 && f && G.cr >= f->r0 && G.cr <= f->r1 && key >= f->c0 && key <= f->c1) a = (struct area){ S, f->r0 + 1, f->c0, f->r1, f->c1 };
    else if (a.r0 == a.r1) {
        bk_block(B, S, G.cr, G.cc, &a);
        const struct cell *x = bk_cell(B, S, a.r0, key), *y = bk_cell(B, S, a.r0 + 1, key);
        int heads = 1;                  /* a first row of texts over numbers, or of texts alone in bold, stays on top */
        for (int c = a.c0; c <= a.c1; c++) { const struct cell *k = bk_cell(B, S, a.r0, c); if (k && k->v.t != VT_STR && k->v.t != VT_EMPTY) heads = 0; }
        if (heads && ((x && y && x->v.t != y->v.t) || (x && B->style[x->style].flags & ST_BOLD))) a.r0++;
    }
    if (a.r1 - a.r0 < 1) { info(ZTI_INFO, 400, "Put the cursor in the column to sort by, or choose the rows"); return; }
    if (bk_merges(H, &a)) { info(ZTI_INFO, 0, "Merged cells cannot be sorted: take them apart first (Format)"); return; }
    bk_begin(B, down ? "Sort down" : "Sort up");
    bk_sort(B, &a, key, down);
    tq_all = 1;
    done();
}
/* ---- a filter ---- */
extern const unsigned long filtimp_n, filtimp_hash;
extern char *const filtimp_tab[];
static filter_fn filt;                  /* the question's part, while its window is there: this window waits for the answer */
static int filt_col, filt_over;
static void filtered(void)              /* a filter's step ends */
{
    const struct filter *f = H->flt;
    if (f && G.top > f->r0 && bk_nhid(H, G.top, f->r1) == f->r1 - G.top + 1) G.top = f->r0 > G.fr ? f->r0 : G.fr;        /* (nothing left where the view was) */
    if (done() || !f || !f->col) return;
    say("filter: %d of %d rows shown", f->r1 - f->r0 - bk_nhid(H, f->r0 + 1, f->r1), f->r1 - f->r0);
}
static int filter_on(void)              /* a filter on the block around the cursor, or on the rows chosen */
{
    struct area a = chosen(), o;
    struct filter *f;
    if (H->flt) return 1;
    if (!bk_filter_area(B, &a, &o)) { info(ZTI_INFO, 500, "Put the cursor in a list with headings, or choose its rows"); return 0; }
    if (!(f = calloc(1, sizeof *f))) { info(ZTI_ERROR, 0, "Not enough memory"); return 0; }
    f->r0 = o.r0; f->c0 = o.c0; f->r1 = o.r1; f->c1 = o.c1;
    bk_begin(B, "Filter");
    bk_filter(B, S, f);
    if (done()) return 0;
    char t[16], u[16];
    fx_refname(o.r0, o.c0, t);
    fx_refname(o.r1, o.c1, u);
    say("filter on %s:%s", t, u);
    return 1;
}
static void filter_take(int how, struct fcol *c)
{
    filt_over = 1;
    if (!how) return;
    struct filter *f = fl_dup(H->flt, filt_col);
    if (!f) { free(c); info(ZTI_ERROR, 0, "Not enough memory"); return; }
    struct fcol **p = &f->col;
    while (*p) p = &(*p)->next;
    *p = c;
    bk_begin(B, "Filter");
    bk_filter(B, S, f);
    filtered();
}
static void filter_ask(int col)
{
    static const struct zpart_imports imp = { &filtimp_n, &filtimp_hash, filtimp_tab, 0 };
    const char *w;
    if (filt || !filter_on()) return;
    filt_col = col < H->flt->c0 || col > H->flt->c1 ? H->flt->c0 : col;
    filter_fn (*start)(void) = (filter_fn (*)(void))zpart_load(FILTER_PART, &imp, &w);
    if (!start) { info(ZTI_ERROR, 0, FILTER_PART " %s", w); return; }
    struct filterjob j = { B, S, filt_col, filter_take };
    filt = start();
    filt_over = 0;
    int r = filt(&j);
    if (r) { info(ZTI_ERROR, 0, "Not enough memory"); filt_over = 1; }
}
static void filter_gone(void) { zpart_unload((void *)filt); filt = 0; filt_over = 0; }
static void filter_again(int clear)
{
    struct filter *f = H->flt ? fl_dup(H->flt, -1) : 0;
    if (!f) { info(ZTI_INFO, 300, "There is no filter on this sheet"); return; }
    while (clear && f->col) { struct fcol *c = f->col; f->col = c->next; free(c); }
    bk_begin(B, clear ? "Show all rows" : "Filter again");
    bk_filter(B, S, f);
    filtered();
}
/* ---- a chart made, changed, moved: the part does it (chedit.c), a step at a time ---- */
static void chart_step(const char *what, int i, struct chart *c)        /* chart i (-1: a new one) is c from now on, 0: gone */
{
    bk_begin(B, what);
    int r = bk_chart(B, S, i, c);
    chh.sel = r >= 0 && r < H->nch && H->ch[r] ? r : -1;
    if (chh.sel >= 0) say("chart %d: kind %d, %d series", r, c->kind, c->nser);
    done();
}
static struct chhost *chart_host(void) { chh.b = B; chh.sh = S; return &chh; }
static void chart_ask_now(void)
{
    ch_tried = 0;
    if (chh.asked || !charts_need()) return;
    if (chp->ask(chart_host())) info(ZTI_ERROR, 0, "Not enough memory");
}
static int on_chart(int a)                     /* a chart is chosen: what the keys do with it -> 1 taken */
{
    if (chh.sel >= H->nch || !H->ch[chh.sel] || !charts_need()) { chh.sel = -1; return 0; }
    int k = a >= A_UP && a <= A_RIGHT ? a - A_UP : a >= A_SUP && a <= A_SRIGHT ? 4 + a - A_SUP : -1;
    if (k >= 0) { chp->key(chart_host(), k); return 1; }
    if (a == A_CLEAR) { chart_step("Delete the chart", chh.sel, 0); return 1; }
    if (a == A_ENTER || a == A_EDIT || a == A_CHART) { chart_ask_now(); return 1; }
    if (a == A_CANCEL) { chart_choose(-1); return 1; }
    if (a != A_CHNEXT && a != A_UNDO && a != A_REDO && a != A_SAVE) chart_choose(-1);
    return 0;
}
static void on_drag(struct zt_w *w, int x, int y, int up) { (void)w; if (chp) chp->drag(chart_host(), x, y, up); }
static int on_press(struct zt_w *w, int x, int y, int pane, int dbl)
{
    const struct filter *f = H->flt;
    int cx, cy;
    if (H->nch && charts_need() && chp->press(chart_host(), x, y, pane, dbl)) return 1;
    if (!f) return 0;
    zt_sheet_at(w, pane, f->r0, f->c0, &cx, &cy);
    if (G.tall) cy += (tall(w, f->r0) - 1) * G.lh;
    if (y < cy || y >= cy + G.rh - 1 || bk_ishid(H, f->r0)) return 0;
    for (int c = f->c0; c <= f->c1; c++) {
        int v = col_w(w, c), b = fbut(G.rh - 1);
        cx += v;
        if (x < cx - v) return 0;
        if (x < cx) {
            const int *m = bk_merged(H, f->r0, c);
            if (m && c < m[3] && c < f->c1) continue;         /* (its button is at its right end) */
            if (x < cx - 2 - b) return 0;
            filter_ask(m && m[1] >= f->c0 ? m[1] : c);
            return 1;
        }
    }
    return 0;
}
static void act(int a);
static void act_timed(int a)            /* (-v -v: where a key's time goes: the program's own, the drawing, the status line's) */
{
    unsigned t0 = sys_hrtime(), t1, t2, t3;
    act(a);
    t1 = sys_hrtime();
    dpy_flush();
    t2 = sys_hrtime();
    if (status_due) status();
    t3 = sys_hrtime();
    dpy_flush();
    say("%s: %u us, drawn %u, status %u, drawn %u", actname[a], usec(t1 - t0), usec(t2 - t1), usec(t3 - t2), usec(sys_hrtime() - t3));
}
static void act(int a)
{
    if (editing && a > A_CLEAR && !commit()) return;
    int p, q;
    switch (a) {
    case A_UP: zt_sheet_goto(grid, zt_sheet_row(grid, G.cr, -1), G.cc, 0); break;
    case A_DOWN: zt_sheet_goto(grid, zt_sheet_row(grid, G.cr, 1), G.cc, 0); break;
    case A_LEFT: zt_sheet_goto(grid, G.cr, zt_sheet_col(grid, G.cc, -1), 0); break;
    case A_RIGHT: zt_sheet_goto(grid, G.cr, zt_sheet_col(grid, G.cc, 1), 0); break;
    case A_SUP: zt_sheet_goto(grid, zt_sheet_row(grid, G.ar, -1), G.ac, 1); break;
    case A_SDOWN: zt_sheet_goto(grid, zt_sheet_row(grid, G.ar, 1), G.ac, 1); break;
    case A_SLEFT: zt_sheet_goto(grid, G.ar, zt_sheet_col(grid, G.ac, -1), 1); break;
    case A_SRIGHT: zt_sheet_goto(grid, G.ar, zt_sheet_col(grid, G.ac, 1), 1); break;
    case A_PGUP: case A_PGDN:
        p = zt_sheet_page(grid, 0) * (a == A_PGUP ? -1 : 1);
        zt_sheet_scroll(grid, zt_sheet_row(grid, G.top, p), G.left);
        zt_sheet_goto(grid, zt_sheet_row(grid, G.cr, p), G.cc, 0);
        break;
    case A_PGLEFT: case A_PGRIGHT:
        zt_sheet_page(grid, &q);
        if (a == A_PGLEFT) q = -q;
        zt_sheet_scroll(grid, G.top, G.left + q);
        q += G.cc;
        zt_sheet_goto(grid, G.cr, zt_sheet_col(grid, q < 0 ? 0 : q >= FX_COLS ? FX_COLS - 1 : q, 0), 0);
        break;
    case A_EUP: edge(-1, 0, 0); break;
    case A_EDOWN: edge(1, 0, 0); break;
    case A_ELEFT: edge(0, -1, 0); break;
    case A_ERIGHT: edge(0, 1, 0); break;
    case A_SEUP: edge(-1, 0, 1); break;
    case A_SEDOWN: edge(1, 0, 1); break;
    case A_SELEFT: edge(0, -1, 1); break;
    case A_SERIGHT: edge(0, 1, 1); break;
    case A_START: zt_sheet_goto(grid, 0, 0, 0); break;
    case A_LAST: { int r, c; bk_extent(B, S, &r, &c); zt_sheet_goto(grid, r ? r - 1 : 0, c ? c - 1 : 0, 0); break; }
    case A_ALL: { int r, c; bk_extent(B, S, &r, &c); zt_sheet_select(grid, 0, 0, r ? r - 1 : 0, c ? c - 1 : 0); break; }
    case A_EDIT: begin(0); break;
    case A_ENTER: zt_sheet_goto(grid, zt_sheet_row(grid, G.cr, 1), G.cc, 0); break;
    case A_NEXT: zt_sheet_goto(grid, G.cr, zt_sheet_col(grid, G.cc, 1), 0); break;
    case A_PREV: zt_sheet_goto(grid, G.cr, zt_sheet_col(grid, G.cc, -1), 0); break;
    case A_CANCEL: zt_info(bar, 0, 0, 0, 0, 0); if (G.ar != G.cr || G.ac != G.cc) zt_sheet_goto(grid, G.cr, G.cc, 0); clip_cut = 0; break;
    case A_CLEAR: { struct area s = chosen(); bk_begin(B, "Clear"); bk_clear(B, &s); done(); break; }
    case A_UNDO: again(bk_undo(B), "undo"); break;
    case A_REDO: again(bk_redo(B), "redo"); break;
    case A_CUT: copy(1); break;
    case A_COPY: copy(0); break;
    case A_PASTE: paste(); break;
    case A_FILLD: fill(0); break;
    case A_FILLR: fill(1); break;
    case A_SERIES: series(); break;
    case A_SUM: sum(); break;
    case A_NEW: unless_changed(do_new); break;
    case A_OPEN: unless_changed(do_open); break;
    case A_SAVE: after = 0; save(); break;
    case A_SAVEAS: after = 0; save_as(0); break;
    case A_SAVEXLSX: after = 0; save_as(".xlsx"); break;
    case A_SAVEODS: after = 0; save_as(".ods"); break;
    case A_CLOSE: unless_changed(do_quit); break;
    case A_BOLD: flag("Bold", ST_BOLD); break;
    case A_ITALIC: flag("Italic", ST_ITALIC); break;
    case A_UNDER: flag("Underline", ST_UNDER); break;
    case A_WRAP: flag("Wrap the text", ST_WRAP); break;
    case A_MERGE: merge(); break;
    case A_LINET: flag("Line above", ST_LINE_T); break;
    case A_LINEB: flag("Line below", ST_LINE_B); break;
    case A_SHADE: {
        const struct cell *k = bk_cell(B, S, G.cr, G.cc);
        restyle("Shade", st_shade, !B->style[k ? k->style : 0].bg);
        break;
    }
    case A_FG: case A_FGRED: case A_FGGREEN: case A_FGBLUE: case A_FGGREY: restyle("Text colour", st_fg, (int)text_rgb[a - A_FG]); break;
    case A_BG: case A_BGYELLOW: case A_BGGREEN: case A_BGRED: case A_BGBLUE: case A_BGGREY: restyle("Fill colour", st_bg, (int)fill_rgb[a - A_BG]); break;
    case A_BOX: restyle("Box", st_lines, 1); break;
    case A_GRID: restyle("All lines", st_lines, 2); break;
    case A_NOLINES: restyle("No lines", st_lines, 0); break;
    case A_PLAIN: restyle("Plain look", st_plain, 0); break;
    case A_LEFTT: restyle("Align left", st_align, 1); break;
    case A_MIDDLE: restyle("Align in the middle", st_align, 2); break;
    case A_RIGHTT: restyle("Align right", st_align, 3); break;
    case A_GENERAL: restyle("General format", st_fmt, FMT_GENERAL); break;
    case A_NUMBER: restyle("Two decimals", st_fmt, FMT_00); break;
    case A_THOUSANDS: restyle("Thousands", st_fmt, FMT_K00); break;
    case A_PERCENT: restyle("Percent", st_fmt, FMT_PCT); break;
    case A_DATE: restyle("Date", st_fmt, FMT_DATE); break;
    case A_TIME: restyle("Time", st_fmt, FMT_TIME); break;
    case A_ROWIN: lines(0, 0); break;
    case A_COLIN: lines(1, 0); break;
    case A_ROWOUT: lines(0, 1); break;
    case A_COLOUT: lines(1, 1); break;
    case A_SHEETIN: add_sheet(); break;
    case A_SHEETOUT:
        if (B->nsh < 2) { info(ZTI_INFO, 300, "A document has at least one sheet"); break; }
        bk_begin(B, "Delete a sheet");
        bk_sheet_del(B, S);
        done();
        sheet_show(S);
        break;
    case A_SHEETNEXT: case A_SHEETPREV: keep_view(); sheet_show((S + (a == A_SHEETNEXT ? 1 : B->nsh - 1)) % B->nsh); break;
    case A_FIT: { struct area s = chosen(); for (int c = s.c0; c <= s.c1 && c < s.c0 + 200; c++) on_resize(grid, c, -1); break; }
    case A_FREEZE:
        if (G.fr || G.fc) G.fr = G.fc = 0;
        else { G.fr = G.cr < 100 ? G.cr : 0; G.fc = G.cc < 30 ? G.cc : 0; G.top = G.fr; G.left = G.fc; }
        B->saved = ++B->states;         /* (it is in the document, but no step to undo: not saved until it is) */
        show_title();
        if (G.fr + G.fc) info(ZTI_INFO, 400, "The rows above and the columns at the left of the cursor stay in view");
        zt_draw(grid);
        break;
    case A_LINES: G.lines = !G.lines; zt_draw(grid); zx_setting_set("grid-lines", G.lines ? "yes" : "no"); break;
    case A_TOOLS: tools_on = (toolbar->flags & ZWF_HIDE) != 0; show_tools(tools_on); zx_setting_set("tools", tools_on ? "yes" : "no"); break;
    case A_CALC: {
        unsigned t0 = sys_hrtime(), n = B->evals;
        int e = bk_recalc_all(B, 0);
        unsigned t = sys_hrtime() - t0;
        say("computed all %u formulas in %u us", B->evals - n, usec(t));
        redraw_touched();
        cell_show();
        if (e) info(ZTI_ERROR, 0, "Not all of it was computed: %s", why(e));
        break;
    }
    case A_GOTO: ask_field(Q_GOTO, "", "Go to"); break;
    case A_FIND: ask_field(Q_FIND, findt, "Find"); break;
    case A_FINDNEXT: find_next(); break;
    case A_REPLACE: ask_field(Q_REPLACE, findt, "Replace"); break;
    case A_WHENRED: case A_WHENYELLOW: case A_WHENGREEN:
        when_bg = fill_rgb[a == A_WHENRED ? 3 : a == A_WHENYELLOW ? 1 : 2];
        ask_field(Q_WHEN, "", "When");
        info(ZTI_INFO, 1500, "Such as >1000, <0, <>0, late, *late*; nothing takes the conditions of these cells away");
        break;
    case A_NAMEIT: { struct area s = chosen(); int i = bk_name_at(B, &s); ask_field(Q_CELLS, i >= 0 ? B->nm[i].s : "", "Name"); break; }
    case A_RENAME: ask_field(Q_NAME, H->name, "Name"); break;
    case A_FILTER:
        if (!H->flt) { if (filter_on()) info(ZTI_INFO, 500, "The arrows in the headings choose what is shown"); break; }
        bk_begin(B, "Filter off");
        bk_filter(B, S, 0);
        filtered();
        break;
    case A_FILTCOL: filter_ask(G.cc); break;
    case A_FILTAGAIN: case A_FILTALL: filter_again(a == A_FILTALL); break;
    case A_HIDE: case A_UNHIDE: {
        struct area s = chosen();
        if (a == A_UNHIDE && s.r0 == s.r1) { s.r0 = 0; s.r1 = FX_ROWS - 1; }    /* (one cell chosen: all of the sheet) */
        bk_begin(B, a == A_HIDE ? "Hide rows" : "Show rows");
        int e = bk_hide(B, S, s.r0, s.r1, a == A_HIDE);
        if (e == -EINVAL) B->err = 0;
        done();
        break;
    }
    case A_HIDECOL: case A_SHOWCOL: {
        struct area s = chosen();
        if (a == A_SHOWCOL && s.c0 == s.c1) { s.c0 = 0; s.c1 = FX_COLS - 1; }
        bk_begin(B, a == A_HIDECOL ? "Hide columns" : "Show columns");
        int e = bk_hidecols(B, S, s.c0, s.c1, a == A_HIDECOL);
        done();
        if (e == -E2BIG) { info(ZTI_INFO, 500, "Choose the columns first, %d at most", BK_HIDEMAX); break; }
        if (bk_chid(H, G.cc)) zt_sheet_goto(grid, G.cr, zt_sheet_col(grid, G.cc, 0), 0);
        break;
    }
    case A_CHART: chart_ask_now(); break;
    case A_CHNEXT: {
        int i = chh.sel, r[4];
        for (int n = H->nch; n > 0; n--) { i = (i + 1) % H->nch; if (H->ch[i]) break; }
        if (!charts()) { info(ZTI_INFO, 300, "There is no chart on this sheet"); break; }
        chart_choose(i);
        struct area a;
        ch_place(H->ch[i], &a);
        if (chart_at(i, 3, r) && (r[0] < grid->x || r[1] < grid->y || r[0] > grid->x + grid->w || r[1] > grid->y + grid->h)) zt_sheet_scroll(grid, a.r0, a.c0);
        break;
    }
    case A_SORTUP: case A_SORTDOWN: sort(a == A_SORTDOWN); break;
    case A_PRAREA: case A_PRALL: case A_PRROWS: case A_PRSIDE: case A_PRPAPER: case A_PRFIT: case A_PRLESS: case A_PRMORE: case A_PRSHOW: page_set(a); break;
    case A_PDF: case A_PDFSIDE: landscape = a == A_PDFSIDE; pdf(); break;
    case A_HELP: info(ZTI_INFO, 2000, "Type to fill a cell, = begins a formula; F2 edit, Ctrl+Z undo, Ctrl+E sum, Ctrl+D fill down; all keys: man zenith-sheet"); break;
    }
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if ((filt || chh.asked) && win && e->win == (unsigned)win->id && (e->type == EV_KEY || (e->type == EV_BUTTON && !(e->code & 0x80)) || e->type == EV_MENU || e->type == EV_CLOSE || e->type == EV_DROP)) return 1;
    if (busy) return e->type == EV_KEY || (e->type == EV_BUTTON && !(e->code & 0x80)) || e->type == EV_MENU || e->type == EV_CLOSE || e->type == EV_DROP;
    const char *old = win ? recent_pick(e, win->id) : 0;
    if (old) { snprintf(drop_p, sizeof drop_p, "%s", old); if (old[0]) unless_changed(do_drop); return 1; }
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id || (e->code & 0x80)) return 0;
    int k = keys_code(e);
    key_t = sys_hrtime();
    if (win->focus == bar) return 0;    /* (a question: its buttons) */
    if (win->focus != grid && win->focus != form_f) win->focus = grid;
    const struct kbind *b = 0;
    if (k) {
        if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
        else if (!editing && keys_prefix(&K, k)) { prefix = k; return 1; }
        else b = keys_find(&K, k, 0);
    }
    int a = b ? b->act : 0;
    if (asking) {
        if (a == A_CANCEL) answered();
        else if (a == A_ENTER) take_answer();
        else return 0;
        return 1;
    }
    if (editing) {
        if (a == A_CANCEL) { leave(); return 1; }
        if (a == A_ENTER || a == A_NEXT || a == A_PREV) { if (commit()) act(a); return 1; }
        if (a >= A_UP && a <= A_RIGHT && win->focus == grid) {
            if (wants_ref()) {          /* the arrows pick a cell for the formula */
                int r = pick_at >= 0 && pick_at + pick_n == grid->cur ? pr0 : G.cr, c = pick_at >= 0 && pick_at + pick_n == grid->cur ? pc0 : G.cc;
                if (a == A_UP || a == A_DOWN) r = zt_sheet_row(grid, r, a == A_UP ? -1 : 1);
                c += a == A_LEFT ? -1 : a == A_RIGHT;
                if (r >= 0 && c >= 0 && r < FX_ROWS && c < FX_COLS) put_ref(r, c, 0);
                return 1;
            }
            if (typed_in || a == A_UP || a == A_DOWN) { if (commit()) act(a); return 1; }
            return 0;
        }
        if (a == A_SAVE || a == A_CLOSE || a == A_OPEN || a == A_NEW || a == A_UNDO) { if (a == A_UNDO) leave(); else act(a); return 1; }
        pick_at = -1;
        return 0;                       /* (the line editor's) */
    }
    if (win->focus == form_f) return 0; /* (the click there begins the editing: the main loop) */
    if (chh.sel >= 0 && (a || (u8)e->ch[0] >= ' ') && on_chart(a)) return 1;      /* (not Shift alone) */
    if (a) { if (verbose > 1) act_timed(a); else act(a); return 1; }
    int c = (u8)e->ch[0];
    if (c < 0x20 || c == 0x7F || (e->qual & (GQ_LAMIGA | GQ_RAMIGA | GQ_CTRL))) return 0;
    begin(1);
    return 0;                           /* (the kit puts the letter in) */
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[8][18] = {
        { A_NEW, A_OPEN, 0, A_SAVE, A_SAVEAS, A_SAVEXLSX, A_SAVEODS, A_PDF, A_PDFSIDE, A_CLOSE },
        { A_UNDO, A_REDO, A_CUT, A_COPY, A_PASTE, A_CLEAR, A_FILLD, A_FILLR, A_SERIES, A_ALL, A_FIND, A_FINDNEXT, A_REPLACE, A_GOTO },
        { A_SUM, A_ROWIN, A_COLIN, A_SHEETIN, A_ROWOUT, A_COLOUT, A_SHEETOUT, A_RENAME, A_CHART, A_NAMEIT },
        { A_BOLD, A_ITALIC, A_UNDER, A_LEFTT, A_MIDDLE, A_RIGHTT, A_GENERAL, A_NUMBER, A_THOUSANDS, A_PERCENT, A_DATE, A_TIME, A_LINET, A_LINEB, A_SHADE, A_PLAIN, A_WRAP, A_MERGE },
        { A_FG, A_FGRED, A_FGGREEN, A_FGBLUE, A_FGGREY, A_BG, A_BGYELLOW, A_BGGREEN, A_BGRED, A_BGBLUE, A_BGGREY, A_BOX, A_GRID, A_NOLINES, A_WHENRED, A_WHENYELLOW, A_WHENGREEN },
        { A_SORTUP, A_SORTDOWN, A_FILTER, A_FILTCOL, A_FILTAGAIN, A_FILTALL, A_HIDE, A_UNHIDE, A_HIDECOL, A_SHOWCOL },
        { A_PRAREA, A_PRALL, A_PRROWS, A_PRSIDE, A_PRPAPER, A_PRFIT, A_PRLESS, A_PRMORE, A_PRSHOW },
        { A_TOOLS, A_LINES, A_FREEZE, A_FIT, A_CALC, A_HELP } };
    if (m >= 0 && m < 8 && item >= 0 && item < 18 && map[m][item]) act(map[m][item]);
}
static const char MENUS[] =
    "File\tNew\tOpen...\tSave\tSave as...\tSave for Excel...\tSave for LibreOffice...\tPDF...\tPDF on its side...\tClose\n"
    "Edit\tUndo\tRedo\tCut\tCopy\tPaste\tClear\tFill down\tFill right\tFill series\tSelect all\tFind...\tFind next\tReplace...\tGo to...\n"
    "Insert\tSum\tRow\tColumn\tSheet\tDelete row\tDelete column\tDelete sheet\tRename the sheet...\tChart...\tName these cells...\n"
    "Format\tBold\tItalic\tUnderline\tLeft\tMiddle\tRight\tGeneral\tTwo decimals\tThousands\tPercent\tDate\tTime\tLine above\tLine below\tShade\tPlain\tWrap the text\tMerge the cells\n"
    "Colours\tText as usual\tRed text\tGreen text\tBlue text\tGrey text\tNo fill\tYellow fill\tGreen fill\tRed fill\tBlue fill\tGrey fill\tBox around\tAll lines\tNo lines\tRed when...\tYellow when...\tGreen when...\n"
    "Data\tSort up\tSort down\tFilter\tFilter this column...\tFilter again\tShow all\tHide rows\tShow hidden rows\tHide columns\tShow hidden columns\n"
    "Page\tPrint only these cells\tPrint the whole sheet\tThese rows on every page\tUpright or on its side\tA4 or Letter\tFitted or full size\tNarrower margins\tWider margins\tShow what is set\n"
    "View\tTools\tGrid lines\tFreeze at the cursor\tFit the column\tRecalculate\tHelp\n";
static void on_close(struct zt_win *w) { (void)w; act(A_CLOSE); }
static void b_act(struct zt_w *w) { act((int)(long)w->user); if (win->focus != bar) win->focus = grid; }
static void tab_chosen(struct zt_w *w)
{
    int v = w->value;
    win->focus = grid;
    if (!commit()) { w->value = S; zt_draw(w); return; }
    keep_view();
    sheet_show(v);
}
static void f_return(struct zt_w *w) { (void)w; if (asking) take_answer(); else if (editing && commit()) act(A_ENTER); }
static void theme_changed(void) { latin_ok = 0; sp.r = -1; for (int i = 0; i < B->nsh; i++) tall_old(B->sh[i], -1); if (chp) chp->theme(); }
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "grid-lines")) lines_on = strcmp(v, "no") != 0;
    else if (!strcmp(k, "tools")) tools_on = strcmp(v, "no") != 0;
    else keep_setting(k, v);
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    unsigned t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    int u = zt_th.unit, sw = dpy_w >= 800 ? 190 * u : dpy_w - 24, sh = dpy_h >= 560 ? 120 * u : dpy_h - (dpy_h < 300 ? 60 : 110);
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw > dpy_w - 16 ? dpy_w - 16 : sw;
    if (wh <= 0) wh = sh > dpy_h - 50 ? dpy_h - 50 : sh;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: keys: %s\n", ME, K.bad);
    if (!(B = bk_new())) { dprintf(2, "%s: not enough memory\n", ME); zt_end(); return 1; }
    fx_load = functions_need;
    B->touch = touch;
    B->now = now;
    H = B->sh[0];

    struct zt_w *root = zt_vbox();
    toolbar = zt_add(root, zt_hbox());
    static const struct { const char *t; int a; } tb[] = { { "Open", A_OPEN }, { "Save", A_SAVE }, { "Undo", A_UNDO }, { "Redo", A_REDO },
        { "Sum", A_SUM }, { "Bold", A_BOLD }, { "0.00", A_THOUSANDS }, { "%", A_PERCENT }, { "+ Row", A_ROWIN }, { "+ Column", A_COLIN } };
    for (int i = 0; i < (int)(sizeof tb / sizeof *tb); i++) zt_add(toolbar, zt_button(tb[i].t, b_act))->user = (void *)(long)tb[i].a;
    struct zt_w *fr = zt_add(root, zt_hbox());
    fr->flags |= ZWF_FILL;
    name_l = zt_add(fr, zt_label("A1"));
    name_l->sw = (short)(zt_textw(ZF_UI, "AA10000", 7) + 2 * u);
    form_f = zt_add(fr, zt_field(ebuf, sizeof ebuf > 65535 ? 65535 : sizeof ebuf, f_return));
    form_f->flags |= ZWF_GROW;
    bar = zt_add(root, zt_infobar());
    for (int i = 0; i < MORE; i++) { more[i] = zt_add(root, zt_label(more_t[i])); more[i]->flags |= ZWF_HIDE; }
    G.rows = FX_ROWS;
    G.cols = FX_COLS;
    G.lines = (u8)lines_on;
    G.colw = col_w;
    G.cell = draw_cell;
    G.joined = joined;
    G.moved = moved;
    G.resize = on_resize;
    G.high = on_high;
    G.pick = on_pick;
    G.ended = on_ended;
    G.typed = on_typed;
    G.press = on_press;
    G.drag = on_drag;
    grid = chh.grid = zt_add(root, zt_sheet(&G, on_open));
    struct zt_w *fo = zt_add(root, zt_hbox());
    fo->flags |= ZWF_FILL;
    tab_name[0] = "Sheet1";
    tabs = zt_add(fo, zt_segment(tab_name, 1, 0, tab_chosen));
    stat_l = zt_add(fo, zt_label(""));
    stat_l->flags |= ZWF_GROW | ZWF_RIGHT | ZWF_DIM | ZWF_SMALL;
    if (tools_on < 0 ? wh < 260 : !tools_on) toolbar->flags |= ZWF_HIDE;
    strcpy(title, "Untitled - Sheet");
    win = zt_window_at(title, root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = grid;
    zt_event_hook = keyhook;
    zt_theme_hook = theme_changed;
    recent_load(ME);
    recent_menu(win->id, MENUS);
    zt_accept_drops(win, on_drop);
    cell_show();
    if (a < argc) open_file(argv[a]);
    keep_start(ME);
    kui.bar = bar;
    keep_ask(&kui);
    zt_step(0);
    say("shown in %u ms (%dx%d)", (sys_hrtime() - t0) / 709u, win->w, win->h);
    while (!quit) {
        recent_see(path, win->id, MENUS);
        charts_go();
        if (fn_why) functions_told();
        if (filt_over) filter_gone();   /* (its window closed in the last pass: nothing of it is left) */
        if (status_due) status();
        if (bar->flags & ZWF_HIDE) more_off();
        int r = keep_tick(changed(), B->edits, path, keep_pack);
        if (r < 0) info(ZTI_WARN, 0, "The unsaved work cannot be kept: %s", why(r));
        else if (r) say("kept");
        if (zt_step(keep_wait()) < 0) break;    /* (only that happens by the clock: asleep until an event) */
        if (win->focus == form_f) field_all = 1;
        if (asking && win->focus != form_f) answered();         /* (a click elsewhere) */
        if (win->focus == form_f && !editing && !asking) begin(0), win->focus = form_f, typed_in = 0;
        if (editing && win->focus == form_f && (form_f->len != grid->len || form_f->cur != grid->cur)) {   /* typed in the field: the cell shows it */
            grid->len = form_f->len;
            grid->cur = form_f->cur;
            zt_sheet_edit(grid, 0, -1, 0);
            dpy_flush();
        }
        if (key_t && verbose) {
            unsigned t = sys_hrtime() - key_t;
            say("key to screen %u us%s", usec(t), editing ? " (typing)" : "");
        }
        key_t = 0;
    }
    if (quit || !changed()) keep_drop();
    else if (keep_minutes) keep_now(path, keep_pack);     /* (the display is gone) */
    zx_size_save(ME, win->w, win->h);
    say("closed");
    zt_end();
    return 0;
}
