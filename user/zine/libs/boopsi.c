/* SPDX-License-Identifier: GPL-2.0-only */
/* BOOPSI for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 16.4): intuition's object
 * functions (NewObjectA, DisposeObject, SetAttrsA, GetAttr, SetGadgetAttrsA, NextObject, MakeClass, AddClass,
 * RemoveClass, FreeClass, DoGadgetMethodA, ObtainGIRPort, ReleaseGIRPort, GadgetMouse, DrawImageState, PointInImage,
 * EraseImage) and the public classes (rootclass, icclass, modelclass, imageclass, frameiclass, sysiclass,
 * fillrectclass, itexticlass, gadgetclass, buttongclass, frbuttonclass, propgclass, groupgclass, strgclass). The
 * runtime copies this library's vectors into intuition's jump table the first time a program calls one of them.
 * Written from the intuition autodocs, the RKRM Libraries manual ("BOOPSI") and its Appendix B (the class reference),
 * with the NDK 3.2's names and numbers (intuition/classes.h, classusr.h, imageclass.h, gadgetclass.h, icclass.h,
 * cghooks.h); never from AmigaOS code. */
#include "zlib.h"
#include "../bprop.h"

#define C(base, lvo, ...) ({ u32 _r[14] = { 0 }; __VA_ARGS__; zl_call(base, lvo, _r); })
static u8 *Int, *Gfx, *Util, *Km;

/* what the runtime gives the library at its start (zb_setup): IDCMP_IDCMPUPDATE posted to a window with a copy of a
 * tag list; a GadgetInfo for a gadget in a window (0 when the window is not the guest's); the public screen's
 * DrawInfo (for images given none) */
#define ZB_ABI 2
struct zb_rt {
    u32 abi;                            /* ZB_ABI: the runtime and this library ship together; another is refused */
    void (*post)(u8 *win, const u32 *tags, u32 code, u32 qual);
    int (*ginfo)(u8 *win, u8 *req, u8 *gad, u8 *gi);
    u8 *(*dri)(void);                   /* asked each time: the public screen may come later than the library */
};
static const struct zb_rt *rt;

/* ---- the structures (the NDK's) ---- */
#define CL_Entry 8                      /* IClass: its Hook's h_Entry, h_SubEntry, h_Data */
#define CL_Super 24
#define CL_ID 28
#define CL_InstOffset 32
#define CL_InstSize 34
#define CL_UserData 36
#define CL_SubclassCount 40
#define CL_ObjectCount 44
#define CL_Flags 48
#define CL_Next 52                      /* ours, after the NDK's 52 bytes: the public list */
#define CL_BYTES 56
#define CLF_INLIST 1u
#define OBJ_HDR 12                      /* struct _Object: a MinNode and the class, in front of the handle */
#define OCLASS(o) ((u8 *)P32(o, -4))
#define INST(cl, o) ((u8 *)(o) + P16(cl, CL_InstOffset))

#define OM_NEW 0x101
#define OM_DISPOSE 0x102
#define OM_SET 0x103
#define OM_GET 0x104
#define OM_ADDTAIL 0x105
#define OM_REMOVE 0x106
#define OM_NOTIFY 0x107
#define OM_UPDATE 0x108
#define OM_ADDMEMBER 0x109
#define OM_REMMEMBER 0x10A
#define OPUF_INTERIM 1u
#define ICM_SETLOOP 0x402
#define ICM_CLEARLOOP 0x403
#define ICM_CHECKLOOP 0x404
#define ICA_TARGET 0x80040001u
#define ICA_MAP 0x80040002u
#define ICSPECIAL_CODE 0x80040003u
#define ICTARGET_IDCMP 0xFFFFFFFFu
#define TAG_DONE 0
#define TAG_USER 0x80000000u

#define IA_Left 0x80020001u
#define IA_Top 0x80020002u
#define IA_Width 0x80020003u
#define IA_Height 0x80020004u
#define IA_FGPen 0x80020005u
#define IA_BGPen 0x80020006u
#define IA_Data 0x80020007u
#define IA_LineWidth 0x80020008u
#define IA_Pens 0x8002000Eu
#define IA_APattern 0x80020010u
#define IA_APatSize 0x80020011u
#define IA_Mode 0x80020012u
#define IA_Recessed 0x80020015u
#define IA_DoubleEmboss 0x80020016u
#define IA_EdgesOnly 0x80020017u
#define SYSIA_Size 0x8002000Bu
#define SYSIA_Which 0x8002000Du
#define SYSIA_DrawInfo 0x80020018u
#define IA_FrameType 0x8002001Bu
#define IM_DRAW 0x202
#define IM_HITTEST 0x203
#define IM_ERASE 0x204
#define IM_MOVE 0x205
#define IM_DRAWFRAME 0x206
#define IM_FRAMEBOX 0x207
#define IM_HITFRAME 0x208
#define IM_ERASEFRAME 0x209
#define IDS_NORMAL 0
#define IDS_SELECTED 1
#define IDS_DISABLED 2
#define IDS_INACTIVENORMAL 5
#define IDS_INACTIVESELECTED 6
#define IDS_INACTIVEDISABLED 7
#define IDS_SELECTEDDISABLED 8
#define FRAMEF_SPECIFY 1u
#define IM_Left 0                       /* struct Image */
#define IM_Top 2
#define IM_Width 4
#define IM_Height 6
#define IM_Depth 8
#define IM_ImageData 10
#define IM_PlanePick 14
#define IM_PlaneOnOff 15
#define IM_NextImage 16
#define IMAGE_SIZE 20
#define CUSTOMIMAGEDEPTH 0xFFFF

#define GA_Left 0x80030001u
#define GA_RelRight 0x80030002u
#define GA_Top 0x80030003u
#define GA_RelBottom 0x80030004u
#define GA_Width 0x80030005u
#define GA_RelWidth 0x80030006u
#define GA_Height 0x80030007u
#define GA_RelHeight 0x80030008u
#define GA_Text 0x80030009u
#define GA_Image 0x8003000Au
#define GA_Border 0x8003000Bu
#define GA_SelectRender 0x8003000Cu
#define GA_Highlight 0x8003000Du
#define GA_Disabled 0x8003000Eu
#define GA_GZZGadget 0x8003000Fu
#define GA_ID 0x80030010u
#define GA_UserData 0x80030011u
#define GA_SpecialInfo 0x80030012u
#define GA_Selected 0x80030013u
#define GA_EndGadget 0x80030014u
#define GA_Immediate 0x80030015u
#define GA_RelVerify 0x80030016u
#define GA_FollowMouse 0x80030017u
#define GA_RightBorder 0x80030018u
#define GA_LeftBorder 0x80030019u
#define GA_TopBorder 0x8003001Au
#define GA_BottomBorder 0x8003001Bu
#define GA_ToggleSelect 0x8003001Cu
#define GA_SysGadget 0x8003001Du
#define GA_SysGType 0x8003001Eu
#define GA_Previous 0x8003001Fu
#define GA_Next 0x80030020u
#define GA_DrawInfo 0x80030021u
#define GA_IntuiText 0x80030022u
#define GA_LabelImage 0x80030023u
#define GA_TabCycle 0x80030024u
#define GA_GadgetHelp 0x80030025u
#define GA_Bounds 0x80030026u
#define GA_RelSpecial 0x80030027u
#define GA_TextAttr 0x80030028u
#define GA_ReadOnly 0x80030029u
#define PGA_Freedom 0x80031001u
#define PGA_Borderless 0x80031002u
#define PGA_HorizPot 0x80031003u
#define PGA_HorizBody 0x80031004u
#define PGA_VertPot 0x80031005u
#define PGA_VertBody 0x80031006u
#define PGA_Total 0x80031007u
#define PGA_Visible 0x80031008u
#define PGA_Top 0x80031009u
#define PGA_NewLook 0x8003100Au
#define STRINGA_MaxChars 0x80032001u
#define STRINGA_Buffer 0x80032002u
#define STRINGA_UndoBuffer 0x80032003u
#define STRINGA_WorkBuffer 0x80032004u
#define STRINGA_BufferPos 0x80032005u
#define STRINGA_DispPos 0x80032006u
#define STRINGA_Justification 0x80032010u
#define STRINGA_LongVal 0x80032011u
#define STRINGA_TextVal 0x80032012u
#define GM_HITTEST 0
#define GM_RENDER 1
#define GM_GOACTIVE 2
#define GM_HANDLEINPUT 3
#define GM_GOINACTIVE 4
#define GM_LAYOUT 6
#define GMR_GADGETHIT 4
#define GMR_MEACTIVE 0
#define GMR_NOREUSE 2
#define GMR_REUSE 4
#define GMR_VERIFY 8
#define GREDRAW_TOGGLE 0
#define GREDRAW_REDRAW 1
#define GREDRAW_UPDATE 2

/* struct Gadget / ExtGadget */
#define GG_Next 0
#define GG_Left 4
#define GG_Top 6
#define GG_Width 8
#define GG_Height 10
#define GG_Flags 12
#define GG_Activation 14
#define GG_Type 16
#define GG_Render 18
#define GG_Select 22
#define GG_Text 26
#define GG_Special 34
#define GG_ID 38
#define GG_UserData 40
#define GG_MoreFlags 44
#define GG_Bounds 48
#define EXTGADGET_SIZE 56
#define GFLG_GADGHIMAGE 0x0002
#define GFLG_GADGIMAGE 0x0004
#define GFLG_RELBOTTOM 0x0008
#define GFLG_RELRIGHT 0x0010
#define GFLG_RELWIDTH 0x0020
#define GFLG_RELHEIGHT 0x0040
#define GFLG_SELECTED 0x0080
#define GFLG_DISABLED 0x0100
#define GFLG_TABCYCLE 0x0200
#define GFLG_LABELSTRING 0x1000
#define GFLG_LABELIMAGE 0x2000
#define GFLG_RELSPECIAL 0x4000
#define GFLG_EXTENDED 0x8000
#define GACT_RELVERIFY 0x0001
#define GACT_IMMEDIATE 0x0002
#define GACT_ENDGADGET 0x0004
#define GACT_FOLLOWMOUSE 0x0008
#define GACT_RIGHTBORDER 0x0010
#define GACT_LEFTBORDER 0x0020
#define GACT_TOPBORDER 0x0040
#define GACT_BOTTOMBORDER 0x0080
#define GACT_TOGGLESELECT 0x0100
#define GTYP_GZZGADGET 0x2000
#define GTYP_CUSTOMGADGET 5
#define GMORE_BOUNDS 1u
#define GI_Screen 0                     /* struct GadgetInfo */
#define GI_Window 4
#define GI_RastPort 12
#define GI_Layer 16
#define GI_Domain 20
#define GI_DrInfo 30
#define GI_SIZE 58
#define IE_Class 4                      /* struct InputEvent */
#define IE_Code 6
#define IE_Qualifier 8
#define IECLASS_RAWKEY 1
#define IECLASS_RAWMOUSE 2
#define IECLASS_TIMER 6
#define SELECTDOWN 0x68
#define SELECTUP 0xE8
#define MENUDOWN 0x69
#define DRI_Pens 4
#define DRI_Font 8
#define RP_SIZE 100
#define WD_MouseY 12
#define WD_MouseX 14
#define PI_Flags 0                      /* struct PropInfo */
#define PI_HPot 2
#define PI_VPot 4
#define PI_HBody 6
#define PI_VBody 8
#define PI_SIZE 22
#define FREEHORIZ 2u
#define FREEVERT 4u
#define PROPBORDERLESS 8u
#define AUTOKNOB 1u
#define PROPNEWLOOK 0x10u
#define KNOBHIT 0x100u
#define SI_Buffer 0
#define SI_UndoBuffer 4
#define SI_BufferPos 8
#define SI_MaxChars 10
#define SI_DispPos 12
#define SI_NumChars 16
#define SI_LongInt 28
#define SI_SIZE 36

/* the DrawInfo's pens (DETAILPEN ... HIGHLIGHTTEXTPEN) */
enum { DETAILPEN, BLOCKPEN, TEXTPEN, SHINEPEN, SHADOWPEN, FILLPEN, FILLTEXTPEN, BACKGROUNDPEN, HIGHLIGHTTEXTPEN };

u32 zb_hook(u8 *hook, u8 *obj, const u32 *msg);   /* boopsi.S: h_Entry with a0 the hook, a2 the object, a1 the message */

/* ---- exec, graphics, intuition, utility through their bases ---- */
static u32 alloc(u32 n) { return AllocVec(n, MEMF_PUBLIC | MEMF_CLEAR); }
static void addtail(u8 *list, u8 *node) { C(zl_sys, -246, _r[A(0)] = (u32)list, _r[A(1)] = (u32)node); }
static void remove(u8 *node) { C(zl_sys, -252, _r[A(1)] = (u32)node); }
static void newlist(u8 *l) { P32(l, 0) = (u32)l + 4, P32(l, 4) = 0, P32(l, 8) = (u32)l; }
static u32 *next_tag(u32 **tp) { return (u32 *)C(Util, -48, _r[A(0)] = (u32)tp); }
static u32 *find_tag(u32 tag, const u32 *tl) { return (u32 *)C(Util, -30, _r[D(0)] = tag, _r[A(0)] = (u32)tl); }
static u32 get_tag(u32 tag, u32 def, const u32 *tl) { return C(Util, -36, _r[D(0)] = tag, _r[D(1)] = def, _r[A(0)] = (u32)tl); }
static u32 *clone_tags(const u32 *tl) { return (u32 *)C(Util, -72, _r[A(0)] = (u32)tl); }
static void free_tags(u32 *tl) { C(Util, -78, _r[A(0)] = (u32)tl); }
static void apen(u8 *rp, u32 p) { C(Gfx, -342, _r[A(1)] = (u32)rp, _r[D(0)] = p); }
static void drmd(u8 *rp, u32 m) { C(Gfx, -354, _r[A(1)] = (u32)rp, _r[D(0)] = m); }
static void move(u8 *rp, s32 x, s32 y) { C(Gfx, -240, _r[A(1)] = (u32)rp, _r[D(0)] = (u32)x, _r[D(1)] = (u32)y); }
static void draw(u8 *rp, s32 x, s32 y) { C(Gfx, -246, _r[A(1)] = (u32)rp, _r[D(0)] = (u32)x, _r[D(1)] = (u32)y); }
static void fill(u8 *rp, u32 pen, s32 x0, s32 y0, s32 x1, s32 y1)
{
    if (x1 < x0 || y1 < y0)
        return;
    apen(rp, pen);
    C(Gfx, -306, _r[A(1)] = (u32)rp, _r[D(0)] = (u32)x0, _r[D(1)] = (u32)y0, _r[D(2)] = (u32)x1, _r[D(3)] = (u32)y1);
}
static void line(u8 *rp, u32 pen, s32 x0, s32 y0, s32 x1, s32 y1) { apen(rp, pen); move(rp, x0, y0); draw(rp, x1, y1); }
static void erase(u8 *rp, s32 x0, s32 y0, s32 x1, s32 y1)
{
    if (x1 >= x0 && y1 >= y0)
        C(Gfx, -810, _r[A(1)] = (u32)rp, _r[D(0)] = (u32)x0, _r[D(1)] = (u32)y0, _r[D(2)] = (u32)x1, _r[D(3)] = (u32)y1);
}
static void drawimage(u8 *rp, u8 *im, s32 x, s32 y) { C(Int, -114, _r[A(0)] = (u32)rp, _r[A(1)] = (u32)im, _r[D(0)] = (u32)x, _r[D(1)] = (u32)y); }
static void drawborder(u8 *rp, u8 *b, s32 x, s32 y) { C(Int, -108, _r[A(0)] = (u32)rp, _r[A(1)] = (u32)b, _r[D(0)] = (u32)x, _r[D(1)] = (u32)y); }
static void printitext(u8 *rp, u8 *it, s32 x, s32 y) { C(Int, -216, _r[A(0)] = (u32)rp, _r[A(1)] = (u32)it, _r[D(0)] = (u32)x, _r[D(1)] = (u32)y); }
/* an IntuiText chain in one pen, JAM1, whatever its own pens and mode say (25.9; the program's structures untouched) */
static void itext_pen(u8 *rp, const u8 *it, u32 pn, s32 x, s32 y)
{
    for (int k = 0; it && k < 64; k++, it = (const u8 *)P32(it, 16)) {
        u32 c[5];
        for (int i = 0; i < 5; i++)
            c[i] = P32(it, 4 * i);
        ((u8 *)c)[0] = (u8)pn, ((u8 *)c)[2] = 0, c[4] = 0;
        printitext(rp, (u8 *)c, x, y);
    }
}
static u32 itextlen(u8 *it) { return C(Int, -330, _r[A(0)] = (u32)it); }
static u32 textlen(u8 *rp, const char *s, u32 n) { return C(Gfx, -54, _r[A(1)] = (u32)rp, _r[A(0)] = (u32)s, _r[D(0)] = n); }
static void text(u8 *rp, const char *s, u32 n) { C(Gfx, -60, _r[A(1)] = (u32)rp, _r[A(0)] = (u32)s, _r[D(0)] = n); }
static int streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static u32 pen(u8 *dri, int n)
{
    if (!dri)
        dri = rt ? rt->dri() : 0;
    static const u8 def[] = { 0, 1, 1, 2, 1, 3, 1, 0, 2 };
    return dri && P32(dri, DRI_Pens) ? P16(P32(dri, DRI_Pens), 2 * n) : def[n];
}

/* ---- methods ---- */
static u32 dom(u8 *o, const u32 *msg) { return o ? zb_hook(OCLASS(o), o, msg) : 0; }
static u32 dosuper(u8 *cl, u8 *o, const u32 *msg) { return zb_hook((u8 *)P32(cl, CL_Super), o, msg); }

/* ---- the classes' list ---- */
static u8 *pub;                         /* the public classes (CL_Next) */
static u8 *find_class(const char *id)
{
    for (u8 *c = pub; id && c; c = (u8 *)P32(c, CL_Next))
        if (P32(c, CL_ID) && streq((const char *)P32(c, CL_ID), id))
            return c;
    return 0;
}

/* MakeClass(classID a0, superClassID a1, superClassPtr a2, instanceSize d0, flags d1) (-678) */
u32 c_MakeClass(const char *id, const char *sid, u8 *super, u16 isize, u32 flags)
{
    (void)flags;
    if (!super && sid)
        super = find_class(sid);
    if (!super && sid)
        return 0;
    if (isize > 0xFFFF || (super && P16(super, CL_InstOffset) + P16(super, CL_InstSize) + isize > 0xFFFF))
        return 0;
    u8 *c = (u8 *)alloc(CL_BYTES);
    if (!c)
        return 0;
    P32(c, CL_Super) = (u32)super;
    P32(c, CL_ID) = (u32)id;
    P16(c, CL_InstOffset) = super ? (u16)(P16(super, CL_InstOffset) + P16(super, CL_InstSize)) : 0;
    P16(c, CL_InstSize) = (u16)isize;
    if (super)
        P32(super, CL_SubclassCount)++;
    return (u32)c;
}
/* AddClass(class a0) (-684): public from now on */
void c_AddClass(u8 *c)
{
    if (!c || (P32(c, CL_Flags) & CLF_INLIST))
        return;
    P32(c, CL_Next) = (u32)pub;
    pub = c;
    P32(c, CL_Flags) |= CLF_INLIST;
}
/* RemoveClass(class a0) (-708) */
void c_RemoveClass(u8 *c)
{
    for (u8 **pp = &pub; c && *pp; pp = (u8 **)(*pp + CL_Next))
        if (*pp == c) {
            *pp = (u8 *)P32(c, CL_Next);
            P32(c, CL_Flags) &= ~CLF_INLIST;
            return;
        }
}
/* FreeClass(class a0) (-714): FALSE while it has objects or subclasses; a public class leaves the list either way (the
 * autodoc) */
u32 c_FreeClass(u8 *c)
{
    if (!c)
        return 0;
    c_RemoveClass(c);
    if (P32(c, CL_ObjectCount) || P32(c, CL_SubclassCount))
        return 0;
    if (P32(c, CL_Super))
        P32(P32(c, CL_Super), CL_SubclassCount)--;
    FreeVec(c);
    return 1;
}

/* NewObjectA(class a0, classID a1, tags a2) (-636): OM_NEW to the true class, the object pointer being that class */
u32 c_NewObjectA(u8 *cl, const char *id, u32 *tags)
{
    if (!cl)
        cl = find_class(id);
    if (!cl || !P32(cl, CL_Entry))
        return 0;
    u32 m[3] = { OM_NEW, (u32)tags, 0 };
    return zb_hook(cl, cl, m);
}
/* DisposeObject(object a0) (-642) */
void c_DisposeObject(u8 *o) { u32 m[1] = { OM_DISPOSE }; if (o) dom(o, m); }
/* SetAttrsA(object a0, tags a1) (-648) */
u32 c_SetAttrsA(u8 *o, u32 *tags) { u32 m[3] = { OM_SET, (u32)tags, 0 }; return dom(o, m); }
/* GetAttr(attrID d0, object a0, storage a1) (-654) */
u32 c_GetAttr(u32 id, u8 *o, u32 *st) { u32 m[3] = { OM_GET, id, (u32)st }; return dom(o, m); }
/* SetGadgetAttrsA(gadget a0, window a1, requester a2, tags a3) (-660): OM_SET with a GadgetInfo when it is in a
 * window, so the gadget can draw its change itself */
u32 c_SetGadgetAttrsA(u8 *g, u8 *w, u8 *req, u32 *tags)
{
    u8 gi[GI_SIZE];
    u32 m[3] = { OM_SET, (u32)tags, 0 };
    if (w && rt && rt->ginfo(w, req, g, gi))
        m[2] = (u32)gi;
    return dom(g, m);
}
/* DoGadgetMethodA(gadget a0, window a1, requester a2, message a3) (-810): the GadgetInfo filled in when the gadget is in
 * a window: the message's third long for OM_NEW, OM_SET, OM_NOTIFY and OM_UPDATE, its second for every other method
 * (the autodoc's NOTES); OM_DISPOSE and OM_GET carry none */
u32 c_DoGadgetMethodA(u8 *g, u8 *w, u8 *req, u32 *msg)
{
    u8 gi[GI_SIZE];
    if (!g || !msg)
        return 0;
    u32 v = w && rt && rt->ginfo(w, req, g, gi) ? (u32)gi : 0;
    if (msg[0] == OM_NEW || msg[0] == OM_SET || msg[0] == OM_NOTIFY || msg[0] == OM_UPDATE)
        msg[2] = v;
    else if (msg[0] != OM_DISPOSE && msg[0] != OM_GET)
        msg[1] = v;
    return dom(g, msg);
}
/* NextObject(objectPtrPtr a0) (-666): the object of the node *pp points to, *pp moved to the next node */
u32 c_NextObject(u32 *pp)
{
    u8 *n = pp ? (u8 *)*pp : 0;
    if (!n || !P32(n, 0))
        return 0;
    *pp = P32(n, 0);
    return (u32)n + OBJ_HDR;
}
/* ObtainGIRPort(gInfo a0) (-558): a RastPort of the gadget's window of its own (its pens are the caller's to change),
 * given back with ReleaseGIRPort(rp a0) (-564) */
u32 c_ObtainGIRPort(u8 *gi)
{
    if (!gi || !P32(gi, GI_RastPort))
        return 0;
    u8 *rp = (u8 *)alloc(RP_SIZE);
    if (rp) {
        zl_copy(rp, (u8 *)P32(gi, GI_RastPort), RP_SIZE);
        P32(rp, 8) = 0, P32(rp, 24) = 0xFF010001, P32(rp, 28) = 0x00000F00; /* as GM_RENDER's: JAM1, pens 1 and 0, no */
        P32(rp, 32) = 0x0001FFFF;       /* area pattern, a solid line (22.19) */
        if (P32(gi, GI_DrInfo) && P32(P32(gi, GI_DrInfo), DRI_Font))
            C(Gfx, -66, _r[A(1)] = (u32)rp, _r[A(0)] = P32(P32(gi, GI_DrInfo), DRI_Font));
    }
    return (u32)rp;
}
void c_ReleaseGIRPort(u8 *rp) { if (rp) FreeVec(rp); }

/* a gadget's box in its domain (the GadgetInfo's), its edges relative where its flags say */
static void gbox(u8 *g, u8 *gi, s32 *x, s32 *y, s32 *w, s32 *h)
{
    u16 f = P16(g, GG_Flags);
    s32 dw = gi ? (s16)P16(gi, GI_Domain + 4) : 0, dh = gi ? (s16)P16(gi, GI_Domain + 6) : 0;
    *x = (s16)P16(g, GG_Left) + (f & GFLG_RELRIGHT ? dw - 1 : 0);
    *y = (s16)P16(g, GG_Top) + (f & GFLG_RELBOTTOM ? dh - 1 : 0);
    *w = (s16)P16(g, GG_Width) + (f & GFLG_RELWIDTH ? dw : 0);
    *h = (s16)P16(g, GG_Height) + (f & GFLG_RELHEIGHT ? dh : 0);
}
/* GadgetMouse(gadget a0, gInfo a1, mousePoint a2) (-570): the window's mouse relative to the gadget's box */
void c_GadgetMouse(u8 *g, u8 *gi, s16 *pt)
{
    s32 x, y, w, h;
    if (!g || !gi || !pt || !P32(gi, GI_Window))
        return;
    gbox(g, gi, &x, &y, &w, &h);
    u8 *win = (u8 *)P32(gi, GI_Window);
    pt[0] = (s16)((s16)P16(win, WD_MouseX) - (s16)P16(gi, GI_Domain) - x);
    pt[1] = (s16)((s16)P16(win, WD_MouseY) - (s16)P16(gi, GI_Domain + 2) - y);
}

/* DrawImageState(rp a0, image a1, left d0, top d1, state d2, drawInfo a2) (-618): a BOOPSI image (Depth
 * CUSTOMIMAGEDEPTH) draws itself (IM_DRAW); a plain one as DrawImage */
void c_DrawImageState(u8 *rp, u8 *im, s16 x, s16 y, u32 state, u8 *dri)
{
    if (!rp || !im)
        return;
    if (P16(im, IM_Depth) != CUSTOMIMAGEDEPTH) {
        drawimage(rp, im, x, y);
        return;
    }
    u32 m[5] = { IM_DRAW, (u32)rp, (u32)(x & 0xFFFF) << 16 | (u32)(y & 0xFFFF), state, (u32)dri };
    dom(im, m);
}
/* PointInImage(point d0, image a0) (-624): IM_HITTEST, or the image's box */
u32 c_PointInImage(u32 pt, u8 *im)
{
    if (!im)
        return 0;
    if (P16(im, IM_Depth) == CUSTOMIMAGEDEPTH) {
        u32 m[2] = { IM_HITTEST, pt };
        return dom(im, m);
    }
    s32 x = (s16)(pt >> 16), y = (s16)pt;
    return x >= (s16)P16(im, IM_Left) && y >= (s16)P16(im, IM_Top) && x < (s16)P16(im, IM_Left) + (s16)P16(im, IM_Width) &&
           y < (s16)P16(im, IM_Top) + (s16)P16(im, IM_Height);
}
/* EraseImage(rp a0, image a1, left d0, top d1) (-630) */
void c_EraseImage(u8 *rp, u8 *im, s16 x, s16 y)
{
    if (!rp || !im)
        return;
    if (P16(im, IM_Depth) == CUSTOMIMAGEDEPTH) {
        u32 m[3] = { IM_ERASE, (u32)rp, (u32)(x & 0xFFFF) << 16 | (u32)(y & 0xFFFF) };
        dom(im, m);
        return;
    }
    x += (s16)P16(im, IM_Left), y += (s16)P16(im, IM_Top);
    erase(rp, x, y, x + (s16)P16(im, IM_Width) - 1, y + (s16)P16(im, IM_Height) - 1);
}

/* ======== the classes ======== */
/* rootclass: the object's memory (SIZEOF_INSTANCE of the true class, cleared), the instance counts, lists */
static u32 root_d(u8 *cl, u8 *o, u32 *msg)
{
    (void)cl;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *tc = o;                     /* the true class */
        u32 n = OBJ_HDR + P16(tc, CL_InstOffset) + P16(tc, CL_InstSize);
        u8 *m = (u8 *)alloc(n);
        if (!m)
            return 0;
        P32(m, 8) = (u32)tc;
        P32(tc, CL_ObjectCount)++;
        return (u32)m + OBJ_HDR;
    }
    case OM_DISPOSE:
        P32(OCLASS(o), CL_ObjectCount)--;
        FreeVec(o - OBJ_HDR);
        return 0;
    case OM_ADDTAIL:
        addtail((u8 *)msg[1], o - OBJ_HDR);
        return 1;
    case OM_REMOVE:
        remove(o - OBJ_HDR);
        return 1;
    default:
        return 0;
    }
}

/* the notification of icclass and gadgetclass (the RKRM's class reference): the tags through ICA_MAP to ICA_TARGET as
 * an OM_UPDATE, or as IDCMP_IDCMPUPDATE to the gadget's window (ICTARGET_IDCMP); a loop guard per object */
struct ic { u8 *target; u32 *map; u16 loop; };
static void ic_set(struct ic *ic, u32 *tags)
{
    u32 *t;
    while ((t = next_tag(&tags)))
        if (t[0] == ICA_TARGET)
            ic->target = (u8 *)t[1];
        else if (t[0] == ICA_MAP)
            ic->map = (u32 *)t[1];
}
static u32 ic_get(struct ic *ic, u32 *msg)
{
    if (msg[1] == ICA_TARGET)
        return *(u32 *)msg[2] = (u32)ic->target, 1;
    if (msg[1] == ICA_MAP)
        return *(u32 *)msg[2] = (u32)ic->map, 1;
    return 0;
}
static void ic_notify(struct ic *ic, u8 *o, u32 *msg)
{
    if (!ic->target || ic->loop)
        return;
    u32 *tl = clone_tags((u32 *)msg[1]);
    if (!tl)
        return;
    if (ic->map)                        /* MapTags(tags, map, MAP_REMOVE_NOT_FOUND? no: keep the unmapped ones) */
        for (u32 *t = tl, *tp = tl; (t = next_tag(&tp));)
            for (u32 *m = ic->map, *mp = m; (m = next_tag(&mp));)
                if (m[0] == t[0]) {
                    t[0] = m[1];
                    break;
                }
    ic->loop = 1;
    u8 *gi = (u8 *)msg[2];
    if (ic->target == (u8 *)ICTARGET_IDCMP) {
        u32 code = get_tag(ICSPECIAL_CODE, 0, tl);
        if (gi && P32(gi, GI_Window) && rt)
            rt->post((u8 *)P32(gi, GI_Window), tl, code, (msg[3] & OPUF_INTERIM) ? 0x0200 : 0);    /* REPEAT */
    } else if (ic->target != o) {
        u32 m[4] = { OM_UPDATE, (u32)tl, (u32)gi, msg[3] };
        dom(ic->target, m);
    }
    ic->loop = 0;
    free_tags(tl);
}
static u32 ic_d(u8 *cl, u8 *o, u32 *msg)
{
    struct ic *ic = o && msg[0] != OM_NEW ? (struct ic *)INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (n)
            ic_set((struct ic *)INST(cl, n), (u32 *)msg[1]);
        return (u32)n;
    }
    case OM_SET:
        ic_set(ic, (u32 *)msg[1]);
        return 1;
    case OM_UPDATE: {                   /* an interconnection: what comes in goes on to the target, mapped */
        ic_set(ic, (u32 *)msg[1]);
        u32 m[4] = { OM_NOTIFY, msg[1], msg[2], msg[3] };
        ic_notify(ic, o, m);
        return 1;
    }
    case OM_GET:
        return ic_get(ic, msg) || dosuper(cl, o, msg);
    case OM_NOTIFY:
        ic_notify(ic, o, msg);
        return 1;
    case ICM_SETLOOP: ic->loop++; return 0;
    case ICM_CLEARLOOP: if (ic->loop) ic->loop--; return 0;
    case ICM_CHECKLOOP: return ic->loop;
    default:
        return dosuper(cl, o, msg);
    }
}

/* modelclass: a broadcast list; OM_NOTIFY and OM_UPDATE go to every member as OM_UPDATE, then to its own target */
struct model { u8 list[12]; };
static u32 model_d(u8 *cl, u8 *o, u32 *msg)
{
    struct model *md = o && msg[0] != OM_NEW ? (struct model *)INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (n)
            newlist(((struct model *)INST(cl, n))->list);
        return (u32)n;
    }
    case OM_DISPOSE:
        for (u8 *nd; (nd = (u8 *)P32(md->list, 0)) && P32(nd, 0);) {
            remove(nd);
            c_DisposeObject(nd + OBJ_HDR);
        }
        return dosuper(cl, o, msg);
    case OM_ADDMEMBER: {
        u32 m[2] = { OM_ADDTAIL, (u32)md->list };
        return dom((u8 *)msg[1], m);
    }
    case OM_REMMEMBER: {
        u32 m[1] = { OM_REMOVE };
        return dom((u8 *)msg[1], m);
    }
    case OM_NOTIFY:
    case OM_UPDATE: {
        struct ic *ic = (struct ic *)INST((u8 *)P32(cl, CL_Super), o);
        if (ic->loop)
            return 0;
        ic->loop++;
        for (u8 *nd = (u8 *)P32(md->list, 0); nd && P32(nd, 0); nd = (u8 *)P32(nd, 0)) {
            u32 m[4] = { OM_UPDATE, msg[1], msg[2], msg[0] == OM_UPDATE ? msg[3] : 0 };
            dom(nd + OBJ_HDR, m);
        }
        ic->loop--;
        if (msg[0] == OM_UPDATE)
            ic_set(ic, (u32 *)msg[1]);
        ic_notify(ic, o, msg);
        return 1;
    }
    default:
        return dosuper(cl, o, msg);
    }
}

/* ---- images: the object is a struct Image (Depth CUSTOMIMAGEDEPTH) ---- */
static void im_set(u8 *im, u32 *tags)
{
    u32 *t;
    while ((t = next_tag(&tags)))
        switch (t[0]) {
        case IA_Left: P16(im, IM_Left) = (u16)t[1]; break;
        case IA_Top: P16(im, IM_Top) = (u16)t[1]; break;
        case IA_Width: P16(im, IM_Width) = (u16)t[1]; break;
        case IA_Height: P16(im, IM_Height) = (u16)t[1]; break;
        case IA_FGPen: P8(im, IM_PlanePick) = (u8)t[1]; break;
        case IA_BGPen: P8(im, IM_PlaneOnOff) = (u8)t[1]; break;
        case IA_Data: P32(im, IM_ImageData) = t[1]; break;
        }
}
static int boxof(u8 *im, u32 *msg, int framed, s32 *x, s32 *y, s32 *w, s32 *h)
{
    /* IM_DRAW / IM_ERASE: offset at msg[2]; the *FRAME forms add the dimensions at msg[5] (draw) or msg[3] (erase) */
    s32 ox = (s16)(msg[2] >> 16), oy = (s16)msg[2];
    *x = ox + (s16)P16(im, IM_Left), *y = oy + (s16)P16(im, IM_Top);
    *w = (s16)P16(im, IM_Width), *h = (s16)P16(im, IM_Height);
    if (framed) {
        u32 d = msg[0] == IM_DRAWFRAME ? msg[5] : msg[3];
        *w = (s16)(d >> 16), *h = (s16)d;
    }
    return *w > 0 && *h > 0;
}
static u32 image_d(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (!n)
            return 0;
        P16(n, IM_Width) = 80, P16(n, IM_Height) = 40;    /* imageclass's own size when none is given */
        P16(n, IM_Depth) = CUSTOMIMAGEDEPTH;
        im_set(n, (u32 *)msg[1]);
        return (u32)n;
    }
    case OM_SET:
    case OM_UPDATE:
        im_set(o, (u32 *)msg[1]);
        return 1;
    case OM_GET: {
        u32 v, *st = (u32 *)msg[2];
        switch (msg[1]) {
        case IA_Left: v = (u32)(s32)(s16)P16(o, IM_Left); break;
        case IA_Top: v = (u32)(s32)(s16)P16(o, IM_Top); break;
        case IA_Width: v = (u32)(s32)(s16)P16(o, IM_Width); break;
        case IA_Height: v = (u32)(s32)(s16)P16(o, IM_Height); break;
        case IA_FGPen: v = P8(o, IM_PlanePick); break;
        case IA_BGPen: v = P8(o, IM_PlaneOnOff); break;
        case IA_Data: v = P32(o, IM_ImageData); break;
        default: return dosuper(cl, o, msg);
        }
        *st = v;
        return 1;
    }
    case IM_DRAWFRAME: {                /* a class that knows no frame draws itself at its own size */
        u32 m[5] = { IM_DRAW, msg[1], msg[2], msg[3], msg[4] };
        return dom(o, m);
    }
    case IM_HITTEST:
    case IM_HITFRAME: {
        s32 px = (s16)(msg[1] >> 16), py = (s16)msg[1], w = (s16)P16(o, IM_Width), h = (s16)P16(o, IM_Height);
        if (msg[0] == IM_HITFRAME)
            w = (s16)(msg[2] >> 16), h = (s16)msg[2];
        px -= (s16)P16(o, IM_Left), py -= (s16)P16(o, IM_Top);
        return px >= 0 && py >= 0 && px < w && py < h;
    }
    case IM_ERASE:
    case IM_ERASEFRAME: {
        s32 x, y, w, h;
        if (boxof(o, msg, msg[0] == IM_ERASEFRAME, &x, &y, &w, &h))
            erase((u8 *)msg[1], x, y, x + w - 1, y + h - 1);
        return 1;
    }
    case IM_DRAW:
        return 1;
    default:
        return dosuper(cl, o, msg);
    }
}

/* frameiclass: a bevelled frame from the DrawInfo's pens, filled unless IA_EdgesOnly; IM_FRAMEBOX its room */
struct frame { u8 recessed, edges, type, dbl; };
static void frame_set(struct frame *f, u32 *tags)
{
    u32 *t;
    while ((t = next_tag(&tags)))
        switch (t[0]) {
        case IA_Recessed: f->recessed = t[1] != 0; break;
        case IA_EdgesOnly: f->edges = t[1] != 0; break;
        case IA_FrameType: f->type = (u8)t[1]; break;
        case IA_DoubleEmboss: f->dbl = t[1] != 0; break;
        }
}
static void bevel(u8 *rp, u8 *dri, s32 x, s32 y, s32 w, s32 h, int recessed, int thick)
{
    u32 a = pen(dri, recessed ? SHADOWPEN : SHINEPEN), b = pen(dri, recessed ? SHINEPEN : SHADOWPEN);
    if (w < 2 || h < 2)
        return;
    line(rp, a, x, y + h - 1, x, y), draw(rp, x + w - 2, y);
    line(rp, b, x + w - 1, y, x + w - 1, y + h - 1), draw(rp, x + 1, y + h - 1);
    if (thick && w > 3) {               /* the button look's double vertical edges */
        line(rp, a, x + 1, y + 1, x + 1, y + h - 2);
        line(rp, b, x + w - 2, y + 1, x + w - 2, y + h - 2);
    }
}
static u32 frame_d(u8 *cl, u8 *o, u32 *msg)
{
    struct frame *f = o && msg[0] != OM_NEW ? (struct frame *)INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (n)
            frame_set((struct frame *)INST(cl, n), (u32 *)msg[1]);
        return (u32)n;
    }
    case OM_SET:
    case OM_UPDATE:
        frame_set(f, (u32 *)msg[1]);
        return dosuper(cl, o, msg);
    case IM_DRAW:
    case IM_DRAWFRAME: {
        s32 x, y, w, h;
        u8 *rp = (u8 *)msg[1], *dri = (u8 *)msg[4];
        u32 st = msg[3];
        if (!rp || !boxof(o, msg, msg[0] == IM_DRAWFRAME, &x, &y, &w, &h))
            return 1;
        int sel = st == IDS_SELECTED || st == IDS_INACTIVESELECTED || st == IDS_SELECTEDDISABLED;
        drmd(rp, 1);
        if (!f->edges)
            fill(rp, pen(dri, sel ? FILLPEN : BACKGROUNDPEN), x + 1, y + 1, x + w - 2, y + h - 2);
        int rec = f->recessed ^ sel, thick = f->type == 1 || f->type == 4 || (f->type == 0 && w > 2 * h);
        if (f->type == 2 || f->type == 3) {     /* a ridge: raised outside, sunk inside (a drop box: deeper) */
            bevel(rp, dri, x, y, w, h, rec, 1);
            bevel(rp, dri, x + 2, y + 1, w - 4, h - 2, !rec, 1);
            if (f->type == 3)
                bevel(rp, dri, x + 4, y + 2, w - 8, h - 4, rec, 1);
        } else
            bevel(rp, dri, x, y, w, h, rec, thick);
        return 1;
    }
    case IM_FRAMEBOX: {                 /* contents box -> frame box (msg[1] -> msg[2], IBoxes) */
        s16 *in = (s16 *)msg[1], *out = (s16 *)msg[2];
        int ty = f->type & 3, mx = 2 + 2 * ty, my = ty < 2 ? 2 : ty + 1;     /* (as 3.1 answers, 25.9) */
        if (!in || !out)
            return 0;
        if (msg[4] & FRAMEF_SPECIFY) {  /* make do with the frame's size: the contents centred */
            out[0] = (s16)(in[0] - (out[2] - in[2]) / 2), out[1] = (s16)(in[1] - (out[3] - in[3]) / 2);
            return 1;
        }
        out[0] = (s16)(in[0] - mx), out[1] = (s16)(in[1] - my), out[2] = (s16)(in[2] + 2 * mx), out[3] = (s16)(in[3] + 2 * my);
        return 1;
    }
    default:
        return dosuper(cl, o, msg);
    }
}

#define BF_FILL fill
#include "../bframe.h"
#define BS_FILL fill
#define BS_PAT fill                      /* (graphics' RectFill always goes through the pattern) */
#include "../bscroll.h"
/* sysiclass: the window and gadget images drawn from the DrawInfo's pens at Intuition's hires sizes */
enum { DEPTHIMAGE = 0, ZOOMIMAGE = 1, SIZEIMAGE = 2, CLOSEIMAGE = 3, SDEPTHIMAGE = 5, LEFTIMAGE = 10, UPIMAGE = 11,
       RIGHTIMAGE = 12, DOWNIMAGE = 13, CHECKIMAGE = 14, MXIMAGE = 15, MENUCHECK = 16, AMIGAKEY = 17, ICONIFYIMAGE = 22 };
struct sysi { u8 which, size; u8 *dri; };
static void sysi_size(u8 which, u8 size, s16 *w, s16 *h)
{
    int lo = size == 1;                 /* SYSISIZE_LOWRES */
    switch (which) {
    case DEPTHIMAGE: case ZOOMIMAGE: case ICONIFYIMAGE: case SDEPTHIMAGE: *w = lo ? 18 : 23, *h = 11; break;
    case CLOSEIMAGE: *w = lo ? 15 : 20, *h = 11; break;
    case SIZEIMAGE: *w = lo ? 13 : 18, *h = 10; break;
    case LEFTIMAGE: case RIGHTIMAGE: *w = lo ? 11 : 16, *h = 10; break;
    case UPIMAGE: case DOWNIMAGE: *w = lo ? 13 : 18, *h = 11; break;
    case CHECKIMAGE: *w = 26, *h = 11; break;
    case MXIMAGE: *w = 17, *h = 9; break;
    case MENUCHECK: *w = lo ? 9 : 15, *h = 8; break;
    case AMIGAKEY: *w = lo ? 14 : 23, *h = 8; break;
    default: *w = 16, *h = 10; break;
    }
}
static u32 sysi_d(u8 *cl, u8 *o, u32 *msg)
{
    struct sysi *s = o && msg[0] != OM_NEW ? (struct sysi *)INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (!n)
            return 0;
        s = (struct sysi *)INST(cl, n);
        s->which = (u8)get_tag(SYSIA_Which, 0, (u32 *)msg[1]);
        s->size = (u8)get_tag(SYSIA_Size, 0, (u32 *)msg[1]);
        s->dri = (u8 *)get_tag(SYSIA_DrawInfo, 0, (u32 *)msg[1]);
        s16 w, h;
        sysi_size(s->which, s->size, &w, &h);
        if (s->which != CHECKIMAGE && s->which != MXIMAGE)   /* the others keep Intuition's own size (aos31-study) */
            P16(n, IM_Width) = (u16)w, P16(n, IM_Height) = (u16)h;
        else {
            P16(n, IM_Width) = (u16)get_tag(IA_Width, (u32)w, (u32 *)msg[1]);
            P16(n, IM_Height) = (u16)get_tag(IA_Height, (u32)h, (u32 *)msg[1]);
        }
        return (u32)n;
    }
    case IM_DRAW:
    case IM_DRAWFRAME: {
        s32 x, y, w, h;
        u8 *rp = (u8 *)msg[1], *dri = msg[4] ? (u8 *)msg[4] : s->dri;
        u32 st = msg[3];
        if (!rp || !boxof(o, msg, 0, &x, &y, &w, &h))
            return 1;
        int sel = st == IDS_SELECTED || st == IDS_INACTIVESELECTED, inact = st >= IDS_INACTIVENORMAL && st <= IDS_INACTIVEDISABLED;
        u32 sh = pen(dri, SHINEPEN), sd = pen(dri, SHADOWPEN), tx = pen(dri, TEXTPEN);
        u32 bg = pen(dri, s->which <= CLOSEIMAGE || s->which == ICONIFYIMAGE || (s->which >= LEFTIMAGE && s->which <= DOWNIMAGE) ? (inact ? BACKGROUNDPEN : FILLPEN) :
                          BACKGROUNDPEN);
        drmd(rp, 1);
        s32 x1 = x + w - 1, y1 = y + h - 1, cx = x + w / 2, cy = y + h / 2;
        switch (s->which) {
        case MENUCHECK:                 /* a check mark, no box */
            line(rp, tx, x + 1, cy, x + 3, y1 - 1), draw(rp, x1 - 1, y + 1);
            return 1;
        case AMIGAKEY:
            fill(rp, pen(dri, BACKGROUNDPEN), x, y, x1, y1);
            bevel(rp, dri, x, y, w, h, 0, 0);
            move(rp, x + 3, y + 6);
            apen(rp, tx);
            text(rp, "A", 1);
            return 1;
        default:
            break;
        }
        fill(rp, sel ? pen(dri, FILLPEN) : bg, x + 1, y + 1, x1 - 1, y1 - 1);
        if (s->which == MXIMAGE) {      /* a raised (selected: sunken) round-ish knob */
            fill(rp, pen(dri, BACKGROUNDPEN), x, y, x1, y1);
            bevel(rp, dri, x + 1, y, w - 2, h, sel, 1);
            if (sel)
                fill(rp, pen(dri, FILLPEN), cx - 2, cy - 1, cx + 2, cy + 1);
            return 1;
        }
        bevel(rp, dri, x, y, w, h, sel, s->which == CHECKIMAGE);
        switch (s->which) {
        case CLOSEIMAGE: case DEPTHIMAGE: case SDEPTHIMAGE: case ZOOMIMAGE: case ICONIFYIMAGE: case SIZEIMAGE: {
            int k = s->which == CLOSEIMAGE ? BF_CLOSE : s->which == ZOOMIMAGE ? BF_ZOOM : s->which == ICONIFYIMAGE ? BF_ICONIFY :
                    s->which == SIZEIMAGE ? BF_SIZE : BF_DEPTH;
            int lo = s->size == 1 ? 3 : 0;              /* (lores: narrower, the picture kept in the middle) */
            bf_glyph(rp, k, x - lo, y, h, sd, inact ? pen(dri, BACKGROUNDPEN) : sh, bg, pen(dri, BACKGROUNDPEN));
            break;
        }
        case LEFTIMAGE: bs_arrow(rp, sd, (int)x, (int)y, (int)w, (int)h, 0, 0); break;
        case UPIMAGE: bs_arrow(rp, sd, (int)x, (int)y, (int)w, (int)h, 1, 0); break;
        case RIGHTIMAGE: bs_arrow(rp, sd, (int)x, (int)y, (int)w, (int)h, 2, 0); break;
        case DOWNIMAGE: bs_arrow(rp, sd, (int)x, (int)y, (int)w, (int)h, 3, 0); break;
        case CHECKIMAGE:
            if (sel)
                line(rp, tx, x + 7, cy, x + 10, y1 - 3), draw(rp, x1 - 7, y + 2), line(rp, tx, x + 8, cy, x + 11, y1 - 3),
                    draw(rp, x1 - 6, y + 2);
            break;
        }
        if (st == IDS_DISABLED || st == IDS_INACTIVEDISABLED || st == IDS_SELECTEDDISABLED)
            for (s32 yy = y + 1; yy < y1; yy++)  /* ghosted */
                for (s32 xx = x + 1 + ((yy - y) & 1); xx < x1; xx += 2) {
                    apen(rp, pen(dri, BLOCKPEN));
                    C(Gfx, -324, _r[A(1)] = (u32)rp, _r[D(0)] = (u32)xx, _r[D(1)] = (u32)yy);
                }
        return 1;
    }
    default:
        return dosuper(cl, o, msg);
    }
}

/* pointerclass (17.6): a pointer's picture (POINTERA_BitMap, its hot spot, word width, resolutions) kept for
 * SetWindowPointerA, which guest mode accepts while the desktop's pointer stays; OM_GET answers the kept values */
#define POINTERA_BitMap 0x80039001u
#define POINTERA_YResolution 0x80039006u
struct ptr { u32 v[6]; };
static u32 pointer_d(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (n)
            for (u32 i = 0; i < 6; i++)
                ((struct ptr *)INST(cl, n))->v[i] = get_tag(POINTERA_BitMap + i, i == 3 ? 1 : 0, (u32 *)msg[1]);
        return (u32)n;
    }
    case OM_GET:
        if (msg[1] >= POINTERA_BitMap && msg[1] <= POINTERA_YResolution && msg[2]) {
            *(u32 *)msg[2] = ((struct ptr *)INST(cl, o))->v[msg[1] - POINTERA_BitMap];
            return 1;
        }
        return dosuper(cl, o, msg);
    default:
        return dosuper(cl, o, msg);
    }
}

/* fillrectclass: a rectangle in the image's FGPen (IA_APattern a pattern of 2^IA_APatSize lines) */
struct fillr { u16 *pat; u8 patsize, mode; };
static u32 fillrect_d(u8 *cl, u8 *o, u32 *msg)
{
    struct fillr *f = o && msg[0] != OM_NEW ? (struct fillr *)INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (n) {
            f = (struct fillr *)INST(cl, n);
            f->pat = (u16 *)get_tag(IA_APattern, 0, (u32 *)msg[1]);
            f->patsize = (u8)get_tag(IA_APatSize, 0, (u32 *)msg[1]);
            if (f->patsize > 8 && f->patsize < 0xF8)    /* 2^n lines of pattern: at most 256 (the program's array); -n: a plane each */
                f->patsize = 8;
            f->mode = (u8)get_tag(IA_Mode, 1, (u32 *)msg[1]);
        }
        return (u32)n;
    }
    case IM_DRAW:
    case IM_DRAWFRAME: {
        s32 x, y, w, h;
        u8 *rp = (u8 *)msg[1];
        if (!rp || !boxof(o, msg, msg[0] == IM_DRAWFRAME, &x, &y, &w, &h))
            return 1;
        u32 op = P32(rp, 8), os = P8(rp, 29);       /* AreaPtrn, AreaPtSz */
        P32(rp, 8) = (u32)f->pat, P8(rp, 29) = f->pat ? f->patsize : 0;
        drmd(rp, f->mode);
        fill(rp, P8(o, IM_PlanePick), x, y, x + w - 1, y + h - 1);
        P32(rp, 8) = op, P8(rp, 29) = (u8)os;
        return 1;
    }
    default:
        return dosuper(cl, o, msg);
    }
}

/* itexticlass: the IntuiText chain of IA_Data at the image's place, in IA_FGPen (0 when not given) */
static u32 itext_d(u8 *cl, u8 *o, u32 *msg)
{
    if (msg[0] == IM_DRAW || msg[0] == IM_DRAWFRAME) {
        u8 *rp = (u8 *)msg[1];
        if (rp && P32(o, IM_ImageData))
            itext_pen(rp, (u8 *)P32(o, IM_ImageData), P8(o, IM_PlanePick), (s16)(msg[2] >> 16) + (s16)P16(o, IM_Left),
                       (s16)msg[2] + (s16)P16(o, IM_Top));
        return 1;
    }
    return dosuper(cl, o, msg);
}

/* ---- gadgets: the object is an ExtGadget (GTYP_CUSTOMGADGET), then icclass's notification state ---- */
static void g_set(u8 *cl, u8 *g, u32 *tags, int init)
{
    struct ic *ic = (struct ic *)(g + EXTGADGET_SIZE);
    u32 *t;
    (void)cl;
    while ((t = next_tag(&tags))) {
        u32 v = t[1];
        u16 *fl = (u16 *)(g + GG_Flags), *ac = (u16 *)(g + GG_Activation);
#define FLAG(p, b) (v ? (*(p) |= (b)) : (*(p) &= (u16)~(b)))
        switch (t[0]) {
        case GA_Left: P16(g, GG_Left) = (u16)v, *fl &= ~GFLG_RELRIGHT; break;
        case GA_RelRight: P16(g, GG_Left) = (u16)v, *fl |= GFLG_RELRIGHT; break;
        case GA_Top: P16(g, GG_Top) = (u16)v, *fl &= ~GFLG_RELBOTTOM; break;
        case GA_RelBottom: P16(g, GG_Top) = (u16)v, *fl |= GFLG_RELBOTTOM; break;
        case GA_Width: P16(g, GG_Width) = (u16)v, *fl &= ~GFLG_RELWIDTH; break;
        case GA_RelWidth: P16(g, GG_Width) = (u16)v, *fl |= GFLG_RELWIDTH; break;
        case GA_Height: P16(g, GG_Height) = (u16)v, *fl &= ~GFLG_RELHEIGHT; break;
        case GA_RelHeight: P16(g, GG_Height) = (u16)v, *fl |= GFLG_RELHEIGHT; break;
        case GA_Text: P32(g, GG_Text) = v, *fl = (u16)((*fl & ~0x3000) | GFLG_LABELSTRING); break;
        case GA_IntuiText: P32(g, GG_Text) = v, *fl &= ~0x3000; break;
        case GA_LabelImage: P32(g, GG_Text) = v, *fl = (u16)((*fl & ~0x3000) | GFLG_LABELIMAGE); break;
        case GA_Image: P32(g, GG_Render) = v, *fl |= GFLG_GADGIMAGE; break;
        case GA_Border: P32(g, GG_Render) = v, *fl &= ~GFLG_GADGIMAGE; break;
        case GA_SelectRender: P32(g, GG_Select) = v, *fl |= GFLG_GADGHIMAGE; break;
        case GA_Highlight: *fl = (u16)((*fl & ~3) | (v & 3)); break;
        case GA_Disabled: FLAG(fl, GFLG_DISABLED); break;
        case GA_Selected: FLAG(fl, GFLG_SELECTED); break;
        case GA_GZZGadget: FLAG((u16 *)(g + GG_Type), GTYP_GZZGADGET); break;
        case GA_ID: P16(g, GG_ID) = (u16)v; break;
        case GA_UserData: P32(g, GG_UserData) = v; break;
        case GA_SpecialInfo: P32(g, GG_Special) = v; break;
        case GA_EndGadget: FLAG(ac, GACT_ENDGADGET); break;
        case GA_Immediate: FLAG(ac, GACT_IMMEDIATE); break;
        case GA_RelVerify: FLAG(ac, GACT_RELVERIFY); break;
        case GA_FollowMouse: FLAG(ac, GACT_FOLLOWMOUSE); break;
        case GA_RightBorder: FLAG(ac, GACT_RIGHTBORDER); break;
        case GA_LeftBorder: FLAG(ac, GACT_LEFTBORDER); break;
        case GA_TopBorder: FLAG(ac, GACT_TOPBORDER); break;
        case GA_BottomBorder: FLAG(ac, GACT_BOTTOMBORDER); break;
        case GA_ToggleSelect: FLAG(ac, GACT_TOGGLESELECT); break;
        case GA_TabCycle: FLAG(fl, GFLG_TABCYCLE); break;
        case GA_RelSpecial: FLAG(fl, GFLG_RELSPECIAL); break;
        case GA_Bounds:
            if (v)
                zl_copy(g + GG_Bounds, (u8 *)v, 8), P32(g, GG_MoreFlags) |= GMORE_BOUNDS;
            break;
        case GA_Previous:               /* only at OM_NEW: put after that gadget */
            if (init && v)
                P32(g, GG_Next) = P32(v, GG_Next), P32(v, GG_Next) = (u32)g;
            break;
        case GA_Next: if (init) P32(g, GG_Next) = v; break;
        case ICA_TARGET: ic->target = (u8 *)v; break;
        case ICA_MAP: ic->map = (u32 *)v; break;
        }
#undef FLAG
    }
}
static u32 gadget_d(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (!n)
            return 0;
        P16(n, GG_Type) = GTYP_CUSTOMGADGET;
        P16(n, GG_Flags) = GFLG_EXTENDED;
        g_set(cl, n, (u32 *)msg[1], 1);
        return (u32)n;
    }
    case OM_SET:
    case OM_UPDATE:
        g_set(cl, o, (u32 *)msg[1], 0);
        return 1;
    case OM_GET: {
        u32 *st = (u32 *)msg[2];
        switch (msg[1]) {
        case GA_Left: case GA_RelRight: *st = (u32)(s32)(s16)P16(o, GG_Left); return 1;
        case GA_Top: case GA_RelBottom: *st = (u32)(s32)(s16)P16(o, GG_Top); return 1;
        case GA_Width: case GA_RelWidth: *st = (u32)(s32)(s16)P16(o, GG_Width); return 1;
        case GA_Height: case GA_RelHeight: *st = (u32)(s32)(s16)P16(o, GG_Height); return 1;
        case GA_Selected: *st = (P16(o, GG_Flags) & GFLG_SELECTED) != 0; return 1;
        case GA_Disabled: *st = (P16(o, GG_Flags) & GFLG_DISABLED) != 0; return 1;
        case GA_ID: *st = P16(o, GG_ID); return 1;
        case GA_UserData: *st = P32(o, GG_UserData); return 1;
        case GA_SpecialInfo: *st = P32(o, GG_Special); return 1;
        case GA_Image: *st = P32(o, GG_Render); return 1;
        case GA_Text: case GA_IntuiText: case GA_LabelImage: *st = P32(o, GG_Text); return 1;
        }
        return ic_get((struct ic *)(o + EXTGADGET_SIZE), msg) || dosuper(cl, o, msg);
    }
    case OM_NOTIFY:
        ic_notify((struct ic *)(o + EXTGADGET_SIZE), o, msg);
        return 1;
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE:
    case GM_HANDLEINPUT:
        return GMR_NOREUSE;
    default:
        return dosuper(cl, o, msg);
    }
}

/* a gadget's own notification of tags (one long each, then TAG_DONE), with OPUF_INTERIM while it moves */
static void notify(u8 *o, u8 *gi, u32 flags, u32 t1, u32 v1, u32 t2, u32 v2)
{
    u32 tl[7], n = 0;
    if (t1)
        tl[n++] = t1, tl[n++] = v1;
    if (t2)
        tl[n++] = t2, tl[n++] = v2;
    tl[n++] = GA_ID, tl[n++] = P16(o, GG_ID), tl[n] = TAG_DONE;
    u32 m[4] = { OM_NOTIFY, (u32)tl, (u32)gi, flags };
    dom(o, m);
}

/* a gadget's RastPort for drawing outside GM_RENDER (OM_SET's change shown at once), and its box */
static u8 *grp(u8 *gi) { return gi ? (u8 *)c_ObtainGIRPort(gi) : 0; }
static void render(u8 *o, u8 *gi, u32 how)
{
    u8 *rp = grp(gi);
    if (!rp)
        return;
    u32 m[4] = { GM_RENDER, (u32)gi, (u32)rp, how };
    dom(o, m);
    c_ReleaseGIRPort(rp);
}
static u8 *gdri(u8 *gi) { return gi && P32(gi, GI_DrInfo) ? (u8 *)P32(gi, GI_DrInfo) : rt ? rt->dri() : 0; }

/* the label of a gadget (GA_Text, GA_IntuiText, GA_LabelImage), centred in the box (x, y, w, h) */
static void label(u8 *g, u8 *rp, u8 *dri, s32 x, s32 y, s32 w, s32 h, int sel)
{
    u8 *t = (u8 *)P32(g, GG_Text);
    if (!t)
        return;
    switch (P16(g, GG_Flags) & 0x3000) {
    case GFLG_LABELSTRING: {
        u32 n = zl_strlen((const char *)t), tw = textlen(rp, (const char *)t, n);
        u8 *f = (u8 *)P32(rp, 52);
        u32 fh = f ? P16(f, 20) : 8, base = f ? P16(f, 26) : 6;
        apen(rp, pen(dri, sel ? FILLTEXTPEN : TEXTPEN));
        drmd(rp, 0);
        move(rp, x + (w - (s32)tw) / 2, y + (h - (s32)fh) / 2 + (s32)base);
        text(rp, (const char *)t, n);
        break;
    }
    case GFLG_LABELIMAGE:
        c_DrawImageState(rp, t, x + (w - (s16)P16(t, IM_Width)) / 2, y + (h - (s16)P16(t, IM_Height)) / 2,
                         sel ? IDS_SELECTED : IDS_NORMAL, dri);
        break;
    default:
        itext_pen(rp, t, pen(dri, sel ? FILLTEXTPEN : TEXTPEN), x + (w - (s32)itextlen(t)) / 2, y + (h - 8) / 2);
        break;
    }
}

/* is the box in the window's border? (the borders at 54 to 57, the size at 8) */
static int in_border(const u8 *win, s32 x, s32 y, s32 w, s32 h)
{
    return win &&
           (x < P8(win, 54) || y < P8(win, 55) || x + w > (s16)P16(win, 8) - P8(win, 56) || y + h > (s16)P16(win, 10) - P8(win, 57));
}
/* buttongclass: its image (IM_DRAWFRAME at the gadget's size, selected while pressed) or border and label; a press
 * notifies GA_ID at once and while held (the ticks), its release over it ends with GMR_VERIFY */
static u32 button_render(u8 *o, u8 *gi, u8 *rp)
{
    s32 x, y, w, h;
    gbox(o, gi, &x, &y, &w, &h);
    int sel = (P16(o, GG_Flags) & GFLG_SELECTED) != 0;
    u8 *dri = gdri(gi), *im = (u8 *)P32(o, GG_Render);
    u32 st = (P16(o, GG_Flags) & GFLG_DISABLED) ? IDS_DISABLED : sel ? IDS_SELECTED : IDS_NORMAL;
    if (st <= IDS_DISABLED && P32(gi, GI_Window) && !(P32(P32(gi, GI_Window), 24) & 0x2000) &&
        in_border((const u8 *)P32(gi, GI_Window), x, y, w, h))         /* wd_Flags' WFLG_WINDOWACTIVE */
        st += IDS_INACTIVENORMAL;       /* (5, 6, 7: the same three in an inactive window's border) */
    if (im && (P16(o, GG_Flags) & GFLG_GADGIMAGE)) {
        if (sel && P32(o, GG_Select))
            im = (u8 *)P32(o, GG_Select);
        if (P16(im, IM_Depth) == CUSTOMIMAGEDEPTH) {
            u32 m[6] = { IM_DRAWFRAME, (u32)rp, (u32)(x & 0xFFFF) << 16 | (u32)(y & 0xFFFF), st, (u32)dri,
                         (u32)(w & 0xFFFF) << 16 | (u32)(h & 0xFFFF) };
            dom(im, m);
        } else
            drawimage(rp, im, x, y);
    } else if (im)
        drawborder(rp, im, x, y);
    return (u32)sel;
}
static u32 button_d(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case OM_NEW: {                      /* (18) a gadget given no size takes its image's (the window's border arrows
                                         * MUI makes with GA_Image alone: else nothing can hit them) */
        u8 *n = (u8 *)dosuper(cl, o, msg), *im = n ? (u8 *)P32(n, GG_Render) : 0;
        if (im && o == cl && (P16(n, GG_Flags) & GFLG_GADGIMAGE) && !P16(n, GG_Width) && !P16(n, GG_Height))
            P16(n, GG_Width) = P16(im, IM_Width), P16(n, GG_Height) = P16(im, IM_Height);
        return (u32)n;
    }
    case GM_RENDER: {
        u8 *rp = (u8 *)msg[2], *gi = (u8 *)msg[1];
        if (!rp)
            return 0;
        button_render(o, gi, rp);       /* (its image alone: only frbuttonclass draws a label, 25.9) */
        return 1;
    }
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE: {
        u8 *gi = (u8 *)msg[1];
        if (P16(o, GG_Flags) & GFLG_DISABLED)
            return GMR_NOREUSE;
        if (!msg[2])                    /* activated by ActivateGadget: nothing to press */
            return GMR_NOREUSE;
        if (P16(o, GG_Activation) & GACT_TOGGLESELECT)
            P16(o, GG_Flags) ^= GFLG_SELECTED;
        else
            P16(o, GG_Flags) |= GFLG_SELECTED;
        render(o, gi, GREDRAW_REDRAW);
        notify(o, gi, OPUF_INTERIM, 0, 0, 0, 0);
        return GMR_MEACTIVE;
    }
    case GM_HANDLEINPUT: {
        u8 *gi = (u8 *)msg[1], *ie = (u8 *)msg[2];
        s32 mx = (s16)(msg[4] >> 16), my = (s16)msg[4], x, y, w, h;
        gbox(o, gi, &x, &y, &w, &h);
        int in = mx >= 0 && my >= 0 && mx < w && my < h;
        if (P8(ie, IE_Class) == IECLASS_RAWMOUSE) {
            u16 code = P16(ie, IE_Code);
            if (code == SELECTUP) {
                if (!(P16(o, GG_Activation) & GACT_TOGGLESELECT))
                    P16(o, GG_Flags) &= ~GFLG_SELECTED;
                render(o, gi, GREDRAW_REDRAW);
                if (in) {
                    notify(o, gi, 0, 0, 0, 0, 0);
                    *(u32 *)msg[3] = P16(o, GG_ID);
                    return GMR_NOREUSE | GMR_VERIFY;
                }
                return GMR_NOREUSE;
            }
            if (code == MENUDOWN) {
                if (!(P16(o, GG_Activation) & GACT_TOGGLESELECT))
                    P16(o, GG_Flags) &= ~GFLG_SELECTED;
                render(o, gi, GREDRAW_REDRAW);
                return GMR_REUSE;
            }
            if (!(P16(o, GG_Activation) & GACT_TOGGLESELECT) && in != !!(P16(o, GG_Flags) & GFLG_SELECTED)) {
                P16(o, GG_Flags) ^= GFLG_SELECTED;
                render(o, gi, GREDRAW_REDRAW);
            }
        } else if (P8(ie, IE_Class) == IECLASS_TIMER && (P16(o, GG_Flags) & GFLG_SELECTED))
            notify(o, gi, OPUF_INTERIM, 0, 0, 0, 0);    /* held: again (the border arrows' repeat) */
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
        if (!(P16(o, GG_Activation) & GACT_TOGGLESELECT) && (P16(o, GG_Flags) & GFLG_SELECTED)) {
            P16(o, GG_Flags) &= ~GFLG_SELECTED;
            render(o, (u8 *)msg[1], GREDRAW_REDRAW);
        }
        return 0;
    default:
        return dosuper(cl, o, msg);
    }
}

/* frbuttonclass: GA_Image is a frame drawn around the label (IM_FRAMEBOX sizes it at OM_NEW when the gadget has no
 * size of its own) */
static u32 frbutton_d(u8 *cl, u8 *o, u32 *msg)
{
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        u8 *im = n ? (u8 *)P32(n, GG_Render) : 0, *t = n ? (u8 *)P32(n, GG_Text) : 0;
        if (n && im && t && P16(im, IM_Depth) == CUSTOMIMAGEDEPTH && !P16(n, GG_Width)) {
            s16 in[4] = { 0, 0, 0, 8 }, out[4] = { 0 };
            if ((P16(n, GG_Flags) & 0x3000) == GFLG_LABELSTRING)
                in[2] = (s16)(zl_strlen((const char *)t) * 8);
            else if ((P16(n, GG_Flags) & 0x3000) == GFLG_LABELIMAGE)
                in[2] = (s16)P16(t, IM_Width), in[3] = (s16)P16(t, IM_Height);
            else
                in[2] = (s16)itextlen(t);
            u32 m[5] = { IM_FRAMEBOX, (u32)in, (u32)out, get_tag(GA_DrawInfo, 0, (u32 *)msg[1]), 0 };
            if (dom(im, m))
                P16(n, GG_Width) = (u16)out[2], P16(n, GG_Height) = (u16)out[3];
        }
        return (u32)n;
    }
    case GM_RENDER: {
        u8 *rp = (u8 *)msg[2], *gi = (u8 *)msg[1];
        if (!rp)
            return 0;
        int sel = (int)button_render(o, gi, rp);
        s32 x, y, w, h;
        gbox(o, gi, &x, &y, &w, &h);
        label(o, rp, gdri(gi), x, y, w, h, sel);
        return 1;
    }
    case GM_HITTEST: {                  /* the frame's box */
        u8 *im = (u8 *)P32(o, GG_Render);
        s32 x, y, w, h;
        gbox(o, (u8 *)msg[1], &x, &y, &w, &h);
        if (im && P16(im, IM_Depth) == CUSTOMIMAGEDEPTH) {
            u32 m[5] = { IM_HITFRAME, msg[2], (u32)(w & 0xFFFF) << 16 | (u32)(h & 0xFFFF), 0, 0 };
            return dom(im, m) ? GMR_GADGETHIT : 0;
        }
        return GMR_GADGETHIT;
    }
    default:
        return dosuper(cl, o, msg);
    }
}

/* propgclass: a PropInfo inside; PGA_Total/Visible/Top give the pots and bodies (and back); the knob dragged notifies
 * PGA_Top while it moves (interim) and at the end */
struct prop { u8 pi[24]; u32 total, visible, top; u8 freedom, newlook, borderless, drag; s16 kx, ky; };
/* a * b / c without 64 bits (b and the answer at most 0xFFFF times a / c's range): both sides halved until a * b fits */
static u32 scale(u32 a, u32 b, u32 c)
{
    while (a > 0xFFFF || b > 0xFFFF) {
        if (a > b) a >>= 1; else b >>= 1;
        c >>= 1;
    }
    return c ? (a * b + c / 2) / c : 0;
}
static u32 prop_top_of(struct prop *p, u32 pot)
{
    return p->total <= p->visible ? 0 : scale(pot, p->total - p->visible, 0xFFFF);
}
static void prop_pots(struct prop *p)
{
    u32 ov = p->visible > 1;            /* a page keeps one line of the last (measured, 23.4) */
    u32 body = p->total > p->visible ? scale(p->visible - ov, 0xFFFF, p->total - ov) : 0xFFFF;
    if (p->top > (p->total > p->visible ? p->total - p->visible : 0))
        p->top = p->total > p->visible ? p->total - p->visible : 0;
    u32 pot = p->total > p->visible ? scale(p->top, 0xFFFF, p->total - p->visible) : 0;
    if (pot > 0xFFFF)
        pot = 0xFFFF;
    if (p->freedom == FREEHORIZ)
        P16(p->pi, PI_HBody) = (u16)body, P16(p->pi, PI_HPot) = (u16)pot;
    else
        P16(p->pi, PI_VBody) = (u16)body, P16(p->pi, PI_VPot) = (u16)pot;
}
static int prop_set(struct prop *p, u32 *tags)
{
    u32 *t;
    int ch = 0, tv = 0;
    while ((t = next_tag(&tags)))
        switch (t[0]) {
        case PGA_Freedom: p->freedom = t[1] == FREEHORIZ ? FREEHORIZ : FREEVERT; ch = 1; break;
        case PGA_Borderless: p->borderless = t[1] != 0; ch = 1; break;
        case PGA_NewLook: p->newlook = t[1] != 0; ch = 1; break;
        case PGA_HorizPot: P16(p->pi, PI_HPot) = (u16)t[1]; ch = 1; break;
        case PGA_HorizBody: P16(p->pi, PI_HBody) = (u16)t[1]; ch = 1; break;
        case PGA_VertPot: P16(p->pi, PI_VPot) = (u16)t[1]; ch = 1; break;
        case PGA_VertBody: P16(p->pi, PI_VBody) = (u16)t[1]; ch = 1; break;
        case PGA_Total: p->total = t[1]; tv = ch = 1; break;
        case PGA_Visible: p->visible = t[1]; tv = ch = 1; break;
        case PGA_Top: p->top = t[1]; tv = ch = 1; break;
        }
    P16(p->pi, PI_Flags) = (u16)(AUTOKNOB | p->freedom | (p->borderless ? PROPBORDERLESS : 0) |
                                 (p->newlook ? PROPNEWLOOK : 0) | (P16(p->pi, PI_Flags) & KNOBHIT));
    if (tv)
        prop_pots(p);
    return ch;
}
static void prop_inner(struct prop *p, u8 *o, u8 *gi, s32 *x, s32 *y, s32 *w, s32 *h)
{
    gbox(o, gi, x, y, w, h);
    if (!p->borderless)
        *x += p->newlook ? 1 : 4, *y += p->newlook ? 1 : 2, *w -= p->newlook ? 2 : 8, *h -= p->newlook ? 2 : 4;
}
static void prop_knob(struct prop *p, u8 *o, u8 *gi, s32 *kx, s32 *ky, s32 *kw, s32 *kh)
{
    s32 x, y, w, h;
    int off, sz;
    prop_inner(p, o, gi, &x, &y, &w, &h);
    *kx = x, *ky = y, *kw = w, *kh = h;
    if (p->freedom == FREEHORIZ)
        zp_knob((int)w, P16(p->pi, PI_HBody), P16(p->pi, PI_HPot), &off, &sz), *kx = x + off, *kw = sz;
    else
        zp_knob((int)h, P16(p->pi, PI_VBody), P16(p->pi, PI_VPot), &off, &sz), *ky = y + off, *kh = sz;
}
static u32 prop_d(u8 *cl, u8 *o, u32 *msg)
{
    struct prop *p = o && msg[0] != OM_NEW ? (struct prop *)INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (!n)
            return 0;
        p = (struct prop *)INST(cl, n);
        p->freedom = FREEVERT, p->total = p->visible = 1;
        P16(p->pi, PI_HBody) = P16(p->pi, PI_VBody) = 0xFFFF;
        prop_set(p, (u32 *)msg[1]);
        P32(n, GG_Special) = (u32)p->pi;
        return (u32)n;
    }
    case OM_SET:
    case OM_UPDATE: {
        u32 r = dosuper(cl, o, msg);
        if (p->drag && msg[0] == OM_UPDATE)
            return r;                   /* the user holds the knob: hers wins */
        u32 otop = p->top;
        if (prop_set(p, (u32 *)msg[1])) {
            if (msg[2])
                render(o, (u8 *)msg[2], GREDRAW_UPDATE);
            if (p->top != otop && find_tag(PGA_Top, (u32 *)msg[1]) == 0)
                notify(o, (u8 *)msg[2], 0, PGA_Top, p->top, 0, 0);
            r = 1;
        }
        return r;
    }
    case OM_GET: {
        u32 *st = (u32 *)msg[2];
        switch (msg[1]) {
        case PGA_Top: *st = p->top; return 1;
        case PGA_Total: *st = p->total; return 1;
        case PGA_Visible: *st = p->visible; return 1;
        case PGA_HorizPot: *st = P16(p->pi, PI_HPot); return 1;
        case PGA_VertPot: *st = P16(p->pi, PI_VPot); return 1;
        case PGA_HorizBody: *st = P16(p->pi, PI_HBody); return 1;
        case PGA_VertBody: *st = P16(p->pi, PI_VBody); return 1;
        case PGA_Freedom: *st = p->freedom; return 1;
        }
        return dosuper(cl, o, msg);
    }
    case GM_RENDER: {
        u8 *rp = (u8 *)msg[2], *gi = (u8 *)msg[1], *dri = gdri(gi);
        s32 x, y, w, h, kx, ky, kw, kh;
        if (!rp)
            return 0;
        gbox(o, gi, &x, &y, &w, &h);
        drmd(rp, 1);
        prop_knob(p, o, gi, &kx, &ky, &kw, &kh);
        const u8 *win = gi ? (const u8 *)P32(gi, GI_Window) : 0;   /* (23.3: as Intuition's own, ggad.c) */
        int bord = in_border(win, x, y, w, h), hit = (P16(p->pi, PI_Flags) & KNOBHIT) != 0;
        u32 sh = pen(dri, SHINEPEN), back = pen(dri, bord && (P32(win, 24) & 0x2000) ? FILLPEN : BACKGROUNDPEN);
        int bx[4] = { (int)x, (int)y, (int)w, (int)h }, k[4] = { (int)kx, (int)ky, (int)kw, (int)kh };
        bs_prop(rp, (p->newlook ? BS_NEW : 0) | (p->borderless ? 0 : BS_FRAME) | (p->freedom == FREEHORIZ ? 0 : BS_VERT) |
                (hit ? BS_HELD : 0), bx, k, sh, p->newlook || !gi ? pen(dri, SHADOWPEN) : P8(gi, 29),
                p->newlook || !gi ? back : P8(gi, 28), bord && !hit ? back : sh);
        return 1;
    }
    case GM_GOACTIVE: {
        u8 *gi = (u8 *)msg[1];
        s32 mx = (s16)(msg[4] >> 16), my = (s16)msg[4], x, y, w, h, kx, ky, kw, kh;
        if (!msg[2] || (P16(o, GG_Flags) & GFLG_DISABLED))
            return GMR_NOREUSE;
        gbox(o, gi, &x, &y, &w, &h);
        mx += x, my += y;               /* in the domain's coordinates from here */
        prop_knob(p, o, gi, &kx, &ky, &kw, &kh);
        if (mx >= kx && mx < kx + kw && my >= ky && my < ky + kh) {
            p->drag = 1, p->kx = (s16)(mx - kx), p->ky = (s16)(my - ky);
            P16(p->pi, PI_Flags) |= KNOBHIT;
            render(o, gi, GREDRAW_UPDATE);
            return GMR_MEACTIVE;
        }
        /* a page toward the click */
        u32 v = p->visible ? p->visible : 1, max = p->total > p->visible ? p->total - p->visible : 0;
        int before = p->freedom == FREEHORIZ ? mx < kx : my < ky;
        p->top = before ? (p->top > v ? p->top - v : 0) : (p->top + v > max ? max : p->top + v);
        prop_pots(p);
        render(o, gi, GREDRAW_UPDATE);
        notify(o, gi, 0, PGA_Top, p->top, 0, 0);
        *(u32 *)msg[3] = p->top;
        return GMR_NOREUSE | GMR_VERIFY;
    }
    case GM_HANDLEINPUT: {
        u8 *gi = (u8 *)msg[1], *ie = (u8 *)msg[2];
        s32 mx = (s16)(msg[4] >> 16), my = (s16)msg[4], x, y, w, h, ix, iy, iw, ih, kx, ky, kw, kh;
        if (P8(ie, IE_Class) != IECLASS_RAWMOUSE)
            return GMR_MEACTIVE;
        gbox(o, gi, &x, &y, &w, &h);
        mx += x, my += y;
        u16 code = P16(ie, IE_Code);
        if (code == SELECTUP || code == MENUDOWN) {
            p->drag = 0;
            P16(p->pi, PI_Flags) &= ~KNOBHIT;
            render(o, gi, GREDRAW_UPDATE);
            notify(o, gi, 0, PGA_Top, p->top, 0, 0);
            *(u32 *)msg[3] = p->top;
            return code == SELECTUP ? GMR_NOREUSE | GMR_VERIFY : GMR_REUSE;
        }
        prop_inner(p, o, gi, &ix, &iy, &iw, &ih);
        prop_knob(p, o, gi, &kx, &ky, &kw, &kh);
        u32 pot = p->freedom == FREEHORIZ ? zp_pot_at((int)(mx - p->kx - ix), (int)iw, (int)kw)
                                          : zp_pot_at((int)(my - p->ky - iy), (int)ih, (int)kh);
        u32 ot = p->top;
        if (p->freedom == FREEHORIZ)
            P16(p->pi, PI_HPot) = (u16)pot;
        else
            P16(p->pi, PI_VPot) = (u16)pot;
        p->top = prop_top_of(p, pot);
        render(o, gi, GREDRAW_UPDATE);
        if (p->top != ot)
            notify(o, gi, OPUF_INTERIM, PGA_Top, p->top, 0, 0);
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
        if (p->drag) {
            p->drag = 0;
            P16(p->pi, PI_Flags) &= ~KNOBHIT;
            render(o, (u8 *)msg[1], GREDRAW_UPDATE);
        }
        return 0;
    default:
        return dosuper(cl, o, msg);
    }
}

/* groupgclass: member gadgets placed relative to the group (OM_ADDMEMBER), drawn and hit through it; the group's
 * box grows to hold them */
struct group { u8 list[12]; u8 *active; };
static u8 *member_at(struct group *gr, u8 *o, u8 *gi, s32 mx, s32 my)
{
    s32 gx, gy, gw, gh;
    gbox(o, gi, &gx, &gy, &gw, &gh);
    for (u8 *nd = (u8 *)P32(gr->list, 0); nd && P32(nd, 0); nd = (u8 *)P32(nd, 0)) {
        u8 *m = nd + OBJ_HDR;
        s32 x, y, w, h;
        gbox(m, gi, &x, &y, &w, &h);
        if (mx + gx >= x && my + gy >= y && mx + gx < x + w && my + gy < y + h)
            return m;
    }
    return 0;
}
static u32 group_d(u8 *cl, u8 *o, u32 *msg)
{
    struct group *gr = o && msg[0] != OM_NEW ? (struct group *)INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (n)
            newlist(((struct group *)INST(cl, n))->list);
        return (u32)n;
    }
    case OM_DISPOSE:
        for (u8 *nd; (nd = (u8 *)P32(gr->list, 0)) && P32(nd, 0);) {
            remove(nd);
            c_DisposeObject(nd + OBJ_HDR);
        }
        return dosuper(cl, o, msg);
    case OM_ADDMEMBER: {
        u8 *m = (u8 *)msg[1];
        if (!m)
            return 0;
        P16(m, GG_Left) = (u16)((s16)P16(m, GG_Left) + (s16)P16(o, GG_Left));    /* relative to the group */
        P16(m, GG_Top) = (u16)((s16)P16(m, GG_Top) + (s16)P16(o, GG_Top));
        s32 r = (s16)P16(m, GG_Left) + (s16)P16(m, GG_Width) - (s16)P16(o, GG_Left);
        s32 b = (s16)P16(m, GG_Top) + (s16)P16(m, GG_Height) - (s16)P16(o, GG_Top);
        if (r > (s16)P16(o, GG_Width)) P16(o, GG_Width) = (u16)r;
        if (b > (s16)P16(o, GG_Height)) P16(o, GG_Height) = (u16)b;
        u32 mm[2] = { OM_ADDTAIL, (u32)gr->list };
        return dom(m, mm);
    }
    case OM_REMMEMBER: {
        u32 mm[1] = { OM_REMOVE };
        if ((u8 *)msg[1] == gr->active)
            gr->active = 0;
        return dom((u8 *)msg[1], mm);
    }
    case GM_RENDER:
        for (u8 *nd = (u8 *)P32(gr->list, 0); nd && P32(nd, 0); nd = (u8 *)P32(nd, 0))
            dom(nd + OBJ_HDR, msg);
        return 1;
    case GM_HITTEST:
        return member_at(gr, o, (u8 *)msg[1], (s16)(msg[2] >> 16), (s16)msg[2]) ? GMR_GADGETHIT : 0;
    case GM_GOACTIVE:
    case GM_HANDLEINPUT: {              /* the member under the press gets the input, its coordinates its own */
        s32 mx = (s16)(msg[4] >> 16), my = (s16)msg[4], gx, gy, gw, gh, x, y, w, h;
        if (msg[0] == GM_GOACTIVE)
            gr->active = member_at(gr, o, (u8 *)msg[1], mx, my);
        if (!gr->active)
            return GMR_NOREUSE;
        gbox(o, (u8 *)msg[1], &gx, &gy, &gw, &gh);
        gbox(gr->active, (u8 *)msg[1], &x, &y, &w, &h);
        u32 m[6] = { msg[0], msg[1], msg[2], msg[3], (u32)((mx + gx - x) & 0xFFFF) << 16 | (u32)((my + gy - y) & 0xFFFF), 0 };
        u32 r = dom(gr->active, m);
        if (msg[0] == GM_GOACTIVE && r == GMR_MEACTIVE)
            return r;
        return r;
    }
    case GM_GOINACTIVE:
        if (gr->active)
            dom(gr->active, msg), gr->active = 0;
        return 0;
    default:
        return dosuper(cl, o, msg);
    }
}

/* strgclass: a StringInfo inside; the text drawn in a recessed box, the cursor at BufferPos; keys edit it (the
 * cursor keys, Backspace, Del, Return ends it with GMR_VERIFY, Esc gives up); STRINGA_TextVal and STRINGA_LongVal */
struct strg { u8 si[SI_SIZE]; u8 own, longint; char *buf; };
/* the text 0-ended within MaxChars, the cursor and the first shown character within the text */
static void strg_clamp(struct strg *s)
{
    u32 max = P16(s->si, SI_MaxChars);
    if (!s->buf || !max)
        return;
    u32 n = 0;
    while (n < max - 1 && s->buf[n])
        n++;
    s->buf[n] = 0;
    P16(s->si, SI_NumChars) = (u16)n;
    if (P16(s->si, SI_BufferPos) > n) P16(s->si, SI_BufferPos) = (u16)n;
    if (P16(s->si, SI_DispPos) > n) P16(s->si, SI_DispPos) = (u16)n;
}
static void strg_set(struct strg *s, u32 *tags)
{
    u32 *t;
    while ((t = next_tag(&tags)))
        switch (t[0]) {
        case STRINGA_MaxChars:
            if (!s->own && t[1] > 0 && t[1] <= 0xFFFF)
                P16(s->si, SI_MaxChars) = (u16)t[1];    /* the program's own buffer: its size is the program's word */
            else if (s->own && t[1] > 0 && t[1] <= 1024) {
                char *b = (char *)alloc(t[1] + 1);
                if (b) {
                    zl_copy(b, s->buf, P16(s->si, SI_MaxChars) < t[1] ? P16(s->si, SI_MaxChars) : t[1] - 1);
                    FreeVec(s->buf);
                    s->buf = b, P32(s->si, SI_Buffer) = (u32)b, P16(s->si, SI_MaxChars) = (u16)t[1];
                }
            }
            break;
        case STRINGA_Buffer:
            if (t[1]) {
                if (s->own)
                    FreeVec(s->buf), s->own = 0;
                s->buf = (char *)t[1], P32(s->si, SI_Buffer) = t[1];
            }
            break;
        case STRINGA_TextVal: {
            const char *v = (const char *)t[1];
            u32 n = v ? zl_strlen(v) : 0, max = P16(s->si, SI_MaxChars) ? P16(s->si, SI_MaxChars) - 1u : 0;
            if (n > max)
                n = max;
            zl_copy(s->buf, v, n);
            s->buf[n] = 0;
            P16(s->si, SI_BufferPos) = (u16)n, P16(s->si, SI_NumChars) = (u16)n, P16(s->si, SI_DispPos) = 0;
            s->longint = 0;
            break;
        }
        case STRINGA_LongVal: {
            s32 v = (s32)t[1];
            char d[12];
            int i = 0, neg = v < 0;
            u32 u = neg ? (u32)-v : (u32)v;
            do d[i++] = (char)('0' + u % 10); while ((u /= 10) && i < 11);
            u32 n = 0, max = P16(s->si, SI_MaxChars) ? P16(s->si, SI_MaxChars) - 1u : 0;
            if (neg && n < max) s->buf[n++] = '-';
            while (i && n < max) s->buf[n++] = d[--i];
            s->buf[n] = 0;
            P32(s->si, SI_LongInt) = (u32)v, s->longint = 1;
            P16(s->si, SI_BufferPos) = (u16)n, P16(s->si, SI_NumChars) = (u16)n;
            break;
        }
        case STRINGA_BufferPos: P16(s->si, SI_BufferPos) = (u16)t[1]; break;
        case STRINGA_DispPos: P16(s->si, SI_DispPos) = (u16)t[1]; break;
        }
    strg_clamp(s);
}
static s32 str_long(const char *b)
{
    s32 v = 0, neg = 0;
    while (*b == ' ') b++;
    if (*b == '-') neg = 1, b++;
    while (*b >= '0' && *b <= '9') v = v * 10 + (*b++ - '0');
    return neg ? -v : v;
}
static u32 strg_d(u8 *cl, u8 *o, u32 *msg)
{
    struct strg *s = o && msg[0] != OM_NEW ? (struct strg *)INST(cl, o) : 0;
    switch (msg[0]) {
    case OM_NEW: {
        u8 *n = (u8 *)dosuper(cl, o, msg);
        if (!n)
            return 0;
        s = (struct strg *)INST(cl, n);
        u32 max = get_tag(STRINGA_MaxChars, 128, (u32 *)msg[1]);
        if (max < 1)
            max = 128;
        if (max > 1024)                 /* our own buffer's most (limits.md) */
            max = 1024;
        s->buf = (char *)alloc(max + 1);
        if (!s->buf) {
            u32 m[1] = { OM_DISPOSE };
            zb_hook((u8 *)P32(cl, CL_Super), n, m);
            return 0;
        }
        s->own = 1;
        P32(s->si, SI_Buffer) = (u32)s->buf, P16(s->si, SI_MaxChars) = (u16)max;
        u32 tb[] = { STRINGA_Buffer, get_tag(STRINGA_Buffer, 0, (u32 *)msg[1]), STRINGA_MaxChars,
                     get_tag(STRINGA_MaxChars, max, (u32 *)msg[1]), TAG_DONE };
        if (tb[1])                      /* a buffer of the program's: it and its size first, whatever the tags' order */
            strg_set(s, tb);
        strg_set(s, (u32 *)msg[1]);
        P32(n, GG_Special) = (u32)s->si;
        return (u32)n;
    }
    case OM_DISPOSE:
        if (s->own)
            FreeVec(s->buf);
        return dosuper(cl, o, msg);
    case OM_SET:
    case OM_UPDATE: {
        u32 r = dosuper(cl, o, msg);
        strg_set(s, (u32 *)msg[1]);
        if (msg[2])
            render(o, (u8 *)msg[2], GREDRAW_REDRAW);
        return r | 1;
    }
    case OM_GET: {
        u32 *st = (u32 *)msg[2];
        if (msg[1] == STRINGA_TextVal) return *st = (u32)s->buf, 1;
        if (msg[1] == STRINGA_LongVal) return *st = (u32)str_long(s->buf), 1;
        if (msg[1] == STRINGA_BufferPos) return *st = P16(s->si, SI_BufferPos), 1;
        if (msg[1] == STRINGA_MaxChars) return *st = P16(s->si, SI_MaxChars), 1;
        return dosuper(cl, o, msg);
    }
    case GM_RENDER: {
        u8 *rp = (u8 *)msg[2], *gi = (u8 *)msg[1], *dri = gdri(gi);
        s32 x, y, w, h;
        if (!rp)
            return 0;
        gbox(o, gi, &x, &y, &w, &h);
        drmd(rp, 1);
        fill(rp, pen(dri, BACKGROUNDPEN), x, y, x + w - 1, y + h - 1);
        u32 n = zl_strlen(s->buf), pos = P16(s->si, SI_BufferPos), dp = P16(s->si, SI_DispPos), room = w > 0 ? (u32)w / 8 : 0;
        if (pos < dp) dp = pos;
        if (room && pos >= dp + room) dp = pos - room + 1;
        P16(s->si, SI_DispPos) = (u16)dp;
        u32 k = n > dp ? n - dp : 0;
        if (k > room) k = room;
        apen(rp, pen(dri, TEXTPEN));
        C(Gfx, -348, _r[A(1)] = (u32)rp, _r[D(0)] = pen(dri, BACKGROUNDPEN));
        move(rp, x, y + (h - 8) / 2 + 6);
        text(rp, s->buf + dp, k);
        if (P16(o, GG_Flags) & GFLG_SELECTED) {         /* the cursor */
            s32 cx = x + (s32)(pos - dp) * 8;
            drmd(rp, 2);                                /* COMPLEMENT */
            fill(rp, pen(dri, FILLPEN), cx, y + (h - 8) / 2, cx + 7, y + (h - 8) / 2 + 7);
            drmd(rp, 1);
        }
        return 1;
    }
    case GM_GOACTIVE:
        if (P16(o, GG_Flags) & GFLG_DISABLED)
            return GMR_NOREUSE;
        P16(o, GG_Flags) |= GFLG_SELECTED;
        if (msg[2] && P8(msg[2], IE_Class) == IECLASS_RAWMOUSE) {   /* the cursor under the click */
            u32 n = zl_strlen(s->buf), p = P16(s->si, SI_DispPos) + (u32)((s16)(msg[4] >> 16) / 8);
            P16(s->si, SI_BufferPos) = (u16)(p > n ? n : p);
        }
        render(o, (u8 *)msg[1], GREDRAW_REDRAW);
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT: {
        u8 *ie = (u8 *)msg[2];
        s32 mx = (s16)(msg[4] >> 16), my = (s16)msg[4], x, y, w, h;
        if (P8(ie, IE_Class) == IECLASS_RAWMOUSE) {
            gbox(o, (u8 *)msg[1], &x, &y, &w, &h);
            if (P16(ie, IE_Code) == SELECTDOWN && (mx < 0 || my < 0 || mx >= w || my >= h))
                return GMR_REUSE;       /* a click elsewhere ends it and is used there */
            return GMR_MEACTIVE;
        }
        if (P8(ie, IE_Class) != IECLASS_RAWKEY || (P16(ie, IE_Code) & 0x80))
            return GMR_MEACTIVE;
        u16 code = P16(ie, IE_Code);
        strg_clamp(s);
        u32 n = P16(s->si, SI_NumChars), pos = P16(s->si, SI_BufferPos), max = P16(s->si, SI_MaxChars);
        u8 cb[4];                       /* the key's character through keymap.library (the desktop's keymap) */
        u32 ch = Km && (s32)C(Km, -42, _r[A(0)] = (u32)ie, _r[A(1)] = (u32)cb, _r[D(1)] = 4, _r[A(2)] = 0) == 1 ? cb[0] : 0;
        if (code == 0x44 || code == 0x43) {             /* Return, Enter */
            P16(s->si, SI_NumChars) = (u16)n;
            P32(s->si, SI_LongInt) = (u32)str_long(s->buf);
            *(u32 *)msg[3] = 0;
            notify(o, (u8 *)msg[1], 0, STRINGA_TextVal, (u32)s->buf, 0, 0);
            return GMR_NOREUSE | GMR_VERIFY;
        }
        if (code == 0x45)                               /* Esc */
            return GMR_NOREUSE;
        if (code == 0x4F && pos) pos--;
        else if (code == 0x4E && pos < n) pos++;
        else if (code == 0x41 && pos) {                 /* Backspace */
            for (u32 i = pos - 1; i < n; i++) s->buf[i] = s->buf[i + 1];
            pos--, n--;
        } else if (code == 0x46 && pos < n) {           /* Del */
            for (u32 i = pos; i < n; i++) s->buf[i] = s->buf[i + 1];
            n--;
        } else if (ch >= 32 && ch != 127 && n + 1 < max) {
            for (u32 i = n + 1; i > pos; i--) s->buf[i] = s->buf[i - 1];
            s->buf[pos++] = (char)ch, n++;
        } else
            return GMR_MEACTIVE;
        P16(s->si, SI_BufferPos) = (u16)pos, P16(s->si, SI_NumChars) = (u16)n;
        render(o, (u8 *)msg[1], GREDRAW_UPDATE);
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
        P16(o, GG_Flags) &= ~GFLG_SELECTED;
        render(o, (u8 *)msg[1], GREDRAW_REDRAW);
        return 0;
    default:
        return dosuper(cl, o, msg);
    }
}

/* ---- the start: the bases, the public classes ---- */
extern void zb_root_e(void), zb_ic_e(void), zb_model_e(void), zb_image_e(void), zb_frame_e(void), zb_sysi_e(void),
    zb_fillrect_e(void), zb_itext_e(void), zb_gadget_e(void), zb_button_e(void), zb_frbutton_e(void), zb_prop_e(void),
    zb_group_e(void), zb_strg_e(void), zb_pointer_e(void);
static u8 *mk(const char *id, u8 *super, u32 isize, void (*entry)(void))
{
    u8 *c = (u8 *)c_MakeClass(id, 0, super, isize, 0);
    if (c) {
        P32(c, CL_Entry) = (u32)entry;
        c_AddClass(c);
    }
    return c;
}
/* zb_setup(rt a0) (-132, private): the runtime's half, then the public classes made */
u32 c_zb_setup(const struct zb_rt *r)
{
    if (!r || r->abi != ZB_ABI)
        return 0;
    rt = r;
    Int = (u8 *)C(zl_sys, -552, _r[A(1)] = (u32)"intuition.library", _r[D(0)] = 36);
    Gfx = (u8 *)C(zl_sys, -552, _r[A(1)] = (u32)"graphics.library", _r[D(0)] = 36);
    Util = (u8 *)C(zl_sys, -552, _r[A(1)] = (u32)"utility.library", _r[D(0)] = 36);
    Km = (u8 *)C(zl_sys, -552, _r[A(1)] = (u32)"keymap.library", _r[D(0)] = 36);
    if (!Int || !Gfx || !Util)
        return 0;
    u8 *root = mk("rootclass", 0, 0, zb_root_e);
    u8 *ic = mk("icclass", root, sizeof(struct ic), zb_ic_e);
    mk("modelclass", ic, sizeof(struct model), zb_model_e);
    u8 *image = mk("imageclass", root, IMAGE_SIZE, zb_image_e);
    mk("frameiclass", image, sizeof(struct frame), zb_frame_e);
    mk("sysiclass", image, sizeof(struct sysi), zb_sysi_e);
    mk("fillrectclass", image, sizeof(struct fillr), zb_fillrect_e);
    mk("itexticlass", image, 0, zb_itext_e);
    u8 *gad = mk("gadgetclass", root, EXTGADGET_SIZE + sizeof(struct ic), zb_gadget_e);
    u8 *but = mk("buttongclass", gad, 0, zb_button_e);
    mk("frbuttonclass", but, 0, zb_frbutton_e);
    mk("propgclass", gad, sizeof(struct prop), zb_prop_e);
    mk("groupgclass", gad, sizeof(struct group), zb_group_e);
    mk("pointerclass", root, sizeof(struct ptr), zb_pointer_e);
    u8 *last = mk("strgclass", gad, sizeof(struct strg), zb_strg_e);
    return last != 0;
}

/* the classes' dispatchers' entries take (class a0, object a2, message a1) through the stubs in boopsi.S */
/* the image classes leave the RastPort's pens, mode and pen position as they were, as AmigaOS's do (measured, d57 23.15) */
static u32 keeps_rp(u32 (*d)(u8 *, u8 *, u32 *), u8 *cl, u8 *o, u32 *m)
{
    u8 *rp = m[0] == IM_DRAW || m[0] == IM_DRAWFRAME ? (u8 *)m[1] : 0;
    if (!rp)
        return d(cl, o, m);
    u32 pens = P32(rp, 25 - 1), at = P32(rp, 36);       /* (Mask), FgPen, BgPen, AOlPen; cp_x, cp_y */
    u8 mode = P8(rp, 28);
    u32 r = d(cl, o, m);
    P32(rp, 25 - 1) = pens, P32(rp, 36) = at, P8(rp, 28) = mode;
    return r;
}
u32 zb_root(u8 *cl, u8 *o, u32 *m) { return root_d(cl, o, m); }
u32 zb_ic(u8 *cl, u8 *o, u32 *m) { return ic_d(cl, o, m); }
u32 zb_model(u8 *cl, u8 *o, u32 *m) { return model_d(cl, o, m); }
u32 zb_image(u8 *cl, u8 *o, u32 *m) { return image_d(cl, o, m); }
u32 zb_frame(u8 *cl, u8 *o, u32 *m) { return keeps_rp(frame_d, cl, o, m); }
u32 zb_sysi(u8 *cl, u8 *o, u32 *m) { return keeps_rp(sysi_d, cl, o, m); }
u32 zb_fillrect(u8 *cl, u8 *o, u32 *m) { return fillrect_d(cl, o, m); }
u32 zb_itext(u8 *cl, u8 *o, u32 *m) { return itext_d(cl, o, m); }
u32 zb_gadget(u8 *cl, u8 *o, u32 *m) { return gadget_d(cl, o, m); }
u32 zb_button(u8 *cl, u8 *o, u32 *m) { return button_d(cl, o, m); }
u32 zb_frbutton(u8 *cl, u8 *o, u32 *m) { return frbutton_d(cl, o, m); }
u32 zb_prop(u8 *cl, u8 *o, u32 *m) { return prop_d(cl, o, m); }
u32 zb_group(u8 *cl, u8 *o, u32 *m) { return group_d(cl, o, m); }
u32 zb_strg(u8 *cl, u8 *o, u32 *m) { return strg_d(cl, o, m); }
u32 zb_pointer(u8 *cl, u8 *o, u32 *m) { return pointer_d(cl, o, m); }
