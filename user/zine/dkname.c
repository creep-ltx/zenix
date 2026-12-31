// SPDX-License-Identifier: GPL-2.0-only
/* dkname.h: what the names of disk images say. */
#ifdef DKHOST
#include "dkhost.h"
#else
#include "../libz.h"
#endif
#include "dkname.h"

typedef unsigned char u8;
static const char *last(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static int dig(char c) { return c >= '0' && c <= '9'; }
static int let(char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static int low(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : (u8)c; }
static int sep(char c) { return c && strchr(" _-.([", c) != 0; }
static int same(const char *a, const char *b)
{
    while (*a && low(*a) == low(*b))
        a++, b++;
    return !*a && !*b;
}
/* the end of the name without .adf or .img */
static const char *stem(const char *b)
{
    u32 n = strlen(b);
    return b + (n > 4 && (same(b + n - 4, ".adf") || same(b + n - 4, ".img")) ? n - 4 : n);
}
static int word_disk(const char *s) { return low(s[0]) == 'd' && low(s[1]) == 'i' && low(s[2]) == 's' && (low(s[3]) == 'k' || low(s[3]) == 'c'); }

void dk_name(const char *file, char *o, unsigned cap, int n)
{
    const char *b = last(file), *e = stem(b), *s;
    for (s = b + 1; s < e && *s != '(' && *s != '['; s++)
        ;
    if (s < e)                                  /* (a collection's "NAME (YEAR)(MAKER)(Disk 1 of 4)") */
        e = s, n = 1;
    else if (n > 1) {
        for (s = b + 1; s + 4 <= e; s++)        /* the word disk and all after it; else a last number or letter */
            if (word_disk(s) && (s + 4 == e || sep(s[4]) || dig(s[4]) || (let(s[4]) && s + 5 == e)))
                break;
        if (s + 4 <= e)
            e = s;
        else if (e - b > 2 && dig(e[-1]))
            e--;
        else if (e - b > 2 && let(e[-1]) && sep(e[-2]))
            e -= 2;
    }
    u32 k = 0;
    for (; b < e && k + 1 < cap && k < 30; b++) {
        char c = let(*b) || dig(*b) || strchr(".-+", *b) ? *b : ' ';
        if ((c == ' ' && (!k || o[k - 1] == ' ')) || (!k && sep(c)))
            continue;
        o[k++] = c;
    }
    while (k && sep(o[k - 1]))
        k--;
    o[k] = 0;
}

int dk_order(const char *a, const char *b)
{
    a = last(a), b = last(b);
    while (*a && *b) {
        if (dig(*a) && dig(*b)) {
            while (*a == '0') a++;
            while (*b == '0') b++;
            int na = 0, nb = 0, d;
            while (dig(a[na])) na++;
            while (dig(b[nb])) nb++;
            if (na != nb)
                return na - nb;
            if (na && (d = memcmp(a, b, (u32)na)))
                return d;
            a += na, b += nb;
            continue;
        }
        if (low(*a) != low(*b))
            return low(*a) - low(*b);
        a++, b++;
    }
    return (u8)*a - (u8)*b;
}

int dk_mates(const char *a, const char *b)
{
    a = last(a), b = last(b);
    int p = 0, d;
    while (a[p] && low(a[p]) == low(b[p]))
        p++;
    if (!a[p] && !b[p])
        return 0;
    while (p && dig(a[p - 1]))
        p--;
    const char *x = a + p, *y = b + p, *w = x;
    d = dig(*x) && dig(*y);
    if (d) {
        while (dig(*x)) x++;
        while (dig(*y)) y++;
    } else if (let(*x) && let(*y) && !let(x[1]) && !let(y[1]) && !dig(x[1]) && !dig(y[1]))
        x++, y++;
    else
        return 0;
    if (!p || !same(x, y))
        return 0;
    while (w > a && sep(w[-1]))
        w--;
    if (w - a >= 4 && word_disk(w - 4))
        return 1;
    return x == stem(a) && (d || sep(a[p - 1]));
}
