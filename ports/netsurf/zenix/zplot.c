/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's drawing (DESIGN D82, docs/d82-browser.md sections 4 and 5): NetSurf's plotter table as the display
 * server's RGB orders, the page's fonts on the Go family, NetSurf's layout calls measured in the program, and its
 * bitmaps uploaded to the server when first drawn.
 *  - Every order is clipped here to NetSurf's clip within the part being drawn: the server refuses a whole batch for
 *    one fill past 4096 pixels or a picture's part outside it, and a page is far larger than a window.
 *  - The server has no line, polygon or circle orders: those are spans of fills (web pages are mostly rectangles and
 *    text).
 *  - Fonts: sans-serif, cursive, fantasy are font-sans, serif font-serif, monospace font-mono (D110: the settings;
 *    Go, Go and Go Mono by default); bold (600 or more) NAME-medium or NAME-bold (Go Medium). The font
 *    whose em is the CSS size (zfont.h; each new size costs the server a ttf2font run once); the browser holds at most OWNFONTS of its own
 *    (the least recently used given back), and the kit's own fonts are used, never freed, where they match. Widths of
 *    Latin-1 from the font's table (no message), wider code points asked once each and remembered. */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "zt.h"

#include "utils/errors.h"
#include "utils/utf8.h"
#include "netsurf/types.h"
#include "netsurf/plotters.h"
#include "netsurf/plot_style.h"
#include "netsurf/layout.h"
#include "netsurf/bitmap.h"
#include "zweb.h"
#include "zfont.h"
#include "zsym.h"
#include "zpart.h"
#include "zttf.h"
#include "../../../display/ttf/ttf.h"

/* ---- the part being drawn ---- */
static int P_win = -1, P_x0, P_y0, P_x1, P_y1;     /* the paint area */
static int C_x0, C_y0, C_x1, C_y1;     /* NetSurf's clip within it */

void zplot_begin(int win, int x, int y, int w, int h)
{
    P_win = win;
    C_x0 = P_x0 = x;
    C_y0 = P_y0 = y;
    C_x1 = P_x1 = x + w;
    C_y1 = P_y1 = y + h;
    if (w > 0 && h > 0)
        dpy_clip(win, x, y, w, h);
}
void zplot_end(void) { P_win = -1; }

/* NetSurf's 0xTTBBGGRR (TT: transparency, 0 opaque: include/netsurf/css.h) -> the server's 0xAARRGGBB: a half-clear
 * CSS colour (rgba(0,0,0,0.5)) is blended by the server, not drawn solid */
static unsigned argb(colour c)
{
    return (~c & 0xFF000000u) | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
}

/* a fill, clipped */
static void fill(int x0, int y0, int x1, int y1, unsigned c)
{
    if (x0 < C_x0) x0 = C_x0;
    if (y0 < C_y0) y0 = C_y0;
    if (x1 > C_x1) x1 = C_x1;
    if (y1 > C_y1) y1 = C_y1;
    if (x1 > x0 && y1 > y0 && P_win >= 0)
        dpy_rfill(P_win, x0, y0, x1 - x0, y1 - y0, c);
}

static nserror p_clip(const struct redraw_context *ctx, const struct rect *r)
{
    (void)ctx;
    C_x0 = r->x0 > P_x0 ? r->x0 : P_x0;
    C_y0 = r->y0 > P_y0 ? r->y0 : P_y0;
    C_x1 = r->x1 < P_x1 ? r->x1 : P_x1;
    C_y1 = r->y1 < P_y1 ? r->y1 : P_y1;
    if (C_x1 < C_x0) C_x1 = C_x0;
    if (C_y1 < C_y0) C_y1 = C_y0;
    /* the server's clip follows NetSurf's (text and pictures reach past their boxes; it also holds for the fills,
     * which are clipped here already). An empty one is not sent (w 0 would mean no clip): nothing is drawn then */
    if (P_win >= 0 && C_x1 > C_x0 && C_y1 > C_y0)
        dpy_clip(P_win, C_x0, C_y0, C_x1 - C_x0, C_y1 - C_y0);
    return NSERROR_OK;
}

static int stroke_w(const plot_style_t *s)
{
    int w = s->stroke_width >> PLOT_STYLE_RADIX;
    return w < 1 ? 1 : w;
}

/* a line of width w from (x0, y0) to (x1, y1): straight ones one fill (or dots and dashes), slanted ones runs */
static void line(int x0, int y0, int x1, int y1, int w, plot_operation_type_t t, unsigned c)
{
    int on = t == PLOT_OP_TYPE_DOT ? 1 : t == PLOT_OP_TYPE_DASH ? 3 : 0, step = on ? on * 2 * w : 0;
    if (y0 == y1) {
        if (x1 < x0) { int s = x0; x0 = x1; x1 = s; }
        int y = y0 - w / 2;
        if (!step) { fill(x0, y, x1 + (x1 == x0), y + w, c); return; }
        for (int x = x0; x < x1; x += step)
            fill(x, y, x + on * w < x1 ? x + on * w : x1, y + w, c);
        return;
    }
    if (x0 == x1) {
        if (y1 < y0) { int s = y0; y0 = y1; y1 = s; }
        int x = x0 - w / 2;
        if (!step) { fill(x, y0, x + w, y1, c); return; }
        for (int y = y0; y < y1; y += step)
            fill(x, y, x + w, y + on * w < y1 ? y + on * w : y1, c);
        return;
    }
    /* slanted: Bresenham, each run along the major axis one fill */
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx - dy, h = w / 2;
    int rx = x0, ry = y0;
    for (int guard = 0; guard < 20000; guard++) {
        int px = x0, py = y0;
        if (x0 == x1 && y0 == y1) {
            fill(rx < px ? rx : px, (ry < py ? ry : py) - h, (rx > px ? rx : px) + 1,
                 (ry > py ? ry : py) + 1 - h + w - 1, c);
            return;
        }
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx) { err += dx; y0 += sy; }
        if ((dx >= dy && y0 != py) || (dx < dy && x0 != px)) {      /* the run ends */
            if (dx >= dy)
                fill(rx < px ? rx : px, py - h, (rx > px ? rx : px) + 1, py - h + w, c);
            else
                fill(px - h, ry < py ? ry : py, px - h + w, (ry > py ? ry : py) + 1, c);
            rx = x0;
            ry = y0;
        }
    }
}

static nserror p_line(const struct redraw_context *ctx, const plot_style_t *s, const struct rect *l)
{
    (void)ctx;
    if (s->stroke_type != PLOT_OP_TYPE_NONE)
        line(l->x0, l->y0, l->x1, l->y1, stroke_w(s), s->stroke_type, argb(s->stroke_colour));
    return NSERROR_OK;
}

static nserror p_rectangle(const struct redraw_context *ctx, const plot_style_t *s, const struct rect *r)
{
    (void)ctx;
    if (s->fill_type != PLOT_OP_TYPE_NONE)
        fill(r->x0, r->y0, r->x1, r->y1, argb(s->fill_colour));
    if (s->stroke_type != PLOT_OP_TYPE_NONE) {
        int w = stroke_w(s);
        unsigned c = argb(s->stroke_colour);
        line(r->x0, r->y0, r->x1, r->y0, w, s->stroke_type, c);
        line(r->x0, r->y1, r->x1, r->y1, w, s->stroke_type, c);
        line(r->x0, r->y0, r->x0, r->y1, w, s->stroke_type, c);
        line(r->x1, r->y0, r->x1, r->y1 + 1, w, s->stroke_type, c);
    }
    return NSERROR_OK;
}

/* a polygon filled by scan lines (each row's crossings sorted, filled in pairs; pixel centres sampled) */
#define PMAX 64
static void poly_fill(const int *p, unsigned n, unsigned c)
{
    if (n < 3 || n > PMAX)
        return;
    int y0 = p[1], y1 = p[1];
    for (unsigned i = 1; i < n; i++) {
        if (p[2 * i + 1] < y0) y0 = p[2 * i + 1];
        if (p[2 * i + 1] > y1) y1 = p[2 * i + 1];
    }
    if (y0 < C_y0) y0 = C_y0;
    if (y1 > C_y1) y1 = C_y1;
    int xs[PMAX];
    for (int y = y0; y < y1; y++) {
        int k = 0, cy = y * 2 + 1;      /* (twice the row's centre) */
        for (unsigned i = 0; i < n; i++) {
            int ax = p[2 * i], ay = p[2 * i + 1] * 2, bx = p[2 * ((i + 1) % n)], by = p[2 * ((i + 1) % n) + 1] * 2;
            if ((ay <= cy && by > cy) || (by <= cy && ay > cy))
                xs[k++] = ax + (int)((long)(cy - ay) * (bx - ax) / (by - ay));
        }
        for (int i = 1; i < k; i++)     /* (a handful: insertion sort) */
            for (int j = i; j > 0 && xs[j - 1] > xs[j]; j--) { int t = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = t; }
        for (int i = 0; i + 1 < k; i += 2)
            fill(xs[i], y, xs[i + 1], y + 1, c);
    }
}

static nserror p_polygon(const struct redraw_context *ctx, const plot_style_t *s, const int *p, unsigned n)
{
    (void)ctx;
    if (s->fill_type != PLOT_OP_TYPE_NONE)
        poly_fill(p, n, argb(s->fill_colour));
    if (s->stroke_type != PLOT_OP_TYPE_NONE)
        for (unsigned i = 0; i < n; i++)
            line(p[2 * i], p[2 * i + 1], p[2 * ((i + 1) % n)], p[2 * ((i + 1) % n) + 1], stroke_w(s), s->stroke_type,
                 argb(s->stroke_colour));
    return NSERROR_OK;
}

static int isqrt(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

static nserror p_disc(const struct redraw_context *ctx, const plot_style_t *s, int x, int y, int r)
{
    (void)ctx;
    if (r <= 0 || r > 2048)
        return NSERROR_OK;
    for (int dy = -r; dy <= r; dy++) {
        int o = isqrt(r * r - dy * dy);
        if (s->fill_type != PLOT_OP_TYPE_NONE)
            fill(x - o, y + dy, x + o + 1, y + dy + 1, argb(s->fill_colour));
        if (s->stroke_type != PLOT_OP_TYPE_NONE) {
            int ri = r - stroke_w(s), in = ri * ri - dy * dy >= 0 ? isqrt(ri * ri - dy * dy) + 1 : 0;
            unsigned c = argb(s->stroke_colour);
            if (in > o) in = o;
            if (in == 0)
                fill(x - o, y + dy, x + o + 1, y + dy + 1, c);
            else {
                fill(x - o, y + dy, x - in + 1, y + dy + 1, c);
                fill(x + in, y + dy, x + o + 1, y + dy + 1, c);
            }
        }
    }
    return NSERROR_OK;
}

/* sin of 0..90 degrees in 5 degree steps, times 1024 */
static const short sin5[19] = { 0, 89, 178, 265, 350, 433, 512, 587, 658, 724, 784, 839, 887, 928, 962, 989, 1008,
                                1020, 1024 };
static int isin(int a)                  /* a in degrees (multiples of 5) */
{
    a %= 360;
    if (a < 0) a += 360;
    if (a <= 90) return sin5[a / 5];
    if (a <= 180) return sin5[(180 - a) / 5];
    if (a <= 270) return -sin5[(a - 180) / 5];
    return -sin5[(360 - a) / 5];
}

static nserror p_arc(const struct redraw_context *ctx, const plot_style_t *s, int x, int y, int r, int a1, int a2)
{
    (void)ctx;
    if (r <= 0 || r > 2048)
        return NSERROR_OK;
    a1 -= a1 % 5;
    if (a2 < a1) a2 += 360;
    int px = x + r * isin(a1 + 90) / 1024, py = y - r * isin(a1) / 1024;
    unsigned c = argb(s->fill_type != PLOT_OP_TYPE_NONE ? s->fill_colour : s->stroke_colour);
    for (int a = a1 + 5; a <= a2; a += 5) {
        int nx = x + r * isin(a + 90) / 1024, ny = y - r * isin(a) / 1024;
        line(px, py, nx, ny, 1, PLOT_OP_TYPE_SOLID, c);
        px = nx;
        py = ny;
    }
    return NSERROR_OK;
}

/* a path (SVG pictures: zenith-web-js's handler, section 16): moves, lines and cubic curves (each in 8 lines) through
 * the matrix t; each piece filled (up to PMAX corners) and stroked with the style's colours (NetSurf's SVG handler sets
 * only those: NS_TRANSPARENT is none) */
static void path_end(const int *q, unsigned k, unsigned fc, bool fl)
{
    if (fl && k >= 3)
        poly_fill(q, k, fc);
}
static nserror p_path(const struct redraw_context *ctx, const plot_style_t *s, const float *p, unsigned n,
                      const float t[6])
{
    (void)ctx;
    bool fl = s->fill_colour != NS_TRANSPARENT, st = s->stroke_colour != NS_TRANSPARENT;
    if (!fl && !st)
        return NSERROR_OK;
    unsigned fc = argb(s->fill_colour), sc = argb(s->stroke_colour);
    int w = s->stroke_width >> PLOT_STYLE_RADIX;
    if (w < 1) w = 1;
    int q[2 * PMAX];
    unsigned k = 0;
    float cx = 0, cy = 0, sx = 0, sy = 0;
#define TX(x, y) ((int)(t[0] * (x) + t[2] * (y) + t[4] + 0.5f))
#define TY(x, y) ((int)(t[1] * (x) + t[3] * (y) + t[5] + 0.5f))
#define TO(x, y) do { int nx = TX(x, y), ny = TY(x, y); \
        if (st && k) line(q[2 * k - 2], q[2 * k - 1], nx, ny, w, PLOT_OP_TYPE_SOLID, sc); \
        if (k < PMAX) { q[2 * k] = nx; q[2 * k + 1] = ny; k++; } else if (st) { q[2 * k - 2] = nx; q[2 * k - 1] = ny; } \
    } while (0)
    for (unsigned i = 0; i < n;) {
        int op = (int)p[i];
        if (op == PLOTTER_PATH_MOVE && i + 2 < n) {
            path_end(q, k, fc, fl);
            k = 0;
            cx = sx = p[i + 1];
            cy = sy = p[i + 2];
            TO(cx, cy);
            i += 3;
        } else if (op == PLOTTER_PATH_LINE && i + 2 < n) {
            cx = p[i + 1];
            cy = p[i + 2];
            TO(cx, cy);
            i += 3;
        } else if (op == PLOTTER_PATH_BEZIER && i + 6 < n) {
            float x1 = p[i + 1], y1 = p[i + 2], x2 = p[i + 3], y2 = p[i + 4], x3 = p[i + 5], y3 = p[i + 6];
            for (int j = 1; j <= 8; j++) {
                float u = j / 8.0f, v = 1 - u;
                float a = v * v * v, b = 3 * v * v * u, c = 3 * v * u * u, d = u * u * u;
                TO(a * cx + b * x1 + c * x2 + d * x3, a * cy + b * y1 + c * y2 + d * y3);
            }
            cx = x3;
            cy = y3;
            i += 7;
        } else if (op == PLOTTER_PATH_CLOSE) {
            if (k) TO(sx, sy);
            path_end(q, k, fc, fl);
            k = 0;
            cx = sx;
            cy = sy;
            i += 1;
        } else
            break;                      /* (a damaged path: what is drawn stays) */
    }
    path_end(q, k, fc, fl);
#undef TO
#undef TX
#undef TY
    return NSERROR_OK;
}

/* ---- fonts ---- */
#define OWNFONTS 6
struct pfont {
    char name[24];
    int size;
    struct dpyfont f;
    int own;                            /* loaded by the browser (else the kit's: never freed here) */
    unsigned use;
    signed char fr[256];                /* (D107) its Latin-1 advances' fractions in 1/64 (DPY_FONT_FRAC; 0 none) */
};
/* (D107, docs/d94-render.md section 17) a server with DPYCAP_FRAC: text measured and drawn in 1/64 pixel, each size
 * stretched to the CSS size's widths (zfont.h); with DPYCAP_TURN a turned box's text is one turned run. ZWEB_FRAC=0
 * turns the fractions off (a measure of their cost) */
static int zp_caps = -1;
static int zp_frac(void)
{
    if (zp_caps < 0) {
        struct dpycaps c;
        memset(&c, 0, sizeof c);
        c.size = sizeof c;
        zp_caps = dpy_caps(&c) < 0 ? 0 : c.flags;
        const char *e = getenv("ZWEB_FRAC");
        if (e && *e == '0')
            zp_caps &= ~(DPYCAP_FRAC | DPYCAP_TURN);
        plot_text_turns = (zp_caps & DPYCAP_TURN) != 0;
    }
    return (zp_caps & DPYCAP_FRAC) != 0;
}
static void font_fracs(struct pfont *pf)
{
    memset(pf->fr, 0, sizeof pf->fr);
    if (zp_frac() && (pf->f.flags & DPYFF_SMOOTH) && dpy_call(DPY_FONT_FRAC, pf->f.id, (unsigned)pf->fr, 0, 0) < 0)
        memset(pf->fr, 0, sizeof pf->fr);
}
static struct pfont fonts[OWNFONTS + ZF_N];
static int nfonts;
static unsigned fuse;
static struct pfont *last_font;
static plot_font_style_t last_style;

static void wide_forget(int font);
static void sym_free(void);

/* (D110) the settings' faces: font-mono for monospace, font-serif for serif, font-sans for the others; bold is
 * NAME-medium or NAME-bold when installed, else NAME (Go: go-medium); a face not installed is Go's. Asked once a name
 * (a file's look), again when the setting changes */
#define TTF_DIR "/usr/share/fonts/truetype/"
static int ttf_there(const char *name)
{
    char p[96];
    return snprintf(p, sizeof p, TTF_DIR "%s.ttf", name) < (int)sizeof p && access(p, R_OK) == 0;
}
static const char *face(int family, int bold)
{
    static char want[3][24], got[3][2][32];
    int k = family == PLOT_FONT_FAMILY_MONOSPACE ? 2 : family == PLOT_FONT_FAMILY_SERIF ? 1 : 0;
    const char *w = k == 2 ? zweb_set.font_mono : k == 1 ? zweb_set.font_serif : zweb_set.font_sans;
    if (!w[0]) w = k == 2 ? "go-mono" : "go";
    if (strcmp(want[k], w)) {
        snprintf(want[k], sizeof want[k], "%s", w);
        int std = !strcmp(w, "go") || !strcmp(w, "go-mono") || !ttf_there(w);
        if (std) {                      /* (Go's own: its medium for bold, Go Mono without one, as before D110) */
            snprintf(got[k][0], sizeof got[k][0], "%s", k == 2 ? "go-mono" : "go");
            snprintf(got[k][1], sizeof got[k][1], "%s", k == 2 ? "go-mono" : "go-medium");
            if (strcmp(w, got[k][0])) zweb_log("font %s not installed: Go", w);
        } else {
            snprintf(got[k][0], sizeof got[k][0], "%s", w);
            snprintf(got[k][1], sizeof got[k][1], "%s-medium", w);
            if (!ttf_there(got[k][1])) {
                snprintf(got[k][1], sizeof got[k][1], "%s-bold", w);
                if (!ttf_there(got[k][1])) snprintf(got[k][1], sizeof got[k][1], "%s", w);
            }
        }
    }
    return got[k][bold];
}

static struct pfont *font_for(const plot_font_style_t *s)
{
    if (last_font && last_style.size == s->size && last_style.weight == s->weight &&
        last_style.family == s->family && last_style.flags == s->flags) {
        last_font->use = ++fuse;
        return last_font;
    }
    const char *name = face(s->family, s->weight >= 600);    /* (D110: the settings' faces) */
    int size = zfont_lines(s->size, PLOT_STYLE_RADIX);      /* (zfont.h: shared with the PC's render harness) */
    /* (D93: no scale of its own here; NetSurf's redraw passes the size times the page's scale, which is the
     * desktop's, zweb.c, and its layout measures at 1x) */
    struct pfont *pf = 0;
    for (int i = 0; i < nfonts; i++)
        if (fonts[i].size == size && !strcmp(fonts[i].name, name)) { pf = &fonts[i]; break; }
    if (!pf) {
        /* the kit's own font of that name and size: used as it is */
        for (int i = 0; i < ZF_N && !pf; i++)
            if (zt_th.font[i].size == size && !strcmp(zt_th.font[i].name, name) && (zt_font[i].flags & DPYFF_SMOOTH)) {
                pf = &fonts[nfonts++];
                memset(pf, 0, sizeof *pf);
                pf->f = zt_font[i];
                font_fracs(pf);
            }
        if (!pf) {
            int own = 0, lru = -1;
            for (int i = 0; i < nfonts; i++)
                if (fonts[i].own) {
                    own++;
                    if (lru < 0 || fonts[i].use < fonts[lru].use) lru = i;
                }
            if (own >= OWNFONTS && lru >= 0) {      /* the least recently used goes */
                dpy_fontfree(fonts[lru].f.id);
                wide_forget(fonts[lru].f.id);
                fonts[lru] = fonts[--nfonts];
                last_font = 0;
            }
            if (nfonts >= OWNFONTS + ZF_N)
                return &fonts[0];
            pf = &fonts[nfonts];
            memset(pf, 0, sizeof *pf);
            int got = dpy_fontload(name, size, DPYFN_SMOOTH, &pf->f);
            if (got < 0 && own > 0) {
                /* (D94) the server's table or this client's share is full: the least recently used own font goes,
                 * and the size is asked again, rather than drawing the page's text in the kit's own size */
                int l = -1;
                for (int i = 0; i < nfonts; i++)
                    if (fonts[i].own && (l < 0 || fonts[i].use < fonts[l].use)) l = i;
                if (l >= 0) {
                    dpy_fontfree(fonts[l].f.id);
                    wide_forget(fonts[l].f.id);
                    fonts[l] = fonts[--nfonts];
                    last_font = 0;
                    pf = &fonts[nfonts];
                    memset(pf, 0, sizeof *pf);
                    got = dpy_fontload(name, size, DPYFN_SMOOTH, &pf->f);
                }
            }
            if (got >= 0) {
                pf->own = 1;
                zweb_log("font %s %d loaded", name, size);
            } else
                pf->f = zt_font[s->family == PLOT_FONT_FAMILY_MONOSPACE ? ZF_MONO : s->weight >= 600 ? ZF_BOLD : ZF_UI];
            font_fracs(pf);
            nfonts++;
        }
        snprintf(pf->name, sizeof pf->name, "%s", name);
        pf->size = size;
    }
    pf->use = ++fuse;
    last_font = pf;
    last_style = *s;
    return pf;
}

void zplot_free_fonts(void)
{
    for (int i = 0; i < nfonts; i++)
        if (fonts[i].own)
            dpy_fontfree(fonts[i].f.id);
    nfonts = 0;
    wide_forget(-1);
    last_font = 0;
    sym_free();                         /* (D116: the symbols font and its glyphs too) */
}

/* the next code point of s at *i (n bytes; a bad byte is itself, as Latin-1) */
static unsigned next_cp(const char *s, size_t n, size_t *i)
{
    const unsigned char *u = (const unsigned char *)s;
    unsigned c = u[*i];
    int k = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (k <= 0 || *i + (size_t)k >= n) {
        (*i)++;
        return c;
    }
    unsigned v = c & (0x3F >> k);
    for (int j = 1; j <= k; j++) {
        if ((u[*i + j] & 0xC0) != 0x80) { (*i)++; return c; }
        v = v << 6 | (u[*i + j] & 0x3F);
    }
    *i += (size_t)k + 1;
    return v;
}

/* the widths of code points past Latin-1, for every font: one round trip to the server each (DPY_TEXTW), then
 * remembered in a table shared by the fonts (open addressing by font and code point; emptied when three quarters
 * full: a page in Greek, Cyrillic or Japanese asks for each of its characters once, not once a font a run) */
#define WIDEMAX 512
static struct wide { unsigned cp; unsigned short font; unsigned char w, used; } wide[WIDEMAX];
static int nwide;

static int cp_width(struct pfont *pf, const char *s, size_t at, size_t len, unsigned cp)
{
    if (cp < 256)
        return cp == 0xAD ? 0 : pf->f.adv[cp];     /* (D102: a soft hyphen takes no room; redraw.c leaves it out) */
    unsigned h = ((cp * 2654435761u ^ (unsigned)pf->f.id * 40503u) >> 23) & (WIDEMAX - 1);  /* (9 bits; masked:
                                                    * Emu68's multiply-then-lsr.l Dn fault) */
    for (;; h = (h + 1) & (WIDEMAX - 1)) {
        struct wide *e = &wide[h];
        if (!e->used)
            break;
        if (e->cp == cp && e->font == (unsigned short)pf->f.id)
            return e->w;
    }
    int w = dpy_rtextw(pf->f.id, s + at, (int)len);
    if (w < 0 || w > 255) w = pf->f.other;
    if (nwide >= WIDEMAX * 3 / 4) {
        memset(wide, 0, sizeof wide);
        nwide = 0;
        h = (cp * 2654435761u ^ (unsigned)pf->f.id * 40503u) >> 23;
    }
    wide[h] = (struct wide){ cp, (unsigned short)pf->f.id, (unsigned char)w, 1 };
    nwide++;
    return w;
}
static void wide_forget(int font)       /* a font given back (-1: all): its widths go (its id may come again) */
{
    for (int i = 0; i < WIDEMAX; i++)
        if (wide[i].used && (font < 0 || wide[i].font == (unsigned short)font)) {
            memset(wide, 0, sizeof wide);   /* (simplest: all of them; a font is freed seldom) */
            nwide = 0;
            return;
        }
}

/* ---- D116 (docs/d94-render.md section 23): the symbols font. A character the Go fonts lack and the symbols font
 * has (zsym.h) is measured from it and drawn as a small picture: the font (23 KB) and the TrueType part that draws it
 * (/lib/zenith-web/ttf: ttf.c, 9 KB, zpart.c) are read at the first such character a page has, and a glyph is drawn
 * at a size (ttf.c's coverage) only when it is first shown, then kept with its picture in the server (in the text's
 * colour) until SYM_MAX others came after it ---- */
#define TTFPART "/lib/zenith-web/ttf"
extern const unsigned long zttfimp_n, zttfimp_hash;
extern char *const zttfimp_tab[];
static const struct zttf_api *T_;       /* the part's functions, once read */
#define SYM_MAX 48
static struct sglyph {
    unsigned short cp;
    unsigned char lines, base;
    signed char x0;
    unsigned char w, h, top;
    unsigned col;                       /* the colour its picture has */
    int img;                            /* the server's picture, 0 none */
    unsigned use;
    unsigned char *cov;                 /* w x h coverage 0-15, a byte a pixel */
} syms[SYM_MAX];
static struct ttf sym_t;
static unsigned char *sym_d;
static int sym_state;                   /* 0 not read, 1 read, -1 cannot be */
static unsigned sym_use;
static long sym_bytes;                  /* (-v) the coverage kept */
/* (displayd's smooth text: coverage to alpha, gamma 1.2) */
static const unsigned char sym_gamma[16] = { 0, 27, 48, 67, 85, 102, 119, 135, 151, 167, 182, 197, 212, 226, 241, 255 };

static int sym_open(void)
{
    if (sym_state)
        return sym_state > 0;
    sym_state = -1;
    if (!T_) {
        static const struct zpart_imports imp = { &zttfimp_n, &zttfimp_hash, zttfimp_tab };
        const char *why;
        const struct zttf_api *(*start)(void) = (const struct zttf_api *(*)(void))zpart_load(TTFPART, &imp, &why);
        if (!start || !(T_ = start())) {
            zweb_log("symbols: " TTFPART " %s: the characters drawn as boxes", start ? "gave nothing" : why);
            return 0;
        }
    }
    FILE *f = fopen(TTF_DIR ZSYM_FILE, "rb");
    if (!f) {
        zweb_log("symbols: " TTF_DIR ZSYM_FILE " not there: the characters drawn as boxes");
        return 0;
    }
    long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (n > 0 && n <= (256L << 10) && fseek(f, 0, SEEK_SET) == 0 && (sym_d = malloc((size_t)n)) &&
        fread(sym_d, 1, (size_t)n, f) == (size_t)n) {
        const char *why = T_->open(&sym_t, sym_d, (unsigned)n);
        if (!why) {
            sym_state = 1;
            zweb_log("symbols: %s read, %ld bytes", ZSYM_FILE, n);
        } else
            zweb_log("symbols: %s: %s", ZSYM_FILE, why);
    }
    fclose(f);
    if (sym_state < 0) {
        free(sym_d);
        sym_d = 0;
    }
    return sym_state > 0;
}
/* cp's advance in 1/64 pixel at lines, or -1 (the font cannot be read, or lacks it) */
static int sym_adv64(int lines, unsigned cp)
{
    if (!sym_open())
        return -1;
    unsigned gi = T_->index(&sym_t, cp);
    int a, l;
    if (!gi || T_->hmetrics(&sym_t, gi, &a, &l))
        return -1;
    return zsym_a64(a, sym_t.upem, zsym_em64(lines));
}
static void sym_drop(struct sglyph *g)
{
    if (g->img) {
        dpy_flush();                    /* (the queued orders that draw it first, as up_free) */
        dpy_image_free(g->img);
    }
    sym_bytes -= (long)g->w * g->h;
    free(g->cov);
    memset(g, 0, sizeof *g);
}
static void sym_free(void)
{
    for (int i = 0; i < SYM_MAX; i++)
        if (syms[i].use)
            sym_drop(&syms[i]);
    free(sym_d);
    sym_d = 0;
    sym_state = 0;
}
/* cp's glyph at lines (base: the baseline's line), drawn the first time -> it, or 0 */
static struct sglyph *sym_glyph(int lines, int base, unsigned cp)
{
    struct sglyph *g = 0, *old = &syms[0];
    for (int i = 0; i < SYM_MAX; i++) {
        if (syms[i].use && syms[i].cp == cp && syms[i].lines == lines && syms[i].base == base) {
            syms[i].use = ++sym_use;
            return &syms[i];
        }
        if (syms[i].use < old->use)
            old = &syms[i];
    }
    if (!sym_open() || lines > TTF_MAXH)
        return 0;
    unsigned gi = T_->index(&sym_t, cp);
    struct ttf_grey *gr = malloc(sizeof *gr);
    void *work = malloc(TTF_WORK);
    int em = zsym_em64(lines);
    if (gi && gr && work && !T_->grey(&sym_t, gi, em, em, lines, base, work, gr)) {
        g = old;
        if (g->use)
            sym_drop(g);
        int area = gr->w * gr->h;
        g->cov = area ? malloc((size_t)area) : 0;
        if (area && !g->cov)
            g = 0;
        else {
            for (int y = 0; y < gr->h; y++)
                for (int x = 0; x < gr->w; x++)
                    g->cov[y * gr->w + x] = (gr->cov[y * ((gr->w + 1) / 2) + (x >> 1)] >> (x & 1 ? 0 : 4)) & 15;
            g->cp = (unsigned short)cp;
            g->lines = (unsigned char)lines;
            g->base = (unsigned char)base;
            g->x0 = (signed char)gr->x0;
            g->w = (unsigned char)gr->w;
            g->h = (unsigned char)gr->h;
            g->top = (unsigned char)gr->top;
            g->use = ++sym_use;
            sym_bytes += (long)gr->w * gr->h;
            zweb_log("symbols: U+%04X at %d lines drawn (%d x %d; %d kept, %ld bytes)", cp, lines, gr->w, gr->h,
                     (int)(sym_use < SYM_MAX ? sym_use : SYM_MAX), sym_bytes);
        }
    }
    free(work);
    free(gr);
    return g;
}
static void image_at(int id, int iw, int ih, int x, int y);
/* the glyph of cp drawn with its pen at x, the line's top at top, in fg (0xAARRGGBB) */
static void sym_draw(struct pfont *pf, unsigned cp, int x, int top, unsigned fg)
{
    int lines = pf->size > 0 ? pf->size : pf->f.height;
    struct sglyph *g = sym_glyph(lines, pf->f.baseline, cp);
    if (!g || !g->w || !g->h)
        return;
    if (!g->img || g->col != fg) {
        if (g->img) {
            dpy_flush();
            dpy_image_free(g->img);
            g->img = 0;
        }
        unsigned *px = malloc((size_t)g->w * g->h * 4);
        if (!px)
            return;
        unsigned a0 = fg >> 24, r = fg >> 16 & 255, gg = fg >> 8 & 255, b = fg & 255;
        for (int i = 0; i < g->w * g->h; i++) {
            unsigned a = sym_gamma[g->cov[i]] * a0 / 255;
            px[i] = a << 24 | (r * a / 255) << 16 | (gg * a / 255) << 8 | b * a / 255;
        }
        g->img = dpy_image_argb(g->w, g->h, px);
        free(px);
        if (g->img <= 0) {
            g->img = 0;
            return;
        }
        g->col = fg;
    }
    image_at(g->img, g->w, g->h, x + g->x0, top + g->top);
}

/* (D93) NetSurf lays the page out in CSS pixels and draws it at the desktop's scale (zweb.c sets its scale option):
 * the layout measures with the font the drawing will use (the size times the scale) and takes its widths divided by
 * the scale, so what is measured is what is drawn and one set of fonts serves both. Widths in halves of a CSS pixel
 * would not help NetSurf (whole pixels), so a word's width is rounded up: never narrower than its drawing. */
static int Q = 2;                       /* the scale in halves (zt_th.q: 2 1x, 3 1.5x, 4 2x) */
void zplot_set_scale(int q) { Q = q >= 2 && q <= 8 ? q : 2; }
static struct pfont *measure_font(const plot_font_style_t *fs)
{
    if (Q == 2)
        return font_for(fs);
    plot_font_style_t d = *fs;
    d.size = fs->size * Q / 2;
    return font_for(&d);
}
static int css_px(int w) { return Q == 2 ? w : (w * 2 + Q - 1) / Q; }      /* drawn pixels -> CSS, rounded up */

/* (D100, patch 0025) letter-spacing and word-spacing in CSS pixels << 10 (the layout's, unscaled) for a character */
static int spacing(const plot_font_style_t *fs, unsigned cp)
{
    return fs->letter_spacing + (cp == ' ' ? fs->word_spacing : 0);
}

/* (D107) the stretch for fs's size in pf (2048: none; a stand-in font of another size, or no fractions) */
static int fs_k(const plot_font_style_t *fs, struct pfont *pf, int drawn)
{
    if (!zp_frac() || !(pf->f.flags & DPYFF_SMOOTH) || pf->f.height != pf->size)
        return 2048;
    long sz = drawn || Q == 2 ? fs->size : fs->size * Q / 2;
    return zfont_stretch(sz, PLOT_STYLE_RADIX, pf->size);
}
/* a code point's step in 1/64 pixel: its whole width with the font's fraction, stretched by k (the server's
 * TA_FRAC rule); without fractions its width * 64 */
static int cp_w64(struct pfont *pf, const char *s, size_t at, size_t len, unsigned cp, int k)
{
    if (cp >= 0x2000 && cp < 0x3000 && zsym_is(cp)) {     /* (D116) from the symbols font */
        int a = sym_adv64(pf->size > 0 ? pf->size : pf->f.height, cp);
        if (a >= 0)
            return zp_frac() ? zfont_step(a, k) : (a + 32) >> 6 << 6;
    }
    int w = cp_width(pf, s, at, len, cp);
    if (!zp_frac())
        return w * 64;
    return zfont_step(w * 64 + (cp < 256 && cp != 0xAD ? pf->fr[cp] : 0), k);
}

static nserror l_width(const plot_font_style_t *fs, const char *s, size_t n, int *width)
{
    struct pfont *pf = measure_font(fs);
    int w = 0, sp = 0, k = fs_k(fs, pf, 0);
    for (size_t i = 0; i < n; ) {
        size_t at = i;
        unsigned cp = next_cp(s, n, &i);
        w += cp_w64(pf, s, at, i - at, cp, k);
        if (fs->letter_spacing | fs->word_spacing) sp += spacing(fs, cp);
    }
    *width = css_px((w + 63) >> 6) + (sp >> 10);
    return NSERROR_OK;
}

static nserror l_position(const plot_font_style_t *fs, const char *s, size_t n, int x, size_t *off, int *ax)
{
    struct pfont *pf = measure_font(fs);
    int w = 0, k = fs_k(fs, pf, 0);
    size_t i = 0;
    x = x * Q / 2 * 64;                 /* (CSS pixels -> drawn, in 1/64) */
    while (i < n) {
        size_t at = i;
        unsigned cp = next_cp(s, n, &i);
        int cw = cp_w64(pf, s, at, i - at, cp, k) + ((spacing(fs, cp) * Q / 2) >> 4);
        if (x < w + cw / 2) { i = at; break; }
        w += cw;
    }
    *off = i;
    *ax = css_px((w + 63) >> 6);
    return NSERROR_OK;
}

/* (D102, patch 0026) a line may break after a hyphen between letters (not before a digit) and after a slash
 * before a letter or digit (not in "//"), as Firefox's line breaker does: "long-|distance", "example.com/|path" */
static int brk_after(const char *s, size_t n, size_t i)
{
    unsigned char c = (unsigned char)s[i], p, x;
    if (i == 0 || i + 1 >= n || (c != '-' && c != '/'))
        return 0;
    p = (unsigned char)s[i - 1];
    x = (unsigned char)s[i + 1];
    if (c == '-')
        return (p >= 0x80 || ((p | 32) >= 'a' && (p | 32) <= 'z')) && x != ' ' && x != '-' && !(x >= '0' && x <= '9');
    return p != '/' && p != ' ' && (x >= 0x80 || (x >= '0' && x <= '9') || ((x | 32) >= 'a' && (x | 32) <= 'z'));
}

static nserror l_split(const plot_font_style_t *fs, const char *s, size_t n, int x, size_t *off, int *ax)
{
    struct pfont *pf = measure_font(fs);
    int w = 0, sp_x = 0, k = fs_k(fs, pf, 0);
    size_t i = 0, sp = 0;
    x = x * Q / 2 * 64;                 /* (in 1/64 drawn pixels, D107) */
    while (i < n) {
        if (s[i] == ' ' && i) { sp = i; sp_x = w; }
        size_t at = i;
        unsigned cp = next_cp(s, n, &i);
        w += cp_w64(pf, s, at, i - at, cp, k) + ((spacing(fs, cp) * Q / 2) >> 4);
        if (w > x && sp) {
            *off = sp;
            *ax = css_px((sp_x + 63) >> 6);
            return NSERROR_OK;
        }
        if (brk_after(s, n, at)) { sp = i; sp_x = w; }
    }
    *off = n;
    *ax = css_px((w + 63) >> 6);
    return NSERROR_OK;
}

static struct gui_layout_table layout = { .width = l_width, .position = l_position, .split = l_split };
struct gui_layout_table *zweb_layout = &layout;

/* (D107) a run in 1/64 pixel (TA_FRAC, stretched by k) from x: pieces of at most 190 bytes (an order's limit), each
 * at the pen rounded */
static void frac_run(struct pfont *pf, int k, int x, int top, unsigned fg, const char *s, size_t n)
{
    int pen = 0, attr = TA_FRAC | TA_ANGLE(k - 1792);
    for (size_t i = 0; i < n; ) {
        size_t e = i;
        while (e < n && e - i < 190)
            next_cp(s, n, &e);
        dpy_rtext(P_win, &pf->f, x + ((pen + 32) >> 6), top, fg, 0, attr, s + i, (int)(e - i));
        for (size_t j = i; j < e; ) {
            size_t at = j;
            unsigned cp = next_cp(s, n, &j);
            pen += cp_w64(pf, s, at, j - at, cp, k);
        }
        i = e;
    }
}

/* (D116) a run with characters of the symbols font: the text between them as runs, each of them its picture */
static void sym_run(struct pfont *pf, int k, int x, int top, unsigned fg, const char *s, size_t n)
{
    int pen = 0, seg_pen = 0;
    size_t seg = 0;
    for (size_t i = 0; i < n; ) {
        size_t at = i;
        unsigned cp = next_cp(s, n, &i);
        int w = cp_w64(pf, s, at, i - at, cp, k);
        if (cp >= 0x2000 && cp < 0x3000 && zsym_is(cp)) {
            if (at > seg) {
                if (zp_caps & DPYCAP_FRAC)
                    frac_run(pf, k, x + ((seg_pen + 32) >> 6), top, fg, s + seg, at - seg);
                else
                    dpy_rtext(P_win, &pf->f, x + (seg_pen >> 6), top, fg, 0, 0, s + seg, (int)(at - seg));
            }
            sym_draw(pf, cp, x + ((pen + 32) >> 6), top, fg);
            seg = i;
            seg_pen = pen + w;
        }
        pen += w;
    }
    if (n > seg) {
        if (zp_caps & DPYCAP_FRAC)
            frac_run(pf, k, x + ((seg_pen + 32) >> 6), top, fg, s + seg, n - seg);
        else
            dpy_rtext(P_win, &pf->f, x + (seg_pen >> 6), top, fg, 0, 0, s + seg, (int)(n - seg));
    }
}

static nserror p_text(const struct redraw_context *ctx, const plot_font_style_t *fs, int x, int y, const char *s,
                      size_t n)
{
    (void)ctx;
    if (P_win < 0 || !n || C_x1 <= C_x0 || C_y1 <= C_y0)
        return NSERROR_OK;
    struct pfont *pf = font_for(fs);
    int k = fs_k(fs, pf, 1);
    unsigned fg = 0xFF000000u | argb(fs->foreground);
    if (PLOT_FONT_TURN(fs->flags) && (zp_caps & DPYCAP_TURN)) {
        /* (D107, patch 0032) a turned box's text: one run turned about its baseline's start (the server clips) */
        int d = PLOT_FONT_TURN(fs->flags) % 360;
        if (n > 190) n = 190;
        dpy_rtext(P_win, &pf->f, x, y, fg, 0, TA_TURN | TA_ANGLE(d < 0 ? d + 360 : d) |
                  ((zp_caps & DPYCAP_FRAC) ? TA_FRAC : 0), s, (int)n);
        return NSERROR_OK;
    }
    int top = y - pf->f.baseline;
    if (top >= C_y1 || top + pf->f.height <= C_y0 || x >= C_x1 || x < -8000 || top < -8000)
        return NSERROR_OK;
    /* a run starting far left of the clip: the characters wholly outside left out (the server's coordinates are
     * 16-bit and the run's width counts) */
    size_t i = 0;
    int x64 = x * 64;
    while (i < n && x64 < (C_x0 - 64) * 64) {
        size_t at = i;
        unsigned cp = next_cp(s, n, &i);
        int cw = cp_w64(pf, s, at, i - at, cp, k);
        if (x64 + cw > (C_x0 - 64) * 64) { i = at; break; }
        x64 += cw;
    }
    x = (x64 + 32) >> 6;
    size_t e = i;
    for (int w = x64; e < n && w < (C_x1 + 64) * 64; ) {
        size_t at = e;
        unsigned cp = next_cp(s, n, &e);
        w += cp_w64(pf, s, at, e - at, cp, k);
    }
    if (e > i && !(fs->letter_spacing | fs->word_spacing)) {
        if (zsym_in(s + i, e - i) && sym_open())
            sym_run(pf, k, x, top, fg, s + i, e - i);
        else if (zp_caps & DPYCAP_FRAC)
            frac_run(pf, k, x, top, fg, s + i, e - i);
        else
            dpy_rtext(P_win, &pf->f, x, top, fg, 0, 0, s + i, (int)(e - i));
    } else if (e > i) {
        /* (D100, patch 0025) letter-/word-spacing: a character at a time, the spacing (drawn pixels << 10, the
         * redraw scaled it) after each */
        int fx = x64 << 4;
        for (size_t q = i; q < e; ) {
            size_t at = q;
            unsigned cp = next_cp(s, n, &q);
            if (cp >= 0x2000 && cp < 0x3000 && zsym_is(cp) && sym_open())
                sym_draw(pf, cp, fx >> 10, top, fg);
            else
                dpy_rtext(P_win, &pf->f, fx >> 10, top, fg, 0, 0, s + at, (int)(q - at));
            fx += (cp_w64(pf, s, at, q - at, cp, k) << 4) + spacing(fs, cp);
        }
    }
    return NSERROR_OK;
}

/* ---- bitmaps ---- */
struct bitmap {
    int w, h;
    bool opaque;
    unsigned *px;                       /* A R G B premultiplied (bitmap_set_format), w * h */
    int img, iw, ih;                    /* the server's copy (0: none) at iw x ih */
    unsigned nmod;                      /* (D113) times changed: a canvas drawn again and again goes by DPY_PIXELS */
    struct bitmap *prev, *next;         /* uploaded, the most recently drawn first */
};
static struct bitmap *up_head;
static long up_bytes;
/* the server's copies kept, bytes: 3 MB, or the screen's size where that is more (D95: the server gives a client a
 * screen and a quarter; a canvas drawn 2x on the PiStorm's 1.5x desktop is 1440 x 1152, 6.6 MB, and was not drawn) */
#define UPLOAD_MAX ((long)dpy_w * dpy_h * 4 > (3L << 20) ? (long)dpy_w * dpy_h * 4 : (3L << 20))

static void up_unlink(struct bitmap *b)
{
    if (b->prev) b->prev->next = b->next; else if (up_head == b) up_head = b->next;
    if (b->next) b->next->prev = b->prev;
    b->prev = b->next = 0;
}
static void up_free(struct bitmap *b)
{
    if (!b->img)
        return;
    dpy_flush();                        /* (D103) the queued orders that draw it first: freed before them, they were
                                         * dropped as stale and a canvas animation showed only its page's background */
    dpy_image_free(b->img);
    up_bytes -= (long)b->iw * b->ih * 4;
    b->img = 0;
    up_unlink(b);
}
int zplot_upload_bytes(void) { return (int)up_bytes; }
void zplot_drop_uploads(void)
{
    while (up_head)
        up_free(up_head);
}

static void *b_create(int w, int h, enum gui_bitmap_flags f)
{
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || (long)w * h > (8L << 20) / 4)
        return 0;
    struct bitmap *b = calloc(1, sizeof *b);
    if (!b)
        return 0;
    b->px = (f & BITMAP_CLEAR) ? calloc((size_t)w * h, 4) : malloc((size_t)w * h * 4);
    if (!b->px) {
        free(b);
        return 0;
    }
    b->w = w;
    b->h = h;
    b->opaque = (f & BITMAP_OPAQUE) != 0;
    return b;
}
static void b_destroy(void *v)
{
    struct bitmap *b = v;
    if (!b) return;
    up_free(b);
    free(b->px);
    free(b);
}
static void b_set_opaque(void *v, bool o) { ((struct bitmap *)v)->opaque = o; }
static bool b_get_opaque(void *v) { return ((struct bitmap *)v)->opaque; }
static unsigned char *b_buffer(void *v) { return (unsigned char *)((struct bitmap *)v)->px; }
static size_t b_rowstride(void *v) { return (size_t)((struct bitmap *)v)->w * 4; }
static int b_width(void *v) { return ((struct bitmap *)v)->w; }
static int b_height(void *v) { return ((struct bitmap *)v)->h; }
static void b_modified(void *v)
{
    struct bitmap *b = v;
    if (b->nmod < 255)
        b->nmod++;
    up_free(b);
}
static nserror b_render(struct bitmap *b, struct hlcache_handle *c) { (void)b; (void)c; return NSERROR_NOT_IMPLEMENTED; }

static struct gui_bitmap_table bitmap_table = {
    .create = b_create, .destroy = b_destroy, .set_opaque = b_set_opaque, .get_opaque = b_get_opaque,
    .get_buffer = b_buffer, .get_rowstride = b_rowstride, .get_width = b_width, .get_height = b_height,
    .modified = b_modified, .render = b_render,
};
struct gui_bitmap_table *zweb_bitmap = &bitmap_table;

unsigned long long zplot_up_us;          /* (D109, ZWEB_ANIMLOG) the time spent scaling and sending pictures */

/* (-v, D95) pictures uploaded again and again (a canvas animation): how many and their time, every 10 s */
static void up_stat(int w, int h, uint64_t us)
{
    static uint64_t since, total;
    static unsigned n;
    uint64_t now = zweb_clock_us();
    if (!since) since = now;
    n++;
    total += us;
    if (now - since >= 10000000u) {
        zweb_log("pictures: %u uploads in %lu ms (the last %d x %d), %lu ms scaling and sending",
                 n, (unsigned long)((now - since) / 1000u), w, h, (unsigned long)(total / 1000u));
        since = now;
        total = 0;
        n = 0;
    }
}

/* the server's copy at w x h (nearest pixel when another size is asked), repeated kx times across and ky down (a
 * small background tile: a few orders a screen, not thousands) -> its id, 0 none */
static int upload(struct bitmap *b, int w, int h, int kx, int ky)
{
    int sw = w, sh = h;
    w *= kx;
    h *= ky;
    if (b->img && b->iw == w && b->ih == h) {
        up_unlink(b);
        b->next = up_head;
        if (up_head) up_head->prev = b;
        up_head = b;
        return b->img;
    }
    up_free(b);
    if (w <= 0 || h <= 0 || (long)w * h * 4 > UPLOAD_MAX) {
        zweb_log("picture: %d x %d is more than the %ld KB kept: not drawn", w, h, UPLOAD_MAX >> 10);
        return 0;
    }
    uint64_t t0 = zweb_clock_us();
    long bytes = (long)w * h * 4;
    while (up_head && up_bytes + bytes > UPLOAD_MAX) {     /* the least recently drawn go first */
        struct bitmap *t = up_head;
        while (t->next) t = t->next;
        up_free(t);
    }
    const unsigned *src = b->px;
    unsigned *tmp = 0;
    if (w != b->w || h != b->h) {
        /* nearest pixel without a divide a pixel (D95: a canvas animation uploads its frame every time, 960 x 768 on
         * the PiStorm's 1.5x desktop): the source column of each column once (stepped, as a line is drawn), a row
         * that comes from the same source row as the one above copied whole */
        int *col = malloc((size_t)w * sizeof *col);
        if (!col || !(tmp = malloc((size_t)bytes))) {
            free(col);
            return 0;
        }
        for (int x = 0, sx = 0, e = 0; x < w; x++) {
            if (x % sw == 0) { sx = 0; e = 0; }         /* (a repeated tile starts again) */
            col[x] = sx;
            for (e += b->w; e >= sw; e -= sw) sx++;
        }
        for (int y = 0, sy = 0, e = 0, last = -1; y < h; y++) {
            if (y % sh == 0) { sy = 0; e = 0; }
            unsigned *d = tmp + (long)y * w;
            if (sy == last)
                memcpy(d, d - w, (size_t)w * 4);
            else {
                const unsigned *r = b->px + (long)sy * b->w;
                for (int x = 0; x < w; x++)
                    d[x] = r[col[x]];
            }
            last = sy;
            for (e += b->h; e >= sh; e -= sh) sy++;
        }
        free(col);
        src = tmp;
    }
    int id = dpy_image_argb(w, h, src);
    if (id <= 0 && up_head) {           /* the server's room for pictures is full: ours given back, once more */
        while (up_head) up_free(up_head);
        id = dpy_image_argb(w, h, src);
    }
    free(tmp);
    up_stat(w, h, zweb_clock_us() - t0);
    zplot_up_us += zweb_clock_us() - t0;
    if (id <= 0)
        return 0;
    b->img = id;
    b->iw = w;
    b->ih = h;
    up_bytes += bytes;
    b->next = up_head;
    if (up_head) up_head->prev = b;
    up_head = b;
    return id;
}

static void image_at(int id, int iw, int ih, int x, int y)
{
    int x0 = x > C_x0 ? x : C_x0, y0 = y > C_y0 ? y : C_y0;
    int x1 = x + iw < C_x1 ? x + iw : C_x1, y1 = y + ih < C_y1 ? y + ih : C_y1;
    if (x1 > x0 && y1 > y0)
        dpy_rimage(P_win, id, x0 - x, y0 - y, x1 - x0, y1 - y0, x0, y0, 255);
}

static nserror p_bitmap(const struct redraw_context *ctx, struct bitmap *b, int x, int y, int w, int h, colour bg,
                        bitmap_flags_t flags)
{
    (void)ctx;
    (void)bg;
    if (P_win < 0 || !b || w <= 0 || h <= 0 || C_x1 <= C_x0 || C_y1 <= C_y0)
        return NSERROR_OK;
    int rx = (flags & BITMAPF_REPEAT_X) != 0, ry = (flags & BITMAPF_REPEAT_Y) != 0;
    if (!rx && !ry && (x >= C_x1 || y >= C_y1 || x + w <= C_x0 || y + h <= C_y0))
        return NSERROR_OK;
    if (w == 1 && h == 1 && (rx || ry)) {    /* a one-pixel background: a fill */
        unsigned p = b->px[0];
        if ((p >> 24) == 255) {
            int fx0 = rx ? C_x0 : x, fy0 = ry ? C_y0 : y;
            fill(fx0, fy0, rx ? C_x1 : x + 1, ry ? C_y1 : y + 1, p);
            return NSERROR_OK;
        }
    }
    static int nostretch = -1, nopixels = -1;
    if (nostretch < 0) nostretch = getenv("ZWEB_NOSTRETCH") != NULL;
    if (nopixels < 0) nopixels = getenv("ZWEB_NOPIXELS") != NULL;
    if (!rx && !ry && b->nmod >= 2 && !nopixels && w <= 4096 && h <= 4096 && (long)b->w * b->h <= DPYPIX_MAX &&
        x >= -4096 && y >= -4096 && x <= 4095 && y <= 4095) {
        /* (D113, docs/d111-canvas-frames.md 2) a picture changed again and again (a canvas animation's frame): the
         * server reads it out of our memory and stretches it onto the window in one pass (DPY_PIXELS' PIXF_ARGB32),
         * no copy sent and none kept in the server; the plotter's clip goes with it. ZWEB_NOPIXELS=1: the upload */
        zp_frac();
        if (zp_caps & DPYCAP_PIXELS32) {
            int cx0 = C_x0 < 0 ? 0 : C_x0, cy0 = C_y0 < 0 ? 0 : C_y0;
            if (C_x1 <= cx0 || C_y1 <= cy0)
                return NSERROR_OK;
            struct dpypixels q;
            memset(&q, 0, sizeof q);
            q.size = sizeof q;
            q.format = PIXF_ARGB32;
            q.scale = 1;
            q.data = (unsigned)b->px;
            q.bpr = (unsigned short)(b->w * 4);
            q.w = (unsigned short)b->w;
            q.h = (unsigned short)b->h;
            q.dx = (short)x;
            q.dy = (short)y;
            q.dw = (unsigned short)w;
            q.dh = (unsigned short)h;
            q.cx = (short)cx0;
            q.cy = (short)cy0;
            q.cw = (unsigned short)(C_x1 - cx0);
            q.ch = (unsigned short)(C_y1 - cy0);
            uint64_t t0 = zweb_clock_us();
            dpy_flush();                /* (the orders before it drawn first: it is drawn when it arrives) */
            int r = b->w * 4 <= 65535 ? dpy_call(DPY_PIXELS, (unsigned)P_win, (unsigned)&q, 0, 0) : -EINVAL;
            zplot_up_us += zweb_clock_us() - t0;
            if (r == 0)
                return NSERROR_OK;
            zweb_log("picture: DPY_PIXELS %d x %d refused (%d): uploaded instead", b->w, b->h, r);
            nopixels = 1;
        }
    }
    if (!rx && !ry && (w != b->w || h != b->h) && w <= 4096 && h <= 4096 && !nostretch &&
        x >= -32768 && y >= -32768 && x <= 32767 && y <= 32767) {
        /* (D109) a picture drawn at another size (a canvas animation's 320 x 256 frame on a 545 x 436 box): sent at
         * its own size and stretched by the server (O_NINE without corners: the nearest pixel, the window's clip):
         * no scaled copy made here and a third of the bytes sent (the cracktro: 3.3 s of every 17 s frame was the
         * copy and its sending on a 68020). ZWEB_NOSTRETCH=1: the old way, for comparison */
        zp_frac();
        if (zp_caps & DPYCAP_SHARED) {
            int id = upload(b, b->w, b->h, 1, 1);
            if (id)
                dpy_nine(P_win, id, 0, 0, 0, 0, x, y, w, h, 255);
            return NSERROR_OK;
        }
    }
    int kx = rx && w < 64 ? (64 + w - 1) / w : 1, ky = ry && h < 64 ? (64 + h - 1) / h : 1;
    int id = upload(b, w, h, kx, ky);
    if (!id)
        return NSERROR_OK;
    w *= kx;
    h *= ky;
    int sx = x, sy = y;
    if (rx) { while (sx > C_x0) sx -= w; while (sx + w <= C_x0) sx += w; }
    if (ry) { while (sy > C_y0) sy -= h; while (sy + h <= C_y0) sy += h; }
    for (int ty = sy; ty < (ry ? C_y1 : sy + 1); ty += h)
        for (int tx = sx; tx < (rx ? C_x1 : sx + 1); tx += w)
            image_at(id, w, h, tx, ty);
    return NSERROR_OK;
}

const struct plotter_table zweb_plotters = {
    .clip = p_clip, .arc = p_arc, .disc = p_disc, .line = p_line, .rectangle = p_rectangle, .polygon = p_polygon,
    .path = p_path, .bitmap = p_bitmap, .text = p_text,
    .option_knockout = true,            /* (NetSurf leaves out what a later box covers: fewer pixels drawn) */
};
