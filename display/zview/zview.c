/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-view: Zenith's picture viewer (DESIGN D70 stage 10, docs/d70-zenith.md 26; docs/man/zenith-view.txt). One
 * window drawn by the program in the theme's way: the picture, a status line with its buttons, an info panel at the
 * right when asked for. Pictures come from the decoder programs (/lib/img/NAME through display/lib/imgload.c: a
 * program pays only for the formats it opens) at the size they are shown, made smaller by the decoder itself (a
 * JPEG at 1/2, 1/4, 1/8, the box reducer for the rest), and go to the display server as tiles of at most 512 x 64
 * pixels (IMG_ARGB) as the rows arrive: the picture appears while it decodes, and the program keeps no copy. The
 * server draws the tiles at any zoom (O_NINE stretches, nearest pixel); a pan moves what is on the screen (O_COPY)
 * and draws only the strip that came into view; a zoom, a larger window or full screen show the tiles stretched at
 * once and a sharper decode follows when the program is idle. A picture larger than the server's room for one
 * client's pictures is kept at the size that fits; at 100 % and more only the part on view is decoded at full
 * size (a detail: the tiling of a big photo). Rotation in 90-degree steps is done while the tiles are made. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "../imgload.h"
#include "../img/img.h"
#include <stdarg.h>

typedef unsigned char u8;
typedef unsigned short u16;

static int verbose, win = -1, W, H, quit, active;
static u32 t_start;

/* ================================================================ the folder */
static char dir[ZPATH_MAX];
static char **names;
static int nnames, cur = -1;
static const char *const exts[] = { "jpg", "jpeg", "jpe", "jfif", "png", "bmp", "dib", "gif", "iff", "ilbm", "lbm",
                                    "ham", "pic", 0 };
static int pic_name(const char *n)
{
    const char *e = strrchr(n, '.');
    if (!e || n[0] == '.')
        return 0;
    for (int i = 0; exts[i]; i++) {
        const char *a = e + 1, *b = exts[i];
        while (*a && tolower((u8)*a) == *b) a++, b++;
        if (!*a && !*b)
            return 1;
    }
    return 0;
}
static int ci_cmp(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    for (; *x && tolower((u8)*x) == tolower((u8)*y); x++, y++)
        ;
    int d = tolower((u8)*x) - tolower((u8)*y);
    return d ? d : strcmp(*(char *const *)a, *(char *const *)b);
}
static void folder_read(const char *base)
{
    if (names)
        dir_free(names, nnames);
    names = 0;
    int err = 0;
    nnames = dir_list_some(dir, &names, &err);
    if (nnames < 0) {
        nnames = 0;
        names = 0;
    }
    int k = 0;
    for (int i = 0; i < nnames; i++)    /* pictures by their names: the first bytes decide when one is opened */
        if (pic_name(names[i]) || !strcmp(names[i], base)) names[k++] = names[i];
        else free(names[i]);
    nnames = k;
    if (names)
        names[k] = 0;
    qsort(names, (size_t)nnames, sizeof *names, ci_cmp);
    cur = -1;
    for (int i = 0; i < nnames; i++)
        if (!strcmp(names[i], base)) cur = i;
}

/* ================================================================ the layout */
static int U, stath, infow, btnw;
static int pvx, pvy, pvw, pvh;          /* the picture's area in the window */
static int show_info, full, slide, slide_secs = 5;
static int smooth = -1;                 /* the setting: 1 a photo averaged to the size shown, 0 its scaled decode stretched
                                         * by the server (a third of the time on a 68020/030), -1 by the CPU */
static u32 slide_at;
static int fw0 = -1, fh0;               /* the window's size before full screen */
static void layout(void)
{
    U = zt_th.unit;
    stath = full ? 0 : zt_lk.bar > 0 ? zt_lk.bar : zt_th.control + 2 * U;     /* (D108: the kit's bar) */
    infow = show_info && !full ? (W >= 160 * U ? 48 * U : W >= 110 * U ? 40 * U : 0) : 0;
    btnw = zt_th.control;
    pvx = 0;
    pvy = 0;
    pvw = W - infow;
    pvh = H - stath;
    if (pvw < 1) pvw = 1;
    if (pvh < 1) pvh = 1;
}
static unsigned C(int role) { return zt_th.col[role]; }
/* the picture's backdrop: dark, so a photo stands out (the theme's own field colour in a dark theme) */
static unsigned backdrop(void)
{
    if (full)
        return 0x000000;
    if (zt_th.dark)
        return C(ZC_FIELD);
    unsigned c = C(ZC_TEXT);            /* (a light theme: its text colour, a near-black of its own hue) */
    return c;
}

/* ================================================================ the picture */
#define TILEW 512
#define STRIP 64
struct tile { u16 id; short x, y, w, h; };     /* in the base picture as shown (rotated) */
static struct {
    char path[ZPATH_MAX], name[128];
    int ok;                             /* a header came: the sizes below are known */
    int aw, ah, fw, fh;                 /* its size in square pixels; in the file's */
    int bw, bh;                         /* the base: as decoded (not rotated) */
    int shrink;
    char fmt[9], mode[48];
    unsigned flags;
    u32 fsize, mtime;
    struct tile *t;
    int nt, capt;
    u32 bytes;                          /* the tiles' memory in the server */
    struct imgload L;
    int loading, rows, done, part;
    u32 t0, ms;
    int oom, tries;                     /* a tile refused (-errno): decoded again smaller (at most 3 times) */
    char why[96];
    u8 *strip;
    int sy0, sn;                        /* the strip's first row, its rows */
    unsigned *tbuf;                     /* a tile being made (rotated or a part of a wide strip) */
} P;
static int rot;                         /* 90-degree steps clockwise */
static int zfit = 1;                    /* the zoom follows the window (fit) */
static int shw = 1, shh = 1;            /* the picture's shown size (rotated) */
static int ox, oy;                      /* the picture's top left in the window */
static int want_bw, want_bh;            /* the base asked for (0: none) */
static u32 idle_since;
static int dfail[4] = { -1, -1, -1, -1 };  /* the last detail that failed: its size and place */
static int sharp_w, sharp_h, sharp_r;   /* the shown size a sharper base was last asked for */
/* the detail: the part on view at its full size, when the whole would not fit the server's room */
static struct {
    struct tile *t;
    int nt, capt;
    int dw, dh, x0, y0, w, h;           /* a part of a picture of dw x dh (not rotated) */
    int loading, ok, oom;
    struct imgload L;
    u8 *strip;
    int sy0, sn;
    u32 bytes;
} D;
static char msg[120];
static unsigned *dtb;                   /* the detail's tile buffer */
static void say(const char *fmt, ...);

static int RW(void) { return rot & 1 ? P.ah : P.aw; }
static int RH(void) { return rot & 1 ? P.aw : P.ah; }
static int BW(void) { return rot & 1 ? P.bh : P.bw; }
static int BH(void) { return rot & 1 ? P.bw : P.bh; }
static int DWs(void) { return shw; }
static int DHs(void) { return shh; }
static int zoom_of(void) { return RW() ? (int)((u32)shw * 1024u / (u32)RW()) : 1024; }   /* 1024: 100 % */
/* the room for one client's pictures (the server's, less what the theme's tiles and icons may need) */
static u32 room_all;
/* the room for the tiles: the server's for one client (dpycaps: ours counted in), and no more than half the fast
 * RAM free less 1 MB (the decoders and the rest of the system need their share; an 8 MB machine with a
 * pretend card has little), at least 256 KB; asked again for each picture */
static void budget_new(void)
{
    struct dpycaps c;
    u32 m[4] = { 0, 0, 0, 0 };
    room_all = dpy_caps(&c) < 0 ? 0 : c.imgmax > (64u << 10) ? c.imgmax - (64u << 10) : 0;
    if (sys_meminfo(m) >= 0) {
        u32 free = m[1] + P.bytes + D.bytes, avail = free > (1u << 20) ? (free - (1u << 20)) / 2 : 0;
        if (avail < room_all)
            room_all = avail;
    }
    if (room_all < (256u << 10))
        room_all = 256u << 10;
    if (verbose)
        dprintf(1, "zenith-view: room %u KB (the server's %u KB, fast RAM free %u KB)\n", room_all >> 10,
                c.imgmax >> 10, m[1] >> 10);
}
static u32 budget(void)
{
    if (!room_all)
        budget_new();
    return room_all;
}

static void tiles_free(struct tile *t, int *nt)
{
    for (int i = 0; i < *nt; i++)
        if (t[i].id)
            dpy_image_free(t[i].id);
    *nt = 0;
}

/* ---- drawing ---- */
static void place(void);
/* a tile of the picture (base coordinates bx..bx+bw2 of a picture BWxBH shown as dw x dh at x0, y0) */
static void draw_tile(const struct tile *t, int bwid, int bhei, int dx, int dy, int dw, int dh)
{
    /* (every number here is at most 8192 x 32768: no overflow in 32 bits) */
    int x0 = dx + (int)((u32)t->x * (u32)dw / (u32)bwid), x1 = dx + (int)((u32)(t->x + t->w) * (u32)dw / (u32)bwid);
    int y0 = dy + (int)((u32)t->y * (u32)dh / (u32)bhei), y1 = dy + (int)((u32)(t->y + t->h) * (u32)dh / (u32)bhei);
    if (x1 <= pvx || x0 >= pvx + pvw || y1 <= pvy || y0 >= pvy + pvh || x1 <= x0 || y1 <= y0)
        return;
    if (x1 - x0 == t->w && y1 - y0 == t->h)
        dpy_rimage(win, t->id, 0, 0, t->w, t->h, x0, y0, 255);
    else if (x1 - x0 <= 4096 && y1 - y0 <= 4096 && x0 >= -32768 && y0 >= -32768 && x1 < 32768 && y1 < 32768)
        dpy_nine(win, t->id, 0, 0, 0, 0, x0, y0, x1 - x0, y1 - y0, 255);
}
/* the detail's place in the shown picture (rotated coordinates), or 0 when there is none to draw */
static int detail_rect(int *dx, int *dy, int *dw, int *dh, int *bw2, int *bh2)
{
    if (!D.ok || !D.nt)
        return 0;
    /* the detail is x0, y0, w x h of a picture dw x dh (not rotated); shown, the whole is DWs x DHs (rotated) */
    int w = D.w, h = D.h, x = D.x0, y = D.y0, pw = D.dw, ph = D.dh;
    int rx, ry, rw, rh, rpw, rph;
    switch (rot & 3) {
    default: rx = x; ry = y; rw = w; rh = h; rpw = pw; rph = ph; break;
    case 1: rx = ph - y - h; ry = x; rw = h; rh = w; rpw = ph; rph = pw; break;
    case 2: rx = pw - x - w; ry = ph - y - h; rw = w; rh = h; rpw = pw; rph = ph; break;
    case 3: rx = y; ry = pw - x - w; rw = h; rh = w; rpw = ph; rph = pw; break;
    }
    int DW = DWs(), DH = DHs();
    *dx = ox + (int)((u32)rx * (u32)DW / (u32)rpw);
    *dy = oy + (int)((u32)ry * (u32)DH / (u32)rph);
    *dw = (int)((u32)(rx + rw) * (u32)DW / (u32)rpw) - (int)((u32)rx * (u32)DW / (u32)rpw);
    *dh = (int)((u32)(ry + rh) * (u32)DH / (u32)rph) - (int)((u32)ry * (u32)DH / (u32)rph);
    *bw2 = rw;
    *bh2 = rh;
    return 1;
}
/* the rectangle x, y, w x h of the picture's area drawn: the backdrop, then every tile there */
static void draw_area(int x, int y, int w, int h)
{
    if (x < pvx) { w -= pvx - x; x = pvx; }
    if (y < pvy) { h -= pvy - y; y = pvy; }
    if (x + w > pvx + pvw) w = pvx + pvw - x;
    if (y + h > pvy + pvh) h = pvy + pvh - y;
    if (w <= 0 || h <= 0)
        return;
    dpy_clip(win, x, y, w, h);
    unsigned bg = backdrop();
    int DW = P.ok ? DWs() : 0, DH = P.ok ? DHs() : 0;
    if (!P.ok || !P.nt) {
        zt_fill(win, x, y, w, h, bg);
    } else {
        /* the backdrop around the picture; under it too while it comes or where it is see-through */
        int px0 = ox, py0 = oy, px1 = ox + DW, py1 = oy + DH;
        if (py0 > y) zt_fill(win, x, y, w, py0 - y, bg);
        if (py1 < y + h) zt_fill(win, x, py1, w, y + h - py1, bg);
        if (px0 > x) zt_fill(win, x, y, px0 - x, h, bg);
        if (px1 < x + w) zt_fill(win, px1, y, x + w - px1, h, bg);
        if ((P.flags & IMGF_ALPHA) || !P.done || P.part)
            zt_fill(win, px0 > x ? px0 : x, py0 > y ? py0 : y, (px1 < x + w ? px1 : x + w) - (px0 > x ? px0 : x),
                    (py1 < y + h ? py1 : y + h) - (py0 > y ? py0 : y), bg);
        for (int i = 0; i < P.nt; i++)
            draw_tile(&P.t[i], BW(), BH(), ox, oy, DW, DH);
        int dx, dy, dw, dh, bw2, bh2;
        if (detail_rect(&dx, &dy, &dw, &dh, &bw2, &bh2))
            for (int i = 0; i < D.nt; i++)
                draw_tile(&D.t[i], bw2, bh2, dx, dy, dw, dh);
    }
    dpy_clip(win, 0, 0, 0, 0);
}

/* ---- the status line and its buttons ---- */
enum { B_PREV, B_NEXT, B_OUT, B_IN, B_FIT, B_ROT, B_INFO, B_N };
static int btn_x(int b) { return W - (B_N - b) * (btnw + U) - U; }
static int btn_hot = -1, btn_down = -1;
/* a small sign drawn from fills (no glyph a font may lack), centred in a box of s x s at x, y */
static void glyph(int b, int x, int y, int s, unsigned c)
{
    int m = s / 2, k = s / 4;
    switch (b) {
    case B_PREV: case B_NEXT:
        for (int i = 0; i < k + 1; i++) {
            int h = 2 * i + 1, xx = b == B_PREV ? x + m - k / 2 + i : x + m + k / 2 - i;
            zt_fill(win, xx, y + m - i, 1, h, c);
        }
        break;
    case B_OUT: case B_IN:
        zt_fill(win, x + m - k, y + m, 2 * k + 1, 1, c);
        if (b == B_IN)
            zt_fill(win, x + m, y + m - k, 1, 2 * k + 1, c);
        break;
    case B_FIT:                         /* four corners */
        zt_fill(win, x + m - k, y + m - k, k, 1, c); zt_fill(win, x + m - k, y + m - k, 1, k, c);
        zt_fill(win, x + m + 1, y + m - k, k, 1, c); zt_fill(win, x + m + k, y + m - k, 1, k, c);
        zt_fill(win, x + m - k, y + m + k, k, 1, c); zt_fill(win, x + m - k, y + m + 1, 1, k, c);
        zt_fill(win, x + m + 1, y + m + k, k, 1, c); zt_fill(win, x + m + k, y + m + 1, 1, k, c);
        break;
    case B_ROT:                         /* a square with a corner arrow */
        zt_fill(win, x + m - k, y + m - k + 1, 2 * k, 1, c); zt_fill(win, x + m - k, y + m + k, 2 * k, 1, c);
        zt_fill(win, x + m - k, y + m - k + 1, 1, 2 * k, c); zt_fill(win, x + m + k - 1, y + m, 1, k, c);
        zt_fill(win, x + m + k - 3, y + m - k - 1, 3, 3, c);
        break;
    case B_INFO:
        zt_fill(win, x + m, y + m - k, 1, 1, c);
        zt_fill(win, x + m, y + m - k + 2, 1, 2 * k - 1, c);
        break;
    }
}
static void fmt_size(char *o, int n, u32 v)
{
    if (v < 10240) snprintf(o, (u32)n, "%u bytes", v);
    else if (v < 10u << 20) snprintf(o, (u32)n, "%u KB", (v + 512) / 1024);
    else snprintf(o, (u32)n, "%u MB", (v + (1u << 19)) >> 20);
}
static void draw_status(void)
{
    if (!stath)
        return;
    int y = H - stath, f = ZF_SMALL;
    zt_fill(win, 0, y, W, stath, C(ZC_WINDOW));
    zt_fill(win, 0, y, W, 1, C(ZC_BORDER));
    int ty = y + (stath - zt_font[f].height) / 2, x = 2 * U, room = btn_x(0) - 2 * U - x;
    char t[200], z[16];
    if (msg[0])
        snprintf(t, sizeof t, "%s", msg);
    else if (!P.path[0])
        snprintf(t, sizeof t, "No picture");
    else {
        if (P.ok)
            snprintf(z, sizeof z, "%d%%", RW() ? (int)(((u32)shw * 100u + (u32)RW() / 2) / (u32)RW()) : 100);
        if (P.loading && P.ok)
            snprintf(t, sizeof t, "%s  -  %d x %d  -  loading %d%%", P.name, P.fw, P.fh,
                     P.bh ? P.rows * 100 / P.bh : 0);
        else if (P.ok)
            snprintf(t, sizeof t, "%s  -  %d x %d  -  %s%s  -  %d of %d%s", P.name, P.fw, P.fh, z,
                     zfit ? " (fit)" : "", cur + 1, nnames, slide ? "  -  slideshow" : "");
        else
            snprintf(t, sizeof t, "%s  -  %s", P.name, P.why[0] ? P.why : P.loading ? "opening" : "");
    }
    if (!msg[0] && P.ok && !P.loading && zt_textw(f, t, (int)strlen(t)) > room)
        snprintf(t, sizeof t, "%s  -  %s", P.name, z);  /* (a narrow window: the name and the zoom) */
    unsigned fg = msg[0] || (!P.ok && P.why[0]) ? C(ZC_DANGER) : C(ZC_TEXT);
    int n = (int)strlen(t);
    while (n > 0 && zt_textw(f, t, n) > room) n--;
    zt_text(win, f, x, ty, fg, (int)C(ZC_WINDOW), t, n);
    if (P.loading && P.ok && P.bh) {    /* a progress bar under the text while it decodes */
        int bw = room > 60 * U ? 40 * U : room / 2, bx = btn_x(0) - 2 * U - bw, by = y + (stath - U) / 2;
        zt_part(win, ZP_PTRACK, bx, by, bw, U);
        int fl = (int)((u32)bw * (u32)P.rows / (u32)P.bh);
        if (fl > 0)
            zt_part(win, ZP_PFILL, bx, by, fl, U);
    }
    for (int b = 0; b < B_N; b++) {
        int bx = btn_x(b), by = y + U, s = btnw;
        zt_part(win, btn_down == b ? ZP_BUTTON_P : btn_hot == b ? ZP_BUTTON_H : ZP_BUTTON, bx, by, s, s);
        glyph(b, bx, by, s, (b == B_INFO && show_info) || (b == B_FIT && zfit) ? C(ZC_ACCENT) : C(ZC_TEXT));
    }
}

/* ---- the info panel ---- */
static void draw_info(void)
{
    if (!infow)
        return;
    int x = W - infow, h = H - stath;
    zt_fill(win, x, 0, infow, h, C(ZC_WINDOW));
    zt_fill(win, x, 0, 1, h, C(ZC_BORDER));
    int y = 3 * U, lx = x + 3 * U, room = infow - 6 * U;
    unsigned bg = C(ZC_WINDOW);
    int n = (int)strlen(P.name);
    while (n > 0 && zt_textw(ZF_HEAD, P.name, n) > room) n--;
    zt_text(win, ZF_HEAD, lx, y, C(ZC_TEXT), (int)bg, P.name, n);
    y += zt_font[ZF_HEAD].height + 2 * U;
    if (!P.ok)
        return;
    char a[64], b[64];
    struct { const char *k; char *v; } rowv[9];
    char v[9][64];
    int nr = 0;
#define ROW(K, ...) do { snprintf(v[nr], 64, __VA_ARGS__); rowv[nr].k = K; rowv[nr].v = v[nr]; nr++; } while (0)
    ROW("Format", "%s", P.fmt);
    ROW("Mode", "%s", P.mode);
    ROW("Size", "%d x %d", P.fw, P.fh);
    if (P.aw != P.fw || P.ah != P.fh)
        ROW("Shown as", "%d x %d (square pixels)", P.aw, P.ah);
    fmt_size(a, sizeof a, P.fsize);
    ROW("File", "%s", a);
    struct zdt dt;
    zldate(P.mtime, &dt);
    snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", dt.year, dt.mon, dt.day, dt.hour, dt.min);
    ROW("Changed", "%s", b);
    ROW("Decoded", "%d x %d%s%s", P.bw, P.bh, P.shrink ? ", at 1/" : "",
        P.shrink == 1 ? "2" : P.shrink == 2 ? "4" : P.shrink == 3 ? "8" : "");
    if (P.done)
        ROW("In", "%u.%02u s", P.ms / 1000, P.ms % 1000 / 10);
    ROW("Picture", "%d of %d", cur + 1, nnames);
#undef ROW
    int kw = 0;
    for (int i = 0; i < nr; i++) {
        int w = zt_textw(ZF_SMALL, rowv[i].k, (int)strlen(rowv[i].k));
        if (w > kw) kw = w;
    }
    for (int i = 0; i < nr; i++) {
        zt_text(win, ZF_SMALL, lx, y, C(ZC_DIM), (int)bg, rowv[i].k, (int)strlen(rowv[i].k));
        int vx = lx + kw + 2 * U, vr = x + infow - 3 * U - vx;
        n = (int)strlen(rowv[i].v);
        while (n > 0 && zt_textw(ZF_UI, rowv[i].v, n) > vr) n--;
        zt_text(win, ZF_UI, vx, y + (zt_font[ZF_SMALL].baseline - zt_font[ZF_UI].baseline), C(ZC_TEXT), (int)bg,
                rowv[i].v, n);
        y += zt_font[ZF_UI].height + U;
    }
}
static int dirty;                       /* DR_*: drawn at the end of the pass */
#define DR_PIC 1
#define DR_STATUS 2
#define DR_INFO 4
#define DR_ALL 7
static struct zt_dmg xd;                /* (D70 29) exposed rectangles: drawn there only */
static void draw_exposed(int x, int y, int w, int h)
{
    if (x < pvx + pvw && y < pvy + pvh && x + w > pvx && y + h > pvy)
        draw_area(pvx, pvy, pvw, pvh);
    draw_status();
    draw_info();
}
static void draw_dirty(void)
{
    if (win < 0 || (!dirty && !xd.n))
        return;
    if (dirty & DR_PIC) draw_area(pvx, pvy, pvw, pvh);
    if (dirty & DR_STATUS) draw_status();
    if (dirty & DR_INFO) draw_info();
    dirty = 0;
    zt_dmg_draw(win, &xd, draw_exposed);
}
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    dirty |= DR_STATUS;
    if (verbose)
        dprintf(1, "zenith-view: say %s\n", msg);
}

/* ---- where the picture is ---- */
/* the shown size that fits the area: made smaller only, by the decoders' own rule (imgdec.c), so the picture
 * decoded for it is shown pixel for pixel */
static void fit_now(void)
{
    int aw = RW(), ah = RH(), w = aw, h = ah;
    if (w > pvw || h > pvh) {
        if ((u32)aw * (u32)pvh > (u32)ah * (u32)pvw) {
            w = pvw;
            h = (int)(((u32)ah * (u32)pvw + (u32)aw / 2) / (u32)aw);
        } else {
            h = pvh;
            w = (int)(((u32)aw * (u32)pvh + (u32)ah / 2) / (u32)ah);
        }
    }
    shw = w < 1 ? 1 : w;
    shh = h < 1 ? 1 : h;
}
static void place(void)
{
    int DW = DWs(), DH = DHs();
    if (DW <= pvw) ox = pvx + (pvw - DW) / 2;
    else {
        if (ox > pvx) ox = pvx;
        if (ox < pvx + pvw - DW) ox = pvx + pvw - DW;
    }
    if (DH <= pvh) oy = pvy + (pvh - DH) / 2;
    else {
        if (oy > pvy) oy = pvy;
        if (oy < pvy + pvh - DH) oy = pvy + pvh - DH;
    }
}
/* the zoom set, the point px, py of the area kept where it is */
static void set_zoom(int z, int px, int py)
{
    if (!P.ok)
        return;
    if (z != -1 && z < 8) z = 8;
    if (z > 8 * 1024) z = 8 * 1024;
    int DW = DWs(), DH = DHs();
    int fx = (px - ox) * 4096 / DW, fy = (py - oy) * 4096 / DH;    /* (the point in the picture, in 1/4096) */
    if (z == -1)
        fit_now();
    else {
        int most = (int)(4096u * 1024u / TILEW * (u32)BW() / (u32)RW());   /* (the base's tiles at most 4096) */
        if (z > most)
            z = most;
        shw = (int)((u32)RW() * (u32)z / 1024u);
        shh = (int)((u32)RH() * (u32)z / 1024u);
        if (shw < 1) shw = 1;
        if (shh < 1) shh = 1;
        if (shw > 32000) shw = 32000;
        if (shh > 32000) shh = 32000;
    }
    ox = px - fx * DWs() / 4096;
    oy = py - fy * DHs() / 4096;
    place();
    dirty |= DR_PIC | DR_STATUS | DR_INFO;
    idle_since = sys_ticks();
}
static void pan_to(int nx, int ny)
{
    int ox0 = ox, oy0 = oy;
    ox = nx;
    oy = ny;
    place();
    int dx = ox - ox0, dy = oy - oy0;
    if (!dx && !dy)
        return;
    if ((dirty & DR_PIC) || dx >= pvw || -dx >= pvw || dy >= pvh || -dy >= pvh) {
        dirty |= DR_PIC;
        return;
    }
    /* what stays on the screen moved by the server; only the strips that came into view drawn */
    int sx = pvx + (dx < 0 ? -dx : 0), sy = pvy + (dy < 0 ? -dy : 0), w = pvw - (dx < 0 ? -dx : dx),
        h = pvh - (dy < 0 ? -dy : dy);
    dpy_clip(win, pvx, pvy, pvw, pvh);
    dpy_copy(win, sx, sy, w, h, sx + dx, sy + dy);
    dpy_clip(win, 0, 0, 0, 0);
    if (dx > 0) draw_area(pvx, pvy, dx, pvh);
    if (dx < 0) draw_area(pvx + pvw + dx, pvy, -dx, pvh);
    if (dy > 0) draw_area(pvx, pvy, pvw, dy);
    if (dy < 0) draw_area(pvx, pvy + pvh + dy, pvw, -dy);
    idle_since = sys_ticks();
}

/* ---- the tiles made as the rows come ---- */
static int add_tile(struct tile **t, int *nt, int *capt, u32 *bytes, int x, int y, int w, int h, const unsigned *px)
{
    if (*nt == *capt) {
        int nc = *capt ? *capt * 2 : 32;
        struct tile *n = realloc(*t, (u32)nc * sizeof *n);
        if (!n)
            return -ENOMEM;
        *t = n;
        *capt = nc;
    }
    int id = dpy_image_argb(w, h, px);
    if (id <= 0)
        return id < 0 ? id : -ENOSPC;
    struct tile *q = &(*t)[(*nt)++];
    q->id = (u16)id;
    q->x = (short)x; q->y = (short)y; q->w = (short)w; q->h = (short)h;
    *bytes += (u32)w * (u32)h * 4;
    return 0;
}
/* the strip of n rows (sy0 ..) of a picture bw x bh made into tiles in the rotated picture; -> 0, -errno */
static int strip_tiles(const u8 *strip, int sy0, int n, int bw, int bh, unsigned *tb, struct tile **t, int *nt,
                       int *capt, u32 *bytes)
{
    const unsigned *s = (const unsigned *)strip;
    for (int x = 0; x < bw; x += TILEW) {
        int tw = bw - x < TILEW ? bw - x : TILEW, r;
        switch (rot & 3) {
        default:
            if (tw == bw) {
                r = add_tile(t, nt, capt, bytes, x, sy0, tw, n, s);
                break;
            }
            for (int k = 0; k < n; k++)
                memcpy(tb + k * tw, s + (u32)k * (u32)bw + (u32)x, (u32)tw * 4);
            r = add_tile(t, nt, capt, bytes, x, sy0, tw, n, tb);
            break;
        case 2:                         /* upside down: both ways reversed */
            for (int k = 0; k < n; k++) {
                const unsigned *src = s + (u32)(n - 1 - k) * (u32)bw + (u32)x;
                unsigned *d = tb + k * tw;
                for (int c = 0; c < tw; c++) d[c] = src[tw - 1 - c];
            }
            r = add_tile(t, nt, capt, bytes, bw - x - tw, bh - sy0 - n, tw, n, tb);
            break;
        case 1:                         /* a quarter right: source row k is column n - 1 - k, x is down */
            for (int sx = 0; sx < tw; sx++)
                for (int k = 0; k < n; k++)
                    tb[sx * n + (n - 1 - k)] = s[(u32)k * (u32)bw + (u32)(x + sx)];
            r = add_tile(t, nt, capt, bytes, bh - sy0 - n, x, n, tw, tb);
            break;
        case 3:                         /* a quarter left: source row k is column k, x is up */
            for (int sx = 0; sx < tw; sx++)
                for (int k = 0; k < n; k++)
                    tb[(tw - 1 - sx) * n + k] = s[(u32)k * (u32)bw + (u32)(x + sx)];
            r = add_tile(t, nt, capt, bytes, sy0, bw - x - tw, n, tw, tb);
            break;
        }
        if (r < 0)
            return r;
    }
    return 0;
}

static int fresh;                       /* (D73: the picture's first header to come) */
static void load_head(struct imgload *l)
{
    P.ok = 1;
    P.aw = l->aw; P.ah = l->ah; P.fw = l->fw; P.fh = l->fh;
    P.bw = l->w; P.bh = l->h;
    P.shrink = l->shrink;
    P.flags = (unsigned)l->flags;
    memcpy(P.fmt, l->fmt, sizeof P.fmt);
    memcpy(P.mode, l->mode, sizeof P.mode);
    P.strip = malloc((u32)P.bw * 4 * STRIP);
    P.tbuf = malloc((u32)(P.bw < TILEW ? P.bw : TILEW) * 4 * STRIP);
    if (!P.strip || !P.tbuf) {          /* (no room for the strips: the rows not taken, decoded again smaller) */
        free(P.strip);
        free(P.tbuf);
        P.strip = 0;
        P.tbuf = 0;
        P.oom = -ENOMEM;
    }
    P.sy0 = P.sn = 0;
    int first = fresh;
    fresh = 0;
    if (zfit && first && !strcmp(P.fmt, "PNG") && P.aw == dpy_w && P.ah == dpy_h && !rot &&
        (P.aw > pvw || P.ah > pvh)) {   /* D73: a screenshot of this screen (a PNG of its very size): at 100 % from
                                         * its top left, text as it was, not fitted; Fit (w) as for any picture */
        zfit = 0;
        shw = P.aw;
        shh = P.ah;
        ox = pvx;
        oy = pvy;
        idle_since = sys_ticks();
        if (verbose)
            dprintf(1, "zenith-view: a screenshot of this screen: at 100 %%\n");
    } else if (zfit)
        fit_now();
    place();
    dirty |= DR_ALL;
    if (verbose)
        dprintf(1, "zenith-view: %s %s %dx%d (%dx%d square), %s, decoded at %dx%d (shrink %d)\n", P.name, P.fmt,
                P.fw, P.fh, P.aw, P.ah, P.mode, P.bw, P.bh, P.shrink);
}
static void flush_strip(void)
{
    if (!P.sn || !P.strip || !P.tbuf) {
        P.sn = 0;
        return;
    }
    int nt0 = P.nt;
    int r = strip_tiles(P.strip, P.sy0, P.sn, P.bw, P.bh, P.tbuf, &P.t, &P.nt, &P.capt, &P.bytes);
    if (r < 0)
        P.oom = r;
    P.sy0 += P.sn;
    P.sn = 0;
    if (!(dirty & DR_PIC) && win >= 0) {     /* the new tiles drawn at once (the picture appears as it decodes) */
        int DW = DWs(), DH = DHs();
        dpy_clip(win, pvx, pvy, pvw, pvh);
        for (int i = nt0; i < P.nt; i++)
            draw_tile(&P.t[i], BW(), BH(), ox, oy, DW, DH);
        dpy_clip(win, 0, 0, 0, 0);
    }
}
static void load_row(struct imgload *l, int y, const u8 *argb)
{
    (void)y;
    if (!P.strip)
        return;
    memcpy(P.strip + (u32)P.sn * (u32)P.bw * 4, argb, (u32)l->w * 4);
    P.rows++;
    if (++P.sn == STRIP)
        flush_strip();
}
static void base_free(void)
{
    tiles_free(P.t, &P.nt);
    P.bytes = 0;
}
static void detail_drop(void)
{
    if (D.loading)
        imgl_stop(&D.L);
    D.loading = 0;
    tiles_free(D.t, &D.nt);
    D.ok = 0;
    D.bytes = 0;
    free(D.strip);
    D.strip = 0;
}
/* the decoder started for the base at the size wanted */
static void base_start(int bw, int bh)
{
    if (P.loading)
        imgl_stop(&P.L);
    free(P.strip);
    free(P.tbuf);
    P.strip = 0;
    P.tbuf = 0;
    P.loading = 1;
    P.rows = 0;
    P.done = 0;
    P.part = 0;
    P.oom = 0;
    P.why[0] = 0;
    P.t0 = sys_hrtime();
    want_bw = bw;
    want_bh = bh;
    P.L.head = load_head;
    P.L.row = load_row;
    P.L.maxpx = budget() / 4;           /* (the first decode, its size not known yet: the room decides with the area) */
    P.L.quick = !smooth;
    if (imgl_start(&P.L, P.path, P.ok ? IMGL_EXACT : IMGL_FIT, bw, bh, 0, 0, 0, 0) < 0) {
        snprintf(P.why, sizeof P.why, "%s", P.L.why);
        P.loading = 0;
    }
    dirty |= DR_STATUS;
}
/* D73: the largest decode worth having for a shown size sw x sh (not rotated): the picture's own, or the shown size
 * itself when it is made larger by a step that is not whole (the decoder's linear: smooth, where the server's
 * nearest stretch would make uneven pixels); a whole step stays the server's (crisp pixels) */
static void most_useful(int sw, int sh, int *mw, int *mh)
{
    *mw = P.aw;
    *mh = P.ah;
    if (smooth && P.aw > 0 && P.ah > 0 && sw > P.aw && sh > P.ah && (sw % P.aw || sh % P.ah) &&
        sw <= IMG_MAXOUT && sh <= IMG_MAXOUT) {
        *mw = sw;
        *mh = sh;
    }
}
/* the size the base is best at for the zoom now: the shown size, at most the most useful (the picture's own, D73:
 * more when made larger smoothly) and the room's */
static void base_wanted(int *bw, int *bh)
{
    int sw = rot & 1 ? DHs() : DWs(), sh = rot & 1 ? DWs() : DHs();
    if (!P.ok) {                        /* (not known yet: the area's size; the room is the decoder's -m) */
        *bw = rot & 1 ? pvh : pvw;
        *bh = rot & 1 ? pvw : pvh;
        return;
    }
    if (P.ok && (sw > P.aw || sh > P.ah)) {
        int mw, mh;
        most_useful(sw, sh, &mw, &mh);
        if (sw > mw || sh > mh) {
            sw = mw;
            sh = mh;
        }
    }
    u32 room = budget(), view = (u32)(pvw + 4) * (u32)(pvh + 4) * 4;
    if ((u32)sw * (u32)sh * 4 > room && view + (64u << 10) <= room)
        room -= view;                   /* (the whole does not fit at this size: the view's room kept for the detail,
                                         * the base what is left, small: shown only past the detail's edge) */
    while (sw > 1 && sh > 1 && (u32)sw * (u32)sh * 4 > room) {
        sw = sw * 7 / 8;
        sh = sh * 7 / 8;
    }
    if (sw > IMG_MAXOUT) sw = IMG_MAXOUT;
    if (sh > IMG_MAXOUT) sh = IMG_MAXOUT;
    *bw = sw < 1 ? 1 : sw;
    *bh = sh < 1 ? 1 : sh;
}

static void open_pic(int i)
{
    if (i < 0 || i >= nnames)
        return;
    cur = i;
    detail_drop();
    if (P.loading)
        imgl_stop(&P.L);
    P.loading = 0;
    base_free();
    free(P.strip);
    free(P.tbuf);
    P.strip = 0;
    P.tbuf = 0;
    P.ok = 0;
    P.flags = 0;
    msg[0] = 0;
    snprintf(P.path, sizeof P.path, "%s/%s", strcmp(dir, "/") ? dir : "", names[i]);
    snprintf(P.name, sizeof P.name, "%s", names[i]);
    struct ustat st;
    P.fsize = P.mtime = 0;
    if (sys_stat(P.path, &st) == 0) {
        P.fsize = st.size;
        P.mtime = st.mtime;
    }
    rot = 0;
    zfit = 1;
    fresh = 1;
    P.tries = 0;
    sharp_w = 0;
    budget_new();
    int bw, bh;
    base_wanted(&bw, &bh);
    base_start(bw, bh);
    char t[DPY_TITLE];
    snprintf(t, sizeof t, "%s", names[i]);
    dpy_title(win, t);
    dirty = DR_ALL;
    if (slide)
        slide_at = 0;
}
static void step_pic(int d)
{
    if (!nnames)
        return;
    int i = cur + d;
    if (i < 0) i = nnames - 1;
    if (i >= nnames) i = 0;
    open_pic(i);
}

/* the decoders' progress, and what follows when idle */
static u32 status_at;
static void poll_loads(void)
{
    if (P.loading) {
        int r = P.oom ? -1 : imgl_step(&P.L);   /* (a tile refused: the rest is not wanted) */
        if (r) {
            flush_strip();
            P.loading = 0;
            P.done = r > 0 || P.L.y > 0;
            idle_since = sys_ticks();   /* (the loop awake for idle_work: turned while fitted, a sharper base is due) */
            P.part = r <= 0 || P.oom;          /* (rows missing: the backdrop under the picture stays) */
            P.ms = (sys_hrtime() - P.t0) / 709u;
            if (r < 0)
                snprintf(P.why, sizeof P.why, "%s", P.L.why);
            if (P.oom && P.tries < 3 && P.bw > 16 && P.bh > 16) {
                /* the server or the memory had no room: everything given back, decoded again at half the size */
                imgl_stop(&P.L);
                if (verbose)
                    dprintf(1, "zenith-view: no room for %dx%d (%s): half the size\n", P.bw, P.bh,
                            zstrerror(P.oom) ? zstrerror(P.oom) : "?");
                detail_drop();
                base_free();
                int tries = P.tries + 1, bw = P.bw / 2, bh = P.bh / 2, bw2, bh2;
                room_all = (u32)P.bw * (u32)P.bh * 3;      /* (three quarters of what was refused: the room found) */
                base_wanted(&bw2, &bh2);        /* (D73: at 100 % and more the view's room kept for the detail) */
                if (bw2 < bw && bh2 < bh) {
                    bw = bw2;
                    bh = bh2;
                }
                base_start(bw, bh);
                P.tries = tries;
                return;
            }
            if (P.oom && !P.why[0])
                snprintf(P.why, sizeof P.why, "the display server has no room for it (%s)",
                         zstrerror(P.oom) ? zstrerror(P.oom) : "");
            imgl_stop(&P.L);
            free(P.strip);
            free(P.tbuf);
            P.strip = 0;
            P.tbuf = 0;
            if (verbose)
                dprintf(1, "zenith-view: %s %s in %u ms, %d tiles, %u KB in the server%s%s\n", P.name,
                        r > 0 ? "decoded" : "stopped", P.ms, P.nt, P.bytes / 1024, P.why[0] ? ": " : "", P.why);
            struct dpyinfo in;
            if (verbose && dpy_info(win, &in) == 0)
                dprintf(1, "zenith-view: shown at %d,%d %dx%d of a %dx%d base (screen), rotated %d, area %d,%d %dx%d\n",
                        in.ix + ox, in.iy + oy, shw, shh, P.bw, P.bh, rot * 90, in.ix + pvx, in.iy + pvy, pvw, pvh);
            dirty |= DR_PIC | DR_STATUS | DR_INFO;
            if (slide)
                slide_at = sys_ticks() + (u32)slide_secs * 100;
        } else if (P.ok && sys_ticks() - status_at >= 50) {
            status_at = sys_ticks();        /* (the progress drawn twice a second, not at every piece) */
            dirty |= DR_STATUS;
        }
    }
    if (D.loading) {
        int r = D.oom ? -1 : imgl_step(&D.L);
        if (r) {
            if (D.sn && D.strip && dtb)
                strip_tiles(D.strip, D.sy0, D.sn, D.w, D.h, dtb, &D.t, &D.nt, &D.capt, &D.bytes);
            D.loading = 0;
            D.ok = r > 0;
            if (!D.ok) {                /* (never asked again: a failed detail would be decoded again each pass) */
                dfail[0] = D.dw, dfail[1] = D.dh, dfail[2] = D.x0, dfail[3] = D.y0;
                if (D.oom)
                    room_all = P.bytes + D.bytes;   /* (what the server held: no more asked of it) */
                if (verbose)
                    dprintf(1, "zenith-view: detail given up (%s)\n", D.oom ? "no room in the server" : D.L.why);
                tiles_free(D.t, &D.nt);
                D.bytes = 0;
            }
            imgl_stop(&D.L);
            free(D.strip);
            D.strip = 0;
            dirty |= DR_PIC;
            int dx, dy, dw, dh, b2, h2;
            struct dpyinfo in;
            if (verbose && detail_rect(&dx, &dy, &dw, &dh, &b2, &h2) && dpy_info(win, &in) == 0)
                dprintf(1, "zenith-view: detail %d,%d %dx%d of %dx%d: %d tiles, shown at %d,%d %dx%d (screen)\n", D.x0,
                        D.y0, D.w, D.h, D.dw, D.dh, D.nt, in.ix + dx, in.iy + dy, dw, dh);
        }
    }
}

static void d_head(struct imgload *l) { (void)l; }
static void d_row(struct imgload *l, int y, const u8 *argb)
{
    (void)y;
    if (!D.strip)
        return;
    memcpy(D.strip + (u32)D.sn * (u32)D.w * 4, argb, (u32)l->w * 4);
    if (++D.sn == STRIP) {
        if (dtb && strip_tiles(D.strip, D.sy0, D.sn, D.w, D.h, dtb, &D.t, &D.nt, &D.capt, &D.bytes) < 0)
            D.oom = 1;                  /* (a tile refused: this detail given up, the room found remembered) */
        D.sy0 += D.sn;
        D.sn = 0;
    }
}
/* when idle: a sharper base, or a detail of the part on view */
static void idle_work(void)
{
    if (!P.ok || P.loading || D.loading || !P.done || sys_ticks() - idle_since < 40)
        return;
    int bw, bh;
    base_wanted(&bw, &bh);
    /* 1. the base clearly not the best for the shown size (5 % either way): decoded again at that size, once for
     * a shown size (the room may give a little less than asked) */
    int better = bw * 20 > P.bw * 21 || (smooth ? bw * 20 < P.bw * 19 : bw * 2 < P.bw);   /* (quick: up to twice) */
    {
        u32 zw0 = (u32)(rot & 1 ? DHs() : DWs()), zh0 = (u32)(rot & 1 ? DWs() : DHs());
        int mw, mh;
        most_useful((int)zw0, (int)zh0, &mw, &mh);
        if (zw0 > (u32)mw) zw0 = (u32)mw, zh0 = (u32)mh;
        u32 view = (u32)(pvw + 4) * (u32)(pvh + 4) * 4;
        if (zw0 * zh0 * 4 > budget() && (budget() <= view || P.bytes + view <= budget()))
            better = 0;                 /* (larger than the room: the detail shows the view; the base stays while it
                                         * leaves the detail its room) */
        if (bw < P.bw && zw0 > (u32)bw)
            better = 0;                 /* (D73: the room, not the zoom, makes the wanted base smaller: a smaller one
                                         * would only look worse; the detail shows the view sharp) */
    }
    if (better && (sharp_w != shw || sharp_h != shh || sharp_r != rot)) {
        sharp_w = shw;
        sharp_h = shh;
        sharp_r = rot;
        detail_drop();
        if (verbose)
            dprintf(1, "zenith-view: sharper: %dx%d for %dx%d shown\n", bw, bh, DWs(), DHs());
        base_free();
        base_start(bw, bh);
        dirty |= DR_PIC;
        return;
    }
    /* 2. shown larger than the base can be (the room's limit) and the picture has more: the part on view
     * decoded at the shown size (at most the picture's own), a margin of a pixel round it */
    int DWr = DWs(), DHr = DHs(), zw = rot & 1 ? DHr : DWr, zh = rot & 1 ? DWr : DHr, uw, uh;
    most_useful(zw, zh, &uw, &uh);
    if (zw <= P.bw * 21 / 20 || P.bw >= uw) {
        idle_since = 0;                 /* (nothing to do: the loop's slow wake again) */
        return;
    }
    int sw = zw, sh = zh;
    if (sw > uw) { sw = uw; sh = uh; }
    if (sw > IMG_MAXOUT || sh > IMG_MAXOUT) {
        idle_since = 0;
        return;                         /* (a decoder gives at most 4096 a side: the base stretched) */
    }
    int vx0 = pvx - ox, vy0 = pvy - oy, vw = pvw, vh = pvh, x0, y0, w, h;
    switch (rot & 3) {                  /* the view in the picture shown, not rotated */
    default: x0 = vx0; y0 = vy0; w = vw; h = vh; break;
    case 1: x0 = vy0; y0 = DWr - vx0 - vw; w = vh; h = vw; break;
    case 2: x0 = DWr - vx0 - vw; y0 = DHr - vy0 - vh; w = vw; h = vh; break;
    case 3: x0 = DHr - vy0 - vh; y0 = vx0; w = vh; h = vw; break;
    }
    x0 = x0 * sw / zw - 1; y0 = y0 * sh / zh - 1;        /* (to the decode's size sw x sh) */
    w = w * sw / zw + 3; h = h * sh / zh + 3;
    if (x0 < 0) { w += x0; x0 = 0; }
    if (y0 < 0) { h += y0; y0 = 0; }
    if (x0 + w > sw) w = sw - x0;
    if (y0 + h > sh) h = sh - y0;
    if (w < 1 || h < 1)
        return;
    if (D.ok && D.dw == sw && D.dh == sh && x0 >= D.x0 && y0 >= D.y0 && x0 + w <= D.x0 + D.w && y0 + h <= D.y0 + D.h) {
        idle_since = 0;
        return;                         /* (the detail there covers the view) */
    }
    if (dfail[0] == sw && dfail[1] == sh && dfail[2] == x0 && dfail[3] == y0) {
        idle_since = 0;
        return;
    }
    u32 room = budget() > P.bytes ? budget() - P.bytes : 0, view = (u32)(pvw + 4) * (u32)(pvh + 4) * 4;
    if ((u32)w * (u32)h * 4 > room && view > room) {   /* (the view's room as base_wanted kept it) */
        idle_since = 0;
        return;                         /* (no room for the whole view: a part of it sharper would look wrong) */
    }
    detail_drop();
    if (!dtb && !(dtb = malloc(TILEW * 4 * STRIP)))
        return;
    D.dw = sw; D.dh = sh; D.x0 = x0; D.y0 = y0; D.w = w; D.h = h;
    if (!(D.strip = malloc((u32)w * 4 * STRIP)))
        return;
    D.sy0 = D.sn = 0;
    D.oom = 0;
    D.L.head = d_head;
    D.L.row = d_row;
    if (imgl_start(&D.L, P.path, IMGL_EXACT, sw, sh, x0, y0, w, h) == 0)
        D.loading = 1;
    idle_since = 0;
    if (verbose)
        dprintf(1, "zenith-view: detail %d,%d %dx%d of %dx%d asked\n", x0, y0, w, h, sw, sh);
}

/* ================================================================ keys and actions */
enum { A_NONE, A_NEXT, A_PREV, A_FIRST, A_LAST, A_IN, A_OUT, A_ACTUAL, A_FIT, A_LEFT, A_RIGHT, A_UP, A_DOWN,
       A_ROTR, A_ROTL, A_INFO, A_FULL, A_SLIDE, A_HELP, A_QUIT, A_CANCEL, A_N };
static const char *const actname[A_N] = {
    "none", "next", "prev", "first", "last", "zoom-in", "zoom-out", "actual", "fit", "left", "right", "up", "down",
    "rotate-right", "rotate-left", "info", "full", "slideshow", "help", "quit", "cancel" };
static const char defaults[] =
    "# zenith-view's keys (docs/man/zenith-view.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# left, right, up and down move a picture larger than the window; when it fits,\n"
    "# left and right go to the previous and next picture.\n[main]\n"
    "<Space> next\nn next\n<BS> prev\np prev\n<S-Left> first\n<S-Right> last\n"
    "+ zoom-in\n= zoom-in\n- zoom-out\n1 actual\nw fit\n0 fit\n"
    "<Left> left\nh left\n<Right> right\nl right\n<Up> up\nk up\n<Down> down\nj down\n"
    "r rotate-right\nR rotate-left\ni info\nf full\n<Return> full\ns slideshow\n"
    "? help\n<Help> help\n<F1> help\nq quit\n<C-c> quit\n<C-w> quit\n<Esc> cancel\n";
static struct kbind binds[64];
static struct keyset K = { actname, A_N, binds, 0, 64, "" };
static int prefix;
static struct zt_win *helpw;
static const char *help_item(struct zt_w *w, int i)
{
    (void)w;
    static char b[80];
    int k = 0;
    for (int j = 0; j < K.n; j++)
        if (K.b[j].act && k++ == i) {
            char n1[12], n2[12] = "";
            keys_name(K.b[j].k1, n1);
            if (K.b[j].k2) keys_name(K.b[j].k2, n2);
            snprintf(b, sizeof b, "%-10s%-4s %s", n1, n2, actname[K.b[j].act]);
            return b;
        }
    return "";
}
static void help_close(struct zt_win *z) { (void)z; if (helpw) zt_close(helpw); helpw = 0; }
static void help_key(struct zt_win *z, int k) { if (k == 27 || k == 'q') help_close(z); }
static void help(void)
{
    if (helpw)
        return;
    int n = 0;
    for (int j = 0; j < K.n; j++)
        n += K.b[j].act != 0;
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head("Keys"));
    zt_add(box, zt_label("~/.config/zenith-view/keys changes them. Esc closes this."))->flags |= ZWF_DIM | ZWF_SMALL;
    struct zt_w *l = zt_add(box, zt_list(n, help_item, 0));
    l->sh = (short)(10 * zt_th.row);
    helpw = zt_window("zenith-view keys", box, 0, 0);
    if (helpw) {
        helpw->close = help_close;
        helpw->key = help_key;
        helpw->focus = l;
    }
}

static void relayout(void)
{
    int ozf = zfit;
    layout();
    if (P.ok) {
        if (ozf)
            fit_now();
        place();
    }
    dirty = DR_ALL;
    idle_since = sys_ticks();
}
static void full_screen(void)
{
    full = !full;
    if (full) {
        fw0 = W;
        fh0 = H;
        dpy_resize(win, dpy_w, dpy_h);
    } else if (fw0 > 0)
        dpy_resize(win, fw0, fh0);
    relayout();
}
static void rotate(int d)
{
    if (!P.ok)
        return;
    rot = (rot + d) & 3;
    detail_drop();
    base_free();
    if (zfit)
        fit_now();
    place();
    int bw = P.bw, bh = P.bh;           /* (the same decode, its rows turned into the tiles) */
    base_start(bw, bh);
    dirty |= DR_ALL;
}
static int zoom_x = -1, zoom_y;         /* the wheel's place: zoomed about it (-1: the middle) */
static void act(int a)
{
    msg[0] = 0;
    if (verbose)
        dprintf(1, "zenith-view: act %s\n", actname[a]);
    int DW = P.ok ? DWs() : 0, DH = P.ok ? DHs() : 0, step = 8 * U;
    switch (a) {
    case A_NEXT: step_pic(1); break;
    case A_PREV: step_pic(-1); break;
    case A_FIRST: open_pic(0); break;
    case A_LAST: open_pic(nnames - 1); break;
    case A_IN: case A_OUT: {
        static const short steps[] = { 64, 96, 128, 192, 256, 384, 512, 683, 1024, 1536, 2048, 3072, 4096, 6144,
                                       8192 };
        int n = (int)(sizeof steps / sizeof *steps), z = zoom_of(), k;
        if (a == A_IN) { for (k = 0; k < n && steps[k] <= z; k++) ; z = k < n ? steps[k] : steps[n - 1]; }
        else { for (k = n - 1; k >= 0 && steps[k] >= z; k--) ; z = k >= 0 ? steps[k] : 32; }
        zfit = 0;
        set_zoom(z, zoom_x >= 0 ? zoom_x : pvx + pvw / 2, zoom_x >= 0 ? zoom_y : pvy + pvh / 2);
        break;
    }
    case A_ACTUAL: zfit = 0; set_zoom(1024, pvx + pvw / 2, pvy + pvh / 2); break;
    case A_FIT: zfit = 1; set_zoom(-1, pvx + pvw / 2, pvy + pvh / 2); break;
    case A_LEFT:
        if (DW > pvw) pan_to(ox + step, oy); else step_pic(-1);
        break;
    case A_RIGHT:
        if (DW > pvw) pan_to(ox - step, oy); else step_pic(1);
        break;
    case A_UP: if (DH > pvh) pan_to(ox, oy + step); break;
    case A_DOWN: if (DH > pvh) pan_to(ox, oy - step); break;
    case A_ROTR: rotate(1); break;
    case A_ROTL: rotate(3); break;
    case A_INFO: show_info = !show_info; relayout(); break;
    case A_FULL: full_screen(); break;
    case A_SLIDE:
        slide = !slide;
        slide_at = slide && !P.loading ? sys_ticks() + (u32)slide_secs * 100 : 0;
        say(slide ? "slideshow: a picture every %d s (s stops it)" : "slideshow stopped", slide_secs);
        break;
    case A_HELP: help(); break;
    case A_QUIT: quit = 1; break;
    case A_CANCEL:
        if (full) full_screen();
        else if (slide) act(A_SLIDE);
        else quit = 1;
        break;
    }
}
static void key(const struct dpyev *e)
{
    if (e->code & 0x80)
        return;
    int k = keys_code(e);
    if (keys_wheel(e)) {                /* (D135) closer and further, about the pointer */
        if (e->x >= pvx && e->x < pvx + pvw && e->y >= pvy && e->y < pvy + pvh) { zoom_x = e->x; zoom_y = e->y; }
        act(keys_wheel(e) < 0 ? A_IN : A_OUT);
        zoom_x = -1;
        return;
    }
    if (!k)
        return;
    const struct kbind *b;
    if (prefix) {
        b = keys_find(&K, prefix, k);
        prefix = 0;
    } else if (keys_prefix(&K, k)) {
        prefix = k;
        return;
    } else
        b = keys_find(&K, k, 0);
    if (b && b->act)
        act(b->act);
}

/* ---- the mouse ---- */
static int drag, dragx, dragy;
static int btn_at(int x, int y)
{
    if (!stath || y < H - stath + U || y >= H - U)
        return -1;
    for (int b = 0; b < B_N; b++)
        if (x >= btn_x(b) && x < btn_x(b) + btnw)
            return b;
    return -1;
}
static void click(const struct dpyev *e)
{
    int down = !(e->code & 0x80), x = e->x, y = e->y;
    if ((e->code & 0x7F) != 1)
        return;
    if (!down) {
        drag = 0;
        if (btn_down >= 0) {
            int b = btn_at(x, y);
            if (b == btn_down) {
                static const u8 map[B_N] = { A_PREV, A_NEXT, A_OUT, A_IN, A_FIT, A_ROTR, A_INFO };
                act(map[b]);
            }
            btn_down = -1;
            dirty |= DR_STATUS;
        }
        return;
    }
    int b = btn_at(x, y);
    if (b >= 0) {
        btn_down = b;
        dirty |= DR_STATUS;
        return;
    }
    if (x >= pvx && x < pvx + pvw && y >= pvy && y < pvy + pvh) {
        if (e->arg == 2) {              /* a double click: 100 % at that point, or back to fit */
            if (zfit || zoom_of() != 1024) { zfit = 0; set_zoom(1024, x, y); }
            else act(A_FIT);
            return;
        }
        drag = 1;
        dragx = x;
        dragy = y;
    }
}
static void motion(const struct dpyev *e)
{
    if (drag) {
        int dx = e->x - dragx, dy = e->y - dragy;
        dragx = e->x;
        dragy = e->y;
        if (P.ok && (DWs() > pvw || DHs() > pvh))
            pan_to(ox + dx, oy + dy);
        return;
    }
    int b = btn_at(e->x, e->y);
    if (b != btn_hot) {
        btn_hot = b;
        dirty |= DR_STATUS;
    }
}

/* ---- a drop: the first picture dropped is opened ---- */
static void open_path(const char *path);
static void drop_event(const struct dpyev *e)
{
    if (e->code != DROP_DROP)
        return;
    struct dpydnd q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    char *buf = malloc(DPY_DNDMAX + 1);
    if (!buf)
        return;
    q.data = (unsigned)buf;
    q.len = DPY_DNDMAX;
    int r = dpy_call(DPY_DND, DND_GET, e->arg, (unsigned)&q, 0);
    if (r >= 0 && !strcmp(q.type, DND_PATHS)) {
        buf[r] = 0;
        char *nl = strchr(buf, '\n');
        if (nl) *nl = 0;
        if (buf[0] == '/')
            open_path(buf);
    }
    free(buf);
}

static void menus(void)
{
    static const char m[] = "Picture\tNext\tPrevious\tFirst\tLast\tClose\n"
                            "View\tZoom in\tZoom out\tActual size\tFit\tFull screen\tInfo\n"
                            "Turn\tRight\tLeft\n"
                            "Slideshow\tStart or stop\n";
    dpy_menu(win, m, (int)sizeof m - 1);
}
static void menu_pick(int m, int item)
{
    static const u8 map[4][6] = { { A_NEXT, A_PREV, A_FIRST, A_LAST, A_QUIT },
                                  { A_IN, A_OUT, A_ACTUAL, A_FIT, A_FULL, A_INFO },
                                  { A_ROTR, A_ROTL },
                                  { A_SLIDE } };
    if (m >= 0 && m < 4 && item >= 0 && item < 6 && map[m][item])
        act(map[m][item]);
}

static int event(struct dpyev *e)
{
    if (e->win != (unsigned)win || win < 0)
        return 0;
    switch (e->type) {
    case EV_EXPOSE: zt_dmg_add(&xd, e->x, e->y, e->w, e->h); break;
    case EV_RESIZE: W = e->w; H = e->h; relayout(); break;
    case EV_FOCUS: active = e->arg; break;
    case EV_KEY: key(e); break;
    case EV_BUTTON: click(e); break;
    case EV_MOTION: motion(e); break;
    case EV_DROP: drop_event(e); break;
    case EV_CLOSE: quit = 1; break;
    case EV_MENU: menu_pick(e->code, e->arg & 0xFF); break;
    }
    return 1;
}
static void theme_changed(void) { relayout(); }
static void lost(void) { dirty = DR_ALL; }

static void settings(void)
{
    char p[ZPATH_MAX];
    const char *h = getenv("HOME");
    snprintf(p, sizeof p, "%s/.config/zenith-view/settings", h ? h : "");
    char *f = h ? zslurp(p, 4096, 0) : 0;
    for (char *l = f, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        while (*l == ' ' || *l == '\t') l++;
        if (!strncmp(l, "slideshow ", 10) && atoi(l + 10) >= 1 && atoi(l + 10) <= 3600)
            slide_secs = atoi(l + 10);
        else if (!strncmp(l, "smooth ", 7))
            smooth = !strcmp(l + 7, "yes") ? 1 : !strcmp(l + 7, "no") ? 0 : -1;
    }
    free(f);
}

static void open_path(const char *path)
{
    char real[ZPATH_MAX];
    if (zrealpath(path, real, sizeof real) < 0)
        snprintf(real, sizeof real, "%s", path);
    struct ustat st;
    if (sys_stat(real, &st) < 0) {
        say("%s: %s", path, zwhy("cannot open"));
        return;
    }
    const char *base = "";
    if ((st.mode & S_IFMT) == S_IFDIR)
        snprintf(dir, sizeof dir, "%s", real);
    else {
        char *s = strrchr(real, '/');
        base = s ? s + 1 : real;
        if (s && s != real) { *s = 0; snprintf(dir, sizeof dir, "%s", real); }
        else snprintf(dir, sizeof dir, "/");
    }
    folder_read(base);
    open_pic(cur >= 0 ? cur : 0);
    if (!nnames)
        say("%s: no pictures here", dir);
}

static const char USAGE[] = "usage: zenith-view [-v] [-s] [-at X Y] [-size W H] [PICTURE | FOLDER]\n"
                            "       zenith-view -K\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, start_slide = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-s")) start_slide = 1;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1)
        zusage(USAGE);
    const char *start = a < argc ? argv[a] : ".";
    t_start = sys_hrtime();
    int r = zt_open("zenith-view");
    if (r < 0) {
        dprintf(2, "zenith-view: the display server: %s\n", zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    if (!zt_rgb || !(zt_caps.flags & DPYCAP_ALPHA)) {     /* the classic desktop: show draws there */
        zt_end();
        char *av[] = { "/bin/show", (char *)start, 0 };
        dprintf(2, "zenith-view: the classic desktop has no colour pictures in windows: show opens it\n");
        int pid = sys_spawn(av[0], av, 0);
        return pid < 0 ? 1 : 0;
    }
    if (keys_load(&K, defaults, sizeof defaults - 1, "zenith-view") && verbose)
        dprintf(1, "zenith-view: wrote ~/.config/zenith-view/keys\n");
    if (K.bad[0])
        dprintf(2, "zenith-view: keys: %s\n", K.bad);
    settings();
    if (smooth < 0)
        smooth = zt_cpu_fast();
    W = ww > 0 ? ww : dpy_w >= 800 ? dpy_w * 3 / 4 : dpy_w - 16;
    H = wh > 0 ? wh : dpy_h >= 600 ? dpy_h * 3 / 4 : dpy_h - 48;
    win = dpy_window(WK_NORMAL, "Pictures", ax, ay, W, H, WF_DROP | WF_MOTION);
    if (win < 0) {
        dprintf(2, "zenith-view: the window: %s\n", zstrerror(win) ? zstrerror(win) : "refused");
        return 1;
    }
    struct dpyinfo in;
    if (dpy_info(win, &in) == 0) {
        W = in.w;
        H = in.h;
    }
    zt_event_hook = event;
    zt_theme_hook = theme_changed;
    zt_lost_hook = lost;
    layout();
    menus();
    open_path(start);
    draw_dirty();
    dpy_flush();
    if (verbose && dpy_info(win, &in) == 0)
        dprintf(1, "zenith-view: window %d at %d,%d inside %dx%d, picture area %dx%d, shown in %u ms\n", win, in.ix,
                in.iy, W, H, pvw, pvh, (sys_hrtime() - t_start) / 709u);
    if (start_slide)
        act(A_SLIDE);
    while (!quit) {
        int busy = P.loading || D.loading;
        if (busy) {                     /* the decoder's pipe and the display's events both wake us */
            struct pollfd pf[2] = { { dpy_port(), POLLPORT | POLLRDBAND, 0 },
                                    { P.loading ? P.L.fd : D.L.fd, POLLIN, 0 } };
            sys_evwait(pf, 2, 10);
            if (zt_step(0) < 0)
                break;
        } else if (zt_step(slide || idle_since ? 10 : -1) < 0)     /* (nothing due: asleep until an event) */
            break;
        poll_loads();
        if (!busy)
            idle_work();
        if (slide && slide_at && !P.loading && sys_ticks() >= slide_at && !helpw) {
            slide_at = 0;
            step_pic(1);
        }
        draw_dirty();
        dpy_flush();
    }
    detail_drop();
    if (P.loading)
        imgl_stop(&P.L);
    base_free();
    zt_end();
    return 0;
}
