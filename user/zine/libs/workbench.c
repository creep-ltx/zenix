/* SPDX-License-Identifier: GPL-2.0-only */
/* workbench.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 17.5). An AppIcon is
 * a small borderless window of the guest at the desktop's lower edge (opened through intuition like any program's
 * window: no protocol of its own), its DiskObject's image and its text drawn in it; a double-click puts an AppMessage
 * (AMTYPE_APPICON, no arguments) on the program's port, which is how MUI and others come back from being iconified.
 * The icon windows share one port whose soft interrupt (PA_SOFTINT) answers their messages: no task of ours keeps
 * the guest alive (17.12 finding 1). AppWindows, AppMenuItems and drop zones are accepted and kept (the desktop
 * sends no drops or Tools menu picks yet). Written from the workbench and intuition autodocs and the NDK's names and
 * numbers (workbench/workbench.h, intuition/intuition.h); never from AmigaOS code. */
#include "zlib.h"

#define AMTYPE_APPICON 8
#define AM_VERSION 1
#define AM_SIZE 86                      /* struct AppMessage */
#define NT_MESSAGE 5
#define NT_REPLYMSG 7
#define PA_SOFTINT 1
#define IDCMP_MOUSEBUTTONS 0x8u
#define SELECTDOWN 0x68
#define WA_Left 0x80000064u
#define WA_Top 0x80000065u
#define WA_Width 0x80000066u
#define WA_Height 0x80000067u
#define WA_IDCMP 0x8000006Au                /* WA_Dummy (TAG_USER + 99) + 7 */
#define WA_Backdrop 0x80000085u         /* an icon lies under the windows (22.19) */
#define WA_Borderless 0x80000088u
#define WA_RMBTrap 0x8000008Au
#define WA_SmartRefresh 0x8000008Du
#define WA_PubScreen 0x80000079u
/* struct Window, IntuiMessage, Screen, DiskObject, Image, RastPort: the NDK's offsets */
#define WD_RPort 50
#define WD_UserPort 86
#define IM_Class 20
#define IM_Code 24
#define IM_MouseX 32
#define IM_MouseY 34
#define IM_Seconds 36
#define IM_Micros 40
#define IM_Window 44
#define SC_Width 12
#define SC_Height 14
#define DO_GadgetRender (4 + 18)        /* do_Gadget's GadgetRender */
#define NICON 16
#define SLOTW 96                        /* each icon's place along the lower edge */

static u8 *ib, *gfx, *icb;              /* intuition, graphics, icon: opened at the first AppIcon */
static u8 *port;                        /* the icon windows' shared port (PA_SOFTINT) */
static u8 irq[22];                      /* its Interrupt: Node, is_Data 14, is_Code 18 */
struct appicon { u32 id, ud; u8 *port, *win; u32 sec, mic; u8 slot; u8 down; };
static struct appicon *icon[NICON];
extern void wb_SoftInt(void);

static u32 call(u8 *base, s32 lvo, u32 *r) { return zl_call(base, lvo, r); }

u32 c_WbZero(void) { return 0; }
/* AddAppWindowA, AddAppMenuItemA, AddAppWindowDropZoneA: a token kept until its Remove call (no drops or Tools menu
 * picks come from the desktop yet) */
static u32 token(void) { return AllocVec(8, MEMF_PUBLIC | MEMF_CLEAR); }
u32 c_AddAppWindowA(u32 id, u32 ud, u8 *w, u8 *mp, u32 *tags) { (void)id, (void)ud, (void)tags; return w && mp ? token() : 0; }
u32 c_AddAppMenuItemA(u32 id, u32 ud, const char *t, u8 *mp, u32 *tags) { (void)id, (void)ud, (void)tags; return t && mp ? token() : 0; }
u32 c_AddDropZone(u32 aw, u32 id, u32 ud, u32 *tags) { (void)id, (void)ud, (void)tags; return aw ? token() : 0; }
u32 c_RemoveAppThing(void *t) { if (t) FreeVec(t); return t != 0; }
u32 c_RemoveDropZone(u32 aw, void *z) { (void)aw; if (z) FreeVec(z); return z != 0; }

/* OpenWorkbenchObjectA(name, tags) (V44): the object opened as by a double-click, a program with the files the tags give
 * (WBOPENA_ArgLock, then WBOPENA_ArgName in it; a name 0 or empty: the lock's own drawer): the guest's WBRun does it (gcmd.c), so
 * the names go as a command line, quoted. FALSE and IoErr when nothing was started */
#define WBOPENA_ArgLock 0x8000A010u
#define WBOPENA_ArgName 0x8000A011u
#define OBJLINE 512
static u32 quoted(char *l, u32 at, const char *s)
{
    if (at + 3 > OBJLINE)
        return OBJLINE;
    l[at++] = ' ', l[at++] = '"';
    for (; *s; s++) {
        if (at + 4 > OBJLINE)
            return OBJLINE;
        if (*s == '"' || *s == '*')
            l[at++] = '*';
        l[at++] = *s;
    }
    l[at++] = '"', l[at] = 0;
    return at;
}
u32 c_OpenWorkbenchObjectA(const char *name, u32 *t)
{
    char *l = name && *name ? (char *)AllocVec(OBJLINE + 256, MEMF_PUBLIC) : 0, *p = l + OBJLINE;
    if (!l)
        return 0;
    zl_copy(l, "WBRun", 6);
    u32 at = quoted(l, 5, name), lock = 0, ok = 0;
    while (t && t[0] && at < OBJLINE) {
        if (t[0] == 2) {                /* TAG_MORE */
            t = (u32 *)t[1];
            continue;
        }
        if (t[0] == 3)                  /* TAG_SKIP */
            t += 2 * t[1];
        else if (t[0] == WBOPENA_ArgLock)
            lock = t[1];
        else if (t[0] == WBOPENA_ArgName) {
            u32 r[14] = { [D(1)] = lock, [D(2)] = (u32)p, [D(3)] = 256 }, q[14] = { [D(1)] = (u32)p, [D(2)] = t[1], [D(3)] = 256 };
            p[0] = 0;
            if ((!lock || zl_call(zl_dos, -402, r)) && (!t[1] || zl_call(zl_dos, -882, q)))     /* NameFromLock, AddPart */
                at = quoted(l, at, p);
            else
                at = OBJLINE;
        }
        t += 2;
    }
    if (at < OBJLINE) {
        u32 s[14] = { [D(1)] = (u32)l, [D(2)] = 0 };
        ok = zl_call(zl_dos, -606, s) == 0;                     /* SystemTagList */
    } else
        SetIoErr(120);                  /* ERROR_LINE_TOO_LONG */
    FreeVec(l);
    return ok;
}

/* the shared port's soft interrupt: the icon windows' IntuiMessages (a double-click: the AppMessage) and our own
 * AppMessages coming back replied (freed). The list is looked at before GetMsg: an empty GetMsg would pump the
 * desktop's events from inside a message's delivery */
void c_WbSoftInt(void *data)
{
    (void)data;
    for (;;) {
        u8 *h = (u8 *)P32(port, 20);    /* mp_MsgList.lh_Head */
        if (!P32(h, 0))
            break;
        u32 r[14] = { [A(0)] = (u32)port };
        u8 *m = (u8 *)call(zl_sys, -372, r);       /* GetMsg */
        if (!m)
            break;
        if (P8(m, 8) == NT_REPLYMSG) {  /* an AppMessage of ours, replied */
            FreeVec(m);
            continue;
        }
        if (P32(m, IM_Class) == IDCMP_MOUSEBUTTONS && P16(m, IM_Code) == SELECTDOWN)
            for (int i = 0; i < NICON; i++) {
                struct appicon *a = icon[i];
                if (!a || a->win != (u8 *)P32(m, IM_Window))
                    continue;
                u32 s = P32(m, IM_Seconds), us = P32(m, IM_Micros);
                u32 d[14] = { [D(0)] = a->sec, [D(1)] = a->mic, [D(2)] = s, [D(3)] = us };
                if (a->down && call(ib, -102, d)) {  /* DoubleClick */
                    u8 *am = (u8 *)AllocVec(AM_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
                    if (am) {
                        P8(am, 8) = NT_MESSAGE;
                        P32(am, 14) = (u32)port;    /* mn_ReplyPort */
                        P16(am, 18) = AM_SIZE;
                        P16(am, 20) = AMTYPE_APPICON;
                        P32(am, 22) = a->ud;
                        P32(am, 26) = a->id;
                        P16(am, 38) = AM_VERSION;
                        P16(am, 42) = P16(m, IM_MouseX), P16(am, 44) = P16(m, IM_MouseY);
                        P32(am, 46) = s, P32(am, 50) = us;
                        u32 pr[14] = { [A(0)] = (u32)a->port, [A(1)] = (u32)am };
                        call(zl_sys, -366, pr);    /* PutMsg */
                    }
                    a->down = 0;
                } else
                    a->down = 1, a->sec = s, a->mic = us;
            }
        u32 rr[14] = { [A(1)] = (u32)m };
        call(zl_sys, -378, rr);         /* ReplyMsg */
    }
}

static int setup(void)
{
    if (port)
        return 1;
    u32 r[14] = { [A(1)] = (u32)"intuition.library", [D(0)] = 39 };
    ib = (u8 *)call(zl_sys, -552, r);
    u32 g[14] = { [A(1)] = (u32)"graphics.library", [D(0)] = 39 };
    gfx = (u8 *)call(zl_sys, -552, g);
    u32 k[14] = { [A(1)] = (u32)"icon.library", [D(0)] = 44 };
    icb = (u8 *)call(zl_sys, -552, k);
    u32 c[14] = { 0 };
    u8 *p = ib && gfx && icb ? (u8 *)call(zl_sys, -666, c) : 0;     /* CreateMsgPort */
    if (!p)
        return 0;
    P8(irq, 8) = 2;                     /* NT_INTERRUPT */
    P32(irq, 14) = 0, P32(irq, 18) = (u32)wb_SoftInt;
    P8(p, 14) = PA_SOFTINT;             /* mp_Flags */
    P32(p, 16) = (u32)irq;              /* mp_SoftInt (mp_SigTask's place) */
    port = p;
    return 1;
}

/* the size of an icon as drawn (its colour picture's when it has one); 0: no image, a plain box is drawn */
static int size(u8 *dobj, int *w, int *h)
{
    static const u32 t[] = { 0x80009000u + 83, 1, 0 };          /* ICONDRAWA_Borderless */
    s16 q[4];
    *w = 32, *h = 16;
    u32 r[14] = { [A(0)] = 0, [A(1)] = (u32)dobj, [A(2)] = 0, [A(3)] = (u32)q, [A(4)] = (u32)t };
    if (!dobj || !P32(dobj, DO_GadgetRender) || !call(icb, -168, r))    /* GetIconRectangleA */
        return 0;
    *w = q[2] - q[0] + 1, *h = q[3] - q[1] + 1;
    return 1;
}
static void draw(u8 *w, u8 *dobj, const char *text, int W, int H)
{
    u8 *rp = (u8 *)P32(w, WD_RPort);
    u32 a[14] = { [A(1)] = (u32)rp, [D(0)] = 0 };
    call(gfx, -342, a);                 /* SetAPen 0 */
    u32 f[14] = { [A(1)] = (u32)rp, [D(0)] = 0, [D(1)] = 0, [D(2)] = (u32)W - 1, [D(3)] = (u32)H - 1 };
    call(gfx, -306, f);                 /* RectFill */
    int iw, ih;
    if (size(dobj, &iw, &ih)) {
        static const u32 t[] = { 0x80009000u + 83, 1, 0 };
        u32 d[14] = { [A(0)] = (u32)rp, [A(1)] = (u32)dobj, [A(2)] = 0, [D(0)] = (u32)(W - iw) / 2, [D(1)] = 2, [D(2)] = 0, [A(3)] = (u32)t };
        call(icb, -162, d);             /* DrawIconStateA */
    } else {                            /* no image: a plain box */
        u32 p1[14] = { [A(1)] = (u32)rp, [D(0)] = 1 };
        call(gfx, -342, p1);
        u32 b[14] = { [A(1)] = (u32)rp, [D(0)] = (u32)(W - iw) / 2, [D(1)] = 2, [D(2)] = (u32)(W + iw) / 2 - 1, [D(3)] = 2 + 15 };
        call(gfx, -306, b);
    }
    u32 n = text ? zl_strlen(text) : 0;
    if (n > SLOTW / 8 - 1)
        n = SLOTW / 8 - 1;
    if (n) {
        u32 p1[14] = { [A(1)] = (u32)rp, [D(0)] = 1 };
        call(gfx, -342, p1);
        u32 mv[14] = { [A(1)] = (u32)rp, [D(0)] = (u32)(W - (int)n * 8) / 2, [D(1)] = (u32)ih + 4 + 6 };
        call(gfx, -240, mv);            /* Move (the baseline of topaz 8) */
        u32 t[14] = { [A(1)] = (u32)rp, [A(0)] = (u32)text, [D(0)] = n };
        call(gfx, -60, t);              /* Text */
    }
}

/* AddAppIconA(id d0, userdata d1, text a0, msgport a1, lock a2, diskobj a3, taglist a4) (-60): the icon window at the
 * desktop's lower edge, the first free place from the left */
u32 c_AddAppIconA(u32 id, u32 ud, const char *text, u8 *mp, u32 lock, u8 *dobj, u32 *tags)
{
    (void)lock, (void)tags;
    if (!mp || !setup())
        return 0;
    int s = 0;
    for (int used = 1; used && s < NICON; ) {
        used = 0;
        for (int i = 0; i < NICON; i++)
            if (icon[i] && icon[i]->slot == s)
                used = 1;
        if (used)
            s++;
    }
    int k = 0;
    while (k < NICON && icon[k])
        k++;
    if (s >= NICON || k == NICON)
        return 0;
    struct appicon *a = (struct appicon *)AllocVec(sizeof *a, MEMF_PUBLIC | MEMF_CLEAR);
    if (!a)
        return 0;
    int iw, ih, isz = size(dobj, &iw, &ih);
    int tn = text ? (int)zl_strlen(text) : 0;
    tn = tn > SLOTW / 8 - 1 ? SLOTW / 8 - 1 : tn;
    int W = (iw > tn * 8 ? iw : tn * 8) + 8, H = ih + 4 + 10;
    W = W > SLOTW - 4 ? SLOTW - 4 : W < 16 ? 16 : W;
    H = H > 120 ? 120 : H;
    u32 lr[14] = { [A(0)] = 0 };
    u8 *scr = (u8 *)call(ib, -510, lr); /* LockPubScreen(NULL) */
    int sw = scr ? (s16)P16(scr, SC_Width) : 640, sh = scr ? (s16)P16(scr, SC_Height) : 256;
    int x = 8 + s * SLOTW + (SLOTW - 4 - W) / 2, y = sh - H - 4;
    if (x + W > sw)
        x = sw - W;
    u32 q = 256, ct[] = { ICON_PICTURE, (u32)&q, 0 }, cr[14] = { [A(0)] = (u32)dobj, [A(1)] = (u32)ct };
    if (!isz || !call(icb, -156, cr) || q == 256)       /* IconControlA: its colour picture, for the window (23.11) */
        q = 0;
    u32 pic[3] = { (u32)(W - iw) / 2, 2, q };
    u32 wt[] = { WA_ZPICTURE, (u32)pic, WA_Left, (u32)x, WA_Top, (u32)y, WA_Width, (u32)W, WA_Height, (u32)H, WA_Borderless, 1, WA_Backdrop, 1,
                 WA_SmartRefresh, 1, WA_RMBTrap, 1, WA_IDCMP, 0, WA_PubScreen, (u32)scr, 0 };
    u32 ow[14] = { [A(0)] = 0, [A(1)] = (u32)wt };
    u8 *w = (u8 *)call(ib, -606, ow);   /* OpenWindowTagList */
    u32 ur[14] = { [A(0)] = 0, [A(1)] = (u32)scr };
    if (scr)
        call(ib, -516, ur);             /* UnlockPubScreen */
    if (q)
        FreeVec((void *)q);
    if (!w) {
        FreeVec(a);
        return 0;
    }
    P32(w, WD_UserPort) = (u32)port;    /* the shared port, then the class (the RKRM's shared-port way) */
    u32 mi[14] = { [A(0)] = (u32)w, [D(0)] = IDCMP_MOUSEBUTTONS };
    call(ib, -150, mi);                 /* ModifyIDCMP */
    a->id = id, a->ud = ud, a->port = mp, a->win = w, a->slot = (u8)s;
    icon[k] = a;
    draw(w, dobj, text, W, H);
    return (u32)a;
}

/* RemoveAppIcon(appIcon a0) (-66): its window closed (its messages not yet answered go with it) */
u32 c_RemoveAppIcon(struct appicon *a)
{
    for (int i = 0; a && i < NICON; i++)
        if (icon[i] == a) {
            icon[i] = 0;
            u32 r[14] = { [A(0)] = (u32)a->win };
            call(ib, -72, r);           /* CloseWindow */
            FreeVec(a);
            return 1;
        }
    return 0;
}
