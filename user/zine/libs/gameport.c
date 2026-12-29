/* SPDX-License-Identifier: GPL-2.0-only */
/* gameport.device for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 23.55): unit 1 the joystick in
 * port 2, unit 0 the mouse as the active window has it. The ports are looked at from a vertical blank server while a
 * GPD_READEVENT waits. binput.c has the same for the whole-machine mode. Written from the RKRM Devices ("Gameport Device")
 * and the NDK's names and numbers (devices/gameport.h, inputevent.h); never from AmigaOS code. */
#include "zlib.h"

#define IO_Unit 24
#define IO_Command 28
#define IO_Flags 30
#define IO_Error 31
#define IO_Actual 32
#define IO_Length 36
#define IO_Data 40
#define CMD_CLEAR 5
#define GPD_READEVENT 9
#define GPD_ASKCTYPE 10
#define GPD_SETCTYPE 11
#define GPD_ASKTRIGGER 12
#define GPD_SETTRIGGER 13
#define ABSJOY 3
#define IE_SIZE 22
#define LBUTTON 0x68
#define RBUTTON 0x69
#define NOBUTTON 0xFF
#define UP 0x80
void gp_vblank(void);

/* keys, timeout, xd, yd: struct GamePortTrigger; x, y: the place at the last look (a stick: its direction); dx, dy: what
 * nobody has read yet */
static struct gp { u8 *read; u16 keys, timeout, xd, yd, waited; s16 x, y, dx, dy; u8 type, last; } gps[2];
static u8 srv[22], on, busy;
static u8 *intui, *input;

/* the port now: its place or direction, its buttons (1 left or fire, 2 right or the second) */
static u32 look(int u, s16 *x, s16 *y)
{
    if (!u) {
        u8 *w = intui ? (u8 *)P32(intui, 52) : 0;
        u32 r[14] = { 0 }, q = input ? zl_call(input, -42, r) : 0;      /* PeekQualifier */
        *x = w ? (s16)P16(w, 14) : 0, *y = w ? (s16)P16(w, 12) : 0;
        return (q >> 14 & 1) | (q >> 12 & 2);
    }
    u32 d = *(volatile u16 *)0xDFF00C, p = *(volatile u16 *)0xDFF016;   /* JOY1DAT; POTGOR (0: not to be read here) */
    *x = (s16)(d & 2 ? 1 : d & 0x200 ? -1 : 0);
    *y = (s16)((d >> 1 ^ d) & 1 ? 1 : (d >> 9 ^ d >> 8) & 1 ? -1 : 0);
    return (*(volatile u8 *)0xBFE001 & 0x80 ? 0 : 1) | (!p || p & 0x4000 ? 0 : 2);
}
static void done(u8 *io, s32 err)
{
    P8(io, IO_Error) = (u8)err;
    if (P8(io, IO_Flags) & 1)
        return;
    u32 r[14] = { [A(1)] = (u32)io };
    zl_call(zl_sys, -378, r);           /* ReplyMsg */
}
static s16 far(s16 v) { return v < 0 ? (s16)-v : v; }
static void unit(struct gp *g)
{
    s16 x, y;
    u32 b = look(g == &gps[1], &x, &y), ch = b ^ g->last, moved;
    if (g->type == ABSJOY)
        moved = x != g->x || y != g->y, g->dx = x, g->dy = y;
    else {
        g->dx = (s16)(g->dx + x - (g == gps ? g->x : 0)), g->dy = (s16)(g->dy + y - (g == gps ? g->y : 0));
        moved = (g->dx && far(g->dx) >= g->xd) || (g->dy && far(g->dy) >= g->yd);
    }
    g->x = x, g->y = y, g->last = (u8)b;
    u32 key = ch & (b & ch ? 0 - (u32)(g->keys & 1) : 0 - (u32)(g->keys >> 1 & 1));
    if (!moved && !key && !(g->timeout && ++g->waited >= g->timeout))
        return;
    u8 *io = g->read, *e = (u8 *)P32(io, IO_Data);
    u32 k = ch & 1 ? 1 : ch & 2;
    for (int i = 0; i < IE_SIZE; i += 2)
        P16(e, i) = 0;
    P8(e, 4) = 2;                       /* IECLASS_RAWMOUSE */
    P8(e, 5) = (u8)(g == &gps[1]);
    P16(e, 6) = (u16)(!key ? NOBUTTON : (k == 1 ? LBUTTON : RBUTTON) | (b & k ? 0 : UP));
    P16(e, 8) = (u16)((b & 1 ? 0x4000 : 0) | (b & 2 ? 0x2000 : 0) | (g->type == ABSJOY ? 0 : 0x8000));
    P16(e, 10) = (u16)g->dx, P16(e, 12) = (u16)g->dy;
    P32(io, IO_Actual) = IE_SIZE;
    g->read = 0, g->waited = 0, g->dx = g->dy = 0;
    done(io, 0);
}
static void server(s32 lvo)             /* AddIntServer, RemIntServer: INTB_VERTB */
{
    u32 r[14] = { [D(0)] = 5, [A(1)] = (u32)srv };
    zl_call(zl_sys, lvo, r);
}
u32 c_gp_vblank(void)
{
    if (!busy)
        for (int u = 0; u < 2; u++)
            if (gps[u].read)
                unit(&gps[u]);
    if (!gps[0].read && !gps[1].read)
        on = 0, server(-174);
    return 0;
}
static void setup(void)
{
    static u8 io[48];
    u32 r[14] = { [A(1)] = (u32)"intuition.library" }, q[14] = { [A(0)] = (u32)"input.device", [A(1)] = (u32)io };
    intui = (u8 *)zl_call(zl_sys, -552, r);
    input = zl_call(zl_sys, -444, q) & 0xFF ? 0 : (u8 *)P32(io, 20);
    srv[8] = 2, P32(srv, 10) = (u32)"gameport.device", P32(srv, 18) = (u32)gp_vblank;
}
void c_GpBeginIO(u8 *io)
{
    if (!srv[8])
        setup();
    u32 n = P32(io, IO_Unit), cmd = P16(io, IO_Command), len = P32(io, IO_Length);
    u8 *d = (u8 *)P32(io, IO_Data);
    struct gp *g = &gps[n & 1];
    s32 err = 0;
    busy = 1;
    P8(io, 8) = 5;                      /* NT_MESSAGE */
    if (n > 1)
        err = -1;                       /* IOERR_OPENFAIL */
    else if (cmd == GPD_READEVENT) {
        if (!d || len < IE_SIZE)
            err = -4;                   /* IOERR_BADLENGTH */
        else if (!g->type || g->read)
            err = 1;                    /* GPDERR_SETCTYPE: no controller set */
        else {
            P8(io, IO_Flags) &= 0xFE;
            g->read = io;
            if (!on)
                on = 1, server(-168);
            busy = 0;
            return;
        }
    } else if (cmd == GPD_ASKCTYPE || cmd == GPD_SETCTYPE) {
        if (!d)
            err = -5;                   /* IOERR_BADADDRESS */
        else if (cmd == GPD_ASKCTYPE)
            *d = g->type;
        else
            g->type = *d, g->last = (u8)look((int)n, &g->x, &g->y), g->dx = g->dy = 0, g->waited = 0;
        P32(io, IO_Actual) = 1;
    } else if (cmd == GPD_ASKTRIGGER || cmd == GPD_SETTRIGGER) {
        if (d && cmd == GPD_ASKTRIGGER)
            zl_copy(d, &g->keys, 8);
        else if (d)
            zl_copy(&g->keys, d, 8);
        P32(io, IO_Actual) = 8;
    } else if (cmd == CMD_CLEAR)
        g->dx = g->dy = 0;
    else if (!cmd || cmd > 8 || cmd == 2 || cmd == 3)
        err = -3;                       /* IOERR_NOCMD */
    busy = 0;
    done(io, err);
}
void c_GpAbortIO(u8 *io)
{
    for (int u = 0; u < 2; u++)
        if (io && gps[u].read == io) {
            gps[u].read = 0;
            done(io, -2);               /* IOERR_ABORTED */
        }
}
