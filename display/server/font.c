/* SPDX-License-Identifier: GPL-2.0-only */
/* displayd's fonts (DESIGN D38 5, docs/d38-desktop.md "Fonts").
 *
 * Font 0, the 8 x 8: the console's own, held once in the server - Topaz 8 as the kernel took it from the ROM
 * (CON_GRAB copies it: never shipped) for Latin-1, and the Unicode supplement /usr/share/consolefonts/zenix-8x8.zcf
 * (ZCF1, DESIGN D28 7, the format in docs/frozen-interfaces.md) for the rest. A code point with no glyph draws the
 * box, as the console. Its checks are the kernel's (confont.c): a damaged file is not used. Terminals' cells.
 *
 * Font 1 (DPYF_UI), the desktop's: an AmigaOS bitmap font named by /etc/zdesk/screen's "font NAME SIZE", read from
 * /usr/share/fonts/amiga/NAME.font and the file it names for SIZE (amifont.c checks and converts it once, at the
 * start: a packed picture a glyph, in fast RAM). Window titles, and what clients draw with it (zdesk's bar, menus,
 * labels). A code point it lacks is drawn by the 8 x 8, its baseline on the font's. A run of text is put together in
 * a mask in fast RAM, then written into the bitmap a byte a plane (bm_mask), so chip RAM is written once and read
 * only at a run's two ends. Without the setting, or when the file cannot be read (one line on standard error), font
 * 1 is font 0. */
#include "dpyd.h"
#ifdef ZENITH
#include "deep.h"
#endif
#include "amifont.h"
#include "../ttf/ttfont.h"

static u8 topaz[224 * 8];
static u8 *zcf;                         /* the file (checked), or 0 */
static u32 zglyphs;
static const u8 box[8] = { 0x00, 0x7E, 0x42, 0x42, 0x42, 0x42, 0x7E, 0x00 };

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u16 be16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }

static int zcf_ok(const u8 *d, u32 n)
{
    if (n < 32 + 512 || memcmp(d, "ZCF1", 4) || be16(d + 4) != 32 || be16(d + 6) || d[8] != 8 || d[9] != 8)
        return 0;
    u32 g = be16(d + 10), pages = be16(d + 12);
    if (g < 3 || g > 4096 || pages > 255 || be32(d + 16) != n || n != 32 + 512 + 256 * pages + 8 * g)
        return 0;
    for (int i = 0; i < 512; i++)
        if (d[32 + i] > pages)
            return 0;
    for (u32 i = 0; i < pages * 128; i++) {
        u16 e = be16(d + 32 + 512 + 2 * i);
        if (e && !(e >= 32 && e <= 126) && !(e >= 160 && e <= 255) && !(e >= 256 && e < 256 + g))
            return 0;
    }
    zglyphs = g;
    return 1;
}

void font_init(const u8 *t)
{
    memcpy(topaz, t, sizeof topaz);
    int fd = sys_open("/usr/share/consolefonts/zenix-8x8.zcf", O_RDONLY);
    if (fd < 0)
        return;
    struct ustat st;
    if (sys_fstat(fd, &st) == 0 && st.size <= 98848 && (zcf = malloc(st.size))) {
        u32 got = 0;
        while (got < st.size) {
            int r = sys_read(fd, zcf + got, st.size - got);
            if (r <= 0)
                break;
            got += (u32)r;
        }
        if (got != st.size || !zcf_ok(zcf, st.size)) {
            dprintf(2, "displayd: /usr/share/consolefonts/zenix-8x8.zcf is damaged: not used\n");
            free(zcf);
            zcf = 0;
        }
    }
    sys_close(fd);
}

const u8 *font_glyph(u32 cp)
{
    if (cp >= 32 && cp < 256 && !(cp >= 0x7F && cp < 0xA0))
        return topaz + (cp - 32) * 8;
    if (!zcf || cp > 0xFFFF)
        return zcf ? zcf + 32 + 512 + 256 * be16(zcf + 12) : box;
    u8 page = zcf[32 + (cp >> 7)];
    if (!page)
        return zcf + 32 + 512 + 256 * be16(zcf + 12);   /* glyph 0: the font's box */
    u16 e = be16(zcf + 32 + 512 + 256 * (u32)(page - 1) + 2 * (cp & 127));
    if (!e)
        return zcf + 32 + 512 + 256 * be16(zcf + 12);
    if (e < 256)
        return topaz + (e - 32) * 8;
    return zcf + 32 + 512 + 256 * be16(zcf + 12) + 8 * (u32)(e - 256);
}

/* ---- the desktop's font ---- */
#define MB 84                           /* the mask's bytes a row: a strip of 672 pixels (wider text in strips) */
static struct af_font *ufp;             /* malloc'd at load (2 KB): nothing without a font */
#define uf (*ufp)
#define uf_on (ufp != 0)
static u8 *mbuf;                        /* uf.h rows of MB bytes */
#ifdef ZENITH
static u8 zm[AF_MAXH * MB];             /* a bitmap run's mask, in RGB and in pens (mbuf is the base build's) */
#endif
static char uf_name[32];

#define COLD __attribute__((cold, optimize("Os")))   /* load-time code: small (the drawing below is -O2) */
static void *fast_alloc(unsigned n) { return malloc(n); }
/* a whole file into memory (at most max bytes; zslurp, libz) -> the buffer (free it), or 0 with *why */
COLD static u8 *slurp(const char *path, u32 max, u32 *n, const char **why)
{
    u8 *b = (u8 *)zslurp(path, max, n);
    if (!b)
        *why = zerrno == ENOENT ? "not there" : zerrno == EFBIG ? "too large" : zerrno == ENOMEM ? "no memory to read it"
             : "cannot be read";
    return b;
}

/* A TrueType font (DESIGN D51, docs/d51-truetype.md): /usr/share/fonts/truetype/NAME.ttf, drawn once a size by
 * ttf2font into the Amiga font file /var/cache/fonts/NAME/SIZE, whose stamp names the .ttf's size and time and the
 * renderer's version. A missing or stale file is made now (ttf2font, waited for: the screen stands still while it
 * draws, once), then read as any Amiga font. -> the file (free it) and path its name; or 0, *why, path the .ttf's */
COLD static u8 *ttf_cached(const char *name, int size, char *path, u32 *len, const char **why)
{
    char ttf[64], sz[4];
    struct ustat ts;
    snprintf(ttf, sizeof ttf, "/usr/share/fonts/truetype/%s.ttf", name);
    snprintf(path, 64, "/var/cache/fonts/%s/%d", name, size);
    if (sys_stat(ttf, &ts) < 0) {
        strcpy(path, "/usr/share/fonts/amiga/");
        strcat(path, name);
        strcat(path, ".font");                  /* neither: said as the Amiga font's name, as before D51 */
        *why = "not there";
        return 0;
    }
    u8 *d = slurp(path, AF_MAXFILE, len, why);
    if (d && ttf_stamp_ok(d, *len, ts.size, ts.mtime, size))
        return d;
    free(d);
    snprintf(sz, sizeof sz, "%d", size);
    char *argv[] = { "/bin/ttf2font", "-q", ttf, sz, 0 };
    int io[3] = { -1, 2, 2 };
    u32 t0 = sys_ticks();
    int pid = sys_spawn(argv[0], argv, io);
    if (pid < 0) {
        strcpy(path, ttf);
        *why = "ttf2font cannot be started";
        return 0;
    }
    sys_wait(pid);      /* its status is not the test: the size's file may be written when NAME.font was not */
    d = slurp(path, AF_MAXFILE, len, why);
    if (!d || !ttf_stamp_ok(d, *len, ts.size, ts.mtime, size)) {
        free(d);
        strcpy(path, ttf);
        *why = "ttf2font could not draw it";
        return 0;
    }
    if (d)
        dprintf(1, "displayd: %s drawn at %d lines in %u.%02u s\n", ttf, size, (sys_ticks() - t0) / 100,
                (sys_ticks() - t0) % 100);
    return d;
}

/* said in one line; the font in use stays (at the start the 8 x 8) -> -ENOENT (no such file), -ENOMEM, -EINVAL */
COLD static int refused(const char *path, const char *why)
{
    dprintf(2, "displayd: %s: %s: %s\n", path, why, ufp ? "the font in use stays" : "the built-in 8x8 is used");
    return !strcmp(why, "not there") ? -ENOENT : !strncmp(why, "no memory", 9) ? -ENOMEM : -EINVAL;
}
/* the 8 x 8 from now on (DPY_FONT_SET with no name, D38 "Preferences") */
COLD void font_ui_drop(void)
{
    if (ufp) {
        free(ufp->bits);
        free(ufp);
    }
    free(mbuf);
    ufp = 0;
    mbuf = 0;
}
COLD int font_ui_load(const char *name, int size)
{
    static const char dir[] = "/usr/share/fonts/amiga/";
    char path[sizeof dir + 32 + 256], file[256];
    const char *why = 0;
    u32 n = strlen(name);
    int ok = n && n < 26 && size > 0 && size <= AF_MAXH;
    for (u32 i = 0; i < n; i++)
        if ((u8)name[i] <= ' ' || (u8)name[i] > 0x7E || name[i] == '/' || name[i] == ':')
            ok = 0;
    if (!ok || (name[0] == '.' && (n == 1 || (n == 2 && name[1] == '.'))))
        return refused(name, "not a font's name and size");
    strcpy(path, dir);
    strcat(path, name);
    strcat(path, ".font");
    u32 len;
    u8 *d = slurp(path, AF_MAXCONTENTS, &len, &why);
    if (d) {
        why = af_contents(d, len, size, file, sizeof file, 0, 0);
        free(d);
        if (why)
            return refused(path, why);
        strcpy(path + sizeof dir - 1, file);    /* file: at most 255 bytes, checked by af_contents */
        d = slurp(path, AF_MAXFILE, &len, &why);
    } else if (!strcmp(why, "not there"))
        d = ttf_cached(name, size, path, &len, &why);   /* no Amiga font of that name: a TrueType one (D51) */
    if (!d)
        return refused(path, why);
    struct af_font *f = malloc(sizeof *f);
    why = f ? af_load(d, len, f, fast_alloc) : "no memory";
    free(d);
    u8 *m = why ? 0 : malloc((u32)f->h * MB);
    if (!why && !m) {
        free(f->bits);
        why = "no memory";
    }
    if (why) {
        free(f);
        return refused(path, why);
    }
    if (ufp) {
        free(ufp->bits);
        free(ufp);
    }
    free(mbuf);
    ufp = f;
    mbuf = m;
    strncpy(uf_name, name, 26);
    uf_name[26] = 0;
    n = strlen(uf_name);
    uf_name[n++] = ' ';
    if (size >= 10) uf_name[n++] = (char)('0' + size / 10);
    uf_name[n++] = (char)('0' + size % 10);
    uf_name[n] = 0;
    dprintf(1, "displayd: font %s: %u lines, %s, %u glyphs in %u bytes%s\n", uf_name, uf.h,
            uf.prop ? "proportional" : "fixed width", uf.nglyphs, uf.nbytes + (u32)uf.h * MB + (u32)sizeof uf,
            uf.colour ? " (a colour font, drawn in one colour)" : "");
    return 0;
}

#ifdef ZENITH
static const struct af_font *afof(int f);       /* a table's bitmap font too: O_TEXT in pens (D127 20.4: Write on the chipset) */
int font_id(int f) { return f == DPYF_CELL ? (cell_on() ? f : 0) : afof(f) ? f : 0; }
#else
static const struct af_font *afof(int f) { return f && f != DPYF_CELL ? ufp : 0; }
int font_id(int f) { return f == DPYF_CELL ? (cell_on() ? f : 0) : f == DPYF_UI && uf_on ? 1 : 0; }
#endif
int font_h(int f) { const struct af_font *F = afof(f); return F ? F->h : f == DPYF_CELL ? 7 : 8; }

/* the next code point of n bytes of UTF-8 at *i (a broken sequence: its first byte, as Latin-1) */
u32 next_cp(const u8 *s, u32 n, u32 *i)
{
    u32 cp = s[*i];
    int k = cp < 0x80 ? 1 : cp >= 0xC2 && cp <= 0xDF ? 2 : cp >= 0xE0 && cp <= 0xEF ? 3 : cp >= 0xF0 && cp <= 0xF4 ? 4 : 1;
    if (k > 1 && *i + (u32)k <= n) {
        int ok = 1;
        for (int j = 1; j < k; j++)
            if ((s[*i + j] & 0xC0) != 0x80)
                ok = 0;
        if (ok) {
            cp &= (u32)(0x7F >> k);
            for (int j = 1; j < k; j++)
                cp = cp << 6 | (s[*i + j] & 0x3F);
        } else
            k = 1;
    } else
        k = 1;
    *i += (u32)k;
    return cp;
}
static int adv_of(const struct af_font *F, u32 cp) { return F && cp < 256 && F->g[cp].have ? F->g[cp].adv : 8; }

int font_w(int f, const u8 *s, u32 n)
{
    const struct af_font *F = afof(f);
    int w = 0;
    for (u32 i = 0; i < n;)
        w += adv_of(F, next_cp(s, n, &i));
    return f == DPYF_CELL ? w / 8 * 7 : w;
}
COLD u32 font_fit(int f, const u8 *s, u32 n, int maxw, int *w)
{
    int x = 0;
    u32 i = 0;
    while (i < n) {
        u32 j = i, cp = next_cp(s, n, &j);
        int a = adv_of(afof(f), cp);
        if (x + a > maxw)
            break;
        x += a;
        i = j;
    }
    *w = x;
    return i;
}

COLD void font_info(int f, struct dpyfont *o)
{
    int u = f && uf_on;
    o->id = (unsigned short)(u ? DPYF_UI : 0);
    o->height = (unsigned short)(u ? uf.h : 8);
    o->baseline = (unsigned short)(u ? uf.base : 6);
    o->xsize = (unsigned short)(u ? uf.xsize : 8);
    o->flags = (unsigned short)(u ? (uf.prop ? DPYFF_PROP : 0) : DPYFF_BUILTIN);
    o->other = 8;
    memset(o->name, 0, sizeof o->name);
    if (u)
        strcpy(o->name, uf_name);
    for (int c = 0; c < 256; c++)
        o->adv[c] = (u8)(u ? adv_of(ufp, (u32)c) : 8);
}

/* a glyph's picture into the mask: rows of bpr bytes, its row gr0 at the mask's row 0, its left edge at pixel px of the
 * mask (may be left of it); rows rows, nb bytes of the mask in use */
static void put_glyph(u8 *mask, const u8 *bits, int bpr, int gh, int gr0, int px, int rows, int nb)
{
    for (int j = 0; j < bpr; j++, px += 8) {
        if (px <= -8 || px >= nb * 8)
            continue;
        int q = px >> 3, sh = px & 7;           /* px < 0: q -1, only the right part lands (in byte 0) */
        u8 *m = mask;
        for (int r = 0; r < rows; r++, m += MB) {
            int gr = gr0 + r;
            if (gr < 0 || gr >= gh)
                continue;
            u8 v = bits[gr * bpr + j];
            if (!v)
                continue;
            if (q >= 0)
                m[q] |= (u8)(v >> sh);
            if (sh && q + 1 < nb)
                m[q + 1] |= (u8)(v << (8 - sh));
        }
    }
}

/* a run of 8 x 8 glyphs on a bitmap of planes: put together in fast RAM and written as a whole (bm_mask), four bytes at a
 * time. A glyph at a time it was a byte a plane a line, each as slow as four in chip RAM, and off an 8-pixel column a
 * read of two bytes as well (docs/d136-bench.md 9) */
static u8 m8_[4 + 8 * MB], *const m8 = m8_ + 4;     /* (a glyph cut at the left starts a byte before) */
static void run8(struct bm *b, int x, int y, const u8 *s, u32 n, int fg, int bg, int attr, const struct rect *clip)
{
    int count = 0;
    for (u32 i = 0; i < n; count++)
        next_cp(s, n, &i);
    if (attr & TA_INV) { int t = fg; fg = bg; bg = t; }
    struct rect t = { (s16)x, (s16)y, (s16)(x + 8 * count < 8192 ? x + 8 * count : 8192), (s16)(y + 8) },
                all = { 0, 0, (s16)b->w, (s16)b->h }, c;
    if (!r_and(&c, clip, &t) || !r_and(&c, &c, &all))
        return;
    int r0 = c.y0 - y, rows = c.y1 - c.y0;
    for (int sx = c.x0; sx < c.x1;) {           /* a strip of at most MB bytes */
        int bx0 = sx >> 3, ex = (bx0 + MB) * 8 < c.x1 ? (bx0 + MB) * 8 : c.x1, nb = ((ex + 7) >> 3) - bx0, px = x - bx0 * 8;
        memset(m8, 0, (u32)rows * MB);
        for (u32 i = 0; i < n && px < nb * 8; px += 8) {
            const u8 *g = font_glyph(next_cp(s, n, &i));
            if (px <= -8)
                continue;
            int q = px >> 3, sh = px & 7;       /* (px < 0: q -1, only the right part lands) */
            u8 *m = m8 + q;
            for (int r = r0; r < r0 + rows; r++, m += MB) {
                u8 v = g[r];
                if (attr & TA_BOLD)
                    v = (u8)(v | v >> 1);
                if ((attr & TA_UNDER) && r == 7)
                    v = 0xFF;
                if (q >= 0)
                    m[0] |= (u8)(v >> sh);
                if (sh && q + 1 < nb)
                    m[1] |= (u8)(v << (8 - sh));
            }
        }
        bm_mask(b, bx0, c.y0, rows, m8, MB, sx, ex, fg, bg);
        sx = ex;
    }
    nglyphs += (u32)count;
}

/* n bytes of UTF-8 at (x, y) in font f, fg on bg (TA_*), clipped to clip and the bitmap: font 0 a glyph at a time
 * (bm_text) or a run at once (run8), font 1 through the mask */
void font_run(struct bm *b, int x, int y, int f, const u8 *s, u32 n, int fg, int bg, int attr, const struct rect *clip)
{
    if (f == DPYF_CELL) {               /* (font_id: loaded) */
        cell_run(b, x, y, s, n, fg, bg, attr, clip);
        return;
    }
    const struct af_font *F = afof(f);
#ifdef ZENITH
    u8 *mask = zm;                      /* (as many rows as any font has) */
#else
    u8 *mask = mbuf;
#endif
    if (!F) {
        if (n > 2 && b->p && b->bpr && b->depth <= 8) {
            run8(b, x, y, s, n, fg, bg, attr, clip);
            return;
        }
        for (u32 i = 0; i < n;) {
            u32 cp = next_cp(s, n, &i);
            if (x + 8 > clip->x0 && x < clip->x1)
                bm_text(b, x, y, font_glyph(cp), fg, bg, attr, clip);
            x += 8;
        }
        return;
    }
    if (attr & TA_INV) { int t = fg; fg = bg; bg = t; }
    struct rect c = *clip;
    if (c.x0 < 0) c.x0 = 0;
    if (c.y0 < 0) c.y0 = 0;
    if (c.x1 > b->w) c.x1 = (s16)b->w;
    if (c.y1 > b->h) c.y1 = (s16)b->h;
    if (c.y0 < y) c.y0 = (s16)y;
    if (c.y1 > y + F->h) c.y1 = (s16)(y + F->h);
    if (c.x0 >= c.x1 || c.y0 >= c.y1 || !b->p)
        return;
    int r0 = c.y0 - y, rows = c.y1 - c.y0, ul = F->base + 1 < F->h ? F->base + 1 : F->h - 1;
    int thin = !F->prop && F->xsize < 8;        /* (no room between its stems: bold would fill the letters) */
    for (int sx = c.x0; sx < c.x1;) {           /* a strip of at most MB bytes */
        int bx0 = sx >> 3, ex = (bx0 + MB) * 8 < c.x1 ? (bx0 + MB) * 8 : c.x1, nb = ((ex + 7) >> 3) - bx0;
        int left = bx0 * 8;
        memset(mask, 0, (u32)rows * MB);
        int px = x;
        for (u32 i = 0; i < n && px - 64 < ex;) {
            u32 cp = next_cp(s, n, &i);
            if (cp < 256 && F->g[cp].have) {
                const struct af_glyph *g = &F->g[cp];
                int gx = px + g->kern;
                if (g->bpr && gx + g->w > left && gx < ex)
                    put_glyph(mask, F->bits + g->off, g->bpr, F->h, r0, gx - left, rows, nb);
                px += g->adv;
            } else {                            /* the 8 x 8 stands in, its baseline (line 6) on the font's */
                if (px + 8 > left && px < ex)
                    put_glyph(mask, font_glyph(cp), 1, 8, r0 - (F->base - 6), px - left, rows, nb);
                px += 8;
            }
            nglyphs++;
        }
        if (attr & (TA_BOLD | TA_UNDER))
            for (int r = 0; r < rows; r++) {
                u8 *m = mask + r * MB;
                if ((attr & TA_UNDER) && r0 + r == ul)
                    memset(m, 0xFF, (u32)nb);
                else if ((attr & TA_BOLD) && !thin)     /* smeared one pixel right, as the 8 x 8's bold */
                    for (int q = nb - 1; q >= 0; q--)
                        m[q] = (u8)(m[q] | m[q] >> 1 | (q ? m[q - 1] << 7 : 0));
            }
        bm_mask(b, bx0, c.y0, rows, mask, MB, sx, ex, fg, bg);
        sx = ex;
    }
}

#ifdef ZENITH
/* ---- D70 (docs/d70-zenith.md 4.8): Zenith's fonts. A table of NTF fonts shared by every client (DPY_FONT with
 * DPYFN_LOAD; a client holds a font once, until DPY_FONT_FREE or its end): an AmigaOS bitmap font, a TrueType font as
 * ttf2font draws it in one bit (D51), or smooth: ttf2font -a's ZAF1 file (display/ttf/zaf.h), 4-bit coverage drawn by
 * deep.c (on a known background one look-up a pixel). O_RTEXT draws any of them, and fonts 0 and 1, in RGB ---- */
#include "../ttf/zaf.h"
#define NTF 32                          /* (D94: 16 until a browser page brought its own sizes: 4 slots were left) */
struct gspans {                         /* D70 stage 12: a font's ready runs (sp_get) */
    u16 off[256];                       /* the glyph's runs at pool + off */
    u8 st[256];                         /* 0 not made, 1 made, 2 not usable or missing (the old way), 3 made, all ink */
    u8 lo[256], hi[256];                /* its ink's columns from the pen, + 64: [lo, hi) */
    u8 adv[256];                        /* its advance (a made glyph's, so a run looks up nothing else) */
    signed char fr[256];                /* (D107) its advance's fraction in 1/64 (ZAFF_FRAC; a made glyph's) */
    u8 *pool;
    u32 n, cap;
};
_Static_assert(NCL_MAX <= 32, "the font table's holders are a 32-bit mask of clients");
static struct tfont {
    u32 holders;                        /* the clients holding it (bit cl): 0 a free entry */
    u8 size, asked;                     /* the size and DPYFN_SMOOTH as asked (the key with the name) */
    char name[26];
    struct af_font *af;                 /* a bitmap font, or */
    u8 *z;                              /* a smooth one: the checked file */
    u16 *lat;                           /* its records' numbers + 1 for 0-255 (0 none) */
    struct gspans *gs;                  /* D70 stage 12: its Latin-1 glyphs' runs (sp_get), made at the first need */
    u8 cfail;                           /* no memory for them: always the old way */
} tf[NTF];
/* smooth text's coverage 0-15 to alpha: 255 * (c / 15) ^ (1 / g) for the gammas 1.0, 1.1 .. 3.0 (the theme's, through
 * DPY_WM_STYLE2; made by a script once: no floating point in the server). 1.2 until a manager says otherwise */
static const u8 gammas[21][16] = {
    { 0, 17, 34, 51, 68, 85, 102, 119, 136, 153, 170, 187, 204, 221, 238, 255 },   /* 1.0 */
    { 0, 22, 41, 59, 77, 94, 111, 128, 144, 160, 176, 192, 208, 224, 239, 255 },   /* 1.1 */
    { 0, 27, 48, 67, 85, 102, 119, 135, 151, 167, 182, 197, 212, 226, 241, 255 },   /* 1.2 */
    { 0, 32, 54, 74, 92, 110, 126, 142, 157, 172, 187, 201, 215, 228, 242, 255 },   /* 1.3 */
    { 0, 37, 60, 81, 99, 116, 133, 148, 163, 177, 191, 204, 217, 230, 243, 255 },   /* 1.4 */
    { 0, 42, 67, 87, 106, 123, 138, 153, 168, 181, 195, 207, 220, 232, 244, 255 },   /* 1.5 */
    { 0, 47, 72, 93, 112, 128, 144, 158, 172, 185, 198, 210, 222, 233, 244, 255 },   /* 1.6 */
    { 0, 52, 78, 99, 117, 134, 149, 163, 176, 189, 201, 212, 224, 234, 245, 255 },   /* 1.7 */
    { 0, 57, 83, 104, 122, 139, 153, 167, 180, 192, 204, 215, 225, 236, 245, 255 },   /* 1.8 */
    { 0, 61, 88, 109, 127, 143, 157, 171, 183, 195, 206, 217, 227, 236, 246, 255 },   /* 1.9 */
    { 0, 66, 93, 114, 132, 147, 161, 174, 186, 198, 208, 218, 228, 237, 246, 255 },   /* 2.0 */
    { 0, 70, 98, 118, 136, 151, 165, 177, 189, 200, 210, 220, 229, 238, 247, 255 },   /* 2.1 */
    { 0, 74, 102, 123, 140, 155, 168, 180, 192, 202, 212, 221, 230, 239, 247, 255 },   /* 2.2 */
    { 0, 79, 106, 127, 144, 158, 171, 183, 194, 204, 214, 223, 231, 240, 247, 255 },   /* 2.3 */
    { 0, 83, 110, 130, 147, 161, 174, 186, 196, 206, 215, 224, 232, 240, 248, 255 },   /* 2.4 */
    { 0, 86, 114, 134, 150, 164, 177, 188, 198, 208, 217, 225, 233, 241, 248, 255 },   /* 2.5 */
    { 0, 90, 117, 137, 153, 167, 179, 190, 200, 210, 218, 226, 234, 241, 248, 255 },   /* 2.6 */
    { 0, 94, 121, 140, 156, 170, 182, 192, 202, 211, 219, 227, 235, 242, 249, 255 },   /* 2.7 */
    { 0, 97, 124, 144, 159, 172, 184, 194, 204, 212, 221, 228, 235, 242, 249, 255 },   /* 2.8 */
    { 0, 100, 127, 146, 162, 175, 186, 196, 205, 214, 222, 229, 236, 243, 249, 255 },   /* 2.9 */
    { 0, 103, 130, 149, 164, 177, 188, 198, 207, 215, 223, 230, 237, 243, 249, 255 },   /* 3.0 */
};
static const u8 *gamma_aa = gammas[2];
static struct dpmix mix;                /* the 16 mixes of the last colours (kept while they are the same) */

static struct tfont *tget(int f) { return f >= 2 && f < 2 + NTF && tf[f - 2].holders ? &tf[f - 2] : 0; }
int font_rok(int f) { return f == DPYF_UI ? font_id(f) : tget(f) ? f : 0; }
int font_tcount(void) { return NTF; }
int font_rsmooth(int f) { struct tfont *t = tget(f); return t && t->z; }
int font_tfree_n(void) { int k = 0; for (int i = 0; i < NTF; i++) k += !tf[i].holders; return k; }
static const u8 *trec(const struct tfont *t, u32 cp)
{
    if (cp < 256)
        return t->lat[cp] ? t->z + ZAF_HDR + (u32)(t->lat[cp] - 1) * ZAF_REC : 0;
    return zaf_find(t->z, cp);
}
static const struct af_font *afof(int f) { struct tfont *t = tget(f); return t ? t->af : f == DPYF_UI && uf_on ? ufp : 0; }
int font_rh(int f)
{
    struct tfont *t = tget(f);
    const struct af_font *F = afof(f);
    return t && t->z ? (int)zaf_16(t->z + 8) : F ? F->h : 8;
}
int font_rw(int f, const u8 *s, u32 n)
{
    struct tfont *t = tget(f);
    const struct af_font *F = afof(f);
    int w = 0;
    for (u32 i = 0; i < n;) {
        u32 cp = next_cp(s, n, &i);
        const u8 *r;
        w += t && t->z ? ((r = trec(t, cp)) ? r[12] : 8) : F && cp < 256 && F->g[cp].have ? F->g[cp].adv : 8;
    }
    return w;
}
/* ---- D107 (docs/d94-render.md section 17): TA_FRAC's pen in 1/64 pixel, TA_TURN's turned runs ---- */
/* TA_FRAC's stretch from attr (x / 2048; 2048 none: also with TA_TURN, whose bits are the angle) */
static int fr_k(int attr) { return (attr & TA_TURN) ? 2048 : 1792 + ((attr >> 7) & 511); }
/* the whole pixels the pen moves for code point cp (whole advance a) from *pen (1/64 pixel from the run's start) */
static int fr_step(const struct tfont *t, u32 cp, int a, int k, int *pen)
{
    int a64 = a * 64, was = (*pen + 32) >> 6;
    const u8 *r;
    if (t && t->z && cp < 256) {
        if (t->gs && (t->gs->st[cp] & 1))
            a64 += t->gs->fr[cp];       /* (a made glyph's: no look-up) */
        else if ((r = trec(t, cp)) != 0)
            a64 = zaf_adv64(t->z, r);
    }
    if (k != 2048)
        a64 = (a64 * k + 1024) >> 11;
    *pen += a64;
    return ((*pen + 32) >> 6) - was;
}
int font_rwa(int f, const u8 *s, u32 n, int attr)
{
    if (!(attr & TA_FRAC))
        return font_rw(f, s, n);
    struct tfont *t = tget(f);
    int pen = 0, k = fr_k(attr);
    for (u32 i = 0; i < n;) {
        u32 j = i, cp = next_cp(s, n, &j);
        fr_step(t, cp, font_rw(f, s + i, j - i), k, &pen);
        i = j;
    }
    return (pen + 63) >> 6;
}
int font_frac(int f, u8 *out)
{
    struct tfont *t = tget(f);
    if (!t)
        return -EINVAL;
    for (int c = 0; c < 256; c++) {
        const u8 *r = t->z ? trec(t, (u32)c) : 0;
        out[c] = (u8)(r ? (signed char)(zaf_adv64(t->z, r) - r[12] * 64) : 0);
    }
    return 0;
}
/* where an O_RTEXT may draw: its box (and a smooth font's overhang), turned with TA_TURN about (x, y) */
void font_rbox(int f, int x, int y, int tw, int attr, struct rect *r)
{
    int m = font_rsmooth(f) ? 64 : 0, h = font_rh(f);
    tw = tw < 8192 ? tw : 8192;
    if ((attr & TA_TURN) && font_rsmooth(f)) {
        struct tfont *t = tget(f);
        int d = (attr >> 7) & 511, base = (int)zaf_16(t->z + 10);
        struct fbr b;
        dp_turnbox(x, y, -m, -base, tw + 2 * m, h, dp_sin14(d + 90), dp_sin14(d), &b);
        *r = (struct rect){ b.x0, b.y0, b.x1, b.y1 };
        return;
    }
    if (attr & TA_TURN)
        y -= (afof(f) ? afof(f)->base : 6);
    *r = (struct rect){ (s16)(x - m), (s16)y, (s16)(x + tw + m), (s16)(y + h) };
}
/* a smooth font's run turned about (x, y), the baseline's start: each glyph's coverage mapped (dp_covturn) */
static void font_rturn(struct bm *b, int x, int y, struct tfont *t, const u8 *s, u32 n, u32 fg, int attr,
                       const struct rect *clip)
{
    int d = (attr >> 7) & 511, cs = dp_sin14(d + 90), sn = dp_sin14(d), base = (int)zaf_16(t->z + 10);
    int pen = 0, px = 0, k = 2048;
    struct rect all = { 0, 0, (s16)b->w, (s16)b->h }, ci;
    if (!r_and(&ci, clip, &all))
        return;
    if (!mix.a[15])
        dp_mixinit(&mix, gamma_aa);
    for (u32 i = 0; i < n;) {
        u32 cp = next_cp(s, n, &i);
        const u8 *r = trec(t, cp);
        int a = r ? r[12] : 8;
        if (r && r[8] && r[9]) {
            struct fbr gb;
            struct rect g, gc;
            int gx = px + (signed char)r[10], gy = r[11] - base;
            dp_turnbox(x, y, gx, gy, r[8], r[9], cs, sn, &gb);
            g = (struct rect){ gb.x0, gb.y0, gb.x1, gb.y1 };
            if (r_and(&gc, &ci, &g))
                bm_covturn(b, t->z + zaf_32(r + 4), (r[8] + 1) / 2, r[8], r[9], x, y, gx, gy, cs, sn, &gc, &mix,
                           fg);
        }
        px += (attr & TA_FRAC) ? fr_step(t, cp, a, k, &pen) : a;
        nglyphs++;
    }
}
COLD int font_tinfo(int f, struct dpyfont *o)
{
    struct tfont *t = tget(f);
    if (!t)
        return -EINVAL;
    memset(o, 0, sizeof *o);
    o->id = (unsigned short)f;
    o->other = 8;
    snprintf(o->name, sizeof o->name, "%s %d", t->name, t->size);
    if (t->z) {
        o->height = (unsigned short)zaf_16(t->z + 8);
        o->baseline = (unsigned short)zaf_16(t->z + 10);
        o->xsize = (unsigned short)zaf_16(t->z + 12);
        o->flags = DPYFF_SMOOTH;
    } else {
        o->height = t->af->h;
        o->baseline = t->af->base;
        o->xsize = t->af->xsize;
        o->flags = t->af->prop ? DPYFF_PROP : 0;
    }
    for (int c = 0; c < 256; c++) {
        const u8 *r;
        o->adv[c] = (u8)(t->z ? ((r = trec(t, (u32)c)) ? r[12] : 8) : t->af->g[c].have ? t->af->g[c].adv : 8);
        if (t->z && c >= 32 && o->adv[c] != o->adv[32] && trec(t, (u32)c))
            o->flags |= DPYFF_PROP;
    }
    return 0;
}

/* the smooth file for NAME at size lines: /var/cache/fonts/NAME/SIZE.aa, made by ttf2font -a when missing or stale
 * (as ttf_cached does for D51's) -> the checked file, or 0 and *why */
COLD static u8 *zaf_cached(const char *name, int size, u32 *len, const char **why)
{
    char ttf[64], path[64], sz[4];
    struct ustat ts;
    snprintf(ttf, sizeof ttf, "/usr/share/fonts/truetype/%s.ttf", name);
    snprintf(path, sizeof path, "/var/cache/fonts/%s/%d.aa", name, size);
    int slant = 0, nl = (int)strlen(name);
    if (sys_stat(ttf, &ts) < 0 && nl > 7 && !strcmp(name + nl - 7, "-italic")) {
        /* D72 (docs/d72-zenith-kit.md 4): NAME-italic without a file of its own is NAME slanted (ttf2font -s) */
        snprintf(ttf, sizeof ttf, "/usr/share/fonts/truetype/%.*s.ttf", nl - 7, name);
        slant = 1;
    }
    if (sys_stat(ttf, &ts) < 0) {
        *why = "not there";
        return 0;
    }
    for (int pass = 0; pass < 2; pass++) {
        u8 *d = slurp(path, ZAF_MAXFILE, len, why);
        if (d && !zaf_check(d, *len) && zaf_stamp_ok(d, ts.size, ts.mtime, size))
            return d;
        /* (D107) drawn again by an older ttf2font (version 1, no fractions: the package desktop not yet updated):
         * taken as it is, whole-pixel advances */
        if (pass && d && !zaf_check(d, *len) && zaf_16(d + 28) == 1 && zaf_32(d + 20) == ts.size &&
            zaf_32(d + 24) == ts.mtime && zaf_16(d + 30) == (unsigned)size)
            return d;
        free(d);
        if (pass)
            break;
        snprintf(sz, sizeof sz, "%d", size);
        char *argv[] = { "/bin/ttf2font", "-q", "-a", ttf, sz, 0, 0, 0, 0 };
        if (slant) {                    /* ttf2font -q -a -s -n NAME TTF SIZE */
            argv[3] = "-s"; argv[4] = "-n"; argv[5] = (char *)name; argv[6] = ttf; argv[7] = sz;
        }
        int io[3] = { -1, 2, 2 };
        u32 t0 = sys_ticks();
        int pid = sys_spawn(argv[0], argv, io);
        if (pid < 0) {
            *why = "ttf2font cannot be started";
            return 0;
        }
        sys_wait(pid);
        dprintf(1, "displayd: %s drawn smooth at %d lines in %u.%02u s\n", ttf, size, (sys_ticks() - t0) / 100,
                (sys_ticks() - t0) % 100);
    }
    *why = "ttf2font could not draw it";
    return 0;
}
static void tclear(struct tfont *t)
{
    if (t->af) {
        free(t->af->bits);
        free(t->af);
    }
    free(t->z);
    free(t->lat);
    if (t->gs)
        free(t->gs->pool);
    free(t->gs);
    memset(t, 0, sizeof *t);
}
COLD int font_tload(const char *name, int size, int smooth, int cl)
{
    u32 n = strlen(name);
    int ok = n && n < 26 && size > 0 && size <= AF_MAXH;
    for (u32 i = 0; i < n; i++)
        if ((u8)name[i] <= ' ' || (u8)name[i] > 0x7E || name[i] == '/' || name[i] == ':')
            ok = 0;
    if (!ok || (name[0] == '.' && (n == 1 || (n == 2 && name[1] == '.'))))
        return -EINVAL;
    smooth = smooth && DEEP_BM(&scr) && size >= 4;  /* DPYCAP_AAFONT: only the deep screen draws coverage (4+ lines) */
    int k = -1, mine = 0;
    for (int i = 0; i < NTF; i++)
        mine += (tf[i].holders >> cl) & 1;
    for (int i = 0; i < NTF; i++)
        if (tf[i].holders && tf[i].size == size && tf[i].asked == smooth && !strcmp(tf[i].name, name)) {
            if (!((tf[i].holders >> cl) & 1) && mine >= TF_PERCL)
                return -ENOSPC;
            tf[i].holders |= 1u << cl;
            return i + 2;
        } else if (!tf[i].holders && k < 0)
            k = i;
    if (k < 0 || mine >= TF_PERCL)
        return -ENOSPC;                 /* (the table full, or this client holds TF_PERCL already) */
    struct tfont *t = &tf[k];
    static const char dir[] = "/usr/share/fonts/amiga/";
    char path[sizeof dir + 32 + 256], file[256];
    const char *why = 0;
    u32 len;
    strcpy(path, dir);
    strcat(path, name);
    strcat(path, ".font");
    u8 *d = slurp(path, AF_MAXCONTENTS, &len, &why);
    if (d) {                            /* an Amiga font of the name first (D38 "Fonts"), as the desktop's font */
        char sizes[64];
        why = af_contents(d, len, size, file, sizeof file, sizes, sizeof sizes);
        if (why && !strcmp(why, "no such size")) {  /* D122: its nearest size (the smaller on a tie): a bitmap face
                                         * at every text size (docs/d122-workbench-themes.md 3.6) */
            int best = 0;
            for (const char *q = sizes; *q;) {
                int v = 0;
                while (*q >= '0' && *q <= '9') v = v * 10 + (*q++ - '0');
                while (*q && (*q < '0' || *q > '9')) q++;
                int dv = v > size ? v - size : size - v, db = best > size ? best - size : size - best;
                if (v > 0 && (!best || dv < db || (dv == db && v < best)))
                    best = v;
            }
            if (best)
                why = af_contents(d, len, best, file, sizeof file, 0, 0);
        }
        free(d);
        d = 0;
        if (!why) {
            strcpy(path + sizeof dir - 1, file);
            d = slurp(path, AF_MAXFILE, &len, &why);
        }
    } else if (!strcmp(why, "not there") && smooth) {
        if ((t->z = zaf_cached(name, size, &len, &why)) && !(t->lat = calloc(256, sizeof *t->lat))) {
            free(t->z);
            t->z = 0;
            why = "no memory";
        }
        for (u32 i = 0; t->lat && i < zaf_16(t->z + 14); i++) {
            u32 cp = zaf_32(t->z + ZAF_HDR + i * ZAF_REC);
            if (cp < 256)
                t->lat[cp] = (u16)(i + 1);
        }
        if (!t->z && strcmp(why, "not there")) {    /* no smooth file: the font in one bit (D51's) instead */
            dprintf(2, "displayd: font %s %d smooth: %s: drawn in one bit\n", name, size, why);
            d = ttf_cached(name, size, path, &len, &why);
        }
    } else if (!strcmp(why, "not there"))
        d = ttf_cached(name, size, path, &len, &why);
    if (d) {
        t->af = malloc(sizeof *t->af);
        why = t->af ? af_load(d, len, t->af, fast_alloc) : "no memory";
        free(d);
        if (why) {
            free(t->af);
            t->af = 0;
        }
    }
    if (!t->af && !t->z) {
        dprintf(2, "displayd: font %s %d: %s\n", name, size, why ? why : "cannot be read");
        tclear(t);
        return !why || strcmp(why, "not there") ? (why && !strncmp(why, "no memory", 9) ? -ENOMEM : -EINVAL) : -ENOENT;
    }
    strcpy(t->name, name);
    t->size = (u8)size;
    t->asked = (u8)smooth;
    t->holders = 1u << cl;
    dprintf(1, "displayd: font %s %d loaded as %d: %s\n", name, size, k + 2, t->z ? "smooth" : "a bitmap font");
    return k + 2;
}
int font_tfree(int f, int cl)
{
    struct tfont *t = tget(f);
    if (!t || !(t->holders & (1u << cl)))
        return -EINVAL;
    if (!(t->holders &= ~(1u << cl)))
        tclear(t);
    return 0;
}
void font_tdrop(int cl)
{
    for (int i = 0; i < NTF; i++)
        if (tf[i].holders & (1u << cl))
            font_tfree(i + 2, cl);
}

/* ---- D70 stage 12 (docs/d70-zenith.md 28.1): text on an opaque background from ready runs. A Latin-1 glyph's runs
 * are its rows' stretches of ink, each "row, x + 64, length" and a byte a pixel: the offset (coverage x 4; a bitmap
 * font's ink 60) of its colour among the run's 16 mixes. The text's box is filled once (as before), then each glyph's
 * ink is written from its runs: no unpacking of nibbles or bits, nothing done for an empty pixel; a bitmap font's
 * runs are plain fills of the ink's colour (ink over ink is ink: the old way's mask, the same). A smooth glyph's pixel
 * is written straight where no other glyph's ink can be (its own advance, less what its neighbours' ink reaches
 * into); only there it looks at the pixel first, as the old way did everywhere (the background: the table's mix,
 * else blended over the ink there). So the result is the old way's to the pixel, in the same order. A glyph whose
 * ink reaches past its neighbour (more than its advance) makes the run the old way's. Made when a glyph is first
 * drawn so, at most SPMAX bytes of runs a font ---- */
#define SPMAX 49152
#define SP_END 0xFF                     /* (a run's row byte: the glyph's runs end) */
static int sp_adv(const struct tfont *t, u32 cp)       /* the glyph's advance; -1 none (the 8 x 8 stands in) */
{
    const u8 *r;
    if (t->z)
        return (r = trec(t, cp)) ? r[12] : -1;
    return t->af->g[cp].have ? t->af->g[cp].adv : -1;
}
static u8 spt[4096 + 1];                /* a glyph's runs being made */
static u8 spix[4096];                   /* its pixels: rows of its picture's width, from its picture's left */
/* the glyph's runs, its ink's columns from the pen [*lo, *hi) and *solid (1: every pixel of them the ink), or 0:
 * the old way for its runs */
static const u8 *sp_get(struct tfont *t, u32 cp, int h, int *solid, int *lo, int *hi)
{
    if (cp > 255 || t->cfail)
        return 0;
    struct gspans *g = t->gs;
    if (!g && !(g = t->gs = calloc(1, sizeof *g))) {
        t->cfail = 1;
        return 0;
    }
    if (g->st[cp]) {
        *solid = g->st[cp] == 3;
        *lo = g->lo[cp] - 64;
        *hi = g->hi[cp] - 64;
        return g->st[cp] == 2 ? 0 : g->pool + g->off[cp];
    }
    g->st[cp] = 2;
    int adv = sp_adv(t, cp), w, gh, ox, oy;
    if (adv < 0 || adv > 255)
        return 0;
    if (t->z) {                         /* the coverage, 4 bits a pixel */
        const u8 *r = trec(t, cp), *cov = t->z + zaf_32(r + 4);
        w = r[8], gh = r[9], ox = (signed char)r[10], oy = r[11];
        int cs = (w + 1) / 2;
        if (w * gh > (int)sizeof spix)
            return 0;
        for (int j = 0; j < gh; j++)
            for (int i = 0; i < w; i++)
                spix[j * w + i] = (u8)(((cov[j * cs + (i >> 1)] >> (i & 1 ? 0 : 4)) & 15) * 4);
    } else {                            /* every bit of its bytes, as the old way draws them */
        const struct af_glyph *a = &t->af->g[cp];
        const u8 *bits = t->af->bits + a->off;
        w = a->bpr * 8, gh = h, ox = a->kern, oy = 0;
        if (w * gh > (int)sizeof spix)
            return 0;
        for (int r = 0; r < h; r++)
            for (int i = 0; i < w; i++)
                spix[r * w + i] = bits[r * a->bpr + (i >> 3)] << (i & 7) & 0x80 ? 60 : 0;
    }
    u32 k = 0;                          /* the runs: row, x + 64, length, the pixels' offsets */
    int all = 1, l0 = 64, h0 = -64;
    for (int r = 0; r < gh; r++)
        for (int i = 0; i < w;) {
            if (!spix[r * w + i]) {
                i++;
                continue;
            }
            int e = i;
            while (e < w && e - i < 255 && spix[r * w + e])
                all &= spix[r * w + e++] == 60;
            int x0 = ox + i, y0 = oy + r;
            if (x0 < -64 || ox + e > adv + 64 || y0 >= h || k + 3 + (u32)(e - i) >= sizeof spt)
                return 0;               /* (beyond the overhang the old way allows, or below the line: rare) */
            spt[k++] = (u8)y0;
            spt[k++] = (u8)(x0 + 64);
            spt[k++] = (u8)(e - i);
            memcpy(spt + k, spix + r * w + i, (u32)(e - i));
            k += (u32)(e - i);
            if (x0 < l0) l0 = x0;
            if (ox + e > h0) h0 = ox + e;
            i = e;
        }
    spt[k++] = SP_END;
    if (h0 < l0)
        l0 = h0 = 0;                    /* (no ink) */
    if (h0 > 127)
        return 0;                       /* (ink further right of the pen than a run's numbers hold: the old way) */
    if (g->n + k > g->cap) {            /* the pool grows (offsets, not pointers, name the runs) */
        u32 cap = g->cap ? g->cap * 2 : 2048;
        while (cap < g->n + k)
            cap *= 2;
        if (cap > SPMAX)
            cap = SPMAX;
        u8 *np = g->n + k <= cap ? malloc(cap) : 0;
        if (!np)
            return 0;                   /* (full or no memory: this glyph the old way) */
        if (g->pool)
            memcpy(np, g->pool, g->n);
        free(g->pool);
        g->pool = np;
        g->cap = cap;
    }
    memcpy(g->pool + g->n, spt, k);
    g->off[cp] = (u16)g->n;
    g->n += k;
    g->lo[cp] = (u8)(l0 + 64);
    g->hi[cp] = (u8)(h0 + 64);
    g->adv[cp] = (u8)adv;
    {
        const u8 *rf = t->z ? trec(t, cp) : 0;
        g->fr[cp] = (signed char)(rf ? zaf_adv64(t->z, rf) - rf[12] * 64 : 0);
    }
    g->st[cp] = all ? 3 : 1;
    *solid = all;
    *lo = l0;
    *hi = h0;
    return g->pool + g->off[cp];
}
/* the 8 x 8 (the ROM's Topaz and the console's glyphs: fonts 0 and the terminals' "topaz 8") as a bitmap font of the
 * table's kind, for its runs only (made at its first use: 2 KB) */
static struct tfont *t8(void)
{
    static struct tfont t;
    static struct af_font f;
    static u8 bits[256 * 8];
    if (!t.af && !t.cfail) {
        for (u32 c = 0; c < 256; c++) {
            memcpy(bits + c * 8, font_glyph(c), 8);
            f.g[c] = (struct af_glyph){ (unsigned short)(c * 8), 8, 1, 0, 8,
                                        (u8)(c >= 32 && !(c >= 0x7F && c < 0xA0)), 0 };   /* (Topaz's own glyphs; the
                                         * others come from the Unicode font, read later: the old way) */
        }
        f.h = 8;
        f.base = 6;
        f.xsize = 8;
        f.bits = bits;
        t.af = &f;
    }
    return &t;
}
#define SPN 160                         /* glyphs a batch (a longer run: in batches) */
/* the run from its glyphs' runs, if every glyph in the clip's columns has them -> 1 (drawn), 0 (the old way). The
 * glyphs are looked up once (a run of up to SPN glyphs, a terminal's line); a longer one twice */
static int spans_run(struct bm *b, int x, int y, struct tfont *t, int h, int base, const u8 *s, u32 n, u32 fg, u32 bg,
                     int attr, const struct rect *c, const struct rect *ci, int opaque)
{
    static struct dpglyph g[SPN];
    static u16 goff[SPN];
    static struct dpmix bmix, nmix;     /* (a bitmap font's: only c[15], the ink; no background: every pixel blended) */
    const struct rect *cl = t->z ? ci : c;      /* (a smooth glyph's ink past the box too, as the old way: within ci) */
    int px = x, solid, lo, hi, pa = 64, phi = 0, k = 0, more = 0, pen = 0, fk = fr_k(attr), fr = attr & TA_FRAC;
#ifdef ZT_PROFILE
    extern u32 tprofx[6];
    u32 tq0 = sys_hrtime(), tq1, tq2;
#endif
    for (u32 i = 0; i < n && px - 64 < cl->x1;) {   /* (a glyph's ink may start up to 64 left of its pen) */
        u32 cp = s[i];
        const u8 *sp;
        int a;
        struct gspans *gg = t->gs;
        if (cp < 0x80)
            i++;
        else
            cp = next_cp(s, n, &i);
        if (gg && cp < 256 && (gg->st[cp] & 1)) {      /* (made: from its tables, no call) */
            sp = gg->pool + gg->off[cp];
            solid = gg->st[cp] == 3;
            lo = gg->lo[cp] - 64;
            hi = gg->hi[cp] - 64;
            a = gg->adv[cp];
        } else {
            if (!(sp = sp_get(t, cp, h, &solid, &lo, &hi)))
                return 0;
            a = sp_adv(t, cp);
        }
        if (t->z && (hi - a > a || -lo > pa || phi - pa > a))
            return 0;                   /* (ink that reaches past a neighbour: the old way's order of blends) */
        int st = fr ? fr_step(t, cp, a, fk, &pen) : a;     /* (D107: TA_FRAC's whole step from the pen) */
        if (k < SPN) {                  /* straight where no glyph drawn before can have ink: right of the previous
                                         * glyph's ink, left of this one's advance; the rest looked at first (no
                                         * background: everywhere) */
            int prev = phi - pa;
            struct dpglyph *q = &g[k];
            goff[k++] = (u16)(sp - t->gs->pool);    /* (an offset: a later new glyph may move the pool) */
            q->x = (short)px;
            q->s0 = (short)(opaque ? px + (prev > 0 ? prev : 0) : -32768);
            q->s1 = (short)(opaque ? px + st : -32768);
            q->lo = (signed char)lo;
            q->hi = (signed char)hi;
            q->solid = (u8)solid;
        } else
            more = 1;
        pa = st;
        phi = hi;
        px += st;
    }
    for (int q = 0; q < k; q++)         /* (the pool settled: every glyph of the run is made) */
        g[q].s = t->gs->pool + goff[q];
    struct dpmix *m = &bmix;
    if (t->z) {
        if (!mix.a[15])
            dp_mixinit(&mix, gamma_aa);
        if (opaque) {
            dp_mixset(&mix, fg & 0xFFFFFFu, bg & 0xFFFFFFu);
            m = &mix;
        } else {                        /* (over a picture: a background no pixel has, so each is blended) */
            nmix = mix;
            nmix.fg = fg & 0xFFFFFFu;
            nmix.bg = DP_NOBG;
            nmix.c[15] = fg & 0xFFFFFFu;    /* (a glyph all of whose ink is full coverage is drawn "solid": the ink,
                                         * as over(fg at 255) gives) */
            m = &nmix;
        }
    } else
        bmix.c[15] = fg & 0xFFFFFFu;
#ifdef ZT_PROFILE
    tq1 = sys_hrtime();
#endif
    if (opaque)
        bm_rfill(b, c, bg | 0xFF000000u);   /* the box once (the old way's fill) */
#ifdef ZT_PROFILE
    tq2 = sys_hrtime();
#endif
    bm_spans(b, y, h, g, k, cl, m);
    nglyphs += (u32)k;
#ifdef ZT_PROFILE
    tprofx[0] += tq1 - tq0;
    tprofx[1] += tq2 - tq1;
    tprofx[2] += sys_hrtime() - tq2;
    tprofx[3]++;
#endif
    if (more) {                         /* (past SPN glyphs: the rest looked up again, in batches) */
        px = x, pa = 64, phi = 0, k = 0, pen = 0;
        u32 done = 0;
        for (u32 i = 0; i < n && px - 64 < cl->x1;) {
            u32 cp = next_cp(s, n, &i);
            const u8 *sp = sp_get(t, cp, h, &solid, &lo, &hi);
            int a = sp_adv(t, cp), prev = phi - pa;
            if (fr && a >= 0)
                a = fr_step(t, cp, a, fk, &pen);
            if (++done > SPN) {
                g[k++] = (struct dpglyph){ sp, (short)px, (short)(opaque ? px + (prev > 0 ? prev : 0) : -32768),
                                           (short)(opaque ? px + a : -32768), (signed char)lo, (signed char)hi,
                                           (u8)solid, 0 };
                if (k == SPN) {
                    bm_spans(b, y, h, g, k, cl, m);
                    nglyphs += (u32)k;
                    k = 0;
                }
            }
            pa = a;
            phi = hi;
            px += a;
        }
        if (k)
            bm_spans(b, y, h, g, k, cl, m);
        nglyphs += (u32)k;
    }
    if (attr & TA_UNDER) {              /* (the old way's line: the row under the baseline across the box) */
        int ul = base + 1 < h ? base + 1 : h - 1;
        struct rect u = { c->x0, (s16)(y + ul), c->x1, (s16)(y + ul + 1) }, uc;
        if (r_and(&uc, &u, c))
            bm_rfill(b, &uc, fg | 0xFF000000u);
    }
    return 1;
}

/* O_RTEXT (proto.h): n bytes of UTF-8 at (x, y) in font f, RGB fg on bg (0xAARRGGBB: A 0 none, 255 the box, between
 * blended), clipped to clip (a part of the text's box) and the bitmap */
void font_rrun(struct bm *b, int x, int y, int f, const u8 *s, u32 n, int tw, u32 fg, u32 bg, int attr,
               const struct rect *clip)
{
    if (!DEEP_BM(b) || !b->p)
        return;
    struct tfont *t = tget(f);
    const struct af_font *F = afof(f);
    int h = font_rh(f);
    if (attr & TA_TURN) {               /* (D107) a smooth font turned; a bitmap one upright from its box's top */
        if (t && t->z) {
            font_rturn(b, x, y, t, s, n, fg | 0xFF000000u, attr, clip);
            return;
        }
        y -= F ? F->base : 6;
        bg = 0;
        attr &= ~(TA_TURN | TA_FRAC | TA_INV | TA_UNDER);
    }
    if (attr & TA_INV) { u32 tt = fg; fg = bg; bg = tt; }
    struct rect box = { (s16)x, (s16)y, (s16)(x + (tw < 8192 ? tw : 8192)), (s16)(y + h) }, c, ci,
                all = { 0, 0, (s16)b->w, (s16)b->h };
    int inbox = r_and(&c, clip, &box) && r_and(&c, &c, &all);  /* c: the box's part (its background, a bitmap font) */
    if (!r_and(&ci, clip, &all) || !r_and(&ci, &ci, &(struct rect){ (s16)(x - 64), (s16)y, (s16)(box.x1 + 64),
                                                                    (s16)(y + h) }))
        return;                         /* ci: where a smooth glyph's ink may go (past the box by its overhang) */
    if (!inbox && !(t && t->z))
        return;
    u32 ba = bg >> 24;
    fg |= 0xFF000000u;
    if (ba && ba < 255) {               /* a see-through background: blended first, the text over it */
        if (inbox)
            bm_rfill(b, &c, bg);
        ba = 0;
    }
    u32 bgo = ba ? bg & 0xFFFFFFu : DP_NOBG;    /* (deep.h: an opaque bg has its top byte clear) */
    int base = t && t->z ? (int)zaf_16(t->z + 10) : F ? F->base : 6;
    struct tfont *ts = t ? t : !F && h == 8 ? t8() : 0;    /* (the 8 x 8: its own runs too) */
    if (!inbox)
        c = (struct rect){ 0, 0, 0, 0 };    /* (no part of the box: no fill, no underline) */
    if (ts && (ts->z || (!(attr & TA_BOLD) && inbox)) && (!ba || inbox) &&
        spans_run(b, x, y, ts, h, base, s, n, fg, bg, attr, &c, &ci, ba != 0))
        return;                         /* D70 stage 12: ready runs (an opaque background, every glyph clean) */
    if (t && t->z) {                    /* smooth: the box's background once, each glyph's coverage over it */
        if (ba && inbox)
            bm_rfill(b, &c, bg | 0xFF000000u);
        if (!mix.a[15])
            dp_mixinit(&mix, gamma_aa);
        int px = x, pen = 0, fk = fr_k(attr);
        for (u32 i = 0; i < n && px - 64 < ci.x1;) {     /* (a glyph's ink may start up to 64 left of its pen) */
            u32 cp = next_cp(s, n, &i);
            const u8 *r = trec(t, cp);
            if (!r) {                   /* the 8 x 8 stands in, its baseline (line 6) on the font's */
                memset(zm, 0, 8 * MB);
                put_glyph(zm, font_glyph(cp), 1, 8, 0, px & 7, 8, 2);
                int gy = y + base - 6;
                struct rect g = { (s16)px, (s16)gy, (s16)(px + 8), (s16)(gy + 8) }, gc;
                if (r_and(&gc, &ci, &g))        /* (the clip's rows only: the mask from its first) */
                    bm_rmask(b, px >> 3, gc.y0, gc.y1 - gc.y0, zm + (gc.y0 - gy) * MB, MB, gc.x0, gc.x1, fg, DP_NOBG);
                px += (attr & TA_FRAC) ? fr_step(t, cp, 8, fk, &pen) : 8;
                nglyphs++;
                continue;
            }
            int gx = px + (signed char)r[10], gy = y + r[11];
            struct rect g = { (s16)gx, (s16)gy, (s16)(gx + r[8]), (s16)(gy + r[9]) }, gc;
            if (r[8] && r[9] && r_and(&gc, &ci, &g))
                bm_cov(b, gx, gy, t->z + zaf_32(r + 4), (r[8] + 1) / 2, &gc, &mix, fg & 0xFFFFFFu, bgo);
            px += (attr & TA_FRAC) ? fr_step(t, cp, r[12], fk, &pen) : r[12];
            nglyphs++;
        }
        if ((attr & TA_UNDER) && inbox) {
            int ul = base + 1 < h ? base + 1 : h - 1;
            struct rect u = { c.x0, (s16)(y + ul), c.x1, (s16)(y + ul + 1) }, uc;
            if (r_and(&uc, &u, &c))
                bm_rfill(b, &uc, fg);
        }
        return;
    }
    int fh = F ? F->h : 8, r0 = c.y0 - y, rows = c.y1 - c.y0, ul = base + 1 < fh ? base + 1 : fh - 1;
    for (int sx = c.x0; sx < c.x1;) {           /* a bitmap font: a strip of at most MB bytes, as font_run */
        int bx0 = sx >> 3, ex = (bx0 + MB) * 8 < c.x1 ? (bx0 + MB) * 8 : c.x1, nb = ((ex + 7) >> 3) - bx0;
        int left = bx0 * 8, px = x;
        memset(zm, 0, (u32)rows * MB);
        for (u32 i = 0; i < n && px - 64 < ex;) {
            u32 cp = next_cp(s, n, &i);
            if (F && cp < 256 && F->g[cp].have) {
                const struct af_glyph *g = &F->g[cp];
                int gx = px + g->kern;
                if (g->bpr && gx + g->w > left && gx < ex)
                    put_glyph(zm, F->bits + g->off, g->bpr, fh, r0, gx - left, rows, nb);
                px += g->adv;
            } else {
                if (px + 8 > left && px < ex)
                    put_glyph(zm, font_glyph(cp), 1, 8, r0 - (base - 6), px - left, rows, nb);
                px += 8;
            }
            nglyphs++;
        }
        if (attr & (TA_BOLD | TA_UNDER))
            for (int r = 0; r < rows; r++) {
                u8 *m = zm + r * MB;
                if ((attr & TA_UNDER) && r0 + r == ul)
                    memset(m, 0xFF, (u32)nb);
                else if (attr & TA_BOLD)
                    for (int q = nb - 1; q >= 0; q--)
                        m[q] = (u8)(m[q] | m[q] >> 1 | (q ? m[q - 1] << 7 : 0));
            }
        bm_rmask(b, bx0, c.y0, rows, zm, MB, sx, ex, fg & 0xFFFFFFu, bgo);
        sx = ex;
    }
}
/* the gamma in tenths (10-30; 0 the default 1.2): smooth text drawn from now on */
void font_gamma(int tenths)
{
    gamma_aa = gammas[tenths >= 10 && tenths <= 30 ? tenths - 10 : 2];
    memset(&mix, 0, sizeof mix);        /* (dp_mixinit runs again at the next smooth run) */
}
/* the bytes of whole characters of s (n bytes) within maxw pixels in f (O_RTEXT's), their width in *w */
u32 font_rfit(int f, const u8 *s, u32 n, int maxw, int *w)
{
    u32 i = 0, k = 0;
    int px = 0;
    while (i < n) {
        u32 j = i;
        next_cp(s, n, &j);
        int cw = font_rw(f, s + i, j - i);
        if (px + cw > maxw)
            break;
        px += cw;
        i = j;
        k = i;
    }
    *w = px;
    return k;
}
#endif
