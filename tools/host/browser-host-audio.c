/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/browser-host-test.sh's sound for zenith-web-js's Web Audio (DESIGN D90, docs/d90-modern-web.md section 12):
 * zaudio.c's four calls on the PC. A pretend stream at 22,050 Hz that takes 2,048 frames whenever it is asked (no
 * clock: the test runs as fast as the page renders), counting what reaches it. At the program's end it says
 *   "audio FRAMES NONZERO SUMABS LEFTONLY RIGHTONLY CROSSINGS"
 * (frames written, frames not silent, the sum of |sample| of both channels, frames with sound on one side only, and
 * the left channel's sign changes: a 441 Hz square wave crosses 882 times a second). */
#include <stdio.h>
#include <stdlib.h>
#include "zweb.h"

static int open_;
static unsigned long long frames, nonzero, sumabs, lonly, ronly, cross;
static int last;

static void report(void)
{
    if (frames)
        printf("audio %llu %llu %llu %llu %llu %llu\n", frames, nonzero, sumabs, lonly, ronly, cross);
}

int zaudio_open(void)
{
    static int once;
    if (!once) {
        once = 1;
        atexit(report);
    }
    if (getenv("NOSOUND"))
        return -16;                     /* (as sndd answers when the channels are in use) */
    open_ = 1;
    return 22050;
}

int zaudio_room(void)
{   /* (D103: AUDIOBEHIND=1, a sound that never catches up: nothing taken, the lead stays low) */
    return open_ && !getenv("AUDIOBEHIND") ? 2048 : 0;
}

int zaudio_write(const signed char *lr, unsigned n)
{
    if (!open_)
        return -1;
    for (unsigned i = 0; i < n; i++) {
        int l = lr[2 * i], r = lr[2 * i + 1];
        frames++;
        if (l || r) nonzero++;
        sumabs += (unsigned)abs(l) + (unsigned)abs(r);
        if (l && !r) lonly++;
        if (r && !l) ronly++;
        if ((l > 0 && last < 0) || (l < 0 && last > 0)) cross++;
        if (l) last = l;
    }
    if (frames > 22050ull * 60) {        /* (a minute of sound: enough) */
        open_ = 0;
        return -1;
    }
    return 0;
}

void zaudio_close(void) { open_ = 0; }

/* (D103) the lead: full, or (AUDIOBEHIND=1) always behind, so the page's frames wait for the sound */
int zaudio_lead(void) { return !open_ ? -1 : getenv("AUDIOBEHIND") ? 10 : 100; }
