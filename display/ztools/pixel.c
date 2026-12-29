/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-pixel: Zenith's icon and font editor (DESIGN D134, docs/d134-pixel.md; docs/man/zenith-pixel.txt). One window of
 * the kit's classes: the tools, the enlarged picture (drawn here), and at its right for a picture its colours and how it
 * looks, for a font its characters, their widths and a line of text in it. The document is pix.c's. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "../recent.h"
#include "../office/iff.h"
#include "../office/keep.h"
#include "../server/amifont.h"
#include "../ttf/ttfont.h"
#include "zx.h"
#include "pix.h"
#include <stdarg.h>

#define ME "zenith-pixel"
static const char USAGE[] = "usage: zenith-pixel [-v] [-at X Y] [-size W H] [FILE]\n       zenith-pixel -K\n";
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
enum { T_PEN, T_ERASE, T_FILL, T_LINE, T_BOX, T_OVAL, T_PICK, T_N };
static const char *const tname[T_N] = { "Pen", "Eraser", "Fill", "Line", "Box", "Oval", "Pick" };
static struct pix *P;
static struct pix_clip clip;
static char path[256];                  /* the file ("": none yet) */
static int tool, solid, zoom, grid = 1; /* zoom 0: as large as fits */
static int cx, cy, vx, vy, z = 8;       /* the keys' place; the first pixel shown; a pixel's side on the screen */
static int kbd;                         /* the keys' place is shown (a key moved it) */
static unsigned ink = 0xFF000000u;
static int sx, sy, lx, ly, drawing;     /* a stroke: its start and last place */
static int due = 1;                     /* the side and the status are old */

#define NPAL 40
static unsigned pal[NPAL];
static int npal;
static const unsigned basic[24] = {     /* the first: nothing (transparent) */
    0, 0xFF000000, 0xFF555555, 0xFFAAAAAA, 0xFFFFFFFF, 0xFFCC2222, 0xFFFF8800, 0xFFFFDD33,
    0xFF228833, 0xFF66CC66, 0xFF22AAAA, 0xFF6688BB, 0xFF2255CC, 0xFF112266, 0xFF7733AA, 0xFFDD77BB,
    0xFF774422, 0xFFBB8855, 0xFFFFCC99, 0xFFEEDDCC, 0xFF334455, 0xFF88AACC, 0x80000000, 0x40000000 };

static struct zt_win *win;
static struct zt_w *seg_t, *bar, *form, *form_l, *form_f, *view, *side_p, *side_f, *pal_c, *col_f, *look, *map, *met_l[3],
                   *line_f, *line_c, *stat_l;
static char formb[80], colb[12], lineb[80] = "Hamburgefonts 0123456789", met_t[3][24], stat_t[160], title[300], form_t[80];
static void info(int kind, int ticks, const char *fmt, ...)
{
    static char m[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, m, 0, 0, 0);
    if (ticks) zt_info_timeout(bar, ticks);
    say("bar %s", m);
}
static const char *why_of(int e) { return e == -ENOMEM ? "not enough memory" : zstrerror(e) ? zstrerror(e) : "failed"; }
static const char *base_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

/* ================================================================ the enlarged picture */
static unsigned over(unsigned c, unsigned bg)   /* c, not premultiplied, over bg */
{
    unsigned a = c >> 24, o = 0;
    if (a == 255) return c & 0xFFFFFF;
    for (int s = 0; s < 24; s += 8) o |= (((c >> s & 255) * a + (bg >> s & 255) * (255 - a)) / 255) << s;
    return o;
}
static unsigned shown(int x, int y)     /* a pixel as it is on the screen: over a chequer where it is transparent */
{
    unsigned c = P->px[y * P->w + x];
    if (P->font) return c ? zt_th.col[ZC_FIELD_TEXT] : zt_th.col[ZC_FIELD];
    if (c >> 24 == 255) return c & 0xFFFFFF;
    return over(c, z >= 4 && ((x ^ y) & 1) ? 0xC8C8C8 : 0xE4E4E4);
}
static void place(int *x0, int *y0, int *nw, int *nh)   /* where the picture is in the view, and how much of it */
{
    int fw = view->w / z, fh = view->h / z;
    *nw = P->w - vx < fw ? P->w - vx : fw;
    *nh = P->h - vy < fh ? P->h - vy : fh;
    *x0 = view->x + (view->w - *nw * z) / 2;
    *y0 = view->y + (view->h - *nh * z) / 2;
}
static void fit(void)
{
    if (!view->w || !view->h) return;
    int w = P->w ? P->w : 1, a = (view->w - 4) / w, b = (view->h - 4) / P->h;
    z = zoom ? zoom : a < b ? a : b;
    if (z > 40) z = 40;
    if (z < 1) z = 1;
    int mx = P->w - view->w / z, my = P->h - view->h / z;
    if (vx > mx) vx = mx;
    if (vy > my) vy = my;
    if (vx < 0) vx = 0;
    if (vy < 0) vy = 0;
}
static void view_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = w->win->id, x0, y0, nw, nh;
    fit();
    place(&x0, &y0, &nw, &nh);
    int a = (x - x0) / z, b = (y - y0) / z, c = (x + ww - 1 - x0) / z, d = (y + hh - 1 - y0) / z;
    if (x < x0 || y < y0 || x + ww > x0 + nw * z + 1 || y + hh > y0 + nh * z + 1) zt_fill(id, x, y, ww, hh, zt_th.col[ZC_WINDOW]);
    if (a < 0 || x < x0) a = 0;
    if (b < 0 || y < y0) b = 0;
    if (c >= nw) c = nw - 1;
    if (d >= nh) d = nh - 1;
    for (int r = b; r <= d; r++)
        for (int k = a; k <= c; ) {     /* a run of one colour, one fill */
            unsigned v = shown(vx + k, vy + r);
            int e = k + 1;
            while (e <= c && shown(vx + e, vy + r) == v) e++;
            zt_fill(id, x0 + k * z, y0 + r * z, (e - k) * z, z, v);
            k = e;
        }
    unsigned g = zx_mix(zt_th.col[ZC_FIELD], zt_th.col[ZC_BORDER], 128);
    int L = x0 + a * z, T = y0 + b * z, W = (c - a + 1) * z, H = (d - b + 1) * z;
    if (grid && z >= 5 && W > 0 && H > 0) {
        for (int k = a; k <= c + 1; k++) zt_fill(id, x0 + k * z, T, 1, H + 1, g);
        for (int r = b; r <= d + 1; r++) zt_fill(id, L, y0 + r * z, W + 1, 1, g);
    }
    if (P->font && P->base + 1 >= vy && P->base + 1 - vy <= nh)         /* the line the letters stand on */
        zt_fill(id, x0, y0 + (P->base + 1 - vy) * z, nw > 0 ? nw * z + 1 : view->w / 4, z >= 5 ? 2 : 1, zt_th.col[ZC_ACCENT]);
    if (!P->w) zt_text(id, ZF_UI, w->x + 2 * zt_th.unit, w->y + zt_th.unit, zt_th.col[ZC_DIM], -1, "No pixels: give it a width", 26);
    if (kbd && cx >= vx + a && cx <= vx + c && cy >= vy + b && cy <= vy + d && P->w) {
        int X = x0 + (cx - vx) * z, Y = y0 + (cy - vy) * z, s = z > 3 ? 2 : 1;
        zt_fill(id, X, Y, z + 1, s, zt_th.col[ZC_DANGER]);
        zt_fill(id, X, Y + z + 1 - s, z + 1, s, zt_th.col[ZC_DANGER]);
        zt_fill(id, X, Y, s, z + 1, zt_th.col[ZC_DANGER]);
        zt_fill(id, X + z + 1 - s, Y, s, z + 1, zt_th.col[ZC_DANGER]);
    }
}
static void part(int ax, int ay, int bx, int by)        /* these pixels (their corners in any order) drawn again */
{
    int x0, y0, nw, nh, t;
    if (ax > bx) t = ax, ax = bx, bx = t;
    if (ay > by) t = ay, ay = by, by = t;
    place(&x0, &y0, &nw, &nh);
    ax -= vx; bx -= vx; ay -= vy; by -= vy;
    if (ax < 0) ax = 0;
    if (ay < 0) ay = 0;
    if (bx >= nw) bx = nw - 1;
    if (by >= nh) by = nh - 1;
    if (ax <= bx && ay <= by) zt_draw_part(view, x0 + ax * z, y0 + ay * z, (bx - ax + 1) * z + 1, (by - ay + 1) * z + 1);
}
static void changed(void) { due = 1; zt_draw(view); }

/* ================================================================ the side: colours, how it looks, the characters */
static void pal_make(void)
{
    memcpy(pal, basic, sizeof basic);
    unsigned own[NPAL];
    int n = pix_colours(P, own, NPAL);
    npal = 24;
    for (int i = 0; i < n && npal < NPAL; i++) {
        int k = 0;
        while (k < 24 && pal[k] != own[i]) k++;
        if (k == 24) pal[npal++] = own[i];
    }
}
static void pal_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = w->win->id, c = w->w / 8, h = w->h / (NPAL / 8);
    (void)x; (void)y; (void)ww; (void)hh;
    zt_fill(id, w->x, w->y, w->w, w->h, zt_th.col[ZC_WINDOW]);
    for (int i = 0; i < npal; i++) {
        int X = w->x + i % 8 * c, Y = w->y + i / 8 * h, on = pal[i] == ink;
        zt_fill(id, X, Y, c - 1, h - 1, zt_th.col[on ? ZC_ACCENT : ZC_BORDER]);
        int m = on ? 2 : 1, W = c - 1 - 2 * m, H = h - 1 - 2 * m;
        if (pal[i] >> 24 == 255) { zt_fill(id, X + m, Y + m, W, H, pal[i] & 0xFFFFFF); continue; }
        zt_fill(id, X + m, Y + m, W, H, over(pal[i], 0xE4E4E4));        /* (what lets through: two halves of a chequer) */
        zt_fill(id, X + m, Y + m, W / 2, H / 2, over(pal[i], 0xB0B0B0));
        zt_fill(id, X + m + W / 2, Y + m + H / 2, W - W / 2, H - H / 2, over(pal[i], 0xB0B0B0));
    }
}
static void col_show(void)
{
    if (!ink) strcpy(colb, "none");
    else if (ink >> 24 == 255) snprintf(colb, sizeof colb, "#%06x", ink & 0xFFFFFF);
    else snprintf(colb, sizeof colb, "#%06x%02x", ink & 0xFFFFFF, ink >> 24);
    col_f->len = col_f->cur = (unsigned short)strlen(colb);
    col_f->top = 0;
    zt_draw(col_f);
    zt_draw(pal_c);
}
static void ink_set(unsigned c) { ink = c; col_show(); say("colour %08x", c); }
static int pal_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type != EV_BUTTON || e->code != 1) return 0;
    int c = w->w / 8, h = w->h / (NPAL / 8), i = (e->y - w->y) / (h ? h : 1) * 8 + (e->x - w->x) / (c ? c : 1);
    if (i >= 0 && i < npal && (e->x - w->x) / (c ? c : 1) < 8) ink_set(pal[i]);
    win->focus = view;
    return 1;
}
static void col_typed(struct zt_w *w)
{
    unsigned c;
    (void)w;
    if (!strcmp(colb, "none")) ink_set(0);
    else if (pix_colour(colb, &c)) ink_set(c);
    else { info(ZTI_ERROR, 0, "%s: not a colour (#RRGGBB, #RRGGBBAA or none)", colb); return; }
    win->focus = view;
    zt_draw(view);
}
/* a drawing made here and kept: a picture in the server, or, where it has none (zdesk's on the chipset), its pixels, drawn as
 * runs of one colour. w, h: what it was made for (the bar takes room from it and gives it back) */
static struct pic { int id, w, h; unsigned *px; } look_p, map_p, line_p;
static int map_old = 1;
static void image(struct pic *p, int w, int h, unsigned *px)    /* px is its own from here */
{
    if (p->id > 0) dpy_image_free(p->id);
    free(p->px);
    p->id = px ? dpy_image_argb(w, h, px) : 0;
    p->px = px;
    p->w = w;
    p->h = h;
    if (p->id > 0) { free(px); p->px = 0; }
}
static void image_draw(const struct pic *p, int win_id, int sx, int sy, int w, int h, int dx, int dy, unsigned under)
{                                       /* under: the colour that is there already */
    if (sx < 0) w += sx, dx -= sx, sx = 0;
    if (sy < 0) h += sy, dy -= sy, sy = 0;
    if (w > p->w - sx) w = p->w - sx;
    if (h > p->h - sy) h = p->h - sy;
    if (w <= 0 || h <= 0) return;
    if (p->id > 0) { dpy_rimage(win_id, p->id, sx, sy, w, h, dx, dy, 255); return; }
    if (!p->px) return;
    for (int y = 0; y < h; ) {          /* rows that are the same go together */
        const unsigned *r = p->px + (sy + y) * p->w + sx;
        int n = 1;
        while (y + n < h && !memcmp(r, r + n * p->w, (unsigned)w * 4)) n++;
        for (int x = 0, e; x < w; x = e) {
            for (e = x + 1; e < w && r[e] == r[x]; e++) ;
            if ((r[x] & 0xFFFFFF) != under) zt_fill(win_id, dx + x, dy + y, e - x, n, r[x] & 0xFFFFFF);
        }
        y += n;
    }
}
static void look_make(void)
{
    int W = look->w, H = look->h, half = W / 2;
    unsigned *o = W > 0 && H > 0 && W <= 600 && H <= 400 ? malloc((u32)(W * H) * 4) : 0;
    if (o) {
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) o[y * W + x] = 0xFF000000u | (x < half ? 0xE8E8E8 : 0x283040);
        for (int s = 1, y0 = 2; s <= 3 && P->w * s + 4 <= half; s++) {
            if (y0 + P->h * s > H && s > 1) break;
            for (int k = 0; k < 2; k++)
                for (int y = 0; y < P->h * s && y0 + y < H; y++)
                    for (int x = 0; x < P->w * s; x++) {
                        unsigned *d = &o[(y0 + y) * W + k * half + 2 + x];
                        *d = 0xFF000000u | over(P->px[y / s * P->w + x / s], *d & 0xFFFFFF);
                    }
            y0 += P->h * s + 2;
        }
    }
    image(&look_p, W, H, o);
}
static void look_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    if (w->w != look_p.w || w->h != look_p.h) look_make();
    image_draw(&look_p, w->win->id, x - w->x, y - w->y, ww, hh, x, y, ~0u);
}
/* the characters, 16 in a row, from 32: a cell as wide as the widest and two more */
static int cellw(void)
{
    int m = P->xsize;
    for (int c = 0; c < PIX_GLYPHS; c++) if (P->gl[c].w > m) m = P->gl[c].w;
    return m + 3 < 9 ? 9 : m + 3;
}
static int cellh(void) { return P->h + 3 < 11 ? 11 : P->h + 3; }
static int mapw(void) { return map->w - zt_th.scrollbar - 2; }
static int mapcols(void) { int n = mapw() / cellw(); return n < 1 ? 1 : n > 16 ? 16 : n; }
static int mapat(int i) { return i < 95 ? 32 + i : i < 95 + 96 ? 160 + i - 95 : i == 191 ? 256 : i < 224 ? i - 192 : 127 + i - 224; }
static int mapn(void) { int more = 0; for (int c = 0; c < 160; c++) if ((c < 32 || c > 126) && P->gl[c].have) more = 1; return more ? 257 : 192; }
static int mapof(int g) { int n = mapn(); for (int i = 0; i < n; i++) if (mapat(i) == g) return i; return 0; }
static void map_make(void)              /* the rows shown */
{
    int W = mapw(), H = map->h - 2, cw = cellw(), ch = cellh(), n = mapn(), cols = mapcols();
    unsigned *o = W > 0 && H > 0 && W <= 600 && H <= 800 ? malloc((u32)(W * H) * 4) : 0;
    unsigned bg = 0xFF000000u | zt_th.col[ZC_FIELD], fg = 0xFF000000u | zt_th.col[ZC_FIELD_TEXT], sb = 0xFF000000u | zt_th.col[ZC_SELECT],
             sf = 0xFF000000u | zt_th.col[ZC_SELECT_TEXT], no = 0xFF000000u | zx_mix(zt_th.col[ZC_FIELD], zt_th.col[ZC_BORDER], 90);
    map_old = 0;
    if (o) {
        for (int i = 0; i < W * H; i++) o[i] = bg;
        for (int i = map->top / ch * cols; i < n; i++) {
            int X = i % cols * cw, Y = i / cols * ch - map->top, g = mapat(i), on = g == P->g;
            if (Y >= H) break;
            const struct pix_glyph *q = &P->gl[g];
            unsigned back = on ? sb : q->have ? bg : no, f = on ? sf : fg;
            for (int y = 0; y < ch - 1; y++) {
                if (Y + y < 0 || Y + y >= H) continue;
                unsigned *r = &o[(Y + y) * W + X];
                for (int x = 0; x < cw - 1 && X + x < W; x++) r[x] = back;
                for (int x = 0; x < q->w && X + x + 1 < W; x++)
                    if (y >= 1 && pix_glyph_at(P, g, x, y - 1)) r[x + 1] = f;
            }
        }
    }
    image(&map_p, W, H, o);
}
static struct { short w, h; int top; } map_as;
static void map_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    if (map_old || map_as.w != w->w || map_as.h != w->h || map_as.top != w->top) {
        map_as.w = w->w; map_as.h = w->h; map_as.top = w->top;
        map_make();
    }
    zt_fill(w->win->id, x, y, ww, hh, zt_th.col[ZC_FIELD]);
    image_draw(&map_p, w->win->id, x - w->x - 1, y - w->y - 1, ww, hh, x, y, zt_th.col[ZC_FIELD]);
}
static void map_scrolled(struct zt_w *w) { (void)w; }
static int map_g = -1, map_cw;          /* the character the map was drawn with (-1: all of it is to be drawn) */
static void map_show(void)              /* the open character's row in sight */
{
    int ch = cellh(), y = mapof(P->g) / mapcols() * ch, top = map->top;
    if (y < top) top = y;
    if (y + ch > top + map->h - 2) top = y + ch - map->h + 2;
    int all = (mapn() + mapcols() - 1) / mapcols() * ch + 2, cw = cellw();
    if (map_g >= 0 && map->top == top && map->count == all && map_cw == cw) {   /* the two characters that look different */
        for (int k = 0; k < 2; k++) {
            int i = mapof(k ? P->g : map_g), Y = map->y + 1 + i / mapcols() * ch - top;
            if (Y > map->y && Y + ch <= map->y + map->h) zt_draw_part(map, map->x + 1 + i % mapcols() * cw, Y, cw, ch);
        }
    } else zt_docview_set(map, all, top);
    map_g = P->g;
    map_cw = cw;
}
static void glyph_open(int g)
{
    if (!P->font || g < 0 || g >= PIX_GLYPHS || g == P->g) return;
    pix_open(P, g);
    if (cx >= P->w) cx = P->w ? P->w - 1 : 0;
    vx = vy = 0;
    say("character %d, %d wide", g, P->w);
    changed();
}
static int map_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type == EV_BUTTON && e->code == 1) {
        int c = (e->x - w->x - 1) / cellw(), i = (e->y - w->y - 1 + w->top) / cellh() * mapcols() + c;
        if (c < mapcols() && i >= 0 && i < mapn()) glyph_open(mapat(i));
        win->focus = view;
        return 1;
    }
    return 0;
}
static void line_make(void)             /* the text of the field in the font */
{
    int W = line_c->w, H = line_c->h, x = 2, y = 2;
    unsigned *o = W > 0 && H > 0 && W <= 600 && H <= 400 ? malloc((u32)(W * H) * 4) : 0;
    if (o) {
        for (int i = 0; i < W * H; i++) o[i] = 0xFF000000u | zt_th.col[ZC_FIELD];
        for (const u8 *s = (const u8 *)lineb; *s; s++) {
            int c = *s;
            if ((c == 0xC2 || c == 0xC3) && s[1]) c = (c & 3) << 6 | (*++s & 63);       /* (UTF-8's Latin-1) */
            const struct pix_glyph *g = &P->gl[P->gl[c].have ? c : 256];
            if (x + g->adv > W && x > 2) { x = 2; y += P->h + 1; }
            for (int r = 0; r < P->h && y + r < H; r++)
                for (int k = 0; k < g->w; k++) {
                    int X = x + g->kern + k;
                    if (X >= 0 && X < W && g->bits && g->bits[r * ((g->w + 7) / 8) + k / 8] & (0x80 >> (k & 7))) o[(y + r) * W + X] = 0xFF000000u | zt_th.col[ZC_FIELD_TEXT];
                }
            x += g->adv;
        }
    }
    image(&line_p, W, H, o);
}
static void line_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    if (w->w != line_p.w || w->h != line_p.h) line_make();
    zt_fill(w->win->id, x, y, ww, hh, zt_th.col[ZC_FIELD]);
    image_draw(&line_p, w->win->id, x - w->x, y - w->y, ww, hh, x, y, zt_th.col[ZC_FIELD]);
}
static void line_typed(struct zt_w *w) { (void)w; line_make(); zt_draw(line_c); win->focus = view; }
static char gname[24];
static const char *glyph_name(int g)
{
    if (g == 256) return "what the font lacks";
    if (g < 32 || (g > 126 && g < 160)) snprintf(gname, sizeof gname, "code %d", g);
    else if (g < 128) snprintf(gname, sizeof gname, "%c (%d)", g, g);
    else snprintf(gname, sizeof gname, "%c%c (%d)", 0xC0 | g >> 6, 0x80 | (g & 63), g);
    return gname;
}
static void refresh(void)
{
    due = 0;
    if (P->font) {
        const struct pix_glyph *g = &P->gl[P->g];
        snprintf(met_t[0], sizeof met_t[0], "Width %d", P->w);
        snprintf(met_t[1], sizeof met_t[1], "Moved %d", g->kern);
        snprintf(met_t[2], sizeof met_t[2], "Step %d", g->adv);
        for (int i = 0; i < 3; i++) zt_settext(met_l[i], met_t[i]);
        map_old = 1;
        map_show();
        line_make();
        zt_draw(line_c);
        snprintf(stat_t, sizeof stat_t, "%s   %d x %d   %s%s", glyph_name(P->g), P->w, P->h, pix_prop(P) ? "proportional" : "fixed width", P->gl[P->g].have ? "" : "   not in the font");
    } else {
        pal_make();
        zt_draw(pal_c);
        look_make();
        zt_draw(look);
        snprintf(stat_t, sizeof stat_t, "%d x %d", P->w, P->h);
    }
    if (kbd && P->w) snprintf(stat_t + strlen(stat_t), sizeof stat_t - strlen(stat_t), "   at %d, %d", cx, cy);
    zt_settext(stat_l, stat_t);
    char t[300];
    if (P->font) snprintf(t, sizeof t, "%s%s %d - Pixel", pix_changed(P) ? "* " : "", P->name, P->h);
    else snprintf(t, sizeof t, "%s%s - Pixel", pix_changed(P) ? "* " : "", path[0] ? base_of(path) : "Untitled");
    if (strcmp(t, title)) { strcpy(title, t); dpy_title(win->id, title); }
}

/* ================================================================ drawing with the pointer and the keys */
static int at_of(const struct dpyev *e, int *x, int *y)         /* -> 1 on the picture */
{
    int x0, y0, nw, nh;
    place(&x0, &y0, &nw, &nh);
    int a = e->x - x0, b = e->y - y0;
    *x = vx + (a < 0 ? -1 - (-a - 1) / z : a / z);
    *y = vy + (b < 0 ? -1 - (-b - 1) / z : b / z);
    return a >= 0 && b >= 0 && *x < vx + nw && *y < vy + nh;
}
static unsigned colour(void) { return tool == T_ERASE ? 0 : P->font ? PIX_INK : ink; }
static unsigned stroke;                 /* the stroke's colour: a pen on a set pixel of a character clears */
static void shape(int x, int y)
{
    if (tool == T_LINE) pix_line(P, sx, sy, x, y, stroke);
    else if (tool == T_BOX) pix_box(P, sx, sy, x, y, stroke, solid);
    else pix_oval(P, sx, sy, x, y, stroke, solid);
}
static void begin_at(int x, int y)
{
    if (!P->w || x < 0 || y < 0 || x >= P->w || y >= P->h) return;
    if (tool == T_PICK) {
        if (!P->font) ink_set(P->px[y * P->w + x]);
        zt_set(seg_t, tool = T_PEN);
        return;
    }
    if (pix_begin(P) < 0) { info(ZTI_ERROR, 0, "Not enough memory"); return; }
    stroke = colour();
    if (P->font && tool == T_PEN && P->px[y * P->w + x]) stroke = 0;
    if (P->font && tool == T_FILL && P->px[y * P->w + x]) stroke = 0;
    if (tool == T_FILL) {
        pix_fill(P, x, y, stroke);
        pix_end(P);
        say("filled");
        changed();
        return;
    }
    sx = lx = x;
    sy = ly = y;
    drawing = 1;
    if (tool <= T_ERASE) pix_put(P, x, y, stroke); else shape(x, y);
    part(x, y, x, y);
}
static void move_to(int x, int y)
{
    if (!drawing || (x == lx && y == ly)) return;
    if (tool <= T_ERASE) {
        pix_line(P, lx, ly, x, y, stroke);
        part(lx, ly, x, y);
    } else {
        pix_back(P);
        shape(x, y);
        part(sx, sy, lx, ly);           /* (what the last one covered, then this one) */
        part(sx, sy, x, y);
    }
    lx = x;
    ly = y;
}
static void stroke_end(void)
{
    if (!drawing) return;
    drawing = 0;
    if (pix_end(P)) say("drew %d,%d to %d,%d", sx, sy, lx, ly);
    due = 1;
}
static int view_input(struct zt_w *w, const struct dpyev *e)
{
    int x, y, on, d = keys_wheel(e);
    (void)w;
    if (d) {                            /* (D135) the wheel: nearer or further, the pixel under the pointer kept there */
        if (drawing) return 1;
        at_of(e, &x, &y);
        zoom = d < 0 ? z + (z >= 12 ? 4 : z >= 6 ? 2 : 1) : z - (z > 12 ? 4 : z > 6 ? 2 : 1);
        if (zoom < 1) zoom = 1;
        if (zoom > 40) zoom = 40;
        z = zoom;
        say("the wheel: %d times as large, the pixel %d,%d kept", z, x, y);
        vx = x - (e->x - view->x) / z;
        vy = y - (e->y - view->y) / z;
        fit();
        changed();
        return 1;
    }
    if (e->type != EV_BUTTON && e->type != EV_MOTION) return 0;
    on = at_of(e, &x, &y);
    if (e->type == EV_BUTTON && !(e->code & 0x80)) {
        if (kbd) { kbd = 0; part(cx, cy, cx, cy); }
        if (on) { cx = x; cy = y; begin_at(x, y); }
        else if (P->font && !P->w) info(ZTI_INFO, 600, "This character has no pixels: give it a width first");
    } else if (e->type == EV_MOTION) move_to(x, y);
    else { move_to(x, y); stroke_end(); }
    return 1;
}
static void go(int dx, int dy)          /* the keys' place */
{
    int ox = cx, oy = cy, vx0 = vx, vy0 = vy;
    if (!P->w) return;
    cx += dx; cy += dy;
    if (cx < 0) cx = 0;
    if (cy < 0) cy = 0;
    if (cx >= P->w) cx = P->w - 1;
    if (cy >= P->h) cy = P->h - 1;
    if (cx < vx) vx = cx;
    if (cy < vy) vy = cy;
    if (cx >= vx + view->w / z) vx = cx - view->w / z + 1;
    if (cy >= vy + view->h / z) vy = cy - view->h / z + 1;
    kbd = 1;
    if (vx != vx0 || vy != vy0) zt_draw(view);
    if (drawing) move_to(cx, cy);
    part(ox, oy, ox, oy);
    part(cx, cy, cx, cy);
    due = 1;
}

/* ================================================================ the files */
static void newdoc(struct pix *p, const char *file)
{
    pix_free(P);
    P = p;
    snprintf(path, sizeof path, "%s", file);
    cx = cy = vx = vy = zoom = kbd = drawing = 0;
    map_g = -1;
    side_p->flags = (u8)(P->font ? side_p->flags | ZWF_HIDE : side_p->flags & ~ZWF_HIDE);
    side_f->flags = (u8)(P->font ? side_f->flags & ~ZWF_HIDE : side_f->flags | ZWF_HIDE);
    if (win) { zt_relayout(win); win->focus = view; }
    due = 1;
}
/* a font's place: DIR/NAME.font and DIR/NAME/SIZE; a file opened as SIZE is in a folder of its font's name */
static void name_of(struct pix *p, const char *file)
{
    char t[256];
    snprintf(t, sizeof t, "%s", file);
    char *s = strrchr(t, '/');
    if (s) *s = 0;
    snprintf(p->name, sizeof p->name, "%s", s && *base_of(t) ? base_of(t) : "font");
}
static int open_file(const char *file)
{
    unsigned n = 0;
    char f[256], sizes[80] = "";
    const char *why;
    snprintf(f, sizeof f, "%s", file);
    if (f[0] && f[0] != '/') {          /* (its whole name: Recent's, and a font's folder's) */
        char d[256];
        if (sys_getcwd(d, sizeof d) >= 0) snprintf(f, sizeof f, "%s%s%s", d, d[1] ? "/" : "", file);
    }
    u8 *d = (u8 *)zslurp(f, 1u << 20, &n);
    if (!d) { info(ZTI_ERROR, 0, "%s: %s", base_of(f), zwhy("not opened")); return -1; }
    if (n >= 4 && d[0] == 0x0F && (d[1] == 0 || d[1] == 2)) {   /* NAME.font: the size nearest to 8, or the only one */
        char e[260];
        unsigned best = 0, num = (unsigned)d[2] << 8 | d[3];
        for (unsigned i = 0; i < num && i < 64 && 4 + 260 * (i + 1) <= n; i++) {
            unsigned s = (unsigned)d[4 + 260 * i + 256] << 8 | d[4 + 260 * i + 257];
            if (!best || (s >= 8 ? s - 8 : 8 - s) < (best >= 8 ? best - 8 : 8 - best)) best = s;
        }
        why = best ? af_contents(d, n, (int)best, e, sizeof e, sizes, sizeof sizes) : "it lists no sizes";
        free(d);
        if (why) { info(ZTI_ERROR, 0, "%s: %s", base_of(f), why); return -1; }
        char *s = strrchr(f, '/');
        if (s) s[1] = 0; else f[0] = 0;
        if (strlen(f) + strlen(e) >= sizeof f) { info(ZTI_ERROR, 0, "Its name is too long"); return -1; }
        strcat(f, e);
        if (!(d = (u8 *)zslurp(f, 1u << 20, &n))) { info(ZTI_ERROR, 0, "%s: %s", e, zwhy("not opened")); return -1; }
    }
    struct pix *p = pix_read(d, n, &why);
    free(d);
    if (!p) { info(ZTI_ERROR, 0, "%s: %s", base_of(f), strcmp(why, "not an AmigaDOS executable (no HUNK_HEADER)") ? why : "not a PNG picture or an Amiga font"); return -1; }
    if (p->font) name_of(p, f);
    newdoc(p, f);
    zt_info(bar, 0, 0, 0, 0, 0);
    if (strchr(sizes, ' ')) info(ZTI_INFO, 0, "Its sizes: %s. Another one is the file %s/SIZE", sizes, p->name);
    say("opened %s: %s %d x %d", f, p->font ? "font" : "picture", p->font ? p->xsize : p->w, p->h);
    return 0;
}
static int save_font(const char *file)  /* the size's file, then NAME.font lists it */
{
    char f[256];
    u8 *o;
    unsigned n;
    snprintf(f, sizeof f, "%s", file);
    char *s = strrchr(f, '/');
    if (!s) return -EINVAL;
    *s = 0;
    int r = sys_mkdir(f);
    if (r < 0 && r != -EEXIST) return r;
    const char *why = pix_write(P, &o, &n);
    if (why) { info(ZTI_ERROR, 0, "Not saved: %s", why); return 1; }
    r = iff_save(file, o, n);
    free(o);
    if (r < 0) return r;
    if (strlen(f) + 6 > sizeof f) return -ENAMETOOLONG;
    strcat(f, ".font");
    char at[260];
    u8 *old = (u8 *)zslurp(f, AF_MAXCONTENTS, &n), *c;
    if (!old) n = 0;
    if (old && !af_contents(old, n, P->h, at, sizeof at, 0, 0)) {
        char want[40];
        snprintf(want, sizeof want, "%s/%d", P->name, P->h);
        if (!strcmp(at, want)) { free(old); return 0; }         /* (listed already: left as it is) */
    }
    if (old && n > 1 && old[0] == 0x0F && old[1] == 2) old[1] = 0;      /* (an entry's size is at the same place; tags are not kept) */
    if (!(c = malloc(4 + 260 * 65))) { free(old); return -ENOMEM; }
    unsigned m = ttf_contents(old, n, P->name, P->h, pix_prop(P), c);
    r = m ? iff_save(f, c, m) : -ENOSPC;
    free(old);
    free(c);
    return r;
}
static int save_to(const char *file)    /* -> 1 saved */
{
    int r;
    if (P->font) r = save_font(file);
    else {
        u8 *o;
        unsigned n;
        const char *why = pix_write(P, &o, &n);
        if (why) { info(ZTI_ERROR, 0, "Not saved: %s", why); return 0; }
        r = iff_save(file, o, n);
        free(o);
    }
    if (r > 0) return 0;
    if (r < 0) { info(ZTI_ERROR, 0, "%s: %s", base_of(file), why_of(r)); return 0; }
    P->saved = P->state;
    snprintf(path, sizeof path, "%s", file);
    keep_drop();
    due = 1;
    info(ZTI_OK, 300, "Saved %s", P->font ? P->name : base_of(path));
    say("saved %s", path);
    return 1;
}
static void (*after)(void);             /* what waits for the document to be saved or let go */
static void saved_as(const char *p)
{
    void (*f)(void) = after;
    char t[256], was[26];
    after = 0;
    if (!p) return;
    strcpy(was, P->name);
    if (P->font) {                      /* DIR/NAME.font: DIR/NAME/SIZE */
        snprintf(t, sizeof t, "%s", p);
        unsigned n = (unsigned)strlen(t);
        if (n > 5 && !strcmp(t + n - 5, ".font")) t[n -= 5] = 0;
        const char *b = base_of(t);
        if (!*b || strlen(b) > 25 || n + 4 > sizeof t) { info(ZTI_ERROR, 0, "A font's name has 1 to 25 letters"); return; }
        snprintf(P->name, sizeof P->name, "%s", b);
        snprintf(t + n, sizeof t - n, "/%d", P->h);
    } else snprintf(t, sizeof t, "%s%s", p, strchr(base_of(p), '.') ? "" : ".png");
    if (save_to(t)) { if (f) f(); }
    else strcpy(P->name, was);
}
static const char *dir_now(void)
{
    static char d[256];
    if (path[0] && strrchr(path, '/')) {
        snprintf(d, sizeof d, "%s", path);
        for (int k = 0; k < (P->font ? 2 : 1); k++) { char *s = strrchr(d, '/'); if (s) s[s == d] = 0; }
        return d;
    }
    const char *h = getenv("HOME");
    return h ? h : "/";
}
static void save_as(void)
{
    char t[40];
    snprintf(t, sizeof t, "%s.font", P->name);
    zt_choose("Save as", dir_now(), P->font ? t : path[0] ? base_of(path) : "icon.png", 1, saved_as);
}
static void save(void)
{
    void (*f)(void) = after;
    if (!path[0]) { save_as(); return; }
    after = 0;
    if (save_to(path) && f) f();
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
static void unless_changed(void (*f)(void))
{
    static const char *const b[] = { "Save", "Do not save", "Cancel" };
    stroke_end();
    if (!pix_changed(P)) { f(); return; }
    after = f;
    zt_info(bar, ZTI_WARN, P->font ? "The font has changes that are not saved" : "The picture has changes that are not saved", b, 3, ask_answer);
}
/* the work in no file, kept (keep.h) */
static int keep_pack(u8 **d)
{
    unsigned n;
    return pix_write(P, d, &n) ? -ENOMEM : (int)n;
}
static int keep_take(const char *p, u8 *d, unsigned n)
{
    const char *why;
    struct pix *q = pix_read(d, n, &why);
    free(d);
    if (!q) { info(ZTI_ERROR, 0, "The unsaved work: %s", why); return -1; }
    if (q->font) name_of(q, p);
    newdoc(q, p);
    P->saved = ~0u;                     /* (no state has this number) */
    say("kept work back");
    return 0;
}
static unsigned keep_edits(void) { return P->state; }
static struct keep_ui kui = { 0, keep_take, unless_changed, keep_edits, 0 };

/* ================================================================ the question line (a new one's size) */
static void (*form_do)(const char *);
static void form_close(void)
{
    if (form->flags & ZWF_HIDE) return;
    form->flags |= ZWF_HIDE;
    form_do = 0;
    zt_relayout(win);
    win->focus = view;
}
static void form_ask(const char *what, const char *now, void (*f)(const char *))
{
    snprintf(form_t, sizeof form_t, "%s", what);
    snprintf(formb, sizeof formb, "%s", now);
    form_f->len = form_f->cur = (unsigned short)strlen(formb);
    form_f->top = 0;
    form_f->xflags |= ZWX_ALL;
    zt_settext(form_l, form_t);
    form->flags &= (u8)~ZWF_HIDE;
    form_do = f;
    zt_relayout(win);
    win->focus = form_f;
}
static void form_ok(struct zt_w *w)
{
    void (*f)(const char *) = form_do;
    char t[80];
    (void)w;
    strcpy(t, formb);
    form_close();
    if (f) f(t);
}
static int two(const char *s, int *a, int *b)   /* "32 x 16", "32 16", "32" -> how many numbers */
{
    int v[2] = { 0, 0 }, n = 0;
    while (*s && n < 2) {
        if (*s < '0' || *s > '9') { s++; continue; }
        while (*s >= '0' && *s <= '9') { if (v[n] < 10000) v[n] = v[n] * 10 + *s - '0'; s++; }
        n++;
    }
    *a = v[0];
    *b = n == 2 ? v[1] : v[0];
    return n;
}
static void new_sized(const char *t)
{
    int w, h;
    struct pix *p = two(t, &w, &h) ? pix_new(w, h) : 0;
    if (!p) { info(ZTI_ERROR, 0, "%s: a picture is 1 x 1 to %d x %d pixels", t, PIX_MAX, PIX_MAX); return; }
    newdoc(p, "");
    say("new picture %d x %d", w, h);
}
static void font_sized(const char *t)
{
    int w, h;
    int n = two(t, &w, &h);
    struct pix *p = n ? pix_newfont("newfont", h, w) : 0;
    if (!p) { info(ZTI_ERROR, 0, "%s: a character is 1 to 64 wide and 4 to 64 high", t); return; }
    newdoc(p, "");
    say("new font %d x %d", w, h);
}
static int size_scale;
static void sized(const char *t)
{
    int w, h;
    if (!two(t, &w, &h) || pix_begin(P) < 0) return;
    if (pix_size(P, w, h, size_scale) < 0) { info(ZTI_ERROR, 0, "%s: 1 x 1 to %d x %d pixels", t, PIX_MAX, PIX_MAX); return; }
    pix_end(P);
    say("size %d x %d", P->w, P->h);
    changed();
}
static void gone_to(const char *t)      /* a character by itself or by its number */
{
    const u8 *s = (const u8 *)t;
    int c = s[0];
    if (!c) return;
    if (s[1] && (c == 0xC2 || c == 0xC3)) c = (c & 3) << 6 | (s[1] & 63);
    else if (s[1]) c = atoi(t);
    if (c < 0 || c > 256) { info(ZTI_ERROR, 0, "%s: a character, or its number (0-255)", t); return; }
    glyph_open(c);
}

/* ================================================================ the actions */
enum { A_NONE, A_NEW, A_NEWFONT, A_OPEN, A_SAVE, A_SAVEAS, A_CLOSE, A_UNDO, A_REDO, A_CUT, A_COPY, A_PASTE, A_CLEAR, A_INVERT,
       A_FLIPX, A_FLIPY, A_TURN, A_SL, A_SR, A_SU, A_SD, A_SIZE, A_SCALE, A_PEN, A_ERASE, A_FILL, A_LINE, A_BOX, A_OVAL, A_PICK, A_SOLID,
       A_ZIN, A_ZOUT, A_ZFIT, A_GRID, A_PREV, A_NEXT, A_GOTO, A_WLESS, A_WMORE, A_KLESS, A_KMORE, A_ALESS, A_AMORE, A_BUP, A_BDOWN, A_REMOVE,
       A_LEFT, A_RIGHT, A_UP, A_DOWN, A_DRAW, A_CANCEL, A_HELP, A_COLOUR, A_N };
static const char *const actname[A_N] = {
    "none", "new", "new-font", "open", "save", "save-as", "close", "undo", "redo", "cut", "copy", "paste", "clear", "invert",
    "flip-sideways", "flip-over", "turn", "shift-left", "shift-right", "shift-up", "shift-down", "size", "scale", "pen", "eraser", "fill", "line",
    "box", "oval", "pick", "solid", "zoom-in", "zoom-out", "zoom-fit", "grid", "previous", "next", "go-to", "narrower", "wider", "move-left",
    "move-right", "step-less", "step-more", "baseline-up", "baseline-down", "remove", "left", "right", "up", "down", "draw", "cancel", "help", "colour" };
static const char defaults[] =
    "# zenith-pixel's keys (docs/man/zenith-pixel.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n[main]\n"
    "<C-n> new\n<M-n> new-font\n<C-o> open\n<C-s> save\n<C-a> save-as\n<C-w> close\n<C-q> close\n"
    "<C-z> undo\n<C-y> redo\nu undo\n<C-x> cut\n<C-c> copy\n<C-v> paste\n<Del> clear\ni invert\n"
    "h flip-sideways\nv flip-over\nr turn\n<S-Left> shift-left\n<S-Right> shift-right\n<S-Up> shift-up\n<S-Down> shift-down\n<C-r> size\n"
    "p pen\ne eraser\nf fill\nl line\nb box\no oval\nc pick\nk colour\ns solid\n"
    "+ zoom-in\n- zoom-out\n0 zoom-fit\ng grid\n"
    ", previous\n. next\n<C-g> go-to\n<C-Left> narrower\n<C-Right> wider\n<M-Left> move-left\n<M-Right> move-right\n<C-Up> step-more\n<C-Down> step-less\n"
    "<Left> left\n<Right> right\n<Up> up\n<Down> down\n<Space> draw\n<Return> draw\n<Esc> cancel\n<F1> help\n<Help> help\n? help\n";
static struct kbind binds[96];
static struct keyset K = { actname, A_N, binds, 0, 96, "" };
static const char *const MENUS =
    "File\tNew picture...\tNew font...\tOpen...\tSave\tSave as...\tClose\n"
    "Edit\tUndo\tRedo\tCut\tCopy\tPaste\tClear\tInvert\n"
    "Picture\tFlip sideways\tFlip over\tTurn right\tSize...\tScale...\tFilled boxes and ovals\n"
    "Font\tPrevious character\tNext character\tGo to a character...\tLine of the letters up\tLine of the letters down\tTake the character out\n"
    "View\tLarger\tSmaller\tFit\tGrid\tHelp\n";

static void opened(const char *p) { if (p) open_file(p); }
static void do_open(void) { zt_choose("Open", dir_now(), 0, 0, opened); }
static void do_new(void) { form_ask("A new picture's size", "32 x 32", new_sized); }
static void do_newfont(void) { form_ask("A new font's characters", "8 x 8", font_sized); }
static void do_quit(void) { quit = 1; }
static char drop_p[256];
static void do_drop(void) { open_file(drop_p); }
static void whole(int a)                /* a change of all of it */
{
    int r = 0;
    if (pix_begin(P) < 0) { info(ZTI_ERROR, 0, "Not enough memory"); return; }
    switch (a) {
    case A_CUT: case A_CLEAR: pix_box(P, 0, 0, P->w - 1, P->h - 1, 0, 1); break;
    case A_PASTE: pix_paste(P, &clip); break;
    case A_INVERT: pix_invert(P); break;
    case A_FLIPX: pix_flip(P, 0); break;
    case A_FLIPY: pix_flip(P, 1); break;
    case A_TURN: r = pix_turn(P); break;
    case A_SL: pix_shift(P, -1, 0); break;
    case A_SR: pix_shift(P, 1, 0); break;
    case A_SU: pix_shift(P, 0, -1); break;
    case A_SD: pix_shift(P, 0, 1); break;
    }
    if (r < 0) info(ZTI_INFO, 600, "Only a character as wide as it is high can be turned");
    if (pix_end(P)) say("%s", actname[a]);
    if (cx >= P->w) cx = P->w ? P->w - 1 : 0;
    if (cy >= P->h) cy = P->h - 1;
    changed();
}
static void metric(int w, int k, int a)
{
    const struct pix_glyph *g = &P->gl[P->g];
    if (!P->font || pix_begin(P) < 0) return;
    pix_metrics(P, P->w + w, g->kern + k, g->adv + a);
    if (pix_end(P)) say("width %d moved %d step %d", P->w, g->kern, g->adv);
    if (cx >= P->w) cx = P->w ? P->w - 1 : 0;
    changed();
}
static void act(int a)
{
    if (drawing && a != A_DRAW && (a < A_LEFT || a > A_DOWN)) {
        if (a == A_CANCEL) { pix_back(P); drawing = 0; pix_end(P); changed(); return; }
        stroke_end();
    }
    switch (a) {
    case A_NEW: unless_changed(do_new); break;
    case A_NEWFONT: unless_changed(do_newfont); break;
    case A_OPEN: unless_changed(do_open); break;
    case A_SAVE: save(); break;
    case A_SAVEAS: save_as(); break;
    case A_CLOSE: unless_changed(do_quit); break;
    case A_UNDO: if (pix_undo(P)) { say("undo"); vx = vy = 0; go(0, 0); changed(); } else info(ZTI_INFO, 300, "Nothing to undo"); break;
    case A_REDO: if (pix_redo(P)) { say("redo"); go(0, 0); changed(); } else info(ZTI_INFO, 300, "Nothing to redo"); break;
    case A_COPY: case A_CUT:
        if (pix_copy(P, &clip) < 0) { info(ZTI_ERROR, 0, "Not enough memory"); break; }
        if (a == A_CUT) whole(a); else info(ZTI_OK, 200, P->font ? "Copied the character" : "Copied the picture");
        break;
    case A_PASTE: if (!clip.px) { info(ZTI_INFO, 300, "Nothing was copied here"); break; }     /* fall through */
    case A_CLEAR: case A_INVERT: case A_FLIPX: case A_FLIPY: case A_TURN: case A_SL: case A_SR: case A_SU: case A_SD: whole(a); break;
    case A_SIZE: case A_SCALE: {
        char t[24];
        if (P->font) { info(ZTI_INFO, 600, "A font keeps its height; a character's width is at the right"); break; }
        size_scale = a == A_SCALE;
        snprintf(t, sizeof t, "%d x %d", P->w, P->h);
        form_ask(size_scale ? "Scaled to" : "The picture's size", t, sized);
        break;
    }
    case A_PEN: case A_ERASE: case A_FILL: case A_LINE: case A_BOX: case A_OVAL: case A_PICK: zt_set(seg_t, tool = a - A_PEN); say("tool %s", tname[tool]); break;
    case A_SOLID: solid = !solid; info(ZTI_INFO, 300, solid ? "Boxes and ovals are filled" : "Boxes and ovals are lines"); break;
    case A_COLOUR: if (!P->font) { win->focus = col_f; col_f->xflags |= ZWX_ALL; zt_draw(col_f); } break;
    case A_ZIN: if (z < 40) { zoom = z + (z >= 12 ? 4 : z >= 6 ? 2 : 1); go(0, 0); changed(); } break;
    case A_ZOUT: if (z > 1) { zoom = z - (z > 12 ? 4 : z > 6 ? 2 : 1); changed(); } break;
    case A_ZFIT: zoom = 0; changed(); break;
    case A_GRID: grid = !grid; zx_setting_set("grid", grid ? "yes" : "no"); changed(); break;
    case A_PREV: case A_NEXT:
        if (P->font) { int n = mapn(); glyph_open(mapat((mapof(P->g) + (a == A_NEXT ? 1 : n - 1)) % n)); }
        break;
    case A_GOTO: if (P->font) form_ask("A character, or its number", "", gone_to); break;
    case A_WLESS: metric(-1, 0, pix_prop(P) ? -1 : 0); break;
    case A_WMORE: metric(1, 0, pix_prop(P) ? 1 : 0); break;
    case A_KLESS: metric(0, -1, 0); break;
    case A_KMORE: metric(0, 1, 0); break;
    case A_ALESS: metric(0, 0, -1); break;
    case A_AMORE: metric(0, 0, 1); break;
    case A_BUP: case A_BDOWN:
        if (!P->font) break;
        P->base += a == A_BUP ? -1 : 1;
        if (P->base < 0) P->base = 0;
        if (P->base > P->h - 1) P->base = P->h - 1;
        P->state = ++P->numbers;
        changed();
        break;
    case A_REMOVE:
        if (!P->font || pix_begin(P) < 0) break;
        pix_metrics(P, 0, 0, 0);
        if (pix_end(P)) say("took character %d out", P->g);
        changed();
        break;
    case A_LEFT: go(-1, 0); break;
    case A_RIGHT: go(1, 0); break;
    case A_UP: go(0, -1); break;
    case A_DOWN: go(0, 1); break;
    case A_DRAW:                        /* a point; with a line, a box or an oval: its start, then its end */
        if (!kbd) go(0, 0);
        if (drawing) stroke_end();
        else { begin_at(cx, cy); if (tool <= T_ERASE) stroke_end(); }
        part(cx, cy, cx, cy);
        break;
    case A_CANCEL: if (!(form->flags & ZWF_HIDE)) form_close(); else { zt_info(bar, 0, 0, 0, 0, 0); kbd = 0; changed(); } break;
    case A_HELP: {
        char *av[] = { "/bin/zenith-help", ME, 0 };
        if (sys_spawn(av[0], av, 0) < 0) info(ZTI_INFO, 0, "man zenith-pixel says what every key does");
        break;
    }
    }
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    const char *old = win ? recent_pick(e, win->id) : 0;
    if (old) { snprintf(drop_p, sizeof drop_p, "%s", old); if (old[0]) unless_changed(do_drop); return 1; }
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id || (e->code & 0x80)) return 0;
    int k = keys_code(e), field = win->focus && win->focus->kind == ZW_FIELD;
    if (win->focus == bar || !k) return 0;      /* (a question: its buttons) */
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (!field && keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    int a = b ? b->act : 0;
    if (field) {
        if (a == A_CANCEL && win->focus != form_f) { win->focus = view; if (win->focus) zt_draw(view); col_show(); return 1; }
        if (a == A_CANCEL || a == A_SAVE || a == A_CLOSE) { act(a); return 1; }
        return 0;
    }
    if (win->focus && win->focus->kind == ZW_BUTTON && (k == 13 || k == ' ')) return 0;
    if (!a) return 0;
    act(a);
    return 1;
}
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map_[5][9] = {      /* (File's third is Recent, recent.c's) */
        { A_NEW, A_NEWFONT, 0, A_OPEN, A_SAVE, A_SAVEAS, A_CLOSE }, { A_UNDO, A_REDO, A_CUT, A_COPY, A_PASTE, A_CLEAR, A_INVERT },
        { A_FLIPX, A_FLIPY, A_TURN, A_SIZE, A_SCALE, A_SOLID }, { A_PREV, A_NEXT, A_GOTO, A_BUP, A_BDOWN, A_REMOVE },
        { A_ZIN, A_ZOUT, A_ZFIT, A_GRID, A_HELP } };
    if (m >= 0 && m < 5 && item >= 0 && item < 9 && map_[m][item]) act(map_[m][item]);
}
static void on_close(struct zt_win *w) { (void)w; act(A_CLOSE); }
static void on_drop(struct zt_win *w, const char *paths)
{
    (void)w;
    snprintf(drop_p, sizeof drop_p, "%s", paths);
    char *e = strchr(drop_p, '\n');
    if (e) *e = 0;
    unless_changed(do_drop);
}
static void b_act(struct zt_w *w) { act((int)(long)w->user); win->focus = view; }
static void t_chosen(struct zt_w *w) { stroke_end(); tool = w->value; win->focus = view; say("tool %s", tname[tool]); }
static void theme_changed(void) { due = 1; map_g = -1; }
static void setting(const char *k, const char *v) { if (!strcmp(k, "grid")) grid = strcmp(v, "no") != 0; else keep_setting(k, v); }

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
    int u = zt_th.unit, low = dpy_h < 300, sw = 150 * u, sh = 110 * u;
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw > dpy_w - 16 ? dpy_w - 16 : sw;
    if (wh <= 0) wh = sh > dpy_h - (low ? 40 : 60) ? dpy_h - (low ? 40 : 60) : sh;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: keys: %s\n", ME, K.bad);
    if (!(P = pix_new(32, 32))) { dprintf(2, "%s: not enough memory\n", ME); zt_end(); return 1; }

    struct zt_w *root = zt_vbox(), *b;
    seg_t = zt_add(root, zt_segment(tname, T_N, 0, t_chosen));
    bar = zt_add(root, zt_infobar());
    form = zt_add(root, zt_hbox());
    form->flags |= ZWF_FILL | ZWF_HIDE;
    form_l = zt_add(form, zt_label(""));
    form_f = zt_add(form, zt_field(formb, sizeof formb, form_ok));
    form_f->flags |= ZWF_GROW;
    zt_add(form, zt_button("OK", form_ok));
    struct zt_w *body = zt_add(root, zt_hbox());
    body->flags |= ZWF_GROW | ZWF_FILL;
    view = zt_add(body, zt_canvas(30 * u, 20 * u, view_paint, view_input));
    view->flags |= ZWF_GROW | ZWF_FILL;
    zt_add(body, zt_space())->flags = 0;        /* (the view's focus ring is drawn outside it) */
    int sidew = 44 * u;
    side_p = zt_add(body, zt_vbox());
    side_p->flags |= ZWF_FILL;
    pal_c = zt_add(side_p, zt_canvas(sidew, (low ? 15 : 25) * u, pal_paint, pal_input));
    b = zt_add(side_p, zt_hbox());
    b->flags |= ZWF_FILL;
    zt_add(b, zt_label("Colour"));
    col_f = zt_add(b, zt_field(colb, sizeof colb, col_typed));
    col_f->flags |= ZWF_GROW;
    look = zt_add(side_p, zt_canvas(sidew, 10 * u, look_paint, 0));
    look->flags |= ZWF_GROW | ZWF_FILL;
    side_f = zt_add(body, zt_vbox());
    side_f->flags |= ZWF_FILL | ZWF_HIDE;
    map = zt_add(side_f, zt_docview(map_paint, map_input, map_scrolled));
    map->sw = (short)sidew;
    map->sh = (short)((low ? 12 : 24) * u);
    map->flags |= ZWF_GROW | ZWF_FILL;
    static const u8 less[3] = { A_WLESS, A_KLESS, A_ALESS }, more[3] = { A_WMORE, A_KMORE, A_AMORE };
    for (int i = 0; i < 3; i++) {
        struct zt_w *r = zt_add(side_f, zt_hbox());
        r->flags |= ZWF_FILL;
        met_l[i] = zt_add(r, zt_label(""));
        met_l[i]->flags |= ZWF_GROW;
        b = zt_add(r, zt_button("-", b_act));
        b->user = (void *)(long)less[i];
        b = zt_add(r, zt_button("+", b_act));
        b->user = (void *)(long)more[i];
    }
    line_c = zt_add(side_f, zt_canvas(sidew, (low ? 5 : 10) * u, line_paint, 0));
    line_c->flags |= ZWF_FILL;
    line_f = zt_add(side_f, zt_field(lineb, sizeof lineb, line_typed));
    line_f->flags |= ZWF_FILL;
    if (low) line_f->flags |= ZWF_HIDE;
    stat_l = zt_add(root, zt_label(stat_t));
    stat_l->flags |= ZWF_FILL | ZWF_DIM | ZWF_SMALL;
    strcpy(title, "Pixel");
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
    col_show();
    if (a < argc) open_file(argv[a]);
    keep_start(ME);
    kui.bar = bar;
    keep_ask(&kui);
    zt_step(0);
    refresh();
    say("shown in %u ms (%dx%d)", (sys_hrtime() - t0) / 709u, win->w, win->h);
    int lw = 0, lh = 0;
    while (!quit) {
        recent_see(path, win->id, MENUS);
        if (win->w != lw || win->h != lh) { lw = win->w; lh = win->h; due = 1; }
        if (due && !drawing) refresh();
        int r = drawing ? 0 : keep_tick(pix_changed(P), P->state, path, keep_pack);
        if (r < 0) info(ZTI_WARN, 0, "The unsaved work cannot be kept: %s", why_of(r));
        else if (r) say("kept");
        if (zt_step(due && !drawing ? 0 : 50) < 0) break;
    }
    if (quit || !pix_changed(P)) keep_drop();
    else if (keep_minutes) keep_now(path, keep_pack);   /* (the display is gone) */
    zx_size_save(ME, win->w, win->h);
    say("closed");
    zt_end();
    return 0;
}
