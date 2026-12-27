/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write: Zenith's word processor (DESIGN D127 6.4, docs/d127-office.md 20-21; docs/man/zenith-write.txt). The
 * window is made of the kit's classes: the tools, a ruler, the page view (a zt_docview) and a status line; only the
 * pages' contents are drawn here. The document, its lines and pages are wdoc.c's and wlay.c's; this file is the view:
 * what is where on the screen, the cursor, what a key does. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "../ztools/zx.h"
#include "wdoc.h"
#include "wfont.h"
#include "wview.h"
#include "wfile.h"
#include "wprint.h"
#include "iff.h"
#include "keep.h"
#include "../recent.h"
#include "../lib/zpart.h"
#include <stdarg.h>

#define ME "zenith-write"
#ifndef FONT_DIR
#define FONT_DIR "/usr/share/fonts/truetype/"
#endif
static const char USAGE[] = "usage: zenith-write [-v] [-at X Y] [-size W H] [FILE]\n       zenith-write -K\n";
int wv_verbose;
static int quit;
void wv_say(const char *fmt, ...)
{
    if (!wv_verbose) return;
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}
#define say wv_say

/* ================================================================ the state */
struct wdoc *D;
struct wlay L;
struct wpos cur, anc;                   /* the cursor; where what is chosen began (the same: nothing chosen) */
static int pend = -1;                   /* the looks the next typed letter gets (-1: those at the cursor) */
static int wantx = -1;                  /* where Up and Down aim (1/1000 point; -1: the cursor's) */
static int cur_after;                   /* the cursor at a line's end stands at the next line's beginning */
char wv_path[256];
static char left_out[700];
static int busy;
static unsigned key_at, key_e, last_key;
static int zoom_mode = 0, zoom_pct = 100;       /* 0 the paper's width fitted, 1 the text's, 2 zoom_pct */
static int ruler_on = 1, tools_on = -1, status_due = 1;
static int words_n = -1;
static unsigned words_at;

struct zt_win *win;
static struct zt_w *toolbar, *bar, *ruler, *view, *stat_l, *ask_row, *ask_l, *ask_f;
static char stat_t[200], title[300], ask_t[120], ask_buf[256];
#define MORE 5
static struct zt_w *more[MORE];
static char more_t[MORE][200];

static unsigned usec(unsigned t) { return t < 4000000u ? t * 1000u / 709u : t / 709u * 1000u; }
static void more_off(void)
{
    if (!more[0] || more[0]->flags & ZWF_HIDE) return;
    for (int i = 0; i < MORE; i++) more[i]->flags |= ZWF_HIDE;
    if (win) zt_relayout(win);
}
void wv_info(int kind, int ticks, const char *fmt, ...)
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
#define info wv_info
/* a message of any length: as much as fits beside the buttons in the bar, the rest in lines below it (as zenith-sheet) */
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
        while (t[n] && n < 190) {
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
    if (*t) strcpy(more_t[MORE - 1] + (strlen(more_t[MORE - 1]) > 190 ? 190 : strlen(more_t[MORE - 1])), " ...");
    zt_info(bar, kind, first, b, nb, fn);
    zt_relayout(win);
}
static const char *why(int e) { return e == -ENOMEM ? "not enough memory" : e == -E2BIG ? "the paragraph would be longer than 65000 bytes" : zstrerror(e) ? zstrerror(e) : "failed"; }
static const char *base_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static int changed(void) { return D->edits != D->saved; }
static void show_title(void)
{
    static char t[300];
    snprintf(t, sizeof t, "%s%s - Write", changed() ? "*" : "", wv_path[0] ? base_of(wv_path) : "Untitled");
    if (!win || !strcmp(t, title)) return;
    strcpy(title, t);
    dpy_title(win->id, title);
}

/* ================================================================ fonts: their numbers for the lines, the server's for the screen */
/* the files of /usr/share/fonts/truetype, by face: Go and its kin are always there; a serif when a package brought one */
static const char *const face_file[WFA_N] = { "go", "go-medium", "go-mono", 0, "serif", "serif-bold" };
static struct wface faces[WFA_N];
static int face_ok[WFA_N];
static u8 face_file_tried[WFA_N];
int wv_family(const char *n)
{
    static const char *const mono[] = { "Mono", "Courier", "Consol", "Typewriter", "Fixed", 0 };
    static const char *const serif[] = { "Serif", "Times", "Georgia", "Garamond", "Cambria", "Palatino", "Bookman", "Century", "Roman", "Minion", "Caslon", "Baskerville", 0 };
    if (strstr(n, "Sans")) return strstr(n, "Mono") ? 1 : 0;
    for (int i = 0; mono[i]; i++) if (strstr(n, mono[i])) return 1;
    for (int i = 0; serif[i]; i++) if (strstr(n, serif[i])) return 2;
    return 0;
}
const char *wv_face_path(int i)
{
    static char p[80];
    if (i < 0 || i >= WFA_N || !face_file[i] || !face_ok[i]) i = (i & 1) && face_ok[WFA_SANS_B] && i != WFA_MONO_B ? WFA_SANS_B : i == WFA_MONO_B ? WFA_MONO : WFA_SANS;
    snprintf(p, sizeof p, FONT_DIR "%s.ttf", face_file[i]);
    return p;
}
/* a face read when a document first needs it (Go at the start: about 130 KB of file, kept only while it is read) */
static void face_load(int i)
{
    char p[80];
    unsigned n;
    unsigned t0 = sys_hrtime();
    if (i < 0 || i >= WFA_N || !face_file[i] || face_ok[i]) return;
    snprintf(p, sizeof p, FONT_DIR "%s.ttf", face_file[i]);
    char *d = zslurp(p, 4u << 20, &n);
    face_ok[i] = d && !wf_load((const unsigned char *)d, n, &faces[i]) ? 1 : -1;
    free(d);
    say("font %s: %s in %u ms", face_file[i], face_ok[i] > 0 ? "its widths read" : "not there", (sys_hrtime() - t0) / 709u);
    if (face_ok[i] < 0) face_ok[i] = 0, face_file_tried[i] = 1;
}
static const struct wface *face_want(struct wlay *l, int i)
{
    if (i < 0 || i >= WFA_N || face_file_tried[i]) return 0;
    face_file_tried[i] = 1;
    face_load(i);
    return l->face[i] = face_ok[i] ? &faces[i] : 0;
}
static void lay_attach(void)
{
    wl_init(&L, D);
    for (int i = 0; i < WFA_N; i++) L.face[i] = face_ok[i] ? &faces[i] : 0;
    L.family = wv_family;
    L.want = face_want;
}

/* the view's scale: pixels for 1000 points, across and down (the chipset's hires pixels are taller than wide) */
static int ZX = 1333, ZY = 1333;
static int tall;                        /* a screen of 640 x 256 or so */
static inline int tx(int tw) { return tw * ZX / 20000; }        /* twips across -> pixels */
static inline int ty(int tw) { return tw * ZY / 20000; }
static inline int mx(int mp) { return ((mp >> 6) * ZX + 7812) / 15625; }   /* 1/1000 point across -> pixels, the nearest (cut off, every space before a word was half a pixel short) */
int wv_tx(int tw) { return tx(tw); }
int wv_ty(int tw) { return ty(tw); }

/* the server's fonts in use: a face at a size in lines; the few used last are kept (a client may hold 12, the kit has 7) */
#define NSF 5
static struct sfont { struct dpyfont f; int id, face, italic, size; unsigned used; } sf[NSF];
static unsigned sf_clock;
static struct { short sfi; short stretch; short asc; u8 bold, ok; } *csf;       /* by character style: its font, made when first drawn */
static int ncsf;
/* a font given back, unless it is one the kit shows its own text in (the server's table holds a font once a client:
 * giving it back would take it from the kit, and its number would go to another font) */
static void sf_free(int id) { if (!zt_font_held(id)) dpy_fontfree(id); }
static void sf_drop(void)
{
    for (int i = 0; i < NSF; i++) if (sf[i].id > 0) { sf_free(sf[i].id); sf[i].id = 0; }
    free(csf);
    csf = 0;
    ncsf = 0;
}
static int sf_get(int face, int italic, int size)
{
    int lru = 0;
    for (int i = 0; i < NSF; i++) {
        if (sf[i].id > 0 && sf[i].face == face && sf[i].italic == italic && sf[i].size == size) { sf[i].used = ++sf_clock; return i; }
        if (sf[i].id <= 0 || sf[i].used < sf[lru].used) { if (!(sf[lru].id <= 0 && sf[i].id > 0)) lru = i; }
    }
    for (int i = 0; i < NSF; i++) if (sf[i].id <= 0) { lru = i; break; }
    char name[40];
    const char *fn = face_file[face] && face_ok[face] ? face_file[face] : face_file[(face & 1) && face != WFA_MONO_B && face_ok[WFA_SANS_B] ? WFA_SANS_B : face == WFA_MONO_B ? WFA_MONO : WFA_SANS];
    snprintf(name, sizeof name, "%s%s", fn, italic && zt_rgb ? "-italic" : "");
    for (int pass = 0; pass < NSF + 1; pass++) {
        struct sfont *s = &sf[lru];
        if (s->id > 0) { sf_free(s->id); s->id = 0; for (int i = 0; i < ncsf; i++) if (csf[i].sfi == lru) csf[i].ok = 0; }
        int id = dpy_fontload(name, size, zt_rgb ? DPYFN_SMOOTH : 0, &s->f);
        if (id > 0) { s->id = id; s->face = face; s->italic = italic; s->size = size; s->used = ++sf_clock; return lru; }
        if (id != -ENOSPC) break;
        int next = -1;                  /* the table is full: one more of ours given back */
        for (int i = 0; i < NSF; i++) if (sf[i].id > 0 && (next < 0 || sf[i].used < sf[next].used)) next = i;
        if (next < 0) break;
        lru = next;
    }
    return -1;
}
/* the font a character style is drawn in at this zoom -> its place in sf, -1: the kit's own font stands in */
static int cs_font(int cs)
{
    if (cs >= ncsf) {
        int n = D->ncs + 16;
        void *q = realloc(csf, (unsigned)n * sizeof *csf);
        if (!q) return -1;
        csf = q;
        memset(csf + ncsf, 0, (unsigned)(n - ncsf) * sizeof *csf);
        ncsf = n;
    }
    if (csf[cs].ok && sf[csf[cs].sfi].id > 0) { sf[csf[cs].sfi].used = ++sf_clock; return csf[cs].sfi; }
    const struct wmetric *m = wl_metric(&L, cs);
    const struct wcs *c = &D->cs[cs];
    if (!m) return -1;
    int face = 0;
    for (int i = 0; i < WFA_N; i++) if (m->f == &faces[i]) face = i;
    /* the size in lines whose em is nearest: the server fits the font's whole height (span) into its lines */
    int em64 = (m->size >> 4) * ZY / 977, lines = (em64 * m->f->span / m->f->upem + 32) >> 6;    /* (64 / 1e6 = 1 / 15625; here / 977 after >> 4) */
    if (lines < 5) lines = 5;
    if (lines > 60) lines = 60;
    int k = sf_get(face, (c->flags & WC_ITALIC) != 0, lines);
    if (k < 0) return -1;
    int got64 = lines * 64 * m->f->upem / m->f->span, s = got64 ? em64 * 2048 / got64 - 1792 : 256;
    csf[cs].sfi = (short)k;
    csf[cs].stretch = (short)(s < 0 ? 0 : s > 511 ? 511 : s);
    csf[cs].asc = (short)sf[k].f.baseline;
    csf[cs].bold = (u8)((c->flags & WC_BOLD) && (face == WFA_MONO || !face_ok[face | 1]));
    csf[cs].ok = 1;
    return k;
}

/* ---- colours: the document's made readable on the paper; pens on the chipset ---- */
static int light(unsigned c) { return (int)((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10; }
static unsigned readable(unsigned fg, unsigned bg)      /* (zenith-sheet's rule, D127 14.2) */
{
    int b = light(bg);
    for (int i = 0; i < 3 && light(fg) - b < 90 && b - light(fg) < 90; i++) fg = (fg >> 1 & 0x7F7F7F) + (b < 128 ? 0x808080 : 0);
    return fg;
}
static int pen_near(unsigned c, int not)
{
    int best = 0;
    unsigned bd = ~0u;
    for (int i = 0; i < 16; i++) {
        unsigned p = zt_th.classic[i];
        int dr = (int)(p >> 16 & 255) - (int)(c >> 16 & 255), dg = (int)(p >> 8 & 255) - (int)(c >> 8 & 255), db = (int)(p & 255) - (int)(c & 255);
        unsigned d = (unsigned)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
        if (not >= 0 && zt_th.classic[i] == zt_th.classic[not]) continue;
        if (d < bd) bd = d, best = i;
    }
    return best;
}
static unsigned paper_c, ink_c;
static int paper_pen;
static void colours(void)
{
    paper_c = zt_th.col[ZC_FIELD];
    ink_c = zt_th.col[ZC_FIELD_TEXT];
    paper_pen = zt_rgb ? 0 : pen_near(paper_c, -1);
}
unsigned wv_paper(void) { return paper_c; }
static unsigned ink_of(const struct wcs *c) { return c->col ? readable(c->col & 0xFFFFFF, paper_c) : ink_c; }
/* text in one of the server's fonts (k: sf's; -1 the kit's), its top left at x, y */
static void text_out(int k, int cs, int x, int y, unsigned fg, const char *s, int n)
{
    if (k < 0) { zt_text(win->id, ZF_UI, x, y, fg, -1, s, n); return; }
    int attr = csf[cs].bold ? TA_BOLD : 0;
    if (zt_rgb) {
        if (zt_caps.flags & DPYCAP_FRAC) attr |= TA_FRAC | TA_ANGLE(csf[cs].stretch);
        dpy_rtext(win->id, &sf[k].f, x, y, fg | 0xFF000000u, 0, attr, s, n);
    } else
        dpy_textf(win->id, &sf[k].f, x, y, pen_near(fg, paper_pen), paper_pen, attr, s, n);
}
/* ================================================================ where things are */
static int GAP = 12;                    /* between pages, and around them */
static int PW, PH, hscroll;             /* the paper in pixels; how far the view is moved right */
static int vieww(void) { return view->w - zt_th.scrollbar; }
static int paper_x(void) { int sp = vieww() - PW; return view->x + (sp > 2 * GAP ? sp / 2 : GAP) - hscroll; }
static int page_top(int page) { return GAP + page * (PH + GAP); }       /* in the document's pixels */
static int pages_known(void) { return D->npg > 0 ? D->npg : 1; }
static int total_h(void)
{
    int n = pages_known();
    if (D->paged < D->np && D->paged > 0) n = (int)((long long)n * D->np / D->paged) + 1;      /* (a guess until all are found) */
    return GAP + n * (PH + GAP);
}
struct place { int page, x, y, h, line; };       /* x, y: pixels on the paper's page */
/* the cursor's place is asked for several times a key: worked out once until something changes */
static struct { struct wpos a; int after, ok; unsigned edits; struct place pl; } cplace;
static void zoom_set(void)
{
    int w = vieww() - 2 * GAP, textw = D->su.pw - D->su.ml - D->su.mr, ox = ZX, oy = ZY;
    tall = !zt_rgb && dpy_w > 2 * dpy_h;
    if (w < 100) w = 100;
    if (zoom_mode == 0) ZX = w * 20000 / D->su.pw;
    else if (zoom_mode == 1) ZX = w * 20000 / (textw + 400);
    else ZX = 1333 * zoom_pct / 100 * zt_th.q / 2;
    if (ZX < 400) ZX = 400;
    if (ZX > 4000) ZX = 4000;
    ZY = tall ? ZX * 64 / 120 : ZX;
    PW = tx(D->su.pw);
    PH = ty(D->su.ph);
    GAP = zt_th.unit * 3;
    hscroll = 0;
    cplace.ok = 0;
    if (ZX != ox || ZY != oy || !csf) { sf_drop(); wv_obj_forget(); }
    else { free(csf); csf = 0; ncsf = 0; }         /* (the styles may be others: asked again; the server's fonts stay) */
}
/* no memory to lay out more: said once; what is laid out is shown, and typed in */
static int lay_failed;
static unsigned doc_t;                  /* (-v) when the document came */
static void short_of_memory(void)
{
    if (lay_failed) return;
    lay_failed = 1;
    info(ZTI_ERROR, 0, "Not enough memory to lay out all of the document: what follows is not shown right");
}
/* pages found as far as page `page` is whole */
static void pages_to(int page)
{
    while (D->paged < D->np && D->npg <= page + 1)
        if (wl_paginate(&L, D->paged, 6) < 0) { short_of_memory(); break; }
}
static void place_of(struct wpos a, int after, struct place *pl)
{
    struct wpara *p = D->p[a.p];
    if (D->paged <= a.p && wl_paginate(&L, a.p, 0) < 0) short_of_memory();
    if (!p->nl) wl_break(&L, p);         /* (with or without memory it has a line after this) */
    int ln = wl_line_of(p, a.o, after), pg, y;
    wl_where(&L, a.p, ln, &pg, &y);
    pl->page = pg;
    pl->line = ln;
    pl->y = ty(D->su.mt + y);
    pl->h = ty(D->su.mt + y + p->ln[ln].h) - pl->y;
    pl->x = tx(D->su.ml) + mx(wl_x(&L, p, ln, a.o));
    if (!(zt_rgb && (zt_caps.flags & DPYCAP_FRAC))) {  /* whole-pixel fonts: inside a word the cursor stands where the server puts the letters */
        struct wwalk w;
        struct wseg s;
        wl_walk(&w, &L, p, ln);
        while (wl_seg(&w, &s)) {
            if (s.kind || a.o <= s.o || a.o >= s.o + s.n) { if (s.o >= a.o) break; continue; }
            int k = cs_font(s.cs), px = 0, j;
            if (k < 0) break;
            for (int o = s.o; o < a.o; o += j) { unsigned c = wd_utf8(p->t + o, a.o - o, &j); px += c < 256 ? sf[k].f.adv[c] : sf[k].f.other; }
            pl->x = tx(D->su.ml) + mx(s.x) + px;
            break;
        }
    }
    if (p->tb) pl->x += wv_cell_x(p);
}
static int win_y(int page, int y) { return view->y + page_top(page) + y - view->top; }
/* the place under the window's x, y */
static struct wpos pos_at(int wx, int wy)
{
    int dy = wy - view->y + view->top, page = (dy - GAP / 2) / (PH + GAP);
    struct wpos a = { 0, 0 };
    if (page < 0) page = 0;
    pages_to(page);
    if (page >= D->npg) page = D->npg - 1;
    int yt = (dy - page_top(page)) * 20000 / ZY - D->su.mt, xm = (wx - paper_x()) * 15625 / ZX * 64 - D->su.ml * 50;
    int i = D->pg[page].p, line = D->pg[page].line, end_p = page + 1 < D->npg ? D->pg[page + 1].p : D->np, end_l = page + 1 < D->npg ? D->pg[page + 1].line : 0;
    int y = line ? 0 : D->p[i]->y, bi = i, bl = line, seen = 0;
    for (; i < D->np && (i < end_p || (i == end_p && line < end_l)); i++, line = 0) {
        struct wpara *p = D->p[i];
        if (!line) y = p->y + D->pf[p->pf].before;
        if (p->tb && !wv_cell_hit(p, xm)) continue;     /* (a table's row: the cell under the pointer) */
        int last = i == end_p ? end_l : p->nl;
        for (; line < last; line++) {
            if (yt < y && seen && D->p[bi]->tb) goto found;      /* (below a cell's last line, above the next row: that cell) */
            bi = i; bl = line; seen = 1;
            if (yt < y + p->ln[line].h) goto found;
            y += p->ln[line].h;
        }
    }
found:
    a.p = bi;
    if (D->p[bi]->tb) xm -= wv_cell_x(D->p[bi]) * 15625 / ZX * 64;
    a.o = wl_at(&L, D->p[bi], bl, xm);
    return a;
}

/* ================================================================ drawing */
static void damage_rect(int x, int y, int w, int h)
{
    if (y < view->y) { h -= view->y - y; y = view->y; }
    if (y + h > view->y + view->h) h = view->y + view->h - y;
    if (h > 0 && w > 0) zt_draw_part(view, x, y, w, h);
}
static void damage_line(int para, int line)
{
    int pg, y;
    const struct wpara *p = D->p[para];
    if (para >= D->paged || line >= p->nl) return;
    wl_where(&L, para, line, &pg, &y);
    int y0 = ty(D->su.mt + y), y1 = ty(D->su.mt + y + p->ln[line].h);
    damage_rect(view->x, win_y(pg, y0), vieww(), y1 - y0 + 1);
}
static void damage_all(void) { zt_draw(view); }
/* from a paragraph's line down to the view's foot */
static void damage_from(int para, int line)
{
    int pg, y;
    if (para >= D->np) { damage_all(); return; }
    if (D->paged <= para && wl_paginate(&L, para, 0) < 0) short_of_memory();
    if (line >= D->p[para]->nl) line = D->p[para]->nl ? D->p[para]->nl - 1 : 0;
    wl_where(&L, para, line, &pg, &y);
    int wy = win_y(pg, ty(D->su.mt + y));
    if (wy < view->y) wy = view->y;
    damage_rect(view->x, wy, vieww(), view->y + view->h - wy);
}
static void sel_get(struct wpos *a, struct wpos *b) { *a = anc; *b = cur; if (wd_cmp(*a, *b) > 0) { *a = cur; *b = anc; } }
static int sel_any(void) { return wd_cmp(anc, cur) != 0; }

/* one line of a paragraph at the paper's x0 (the column's left) and the window's y; cx0..cx1: only what meets it */
static void draw_line(int pi, int li, int x0, int wy, int cx0, int cx1)
{
    const struct wpara *p = D->p[pi];
    const struct wline *ln = &p->ln[li];
    struct wwalk w;
    struct wseg s;
    struct wpos sa, sb;
    int lh = ty(ln->h), base = ty(ln->asc), id = win->id;
    int s0 = -1, s1 = -1;
    if (sel_any()) {
        sel_get(&sa, &sb);
        if (pi >= sa.p && pi <= sb.p) { s0 = pi == sa.p ? sa.o : 0; s1 = pi == sb.p ? sb.o : 65536; }
    }
    if (!li) {                          /* a list's bullet or number, in the first line's indent */
        char lab[16];
        int n = wl_label(&L, p, lab);
        if (n) {
            const struct wpf *f = &D->pf[p->pf];
            int cs = p->r[0].cs, k = cs_font(cs), lx = x0 + tx(f->left + f->level * 360 + (f->first < 0 ? f->first : -360));
            if (lx < x0) lx = x0;
            text_out(k, cs, lx, wy + base - (k < 0 ? zt_font[ZF_UI].baseline : sf[k].f.baseline), ink_c, lab, n);
        }
    }
    wl_walk(&w, &L, p, li);
    while (wl_seg(&w, &s)) {
        int x = x0 + mx(s.x), xe = x0 + mx(s.x + s.w);
        if (xe < cx0 || x > cx1) continue;
        const struct wcs *c = &D->cs[s.cs];
        int chosen = s0 >= 0 && s.o < s1 && s.o + s.n > s0;
        unsigned fg = ink_of(c);
        if (c->hi && !(c->flags & WC_OBJ)) {
            if (zt_rgb) zt_fill(id, x, wy, xe - x, lh, c->hi & 0xFFFFFF);
            else if (pen_near(c->hi & 0xFFFFFF, -1) != paper_pen) dpy_xor(id, x, wy + lh - 2, xe - x, 2);       /* (few pens: a bar below) */
        }
        if (chosen && zt_rgb) {         /* what is chosen: on the theme's colour, as much of the piece as is chosen */
            int a = s.o < s0 ? mx(wl_x(&L, p, li, s0)) + x0 : x, b = s.o + s.n > s1 ? mx(wl_x(&L, p, li, s1)) + x0 : xe;
            zt_fill(id, a, wy, b - a, lh, zt_th.col[ZC_SELECT]);
            if (a == x && b == xe) fg = zt_th.col[ZC_SELECT_TEXT];
        }
        if (s.kind == 0) {
            int k = cs_font(s.cs), yy = wy + base - (k < 0 ? zt_font[ZF_UI].baseline : sf[k].f.baseline);
            if (c->flags & WC_SUPER) yy -= lh / 4;
            if (c->flags & WC_SUB) yy += lh / 8;
            if (wv_spell_on && p->spell == 2) wv_spell_marks(pi, &s, x, wy + base + 1, xe);
            text_out(k, s.cs, x, yy, fg, p->t + s.o, s.n);
        } else if (s.kind == 2)
            wv_obj_draw(c->col, x, wy + base - ty(ln->asc) + (lh - ty(ln->h)), xe - x, ty(ln->asc));
        if (c->flags & (WC_UNDER | WC_STRIKE) && s.kind != 2 && !(s.kind == 3 && s.o + s.n >= ln->end)) {
            int t = lh > 24 ? 2 : 1;
            if (c->flags & WC_UNDER) zt_fill(id, x, wy + base + 1 + t, xe - x, t, fg);
            if (c->flags & WC_STRIKE) zt_fill(id, x, wy + base - lh / 4, xe - x, t, fg);
        }
        if (chosen && !zt_rgb) {        /* pens: what is chosen is turned about */
            int a = s.o < s0 ? mx(wl_x(&L, p, li, s0)) + x0 : x, b = s.o + s.n > s1 ? mx(wl_x(&L, p, li, s1)) + x0 : xe;
            dpy_xor(id, a, wy, b - a, lh);
        }
    }
    if (s0 >= 0 && s1 > ln->end && !(pi == sb.p) && li == p->nl - 1) {         /* the paragraph's end is chosen too: a small mark */
        int x = x0 + mx(w.x);
        if (zt_rgb) zt_fill(id, x, wy, zt_th.unit, lh, zt_th.col[ZC_SELECT]); else dpy_xor(id, x, wy, zt_th.unit, lh);
    }
}
static const char *today(void)
{
    static char t[12];
    unsigned s = zlocal(sys_time());    /* (local time, as the panel shows it: D128) */
    long z = (long)(s / 86400) + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    snprintf(t, sizeof t, "%04ld-%02ld-%02ld", m <= 2 ? y + 1 : y, m, d);
    return t;
}
const char *wv_today(void) { return today(); }
/* a page's header and footer: three texts each, in the Body style */
static void draw_hf(int page, int px, int py)
{
    int cs = D->st[0].cs, k = -2;
    for (int i = 0; i < 6; i++) {
        char t[120];
        if (!D->su.hf[i][0] || (page == 0 && !D->su.first)) continue;
        wl_hf(D, i, page + 1, D->paged >= D->np ? D->npg : 0, today(), t, sizeof t);
        if (k == -2) k = cs_font(cs);
        const struct wmetric *m = wl_metric(&L, cs);
        int n = (int)strlen(t), w = 0, j, colw = D->su.pw - D->su.ml - D->su.mr;
        for (int o = 0; o < n && m; o += j) w += wl_adv(m, wd_utf8(t + o, n - o, &j));
        int x = px + tx(D->su.ml) + (i % 3 == 0 ? 0 : i % 3 == 1 ? (tx(colw) - mx(w)) / 2 : tx(colw) - mx(w));
        int y = py + (i < 3 ? ty(D->su.hd) : ty(D->su.ph - D->su.fd) - (k < 0 ? zt_font[ZF_UI].height : sf[k].f.height));
        text_out(k, cs, x, y, ink_c, t, n);
    }
}
static void caret_place(struct place *pl)
{
    if (!cplace.ok || wd_cmp(cplace.a, cur) || cplace.after != cur_after || cplace.edits != D->edits) {
        place_of(cur, cur_after, &cplace.pl);
        cplace.a = cur; cplace.after = cur_after; cplace.edits = D->edits; cplace.ok = 1;
    }
    *pl = cplace.pl;
}
static void caret_rect(int *x, int *y, int *w, int *h)
{
    struct place pl;
    caret_place(&pl);
    *x = paper_x() + pl.x - 1;
    *y = win_y(pl.page, pl.y);
    *w = zt_rgb && zt_th.q > 2 ? 3 : 2;
    *h = pl.h;
}
static unsigned paint_t, paint_n;       /* (-v) the time and the calls of paint since the last key */
static void paint1(struct zt_w *w, int x, int y, int ww, int hh);
static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    unsigned t0 = wv_verbose ? sys_hrtime() : 0;
    paint1(w, x, y, ww, hh);
    if (wv_verbose) { paint_t += sys_hrtime() - t0; paint_n++; }
}
static void paint1(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = win->id, px = paper_x(), dy0 = y - w->y + w->top, stride = PH + GAP;
    int p0 = (dy0 - GAP) / stride, p1 = (dy0 + hh) / stride;
    if (p0 < 0) p0 = 0;
    pages_to(p1);
    /* around the paper: the window's colour */
    unsigned bg = zt_th.col[ZC_WINDOW];
    if (x < px) zt_fill(id, x, y, (px < x + ww ? px : x + ww) - x, hh, bg);
    if (x + ww > px + PW) { int a = x > px + PW ? x : px + PW; zt_fill(id, a, y, x + ww - a, hh, bg); }
    int cx0 = x > px ? x : px, cx1 = x + ww < px + PW ? x + ww : px + PW;
    for (int pg = p0; pg <= p1 + 1; pg++) {
        int top = w->y + page_top(pg) - w->top;         /* the gap above each page (and below the last) */
        int a = top - GAP > y ? top - GAP : y, b = top < y + hh ? top : y + hh;
        if (pg >= D->npg) { a = top - GAP > y ? top - GAP : y; b = y + hh; }
        if (b > a && cx1 > cx0) zt_fill(id, cx0, a, cx1 - cx0, b - a, bg);
        if (pg >= D->npg) break;
        a = top > y ? top : y;
        b = top + PH < y + hh ? top + PH : y + hh;
        if (b <= a || cx1 <= cx0) continue;
        zt_fill(id, cx0, a, cx1 - cx0, b - a, paper_c);
        /* its rim: a line right and below (a sheet lying on the desk) */
        if (cx1 == px + PW) zt_fill(id, px + PW - 1, a, 1, b - a, zt_th.col[ZC_BORDER]);
        if (b == top + PH) zt_fill(id, cx0, b - 1, cx1 - cx0, 1, zt_th.col[ZC_BORDER]);
        if (cx0 == px) zt_fill(id, px, a, 1, b - a, zt_th.col[ZC_BORDER]);
        if (a == top) zt_fill(id, cx0, a, cx1 - cx0, 1, zt_th.col[ZC_BORDER]);
        if (a < top + ty(D->su.mt) || b > top + ty(D->su.ph - D->su.mb)) draw_hf(pg, px, top);
        int i = D->pg[pg].p, line = D->pg[pg].line, end_p = pg + 1 < D->npg ? D->pg[pg + 1].p : D->np, end_l = pg + 1 < D->npg ? D->pg[pg + 1].line : 0;
        int yt = 0, colx = px + tx(D->su.ml);
        for (; i < D->np && (i < end_p || (i == end_p && line < end_l)); i++, line = 0) {
            struct wpara *p = D->p[i];
            if (!line) yt = p->y + D->pf[p->pf].before;
            int last = i == end_p ? end_l : p->nl, x0 = colx + (p->tb ? wv_cell_x(p) : 0);
            if (p->tb && !line) wv_cell_frame(i, px, top, a, b);
            if (top + ty(D->su.mt + yt) >= b && !p->tb) break;
            if (wv_spell_on && !p->spell && top + ty(D->su.mt + yt + p->h) > a) wv_spell_para(i);
            for (; line < last; line++) {
                int ly = top + ty(D->su.mt + yt), ly1 = top + ty(D->su.mt + yt + p->ln[line].h);
                yt += p->ln[line].h;
                if (ly1 <= a || ly >= b) continue;
                draw_line(i, line, x0, ly, cx0, cx1);
            }
        }
    }
    if (!sel_any() && win->focus == view) {
        int cx, cy, cw, ch;
        caret_rect(&cx, &cy, &cw, &ch);
        if (cx + cw > x && cx < x + ww && cy + ch > y && cy < y + hh) { if (zt_rgb) zt_fill(id, cx, cy, cw, ch, zt_th.col[ZC_ACCENT]); else dpy_xor(id, cx, cy, cw, ch); }
    }
}
static void caret_damage(void)
{
    int cx, cy, cw, ch;
    if (cur.p >= D->np) return;
    caret_rect(&cx, &cy, &cw, &ch);
    damage_rect(cx - 1, cy, cw + 2, ch);
}
/* the ruler: the column in centimetres (inches on Letter), the paragraph's indents and tab stops */
static void ruler_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = win->id, px = paper_x(), cx = px + tx(D->su.ml), cw = tx(D->su.pw - D->su.ml - D->su.mr), u = zt_th.unit;
    (void)x; (void)ww; (void)hh; (void)y;
    zt_fill(id, w->x, w->y, w->w, w->h, zt_th.col[ZC_WINDOW]);
    zt_fill(id, cx, w->y + 1, cw, w->h - 2, zt_th.col[ZC_FIELD]);
    int inch = D->su.pw == 12240, step = inch ? 1440 : 567, fh = zt_font[ZF_SMALL].height;
    for (int i = 0; i * step / (inch ? 4 : 2) <= D->su.pw - D->su.ml - D->su.mr; i++) {
        int t = i * step / (inch ? 4 : 2), X = cx + tx(t), whole = i % (inch ? 4 : 2) == 0;
        zt_fill(id, X, w->y + w->h - (whole ? w->h / 2 : w->h / 4) - 1, 1, whole ? w->h / 2 : w->h / 4, zt_th.col[ZC_DIM]);
        if (whole && i && w->h >= fh + 2 && tx(step) > 3 * u) {
            char n[8];
            snprintf(n, sizeof n, "%d", i / (inch ? 4 : 2));
            zt_text(id, ZF_SMALL, X + 2, w->y + 1, zt_th.col[ZC_DIM], -1, n, (int)strlen(n));
        }
    }
    const struct wpf *f = &D->pf[D->p[cur.p]->pf];
    int le = f->left + (f->list ? f->level * 360 : 0);
    zt_fill(id, cx + tx(le + f->first) - 1, w->y + 1, 3, w->h / 2, zt_th.col[ZC_ACCENT]);      /* the first line's beginning, the others', the right edge */
    zt_fill(id, cx + tx(le) - 1, w->y + w->h / 2, 3, w->h / 2 - 1, zt_th.col[ZC_ACCENT]);
    zt_fill(id, cx + cw - tx(f->right) - 1, w->y + w->h / 2, 3, w->h / 2 - 1, zt_th.col[ZC_ACCENT]);
    for (int i = 0; i < f->ntab; i++) { int X = cx + tx(f->tab[i] & 0x3FFF); zt_fill(id, X, w->y + w->h - u - 1, 2, u, zt_th.col[ZC_FIELD_TEXT]); zt_fill(id, X, w->y + w->h - 3, u, 2, zt_th.col[ZC_FIELD_TEXT]); }
}

/* ================================================================ the view kept right */
static int last_total = -1, ruler_pf = -1;
static void total_set(void)
{
    int t = total_h();
    if (t == last_total) return;
    last_total = t;
    view->count = t;                    /* (the kit's zt_docview_set would draw the whole view again: only its bar is another) */
    int most = t - view->h, top = view->top > most ? most : view->top;
    if (top < 0) top = 0;
    if (top != view->top) { view->top = top; zt_draw(view); }
    else zt_draw_part(view, view->x + vieww(), view->y, zt_th.scrollbar, view->h);
}
static void resized(void)
{
    static int lw = -1, lh = -1;
    if (view->w == lw && view->h == lh) return;
    int wide = view->w != lw;
    lw = view->w; lh = view->h;
    if (wide) zoom_set();               /* (a window as wide as before: the same scale, the same fonts) */
    last_total = -1;
    total_set();
}
/* the cursor kept in view: scrolled by a copy when what is drawn is still right */
static void show_cursor(void)
{
    struct place pl;
    caret_place(&pl);
    int y = page_top(pl.page) + pl.y, top = view->top, m = zt_th.unit * 2;
    total_set();
    if (y - m < top) top = y - m;
    if (y + pl.h + m > top + view->h) top = y + pl.h + m - view->h;
    int most = view->count - view->h;
    if (top > most) top = most;
    if (top < 0) top = 0;
    /* sideways, when the paper is wider than the window */
    int cx = paper_x() + pl.x, hs = hscroll;
    if (PW + 2 * GAP > vieww()) {
        if (cx < view->x + m) hs -= view->x + 8 * m - cx;
        if (cx > view->x + vieww() - m) hs += cx - (view->x + vieww() - 8 * m);
        if (hs > PW + 2 * GAP - vieww()) hs = PW + 2 * GAP - vieww();
        if (hs < 0) hs = 0;
    } else hs = 0;
    if (hs != hscroll) { hscroll = hs; damage_all(); zt_draw(ruler); }
    if (top == view->top) return;
    int d = top - view->top, ad = d < 0 ? -d : d;
    if (ad < view->h * 3 / 4 && !win->dirty && hs == hscroll) {
        int id = win->id, vw = vieww();
        dpy_clip(id, view->x, view->y, vw, view->h);
        if (d > 0) dpy_copy(id, view->x, view->y + d, vw, view->h - d, view->x, view->y);
        else dpy_copy(id, view->x, view->y, vw, view->h - ad, view->x, view->y + ad);
        dpy_clip(id, 0, 0, 0, 0);
        view->top = top;
        if (d > 0) zt_draw_part(view, view->x, view->y + view->h - d, vw, d); else zt_draw_part(view, view->x, view->y, vw, ad);
        int r = zt_th.radius;           /* the focus frame's round corners lie inside the view: the one copied along, the one copied over */
        if (r > 0) {
            zt_draw_part(view, view->x, d > 0 ? view->y + view->h - r - d : view->y + ad, r, r);
            zt_draw_part(view, view->x, d > 0 ? view->y : view->y + view->h - r, r, r);
        }
        zt_draw_part(view, view->x + vw, view->y, zt_th.scrollbar, view->h);
    } else {
        view->top = top;
        damage_all();
    }
}
static void scrolled(struct zt_w *w) { (void)w; status_due = 1; }
static void moved(void)                 /* after the cursor went somewhere */
{
    show_cursor();
    if (D->p[cur.p]->pf != ruler_pf) { ruler_pf = D->p[cur.p]->pf; if (ruler_on) zt_draw(ruler); }
    status_due = 1;
}
/* the cursor to a place; keep: what is chosen grows or shrinks (Shift) */
static void go(struct wpos a, int keep, int after)
{
    struct wpos oc = cur, oa = anc;
    int had = sel_any(), ox = 0, oy = 0, ow = 0, oh = 0, otop = view->top;
    if (!had) caret_rect(&ox, &oy, &ow, &oh);
    cur = a;
    cur_after = after;
    if (!keep) anc = a;
    pend = -1;
    moved();                            /* (first: a scroll by a copy wants nothing else waiting to be drawn) */
    if (!had) damage_rect(ox - 1, oy - (view->top - otop), ow + 2, oh);
    if (had || sel_any()) {             /* the lines between the old cursor and the new one changed their colour */
        struct wpos lo = wd_cmp(oc, cur) < 0 ? oc : cur, hi = wd_cmp(oc, cur) < 0 ? cur : oc;
        if (!keep && had) { if (wd_cmp(oa, lo) < 0) lo = oa; if (wd_cmp(oa, hi) > 0) hi = oa; }
        if (hi.p - lo.p > 60) damage_all();
        else for (int i = lo.p; i <= hi.p; i++) {
            struct wpara *p = D->p[i];
            if (i >= D->paged || !p->nl) continue;
            int l0 = i == lo.p ? wl_line_of(p, lo.o, 0) : 0, l1 = i == hi.p ? wl_line_of(p, hi.o, 0) : p->nl - 1;
            for (int k = l0; k <= l1; k++) damage_line(i, k);
        }
    }
    if (!sel_any()) caret_damage();
}

void wv_go(struct wpos a, struct wpos b) { go(a, 0, 0); go(b, 1, 0); }
void wv_damage_para(int para) { for (int k = 0; k < D->p[para]->nl; k++) damage_line(para, k); }

/* ---- a change shown: only the lines that differ when the paragraph is as high as before ---- */
#define KEEP 48
static struct { int p, nl, h, paged, eo; struct wline ln[KEEP]; u16 pf; } was;
static struct { int ok, x, y0, y1; } cov;        /* what the last after_edit asked to be drawn of the line typed in: from x to its end */
static void before_edit(int para, int o)
{
    struct wpara *p = D->p[para];
    was.p = -1;
    if (D->paged <= para) return;
    if (!p->nl || p->nl > KEEP || p->tb) return;
    was.p = para; was.nl = p->nl; was.h = p->h; was.paged = D->paged; was.eo = o; was.pf = p->pf;
    memcpy(was.ln, p->ln, p->nl * sizeof *p->ln);
}
/* after a change inside paragraph `para` at byte was.eo that made it delta bytes longer */
static void after_edit(int para, int delta)
{
    struct wpara *p = D->p[para];
    words_n = -1;
    cov.ok = 0;
    cplace.ok = 0;
    if (D->changed_from < 0) { wv_relayout(); return; }
    D->changed_from = D->np;
    if (was.p != para || p->pf != was.pf) { total_set(); damage_from(para, 0); return; }
    if (wl_break(&L, p)) { info(ZTI_ERROR, 0, "Not enough memory"); return; }
    int same = p->nl == was.nl && p->h == was.h;
    for (int i = 0; same && i < p->nl; i++) if (p->ln[i].h != was.ln[i].h) same = 0;
    if (!same) {                        /* higher or lower: what follows moves */
        int first = 0;
        while (first < p->nl && first < was.nl && p->ln[first].end < was.eo && p->ln[first].start == was.ln[first].start && p->ln[first].end == was.ln[first].end) first++;
        total_set();
        damage_from(para, first);
        return;
    }
    D->paged = was.paged;               /* (its place and everybody's after it are as they were) */
    for (int i = 0; i < p->nl; i++) {
        const struct wline *a = &was.ln[i], *b = &p->ln[i];
        int sh0 = a->start > was.eo ? delta : 0, sh1 = a->end >= was.eo + (delta < 0 ? -delta : 0) || a->end > was.eo ? delta : 0;
        int touched = was.eo >= b->start - 1 && was.eo <= b->end + (delta < 0 ? -delta : 0);
        int moved_ = a->start + sh0 != b->start || a->end + sh1 != b->end || a->nsp != b->nsp || a->last != b->last || a->asc != b->asc;
        if (!touched && !moved_ && a->w == b->w) continue;
        const struct wpf *f = &D->pf[p->pf];
        if (touched && a->start + sh0 == b->start && a->asc == b->asc && (f->align == WA_LEFT || (f->align == WA_BOTH && b->last && a->last)) && !p->tb) {
            /* a left-aligned line changed at one place: what stands before that word is as it was */
            int from = was.eo < b->end ? was.eo : b->end, pg, y;
            while (from > b->start && p->t[from - 1] != ' ' && p->t[from - 1] != '\t') from--;
            while (from > b->start && ((u8)p->t[from] & 0xC0) == 0x80) from--;
            wl_where(&L, para, i, &pg, &y);
            int x = paper_x() + tx(D->su.ml) + mx(wl_x(&L, p, i, from)) - 3, y0 = ty(D->su.mt + y), y1 = ty(D->su.mt + y + b->h);
            damage_rect(x, win_y(pg, y0), view->x + vieww() - x, y1 - y0 + 1);
            cov.ok = 1; cov.x = x; cov.y0 = win_y(pg, y0); cov.y1 = cov.y0 + y1 - y0 + 1;
        } else damage_line(para, i);
    }
}
void wv_relayout(void)                  /* everything measured and found again (the paper, a style, the zoom) */
{
    lay_failed = 0;
    cplace.ok = 0;
    wl_reset(&L);
    D->changed_from = D->np;
    zoom_set();
    last_total = -1;
    words_n = -1;
    if (cur.p >= D->np) cur = anc = wd_end(D);
    if (cur.o > D->p[cur.p]->n) cur.o = D->p[cur.p]->n;
    if (anc.p >= D->np || anc.o > D->p[anc.p]->n) anc = cur;
    place_of(cur, 0, &(struct place){ 0 });
    total_set();
    damage_all();
    zt_draw(ruler);
    status_due = 1;
}
/* after any other change from paragraph `first` on */
static void after_change(int first)
{
    words_n = -1;
    lay_failed = 0;
    cplace.ok = 0;
    if (D->changed_from < 0) { wv_relayout(); return; }
    D->changed_from = D->np;
    if (cur.p >= D->np) cur = wd_end(D);
    if (first >= D->np) first = D->np - 1;
    place_of(cur, 0, &(struct place){ 0 });
    total_set();
    damage_from(first < 0 ? 0 : first, 0);
}
void wv_redraw(int para) { after_change(para); }
void wv_go(struct wpos a, struct wpos b);
static int fail(int r)
{
    if (r < 0) info(ZTI_ERROR, 0, "Not done: %s", why(r));
    D->nomem = 0;
    return r < 0;
}

/* ================================================================ changes */
static int cs_now(void) { return pend >= 0 ? pend : wd_cs_at(D, cur); }
void wv_put(struct wpos a, struct wpos b, const char *t, int n)
{
    struct wrun r = { 0, D->p[a.p]->r[wd_run(D->p[a.p], a.o)].cs };
    struct wfpara fp = { (char *)t, &r, (u16)n, 1, 0, 0, 0, 0, 0 };
    struct wfrag f = { 1, &fp };
    wd_begin(D);
    if (fail(wd_edit(D, a, b, &f, &cur))) return;
    anc = cur;
    after_change(a.p);
    moved();
}
/* what is chosen may be taken out when it lies in one cell, or outside tables with whole tables in it */
static int sel_whole(void)
{
    struct wpos a, b;
    sel_get(&a, &b);
    const struct wpara *p = D->p[a.p], *q = D->p[b.p];
    if (p->tb == q->tb && (!p->tb || (p->row == q->row && p->col == q->col))) return 1;
    info(ZTI_WARN, 600, "What is chosen begins or ends inside a table: choose inside one cell, or from before the table to after it");
    return 0;
}
static void del_sel(void)
{
    struct wpos a, b;
    if (!sel_whole()) { anc = cur; return; }
    sel_get(&a, &b);
    if (fail(wd_edit(D, a, b, 0, &cur))) return;
    anc = cur;
    after_change(a.p);
}
static void type_text(const char *t, int n)
{
    int cs = cs_now();
    if (sel_any()) { wd_begin(D); del_sel(); }
    else if (!(D->undo && last_key && sys_ticks() - last_key < 300)) wd_begin(D);       /* (letters typed in a row are one step; a pause ends it) */
    if (t[0] == ' ') wd_begin(D);
    before_edit(cur.p, cur.o);
    int ox, oy, ow, oh, otop = view->top;
    caret_rect(&ox, &oy, &ow, &oh);
    if (fail(wd_type(D, cur, t, n, cs, &cur))) return;
    anc = cur;
    cur_after = 0;
    pend = cs;
    after_edit(cur.p, n);
    if (wv_spell_on) wv_spell_typed(cur.p, cur.o - n, n);
    /* the old and the new cursor: drawn with the line when they lie in what is drawn of it anyway */
    if (!(cov.ok && oy >= cov.y0 && oy + oh <= cov.y1 && ox >= cov.x)) damage_rect(ox - 1, oy, ow + 2, oh);
    show_cursor();
    caret_rect(&ox, &oy, &ow, &oh);
    if (!(cov.ok && view->top == otop && oy >= cov.y0 && oy + oh <= cov.y1 && ox >= cov.x)) damage_rect(ox - 1, oy, ow + 2, oh);
    status_due = 1;
    pend = -1;
}
static void newline(void)
{
    wd_begin(D);
    if (sel_any()) del_sel();
    const struct wpara *p = D->p[cur.p];
    int cs = cs_now(), end = cur.o == p->n, next = end ? D->st[p->ps].next : p->ps, pf = p->pf;
    struct wpf f = D->pf[p->pf];
    if (end && next != p->ps) { pf = D->st[next].pf; cs = D->st[next].cs; }
    else if (f.flags & WP_PAGE) { f.flags &= (u8)~WP_PAGE; pf = wd_pf(D, &f); }     /* (the new page is before the first of the two only) */
    if (f.list && !p->n && !p->tb) {    /* Return in an empty list paragraph ends the list */
        struct wpf g = D->pf[D->st[0].pf];
        if (!fail(wd_para_set(D, cur.p, cur.p, 0, &g, WF_ALL))) after_change(cur.p);
        moved();
        return;
    }
    struct wrun r = { 0, (u16)cs };
    struct wfpara fp[2] = { { (char *)"", &r, 0, 1, 0, 0, 0, 0, 0 }, { (char *)"", &r, 0, 1, (u16)next, (u16)(pf < 0 ? 0 : pf), p->tb, p->row, p->col } };
    struct wfrag fr = { 2, fp };
    int at = cur.p;
    if (fail(wd_edit(D, cur, cur, &fr, &cur))) return;
    anc = cur;
    after_change(at);
    moved();
}
static void del_char(int back)
{
    if (sel_any()) { wd_begin(D); del_sel(); moved(); return; }
    struct wpos b = back ? wd_prev(D, cur) : wd_next(D, cur), a = cur;
    if (!wd_cmp(a, b)) return;
    if (wd_cmp(a, b) > 0) { a = b; b = cur; }
    const struct wpf *f = &D->pf[D->p[cur.p]->pf];
    if (back && cur.o == 0 && f->list) {        /* Backspace at a list paragraph's beginning takes the bullet away */
        struct wpf g = *f;
        g.list = 0; g.left = 0; g.first = 0;
        wd_begin(D);
        if (!fail(wd_para_set(D, cur.p, cur.p, -1, &g, WF_LIST | WF_LEFT | WF_FIRST))) after_change(cur.p);
        moved();
        return;
    }
    if (a.p != b.p && D->p[a.p]->tb != D->p[b.p]->tb) return;  /* (a table's edge is not joined away) */
    if (a.p != b.p && D->p[a.p]->tb && (D->p[a.p]->row != D->p[b.p]->row || D->p[a.p]->col != D->p[b.p]->col)) return;
    wd_begin(D);
    if (a.p == b.p) {
        before_edit(a.p, a.o);
        caret_damage();
        if (fail(wd_edit(D, a, b, 0, &cur))) return;
        anc = cur;
        after_edit(a.p, a.o - b.o);
        if (wv_spell_on) wv_spell_typed(a.p, a.o, a.o - b.o);
    } else {
        if (fail(wd_edit(D, a, b, 0, &cur))) return;
        anc = cur;
        after_change(a.p);
    }
    cur_after = 0;
    moved();
    caret_damage();
}
static int is_wordc(unsigned c) { return c > 0x7F ? c != 0xA0 && c != WD_OBJ && !(c >= 0x2000 && c <= 0x206F) : (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z') || c == '\'' || c == '_'; }
static struct wpos word_edge(struct wpos a, int dir)
{
    const struct wpara *p = D->p[a.p];
    int k;
    if (dir > 0) {
        if (a.o >= p->n) return wd_next(D, a);
        while (a.o < p->n && is_wordc(wd_utf8(p->t + a.o, p->n - a.o, &k))) a.o += k;
        while (a.o < p->n && !is_wordc(wd_utf8(p->t + a.o, p->n - a.o, &k))) a.o += k;
    } else {
        if (a.o <= 0) return wd_prev(D, a);
        struct wpos b;
        while (a.o > 0 && (b = wd_prev(D, a), !is_wordc(wd_utf8(p->t + b.o, p->n - b.o, &k)))) a = b;
        while (a.o > 0 && (b = wd_prev(D, a), is_wordc(wd_utf8(p->t + b.o, p->n - b.o, &k)))) a = b;
    }
    return a;
}
static void up_down(int d, int keep, int pagewise)
{
    struct place pl;
    place_of(cur, cur_after, &pl);
    struct wpara *p = D->p[cur.p];
    if (wantx < 0) wantx = wl_x(&L, p, pl.line, cur.o) + (p->tb ? wv_cell_x(p) * 15625 / ZX * 64 : 0);
    int keepx = wantx;
    struct wpos a = cur;
    if (pagewise) {
        int wy = win_y(pl.page, pl.y) + d * (view->h - 3 * pl.h), top = view->top + d * (view->h - 3 * pl.h);
        int most = view->count - view->h;
        view->top = top > most ? most : top < 0 ? 0 : top;
        a = pos_at(paper_x() + tx(D->su.ml) + mx(wantx), wy - (top - view->top) + pl.h / 2);
        damage_all();
    } else {
        int ln = pl.line + d, pi = cur.p;
        if (ln < 0) { if (pi == 0) { a.o = 0; goto set; } pi--; if (D->paged <= pi) wl_paginate(&L, pi, 0); if (!D->p[pi]->nl) wl_break(&L, D->p[pi]); ln = D->p[pi]->nl - 1; }
        else if (ln >= p->nl) { if (pi + 1 >= D->np) { a.o = p->n; goto set; } pi++; if (D->paged <= pi) wl_paginate(&L, pi, 0); if (!D->p[pi]->nl) wl_break(&L, D->p[pi]); ln = 0; }
        a.p = pi;
        a.o = wl_at(&L, D->p[pi], ln, wantx - (D->p[pi]->tb ? wv_cell_x(D->p[pi]) * 15625 / ZX * 64 : 0));
        go(a, keep, a.o == D->p[pi]->ln[ln].start && ln > 0);
        wantx = keepx;
        return;
    }
set:
    go(a, keep, 0);
    wantx = keepx;
}

/* looks onto what is chosen, or onto what is typed next */
static void looks(const struct wcs *set, unsigned mask)
{
    if (!sel_any()) {
        struct wcs c = D->cs[cs_now()];
        if (mask & WM_FONT) c.font = set->font;
        if (mask & WM_SIZE) c.size = set->size;
        if (mask & WM_COL) c.col = set->col;
        if (mask & WM_HI) c.hi = set->hi;
        static const u16 bm[6][2] = { { WM_BOLD, WC_BOLD }, { WM_ITALIC, WC_ITALIC }, { WM_UNDER, WC_UNDER }, { WM_STRIKE, WC_STRIKE }, { WM_SUPER, WC_SUPER }, { WM_SUB, WC_SUB } };
        for (int j = 0; j < 6; j++) if (mask & bm[j][0]) c.flags = (u8)((c.flags & ~bm[j][1]) | (set->flags & bm[j][1]));
        c.flags &= (u8)~WC_OBJ;
        int k = wd_cs(D, &c);
        if (k >= 0) pend = k;
        if (!D->p[cur.p]->n) {          /* an empty paragraph takes it at once: its line is as high as its letters will be */
            struct wrun r = { 0, (u16)pend };
            struct wfpara fp = { (char *)"", &r, 0, 1, 0, 0, 0, 0, 0 };
            struct wfrag fr = { 1, &fp };
            wd_begin(D);
            if (!fail(wd_edit(D, cur, cur, &fr, 0))) after_change(cur.p);
        }
        status_due = 1;
        return;
    }
    struct wpos a, b;
    sel_get(&a, &b);
    wd_begin(D);
    if (fail(wd_looks(D, a, b, set, mask))) return;
    after_change(a.p);
    moved();
}
static void toggle(int flag, unsigned mask)
{
    struct wpos a, b;
    sel_get(&a, &b);
    struct wcs c = D->cs[sel_any() ? D->p[a.p]->r[wd_run(D->p[a.p], a.o)].cs : cs_now()];
    c.flags = (u8)(c.flags & flag ? 0 : flag);
    if ((flag & (WC_SUPER | WC_SUB)) && c.flags) mask = WM_SUPER | WM_SUB;
    looks(&c, mask);
}
static void para_fmt(const struct wpf *f, unsigned mask)
{
    struct wpos a, b;
    sel_get(&a, &b);
    wd_begin(D);
    if (fail(wd_para_set(D, a.p, b.p, -1, f, mask))) return;
    after_change(a.p);
    moved();
    zt_draw(ruler);
}
static void set_style(int k)
{
    struct wpos a, b;
    sel_get(&a, &b);
    wd_begin(D);
    if (fail(wd_para_set(D, a.p, b.p, k, &D->pf[D->st[k].pf], WF_ALL))) return;
    struct wpos s = { a.p, 0 }, e = { b.p, D->p[b.p]->n };
    const struct wcs *c = &D->cs[D->st[k].cs];
    wd_looks(D, s, e, c, WM_FONT | WM_SIZE | WM_BOLD | WM_COL);
    pend = -1;
    after_change(a.p);
    moved();
    zt_draw(ruler);
}
static void set_list(int kind)
{
    struct wpf f = D->pf[D->p[cur.p]->pf];
    if (f.list == kind) { f.list = 0; f.left = 0; f.first = 0; f.level = 0; }
    else { f.list = (u8)kind; f.left = 360; f.first = -360; }
    para_fmt(&f, WF_LIST | WF_LEFT | WF_FIRST | WF_LEVEL);
}
static void indent(int d)
{
    struct wpf f = D->pf[D->p[cur.p]->pf];
    if (f.list) { int l = f.level + d; f.level = (u8)(l < 0 ? 0 : l > 3 ? 3 : l); para_fmt(&f, WF_LEVEL); return; }
    int l = f.left + d * 720;
    f.left = (short)(l < 0 ? 0 : l > 7200 ? 7200 : l);
    para_fmt(&f, WF_LEFT);
}

/* ================================================================ the clipboard (D127 5.6): text for all, the piece with its looks beside it */
static char *side_file(void)
{
    static char p[300];
    const char *h = getenv("HOME");
    snprintf(p, sizeof p, "%s/.cache", h ? h : "");
    sys_mkdir(p);
    strcat(p, "/zenith-office");
    sys_mkdir(p);
    strcat(p, "/clip-write");
    return p;
}
static unsigned serial_now(char **text, int *len)
{
    struct dpyclip c;
    memset(&c, 0, sizeof c);
    c.size = sizeof c;
    if (text) { *text = 0; *len = 0; }
    if (dpy_call(DPY_CLIP, CLIP_GET, (unsigned)(unsigned long)&c, 0, 0) < 0) return 0;         /* (the chipset's server has none) */
    if (text && !strcmp(c.type, CLIP_TEXT) && c.len && (*text = malloc(c.len + 1))) {
        unsigned l;
        char tyy[16];
        int n = dpy_clip_get(tyy, *text, c.len, &l);
        *len = n < 0 ? 0 : n;
        (*text)[*len] = 0;
    }
    return c.serial;
}
static void copy(int cut)
{
    struct wpos a, b;
    struct wfrag f;
    if (!sel_any()) return;
    sel_get(&a, &b);
    if (fail(wd_copy(D, a, b, &f))) return;
    int n, m;
    char *t = wd_plain(&f, &n);
    u8 *p = 0;
    int r = t ? dpy_clip_set(CLIP_TEXT, t, (unsigned)n) : -ENOMEM;
    unsigned serial = r > 0 ? (unsigned)r : 0;
    free(t);
    if ((m = wd_frag_pack(D, &f, &p)) >= 0) {
        /* the serial goes in front: a paste takes the piece only while the clipboard still holds this copy */
        u8 *q = malloc((unsigned)m + 4);
        if (q) {
            q[0] = (u8)(serial >> 24); q[1] = (u8)(serial >> 16); q[2] = (u8)(serial >> 8); q[3] = (u8)serial;
            memcpy(q + 4, p, (unsigned)m);
            char *sfile = side_file();
            if (!iff_save(sfile, q, (unsigned)m + 4)) sys_chmod(sfile, 0600);
            free(q);
        }
        free(p);
    }
    wd_frag_free(&f);
    if (cut) { wd_begin(D); del_sel(); moved(); }
    info(ZTI_OK, 200, cut ? "Cut" : "Copied");
}
static void paste(void)
{
    char *t = 0;
    int n = 0, r = -1;
    unsigned serial = serial_now(&t, &n), sn = 0;
    struct wfrag f = { 0, 0 };
    char *s = zslurp(side_file(), 8u << 20, &sn);
    if (s && sn > 4 && ((unsigned)(u8)s[0] << 24 | (unsigned)(u8)s[1] << 16 | (unsigned)(u8)s[2] << 8 | (u8)s[3]) == serial && (serial || !t))
        r = wd_frag_unpack(D, (u8 *)s + 4, sn - 4, &f);
    free(s);
    if (r < 0) {
        if (!t || !n) { free(t); info(ZTI_INFO, 300, "Nothing to paste"); return; }
        const struct wpara *p = D->p[cur.p];
        r = wd_frag_text(&f, t, n, cs_now(), p->ps, p->pf);
    }
    free(t);
    if (fail(r)) return;
    if (D->p[cur.p]->tb) for (int i = 1; i < f.n; i++) { f.p[i].tb = D->p[cur.p]->tb; f.p[i].row = D->p[cur.p]->row; f.p[i].col = D->p[cur.p]->col; }
    struct wpos a, b;
    if (sel_any() && !sel_whole()) { wd_frag_free(&f); return; }
    sel_get(&a, &b);
    wd_begin(D);
    r = wd_edit(D, a, b, &f, &cur);
    wd_frag_free(&f);
    if (fail(r)) return;
    anc = cur;
    after_change(a.p);
    moved();
}


/* ================================================================ files */
static void (*after)(void);             /* what waits for the document to be saved or let go */
static const char *want_ext = ".zwrite";
static void newdoc(struct wdoc *d, const char *p, struct wpos at)
{
    keep_drop();                        /* (the one before it was saved, or let go) */
    wl_free(&L);
    wv_obj_forget();                    /* (its pictures made for the screen) */
    wd_free(D);
    D = d;
    lay_attach();
    cur = anc = at;
    pend = -1;
    wantx = -1;
    view->top = 0;
    snprintf(wv_path, sizeof wv_path, "%s", p);
    left_out[0] = 0;
    wd_forget(D);
    D->saved = D->edits;
    doc_t = sys_hrtime();
    wv_relayout();
    wv_spell_newdoc();
    moved();
    show_title();
}
static int kind_of(const char *p)       /* by the name: WK_* */
{
    const char *e = strrchr(base_of(p), '.');
    char t[7];
    if (!e || strlen(e) > 6) return WK_NONE;
    for (int i = 0; i < 7; i++) { t[i] = (char)tolower((u8)e[i]); if (!e[i]) break; }
    return !strcmp(t, ".docx") ? WK_DOCX : !strcmp(t, ".odt") ? WK_ODT : !strcmp(t, ".md") ? 10 : !strcmp(t, ".txt") || !strcmp(t, ".text") ? 11 : WK_NONE;
}
/* other programs' documents: their reader and writer is a part of the program, loaded for a file and given back after */
extern const unsigned long wfilesimp_n, wfilesimp_hash;
extern char *const wfilesimp_tab[];
static const char *file_name;
static void file_step(int pct)
{
    char t[120];
    snprintf(t, sizeof t, "%s %.80s: %d%%", busy == 1 ? "Reading" : "Writing", file_name, pct);
    zt_info(bar, ZTI_INFO, t, 0, 0, 0);
    zt_step(0);
}
static int other_file(struct wfilejob *j)
{
    static const struct zpart_imports imp = { &wfilesimp_n, &wfilesimp_hash, wfilesimp_tab, 0 };
    const char *w;
    wfile_fn (*start)(void) = (wfile_fn (*)(void))zpart_load(WFILES_PART, &imp, &w);
    if (!start) { snprintf(j->why, sizeof j->why, WFILES_PART " %s", w); return -ENOENT; }
    file_name = base_of(j->path);
    j->step = file_step;
    j->picsize = wv_pic_size;
    more_off();
    busy = j->write ? 2 : 1;
    int r = start()(j);
    busy = 0;
    zpart_unload((void *)start);
    if (!(bar->flags & ZWF_HIDE)) zt_info(bar, 0, 0, 0, 0, 0);
    return r;
}
static void opened_other(const char *p, int kind)
{
    static char t[900];
    static struct wfilejob j;
    unsigned t0 = sys_hrtime();
    struct wpos z = { 0, 0 };
    memset(&j, 0, sizeof j);
    j.path = p;
    j.kind = kind;
    int r = other_file(&j);
    if (r) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), j.why); return; }
    newdoc(j.d, p, z);
    snprintf(left_out, sizeof left_out, "%s", j.words);
    if (left_out[0]) {
        snprintf(t, sizeof t, "Not shown here: %s", left_out);
        info_long(ZTI_WARN, t, 0, 0, 0);
    }
    say("opened %s: %d paragraphs in %u ms", base_of(p), D->np, (sys_hrtime() - t0) / 709u);
}
static void open_file(const char *p)
{
    unsigned n = 0, t0 = sys_hrtime();
    u8 h[40];
    int fd = sys_open(p, O_RDONLY), k = fd < 0 ? 0 : sys_read(fd, h, sizeof h);
    struct wpos at = { 0, 0 };
    struct wdoc *d;
    if (fd >= 0) sys_close(fd);
    if (k == sizeof h && h[0] == 'P' && h[1] == 'K' && h[2] == 3 && h[3] == 4) { opened_other(p, !memcmp(h + 30, "mimetype", 8) ? WK_ODT : WK_DOCX); return; }
    if (k >= 4 && h[0] == 0xD0 && h[1] == 0xCF && h[2] == 0x11 && h[3] == 0xE0) {
        info(ZTI_ERROR, 0, "%s: Word's old kind (.doc), or locked with a password: not read here", base_of(p));
        return;
    }
    char *t = zslurp(p, 32u << 20, &n);
    if (!t) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), zwhy("not opened")); return; }
    if (n >= 12 && !memcmp(t, "FORM", 4)) d = wd_unpack((u8 *)t, n, 0, 0);       /* (shown from its beginning, as other programs do: the first page is all that is laid out) */
    else {
        /* text that is not UTF-8 is read as Latin-1 */
        int bad = 0, kk;
        for (unsigned i = 0; i < n && !bad; i += (unsigned)kk) if (wd_utf8(t + i, (int)(n - i), &kk) == 0xFFFD && (u8)t[i] != 0xEF) bad = 1;
        if (bad) {
            char *u = malloc(n * 2 + 1);
            unsigned m = 0;
            if (u) { for (unsigned i = 0; i < n; i++) m += (unsigned)wd_put8(u + m, (u8)t[i]); free(t); t = u; n = m; }
        }
        d = wd_from_text(t, n, kind_of(p) == 10);
    }
    free(t);
    if (!d) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), wd_why); return; }
    newdoc(d, p, at);
    if (wd_cut) info(ZTI_WARN, 0, "%d paragraphs were longer than 65000 bytes and are cut in two", wd_cut);
    say("opened %s: %d paragraphs in %u ms", base_of(p), D->np, (sys_hrtime() - t0) / 709u);
}
static int saved_other(const char *p, int kind)
{
    static char t[900];
    static struct wfilejob j;
    unsigned t0 = sys_hrtime();
    memset(&j, 0, sizeof j);
    j.path = p;
    j.kind = kind;
    j.write = 1;
    j.d = D;
    wl_paginate(&L, -1, 1 << 30);       /* (lists' numbers) */
    int r = other_file(&j);
    if (r) { info(ZTI_ERROR, 0, "%s was not saved: %s", base_of(p), j.why); return 0; }
    if (p != wv_path) snprintf(wv_path, sizeof wv_path, "%s", p);
    D->saved = D->edits;
    show_title();
    if (j.words[0] || left_out[0]) {
        snprintf(t, sizeof t, "Saved %s, without: %s%s%s", base_of(p), left_out, j.words[0] && left_out[0] ? ", " : "", j.words);
        info_long(ZTI_WARN, t, 0, 0, 0);
    } else info(ZTI_OK, 300, "Saved %s", base_of(p));
    left_out[0] = 0;
    say("saved %s in %u ms", base_of(p), (sys_hrtime() - t0) / 709u);
    return 1;
}
static int save_to(const char *p)
{
    int kind = kind_of(p), n;
    void *d;
    unsigned t0 = sys_hrtime();
    if (kind == WK_DOCX || kind == WK_ODT) return saved_other(p, kind);
    if (kind >= 10) { wl_paginate(&L, -1, 1 << 30); d = wd_to_text(D, kind == 10, &n); if (!d) n = -ENOMEM; }
    else n = wd_pack(D, cur, zoom_mode == 2 ? zoom_pct : zoom_mode, (u8 **)&d);
    int r = n < 0 ? n : iff_save(p, d, (unsigned)n);
    if (n >= 0) free(d);
    if (r) { info(ZTI_ERROR, 0, "%s was not saved: %s", base_of(p), why(r)); return 0; }
    if (p != wv_path) snprintf(wv_path, sizeof wv_path, "%s", p);
    left_out[0] = 0;
    D->saved = D->edits;
    show_title();
    if (kind >= 10) info(ZTI_WARN, 800, kind == 10 ? "Saved as Markdown: headings, lists, bold and italic; the other looks are not in the file" : "Saved as plain text: without any looks");
    else info(ZTI_OK, 300, "Saved %s", base_of(p));
    say("saved %s: %d bytes in %u ms", base_of(p), n, (sys_hrtime() - t0) / 709u);
    return 1;
}
static void save(void);
static void saved_as(const char *p)
{
    void (*f)(void) = after;
    if (!p) { after = 0; return; }
    char t[256];
    snprintf(t, sizeof t, "%s%s", p, strchr(base_of(p), '.') ? "" : want_ext);
    if (left_out[0] && !strcmp(t, wv_path)) { save(); return; }
    after = 0;
    if (save_to(t) && f) f();
}
static const char *dir_now(void)
{
    static char d[256];
    if (wv_path[0] && strrchr(wv_path, '/')) { snprintf(d, sizeof d, "%s", wv_path); char *s = strrchr(d, '/'); s[s == d] = 0; return d; }
    const char *h = getenv("HOME");
    return h ? h : "/";
}
static void save_as(const char *ext)    /* 0: the name it has */
{
    char t[220];
    snprintf(t, sizeof t, "%.200s", wv_path[0] ? base_of(wv_path) : "");      /* (a new document: the name is typed, its ending added) */
    want_ext = ext ? ext : ".zwrite";
    if (ext && t[0]) { char *d = strrchr(t, '.'); strcpy(d ? d : t + strlen(t), ext); }
    zt_choose("Save as", dir_now(), t, 1, saved_as);
}
static void save_now(void)
{
    void (*f)(void) = after;
    after = 0;
    if (save_to(wv_path) && f) f();
}
static void save_answer(struct zt_w *w)
{
    int v = w->value;
    more_off();
    zt_info(bar, 0, 0, 0, 0, 0);
    win->focus = view;
    if (v == 0) save_now();
    else if (v == 1) save_as(".zwrite");
    else after = 0;
}
static void save(void)
{
    static const char *const b[] = { "Save", "Save as Write's...", "Cancel" };
    static char t[900];
    if (!wv_path[0]) { save_as(0); return; }
    if (!left_out[0]) { save_now(); return; }
    snprintf(t, sizeof t, "%s loses what Write does not keep: %s", base_of(wv_path), left_out);
    info_long(ZTI_WARN, t, b, 3, save_answer);
}
static void ask_answer(struct zt_w *w)
{
    int v = w->value;
    void (*f)(void) = after;
    zt_info(bar, 0, 0, 0, 0, 0);
    win->focus = view;
    if (v == 0) { save(); return; }
    after = 0;
    if (v == 1 && f) f();
}
static void unless_changed(void (*f)(void))
{
    static const char *const b[] = { "Save", "Do not save", "Cancel" };
    if (!changed()) { f(); return; }
    after = f;
    more_off();
    zt_info(bar, ZTI_WARN, "The document has changes that are not saved", b, 3, ask_answer);
}
static void do_quit(void) { quit = 1; }
static void do_new(void)
{
    struct wdoc *d = wd_new();
    struct wpos z = { 0, 0 };
    if (!d) { info(ZTI_ERROR, 0, "Not enough memory"); return; }
    newdoc(d, "", z);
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
    int k = (int)strlen(drop_p);
    if (k > 4 && (!strcmp(drop_p + k - 4, ".png") || !strcmp(drop_p + k - 4, ".jpg") || !strcmp(drop_p + k - 5, ".jpeg"))) { wv_picture(drop_p); return; }
    unless_changed(do_drop);
}
/* the work in no file, kept (keep.h) */
static int keep_pack(u8 **d) { return wd_pack(D, cur, zoom_mode == 2 ? zoom_pct : zoom_mode, d); }
static int keep_take(const char *p, u8 *b, unsigned n)
{
    struct wpos z = { 0, 0 };
    struct wdoc *d = wd_unpack(b, n, 0, 0);
    if (!d) { info(ZTI_ERROR, 0, "The unsaved work: %s", wd_why); return -1; }
    newdoc(d, kind_of(p) == WK_NONE ? p : "", z);         /* (another program's file: what it had besides is not in here) */
    D->saved = D->edits - 1;
    show_title();
    say("kept work back: %d paragraphs", D->np);
    return 0;
}
static unsigned keep_edits(void) { return D->edits; }
static void keep_done(void) { win->focus = view; }
static struct keep_ui kui = { 0, keep_take, unless_changed, keep_edits, keep_done };
/* a PDF: how a document is printed. The writer is a part of the program, loaded for it and given back after */
extern const unsigned long wpdfimp_n, wpdfimp_hash;
extern char *const wpdfimp_tab[];
static void pdf_page(int n, int of)
{
    if (of < 2 || n % 5) return;
    info(ZTI_INFO, 0, "Page %d of %d", n, of);
    zt_step(0);
}
static void pdf_to(const char *p)
{
    static const struct zpart_imports imp = { &wpdfimp_n, &wpdfimp_hash, wpdfimp_tab, 0 };
    if (!p) return;
    char t[256];
    const char *w;
    unsigned t0 = sys_hrtime();
    snprintf(t, sizeof t, "%s%s", p, strstr(base_of(p), ".pdf") ? "" : ".pdf");
    wl_paginate(&L, -1, 1 << 30);
    wpdf_fn (*start)(void) = (wpdf_fn (*)(void))zpart_load(WPDF_PART, &imp, &w);
    if (!start) { info(ZTI_ERROR, 0, "No PDF: " WPDF_PART " %s (the package zenith-write brings it)", w); return; }
    static char fp[WFA_N][80];
    struct wpdfjob j;
    memset(&j, 0, sizeof j);
    j.path = t;
    j.title = wv_path[0] ? base_of(wv_path) : "Untitled";
    j.l = &L;
    for (int i = 0; i < WFA_N; i++) { snprintf(fp[i], sizeof fp[i], "%s", wv_face_path(i)); j.face[i] = fp[i]; }
    j.date = today();
    j.page = pdf_page;
    j.picture = wv_pic_rgb;
    busy = 2;
    int r = start()(&j);
    busy = 0;
    zpart_unload((void *)start);
    if (r) info(ZTI_ERROR, 0, "%s was not written: %s", base_of(t), r == -ENOENT ? "the font Go is not there" : why(r));
    else info(ZTI_OK, 600, "%s: %d page%s", base_of(t), j.pages, j.pages == 1 ? "" : "s");
    say("pdf %s: %d pages in %u ms", base_of(t), j.pages, (sys_hrtime() - t0) / 709u);
}
static void pdf(void)
{
    char t[200];
    snprintf(t, sizeof t, "%s", wv_path[0] ? base_of(wv_path) : "untitled");
    char *d = strrchr(t, '.');
    if (d) *d = 0;
    strcat(t, ".pdf");
    zt_choose("PDF of this document", dir_now(), t, 1, pdf_to);
}

/* ================================================================ questions in the field below the tools */
enum { Q_NONE, Q_FIND, Q_REPLACE, Q_WITH, Q_SIZE, Q_PAPER, Q_HEADER, Q_FOOTER, Q_TABLE, Q_GOTO, Q_FONT };
static int asking;
static char find_t[100], with_t[100];
static void ask(int q, const char *label, const char *init)
{
    asking = q;
    snprintf(ask_t, sizeof ask_t, "%s", label);
    snprintf(ask_buf, sizeof ask_buf, "%s", init ? init : "");
    ask_f->len = (u16)strlen(ask_buf);
    ask_f->cur = ask_f->len;
    ask_f->top = 0;
    ask_f->xflags |= ZWX_ALL;
    ask_row->flags &= (u8)~ZWF_HIDE;
    zt_relayout(win);
    win->focus = ask_f;
    resized();
}
static void answered(void)
{
    if (!asking) return;
    asking = 0;
    ask_row->flags |= ZWF_HIDE;
    zt_relayout(win);
    win->focus = view;
    resized();
}
static void find_next(int back)
{
    struct wpos at, from = cur;
    int n;
    if (!find_t[0]) { ask(Q_FIND, "Find", ""); return; }
    if (back) { struct wpos a, b; sel_get(&a, &b); from = a; }
    if (!wd_find(D, find_t, from, back, 1, &at, &n)) {
        struct wpos z = { 0, 0 };
        if (!wd_find(D, find_t, back ? wd_end(D) : z, back, 1, &at, &n)) { info(ZTI_INFO, 400, "\"%s\" is not in the document", find_t); return; }
        info(ZTI_INFO, 300, back ? "Found again from the end" : "Found again from the beginning");
    }
    go(at, 0, 0);
    at.o += n;
    go(at, 1, 0);
}
static void rep_answer(struct zt_w *w);
static void rep_step(void)
{
    static const char *const b[] = { "Replace", "All", "Skip" };
    static char t[260];
    struct wpos at;
    int n;
    if (!wd_find(D, find_t, cur, 0, 1, &at, &n)) { info(ZTI_INFO, 400, "No more \"%s\"", find_t); win->focus = view; return; }
    go(at, 0, 0);
    at.o += n;
    go(at, 1, 0);
    snprintf(t, sizeof t, "Replace \"%s\" with \"%s\"?", find_t, with_t);
    more_off();
    zt_info(bar, ZTI_INFO, t, b, 3, rep_answer);
}
static int rep_one(void)                /* what is chosen becomes with_t, in the looks it has */
{
    struct wpos a, b;
    struct wfrag f;
    sel_get(&a, &b);
    int cs = D->p[a.p]->r[wd_run(D->p[a.p], a.o)].cs;
    if (wd_frag_text(&f, with_t, (int)strlen(with_t), cs, 0, 0)) return -1;
    f.n = 1;                            /* (no paragraphs made) */
    int r = wd_edit(D, a, b, &f, &cur);
    f.n = 1;
    wd_frag_free(&f);
    anc = cur;
    return r;
}
static void rep_answer(struct zt_w *w)
{
    int v = w->value, n = 0;
    zt_info(bar, 0, 0, 0, 0, 0);
    win->focus = view;
    if (v < 0) return;
    if (v == 0) { wd_begin(D); int at = cur.p; if (!fail(rep_one())) after_change(at < cur.p ? at : cur.p); rep_step(); return; }
    if (v == 2) { rep_step(); return; }
    wd_begin(D);
    int first = cur.p < anc.p ? cur.p : anc.p;
    do {
        if (rep_one() < 0) break;
        n++;
        struct wpos at;
        int len;
        if (!wd_find(D, find_t, cur, 0, 1, &at, &len)) break;
        anc = at; cur = at; cur.o += len;
    } while (n < 100000);
    anc = cur;
    after_change(first);
    moved();
    info(ZTI_OK, 500, "Replaced %d", n);
}
static int mm(const char **s)           /* millimetres (with a decimal) -> twips; -1 none */
{
    while (**s == ' ' || **s == '|') (*s)++;
    if (**s < '0' || **s > '9') return -1;
    int v = 0, f = 0, d = 1;
    while (**s >= '0' && **s <= '9') v = v * 10 + (*(*s)++ - '0');
    if (**s == '.' || **s == ',') { (*s)++; while (**s >= '0' && **s <= '9') { if (d < 100) { f = f * 10 + (**s - '0'); d *= 10; } (*s)++; } }
    return (v * 1440 * d + f * 1440 + 127 * d / 10) / (254 * d / 10);
}
static void take_answer(void)
{
    int q = asking;
    char t[256];
    snprintf(t, sizeof t, "%s", ask_buf);
    answered();
    if (q == Q_FIND) { snprintf(find_t, sizeof find_t, "%s", t); if (t[0]) find_next(0); }
    else if (q == Q_REPLACE) { snprintf(find_t, sizeof find_t, "%s", t); if (t[0]) ask(Q_WITH, "Replace with", with_t); }
    else if (q == Q_WITH) { snprintf(with_t, sizeof with_t, "%s", t); rep_step(); }
    else if (q == Q_SIZE) {
        const char *s = t;
        int v = 0, half = 0;
        while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
        if ((*s == '.' || *s == ',') && s[1] == '5') half = 1;
        if (v < 4 || v > 200) { info(ZTI_WARN, 500, "A size is 4 to 200 points"); return; }
        struct wcs c = { 0, 0, (u16)(v * 2 + half), 0, 0 };
        looks(&c, WM_SIZE);
    } else if (q == Q_FONT) {
        if (!t[0]) return;
        struct wcs c = { (u8)wd_font(D, t), 0, 0, 0, 0 };
        looks(&c, WM_FONT);
    } else if (q == Q_PAPER) {
        struct wsetup s = D->su;
        const char *p = t;
        while (*p == ' ') p++;
        int land = 0, w = 0, h = 0;
        if ((p[0] | 32) == 'a' && p[1] == '4') { w = 11906; h = 16838; p += 2; }
        else if ((p[0] | 32) == 'a' && p[1] == '5') { w = 8391; h = 11906; p += 2; }
        else if ((p[0] | 32) == 'l' && (p[1] | 32) == 'e') { w = 12240; h = 15840; while (*p && *p != ' ') p++; }
        else { info(ZTI_WARN, 800, "A paper is A4, A5 or Letter; then L when it lies on its side; then four margins in millimetres"); return; }
        while (*p == ' ') p++;
        if (*p == 'L' || *p == 'l') { land = 1; p++; }
        int m[4];
        for (int i = 0; i < 4; i++) { m[i] = mm(&p); if (m[i] < 0) m[i] = i ? m[i - 1] : s.ml; if (m[i] > 5000) m[i] = 5000; }
        s.pw = land ? h : w; s.ph = land ? w : h; s.landscape = (u8)land;
        s.ml = m[0]; s.mr = m[1]; s.mt = m[2]; s.mb = m[3];
        wd_begin(D);
        if (!fail(wd_setup(D, &s))) wv_relayout();
    } else if (q == Q_HEADER || q == Q_FOOTER) {
        struct wsetup s = D->su;
        const char *p = t;
        for (int i = 0; i < 3; i++) {
            const char *e = strchr(p, '|');
            int n = e ? (int)(e - p) : (int)strlen(p);
            while (n && *p == ' ') { p++; n--; }
            while (n && p[n - 1] == ' ') n--;
            snprintf(s.hf[(q == Q_FOOTER ? 3 : 0) + i], sizeof s.hf[0], "%.*s", n, p);
            p = e ? e + 1 : p + strlen(p);
        }
        wd_begin(D);
        if (!fail(wd_setup(D, &s))) wv_relayout();
    } else if (q == Q_TABLE) {
        int r = atoi(t);
        const char *s = t;
        while (*s && *s != ' ' && *s != 'x' && *s != 'X') s++;
        while (*s == ' ' || *s == 'x' || *s == 'X') s++;
        wv_table(r, atoi(s));
    } else if (q == Q_GOTO) {
        int pg = atoi(t) - 1;
        wl_paginate(&L, -1, 1 << 30);
        if (pg < 0) pg = 0;
        if (pg >= D->npg) pg = D->npg - 1;
        struct wpos a = { D->pg[pg].p, D->p[D->pg[pg].p]->ln[D->pg[pg].line].start };
        go(a, 0, 1);
    }
}

/* ================================================================ keys and menus */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_SUP, A_SDOWN, A_SLEFT, A_SRIGHT, A_WLEFT, A_WRIGHT, A_SWLEFT, A_SWRIGHT, A_LSTART, A_LEND, A_PGUP, A_PGDN,
       A_START, A_END, A_ENTER, A_BS, A_DEL, A_TAB, A_STAB, A_CANCEL, A_BREAK, A_PAGE, A_ALL, A_COPY, A_CUT, A_PASTE, A_UNDO, A_REDO, A_NEW, A_OPEN, A_SAVE, A_SAVEAS,
       A_SAVEDOCX, A_SAVEODT, A_SAVETXT, A_SAVEMD, A_PDF, A_CLOSE, A_FIND, A_FINDNEXT, A_FINDPREV, A_REPLACE, A_BOLD, A_ITALIC, A_UNDER, A_STRIKE, A_SUPER, A_SUB, A_BIGGER, A_SMALLER,
       A_SIZE, A_SANS, A_SERIF, A_MONO, A_FONT, A_BLACK, A_RED, A_BLUE, A_GREEN, A_MARK, A_PLAIN, A_BODY, A_TITLE, A_H1, A_H2, A_H3, A_BULLETS, A_NUMBERS, A_ALEFT, A_ACENTRE,
       A_ARIGHT, A_ABOTH, A_INDENT, A_OUTDENT, A_LINE1, A_LINE15, A_LINE2, A_STYLEFROM, A_PAPER, A_HEADER, A_FOOTER, A_PAGENUM, A_PICTURE, A_TABLE, A_ROWIN, A_ROWOUT, A_WORDS, A_GOTO,
       A_SPELL, A_SWEDISH, A_ENGLISH, A_NEXTWRONG, A_SUGGEST, A_ADDWORD, A_FITW, A_FITT, A_Z100, A_Z150, A_Z200, A_RULER, A_TOOLS, A_HELP, A_DELWORD, A_SPACEMORE, A_SPACELESS, A_N };
static const char *const actname[A_N] = { "none", "up", "down", "left", "right", "select-up", "select-down", "select-left", "select-right", "word-left", "word-right",
    "select-word-left", "select-word-right", "line-start", "line-end", "page-up", "page-down", "file-start", "file-end", "newline", "backspace", "delete", "tab", "back-tab", "cancel",
    "line-break", "page-break", "select-all", "copy", "cut", "paste", "undo", "redo", "new", "open", "save", "save-as", "save-as-docx", "save-as-odt", "save-as-text", "save-as-markdown",
    "pdf", "close", "find", "find-next", "find-previous", "replace", "bold", "italic", "underline", "strike", "raised", "lowered", "bigger", "smaller", "size", "sans", "serif", "mono", "font",
    "black", "red", "blue", "green", "marker", "plain", "body", "title", "heading-1", "heading-2", "heading-3", "bullets", "numbers", "left-aligned", "centred", "right-aligned", "justified",
    "indent", "outdent", "line-single", "line-one-half", "line-double", "style-from-here", "paper", "header", "footer", "page-numbers", "picture", "table", "insert-row", "delete-row",
    "word-count", "go-to-page", "spelling", "swedish", "english", "next-misspelling", "suggest", "add-word", "fit-width", "fit-text", "zoom-100", "zoom-150", "zoom-200", "ruler", "tools", "help",
    "delete-word", "space-more", "space-less" };
static const char defaults[] =
    "# zenith-write's keys (docs/man/zenith-write.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n# Other keys are typed into the text.\n[main]\n"
    "<Up> up\n<Down> down\n<Left> left\n<Right> right\n<S-Up> select-up\n<S-Down> select-down\n<S-Left> select-left\n<S-Right> select-right\n"
    "<C-Left> word-left\n<C-Right> word-right\n<C-S-Left> select-word-left\n<C-S-Right> select-word-right\n<M-Left> line-start\n<M-Right> line-end\n"
    "<M-Up> page-up\n<M-Down> page-down\n<C-Up> file-start\n<C-Down> file-end\n<Return> newline\n<BS> backspace\n<Del> delete\n<Tab> tab\n<S-Tab> back-tab\n"
    "<Esc> cancel\n<M-j> line-break\n<M-p> page-break\n<C-a> select-all\n<C-c> copy\n<C-x> cut\n<C-v> paste\n<C-z> undo\n<C-y> redo\n<C-n> new\n<C-o> open\n<C-s> save\n"
    "<F2> save\n<C-w> close\n<C-q> close\n<C-p> pdf\n<C-f> find\n<F3> find-next\n<S-F3> find-previous\n<C-r> replace\n<C-h> replace\n<C-b> bold\n<M-i> italic\n<C-u> underline\n"
    "<M-k> strike\n<M-b> bigger\n<M-s> smaller\n<M-z> size\n<F4> body\n<S-F4> title\n<F5> heading-1\n<F6> heading-2\n<S-F6> heading-3\n<M-l> bullets\n<M-n> numbers\n"
    "<C-l> left-aligned\n<C-e> centred\n<C-t> right-aligned\n<M-h> justified\n<M-m> indent\n<M-o> outdent\n<C-g> go-to-page\n<F7> spelling\n<F8> next-misspelling\n<S-F7> suggest\n"
    "<M-a> add-word\n<M-w> word-count\n<F9> ruler\n<F10> tools\n<F1> help\n<Help> help\n<C-d> delete-word\n<M-r> insert-row\n<M-f> fit-width\n<M-x> fit-text\n<M-v> save-as-docx\n<M-q> save-as-odt\n<M-g> picture\n<M-y> table\n";
static struct kbind binds[120];
static struct keyset K = { actname, A_N, binds, 0, 120, "" };

static void do_undo(int redo)
{
    struct wpos at = cur;
    int from = D->changed_from = D->np;
    (void)from;
    if (!(redo ? wd_redo(D, &at) : wd_undo(D, &at))) { info(ZTI_INFO, 200, redo ? "Nothing to redo" : "Nothing to undo"); return; }
    cur = anc = at;
    pend = -1;
    int first = D->changed_from;
    after_change(first < 0 ? 0 : first);
    moved();
    zt_draw(ruler);
}
static void size_step(int d)
{
    struct wpos a, b;
    sel_get(&a, &b);
    struct wcs c = D->cs[sel_any() ? D->p[a.p]->r[wd_run(D->p[a.p], a.o)].cs : cs_now()];
    int s = c.size + d * (c.size >= 56 ? 8 : c.size >= 24 ? 4 : 2);
    c.size = (u16)(s < 8 ? 8 : s > 400 ? 400 : s);
    looks(&c, WM_SIZE);
}
static void act(int a)
{
    struct wpos p = cur;
    struct wcs c;
    struct wpf f;
    memset(&c, 0, sizeof c);
    memset(&f, 0, sizeof f);
    if (a != A_UP && a != A_DOWN && a != A_SUP && a != A_SDOWN && a != A_PGUP && a != A_PGDN) wantx = -1;
    switch (a) {
    case A_LEFT: case A_SLEFT: if (a == A_LEFT && sel_any()) { struct wpos x, y; sel_get(&x, &y); go(x, 0, 0); } else go(wd_prev(D, cur), a == A_SLEFT, 0); break;
    case A_RIGHT: case A_SRIGHT: if (a == A_RIGHT && sel_any()) { struct wpos x, y; sel_get(&x, &y); go(y, 0, 0); } else go(wd_next(D, cur), a == A_SRIGHT, 0); break;
    case A_UP: case A_SUP: up_down(-1, a == A_SUP, 0); break;
    case A_DOWN: case A_SDOWN: up_down(1, a == A_SDOWN, 0); break;
    case A_PGUP: up_down(-1, 0, 1); break;
    case A_PGDN: up_down(1, 0, 1); break;
    case A_WLEFT: case A_SWLEFT: go(word_edge(cur, -1), a == A_SWLEFT, 0); break;
    case A_WRIGHT: case A_SWRIGHT: go(word_edge(cur, 1), a == A_SWRIGHT, 0); break;
    case A_LSTART: case A_LEND: {
        struct place pl;
        place_of(cur, cur_after, &pl);
        const struct wline *ln = &D->p[cur.p]->ln[pl.line];
        p.o = a == A_LSTART ? ln->start : ln->end;
        if (a == A_LEND && !ln->last) while (p.o > ln->start && D->p[cur.p]->t[p.o - 1] == ' ') p.o--;
        if (a == A_LEND && ln->last && p.o > ln->start && (u8)D->p[cur.p]->t[p.o - 1] == WD_BREAK) p.o--;
        go(p, 0, a == A_LSTART);
        break;
    }
    case A_START: p.p = p.o = 0; go(p, 0, 0); break;
    case A_END: go(wd_end(D), 0, 0); break;
    case A_ENTER: newline(); break;
    case A_BS: del_char(1); break;
    case A_DEL: del_char(0); break;
    case A_DELWORD: { struct wpos e = word_edge(cur, 1); if (e.p == cur.p && !sel_any()) { anc = cur; cur = e; } wd_begin(D); del_sel(); moved(); break; }
    case A_TAB: case A_STAB:
        if (D->p[cur.p]->tb) { wv_cell_next(a == A_TAB ? 1 : -1); break; }
        if (D->pf[D->p[cur.p]->pf].list && cur.o == 0) indent(a == A_TAB ? 1 : -1);
        else if (a == A_TAB) type_text("\t", 1);
        break;
    case A_BREAK: { char b = WD_BREAK; type_text(&b, 1); break; }
    case A_PAGE:
        if (sel_any()) { struct wpos x, y; sel_get(&x, &y); go(x, 0, 0); }      /* (before what is chosen; nothing is taken away) */
        if (cur.o > 0) newline();
        f = D->pf[D->p[cur.p]->pf];
        f.flags ^= WP_PAGE;
        para_fmt(&f, WF_PAGE);
        break;
    case A_ALL: p.p = p.o = 0; go(p, 0, 0); go(wd_end(D), 1, 0); break;
    case A_COPY: copy(0); break;
    case A_CUT: copy(1); break;
    case A_PASTE: paste(); break;
    case A_UNDO: do_undo(0); break;
    case A_REDO: do_undo(1); break;
    case A_NEW: unless_changed(do_new); break;
    case A_OPEN: unless_changed(do_open); break;
    case A_SAVE: save(); break;
    case A_SAVEAS: save_as(0); break;
    case A_SAVEDOCX: save_as(".docx"); break;
    case A_SAVEODT: save_as(".odt"); break;
    case A_SAVETXT: save_as(".txt"); break;
    case A_SAVEMD: save_as(".md"); break;
    case A_PDF: pdf(); break;
    case A_CLOSE: unless_changed(do_quit); break;
    case A_FIND: ask(Q_FIND, "Find", find_t); break;
    case A_FINDNEXT: find_next(0); break;
    case A_FINDPREV: find_next(1); break;
    case A_REPLACE: ask(Q_REPLACE, "Find, to replace", find_t); break;
    case A_BOLD: toggle(WC_BOLD, WM_BOLD); break;
    case A_ITALIC: toggle(WC_ITALIC, WM_ITALIC); break;
    case A_UNDER: toggle(WC_UNDER, WM_UNDER); break;
    case A_STRIKE: toggle(WC_STRIKE, WM_STRIKE); break;
    case A_SUPER: toggle(WC_SUPER, WM_SUPER); break;
    case A_SUB: toggle(WC_SUB, WM_SUB); break;
    case A_BIGGER: size_step(1); break;
    case A_SMALLER: size_step(-1); break;
    case A_SIZE: { char t[12]; int s = D->cs[cs_now()].size; snprintf(t, sizeof t, s & 1 ? "%d.5" : "%d", s / 2); ask(Q_SIZE, "Size in points", t); break; }
    case A_SANS: c.font = (u8)wd_font(D, "Go"); looks(&c, WM_FONT); break;
    case A_SERIF: c.font = (u8)wd_font(D, "Liberation Serif"); looks(&c, WM_FONT); if (!face_ok[WFA_SERIF]) info(ZTI_INFO, 600, "No serif font is installed: shown in Go, written as Liberation Serif"); break;
    case A_MONO: c.font = (u8)wd_font(D, "Go Mono"); looks(&c, WM_FONT); break;
    case A_FONT: ask(Q_FONT, "Font's name (as other programs know it)", D->font[D->cs[cs_now()].font]); break;
    case A_BLACK: looks(&c, WM_COL); break;
    case A_RED: c.col = 0x01C0392Bu; looks(&c, WM_COL); break;
    case A_BLUE: c.col = 0x011F5FBFu; looks(&c, WM_COL); break;
    case A_GREEN: c.col = 0x011E8449u; looks(&c, WM_COL); break;
    case A_MARK: c.hi = D->cs[cs_now()].hi ? 0 : 0x01FFF176u; looks(&c, WM_HI); break;
    case A_PLAIN: c = D->cs[D->st[D->p[cur.p]->ps].cs]; looks(&c, WM_FONT | WM_SIZE | WM_BOLD | WM_ITALIC | WM_UNDER | WM_STRIKE | WM_COL | WM_HI | WM_SUPER | WM_SUB); break;
    case A_BODY: case A_TITLE: case A_H1: case A_H2: case A_H3: set_style(a - A_BODY); break;
    case A_BULLETS: set_list(WL_BULLET); break;
    case A_NUMBERS: set_list(WL_NUMBER); break;
    case A_ALEFT: case A_ACENTRE: case A_ARIGHT: case A_ABOTH: f.align = (u8)(a - A_ALEFT); para_fmt(&f, WF_ALIGN); break;
    case A_INDENT: indent(1); break;
    case A_OUTDENT: indent(-1); break;
    case A_LINE1: case A_LINE15: case A_LINE2: f.line = (u16)(a == A_LINE1 ? 100 : a == A_LINE15 ? 150 : 200); para_fmt(&f, WF_LINE); break;
    case A_SPACEMORE: case A_SPACELESS: {
        int v = D->pf[D->p[cur.p]->pf].after + (a == A_SPACEMORE ? 60 : -60);
        f.after = (u16)(v < 0 ? 0 : v > 1440 ? 1440 : v);
        para_fmt(&f, WF_AFTER);
        info(ZTI_INFO, 150, "%d.%d points after the paragraph", f.after / 20, f.after % 20 / 2);
        break;
    }
    case A_STYLEFROM: {                 /* the paragraph's looks become its style's: every paragraph of the style follows */
        int k = D->p[cur.p]->ps, ocs = D->st[k].cs, opf = D->st[k].pf, ncs = wd_cs_at(D, cur), npf = D->p[cur.p]->pf;
        wd_begin(D);
        if (fail(wd_setup(D, 0))) break;
        D->st[k].cs = (u16)ncs; D->st[k].pf = (u16)npf;
        for (int i = 0; i < D->np; i++) {
            struct wpara *q = D->p[i];
            if (q->ps != k) continue;
            if (q->pf == opf && npf != opf) wd_para_set(D, i, i, -1, &D->pf[npf], WF_ALL);
            if (ncs != ocs) { struct wpos x = { i, 0 }, y = { i, q->n }; int only = 1; for (int r = 0; r < q->nr; r++) if (q->r[r].cs != ocs) only = 0; if (only) wd_looks(D, x, y, &D->cs[ncs], WM_FONT | WM_SIZE | WM_BOLD | WM_ITALIC | WM_COL); }
        }
        wv_relayout();
        info(ZTI_OK, 400, "The style %s looks like this paragraph now", D->st[k].name);
        break;
    }
    case A_PAPER: {
        char t[80];
        const struct wsetup *s = &D->su;
        int w = s->landscape ? s->ph : s->pw;
        snprintf(t, sizeof t, "%s%s %d %d %d %d", w == 12240 ? "Letter" : w == 8391 ? "A5" : "A4", s->landscape ? " L" : "", (s->ml * 254 + 7200) / 14400, (s->mr * 254 + 7200) / 14400, (s->mt * 254 + 7200) / 14400, (s->mb * 254 + 7200) / 14400);
        ask(Q_PAPER, "Paper (A4, A5, Letter; L on its side), margins in mm: left right top bottom", t);
        break;
    }
    case A_HEADER: case A_FOOTER: {
        char t[250];
        int k = a == A_FOOTER ? 3 : 0;
        snprintf(t, sizeof t, "%s | %s | %s", D->su.hf[k], D->su.hf[k + 1], D->su.hf[k + 2]);
        ask(a == A_HEADER ? Q_HEADER : Q_FOOTER, a == A_HEADER ? "Header: left | middle | right (&P page, &N pages, &D date)" : "Footer: left | middle | right (&P page, &N pages, &D date)", t);
        break;
    }
    case A_PAGENUM: {
        struct wsetup s = D->su;
        if (!strcmp(s.hf[4], "&P")) s.hf[4][0] = 0; else strcpy(s.hf[4], "&P");
        wd_begin(D);
        if (!fail(wd_setup(D, &s))) wv_relayout();
        break;
    }
    case A_PICTURE: zt_choose("Picture (PNG or JPEG)", dir_now(), 0, 0, wv_picture_chosen); break;
    case A_TABLE: ask(Q_TABLE, "Table: rows and columns", "3 3"); break;
    case A_ROWIN: wv_row(1); break;
    case A_ROWOUT: wv_row(-1); break;
    case A_WORDS: {
        int w, ch, sw, sc;
        struct wpos z = { 0, 0 }, x, y;
        wd_words(D, z, wd_end(D), &w, &ch);
        sel_get(&x, &y);
        wd_words(D, x, y, &sw, &sc);
        wl_paginate(&L, -1, 1 << 30);
        if (sel_any()) info(ZTI_INFO, 0, "Chosen: %d words, %d characters. The document: %d words, %d characters, %d paragraphs, %d pages", sw, sc, w, ch, D->np, D->npg);
        else info(ZTI_INFO, 0, "%d words, %d characters, %d paragraphs, %d pages", w, ch, D->np, D->npg);
        break;
    }
    case A_GOTO: ask(Q_GOTO, "Go to page", ""); break;
    case A_SPELL: wv_spell_toggle(); break;
    case A_SWEDISH: case A_ENGLISH: wv_spell_lang(a == A_SWEDISH ? "sv" : "en"); break;
    case A_NEXTWRONG: wv_spell_next(); break;
    case A_SUGGEST: wv_spell_suggest(); break;
    case A_ADDWORD: wv_spell_add(); break;
    case A_FITW: case A_FITT: zoom_mode = a == A_FITT; zx_setting_set("zoom", a == A_FITT ? "text" : "width"); wv_relayout(); moved(); break;
    case A_Z100: case A_Z150: case A_Z200: zoom_mode = 2; zoom_pct = a == A_Z100 ? 100 : a == A_Z150 ? 150 : 200; zx_setting_set("zoom", a == A_Z100 ? "100" : a == A_Z150 ? "150" : "200"); wv_relayout(); moved(); break;
    case A_RULER: ruler_on = !ruler_on; ruler->flags = (u8)(ruler_on ? ruler->flags & ~ZWF_HIDE : ruler->flags | ZWF_HIDE); zt_relayout(win); resized(); zx_setting_set("ruler", ruler_on ? "yes" : "no"); break;
    case A_TOOLS: tools_on = !!(toolbar->flags & ZWF_HIDE); toolbar->flags = (u8)(tools_on ? toolbar->flags & ~ZWF_HIDE : toolbar->flags | ZWF_HIDE); zt_relayout(win); resized(); zx_setting_set("tools", tools_on ? "yes" : "no"); break;
    case A_HELP: info(ZTI_INFO, 2000, "Type to write; Ctrl+B bold, Alt+I italic, F5 a heading, F4 body, Alt+L bullets, Ctrl+Z undo, Ctrl+P a PDF, F7 spelling; all keys: man zenith-write"); break;
    }
    show_title();
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (busy) return e->type == EV_KEY || (e->type == EV_BUTTON && !(e->code & 0x80)) || e->type == EV_MENU || e->type == EV_CLOSE || e->type == EV_DROP;
    const char *old = win ? recent_pick(e, win->id) : 0;
    if (old) { snprintf(drop_p, sizeof drop_p, "%s", old); if (old[0]) unless_changed(do_drop); return 1; }
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id || (e->code & 0x80)) return 0;
    int k = keys_code(e);
    key_at = sys_hrtime();
    paint_t = paint_n = 0;
    if (win->focus == bar) return 0;    /* (a question: its buttons) */
    const struct kbind *b = 0;
    if (k) {
        if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
        else if (!asking && keys_prefix(&K, k)) { prefix = k; return 1; }
        else b = keys_find(&K, k, 0);
    }
    int a = b ? b->act : 0;
    if (asking) {
        if (a == A_CANCEL) { answered(); return 1; }
        if (win->focus != ask_f) win->focus = ask_f;
        return 0;                       /* (the line editor's; Return is the field's) */
    }
    if (win->focus != view) win->focus = view;
    if (a == A_CANCEL) { if (wv_spell_menu_off()) return 1; if (sel_any()) go(cur, 0, 0); if (!(bar->flags & ZWF_HIDE)) { more_off(); zt_info(bar, 0, 0, 0, 0, 0); } return 1; }
    if (a) {
        act(a);
        last_key = 0;
        if (wv_verbose) say("%s: at %d %d of %d paragraphs, %d pages%s, %s, \"%.*s\"", actname[a], cur.p, cur.o, D->np, D->npg, sel_any() ? ", chosen" : "", D->st[D->p[cur.p]->ps].name,
                            D->p[cur.p]->n > 70 ? 70 : D->p[cur.p]->n, D->p[cur.p]->t);
        return 1;
    }
    int c = (u8)e->ch[0];
    if (c < 0x20 || c == 0x7F || (e->qual & (GQ_LAMIGA | GQ_RAMIGA | GQ_CTRL))) return 0;
    int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (wv_spell_key(c)) return 1;
    wantx = -1;
    type_text((const char *)e->ch, n);
    key_e = sys_hrtime() - key_at;
    last_key = sys_ticks();
    show_title();
    return 1;
}
static int drag;
static int view_input(struct zt_w *w, const struct dpyev *e)
{
    if (busy) return 1;
    if (e->type == EV_BUTTON && (e->code & 0x7F) == 1) {
        if (e->code & 0x80) { drag = 0; return 1; }
        if (e->x >= w->x + vieww()) return 0;
        if (asking) answered();
        win->focus = view;
        wantx = -1;
        struct wpos a = pos_at(e->x, e->y);
        if (e->arg == 2) {              /* twice: the word */
            struct wpos s = a, t = a;
            const struct wpara *p = D->p[a.p];
            int k;
            while (s.o > 0) { struct wpos b = wd_prev(D, s); if (!is_wordc(wd_utf8(p->t + b.o, p->n - b.o, &k))) break; s = b; }
            while (t.o < p->n && is_wordc(wd_utf8(p->t + t.o, p->n - t.o, &k))) t.o += k;
            go(s, 0, 0);
            go(t, 1, 0);
            return 1;
        }
        go(a, (e->qual & (GQ_LSHIFT | GQ_RSHIFT)) != 0, 0);
        drag = 1;
        return 1;
    }
    if (e->type == EV_MOTION && drag && (e->qual & GQ_LBUTTON)) {
        struct wpos a = pos_at(e->x, e->y < w->y ? w->y - 4 : e->y > w->y + w->h ? w->y + w->h + 4 : e->y);
        if (wd_cmp(a, cur)) go(a, 1, 0);
        return 1;
    }
    return 0;
}
static int ruler_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type != EV_BUTTON || (e->code & 0x80) || (e->code & 0x7F) != 1 || busy) return 0;
    /* a press on the ruler sets a tab stop there, or takes away the one that is there */
    int t = (e->x - paper_x() - tx(D->su.ml)) * 20000 / ZX, k = -1;
    struct wpf f = D->pf[D->p[cur.p]->pf];
    (void)w;
    if (t < 100 || t > D->su.pw - D->su.ml - D->su.mr) return 1;
    t = (t + 28) / 57 * 57;             /* (to the nearest millimetre) */
    for (int i = 0; i < f.ntab; i++) if ((f.tab[i] & 0x3FFF) > t - 120 && (f.tab[i] & 0x3FFF) < t + 120) k = i;
    if (k >= 0) { memmove(f.tab + k, f.tab + k + 1, (unsigned)(f.ntab - k - 1) * 2); f.ntab--; }
    else if (f.ntab < WD_TABS) {
        int i = f.ntab;
        while (i > 0 && (f.tab[i - 1] & 0x3FFF) > t) { f.tab[i] = f.tab[i - 1]; i--; }
        f.tab[i] = (u16)t;
        f.ntab++;
    } else { info(ZTI_WARN, 400, "A paragraph has 8 tab stops at most"); return 1; }
    para_fmt(&f, WF_TABS);
    win->focus = view;
    return 1;
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[7][20] = {
        { A_NEW, A_OPEN, 0, A_SAVE, A_SAVEAS, A_SAVEDOCX, A_SAVEODT, A_SAVETXT, A_SAVEMD, A_PDF, A_PAPER, A_CLOSE },
        { A_UNDO, A_REDO, A_CUT, A_COPY, A_PASTE, A_ALL, A_FIND, A_FINDNEXT, A_REPLACE, A_GOTO, A_WORDS },
        { A_PAGE, A_BREAK, A_PICTURE, A_TABLE, A_ROWIN, A_ROWOUT, A_HEADER, A_FOOTER, A_PAGENUM },
        { A_BOLD, A_ITALIC, A_UNDER, A_STRIKE, A_SUPER, A_SUB, A_BIGGER, A_SMALLER, A_SIZE, A_SANS, A_SERIF, A_MONO, A_FONT, A_BLACK, A_RED, A_BLUE, A_GREEN, A_MARK, A_PLAIN },
        { A_BODY, A_TITLE, A_H1, A_H2, A_H3, A_BULLETS, A_NUMBERS, A_ALEFT, A_ACENTRE, A_ARIGHT, A_ABOTH, A_INDENT, A_OUTDENT, A_LINE1, A_LINE15, A_LINE2, A_SPACEMORE, A_SPACELESS, A_STYLEFROM },
        { A_SPELL, A_NEXTWRONG, A_SUGGEST, A_ADDWORD, A_SWEDISH, A_ENGLISH },
        { A_FITW, A_FITT, A_Z100, A_Z150, A_Z200, A_RULER, A_TOOLS, A_HELP } };
    if (busy) return;
    if (m >= 0 && m < 7 && item >= 0 && item < 20 && map[m][item]) { if (asking) answered(); act(map[m][item]); }
}
static const char MENUS[] =
    "File\tNew\tOpen...\tSave\tSave as...\tSave for Word...\tSave for LibreOffice...\tSave as text...\tSave as Markdown...\tPDF...\tPaper and margins...\tClose\n"
    "Edit\tUndo\tRedo\tCut\tCopy\tPaste\tSelect all\tFind...\tFind next\tReplace...\tGo to page...\tWord count\n"
    "Insert\tPage break\tLine break\tPicture...\tTable...\tTable row\tDelete table row\tHeader...\tFooter...\tPage numbers\n"
    "Format\tBold\tItalic\tUnderline\tStrike through\tRaised\tLowered\tBigger\tSmaller\tSize...\tSans\tSerif\tMono\tFont...\tBlack\tRed\tBlue\tGreen\tMarker\tPlain\n"
    "Paragraph\tBody\tTitle\tHeading 1\tHeading 2\tHeading 3\tBullets\tNumbers\tLeft\tCentre\tRight\tJustified\tIndent more\tIndent less\tSingle lines\tOne and a half\tDouble lines\tMore space after\tLess space after\tMake this the style's look\n"
    "Spelling\tCheck while typing\tNext misspelling\tSuggestions\tAdd the word\tSwedish\tEnglish\n"
    "View\tFit the paper\tFit the text\t100%\t150%\t200%\tRuler\tTools\tHelp\n";
static void on_close(struct zt_win *w) { (void)w; if (!busy) act(A_CLOSE); }
static void b_act(struct zt_w *w) { if (asking) answered(); act((int)(long)w->user); if (win->focus != bar && !asking) win->focus = view; }
static void f_return(struct zt_w *w) { (void)w; if (asking) take_answer(); }
static void theme_changed(void) { colours(); wv_relayout(); }
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "ruler")) ruler_on = strcmp(v, "no") != 0;
    else if (!strcmp(k, "tools")) tools_on = strcmp(v, "no") != 0;
    else if (!strcmp(k, "zoom")) { if (!strcmp(v, "width")) zoom_mode = 0; else if (!strcmp(v, "text")) zoom_mode = 1; else if (atoi(v) >= 50 && atoi(v) <= 300) { zoom_mode = 2; zoom_pct = atoi(v); } }
    else if (!strcmp(k, "spelling")) wv_spell_on = !strcmp(v, "yes");
    else keep_setting(k, v);
}
static void status(void)
{
    static char t[200];
    struct place pl;
    status_due = 0;
    caret_place(&pl);
    const struct wcs *c = &D->cs[cs_now()];
    const struct wpara *p = D->p[cur.p];
    char pages[24] = "", words[32] = "";
    if (D->paged >= D->np) snprintf(pages, sizeof pages, " of %d", D->npg);
    if (words_n >= 0) snprintf(words, sizeof words, "   %d words", words_n);
    snprintf(t, sizeof t, "Page %d%s   %s   %s %d%s%s%s%s   %s", pl.page + 1, pages, D->st[p->ps].name, D->font[c->font < D->nfont ? c->font : 0], c->size / 2, c->size & 1 ? ".5" : "",
             c->flags & WC_BOLD ? " bold" : "", c->flags & WC_ITALIC ? " italic" : "", words, wv_spell_on ? (!strcmp(D->su.lang, "sv") ? "Swedish" : "English") : "");
    if (strcmp(t, stat_t)) { strcpy(stat_t, t); zt_settext(stat_l, stat_t); }
}

#ifdef WRITE_HOST                       /* tools/write-view-test.c runs the window on the PC, without a display */
void wv_test_act(int a) { if (a > 0 && a < A_N) act(a); }
void wv_test_type(const char *t, int n) { if (wv_spell_key((u8)t[0])) return; wantx = -1; type_text(t, n); }
int wv_test_action(const char *name) { for (int i = 1; i < A_N; i++) if (!strcmp(actname[i], name)) return i; return 0; }
const char *wv_test_name(int a) { return a > 0 && a < A_N ? actname[a] : "none"; }
int wv_test_answer(const char *t) { if (!asking) return 0; snprintf(ask_buf, sizeof ask_buf, "%s", t); take_answer(); return 1; }
struct zt_w *wv_test_view(void) { return view; }
struct zt_w *wv_test_ruler(void) { return ruler; }
void wv_test_open(const char *p) { open_file(p); }
void wv_test_quit(void) { quit = 1; }
void wv_test_menu(int m, int i) { on_menu(win, m, i); }
int wv_test_changed(void) { return changed(); }
#define main write_main
#endif
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) wv_verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    unsigned t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    int u = zt_th.unit, sw = dpy_w >= 800 ? 190 * u : dpy_w - 24, sh = dpy_h >= 560 ? 130 * u : dpy_h - (dpy_h < 300 ? 60 : 110);
    if (!zt_rgb) zoom_mode = 1;         /* (a screen of 640 pixels: the text's width fitted) */
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw > dpy_w - 16 ? dpy_w - 16 : sw;
    if (wh <= 0) wh = sh > dpy_h - 50 ? dpy_h - 50 : sh;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && wv_verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: keys: %s\n", ME, K.bad);
    face_file_tried[WFA_SANS] = 1;
    face_load(WFA_SANS);
    if (!face_ok[WFA_SANS]) { dprintf(2, "%s: " FONT_DIR "go.ttf: %s\n", ME, zwhy("not there")); zt_end(); return 1; }
    if (!(D = wd_new())) { dprintf(2, "%s: not enough memory\n", ME); zt_end(); return 1; }
    lay_attach();
    colours();

    struct zt_w *root = zt_vbox();
    toolbar = zt_add(root, zt_hbox());
    static const struct { const char *t; int a; } tb[] = { { "Open", A_OPEN }, { "Save", A_SAVE }, { "Undo", A_UNDO }, { "Redo", A_REDO }, { "Bold", A_BOLD },
        { "Italic", A_ITALIC }, { "Body", A_BODY }, { "Heading", A_H1 }, { "List", A_BULLETS }, { "Left", A_ALEFT }, { "Centre", A_ACENTRE }, { "PDF", A_PDF } };
    for (int i = 0; i < (int)(sizeof tb / sizeof *tb); i++) zt_add(toolbar, zt_button(tb[i].t, b_act))->user = (void *)(long)tb[i].a;
    ask_row = zt_add(root, zt_hbox());
    ask_row->flags |= ZWF_FILL | ZWF_HIDE;
    ask_l = zt_add(ask_row, zt_label(ask_t));
    ask_f = zt_add(ask_row, zt_field(ask_buf, sizeof ask_buf, f_return));
    ask_f->flags |= ZWF_GROW;
    bar = zt_add(root, zt_infobar());
    for (int i = 0; i < MORE; i++) { more[i] = zt_add(root, zt_label(more_t[i])); more[i]->flags |= ZWF_HIDE; }
    ruler = zt_add(root, zt_canvas(0, zt_font[ZF_SMALL].height + u, ruler_paint, ruler_input));
    ruler->flags = ZWF_FILL;            /* (as high as it is, never more) */
    if (!ruler_on) ruler->flags |= ZWF_HIDE;
    view = zt_add(root, zt_docview(paint, view_input, scrolled));
    view->flags |= ZWF_GROW | ZWF_FILL;
    view->xflags |= ZWX_OWN;
    stat_l = zt_add(root, zt_label(""));
    stat_l->flags |= ZWF_FILL | ZWF_DIM | ZWF_SMALL;
    if (tools_on < 0 ? wh < 260 : !tools_on) toolbar->flags |= ZWF_HIDE;
    strcpy(title, "Untitled - Write");
    win = zt_window_at(title, root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = view;
    zt_event_hook = keyhook;
    zt_theme_hook = theme_changed;
    recent_load(ME);
    recent_menu(win->id, MENUS);
    zt_accept_drops(win, on_drop);
    resized();
    wv_spell_start();
    if (a < argc) open_file(argv[a]);
    keep_start(ME);
    kui.bar = bar;
    keep_ask(&kui);
    zt_step(0);
    say("shown in %u ms (%dx%d, %d%% of a point a pixel, %d pages)", (sys_hrtime() - t0) / 709u, win->w, win->h, ZX * 100 / 1333, D->npg);
    while (!quit) {
        recent_see(wv_path, win->id, MENUS);
        int more_pages = D->paged < D->np && !lay_failed;
        resized();
        if (status_due) status();
        if (bar->flags & ZWF_HIDE) more_off();
        int r = keep_tick(changed(), D->edits, wv_path, keep_pack);
        if (r < 0) info(ZTI_WARN, 0, "The unsaved work cannot be kept: %s", why(r));
        else if (r) say("kept");
        if (zt_step(more_pages ? 0 : 50) < 0) break;
        if (asking && win->focus != ask_f) answered();
        if (key_at && wv_verbose) {
            dpy_flush();
            say("key to screen %u us%s%.0u, drawn in %u us by %u calls", usec(sys_hrtime() - key_at), key_e ? " typed, the document and its lines " : "", key_e ? usec(key_e) : 0, usec(paint_t), paint_n);
            key_e = 0;
        }
        if (key_at) { key_at = 0; words_at = sys_ticks(); continue; }
        if (D->paged < D->np && !lay_failed) {  /* the rest of the pages, a slice at a time while nothing else is asked */
            unsigned s0 = sys_hrtime();
            while (D->paged < D->np && sys_hrtime() - s0 < 14180u)
                if (wl_paginate(&L, D->paged, 4) < 0) { short_of_memory(); break; }
            if (D->paged >= D->np) { total_set(); status_due = 1; say("pages %d", D->npg); say("all pages found %u ms after the document was there", (sys_hrtime() - doc_t) / 709u); }
        } else if (wv_spell_on && sys_ticks() - words_at > 35 && (wv_spell_idle(), 0)) {
        } else if (words_n < 0 && sys_ticks() - words_at > 60 && D->np <= 400) {   /* (a long document's words are counted when asked: Alt+W) */
            int ch;
            struct wpos z = { 0, 0 };
            wd_words(D, z, wd_end(D), &words_n, &ch);
            status_due = 1;
        }
    }
    if (quit || !changed()) keep_drop();
    else if (keep_minutes) keep_now(wv_path, keep_pack);  /* (the display is gone) */
    zx_size_save(ME, win->w, win->h);
    wv_obj_forget();
    say("closed");
    zt_end();
    return 0;
}
