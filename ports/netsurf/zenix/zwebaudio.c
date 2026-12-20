/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-js's Web Audio output (docs/d90-modern-web.md section 9): the natives runtime.js's AudioContext uses.
 * The page's audio graph is mixed in JavaScript (runtime.js); this file opens the sound stream, and every 20 ms asks
 * the platform how many frames it can take without waiting (zaudio_room) and, while enough, has the page render that
 * many (__ns_audio_pull, under the scripts' time limit) and writes them (zaudio_write). The platform is zaudio.c on
 * Zenix (one sndd PCM stream) and the PC host test's own. One stream a program: a second page's context gets the
 * answer 0 (no sound) and plays silently.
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
#define PULL_BEHIND_MS 1000             /* (D103) ... or this long while the lead is under half full */

static struct jsthread *owner;          /* the page that has the stream */
static unsigned rate;
static unsigned long long frames;
static signed char *buf;                     /* interleaved bytes for one pull */

static void tick(void *p);

/* (-v, D103) the pump's figures every 10 s: its ticks, the longest wait between two (the window busy elsewhere: a
 * frame's script, its picture), the frames the page rendered and the time its mixer took */
static struct { uint64_t since, last, js_us, wr_us; unsigned ticks, gap_ms; unsigned long frames; } st;
static void stat_tick(uint64_t now)
{
    if (!st.since) st.since = now;
    if (st.last && (now - st.last) / 1000 > st.gap_ms) st.gap_ms = (unsigned)((now - st.last) / 1000);
    st.last = now;
    st.ticks++;
    if (now - st.since >= 10000000u) {
        zweb_log("audio: %u ticks in %lu ms (the longest wait %u ms), %lu frames rendered in %lu ms of script, "
                 "%lu ms waiting for the sound server", st.ticks, (unsigned long)((now - st.since) / 1000), st.gap_ms,
                 st.frames, (unsigned long)(st.js_us / 1000), (unsigned long)(st.wr_us / 1000));
        st.since = now;
        st.ticks = st.gap_ms = 0;
        st.frames = 0;
        st.js_us = 0;
        st.wr_us = 0;
    }
}

static void stop(void)
{
    if (owner) {
        guit->misc->schedule(-1, tick, owner);
        zaudio_close();
    }
    owner = 0;
    free(buf);
    buf = 0;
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

/* an element of a Float32Array: typed arrays keep their elements little-endian on every CPU (Zenix patch 0012) */
static float le_float(const float *p)
{
    const unsigned char *b = (const unsigned char *)p;
    uint32_t u = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static signed char byte(float v)
{
    if (!(v == v)) return 0;            /* (NaN) */
    if (v >= 1.0f) return 127;
    if (v <= -1.0f) return -127;
    return (signed char)(v * 127.0f);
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
    /* (D95) pulls until the platform's lead is full, a slow page's whole lead at once (zaudio.c grows it after
     * late pages: on a PiStorm a cracktro's frame holds the window longer than the first lead), but stopped after
     * PULL_MS so keys and clicks still reach the window */
    for (;;) {
        uint64_t tn = 0;
        nsu_getmonotonic_ms(&tn);
        if (tn - t0 >= PULL_MS) {
            int lead = zaudio_lead();
            if (lead < 0 || lead >= 50 || tn - t0 >= PULL_BEHIND_MS)
                break;
        }
        int room = zaudio_room();
        if (room < 256)
            break;
        if (room > PULL_MAX) room = PULL_MAX;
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
        if (!buf && !(buf = malloc(2 * PULL_MAX))) {
            JS_FreeValue(ctx, r);
            break;
        }
        for (size_t i = 0; i < n; i++) {                /* (nothing rendered: silence keeps the time going) */
            buf[2 * i] = l && i < nl ? byte(le_float(&l[i])) : 0;
            buf[2 * i + 1] = rr && i < nr ? byte(le_float(&rr[i])) : buf[2 * i];
        }
        JS_FreeValue(ctx, r);
        uint64_t w0 = zweb_clock_us();
        int wr = zaudio_write(buf, (unsigned)n);
        st.wr_us += zweb_clock_us() - w0;   /* (D118: sndd holding a write that does not fit: the window waits) */
        if (wr < 0) {
            stop();
            return;
        }
        frames += n;
    }
    /* a machine too slow for the page's mixer (a 68020 and a JavaScript player) gives it at most half its time: the
     * next tick waits as long as this one took, so keys and clicks still reach the window; the sound then stutters */
    nsu_getmonotonic_ms(&t1);
    unsigned took = (unsigned)(t1 - t0);
    /* (D103) the sound first: while the lead is under half full the next tick comes at once (a page's pictures wait
     * for it in requestAnimationFrame: __ns.audioBehind) */
    int lead = zaudio_lead();
    guit->misc->schedule(took > TICK_MS && (lead < 0 || lead >= 50) ? (int)took : TICK_MS, tick, t);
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

/* (D103) 1 while this page's sound is behind (its lead under half full): its frames wait, the mixer goes first */
static JSValue nat_behind(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    struct jsthread *t = JS_GetContextOpaque(ctx);
    (void)this_val; (void)argc; (void)argv;
    int lead = t && owner == t ? zaudio_lead() : -1;
    return JS_NewBool(ctx, lead >= 0 && lead < 50);
}

void zpopup_natives(JSContext *ctx, JSValue ns);    /* (zpopup.c: window.open and print, section 18) */

/* (qjs_private.h, Zenix patch 0011) the front end's natives for a page */
void qjs_platform_natives(struct jsthread *t, JSValue ns)
{
    JSContext *ctx = t->ctx;
    zpopup_natives(ctx, ns);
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
