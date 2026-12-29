/* SPDX-License-Identifier: GPL-2.0-only */
/* lowlevel.library for the guest runtime, loaded on demand (DESIGN D57, docs/d57-zine-guest.md 23.53): the ports, the keys
 * and simple interrupts, as CD32-era games ask for them. The keys are those of the program's own windows (keyboard.device's
 * matrix, input.device's events); the joystick in port 2 is read from the chips; the timer is a CIA's as the runtime has it.
 * binput.c has the same for the whole-machine mode. Written from the lowlevel autodoc and the NDK's names and numbers
 * (libraries/lowlevel.h, lowlevel_lib.fd); never from AmigaOS code. */
#include "zlib.h"

#define JP_PAD (1u << 28)
#define JP_MOUSE (2u << 28)
#define JP_JOY (3u << 28)
#define JP_RED (1u << 22)
#define JP_BLUE (1u << 23)
#define QUAL_LEFT 0x4000u
#define QUAL_RIGHT 0x2000u
void ll_handler(void), ll_timer(void), ll_call(u32 code, u32 data, u32 key);

static u8 *intui, *input, *keyb, *timer;
static u8 iio[48], kio[48], tio[48];    /* struct IOStdReq (timer's is shorter) */
static u8 kmat[16];
static u8 hand[22], hooked;             /* our input handler (struct Interrupt) */
static u32 last = 0xFF;                 /* the last key pressed, none of the qualifiers */
static u8 jtype[2];                     /* SJA_Type: 0 as it is */
/* the three interrupts, one of each: a struct Interrupt first, its address the handle */
struct llint { u8 is[22]; u16 pad; u32 code, data; };
static struct llint kb, vb, tm;
static u32 tcia, tbit, tchip;           /* the timer's resource, its bit there and its chip's address */
static volatile u8 trun;                /* 0 stopped, 1 once, 2 again and again */

static u8 *dev(const char *name, u8 *io)
{
    u32 r[14] = { [A(0)] = (u32)name, [A(1)] = (u32)io };
    return zl_call(zl_sys, -444, r) & 0xFF ? 0 : (u8 *)P32(io, 20);    /* OpenDevice; io_Device */
}
void ll_setup(void)
{
    u32 r[14] = { [A(1)] = (u32)"intuition.library" };
    intui = (u8 *)zl_call(zl_sys, -552, r);
    input = dev("input.device", iio);
    keyb = dev("keyboard.device", kio);
    timer = dev("timer.device", tio);
}
/* a request done at once (IOF_QUICK), in an interrupt too */
static void quick(u8 *d, u8 *io, u32 cmd, const void *data, u32 n)
{
    P16(io, 28) = (u16)cmd, P8(io, 30) = 1, P32(io, 36) = n, P32(io, 40) = (u32)data;
    u32 r[14] = { [A(1)] = (u32)io };
    if (d)
        zl_call(d, -30, r);
}
static void hook(void)
{
    if (hooked)
        return;
    hooked = 1;
    hand[8] = 2, hand[9] = 127;         /* NT_INTERRUPT, before the program's own */
    P32(hand, 10) = (u32)"lowlevel.library", P32(hand, 18) = (u32)ll_handler;
    quick(input, iio, 9, hand, 0);      /* IND_ADDHANDLER */
}
static u32 quals(void)
{
    u32 r[14] = { 0 };
    return input ? zl_call(input, -42, r) & 0xFFFF : 0;     /* PeekQualifier */
}
u32 c_ll_handler(u8 *ev)
{
    for (u8 *e = ev; e; e = (u8 *)P32(e, 0)) {
        u32 k = P16(e, 6);
        if (P8(e, 4) != 1 || k > 0xFF)  /* IECLASS_RAWKEY */
            continue;
        if (k < 0x60)
            last = k;
        else if (k == (last | 0x80))
            last = 0xFF;
        if (kb.code)
            ll_call(kb.code, kb.data, k);
    }
    return (u32)ev;
}

/* ReadJoyPort: port 0 the mouse (the pointer's place in the active window as its counters), port 1 the joystick; the others
 * have nothing. A CD32 pad is a joystick here: its extra buttons are not read */
u32 c_ReadJoyPort(u32 port)
{
    if (port > 1)
        return 0;
    u32 t = jtype[port] ? jtype[port] : port ? 3 : 2, b = 0, d;
    u8 *w = intui ? (u8 *)P32(intui, 52) : 0;       /* ActiveWindow */
    if (!port) {
        u32 q = quals();
        b = (q & QUAL_LEFT ? JP_RED : 0) | (q & QUAL_RIGHT ? JP_BLUE : 0);
        if (t != 2)
            return (t == 1 ? JP_PAD : JP_JOY) | b;
        return JP_MOUSE | b | (w ? P16(w, 12) & 0xFF : 0) << 8 | (w ? P16(w, 14) & 0xFF : 0);
    }
    d = *(volatile u16 *)0xDFF00C;      /* JOY1DAT; POTGOR (0: the chips are not to be read here) */
    u32 pot = *(volatile u16 *)0xDFF016;
    b = (*(volatile u8 *)0xBFE001 & 0x80 ? 0 : JP_RED) | (!pot || pot & 0x4000 ? 0 : JP_BLUE);
    if (t == 2)
        return JP_MOUSE | b | d;
    return (t == 1 ? JP_PAD : JP_JOY) | b | (d >> 1 & 1) | (d >> 9 & 1) << 1 | ((d >> 1 ^ d) & 1) << 2 | ((d >> 9 ^ d >> 8) & 1) << 3;
}
u32 c_SetJoyPortAttrsA(u32 port, const u32 *tag)
{
    for (int n = 0; tag && port < 2 && tag[0] && n < 64; n++) {
        if (tag[0] == 2 && (tag = (const u32 *)tag[1]))     /* TAG_MORE */
            continue;
        if (!tag)
            break;
        if (tag[0] == 0x80C00101u)      /* SJA_Type */
            jtype[port] = tag[1] <= 3 ? (u8)tag[1] : 0;
        else if (tag[0] == 0x80C00102u) /* SJA_Reinitialize */
            jtype[port] = 0;
        tag += 2;
    }
    return 1;
}
u32 c_GetLanguageSelection(void) { return 2; }      /* LANG_ENGLISH: what a machine without a CD32's own setting says */

u32 c_GetKey(void)
{
    hook();
    quick(keyb, kio, 10, kmat, 16);     /* KBD_READMATRIX: a key held as the window lost the focus is up */
    if (last != 0xFF && !(kmat[last >> 3] & 1u << (last & 7)))
        last = 0xFF;
    return (kmat[12] | (quals() & 0xFF)) << 16 | last;     /* (the qualifiers' keys, 0x60 to 0x67, in their bits' order) */
}
void c_QueryKeys(u16 *q, u32 n)         /* struct KeyQuery: kq_KeyCode, kq_Pressed */
{
    hook();
    quick(keyb, kio, 10, kmat, 16);
    for (; q && n; n--, q += 2)
        q[1] = q[0] < 128 && kmat[q[0] >> 3] & 1u << (q[0] & 7) ? 0xFFFF : 0;
}

static u32 take(struct llint *l, u32 code, u32 data)
{
    if (l->code || !code)
        return 0;
    l->is[8] = 2, l->data = data, l->code = code;
    return (u32)l;
}
u32 c_AddKBInt(u32 code, u32 data)
{
    hook();
    return take(&kb, code, data);
}
void c_RemKBInt(u32 h)
{
    if (h == (u32)&kb)
        kb.code = 0;
}
static void vblank(s32 lvo)             /* AddIntServer, RemIntServer: INTB_VERTB */
{
    u32 r[14] = { [D(0)] = 5, [A(1)] = (u32)&vb };
    zl_call(zl_sys, lvo, r);
}
u32 c_AddVBlankInt(u32 code, u32 data)
{
    if (!take(&vb, code, data))
        return 0;
    P32(vb.is, 14) = data, P32(vb.is, 18) = code;
    vblank(-168);
    return (u32)&vb;
}
void c_RemVBlankInt(u32 h)
{
    if (h != (u32)&vb || !vb.code)
        return;
    vblank(-174);
    vb.code = 0;
}

/* the timer: CIA-B's B or A, else CIA-A's B (all that is free where nothing protects the memory). The runtime's interrupt comes at
 * 50 Hz while none runs (gres.c), which is not the program's */
static u32 icr(s32 lvo)
{
    u32 r[14] = { [D(0)] = tbit, [A(1)] = (u32)&tm };
    return zl_call((void *)tcia, lvo, r);
}
u32 c_AddTimerInt(u32 code, u32 data)
{
    if (!take(&tm, code, data))
        return 0;
    P32(tm.is, 18) = (u32)ll_timer;
    for (int i = 0; i < 3; i++) {
        u32 r[14] = { [A(1)] = (u32)(i < 2 ? "ciab.resource" : "ciaa.resource") };
        tcia = zl_call(zl_sys, -498, r), tbit = i != 1;
        if (tcia && !icr(-6)) {
            tchip = i < 2 ? 0xBFD000 : 0xBFE001;
            return (u32)&tm;
        }
    }
    tm.code = 0;
    return 0;
}
#define CIA(r) (*(volatile u8 *)(tchip + (r)))
#define CR (tbit ? 0xF00u : 0xE00u)
void c_ll_timer(void)
{
    if (!trun)
        return;
    if (trun == 1)
        trun = 0, CIA(CR) &= 0xFE;
    ll_call(tm.code, tm.data, 0);
}
void c_StopTimerInt(u32 h)
{
    if (h == (u32)&tm && tm.code)
        trun = 0, CIA(CR) &= 0xFE;
}
void c_StartTimerInt(u32 h, u32 us, u32 again)
{
    if (h != (u32)&tm || !tm.code)
        return;
    u32 t = us > 90000 ? 0xFFFF : us * 709 / 1000, l = tbit ? 0x600 : 0x400;     /* (PAL's E-clock; NTSC's is 1% faster) */
    t = t ? t : 1;
    CIA(CR) &= tbit ? 0x80 : 0xC0;
    CIA(l) = (u8)t, CIA(l + 0x100) = (u8)(t >> 8);
    CIA(CR) |= again ? 0x11 : 0x19;     /* load, start; once */
    trun = again ? 2 : 1;
}
void c_RemTimerInt(u32 h)
{
    if (h != (u32)&tm || !tm.code)
        return;
    c_StopTimerInt(h);
    icr(-12);
    tm.code = 0;
}

/* ElapsedTime: the seconds since the context's time (which becomes now), 16.16 */
u32 c_ElapsedTime(u32 *ctx)
{
    u32 now[2] = { 0, 0 }, r[14] = { [A(0)] = (u32)now };
    u32 hz = timer ? zl_call(timer, -60, r) : 0;    /* ReadEClock */
    if (!ctx || !hz)
        return 0;
    u32 hi = now[0] - ctx[0] - (now[1] < ctx[1]), lo = now[1] - ctx[1], q = 0, rem = hi;
    ctx[0] = now[0], ctx[1] = now[1];
    if (hi >= hz >> 16)
        return ~0u;
    for (int i = 0; i < 48; i++) {      /* (hi:lo << 16) / hz, a bit at a time */
        rem = rem << 1 | (i < 32 ? lo >> (31 - i) & 1 : 0), q <<= 1;
        if (rem >= hz)
            rem -= hz, q |= 1;
    }
    return q;
}
