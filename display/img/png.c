/* SPDX-License-Identifier: GPL-2.0-only */
/* The PNG decoder (DESIGN D70, docs/d70-zenith.md 6; png.h). The rows are unfiltered as the inflater gives them, so
 * the compressed data is never held whole: the work memory is the inflater (about 11 KB), its 32 KB window and two
 * rows. */
#include "png.h"
#include "miniz_tinfl.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

static u32 crctab[256];
static u32 crc32(const u8 *p, u32 n)
{
    if (!crctab[1])
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
            crctab[i] = c;
        }
    u32 c = 0xFFFFFFFFu;
    while (n--)
        c = crctab[(c ^ *p++) & 255] ^ c >> 8;
    return c ^ 0xFFFFFFFFu;
}

int png_kind(const u8 *f, unsigned n)
{
    static const u8 sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    if (n < 8)
        return 0;
    for (int i = 0; i < 8; i++)
        if (f[i] != sig[i])
            return 0;
    return 1;
}

/* Adam7's passes: first column, first row, the steps across and down */
static const u8 a7[7][4] = { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 },
                             { 1, 0, 2, 2 }, { 0, 1, 1, 2 } };

struct dec {
    struct png *p;
    int chans;                  /* samples a pixel */
    u32 bpp;                    /* bytes a whole pixel for the filters (at least 1) */
    int npal;
    u8 pal[256][4];             /* RGBA */
    int trns;                   /* a tRNS for grey or RGB was given */
    u16 tkey[3];                /* its sample values */
    int pass;                   /* 0-6 (interlaced) or 0 */
    u32 pw, ph;                 /* the pass's size */
    u32 rowbytes;               /* a pass row's bytes without the filter byte */
    u32 y;                      /* the pass's row being filled */
    u32 got;                    /* bytes of it (the filter byte first) */
    u8 *cur, *prev;             /* rowbytes + 1 each */
    int done;                   /* every row is in */
    const char *err;
};

static void pass_start(struct dec *d)
{
    struct png *p = d->p;
    for (;;) {
        if (!(p->flags & PNG_LACE)) {
            if (d->pass > 0) {
                d->done = 1;
                return;
            }
            d->pw = (u32)p->w, d->ph = (u32)p->h;
        } else {
            if (d->pass > 6) {
                d->done = 1;
                return;
            }
            const u8 *a = a7[d->pass];
            d->pw = (u32)p->w > a[0] ? ((u32)p->w - a[0] + a[2] - 1) / a[2] : 0;
            d->ph = (u32)p->h > a[1] ? ((u32)p->h - a[1] + a[3] - 1) / a[3] : 0;
        }
        if (d->pw && d->ph)
            break;
        d->pass++;              /* an empty pass has no rows, not even filter bytes */
    }
    d->rowbytes = (d->pw * (u32)d->chans * (u32)p->depth + 7) / 8;
    d->y = 0;
    d->got = 0;
    for (u32 i = 0; i <= d->rowbytes; i++)
        d->prev[i] = 0;
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* sample i (0..) of the unfiltered row r at the picture's depth */
static u32 sample(const struct dec *d, const u8 *r, u32 i)
{
    int dep = d->p->depth;
    if (dep == 8)
        return r[i];
    if (dep == 16)
        return (u32)r[2 * i] << 8 | r[2 * i + 1];
    u32 bit = i * (u32)dep;
    return (u32)(r[bit >> 3] >> (8 - dep - (bit & 7))) & ((1u << dep) - 1);
}

/* the finished row: unfiltered, then its pixels into the picture */
static void row_done(struct dec *d)
{
    struct png *p = d->p;
    u8 *r = d->cur + 1, *q = d->prev + 1;
    u32 n = d->rowbytes, b = d->bpp;
    switch (d->cur[0]) {
    case 0: break;
    case 1: for (u32 i = b; i < n; i++) r[i] = (u8)(r[i] + r[i - b]); break;
    case 2: for (u32 i = 0; i < n; i++) r[i] = (u8)(r[i] + q[i]); break;
    case 3:
        for (u32 i = 0; i < n; i++)
            r[i] = (u8)(r[i] + (((i >= b ? r[i - b] : 0) + q[i]) >> 1));
        break;
    case 4:
        for (u32 i = 0; i < n; i++)
            r[i] = (u8)(r[i] + paeth(i >= b ? r[i - b] : 0, q[i], i >= b ? q[i - b] : 0));
        break;
    default:
        d->err = "a row has an unknown filter";
        return;
    }
    u32 x0 = 0, dx = 1, py = d->y;
    if (p->flags & PNG_LACE) {
        const u8 *a = a7[d->pass];
        x0 = a[0], dx = a[2], py = a[1] + d->y * a[3];
    }
    int dep = p->depth, ct = p->ctype;
    u32 mx = (1u << (dep == 16 ? 8 : dep)) - 1;     /* the largest sample after 16 bits are cut to 8 */
    u8 *o = p->rgba + ((u32)py * (u32)p->w + x0) * 4;
    for (u32 x = 0; x < d->pw; x++, o += dx * 4) {
        u32 v[4], s = (u32)d->chans * x, a = 255;
        for (int k = 0; k < d->chans; k++)
            v[k] = sample(d, r, s + (u32)k);
        if (ct == 3) {
            const u8 *c = v[0] < (u32)d->npal ? d->pal[v[0]] : (const u8 *)"\0\0\0\377";
            o[0] = c[0], o[1] = c[1], o[2] = c[2], o[3] = c[3];
            continue;
        }
        if (d->trns && (ct == 0 ? v[0] == d->tkey[0] : v[0] == d->tkey[0] && v[1] == d->tkey[1] &&
                                                           v[2] == d->tkey[2]))
            a = 0;
        for (int k = 0; k < d->chans; k++) {   /* to 8 bits: 16 by the high byte, under 8 by scaling */
            u32 t = dep == 16 ? v[k] >> 8 : v[k];
            v[k] = dep >= 8 ? t : t * 255 / mx;
        }
        if (ct == 0 || ct == 4) {
            o[0] = o[1] = o[2] = (u8)v[0];
            o[3] = (u8)(ct == 4 ? v[1] : a);
        } else {
            o[0] = (u8)v[0], o[1] = (u8)v[1], o[2] = (u8)v[2];
            o[3] = (u8)(ct == 6 ? v[3] : a);
        }
    }
    u8 *t = d->cur;             /* this row is the next one's "previous" */
    d->cur = d->prev, d->prev = t;
    d->got = 0;
    if (++d->y == d->ph) {
        d->pass++;
        pass_start(d);
    }
}

/* n inflated bytes into the rows */
static void take(struct dec *d, const u8 *s, size_t n)
{
    while (n && !d->done && !d->err) {
        u32 room = d->rowbytes + 1 - d->got, k = n < room ? (u32)n : room;
        for (u32 i = 0; i < k; i++)
            d->cur[d->got + i] = s[i];
        d->got += k, s += k, n -= k;
        if (d->got == d->rowbytes + 1)
            row_done(d);
    }
}

struct inf {
    tinfl_decompressor *t;
    u8 *win;                    /* TINFL_LZ_DICT_SIZE: the output wraps around it */
    size_t ofs;
    int end;                    /* the stream ended (TINFL_STATUS_DONE) */
};

/* the next piece of the zlib stream; more: other IDAT chunks may follow -> 0, or the reason */
static const char *feed(struct inf *z, struct dec *d, const u8 *in, size_t n, int more)
{
    while (!z->end && !d->done && !d->err) {
        size_t ib = n, ob = TINFL_LZ_DICT_SIZE - z->ofs;
        tinfl_status st = tinfl_decompress(z->t, in, &ib, z->win, z->win + z->ofs, &ob,
                                           TINFL_FLAG_PARSE_ZLIB_HEADER | (more ? TINFL_FLAG_HAS_MORE_INPUT : 0));
        in += ib, n -= ib;
        take(d, z->win + z->ofs, ob);
        z->ofs = (z->ofs + ob) & (TINFL_LZ_DICT_SIZE - 1);
        if (st == TINFL_STATUS_DONE)
            z->end = 1;
        else if (st < 0 && st != TINFL_STATUS_FAILED_CANNOT_MAKE_PROGRESS)
            return st == TINFL_STATUS_ADLER32_MISMATCH ? "the compressed data's checksum is wrong"
                                                        : "the compressed data is damaged";
        else if (st == TINFL_STATUS_NEEDS_MORE_INPUT || st == TINFL_STATUS_FAILED_CANNOT_MAKE_PROGRESS) {
            if (!n)
                break;          /* the next IDAT, or the end */
        }
    }
    return d->err;
}

const char *png_decode(const u8 *f, unsigned n, struct png *p, void *(*alloc)(unsigned), void (*release)(void *))
{
    struct dec *d = 0;
    struct inf z = { 0, 0, 0, 0 };
    const char *why = 0;
    int seen_ihdr = 0, seen_plte = 0, in_idat = 0, idat_over = 0, seen_idat = 0;
    p->rgba = 0;
    if (!png_kind(f, n))
        return "not a PNG file";
    u32 o = 8;
    if (!(d = alloc(sizeof *d)))
        return "out of memory";
    for (u32 i = 0; i < sizeof *d; i++)
        ((u8 *)d)[i] = 0;
    d->p = p;
    for (;;) {
        if (n - o < 12) {
            why = seen_idat ? 0 : "the file ends before the picture";
            break;
        }
        u32 len = be32(f + o), type = be32(f + o + 4);
        const u8 *c = f + o + 8;
        if (len > 0x7FFFFFFFu || len > n - o - 12) {
            why = seen_idat ? 0 : "a chunk is longer than the file";
            break;
        }
        if (crc32(f + o + 4, len + 4) != be32(c + len)) {
            why = "a chunk's checksum is wrong";
            break;
        }
        o += len + 12;
        if (!seen_ihdr && type != 0x49484452u) {
            why = "the header (IHDR) is not first";
            break;
        }
        if (in_idat && type != 0x49444154u)
            in_idat = 0, idat_over = 1;
        if (type == 0x49484452u) {                          /* IHDR */
            if (seen_ihdr || len != 13) {
                why = "a damaged header (IHDR)";
                break;
            }
            seen_ihdr = 1;
            u32 w = be32(c), h = be32(c + 4);
            int dep = c[8], ct = c[9];
            if (!w || !h || w > PNG_MAXW || h > PNG_MAXH) {
                why = "the picture is too big (at most 4096 x 4096)";
                break;
            }
            if (w * h > PNG_MAXBYTES / 4) {
                why = "the picture is too big for the memory allowed (16 MB)";
                break;
            }
            int ok = (ct == 0 && (dep == 1 || dep == 2 || dep == 4 || dep == 8 || dep == 16)) ||
                     (ct == 3 && (dep == 1 || dep == 2 || dep == 4 || dep == 8)) ||
                     ((ct == 2 || ct == 4 || ct == 6) && (dep == 8 || dep == 16));
            if (!ok || c[10] || c[11] || c[12] > 1) {
                why = "an unknown kind of PNG (colour type, depth or method)";
                break;
            }
            p->w = (int)w, p->h = (int)h, p->depth = dep, p->ctype = ct;
            p->flags = c[12] ? PNG_LACE : 0;
            if (ct == 4 || ct == 6)
                p->flags |= PNG_ALPHA;
            d->chans = ct == 2 ? 3 : ct == 4 ? 2 : ct == 6 ? 4 : 1;
            d->bpp = ((u32)d->chans * (u32)dep + 7) / 8;
        } else if (type == 0x504C5445u) {                   /* PLTE */
            if (seen_plte || seen_idat || !len || len % 3 || len / 3 > 256 || p->ctype == 0 || p->ctype == 4 ||
                (p->ctype == 3 && len / 3 > (1u << p->depth))) {
                why = "a damaged palette (PLTE)";
                break;
            }
            seen_plte = 1;
            d->npal = (int)(len / 3);
            for (int i = 0; i < d->npal; i++)
                d->pal[i][0] = c[3 * i], d->pal[i][1] = c[3 * i + 1], d->pal[i][2] = c[3 * i + 2], d->pal[i][3] = 255;
        } else if (type == 0x74524E53u) {                   /* tRNS */
            if (seen_idat || p->ctype == 4 || p->ctype == 6)
                continue;       /* misplaced or not allowed: ignored, as an ancillary chunk may be */
            if (p->ctype == 3) {
                if (!seen_plte || len > (u32)d->npal) {
                    why = "a damaged transparency (tRNS)";
                    break;
                }
                for (u32 i = 0; i < len; i++)
                    d->pal[i][3] = c[i];
            } else {
                u32 want = p->ctype == 0 ? 2 : 6;
                if (len != want) {
                    why = "a damaged transparency (tRNS)";
                    break;
                }
                for (u32 i = 0; i < want / 2; i++)
                    d->tkey[i] = (u16)(c[2 * i] << 8 | c[2 * i + 1]);
                d->trns = 1;
            }
            p->flags |= PNG_ALPHA;
        } else if (type == 0x49444154u) {                   /* IDAT */
            if (idat_over) {
                why = "the picture's data (IDAT) is split by other chunks";
                break;
            }
            if (p->ctype == 3 && !seen_plte) {
                why = "a palette picture without a palette";
                break;
            }
            if (!seen_idat) {   /* the work memory and the picture, at the first IDAT */
                seen_idat = in_idat = 1;
                u32 rb = ((u32)p->w * (u32)d->chans * (u32)p->depth + 7) / 8 + 1;
                d->cur = alloc(rb);
                d->prev = alloc(rb);
                z.t = alloc(sizeof *z.t);
                z.win = alloc(TINFL_LZ_DICT_SIZE);
                p->rgba = alloc((u32)p->w * (u32)p->h * 4);
                if (!d->cur || !d->prev || !z.t || !z.win || !p->rgba) {
                    why = "out of memory";
                    break;
                }
                u8 *q = p->rgba;
                for (u32 i = (u32)p->w * (u32)p->h * 4; i; i--)
                    *q++ = 0;
                tinfl_init(z.t);
                pass_start(d);
            }
            if ((why = feed(&z, d, c, len, 1)) != 0)
                break;
        } else if (type == 0x49454E44u) {                   /* IEND */
            break;
        } else if (!(type & 0x20000000u)) {                 /* an unknown critical chunk (upper-case first letter) */
            why = "an unknown critical chunk";
            break;
        }
    }
    if (!why && !seen_idat)
        why = "no picture data (IDAT)";
    if (!why && !d->done && !z.end)
        why = feed(&z, d, 0, 0, 0);     /* the stream's end: whatever is still in the inflater */
    if (!why && !d->done)
        p->flags |= PNG_CUT;
    if (why && p->rgba) {
        release(p->rgba);
        p->rgba = 0;
    }
    if (z.win) release(z.win);
    if (z.t) release(z.t);
    if (d->cur) release(d->cur);
    if (d->prev) release(d->prev);
    release(d);
    return why;
}
