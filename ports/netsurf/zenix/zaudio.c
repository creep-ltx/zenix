/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's sound (docs/d90-modern-web.md section 9): one sndd PCM stream (DESIGN D40, user/sndlib.c), 8-bit
 * signed stereo on channels 0 (left) and 1 (right), two halves of HALF_MS in chip RAM. snd_write waits while the
 * server's halves are full, which would stop the window (its pictures, its keys, the page's own mixer); so zaudio_room
 * answers only what fits now.
 * (D118) What fits is sndd's to say: SND_INFO with the stream's handle answers (since D118) the frames it takes now
 * without holding the write, the frames it has not played yet and its gaps. sndd plays one half while the next is
 * filled, so the bytes may reach to the end of the half after the one playing. Before D118 this file worked it out
 * from the E-clock as "two halves ahead of what has played", which promised the part of the playing half already
 * heard: sndd held that much of every write until the half ended and the browser waited in snd_write (up to a half,
 * 800 ms; on the PiStorm a third of the cracktro's time, its pictures and its mixer stopped, the sound breaking every
 * 2.4 s); and a gap sndd filled with silence moved its halves a whole half from where the clock said. An older sndd
 * (32-byte answers) gets the clock's guess in whole halves, set right whenever a write waited (it returns as a half
 * starts: the media player's way, D78 12.1).
 * (D95) A page late again and again (a slow frame holding the window while the sound ran dry) gets a stream with
 * halves twice as long, up to HALF_MAX_MS: latency traded for sound without gaps. */
#include <stdint.h>
#include "usys.h"
#include "sndlib.h"
#include "zweb.h"

#define RATE 11025                      /* asked of sndd (period 322 on PAL; D103: half of 22,050) */
#define HALF_MS 100                     /* at first */
#define HALF_MAX_MS 800                 /* (two halves: 70 KB of chip RAM at 22 kHz) */
#define LATE_MAX 2                      /* late this often with one half size: the next */

static int snd = -1;
static int asks;                        /* (D118) sndd answers SND_INFO's room and ahead */
static unsigned rate, eclock, half;     /* sndd's real rate, the E-clock's Hz, frames a half */
static unsigned half_ms, lates, gaps;   /* gaps: sndd's count of this stream's */
/* the clock's guess (an older sndd) */
static uint32_t t0;                     /* (sys_hrtime) when frame 0 played */
static int started;                     /* sndd plays: half 0 was filled */
static unsigned long long written;      /* frames written, and the silence sndd put in after a late page */

static int reopen(unsigned ms)
{
    struct sndinfo si = {0};
    snd = snd_open(RATE, SNDF_STEREO, 64, ms);
    if (snd < 0)
        return snd;
    asks = snd_info(&si, snd) >= SNDINFO_D118 && si.half;
    rate = si.rate ? si.rate : RATE;
    eclock = si.eclock ? si.eclock : 709379;
    half = asks ? si.half : (rate * ms / 1000u + 1) & ~1u;
    half_ms = ms;
    lates = gaps = 0;
    written = 0;
    started = 0;
    return 0;
}

/* (an older sndd) frames played since t0; the E-clock's 32 bits wrap after about 100 minutes: every minute t0 moves
 * on by whole halves, so the halves keep their places */
static unsigned long long played(void)
{
    if (!started)
        return 0;
    uint32_t d = sys_hrtime() - t0;
    if (d > eclock * 60u) {
        unsigned long long f = (unsigned long long)d * rate / eclock, k = f / half * half;
        if (k > written / half * half)
            k = written / half * half;
        t0 += (uint32_t)(k * eclock / rate);
        written -= k;
        d = sys_hrtime() - t0;
    }
    return (unsigned long long)d * rate / eclock;
}

int zaudio_open(void)
{
    if (snd >= 0)
        return (int)rate;
    int e = reopen(HALF_MS);
    if (e < 0) {
        zweb_log("audio: %s", snd_why(e));
        snd = -1;
        return e;
    }
    return (int)rate;
}

/* a gap: said, and after LATE_MAX of them longer halves -> 1 the stream was opened again */
static int late(unsigned ms)
{
    if (ms)
        zweb_log("audio: the page was late: %u ms of silence", ms);
    else
        zweb_log("audio: the page was late: a gap in the sound");
    if (++lates < LATE_MAX || half_ms >= HALF_MAX_MS)
        return 0;
    unsigned nms = half_ms * 2 < HALF_MAX_MS ? half_ms * 2 : HALF_MAX_MS, r0 = rate;
    snd_close(snd);
    if (reopen(nms) < 0 || rate != r0) {    /* (the page's context keeps its rate) */
        zweb_log("audio: no stream with %u ms halves", nms);
        zaudio_close();
        return 1;
    }
    zweb_log("audio: the page was late: halves of %u ms now", nms);
    return 1;
}

int zaudio_room(void)
{
    if (snd < 0)
        return 0;
    if (asks) {
        struct sndinfo si = {0};
        if (snd_info(&si, snd) < (int)SNDINFO_D118)
            return 0;
        if (si.late != gaps) {          /* (sndd filled a half's end with silence) */
            gaps = si.late;
            if (late(0) && snd < 0)
                return 0;
            if (snd_info(&si, snd) < (int)SNDINFO_D118)
                return 0;
            gaps = si.late;
        }
        return (int)si.room;
    }
    if (!started)                       /* (half 0, then half 1 behind it) */
        return written >= 2ull * half ? 0 : (int)(2ull * half - written);
    unsigned long long p = played();
    if (p > written) {                  /* (late: what played was silence) */
        if (late((unsigned)((p - written) * 1000 / rate)))
            return snd < 0 ? 0 : (int)(2ull * half);
        if (p / half >= (written + half - 1) / half + 3) {
            started = 0;                /* (four silent halves: sndd rests, and starts again when half 0 is full) */
            written = 0;
            return (int)(2ull * half);
        }
        written = (p / half + 1) * half;    /* the half playing was sealed with silence: the next bytes begin the next */
    }
    unsigned long long most = (p / half + 2) * half;
    return written >= most ? 0 : (int)(most - written);
}

int zaudio_write(const signed char *lr, unsigned frames)
{
    if (snd < 0)
        return -1;
    uint32_t tw = sys_hrtime();
    int r = snd_write(snd, lr, frames * 2);
    if (r < 0) {
        zweb_log("audio: %s", snd_why(r));
        zaudio_close();
        return r;
    }
    if (asks)
        return 0;
    if (started && sys_hrtime() - tw > eclock / 200) {
        /* sndd held the write and took the rest when a half freed: as the half before the last one this write
         * reaches started playing */
        unsigned long long j = (written + frames - 1) / half;
        if (j >= 1)
            t0 = sys_hrtime() - (uint32_t)((j - 1) * half * eclock / rate);
    }
    if (!started && written < half && written + frames >= half) {
        started = 1;                    /* half 0 full: sndd started playing it during this write */
        t0 = sys_hrtime();
    }
    written += frames;
    return 0;
}

/* (D103) how full the lead is, in per cent of two halves (-1: no stream): below half, the page's pictures wait
 * (runtime.js's requestAnimationFrame asks), so the mixer gets the time first */
int zaudio_lead(void)
{
    if (snd < 0 || !half)
        return -1;
    unsigned long long ahead;
    if (asks) {
        struct sndinfo si = {0};
        if (snd_info(&si, snd) < (int)SNDINFO_D118)
            return -1;
        ahead = si.ahead;
    } else {
        unsigned long long p = played();
        ahead = written > p ? written - p : 0;
    }
    return ahead >= 2ull * half ? 100 : (int)(ahead * 100 / (2ull * half));
}

void zaudio_close(void)
{
    if (snd >= 0)
        snd_close(snd);
    snd = -1;
}
