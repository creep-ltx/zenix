// SPDX-License-Identifier: GPL-2.0-only
/* zenproof: Zenith's first visible proof (DESIGN D70 stages 2-3, docs/d70-zenith.md 18-19): a client of the display
 * server's Zenith build that draws a scene from a file in RGB (fills, gradients, rounded rectangles, PNG pictures with
 * alpha, smooth text) as the window manager's desktop window, then dumps the card's pixels for a model to check
 * (tools/zenscene.py, tools/zenith-test.sh). Not a command of the system: the test copies it onto its image.
 *
 *   zenproof [-fb WxHxB] SCENE
 *
 * -fb: a pretend graphics card, as dpytest -fb (its record written before the connection; the server makes the card).
 * SCENE: one command a line ('#' comments). Drawing commands are kept and drawn again on EV_EXPOSE:
 *   font N NAME SIZE smooth|sharp      slot N (1-7) a font of the server's table (slot 0: the 8 x 8)
 *   fill X Y W H AARRGGBB              O_RFILL
 *   grad X Y W H AARRGGBB AARRGGBB     a fill a line, top to bottom, each gun from the first to the second
 *   rrect X Y W H R AARRGGBB           a rounded rectangle: fills and four corner pictures (4 x 4 samples a pixel)
 *   text N X Y AARRGGBB AARRGGBB ATTR STRING...   O_RTEXT in slot N's font, fg, bg (A 0: none)
 *   png I PATH                         picture slot I (0-15) from a PNG file (display/img/png.c), premultiplied
 *   img I X Y ALPHA                    O_RIMAGE of picture I
 * and, run in turn: caps, mouse (the pointer's place), wait TICKS, bench K, pbench K (pixels a second), dump PATH (the card's bytes, its rows
 * one after the other), quit. Each answers a line "zenproof: ..." on its standard output. */
#include "libz.h"
#include "../display.h"
#include "../../kernel/hwinfo.h"
#include "png.h"
typedef unsigned char u8;
typedef unsigned short u16;

static void say(const char *fmt, ...)
{
    char b[200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    sys_write(1, b, (u32)n);
}

/* the pretend card (dpytest -fb's) */
static struct hwfb *fbrec;
static int fb_make(const char *spec)
{
    char *e;
    u32 w = (u32)strtol(spec, &e, 10), h = *e == 'x' ? (u32)strtol(e + 1, &e, 10) : 0,
        b = *e == 'x' ? (u32)strtol(e + 1, &e, 10) : 0;
    struct hwinfo *hw = (struct hwinfo *)HWINFO_ADDR;
    if (*e || w < 320 || w > 2048 || h < 200 || h > 2048 || b < 2 || b > 4 || sys_getuid() != 0 ||
        hw->magic != HWINFO_MAGIC) {
        dprintf(2, "zenproof: -fb %s: WxHxB (root's, on a machine whose boot left its hardware table)\n", spec);
        return -1;
    }
    fbrec = &hw->fb;
    fbrec->magic = 0;
    fbrec->base = 0;
    fbrec->width = (u16)w;
    fbrec->height = (u16)h;
    fbrec->bpr = w * b;
    fbrec->bpp = (u8)b;
    fbrec->format = b == 2 ? 10 : b == 3 ? 2 : 6;  /* Picasso96's R5G6B5, R8G8B8, A8R8G8B8 */
    fbrec->flags = HWFB_TEST;
    fbrec->hvs = fbrec->dl_rtg = fbrec->dl_chip = 0;
    fbrec->magic = HWFB_MAGIC;
    return 0;
}

static int win, W, H;
static struct dpyfont fonts[8];
static int fonton[8];
static struct { int id, w, h; } pics[16];

static unsigned mul(unsigned a, unsigned b) { unsigned t = a * b + 128; return (t + (t >> 8)) >> 8; }
static unsigned premul(unsigned argb, unsigned a)
{
    return a << 24 | mul(argb >> 16 & 255, a) << 16 | mul(argb >> 8 & 255, a) << 8 | mul(argb & 255, a);
}
static unsigned hex(const char *s) { return (unsigned)strtoul(s, 0, 16); }

/* the corner of quadrant q (0 top left, 1 top right, 2 bottom left, 3 bottom right) of radius r in colour argb: a
 * picture of r x r, each pixel's alpha the share of its 16 samples inside the circle (tools/zenscene.py: the same) */
static int corner(int r, unsigned argb, int q)
{
    unsigned *p = malloc((u32)(r * r) * 4);
    if (!p)
        return -ENOMEM;
    int cx = q & 1 ? 0 : 8 * r, cy = q & 2 ? 0 : 8 * r;
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++) {
            int n = 0;
            for (int t = 0; t < 4; t++)
                for (int s = 0; s < 4; s++) {
                    int X = 8 * i + 2 * s + 1 - cx, Y = 8 * j + 2 * t + 1 - cy;
                    n += X * X + Y * Y <= 64 * r * r;
                }
            p[j * r + i] = premul(argb, ((argb >> 24) * (unsigned)n + 8) / 16);
        }
    int id = dpy_image_argb(r, r, p);
    free(p);
    return id;
}

/* one drawing command (a line, split into words in place; the text's string the rest of the line) */
static int draw(char *line)
{
    char *w[12], *p = line;
    int n = 0;
    while (*p && n < 12) {
        while (*p == ' ') p++;
        if (!*p) break;
        w[n++] = p;
        if (n == 8 && !strcmp(w[0], "text")) break;     /* the rest is the string */
        while (*p && *p != ' ') p++;
        if (*p) *p++ = 0;
    }
    if (!n || w[0][0] == '#')
        return 0;
    if (!strcmp(w[0], "fill") && n >= 6) {
        dpy_rfill(win, atoi(w[1]), atoi(w[2]), atoi(w[3]), atoi(w[4]), hex(w[5]));
    } else if (!strcmp(w[0], "grad") && n >= 7) {
        int x = atoi(w[1]), y = atoi(w[2]), ww = atoi(w[3]), hh = atoi(w[4]);
        unsigned a = hex(w[5]), b = hex(w[6]);
        for (int j = 0; j < hh; j++) {
            unsigned c = 0;
            for (int k = 0; k < 32; k += 8) {
                int ca = (int)(a >> k & 255), cb = (int)(b >> k & 255), d = hh > 1 ? hh - 1 : 1;
                c |= (unsigned)((ca * (d - j) + cb * j + d / 2) / d) << k;
            }
            dpy_rfill(win, x, y + j, ww, 1, c);
        }
    } else if (!strcmp(w[0], "rrect") && n >= 7) {
        int x = atoi(w[1]), y = atoi(w[2]), ww = atoi(w[3]), hh = atoi(w[4]), r = atoi(w[5]);
        unsigned c = hex(w[6]);
        int id[4];
        for (int q = 0; q < 4; q++)
            id[q] = corner(r, c, q);
        for (int q = 0; q < 4; q++)
            if (id[q] > 0)
                dpy_rimage(win, id[q], 0, 0, r, r, q & 1 ? x + ww - r : x, q & 2 ? y + hh - r : y, 255);
        dpy_rfill(win, x + r, y, ww - 2 * r, r, c);
        dpy_rfill(win, x, y + r, ww, hh - 2 * r, c);
        dpy_rfill(win, x + r, y + hh - r, ww - 2 * r, r, c);
        dpy_flush();
        for (int q = 0; q < 4; q++)
            if (id[q] > 0)
                dpy_image_free(id[q]);
    } else if (!strcmp(w[0], "text") && n >= 8) {
        int f = atoi(w[1]) & 7;
        dpy_rtext(win, fonton[f] ? &fonts[f] : 0, atoi(w[2]), atoi(w[3]), hex(w[4]), hex(w[5]), atoi(w[6]), w[7],
                  (int)strlen(w[7]));
    } else if (!strcmp(w[0], "img") && n >= 5) {
        int i = atoi(w[1]) & 15;
        if (pics[i].id > 0)
            dpy_rimage(win, pics[i].id, 0, 0, pics[i].w, pics[i].h, atoi(w[2]), atoi(w[3]), atoi(w[4]));
    } else
        return -1;
    return 1;
}

static char *scene;
static u32 scenelen;
static void redraw(void)
{
    char line[512];
    for (u32 i = 0; i < scenelen;) {
        u32 k = 0;
        while (i < scenelen && scene[i] != '\n') {
            if (k < sizeof line - 1) line[k++] = scene[i];
            i++;
        }
        i++;
        line[k] = 0;
        if (k && strncmp(line, "font", 4) && strncmp(line, "png", 3))
            draw(line);                 /* (meta commands are refused by draw: nothing done) */
    }
    dpy_flush();
}
static void events(int ticks)
{
    struct dpyev e;
    int again = 0;
    while (dpy_next(&e, ticks) > 0) {
        if (e.type == EV_WM_NEW)
            dpy_call(DPY_WM_SHOW, e.win, 0, 0, 0);
        else if (e.type == EV_EXPOSE || e.type == EV_SCREEN)
            again = 1;
        ticks = 2;
    }
    if (again)
        redraw();
}

static void *al(unsigned n) { return malloc(n); }
static void png_load(int i, const char *path)
{
    u32 n;
    u8 *f = (u8 *)zslurp(path, 4u << 20, &n);
    struct png pg;
    const char *why = f ? png_decode(f, n, &pg, al, free) : zwhy("cannot be read");
    free(f);
    if (why) {
        say("zenproof: png %s: %s\n", path, why);
        return;
    }
    unsigned *px = (unsigned *)pg.rgba;  /* premultiplied in place (malloc's blocks are 8-aligned) */
    for (int k = 0; k < pg.w * pg.h; k++) {
        const u8 *s = pg.rgba + 4 * k;
        px[k] = premul((unsigned)s[0] << 16 | (unsigned)s[1] << 8 | s[2], s[3]);
    }
    pics[i].id = dpy_image_argb(pg.w, pg.h, px);
    pics[i].w = pg.w;
    pics[i].h = pg.h;
    say("zenproof: png %d %s %dx%d type %d depth %d -> %d\n", i, path, pg.w, pg.h, pg.ctype, pg.depth, pics[i].id);
    free(pg.rgba);
}

/* the E-clock's ticks (709,379 a second on PAL) of k runs of one line, each its own batch */
static u32 bench_run(int kind, int k, const char *s, int n, int y)
{
    u32 t0 = sys_hrtime();
    for (int i = 0; i < k; i++) {
        if (kind == 5)
            dpy_fill(win, 0, 0, 0, 0, 0);   /* nothing drawn: the batch's round trip alone */
        else if (kind == 0)
            dpy_text(win, 20, y, 1, 0, 0, s, n);
        else if (kind == 1)
            dpy_textf(win, &fonts[0], 20, y, 1, 0, 0, s, n);
        else if (kind == 6)             /* (D107) the pen in 1/64 pixel, stretched by 1/16 (the browser's text) */
            dpy_rtext(win, &fonts[7], 20, y, 0xFF1E2329u, 0xFFF4F5F7u, TA_FRAC | TA_ANGLE(256 + 128), s, n);
        else if (kind == 8)             /* (D107) the pen in 1/64 pixel, not stretched */
            dpy_rtext(win, &fonts[7], 20, y, 0xFF1E2329u, 0xFFF4F5F7u, TA_FRAC | TA_ANGLE(256), s, n);
        else if (kind == 7)             /* (D107) turned 30 degrees about its baseline's start, over what is there */
            dpy_rtext(win, &fonts[7], 20, y, 0xFF1E2329u, 0, TA_TURN | TA_ANGLE(30), s, n);
        else
            dpy_rtext(win, &fonts[kind == 2 ? 6 : 7], 20, y, 0xFF1E2329u, kind == 4 ? 0 : 0xFFF4F5F7u, 0, s, n);
        dpy_flush();
    }
    return sys_hrtime() - t0;
}
static void bench(int k)
{
    static const char s[] = "The quick brown fox jumps over the lazy dog";
    int n = (int)sizeof s - 1, y = H - 60;
    static const char *const what[9] = { "sharp 8x8 (O_TEXT, pens)", "sharp go 14 (O_TEXT, the desktop's font)",
                                         "sharp go 14 (O_RTEXT, RGB)", "smooth go 14 on a plain background (O_RTEXT)",
                                         "smooth go 14 over a picture (O_RTEXT, bg alpha 0)",
                                         "an empty batch (the round trip, no glyph)",
                                         "smooth go 14 in 1/64 pixel, stretched (O_RTEXT TA_FRAC)",
                                         "smooth go 14 turned 30 degrees (O_RTEXT TA_TURN)",
                                         "smooth go 14 in 1/64 pixel (O_RTEXT TA_FRAC, no stretch)" };
    char nm[DPY_FONTNAME];
    memset(nm, 0, sizeof nm);
    strcpy(nm, "go");
    int fs = dpy_fontset(nm, 14);       /* today's desktop text: the go font drawn in one bit, font 1 */
    events(5);
    dpy_font(DPYF_UI, &fonts[0]);
    int f6 = dpy_fontload("go", 14, 0, &fonts[6]), f7 = dpy_fontload("go", 14, DPYFN_SMOOTH, &fonts[7]);
    say("zenproof: bench fonts: desktop %d, sharp %d, smooth %d\n", fs, f6, f7);
    struct dpycaps bcaps;
    memset(&bcaps, 0, sizeof bcaps);
    bcaps.size = sizeof bcaps;
    if (dpy_caps(&bcaps) < 0)
        bcaps.flags = 0;
    {                                   /* (D107) the smooth font's fractions: DPY_FONT_FRAC */
        signed char fr[256];
        int nz = 0, r = f7 > 0 ? dpy_call(DPY_FONT_FRAC, (unsigned)fonts[7].id, (unsigned)fr, 0, 0) : -1;
        for (int c = 32; r == 0 && c < 127; c++)
            nz += fr[c] != 0;
        say("zenproof: frac %d of 95 nonzero (%d), 'a' %d\n", nz, r, r == 0 ? fr['a'] : 0);
    }
    for (int kind = 0; kind < 9; kind++) {
        if ((kind == 1 && fs < 0) || (kind == 2 && f6 < 0) || (kind >= 3 && kind != 5 && f7 < 0))
            continue;
        if (kind >= 6 && !(bcaps.flags & DPYCAP_FRAC))
            continue;
        bench_run(kind, 2, s, n, y);    /* (warmed: the font's file read, the glyphs touched) */
        u32 t = bench_run(kind, k, s, n, y);
        u32 us = t / 709u * 1000u + t % 709u * 1000u / 709u;   /* (709 ticks a millisecond, near enough) */
        say("zenproof: bench %s: %u us a line of %d glyphs, %u.%u us a glyph (an emulator's figure)\n", what[kind],
            us / (u32)k, n, us / (u32)(k * n), us * 10 / (u32)(k * n) % 10);
        events(2);
    }
    for (int i = 1; i < 6; i++)         /* (a client holds a font once: the scene's own must stay held) */
        if (fonton[i] && (fonts[i].id == f6 || fonts[i].id == f7))
            f6 = fonts[i].id == f6 ? 0 : f6, f7 = fonts[i].id == f7 ? 0 : f7;
    if (f6 > 0) dpy_fontfree(f6);
    if (f7 > 0) dpy_fontfree(f7);
    memset(nm, 0, sizeof nm);
    dpy_fontset(0, 0);                  /* the 8 x 8 again */
    events(5);
}

/* pbench K: the server's pixel paths, each K times in its own batch (and so its own push to the card): fills opaque
 * and see-through, a copy (a scroll), a picture opaque and see-through; then pixels a second (dpy-speed, an emulator's
 * figure). The window's own content is drawn again afterwards by EV_EXPOSE's way (the scene) */
static void pbench(int k)
{
    static const char *const what[5] = { "fill (O_RFILL opaque)", "blend (O_RFILL alpha 128)", "copy (dpy_copy)",
                                         "picture (O_RIMAGE opaque)", "picture (O_RIMAGE alpha 128)" };
    int pw = 200, ph = 150, bw = W / 2, bh = H / 2;
    unsigned *px = malloc((u32)pw * (u32)ph * 4);
    if (!px) { say("zenproof: pbench: no memory\n"); return; }
    for (int y = 0; y < ph; y++)
        for (int x = 0; x < pw; x++)
            px[y * pw + x] = 0xFF000000u | (unsigned)(x * 255 / pw) << 16 | (unsigned)(y * 255 / ph) << 8 | 0x40;
    struct dpycaps c;
    memset(&c, 0, sizeof c);
    c.size = sizeof c;
    int rgb = dpy_caps(&c) == 0 && (c.flags & DPYCAP_RGB);    /* (the base displayd: pens, no pictures) */
    int img = rgb ? dpy_image_argb(pw, ph, px) : -1;
    free(px);
    for (int kind = 0; kind < 5; kind++) {
        if (!rgb && kind != 0 && kind != 2)
            continue;
        u32 npx = kind >= 3 ? (u32)pw * (u32)ph : (u32)bw * (u32)bh;
        for (int pass = 0; pass < 2; pass++) {          /* (the first warms: the picture's upload, the paths) */
            int n = pass ? k : 2;
            u32 st[17];
            if (pass)
                dpy_call(DPY_STAT, (u32)st, 3, 0, 0);   /* (the counters from 0; a ZT_PROFILE server says its profile) */
            u32 t0 = sys_hrtime();
            for (int i = 0; i < n; i++) {
                int dx = 40 + (i & 7) * 4, dy = 40 + (i & 3) * 4;
                if (kind == 0 && !rgb) dpy_fill(win, dx, dy, bw, bh, 1 + (i & 7));
                else if (kind == 0) dpy_rfill(win, dx, dy, bw, bh, 0xFF000000u | (unsigned)(i * 0x101013u & 0xFFFFFFu));
                else if (kind == 1) dpy_rfill(win, dx, dy, bw, bh, 0x80000000u | (unsigned)(i * 0x0F1F2Fu & 0xFFFFFFu));
                else if (kind == 2) dpy_copy(win, 48, 48, bw, bh, 40 + (i & 1) * 16, 40);
                else dpy_rimage(win, img, 0, 0, pw, ph, dx, dy, kind == 3 ? 255 : 128);
                dpy_flush();
            }
            dpy_fill(win, 0, 0, 0, 0, 0);               /* (an empty batch: the last one's push done) */
            dpy_flush();
            u32 t = sys_hrtime() - t0;
            if (!pass) continue;
            dpy_call(DPY_STAT, (u32)st, 3, 0, 0);       /* (a ZT_PROFILE server: this step's profile on its log) */
            u32 us = t / 709u * 1000u + t % 709u * 1000u / 709u;
            u32 kps = us ? (u32)((unsigned long long)npx * (u32)k * 1000u / us) : 0;   /* thousands a second */
            say("zenproof: pbench %s: %ux%u, %u us each, %u kpixels/s (an emulator's figure)\n", what[kind],
                kind >= 3 ? pw : bw, kind >= 3 ? ph : bh, us / (u32)k, kps);
        }
        events(2);
    }
    if (img > 0)
        dpy_image_free(img);
}

static void dump(const char *path)
{
    if (!fbrec || !fbrec->base) {
        say("zenproof: dump: no pretend card\n");
        return;
    }
    int fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        say("zenproof: dump %s: %s\n", path, zwhy("cannot be written"));
        return;
    }
    u32 row = (u32)fbrec->width * fbrec->bpp;
    u8 *buf = malloc(row);              /* (the card is the server's memory: the kernel writes only our own) */
    int r = buf ? 0 : -ENOMEM;
    for (u32 y = 0; y < fbrec->height && r >= 0; y++) {
        memcpy(buf, (const u8 *)fbrec->base + y * fbrec->bpr, row);
        if ((r = sys_write(fd, buf, row)) >= 0 && r != (int)row)
            r = -ENOSPC;
    }
    free(buf);
    sys_close(fd);
    sys_sync();
    say("zenproof: dump %s %ux%ux%u %s\n", path, fbrec->width, fbrec->height, fbrec->bpp, r >= 0 ? "ok" : zstrerror(r) ? zstrerror(r) : "cannot be written");
}

static const char USAGE[] = "usage: zenproof [-fb WxHxB] SCENE\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1;
    if (argc > a + 1 && !strcmp(argv[a], "-fb")) {
        if (fb_make(argv[a + 1]) < 0)
            return 2;
        a += 2;
    }
    if (a != argc - 1)
        zusage(USAGE);
    if (!(scene = zslurp(argv[a], 64u << 10, &scenelen))) {
        dprintf(2, "zenproof: %s: %s\n", argv[a], zwhy("cannot be read"));
        return 1;
    }
    int r = dpy_open("zenproof");
    W = dpy_w;
    H = dpy_h;
    say("zenproof: open %d screen %dx%d\n", r, W, H);
    if (r < 0)
        return 1;
    if (dpy_call(DPY_WM_HELLO, 0, 0, 0, 0) < 0 || (win = dpy_window(WK_DESKTOP, "zenproof", 0, 0, W, H, 0)) < 0) {
        say("zenproof: no desktop window (another window manager?)\n");
        return 1;
    }
    events(10);
    char line[512];
    for (u32 i = 0; i < scenelen;) {
        u32 k = 0;
        while (i < scenelen && scene[i] != '\n') {
            if (k < sizeof line - 1) line[k++] = scene[i];
            i++;
        }
        i++;
        line[k] = 0;
        char *w[6], *p = line;
        int n = 0;
        char copy[512];
        strcpy(copy, line);
        while (*p && n < 6) {
            while (*p == ' ') p++;
            if (!*p) break;
            w[n++] = p;
            while (*p && *p != ' ') p++;
            if (*p) *p++ = 0;
        }
        if (!n || w[0][0] == '#')
            continue;
        if (!strcmp(w[0], "caps")) {
            struct dpycaps c;
            int cr = dpy_caps(&c);
            say("zenproof: caps %d flags %u bits %u %ux%u scale %u fonts %u free %u imgmax %u\n", cr, c.flags, c.bits,
                c.w, c.h, c.scale, c.fonts, c.fontsfree, c.imgmax);
        } else if (!strcmp(w[0], "font") && n >= 5) {
            int f = atoi(w[1]) & 7;
            int id = dpy_fontload(w[2], atoi(w[3]), !strcmp(w[4], "smooth") ? DPYFN_SMOOTH : 0, &fonts[f]);
            fonton[f] = id > 0;
            say("zenproof: font %d %s %s %s -> %d, %u lines, baseline %u, flags %u\n", f, w[2], w[3], w[4], id,
                fonts[f].height, fonts[f].baseline, fonts[f].flags);
        } else if (!strcmp(w[0], "png") && n >= 3)
            png_load(atoi(w[1]) & 15, w[2]);
        else if (!strcmp(w[0], "mouse")) {
            struct dpymouse m;
            memset(&m, 0, sizeof m);
            m.size = sizeof m;
            int mr = dpy_call(DPY_MOUSE, (u32)&m, DPYMO_GET, 0, 0);
            say("zenproof: pointer %d %d %d hot %d %d\n", mr, m.x, m.y, m.hotx, m.hoty);
        } else if (!strcmp(w[0], "wait") && n >= 2)
            events(atoi(w[1]));
        else if (!strcmp(w[0], "bench") && n >= 2)
            bench(atoi(w[1]));
        else if (!strcmp(w[0], "pbench") && n >= 2)
            pbench(atoi(w[1]));
        else if (!strcmp(w[0], "dump") && n >= 2) {
            events(20);
            dump(w[1]);
        } else if (!strcmp(w[0], "quit"))
            break;
        else if (draw(copy) < 0)
            say("zenproof: what is %s?\n", w[0]);
        dpy_flush();
        events(1);
    }
    say("zenproof: end\n");
    dpy_close();
    return 0;
}
