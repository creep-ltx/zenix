/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-archive's archives (DESIGN D71 12.2, docs/d71-zenith-tools.md): the kinds, the tar and gz readers (written from
 * POSIX's ustar, GNU's long names, pax's path records and RFC 1952), the inflated stream a tar.gz is read through, and
 * the writers (zip with zdefl, tar, tar.gz, gz). LhA and LZX are D33's readers, zip Ahiru's core reader: no second
 * copy. Every length from the archive is checked; a name that would lead out of the folder is refused. */
#include "libz.h"
#include "miniz.h"
#include "arcz.h"
#include "arcread.h"
#include "zip.h"
#include "zdefl.h"

typedef unsigned char u8;
int (*az_progress)(unsigned long bytes);

/* ---- names ---- */
int az_safe(const char *n)
{
    if (!n[0] || n[0] == '/' || n[0] == '\\' || strchr(n, ':')) return 0;   /* (':' an Amiga device: DH0:x) */
    for (const char *p = n; *p;) {
        const char *e = p;
        while (*e && *e != '/') e++;
        if (e - p == 2 && p[0] == '.' && p[1] == '.') return 0;
        for (const char *c = p; c < e; c++)
            if ((u8)*c < 0x20 || *c == 0x7F || *c == '\\') return 0;
        p = *e ? e + 1 : e;
    }
    return 1;
}
/* a member's date is an AmigaDOS datestamp, local time as zip's, LhA's and LZX's are (DESIGN D128): tar's and gzip's UTC
 * is turned into it here, and a member's back where one is written */
static void datestamp(u32 t, struct arcent *e)  /* Unix time -> AmigaDOS days since 1978, minutes, ticks */
{
    t = t ? zlocal(t) : 0;
    if (t < 252460800u) { e->days = e->mins = e->ticks = 0; return; }
    t -= 252460800u;
    e->days = (long)(t / 86400u);
    e->mins = (long)(t % 86400u / 60u);
    e->ticks = (long)(t % 60u * 50u);
}
static u32 unixtime(const struct arcent *e)
{
    if (!e->days && !e->mins && !e->ticks) return 0;
    return zutc(((u32)e->days + 2922u) * 86400u + (u32)e->mins * 60u + (u32)e->ticks / 50u);
}

/* ---- the file as a source ---- */
static long file_read(void *ctx, unsigned long off, void *buf, long n)
{
    struct azarc *a = ctx;
    long got = 0;
    if (sys_lseek(a->fd, (int)off, 0) < 0) return -1;
    while (got < n) {
        int r = sys_read(a->fd, (char *)buf + got, (u32)(n - got));
        if (r < 0) return -1;
        if (r == 0) break;
        got += r;
    }
    return got;
}

/* ---- an inflated stream (tar.gz, gz): read forward; a read behind starts it again ---- */
#define GZIN 4096
struct gzs {
    struct azarc *a;
    unsigned long start, foff;          /* the deflate data's offset in the file; the next byte to read */
    tinfl_decompressor d;
    u8 in[GZIN];
    u32 in_n, in_p;
    int eof, done, err;
    u8 *dict;                           /* TINFL_LZ_DICT_SIZE: the output, circular */
    u32 dofs, seg, segn, used;          /* the last run decoded: dict[seg .. seg + segn), used of it */
    unsigned long pos;                  /* the stream's offset of dict[seg + used] */
    u32 crc, total;
};
static int gz_header(struct azarc *a, unsigned long at, unsigned long *start, char *name, int room)
{
    u8 h[10];
    if (file_read(a, at, h, 10) != 10 || h[0] != 0x1F || h[1] != 0x8B) return ARC_ECORRUPT;
    if (h[2] != 8 || (h[3] & 0xE0)) return ARC_EUNSUP;
    unsigned long o = at + 10;
    if (h[3] & 4) {                     /* FEXTRA */
        u8 x[2];
        if (file_read(a, o, x, 2) != 2) return ARC_ECORRUPT;
        o += 2 + (x[0] | (u32)x[1] << 8);
    }
    for (int f = 8; f <= 16; f += 8)    /* FNAME, FCOMMENT: ended by a 0 */
        if (h[3] & f) {
            int k = 0;
            for (;;) {
                u8 c;
                if (o >= a->size || file_read(a, o++, &c, 1) != 1) return ARC_ECORRUPT;
                if (!c) break;
                if (f == 8 && name && k < room - 1) name[k++] = (char)c;
            }
            if (f == 8 && name) name[k] = 0;
        }
    if (h[3] & 2) o += 2;               /* FHCRC */
    if (o + 8 > a->size) return ARC_ECORRUPT;
    *start = o;
    return ARC_OK;
}
static void gz_restart(struct gzs *g)
{
    tinfl_init(&g->d);
    g->foff = g->start;
    g->in_n = g->in_p = 0;
    g->eof = g->done = g->err = 0;
    g->dofs = g->seg = g->segn = g->used = 0;
    g->pos = 0;
    g->crc = 0;
    g->total = 0;
}
static int gz_more(struct gzs *g)        /* the next run decoded -> 1, 0 the end, < 0 an error */
{
    while (!g->done && !g->err) {
        if (g->in_p == g->in_n && !g->eof) {
            long r = file_read(g->a, g->foff, g->in, GZIN);
            if (r < 0) return g->err = ARC_EREAD;
            g->in_n = (u32)r;
            g->in_p = 0;
            g->foff += (u32)r;
            if (r < GZIN) g->eof = 1;
        }
        size_t inb = g->in_n - g->in_p, outb = TINFL_LZ_DICT_SIZE - g->dofs;
        tinfl_status st = tinfl_decompress(&g->d, g->in + g->in_p, &inb, g->dict, g->dict + g->dofs, &outb,
                                           g->eof ? 0 : TINFL_FLAG_HAS_MORE_INPUT);
        g->in_p += (u32)inb;
        if (st < 0) return g->err = ARC_ECORRUPT;
        if (st == TINFL_STATUS_NEEDS_MORE_INPUT && g->eof && g->in_p == g->in_n) return g->err = ARC_ECORRUPT;
        if (outb) {
            g->crc = zdefl_crc(g->crc, g->dict + g->dofs, (u32)outb);
            g->total += (u32)outb;
            g->seg = g->dofs;
            g->segn = (u32)outb;
            g->used = 0;
            g->dofs = (g->dofs + (u32)outb) & (TINFL_LZ_DICT_SIZE - 1);
        }
        if (st == TINFL_STATUS_DONE) {  /* the trailer: CRC-32 and the size, little-endian */
            g->done = 1;
            u8 t[8];
            unsigned long at = g->foff - (g->in_n - g->in_p);
            if (file_read(g->a, at, t, 8) != 8) return g->err = ARC_ECORRUPT;
            u32 c = t[0] | (u32)t[1] << 8 | (u32)t[2] << 16 | (u32)t[3] << 24;
            u32 n = t[4] | (u32)t[5] << 8 | (u32)t[6] << 16 | (u32)t[7] << 24;
            if (c != g->crc || n != g->total) return g->err = ARC_ECRC;
            unsigned long next;         /* another member after it (cat a.gz b.gz, pigz): its bytes go on; zeros or
                                         * anything else after the last one is padding, as gzip has it */
            if (at + 18 < g->a->size && gz_header(g->a, at + 8, &next, 0, 0) == ARC_OK) {
                tinfl_init(&g->d);
                g->foff = next;
                g->in_n = g->in_p = 0;
                g->eof = g->done = 0;
                g->crc = g->total = 0;
            }
        }
        if (outb) return 1;
    }
    return g->err ? g->err : 0;
}
static long gz_read(void *ctx, unsigned long off, void *buf, long n)
{
    struct gzs *g = ctx;
    if (off < g->pos) gz_restart(g);
    long got = 0;
    while (got < n) {
        if (g->used == g->segn) {
            int r = gz_more(g);
            if (r < 0) return -1;
            if (r == 0) break;
        }
        u32 k = g->segn - g->used;
        if (g->pos < off) {             /* skipped */
            if (k > off - g->pos) k = (u32)(off - g->pos);
        } else {
            if (k > (u32)(n - got)) k = (u32)(n - got);
            memcpy((u8 *)buf + got, g->dict + g->seg + g->used, k);
            got += k;
        }
        g->used += k;
        g->pos += k;
    }
    return got;
}

/* ---- kinds ---- */
int az_kind_by_name(const char *p)
{
    if (zext(p, ".tar.gz") || zext(p, ".tgz")) return AZ_TGZ;
    if (zext(p, ".tar")) return AZ_TAR;
    if (zext(p, ".gz")) return AZ_GZ;
    if (zext(p, ".zip")) return AZ_ZIP;
    if (zext(p, ".lha") || zext(p, ".lzh")) return AZ_LHA;
    if (zext(p, ".lzx")) return AZ_LZX;
    return AZ_NONE;
}
static int tar_header_ok(const u8 *h);
int az_kind_of(const char *path, const u8 *b, int n)
{
    if (n >= 4 && b[0] == 'P' && b[1] == 'K' && ((b[2] == 3 && b[3] == 4) || (b[2] == 5 && b[3] == 6))) return AZ_ZIP;
    if (n >= 3 && b[0] == 'L' && b[1] == 'Z' && b[2] == 'X') return AZ_LZX;
    if (n >= 7 && b[2] == '-' && b[3] == 'l' && (b[4] == 'h' || b[4] == 'z') && b[6] == '-') return AZ_LHA;
    if (n >= 2 && b[0] == 0x1F && b[1] == 0x8B) return az_kind_by_name(path) == AZ_TGZ ? AZ_TGZ : AZ_GZ;
    if (n >= 512 && tar_header_ok(b)) return AZ_TAR;
    int k = az_kind_by_name(path);
    return k == AZ_LHA ? AZ_LHA : AZ_NONE;      /* (an LhA archive may start with a self-extractor's code) */
}
const char *az_kind_word(int k)
{
    static const char *const w[AZ_N] = { "?", "tar", "tar.gz", "gz", "zip", "lha", "lzx" };
    return k > 0 && k < AZ_N ? w[k] : w[0];
}
int az_writable(int k) { return k == AZ_TAR || k == AZ_TGZ || k == AZ_ZIP; }
const char *az_err(int r)
{
    if (r == ARC_EUNSUP) return "a packing method this program does not read";
    if (r <= ARC_ECORRUPT && r >= ARC_ESTOP) return arc_errstr(r);
    const char *s = zstrerror(r);
    return s ? s : "failed";
}

/* ---- tar ---- */
static u32 oct(const u8 *f, int w, int *bad)
{
    u32 v = 0;
    int i = 0;
    if (f[0] & 0x80) {                  /* GNU's base-256: only what fits in 32 bits */
        for (i = 1; i < w - 4; i++) if (f[i]) *bad = 1;
        if (f[0] != 0x80) *bad = 1;
        for (i = w - 4; i < w; i++) v = v << 8 | f[i];
        return v;
    }
    while (i < w && f[i] == ' ') i++;
    for (; i < w && f[i] >= '0' && f[i] <= '7'; i++) {
        if (v > 0x1FFFFFFFu) *bad = 1;
        v = v * 8 + (u32)(f[i] - '0');
    }
    if (i < w && f[i] && f[i] != ' ') *bad = 1;
    return v;
}
static int tar_header_ok(const u8 *h)
{
    int bad = 0;
    u32 want = oct(h + 148, 8, &bad), u = 0;
    int s = 0;
    for (int i = 0; i < 512; i++) {
        u8 c = i >= 148 && i < 156 ? ' ' : h[i];
        u += c;
        s += (signed char)c;
    }
    return !bad && h[0] && (want == u || want == (u32)s);
}
static int tar_list(struct azarc *a, arc_addfn add, void *ctx)
{
    u8 *h = malloc(512);
    char *ln = malloc(256);
    if (!h || !ln) { free(h); free(ln); return ARC_ENOMEM; }
    struct arcent *e = malloc(sizeof *e);
    if (!e) { free(h); free(ln); return ARC_ENOMEM; }
    unsigned long off = 0;
    int rc = ARC_OK, haslong = 0, toolong = 0;
    for (;;) {
        long r = a->src.read(a->src.ctx, off, h, 512);
        if (r == 0) break;                          /* (no end blocks: a tar cut at a member's end, accepted) */
        if (r < 0) { rc = ARC_EREAD; break; }
        if (r < 512) { rc = ARC_ECORRUPT; break; }
        int zero = 1;
        for (int i = 0; i < 512 && zero; i++) zero = !h[i];
        if (zero) break;
        if (!tar_header_ok(h)) { rc = ARC_ECORRUPT; break; }
        int bad = 0;
        u32 size = oct(h + 124, 12, &bad), mtime = oct(h + 136, 12, &bad), mode = oct(h + 100, 8, &bad);
        if (bad || size > 0x7FFFFFFFu) { rc = ARC_EUNSUP; break; }
        unsigned long next = off + 512 + ((size + 511) & ~511u);
        if (next < off) { rc = ARC_ECORRUPT; break; }
        u8 t = h[156];
        if (t == 'L' || t == 'x') {     /* GNU's long name; pax's records ("LEN path=NAME\n") */
            u32 n = size > 4096 ? 4096 : size;
            char *d = malloc(n + 1);
            if (!d) { rc = ARC_ENOMEM; break; }
            if (a->src.read(a->src.ctx, off + 512, d, n) != (long)n) { free(d); rc = ARC_ECORRUPT; break; }
            d[n] = 0;
            if (t == 'L') {
                toolong = size > 255 || strlen(d) > 255;
                if (!toolong) { strcpy(ln, d); haslong = 1; }
            } else
                for (char *p = d; p < d + n;) {
                    u32 len = 0;
                    char *q = p;
                    while (q < d + n && *q >= '0' && *q <= '9') len = len * 10 + (u32)(*q++ - '0');
                    if (!len || len > (u32)(d + n - p) || *q != ' ') break;
                    if (!strncmp(q + 1, "path=", 5)) {
                        char *v = q + 6, *end = p + len - 1;
                        if (end - v > 255) toolong = 1;
                        else { memcpy(ln, v, (u32)(end - v)); ln[end - v] = 0; haslong = 1; }
                    }
                    p += len;
                }
            free(d);
            off = next;
            continue;
        }
        if (t == 'g') { off = next; continue; }
        memset(e, 0, sizeof *e);
        if (haslong) snprintf(e->name, sizeof e->name, "%s", ln);
        else {
            char nm[101], px[156];
            memcpy(nm, h, 100); nm[100] = 0;
            memcpy(px, h + 345, 155); px[155] = 0;
            if (!memcmp(h + 257, "ustar", 5) && px[0]) snprintf(e->name, sizeof e->name, "%s/%s", px, nm);
            else snprintf(e->name, sizeof e->name, "%s", nm);
        }
        char *nm = e->name;
        while (nm[0] == '.' && nm[1] == '/') memmove(nm, nm + 2, strlen(nm + 2) + 1);
        u32 l = strlen(nm);
        if (l && nm[l - 1] == '/') { nm[--l] = 0; e->isdir = 1; }
        if (!l || !strcmp(nm, ".")) { haslong = toolong = 0; off = next; continue; }   /* (the folder itself: "./") */
        if (t == '5') e->isdir = 1;
        e->size = e->isdir ? 0 : size;
        e->packed = a->kind == AZ_TAR ? e->size : 0;
        datestamp(mtime, e);
        e->prot = (mode & 0400 ? 0 : 8) | (mode & 0200 ? 0 : 5) | (mode & 0100 ? 0 : 2);
        e->aux2 = (mode & 0777) | 0x10000;
        e->dataoff = off + 512;
        e->method = e->isdir ? AM_DIR : (t == '0' || t == 0 || t == '7') ? 0 : (t == '1' || t == '2') ? AM_REFUSED : AM_OTHER;
        if (toolong || !l || !az_safe(e->name)) e->method = AM_REFUSED;
        haslong = toolong = 0;
        if (!add(ctx, e)) { rc = ARC_ESTOP; break; }
        off = next;
    }
    free(h);
    free(ln);
    free(e);
    return rc;
}
static int copy_out(const struct arcsrc *s, unsigned long off, unsigned long n, const struct arcsink *out)
{
    u8 *b = malloc(8192);
    if (!b) return ARC_ENOMEM;
    int rc = ARC_OK;
    while (n) {
        long k = n > 8192 ? 8192 : (long)n;
        long r = s->read(s->ctx, off, b, k);
        if (r < 0) { rc = ARC_EREAD; break; }
        if (r != k) { rc = ARC_ECORRUPT; break; }
        if (!out->write(out->ctx, b, k)) { rc = ARC_ESTOP; break; }
        if (az_progress && !az_progress((unsigned long)k)) { rc = ARC_ESTOP; break; }
        off += (unsigned long)k;
        n -= (unsigned long)k;
    }
    free(b);
    return rc;
}

/* ---- every kind ---- */
int az_open(struct azarc *a, const char *path)
{
    memset(a, 0, sizeof *a);
    a->fd = sys_open(path, O_RDONLY);
    if (a->fd < 0) return a->fd;
    struct ustat st;
    if (sys_fstat(a->fd, &st) < 0 || (st.mode & 0170000) != 0100000) { sys_close(a->fd); a->fd = -1; return -EINVAL; }
    a->size = st.size;
    a->file.read = file_read;
    a->file.ctx = a;
    a->file.size = a->size;
    u8 *h = malloc(512);
    if (!h) { az_close(a); return -ENOMEM; }
    long n = file_read(a, 0, h, 512);
    a->kind = az_kind_of(path, h, n < 0 ? 0 : (int)n);
    free(h);
    a->src = a->file;
    if (a->kind == AZ_NONE) { az_close(a); return ARC_EUNSUP; }
    if (a->kind == AZ_TGZ || a->kind == AZ_GZ) {
        struct gzs *g = malloc(sizeof *g);
        u8 *dict = malloc(TINFL_LZ_DICT_SIZE);
        if (!g || !dict) { free(g); free(dict); az_close(a); return -ENOMEM; }
        memset(g, 0, sizeof *g);
        g->a = a;
        g->dict = dict;
        a->gz = g;
        a->gzname[0] = 0;
        int r = gz_header(a, 0, &g->start, a->gzname, sizeof a->gzname);
        if (r) { az_close(a); return r; }
        gz_restart(g);
        a->src.read = gz_read;
        a->src.ctx = g;
        a->src.size = 0xFFFFFFFFul;
        if (a->kind == AZ_GZ) {         /* a lone .gz may hold a tar (named .gz only): look */
            u8 *t = malloc(512);
            if (t && gz_read(g, 0, t, 512) == 512 && tar_header_ok(t)) a->kind = AZ_TGZ;
            free(t);
            gz_restart(g);
            if (a->kind == AZ_GZ && (!a->gzname[0] || !az_safe(a->gzname) || strchr(a->gzname, '/'))) {
                const char *b = strrchr(path, '/');
                snprintf(a->gzname, sizeof a->gzname, "%s", b ? b + 1 : path);
                u32 l = strlen(a->gzname);
                if (l > 3 && zext(a->gzname, ".gz")) a->gzname[l - 3] = 0;
                else snprintf(a->gzname + (l > 200 ? 200 : l), 20, ".out");
            }
        }
    }
    return 0;
}
int az_list(struct azarc *a, arc_addfn add, void *ctx)
{
    switch (a->kind) {
    case AZ_TAR: case AZ_TGZ: return tar_list(a, add, ctx);
    case AZ_ZIP: return zip_list(&a->file, add, ctx);
    case AZ_LHA: arc_list_refused = 1; return lha_list(&a->file, add, ctx);
    case AZ_LZX: arc_list_refused = 1; return lzx_list(&a->file, add, ctx);
    case AZ_GZ: {
        struct arcent *e = malloc(sizeof *e);
        if (!e) return ARC_ENOMEM;
        memset(e, 0, sizeof *e);
        snprintf(e->name, sizeof e->name, "%s", a->gzname);
        u8 t[4];
        if (a->size < 18 || file_read(a, a->size - 4, t, 4) != 4) { free(e); return ARC_ECORRUPT; }
        e->size = t[0] | (u32)t[1] << 8 | (u32)t[2] << 16 | (u32)t[3] << 24;
        e->packed = a->size;
        u8 h[8];
        if (file_read(a, 0, h, 8) == 8) datestamp(h[4] | (u32)h[5] << 8 | (u32)h[6] << 16 | (u32)h[7] << 24, e);
        int r = add(ctx, e) ? ARC_OK : ARC_ESTOP;
        free(e);
        return r;
    }
    }
    return ARC_EUNSUP;
}
int az_extract(struct azarc *a, const struct arcent *e, const struct arcsink *out)
{
    if (e->isdir) return ARC_OK;
    switch (a->kind) {
    case AZ_TAR: case AZ_TGZ:
        if (e->method) return ARC_EUNSUP;
        return copy_out(&a->src, e->dataoff, e->size, out);
    case AZ_GZ: {
        gz_restart(a->gz);
        int r = copy_out(&a->src, 0, e->size, out);
        if (r) return r;
        u8 c;                           /* the end, so the trailer is checked (a size over 4 GB is not supported) */
        long k = gz_read(a->gz, e->size, &c, 1);
        return k < 0 ? a->gz->err : k ? ARC_EUNSUP : ARC_OK;
    }
    case AZ_ZIP: return zip_extract(&a->file, e, (struct arcsink *)out);
    case AZ_LHA: return lha_extract(&a->file, e, out);
    case AZ_LZX: return lzx_extract(&a->file, e, out);
    }
    return ARC_EUNSUP;
}
void az_close(struct azarc *a)
{
    if (a->gz) { free(a->gz->dict); free(a->gz); a->gz = 0; }
    if (a->kind == AZ_LZX) lzx_end();
    if (a->fd >= 0) sys_close(a->fd);
    a->fd = -1;
}

/* ================= writing ================= */
char azw_failed[256];
#define WBUF 8192
struct azw {
    int kind, fd, level, err, members;
    char *path;
    u8 *b;                              /* the file's write buffer */
    u32 bn;
    u32 off;                            /* bytes of the file so far */
    struct zdefl *z;                    /* tar.gz, gz: the stream; zip: the member's */
    u32 gcrc, gsize;                    /* tar.gz, gz: the stream's check */
    /* the member under way */
    u32 mcrc, msize, mpacked, mhdr, mleft, mcd;   /* mcd: zip: its central record's offset in cd */
    int mstored;
    u8 *cd;                             /* zip: the central directory */
    u32 cdn, cdcap, nent;
};
static int fput(struct azw *w, const void *p, u32 n)   /* to the file */
{
    const u8 *s = p;
    while (n && !w->err) {
        u32 c = WBUF - w->bn;
        if (c > n) c = n;
        memcpy(w->b + w->bn, s, c);
        w->bn += c; s += c; n -= c; w->off += c;
        if (w->bn == WBUF) {
            if (sys_write(w->fd, w->b, WBUF) != WBUF) w->err = -EIO;
            w->bn = 0;
        }
    }
    return w->err;
}
static int fflushw(struct azw *w)
{
    if (w->bn && !w->err && sys_write(w->fd, w->b, w->bn) != (int)w->bn) w->err = -EIO;
    w->bn = 0;
    return w->err;
}
static int zout(void *ctx, const void *p, unsigned n)
{
    struct azw *w = ctx;
    if (w->kind == AZ_ZIP) w->mpacked += n;
    return fput(w, p, n);
}
static int sput(struct azw *w, const void *p, u32 n)   /* the archive's stream (tar.gz and gz through deflate) */
{
    if (w->kind == AZ_TGZ || w->kind == AZ_GZ) {
        w->gcrc = zdefl_crc(w->gcrc, p, n);
        w->gsize += n;
        int r = zdefl_write(w->z, p, n);
        return r ? (w->err = r) : w->err;
    }
    return fput(w, p, n);
}
static void le16(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void le32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void dostime(u32 t, u32 *tm, u32 *dt)    /* (zip's dates are local time) */
{
    t = zlocal(t);
    if (t < 315532800u) t = 315532800u;         /* zip's dates start in 1980 */
    u32 days = t / 86400u, s = t % 86400u;
    /* the civil date from days since 1970 (Howard Hinnant's method) */
    long z = (long)days + 719468, era = z / 146097, doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, y = yoe + era * 400;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    long d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    *dt = (u32)((y - 1980) << 9 | m << 5 | d);
    *tm = (s / 3600u) << 11 | (s / 60u % 60u) << 5 | (s % 60u) / 2u;
}

struct azw *azw_open(const char *path, int kind, int level)
{
    struct azw *w = malloc(sizeof *w);
    if (!w) return 0;
    memset(w, 0, sizeof *w);
    w->kind = kind;
    w->level = level < 0 ? ZDEFL_DEFAULT : level;
    w->path = strdup(path);
    w->b = malloc(WBUF);
    w->fd = sys_open(path, O_WRONLY | O_CREAT | O_EXCL);
    if (!w->path || !w->b || w->fd < 0 || !az_writable(kind == AZ_GZ ? AZ_TAR : kind)) {
        snprintf(azw_failed, sizeof azw_failed, "%s", path);
        if (w->fd >= 0) { sys_close(w->fd); sys_unlink(path); }
        free(w->path); free(w->b); free(w);
        return 0;
    }
    if (kind == AZ_TGZ) {               /* gzip's header: no name, the OS "Unix" */
        static const u8 gh[10] = { 0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 0, 3 };
        fput(w, gh, 10);
        w->z = zdefl_new(w->level, zout, w);
        if (!w->z) { azw_abort(w); return 0; }
    }
    return w;
}
/* a member begins: tar's header (with GNU's long name), zip's local header, gz's header */
static int mem_begin(struct azw *w, const char *name, u32 size, u32 mtime, u32 mode, int dir, int stored)
{
    u32 nl = strlen(name);
    if (!nl || nl > 250) return -ENAMETOOLONG;
    w->members++;
    if (w->kind == AZ_GZ) {
        if (w->members > 1 || dir) return -EINVAL;     /* a .gz holds one file */
        u8 gh[10] = { 0x1F, 0x8B, 8, 8, 0, 0, 0, 0, 0, 3 };
        le32(gh + 4, mtime);
        const char *b = strrchr(name, '/');
        b = b ? b + 1 : name;
        fput(w, gh, 10);
        fput(w, b, strlen(b) + 1);
        w->z = zdefl_new(w->level, zout, w);
        return w->z ? w->err : -ENOMEM;
    }
    if (w->kind == AZ_TAR || w->kind == AZ_TGZ) {
        u8 h[512];
        char full[256];
        snprintf(full, sizeof full, "%s%s", name, dir ? "/" : "");
        u32 fl = strlen(full);
        for (int pass = fl > 100 ? 0 : 1; pass < 2; pass++) {
            memset(h, 0, 512);
            if (!pass) {                /* GNU: a ././@LongLink member holds the name */
                memcpy(h, "././@LongLink", 13);
                snprintf((char *)h + 124, 12, "%011o", fl + 1);
                h[156] = 'L';
            } else {
                memcpy(h, full, fl > 100 ? 100 : fl);
                snprintf((char *)h + 124, 12, "%011o", dir ? 0 : size);
                h[156] = dir ? '5' : '0';
            }
            snprintf((char *)h + 100, 8, "%07o", (dir ? 0755 : mode) & 0777);
            snprintf((char *)h + 108, 8, "%07o", 0);
            snprintf((char *)h + 116, 8, "%07o", 0);
            snprintf((char *)h + 136, 12, "%011o", mtime);
            memcpy(h + 257, "ustar", 6);
            h[263] = '0'; h[264] = '0';
            memset(h + 148, ' ', 8);
            u32 s = 0;
            for (int i = 0; i < 512; i++) s += h[i];
            snprintf((char *)h + 148, 7, "%06o", s);
            sput(w, h, 512);
            if (!pass) {
                u8 nb[512];
                memset(nb, 0, 512);
                memcpy(nb, full, fl);
                sput(w, nb, 512);       /* (fl + 1 <= 251: one block) */
            }
        }
        w->mleft = dir ? 0 : size;
        w->msize = 0;
        return w->err;
    }
    /* zip: the local header, its check and sizes put in at the member's end */
    u32 tm, dt;
    dostime(mtime, &tm, &dt);
    char full[256];
    snprintf(full, sizeof full, "%s%s", name, dir ? "/" : "");
    u32 fl = strlen(full);
    if (w->nent >= 65535) return w->err = -EFBIG;       /* (more needs ZIP64, which is not written) */
    w->nent++;
    w->mhdr = w->off;
    w->mcrc = w->msize = w->mpacked = 0;
    w->mstored = dir || stored || w->level == 0;
    u8 h[30];
    memset(h, 0, 30);
    le32(h, 0x04034B50);
    int utf8 = 0;                       /* a name with UTF-8 (Zenix's names): flag 11 says so */
    for (const char *q = full; *q; q++) utf8 |= (u8)*q >= 0x80;
    le16(h + 4, 20);
    le16(h + 6, utf8 ? 0x800 : 0);
    le16(h + 8, w->mstored ? 0 : 8);
    le16(h + 10, tm);
    le16(h + 12, dt);
    le16(h + 26, fl);
    fput(w, h, 30);
    fput(w, full, fl);
    /* its central directory record, finished at the end */
    if (w->cdn + 46 + fl > w->cdcap) {
        u32 nc = w->cdcap ? w->cdcap * 2 : 4096;
        while (nc < w->cdn + 46 + fl) nc *= 2;
        u8 *n = realloc(w->cd, nc);
        if (!n) return w->err = -ENOMEM;
        w->cd = n;
        w->cdcap = nc;
    }
    w->mcd = w->cdn;
    u8 *c = w->cd + w->cdn;
    memset(c, 0, 46);
    le32(c, 0x02014B50);
    le16(c + 4, 3 << 8 | 20);           /* made on Unix: the mode in the high half of the external attributes */
    le16(c + 6, 20);
    le16(c + 8, utf8 ? 0x800 : 0);
    le16(c + 10, w->mstored ? 0 : 8);
    le16(c + 12, tm);
    le16(c + 14, dt);
    le16(c + 28, fl);
    le32(c + 38, ((dir ? 040755 : 0100000 | (mode & 0777)) << 16) | (dir ? 0x10 : 0));
    le32(c + 42, w->mhdr);
    memcpy(c + 46, full, fl);
    w->cdn += 46 + fl;
    if (!w->mstored) {
        w->z = zdefl_new(w->level, zout, w);
        if (!w->z) return w->err = -ENOMEM;
    }
    return w->err;
}
static int mem_data(struct azw *w, const void *p, u32 n)
{
    if (w->kind == AZ_TAR || w->kind == AZ_TGZ) {
        if (n > w->mleft) return w->err = -EIO;    /* more than its header said */
        w->mleft -= n;
        return sput(w, p, n);
    }
    if (w->kind == AZ_GZ) return sput(w, p, n);
    w->mcrc = zdefl_crc(w->mcrc, p, n);
    w->msize += n;
    if (w->mstored) { w->mpacked += n; return fput(w, p, n); }
    int r = zdefl_write(w->z, p, n);
    return r ? (w->err = r) : w->err;
}
static int mem_end(struct azw *w)
{
    if (w->kind == AZ_TAR || w->kind == AZ_TGZ) {
        if (w->mleft) return w->err = -EIO;        /* less than its header said */
        return w->err;
    }
    if (w->kind == AZ_GZ) return w->err;
    if (w->z) {
        int r = zdefl_finish(w->z);
        zdefl_free(w->z);
        w->z = 0;
        if (r) return w->err = r;
    }
    if (fflushw(w)) return w->err;
    u8 t[12];
    le32(t, w->mcrc);
    le32(t + 4, w->mpacked);
    le32(t + 8, w->msize);
    if (sys_lseek(w->fd, (int)w->mhdr + 14, 0) < 0 || sys_write(w->fd, t, 12) != 12 || sys_lseek(w->fd, (int)w->off, 0) < 0)
        return w->err = -EIO;
    memcpy(w->cd + w->mcd + 16, t, 12);
    return w->err;
}
static u32 tar_written(struct azw *w) { return w->kind == AZ_TGZ ? w->gsize : w->off; }
static int tar_pad(struct azw *w)
{
    static const u8 zero[512];
    u32 n = tar_written(w) & 511;
    return n ? sput(w, zero, 512 - n) : w->err;
}

struct cpy { struct azw *w; };
static int cpy_write(void *ctx, const void *p, long n) { struct cpy *c = ctx; return mem_data(c->w, p, (u32)n) == 0; }
int azw_copy(struct azw *w, struct azarc *old, const struct arcent *e)
{
    if (w->err) return w->err;
    u32 mode = e->aux2 & 0x10000 ? e->aux2 & 0777 : 0644;
    if (old->kind == AZ_ZIP && w->kind == AZ_ZIP && !e->isdir) {  /* zip into zip: the packed bytes as they are */
        u8 h[30];
        if (e->method != 0 && e->method != 8) return ARC_EUNSUP;
        if (file_read(old, e->dataoff, h, 30) != 30 || h[0] != 'P' || h[1] != 'K' || h[2] != 3 || h[3] != 4) return ARC_ECORRUPT;
        u32 skip = 30 + (h[26] | (u32)h[27] << 8) + (h[28] | (u32)h[29] << 8);
        u32 tm = h[10] | (u32)h[11] << 8, dt = h[12] | (u32)h[13] << 8;
        int r = mem_begin(w, e->name, (u32)e->size, unixtime(e), mode, 0, e->method == 0);
        if (r) return r;
        /* the date as the old one had it, the method its */
        le16(w->cd + w->mcd + 12, tm);
        le16(w->cd + w->mcd + 14, dt);
        if (w->z) { zdefl_free(w->z); w->z = 0; }
        w->mstored = 1;                 /* (raw bytes: written as they are, the method kept 8 when it was) */
        u8 m8[2] = { (u8)e->method, 0 };
        if (fflushw(w)) return w->err;
        if (sys_lseek(w->fd, (int)w->mhdr + 8, 0) < 0 || sys_write(w->fd, m8, 2) != 2 || sys_lseek(w->fd, (int)w->off, 0) < 0)
            return w->err = -EIO;
        le16(w->cd + w->mcd + 10, (u32)e->method);
        u8 *b = malloc(8192);
        if (!b) return w->err = -ENOMEM;
        unsigned long at = e->dataoff + skip, left = e->packed;
        while (left && !w->err) {
            long k = left > 8192 ? 8192 : (long)left;
            if (file_read(old, at, b, k) != k) { free(b); return ARC_ECORRUPT; }
            fput(w, b, (u32)k);
            w->mpacked += (u32)k;
            if (az_progress && !az_progress((unsigned long)k)) { free(b); return ARC_ESTOP; }
            at += (unsigned long)k;
            left -= (unsigned long)k;
        }
        free(b);
        w->mcrc = (u32)e->aux1;
        w->msize = (u32)e->size;
        return mem_end(w);
    }
    int r = mem_begin(w, e->name, (u32)e->size, unixtime(e), mode, e->isdir, 0);
    if (r) return r;
    if (!e->isdir) {
        struct cpy c = { w };
        struct arcsink s = { cpy_write, &c };
        r = az_extract(old, e, &s);
        if (r) return w->err ? w->err : r;
    }
    r = mem_end(w);
    if (!r && (w->kind == AZ_TAR || w->kind == AZ_TGZ)) r = tar_pad(w);
    return r;
}
static int packed_already(const char *n)
{
    static const char *const ext[] = { ".zip", ".gz", ".tgz", ".lha", ".lzh", ".lzx", ".png", ".jpg", ".jpeg", ".gif",
                                       ".mp3", ".ogg", ".xz", ".bz2", ".7z", ".zpk", 0 };
    for (int i = 0; ext[i]; i++) if (zext(n, ext[i])) return 1;
    return 0;
}
/* a folder is this function again for each member: AZW_DEPTH folders inside each other and no more (a level is 124
 * bytes of a 16 KB stack with 4.7 KB of the packer below it; audit 2026-12-24, tools/stack-check.py) */
#define AZW_DEPTH 24
static int azw_depth;
static int azw_file1(struct azw *w, const char *name, const char *path);
int azw_file(struct azw *w, const char *name, const char *path)
{
    if (w->err) return w->err;
    if (azw_depth >= AZW_DEPTH) { snprintf(azw_failed, sizeof azw_failed, "%s (more than %d folders deep)", path, AZW_DEPTH); return -ELOOP; }
    azw_depth++;
    int r = azw_file1(w, name, path);
    azw_depth--;
    return r;
}
static int azw_file1(struct azw *w, const char *name, const char *path)
{
    struct ustat st;
    if (sys_lstat(path, &st) < 0) { snprintf(azw_failed, sizeof azw_failed, "%s", path); return -ENOENT; }
    u32 t = st.mode & 0170000;
    if (t == 0040000) {
        if (w->kind == AZ_GZ) { snprintf(azw_failed, sizeof azw_failed, "%s", path); return -EISDIR; }
        int r = mem_begin(w, name, 0, st.mtime, st.mode, 1, 1);
        if (!r) r = mem_end(w);
        if (r) return r;
        char **names;
        int n = dir_list(path, &names);
        if (n < 0) { snprintf(azw_failed, sizeof azw_failed, "%s", path); return -(zerrno ? zerrno : EIO); }
        for (int i = 0; i < n && !r; i++) {
            u32 nl = strlen(name) + strlen(names[i]) + 2, pl = strlen(path) + strlen(names[i]) + 2;
            char *cn = malloc(nl), *cp = malloc(pl);
            if (!cn || !cp) r = -ENOMEM;
            else {
                snprintf(cn, nl, "%s/%s", name, names[i]);
                snprintf(cp, pl, "%s/%s", path, names[i]);
                r = azw_file(w, cn, cp);
            }
            free(cn);
            free(cp);
        }
        dir_free(names, n);
        return r;
    }
    if (t != 0100000) return 0;         /* links and devices are left out (said by the caller's count) */
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) { snprintf(azw_failed, sizeof azw_failed, "%s", path); return fd; }
    int r = mem_begin(w, name, st.size, st.mtime, st.mode, 0, st.size < 64 || packed_already(name));
    u8 *b = r ? 0 : malloc(8192);
    if (!r && !b) r = -ENOMEM;
    u32 left = st.size;
    while (!r && left) {
        int k = sys_read(fd, b, left > 8192 ? 8192 : left);
        if (k <= 0) { r = -EIO; snprintf(azw_failed, sizeof azw_failed, "%s", path); break; }
        r = mem_data(w, b, (u32)k);
        left -= (u32)k;
        if (!r && az_progress && !az_progress((unsigned long)k)) r = ARC_ESTOP;
    }
    free(b);
    sys_close(fd);
    if (!r) r = mem_end(w);
    if (!r && (w->kind == AZ_TAR || w->kind == AZ_TGZ)) r = tar_pad(w);
    if (r && !w->err) w->err = r;
    return r;
}
int azw_close(struct azw *w)
{
    int r = w->err;
    if (!r && (w->kind == AZ_TAR || w->kind == AZ_TGZ)) {
        static const u8 zero[512];
        sput(w, zero, 512);
        sput(w, zero, 512);
        r = w->err;
    }
    if (!r && (w->kind == AZ_TGZ || w->kind == AZ_GZ)) {
        if (!w->z) r = -EINVAL;                     /* a .gz with no file */
        else if (!(r = zdefl_finish(w->z))) {
            u8 t[8];
            le32(t, w->gcrc);
            le32(t + 4, w->gsize);
            r = fput(w, t, 8);
        }
    }
    if (!r && w->kind == AZ_ZIP) {
        u32 at = w->off, n = 0;
        for (u8 *q = w->cd; q < w->cd + w->cdn; n++) q += 46 + (q[28] | (u32)q[29] << 8);
        fput(w, w->cd, w->cdn);
        u8 e[22];
        memset(e, 0, 22);
        le32(e, 0x06054B50);
        le16(e + 8, n);
        le16(e + 10, n);
        le32(e + 12, w->cdn);
        le32(e + 16, at);
        r = fput(w, e, 22);
    }
    if (!r) r = fflushw(w);
    if (sys_close(w->fd) < 0 && !r) r = -EIO;
    w->fd = -1;
    if (r) sys_unlink(w->path);
    if (w->z) zdefl_free(w->z);
    free(w->cd);
    free(w->b);
    free(w->path);
    free(w);
    return r;
}
void azw_abort(struct azw *w)
{
    if (!w) return;
    if (w->fd >= 0) { sys_close(w->fd); sys_unlink(w->path); }
    if (w->z) zdefl_free(w->z);
    free(w->cd);
    free(w->b);
    free(w->path);
    free(w);
}
