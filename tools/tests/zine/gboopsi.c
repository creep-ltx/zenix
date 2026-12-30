/* SPDX-License-Identifier: GPL-2.0-only */
/* gboopsi (DESIGN D57, docs/d57-zine-guest.md 16.10): BOOPSI in the guest runtime, loaded on demand. Written in C
 * with the NDK's names and numbers (no NDK file used), built like ggfx (ggadc.S's start, lcall and hook_c). One line
 * per check, "gboopsi: NAME ok" or "gboopsi: NAME BAD ...": a class of its own on rootclass and a subclass of it (the
 * instance offsets, OM_NEW/OM_SET/OM_GET, the object counts, FreeClass refusing a class with objects), icclass with
 * ICA_MAP, modelclass's broadcast, frameiclass and sysiclass drawn (pixels read back), utility's tag calls. Then a
 * window with a buttongclass, a propgclass, a gadget class of its own on gadgetclass and a strgclass, each answering
 * the test's clicks: "gboopsi: up ID CODE" (IDCMP_GADGETUP), "gboopsi: update ID TOP R" (IDCMP_IDCMPUPDATE: its GA_ID,
 * PGA_Top and 1 when its Qualifier has IEQUALIFIER_REPEAT), "gboopsi: string TEXT"; "gboopsi: end" at its close
 * gadget. `gboopsi checks`: the checks only. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;

u32 lcall(void *base, s32 lvo, u32 *r);         /* ggadc.S */
extern void hook_c(void);                       /* ggadc.S: a dispatcher's entry, the C function in h_SubEntry */
enum { D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5 };
static void *Sys, *Dos, *Int, *Gfx, *Util;

void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; lcall(base, lvo, _r); })
#define TAG_USER 0x80000000u
#define WA(n) (0x80000063u + (n))
#define OM_NEW 0x101
#define OM_DISPOSE 0x102
#define OM_SET 0x103
#define OM_GET 0x104
#define OM_NOTIFY 0x107
#define OM_UPDATE 0x108
#define OM_ADDMEMBER 0x109
#define ICA_TARGET 0x80040001u
#define ICA_MAP 0x80040002u
#define ICTARGET_IDCMP 0xFFFFFFFFu
#define IA_Width 0x80020003u
#define IA_Height 0x80020004u
#define IA_FrameType 0x8002001Bu
#define SYSIA_Which 0x8002000Du
#define SYSIA_DrawInfo 0x80020018u
#define GA_Left 0x80030001u
#define GA_Top 0x80030003u
#define GA_Width 0x80030005u
#define GA_Height 0x80030007u
#define GA_Image 0x8003000Au
#define GA_ID 0x80030010u
#define GA_IntuiText 0x80030022u
#define GA_DrawInfo 0x80030021u
#define IA_FGPen 0x80020005u
#define IA_Data 0x80020007u
#define GA_RelVerify 0x80030016u
#define GA_Previous 0x8003001Fu
#define PGA_Freedom 0x80031001u
#define PGA_Total 0x80031007u
#define PGA_Visible 0x80031008u
#define PGA_Top 0x80031009u
#define STRINGA_TextVal 0x80032012u
#define GM_RENDER 1
#define GM_GOACTIVE 2
#define GM_HANDLEINPUT 3
#define MY_VALUE (TAG_USER + 1)
#define MY_OTHER (TAG_USER + 2)

static void pr(const char *f, u32 a, u32 b, u32 c, u32 d)
{
    u32 v[4] = { a, b, c, d };
    C(Dos, -954, _r[D1] = (u32)f, _r[D2] = (u32)v);    /* VPrintf */
}
static void *lib(const char *n) { return (void *)C(Sys, -552, _r[A1] = (u32)n, _r[D0] = 0); }
static void ok(const char *what, int good, u32 a, u32 b)
{
    if (good)
        pr("gboopsi: %s ok\n", (u32)what, 0, 0, 0);
    else
        pr("gboopsi: %s BAD %ld %ld\n", (u32)what, a, b, 0);
}
/* the intuition and utility calls */
static u8 *make_class(const char *id, const char *sid, u8 *super, u32 isz)
{ return (u8 *)C(Int, -678, _r[A0] = (u32)id, _r[A1] = (u32)sid, _r[A2] = (u32)super, _r[D0] = isz, _r[D1] = 0); }
static u8 *new_obj(u8 *cl, const char *id, const u32 *tags)
{ return (u8 *)C(Int, -636, _r[A0] = (u32)cl, _r[A1] = (u32)id, _r[A2] = (u32)tags); }
static void dispose(u8 *o) { C(Int, -642, _r[A0] = (u32)o); }
static u32 set_attrs(u8 *o, const u32 *tags) { return C(Int, -648, _r[A0] = (u32)o, _r[A1] = (u32)tags); }
static u32 get_attr(u32 id, u8 *o) { u32 v = 0xDEAD; C(Int, -654, _r[D0] = id, _r[A0] = (u32)o, _r[A1] = (u32)&v); return v; }
static u32 free_class(u8 *cl) { return C(Int, -714, _r[A0] = (u32)cl); }
static u32 hook(u8 *h, u8 *o, const u32 *msg) { return C(Util, -102, _r[A0] = (u32)h, _r[A2] = (u32)o, _r[A1] = (u32)msg); }
static u32 dom(u8 *o, const u32 *msg) { return hook(*(u8 **)(o - 4), o, msg); }
static u32 dosuper(u8 *cl, u8 *o, const u32 *msg) { return hook(*(u8 **)(cl + 24), o, msg); }
#define INST(cl, o) ((u32 *)((o) + *(u16 *)((cl) + 32)))

/* a class of its own on rootclass: one long, MY_VALUE (ISGU); OM_UPDATE counted */
static u32 updates;
static u32 my_disp(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (n)
            *INST(cl, n) = C(Util, -36, _r[D0] = MY_VALUE, _r[D1] = 1, _r[A0] = msg[1]);   /* GetTagData */
        return (u32)n;
    }
    case OM_SET:
    case OM_UPDATE: {
        u32 *t = (u32 *)C(Util, -30, _r[D0] = MY_VALUE, _r[A0] = msg[1]);                  /* FindTagItem */
        if (t)
            *INST(cl, o) = t[1];
        if (msg[0] == OM_UPDATE)
            updates++;
        return 1;
    }
    case OM_GET:
        if (msg[1] == MY_VALUE) {
            *(u32 *)msg[2] = *INST(cl, o);
            return 1;
        }
        return dosuper(cl, o, msg);
    default:
        return dosuper(cl, o, msg);
    }
}
/* a gadget class of its own on gadgetclass: drawn in pen 3; a press ends it at once with termination code 77 */
static u32 rend_rp, girp;                /* the RastPorts it was given: pens and mode (22.19), 0 as AmigaOS 3.1 gives them */
static u32 rp_odd(u8 *rp)
{
    return !rp || *(u32 *)(rp + 24) != 0xFF010001u || rp[28] || rp[29] || *(u32 *)(rp + 8) || *(u16 *)(rp + 34) != 0xFFFF;
}
static u32 cg_disp(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case GM_RENDER: {
        u8 *rp = (u8 *)msg[2], *g = (u8 *)C(Int, -558, _r[A0] = msg[1]);
        rend_rp |= 2 | rp_odd(rp), girp |= rp_odd(g);
        if (g)
            C(Int, -564, _r[A0] = (u32)g);
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 3);
        C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = *(u16 *)(o + 4), _r[D1] = *(u16 *)(o + 6),
          _r[D2] = *(u16 *)(o + 4) + *(u16 *)(o + 8) - 1u, _r[D3] = *(u16 *)(o + 6) + *(u16 *)(o + 10) - 1u);
        return 1;
    }
    case GM_GOACTIVE:
        *(u32 *)msg[3] = 77;
        return 2 | 8;                   /* GMR_NOREUSE | GMR_VERIFY */
    default:
        return dosuper(cl, o, msg);
    }
}

/* 17.7: a gadget class that stays active: a press outside it ends it with GMR_REUSE (the press is then the window's:
 * the button under it gets it), Tab with GMR_NEXTACTIVE (the next gadget with GFLG_TABCYCLE is activated: GM_GOACTIVE
 * without an event, said as "activated ID") */
#define GA_TabCycle 0x80030024u
static u32 cg2_disp(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case GM_RENDER: {
        u8 *rp = (u8 *)msg[2];
        C(Gfx, -342, _r[A1] = (u32)rp, _r[D0] = 2);
        C(Gfx, -306, _r[A1] = (u32)rp, _r[D0] = *(u16 *)(o + 4), _r[D1] = *(u16 *)(o + 6),
          _r[D2] = *(u16 *)(o + 4) + *(u16 *)(o + 8) - 1u, _r[D3] = *(u16 *)(o + 6) + *(u16 *)(o + 10) - 1u);
        return 1;
    }
    case GM_GOACTIVE:
        if (!msg[2])
            pr("gboopsi: activated %ld\n", *(u16 *)(o + 38), 0, 0, 0);
        return 0;                       /* GMR_MEACTIVE */
    case GM_HANDLEINPUT: {
        u8 *ie = (u8 *)msg[2];
        s16 mx = (s16)(msg[4] >> 16), my = (s16)msg[4];
        if (ie[4] == 2 && *(u16 *)(ie + 6) == 0x68 &&            /* IECLASS_RAWMOUSE, SELECTDOWN outside */
            (mx < 0 || my < 0 || mx >= *(s16 *)(o + 8) || my >= *(s16 *)(o + 10)))
            return 4;                   /* GMR_REUSE */
        if (ie[4] == 1 && *(u16 *)(ie + 6) == 0x42)               /* IECLASS_RAWKEY, Tab */
            return 0x10 | 2;            /* GMR_NEXTACTIVE | GMR_NOREUSE */
        return 0;
    }
    default:
        return dosuper(cl, o, msg);
    }
}

static void check_classes(void)
{
    u8 *cl = make_class(0, "rootclass", 0, 4), *sub = cl ? make_class(0, 0, cl, 8) : 0;
    if (!cl || !sub) {
        ok("rootclass", 0, (u32)cl, (u32)sub);
        return;
    }
    *(u32 *)(cl + 8) = *(u32 *)(sub + 8) = (u32)hook_c;
    *(u32 *)(cl + 12) = *(u32 *)(sub + 12) = (u32)my_disp;
    u32 t1[] = { MY_VALUE, 42, 0 }, t2[] = { MY_VALUE, 7, 0 };
    u8 *o = new_obj(cl, 0, t1), *s = new_obj(sub, 0, t1);
    u32 v1 = o ? get_attr(MY_VALUE, o) : 0;
    if (o)
        set_attrs(o, t2);
    u32 v2 = o ? get_attr(MY_VALUE, o) : 0;
    ok("rootclass", o && s && v1 == 42 && v2 == 7 && *(u16 *)(cl + 32) == 0 && *(u16 *)(sub + 32) == 4 &&
       *(u32 *)(cl + 44) == 1 && ((u32)o & 3) == 0 && *(u8 **)(o - 4) == cl, v1, v2);
    ok("freeclass", !free_class(cl) && !free_class(sub), 0, 0);    /* objects and a subclass: refused */
    /* icclass: OM_UPDATE of MY_OTHER mapped onto MY_VALUE and given to the target */
    u32 map[] = { MY_OTHER, MY_VALUE, 0 }, it[] = { ICA_TARGET, (u32)o, ICA_MAP, (u32)map, 0 };
    u8 *ic = new_obj(0, "icclass", it);
    u32 up[] = { MY_OTHER, 5, 0 }, um[4] = { OM_UPDATE, (u32)up, 0, 0 };
    if (ic)
        dom(ic, um);
    ok("icclass", ic && get_attr(MY_VALUE, o) == 5 && get_attr(ICA_TARGET, ic) == (u32)o, (u32)ic, get_attr(MY_VALUE, o));
    /* modelclass: a member hears an OM_NOTIFY to the model as OM_UPDATE */
    u8 *model = new_obj(0, "modelclass", 0), *mem = new_obj(cl, 0, t1);
    u32 am[2] = { OM_ADDMEMBER, (u32)mem }, nt[] = { MY_VALUE, 9, 0 }, nm[4] = { OM_NOTIFY, (u32)nt, 0, 0 };
    updates = 0;
    if (model && mem) {
        dom(model, am);
        dom(model, nm);
    }
    ok("modelclass", model && mem && get_attr(MY_VALUE, mem) == 9 && updates == 1, updates, 0);
    dispose(ic);
    dispose(model);                     /* its member with it */
    dispose(o);
    dispose(s);
    ok("disposed", free_class(sub) && free_class(cl), 0, 0);
    ok("unknown", new_obj(0, "nosuchclass", 0) == 0, 0, 0);
    dispose(0);
}

static u8 *rp;
static u32 px(int x, int y) { return C(Gfx, -318, _r[A1] = (u32)rp, _r[D0] = (u32)x, _r[D1] = (u32)y); }
static void check_images(u8 *w, u16 *pens)
{
    rp = *(u8 **)(w + 50);
    void *dri = (void *)C(Int, -690, _r[A0] = *(u32 *)(w + 46));
    u32 ft[] = { IA_Width, 40, IA_Height, 20, IA_FrameType, 1, 0 };
    u8 *fr = new_obj(0, "frameiclass", ft);
    if (fr)
        C(Int, -618, _r[A0] = (u32)rp, _r[A1] = (u32)fr, _r[D0] = 200, _r[D1] = 20, _r[D2] = 0, _r[A2] = (u32)dri);
    ok("frameiclass", fr && px(200, 20) == pens[3] && px(239, 39) == pens[4] && px(220, 30) == pens[7],
       px(200, 20), px(239, 39));
    u32 st[] = { SYSIA_Which, 14, SYSIA_DrawInfo, (u32)dri, 0 };   /* CHECKIMAGE */
    u8 *si = new_obj(0, "sysiclass", st);
    u32 sw = si ? get_attr(IA_Width, si) : 0, sh = si ? get_attr(IA_Height, si) : 0;
    if (si)
        C(Int, -618, _r[A0] = (u32)rp, _r[A1] = (u32)si, _r[D0] = 245, _r[D1] = 20, _r[D2] = 1, _r[A2] = (u32)dri);
    ok("sysiclass", si && sw == 26 && sh == 11 && px(245, 20) == pens[4] && px(245 + 25, 30) == pens[3], sw, sh);
    dispose(fr);
    dispose(si);
}

/* an IntuiText in itexticlass and in frbuttonclass: IA_FGPen and TEXTPEN, JAM1, not its own pens (d57 25.9: as measured on 3.1) */
static void check_texts(u8 *w, u16 *pens)
{
    void *dri = (void *)C(Int, -690, _r[A0] = *(u32 *)(w + 46));
    static u32 it[5];
    *(u8 *)it = 0, *((u8 *)it + 1) = 2, *((u8 *)it + 2) = 1, it[3] = (u32)"HH";    /* pens 0 and 2, JAM2 */
    u32 xt[] = { IA_Data, (u32)it, IA_FGPen, 3, 0 }, ft[] = { IA_FrameType, 1, 0 };
    u8 *im = new_obj(0, "itexticlass", xt), *fr = new_obj(0, "frameiclass", ft);
    u32 bt[] = { GA_Left, 240, GA_Top, 110, GA_Image, (u32)fr, GA_IntuiText, (u32)it, GA_DrawInfo, (u32)dri, 0 };
    u8 *g = new_obj(0, "frbuttonclass", bt);
    if (!im || !g) {
        ok("texts' pens", 0, (u32)im, (u32)g);
        return;
    }
    C(Int, -114, _r[A0] = (u32)rp, _r[A1] = (u32)im, _r[D0] = 240, _r[D1] = 130);
    C(Int, -438, _r[A0] = (u32)w, _r[A1] = (u32)g, _r[D0] = 0, _r[D1] = 1, _r[A2] = 0);
    C(Int, -432, _r[A0] = (u32)g, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = 1);
    u32 a = px(240, 130) << 8 | px(247, 130) << 4 | px(240, 130 + 3), b = px(244, 112) << 4 | px(251, 112);
    ok("texts' pens", a == (3u << 8 | px(239, 130) << 4 | 3) && b == ((u32)pens[2] << 4 | pens[7]), a, b);
    C(Int, -228, _r[A0] = (u32)w, _r[A1] = (u32)g);     /* RemoveGadget */
    dispose(g), dispose(fr), dispose(im);
}

static void check_tags(void)
{
    u32 tl[] = { TAG_USER + 1, 1, TAG_USER + 2, 2, TAG_USER + 3, 3, 0 }, keep[] = { TAG_USER + 1, TAG_USER + 3, 0 };
    u32 n = C(Util, -96, _r[A0] = (u32)tl, _r[A1] = (u32)keep, _r[D0] = 0);       /* FilterTagItems, TAGFILTER_AND */
    u32 map[] = { TAG_USER + 1, TAG_USER + 9, 0 };
    C(Util, -60, _r[A0] = (u32)tl, _r[A1] = (u32)map, _r[D0] = 1);                 /* MapTags, MAP_KEEP_NOT_FOUND */
    u32 *c = (u32 *)C(Util, -72, _r[A0] = (u32)tl);                                /* CloneTagItems */
    u32 chg[] = { TAG_USER + 3, 30, 0 };
    if (c)
        C(Util, -186, _r[A0] = (u32)c, _r[A1] = (u32)chg);                         /* ApplyTagChanges */
    ok("tags", n == 2 && tl[0] == TAG_USER + 9 && c && C(Util, -36, _r[D0] = TAG_USER + 3, _r[D1] = 0, _r[A0] = (u32)c) == 30,
       n, tl[0]);
    C(Util, -78, _r[A0] = (u32)c);
}

/* iffparse.library (16.5): a FORM written to T: (a property chunk and a data chunk, one of unknown size patched at
 * PopChunk, an odd length padded), read back: the property found with FindProp, the data at its StopChunk */
#define MKID(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))
static void check_iff(void)
{
    void *Iff = lib("iffparse.library");
    u8 *iff = Iff ? (u8 *)C(Iff, -30) : 0;
    u32 ok1 = 0, ok2 = 0, ok3 = 0;
    if (!iff) {
        ok("iffparse", 0, (u32)Iff, 0);
        return;
    }
    u32 fh = C(Dos, -30, _r[D1] = (u32)"T:gboopsi.iff", _r[D2] = 1006);
    *(u32 *)iff = fh;
    C(Iff, -234, _r[A0] = (u32)iff);                                           /* InitIFFasDOS */
    if (fh && C(Iff, -36, _r[A0] = (u32)iff, _r[D0] = 1) == 0) {                /* OpenIFF, IFFF_WRITE */
        C(Iff, -84, _r[A0] = (u32)iff, _r[D0] = MKID('P', 'R', 'E', 'F'), _r[D1] = MKID('F', 'O', 'R', 'M'), _r[D2] = (u32)-1);
        C(Iff, -84, _r[A0] = (u32)iff, _r[D0] = 0, _r[D1] = MKID('P', 'R', 'H', 'D'), _r[D2] = 3);
        C(Iff, -66, _r[A0] = (u32)iff, _r[A1] = (u32)"abc", _r[D0] = 3);
        C(Iff, -90, _r[A0] = (u32)iff);
        C(Iff, -84, _r[A0] = (u32)iff, _r[D0] = 0, _r[D1] = MKID('D', 'A', 'T', 'A'), _r[D2] = (u32)-1);
        C(Iff, -66, _r[A0] = (u32)iff, _r[A1] = (u32)"hello", _r[D0] = 5);
        C(Iff, -90, _r[A0] = (u32)iff);
        ok1 = C(Iff, -90, _r[A0] = (u32)iff) == 0;                              /* the FORM's size patched */
        C(Iff, -48, _r[A0] = (u32)iff);
    }
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    fh = C(Dos, -30, _r[D1] = (u32)"T:gboopsi.iff", _r[D2] = 1005);
    *(u32 *)iff = fh;
    C(Iff, -234, _r[A0] = (u32)iff);
    if (fh && C(Iff, -36, _r[A0] = (u32)iff, _r[D0] = 0) == 0) {
        C(Iff, -114, _r[A0] = (u32)iff, _r[D0] = MKID('P', 'R', 'E', 'F'), _r[D1] = MKID('P', 'R', 'H', 'D'));  /* PropChunk */
        C(Iff, -126, _r[A0] = (u32)iff, _r[D0] = MKID('P', 'R', 'E', 'F'), _r[D1] = MKID('D', 'A', 'T', 'A'));  /* StopChunk */
        if (C(Iff, -42, _r[A0] = (u32)iff, _r[D0] = 0) == 0) {                 /* ParseIFF, IFFPARSE_SCAN */
            char b[8] = { 0 };
            u8 *cn = (u8 *)C(Iff, -174, _r[A0] = (u32)iff);                    /* CurrentChunk */
            s32 n = (s32)C(Iff, -60, _r[A0] = (u32)iff, _r[A1] = (u32)b, _r[D0] = 7);
            ok2 = cn && *(u32 *)(cn + 8) == MKID('D', 'A', 'T', 'A') && *(u32 *)(cn + 16) == 5 && n == 5 && b[0] == 'h' && b[4] == 'o';
            u32 *sp = (u32 *)C(Iff, -156, _r[A0] = (u32)iff, _r[D0] = MKID('P', 'R', 'E', 'F'), _r[D1] = MKID('P', 'R', 'H', 'D'));
            ok3 = sp && sp[0] == 3 && ((char *)sp[1])[2] == 'c';
        }
        ok3 = ok3 && C(Iff, -42, _r[A0] = (u32)iff, _r[D0] = 0) == (u32)-1;      /* IFFERR_EOF at its end */
        C(Iff, -48, _r[A0] = (u32)iff);
    }
    if (fh)
        C(Dos, -36, _r[D1] = fh);
    C(Iff, -54, _r[A0] = (u32)iff);                                             /* FreeIFF */
    ok("iffparse", ok1 && ok2 && ok3, ok1 << 2 | ok2 << 1 | ok3, 0);
}

/* the step's other calls (16.5): commodities' ParseIX and MatchIX (Esc down matches, its key-up does not, Shift+Esc
 * neither; "-upstroke" both), AllocBitMap, ObtainPen, AllocDosObject, CompareDates, SameLock, GetProgramName */
static void check_calls(void)
{
    void *Cx = lib("commodities.library");
    u8 ix[12] = { 0 }, ie[22] = { 0 }, ix2[12] = { 0 };
    s32 pr = Cx ? (s32)C(Cx, -132, _r[A0] = (u32)"esc", _r[A1] = (u32)ix) : -9;
    s32 pr2 = Cx ? (s32)C(Cx, -132, _r[A0] = (u32)"-upstroke esc", _r[A1] = (u32)ix2) : -9;
    ie[4] = 1, *(u16 *)(ie + 6) = 0x45;
    u32 down = C(Cx, -204, _r[A0] = (u32)ie, _r[A1] = (u32)ix);
    *(u16 *)(ie + 6) = 0xC5;
    u32 up = C(Cx, -204, _r[A0] = (u32)ie, _r[A1] = (u32)ix), up2 = C(Cx, -204, _r[A0] = (u32)ie, _r[A1] = (u32)ix2);
    *(u16 *)(ie + 6) = 0x45, *(u16 *)(ie + 8) = 1;
    u32 shifted = C(Cx, -204, _r[A0] = (u32)ie, _r[A1] = (u32)ix);
    ok("matchix", pr == 0 && pr2 == 0 && down && !up && up2 && !shifted, (u32)pr, down << 3 | up << 2 | up2 << 1 | shifted);
    u8 *bm = (u8 *)C(Gfx, -918, _r[D0] = 100, _r[D1] = 10, _r[D2] = 3, _r[D3] = 1, _r[A0] = 0);   /* AllocBitMap, BMF_CLEAR */
    int bmok = bm && *(u16 *)bm == 14 && *(u16 *)(bm + 2) == 10 && bm[5] == 3 && *(u32 *)(bm + 8) && !**(u8 **)(bm + 16);
    C(Gfx, -924, _r[A0] = (u32)bm);
    s32 pen = (s32)C(Gfx, -954, _r[A0] = 0, _r[D0] = (u32)-1, _r[D1] = 0, _r[D2] = 0, _r[D3] = 0, _r[D4] = 0);
    s32 ex = (s32)C(Gfx, -954, _r[A0] = 0, _r[D0] = (u32)-1, _r[D1] = 0, _r[D2] = 0, _r[D3] = 0, _r[D4] = 1);
    u8 *pkt = (u8 *)C(Dos, -228, _r[D1] = 3, _r[D2] = 0);                       /* DOS_STDPKT */
    int pk = pkt && *(u32 *)(pkt - 10) == (u32)pkt && *(u32 *)pkt == (u32)pkt - 20;      /* (the packet itself: d57 25.3) */
    C(Dos, -234, _r[D1] = 3, _r[D2] = (u32)pkt);
    s32 d1[3] = { 10, 5, 0 }, d2[3] = { 10, 6, 0 };
    s32 cd = (s32)C(Dos, -738, _r[D1] = (u32)d1, _r[D2] = (u32)d2);
    u32 l1 = C(Dos, -84, _r[D1] = (u32)"T:", _r[D2] = -2), l2 = C(Dos, -84, _r[D1] = (u32)"T:", _r[D2] = -2);
    s32 same = (s32)C(Dos, -420, _r[D1] = l1, _r[D2] = l2);
    C(Dos, -90, _r[D1] = l1), C(Dos, -90, _r[D1] = l2);
    char pn[40] = { 0 };
    u32 gp = C(Dos, -576, _r[D1] = (u32)pn, _r[D2] = sizeof pn);
    ok("calls", bmok && pen >= 0 && ex == -1 && pk && cd > 0 && same == 0 && gp && pn[0], (u32)(bmok << 4 | (pen >= 0) << 3 | (ex == -1) << 2 | pk << 1 | (cd > 0)), (u32)same);
}

/* SetFunction on a BOOPSI slot before its first call (17.7): the answer must be the real vector (boopsi.library loaded
 * first), so a program's patch can call it or put it back; the patch answers 1234 */
__asm__(".globl gb_patch\ngb_patch: move.l #1234,%d0\n rts");
extern void gb_patch(void);
static void check_setfunction(void)
{
    u32 old = C(Sys, -420, _r[A1] = (u32)Int, _r[A0] = (u32)-654, _r[D0] = (u32)gb_patch);
    u32 v = C(Int, -654, _r[D0] = 1, _r[A0] = 0, _r[A1] = 0);
    u32 back = C(Sys, -420, _r[A1] = (u32)Int, _r[A0] = (u32)-654, _r[D0] = old);
    u32 slot = (u32)Int - 654;
    ok("setfunction", v == 1234 && back == (u32)gb_patch && old && (old < slot - 6 || old > slot + 6) &&
       *(u16 *)slot == 0x4EF9, v, old);
}

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    Util = lib("utility.library");
    const char *args = (const char *)C(Dos, -534);        /* GetArgStr */
    int only = args && args[0] == 'c';
    check_setfunction();
    check_classes();
    check_tags();
    check_iff();
    check_calls();
    u8 *cgc = make_class(0, "gadgetclass", 0, 0);
    if (cgc)
        *(u32 *)(cgc + 8) = (u32)hook_c, *(u32 *)(cgc + 12) = (u32)cg_disp;
    u32 fr_t[] = { IA_FrameType, 1, 0 };
    u8 *frame = new_obj(0, "frameiclass", fr_t);
    u32 bt[] = { GA_Left, 20, GA_Top, 60, GA_Width, 60, GA_Height, 14, GA_Image, (u32)frame, GA_ID, 1, GA_RelVerify, 1,
                 ICA_TARGET, ICTARGET_IDCMP, 0 };
    u8 *but = new_obj(0, "buttongclass", bt);
    u32 pt[] = { GA_Left, 120, GA_Top, 20, GA_Width, 16, GA_Height, 80, GA_ID, 2, GA_RelVerify, 1, GA_Previous, (u32)but,
                 PGA_Freedom, 4, PGA_Total, 100, PGA_Visible, 10, PGA_Top, 0, ICA_TARGET, ICTARGET_IDCMP, 0 };
    u8 *prop = new_obj(0, "propgclass", pt);
    u32 ct[] = { GA_Left, 160, GA_Top, 60, GA_Width, 30, GA_Height, 20, GA_ID, 3, GA_RelVerify, 1, GA_Previous, (u32)prop, 0 };
    u8 *cg = cgc ? new_obj(cgc, 0, ct) : 0;
    u32 sgt[] = { GA_Left, 20, GA_Top, 100, GA_Width, 100, GA_Height, 12, GA_ID, 4, GA_RelVerify, 1, GA_Previous, (u32)cg,
                  STRINGA_TextVal, (u32)"ab", 0 };
    u8 *str = new_obj(0, "strgclass", sgt);
    u8 *cgc2 = make_class(0, "gadgetclass", 0, 0);
    if (cgc2)
        *(u32 *)(cgc2 + 8) = (u32)hook_c, *(u32 *)(cgc2 + 12) = (u32)cg2_disp;
    u32 c5t[] = { GA_Left, 210, GA_Top, 60, GA_Width, 20, GA_Height, 20, GA_ID, 5, GA_TabCycle, 1, GA_Previous, (u32)str, 0 };
    u8 *cg5 = cgc2 ? new_obj(cgc2, 0, c5t) : 0;
    u32 c6t[] = { GA_Left, 240, GA_Top, 60, GA_Width, 20, GA_Height, 20, GA_ID, 6, GA_TabCycle, 1, GA_Previous, (u32)cg5, 0 };
    u8 *cg6 = cgc2 ? new_obj(cgc2, 0, c6t) : 0;
    ok("gadgets", but && prop && cg && str && *(u32 *)but == (u32)prop && *(u16 *)(prop + 16) == 5, (u32)but, (u32)prop);
    if (only)
        return 0;
    u32 wt[] = { WA(1), 40, WA(2), 30, WA(3), 300, WA(4), 150, WA(0xB), (u32)"gboopsi",
                 WA(7), 0x00800000u | 0x40u | 0x200u, WA(0x1F), 1, WA(0x20), 1, WA(0x21), 1, WA(0x26), 1, 0 };
    u8 *w = (u8 *)C(Int, -606, _r[A0] = 0, _r[A1] = (u32)wt);
    if (!w) {
        pr("gboopsi: no window\n", 0, 0, 0, 0);
        return 20;
    }
    void *dri = (void *)C(Int, -690, _r[A0] = *(u32 *)(w + 46));
    u16 *pens = *(u16 **)((u8 *)dri + 4);
    check_images(w, pens);
    check_texts(w, pens);
    C(Int, -438, _r[A0] = (u32)w, _r[A1] = (u32)but, _r[D0] = (u32)-1, _r[D1] = (u32)-1, _r[A2] = 0);   /* AddGList */
    C(Int, -432, _r[A0] = (u32)but, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = (u32)-1);                     /* RefreshGList */
    u32 top20[] = { PGA_Top, 20, 0 }, dm[3] = { OM_SET, (u32)top20, 0 }, top40[] = { PGA_Top, 40, 0 };
    C(Int, -810, _r[A0] = (u32)prop, _r[A1] = (u32)w, _r[A2] = 0, _r[A3] = (u32)dm);         /* DoGadgetMethodA */
    u32 t20 = get_attr(PGA_Top, prop);
    C(Int, -660, _r[A0] = (u32)prop, _r[A1] = (u32)w, _r[A2] = 0, _r[A3] = (u32)top40);      /* SetGadgetAttrsA */
    u32 t40 = get_attr(PGA_Top, prop);
    u32 top0[] = { PGA_Top, 0, 0 };
    C(Int, -660, _r[A0] = (u32)prop, _r[A1] = (u32)w, _r[A2] = 0, _r[A3] = (u32)top0);
    ok("gadgetmethod", t20 == 20 && t40 == 40 && dm[1] == (u32)top20, t20, t40);
    ok("drawn", px(160, 60) == 3 && px(189, 79) == 3 && px(20, 60) == pens[3], px(160, 60), px(20, 60));
    ok("gadget rastport", rend_rp == 2 && !girp, rend_rp, girp);
    pr("gboopsi: open\n", 0, 0, 0, 0);
    u8 *port = *(u8 **)(w + 86);
    for (int done = 0; !done;) {
        C(Sys, -384, _r[A0] = (u32)port);                                      /* WaitPort */
        u8 *m;
        while ((m = (u8 *)C(Sys, -372, _r[A0] = (u32)port))) {               /* GetMsg */
            u32 cls = *(u32 *)(m + 20);
            u16 code = *(u16 *)(m + 24), qual = *(u16 *)(m + 26);
            u32 ia = *(u32 *)(m + 28);
            if (cls == 0x00800000u) {   /* IDCMPUPDATE: GA_ID and PGA_Top from its tag list */
                u32 id = C(Util, -36, _r[D0] = GA_ID, _r[D1] = 0xFFFF, _r[A0] = ia);
                u32 top = C(Util, -36, _r[D0] = PGA_Top, _r[D1] = 0xFFFF, _r[A0] = ia);
                if (id != 1 || !(qual & 0x200))     /* (the button's repeats while held: said once at its release) */
                    pr("gboopsi: update %ld %ld %ld\n", id, top, (qual & 0x200) != 0, 0);
            } else if (cls == 0x40) {
                u32 id = *(u16 *)(ia + 38);
                pr("gboopsi: up %ld %ld\n", id, code, 0, 0);
                if (id == 4) {
                    u32 tv = get_attr(STRINGA_TextVal, str);
                    pr("gboopsi: string %s\n", tv ? tv : (u32)"", 0, 0, 0);
                }
            } else if (cls == 0x200)
                done = 1;
            C(Sys, -378, _r[A1] = (u32)m);                                     /* ReplyMsg */
        }
    }
    C(Int, -444, _r[A0] = (u32)w, _r[A1] = (u32)but, _r[D0] = (u32)-1);        /* RemoveGList */
    C(Int, -72, _r[A0] = (u32)w);                                              /* CloseWindow */
    dispose(but), dispose(prop), dispose(cg), dispose(str), dispose(frame), dispose(cg5), dispose(cg6);
    ok("freed", free_class(cgc) && free_class(cgc2), 0, 0);
    pr("gboopsi: end\n", 0, 0, 0, 0);
    return 0;
}
