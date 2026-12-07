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
static u32 cg_disp(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case GM_RENDER: {
        u8 *rp = (u8 *)msg[2];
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

int gmain(void)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(Sys));
    Dos = lib("dos.library");
    Int = lib("intuition.library");
    Gfx = lib("graphics.library");
    Util = lib("utility.library");
    const char *args = (const char *)C(Dos, -534);        /* GetArgStr */
    int only = args && args[0] == 'c';
    check_classes();
    check_tags();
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
    C(Int, -438, _r[A0] = (u32)w, _r[A1] = (u32)but, _r[D0] = (u32)-1, _r[D1] = (u32)-1, _r[A2] = 0);   /* AddGList */
    C(Int, -432, _r[A0] = (u32)but, _r[A1] = (u32)w, _r[A2] = 0, _r[D0] = (u32)-1);                     /* RefreshGList */
    ok("drawn", px(160, 60) == 3 && px(189, 79) == 3 && px(20, 60) == pens[3], px(160, 60), px(20, 60));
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
    dispose(but), dispose(prop), dispose(cg), dispose(str), dispose(frame);
    ok("freed", free_class(cgc), 0, 0);
    pr("gboopsi: end\n", 0, 0, 0, 0);
    return 0;
}
