/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-term, Zenith's terminal (DESIGN D70 stage 11, docs/d70-zenith.md 27; docs/man/zenith-term.txt). The console's
 * own parser and cells (model.c: the kernel's term.c, as in term) drawn in RGB: smooth TrueType or crisp bitmap fonts
 * (the Amiga's 8 x 8 Topaz, any /usr/share/fonts/amiga font) in cells whose rows touch (nothing added between them),
 * box lines and blocks drawn as shapes so text art joins in any font, the theme's 16 colours (or the VGA's for a
 * board's art), tabs (the model's consoles, a pseudo-terminal each), a scrollback of 1,000 lines a tab scrolled by
 * copying what stays, a selection copied to the session's clipboard (DPY_CLIP), paste, configurable keys, the console
 * rules a board's telnet asks for (OSC 7730). On the classic desktop it hands over to term. */
#include "libz.h"
#include "zt.h"
#include "../keys.h"
#include "model.h"
#include "tio.h"

typedef unsigned char u8;
typedef unsigned short u16;
#define COLMAX 252                      /* columns at most: kernel/term.c keeps a row's columns in bytes (a multiple
                                         * of 4 below 256); the grids (the model's tcols) are what the screen holds at
                                         * the start's font (2026-12-22: a fixed 128 left a maximised window on a
                                         * 1600-pixel screen 440 pixels short) */
#define NTAB 9                          /* tabs: the model's consoles 1..9 */
#define PRESENT 4                       /* ticks between showings while output streams (term's jump scroll) */
#define GAPMAX 60                       /* at most this many ticks between showings (a quarter of the time drawing) */
#define ECHO_TICKS 10                   /* output this soon after a key, and small, is its echo: shown at once (D125:
                                         * it waited behind the jump scroll's timer, 50 ms on the PiStorm) */
#define ECHO_MAX 256
static unsigned key_at;                 /* the tick a key went to the current tab's program */
static int key_out;

static int verbose, win = -1, quit;
static int rows = 25, cols = 80, given_r, given_c;
static int focused = 1;

/* ---- tabs ---- */
struct tab {
    int used, m, pid, ended;
    char title[48];
    char pend[512];                     /* keys not yet taken by the pty (more: the bell, dropped) */
    int npend;
    char *paste;                        /* a paste being typed (the pty takes it as it can) */
    unsigned npaste, opaste;
    u8 ost, odone;                      /* the control-string reader: OSC 7730 (rules), 0 and 2 (the title); one ended */
    char ob[64];
    int on;
    int vga;                            /* CONR_CGAPAL is on: the VGA's colours */
};
static struct tab tabs[NTAB + 1];       /* [1..NTAB] */
static int cur = 1, ntabs;

/* ---- settings (~/.config/zenith-term/settings, else /etc/zenith-term) ---- */
static char s_font[24];                 /* "" the theme's term-font */
static int s_size, s_palette, s_bright = 1, s_cursor; /* palette 0 theme, 1 vga; cursor 0 block, 1 underline, 2 bar */
static void settings_read(void)
{
    char p[ZPATH_MAX];
    const char *h = getenv("HOME");
    snprintf(p, sizeof p, "%s/.config/zenith-term/settings", h ? h : "/");
    char *f = zslurp(p, 8192, 0);
    if (!f)
        f = zslurp("/etc/zenith-term", 8192, 0);
    if (!f)
        return;
    for (char *l = f, *nl; l && *l; l = nl) {
        if ((nl = strchr(l, '\n')))
            *nl++ = 0;
        char *w[4];
        int n = 0;
        for (char *q = l; *q && n < 4;) {
            while (*q == ' ' || *q == '\t') q++;
            if (!*q || *q == '#') break;
            w[n++] = q;
            while (*q && *q != ' ' && *q != '\t') q++;
            if (*q) *q++ = 0;
        }
        if (n < 2)
            continue;
        if (!strcmp(w[0], "font") && n == 3 && strlen(w[1]) < sizeof s_font - 4) {
            s_size = atoi(w[2]);
            snprintf(s_font, sizeof s_font, "%s", w[1]);
            if (s_size < 4 || s_size > 64) s_font[0] = 0;
        } else if (!strcmp(w[0], "font") && !strcmp(w[1], "theme"))
            s_font[0] = 0;
        else if (!strcmp(w[0], "size") && strchr(w[1], 'x')) {
            int c = atoi(w[1]), r = atoi(strchr(w[1], 'x') + 1);
            if (c >= 20 && c <= COLMAX && r >= 4 && r <= 100 && !given_c && !given_r) { cols = c; rows = r; }
        } else if (!strcmp(w[0], "palette")) s_palette = !strcmp(w[1], "vga");
        else if (!strcmp(w[0], "bold-bright")) s_bright = !strcmp(w[1], "yes");
        else if (!strcmp(w[0], "cursor")) s_cursor = !strcmp(w[1], "underline") ? 1 : !strcmp(w[1], "bar") ? 2 : 0;
    }
    free(f);
}

/* ---- the font and the cell ---- */
static struct dpyfont F;
static int fid, cw = 8, ch = 8, f8, smooth, mono_ok, fsize;
static char fname[24];
static const int sizes[] = { 8, 10, 11, 12, 13, 14, 16, 18, 20, 22, 24, 28, 32 };
static void font_drop(void)
{
    if (fid >= 2 && !zt_font_held(fid))
        dpy_fontfree(fid);
    fid = 0;
}
/* NAME SIZE: "topaz 8" (or "8x8") the 8 x 8 the server holds (the ROM's Topaz, crisp); else the server's table: a
 * TrueType font drawn smooth or an Amiga bitmap font -> 0, -errno (then the 8 x 8) */
static int font_open(const char *name, int size)
{
    font_drop();
    int r = 0;
    snprintf(fname, sizeof fname, "%s", name);
    fsize = size;
    if ((!strcmp(name, "topaz") && size == 8) || !strcmp(name, "8x8")) {
        dpy_font(0, &F);
    } else {
        int id = dpy_fontload(name, size, DPYFN_SMOOTH, &F);
        if (id < 0) {
            r = id;
            dpy_font(0, &F);
            strcpy(fname, "topaz");
            fsize = 8;
        } else
            fid = id;
    }
    f8 = F.id == 0;
    smooth = (F.flags & DPYFF_SMOOTH) != 0;
    cw = (F.flags & DPYFF_PROP) || !F.xsize ? F.adv['M'] : F.xsize;
    if (cw < 2) cw = 8;
    ch = F.height ? F.height : 8;
    mono_ok = 1;                        /* every Latin-1 glyph one cell wide: a run is one text order */
    for (int c = 32; c < 256 && mono_ok; c++)
        if (c < 127 || c >= 160)
            mono_ok = F.adv[c] == cw;
    return r;
}

/* ---- colours ---- */
static const unsigned vga[16] = { 0x000000, 0xAA0000, 0x00AA00, 0xAA5500, 0x0000AA, 0xAA00AA, 0x00AAAA, 0xAAAAAA,
                                  0x555555, 0xFF5555, 0x55FF55, 0xFFFF55, 0x5555FF, 0xFF55FF, 0x55FFFF, 0xFFFFFF };
static const unsigned *pal(void) { return s_palette || tabs[cur].vga ? vga : zt_th.term; }
static unsigned mix(unsigned a, unsigned b, int k)      /* a over b at k/4 */
{
    unsigned r = 0;
    for (int s = 0; s < 24; s += 8)
        r |= (((a >> s & 255) * (unsigned)k + (b >> s & 255) * (unsigned)(4 - k) + 2) / 4) << s;
    return r;
}

/* ---- the window's layout ---- */
static int pad = 2, tbh;                /* the inside's margin; the tab bar's height (0: one tab) */
static int X0(void) { return pad; }
static int Y0(void) { return tbh + pad; }
static int win_w(int c) { return c * cw + 2 * pad; }
static int win_h(int r) { return r * ch + 2 * pad + tbh; }

/* ---- the selection (composite lines: 0 the oldest scrollback line) and the view ---- */
static int vback;                       /* lines the view is back up the scrollback */
static int sel_on, sk0, sc0, sk1, sc1, selecting;
static int kbase;                       /* the composite line of display row 0 while drawing */
static int in_sel(int k, int c)
{
    if (!sel_on)
        return 0;
    int a0 = sk0, b0 = sc0, a1 = sk1, b1 = sc1;
    if (a1 < a0 || (a1 == a0 && b1 < b0)) { a0 = sk1; b0 = sc1; a1 = sk0; b1 = sc0; }
    if (k < a0 || k > a1) return 0;
    if (k == a0 && c < b0) return 0;
    if (k == a1 && c > b1) return 0;
    return 1;
}

/* ---- drawing: runs of cells in one colour as one text order ---- */
static unsigned short d0[128], d1[128];   /* each row's cells to draw [d0, d1); d1 0: none */
static int pscroll, live, cost, from_model, scrolled, busy_out;
static unsigned last_shown;
static void dirty(int r, int x0, int x1)
{
    if (r < 0 || r >= rows) return;
    if (x1 > cols) x1 = cols;
    if (x0 >= x1) return;
    if (!d1[r]) { d0[r] = (u16)x0; d1[r] = (u16)x1; return; }
    if (x0 < d0[r]) d0[r] = (u16)x0;
    if (x1 > d1[r]) d1[r] = (u16)x1;
}
static void dirty_all(void) { for (int r = 0; r < rows; r++) dirty(r, 0, cols); }
static int any_dirty(void)
{
    for (int r = 0; r < rows; r++)
        if (d1[r]) return 1;
    return pscroll != 0;
}

static struct { int row, col, n, len, ul, bold; unsigned fg, bg; char b[512]; } run = { -1, 0, 0, 0, 0, 0, 0, 0, "" };
static void run_flush(void)
{
    if (run.n) {
        int x = X0() + run.col * cw, y = Y0() + run.row * ch, blank = 1;
        for (int i = 0; i < run.len && blank; i++)
            blank = run.b[i] == ' ';
        if (blank)
            dpy_rfill(win, x, y, run.n * cw, ch, 0xFF000000u | run.bg);
        else if (mono_ok)
            dpy_rtext(win, &F, x, y, 0xFF000000u | run.fg, 0xFF000000u | run.bg, run.bold ? TA_BOLD : 0, run.b, run.len);
        else {                          /* a font whose glyphs are not one cell: each at its cell */
            dpy_rfill(win, x, y, run.n * cw, ch, 0xFF000000u | run.bg);
            for (int i = 0, c = 0; i < run.len; c++) {
                int k = i + 1;
                while (k < run.len && ((u8)run.b[k] & 0xC0) == 0x80) k++;
                if (run.b[i] != ' ')
                    dpy_rtext(win, &F, x + c * cw, y, 0xFF000000u | run.fg, 0, run.bold ? TA_BOLD : 0, run.b + i, k - i);
                i = k;
            }
        }
        if (run.ul)
            dpy_rfill(win, x, y + (F.baseline + 1 < ch ? F.baseline + 1 : ch - 1), run.n * cw, 1, 0xFF000000u | run.fg);
    }
    run.n = run.len = 0;
    run.row = -1;
}

/* box lines (U+2500-257F) as four arms -> left | right << 2 | up << 4 | down << 6 (0 none, 1 light, 2 heavy, 3
 * double), -1 not a box line */
static int arms(unsigned v)
{
    unsigned o = v - 0x2500;
    if (v >= 0x2500 && v <= 0x250B) {   /* straight lines (dashes as lines) */
        int heavy = o & 1, vert = (o >> 1) & 1;
        int a = heavy ? 2 : 1;
        return vert ? (a << 4 | a << 6) : (a | a << 2);
    }
    if (v >= 0x254C && v <= 0x254F) {
        int heavy = o & 1, vert = (o >> 1) & 1, a = heavy ? 2 : 1;
        return vert ? (a << 4 | a << 6) : (a | a << 2);
    }
    if (v >= 0x250C && v <= 0x254B) {   /* each in Unicode's order: which arms, light (1) or heavy (2) */
        static const u8 L[64][4] = {    /* l, r, u, d */
            {0,1,0,1},{0,2,0,1},{0,1,0,2},{0,2,0,2}, {1,0,0,1},{2,0,0,1},{1,0,0,2},{2,0,0,2},          /* 250C-2513 */
            {0,1,1,0},{0,2,1,0},{0,1,2,0},{0,2,2,0}, {1,0,1,0},{2,0,1,0},{1,0,2,0},{2,0,2,0},          /* 2514-251B */
            {0,1,1,1},{0,2,1,1},{0,1,2,1},{0,1,1,2},{0,1,2,2},{0,2,2,1},{0,2,1,2},{0,2,2,2},           /* 251C-2523 */
            {1,0,1,1},{2,0,1,1},{1,0,2,1},{1,0,1,2},{1,0,2,2},{2,0,2,1},{2,0,1,2},{2,0,2,2},           /* 2524-252B */
            {1,1,0,1},{2,1,0,1},{1,2,0,1},{2,2,0,1},{1,1,0,2},{2,1,0,2},{1,2,0,2},{2,2,0,2},           /* 252C-2533 */
            {1,1,1,0},{2,1,1,0},{1,2,1,0},{2,2,1,0},{1,1,2,0},{2,1,2,0},{1,2,2,0},{2,2,2,0},           /* 2534-253B */
            {1,1,1,1},{2,1,1,1},{1,2,1,1},{2,2,1,1},{1,1,2,1},{1,1,1,2},{1,1,2,2},{2,1,2,1},           /* 253C-2543 */
            {1,2,2,1},{2,1,1,2},{1,2,1,2},{2,2,2,1},{2,2,1,2},{2,1,2,2},{1,2,2,2},{2,2,2,2},           /* 2544-254B */
        };
        const u8 *a = L[v - 0x250C];
        return a[0] | a[1] << 2 | a[2] << 4 | a[3] << 6;
    }
    if (v >= 0x2550 && v <= 0x256C) {   /* double lines: d double, s single (light) */
        static const u8 D[29][4] = {
            {3,3,0,0},{0,0,3,3},                                        /* 2550 2551 */
            {0,3,0,1},{0,1,0,3},{0,3,0,3}, {3,0,0,1},{1,0,0,3},{3,0,0,3},  /* 2552-2557 corners */
            {0,3,1,0},{0,1,3,0},{0,3,3,0}, {3,0,1,0},{1,0,3,0},{3,0,3,0},  /* 2558-255D */
            {0,3,1,1},{0,1,3,3},{0,3,3,3}, {3,0,1,1},{1,0,3,3},{3,0,3,3},  /* 255E-2563 tees */
            {3,3,0,1},{1,1,0,3},{3,3,0,3}, {3,3,1,0},{1,1,3,0},{3,3,3,0},  /* 2564-2569 */
            {3,3,1,1},{1,1,3,3},{3,3,3,3},                              /* 256A-256C crosses */
        };
        const u8 *a = D[v - 0x2550];
        return a[0] | a[1] << 2 | a[2] << 4 | a[3] << 6;
    }
    if (v >= 0x256D && v <= 0x2570) {   /* arcs: drawn as light corners */
        static const u8 A[4] = { 1 << 2 | 1 << 6, 1 | 1 << 6, 1 | 1 << 4, 1 << 2 | 1 << 4 };
        return A[v - 0x256D];
    }
    if (v >= 0x2574 && v <= 0x257F) {   /* half lines */
        static const u8 Hf[12] = { 1, 1 << 4, 1 << 2, 1 << 6, 2, 2 << 4, 2 << 2, 2 << 6,
                                   1 | 2 << 2, 1 << 4 | 2 << 6, 2 | 1 << 2, 2 << 4 | 1 << 6 };
        return Hf[v - 0x2574];
    }
    return -1;
}
/* a box line or block as shapes filling the cell exactly (rows and columns of text art touch in any font) -> 1 done */
static int shape(int x, int y, unsigned v, unsigned fg, unsigned bg)
{
    unsigned F_ = 0xFF000000u | fg, B = 0xFF000000u | bg;
    if (v >= 0x2580 && v <= 0x259F) {
        dpy_rfill(win, x, y, cw, ch, B);
        int h2 = ch / 2, w2 = cw / 2;
        if (v == 0x2580) dpy_rfill(win, x, y, cw, h2, F_);
        else if (v >= 0x2581 && v <= 0x2588) { int h = (ch * (int)(v - 0x2580) + 4) / 8; dpy_rfill(win, x, y + ch - h, cw, h, F_); }
        else if (v >= 0x2589 && v <= 0x258F) { int w = (cw * (int)(0x2590 - v) + 4) / 8; dpy_rfill(win, x, y, w, ch, F_); }
        else if (v == 0x2590) dpy_rfill(win, x + w2, y, cw - w2, ch, F_);
        else if (v >= 0x2591 && v <= 0x2593) dpy_rfill(win, x, y, cw, ch, 0xFF000000u | mix(fg, bg, (int)(v - 0x2590)));
        else if (v == 0x2594) dpy_rfill(win, x, y, cw, (ch + 4) / 8 ? (ch + 4) / 8 : 1, F_);
        else if (v == 0x2595) { int w = (cw + 4) / 8 ? (cw + 4) / 8 : 1; dpy_rfill(win, x + cw - w, y, w, ch, F_); }
        else {                          /* quadrants: upper left 1, upper right 2, lower left 4, lower right 8 */
            static const u8 q[10] = { 4, 8, 1, 1 | 4 | 8, 1 | 8, 1 | 2 | 4, 1 | 2 | 8, 2, 2 | 4, 2 | 4 | 8 };
            int m = q[v - 0x2596];
            if (m & 1) dpy_rfill(win, x, y, w2, h2, F_);
            if (m & 2) dpy_rfill(win, x + w2, y, cw - w2, h2, F_);
            if (m & 4) dpy_rfill(win, x, y + h2, w2, ch - h2, F_);
            if (m & 8) dpy_rfill(win, x + w2, y + h2, cw - w2, ch - h2, F_);
        }
        return 1;
    }
    int a = arms(v);
    if (a < 0)
        return 0;
    dpy_rfill(win, x, y, cw, ch, B);
    int t = cw >= 12 ? cw / 8 : 1, cx = x + (cw - t) / 2, cy = y + (ch - t) / 2;
    for (int i = 0; i < 4; i++) {
        int k = a >> (2 * i) & 3;
        if (!k)
            continue;
        int th = k == 2 ? 2 * t : t;    /* heavy: twice as thick */
        int off[2] = { 0, 0 }, n = k == 3 ? 2 : 1;
        if (k == 3) { off[0] = -t; off[1] = t; }    /* double: two lines a stroke apart */
        for (int j = 0; j < n; j++) {
            int hx = cx - (th - t) / 2 + off[j], hy = cy - (th - t) / 2 + off[j];
            int e = k == 3 ? t : th;    /* (the arm reaches past the middle by its own thickness: corners close) */
            if (i == 0) dpy_rfill(win, x, hy, hx - x + e, th, F_);
            else if (i == 1) dpy_rfill(win, hx, hy, x + cw - hx, th, F_);
            else if (i == 2) dpy_rfill(win, hx, y, th, hy - y + e, F_);
            else dpy_rfill(win, hx, hy, th, y + ch - hy, F_);
        }
    }
    return 1;
}

void m_cell(int row, int col, unsigned v, int attr, int colour)
{
    if (!live) {
        dirty(row, col, col + 1);
        from_model = 1;
        return;
    }
    const unsigned *P = pal();
    int fi = colour & 15, bi = colour >> 4 & 15;
    if ((attr & 4) && s_bright && fi < 8)
        fi += 8;                        /* bold is the bright colour (as boards draw it) */
    unsigned fg = P[fi], bg = P[bi];
    int sel = in_sel(kbase + row, col), cursor = (colour & M_CURSOR) && !vback;
    if (attr & 1) { unsigned t = fg; fg = bg; bg = t; }
    if (cursor) {                       /* the model inverted it: draw it ours, in the theme's cursor colour */
        if (attr & 1) { unsigned t = fg; fg = bg; bg = t; }
        if (focused && !s_cursor) { bg = zt_th.tcursor; fg = P[0]; }
    }
    if (sel) bg = zt_th.tselect;
    int ul = (attr & 2) != 0, bold = (attr & 4) && !(s_bright && (colour & 15) < 8);
    if (v >= 0x2500 && v < 0x25A0 && !f8) {     /* (the 8 x 8 has its own: the console's) */
        int x = X0() + col * cw, y = Y0() + row * ch;
        run_flush();
        if (shape(x, y, v, fg, bg))
            goto cursor_mark;
    }
    if (row != run.row || col != run.col + run.n || fg != run.fg || bg != run.bg || ul != run.ul || bold != run.bold ||
        run.len > 500)
        run_flush();
    if (!run.n) {
        run.row = row;
        run.col = col;
        run.fg = fg;
        run.bg = bg;
        run.ul = ul;
        run.bold = bold;
    }
    if (v < 32 || v == 127)
        v = ' ';
    if (v < 0x80)
        run.b[run.len++] = (char)v;
    else if (v < 0x800) {
        run.b[run.len++] = (char)(0xC0 | v >> 6);
        run.b[run.len++] = (char)(0x80 | (v & 0x3F));
    } else {
        run.b[run.len++] = (char)(0xE0 | v >> 12);
        run.b[run.len++] = (char)(0x80 | (v >> 6 & 0x3F));
        run.b[run.len++] = (char)(0x80 | (v & 0x3F));
    }
    run.n++;
cursor_mark:
    if (cursor && (!focused || s_cursor)) {     /* an outline (not focused), an underline or a bar */
        run_flush();
        int x = X0() + col * cw, y = Y0() + row * ch, t = cw >= 12 ? 2 : 1;
        unsigned c = 0xFF000000u | zt_th.tcursor;
        if (!focused) {
            dpy_rfill(win, x, y, cw, 1, c);
            dpy_rfill(win, x, y + ch - 1, cw, 1, c);
            dpy_rfill(win, x, y, 1, ch, c);
            dpy_rfill(win, x + cw - 1, y, 1, ch, c);
        } else if (s_cursor == 1)
            dpy_rfill(win, x, y + ch - 2 * t, cw, 2 * t, c);
        else
            dpy_rfill(win, x, y, 2 * t, ch, c);
    }
}
void m_fill(int row, int n, int colour)
{
    (void)colour;
    from_model = 1;
    if (row == 0 && n >= rows)
        scrolled = 1;                   /* (the whole screen: a selection on it no longer holds) */
    for (int r = row; r < row + n; r++)
        dirty(r, 0, cols);
}
void m_move(int dst, int src, int n)
{
    from_model = 1;
    int k = src - dst;
    if (dst == 0 && k > 0 && n == rows - k) {       /* the whole screen up k lines (a write's scrolls at once) */
        scrolled = 1;
        if (vback)                      /* (scrolled back: the view is anchored by the scrollback's growth) */
            return;
        if ((pscroll += k) >= rows) {
            pscroll = 0;
            dirty_all();
            return;
        }
        memmove(d0, d0 + k, (u32)(rows - k) * sizeof d0[0]);    /* (two bytes a mark: half of them stayed behind */
        memmove(d1, d1 + k, (u32)(rows - k) * sizeof d1[0]);    /*  until 2026-12-25, a cursor left in the text) */
        memset(d1 + rows - k, 0, (u32)k * sizeof d1[0]);
        return;
    }
    for (int r = dst; r < dst + n; r++)
        dirty(r, 0, cols);
}
void *m_alloc(unsigned n)
{
    void *p = malloc(n);
    static int said;
    if (!p && !said++)                  /* (the model goes on without it: a scrollback not kept, said once) */
        dprintf(2, "zenith-term: %s (%u bytes for a tab's grids or scrollback)\n", zwhy("out of memory"), n);
    return p;
}
void m_panic(const char *why)
{
    dprintf(2, "zenith-term: %s\n", why);
    sys_exit(1);
}
void m_free(void *p) { free(p); }
void m_bell(void) { }
static void to_pty(int t, const char *s, int n);
void m_answer(int tab, const char *s) { if (tab >= 1 && tab <= NTAB && tabs[tab].used) to_pty(tab, s, (int)strlen(s)); }

static void present(void)
{
    unsigned t0 = sys_ticks();
    last_shown = t0;                    /* (also when nothing is shown: zenith-term's smooth text was 3 times slower
                                         * through cat without it, D125; a key's echo is shown at once by `echo`) */
    if (!any_dirty() || win < 0)
        return;
    int srv = 0;
    if (busy_out) {                     /* D70 stage 12: while output streams, the server's time for the last showing
                                         * counted too (a round trip waits until it has drawn and shown it); before,
                                         * the cost was this program's alone, and a slow server was asked to draw
                                         * every 4 ticks: it drew most of the time, the output waited */
        struct dpyinfo in;
        dpy_info(win, &in);
        srv = (int)(sys_ticks() - t0);
        t0 = sys_ticks();
    }
    if (vback && from_model)            /* the view is back: the model's marks are the live screen's rows */
        dirty_all();
    from_model = 0;
    live = 1;
    kbase = m_hist() - vback;
    if (pscroll && !vback)              /* the scroll: one copy of what stays */
        dpy_copy(win, X0(), Y0() + pscroll * ch, cols * cw, (rows - pscroll) * ch, X0(), Y0());
    pscroll = 0;
    for (int r = 0; r < rows; r++)
        if (d1[r]) {
            m_view_row(r, vback, d0[r], d1[r]);
            run_flush();
            d1[r] = 0;
        }
    live = 0;
    dpy_flush();
    cost = (int)(sys_ticks() - t0) + srv;
}
static int gap(void) { return PRESENT > 3 * cost ? PRESENT : 3 * cost > GAPMAX ? GAPMAX : 3 * cost; }

/* the scrollback view moved by d lines (up > 0): what stays copied, only the lines that came into view drawn */
static void view_by(int d)
{
    int nb = vback + d, hn = m_hist();
    if (nb < 0) nb = 0;
    if (nb > hn) nb = hn;
    d = nb - vback;
    if (!d)
        return;
    present();                          /* (what is pending drawn at the old view first) */
    vback = nb;
    int a = d < 0 ? -d : d;
    if (a < rows) {
        if (d > 0) {                    /* back: the lines move down */
            dpy_copy(win, X0(), Y0(), cols * cw, (rows - a) * ch, X0(), Y0() + a * ch);
            for (int r = 0; r < a; r++) dirty(r, 0, cols);
        } else {
            dpy_copy(win, X0(), Y0() + a * ch, cols * cw, (rows - a) * ch, X0(), Y0());
            for (int r = rows - a; r < rows; r++) dirty(r, 0, cols);
        }
        int cx, cy;                     /* (the cursor's cell drawn again: it shows only on the live screen) */
        if (m_cursor(&cx, &cy)) {
            int r = cy + nb;
            dirty(r, cx, cx + 1);
            dirty(cy + nb - d, cx, cx + 1);
        }
    } else
        dirty_all();
    present();
}

/* ---- the window's title and the tab bar ---- */
static void title_show(void)
{
    char t[DPY_TITLE];
    if (vback)
        snprintf(t, sizeof t, "%s (%d lines back)", tabs[cur].title, vback);
    else
        snprintf(t, sizeof t, "%s", tabs[cur].title);
    dpy_title(win, t);
    if (verbose)
        dprintf(1, "zenith-term: title %s\n", t);
}
static int tab_x(int i, int *w)         /* tab i's place in the bar */
{
    int n = 0, k = 0;
    for (int j = 1; j <= NTAB; j++)
        if (tabs[j].used) { if (j == i) k = n; n++; }
    int W = win_w(cols);
    *w = n ? W / n : W;
    return k * *w;
}
static void bar_draw(void)
{
    if (!tbh)
        return;
    int W = win_w(cols);
    zt_part(win, ZP_TABBAR, 0, 0, W, tbh);
    for (int i = 1; i <= NTAB; i++) {
        if (!tabs[i].used)
            continue;
        int w, x = tab_x(i, &w);
        if (i == cur)
            zt_part(win, ZP_TAB_A, x + 1, 1, w - 2, tbh - 1);
        char t[56];
        snprintf(t, sizeof t, "%d  %s", i, tabs[i].title);
        int n = (int)strlen(t);
        while (n > 1 && zt_textw(ZF_UI, t, n) > w - 2 * zt_th.pad)
            n--;
        int fh = zt_font[ZF_UI].height;
        zt_text(win, ZF_UI, x + zt_th.pad, (tbh - fh) / 2, i == cur ? zt_th.col[ZC_TEXT] : zt_th.col[ZC_DIM], -1, t, n);
    }
}
static void margins(void)               /* the margin, in the terminal's background */
{
    unsigned bg = 0xFF000000u | pal()[0];
    int W = win_w(cols), H = win_h(rows);
    dpy_rfill(win, 0, tbh, W, pad, bg);
    dpy_rfill(win, 0, H - pad, W, pad, bg);
    dpy_rfill(win, 0, tbh, pad, H - tbh, bg);
    dpy_rfill(win, W - pad, tbh, pad, H - tbh, bg);
}
static void redraw_all(void)
{
    if (win < 0)
        return;
    unsigned bg = 0xFF000000u | pal()[0];
    int W = win_w(cols), H = win_h(rows);
    margins();
    struct dpyinfo in;                  /* (what the window has beyond the cells, after a resize the grid did not fill) */
    if (dpy_info(win, &in) == 0) {
        if (in.w > W) dpy_rfill(win, W, 0, in.w - W, in.h, bg);
        if (in.h > H) dpy_rfill(win, 0, H, in.w, in.h - H, bg);
    }
    bar_draw();
    pscroll = 0;
    dirty_all();
    present();
    if (verbose) {                      /* (the tests find the cells by this line) */
        struct dpyinfo i2;
        if (dpy_info(win, &i2) == 0)
            dprintf(1, "zenith-term: cells at %d,%d, %d x %d of %d x %d, %s %d%s, tab %d of %d\n", i2.ix + X0(),
                    i2.iy + Y0(), cols, rows, cw, ch, fname, fsize, smooth ? " smooth" : "", cur, ntabs);
    }
}

/* ---- the pseudo-terminals ---- */
static void to_pty(int t, const char *s, int n)
{
    struct tab *b = &tabs[t];
    if (b->npend + n > (int)sizeof b->pend)
        return;                         /* (a program that reads nothing: keys past the room are dropped) */
    memcpy(b->pend + b->npend, s, (u32)n);
    b->npend += n;
}
static void drop_put(const char *s, int n)     /* a drop's text: typed as a paste (any length, as the pty takes it) */
{
    struct tab *b = &tabs[cur];
    char *t = b->paste ? 0 : malloc((u32)n);
    if (!t)
        return;
    memcpy(t, s, (u32)n);
    b->paste = t;
    b->npaste = (unsigned)n;
    b->opaste = 0;
}
static void pend_flush(struct tab *b)
{
    if (b->m < 0)
        return;
    if (b->npend) {
        int r = sys_write(b->m, b->pend, (u32)b->npend);
        if (r > 0) {
            memmove(b->pend, b->pend + r, (u32)(b->npend - r));
            b->npend -= r;
        }
    }
    if (b->paste && !b->npend) {
        int r = sys_write(b->m, b->paste + b->opaste, b->npaste - b->opaste);
        if (r > 0 && (b->opaste += (unsigned)r) >= b->npaste) {
            free(b->paste);
            b->paste = 0;
        }
    }
}
static void winsize_all(void)
{
    struct winsize ws = { (unsigned short)rows, (unsigned short)cols, 0, 0 };
    for (int i = 1; i <= NTAB; i++)
        if (tabs[i].used && tabs[i].m >= 0)
            ioctl(tabs[i].m, TIOCSWINSZ, &ws);  /* the program on the pty gets SIGWINCH */
}
static char **cmdv;                     /* -e's command, else the shell */
static int tab_new(int given)
{
    int i = 1;
    while (i <= NTAB && tabs[i].used)
        i++;
    if (i > NTAB)
        return -ENOSPC;
    struct tab *b = &tabs[i];
    memset(b, 0, sizeof *b);
    b->m = -1;
    int s = -1;
    if (given) {
        b->m = 0;                       /* -m: descriptor 0, a pty's master already open (D57 19.3) */
        if (!sys_isatty(0) || !ptsname(0))
            return -ENOTTY;
    } else {
        b->m = posix_openpt(O_RDWR | O_NONBLOCK);
        if (b->m >= 0 && ptsname(b->m))
            s = sys_open(ptsname(b->m), O_RDWR);
        if (b->m < 0 || s < 0) {
            if (b->m >= 0) sys_close(b->m);
            return -EAGAIN;
        }
    }
    struct winsize ws = { (unsigned short)rows, (unsigned short)cols, 0, 0 };
    ioctl(b->m, TIOCSWINSZ, &ws);
    const char *sh = getenv("SHELL");
    char *shv[2] = { (char *)(sh && *sh ? sh : "/bin/sh"), 0 };
    char **av = cmdv && ntabs == 0 ? cmdv : shv;
    const char *bn = strrchr(av[0], '/');
    snprintf(b->title, sizeof b->title, "%s", bn ? bn + 1 : av[0]);
    if (!given) {
        char path[ZPATH_MAX];
        if (!path_find(av[0], path, sizeof path)) {
            dprintf(2, "zenith-term: %s: %s\n", av[0], zwhy("not found"));
            sys_close(s);
            sys_close(b->m);
            return -ENOENT;
        }
        int io[3] = { s, s, s };
        b->pid = sys_spawn(path, av, io);
        sys_close(s);
        if (b->pid < 0) {
            dprintf(2, "zenith-term: %s: %s\n", path, zwhy("cannot start"));
            sys_close(b->m);
            return b->pid;
        }
    }
    b->used = 1;
    ntabs++;
    m_write_to(i, "\033[H\033[2J", 7);
    return i;
}
static void layout_tabs(void);
static void tab_show(int i)
{
    if (i < 1 || i > NTAB || !tabs[i].used)
        return;
    cur = i;
    m_tab_set(i);
    vback = 0;
    sel_on = 0;
    title_show();
    redraw_all();
}
static void tab_close(int i)
{
    struct tab *b = &tabs[i];
    if (!b->used)
        return;
    if (b->m >= 0)
        sys_close(b->m);                /* the pty hangs up: SIGHUP to its program */
    free(b->paste);
    b->used = 0;
    ntabs--;
    m_tab_free(i);
    if (!ntabs) {
        quit = 1;
        return;
    }
    if (i == cur) {
        int j = i;
        while (j > 1 && !tabs[j].used) j--;
        while (j <= NTAB && !tabs[j].used) j++;
        cur = j;
        m_tab_set(j);
    }
    layout_tabs();
    tab_show(cur);
}
/* control strings in a tab's output: OSC 7730 (the console rules), 0 and 2 (the title); the model swallows them */
static void osc_done(int t)
{
    struct tab *b = &tabs[t];
    b->ob[b->on] = 0;
    if (!strncmp(b->ob, "7730;", 5)) {
        int set = atoi(b->ob + 5);
        const char *m = strchr(b->ob + 5, ';');
        int mask = m ? atoi(m + 1) : 0;
        int was = m_tab;
        m_tab = t;                      /* (the rules of that tab) */
        int r = m_rules(set & 255, mask & 255);
        m_tab = was;
        int vga = (r & CONR_CGAPAL) != 0;
        if (vga != b->vga) {
            b->vga = vga;
            if (t == cur) dirty_all();
        }
    } else if ((b->ob[0] == '0' || b->ob[0] == '2') && b->ob[1] == ';') {
        snprintf(b->title, sizeof b->title, "%s", b->ob + 2);
        if (t == cur) title_show();
        if (tbh) bar_draw();
    }
}
/* -> the bytes up to and with the end of the first control string that ends in s (the text before it is the model's
 * under the old rules, the text after it under the new: the caller writes that much, then osc_done), else n */
static int osc_scan(int t, const char *s, int n)
{
    struct tab *b = &tabs[t];
    for (int i = 0; i < n; i++) {
        u8 c = (u8)s[i];
        switch (b->ost) {
        case 0: if (c == 27) b->ost = 1; break;
        case 1: if (c == ']') { b->ost = 2; b->on = 0; } else b->ost = c == 27; break;
        case 2:
            if (c == 7) { b->ost = 0; b->odone = 1; return i + 1; }
            else if (c == 27) b->ost = 3;
            else if (b->on < (int)sizeof b->ob - 1 && c >= 32) b->ob[b->on++] = (char)c;
            else if (c < 32) b->ost = 0;
            break;
        case 3:
            if (c == '\\') { b->ost = 0; b->odone = 1; return i + 1; }
            b->ost = c == 27;
            break;
        }
    }
    return n;
}

/* ---- the selection: copied, pasted ---- */
static int cell_of(int x, int y, int *k, int *c)
{
    *c = (x - X0()) / cw;
    int r = (y - Y0()) / ch;
    if (*c < 0) *c = 0;
    if (*c >= cols) *c = cols - 1;
    if (r < 0) r = 0;
    if (r >= rows) r = rows - 1;
    *k = m_hist() - vback + r;
    return r;
}
static void sel_dirty(void)
{
    if (!sel_on)
        return;
    int a = sk0 < sk1 ? sk0 : sk1, z = sk0 < sk1 ? sk1 : sk0, base = m_hist() - vback;
    for (int k = a; k <= z; k++)
        dirty(k - base, 0, cols);
}
static void copy_sel(void)
{
    if (!sel_on)
        return;
    int a0 = sk0, b0 = sc0, a1 = sk1, b1 = sc1;
    if (a1 < a0 || (a1 == a0 && b1 < b0)) { a0 = sk1; b0 = sc1; a1 = sk0; b1 = sc0; }
    char *t = malloc(DPY_CLIPMAX);
    if (!t)
        return;
    int n = 0, k = a0;
    for (; k <= a1 && n < DPY_CLIPMAX - 3 * COLMAX - 2; k++) {
        n += m_text(k, k == a0 ? b0 : 0, k == a1 ? b1 + 1 : cols, t + n, 3 * COLMAX + 1);
        if (k < a1)
            t[n++] = '\n';
    }
    if (k <= a1)                        /* (the clipboard's limit: said, the first 64 KB copied) */
        dprintf(2, "zenith-term: the selection is longer than the clipboard's %d bytes: %d copied\n", DPY_CLIPMAX, n);
    int r = dpy_clip_set(CLIP_TEXT, t, (unsigned)n);
    if (verbose)
        dprintf(1, "zenith-term: copied %d bytes (%d)\n", n, r);
    free(t);
}
static void paste(void)
{
    struct tab *b = &tabs[cur];
    if (b->paste)
        return;
    char *t = malloc(DPY_CLIPMAX);
    unsigned len = 0;
    char ty[16];
    int n = t ? dpy_clip_get(ty, t, DPY_CLIPMAX, &len) : -ENOMEM;
    if (n <= 0 || strcmp(ty, CLIP_TEXT)) {
        free(t);
        return;
    }
    int m = 0;                          /* a line's end is Return, as typed; other control bytes (ESC...) not typed */
    for (int i = 0; i < n; i++)
        if (t[i] == '\n') t[m++] = '\r';
        else if (t[i] == '\t' || ((u8)t[i] >= 32 && t[i] != 127)) t[m++] = t[i];
    b->paste = t;
    b->npaste = (unsigned)m;
    b->opaste = 0;
    if (verbose)
        dprintf(1, "zenith-term: pasting %d bytes\n", m);
    if (vback) { view_by(-vback); title_show(); }
}
static void word_at(int k, int c)       /* a double click: the word under it (letters, digits, ./-_~:@) */
{
    char line[3 * COLMAX + 1];
    int n = m_text(k, 0, cols, line, sizeof line);
    (void)n;
    int a = c, z = c;
#define WC(x) (m_text(k, x, x + 1, line, 8) && (isalnum((u8)line[0]) || strchr("./-_~:@", line[0]) || (u8)line[0] >= 0x80))
    if (!WC(c))
        return;
    while (a > 0 && WC(a - 1)) a--;
    while (z < cols - 1 && WC(z + 1)) z++;
#undef WC
    sel_on = 1;
    sk0 = sk1 = k;
    sc0 = a;
    sc1 = z;
    sel_dirty();
    copy_sel();
}

/* ---- the size ---- */
static void layout_tabs(void)
{
    int want = ntabs > 1 ? zt_th.control : 0;
    if (want == tbh)
        return;
    tbh = want;
    dpy_resize(win, win_w(cols), win_h(rows));  /* the cells keep their number; the manager decides */
}
static void set_size(int w, int h)      /* the window's inside is w x h: as many cells as fit */
{
    int c = (w - 2 * pad) / cw, r = (h - 2 * pad - tbh) / ch;
    if (c < 20) c = 20;
    if (c > tcols) c = tcols;
    if (r < 4) r = 4;
    if (r > 100) r = 100;
    if (r != rows && m_rows(r) < 0)
        r = rows;                       /* (no memory for the new grids: the old number of rows) */
    rows = r;
    cols = c;
    m_setcols(cols);
    winsize_all();
    redraw_all();
}
static void size_preset(int c, int r)
{
    dpy_resize(win, win_w(c), win_h(r));
}
static void font_set(const char *name, int size)
{
    int r = font_open(name, size);
    if (r < 0)
        dprintf(2, "zenith-term: the font %s %d: %s\n", name, size, zstrerror(r) ? zstrerror(r) : "refused");
    if (win >= 0) {
        size_preset(cols, rows);
        redraw_all();
    }
}
static void font_step(int d)
{
    if (f8 && d > 0) { font_set(zt_th.tfont.name[0] && strcmp(zt_th.tfont.name, "topaz") ? zt_th.tfont.name : "go-mono", 14); return; }
    int i = 0;
    while (i < (int)(sizeof sizes / sizeof sizes[0]) - 1 && sizes[i] < fsize) i++;
    i += d;
    if (i < 0) { font_set("topaz", 8); return; }
    if (i >= (int)(sizeof sizes / sizeof sizes[0])) return;
    font_set(fname, sizes[i]);
}
static void font_theme(void)
{
    if (s_font[0])
        font_set(s_font, s_size);
    else
        font_set(zt_th.tfont.name[0] ? zt_th.tfont.name : "topaz", zt_th.tfont.size ? zt_th.tfont.size : 8);
}

/* ---- keys (~/.config/zenith-term/keys: KEYS ACTION [ARGUMENT], the keys format's names, D70 stage 11) ---- */
enum { A_NONE, A_NEWTAB, A_CLOSETAB, A_NEXTTAB, A_PREVTAB, A_TAB, A_COPY, A_PASTE, A_LINEUP, A_LINEDOWN, A_PAGEUP,
       A_PAGEDOWN, A_TOP, A_BOTTOM, A_LARGER, A_SMALLER, A_FONT, A_SIZE, A_NEWWIN, A_KEYS, A_N };
static const char *const actname[A_N] = { "none", "new-tab", "close-tab", "next-tab", "prev-tab", "tab", "copy", "paste",
    "line-up", "line-down", "page-up", "page-down", "top", "bottom", "font-larger", "font-smaller", "font", "size",
    "new-window", "keys" };
static const char defkeys[] =
    "# zenith-term's keys (docs/man/zenith-term.txt): KEYS ACTION [ARGUMENT], one a line; ACTION none takes a key away.\n"
    "# RA is the right Amiga key (the left one is the desktop's); every other key goes to the program.\n"
    "<RA-t> new-tab\n<RA-w> close-tab\n<RA-.> next-tab\n<RA-,> prev-tab\n"
    "<RA-1> tab 1\n<RA-2> tab 2\n<RA-3> tab 3\n<RA-4> tab 4\n<RA-5> tab 5\n<RA-6> tab 6\n<RA-7> tab 7\n<RA-8> tab 8\n<RA-9> tab 9\n"
    "<RA-c> copy\n<RA-v> paste\n<S-Up> line-up\n<S-Down> line-down\n<RA-Up> page-up\n<RA-Down> page-down\n"
    "<S-RA-Up> top\n<S-RA-Down> bottom\n<RA-=> font-larger\n<RA--> font-smaller\n<RA-f> font\n"
    "<RA-g> size 80x25\n<RA-h> size 80x32\n<RA-n> new-window\n<RA-k> keys\n";
#define NKB 64
static struct kb { u8 code; u16 qual; u8 act; short arg, arg2; } kb[NKB];
static int nkb;
static char keys_bad[96];
static void keys_parse(const char *t, int file)
{
    int line = 0;
    while (*t) {
        line++;
        const char *e = strchr(t, '\n');
        int n = e ? (int)(e - t) : (int)strlen(t);
        char l[96];
        snprintf(l, sizeof l, "%.*s", n < 95 ? n : 95, t);
        t += n + (e ? 1 : 0);
        char *w[3];
        int c = 0;
        for (char *q = l; *q && c < 3;) {
            while (*q == ' ' || *q == '\t') q++;
            if (!*q || *q == '#' || *q == ';') break;
            w[c++] = q;
            while (*q && *q != ' ' && *q != '\t') q++;
            if (*q) *q++ = 0;
        }
        if (!c)
            continue;
        char base[16];
        const char *p = w[0];
        int mods = keys_mods(&p, base), code = mods < 0 || *p ? -1 : keys_raw(base), act = -1;
        for (int i = 0; c >= 2 && i < A_N; i++)
            if (!strcmp(w[1], actname[i])) act = i;
        if (code < 0 || act < 0) {
            if (file && !keys_bad[0])
                snprintf(keys_bad, sizeof keys_bad, "keys: line %d: %s", line, code < 0 ? "a key not known" : "an action not known");
            continue;
        }
        u16 q = (mods & KMOD_SHIFT ? GQ_LSHIFT : 0) | (mods & KMOD_CTRL ? GQ_CTRL : 0) | (mods & KMOD_AMIGA ? GQ_LAMIGA : 0) |
                (mods & KMOD_RAMIGA ? GQ_RAMIGA : 0) | (mods & KMOD_ALT ? GQ_LALT : 0);
        short a = 0, a2 = 0;
        if (c == 3) {
            a = (short)atoi(w[2]);
            if (strchr(w[2], 'x')) a2 = (short)atoi(strchr(w[2], 'x') + 1);
        }
        int j = 0;                      /* (a later line for the same key replaces it) */
        while (j < nkb && !(kb[j].code == code && kb[j].qual == q)) j++;
        if (j == nkb && nkb < NKB) nkb++;
        if (j < NKB)
            kb[j] = (struct kb){ (u8)code, q, (u8)act, a, a2 };
    }
}
static void keys_load_all(void)
{
    keys_parse(defkeys, 0);
    char p[ZPATH_MAX];
    const char *h = getenv("HOME");
    snprintf(p, sizeof p, "%s/.config/zenith-term/keys", h ? h : "/");
    char *f = zslurp(p, 16384, 0);
    if (f) {
        keys_parse(f, 1);
        free(f);
    } else if (h) {                     /* written once, so the user sees what to change */
        char d[ZPATH_MAX];
        snprintf(d, sizeof d, "%s/.config", h);
        sys_mkdir(d);
        snprintf(d, sizeof d, "%s/.config/zenith-term", h);
        sys_mkdir(d);
        int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd >= 0) {
            sys_write(fd, defkeys, sizeof defkeys - 1);
            sys_close(fd);
        }
    }
    if (keys_bad[0])
        dprintf(2, "zenith-term: %s\n", keys_bad);
}
static const struct kb *key_find(const struct dpyev *e)
{
    u16 q = e->qual & (GQ_LSHIFT | GQ_RSHIFT | GQ_CTRL | GQ_LALT | GQ_RALT | GQ_LAMIGA | GQ_RAMIGA);
    if (q & GQ_RSHIFT) q = (u16)((q & ~GQ_RSHIFT) | GQ_LSHIFT);
    if (q & GQ_RALT) q = (u16)((q & ~GQ_RALT) | GQ_LALT);
    for (int i = 0; i < nkb; i++)
        if (kb[i].code == (e->code & 0x7F) && kb[i].qual == q)
            return kb[i].act ? &kb[i] : 0;
    return 0;
}
static struct zt_win *helpw;
static void help_close(struct zt_win *w) { zt_close(w); helpw = 0; }
static void help_key(struct zt_win *w, int k) { if (k == 27 || k == 'q') help_close(w); }
static void keys_window(void)
{
    if (helpw)
        return;
    static char lines[NKB][48];
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head("zenith-term keys"));
    for (int i = 0; i < nkb; i++) {
        char n[24];
        snprintf(n, sizeof n, "%s%s%s%s", kb[i].qual & GQ_LSHIFT ? "Shift+" : "", kb[i].qual & GQ_RAMIGA ? "RAmiga+" : "",
                 kb[i].qual & GQ_CTRL ? "Ctrl+" : "", kb[i].qual & GQ_LAMIGA ? "Amiga+" : "");
        static const char *const nm[] = { [0x4C] = "Up", [0x4D] = "Down", [0x4E] = "Right", [0x4F] = "Left",
                                          [0x38] = ",", [0x39] = ".", [0x0B] = "-", [0x0C] = "=", [0x44] = "Return" };
        char key[8];
        int c = kb[i].code;
        if (c >= 0x50 && c <= 0x59) snprintf(key, sizeof key, "F%d", c - 0x4F);
        else if (c < (int)(sizeof nm / sizeof nm[0]) && nm[c]) snprintf(key, sizeof key, "%s", nm[c]);
        else if (c >= 0x01 && c <= 0x0A) snprintf(key, sizeof key, "%d", c % 10);
        else {
            static const char row1[] = "qwertyuiop", row2[] = "asdfghjkl", row3[] = "zxcvbnm";
            key[0] = c >= 0x10 && c <= 0x19 ? row1[c - 0x10] : c >= 0x20 && c <= 0x28 ? row2[c - 0x20] :
                     c >= 0x31 && c <= 0x37 ? row3[c - 0x31] : '?';
            key[1] = 0;
        }
        if (kb[i].act == A_SIZE)
            snprintf(lines[i], sizeof lines[i], "%s%-6s %s %dx%d", n, key, actname[kb[i].act], kb[i].arg, kb[i].arg2);
        else if (kb[i].act == A_TAB)
            snprintf(lines[i], sizeof lines[i], "%s%-6s %s %d", n, key, actname[kb[i].act], kb[i].arg);
        else
            snprintf(lines[i], sizeof lines[i], "%s%-6s %s", n, key, actname[kb[i].act]);
        zt_add(box, zt_label(lines[i]))->flags |= ZWF_SMALL;
    }
    zt_add(box, zt_label("~/.config/zenith-term/keys changes them. Esc closes this."))->flags |= ZWF_DIM | ZWF_SMALL;
    helpw = zt_window("zenith-term keys", box, 0, 0);
    if (helpw) {
        helpw->close = help_close;
        helpw->key = help_key;
    }
}
static void act(const struct kb *b)
{
    switch (b->act) {
    case A_NEWTAB: {
        int t = tab_new(0);
        if (t > 0) { layout_tabs(); tab_show(t); }
        break;
    }
    case A_CLOSETAB: tab_close(cur); break;
    case A_NEXTTAB: case A_PREVTAB: {
        int j = cur;
        do j = b->act == A_NEXTTAB ? j % NTAB + 1 : (j + NTAB - 2) % NTAB + 1; while (!tabs[j].used);
        tab_show(j);
        break;
    }
    case A_TAB: if (b->arg >= 1 && b->arg <= NTAB && tabs[b->arg].used) tab_show(b->arg); break;
    case A_COPY: copy_sel(); break;
    case A_PASTE: paste(); break;
    case A_LINEUP: view_by(1); title_show(); break;
    case A_LINEDOWN: view_by(-1); title_show(); break;
    case A_PAGEUP: view_by(rows - 1); title_show(); break;
    case A_PAGEDOWN: view_by(-(rows - 1)); title_show(); break;
    case A_TOP: view_by(m_hist()); title_show(); break;
    case A_BOTTOM: view_by(-vback); title_show(); break;
    case A_LARGER: font_step(1); break;
    case A_SMALLER: font_step(-1); break;
    case A_FONT: if (f8) font_theme(); else font_set("topaz", 8); break;
    case A_SIZE: if (b->arg >= 20 && b->arg2 >= 4) size_preset(b->arg, b->arg2); break;
    case A_NEWWIN: { char *nv[] = { "/bin/zenith-term", 0 }; sys_spawn("/bin/zenith-term", nv, 0); break; }
    case A_KEYS: keys_window(); break;
    }
}

/* ---- menus (the panel's, D70 8.3) ---- */
static const char menus[] = "Terminal\tNew tab\tNew window\tClose tab\nEdit\tCopy\tPaste\n"
                            "View\tLarger font\tSmaller font\tTopaz 8 / theme font\t80 x 25\t80 x 32\tKeys";
static void menu(const struct dpyev *e)
{
    static const u8 m0[] = { A_NEWTAB, A_NEWWIN, A_CLOSETAB }, m1[] = { A_COPY, A_PASTE },
                    m2[] = { A_LARGER, A_SMALLER, A_FONT, A_SIZE, A_SIZE, A_KEYS };
    int i = e->arg & 0xFF;
    struct kb b = { 0, 0, 0, 0, 0 };
    if (e->code == 0 && i < 3) b.act = m0[i];
    else if (e->code == 1 && i < 2) b.act = m1[i];
    else if (e->code == 2 && i < 6) { b.act = m2[i]; b.arg = 80; b.arg2 = i == 3 ? 25 : 32; }
    if (b.act)
        act(&b);
}

/* ---- the window's events (zt_event_hook: the kit sees the rest) ---- */
static int event(struct dpyev *e)
{
    if (e->type == EV_SCREEN)
        return 0;                       /* (the kit reads the theme again; theme_changed below) */
    if ((int)e->win != win)
        return 0;                       /* (the keys window: the kit's) */
    switch (e->type) {
    case EV_KEY: {
        if (e->code & 0x80)
            break;
        int d = keys_wheel(e);
        if (d) {                        /* (D135) the scrollback; a full-screen program gets the arrows */
            if (!m_second()) { view_by(-d); title_show(); break; }
            for (; d; d += d < 0 ? 1 : -1)
                to_pty(cur, m_ckm() ? d < 0 ? "\33OA" : "\33OB" : d < 0 ? "\33[A" : "\33[B", 3);
            break;
        }
        const struct kb *b = key_find(e);
        if (b) { act(b); break; }
        char s[16];
        int n = tio_key(e, m_ckm(), s);
        if (n) {
            if (vback) { view_by(-vback); title_show(); }
            if (sel_on) { sel_dirty(); sel_on = 0; }
            to_pty(cur, s, n);
            key_at = sys_ticks();
            key_out = 1;
        }
        break;
    }
    case EV_BUTTON: {
        int btn = e->code & 0x7F, up = (e->code & 0x80) != 0;
        if (btn == 1 && !up && tbh && e->y < tbh) {         /* the tab bar */
            for (int i = 1; i <= NTAB; i++) {
                int w, x = tab_x(i, &w);
                if (tabs[i].used && e->x >= x && e->x < x + w) { if (i != cur) tab_show(i); break; }
            }
            break;
        }
        int k, c;
        if (btn == 1 && !up) {
            cell_of(e->x, e->y, &k, &c);
            sel_dirty();
            if (e->arg == 2) { word_at(k, c); selecting = 0; break; }
            sel_on = 0;
            selecting = 1;
            sk0 = sk1 = k;
            sc0 = sc1 = c;
        } else if (btn == 1 && up && selecting) {
            selecting = 0;
            if (sel_on) copy_sel();     /* (the selection is the clipboard's at once, as X's) */
        } else if (btn == 3 && !up)
            paste();
        break;
    }
    case EV_MOTION:
        if (selecting) {
            int k, c, r = cell_of(e->x, e->y, &k, &c);
            if (e->y < Y0() && vback < m_hist()) view_by(1);         /* (dragged past an edge: the view follows) */
            else if (e->y >= Y0() + rows * ch && vback > 0) view_by(-1);
            (void)r;
            if (k != sk1 || c != sc1 || !sel_on) {
                sel_dirty();
                sel_on = 1;
                sk1 = k;
                sc1 = c;
                sel_dirty();
            }
        }
        break;
    case EV_EXPOSE: {                   /* the cells it touches, the margins and the bar (a few fills) */
        int r0 = (e->y - Y0()) / ch, r1 = (e->y + e->h - 1 - Y0()) / ch;
        if (e->y < Y0()) r0 = 0;
        for (int r = r0; r <= r1; r++)
            dirty(r, e->x < X0() ? 0 : (e->x - X0()) / cw, (e->x + e->w - X0() + cw - 1) / cw);
        margins();
        if (e->y < tbh)
            bar_draw();
        break;
    }
    case EV_RESIZE: set_size(e->w, e->h); break;
    case EV_FOCUS: {
        focused = e->arg != 0;
        int cx, cy;
        if (m_cursor(&cx, &cy)) dirty(cy + vback, cx, cx + 1);
        break;
    }
    case EV_CLOSE: quit = 1; break;
    case EV_MENU: menu(e); break;
    case EV_DROP: if (e->code == DROP_DROP) tio_drop(e->arg, drop_put); break;
    }
    return 1;
}
static void theme_changed(void)
{
    if (!s_font[0])
        font_theme();                   /* (its size follows: cells kept) */
    layout_tabs();
    redraw_all();
}
static void lost(void) { redraw_all(); }

static const char USAGE[] = "usage: zenith-term [-v] [-H] [-r ROWS] [-c COLUMNS] [-p X,Y] [-t TITLE] [-f FONT SIZE] [-K] "
                            "[-m | -e COMMAND [ARGUMENTS]]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    const char *title = 0, *ffont = 0;
    int px = -1, py = -1, given = 0, fsz = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-e") && i + 1 < argc) { cmdv = &argv[i + 1]; break; }
        if (!strcmp(argv[i], "--")) { if (i + 1 < argc) cmdv = &argv[i + 1]; break; }
        if (!strcmp(argv[i], "-v")) { verbose = 1; continue; }
        if (!strcmp(argv[i], "-H")) continue;   /* (term's: accepted; a tab whose program ended closes) */
        if (!strcmp(argv[i], "-K")) { sys_write(1, defkeys, sizeof defkeys - 1); return 0; }
        if (!strcmp(argv[i], "-m")) { given = 1; continue; }
        if (!strcmp(argv[i], "-t") && i + 1 < argc) { title = argv[++i]; continue; }
        if (!strcmp(argv[i], "-r") && i + 1 < argc) { rows = atoi(argv[++i]); given_r = 1; continue; }
        if (!strcmp(argv[i], "-c") && i + 1 < argc) { cols = atoi(argv[++i]); given_c = 1; continue; }
        if (!strcmp(argv[i], "-f") && i + 2 < argc) { ffont = argv[++i]; fsz = atoi(argv[++i]); continue; }
        if (!strcmp(argv[i], "-p") && i + 1 < argc && strchr(argv[i + 1], ',')) {
            px = atoi(argv[++i]); py = atoi(strchr(argv[i], ',') + 1);
            if (px < 0 || py < 0) px = py = -1;
            continue;
        }
        if (argv[i][0] == '-') zbadopt(argv[i], USAGE);
        zusage(USAGE);
    }
    u32 t0 = sys_hrtime();
    int r = zt_open("zenith-term");
    if (r < 0) {
        dprintf(2, "zenith-term: the display: %s\n", zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    if (!zt_rgb) {                      /* the classic desktop: term draws there (its own options only) */
        zt_end();
        char *nv[32];
        int n = 0;
        nv[n++] = "term";
        for (int i = 1, cmd = 0; i < argc; i++) {
            if (n >= 31) {
                dprintf(2, "zenith-term: more than 30 words for term\n");
                return 2;
            }
            if (!cmd && !strcmp(argv[i], "-v")) continue;
            if (!cmd && !strcmp(argv[i], "-f") && i + 2 < argc) { i += 2; continue; }
            if (!cmd && (!strcmp(argv[i], "-e") || !strcmp(argv[i], "--"))) {
                cmd = 1;                /* (the command's own words from here, as they are) */
                nv[n++] = "-e";
                continue;
            }
            nv[n++] = argv[i];
        }
        nv[n] = 0;
        int pid = sys_spawn("/bin/term", nv, 0);
        if (pid < 0) {
            dprintf(2, "zenith-term: /bin/term: %s\n", zwhy("cannot start"));
            return 1;
        }
        return sys_wait(pid) == 0 ? 0 : 1;
    }
    settings_read();
    if (ffont && fsz >= 4 && fsz <= 64 && strlen(ffont) < sizeof s_font) { strcpy(s_font, ffont); s_size = fsz; }
    keys_load_all();
    font_theme();
    if (cols < 20) cols = 20;
    if (cols > COLMAX) cols = COLMAX;
    /* as many as the screen holds with a frame (the 640 x 256 screen: what fits) */
    int maxc = (dpy_w - 16 - 2 * pad) / cw, maxr = (dpy_h - zt_th.frame[1] - zt_th.frame[3] - 40 - 2 * pad) / ch;
    if (maxc > COLMAX) maxc = COLMAX;
    if (maxr > 100) maxr = 100;
    if (maxc < 20) maxc = 20;
    if (maxr < 4) maxr = 4;
    if (cols > maxc) cols = maxc;
    if (rows > maxr) rows = maxr;
    if (rows < 4) rows = 4;
    int sc = (dpy_w - 2 * pad) / cw;    /* the grids: as wide as the screen holds (before the first tab's) */
    if (sc < cols) sc = cols;
    sc = (sc + 3) & ~3;                 /* (term.c reads a row's cells 4 at a time) */
    tcols = sc > COLMAX ? COLMAX : sc;
    m_rows(rows);
    m_setcols(cols);
    setenv("TERM", "xterm-16color", 1);
    int t = tab_new(given);
    if (t < 0) {
        dprintf(2, "zenith-term: %s\n", zwhy(t == -ENOTTY ? "-m: descriptor 0 is no pseudo-terminal's master" : "no pseudo-terminal"));
        zt_end();
        return 1;
    }
    if (title)
        snprintf(tabs[t].title, sizeof tabs[t].title, "%s", title);
    m_tab_set(t);
    cur = t;
    struct dpywin d;
    memset(&d, 0, sizeof d);
    d.kind = WK_NORMAL;
    d.flags = WF_DROP;
    d.x = (short)px;
    d.y = (short)py;
    d.w = (unsigned short)win_w(cols);
    d.h = (unsigned short)win_h(rows);
    d.minw = (unsigned short)win_w(20);
    d.minh = (unsigned short)win_h(4);
    d.maxw = (unsigned short)win_w(tcols);
    d.maxh = (unsigned short)win_h(100);
    /* no resize steps: the server keeps a window's steps from the size it has, and the tab bar and a font change alter
     * what is not cells; a size the cells do not fill is shown as the margin's colour */
    snprintf(d.title, DPY_TITLE, "%s", tabs[t].title);
    win = dpy_newwin(&d);
    if (win < 0) {
        dprintf(2, "zenith-term: the window: %s\n", zstrerror(win) ? zstrerror(win) : "refused");
        zt_end();
        return 1;
    }
    dpy_menu(win, menus, sizeof menus - 1);
    zt_event_hook = event;
    zt_theme_hook = theme_changed;
    zt_lost_hook = lost;
    struct dpyinfo in;
    if (dpy_info(win, &in) == 0 && (in.w != d.w || in.h != d.h))
        set_size(in.w, in.h);
    else
        redraw_all();
    if (verbose)
        dprintf(1, "zenith-term: %d x %d cells of %d x %d (%s %d%s), shown in %u ms\n", cols, rows, cw, ch, fname, fsize,
                smooth ? " smooth" : "", (sys_hrtime() - t0) / 709u);
    static char buf[4096];
    while (!quit) {
        struct pollfd p[NTAB + 1];
        int np = 0, idx[NTAB + 1];
        p[np++] = (struct pollfd){ dpy_port(), POLLPORT | POLLRDBAND, 0 };
        int busy = 0;
        for (int i = 1; i <= NTAB; i++)
            if (tabs[i].used) {
                int out = tabs[i].npend || tabs[i].paste;
                busy |= out;
                idx[np] = i;
                p[np++] = (struct pollfd){ tabs[i].m, (short)(POLLIN | (out ? POLLOUT : 0)), 0 };
            }
        int wait = busy ? 10 : -1;
        if (any_dirty()) {
            int left = gap() - (int)(sys_ticks() - last_shown);
            wait = left < 1 ? 1 : left;
        }
        if (sys_evwait(p, np, wait) < 0)
            continue;
        int streaming = 0, got = 0, echo = 0;
        busy_out = 1;                   /* (present's round trip only while much output comes: an echo stays quick) */
        for (int j = 1; j < np; j++) {
            int i = idx[j];
            struct tab *b = &tabs[i];
            if (!(p[j].revents & (POLLIN | POLLHUP)))
                continue;
            int n = sys_read(b->m, buf, sizeof buf);
            if (n <= 0 && n != -EAGAIN) {
                tab_close(i);           /* the program ended: its tab goes (the last: the window) */
                continue;
            }
            if (n <= 0)
                continue;
            got += n;
            busy_out = got > 512;
            if (i == cur && key_out) {  /* the first output after a key: its echo when small and soon */
                echo = n <= ECHO_MAX && (unsigned)(sys_ticks() - key_at) <= ECHO_TICKS;
                key_out = 0;
            }
            int h0 = i == cur ? m_hist() : 0;
            scrolled = 0;
            for (int at = 0; at < n;) {     /* up to each control string's end, then its effect (OSC 7730, 0, 2) */
                int e = at + osc_scan(i, buf + at, n - at);
                if (i == cur) {
                    streaming = 1;
                    for (int k = at; k < e; k += 512) {
                        m_write(buf + k, (unsigned)(e - k < 512 ? e - k : 512));
                        if ((int)(sys_ticks() - last_shown) >= gap())
                            present();
                    }
                } else
                    m_write_to(i, buf + at, (unsigned)(e - at));
                if (b->odone) {
                    b->odone = 0;
                    osc_done(i);
                }
                at = e;
            }
            if (i == cur && vback) {    /* scrolled back: the view stays on its lines as the scrollback grows */
                vback += m_hist() - h0;
                if (vback > m_hist()) vback = m_hist();
                title_show();
            }
            if (i == cur && sel_on && scrolled && m_hist() == h0) {
                sel_dirty();            /* (a full scrollback: its lines' numbers moved; the selection would lie) */
                sel_on = selecting = 0;
            }
        }
        busy_out = streaming && got > 512;
        if (!streaming || echo || (int)(sys_ticks() - last_shown) >= gap())
            present();
        busy_out = 0;
        for (int i = 1; i <= NTAB; i++)
            if (tabs[i].used)
                pend_flush(&tabs[i]);
        while (sys_waitnb(-1) >= 0)     /* the programs of tabs (and new windows) that ended */
            ;
        if (zt_step(0) < 0)
            break;
        if (any_dirty() && !streaming)
            present();
        dpy_flush();
    }
    for (int i = 1; i <= NTAB; i++)
        if (tabs[i].used && tabs[i].m >= 0)
            sys_close(tabs[i].m);
    font_drop();
    zt_end();
    return 0;
}
