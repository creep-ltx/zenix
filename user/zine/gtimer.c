/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's devices (DESIGN D57, docs/d57-zine-guest.md 13.3, 13.9): exec's IO calls and timer.device, the
 * one device guest mode has in this step. Requests wait in a small table by their due tick (Zenix's 100 Hz clock:
 * 10 ms resolution); the idle wait, GetMsg, SetSignal and CheckIO reply the due ones. The one clock: the wall time read
 * once at the start plus the ticks since (gx_systime); the E-clock from Zenix's hrtime widened to 64 bits. Written from
 * the RKRM's exec and timer.device autodocs and the NDK's names and numbers. */
#include "guest.h"

/* IORequest: Message (ln 0, mn_ReplyPort 14, mn_Length 18), io_Device 20, io_Unit 24, io_Command 28, io_Flags 30,
 * io_Error 31; timerequest's tr_time at 32 (secs, micro) */
#define IO_Device 20
#define IO_Unit 24
#define IO_Command 28
#define IO_Flags 30
#define IO_Error 31
#define TR_Secs 32
#define TR_Micro 36
#define IOF_QUICK 1
#define TR_ADDREQUEST 9
#define TR_GETSYSTIME 10
#define IOERR_OPENFAIL (-1)
#define IOERR_ABORTED (-2)
#define IOERR_NOCMD (-3)
#define EFREQ 709379u                   /* the PAL E-clock: every machine reports it in this step (13.9) */

u8 *gx_timer;                           /* timer.device's base (guest.c makes it) */
u8 *gx_console;                         /* console.device's, for RawKeyConvert only (its windows: a file, 22.9) */
#define NPEND 32
static struct { u8 *io; u32 due; } pend[NPEND];

/* ---- the clock ---- */
/* the system time to the microsecond (23.35: in steps of 10 ms a speed test's short loop took no time at all): the seconds
 * and E-clock steps counted on at every look; after a long silence (the E-clock's 32 bits last 100 minutes) by the
 * ticks, which also say after 3 seconds whether the E-clock is an NTSC machine's. An interrupt's look changes nothing */
static u32 t_sec, t_ec, t_last, t_tick, t_hz, t_n, t_d;
void gx_systime(u32 *tv)
{
    int was = gx_async ? 0 : gx_ints_hold(1);
    u32 now = gx_now(), ec = sys_hrtime();
    if (!t_hz) {
        u32 t = zlocal(sys_time());         /* (AmigaOS's clock keeps local time: D128) */
        t_sec = t > 252460800u ? t - 252460800u : 0;     /* seconds since 1978-01-01 */
        t_hz = EFREQ, t_tick = now, t_last = ec;
    }
    u32 n = now - t_tick, d = ec - t_last, sec = t_sec, e = t_ec;
    if (n > 300000)
        sec += n / 100;
    else if ((s32)d > 0 || n > 100) {
        e += d % t_hz;
        sec += d / t_hz + e / t_hz;
        e %= t_hz;
    }
    u32 ms = e * 1000;
    tv[0] = sec;
    tv[1] = ms / t_hz * 1000 + ms % t_hz * 1000 / t_hz;
    if (gx_async)
        return;
    t_sec = sec, t_ec = e, t_tick = now, t_last = ec;
    if (t_n < 300 && n < 300000 && (t_n += n, t_d += d, t_n >= 300) && t_d / t_n > 7126)
        t_hz = 715909, t_ec = t_ec < t_hz ? t_ec : 0;
    gx_ints_hold(was);
}
static u32 ec_hi, ec_last;
static int ec_used;                     /* ReadEClock or an E-clock unit was used: its wrap watched at every look */
static void eclock(u32 *ev)
{
    u32 lo = sys_hrtime();
    if (lo < ec_last)
        ec_hi++;
    ec_last = lo;
    if (ev)
        ev[0] = ec_hi, ev[1] = lo;
}

/* ---- the timer base's calls (-42 .. -66) ---- */
void g_AddTime(u32 *d, const u32 *s)
{
    d[1] += s[1];
    d[0] += s[0] + d[1] / 1000000;
    d[1] %= 1000000;
}
void g_SubTime(u32 *d, const u32 *s)
{
    if (d[1] < s[1])
        d[1] += 1000000, d[0]--;
    d[1] -= s[1];
    d[0] -= s[0];
}
/* CmpTime(dest a0, src a1): 0 equal, -1 when dest is more than src, +1 when dest is less (the autodoc) */
s32 g_CmpTime(const u32 *d, const u32 *s)
{
    if (d[0] != s[0])
        return d[0] > s[0] ? -1 : 1;
    if (d[1] != s[1])
        return d[1] > s[1] ? -1 : 1;
    return 0;
}
u32 g_ReadEClock(u32 *ev) { ec_used = 1; eclock(ev); return EFREQ; }
void g_GetSysTime(u32 *tv) { if (tv) gx_systime(tv); }

/* ---- requests ---- */
static void done(u8 *io, s32 err)
{
    P8(io, IO_Error) = (u8)err;
    if (P8(io, IO_Flags) & IOF_QUICK)
        return;                         /* answered at once: no reply */
    c_ReplyMsg(io);
}

/* ticks from now to a timerequest's time */
static u32 ticks_of(u8 *io)
{
    u32 unit = P32(io, IO_Unit), s = P32(io, TR_Secs), us = P32(io, TR_Micro);
    if (unit == 2 || unit == 4) {       /* ECLOCK, WAITECLOCK: an EClockVal (hi, lo) */
        u32 ev[2];
        ec_used = 1;
        eclock(ev);
        u32 hi = s, lo = us;
        if (unit == 4) {                /* until: its difference from now */
            if (hi < ev[0] || (hi == ev[0] && lo <= ev[1]))
                return 0;
            u32 dlo = lo - ev[1];
            hi = hi - ev[0] - (lo < ev[1]);
            lo = dlo;
        }
        if (hi > 3000)                  /* (beyond about 5 hours: as good as never) */
            return 0x7FFFFFFF;
        return hi * 605437u + (lo + 7093) / 7094;   /* E-clock counts a tick (2^32 / 7094 a high long) */
    }
    if (unit == 3) {                    /* WAITUNTIL: the system time */
        u32 tv[2];
        gx_systime(tv);
        if (s < tv[0] || (s == tv[0] && us <= tv[1]))
            return 0;
        u32 ds = s - tv[0];
        if (ds > 20000000)
            return 0x7FFFFFFF;
        return ds * 100 + (us + 1000000 - tv[1]) / 10000 - 100;
    }
    if (s > 20000000)
        return 0x7FFFFFFF;
    return s * 100 + (us + 9999) / 10000;
}

/* timer.device's BeginIO (-30) */
void g_TimerBeginIO(u8 *io)
{
    P8(io, ZO_Node_ln_Type) = NT_MESSAGE;
    P8(io, IO_Error) = 0;
    switch (P16(io, IO_Command)) {
    case TR_ADDREQUEST: {
        u32 t = ticks_of(io);
        if (!t) {
            done(io, 0);
            return;
        }
        for (int i = 0; i < NPEND; i++)
            if (!pend[i].io) {
                P8(io, IO_Flags) &= (u8)~IOF_QUICK;
                pend[i].io = io;
                pend[i].due = gx_now() + t;
                return;
            }
        gx_say("more than %d timer requests at once", NPEND);
        done(io, IOERR_NOCMD);
        return;
    }
    case TR_GETSYSTIME:
        gx_systime((u32 *)(io + TR_Secs));
        done(io, 0);
        return;
    default:                            /* TR_SETSYSTIME and the rest: not a guest's to do */
        done(io, IOERR_NOCMD);
        return;
    }
}

/* timer.device's AbortIO (-36), and exec's AbortIO (-480) for it */
void g_TimerAbortIO(u8 *io)
{
    for (int i = 0; i < NPEND; i++)
        if (pend[i].io == io) {
            pend[i].io = 0;
            done(io, IOERR_ABORTED);
        }
}

s32 gx_timer_soon(u32 now)
{
    s32 soon = -1;
    if (ec_used)
        eclock(0);                      /* the E-clock's wrap seen at every look (13.9) */
    for (int i = 0; i < NPEND; i++) {
        if (!pend[i].io)
            continue;
        s32 d = (s32)(pend[i].due - now);
        if (d <= 0) {
            u8 *io = pend[i].io;
            pend[i].io = 0;
            done(io, 0);
        } else if (soon < 0 || d < soon)
            soon = d;
    }
    return soon;
}

/* ---- exec's IO calls ---- */
/* the runtime's devices loaded from files on demand (/lib/zine/libs/NAME.device, guest.c's loader): their BeginIO
 * (-30), AbortIO (-36), Open (-6) and Close (-12) are called as exec calls them */
#define NFDEV 8
static u8 *fdev[NFDEV];
u32 gx_dev_file(const char *name);      /* guest.c */
static u8 *fdev_open(const char *name)
{
    u8 *d = (u8 *)gx_dev_file(name);
    int i, free = -1;
    for (i = 0; i < NFDEV; i++) {
        if (fdev[i] == d)
            return d;
        if (!fdev[i] && free < 0)
            free = i;
    }
    if (d && free >= 0)
        fdev[free] = d;
    return d && free >= 0 ? d : 0;
}
static u8 *fdev_of(u8 *io)
{
    u8 *d = io ? (u8 *)P32(io, IO_Device) : 0;
    for (int i = 0; d && i < NFDEV; i++)
        if (fdev[i] == d)
            return d;
    /* one that gives every opener a base of its own (25.1: ibmcon.device), named by its Open in the request */
    if (d == gx_timer || d == gx_audio || d == gx_inputdev || d == gx_kbddev)
        return 0;                       /* (the runtime's own have no Open or Close to call) */
    return d && !((u32)d & 1) && c_TypeOfMem((u32)d) && P8(d, ZO_Node_ln_Type) == NT_DEVICE && P16(d, -30) == 0x4EF9 ? d : 0;
}
/* console.device's units on windows (22.9): the file's own calls -60 (a unit opened or closed) and -54 (a window's
 * event its IDCMP did not take), known by its base once a unit was opened */
static u8 *condev;
void gx_con_event(u8 *w, u32 cls, u32 code, u32 qual, s32 x, s32 y)
{
    if (!condev)
        return;
    u32 k = cls == IDCMP_RAWKEY || cls == IDCMP_VANILLAKEY ? 1 : cls == IDCMP_MOUSEBUTTONS ? 2 : cls == IDCMP_CLOSEWINDOW ? 11 :
            cls == IDCMP_NEWSIZE ? 12 : 0;      /* (devices/inputevent.h's classes) */
    const u32 e[6] = { (u32)w, k, code, qual, (u32)x, (u32)y };
    if (k)
        gx_libcall((u32)condev - 54, (u32)condev, 0, 0, 0, (u32)e);
}
/* OpenDevice(name a0, unit d0, ioRequest a1, flags d1) (-444): 0, or IOERR_OPENFAIL */
s32 g_OpenDevice(const char *name, u32 unit, u8 *io, u32 flags)
{
    (void)flags;
    if (!io)
        return IOERR_OPENFAIL;
    const char *p = name;
    for (const char *q = name; q && *q; q++)
        if (*q == '/' || *q == ':')
            p = q + 1;
    if (p && !strcmp(p, "timer.device") && unit <= 4) {
        P32(io, IO_Device) = (u32)gx_timer;
        P32(io, IO_Unit) = unit;
        P8(io, IO_Error) = 0;
        P16(gx_timer, ZO_Library_lib_OpenCnt)++;
        return 0;
    }
    if (p && !strcmp(p, "console.device") && unit == 0xFFFFFFFFu) {    /* CONU_LIBRARY: RawKeyConvert only (14.5) */
        extern u8 *gx_console;
        P32(io, IO_Device) = (u32)gx_console;
        P32(io, IO_Unit) = 0;
        P8(io, IO_Error) = 0;
        return 0;
    }
    if (p && !strcmp(p, "input.device")) {      /* handlers, events written (22.10, ginput.c) */
        P32(io, IO_Device) = (u32)gx_input_dev();
        P32(io, IO_Unit) = 0;
        P8(io, IO_Error) = 0;
        return 0;
    }
    if (p && !strcmp(p, "keyboard.device")) {   /* the keys the program's windows get (23.28, ginput.c) */
        P32(io, IO_Device) = (u32)gx_kbddev;
        P32(io, IO_Unit) = 0;
        P8(io, IO_Error) = 0;
        return 0;
    }
    if (p && !strcmp(p, "audio.device")) {      /* the sound chip's channels (22, gaudio.c) */
        s32 e = gx_audio_open(io);
        P8(io, IO_Error) = (u8)e;
        return e;
    }
    u8 *dev = p ? fdev_open(name) : 0;  /* a device from a file: the runtime's (17.6: clipboard.device), the program's (25.1) */
    if (dev) {
        P32(io, IO_Device) = (u32)dev;
        P32(io, IO_Unit) = unit;
        P8(io, IO_Error) = 0;
        gx_libcall((u32)dev - 6, (u32)dev, unit, 0, flags, (u32)io);     /* its Open */
        if (!strcmp(p, "console.device")) {
            condev = dev;
            gx_libcall((u32)dev - 60, (u32)dev, 1, 0, 0, (u32)io);
        }
        if (P8(io, IO_Error)) {
            s32 e = (s8)P8(io, IO_Error);
            P32(io, IO_Device) = 0;
            return e;
        }
        return 0;
    }
    static u32 said[8];                 /* (each device once, by its name's sum) */
    static u8 nsaid;
    u32 h = 1;
    int k = 0;
    for (const char *q = p; q && *q; q++)
        h = h * 31 + (u8)*q;
    while (k < nsaid && said[k] != h)
        k++;
    if (p && k == nsaid && nsaid < 8 && (said[nsaid++] = h))
        gx_say(!strcmp(p, "ahi.device") ? "%s: not found (zpkg -S ahi installs it)" :
               "%s is not in guest mode yet (opened as missing)", p);
    if (p && !strcmp(p, "ahi.device"))
        gx_miss(p);                     /* (D141: a program that closes without it: the window that says what it needs) */
    P8(io, IO_Error) = (u8)IOERR_OPENFAIL;
    return IOERR_OPENFAIL;
}
void g_CloseDevice(u8 *io)
{
    if (io && gx_audio && (u8 *)P32(io, IO_Device) == gx_audio) {
        gx_audio_close(io);
        return;
    }
    u8 *d = fdev_of(io);
    if (d) {
        if (d == condev)
            gx_libcall((u32)d - 60, (u32)d, 0, 0, 0, (u32)io);
        gx_libcall((u32)d - 12, (u32)d, 0, 0, 0, (u32)io);   /* its Close */
        P32(io, IO_Device) = 0;
        return;
    }
    if (io && (u8 *)P32(io, IO_Device) == gx_timer && P16(gx_timer, ZO_Library_lib_OpenCnt))
        P16(gx_timer, ZO_Library_lib_OpenCnt)--;
}
static void begin(u8 *io)
{
    u8 *d;
    if ((u8 *)P32(io, IO_Device) == gx_timer)
        g_TimerBeginIO(io);
    else if (gx_audio && (u8 *)P32(io, IO_Device) == gx_audio)
        g_AudioBeginIO(io);
    else if (io && gx_inputdev && (u8 *)P32(io, IO_Device) == gx_inputdev)
        g_InputBeginIO(io);
    else if (io && (u8 *)P32(io, IO_Device) == gx_kbddev)
        g_KbdBeginIO(io);
    else if ((d = fdev_of(io)))
        gx_libcall((u32)d - 30, (u32)d, 0, 0, 0, (u32)io);   /* its BeginIO */
    else {
        P8(io, IO_Error) = (u8)IOERR_NOCMD;
        if (!(P8(io, IO_Flags) & IOF_QUICK))
            c_ReplyMsg(io);
    }
}
void g_SendIO(u8 *io) { if (io) { P8(io, IO_Flags) &= (u8)~IOF_QUICK; begin(io); } }
u32 g_CheckIO(u8 *io)
{
    if (!io)
        return 0;
    gx_timer_soon(gx_now());            /* a program that polls CheckIO sees its requests end (13.9) */
    return (P8(io, IO_Flags) & IOF_QUICK) || P8(io, ZO_Node_ln_Type) == NT_REPLYMSG ? (u32)io : 0;
}
/* WaitIO(ioRequest a1) (-474): until it is done, then off its reply port; io_Error sign-extended */
s32 g_WaitIO(u8 *io)
{
    if (!io)
        return 0;
    if (!(P8(io, IO_Flags) & IOF_QUICK)) {
        u8 *port = (u8 *)P32(io, ZO_Message_mn_ReplyPort);
        while (P8(io, ZO_Node_ln_Type) != NT_REPLYMSG) {
            if (!port)
                break;
            c_Wait(1u << (P8(port, ZO_MsgPort_mp_SigBit) & 31));
            gx_timer_soon(gx_now());
        }
        if (port && P8(io, ZO_Node_ln_Type) == NT_REPLYMSG) {
            int was = gx_ints_hold(1);  /* (a soft interrupt's port: a reply may come in the middle) */
            c_Remove((struct znode *)io);
            gx_ints_hold(was);
        }
    }
    return (s8)P8(io, IO_Error);
}
s32 g_DoIO(u8 *io)
{
    if (!io)
        return 0;
    P8(io, IO_Flags) |= IOF_QUICK;
    begin(io);
    return g_WaitIO(io);
}
void g_AbortIO(u8 *io)
{
    if (io && (u8 *)P32(io, IO_Device) == gx_timer)
        g_TimerAbortIO(io);
    else if (io && gx_audio && (u8 *)P32(io, IO_Device) == gx_audio)
        g_AudioAbortIO(io);
    else if (io && (u8 *)P32(io, IO_Device) == gx_kbddev)
        g_KbdAbortIO(io);
    else if (fdev_of(io))
        gx_libcall(P32(io, IO_Device) - 36, P32(io, IO_Device), 0, 0, 0, (u32)io);     /* its AbortIO */
}
/* CreateIORequest(port a0, size d0) (-654), DeleteIORequest (-660) */
u32 g_CreateIORequest(u8 *port, u32 size)
{
    if (!port || size < 32)
        return 0;
    u8 *io = (u8 *)gx_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (io) {
        P8(io, ZO_Node_ln_Type) = NT_REPLYMSG;
        P32(io, ZO_Message_mn_ReplyPort) = (u32)port;
        P16(io, ZO_Message_mn_Length) = (u16)size;
    }
    return (u32)io;
}
void g_DeleteIORequest(u8 *io)
{
    if (io && P16(io, ZO_Message_mn_Length) >= 32)
        zx_FreeMem((u32)io, P16(io, ZO_Message_mn_Length));
}
