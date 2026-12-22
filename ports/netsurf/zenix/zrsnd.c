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
#define HALF_MS 200
#define LATE_MS 150

static int snd = -1, asked, muted, vol = -1;
static signed char *ring;
static unsigned head, fill;             /* the ring's first byte, its bytes */
static unsigned long tail_at;           /* the server's time (ms) just after the ring's last byte */
static unsigned long long pic_seen;     /* (local us) when a picture was last shown */
static long pic_lag = -1;               /* a picture's delay (local ms - its capture's server ms), smoothed */
static unsigned long pieces, dropped, waited;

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
    int h = snd_open(RATE, SNDF_STEREO, (unsigned)vol, HALF_MS);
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
    return 0;
}

void zrsnd_start(void)
{
    if (!zweb_set.render_sound || muted) return;
    if (open_stream() < 0) {
        zweb_status("No sound: the sound server is not running");
        return;
    }
    ask(1);
}

void zrsnd_end(void)
{
    if (snd >= 0) snd_close(snd);
    snd = -1;
    head = fill = 0;
    asked = 0;
    pic_lag = -1;
    if (pieces) zweb_log("sound: %lu pieces, %lu bytes dropped late, %lu waits for the picture", pieces, dropped, waited);
}

static void put_byte(signed char v)
{
    if (fill >= RING) { head = (head + 1) % RING; fill--; dropped++; }    /* (a full ring: the oldest goes) */
    ring[(head + fill) % RING] = v;
    fill++;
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
    if (!asked || snd < 0) return 0;
    if (!ring && !(ring = malloc(RING))) return 0;
    pieces++;
    if (coding == 0) {
        if (n - k < frames * 2) return -1;
        for (int i = 0; i < frames * 2; i++) put_byte((signed char)p[k + i]);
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
            for (int j = 0; j < m; j++) put_byte(out[j]);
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
    pic_lag = pic_lag < 0 ? lag : (pic_lag * 7 + lag) / 8;
    pic_seen = t;
}

void zrsnd_pump(void)
{
    if (snd < 0 || !fill) return;
    struct sndinfo si;
    memset(&si, 0, sizeof si);
    if (snd_info(&si, snd) < (int)SNDINFO_D118) return;
    unsigned room = si.room * 2;        /* (frames -> bytes) */
    if (pic_lag >= 0 && zr_now_us() - pic_seen < 2000000u) {
        /* in step with the picture: the ring's first byte's capture time, and when it would be heard */
        unsigned long head_at = tail_at - (unsigned long)fill / 2 * 1000u / RATE;
        long lag = (long)(now_ms() + (unsigned long)si.ahead * 1000u / RATE - head_at);
        if (lag < pic_lag - 40 && fill < RING - RATE / 5) {     /* early: it waits (while the ring has room) */
            waited++;
            return;
        }
        if (lag > pic_lag + LATE_MS) {  /* late: what would be heard too late is dropped */
            unsigned drop = (unsigned)((lag - pic_lag) * RATE / 1000) * 2;
            if (drop > fill) drop = fill;
            drop &= ~1u;
            head = (head + drop) % RING;
            fill -= drop;
            dropped += drop;
        }
    }
    unsigned n = fill < room ? fill : room;
    n &= ~1u;
    while (n) {
        unsigned run = RING - head < n ? RING - head : n;
        if (snd_write(snd, ring + head, run) < 0) { zrsnd_end(); return; }
        head = (head + run) % RING;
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
