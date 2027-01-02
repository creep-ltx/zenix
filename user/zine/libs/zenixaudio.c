/* SPDX-License-Identifier: GPL-2.0-only */
/* zenix.audio: ahi.device's driver for ZINE (docs/d141-ahi.md). AHI mixes; this takes its 16-bit blocks, makes them the
 * signed bytes Paula plays and writes them with audio.device's CMD_WRITE: one channel on the left, one on the right, a few
 * blocks in turn, each mixed again in the soft interrupt its writes come back to. Nothing here knows of Zenix: in a window
 * ZINE's audio.device plays it through the sound server, next to other programs. Written from AHI's documented driver
 * interface (ahi_sub_lib.sfd, libraries/ahi_sub.h, devices/ahi.h: names and numbers) and the RKRM Devices' audio.device. */
#include "zlib.h"

/* struct AHIAudioCtrlDrv */
#define AC_Flags 4
#define AC_PlayerFunc 12
#define AC_MixFreq 28
#define AC_DriverData 36
#define AC_MixerFunc 40
#define AC_BuffSamples 52
#define AC_MaxBuffSamples 60
#define AC_BuffSize 64
#define AC_BuffType 68
#define AC_PreTimer 72                  /* plain functions with the struct in a2; the Hooks at 84 and 88 are AHI 6's only */
#define AC_PostTimer 76
#define AHISF_ERROR 1
#define AHISF_MIXING 2
#define AHISF_TIMING 4
#define AHISF_KNOWSTEREO 8
#define AHISF_PLAY 1
#define AHIE_NOMEM 1
#define AHIE_UNKNOWN 5
#define AHIST_S16S 3
#define DB(n) (0x80000000u + (n))

/* struct IOAudio, devices/audio.h */
#define IOA_SIZE 68
#define CMD_WRITE 3
#define CMD_STOP 6
#define CMD_START 7
#define CMD_FLUSH 8
#define ADIOF_PERVOL 0x10
#define CLOCK 3546895u                  /* PAL's; an NTSC machine plays a hundredth faster */
#define MINPER 124
#ifndef BLOCKS
#define BLOCKS 3                        /* of 40 ms, written in turn (docs/d141-ahi.md 4: two were too few) */
#endif

struct drv {
    u8 port[34], sint[22];              /* the writes' reply port: PA_SOFTINT, and its struct Interrupt */
    u32 rate, per, block, size;         /* frames in a block, at least and at most */
    u8 *ac, *mix;                       /* the AHIAudioCtrlDrv; AHI's own block */
    s8 *out;                            /* the bytes: BLOCKS blocks of two sides */
    u8 io[1 + 2 * BLOCKS][IOA_SIZE];    /* 0: the channels and what is for both; then left, right, left, right... */
    u8 left[BLOCKS], on;                /* writes of a block not back yet; playing */
    u8 odd;                             /* a frame is over from the last block (a write has an even length) */
    s8 over[2];
};
u32 za_hook(void *hook, void *object, void *message);
u32 za_timer(u32 func, void *ac);
static const u16 rates[] = { 11025, 16000, 22050, 27778 };
#define NRATE ((s32)(sizeof rates / sizeof rates[0]))

static u32 sys(s32 lvo, u32 d0, u32 d1, void *a0, void *a1)
{
    u32 r[14] = { [D(0)] = d0, [D(1)] = d1, [A(0)] = (u32)a0, [A(1)] = (u32)a1 };
    return zl_call(zl_sys, lvo, r);
}
#define Disable() sys(-120, 0, 0, 0, 0)
#define Enable() sys(-126, 0, 0, 0, 0)
#define OpenDevice(n, io) ((s8)sys(-444, 0, 0, (void *)(n), io))
#define CloseDevice(io) sys(-450, 0, 0, 0, io)
#define AbortIO(io) sys(-480, 0, 0, 0, io)
#define GetMsg(p) ((u8 *)sys(-372, 0, 0, p, 0))
static void begin(u8 *io)               /* BeginIO: the device's own, which leaves io_Flags as they are */
{
    u32 r[14] = { [A(1)] = (u32)io };
    zl_call((void *)P32(io, 20), -30, r);
}
static void both(struct drv *v, u32 cmd)        /* a command for the two channels, done at once */
{
    P16(v->io[0], 28) = (u16)cmd, P8(v->io[0], 30) = 1;
    begin(v->io[0]);
}

/* one block: as many of AHI's passes as fill it, each with the program's player called first. -> frames */
static u32 fill(struct drv *v, int k)
{
    u8 *ac = v->ac;
    u32 n = 0;
    s8 *l = v->out + 2 * (u32)k * v->size, *r = l + v->size;
    if (v->odd)
        *l++ = v->over[0], *r++ = v->over[1], n = 1;
    while (n < v->block) {
        u32 skip = P32(ac, AC_PreTimer) ? za_timer(P32(ac, AC_PreTimer), ac) & 0xFFFF : 0;
        if (P32(ac, AC_PlayerFunc))
            za_hook((void *)P32(ac, AC_PlayerFunc), ac, 0);
        u32 m = P32(ac, AC_BuffSamples);
        if (n + m > v->size)
            m = v->size - n;
        if (!skip)
            za_hook((void *)P32(ac, AC_MixerFunc), ac, v->mix);
        if (P32(ac, AC_PostTimer))
            za_timer(P32(ac, AC_PostTimer), ac);
        const s8 *s = (const s8 *)v->mix;       /* the high byte of each word */
        u32 i;
        if (skip)
            for (i = m; i; i--)
                *l++ = 0, *r++ = 0;
        else if (P32(ac, AC_BuffType) == AHIST_S16S)
            for (i = m; i; i--)
                *l++ = s[0], *r++ = s[2], s += 4;
        else
            for (i = m; i; i--)
                *l++ = *r++ = s[0], s += 2;
        n += m;
        if (!m)                         /* (no pass at all: silence) */
            for (; n < v->block; n++)
                *l++ = *r++ = 0;
    }
    v->odd = n & 1;
    v->over[0] = l[-1], v->over[1] = r[-1];
    return n & ~1u;
}
static void send(struct drv *v, int k)  /* block k mixed and written */
{
    u32 n = fill(v, k);
    v->left[k] = 2;
    for (int i = 0; i < 2; i++) {
        u8 *io = v->io[1 + 2 * k + i];
        P8(io, 30) = ADIOF_PERVOL;
        P32(io, 24) = P32(v->io[0], 24) & (i ? 6u : 9u);        /* channels 0 and 3 are on the left */
        P32(io, 34) = (u32)(v->out + (2 * (u32)k + (u32)i) * v->size), P32(io, 38) = n;
        begin(io);
    }
}
/* the soft interrupt: a write has come back. Its block's second one back: the block filled again */
void za_soft(void);
void c_soft(struct drv *v)
{
    for (u8 *io; (io = GetMsg(v->port));) {
        u32 i = (u32)(io - v->io[1]) / IOA_SIZE, k = i >> 1;
        if (i < 2 * BLOCKS && v->on && v->left[k] && !--v->left[k])
            send(v, (int)k);
    }
}

u32 c_AllocAudio(u32 *tags, u8 *ac)
{
    (void)tags;
    static const u8 pairs[] = { 3, 5, 10, 12 };
    struct drv *v = (struct drv *)AllocVec(sizeof *v, MEMF_PUBLIC | MEMF_CLEAR);
    P32(ac, AC_DriverData) = (u32)v;
    if (!v)
        return AHISF_ERROR;
    u32 f = P32(ac, AC_MixFreq);
    f = f < 9860 ? 9860 : f > 28000 ? 28000 : f;
    v->per = (CLOCK + f / 2) / f;
    if (v->per < MINPER)
        v->per = MINPER;
    v->rate = (CLOCK + v->per / 2) / v->per;
    v->ac = ac;
    P32(ac, AC_MixFreq) = v->rate;
    u8 *p = v->port, *m = v->io[0];
    P8(p, 8) = 4, P8(p, 14) = 1, P32(p, 16) = (u32)v->sint;     /* NT_MSGPORT, PA_SOFTINT, mp_SoftInt */
    P32(p, 20) = (u32)(p + 24), P32(p, 28) = (u32)(p + 20);     /* an empty list */
    P8(v->sint, 8) = 2, P32(v->sint, 14) = (u32)v, P32(v->sint, 18) = (u32)za_soft;
    P32(m, 14) = (u32)p, P16(m, 18) = IOA_SIZE;
    P8(m, 9) = 60;                                              /* ln_Pri */
    P32(m, 34) = (u32)pairs, P32(m, 38) = sizeof pairs;
    if (OpenDevice("audio.device", m)) {
        P32(m, 20) = 0;
        return AHISF_ERROR;
    }
    for (int i = 1; i < 1 + 2 * BLOCKS; i++) {
        zl_copy(v->io[i], m, IOA_SIZE);
        P16(v->io[i], 28) = CMD_WRITE;
        P16(v->io[i], 42) = (u16)v->per, P16(v->io[i], 44) = 64, P16(v->io[i], 46) = 1;
    }
    return AHISF_MIXING | AHISF_TIMING | AHISF_KNOWSTEREO;
}
static void stop(struct drv *v)
{
    if (!v || !v->mix)
        return;
    Disable();
    v->on = 0;
    Enable();
    both(v, CMD_FLUSH);                 /* the writes come back, and c_soft takes them */
    FreeVec(v->mix), FreeVec(v->out);
    v->mix = 0;
}
void c_FreeAudio(u8 *ac)
{
    struct drv *v = (struct drv *)P32(ac, AC_DriverData);
    stop(v);
    if (v && P32(v->io[0], 20))
        CloseDevice(v->io[0]);
    FreeVec(v);
    P32(ac, AC_DriverData) = 0;
}
void c_Disable(void) { Disable(); }
void c_Enable(void) { Enable(); }
u32 c_Start(u32 what, u8 *ac)
{
    struct drv *v = (struct drv *)P32(ac, AC_DriverData);
    if (!(what & AHISF_PLAY))
        return AHIE_UNKNOWN;                            /* (no recording) */
    stop(v);
    v->block = v->rate / 25;                            /* 40 ms, as the sound server's halves */
    v->size = (v->block + P32(ac, AC_MaxBuffSamples) + 7) & ~3u;
    /* the bytes in chip RAM: with the whole machine Paula reads them there */
    v->mix = (u8 *)AllocVec((P32(ac, AC_BuffSize) + 71) & ~7u, MEMF_PUBLIC | MEMF_CLEAR);
    v->out = (s8 *)AllocVec(2 * BLOCKS * v->size, 2 | MEMF_CLEAR);
    if (!v->mix || !v->out) {
        FreeVec(v->mix), FreeVec(v->out);
        v->mix = 0;
        return AHIE_NOMEM;
    }
    both(v, CMD_STOP);                                  /* the two sides start together, when all blocks are there */
    Disable();
    v->on = 1, v->odd = 0;
    for (int k = 0; k < BLOCKS; k++)
        send(v, k);
    Enable();
    both(v, CMD_START);
    return 0;
}
void c_Stop(u32 what, u8 *ac)
{
    if (what & AHISF_PLAY)
        stop((struct drv *)P32(ac, AC_DriverData));
}
u32 c_GetAttr(u32 tag, s32 arg, u32 def)
{
    switch (tag) {
    case DB(110): return 8;                             /* AHIDB_Bits */
    case DB(115): return (u32)NRATE;                    /* AHIDB_Frequencies */
    case DB(117): return rates[arg < 0 ? 0 : arg >= NRATE ? NRATE - 1 : arg];
    case DB(124): {                                     /* AHIDB_Index: the nearest */
        s32 b = 0;
        for (s32 i = 1; i < NRATE; i++)
            if (arg * 2 > rates[i - 1] + rates[i])
                b = i;
        return (u32)b;
    }
    case DB(118): return (u32)"Zenix";
    case DB(119): return (u32)"GPL-2.0-only";
    case DB(120): return (u32)"zenix.audio 4.1 (2.1.2027)\r\n";
    case DB(121): return (u32)"Through Zenix's sound server";
    case DB(114):                                       /* AHIDB_Record, AHIDB_FullDuplex */
    case DB(129): return 0;
    case DB(125): return 1;                             /* AHIDB_Realtime */
    case DB(139): return 1;                             /* AHIDB_Outputs, and its name */
    case DB(141): return (u32)"Zenix";
    }
    return def;
}
