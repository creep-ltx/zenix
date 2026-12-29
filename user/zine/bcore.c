/* SPDX-License-Identifier: GPL-2.0-only */
/* ZINE's exec lists and RawDoFmt (DESIGN D29 5.2; D57 12.2: built into the take-over blob and the guest runtime,
 * bshare.h). Moved unchanged out of blibs.c. Written from the RKRM's exec autodocs. */
#include "bshare.h"
typedef zu8 u8;
typedef zu32 u32;
typedef int32_t s32;

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

void zl_new(struct zlist *l, u8 type)
{
    l->head = (struct znode *)&l->tail;
    l->tail = 0;
    l->tailpred = (struct znode *)&l->head;
    l->type = type;
}

void c_AddHead(struct zlist *l, struct znode *n)
{
    n->succ = l->head;
    n->pred = (struct znode *)&l->head;
    l->head->pred = n;
    l->head = n;
}

void c_AddTail(struct zlist *l, struct znode *n)
{
    n->succ = (struct znode *)&l->tail;
    n->pred = l->tailpred;
    l->tailpred->succ = n;
    l->tailpred = n;
}

void c_Insert(struct zlist *l, struct znode *n, struct znode *after)
{
    if (!after) {
        c_AddHead(l, n);
        return;
    }
    if (!after->succ)                   /* the list's end (&lh_Tail): the last one, as on 3.1 */
        after = after->pred;
    n->succ = after->succ;
    n->pred = after;
    after->succ->pred = n;
    after->succ = n;
}

void c_Remove(struct znode *n)
{
    n->pred->succ = n->succ;
    n->succ->pred = n->pred;
}

u32 c_RemHead(struct zlist *l)
{
    struct znode *n = l->head;
    if (!n->succ)
        return 0;
    c_Remove(n);
    return (u32)n;
}

u32 c_RemTail(struct zlist *l)
{
    struct znode *n = l->tailpred;
    if (!n->pred)
        return 0;
    c_Remove(n);
    return (u32)n;
}

void c_Enqueue(struct zlist *l, struct znode *n)
{
    struct znode *s = l->head;
    while (s->succ && s->pri >= n->pri)
        s = s->succ;
    n->succ = s;
    n->pred = s->pred;
    s->pred->succ = n;
    s->pred = n;
}

u32 c_FindName(struct zlist *l, const char *name)
{
    struct znode *n = (struct znode *)l;     /* from a list, or from a node: the search starts after it */
    for (n = n->succ; n && n->succ; n = n->succ)
        if (n->name && streq(n->name, name))
            return (u32)n;
    return 0;
}

/* RawDoFmt (exec): %[-][0][width][.limit][l](d u x X s b c), %% ; without l a number is a 16-bit word */
const u8 *zl_fmt(const char *f, const u8 *d, zput put, void *u)
{
    for (; *f; f++) {
        if (*f != '%') {
            put(u, (u8)*f);
            continue;
        }
        f++;
        int left = 0, zero = 0, lng = 0;
        u32 width = 0, limit = 0xFFFFFFFFu;
        if (*f == '-')
            left = 1, f++;
        if (*f == '0')
            zero = 1, f++;
        while (*f >= '0' && *f <= '9')
            width = width * 10 + (u32)(*f++ - '0');
        if (*f == '.') {
            limit = 0;
            for (f++; *f >= '0' && *f <= '9'; f++)
                limit = limit * 10 + (u32)(*f - '0');
        }
        if (*f == 'l')
            lng = 1, f++;
        char buf[16], *s = buf + sizeof buf, *str = 0;
        u32 len = 0, v = 0;
        switch (*f) {
        case 'd': case 'D': case 'u': case 'U': case 'x': case 'X': case 'c':
            if (lng) {
                v = (u32)d[0] << 24 | (u32)d[1] << 16 | (u32)d[2] << 8 | d[3];
                d += 4;
            } else {
                v = (u32)d[0] << 8 | d[1];
                if (*f == 'd' || *f == 'D')
                    v = (u32)(s32)(int16_t)v;
                d += 2;
            }
            break;
        case 's': case 'b':
            v = (u32)d[0] << 24 | (u32)d[1] << 16 | (u32)d[2] << 8 | d[3];
            d += 4;
            break;
        case 0:
            return d;
        default:
            put(u, (u8)*f);
            continue;
        }
        int neg = 0;
        switch (*f) {
        case 'd': case 'D':
            if ((s32)v < 0)
                neg = 1, v = -v;
            /* fall through */
        case 'u': case 'U':
            do {                        /* (D, U: the locale's groups, as locale.library's RawDoFmt writes them) */
                if ((*f == 'D' || *f == 'U') && ((buf + sizeof buf - s) & 3) == 3)
                    *--s = ',';
                *--s = (char)('0' + v % 10);
            } while (v /= 10);
            if (neg)
                *--s = '-';
            str = s, len = (u32)(buf + sizeof buf - s);
            break;
        case 'x': case 'X':
            do                          /* (capitals for both, as the ROM's: seen beside AmigaOS 3.x 2026-12-26) */
                *--s = "0123456789ABCDEF"[v & 15];
            while (v >>= 4);
            str = s, len = (u32)(buf + sizeof buf - s);
            break;
        case 'c':
            buf[0] = (char)v, str = buf, len = 1;
            break;
        case 's':
            str = (char *)v;
            for (len = 0; str && str[len] && len < limit; len++)
                ;
            break;
        case 'b':
            str = v ? (char *)(v << 2) + 1 : 0;
            len = v ? *(u8 *)(v << 2) : 0;
            if (len > limit)
                len = limit;
            break;
        }
        for (u32 i = len; !left && i < width; i++)
            put(u, zero ? '0' : ' ');
        for (u32 i = 0; i < len; i++)
            put(u, (u8)str[i]);
        for (u32 i = len; left && i < width; i++)
            put(u, ' ');
    }
    return d;
}

struct rawput { u32 proc, a3; };
static void raw_put(void *u, u32 c)
{
    struct rawput *r = u;
    if (!r->proc)
        return;
    if (*(const u32 *)r->proc == 0x16C04E75u) {     /* the usual "move.b d0,(a3)+; rts": done here */
        *(u8 *)r->a3 = (u8)c;
        r->a3++;
    } else
        zb_putch(r->proc, &r->a3, c);
}

u32 c_RawDoFmt(const char *f, const u8 *data, u32 proc, u32 a3)
{
    struct rawput r = { proc, a3 };
    const u8 *e = zl_fmt(f, data, raw_put, &r);
    raw_put(&r, 0);
    return (u32)e;
}

