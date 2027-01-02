/* SPDX-License-Identifier: GPL-2.0-only */
/* ZINE's input for programs (docs/d29-zine.md 16.17): the keyboard (CIA-A's serial port, its byte taken and the
 * handshake given in blob.c's level 2 interrupt) and the mouse and joystick ports (JOY0DAT/JOY1DAT, CIA-A's fire
 * bits, POTINP's right buttons) made into InputEvents at the vertical blank, and given as AmigaOS gives them: to the
 * program's input handlers (input.device IND_ADDHANDLER, highest priority first), then as intuition does to the
 * active window (IDCMP RAWKEY, VANILLAKEY, MOUSEBUTTONS, MOUSEMOVE, MENUPICK, INTUITICKS; its MouseX/MouseY) and to
 * console.device's reads (the keys as characters, the USA keymap), and to keyboard.device and gameport.device reads.
 * Also RawKeyConvert, input.device's PeekQualifier and keymap.library's MapRawKey.
 *
 * Nothing runs while nobody listens (zi_live 0: no handler, window, console unit, keyboard or gameport user): the
 * keyboard's byte is dropped as before and the vertical blank tests one byte. A program that takes the keyboard
 * itself (its own level 2 vector, a ciaa.resource ICR handler for the serial port, the interrupt switched off) never
 * reaches this code. The interrupt only puts the key code in a ring; the events are made and given at the vertical
 * blank (as input.device's task would, at once).
 *
 * Written from the RKRM (Devices: input, console, keyboard, gameport; Libraries: intuition's IDCMP, keymap), the
 * Hardware Reference Manual (the keyboard, the controller ports) and the NDK 3.2's include files for names and
 * numbers; never from AmigaOS code. */
#include "blob.h"

/* devices/inputevent.h */
#define IECLASS_RAWKEY 1
#define IECLASS_RAWMOUSE 2
#define IECLASS_TIMER 6
#define IECODE_UP 0x80
#define IECODE_LBUTTON 0x68
#define IECODE_RBUTTON 0x69
#define IECODE_NOBUTTON 0xFF
#define IEQ_SHIFT 0x0003
#define IEQ_CAPS 0x0004
#define IEQ_CONTROL 0x0008
#define IEQ_ALT 0x0030
#define IEQ_NUMPAD 0x0100
#define IEQ_RBUTTON 0x2000
#define IEQ_LBUTTON 0x4000
#define IEQ_RELATIVE 0x8000
/* intuition/intuition.h */
#define IDCMP_MOUSEBUTTONS 0x00000008u
#define IDCMP_MOUSEMOVE 0x00000010u
#define IDCMP_MENUPICK 0x00000100u
#define IDCMP_RAWKEY 0x00000400u
#define IDCMP_ACTIVEWINDOW 0x00040000u
#define IDCMP_INACTIVEWINDOW 0x00080000u
#define IDCMP_DELTAMOVE 0x00100000u
#define IDCMP_VANILLAKEY 0x00200000u
#define IDCMP_INTUITICKS 0x00400000u
#define WFLG_REPORTMOUSE 0x00000200u
#define WFLG_WINDOWACTIVE 0x00002000u
#define WFLG_RMBTRAP 0x00010000u
#define MENUNULL 0xFFFF
/* Window: LeftEdge 4, TopEdge 6, MouseY 12, MouseX 14, Flags 24, WScreen 46, IDCMPFlags 82, UserPort 86, GZZMouseX
 * 108, GZZMouseY 110; Screen: Width 12, Height 14, MouseY 16, MouseX 18; IntuitionBase: amigaofs.h */
#define W16(w, o) (*(s16 *)((w) + (o)))
#define W32(w, o) (*(u32 *)((w) + (o)))
/* IOStdReq: io_Unit 24, io_Command 28, io_Flags 30, io_Error 31, io_Actual 32, io_Length 36, io_Data 40 */
#define IO_CMD(io) (*(u16 *)((io) + 28))
#define IO_ACT(io) (*(u32 *)((io) + 32))
#define IO_LEN(io) (*(u32 *)((io) + 36))
#define IO_DATA(io) (*(u8 **)((io) + 40))
#define IOERR_NOCMD (-3)
#define IOERR_ABORTED (-2)

struct ie { u32 next; u8 cls, sub; u16 code, qual; s16 x, y; u32 secs, micros; };
_Static_assert(sizeof(struct ie) == 22, "InputEvent");

u8 zi_live;                             /* someone listens (zb_irq tests it) */
static volatile u8 kring[32], kin, kout;    /* raw key codes from the keyboard interrupt */
static u16 qual;                        /* the qualifiers held (keys and buttons) */
/* keyboard.device's base as programs use it past the documented calls (Blitz Basic's RawStatus and Inkey$, 16.30): at 112 the
 * offset last read and at 114 the one written next in the ring at 116 (32 of code.w, qualifier.w), at 310 the keys held */
#define KRING(o) (*(u16 *)(zb_kbd_base + (o)))
#define matrix ((u8 *)zb_kbd_base + 310)    /* the keys held (KBD_READMATRIX) */
extern u32 zb_kbd_base;
static u8 prevk[4];                     /* the last two key-downs and their qualifiers (dead keys, IAddress) */
static struct zlist handlers;           /* IND_ADDHANDLER's Interrupts, highest priority first */
#define NWIN 8
static u8 *wins[NWIN];                  /* the open windows, the active one last */
static u8 nwin, ncon, nkbd, ngp, nll;    /* nll: lowlevel.library is open (its GetKey wants the keys) */
static u8 joy[2], mready;               /* port 0's last counters (the pointer) */
static u8 *pool;                        /* the IntuiMessages (IDCMP), allocated with the first window */
#define NMSG 32
#define MSGSIZE 60                      /* IntuiMessage 52, eim_TabletData 4, the dead-key bytes IAddress points to */
#define DOSTRUE ((u32)-1)
void c_Delay(u32 ticks);                /* blibs.c */

static void update(void);
static void idcmp(u8 *w, u32 cls, u16 code, u16 q, int once, u32 ia);
struct ztui zb_tt = { .update = update, .spr0 = zg_spr0, .shown = &Z.shown, .sprfm = &zg_sprfm, .on = &zt_on, .chips = &Z.aga,
                      .activate = zi_activate, .idcmp = idcmp, .key = zk_convert, .wins = wins, .nwin = &nwin, .stk = &Z.stack_top };
#define px zb_tt.x                      /* the pointer on the active window's screen */
#define py zb_tt.y
#define frames zb_tt.n
static void update(void)
{
    zi_live = handlers.head->succ || nwin || ncon || nkbd || ngp || nll || zb_tt.hook;
}

/* from blob.c's level 2 interrupt, the handshake given: the code into the ring (the HRM: inverted, rotated right).
 * The keyboard's own codes (0x78 reset warning, 0xF9-0xFE) are not keys. */
void zi_key(u8 sdr)
{
    u8 c = (u8)~sdr;
    c = (u8)(c >> 1 | c << 7);
    if (c == 0x78 || c >= 0xF9)
        return;
    u8 k = c & 0x7F, b = (u8)(1 << (k & 7));
    if (c & IECODE_UP)
        matrix[k >> 3] &= (u8)~b;
    else
        matrix[k >> 3] |= b;
    if (zb_td_base && matrix[12] & 0xC0 && c >= 0x50 && c <= 0x59) {
        zb_td_key(c - 0x50 + (matrix[12] & 3 ? 10 : 0));    /* Amiga+F1 to F10 (with Shift disk 11 to 20): a disk into
                                         * DF0: (d138 9.6), not the program's key */
        return;
    }
    u16 t = KRING(114) & 124;           /* the ring, whoever listens: a full one loses its oldest key */
    KRING(116 + t) = c;
    KRING(118 + t) = (u16)(matrix[12]); /* (0x60-0x67 held: the qualifier keys' bits in IEQUALIFIER's order) */
    KRING(114) = t = (t + 4) & 124;
    if (t == (KRING(112) & 124))
        KRING(112) = (t + 4) & 124;
    if (!zi_live)
        return;
    u8 n = (u8)((kin + 1) & 31);
    if (n != kout) {
        kring[kin] = c;
        kin = n;
    }
}

/* the USA keymap, RawKeyConvert, MapRawKey and MapANSI: bkeys.c (shared with the guest runtime, D57 14.5) */

u32 c_PeekQualifier(void) { return qual; }

/* WaitForChar(fh d1, microseconds d2) (-204): the console's input is empty (Read says its end at once), but a key pressed
 * since the last call ends the wait with yes: programs that run until a key is pressed ask so (mod.not, d29 16.37) */
u32 c_WaitForChar(u32 fh, u32 usec)
{
    static u16 seen;
    if (fh != Z.in_fh && fh != Z.out_fh)
        return DOSTRUE;                 /* a file: a read does not wait */
    for (u32 left = usec / 20000 + (usec % 20000 != 0);; left--) {
        while (seen != (KRING(114) & 124)) {
            u16 c = KRING(116 + seen);
            seen = (seen + 4) & 124;
            if (c < 0x60)               /* a key down, no qualifier */
                return DOSTRUE;
        }
        if (!left)
            return 0;
        c_Delay(1);
    }
}

/* ---- the windows (intuition: blibs.c's OpenWindow and CloseWindow tell us); the active one is the last opened or
 * the one ActivateWindow names ---- */
static u8 *active(void) { return nwin ? wins[nwin - 1] : 0; }
static u8 *told, *seen;                 /* the window told that it is active; the active one a frame ago (16.56) */

static void set_active(u8 *w, int on)
{
    if (on)
        W32(w, 24) |= WFLG_WINDOWACTIVE;
    else
        W32(w, 24) &= ~WFLG_WINDOWACTIVE;
    u8 *ib = (u8 *)Z.lib[3];
    W32(ib, ZO_IntuitionBase_ActiveWindow) = on ? (u32)w : 0;
    W32(ib, ZO_IntuitionBase_ActiveScreen) = on ? W32(w, 46) : 0;
}

void zi_activate(u8 *w)
{
    u16 s = zt_dis();
    int i = 0;
    while (i < nwin && wins[i] != w)
        i++;
    if (i < nwin) {
        if (active())
            set_active(active(), 0);
        for (; i + 1 < nwin; i++)
            wins[i] = wins[i + 1];
        wins[nwin - 1] = w;
        set_active(w, 1);
    }
    zt_en(s);
}

void zi_win_open(u8 *w)
{
    if (!pool) {
        pool = (u8 *)zx_AllocMem(NMSG * MSGSIZE, MEMF_PUBLIC | MEMF_CLEAR);
        for (int i = 0; pool && i < NMSG; i++)
            pool[i * MSGSIZE + 8] = 6;  /* NT_FREEMSG */
    }
    u16 s = zt_dis();
    if (nwin == NWIN) {                 /* the oldest one no longer gets input */
        for (int i = 0; i + 1 < NWIN; i++)
            wins[i] = wins[i + 1];
        nwin--;
    }
    if (active())
        set_active(active(), 0);
    wins[nwin++] = w;
    set_active(w, 1);
    u8 *scr = (u8 *)W32(w, 46);
    if (!mready) {                      /* the pointer starts in the middle */
        px = (s16)(scr ? W16(scr, 12) / 2 : 160);
        py = (s16)(scr ? W16(scr, 14) / 2 : 100);
    }
    update();
    zt_en(s);
}

int zi_win_on(u32 scr)
{
    for (int i = 0; i < nwin; i++)
        if (W32(wins[i], 46) == scr)
            return 1;
    return 0;
}

void zi_win_close(u8 *w)
{
    u16 s = zt_dis();
    int i = 0;
    while (i < nwin && wins[i] != w)
        i++;
    if (i < nwin) {
        int was = i == nwin - 1;
        set_active(w, 0);
        if (told == w)
            told = 0;
        for (; i + 1 < nwin; i++)
            wins[i] = wins[i + 1];
        nwin--;
        if (was && active())
            set_active(active(), 1);
    }
    for (int k = 0; pool && k < NMSG; k++)  /* its messages not replied: free again */
        if (W32(pool + k * MSGSIZE, 44) == (u32)w)
            pool[k * MSGSIZE + 8] = 6, W32(pool + k * MSGSIZE, 44) = 0;
    update();
    zt_en(s);
}

/* an IntuiMessage to the window's port when it asks for the class; once: at most one not yet replied (MOUSEMOVE,
 * INTUITICKS, as intuition does); ia: its IAddress, 0 the previous keys. (From the interrupt, and from tintui.library in the
 * program's own call: 16.73) */
static void idcmp(u8 *w, u32 cls, u16 code, u16 q, int once, u32 ia)
{
    u8 *port = (u8 *)W32(w, 86);
    if (!(W32(w, 82) & cls) || !port || !pool)
        return;
    u8 *m = 0;
    u16 s = zt_dis();
    for (int k = 0; k < NMSG; k++) {
        u8 *p = pool + k * MSGSIZE;
        if (p[8] == 6) {
            if (!m)
                m = p;
        } else if (once && W32(p, 20) == cls && W32(p, 44) == (u32)w) {
            m = 0;
            break;
        }
    }
    if (m)
        zmemset(m, 0, MSGSIZE);         /* (taken) */
    zt_en(s);
    if (!m)
        return;                         /* the program replies none: the event is dropped */
    *(u16 *)(m + 18) = 52;              /* mn_Length */
    W32(m, 20) = cls;
    *(u16 *)(m + 24) = code;
    *(u16 *)(m + 26) = q;
    for (int i = 0; i < 4; i++)
        m[56 + i] = prevk[i];
    W32(m, 28) = ia ? ia : (u32)(m + 56);       /* IAddress: the previous keys (RAWKEY), as MapRawKey's ie_EventAddress */
    if (cls == IDCMP_MOUSEMOVE && (W32(w, 82) & IDCMP_DELTAMOVE)) {
        W16(m, 32) = 0, W16(m, 34) = 0;
    } else {
        W16(m, 32) = W16(w, 14);
        W16(m, 34) = W16(w, 12);
    }
    c_GetSysTime((u32 *)(m + 36));
    W32(m, 44) = (u32)w;
    zb_port_put(port, (struct znode *)m, 5);
}

/* ---- console.device's reads (blibload.c keeps them), keyboard.device and gameport.device ---- */
void zb_con_input(const u8 *s, u32 n);

#define KQ 16
static struct ie kq[KQ];                /* keyboard.device's events not yet read */
static u8 kqin, kqout;
static u8 *kread;                       /* a KBD_READEVENT in progress */

struct gp { u8 *read; s8 ctype; u16 keys, timeout, xd, yd; s16 dx, dy; u16 waited; u8 last, lx, ly; };
static struct gp gp[2];

static void finish(u8 *io, s8 err)
{
    io[31] = (u8)err;
    zb_io_done(io);
}

static void kbd_give(void)
{
    if (!kread || kqin == kqout)
        return;
    u8 *io = kread;
    u32 n = 0, max = IO_LEN(io) / 22;
    u8 *d = IO_DATA(io);
    if (max > KQ || !c_TypeOfMem((u32)d + 22 * max - 1))
        max = 1;                        /* the first one only (its 22 bytes were checked) */
    while (n < max && kqin != kqout) {
        zmemcpy(d + 22 * n, &kq[kqout], 22);
        if (n)
            W32(d + 22 * (n - 1), 0) = (u32)(d + 22 * n);
        W32(d + 22 * n, 0) = 0;
        kqout = (u8)((kqout + 1) % KQ);
        n++;
    }
    IO_ACT(io) = 22 * n;
    kread = 0;
    finish(io, 0);
}

/* ---- the events of one vertical blank ---- */
#define NEV 24
static struct ie ev[NEV];
static u32 nev;

static struct ie *newev(u8 cls, u16 code, u16 q, s16 x, s16 y)
{
    if (nev == NEV)
        return 0;
    struct ie *e = &ev[nev++];
    e->next = 0;
    e->cls = cls, e->sub = 0, e->code = code, e->qual = q, e->x = x, e->y = y;
    c_GetSysTime(&e->secs);
    if (nev > 1)
        ev[nev - 2].next = (u32)e;
    return e;
}

/* the controller in port p: x and y counters (JOYxDAT), the left/fire button (CIA-A PRA bits 6 and 7), the right
 * one (POTINP bits 10 and 14, low when pressed) */
static u16 joydat(int p) { return CUSTOM(p ? 0x00C : 0x00A); }
static int lbutton(int p) { return !(CIAA(CIA_PRA) & (p ? 0x80 : 0x40)); }
static int rbutton(int p) { return !(CUSTOM(0x016) & (p ? 0x4000 : 0x0400)); }

static u8 llkey = 0xFF;                 /* lowlevel's GetKey: the last key down still held, 0xFF none */
static void ll_kbints(void);
static void key(u8 c)
{
    u8 k = c & 0x7F;
    if (!(c & IECODE_UP))
        llkey = k;
    else if (k == llkey)
        llkey = 0xFF;
    if (k >= 0x60 && k <= 0x67) {       /* the qualifier keys: Shift, Caps Lock, Ctrl, Alt, Amiga */
        static const u16 qb[8] = { 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80 };
        if (c & IECODE_UP)
            qual &= (u16)~qb[k - 0x60];
        else
            qual |= qb[k - 0x60];
    }
    u16 q = qual & 0xFF;
    if (k == 0x0F || k == 0x1D || k == 0x1E || k == 0x1F || (k >= 0x2D && k <= 0x2F) ||
        (k >= 0x3C && k <= 0x3F) || k == 0x43 || k == 0x4A || (k >= 0x5A && k <= 0x5E))
        q |= IEQ_NUMPAD;
    q |= qual & (IEQ_LBUTTON | IEQ_RBUTTON);
    struct ie *e = newev(IECLASS_RAWKEY, c, q, 0, 0);
    if (e) {
        e->x = (s16)(prevk[0] << 8 | prevk[1]);
        e->y = (s16)(prevk[2] << 8 | prevk[3]);
    }
    if (!(c & IECODE_UP)) {
        prevk[2] = prevk[0], prevk[3] = prevk[1];
        prevk[0] = c, prevk[1] = (u8)q;
    }
    if (nkbd && e) {                    /* keyboard.device's own queue */
        u8 n = (u8)((kqin + 1) % KQ);
        if (n != kqout) {
            kq[kqin] = *e;
            kq[kqin].next = 0;
            kqin = n;
        }
    }
}

static void mouse(void)
{
    u16 d = joydat(0);
    u8 x = (u8)d, y = (u8)(d >> 8);
    s16 dx = (s16)(s8)(u8)(x - joy[0]), dy = (s16)(s8)(u8)(y - joy[1]);
    if (!mready)
        dx = dy = 0, mready = 1;
    joy[0] = x, joy[1] = y;
    int l = lbutton(0), r = rbutton(0);
    u16 q = (qual & 0xFF) | IEQ_RELATIVE;
    if (dx || dy)
        newev(IECLASS_RAWMOUSE, IECODE_NOBUTTON, q | (qual & (IEQ_LBUTTON | IEQ_RBUTTON)), dx, dy);
    if (l != !!(qual & IEQ_LBUTTON)) {
        qual ^= IEQ_LBUTTON;
        newev(IECLASS_RAWMOUSE, (u16)(IECODE_LBUTTON | (l ? 0 : IECODE_UP)), q | (qual & 0x6000), 0, 0);
    }
    if (r != !!(qual & IEQ_RBUTTON)) {
        qual ^= IEQ_RBUTTON;
        newev(IECLASS_RAWMOUSE, (u16)(IECODE_RBUTTON | (r ? 0 : IECODE_UP)), q | (qual & 0x6000), 0, 0);
    }
}

/* intuition's part: the events to the active window and the console */
static void intuition(u32 chain)
{
    u8 *w = active();
    u8 *scr = w ? (u8 *)W32(w, 46) : 0;
    s16 sw = scr ? W16(scr, 12) : 320, sh = scr ? W16(scr, 14) : 200;
    if (w != told && w == seen) {       /* not in the frame it opened in: many ask for their messages just after */
        if (told)
            idcmp(told, IDCMP_INACTIVEWINDOW, 0, qual, 0, 0);
        if (w)
            idcmp(w, IDCMP_ACTIVEWINDOW, 0, qual, 0, 0);
        told = w;
    }
    seen = w;
    int n = 0;
    for (u32 p = chain; p && n < 64; p = ((struct ie *)p)->next, n++) {
        if ((p & 1) || !c_TypeOfMem(p))
            break;                      /* a handler's chain that is not memory: the rest dropped */
        const struct ie *e = (const struct ie *)p;
        if (e->cls == IECLASS_RAWKEY) {
            u8 b[4];
            u32 k = zk_convert(e->code, e->qual, b);
            if (ncon && k)
                zb_con_input(b, k);
            if (w && !(zb_tt.ev && zb_tt.ev(e))) {
                if (k == 1 && (W32(w, 82) & IDCMP_VANILLAKEY))
                    idcmp(w, IDCMP_VANILLAKEY, b[0], e->qual, 0, 0);
                else
                    idcmp(w, IDCMP_RAWKEY, e->code, e->qual, 0, 0);
            }
        } else if (e->cls == IECLASS_RAWMOUSE) {
            if (zb_tt.ev) {             /* (a press makes the window under the pointer the active one: 16.73) */
                u32 took = zb_tt.ev(e);
                w = active();
                if (took)
                    continue;
            }
            if (e->x || e->y) {
                px = (s16)(px + e->x), py = (s16)(py + e->y);
                px = px < 0 ? 0 : px >= sw ? (s16)(sw - 1) : px;
                py = py < 0 ? 0 : py >= sh ? (s16)(sh - 1) : py;
                if (w) {
                    W16(w, 14) = (s16)(px - W16(w, 4)), W16(w, 12) = (s16)(py - W16(w, 6));
                    if (W32(w, 24) & WFLG_REPORTMOUSE)
                        idcmp(w, IDCMP_MOUSEMOVE, 0, e->qual, 1, 0);
                }
            }
            u16 c = e->code & 0x7F;
            if (w && c == IECODE_LBUTTON)
                idcmp(w, IDCMP_MOUSEBUTTONS, e->code, e->qual, 0, 0);
            else if (w && c == IECODE_RBUTTON) {
                if (W32(w, 24) & WFLG_RMBTRAP)
                    idcmp(w, IDCMP_MOUSEBUTTONS, e->code, e->qual, 0, 0);
                else if (e->code & IECODE_UP)
                    idcmp(w, IDCMP_MENUPICK, MENUNULL, e->qual, 0, 0);     /* no menus drawn: nothing chosen */
            }
        }
    }
    if (w) {
        W16(w, 14) = (s16)(px - W16(w, 4)), W16(w, 12) = (s16)(py - W16(w, 6));
        W16(w, 108) = (s16)(W16(w, 14) - w[54]), W16(w, 110) = (s16)(W16(w, 12) - w[55]);      /* (inside its borders) */
        if (scr)
            W16(scr, 18) = px, W16(scr, 16) = py;
        u8 *ib = (u8 *)Z.lib[3];
        W16(ib, ZO_IntuitionBase_MouseX) = px, W16(ib, ZO_IntuitionBase_MouseY) = py;
        if (frames % 5 == 0)            /* about ten a second */
            idcmp(w, IDCMP_INTUITICKS, 0, qual, 1, 0);
    }
}

/* the chain through the program's handlers of one side of intuition's priority (50) */
static u32 handle(u32 chain, int high)
{
    for (struct znode *n = handlers.head; n->succ && chain; n = n->succ)
        if ((n->pri > 50) == high)
            chain = zb_libcall(((struct zint *)n)->code, zb_inp_base, 0, chain, 0, ((struct zint *)n)->data);
    return chain;
}

/* (a question up (16.73) gets them first: a program's handler may keep everything to itself) */
static void dispatch(u32 chain)
{
    u32 asks = zb_tt.hook ? zb_tt.hook(chain) : 0;
    chain = handle(chain, 1);
    if (!asks)
        intuition(chain);
    handle(chain, 0);
}

/* gameport.device: a unit's controller read, an event when its trigger is met */
static void gameport(int u)
{
    struct gp *g = &gp[u];
    if (!g->ctype)
        return;
    u16 d = joydat(u);
    u8 b = (u8)lbutton(u);
    s16 dx, dy;
    if (g->ctype == 3) {                /* GPCT_ABSJOYSTICK: the directions as -1, 0, 1 */
        dx = (s16)((d & 2) ? 1 : (d & 0x200) ? -1 : 0);
        dy = (s16)(((d >> 1) ^ d) & 1 ? 1 : ((d >> 9) ^ (d >> 8)) & 1 ? -1 : 0);
    } else {                            /* the mouse (and the relative joystick, counted the same) */
        u8 x = (u8)d, y = (u8)(d >> 8);
        dx = (s16)(s8)(u8)(x - g->lx), dy = (s16)(s8)(u8)(y - g->ly);
        g->lx = x, g->ly = y;
    }
    u8 *io = g->read;
    if (g->ctype == 3) {
        int moved = dx != g->dx || dy != g->dy;
        g->dx = dx, g->dy = dy;
        if (!moved && b == g->last && !(g->timeout && ++g->waited >= g->timeout))
            return;
    } else {
        g->dx = (s16)(g->dx + dx), g->dy = (s16)(g->dy + dy);
        u16 ax = (u16)(g->dx < 0 ? -g->dx : g->dx), ay = (u16)(g->dy < 0 ? -g->dy : g->dy);
        int moved = (ax && ax >= (g->xd ? g->xd : 1)) || (ay && ay >= (g->yd ? g->yd : 1));
        int keyt = b != g->last && (g->keys & (b ? 1 : 2));
        if (!moved && !keyt && !(g->timeout && ++g->waited >= g->timeout)) {
            g->last = b;
            return;
        }
    }
    if (!io)
        return;                         /* nobody reads now: the movement is kept (mouse) */
    u16 code = b == g->last ? IECODE_NOBUTTON : (u16)(IECODE_LBUTTON | (b ? 0 : IECODE_UP));
    g->last = b;
    g->waited = 0;
    struct ie *e = (struct ie *)IO_DATA(io);
    e->next = 0, e->cls = IECLASS_RAWMOUSE, e->sub = 0, e->code = code;
    e->qual = (u16)((qual & 0xFF) | (b ? IEQ_LBUTTON : 0) | (g->ctype == 3 ? 0 : IEQ_RELATIVE));
    e->x = g->dx, e->y = g->dy;
    c_GetSysTime(&e->secs);
    if (g->ctype != 3)
        g->dx = g->dy = 0;
    IO_ACT(io) = 22;
    g->read = 0;
    finish(io, 0);
}

/* from zb_irq at the vertical blank, while someone listens */
void zi_frame(void)
{
    frames++;
    nev = 0;
    while (kout != kin) {
        key(kring[kout]);
        kout = (u8)((kout + 1) & 31);
        ll_kbints();                    /* lowlevel's keyboard interrupts: one call for each key event */
    }
    mouse();
    if (handlers.head->succ && frames % 5 == 0)     /* IECLASS_TIMER, about ten a second, for the handlers */
        newev(IECLASS_TIMER, 0, qual, 0, 0);
    if (nev || active() || zb_tt.hook)
        dispatch(nev ? (u32)ev : 0);
    kbd_give();
    for (int u = 0; u < 2; u++)
        gameport(u);
}

/* ---- input.device (IND_ADDHANDLER 9, IND_REMHANDLER 10, IND_WRITEEVENT 11; the thresholds and the mouse port's
 * commands are taken and change nothing) ---- */
void zb_inp_beginio(u8 *io)
{
    io[8] = 5;
    io[31] = 0;
    IO_ACT(io) = 0;
    struct znode *n = (struct znode *)IO_DATA(io);
    u16 s = zt_dis();
    switch (IO_CMD(io)) {
    case 9:                             /* an Interrupt whose is_Code is code in the program's memory */
        if (n && !((u32)n & 1) && c_TypeOfMem((u32)n) && c_TypeOfMem((u32)n + 21) &&
            !(((struct zint *)n)->code & 1) && c_TypeOfMem(((struct zint *)n)->code))
            c_Enqueue(&handlers, n);
        else
            io[31] = (u8)-4;            /* IOERR_BADLENGTH: nothing taken */
        break;
    case 10:
        for (struct znode *h = handlers.head; h->succ; h = h->succ)
            if (h == n) {
                c_Remove(n);
                break;
            }
        break;
    case 11:                            /* an event of the program's own, given as if it came from the hardware */
        if (n && c_TypeOfMem((u32)n) && IO_LEN(io) >= 22) {
            nev = 0;
            struct ie *e = newev(0, 0, 0, 0, 0);
            zmemcpy(e, n, 22);
            e->next = 0;
            dispatch((u32)e);
        }
        break;
    }
    update();
    zt_en(s);
    zb_io_done(io);
}

/* ---- keyboard.device (KBD_READEVENT 9, KBD_READMATRIX 10, the reset handler commands 11-13 taken) and
 * gameport.device (GPD_READEVENT 9, GPD_ASKCTYPE 10, GPD_SETCTYPE 11, GPD_ASKTRIGGER 12, GPD_SETTRIGGER 13); io_Unit
 * is 0 (keyboard) and the port (gameport) ---- */
u32 zb_kbd_base, zb_gp_base;

u32 zi_open(u8 *io, u32 base, u32 unit)
{
    if (!io)
        return (u32)-1;
    if (base == zb_gp_base && unit > 1) {
        io[31] = 0xFF;                  /* IOERR_OPENFAIL: there are two ports */
        return (u32)-1;
    }
    *(u32 *)(io + ZO_IORequest_io_Device) = base;
    *(u32 *)(io + 24) = base == zb_gp_base ? unit : 0;
    io[31] = 0;
    u16 s = zt_dis();
    if (base == zb_kbd_base)
        nkbd++;
    else
        ngp++;
    update();
    zt_en(s);
    return 0;
}

int zi_pending(u8 *io)
{
    return io && (io == kread || io == gp[0].read || io == gp[1].read);
}

void zi_abort(u8 *io)
{
    u16 s = zt_dis();
    int was = zi_pending(io);
    if (io == kread)
        kread = 0;
    for (int u = 0; u < 2; u++)
        if (io == gp[u].read)
            gp[u].read = 0;
    zt_en(s);
    if (was) {
        IO_ACT(io) = 0;
        finish(io, IOERR_ABORTED);
    }
}

void zi_close(u8 *io)
{
    zi_abort(io);
    u16 s = zt_dis();
    if (*(u32 *)(io + ZO_IORequest_io_Device) == zb_kbd_base) {
        if (nkbd)
            nkbd--;
    } else {
        if (ngp)
            ngp--;
        u32 u = *(u32 *)(io + 24);
        if (u < 2 && !ngp)
            gp[u].ctype = 0;
    }
    *(u32 *)(io + ZO_IORequest_io_Device) = 0;
    update();
    zt_en(s);
}

void zi_beginio(u8 *io)
{
    io[8] = 5;
    io[31] = 0;
    IO_ACT(io) = 0;
    u16 cmd = IO_CMD(io);
    u8 *d = IO_DATA(io);
    int kb = *(u32 *)(io + ZO_IORequest_io_Device) == zb_kbd_base;
    if ((kb ? cmd >= 9 && cmd <= 10 : cmd >= 9 && cmd <= 13) &&
        (!d || ((u32)d & 1) || !c_TypeOfMem((u32)d) || !c_TypeOfMem((u32)d + (kb && cmd == 10 ? 15 : 21)))) {
        /* the reads and every gameport command have their data in the program's memory */
        finish(io, (s8)-4);             /* IOERR_BADLENGTH: no data where the command needs it */
        return;
    }
    u16 s = zt_dis();
    if (kb) {
        if (cmd == 9 && IO_LEN(io) >= 22 && !kread) {
            io[30] &= (u8)~1;           /* not quick: done when a key comes */
            kread = io;
            kbd_give();
            zt_en(s);
            return;
        }
        if (cmd == 10 && d) {
            u32 n = IO_LEN(io) < 16 ? IO_LEN(io) : 16;
            zmemcpy(d, matrix, n);
            IO_ACT(io) = n;
        } else if (cmd < 11 || cmd > 13)
            io[31] = (u8)IOERR_NOCMD;
        zt_en(s);
        zb_io_done(io);
        return;
    }
    struct gp *g = &gp[*(u32 *)(io + 24) & 1];
    switch (cmd) {
    case 9:
        if (IO_LEN(io) >= 22 && !g->read) {
            io[30] &= (u8)~1;
            g->read = io;
            zt_en(s);
            return;
        }
        break;
    case 10:
        *d = (u8)g->ctype;
        IO_ACT(io) = 1;
        break;
    case 11:
        g->ctype = (s8)*d;
        g->dx = g->dy = 0, g->waited = 0, g->last = 0;
        g->lx = (u8)joydat(*(u32 *)(io + 24) & 1);
        g->ly = (u8)(joydat(*(u32 *)(io + 24) & 1) >> 8);
        IO_ACT(io) = 1;
        break;
    case 12:
        ((u16 *)d)[0] = g->keys, ((u16 *)d)[1] = g->timeout, ((u16 *)d)[2] = g->xd, ((u16 *)d)[3] = g->yd;
        IO_ACT(io) = 8;
        break;
    case 13:
        g->keys = ((u16 *)d)[0], g->timeout = ((u16 *)d)[1], g->xd = ((u16 *)d)[2], g->yd = ((u16 *)d)[3];
        IO_ACT(io) = 8;
        break;
    default:
        if (cmd > 8)
            io[31] = (u8)IOERR_NOCMD;
    }
    zt_en(s);
    zb_io_done(io);
}

/* console.device's units open (blibload.c) */
void zi_con_units(int d)
{
    u16 s = zt_dis();
    ncon = (u8)(ncon + d);
    update();
    zt_en(s);
}

void zi_init(void)
{
    handlers.head = (struct znode *)&handlers.tail;
    handlers.tail = 0;
    handlers.tailpred = (struct znode *)&handlers.head;
    handlers.type = NT_INTERRUPT;
    KRING(112) = 124;                   /* empty: the last read is the one before the next */
    update();
}

/* ---- lowlevel.library (16.18): the CD32-era calls games and demos use to read the ports and the keys and to get a
 * vertical-blank or CIA timer interrupt without exec's lists. Names and numbers from the NDK 3.2's
 * libraries/lowlevel.h and lowlevel_lib.fd; what each call does from its public description. A handle is a small
 * record of ZINE's in the program's memory ("ZLLI"), so a wrong one is refused rather than followed. ---- */
#define ZLLI 0x5A4C4C49u
struct llint { struct zint is; u32 magic; u8 kind, cia, bit, pad; };   /* kind: 1 keyboard, 2 vertical blank, 3 timer */
#define LLMAX 8
static struct llint *kbints[LLMAX];
static struct llint *vbint, *tmint;
static s8 jtype[2] = { -1, -1 };        /* SetJoyPortAttrsA's forced type, -1 autosense */

/* called at the vertical blank for each key event (GetKey gives that key): each keyboard interrupt routine, a1 its
 * data */
static void ll_kbints(void)
{
    for (int i = 0; i < LLMAX; i++)
        if (kbints[i])
            zb_call(kbints[i]->is.code, kbints[i]->is.data, 0);
}

/* lowlevel opened (bmore.c): the keys are taken from now on */
void zi_ll_open(void)
{
    u16 s = zt_dis();
    nll = 1;
    update();
    zt_en(s);
}

static struct llint *ll_new(u32 code, u32 data, u8 kind)
{
    if (!code || (code & 1) || !c_TypeOfMem(code))
        return 0;                       /* the routine is code in the program's memory, or nothing is added */
    struct llint *h = (struct llint *)zx_AllocMem(sizeof *h, MEMF_PUBLIC | MEMF_CLEAR);
    if (h) {
        h->is.node.type = NT_INTERRUPT;
        h->is.code = code, h->is.data = data;
        h->magic = ZLLI, h->kind = kind;
    }
    return h;
}

static struct llint *ll_is(u32 h, u8 kind)
{
    struct llint *l = (struct llint *)h;
    return h && !(h & 1) && c_TypeOfMem(h) && l->magic == ZLLI && l->kind == kind ? l : 0;
}

static void ll_free(struct llint *l)
{
    l->magic = 0;
    zx_FreeMem((u32)l, sizeof *l);
}

/* ReadJoyPort(port d0) (-30): port 0 the mouse (its counters, left button red, right blue), port 1 a joystick (the
 * directions, fire red, the second button blue), unless SetJoyPortAttrsA forced another type; ports 2 and 3 have
 * nothing (JP_TYPE_NOTAVAIL). A CD32 pad is read as a joystick (its extra buttons are not clocked). */
#define JP_MOUSE (2u << 28)
#define JP_JOY (3u << 28)
#define JP_RED (1u << 22)
#define JP_BLUE (1u << 23)
u32 c_ReadJoyPort(u32 port)
{
    if (port > 1)
        return 0;
    u32 t = jtype[port] < 0 ? (port ? 3u : 2u) : (u32)jtype[port];
    u16 d = joydat((int)port);
    u32 b = (lbutton((int)port) ? JP_RED : 0) | (rbutton((int)port) ? JP_BLUE : 0);
    if (t == 2)
        return JP_MOUSE | b | d;        /* JOYxDAT: the vertical counter high, the horizontal low, as JP_MVERT/MHORZ */
    u32 r = (d & 2 ? 1u : 0) | (d & 0x200 ? 2u : 0) | (((d >> 1) ^ d) & 1 ? 4u : 0) | (((d >> 9) ^ (d >> 8)) & 1 ? 8u : 0);
    return (t == 1 ? 1u << 28 : JP_JOY) | b | r;    /* right 0, left 1, down 2, up 3 */
}

/* SetJoyPortAttrsA(port d0, tags a1) (-132): SJA_Type (0 autosense, 1 game controller, 2 mouse, 3 joystick),
 * SJA_Reinitialize (autosense again); TRUE */
u32 c_SetJoyPortAttrsA(u32 port, const u32 *tags)
{
    for (int n = 0; tags && n < 64 && c_TypeOfMem((u32)tags); tags += 2, n++) {
        u32 t = tags[0];
        if (t == 0)
            break;
        if (t == 0x80C00101u && port < 2)
            jtype[port] = tags[1] && tags[1] <= 3 ? (s8)tags[1] : -1;
        else if (t == 0x80C00102u && port < 2)
            jtype[port] = -1;
    }
    return 1;
}

/* GetLanguageSelection (-36): LANG_ENGLISH (2), the ROM's default language */
u32 c_GetLanguageSelection(void) { return 2; }

/* GetKey (-48): the key held (its raw code, 0xFF when none) in the low word and the qualifier keys held as LLKF_ bits
 * (bit 16 left Shift ... 23 right Amiga: IEQUALIFIER's low byte moved up) in the high word */
u32 c_GetKey(void) { return (u32)(qual & 0xFF) << 16 | llkey; }

/* QueryKeys(array a0, count d1) (-54): each KeyQuery (kq_KeyCode, kq_Pressed: 4 bytes) told whether its key is held */
void c_QueryKeys(u16 *q, u32 n)
{
    for (u32 i = 0; q && i < n && i < 128 && c_TypeOfMem((u32)(q + 2 * i + 1)); i++) {
        u32 k = q[2 * i] & 0x7F;
        q[2 * i + 1] = matrix[k >> 3] & (1u << (k & 7)) ? 0xFFFF : 0;
    }
}

/* AddKBInt(routine a0, data a1) (-60): called with a1 the data when keys come (at the vertical blank, where ZINE makes
 * its key events); a handle, 0 when none is free. RemKBInt(handle a1) (-66). */
u32 c_AddKBInt(u32 code, u32 data)
{
    for (int i = 0; i < LLMAX; i++)
        if (!kbints[i]) {
            struct llint *h = ll_new(code, data, 1);
            if (h) {
                u16 s = zt_dis();
                kbints[i] = h;
                zt_en(s);
            }
            return (u32)h;
        }
    return 0;
}
void c_RemKBInt(u32 h)
{
    struct llint *l = ll_is(h, 1);
    for (int i = 0; l && i < LLMAX; i++)
        if (kbints[i] == l) {
            u16 s = zt_dis();
            kbints[i] = 0;
            zt_en(s);
            ll_free(l);
        }
}

/* AddVBlankInt(routine a0, data a1) (-108): one routine called every vertical blank with a1 the data, as a server of
 * exec's VERTB chain; 0 when one is already there. RemVBlankInt(handle a1) (-114). */
void c_AddIntServer(u32 n, struct zint *is);
void c_RemIntServer(u32 n, struct zint *is);
u32 c_AddVBlankInt(u32 code, u32 data)
{
    if (vbint)
        return 0;
    struct llint *h = ll_new(code, data, 2);
    if (h) {
        vbint = h;
        c_AddIntServer(5, &h->is);
    }
    return (u32)h;
}
void c_RemVBlankInt(u32 h)
{
    struct llint *l = ll_is(h, 2);
    if (l && l == vbint) {
        c_RemIntServer(5, &l->is);
        vbint = 0;
        ll_free(l);
    }
}

/* AddTimerInt(routine a0, data a1) (-78): a CIA-B timer (B, else A) through ciab.resource, the routine its interrupt
 * handler (a1 the data); stopped until StartTimerInt; one at a time, 0 when none is free. StartTimerInt(handle a1,
 * microseconds d0, continuous d1) (-96): the timer loaded with the time in E-clock ticks (at most 65,535: 92 ms PAL)
 * and started, again and again or once. StopTimerInt(handle a1) (-90), RemTimerInt(handle a1) (-84). */
u32 c_OpenResource(const char *name);
u32 c_AddICRVector(u32 base, u32 bit, struct zint *iv);
void c_RemICRVector(u32 base, u32 bit, struct zint *iv);
static volatile u8 *tm_cr(const struct llint *l) { return &CIAB(l->bit ? CIA_CRB : CIA_CRA); }
u32 c_AddTimerInt(u32 code, u32 data)
{
    u32 cia = c_OpenResource("ciab.resource");
    if (tmint || !cia)
        return 0;
    struct llint *h = ll_new(code, data, 3);
    if (!h)
        return 0;
    for (int bit = 1; bit >= 0; bit--) {
        h->bit = (u8)bit;
        *tm_cr(h) &= (u8)(bit ? 0x80 : 0xC0);   /* stopped first: its interrupt comes only after StartTimerInt */
        if (!c_AddICRVector(cia, (u32)bit, &h->is)) {
            tmint = h;
            return (u32)h;
        }
    }
    ll_free(h);
    return 0;
}
void c_StopTimerInt(u32 h)
{
    struct llint *l = ll_is(h, 3);
    if (l)
        *tm_cr(l) &= (u8)~1;
}
void c_StartTimerInt(u32 h, u32 us, u32 continuous)
{
    struct llint *l = ll_is(h, 3);
    if (!l)
        return;
    u32 t = us / 10 * (Z.a.eclock_hz / 1000) / 100;     /* 32 bits: up to 4.2 s of microseconds */
    t = t < 1 ? 1 : t > 0xFFFF ? 0xFFFF : t;
    volatile u8 *cr = tm_cr(l);
    *cr &= (u8)(l->bit ? 0x80 : 0xC0);  /* stopped, counting E-clock ticks */
    CIAB(l->bit ? CIA_TBLO : CIA_TALO) = (u8)t;
    CIAB(l->bit ? CIA_TBHI : CIA_TAHI) = (u8)(t >> 8);
    *cr |= (u8)(continuous ? 0x11 : 0x19);  /* force load, start; one-shot unless continuous */
}
void c_RemTimerInt(u32 h)
{
    struct llint *l = ll_is(h, 3);
    if (l && l == tmint) {
        c_StopTimerInt(h);
        c_RemICRVector(c_OpenResource("ciab.resource"), l->bit, &l->is);
        tmint = 0;
        ll_free(l);
    }
}

/* ElapsedTime(context a0) (-102): the time since the context's EClockVal (which is set to now), in seconds as 16.16
 * fixed point, at most 0xFFFFFFFF */
u32 c_ReadEClock(u32 *ev);
u32 c_ElapsedTime(u32 *ctx)
{
    u32 now[2];
    u32 hz = c_ReadEClock(now);
    if (!ctx || !c_TypeOfMem((u32)ctx + 7))
        return 0;
    u32 hi = now[0] - ctx[0] - (now[1] < ctx[1]), lo = now[1] - ctx[1];
    ctx[0] = now[0], ctx[1] = now[1];
    if (hi >= hz >> 16 || !hz)
        return 0xFFFFFFFFu;
    /* (hi:lo << 16) / hz in 32 bits: whole seconds, then the fraction's 16 bits */
    u32 secs = 0, rem = 0;
    for (int i = 63; i >= 0; i--) {     /* a long division of the 64-bit tick count by hz */
        rem = rem << 1 | ((i >= 32 ? hi >> (i - 32) : lo >> i) & 1);
        secs <<= 1;
        if (rem >= hz)
            rem -= hz, secs |= 1;
    }
    u32 frac = 0;
    for (int i = 0; i < 16; i++) {
        rem <<= 1;
        frac <<= 1;
        if (rem >= hz)
            rem -= hz, frac |= 1;
    }
    return secs > 0xFFFF ? 0xFFFFFFFFu : secs << 16 | frac;
}

/* SystemControlA(tags a1) (-72): SCON_TakeOverSys, KillReq, CDReboot, StopInput, Add/RemCreateKeys taken (the program
 * has the machine already: ZINE runs nothing of its own); 0, every tag done */
u32 c_SystemControlA(const u32 *tags) { (void)tags; return 0; }

#define F(x) extern void zs_##x(void)
F(ReadJoyPort); F(GetLanguageSelection); F(GetKey); F(QueryKeys); F(AddKBInt); F(RemKBInt); F(SystemControlA);
F(AddTimerInt); F(RemTimerInt); F(StopTimerInt); F(StartTimerInt); F(ElapsedTime); F(AddVBlankInt);
F(RemVBlankInt); F(SetJoyPortAttrsA);
static const u16 ll_lvo[] = { 30, 36, 48, 54, 60, 66, 72, 78, 84, 90, 96, 102, 108, 114, 132 };
static void (*const ll_fn[])(void) = { zs_ReadJoyPort, zs_GetLanguageSelection, zs_GetKey, zs_QueryKeys, zs_AddKBInt,
    zs_RemKBInt, zs_SystemControlA, zs_AddTimerInt, zs_RemTimerInt, zs_StopTimerInt, zs_StartTimerInt,
    zs_ElapsedTime, zs_AddVBlankInt, zs_RemVBlankInt, zs_SetJoyPortAttrsA };
_Static_assert(sizeof ll_lvo / 2 == sizeof ll_fn / sizeof ll_fn[0], "lowlevel table");
const u16 *const zb_ll_lvo = ll_lvo;
void (*const *const zb_ll_fn)(void) = ll_fn;
const u16 zb_ll_n = sizeof ll_lvo / 2;
