/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's system requesters (DESIGN D57, docs/d57-zine-guest.md 13.3, 13.9): EasyRequestArgs,
 * BuildEasyRequestArgs, SysReqHandler, FreeSysRequest and AutoRequest as a small Amiga window of the runtime's own,
 * centred on its window, the body's lines and one button a choice. While one is open the guest's other windows get no
 * input (it is modal, as Intuition's). Written from the RKRM's intuition autodocs and the NDK's names and numbers. */
#include "guest.h"
#include "../../display/display.h"

#define NREQ 4
#define TMAX 600
static struct rq { u8 *w, *glist, *prev; char *text; u32 tlen; int nbut; } rq[NREQ];
extern struct gw *gx_modal;
u32 g_CreateContext(u32 *gl);
u32 g_CreateGadgetA(u32 kind, u8 *prev, const u8 *ng, const u32 *tags);
void g_FreeGadgets(u8 *g);
void g_CloseWindow(u8 *w);

struct fb { char *b; u32 n, cap; };
static void fput(void *u, zu32 c)
{
    struct fb *f = u;
    if (f->n + 1 < f->cap && c)
        f->b[f->n++] = (char)c;
}

static struct rq *rq_of(u8 *w)
{
    for (int i = 0; i < NREQ; i++)
        if (w && rq[i].w == w)
            return &rq[i];
    return 0;
}

/* the requester from its body (lines with \n) and its choices (labels with |), over window parent */
static u8 *build(u8 *parent, const char *title, const char *body, const char *choices, u32 idcmp)
{
    struct rq *r = 0;
    for (int i = 0; i < NREQ && !r; i++)
        if (!rq[i].w)
            r = &rq[i];
    if (!r)
        return 0;
    int lines = 1, cur = 0, longest = 0, nb = 1, bw = 0;
    for (const char *p = body; *p && lines < 20; p++)      /* at most 20 lines (the rest not shown) */
        if (*p == '\n') {
            lines++;
            cur = 0;
        } else if (++cur > longest)
            longest = cur;
    cur = 0;
    for (const char *p = choices; ; p++)
        if (!*p || *p == '|') {
            bw += cur * 8 + 24;
            if (!*p)
                break;
            nb++;
            cur = 0;
        } else
            cur++;
    int gap = 8, iw = longest * 8 + 32, bt = bw + gap * (nb + 1);
    if (bt > iw)
        iw = bt;
    if (iw > 600)
        iw = 600;
    int ih = lines * 9 + 16 + 14 + 8;
    int px = 0, py = 0, pw = dpy_w, ph = dpy_h;
    if (parent) {
        px = S16(parent, WD_LeftEdge), py = S16(parent, WD_TopEdge), pw = P16(parent, WD_Width), ph = P16(parent, WD_Height);
    }
    int x = px + (pw - iw - 8) / 2, y = py + (ph - ih - 14) / 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    u32 gl = 0;
    u8 *prev = (u8 *)g_CreateContext(&gl);
    if (!prev)
        return 0;
    /* the buttons along the bottom: the first at the left, the last at the right, the rest between */
    const char *p = choices;
    int bx = 4 + gap, k = 0, extra = nb > 1 ? (iw - bt) / (nb - 1) : 0;
    char *lab = (char *)gx_alloc(strlen(choices) + 1, MEMF_PUBLIC);
    if (!lab) {
        g_FreeGadgets((u8 *)gl);
        return 0;
    }
    strcpy(lab, choices);
    char *q = lab;
    while (q) {
        char *e = strchr(q, '|');
        if (e)
            *e = 0;
        int w = (int)strlen(q) * 8 + 24;
        u8 ng[30];
        memset(ng, 0, sizeof ng);
        S16(ng, 0) = (s16)(nb == 1 ? 4 + (iw - w) / 2 : bx);
        S16(ng, 2) = (s16)(11 + ih - 14 - 4);
        S16(ng, 4) = (s16)w, S16(ng, 6) = 14;
        P32(ng, 8) = (u32)q;
        P16(ng, 16) = (u16)(k + 1 == nb ? 0 : k + 1);   /* the answer: 1, 2, ... and 0 for the rightmost */
        P32(ng, 18) = 0x10;             /* PLACETEXT_IN */
        prev = (u8 *)g_CreateGadgetA(1, prev, ng, 0);
        if (!prev)
            break;
        bx += w + gap + extra;
        k++;
        q = e ? e + 1 : 0;
    }
    (void)p;
    struct gw *pg = parent ? gx_gw_of(parent) : 0;
    gx_req_scr = pg ? pg->scr : 0;      /* on the parent's custom screen (20.5) */
    u8 *dps = 0;
    if (!parent) {                      /* no window: the default public screen, which may be a custom one (21.2) */
        dps = (u8 *)g_LockPubScreen(0);
        if (dps && dps != gx_wb())
            gx_req_scr = dps;
    }
    if (!title && parent)               /* (the autodoc: no title of its own: the window's, else the system's) */
        title = (const char *)P32(parent, WD_Title);
    u8 *w = (u8 *)gx_open_internal(x, y, iw, ih, title ? title : "System Request",
                                   idcmp | IDCMP_GADGETUP | IDCMP_RAWKEY | IDCMP_CLOSEWINDOW,
                                   WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_RMBTRAP,
                                   (u8 *)gl);
    gx_req_scr = 0;
    if (dps)
        g_UnlockPubScreen(0, (u32)dps);
    if (!w) {
        g_FreeGadgets((u8 *)gl);
        zx_FreeMem((u32)lab, strlen(choices) + 1);
        return 0;
    }
    r->w = w, r->glist = (u8 *)gl, r->text = lab, r->tlen = strlen(choices) + 1, r->nbut = nb;
    r->prev = (u8 *)gx_modal;
    struct gw *g = gx_gw_of(w);
    if (g) {
        u8 *rp = gx_rp(g);
        int ly = P8(w, WD_BorderTop) + 8;
        P8(rp, RP_FgPen) = (u8)GWPEN(g, 2), P8(rp, RP_DrawMode) = 0;
        const char *s = body;
        for (int l = 0; l < lines; l++) {
            const char *e = strchr(s, '\n');
            int n = e ? (int)(e - s) : (int)strlen(s);
            if (n > (iw - 16) / 8)
                n = (iw - 16) / 8;
            c_Move(rp, 4 + 16, (u32)(ly + l * 9 + 6));
            c_Text(rp, (const u8 *)s, (u32)n);
            if (!e)
                break;
            s = e + 1;
        }
        gx_dirty(g, 0, 0, g->cw, g->ch);
        gx_modal = g;
    }
    return w;
}

static void unbuild(struct rq *r)
{
    if (gx_modal && gx_modal->w == r->w)        /* (requesters freed out of order: the newer one stays modal) */
        gx_modal = (struct gw *)r->prev;
    g_CloseWindow(r->w);
    g_FreeGadgets(r->glist);
    zx_FreeMem((u32)r->text, r->tlen);
    memset(r, 0, sizeof *r);
}

/* BuildEasyRequestArgs(window a0, easyStruct a1, idcmp d0, args a3) (-594) -> the requester's window, or 1 when it
 * could not be made (the autodoc: 1 for the "it ended at once" case is not used here: 0 on failure) */
u32 g_BuildEasyRequestArgs(u8 *parent, const u8 *es, u32 idcmp, const u8 *args)
{
    if (!es)
        return 0;
    char *t = (char *)gx_alloc(TMAX * 2, MEMF_PUBLIC | MEMF_CLEAR);
    if (!t)
        return 0;
    struct fb a = { t, 0, TMAX }, b = { t + TMAX, 0, TMAX };
    const u8 *d = args;
    const char *tf = (const char *)P32(es, 12), *gf = (const char *)P32(es, 16);
    if (tf)
        d = zl_fmt(tf, d, fput, &a);
    if (gf)
        zl_fmt(gf, d, fput, &b);
    t[a.n] = 0, t[TMAX + b.n] = 0;
    if (!b.n)
        strcpy(t + TMAX, "OK");
    u8 *w = build(parent, (const char *)P32(es, 8), t, t + TMAX, idcmp);
    zx_FreeMem((u32)t, TMAX * 2);
    return (u32)w;
}

/* SysReqHandler(window a0, idcmpPtr a1, waitInput d0) (-600): -2 no answer yet, -1 one of the program's IDCMP
 * classes came (its class at *idcmpPtr), else the answer */
s32 g_SysReqHandler(u8 *w, u32 *idcmp, u16 wait)
{
    struct rq *r = rq_of(w);
    if (!r)
        return 0;
    u8 *port = (u8 *)P32(w, WD_UserPort);
    for (;;) {
        u8 *m = (u8 *)c_GetMsg(port);
        if (!m) {
            if (!wait)
                return -2;
            c_WaitPort(port);
            continue;
        }
        u32 cls = P32(m, IM_Class), code = P16(m, IM_Code), qual = P16(m, IM_Qualifier);
        u8 *gad = (u8 *)P32(m, IM_IAddress);
        c_ReplyMsg(m);
        if (cls == IDCMP_GADGETUP && gad)
            return P16(gad, GG_ID);
        if (cls == IDCMP_CLOSEWINDOW)
            return 0;
        if (cls == IDCMP_RAWKEY && (qual & GQ_LAMIGA) && (code == 0x34 || code == 0x35))   /* Left Amiga+V, +B */
            return code == 0x34 ? (r->nbut > 1 ? 1 : 0) : 0;
        if (cls != IDCMP_GADGETUP && cls != IDCMP_RAWKEY && idcmp) {
            *idcmp = cls;
            return -1;
        }
    }
}

/* FreeSysRequest(window a0) (-372) */
void g_FreeSysRequest(u8 *w)
{
    struct rq *r = rq_of(w);
    if (r)
        unbuild(r);
}

/* EasyRequestArgs(window a0, easyStruct a1, idcmpPtr a2, args a3) (-588): the answer, -1 when it could not open */
s32 g_EasyRequestArgs(u8 *parent, const u8 *es, u32 *idcmp, const u8 *args)
{
    u8 *w = (u8 *)g_BuildEasyRequestArgs(parent, es, idcmp ? *idcmp : 0, args);
    if (!w)
        return -1;
    s32 r;
    do
        r = g_SysReqHandler(w, idcmp, 1);
    while (r == -2);
    g_FreeSysRequest(w);
    return r;
}

/* AutoRequest(window a0, body a1, posText a2, negText a3, ...) (-348): TRUE for the positive choice */
u32 g_AutoRequest(u8 *parent, const u8 *body, const u8 *pos, const u8 *neg)
{
    char *t = (char *)gx_alloc(TMAX * 2, MEMF_PUBLIC | MEMF_CLEAR);
    if (!t)
        return 0;
    u32 n = 0;
    for (const u8 *it = body; it && n < TMAX - 64; it = (const u8 *)P32(it, IT_Next)) {
        const char *s = (const char *)P32(it, IT_Text);
        if (n)
            t[n++] = '\n';
        for (; s && *s && n < TMAX - 2; s++)
            t[n++] = *s;
    }
    const char *ps = pos ? (const char *)P32(pos, IT_Text) : 0, *ns = neg ? (const char *)P32(neg, IT_Text) : 0;
    snprintf(t + TMAX, TMAX, "%s%s%s", ps ? ps : "", ps && ns ? "|" : "", ns ? ns : (ps ? "" : "OK"));
    u8 *w = build(parent, 0, t, t + TMAX, 0);
    zx_FreeMem((u32)t, TMAX * 2);
    if (!w)
        return 0;
    s32 r;
    do
        r = g_SysReqHandler(w, 0, 1);
    while (r == -2);
    g_FreeSysRequest(w);
    return ps && ns ? r == 1 : ps != 0;
}

/* DisplayAlert(number d0, string a0, height d1) (-90): the red box as a requester on the desktop. The string's lines
 * are x (a word), y (a byte), the text, 0 and a byte that says whether another follows. A recovery alert asks: TRUE for
 * the left button; a dead-end alert only tells (FALSE) */
u32 g_DisplayAlert(u32 num, const u8 *s, u16 h)
{
    char *t = (char *)gx_alloc(TMAX, MEMF_PUBLIC | MEMF_CLEAR);
    if (!t)
        return 0;
    u32 n = 0, y = 0;
    for (int more = s != 0; more && n < TMAX - 64;) {
        if (n && (s[2] >= h || ((u32)s[0] << 8 | s[1]) >= 640))
            break;                      /* below the box or right of it: QuadraComposer's list has no end (d57 29.11) */
        if (n)
            t[n++] = s[2] == y ? ' ' : '\n';
        y = s[2];
        for (s += 3; *s; s++)
            if (n < TMAX - 2)
                t[n++] = (char)*s;
        more = s[1] != 0;
        s += 2;
    }
    int dead = (num & 0x80000000u) != 0;
    u8 *w = build(0, G.name, t, dead ? "OK" : "Continue|Cancel", 0);
    zx_FreeMem((u32)t, TMAX);
    if (!w)
        return 0;
    s32 r;
    do
        r = g_SysReqHandler(w, 0, 1);
    while (r == -2);
    g_FreeSysRequest(w);
    return !dead && r == 1;
}

/* ---- the program's own requesters (22, 23.28): InitRequester (-138), Request (-240), EndRequest (-120). A Requester
 * (112 bytes) on a window takes the window's input away until EndRequest. One with a size is shown as a window without a
 * border over its window (gx_req_open); programs use an empty one to hold a window still while they work. One with
 * gadgets that cannot be shown is refused (FALSE): a window that waits for a click on something not shown would hang. */
#define WFLG_INREQUEST 0x4000
void g_InitRequester(u8 *r)
{
    if (r)
        zmemset(r, 0, RQ_SIZE);
}
u32 g_Request(u8 *r, u8 *w)
{
    struct gw *g = gx_gw_of(w);
    if (!r || !g || g->parent)
        return 0;
    if (P16(r, RQ_Flags) & REQACTIVE)
        return 1;
    gx_gad_end(g);
    if (S16(r, RQ_Width) > 0 && S16(r, RQ_Height) > 0 ? !gx_req_open(r, g) && P32(r, RQ_ReqGadget) : P32(r, RQ_ReqGadget) != 0)
        return 0;
    P32(r, 0) = P32(w, WD_FirstRequest);        /* OlderRequest */
    P32(w, WD_FirstRequest) = (u32)r;
    P16(w, WD_ReqCount)++;
    P16(r, RQ_Flags) |= REQACTIVE;
    P32(r, RQ_RWindow) = (u32)w;
    P32(w, WD_Flags) |= WFLG_INREQUEST;
    gx_post(g, 0x80, 0, 0, 0);                  /* IDCMP_REQSET */
    return 1;
}
void g_EndRequest(u8 *r, u8 *w)
{
    struct gw *g = gx_gw_of(w);
    if (!r || !g)
        return;
    for (u32 *p = &P32(w, WD_FirstRequest); *p; p = (u32 *)*p)
        if (*p == (u32)r) {
            *p = P32(r, 0);
            P16(w, WD_ReqCount)--;
            struct gw *c = gx_req_find(g, r);
            if (c)
                gx_req_close(c);
            P16(r, RQ_Flags) &= (u16)~REQACTIVE;
            if (!P32(w, WD_FirstRequest))
                P32(w, WD_Flags) &= ~WFLG_INREQUEST;
            gx_post(g, 0x1000, 0, 0, 0);        /* IDCMP_REQCLEAR */
            return;
        }
}
