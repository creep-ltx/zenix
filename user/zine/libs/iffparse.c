/* SPDX-License-Identifier: GPL-2.0-only */
/* iffparse.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 16.5): reading and
 * writing IFF files (MUI's settings) on a dos stream or a stream hook of the program's: AllocIFF, FreeIFF, InitIFF,
 * InitIFFasDOS, OpenIFF, CloseIFF, ParseIFF (SCAN, STEP, RAWSTEP), StopChunk(s), PropChunk(s), FindProp, StopOnExit,
 * CurrentChunk, ParentChunk, ReadChunkBytes/Records, PushChunk, PopChunk, WriteChunkBytes/Records, GoodID, GoodType,
 * IDtoStr; step (e) part 2 (17.6): EntryHandler and ExitHandler, CollectionChunk(s) and FindCollection,
 * OpenClipboard/CloseClipboard and InitIFFasClip on the runtime's clipboard.device. Written from the iffparse autodoc, the
 * RKRM Libraries ("IFFParse Library") and the NDK's names and numbers (libraries/iffparse.h); never from AmigaOS code.
 * Every length read from a file is checked against its enclosing chunk (a damaged file gives IFFERR_MANGLED). */
#include "zlib.h"

#define IFFF_WRITE 1u
#define IFFERR_EOF (-1)
#define IFFERR_EOC (-2)
#define IFFERR_NOMEM (-4)
#define IFFERR_READ (-5)
#define IFFERR_WRITE (-6)
#define IFFERR_SEEK (-7)
#define IFFERR_MANGLED (-8)
#define IFFERR_SYNTAX (-9)
#define IFFERR_NOTIFF (-10)
#define IFFERR_NOHOOK (-11)
#define IFFPARSE_SCAN 0
#define IFFPARSE_STEP 1
#define IFFSIZE_UNKNOWN (-1)
#define IFFCMD_INIT 0
#define IFFCMD_CLEANUP 1
#define IFFCMD_READ 2
#define IFFCMD_WRITE 3
#define IFFCMD_SEEK 4
#define MK(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))
#define ID_FORM MK('F', 'O', 'R', 'M')
#define ID_LIST MK('L', 'I', 'S', 'T')
#define ID_CAT MK('C', 'A', 'T', ' ')
#define ID_PROP MK('P', 'R', 'O', 'P')
#define NCTX 24                         /* contexts deep (the RKRM's files are a few deep) */
#define NSTOP 32                        /* stop, property and stop-on-exit chunks a handle */
#define NPROP 32                        /* stored properties a handle */
#define NHAND 8                         /* entry and exit handlers a handle */
#define NCOLL 8                         /* collected chunk kinds a handle */
#define IFFCMD_ENTRY 5
#define IFFCMD_EXIT 6
#define IFF_RETURN2CLIENT (-12)
/* struct IOClipReq (devices/clipboard.h) and struct ClipboardHandle (its IOClipReq, its two ports) */
#define IOC_ReplyPort 14
#define IOC_Length 18
#define IOC_Device 20
#define IOC_Command 28
#define IOC_Error 31
#define IOC_Actual 32
#define IOC_Len 36
#define IOC_Data 40
#define IOC_Offset 44
#define IOC_ClipID 48
#define CBH_SIZE (52 + 34 + 34)

/* a context: the public ContextNode (MinNode, cn_ID 8, cn_Type 12, cn_Size 16, cn_Scan 20), then ours */
struct ctx { u32 succ, pred; s32 id, type, size, scan; s32 start; u8 group, unknown; };
struct sprop { s32 type, id; u32 depth; s32 size; u8 *data; };
struct hand { s32 type, id, cmd; u8 *hook, *obj; };
struct citem { struct citem *next; s32 size; u8 *data; u32 depth; };   /* a CollectionItem, then ours */
struct coll { s32 type, id; struct citem *head; };
struct iff {                            /* the public IFFHandle first (iff_Stream 0, iff_Flags 4, iff_Depth 8) */
    u32 stream, flags;
    s32 depth;
    u8 *hook;                           /* InitIFF's stream hook, 0: dos */
    u8 dos, open, done, eoc;
    s32 pos;                            /* the stream's place (bytes from the start) */
    struct ctx c[NCTX];
    s32 stop[NSTOP][3];                 /* type, id, kind (0 stop, 1 property, 2 stop on exit) */
    int nstop;
    struct sprop prop[NPROP];
    int nprop;
    struct hand hand[NHAND];
    int nhand;
    struct coll coll[NCOLL];
    int ncoll;
    u8 clip;                            /* InitIFFasClip: iff_Stream is a ClipboardHandle */
};

u32 zb_hookcall(u8 *hook, u8 *obj, const u32 *msg);     /* iffparse.S */

/* ---- the stream ---- */
static s32 io(struct iff *f, u32 cmd, void *buf, s32 n)
{
    s32 r;
    if (f->clip) {                      /* clipboard.device: reads and writes at the stream's place (17.6) */
        u8 *rq = (u8 *)f->stream;
        if (!rq)
            return IFFERR_NOHOOK;
        r = 0;
        if (cmd == IFFCMD_INIT)
            P32(rq, IOC_Offset) = 0, P32(rq, IOC_ClipID) = 0;
        else if (cmd == IFFCMD_READ || cmd == IFFCMD_WRITE) {
            P16(rq, IOC_Command) = cmd == IFFCMD_READ ? 2 : 3;     /* CMD_READ, CMD_WRITE */
            P32(rq, IOC_Data) = (u32)buf, P32(rq, IOC_Len) = (u32)n, P32(rq, IOC_Offset) = (u32)f->pos;
            u32 x[14] = { [A(1)] = (u32)rq };
            if (zl_call(zl_sys, -456, x) || P32(rq, IOC_Actual) != (u32)n)   /* DoIO */
                r = cmd == IFFCMD_READ ? IFFERR_READ : IFFERR_WRITE;
        } else if (cmd == IFFCMD_CLEANUP) {
            u32 x[14] = { [A(1)] = (u32)rq };
            if (f->flags & IFFF_WRITE)
                P16(rq, IOC_Command) = 4, zl_call(zl_sys, -456, x);   /* CMD_UPDATE: the clip stored */
            else {                      /* read past the end: the device knows the reader is done */
                u8 b[16];
                do {
                    P16(rq, IOC_Command) = 2, P32(rq, IOC_Data) = (u32)b, P32(rq, IOC_Len) = sizeof b;
                    P32(rq, IOC_Offset) = (u32)f->pos;
                    if (zl_call(zl_sys, -456, x))
                        break;
                    f->pos += (s32)P32(rq, IOC_Actual);
                } while (P32(rq, IOC_Actual));
            }
        }
        if (!r && cmd != IFFCMD_INIT && cmd != IFFCMD_CLEANUP)
            f->pos += n;
        return r;
    }
    if (f->dos) {
        if (cmd == IFFCMD_READ)
            r = Read(f->stream, buf, n) == n ? 0 : IFFERR_READ;
        else if (cmd == IFFCMD_WRITE)
            r = Write(f->stream, buf, n) == n ? 0 : IFFERR_WRITE;
        else if (cmd == IFFCMD_SEEK)
            r = Seek(f->stream, n, 0) < 0 ? IFFERR_SEEK : 0;      /* OFFSET_CURRENT */
        else
            r = 0;
    } else if (f->hook) {
        u32 m[3] = { cmd, (u32)buf, (u32)n };
        r = (s32)zb_hookcall(f->hook, (u8 *)f, m);
        if (r && cmd == IFFCMD_READ) r = IFFERR_READ;
        if (r && cmd == IFFCMD_WRITE) r = IFFERR_WRITE;
        if (r && cmd == IFFCMD_SEEK) r = IFFERR_SEEK;
    } else
        return IFFERR_NOHOOK;
    if (!r && cmd != IFFCMD_INIT && cmd != IFFCMD_CLEANUP)
        f->pos += n;
    return r;
}
static s32 skip(struct iff *f, s32 n)  /* forward n bytes: seek, or read through when the stream cannot */
{
    if (n <= 0)
        return 0;
    if (io(f, IFFCMD_SEEK, 0, n) == 0)
        return 0;
    u8 b[64];
    while (n > 0) {
        s32 k = n > 64 ? 64 : n, r = io(f, IFFCMD_READ, b, k);
        if (r)
            return r;
        n -= k;
    }
    return 0;
}
static s32 rd32(struct iff *f, s32 *v) { u8 b[4]; s32 r = io(f, IFFCMD_READ, b, 4); *v = (s32)MK(b[0], b[1], b[2], b[3]); return r; }
static s32 wr32(struct iff *f, s32 v) { u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v }; return io(f, IFFCMD_WRITE, b, 4); }
static struct ctx *top(struct iff *f) { return f->depth > 0 ? &f->c[f->depth - 1] : 0; }
static void link_ctx(struct iff *f)    /* the public ContextNodes' links: the top first, as CurrentChunk/ParentChunk walk */
{
    for (s32 i = 0; i < f->depth; i++) {
        f->c[i].succ = i > 0 ? (u32)&f->c[i - 1] : 0;
        f->c[i].pred = i + 1 < f->depth ? (u32)&f->c[i + 1] : 0;
    }
}

u32 c_AllocIFF(void) { return AllocVec(sizeof(struct iff), MEMF_PUBLIC | MEMF_CLEAR); }
static void props_free(struct iff *f, u32 depth)
{
    while (f->nprop && f->prop[f->nprop - 1].depth >= depth) {
        f->nprop--;
        FreeVec(f->prop[f->nprop].data);
    }
    for (int i = 0; i < f->ncoll; i++)  /* a scope's collected chunks: the newest first in each chain */
        while (f->coll[i].head && f->coll[i].head->depth >= depth) {
            struct citem *c = f->coll[i].head;
            f->coll[i].head = c->next;
            FreeVec(c);
        }
}
/* the entry or exit handlers of the context c; IFF_RETURN2CLIENT or another error from one comes back */
static s32 handlers(struct iff *f, struct ctx *c, s32 cmd)
{
    for (int i = 0; i < f->nhand; i++)
        if (f->hand[i].cmd == cmd && f->hand[i].type == c->type && f->hand[i].id == c->id) {
            s32 m = cmd, r = (s32)zb_hookcall(f->hand[i].hook, f->hand[i].obj, (const u32 *)&m);
            if (r)
                return r;
        }
    return 0;
}
static s32 add_hand(struct iff *f, s32 type, s32 id, s32 pos, u8 *hook, u8 *obj, s32 cmd)
{
    (void)pos;                          /* (IFFSLI_*: every handler a handle has holds for the whole parse) */
    if (!f || !hook)
        return IFFERR_NOHOOK;
    if (f->nhand >= NHAND)
        return IFFERR_NOMEM;
    struct hand *h = &f->hand[f->nhand++];
    h->type = type, h->id = id, h->cmd = cmd, h->hook = hook, h->obj = obj;
    return 0;
}
s32 c_EntryHandler(struct iff *f, s32 type, s32 id, s32 pos, u8 *hook, u8 *obj) { return add_hand(f, type, id, pos, hook, obj, IFFCMD_ENTRY); }
s32 c_ExitHandler(struct iff *f, s32 type, s32 id, s32 pos, u8 *hook, u8 *obj) { return add_hand(f, type, id, pos, hook, obj, IFFCMD_EXIT); }
s32 c_CollectionChunk(struct iff *f, s32 type, s32 id)
{
    if (!f)
        return IFFERR_NOMEM;
    for (int i = 0; i < f->ncoll; i++)
        if (f->coll[i].type == type && f->coll[i].id == id)
            return 0;
    if (f->ncoll >= NCOLL)
        return IFFERR_NOMEM;
    f->coll[f->ncoll].type = type, f->coll[f->ncoll].id = id, f->coll[f->ncoll].head = 0;
    f->ncoll++;
    return 0;
}
s32 c_CollectionChunks(struct iff *f, const s32 *a, s32 n)
{
    for (s32 i = 0; a && i < n; i++) {
        s32 r = c_CollectionChunk(f, a[2 * i], a[2 * i + 1]);
        if (r)
            return r;
    }
    return 0;
}
/* FindCollection(iff a0, type d0, id d1) (-162): the newest collected chunk of that kind; its ci_Next the older ones,
 * the enclosing contexts' last */
u32 c_FindCollection(struct iff *f, s32 type, s32 id)
{
    for (int i = 0; f && i < f->ncoll; i++)
        if (f->coll[i].type == type && f->coll[i].id == id)
            return (u32)f->coll[i].head;
    return 0;
}
/* OpenClipboard(unit d0) (-246): a ClipboardHandle (its IOClipReq opened on clipboard.device's unit, its ports);
 * CloseClipboard(handle a0) (-252) */
static void port_init(u8 *p)
{
    u32 r[14] = { [D(0)] = (u32)-1 };
    s32 sig = (s32)zl_call(zl_sys, -330, r);       /* AllocSignal */
    u32 ft[14] = { [A(1)] = 0 };
    P8(p, 8) = 4;                       /* NT_MSGPORT */
    P8(p, 14) = 0;                      /* PA_SIGNAL */
    P8(p, 15) = (u8)(sig < 0 ? 31 : sig);
    P32(p, 16) = zl_call(zl_sys, -294, ft);         /* FindTask(0) */
    P32(p, 20) = (u32)(p + 24), P32(p, 24) = 0, P32(p, 28) = (u32)(p + 20);   /* NewList */
}
u32 c_OpenClipboard(u32 unit)
{
    u8 *h = (u8 *)AllocVec(CBH_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!h)
        return 0;
    port_init(h + 52), port_init(h + 86);
    P8(h, 8) = 7;                       /* NT_REPLYMSG */
    P32(h, IOC_ReplyPort) = (u32)(h + 52);
    P16(h, IOC_Length) = 52;
    u32 r[14] = { [A(0)] = (u32)"clipboard.device", [D(0)] = unit, [A(1)] = (u32)h, [D(1)] = 0 };
    if (zl_call(zl_sys, -444, r)) {     /* OpenDevice */
        for (int k = 0; k < 2; k++) {
            u32 fs[14] = { [D(0)] = P8(h, 52 + 34 * k + 15) };
            zl_call(zl_sys, -336, fs);  /* FreeSignal */
        }
        FreeVec(h);
        return 0;
    }
    return (u32)h;
}
void c_CloseClipboard(u8 *h)
{
    if (!h)
        return;
    u32 r[14] = { [A(1)] = (u32)h };
    zl_call(zl_sys, -450, r);           /* CloseDevice */
    for (int k = 0; k < 2; k++) {
        u32 fs[14] = { [D(0)] = P8(h, 52 + 34 * k + 15) };
        zl_call(zl_sys, -336, fs);
    }
    FreeVec(h);
}
void c_CloseIFF(struct iff *f);
void c_FreeIFF(struct iff *f) { if (f) { c_CloseIFF(f); FreeVec(f); } }
void c_InitIFF(struct iff *f, u32 flags, u8 *hook) { if (f) f->flags = (f->flags & ~0xFFFEu) | (flags & 0xFFFEu), f->hook = hook, f->dos = 0, f->clip = 0; }
void c_InitIFFasDOS(struct iff *f) { if (f) f->dos = 1, f->hook = 0, f->clip = 0; }
void c_InitIFFasClip(struct iff *f) { if (f) f->dos = 0, f->hook = 0, f->clip = 1; }
s32 c_OpenIFF(struct iff *f, u32 mode)
{
    if (!f)
        return IFFERR_NOMEM;
    if (!f->dos && !f->hook && !f->clip)
        return IFFERR_NOHOOK;
    f->flags = (f->flags & ~IFFF_WRITE) | (mode & IFFF_WRITE);
    f->depth = 0, f->pos = 0, f->done = 0, f->eoc = 0, f->open = 1;
    return io(f, IFFCMD_INIT, 0, 0);
}
s32 c_PopChunk(struct iff *f);
void c_CloseIFF(struct iff *f)
{
    if (!f || !f->open)
        return;
    if (f->flags & IFFF_WRITE)
        while (f->depth > 0 && c_PopChunk(f) == 0)
            ;
    f->depth = 0;
    props_free(f, 0);
    io(f, IFFCMD_CLEANUP, 0, 0);
    f->open = 0;
}

static int listed(struct iff *f, s32 type, s32 id, s32 kind)
{
    for (int i = 0; i < f->nstop; i++)
        if (f->stop[i][0] == type && f->stop[i][1] == id && f->stop[i][2] == kind)
            return 1;
    return 0;
}
static s32 add_stop(struct iff *f, s32 type, s32 id, s32 kind)
{
    if (listed(f, type, id, kind))
        return 0;
    if (!f || f->nstop >= NSTOP)
        return IFFERR_NOMEM;
    f->stop[f->nstop][0] = type, f->stop[f->nstop][1] = id, f->stop[f->nstop][2] = kind;
    f->nstop++;
    return 0;
}
s32 c_StopChunk(struct iff *f, s32 type, s32 id) { return f ? add_stop(f, type, id, 0) : IFFERR_NOMEM; }
s32 c_PropChunk(struct iff *f, s32 type, s32 id) { return f ? add_stop(f, type, id, 1) : IFFERR_NOMEM; }
s32 c_StopOnExit(struct iff *f, s32 type, s32 id) { return f ? add_stop(f, type, id, 2) : IFFERR_NOMEM; }
static s32 many(struct iff *f, const s32 *a, s32 n, s32 kind)
{
    for (s32 i = 0; a && i < n; i++) {
        s32 r = add_stop(f, a[2 * i], a[2 * i + 1], kind);
        if (r)
            return r;
    }
    return 0;
}
s32 c_StopChunks(struct iff *f, const s32 *a, s32 n) { return f ? many(f, a, n, 0) : IFFERR_NOMEM; }
s32 c_PropChunks(struct iff *f, const s32 *a, s32 n) { return f ? many(f, a, n, 1) : IFFERR_NOMEM; }
u32 c_FindProp(struct iff *f, s32 type, s32 id)
{
    for (int i = f ? f->nprop - 1 : -1; i >= 0; i--)
        if (f->prop[i].type == type && f->prop[i].id == id)
            return (u32)&f->prop[i].size;  /* a StoredProperty: sp_Size, then sp_Data */
    return 0;
}
u32 c_CurrentChunk(struct iff *f) { return f && f->depth > 0 ? (u32)top(f) : 0; }
u32 c_ParentChunk(struct ctx *c) { return c ? c->succ : 0; }

/* leave the top context: the rest of its data skipped, its padding byte, its size added to the parent's scan */
static s32 pop_read(struct iff *f)
{
    struct ctx *c = top(f);
    s32 h = handlers(f, c, IFFCMD_EXIT);    /* its exit handlers first (IFF_RETURN2CLIENT: back after the pop) */
    if (h && h != IFF_RETURN2CLIENT)
        return h;
    s32 r = skip(f, c->size - c->scan);
    if (!r && (c->size & 1))
        r = skip(f, 1);
    if (r)
        return r;
    props_free(f, (u32)f->depth);
    f->depth--;
    struct ctx *p = top(f);
    if (p)
        p->scan += 8 + c->size + (c->size & 1);
    link_ctx(f);
    return h;
}
/* ParseIFF(iff a0, control d0) (-42) */
s32 c_ParseIFF(struct iff *f, s32 ctl)
{
    if (!f || !f->open || (f->flags & IFFF_WRITE))
        return IFFERR_SYNTAX;
    for (;;) {
        struct ctx *c = top(f);
        if (c && !c->group) {           /* a data chunk we stopped at (or stored): on past it */
            int exitstop = listed(f, c->type, c->id, 2);
            s32 r = pop_read(f);
            if (r)
                return r == IFF_RETURN2CLIENT ? 0 : r;
            if (exitstop || ctl != IFFPARSE_SCAN)
                return IFFERR_EOC;
            continue;
        }
        if (c && c->scan >= c->size) {  /* a group ends */
            if (c->scan > c->size)
                return IFFERR_MANGLED;
            if (f->eoc) {
                f->eoc = 0;
                s32 r = pop_read(f);
                if (r)
                    return r == IFF_RETURN2CLIENT ? 0 : r;
                continue;
            }
            f->eoc = 1;
            if (ctl != IFFPARSE_SCAN || listed(f, c->type, c->id, 2))     /* (StopOnExit on a FORM: its end) */
                return IFFERR_EOC;
            continue;
        }
        if (!c && f->done)
            return IFFERR_EOF;
        s32 id, size, type = c ? c->type : 0;
        s32 r = rd32(f, &id);
        if (r)
            return !c ? IFFERR_EOF : r;
        if ((r = rd32(f, &size)))
            return r;
        if (size < 0 || (c && size > c->size - c->scan - 8))
            return IFFERR_MANGLED;
        if (!c && id != ID_FORM && id != ID_LIST && id != ID_CAT)
            return IFFERR_NOTIFF;
        if (f->depth >= NCTX)
            return IFFERR_NOMEM;
        int group = id == ID_FORM || id == ID_LIST || id == ID_CAT || id == ID_PROP;
        if (group) {
            if (size < 4 || (r = rd32(f, &type)))
                return r ? r : IFFERR_MANGLED;
        }
        if (!c)
            f->done = 1;                /* one top-level chunk a file */
        struct ctx *n = &f->c[f->depth++];
        n->id = id, n->type = type, n->size = size, n->scan = group ? 4 : 0, n->group = (u8)group, n->unknown = 0;
        link_ctx(f);
        if ((r = handlers(f, n, IFFCMD_ENTRY)))     /* its entry handlers (17.6) */
            return r == IFF_RETURN2CLIENT ? 0 : r;
        if (!group)                     /* a collected chunk: kept, newest first, for its enclosing FORM's scope */
            for (int i = 0; i < f->ncoll; i++)
                if (f->coll[i].type == type && f->coll[i].id == id) {
                    struct citem *ci = (struct citem *)AllocVec(sizeof *ci + (u32)size + 1, MEMF_PUBLIC);
                    if (!ci)
                        return IFFERR_NOMEM;
                    ci->data = (u8 *)(ci + 1), ci->size = size, ci->depth = (u32)f->depth - 1;
                    if ((r = io(f, IFFCMD_READ, ci->data, size))) {
                        FreeVec(ci);
                        return r;
                    }
                    n->scan = size;
                    ci->next = f->coll[i].head, f->coll[i].head = ci;
                    break;
                }
        if (!group && n->scan == size && size)  /* (collected: not a property or stop chunk as well) */
            continue;
        if (!group && listed(f, type, id, 1)) {     /* a property: stored, found later by FindProp */
            if (f->nprop < NPROP) {
                u8 *d = (u8 *)AllocVec(size ? (u32)size : 1, MEMF_PUBLIC);
                if (!d)
                    return IFFERR_NOMEM;
                if ((r = io(f, IFFCMD_READ, d, size))) {
                    FreeVec(d);
                    return r;
                }
                n->scan = size;
                /* stored in the enclosing FORM's scope: freed when it ends */
                struct sprop *sp = &f->prop[f->nprop++];
                sp->type = type, sp->id = id, sp->depth = (u32)f->depth - 1, sp->size = size, sp->data = d;
            }
            continue;
        }
        if (ctl != IFFPARSE_SCAN || (!group && listed(f, type, id, 0)))
            return 0;
    }
}

/* ReadChunkBytes(iff a0, buf a1, n d0) (-60): at most what the chunk has left; the count */
s32 c_ReadChunkBytes(struct iff *f, void *buf, s32 n)
{
    struct ctx *c = f ? top(f) : 0;
    if (!c || n < 0)
        return IFFERR_EOC;
    if (n > c->size - c->scan)
        n = c->size - c->scan;
    s32 r = io(f, IFFCMD_READ, buf, n);
    if (r)
        return r;
    c->scan += n;
    return n;
}
s32 c_ReadChunkRecords(struct iff *f, u8 *buf, s32 bpr, s32 nr)
{
    struct ctx *c = f ? top(f) : 0;
    if (!c || bpr <= 0 || nr < 0)
        return IFFERR_EOC;
    s32 k = (c->size - c->scan) / bpr;
    if (k > nr)
        k = nr;
    s32 r = c_ReadChunkBytes(f, buf, k * bpr);
    return r < 0 ? r : k;
}

/* PushChunk(iff a0, type d0, id d1, size d2) (-84): a new chunk written (a group's type after its header); its size
 * IFFSIZE_UNKNOWN: patched at PopChunk (the stream must seek back) */
s32 c_PushChunk(struct iff *f, s32 type, s32 id, s32 size)
{
    if (!f || !f->open)
        return IFFERR_SYNTAX;
    if (!(f->flags & IFFF_WRITE)) {     /* in read mode: a context of one's own (the autodoc allows it) */
        if (f->depth >= NCTX)
            return IFFERR_NOMEM;
        struct ctx *n = &f->c[f->depth++];
        n->id = id, n->type = type, n->size = size, n->scan = 0, n->group = 0, n->unknown = 0;
        link_ctx(f);
        return 0;
    }
    if (f->depth >= NCTX)
        return IFFERR_NOMEM;
    int group = id == ID_FORM || id == ID_LIST || id == ID_CAT || id == ID_PROP;
    struct ctx *n = &f->c[f->depth];
    n->id = id, n->type = group ? type : (top(f) ? top(f)->type : type), n->scan = 0, n->group = (u8)group;
    n->unknown = size == IFFSIZE_UNKNOWN;
    n->size = size;
    n->start = f->pos;
    s32 r = wr32(f, id);
    if (!r)
        r = wr32(f, n->unknown ? 0 : size);
    if (!r && group)
        r = wr32(f, type), n->scan = 4;
    if (r)
        return r;
    f->depth++;
    link_ctx(f);
    return 0;
}
/* PopChunk(iff a0) (-90): the chunk ended: its size patched when unknown, a padding byte when odd, its whole length
 * added to its parent */
s32 c_PopChunk(struct iff *f)
{
    struct ctx *c = f ? top(f) : 0;
    if (!c)
        return IFFERR_EOF;
    if (!(f->flags & IFFF_WRITE)) {
        f->depth--;
        link_ctx(f);
        return 0;
    }
    s32 r = 0;
    if (c->unknown) {                   /* back to its size field and forward again */
        s32 back = f->pos - (c->start + 4);
        if ((r = io(f, IFFCMD_SEEK, 0, -back)) == 0 && (r = wr32(f, c->scan)) == 0)
            r = io(f, IFFCMD_SEEK, 0, back - 4);
        if (r)
            return r;
        c->size = c->scan;
    } else if (c->scan != c->size)
        return IFFERR_MANGLED;
    if (c->size & 1) {
        u8 z = 0;
        if ((r = io(f, IFFCMD_WRITE, &z, 1)))
            return r;
    }
    f->depth--;
    struct ctx *p = top(f);
    if (p)
        p->scan += 8 + c->size + (c->size & 1);
    link_ctx(f);
    return 0;
}
s32 c_WriteChunkBytes(struct iff *f, const void *buf, s32 n)
{
    struct ctx *c = f ? top(f) : 0;
    if (!c || n < 0 || !(f->flags & IFFF_WRITE))
        return IFFERR_EOC;
    if (!c->unknown && n > c->size - c->scan)
        n = c->size - c->scan;
    s32 r = io(f, IFFCMD_WRITE, (void *)buf, n);
    if (r)
        return r;
    c->scan += n;
    return n;
}
s32 c_WriteChunkRecords(struct iff *f, const u8 *buf, s32 bpr, s32 nr)
{
    if (bpr <= 0 || nr < 0)
        return IFFERR_EOC;
    s32 r = c_WriteChunkBytes(f, buf, bpr * nr);
    return r < 0 ? r : r / bpr;
}

/* GoodID (-258): four printable characters, not starting with a blank; GoodType (-264): also no lower case or punctuation;
 * IDtoStr (-270) */
s32 c_GoodID(u32 id)
{
    if ((id >> 24) == ' ')
        return 0;
    for (int i = 0; i < 4; i++) {
        u32 c = id >> (24 - 8 * i) & 0xFF;
        if (c < ' ' || c > '~')
            return 0;
    }
    return 1;
}
s32 c_GoodType(u32 id)
{
    if (!c_GoodID(id))
        return 0;
    for (int i = 0; i < 4; i++) {
        u32 c = id >> (24 - 8 * i) & 0xFF;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' '))
            return 0;
    }
    return 1;
}
u32 c_IDtoStr(u32 id, char *buf)
{
    for (int i = 0; i < 4; i++)
        buf[i] = (char)(id >> (24 - 8 * i));
    buf[4] = 0;
    return (u32)buf;
}
u32 c_IffZero(void) { return 0; }
