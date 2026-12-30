/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's input.device (DESIGN D57, docs/d57-zine-guest.md 22.10): input handlers (IND_ADDHANDLER) and events
 * written back (IND_WRITEEVENT). A guest sees only what the desktop gives its own windows, so a handler gets the keys,
 * buttons and pointer moves of those, in the handlers' order and before Intuition's work (gintui.c's event() asks
 * here first); a handler that returns no event keeps it from the window. Written from the RKRM Devices ("Input Device")
 * and the NDK's names and numbers (devices/input.h, inputevent.h); never from AmigaOS code. */
#include "guest.h"
#include "../../display/proto.h"

#define IO_Command 28
#define IO_Flags 30
#define IO_Error 31
#define IO_Length 36
#define IO_Data 40
#define IND_ADDHANDLER 9
#define IND_REMHANDLER 10
#define IND_WRITEEVENT 11
struct ie { u32 next; u8 cls, sub; u16 code, qual; s16 x, y; u32 secs, micros; };
u32 zk_convert(u16 code, u16 q, u8 *b);         /* bkeys.c */

static struct zlist hands;
u8 *gx_inputdev;                        /* its base, 0 until a program opens it */
static u16 qual;

/* the character a changed key gives the window (Latin-1 as UTF-8) */
static void key_char(struct dpyev *e)
{
    u8 b[4];
    e->ch[0] = e->ch[1] = e->ch[2] = e->ch[3] = 0;
    if (e->code & 0x80)
        return;
    u32 n = gx_key_seen(e->code, e->qual, b);
    if (!n)
        n = zk_convert(e->code, e->qual, b);
    if (n == 1 && b[0] < 0x80)
        e->ch[0] = b[0];
    else if (n == 1)
        e->ch[0] = (u8)(0xC0 | b[0] >> 6), e->ch[1] = (u8)(0x80 | (b[0] & 0x3F));
}
static const struct ie *through(struct ie *e)
{
    u32 l = (u32)e;
    for (struct znode *h = hands.head, *n; l && (n = h->succ); h = n)
        l = gx_libcall(P32(h, 18), (u32)G.exec, 0, l, 0, P32(h, 14));   /* is_Code(events a0, is_Data a1) */
    return (const struct ie *)l;
}
/* IECLASS_TIMER, ten a second (23.20): programs time by them, and some wait in a loop for a handler's first call */
s32 gx_input_tick(u32 now)
{
    static u32 next;
    if (!hands.head->succ)
        return -1;
    if ((s32)(now - next) >= 0 || (s32)(next - now) > 10) {
        struct ie ie = { .cls = 6, .qual = qual };
        next = now + 10;
        gx_systime(&ie.secs);
        through(&ie);
    }
    return (s32)(next - now);
}
/* keyboard.device (23.28): the matrix (KBD_READMATRIX 10) and the events (KBD_READEVENT 9) of the keys the program's own windows
 * get; a key held as the window loses the focus counts as up. The reset handlers (11-13) are taken and never called */
u8 *gx_kbddev;
static u8 *kread;
/* the base as Blitz Basic uses it (RawStatus, Inkey$; d29 16.30): the ring's last read at 112, next written at 114, 32 of
 * code.w qualifier.w at 116; the keys held at 310 */
#define KRING(o) (*(u16 *)(gx_kbddev + (o)))
#define kmat (gx_kbddev + 310)
#define KMATN 16u
#define IO_Actual 32
static void kbd_done(u8 *io, s32 err)
{
    P8(io, IO_Error) = (u8)err;
    if (!(P8(io, IO_Flags) & 1))
        c_ReplyMsg(io);
}
static void kbd_key(u32 code)
{
    u8 b = (u8)(1 << (code & 7)), *m = &kmat[code >> 3 & 15];
    *m = code & 0x80 ? *m & ~b : *m | b;
    u16 t = KRING(114) & 124;           /* a full ring loses its oldest key */
    KRING(116 + t) = (u16)code;
    KRING(118 + t) = qual & 0xFF;
    KRING(114) = t = (t + 4) & 124;
    if (t == (KRING(112) & 124))
        KRING(112) = (t + 4) & 124;
    if (!kread)
        return;
    u8 *io = kread;
    struct ie *ie = (struct ie *)P32(io, IO_Data);
    kread = 0;
    *ie = (struct ie){ .cls = 1, .code = (u16)code, .qual = qual };
    gx_systime(&ie->secs);
    P32(io, IO_Actual) = sizeof *ie;
    kbd_done(io, 0);
}
void g_KbdBeginIO(u8 *io)
{
    u8 *d = (u8 *)P32(io, IO_Data);
    u32 cmd = P16(io, IO_Command), n = P32(io, IO_Length);
    s32 err = 0;
    P8(io, 8) = NT_MESSAGE;
    if (cmd == 9) {
        if (d && n >= sizeof(struct ie) && !kread) {
            P8(io, IO_Flags) &= (u8)~1;
            kread = io;
            return;
        }
        err = -4;                       /* IOERR_BADLENGTH */
    } else if (cmd == 10) {
        n = n > KMATN ? KMATN : n;
        if (d)
            memcpy(d, kmat, n);
        P32(io, IO_Actual) = d ? n : 0;
    } else if (!cmd || cmd > 13 || cmd == 2 || cmd == 3)
        err = -3;                       /* IOERR_NOCMD */
    kbd_done(io, err);
}
void g_KbdAbortIO(u8 *io)
{
    if (io && io == kread) {
        kread = 0;
        kbd_done(io, -2);               /* IOERR_ABORTED */
    }
}
/* a window's event through the handlers: 0 when one kept it, else 1 (e changed as they changed it) */
int gx_input(struct dpyev *e)
{
    static s16 lx, ly;
    int key = e->type == EV_KEY, move = e->type == EV_MOTION;
    if (key || e->type == EV_BUTTON || move)
        qual = e->qual;
    else {
        if (e->type == EV_FOCUS && !e->arg)
            memset(kmat, 0, KMATN);
        return 1;
    }
    if (key)
        kbd_key(e->code);
    if (!hands.head || !hands.head->succ)
        return 1;
    struct ie ie = { .cls = key ? 1 : 2, .code = key ? e->code : move ? 0xFF : (u16)(0x67 + (e->code & 0x7F)) | (e->code & 0x80),
                     .qual = (u16)(e->qual | (key ? 0 : 0x8000)) };     /* RAWKEY, RAWMOUSE (relative) */
    if (move)
        ie.x = (s16)(e->x - lx), ie.y = (s16)(e->y - ly);
    if (!key)
        lx = e->x, ly = e->y;
    gx_systime(&ie.secs);
    int was = gx_ints_hold(1);          /* (no timer event in the middle of a handler) */
    const struct ie *r = through(&ie);
    gx_ints_hold(was);
    while (r && r->cls != ie.cls)       /* (an event of another kind put before it, or this one made nothing) */
        r = (const struct ie *)r->next;
    if (!r)
        return 0;
    if (key && (r->code != e->code || (u16)r->qual != e->qual)) {
        e->code = (u8)r->code, e->qual = r->qual;
        key_char(e);
    }
    return 1;
}
/* IND_WRITEEVENT: a key or a button for the active window, as if it had been pressed */
static void write_event(const struct ie *i)
{
    u8 *w = (u8 *)P32(G.intui, IB_ActiveWindow);
    struct gw *g = w ? gx_gw_of(w) : 0;
    if (!g || (i->cls != 1 && i->cls != 2))
        return;
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.win = (u16)g->id, e.qual = i->qual & 0x7FFF, e.x = S16(w, WD_MouseX), e.y = S16(w, WD_MouseY);
    if (i->cls == 1) {
        e.type = EV_KEY, e.code = (u8)i->code;
        key_char(&e);
    } else {
        u32 b = (i->code & 0x7F) - 0x67;
        if (b < 1 || b > 3)
            return;                     /* (a move: the pointer is the user's) */
        e.type = EV_BUTTON, e.code = (u8)(b | (i->code & 0x80));
    }
    gx_event(&e);
}
void g_InputBeginIO(u8 *io)
{
    struct znode *n = (struct znode *)P32(io, IO_Data);
    s32 err = 0;
    P8(io, IO_Error) = 0;
    switch (P16(io, IO_Command)) {
    case IND_ADDHANDLER:
        if (n && P32(n, 18)) {
            int was = gx_ints_hold(1);
            c_Enqueue(&hands, n);
            gx_ints_hold(was);
            gx_clock_go();
        } else
            err = -5;                   /* IOERR_BADADDRESS */
        break;
    case IND_REMHANDLER:
        for (struct znode *h = hands.head; h->succ; h = h->succ)
            if (h == n) {
                int was = gx_ints_hold(1);
                c_Remove(n);
                gx_ints_hold(was);
                break;
            }
        break;
    case IND_WRITEEVENT:
        if (n)
            write_event((const struct ie *)n);
        break;
    case 12: case 13: case 14: case 15: case 16: case 1: case 4: case 5: case 6: case 7: case 8:
        break;                          /* the repeat's times, the mouse's port and kind: the desktop's settings stay */
    default:
        err = -3;                       /* IOERR_NOCMD */
    }
    P8(io, IO_Error) = (u8)err;
    if (!(P8(io, IO_Flags) & 1))
        c_ReplyMsg(io);
}
u32 g_PeekQualifier(void) { return qual; }
/* the device's base, made at the first OpenDevice: BeginIO -30, AbortIO -36 (nothing ever waits), PeekQualifier -42 */
u8 *gx_input_dev(void)
{
    extern void gs_InputBeginIO(void), gs_PeekQualifier(void), gs_lnop(void);
    static const u16 lv[] = { 30, 36, 42 };
    static void (*const fn[])(void) = { gs_InputBeginIO, gs_lnop, gs_PeekQualifier };
    if (!gx_inputdev) {
        hands.head = (struct znode *)&hands.tail, hands.tail = 0, hands.tailpred = (struct znode *)&hands.head;
        gx_inputdev = gx_base_new("input.device", NT_DEVICE, 10, 64, lv, fn, 3);
    }
    return gx_inputdev;
}
