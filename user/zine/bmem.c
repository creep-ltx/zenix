/* SPDX-License-Identifier: GPL-2.0-only */
/* exec's memory (DESIGN D29 5.2; D57 12.2: built into the take-over blob and the guest runtime, bshare.h):
 * MemHeaders and MemChunks as exec/memory.h has them, first fit, over the headers on zm_list; Allocate, Deallocate,
 * TypeOfMem, AllocVec, the pools. Moved unchanged out of blob.c (the list a pointer the build sets). */
#include "bshare.h"
typedef zu8 u8;
typedef zu32 u32;

/* n bytes (a multiple of 8) from header h's chunks: the first that fits (the last with MEMF_REVERSE); 0 if none */
static u32 hdr_alloc(struct zmh *h, u32 n, u32 attrs)
{
    struct zchunk **pp, **best = 0, *c;
    for (pp = &h->first; (c = *pp); pp = &c->next)
        if (c->bytes >= n) {
            best = pp;
            if (!(attrs & MEMF_REVERSE))
                break;
        }
    if (!best)
        return 0;
    c = *best;
    u32 r;
    if (c->bytes == n) {
        r = (u32)c;
        *best = c->next;
    } else if (attrs & MEMF_REVERSE) {
        c->bytes -= n;
        r = (u32)c + c->bytes;
    } else {
        struct zchunk *nc = (struct zchunk *)((u32)c + n);
        nc->next = c->next;
        nc->bytes = c->bytes - n;
        *best = nc;
        r = (u32)c;
    }
    h->free -= n;
    return r;
}

u32 zm_alloc(u32 size, u32 attrs)
{
    u32 n = (size + 7) & ~7u, req = attrs & MEMF_REQ;
    if (!size || n < size)
        return 0;
    for (struct zmh *h = (struct zmh *)zm_list->head; h->node.succ; h = (struct zmh *)h->node.succ) {
        if ((h->attrs & req) != req || h->free < n)  /* (too little in all: its chunks are not walked) */
            continue;
        u32 r = hdr_alloc(h, n, attrs);
        if (!r)
            continue;
        if (attrs & MEMF_CLEAR)
            zmemset((void *)r, 0, n);
        return r;
    }
    return 0;
}

struct zmh *zm_header_of(u32 p, u32 n)
{
    for (struct zmh *h = (struct zmh *)zm_list->head; h->node.succ; h = (struct zmh *)h->node.succ)
        if (p >= h->lower && p < h->upper && n <= h->upper - p && h->node.pri > ZM_SHOWN)
            return h;
    return 0;
}

/* n bytes at p (both multiples of 8) back into header h's chunks, joined with their neighbours; a block that overlaps
 * a free one is freed twice: AN_FreeTwice */
static void hdr_free(struct zmh *h, u32 p, u32 n)
{
    struct zchunk **pp = &h->first, *prev = 0, *c;
    while ((c = *pp) && (u32)c < p) {
        prev = c;
        pp = &c->next;
    }
    if ((c && p + n > (u32)c) || (prev && (u32)prev + prev->bytes > p))
        c_Alert(AT_DeadEnd | AN_FreeTwice);
    struct zchunk *nc = (struct zchunk *)p;
    nc->bytes = n;
    nc->next = c;
    if (c && p + n == (u32)c) {
        nc->bytes += c->bytes;
        nc->next = c->next;
    }
    if (prev && (u32)prev + prev->bytes == p) {
        prev->bytes += nc->bytes;
        prev->next = nc->next;
    } else
        *pp = nc;
    h->free += n;
}


/* FreeMem's part: 0, or -1 when no header (h: the block's own, already looked up) holds the block (the build says so) */
int zm_free_in(struct zmh *h, u32 p, u32 size)
{
    u32 n = (size + (p & 7) + 7) & ~7u;
    p &= ~7u;
    if (!h || p < h->lower || p >= h->upper || n > h->upper - p)
        return -1;
    hdr_free(h, p, n);
    return 0;
}
int zm_free(u32 p, u32 size)
{
    return zm_free_in(zm_header_of(p & ~7u, 1), p, size);
}

/* Allocate(memHeader a0, byteSize d0) (-186), Deallocate(memHeader a0, memoryBlock a1, byteSize d0) (-192): a
 * program's own pool, a MemHeader and its chunk list as exec keeps them (the autodocs: 8-byte blocks, the first free
 * block large enough). The header is the program's: only a block inside its mh_Lower..mh_Upper is given back. */
u32 c_Allocate(struct zmh *h, u32 size)
{
    u32 n = (size + 7) & ~7u;
    if (!h || !size || n < size || n > h->free)
        return 0;
    return hdr_alloc(h, n, 0);
}

void c_Deallocate(struct zmh *h, u32 p, u32 size)
{
    if (!h || !p || !size)
        return;
    u32 n = (size + (p & 7) + 7) & ~7u;
    p &= ~7u;
    if (p < h->lower || p >= h->upper || n > h->upper - p)
        return;
    hdr_free(h, p, n);
}

u32 c_TypeOfMem(u32 a)
{
    struct zmh *h = zm_header_of(a, 1);
    return h ? h->attrs : 0;
}

u32 c_AllocVec(u32 size, u32 attrs)
{
    u32 p = size + 4 > size ? zx_AllocMem(size + 4, attrs) : 0;
    if (!p)
        return 0;
    *(u32 *)p = size + 4;
    return p + 4;
}

void c_FreeVec(u32 p)
{
    if (p)
        zx_FreeMem(p - 4, *(u32 *)(p - 4));
}

/* AllocEntry(memList a0) (-222): a new MemList (the node copied) whose entries hold the memory each one asks for; if
 * one fails, everything is given back and the answer is that entry's requirements with bit 31 set (the autodoc);
 * FreeEntry(memList a0) (-228): each entry's memory and the list itself */
u32 c_AllocEntry(const u8 *ml)
{
    if (!ml)
        return 0x80000000u;
    u32 n = *(const zu16 *)(ml + ZO_MemList_ml_NumEntries);
    u8 *nl = (u8 *)zx_AllocMem(ZO_MemList_ml_ME + n * 8, MEMF_PUBLIC | MEMF_CLEAR);
    if (!nl)
        return 0x80000000u | MEMF_PUBLIC;
    zmemcpy(nl, ml, ZO_MemList_ml_ME);
    for (u32 i = 0; i < n; i++) {
        u32 reqs = *(u32 *)(ml + ZO_MemList_ml_ME + 8 * i), len = *(u32 *)(ml + ZO_MemList_ml_ME + 8 * i + 4);
        u32 m = len ? zx_AllocMem(len, reqs) : 0;
        if (len && !m) {
            for (u32 k = 0; k < i; k++)
                if (*(u32 *)(nl + ZO_MemList_ml_ME + 8 * k + 4))
                    zx_FreeMem(*(u32 *)(nl + ZO_MemList_ml_ME + 8 * k), *(u32 *)(nl + ZO_MemList_ml_ME + 8 * k + 4));
            zx_FreeMem((u32)nl, ZO_MemList_ml_ME + n * 8);
            return 0x80000000u | reqs;
        }
        *(u32 *)(nl + ZO_MemList_ml_ME + 8 * i) = m;
        *(u32 *)(nl + ZO_MemList_ml_ME + 8 * i + 4) = len;
    }
    return (u32)nl;
}
void c_FreeEntry(u8 *ml)
{
    if (!ml)
        return;
    u32 n = *(const zu16 *)(ml + ZO_MemList_ml_NumEntries);
    for (u32 i = 0; i < n; i++)
        if (*(u32 *)(ml + ZO_MemList_ml_ME + 8 * i) && *(u32 *)(ml + ZO_MemList_ml_ME + 8 * i + 4))
            zx_FreeMem(*(u32 *)(ml + ZO_MemList_ml_ME + 8 * i), *(u32 *)(ml + ZO_MemList_ml_ME + 8 * i + 4));
    zx_FreeMem((u32)ml, ZO_MemList_ml_ME + n * 8);
}

void c_CopyMem(u32 s, u32 d, u32 n)
{
    zmemcpy((void *)d, (const void *)s, n);
}

/* pools (V39; the NDK 3.2's exec autodoc, CreatePool): as exec keeps them, puddles of puddleSize bytes, each with its
 * own MemHeader, the small allocations (threshSize or less) made in them with Allocate, so a pooled block has no
 * bookkeeping of its own next to it; an allocation above threshSize gets a puddle of its own. A puddle whose blocks are
 * all freed goes back to AllocMem. Round 13 (16.22): ZINE kept each pooled block as its own AllocMem with its link and
 * size in the 8 bytes before it; Haujobb's Signals writes 4 bytes before one of its blocks (in exec's puddles that is
 * the padding at the end of the block before), which overwrote that size, and DeletePool's FreeMem of a size of about
 * 3 GB ended it with AN_BadFreeAddr. */
struct zpud { struct zpud *next; u32 total; struct zmh h; };     /* 40 bytes: the blocks after it 8-byte aligned */
struct zpool { u32 req, puddle, thresh; struct zpud *first; };
u32 c_CreatePool(u32 req, u32 puddle, u32 thresh)
{
    if (thresh > puddle || puddle > (1u << 30))
        return 0;                       /* the autodoc: CreatePool fails when threshSize is above puddleSize */
    struct zpool *pl = (struct zpool *)zx_AllocMem(sizeof *pl, MEMF_PUBLIC);
    if (pl)
        pl->req = req, pl->puddle = (puddle + 7) & ~7u, pl->thresh = thresh, pl->first = 0;
    return (u32)pl;
}

static struct zpud *pud_new(struct zpool *pl, u32 bytes, int own)
{
    u32 total = sizeof(struct zpud) + bytes;
    struct zpud *d = (struct zpud *)zx_AllocMem(total, own ? pl->req : pl->req & ~MEMF_CLEAR);
    if (!d)
        return 0;
    d->total = total;
    zmemset(&d->h, 0, sizeof d->h);
    if (!own) {                         /* a puddle: one free chunk of its whole size */
        struct zchunk *c = (struct zchunk *)(d + 1);
        c->next = 0;
        c->bytes = bytes;
        d->h.first = c;
        d->h.lower = (u32)c;
        d->h.upper = (u32)c + bytes;
        d->h.free = bytes;
    }                                   /* an allocation's own puddle: lower = upper = 0 */
    d->next = pl->first;
    pl->first = d;
    return d;
}

u32 c_AllocPooled(u32 pool, u32 size)
{
    struct zpool *pl = (struct zpool *)pool;
    if (!pl || !size || size > (1u << 30))
        return 0;
    if (size > pl->thresh) {
        struct zpud *d = pud_new(pl, size, 1);
        return d ? (u32)(d + 1) : 0;
    }
    u32 r = 0;
    for (struct zpud *d = pl->first; d && !r; d = d->next)
        if (d->h.upper)
            r = c_Allocate(&d->h, size);
    if (!r) {
        struct zpud *d = pud_new(pl, pl->puddle, 0);
        r = d ? c_Allocate(&d->h, size) : 0;
    }
    if (r && (pl->req & MEMF_CLEAR))
        zmemset((void *)r, 0, (size + 7) & ~7u);
    return r;
}

void c_FreePooled(u32 pool, u32 mem, u32 size)
{
    struct zpool *pl = (struct zpool *)pool;
    if (!pl || !mem)
        return;
    for (struct zpud **pp = &pl->first, *d; (d = *pp); pp = &d->next) {
        if (d->h.upper ? mem < d->h.lower || mem >= d->h.upper : mem != (u32)(d + 1))
            continue;
        if (d->h.upper) {
            c_Deallocate(&d->h, mem, size);
            if (d->h.free != d->h.upper - d->h.lower)
                return;                 /* the puddle still holds blocks */
        }
        *pp = d->next;
        zx_FreeMem((u32)d, d->total);
        return;
    }
}

void c_DeletePool(u32 pool)
{
    struct zpool *pl = (struct zpool *)pool;
    if (!pl)
        return;
    while (pl->first) {
        struct zpud *d = pl->first;
        pl->first = d->next;
        zx_FreeMem((u32)d, d->total);
    }
    zx_FreeMem(pool, sizeof *pl);
}
