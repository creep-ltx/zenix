// SPDX-License-Identifier: GPL-2.0-only
/* The menus' text (display/menutext.h): its titles, items and sub-items, for zdesk's bar and Zenith's panel. The text
 * is a program's (untrusted): every scan stops at its end. */
#include "../menutext.h"
#include "../proto.h"

int mnu_seglen(const char *s)
{
    int n = 0;
    while (s[n] && s[n] != '\t' && s[n] != '\n')
        n++;
    return n;
}
const char *mnu_title(const char *menus, int m)
{
    const char *s = menus;
    for (int i = 0; i < m && s; i++) {
        while (*s && *s != '\n')
            s++;
        s = *s ? s + 1 : 0;
    }
    return s && *s ? s : 0;
}
const char *mnu_parse(const char *s, struct mitem *it)
{
    *it = (struct mitem){ 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    for (;; s++) {
        if (*s == MNU_OFF) it->off = 1;
        else if (*s == MNU_CHECKIT) it->chk = 1;
        else if (*s == MNU_CHECKED) it->chk = it->ckd = 1;
        else if (*s == MNU_BAR) it->bar = 1;
        else break;
    }
    it->lab = s;
    while (*s && *s != '\t' && *s != '\n' && *s != MNU_KEY && *s != MNU_SUB)
        s++;
    it->llen = (int)(s - it->lab);
    if (*s == MNU_KEY) {
        it->key = ++s;
        while (*s && *s != '\t' && *s != '\n' && *s != MNU_SUB)
            s++;
        it->klen = (int)(s - it->key);
    }
    if (*s == MNU_SUB)
        it->sub = s;
    return s;
}
int mnu_item(const char *s, int i, struct mitem *it)
{
    *it = (struct mitem){ 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    if (!s)
        return 0;
    int off = *s == MNU_OFF;            /* a disabled title: all its items too */
    for (int k = 0; k <= i; k++) {
        s += mnu_seglen(s);
        if (*s != '\t')
            return 0;
        s++;
    }
    mnu_parse(s, it);
    it->off |= (unsigned char)off;
    return 1;
}
int mnu_sub(const struct mitem *it, int j, struct mitem *o)
{
    const char *s = it->sub;
    for (int k = 0; s && *s == MNU_SUB; k++) {
        s = mnu_parse(s + 1, o);
        if (k == j) {
            o->sub = 0;
            o->off |= it->off;
            return 1;
        }
    }
    return 0;
}
