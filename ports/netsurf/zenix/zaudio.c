/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's sound (docs/d90-modern-web.md section 9): one sndd PCM stream (DESIGN D40, user/sndlib.c), 8-bit
 * signed stereo on channels 0 (left) and 1 (right), two halves of HALF_MS in chip RAM. snd_write waits while the
 * server's two halves are full, which would stop the window; so, as the media player does (D78 section 7), the sound's
 * place is worked out from the E-clock since the first write at sndd's real rate, and zaudio_room answers only what
 * fits now: up to two halves ahead of what has played. A late page (nothing written while a half played) starts the
 * count again from what it wrote.
 * (D95) A page late again and again (a slow frame holding the window while the sound ran dry: the cracktro on a
 * PiStorm) gets a stream with halves twice as long, up to HALF_MAX_MS: latency traded for sound without gaps. sndd
 * plays whole halves, so the lead is always the two halves. */
#include <stdint.h>
#include "usys.h"
#include "sndlib.h"
#include "zweb.h"

#define RATE 11025                      /* asked of sndd (period 322 on PAL; D103: half of 22,050) */
#define HALF_MS 100                     /* at first */
#define HALF_MAX_MS 800                 /* (two halves: 70 KB of chip RAM at 22 kHz) */
#define LATE_MAX 2                      /* late this often with one half size: the next */

static int snd = -1;
static unsigned rate, eclock, half;     /* sndd's real rate, the E-clock's Hz, frames a half */
static uint32_t t0;                     /* (sys_hrtime) when frame 0 played */
static unsigned long long written;      /* frames written */
static unsigned half_ms, lates;

static int reopen(unsigned ms)
{
    struct sndinfo si = {0};
    snd = snd_open(RATE, SNDF_STEREO, 64, ms);
    if (snd < 0)
        return snd;
    snd_info(&si, snd);
    rate = si.rate ? si.rate : RATE;
    eclock = si.eclock ? si.eclock : 709379;
    half = (rate * ms / 1000u + 1) & ~1u;
    half_ms = ms;
    lates = 0;
    written = 0;
    t0 = sys_hrtime();
    return 0;
}

/* frames played since t0 (the E-clock's 32 bits wrap after about 100 minutes: t0 moves on while playing) */
static unsigned long long played(void)
{
    uint32_t d = sys_hrtime() - t0;
    if (d > eclock * 60u) {             /* (a minute on: the base moved, the count kept) */
        unsigned long long f = (unsigned long long)d * rate / eclock;
        t0 += d;
        written -= f < written ? f : written;
        return 0;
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

int zaudio_room(void)
{
    if (snd < 0)
        return 0;
    unsigned long long p = played();
    if (p > written) {                  /* (late: what played was silence; the count starts again from here) */
        if (written)
            zweb_log("audio: the page was late: %lu ms of silence", (unsigned long)((p - written) * 1000 / rate));
        if (written && ++lates >= LATE_MAX && half_ms < HALF_MAX_MS) {
            unsigned ms = half_ms * 2 < HALF_MAX_MS ? half_ms * 2 : HALF_MAX_MS, r0 = rate;
            snd_close(snd);
            if (reopen(ms) < 0 || rate != r0) {     /* (the page's context keeps its rate) */
                zweb_log("audio: no stream with %u ms halves", ms);
                zaudio_close();
                return 0;
            }
            zweb_log("audio: the page was late: halves of %u ms now", ms);
            return (int)(2ull * half);
        }
        t0 = sys_hrtime();
        written = 0;
        p = 0;
    }
    unsigned long long ahead = written - p, most = 2ull * half;
    return ahead >= most ? 0 : (int)(most - ahead);
}

int zaudio_write(const signed char *lr, unsigned frames)
{
    if (snd < 0)
        return -1;
    int r = snd_write(snd, lr, frames * 2);
    if (r < 0) {
        zweb_log("audio: %s", snd_why(r));
        zaudio_close();
        return r;
    }
    written += frames;
    return 0;
}

/* (D103) how full the lead is, in per cent of its two halves (-1: no stream): below half, the page's pictures wait
 * (runtime.js's requestAnimationFrame asks), so the mixer gets the time first */
int zaudio_lead(void)
{
    if (snd < 0 || !half)
        return -1;
    unsigned long long p = played(), ahead = written > p ? written - p : 0;
    return ahead >= 2ull * half ? 100 : (int)(ahead * 100 / (2ull * half));
}

void zaudio_close(void)
{
    if (snd >= 0)
        snd_close(snd);
    snd = -1;
}
