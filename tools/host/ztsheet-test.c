/* SPDX-License-Identifier: GPL-2.0-only */
/* The sheet grid (display/zt/ztsheet.c, DESIGN D127) on the PC: random moves, scrolls, areas and hidden rows; after each
 * (and rows of several lines) the picture made by copies and parts must be the one a whole drawing makes, the rows shown the ones not hidden. A
 * screen of one number a pixel; tools/host/ztsheet-test.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GQ_LSHIFT 1                     /* (usys.h's) */
#define GQ_RSHIFT 2
#include "../../display/zt/ztsheet.c"

#define W 420
#define H 300
static unsigned px[H][W], keep[H][W];
static int cl[4], base[4];
struct zt_theme zt_th;
struct dpyfont zt_font[ZF_N];
int zt_rgb = 1;
short zt__clip[4];
unsigned short zt__qual;
static struct zt_win win;
static struct zt_w grid;
static struct zt_sheet S;
static long pixels;

void dpy_clip(int id, int x, int y, int w, int h) { (void)id; cl[0] = x, cl[1] = y, cl[2] = w ? x + w : 0, cl[3] = y + h; }
void zt_fill(int id, int x, int y, int w, int h, unsigned rgb)
{
    (void)id;
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) {
            if (i < 0 || j < 0 || i >= W || j >= H) continue;
            if (cl[2] && (i < cl[0] || i >= cl[2] || j < cl[1] || j >= cl[3])) continue;
            if (base[2] && (i < base[0] || i >= base[2] || j < base[1] || j >= base[3])) continue;
            px[j][i] = rgb;
            pixels++;
        }
}
void dpy_copy(int id, int sx, int sy, int w, int h, int dx, int dy)
{
    static unsigned t[H][W];
    (void)id;
    memcpy(t, px, sizeof t);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            if (sx + i < 0 || sy + j < 0 || sx + i >= W || sy + j >= H || dx + i >= W || dy + j >= H) { puts("FAIL a copy outside the window"); exit(1); }
            px[dy + j][dx + i] = t[sy + j][sx + i];
        }
}
void zt_text(int id, int f, int x, int y, unsigned fg, int bg, const char *s, int n)
{
    unsigned h = 5381;
    (void)f; (void)bg;
    for (int i = 0; i < n; i++) h = h * 33 ^ (unsigned char)s[i];
    zt_fill(id, x, y, 5 * n, 7, (h ^ fg) & 0xFFFFFF);
}
int zt_textw(int f, const char *s, int n) { (void)f; (void)s; return 5 * n; }
int zt__text_y(int f, int y, int h) { (void)f; return y + (h - 7) / 2; }
void zt_part(int id, int part, int x, int y, int w, int h) { zt_fill(id, x, y, w, h, 0x111111u * (unsigned)part); }
int zt__arw(void) { return 0; }
void zt__arrows(int id, int x, int y) { (void)id; (void)x; (void)y; }
int zt__arrow_at(int y, int y1) { (void)y; (void)y1; return 0; }
int zt__field_key(struct zt_w *w, int k, const struct dpyev *e) { (void)w; (void)k; (void)e; return 0; }
struct zt_w *zt_new(int kind, const char *t) { grid.kind = (unsigned char)kind; grid.text = t; return &grid; }
void zt_draw(struct zt_w *w) { zt__clip[2] = 0; base[2] = 0; zts_draw(w, 1); }
void zt_draw_part(struct zt_w *w, int x, int y, int ww, int hh)
{
    if (ww <= 0 || hh <= 0) return;
    base[0] = x, base[1] = y, base[2] = x + ww, base[3] = y + hh;
    zt__clip[0] = (short)x, zt__clip[1] = (short)y, zt__clip[2] = (short)(x + ww), zt__clip[3] = (short)(y + hh);
    zts_draw(w, 1);
    zt__clip[2] = 0;
    base[2] = 0;
}

static unsigned bitsh[64], rs = 7;
static int mgs[10][4];
static unsigned rn(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static int seen_r[2000], bad;
static int hidden(int r) { return r < S.nhid && bitsh[r / 32] >> (r & 31) & 1; }
static unsigned long long gone;          /* columns not shown */
static int cgone(int c) { return (int)(gone >> c & 1); }
static int cell(struct zt_w *w, int r, int c, int x, int y, int ww, int hh, int sel)
{
    (void)w; (void)sel; (void)hh;
    const int *m = in(&S, r, c);
    if (m && (r != m[0] || c != m[1])) { bad = 3; return 0; }
    if ((hidden(r) || cgone(c)) && !m) { bad = 1; return 0; }
    if (r < 2000 && !m) seen_r[r] = y;
    zt_fill(1, x + 2, y + 2, ww < 20 ? ww - 2 : 18, 5, (unsigned)(r * 1000 + c + 1));
    if (m) zt_fill(1, x + ww / 2, y + hh - 6, ww / 2, 5, (unsigned)(r * 1000 + c + 501) ^ (sel ? 0x800000u : 0));      /* (its far corner) */
    return 0;
}
static int colw(struct zt_w *w, int c) { (void)w; return cgone(c) ? 0 : 30 + c * 7 % 40; }
static int cslow(int c, int n)          /* zt_sheet_col, one by one */
{
    int at = c, d = n < 0 ? -1 : 1;
    if (!n) { for (; at < S.cols; at++) if (!cgone(at)) return at; for (at = c; at >= 0; at--) if (!cgone(at)) return at; return 0; }
    for (int i = c + d; n && i >= 0 && i < S.cols; i += d) if (!cgone(i)) { at = i; n -= d; }
    return at;
}
/* a picture over the cells B3:D9: one colour for its rows and columns */
static void over(struct zt_w *w, int pane, int x0, int y0, int x1, int y1)
{
    int ax, ay, bx, by;
    zt_sheet_at(w, pane, 2, 1, &ax, &ay);
    zt_sheet_at(w, pane, 9, 4, &bx, &by);
    if (cl[0] != x0 || cl[1] != y0 || cl[2] != x1 || cl[3] != y1) bad = 2;
    for (int y = ay; y < by; y += 4) zt_fill(1, ax, y, bx - ax, 4, 0xA00000u + (unsigned)(y - ay));
}
static int tall(struct zt_w *w, int r) { (void)w; return r % 11 == 3 ? 4 : r % 7 == 2 ? 2 : r == 40 ? 30 : 1; }
static int high_r, high_n;
static void high(struct zt_w *w, int r, int n) { (void)w; high_r = r, high_n = n; }
static int slow(int r, int n)           /* zt_sheet_row, one by one */
{
    int at = r;
    while (n > 0) { do r++; while (r < S.rows && hidden(r)); if (r >= S.rows) return S.rows - 1; at = r; n--; }
    while (n < 0) { do r--; while (r >= 0 && hidden(r)); if (r < 0) return at; at = r; n++; }
    return at;
}
int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 4000;
    for (int i = 0; i < ZC_N; i++) zt_th.col[i] = 0x010203u * (unsigned)(i + 1);
    zt_th.unit = 2, zt_th.scrollbar = 10, zt_th.q = 2;
    for (int i = 0; i < ZF_N; i++) zt_font[i].height = 9;
    win.w = W, win.h = H;
    S.rows = 5000, S.cols = 60, S.urows = 900, S.ucols = 20, S.lines = 1;
    S.colw = colw, S.cell = cell, S.over = over, S.hid = bitsh;
    zt_sheet(&S, 0);
    grid.win = &win, grid.x = 3, grid.y = 4, grid.w = W - 8, grid.h = H - 9;
    int mw, mh;
    zts_measure(&grid, &mw, &mh);
    zt_draw(&grid);
    for (int i = 0; i < rounds; i++) {
        unsigned k = rn() % 16;
        int whole = 0;
        int ocr = S.cr, occ = S.cc, last = 0;
        const char *what = "";
        switch (k) {
        case 0:                         /* other rows hidden */
            S.nhid = (int)(rn() % 4) * 512;
            for (int j = 0; j < 48; j++) bitsh[j] = rn() % 3 ? rn() & rn() : rn() % 2 ? ~0u : rn() | rn();
            gone = rn() % 3 ? 0 : ((unsigned long long)(rn() & rn()) << 32 | (rn() & (rn() % 2 ? rn() : ~0u))) & ((1ull << 59) - 1);
            whole = 1;
            break;
        case 1: S.fr = rn() % 3 ? 0 : (int)(rn() % 6); S.fc = rn() % 3 ? 0 : (int)(rn() % 3); S.top = S.fr; S.left = S.fc; whole = 1; break;
        case 2: case 3: what = "scroll"; zt_sheet_scroll(&grid, zt_sheet_row(&grid, S.top, (int)(rn() % 9) - 4), S.left); break;
        case 14: case 15:               /* cells that are one, none over another */
            for (S.nmg = 0; k == 14 && S.nmg < 9; ) {
                int r = (int)(rn() % 50), c = (int)(rn() % 9), h = (int)(rn() % 6), v = (int)(rn() % 5), n = S.nmg, ok = h || v;
                for (int j = 0; j < n; j++) ok &= !meets(mgs[j], r, c, r + h, c + v);
                if (!ok) continue;
                mgs[n][0] = r, mgs[n][1] = c, mgs[n][2] = r + h, mgs[n][3] = c + v;
                S.nmg++;
            }
            S.mg = (const int (*)[4])mgs;
            { const int *m = in(&S, S.cr, S.cc); if (m) S.cr = m[0], S.cc = m[1]; }
            whole = 1;
            break;
        case 13: S.tall = rn() % 3 ? tall : 0; whole = 1; break;
        case 4: what = "sideways"; zt_sheet_scroll(&grid, S.top, S.left + (int)(rn() % 5) - 2); break;
        case 5: what = "goto"; zt_sheet_goto(&grid, (int)(rn() % 60), (int)(rn() % 12), 0); break;
        case 6: what = "far"; zt_sheet_goto(&grid, (int)(rn() % 5000), (int)(rn() % 60), 0); break;
        case 7: case 8: what = "extend"; zt_sheet_goto(&grid, S.ar + (int)(rn() % 9) - 4, S.ac + (int)(rn() % 5) - 2, 1); break;
        case 9: what = "cells"; { int r = (int)(rn() % 40), c = (int)(rn() % 8); zt_sheet_cells(&grid, r, c, r + (int)(rn() % 5), c + (int)(rn() % 3)); break; }
        case 10: case 11: case 12: {
            struct dpyev e = { 0 };
            static const int ks[6] = { ZK_UP, ZK_DOWN, ZK_SUP, ZK_SDOWN, ZK_LEFT, ZK_RIGHT };
            what = "key";
            zts_key(&grid, last = ks[rn() % 6], &e);
            if (last != ZK_LEFT && last != ZK_RIGHT && S.nhid && hidden(S.cr) && !in(&S, S.cr, S.cc) && zt_sheet_row(&grid, S.cr, 1) != S.cr && zt_sheet_row(&grid, S.cr, -1) != S.cr) { puts("FAIL a key led to a hidden row"); return 1; }
            break;
        }
        }
        if ((last == ZK_LEFT || last == ZK_RIGHT) && S.cc != occ && cgone(S.cc) && !in(&S, S.cr, S.cc)) { puts("FAIL a key led to a column not shown"); return 1; }
        if (what[0] == 's' && cgone(S.left) && !in(&S, S.cr, S.left)) { puts("FAIL scrolled to a column not shown"); return 1; }
        if (whole) zt_draw(&grid);
        { int c = (int)(rn() % 60), k = (int)(rn() % 21) - 10; if (zt_sheet_col(&grid, c, k) != cslow(c, k)) { printf("FAIL the column %d from %d: %d, not %d\n", k, c, zt_sheet_col(&grid, c, k), cslow(c, k)); return 1; } }
        int r = (int)(rn() % 5000), n = (int)(rn() % 400) - 200;
        if (rn() % 2) r %= 1600;
        if (zt_sheet_row(&grid, r, n) != slow(r, n)) { printf("FAIL the row %d from %d: %d, not %d\n", n, r, zt_sheet_row(&grid, r, n), slow(r, n)); return 1; }
        n %= 60;                        /* the row whose edge is nearest n pixels on */
        if (r < 1700 && r > 60 && !hidden(r)) {
            int q = zt_sheet_down(&grid, r, n), lo = vmove(&S, q, -1), hi = vmove(&S, q, 1), p = q < r ? -span(&grid, q, r) : span(&grid, r, q);
            int d = abs(p - n), a = abs(p - rpx(&grid, lo) - n), b = abs(p + rpx(&grid, q) - n);
            if (hidden(q) || d > a || (hi != q && d > b)) { printf("FAIL %d pixels on from row %d: row %d, %d away, not %d or %d\n", n, r, q, d, a, b); return 1; }
        }
        if ((what[0] == 'g' || what[0] == 'f' || what[0] == 'k') && (S.cr != ocr || S.cc != occ)) {       /* the cursor's row is in view, whole when it can be */
            struct geo g;
            geom(&grid, &g);
            if (S.cr >= S.fr && !hidden(S.cr) && (row_y(&grid, &g, S.cr) < g.fy || (row_end(&grid, &g, S.cr) > g.y1 && S.cr != S.top))) { printf("FAIL round %d (%s): row %d not in view, top %d\n", i, what, S.cr, S.top); return 1; }
        }
        memcpy(keep, px, sizeof keep);
        memset(px, 0, sizeof px);
        memset(seen_r, 0, sizeof seen_r);
        zt_draw(&grid);
        if (bad) { puts(bad == 1 ? "FAIL a hidden row drawn" : bad == 2 ? "FAIL over's clip" : "FAIL a cell under another drawn"); return 1; }
        { const int *m = in(&S, S.cr, S.cc); if (m && (S.cr != m[0] || S.cc != m[1])) { printf("FAIL round %d (%s): the cursor inside a cell of several\n", i, what); return 1; } }
        if (what[0] == 'k' && S.cr == ocr && last == ZK_DOWN && in(&S, ocr, occ) && in(&S, ocr, occ)[2] < 4000 && !S.nhid) { printf("FAIL round %d: Down does not leave a cell of several\n", i); return 1; }
        int y = -1, was = 0;
        for (r = S.top < 2000 ? S.top : 2000; r < 2000 && y + was < H - 40; r++) {        /* the rows below each other, none missing */
            if (hidden(r)) continue;
            if (S.nmg && !seen_r[r]) { y = -1; continue; }      /* (all its cells in view are parts of others) */
            if (y >= 0 && seen_r[r] != y + was) { printf("FAIL round %d (%s): row %d at %d, the one before at %d\n", i, what, r, seen_r[r], y); return 1; }
            y = seen_r[r];
            was = rpx(&grid, r);
        }
        if (memcmp(keep, px, sizeof px)) {
            int x = 0;
            for (y = 0; y < H; y++) { for (x = 0; x < W; x++) if (px[y][x] != keep[y][x]) break; if (x < W) break; }
            printf("FAIL round %d (%s): the picture in parts is not the whole one at %d,%d (%x, not %x; cursor %d %d area %d %d, top %d left %d fr %d fc %d nhid %d)\n", i, what, x, y, keep[y][x], px[y][x], S.cr, S.cc, S.ar, S.ac, S.top, S.left, S.fr, S.fc, S.nhid);
            return 1;
        }
    }
    /* a row's lower edge dragged in the numbers: 3 lines, let go; twice pressed: what fits */
    S.nmg = 0, S.nhid = 0, S.fr = 0, S.fc = 0, S.top = 20, S.tall = tall, S.high = high;
    zt_draw(&grid);
    struct geo g;
    struct dpyev e = { 0 };
    geom(&grid, &g);
    int y0 = row_y(&grid, &g, 22);
    e.x = g.x0 - 9, e.y = (short)(y0 + rpx(&grid, 22) - 1);
    zts_press(&win, &grid, e.x, e.y, 0);
    zts_motion(&grid, &e);
    if (high_n) { puts("FAIL a height without a drag"); return 1; }
    e.y = (short)(y0 + S.rh + 2 * S.lh - 1);
    zts_motion(&grid, &e);
    if (high_r != 22 || high_n != 3) { printf("FAIL a height dragged: row %d, %d lines\n", high_r, high_n); return 1; }
    zts_release(&grid);
    if (high_n) { puts("FAIL a height let go"); return 1; }
    zts_press(&win, &grid, e.x, y0 + rpx(&grid, 22) + 1, 1);
    if (high_r != 22 || high_n != -1) { puts("FAIL a height that fits"); return 1; }
    printf("ztsheet-test: ok, %d rounds\n", rounds);
    return 0;
}
