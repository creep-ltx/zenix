/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's Web Audio output (docs/d90-modern-web.md section 9): the natives runtime.js's AudioContext uses.
 * The page's audio graph is mixed in JavaScript (runtime.js); this file opens the sound stream, and every 20 ms asks
 * the platform how many frames it can take without waiting (zaudio_room) and, while enough, has the page render that
 * many (__ns_audio_pull, under the scripts' time limit) and writes them (zaudio_write). The platform is zaudio.c on
 * Zenix (one sndd PCM stream) and the PC host test's own. One stream a program: a second page's context gets the
 * answer 0 (no sound) and plays silently.
 * (D118, docs/d118-cracktro.md) The page's sound goes through a ring here before the stream (RING_MS at first, up to
 * RING_MAX_MS while the page's frames are long: 2 s are 44 KB at 11 kHz): the tick
 * renders into it while it has room, and the ring is emptied into the stream whenever the stream takes more: at the
 * tick, and while a script runs, from the scripts' interrupt (zwebaudio_feed, zjs.c, at most every FEED_MS), which
 * is plain C and never runs the page's JavaScript. So a frame whose script takes longer than the stream's two halves
 * (seconds on a 68020) no longer leaves the stream empty: the ring plays on under it. requestAnimationFrame waits
 * (__ns.audioBehind) while what is rendered and not yet heard is less than one and a half of the longest recent
 * wait between two ticks (a frame), at least NEED_MIN_MS: pictures are dropped, not sound.
 *   __ns.audioOpen() -> the stream's sample rate, 0 when there is no sound
 *   __ns.audioClose()
 *   __ns.audioFrames() -> frames written so far (the context's currentTime) */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <nsutils/time.h>
#include <quickjs/quickjs.h>
#include "utils/errors.h"
#include "netsurf/misc.h"
#include "desktop/gui_internal.h"
#include "javascript/quickjs/qjs_private.h"
#include "zweb.h"

#define TICK_MS 20
#define PULL_MAX 2048                   /* frames a page renders in one call at most (93 ms at 22 kHz) */
#define PULL_MS 400                     /* a tick's pulls stop after this long */
#define PULL_BEHIND_MS 1000             /* (D103) ... or this long while the sound is behind */
#define RING_MS 2000                    /* (D118) the page's sound rendered ahead of the stream, at first */
#define RING_MAX_MS 8000                /* (D118) ... at most (a 68020's frame takes seconds) */
#define NEED_MIN_MS 400                 /* (D118) less than this ahead is behind */
#define FEED_MS 30                      /* (D118) the interrupt's feed at most this often */

static struct jsthread *owner;          /* the page that has the stream */
static unsigned rate;
static unsigned long long frames;
static signed char *ring;               /* (D118) interleaved bytes: rlen frames from rhead, rcap in all */
static unsigned rcap, rhead, rlen, ring_ms;
static unsigned gap_ms;                 /* (D118) the longest recent time between two ticks (from one's end to the next
                                         * one's start: a frame), forgotten over half a minute */
static uint64_t tick_end;               /* (D118) when the last tick ended */
static uint64_t fed_us;                 /* (D118) the interrupt's last feed */

static void tick(void *p);
extern int zqjs_interrupt_polls;        /* (Zenix patch 0040, zjs.c keeps it) */
static unsigned ahead_ms(void);

/* (-v, D103) the pump's figures every 10 s: its ticks, the longest wait between two (the window busy elsewhere: a
 * frame's script, its picture), the frames the page rendered and the time its mixer took */
static struct { uint64_t since, last, js_us, wr_us, tk_us, cv_us; unsigned ticks, gap_ms, feeds, waits, ints; unsigned long frames; } st;
static void stat_tick(uint64_t now)
{
    if (!st.since) st.since = now;
    unsigned gap = st.last ? (unsigned)((now - st.last) / 1000) : 0;
    if (gap > st.gap_ms) st.gap_ms = gap;
    /* (D118) a frame's time: the window busy elsewhere from the last tick's end to this one; forgotten slowly, over the
     * time since the last tick began (so a page whose frames grow short again gets its pictures back) */
    unsigned busy = tick_end ? (unsigned)((now - tick_end) / 1000) : 0;
    gap_ms -= (unsigned)((unsigned long long)gap_ms * (gap < 30000 ? gap : 30000) / 30000);
    if (busy > gap_ms) gap_ms = busy;
    st.last = now;
    st.ticks++;
    if (now - st.since >= 10000000u) {
        zweb_log("audio: %u ticks in %lu ms (%lu ms in them, the longest wait %u ms), %lu frames rendered in %lu ms "
                 "of script (%lu ms made bytes), %u writes waited (%lu ms writing), %u fed from scripts (of %u looks, every %d "
                 "polls), %u ms ahead", st.ticks,
                 (unsigned long)((now - st.since) / 1000), (unsigned long)(st.tk_us / 1000), st.gap_ms, st.frames,
                 (unsigned long)(st.js_us / 1000), (unsigned long)(st.cv_us / 1000),
                 st.waits, (unsigned long)(st.wr_us / 1000), st.feeds, st.ints, zqjs_interrupt_polls, ahead_ms());
        st.since = now;
        st.ticks = st.gap_ms = 0;
        st.frames = 0;
        st.js_us = 0;
        st.wr_us = 0;
        st.feeds = st.waits = st.ints = 0;
        st.tk_us = st.cv_us = 0;
    }
}

static void stop(void)
{
    if (owner) {
        guit->misc->schedule(-1, tick, owner);
        zaudio_close();
    }
    owner = 0;
    free(ring);
    ring = 0;
    rcap = rhead = rlen = ring_ms = 0;
    gap_ms = 0;
    tick_end = 0;
}

/* the floats of a Float32Array */
static const float *floats(JSContext *ctx, JSValueConst a, size_t *n)
{
    size_t off = 0, len = 0, bpe = 0, size = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, a, &off, &len, &bpe);
    if (JS_IsException(ab)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return 0;
    }
    uint8_t *b = JS_GetArrayBuffer(ctx, &size, ab);
    JS_FreeValue(ctx, ab);              /* (the typed array keeps its buffer) */
    if (!b || bpe != 4 || off + len > size)
        return 0;
    *n = len / 4;
    return (const float *)(void *)(b + off);
}

/* a sample of a Float32Array as a signed byte, v * 127 cut towards 0 (+-127 from +-1 on, NaN 0), in integers from
 * the float's bits: typed arrays keep their elements little-endian on every CPU (Zenix patch 0012), and a 68020
 * without an FPU took a soft-float compare and multiply a sample (D118: ~0.1 ms a frame of two, the pump's most) */
static signed char btab[7 * 128];      /* (D118) v * 127 for the exponents 120..126 and the mantissa's top 7 bits */
static void btab_make(void)
{
    for (unsigned e = 120; e < 127; e++)
        for (unsigned k = 0; k < 128; k++) {
            uint32_t m = 0x800000 | (k << 16);
            btab[(e - 120) * 128 + k] = (signed char)((m * 127u) >> (150 - e));
        }
}
static inline __attribute__((always_inline)) signed char byte(const float *p)
{
    uint32_t u = *(const uint32_t *)(const void *)p;    /* (a Float32Array's elements are 4-aligned) */
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    u = (u >> 24) | ((u >> 8) & 0xFF00u) | ((u << 8) & 0xFF0000u) | (u << 24);     /* (three rotates on the 68k) */
#endif
    unsigned e = (u >> 23) & 0xFF;
    int v;
    if (e < 120)
        return 0;                       /* (|v| < 1/128: under one step) */
    if (e >= 127)
        v = e == 0xFF && (u & 0x7FFFFF) ? 0 : 127;     /* (|v| >= 1 and infinities; NaN 0) */
    else                                /* (by the table: the mantissa's top 7 bits; the rest is under a step but
                                         * where the product crosses a whole number) */
        v = btab[((e - 120) << 7) | ((u >> 16) & 0x7F)];
    return (signed char)(u & 0x80000000u ? -v : v);
}

/* (D118) frames rendered and not yet heard: the ring's and the stream's */
static unsigned ahead_frames(void)
{
    int a = zaudio_ahead();
    return rlen + (a > 0 ? (unsigned)a : 0);
}
static unsigned ahead_ms(void) { return rate ? (unsigned)((unsigned long long)ahead_frames() * 1000 / rate) : 0; }

/* (D118) what should be ahead: a frame and a half (the longest recent wait between ticks), at least NEED_MIN_MS, at
 * most three quarters of the biggest ring */
static unsigned need_ms(void)
{
    unsigned need = gap_ms + gap_ms / 2;
    if (need < NEED_MIN_MS) need = NEED_MIN_MS;
    if (need > RING_MAX_MS * 3 / 4) need = RING_MAX_MS * 3 / 4;
    return need;
}

/* (D118) behind: less ahead than need_ms() (and than the ring can hold) */
static bool behind(void)
{
    if (!owner || !rate)
        return false;
    unsigned need = need_ms();
    if (ring_ms && need > ring_ms * 3 / 4) need = ring_ms * 3 / 4;
    return ahead_frames() < (unsigned long long)need * rate / 1000;
}

/* (D118) a ring of ms (bigger than the one there, or the first): what it holds kept, from its start -> 0, -1 no memory */
static int ring_size(unsigned ms)
{
    unsigned cap = (unsigned)((unsigned long long)rate * ms / 1000) & ~1u;
    signed char *n = malloc(2 * (size_t)cap);
    if (!n)
        return -1;
    for (unsigned i = 0, at = rhead; i < rlen; i++, at = at + 1 == rcap ? 0 : at + 1) {
        n[2 * i] = ring[2 * at];
        n[2 * i + 1] = ring[2 * at + 1];
    }
    free(ring);
    ring = n;
    rcap = cap;
    rhead = 0;
    ring_ms = ms;
    return 0;
}

/* (D118) the ring into the stream while it takes more -> -1 the stream failed (stopped) */
static int drain(void)
{
    while (rlen) {
        int room = zaudio_room();
        if (room < 64)
            break;
        unsigned n = rlen < (unsigned)room ? rlen : (unsigned)room;
        if (n > rcap - rhead)
            n = rcap - rhead;
        uint64_t w0 = zweb_clock_us();
        int wr = zaudio_write(ring + 2 * rhead, n);
        uint64_t w = zweb_clock_us() - w0;
        st.wr_us += w;
        if (w > 80000u)                 /* (sndd held the write: the window waited; copying even a whole half takes less) */
            st.waits++;
        if (wr < 0) {
            stop();
            return -1;
        }
        rhead = (rhead + n) % rcap;
        rlen -= n;
    }
    return 0;
}

/* (D118, zjs.c's interrupt while a script runs) the ring into the stream, no JavaScript */
void zwebaudio_feed(void)
{
    st.ints++;
    if (!owner || !rlen)
        return;
    uint64_t now = zweb_clock_us();
    if (now - fed_us < FEED_MS * 1000u)
        return;
    fed_us = now;
    unsigned was = rlen;
    if (drain() == 0 && rlen != was)
        st.feeds++;
}

static void tick(void *p)
{
    struct jsthread *t = p;
    if (t != owner || t->closed || !t->ctx) {
        if (t == owner) stop();
        return;
    }
    JSContext *ctx = t->ctx;
    uint64_t t0 = 0, t1 = 0;
    nsu_getmonotonic_ms(&t0);
    stat_tick(zweb_clock_us());
    if (!ring && ring_size(RING_MS) < 0) {     /* (D118) the ring, at the first tick */
        zweb_log("audio: no memory for %u ms of sound", RING_MS);
        stop();
        return;
    }
    if (need_ms() > ring_ms * 3 / 4 && ring_ms < RING_MAX_MS) {     /* (long frames: a longer ring, if there is memory) */
        unsigned ms = ring_ms * 2 < RING_MAX_MS ? ring_ms * 2 : RING_MAX_MS;
        if (ring_size(ms) == 0)
            zweb_log("audio: the page's frames take %u ms: %u ms of sound kept ahead", gap_ms, ms);
    }
    if (drain() < 0)
        return;
    /* (D95) pulls until the ring is full, but stopped after PULL_MS (PULL_BEHIND_MS while the sound is behind) so
     * keys and clicks still reach the window */
    for (;;) {
        uint64_t tn = 0;
        nsu_getmonotonic_ms(&tn);
        if (tn - t0 >= PULL_MS && (!behind() || tn - t0 >= PULL_BEHIND_MS))
            break;
        unsigned freef = rcap - rlen;
        if (freef < 256)
            break;
        int room = freef > PULL_MAX ? PULL_MAX : (int)freef;
        room &= ~1;
        JSValue arg = JS_NewInt32(ctx, room), global = JS_GetGlobalObject(ctx);
        JSValue fn = JS_GetPropertyStr(ctx, global, "__ns_audio_pull"), r = JS_UNDEFINED;
        if (JS_IsFunction(ctx, fn)) {
            uint64_t j0 = zweb_clock_us();
            qjs_deadline_start(t);
            r = JS_Call(ctx, fn, global, 1, &arg);
            qjs_deadline_stop(t);
            st.js_us += zweb_clock_us() - j0;
            st.frames += (unsigned long)room;
            if (JS_IsException(r)) {
                qjs_dump_error(ctx);
                r = JS_UNDEFINED;
            }
        }
        JS_FreeValue(ctx, fn);
        JS_FreeValue(ctx, global);
        qjs_run_jobs(ctx);
        if (t->closed || owner != t) {
            JS_FreeValue(ctx, r);
            return;
        }
        size_t nl = 0, nr = 0;
        const float *l = 0, *rr = 0;
        if (JS_IsArray(r)) {
            JSValue a = JS_GetPropertyUint32(ctx, r, 0), b = JS_GetPropertyUint32(ctx, r, 1);
            l = floats(ctx, a, &nl);
            rr = floats(ctx, b, &nr);
            JS_FreeValue(ctx, a);       /* (r keeps them alive) */
            JS_FreeValue(ctx, b);
        }
        size_t n = (size_t)room;
        uint64_t c0 = zweb_clock_us();
        signed char *o = ring + 2 * ((rhead + rlen) % rcap), *end = ring + 2 * (size_t)rcap;
        for (size_t i = 0; i < n; i++) {                /* (nothing rendered: silence keeps the time going) */
            o[0] = l && i < nl ? byte(&l[i]) : 0;
            o[1] = rr && i < nr ? byte(&rr[i]) : o[0];
            if ((o += 2) == end)
                o = ring;
        }
        st.cv_us += zweb_clock_us() - c0;
        JS_FreeValue(ctx, r);
        rlen += (unsigned)n;
        frames += n;
        if (drain() < 0)
            return;
    }
    /* with the sound ahead and the ring full, the next tick waits as long as this one took (a slow machine's mixer
     * then takes at most half of it) */
    nsu_getmonotonic_ms(&t1);
    unsigned took = (unsigned)(t1 - t0);
    st.tk_us += (uint64_t)took * 1000u;
    tick_end = zweb_clock_us();
    /* (D103) the sound first: while it is behind the next tick comes at once (a page's pictures wait for it in
     * requestAnimationFrame: __ns.audioBehind); (D118) and while the ring has room for a pull, so the sound gets
     * ahead whenever the machine has time (the window's events still come between jobs: zweb.c's sched_run) */
    guit->misc->schedule(took > TICK_MS && !behind() && rcap - rlen < PULL_MAX ? (int)took : TICK_MS, tick, t);
}

static JSValue nat_open(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    struct jsthread *t = JS_GetContextOpaque(ctx);
    (void)this_val; (void)argc; (void)argv;
    if (!t)
        return JS_NewInt32(ctx, 0);
    if (owner == t)
        return JS_NewInt32(ctx, (int)rate);
    if (owner)                          /* (another page plays) */
        return JS_NewInt32(ctx, 0);
    int r = zaudio_open();
    if (r <= 0) {
        zweb_log("audio: no sound for this page (%d)", r);
        return JS_NewInt32(ctx, 0);
    }
    owner = t;
    rate = (unsigned)r;
    if (!btab[7 * 128 - 1])
        btab_make();
    frames = 0;
    zweb_log("audio: a stream at %u Hz", rate);
    guit->misc->schedule(0, tick, t);
    return JS_NewInt32(ctx, r);
}

static JSValue nat_close(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    struct jsthread *t = JS_GetContextOpaque(ctx);
    (void)this_val; (void)argc; (void)argv;
    if (t && owner == t) {
        zweb_log("audio: closed after %llu frames", frames);
        stop();
    }
    return JS_UNDEFINED;
}

static JSValue nat_frames(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    struct jsthread *t = JS_GetContextOpaque(ctx);
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(ctx, t && owner == t ? (double)frames : 0);
}

/* (D103) not 0 while this page's sound is behind (D118: less rendered ahead than behind() wants): its frames wait, the
 * mixer goes first. (D118) The answer is the ms to wait before asking again (100 to 1000: half of what the sound
 * still needs; each question costs a 68020 a script's call). Every 2 s of waiting the sound must have gained, or a
 * picture is let through: a mixer too slow for the machine even with all of it (a JavaScript tracker on a 68020)
 * still shows the page moving. */
static uint64_t wait_since;
static unsigned wait_ahead;
static JSValue nat_behind(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    struct jsthread *t = JS_GetContextOpaque(ctx);
    (void)this_val; (void)argc; (void)argv;
    if (!t || owner != t || !behind()) {
        wait_since = 0;
        return JS_NewInt32(ctx, 0);
    }
    uint64_t now = zweb_clock_us();
    unsigned a = ahead_frames();
    unsigned need = need_ms(), have = ahead_ms(), half = need > have ? (need - have) / 2 : 0;
    int wait = half < 100 ? 100 : half > 1000 ? 1000 : (int)half;
    if (!wait_since) {
        wait_since = now;
        wait_ahead = a;
        return JS_NewInt32(ctx, wait);
    }
    if (now - wait_since < 2000000u)
        return JS_NewInt32(ctx, wait);
    bool gained = a > wait_ahead;
    wait_since = gained ? now : 0;
    wait_ahead = a;
    return JS_NewInt32(ctx, gained ? wait : 0);
}

void zpopup_natives(JSContext *ctx, JSValue ns);    /* (zpopup.c: window.open and print, section 18) */
void zjsstore_natives(JSContext *ctx, JSValue ns);  /* (zjsstore.c: localStorage's files) */

/* (qjs_private.h, Zenix patch 0011) the front end's natives for a page */
void qjs_platform_natives(struct jsthread *t, JSValue ns)
{
    JSContext *ctx = t->ctx;
    zpopup_natives(ctx, ns);
    zjsstore_natives(ctx, ns);
    JS_SetPropertyStr(ctx, ns, "audioOpen", JS_NewCFunction(ctx, nat_open, "audioOpen", 0));
    JS_SetPropertyStr(ctx, ns, "audioClose", JS_NewCFunction(ctx, nat_close, "audioClose", 0));
    JS_SetPropertyStr(ctx, ns, "audioFrames", JS_NewCFunction(ctx, nat_frames, "audioFrames", 0));
    JS_SetPropertyStr(ctx, ns, "audioBehind", JS_NewCFunction(ctx, nat_behind, "audioBehind", 0));
}

void qjs_platform_closethread(struct jsthread *t)
{
    if (t == owner) {
        zweb_log("audio: the page went after %llu frames", frames);
        stop();
    }
}
