/* SPDX-License-Identifier: GPL-2.0-only */
/* Paula audio: a square-wave beep on the left and right channel (0 and 1), for the terminal bell.
 *
 * Paula plays 8-bit signed samples from chip RAM by DMA: AUDxLC (pointer), AUDxLEN (length in words),
 * AUDxPER (clock ticks per sample), AUDxVOL (0-64); the channel's enable bit in DMACON starts it, and
 * it repeats the sample until the bit is cleared. Frequency = clock / (period * samples per cycle), the
 * clock being 3546895 Hz on PAL and 3579545 Hz on NTSC (PAL assumed: the pitch is not critical).
 * Not heard in an emulator without sound, so the driver logs what it saw: after a beep it reports whether
 * the channel raised its end-of-sample interrupt flag (INTREQ bit 7), which only happens if the DMA ran.
 * While the sound server holds Paula (DESIGN D40, drv.c's DRV_PAULA claim) the bell is silent and the kernel touches no
 * audio register; audio_hold stops all four channels when the claim is taken, before ZINE and when it ends.
 */
#include "kernel.h"
#include "hw.h"

#define AUD0LCH   REG16(0xDFF0A0)
#define AUD0LCL   REG16(0xDFF0A2)
#define AUD0LEN   REG16(0xDFF0A4)
#define AUD0PER   REG16(0xDFF0A6)
#define AUD0VOL   REG16(0xDFF0A8)
#define AUD1LCH   REG16(0xDFF0B0)
#define AUD1LCL   REG16(0xDFF0B2)
#define AUD1LEN   REG16(0xDFF0B4)
#define AUD1PER   REG16(0xDFF0B6)
#define AUD1VOL   REG16(0xDFF0B8)
#define DMAF_AUD01 0x0003
#define INTF_AUD0  0x0080
#define WAVE_BYTES 32
#define PAL_CLOCK  3546895u

static signed char *wave;                        /* one cycle of a square wave in chip RAM */
static u32 remaining;                   /* ticks (1/100 s) left of the current beep */
static u32 seen;                        /* end-of-sample flags seen while it ran */
static u32 beeps;
static volatile u8 beep_said;           /* 1: the first beep ended (audio_work says so), 2: said */
static u8 held;                         /* D40: the sound server has Paula */

static void stop(void)
{
    DMACON = DMAF_AUD01;                /* clear: both channels off */
    AUD0VOL = 0;
    AUD1VOL = 0;
}

/* D40: all four channels stopped (volumes first, then their DMA), the bell silent while on */
KCOLD void audio_hold(int on)
{
    u16 m = irq_save();                 /* the tick's audio_tick never sees half of it */
    AUD0VOL = 0;
    AUD1VOL = 0;
    REG16(0xDFF0C8) = 0;               /* AUD2VOL */
    REG16(0xDFF0D8) = 0;               /* AUD3VOL */
    DMACON = 0x000F;
    remaining = 0;
    held = (u8)on;
    irq_restore(m);
}

KCOLD void beep(u32 hz, u32 ms)
{
    if (held)
        return;
    if (!wave) {
        wave = mem_alloc(WAVE_BYTES, MEM_CHIP, 0);
        if (!wave)
            return;
        for (int i = 0; i < WAVE_BYTES; i++)
            wave[i] = i < WAVE_BYTES / 2 ? 100 : -100;
    }
    if (hz < 100) hz = 100;
    if (hz > 4000) hz = 4000;
    u32 per = PAL_CLOCK / (hz * WAVE_BYTES);
    if (per < 124) per = 124;           /* Paula's fastest rate */
    stop();
    AUD0LCH = (u16)((u32)wave >> 16); AUD0LCL = (u16)(u32)wave;
    AUD1LCH = (u16)((u32)wave >> 16); AUD1LCL = (u16)(u32)wave;
    AUD0LEN = AUD1LEN = WAVE_BYTES / 2;
    AUD0PER = AUD1PER = (u16)per;
    AUD0VOL = AUD1VOL = 24;             /* a quarter of full volume */
    INTREQ = INTF_AUD0;
    seen = 0;
    remaining = (ms + 9) / 10;
    DMACON = DMAF_SETCLR | DMAF_MASTER | DMAF_AUD01;
}

/* called from the 100 Hz tick */
void audio_tick(void)
{
    if (!remaining)
        return;
    if (INTREQR & INTF_AUD0) {
        seen++;
        INTREQ = INTF_AUD0;
    }
    if (--remaining == 0) {
        stop();
        if (beeps++ == 0) {             /* once: say whether the hardware did something. Said by kwork (audio_work):
                                         * an interrupt only notes it (audit 2026-12-24 DRV-11: kprintf from the tick
                                         * may wait for the serial port and draw on the screen) */
            beep_said = 1;
            kwork_pending = 1;
        }
    }
}

void audio_work(void)                   /* kwork */
{
    if (beep_said == 1) {
        beep_said = 2;
        kprintf("audio: first beep done, channel 0 end-of-sample flag seen %u time(s)%s\n", seen,
                seen ? "" : " - NO DMA activity");
    }
}
