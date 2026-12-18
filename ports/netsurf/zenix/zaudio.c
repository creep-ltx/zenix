/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's sound (docs/d90-modern-web.md section 9): one sndd PCM stream (DESIGN D40, user/sndlib.c), 8-bit
 * signed stereo on channels 0 (left) and 1 (right), two halves of HALF_MS in chip RAM. snd_write waits while the
 * server's two halves are full, which would stop the window; so, as the media player does (D78 section 7), the sound's
 * place is worked out from the E-clock since the first write at sndd's real rate, and zaudio_room answers only what
 * fits now: up to two halves ahead of what has played. A late page (nothing written while a half played) starts the
 * count again from what it wrote. */
#include <stdint.h>
#include "usys.h"
#include "sndlib.h"
#include "zweb.h"

#define RATE 22050                      /* asked of sndd (period 161 on PAL) */
#define HALF_MS 100

static int snd = -1;
static unsigned rate, eclock, half;     /* sndd's real rate, the E-clock's Hz, frames a half */
static uint32_t t0;                     /* (sys_hrtime) when frame 0 played */
static unsigned long long written;      /* frames written */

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
    struct sndinfo si = {0};
    if (snd >= 0)
        return (int)rate;
    snd = snd_open(RATE, SNDF_STEREO, 64, HALF_MS);
    if (snd < 0) {
        zweb_log("audio: %s", snd_why(snd));
        int e = snd;
        snd = -1;
        return e;
    }
    snd_info(&si, snd);
    rate = si.rate ? si.rate : RATE;
    eclock = si.eclock ? si.eclock : 709379;
    half = (rate * HALF_MS / 1000u + 1) & ~1u;
    written = 0;
    t0 = sys_hrtime();
    return (int)rate;
}

int zaudio_room(void)
{
    if (snd < 0)
        return 0;
    unsigned long long p = played();
    if (p > written) {                  /* (late: what played was silence; the count starts again from here) */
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

void zaudio_close(void)
{
    if (snd >= 0)
        snd_close(snd);
    snd = -1;
}
