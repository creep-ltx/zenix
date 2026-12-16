/* SPDX-License-Identifier: GPL-2.0-only */
/* The file-transfer core's listing (DESIGN D79 3, net/fx/fx.h): entries with their names in one growing pool, names
 * from a server cleaned and the unsafe ones refused, sorting, paths. */
#include "fx.h"

u32 fx_clean(char *dst, u32 cap, const char *src, u32 n)
{
    u32 o = 0;
    if (!cap) return 0;
    for (u32 i = 0; i < n && o + 1 < cap;) {
        unsigned char c = (unsigned char)src[i];
        u32 len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        int ok = len && i + len <= n;
        for (u32 k = 1; ok && k < len; k++)
            if (((unsigned char)src[i + k] & 0xC0) != 0x80) ok = 0;
        if (ok && len == 2 && c < 0xC2) ok = 0;                 /* overlong */
        if (ok && len == 3) {
            unsigned c1 = (unsigned char)src[i + 1];
            if ((c == 0xE0 && c1 < 0xA0) || (c == 0xED && c1 >= 0xA0)) ok = 0;    /* overlong, surrogates */
        }
        if (ok && len == 4) {
            unsigned c1 = (unsigned char)src[i + 1];
            if ((c == 0xF0 && c1 < 0x90) || c > 0xF4 || (c == 0xF4 && c1 >= 0x90)) ok = 0;
        }
        if (ok && len == 2 && c == 0xC2 && (unsigned char)src[i + 1] < 0xA0) ok = 0;   /* C1 controls */
        if (!ok || (len == 1 && (c < 32 || c == 127))) {
            dst[o++] = '?';
            i++;
            continue;
        }
        if (o + len >= cap) break;
        memcpy(dst + o, src + i, len);
        o += len;
        i += len;
    }
    dst[o] = 0;
    return o;
}

int fx_badname(const char *s)
{
    if (!s[0] || !strcmp(s, ".") || !strcmp(s, "..")) return 1;
    return strchr(s, '/') != 0;
}

int fx_add(struct fxlist *l, const char *name, u32 nlen, u32 size, int big, u32 mtime, int mode, int kind)
{
    char nm[FX_NAMEMAX + 1];
    if (nlen > FX_NAMEMAX) { l->dropped++; return 1; }
    u32 k = fx_clean(nm, sizeof nm, name, nlen);
    if (k != nlen || memcmp(nm, name, nlen) || fx_badname(nm)) {          /* (a cleaned name is not the server's: it could not be fetched) */
        if (!(nlen == 1 && name[0] == '.') && !(nlen == 2 && name[0] == '.' && name[1] == '.')) l->dropped++;
        return 1;
    }
    if (l->n >= FX_LISTMAX) { l->full = 1; return 1; }
    if (l->n == l->cap) {
        int nc = l->cap ? l->cap * 2 : 64;
        if (nc > FX_LISTMAX) nc = FX_LISTMAX;
        struct fxent *e = realloc(l->e, (u32)nc * sizeof *e);
        if (!e) { l->full = 1; return FX_ENOMEM; }
        l->e = e;
        l->cap = nc;
    }
    if (l->pn + k + 1 > l->pcap) {
        u32 nc = l->pcap ? l->pcap * 2 : 2048;
        while (nc < l->pn + k + 1) nc *= 2;
        char *p = realloc(l->pool, nc);
        if (!p) { l->full = 1; return FX_ENOMEM; }
        l->pool = p;
        l->pcap = nc;
    }
    struct fxent *e = &l->e[l->n++];
    e->name = l->pn;
    memcpy(l->pool + l->pn, nm, k + 1);
    l->pn += k + 1;
    e->size = size;
    e->big = (unsigned char)(big != 0);
    e->mtime = mtime;
    e->mode = (unsigned short)(mode & 07777);
    e->kind = (unsigned char)kind;
    return 0;
}

void fx_free(struct fxlist *l)
{
    free(l->e);
    free(l->pool);
    memset(l, 0, sizeof *l);
}

/* sorting: a shell sort (no recursion, nothing allocated; a listing is at most FX_LISTMAX) */
static int cmpi(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y || !x) return x - y;
    }
}
static int before(const struct fxlist *l, const struct fxent *a, const struct fxent *b, int by, int desc)
{
    int da = a->kind == FXK_DIR, db = b->kind == FXK_DIR;
    if (da != db) return da;
    int c = 0;
    if (by == FXS_SIZE) c = a->big != b->big ? (a->big ? 1 : -1) : a->size < b->size ? -1 : a->size > b->size;
    else if (by == FXS_TIME) c = a->mtime < b->mtime ? -1 : a->mtime > b->mtime;
    if (!c) c = cmpi(l->pool + a->name, l->pool + b->name);
    if (!c) c = strcmp(l->pool + a->name, l->pool + b->name);
    return desc ? c > 0 : c < 0;
}
void fx_sort(struct fxlist *l, int by, int desc)
{
    static const int gaps[] = { 1750, 701, 301, 132, 57, 23, 10, 4, 1 };
    for (u32 g = 0; g < sizeof gaps / sizeof *gaps; g++)
        for (int i = gaps[g]; i < l->n; i++) {
            struct fxent t = l->e[i];
            int j = i;
            for (; j >= gaps[g] && before(l, &t, &l->e[j - gaps[g]], by, desc); j -= gaps[g])
                l->e[j] = l->e[j - gaps[g]];
            l->e[j] = t;
        }
}

int fx_join(char *out, u32 cap, const char *dir, const char *name)
{
    u32 dl = name[0] == '/' ? 0 : (u32)strlen(dir), nl = (u32)strlen(name);
    int slash = dl && dir[dl - 1] != '/';
    if (dl + slash + nl + 1 > cap) return -1;
    if (dl) memmove(out, dir, dl);
    if (slash) out[dl] = '/';
    memcpy(out + dl + slash, name, nl + 1);
    return 0;
}

const char *fx_base(const char *path)
{
    static char b[FX_NAMEMAX + 1];
    u32 n = (u32)strlen(path);
    while (n > 1 && path[n - 1] == '/') n--;
    u32 s = n;
    while (s > 0 && path[s - 1] != '/') s--;
    if (n - s > FX_NAMEMAX || (n == 1 && path[0] == '/')) return "";
    memcpy(b, path + s, n - s);
    b[n - s] = 0;
    return b;
}

u32 fx_days(int y, int m, int d)
{
    /* days from civil (the proleptic Gregorian calendar), for 1970..2105 */
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (u32)(era * 146097 + doe - 719468);
}
