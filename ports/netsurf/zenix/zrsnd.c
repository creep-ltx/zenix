/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote's sound (DESIGN D124, docs/d124-remote-full.md section 6). The render server captures the page's
 * sound and sends it in pieces of 40 ms (S_AUDIO): 8-bit signed stereo at 11,025 Hz, written to sndd as it is
 * (zaudio.c's format), or IMA ADPCM (4 bits a sample) decoded here. The pieces wait in a ring of one second (made at
 * the first piece) and go to one sndd stream as it takes them (SND_INFO's room: the window never waits in a write),
 * after every message the viewer handles. In step with the picture: each piece and each picture carry the server's
 * time of their capture; while pictures come the sound waits for the picture when it is early and drops what is
 * more than 150 ms late, at most a second behind; with no picture moving it plays at once. F8 mutes (the server then
 * sends nothing), Shift+F8 and Shift+F9 the volume. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#define ZENIX_LIBC 1
#include "usys.h"
#include "sndlib.h"
#include "zt.h"
#include "zset.h"
#include "zweb.h"
#include "zrint.h"
#include "zrdec.h"

#define RATE 11025
#define RING (RATE * 2)                 /* one second of stereo bytes */
#define HALF_MS 300                     /* at first: two halves, 600 ms in sndd */
#define HALF_MAX_MS 600                 /* a gap in sndd doubles them up to this (1.2 s, 26 KB of chip RAM): a 14 MHz
                                         * 68020's decode of a whole moving view, about 0.75 s, starved 200 ms halves
                                         * and a third of the sound was lost (FS-UAE, 2026-12-22) */
#define LATE_MS 150
/* a new stream's first bytes wait in the ring until it holds a half and a half more: sndd starts the stream when half 0
 * is full, and half 1 must then fill in one half's time; at the network's own pace that is just too late, so every
 * stream began with a gap and, the halves doubled, a second break (the real A1200, 2026-12-23: 2 of 2 runs) */
#define PRIME(ms) ((ms) * 3u / 2u * (RATE * 2u) / 1000u)

static int snd = -1, asked, muted, vol = -1;
static unsigned half_ms = HALF_MS, gaps_seen, regrown;
static unsigned long long opened_at;    /* (-v) the stream's start: its figures said once after 30 s */
static int said30;
static int primed;                      /* the stream has had its first bytes (see PRIME) */
static signed char *ring;
static unsigned head, fill;             /* the ring's first byte, its bytes */
static unsigned long tail_at;           /* the server's time (ms) just after the ring's last byte */
static unsigned long long pic_seen;     /* (local us) when a picture was last shown */
static long pic_lag = -1;               /* a picture's delay (local ms - its capture's server ms), smoothed */
static long pic_gap = 10000;            /* the time between pictures (ms), smoothed */
static unsigned long pieces, dropped, waited;
/* (-v) the last 10 s: the longest time between two looks at sndd, the least sound sndd had ahead, its gaps with bytes
 * waiting in the ring (the viewer late) and with none (the network late), the waits for the picture */
static unsigned long long d_t0, d_last;
static unsigned d_maxgap, d_minahead = ~0u, d_late_full, d_late_empty, d_lastlate;
static unsigned long d_waited;
static unsigned d_slow, d_slow_what, d_maxcall;    /* (-v) the longest single step of the viewer (us) and what it was */

void zrsnd_note(int what, unsigned long long us)
{
    if (us > d_slow) { d_slow = (unsigned)us; d_slow_what = (unsigned)what; }
}

static unsigned long now_ms(void) { return (unsigned long)(zr_now_us() / 1000u); }

static void ask(int on)
{
    unsigned char b[6];
    b[0] = (unsigned char)on;
    put16(b + 1, RATE);
    b[3] = 2;
    b[4] = (unsigned char)(zweb_set.render_sound == 2 ? 1 : 0);
    zr_send(C_SOUND, b, 5);
    asked = on;
}

static int open_stream(void)
{
    if (snd >= 0) return 0;
    if (vol < 0) vol = zweb_set.render_volume;
    int h = snd_open(RATE, SNDF_STEREO, (unsigned)vol, half_ms);
    if (h < 0) {
        zweb_log("sound: %s", snd_why(h));
        return h;
    }
    struct sndinfo si;
    memset(&si, 0, sizeof si);
    if (snd_info(&si, h) < (int)SNDINFO_D118) {     /* (an sndd before D118 cannot say its room: no sound) */
        snd_close(h);
        zweb_log("sound: the sound server is too old");
        return -ENOSYS;
    }
    snd = h;
    gaps_seen = si.late;
    d_lastlate = si.late;               /* (-v: a stream's own count: a new one starts again, no wrap below it) */
    primed = 0;
    if (!opened_at) opened_at = zr_now_us();
    return 0;
}

void zrsnd_start(void)
{
    if (!zweb_set.render_sound || muted) return;
    ask(1);                             /* (sndd's channels are taken when the page's first sound comes: want_stream) */
}

/* sndd's stream from the page's first sound until it has been silent for IDLE_MS (the server sends no silence): before
 * 2026-12-25 an open page held two of Paula's channels all the time, a silent one too, and a module could not play
 * (or, playing first, was called a sound server not running). Refused: said once, tried again every IDLE_MS */
#define IDLE_MS 5000u
static unsigned long piece_at, refused_at;
static int refused;
static int want_stream(void)
{
    piece_at = now_ms();
    if (snd >= 0) return 0;
    if (refused && piece_at - refused_at < IDLE_MS) return -1;
    int r = open_stream();
    if (r < 0) {
        if (r != refused) zweb_status("No sound: %s", snd_why(r));
        refused = r;
        refused_at = piece_at;
        return -1;
    }
    refused = 0;
    return 0;
}
static void rest_stream(void)           /* (nothing waits to be played) */
{
    if (snd < 0 || now_ms() - piece_at < IDLE_MS) return;
    snd_close(snd);
    snd = -1;
    zweb_log("sound: the page is silent, the channels given back");
}

void zrsnd_end(void)
{
    unsigned gaps = 0;
    if (snd >= 0) {
        struct sndinfo si;
        memset(&si, 0, sizeof si);
        if (snd_info(&si, snd) >= (int)SNDINFO_D118) gaps = si.late;
        snd_close(snd);
    }
    snd = -1;
    head = fill = 0;
    asked = 0;
    refused = 0;
    pic_lag = -1;
    pic_gap = 10000;
    if (pieces) zweb_log("sound: %lu pieces, %lu bytes dropped late, %lu waits for the picture, %u gaps in sndd, "
                         "halves of %u ms", pieces, dropped, waited, gaps + regrown, half_ms);
    regrown = 0;
    opened_at = 0;
    said30 = 0;
    pieces = dropped = waited = 0;
}

/* n bytes into the ring (a full ring: the oldest go): two copies at most, no per-byte arithmetic (a 68020 pays for a
 * division a byte: a third of the machine at 22 KB a second, FS-UAE 2026-12-22) */
static void put_bytes(const signed char *v, unsigned n)
{
    if (n > RING) { v += n - RING; dropped += n - RING; n = RING; }
    if (fill + n > RING) {
        unsigned d = fill + n - RING;
        head += d; if (head >= RING) head -= RING;
        fill -= d;
        dropped += d;
    }
    unsigned at = head + fill;
    if (at >= RING) at -= RING;
    unsigned run = RING - at < n ? RING - at : n;
    memcpy(ring + at, v, run);
    memcpy(ring, v + run, n - run);
    fill += n;
}

int zrsnd_message(int t, const unsigned char *p, int n)
{
    if (t == S_SOUND) {
        if (n < 3) return -1;
        int l = (int)get16(p + 1);
        if (l > n - 3) l = n - 3;
        if (p[0] == 2) {
            zweb_status("No sound: %.*s", l, (const char *)p + 3);
            zweb_log("sound refused: %.*s", l, (const char *)p + 3);
            asked = 0;
        } else
            zweb_log("sound %s", p[0] ? "on" : "off");
        return 0;
    }
    if (n < 10) return -1;
    unsigned long at = get32(p);
    int coding = p[4], ch = p[5], frames = (int)get16(p + 8), k = 10;
    if (ch != 2 || get16(p + 6) != RATE || frames > RATE) return 0;     /* (not what was asked: skipped) */
    if (!asked || want_stream() < 0) return 0;
    if (!ring && !(ring = malloc(RING))) return 0;
    pieces++;
    if (coding == 0) {
        if (n - k < frames * 2) return -1;
        put_bytes((const signed char *)p + k, (unsigned)frames * 2);
    } else if (coding == 1) {
        if (n - k < 8 + frames) return -1;
        int pred[2], ix[2];
        for (int c = 0; c < 2; c++) {
            pred[c] = (short)get16(p + k);
            ix[c] = p[k + 2] > 88 ? 88 : p[k + 2];
            k += 4;
        }
        signed char out[256];
        for (int i = 0; i < frames * 2; i += 256) {     /* (a piece of 40 ms is 882 samples: decoded 256 at a time) */
            int m = frames * 2 - i < 256 ? frames * 2 - i : 256;
            zr_adpcm(p + k + i / 2, m, 2, pred, ix, out);
            put_bytes(out, (unsigned)m);
        }
    } else
        return 0;
    tail_at = at + (unsigned long)frames * 1000u / RATE;
    zrsnd_pump();
    return 0;
}

void zrsnd_frame(unsigned long at, int shown)
{
    if (!shown) return;
    unsigned long long t = zr_now_us();
    long lag = (long)(t / 1000u - at);
    if (pic_lag >= 0) {
        long gap = (long)((t - pic_seen) / 1000u);
        pic_gap = (pic_gap * 3 + gap) / 4;
    }
    pic_lag = pic_lag < 0 ? lag : (pic_lag * 15 + lag) / 16;
    pic_seen = t;
}

void zrsnd_pump(void)
{
    static unsigned long long last, called;
    if (zweb_verbose && snd >= 0) {     /* (-v) the longest time between two calls, the ring empty or not */
        unsigned long long c = zr_now_us();
        if (called && c - called > d_maxcall) d_maxcall = (unsigned)(c - called);
        called = c;
    }
    if (snd < 0) return;
    if (!fill) { rest_stream(); return; }
    unsigned long long t = zr_now_us();
    if (t - last < 20000 && fill < RING / 2) return;    /* (sndd asked at most every 20 ms: each is a message) */
    last = t;
    struct sndinfo si;
    memset(&si, 0, sizeof si);
    if (snd_info(&si, snd) < (int)SNDINFO_D118) return;
    if (zweb_verbose) {
        if (!d_t0) { d_t0 = t; d_lastlate = si.late; }
        if (d_last && t - d_last > d_maxgap) d_maxgap = (unsigned)(t - d_last);
        d_last = t;
        if (si.ahead < d_minahead) d_minahead = si.ahead;
        if (si.late != d_lastlate) {
            if (fill >= RATE * 2 / 5) d_late_full += si.late - d_lastlate; else d_late_empty += si.late - d_lastlate;
            d_lastlate = si.late;
        }
        if (t - d_t0 >= 10000000u) {
            zweb_log("sound 10 s: %lu pieces, gaps %u with 200 ms waiting + %u without, %lu waits for the picture, "
                     "longest between looks %u ms (calls %u ms), least ahead %u ms, ring %u ms, halves %u ms, longest step %u ms "
                     "(%u)", pieces, d_late_full, d_late_empty, waited - d_waited, d_maxgap / 1000, d_maxcall / 1000,
                     d_minahead * 1000u / RATE, fill * 500u / RATE, half_ms, d_slow / 1000, d_slow_what);
            d_t0 = t; d_maxgap = 0; d_slow = 0; d_maxcall = 0; d_minahead = ~0u; d_late_full = d_late_empty = 0; d_waited = waited;
        }
    }
    if (si.late != gaps_seen && half_ms < HALF_MAX_MS) {  /* a gap: longer halves (zaudio.c's rule) */
        regrown += si.late - gaps_seen;
        half_ms *= 2;
        if (half_ms > HALF_MAX_MS) half_ms = HALF_MAX_MS;
        snd_close(snd);
        snd = -1;
        if (open_stream() < 0) return;
        zweb_log("sound: a gap in sndd: halves of %u ms now", half_ms);
        if (snd_info(&si, snd) < (int)SNDINFO_D118) return;
    }
    if (!said30 && opened_at && t - opened_at > 30000000u) {   /* (-v: the tests read the steady part's figures) */
        said30 = 1;
        zweb_log("sound after 30 s: %lu pieces, %lu bytes dropped late, %u gaps in sndd, halves of %u ms", pieces,
                 dropped, si.late - gaps_seen + regrown, half_ms);
    }
    unsigned room = si.room * 2;        /* (frames -> bytes) */
    if (!primed) {                      /* (all of it goes to sndd at once: two halves of room, nothing dropped) */
        if (fill < PRIME(half_ms)) return;
        primed = 1;
        goto write;
    }
    /* in step only while pictures come at 3 a second or more: with fewer, a picture's moment is too coarse to follow
     * and the sound plays at once (the least delay; on a 14 MHz 68020 a whole moving view comes about once a second) */
    if (pic_lag >= 0 && pic_gap < 330 && zr_now_us() - pic_seen < 1000000u) {
        /* in step with the picture: the ring's first byte's capture time, and when it would be heard */
        unsigned long head_at = tail_at - (unsigned long)fill / 2 * 1000u / RATE;
        long lag = (long)(now_ms() + (unsigned long)si.ahead * 1000u / RATE - head_at);
        if (lag < pic_lag - 40 && fill < RING - RATE / 5) {     /* early: it waits (while the ring has room) */
            waited++;
            return;
        }
        if (lag > pic_lag + LATE_MS && fill > RING / 2) {
            /* late, and half a second waits in the ring: dropped down to a quarter of a second. Only a backlog is cut:
             * the lateness of sndd's own halves is not cured by dropping, which starved sndd and made its halves grow
             * (the emulated 68060 lost a third of the sound so, 2026-12-23); the sound may stay that much behind */
            unsigned drop = fill - RING / 4;
            drop &= ~1u;
            head += drop;
            if (head >= RING) head -= RING;
            fill -= drop;
            dropped += drop;
        }
    }
write:;
    unsigned n = fill < room ? fill : room;
    n &= ~1u;
    while (n) {
        unsigned run = RING - head < n ? RING - head : n;
        if (snd_write(snd, ring + head, run) < 0) { zrsnd_end(); return; }
        head += run;
        if (head >= RING) head -= RING;
        fill -= run;
        n -= run;
    }
}

int zrsnd_busy(void) { return snd >= 0 && fill; }

void zrsnd_mute(void)
{
    muted = !muted;
    if (muted) {
        if (asked && zr_connected) ask(0);
        zrsnd_end();
        zweb_status("Sound off (F8: on again)");
    } else {
        zweb_status("Sound on");
        if (zr_connected) zrsnd_start();
    }
}

void zrsnd_volume(int d)
{
    if (vol < 0) vol = zweb_set.render_volume;
    vol += d * 8;
    if (vol < 0) vol = 0;
    if (vol > 64) vol = 64;
    if (snd >= 0) snd_volume(snd, (unsigned)vol);
    zweb_status("Volume %d of 64", vol);
}
