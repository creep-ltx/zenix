/* SPDX-License-Identifier: GPL-2.0-only */
/* utility.library's tag calls beyond the shared butil.c, for the guest runtime only (DESIGN D57,
 * docs/d57-zine-guest.md 16.5: "hooks and tag lists in full"; take-over's blob does not carry them): FilterTagChanges,
 * MapTags, RefreshTagItemClones, FilterTagItems, ApplyTagChanges. Written from the utility autodoc and the NDK's
 * names and numbers (utility/tagitem.h); never from AmigaOS code. */
#include "guest.h"

u32 c_TagInArray(u32 tag, const u32 *a);    /* butil.c */
#define TAG_IGNORE 1
#define TAGFILTER_AND 0
#define MAP_KEEP_NOT_FOUND 1

/* FilterTagChanges(changeList a0, originalList a1, apply d0) (-54): a change equal to the original made TAG_IGNORE; the
 * others written into the original when apply */
void g_FilterTagChanges(u32 *chg, u32 *orig, u32 apply)
{
    u32 *t;
    zu32 *l = (zu32 *)chg;
    while ((t = (u32 *)c_NextTagItem(&l))) {
        u32 *o = (u32 *)c_FindTagItem(t[0], (zu32 *)orig);
        if (o && o[1] == t[1])
            t[0] = TAG_IGNORE;
        else if (o && apply)
            o[1] = t[1];
    }
}
/* MapTags(tagList a0, mapList a1, mapType d0) (-60): each tag found in mapList as a pair's first becomes its second;
 * one not found is kept (MAP_KEEP_NOT_FOUND) or made TAG_IGNORE (MAP_REMOVE_NOT_FOUND) */
void g_MapTags(u32 *tl, u32 *map, u32 type)
{
    u32 *t;
    zu32 *l = (zu32 *)tl;
    while ((t = (u32 *)c_NextTagItem(&l))) {
        u32 *m = map ? (u32 *)c_FindTagItem(t[0], (zu32 *)map) : 0;
        if (m)
            t[0] = m[1];
        else if (type != MAP_KEEP_NOT_FOUND)
            t[0] = TAG_IGNORE;
    }
}
/* RefreshTagItemClones(clone a0, original a1) (-84): the clone (CloneTagItems' copy) made the original again */
void g_RefreshTagItemClones(u32 *clone, u32 *orig)
{
    u32 *t;
    zu32 *l = (zu32 *)orig;
    if (!clone)
        return;
    while ((t = (u32 *)c_NextTagItem(&l)))
        *clone++ = t[0], *clone++ = t[1];
    *clone = 0;
}
/* FilterTagItems(tagList a0, filterArray a1, logic d0) (-96): the tags kept (TAGFILTER_AND: those in the array;
 * TAGFILTER_NOT: those not in it), the others TAG_IGNORE; the number kept */
u32 g_FilterTagItems(u32 *tl, const u32 *arr, u32 logic)
{
    u32 *t, n = 0;
    zu32 *l = (zu32 *)tl;
    while ((t = (u32 *)c_NextTagItem(&l))) {
        int in = (int)c_TagInArray(t[0], arr);
        if (in == (logic == TAGFILTER_AND))
            n++;
        else
            t[0] = TAG_IGNORE;
    }
    return n;
}
/* ApplyTagChanges(list a0, changeList a1) (-186): each change's data written into the list's tag of the same ID */
void g_ApplyTagChanges(u32 *list, u32 *chg)
{
    u32 *t;
    zu32 *l = (zu32 *)chg;
    while ((t = (u32 *)c_NextTagItem(&l))) {
        u32 *o = (u32 *)c_FindTagItem(t[0], (zu32 *)list);
        if (o)
            o[1] = t[1];
    }
}
