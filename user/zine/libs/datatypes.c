/* SPDX-License-Identifier: GPL-2.0-only */
/* datatypes.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 17.6): the basics a
 * MUI program's pictures need. One data type, ILBM pictures (BMHD, CMAP, CAMG, BODY plain or ByteRun1, up to 8
 * planes, a mask plane skipped); a picture is a BOOPSI object of a private class on gadgetclass that answers the
 * picture class's attributes (PDTA_BitMap, PDTA_DestBitMap, PDTA_BitMapHeader, PDTA_ColorRegisters, PDTA_CRegs,
 * PDTA_NumColors, PDTA_ModeID, PDTA_ColorTable, DTA_NominalHoriz/Vert, ...), lays itself out for a screen
 * (DTM_PROCLAYOUT, GM_LAYOUT: with PDTA_Remap its colours become the screen's nearest pens, ObtainBestPenA, and a
 * bitmap of the screen's depth is made) and draws (GM_RENDER, DTM_DRAW). Anything that is not an ILBM file is "an
 * unknown data type" (DTERROR_UNKNOWN_DATATYPE), as on an Amiga without its datatype. Written from the datatypes
 * autodocs, the picture class's documentation, the IFF ILBM specification and the NDK's names and numbers
 * (datatypes/datatypes.h, datatypesclass.h, pictureclass.h); never from AmigaOS code. */
#include "zlib.h"

#define TAG_USER 0x80000000u
#define DTA_Dummy (TAG_USER + 0x1000)
#define DTA_TopVert (DTA_Dummy + 11)
#define DTA_TotalVert (DTA_Dummy + 13)
#define DTA_TotalHoriz (DTA_Dummy + 17)
#define DTA_GroupID (DTA_Dummy + 31)
#define DTA_Name (DTA_Dummy + 100)
#define DTA_SourceType (DTA_Dummy + 101)
#define DTA_Handle (DTA_Dummy + 102)
#define DTA_DataType (DTA_Dummy + 103)
#define DTA_ObjName (DTA_Dummy + 109)
#define DTA_NominalVert (DTA_Dummy + 124)
#define DTA_NominalHoriz (DTA_Dummy + 125)
#define PDTA_ModeID (DTA_Dummy + 200)
#define PDTA_BitMapHeader (DTA_Dummy + 201)
#define PDTA_BitMap (DTA_Dummy + 202)
#define PDTA_ColorRegisters (DTA_Dummy + 203)
#define PDTA_CRegs (DTA_Dummy + 204)
#define PDTA_GRegs (DTA_Dummy + 205)
#define PDTA_ColorTable (DTA_Dummy + 206)
#define PDTA_ColorTable2 (DTA_Dummy + 207)
#define PDTA_NumColors (DTA_Dummy + 209)
#define PDTA_NumAlloc (DTA_Dummy + 210)
#define PDTA_Remap (DTA_Dummy + 211)
#define PDTA_Screen (DTA_Dummy + 212)
#define PDTA_DestBitMap (DTA_Dummy + 215)
#define DTST_FILE 2
#define DTM_FRAMEBOX 0x601
#define DTM_PROCLAYOUT 0x602
#define DTM_ASYNCLAYOUT 0x603
#define DTM_REMOVEDTOBJECT 0x604
#define DTM_OBTAINDRAWINFO 0x640
#define DTM_DRAW 0x641
#define DTM_RELEASEDRAWINFO 0x642
#define OM_NEW 0x101
#define OM_DISPOSE 0x102
#define OM_SET 0x103
#define OM_GET 0x104
#define OM_UPDATE 0x108
#define GM_RENDER 1
#define GM_LAYOUT 6
#define DTERROR_UNKNOWN_DATATYPE 2000
#define DTERROR_COULDNT_OPEN 2002
#define ERROR_NO_FREE_STORE 103
#define MK(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))
#define GID_PICTURE MK('p', 'i', 'c', 't')
#define MAXFILE (1u << 20)              /* an ILBM file of at most 1 MB (limits.md) */

static u8 *Int, *Gfx, *Util, *cls;
extern void dt_disp(void);
#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; zl_call(base, lvo, _r); })

/* the one data type: the ILBM descriptor (a DataType: two Nodes, its header, a tool list, the comparison's name, the
 * attributes, its length; the DataTypeHeader: name, base name, pattern, mask, group, ID, mask length, pad, flags,
 * priority) */
static u32 dth[8] = { (u32)"ILBM", (u32)"ilbm", (u32)"#?", 0, GID_PICTURE, MK('I', 'L', 'B', 'M'), 0, 0 };
static u8 dtn[14 + 14 + 4 + 14 + 4 + 4 + 4];

/* a picture: its decoded image, its colours, what layout made */
struct pic {
    u8 bmhd[20];                        /* BitMapHeader: w, h, x, y, planes, masking, compression, pad, transparent,
                                         * aspects, page size */
    u8 *bm, *dest, *scr, *cm;           /* its BitMap, the screen's (after layout), the screen, its ColorMap */
    u32 ncol, modeid, remap;
    u8 *cr;                             /* ColorRegisters (ncol x 3 bytes) */
    u32 *cregs;                         /* 32-bit, for SetRGB32CM (ncol x 3 longs; one block with cr) */
    u8 pens[256];                       /* PDTA_ColorTable: each colour's pen after layout */
    u8 got;                             /* pens obtained (to release) */
    char name[64];
};
static struct pic pending;              /* decoded by NewDTObjectA, taken by OM_NEW */
#define INST(cl, o) ((struct pic *)((u8 *)(o) + P16(cl, 32)))
static u32 super(u8 *cl, u8 *o, u32 *msg) { return C(Util, -102, _r[A(0)] = P32(cl, 24), _r[A(2)] = (u32)o, _r[A(1)] = (u32)msg); }
static u32 tagdata(u32 tag, u32 def, u32 *tl) { return C(Util, -36, _r[D(0)] = tag, _r[D(1)] = def, _r[A(0)] = (u32)tl); }

static int setup(void)
{
    if (cls)
        return 1;
    Int = (u8 *)C(zl_sys, -552, _r[A(1)] = (u32)"intuition.library", _r[D(0)] = 39);
    Gfx = (u8 *)C(zl_sys, -552, _r[A(1)] = (u32)"graphics.library", _r[D(0)] = 39);
    Util = (u8 *)C(zl_sys, -552, _r[A(1)] = (u32)"utility.library", _r[D(0)] = 39);
    if (!Int || !Gfx || !Util)
        return 0;
    cls = (u8 *)C(Int, -678, _r[A(0)] = 0, _r[A(1)] = (u32)"gadgetclass", _r[A(2)] = 0, _r[D(0)] = sizeof(struct pic),
                  _r[D(1)] = 0);        /* MakeClass: private */
    if (!cls)
        return 0;
    P32(cls, 8) = (u32)dt_disp;         /* h_Entry */
    P32(dtn, 28) = (u32)dth;            /* dtn_Header */
    P32(dtn, 32) = (u32)(dtn + 36), P32(dtn, 40) = (u32)(dtn + 32);   /* dtn_ToolList: empty */
    P32(dtn, 54) = sizeof dtn;      /* dtn_Length */
    return 1;
}

/* ---- ILBM ---- */
static u32 be32(const u8 *p) { return MK(p[0], p[1], p[2], p[3]); }
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
/* the file's chunks into pending; 0 when it is not an ILBM picture this reads */
static int ilbm(const u8 *f, u32 n, struct pic *p)
{
    if (n < 12 || be32(f) != MK('F', 'O', 'R', 'M') || be32(f + 8) != MK('I', 'L', 'B', 'M'))
        return 0;
    u32 end = be32(f + 4) + 8 < n ? be32(f + 4) + 8 : n;
    const u8 *body = 0;
    u32 blen = 0, have = 0;
    for (u32 o = 12; o + 8 <= end;) {
        u32 id = be32(f + o), len = be32(f + o + 4);
        if (len > end - o - 8)
            return 0;
        const u8 *d = f + o + 8;
        if (id == MK('B', 'M', 'H', 'D') && len >= 20)
            zl_copy(p->bmhd, d, 20), have = 1;
        else if (id == MK('C', 'M', 'A', 'P') && !p->cr) {
            p->ncol = len / 3 > 256 ? 256 : len / 3;
            if (!(p->cregs = (u32 *)AllocVec(p->ncol * 15 + 4, MEMF_PUBLIC | MEMF_CLEAR)))
                return 0;
            p->cr = (u8 *)(p->cregs + p->ncol * 3);
            zl_copy(p->cr, d, p->ncol * 3);
        } else if (id == MK('C', 'A', 'M', 'G') && len >= 4)
            p->modeid = be32(d);
        else if (id == MK('B', 'O', 'D', 'Y'))
            body = d, blen = len;
        o += 8 + len + (len & 1);
    }
    u32 w = be16(p->bmhd), h = be16(p->bmhd + 2), depth = p->bmhd[8], mask = p->bmhd[9], comp = p->bmhd[10];
    if (!have || !body || !w || !h || w > 4096 || h > 4096 || !depth || depth > 8 || comp > 1)
        return 0;
    for (u32 i = 0; i < p->ncol * 3; i++)
        p->cregs[i] = p->cr[i] * 0x01010101u;
    p->bm = (u8 *)C(Gfx, -918, _r[D(0)] = w, _r[D(1)] = h, _r[D(2)] = depth, _r[D(3)] = 1, _r[A(0)] = 0);  /* AllocBitMap */
    if (!p->bm)
        return 0;
    u32 rb = (w + 15) / 16 * 2, bpr = P16(p->bm, 0), np = depth + (mask == 1);
    const u8 *s = body, *se = body + blen;
    for (u32 y = 0; y < h; y++)
        for (u32 pl = 0; pl < np; pl++) {
            u8 *dst = pl < depth ? (u8 *)P32(p->bm, 8 + 4 * pl) + y * bpr : 0;
            for (u32 x = 0; x < rb;) {
                if (s >= se)
                    return 1;           /* (a short BODY: the rest stays clear) */
                if (!comp) {
                    if (dst)
                        dst[x] = *s;
                    s++, x++;
                    continue;
                }
                s32 c = (signed char)*s++;
                if (c >= 0)
                    for (s32 k = 0; k <= c && x < rb && s < se; k++, x++, s++) {
                        if (dst)
                            dst[x] = *s;
                    }
                else if (c != -128 && s < se) {
                    for (s32 k = 0; k <= -c && x < rb; k++, x++)
                        if (dst)
                            dst[x] = *s;
                    s++;
                }
            }
        }
    return 1;
}

/* ---- layout: the colours to the screen's pens, a bitmap of the screen's depth ---- */
static void unlayout(struct pic *p)
{
    if (p->dest && p->dest != p->bm)
        C(Gfx, -924, _r[A(0)] = (u32)p->dest);     /* FreeBitMap */
    p->dest = 0;
    for (u32 i = 0; p->got && p->cm && i < p->ncol; i++)
        C(Gfx, -948, _r[A(0)] = (u32)p->cm, _r[D(0)] = p->pens[i]);   /* ReleasePen */
    p->got = 0;
}
static u32 layout(struct pic *p)
{
    if (p->dest)
        return 1;
    u8 *scr = p->scr;
    if (!scr || !p->remap) {
        p->dest = p->bm;
        for (u32 i = 0; i < 256; i++)
            p->pens[i] = (u8)i;
        return 1;
    }
    p->cm = (u8 *)P32(scr, 44 + 4);     /* its ViewPort's ColorMap */
    u8 *sbm = (u8 *)P32(scr, 84 + 4);   /* its RastPort's BitMap */
    u32 sd = sbm && P8(sbm, 5) < 8 ? P8(sbm, 5) : 8, w = be16(p->bmhd), h = be16(p->bmhd + 2), depth = p->bmhd[8];
    for (u32 i = 0; i < p->ncol; i++)
        p->pens[i] = p->cm ? (u8)C(Gfx, -840, _r[A(0)] = (u32)p->cm, _r[D(1)] = p->cregs[3 * i],
                                   _r[D(2)] = p->cregs[3 * i + 1], _r[D(3)] = p->cregs[3 * i + 2], _r[A(1)] = 0) : (u8)i;
    p->got = p->cm != 0;
    p->dest = (u8 *)C(Gfx, -918, _r[D(0)] = w, _r[D(1)] = h, _r[D(2)] = sd, _r[D(3)] = 1, _r[A(0)] = 0);
    if (!p->dest)
        return 0;
    u32 sbpr = P16(p->bm, 0), dbpr = P16(p->dest, 0);
    for (u32 y = 0; y < h; y++)
        for (u32 x = 0; x < w; x++) {
            u32 bit = 0x80 >> (x & 7), idx = 0;
            for (u32 pl = 0; pl < depth; pl++)
                if (((u8 *)P32(p->bm, 8 + 4 * pl))[y * sbpr + x / 8] & bit)
                    idx |= 1u << pl;
            u32 pen = idx < p->ncol ? p->pens[idx] : idx;
            for (u32 pl = 0; pl < sd; pl++)
                if (pen & (1u << pl))
                    ((u8 *)P32(p->dest, 8 + 4 * pl))[y * dbpr + x / 8] |= (u8)bit;
        }
    return 1;
}
static void blit(struct pic *p, u8 *rp, s32 x, s32 y, s32 sx, s32 sy, s32 w, s32 h)
{
    u8 *bm = p->dest ? p->dest : p->bm;
    s32 W = (s32)be16(p->bmhd), H = (s32)be16(p->bmhd + 2);
    if (!bm || !rp || sx >= W || sy >= H)
        return;
    w = w > W - sx ? W - sx : w, h = h > H - sy ? H - sy : h;
    if (w > 0 && h > 0)
        C(Gfx, -606, _r[A(0)] = (u32)bm, _r[D(0)] = (u32)sx, _r[D(1)] = (u32)sy, _r[A(1)] = (u32)rp,
          _r[D(2)] = (u32)x, _r[D(3)] = (u32)y, _r[D(4)] = (u32)w, _r[D(5)] = (u32)h, _r[D(6)] = 0xC0);  /* BltBitMapRastPort */
}

static void set_attrs(struct pic *p, u32 *tl)
{
    u32 v;
    if ((v = tagdata(PDTA_Screen, 0xFFFFFFFFu, tl)) != 0xFFFFFFFFu && (u8 *)v != p->scr)
        unlayout(p), p->scr = (u8 *)v;
    if ((v = tagdata(PDTA_Remap, 2, tl)) != 2 && v != p->remap)
        unlayout(p), p->remap = v;
}
/* the class's dispatcher (a0 the class, a2 the object, a1 the message) */
u32 c_dt_disp(u8 *cl, u8 *o, u32 *msg)
{
    struct pic *p = msg[0] != OM_NEW ? INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)super(cl, o, msg);
        if (n) {
            p = INST(cl, n);
            zl_copy(p, &pending, sizeof *p);
            pending.bm = 0, pending.cregs = 0, pending.cr = 0;
            set_attrs(p, (u32 *)msg[1]);
        }
        return (u32)n;
    }
    case OM_DISPOSE:
        unlayout(p);
        if (p->bm)
            C(Gfx, -924, _r[A(0)] = (u32)p->bm);
        if (p->cregs)
            FreeVec(p->cregs);
        p->bm = 0, p->cregs = 0, p->cr = 0;
        return super(cl, o, msg);
    case OM_SET:
    case OM_UPDATE:
        set_attrs(p, (u32 *)msg[1]);
        return super(cl, o, msg);
    case OM_GET: {
        u32 *st = (u32 *)msg[2], v;
        switch (msg[1]) {
        case PDTA_ModeID: v = p->modeid; break;
        case PDTA_BitMapHeader: v = (u32)p->bmhd; break;
        case PDTA_BitMap: v = (u32)p->bm; break;
        case PDTA_DestBitMap: v = (u32)(p->dest ? p->dest : p->bm); break;
        case PDTA_ColorRegisters: v = (u32)p->cr; break;
        case PDTA_CRegs: case PDTA_GRegs: v = (u32)p->cregs; break;
        case PDTA_ColorTable: case PDTA_ColorTable2: v = (u32)p->pens; break;
        case PDTA_NumColors: case PDTA_NumAlloc: v = p->ncol; break;
        case PDTA_Remap: v = p->remap; break;
        case PDTA_Screen: v = (u32)p->scr; break;
        case DTA_NominalHoriz: case DTA_TotalHoriz: v = be16(p->bmhd); break;
        case DTA_NominalVert: case DTA_TotalVert: v = be16(p->bmhd + 2); break;
        case DTA_ObjName: case DTA_Name: v = (u32)p->name; break;
        case DTA_GroupID: v = GID_PICTURE; break;
        case DTA_DataType: v = (u32)dtn; break;
        case DTA_TopVert: v = 0; break;
        default: return super(cl, o, msg);
        }
        if (st)
            *st = v;
        return 1;
    }
    case GM_LAYOUT:
    case DTM_PROCLAYOUT:
    case DTM_ASYNCLAYOUT:
        if (msg[0] == GM_LAYOUT)
            super(cl, o, msg);
        if (!p->scr && msg[1])          /* the GadgetInfo's screen (gi_Screen) */
            p->scr = (u8 *)P32(msg[1], 8);
        return layout(p);
    case DTM_FRAMEBOX: {
        u8 *fi = (u8 *)msg[3];          /* dtf_FrameInfo: PropertyFlags, Resolution, bits, Dimensions at 12 */
        if (fi && msg[4] >= 24)
            P32(fi, 12) = be16(p->bmhd), P32(fi, 16) = be16(p->bmhd + 2), P32(fi, 20) = p->bmhd[8];
        return 1;
    }
    case DTM_OBTAINDRAWINFO:
        set_attrs(p, (u32 *)msg[1]);
        return layout(p) ? (u32)p : 0;
    case DTM_RELEASEDRAWINFO:
    case DTM_REMOVEDTOBJECT:
        return 1;
    case DTM_DRAW:                      /* rp, left, top, width, height, topHoriz, topVert, tags */
        blit(p, (u8 *)msg[1], (s32)msg[2], (s32)msg[3], (s32)msg[6], (s32)msg[7], (s32)msg[4], (s32)msg[5]);
        return 1;
    case GM_RENDER: {                   /* gpr_GInfo, gpr_RPort: at the gadget's box */
        layout(p);
        blit(p, (u8 *)msg[2], (s16)P16(o, 4), (s16)P16(o, 6), 0, 0, (s16)P16(o, 8), (s16)P16(o, 10));
        return 1;
    }
    default:
        return super(cl, o, msg);
    }
}

/* NewDTObjectA(name d0, attrs a0) (-48): the file read whole, an ILBM decoded, the object made */
u32 c_NewDTObjectA(const char *name, u32 *tl)
{
    if (!setup() || !name) {
        SetIoErr(DTERROR_COULDNT_OPEN);
        return 0;
    }
    if (tagdata(DTA_SourceType, DTST_FILE, tl) != DTST_FILE) {
        SetIoErr(DTERROR_COULDNT_OPEN);   /* (the clipboard and RAM sources: not here) */
        return 0;
    }
    u32 fh = Open(name, MODE_OLDFILE);
    if (!fh)
        return 0;                       /* (IoErr: dos's reason) */
    s32 n = Seek(fh, 0, OFFSET_END);
    n = Seek(fh, 0, OFFSET_BEGINNING);
    u8 *f = n > 0 && (u32)n <= MAXFILE ? (u8 *)AllocVec((u32)n, MEMF_PUBLIC) : 0;
    s32 got = f ? Read(fh, f, n) : -1;
    Close(fh);
    for (u32 k = 0; k < sizeof pending; k++)
        ((u8 *)&pending)[k] = 0;
    pending.remap = 1;
    int ok = f && got == n && ilbm(f, (u32)n, &pending);
    if (f)
        FreeVec(f);
    if (!ok) {
        if (pending.bm)
            C(Gfx, -924, _r[A(0)] = (u32)pending.bm);
        if (pending.cregs)
            FreeVec(pending.cregs);
        pending.bm = 0, pending.cregs = 0, pending.cr = 0;
        SetIoErr(n > 0 && (u32)n > MAXFILE ? ERROR_NO_FREE_STORE : DTERROR_UNKNOWN_DATATYPE);
        return 0;
    }
    u32 i = 0;
    for (const char *s = name; *s && i < sizeof pending.name - 1; s++)
        pending.name[i++] = *s;
    u8 *o = (u8 *)C(Int, -636, _r[A(0)] = (u32)cls, _r[A(1)] = 0, _r[A(2)] = (u32)tl);    /* NewObjectA */
    if (!o) {                           /* (OM_NEW refused: the decoded picture freed here) */
        if (pending.bm)
            C(Gfx, -924, _r[A(0)] = (u32)pending.bm);
        if (pending.cregs)
            FreeVec(pending.cregs);
        pending.bm = 0, pending.cregs = 0, pending.cr = 0;
    }
    return (u32)o;
}
void c_DisposeDTObject(u8 *o) { if (o) C(Int, -642, _r[A(0)] = (u32)o); }
u32 c_SetDTAttrsA(u8 *o, u8 *w, u8 *req, u32 *tl)
{
    return o ? C(Int, -660, _r[A(0)] = (u32)o, _r[A(1)] = (u32)w, _r[A(2)] = (u32)req, _r[A(3)] = (u32)tl) : 0;
}
/* GetDTAttrsA(o a0, attrs a2) (-66): each tag's data a place for its value; the count answered */
u32 c_GetDTAttrsA(u8 *o, u32 *tl)
{
    u32 n = 0;
    for (u32 k = 0; o && tl && k < 256; k += 2) {
        if (tl[k] == 0)                 /* TAG_DONE */
            break;
        if (tl[k] == 2) {               /* TAG_MORE */
            tl = (u32 *)tl[k + 1], k = (u32)-2;
            continue;
        }
        if (tl[k] == 1 || tl[k] == 3 || !tl[k + 1])     /* TAG_IGNORE, TAG_SKIP (its count not followed) */
            continue;
        n += C(Int, -654, _r[D(0)] = tl[k], _r[A(0)] = (u32)o, _r[A(1)] = tl[k + 1]) != 0;   /* GetAttr */
    }
    return n;
}
s32 c_AddDTObject(u8 *w, u8 *req, u8 *o, s32 pos)
{
    return o && w ? (s32)C(Int, -438, _r[A(0)] = (u32)w, _r[A(1)] = (u32)o, _r[D(0)] = (u32)pos, _r[D(1)] = 1,
                          _r[A(2)] = (u32)req) : -1;
}
void c_RefreshDTObjectA(u8 *o, u8 *w, u8 *req, u32 *tl)
{
    (void)tl;
    if (o && w)
        C(Int, -432, _r[A(0)] = (u32)o, _r[A(1)] = (u32)w, _r[A(2)] = (u32)req, _r[D(0)] = 1);   /* RefreshGList */
}
u32 c_DoDTMethodA(u8 *o, u8 *w, u8 *req, u32 *msg)
{
    if (!o || !msg)
        return 0;
    if (w)
        return C(Int, -810, _r[A(0)] = (u32)o, _r[A(1)] = (u32)w, _r[A(2)] = (u32)req, _r[A(3)] = (u32)msg);
    return C(Util, -102, _r[A(0)] = P32(o, -4), _r[A(2)] = (u32)o, _r[A(1)] = (u32)msg);  /* CallHookPkt on OCLASS */
}
u32 c_DoAsyncLayout(u8 *o, u32 *gpl) { return c_DoDTMethodA(o, 0, 0, gpl); }
s32 c_RemoveDTObject(u8 *w, u8 *o) { return o && w ? (s32)C(Int, -444, _r[A(0)] = (u32)w, _r[A(1)] = (u32)o, _r[D(0)] = 1) : -1; }
static const u32 methods[] = { OM_NEW, OM_DISPOSE, OM_SET, OM_GET, OM_UPDATE, GM_LAYOUT, GM_RENDER, DTM_FRAMEBOX,
                               DTM_PROCLAYOUT, DTM_ASYNCLAYOUT, DTM_REMOVEDTOBJECT, DTM_OBTAINDRAWINFO, DTM_DRAW,
                               DTM_RELEASEDRAWINFO, 0xFFFFFFFFu };
u32 c_GetDTMethods(u8 *o) { return o ? (u32)methods : 0; }
u32 c_GetDTTriggerMethods(u8 *o) { (void)o; return 0; }
/* ObtainDataTypeA(type d0, handle a0, attrs a1) (-36): for a file (a lock), the ILBM descriptor when it is one */
u32 c_ObtainDataTypeA(u32 type, u32 handle, u32 *tl)
{
    (void)tl;
    if (!setup() || type != DTST_FILE || !handle) {
        SetIoErr(DTERROR_COULDNT_OPEN);
        return 0;
    }
    u32 l = C(zl_dos, -96, _r[D(1)] = handle);         /* DupLock */
    u32 fh = l ? C(zl_dos, -378, _r[D(1)] = l) : 0;    /* OpenFromLock (it takes the lock) */
    if (!fh) {
        if (l)
            C(zl_dos, -90, _r[D(1)] = l);              /* UnLock */
        return 0;
    }
    u8 b[12];
    s32 n = Read(fh, b, 12);
    Close(fh);
    if (n == 12 && be32(b) == MK('F', 'O', 'R', 'M') && be32(b + 8) == MK('I', 'L', 'B', 'M'))
        return (u32)dtn;
    SetIoErr(DTERROR_UNKNOWN_DATATYPE);
    return 0;
}
void c_ReleaseDataType(u8 *dt) { (void)dt; }       /* (the one descriptor is the library's own) */
u32 c_GetDTString(u32 id)
{
    return (u32)(id == DTERROR_UNKNOWN_DATATYPE ? "Unknown data type" : id == DTERROR_COULDNT_OPEN ?
                 "Couldn't open" : "");
}
