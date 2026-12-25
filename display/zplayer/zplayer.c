/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Player (DESIGN D78, docs/d78-media.md 6-8, docs/man/zenith-player.txt): ZMV videos (user/zmv.c, the frames'
 * hot loop in user/zmv68k.S) from a file or an http:// stream, and WAV/8SVX/AIFF through play's reader
 * (user/snddec.c). One process, one loop: the sound through sndd is the clock; a frame is decoded when its time has
 * come and shown unless the next one is due too (then dropped: decoded, not shown); the frames reach the deep screen
 * with DPY_PIXELS (one pass, the server reads the frame where it is). */
#include "libz.h"
#include "socket.h"
#include "zt.h"
#include "../keys.h"
#include "sndlib.h"
#include "snddec.h"
#include "zmv.h"
#include "zplayer.h"

#define ME "zenith-player"
#define HALF_MS 320                     /* sndd's halves (two of them in its ring). A half is written a few ms after
                                         * the one before it starts playing and must be there 15 ms before that one
                                         * ends: a picture shown meanwhile (the server's request: 60-450 ms on a
                                         * 68020) must fit in that slack; a stream's network work in the kernel
                                         * holds sndd up too (D40 6) */
#define START_MS 1000                   /* sound queued before playing starts: three halves (a stream: 2.5 s) */
#define VQMAX 64                        /* compressed frames queued */
#define VQBYTES (192u << 10)            /* the pictures' queue at most: the film's 3 s, at least 32 KB */
#define FILEBUF (64u << 10)             /* the source's buffer at first (grown to the header's needs; a stream to 4 s) */
#define NETBUF (128u << 10)

/* ================================================================ state */
static int verbose;
static struct zsrc S;
static char mpath[ZPATH_MAX];           /* what plays */
static const char *mname = "";          /* its last part */
static int kind;                        /* 0 nothing, 1 ZMV, 2 a sound file */
static struct zmv_hdr H;
static struct zmv_idx *IX;
static unsigned char *fb;               /* the decoded frame: bw * 4 bytes a row */
static unsigned pal[256];
static int stage;                       /* ZMV: 0 the header, 1 the index, 2 packets */
static int media_end;                   /* the END packet (or the sound file's end) has been read */
static int broken;                      /* a frame was refused (or a seek): wait for a keyframe */
static unsigned next_vid;               /* the next frame number the stream must have */
static unsigned long dur_ms;
/* the queue of compressed frames and palettes, in a ring of bytes (FIFO: the oldest freed first) */
struct vq { unsigned off, len, fno; unsigned char ispal, key; };
static struct vq vq[VQMAX];
static int vq_n, vq_h;                  /* entries, the oldest's slot */
static unsigned char *vbuf;
static unsigned vb_head, vb_cap;
/* the sound queue: 8-bit signed, interleaved, a ring */
static signed char *aq;
static unsigned aq_cap, aq_r, aq_w;     /* (bytes; r and w count up, modulo cap) */
static int t0_due;                      /* the next sound sets resume_ms (after a seek) */
static unsigned rate, chans, adiv, orate;   /* the file's rate; the output's channels; one in adiv frames kept */
static signed char *aud_tmp;
static unsigned aud_cap;
static struct sdec sd;                  /* a sound file */
struct sdsrc { int fd; const unsigned char *pre; int npre; };
static struct sdsrc sds = { -1, 0, 0 };
static unsigned char sd_head[12];
static char sd_desc[96];
/* the sound stream and the clock */
static int snd = -1;                    /* sndd's handle */
static struct sndinfo si;
static int vol = 64, muted;
static unsigned real_rate;              /* sndd's rate for the stream (its period's) */
static unsigned long sw_frames, sw_base;    /* sound frames written since the stream started at media time sw_base */
static unsigned long ck_base;           /* the media time at the base (ms) */
static unsigned ck_t0;                  /* (sys_hrtime) the base */
static int ck_run, ck_snd;              /* the clock runs; it is the sound's */
static unsigned last_under, info_at;
static unsigned long resume_ms;         /* where playing starts again */
enum { P_STOP, P_PLAY, P_PAUSE, P_BUFFER, P_END };
static int st;                          /* P_* */
static int show_one;                    /* paused after a seek: the first frame shown */
static unsigned shown, dropped, skipped, refused, underruns0;
static unsigned long t_dec, t_pres;     /* E-clock ticks spent decoding and presenting (-v) */
static unsigned long next_pres;         /* (media ms) no picture shown before: showing takes at most 2/3 of the time */
static unsigned pres_cost;              /* the last picture's showing, in ms */
static int seek_drag = -1;              /* the seek slider's value, taken when it is let go */
/* the window */
static struct zt_win *zw;
static struct zt_w *cv, *b_play, *sl_seek, *sl_vol, *l_time, *bar;
static char timebuf[48];
static int dbl = -1;                    /* the picture's scale in the window: -1 automatic, 1, 2 */
static int fsw = -1, fsw_w, fsw_h;      /* the fullscreen window (WK_OVERLAY), -1 none */
static int present_due, have_frame;
static int px_ok;                       /* the server takes DPY_PIXELS */
static unsigned *argb;                  /* (an older server: the frame as an image) */
static int quit;

static void say(int k, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(int k, const char *fmt, ...)
{
    static char b[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (verbose || !bar)
        dprintf(k == ZTI_ERROR ? 2 : 1, "%s: %s\n", ME, b);
    if (bar) {
        zt_info(bar, k, b, 0, 0, 0);
        if (k != ZTI_ERROR)
            zt_info_timeout(bar, 400);
    }
}

void *sdec_alloc(unsigned n) { return malloc(n); }
void sdec_free(void *p) { free(p); }

/* ================================================================ the clock (docs/d78-media.md 7) */
static unsigned long now_ms(void)
{
    if (!ck_run)
        return ck_base;
    unsigned d = sys_hrtime() - ck_t0, ec = si.eclock ? si.eclock : 709379;
    unsigned num = ck_snd && real_rate ? real_rate : 1, den = ck_snd && real_rate ? orate : 1;
    unsigned long t = (unsigned long)((unsigned long long)d * 1000u * num / ((unsigned long long)ec * den));
    if (d > ec * 30) {                  /* (folded twice a minute: the E-clock's 32 bits last 100 minutes) */
        ck_base += t;
        ck_t0 += d;
        return ck_base;
    }
    return ck_base + t;
}
static void clock_stop(void)
{
    ck_base = now_ms();
    ck_run = 0;
}
static unsigned long frame_ms(unsigned n) { return (unsigned long)((unsigned long long)n * 1000u * H.fden / H.fnum); }

/* ================================================================ the sound */
static unsigned aq_have(void) { return aq_w - aq_r; }
static unsigned long aq_ms(void) { return orate && chans ? (unsigned long)(aq_have() / chans) * 1000u / orate : 0; }
static unsigned long written_ms(void) { return sw_base + (unsigned long)((unsigned long long)sw_frames * 1000u / orate); }
static void snd_stop(void)
{
    if (snd >= 0)
        snd_close(snd);
    snd = -1;
}
/* The sound in whole halves on sndd's own beat (docs/d78-media.md 12.1). sndd takes bytes only into the half that is
 * not playing and seals it 15 ms before the playing one ends. A write into a full ring waits until a half ends and
 * returns at that moment: such a write gives the beat (and the clock: the half written before it starts playing
 * then). After it, a half is written every half's time, a few ms after each boundary: never waiting, always long
 * before the seal. Late by more than half a half, the beat is taken again. */
static int synced;                      /* the beat is known */
static unsigned due;                    /* (sys_hrtime) the next half's write */
/* -v: each half's write against its due time, and the longest thing the loop did since the last one (the sound's
 * gaps are halves written late: docs/d78-media.md 12) */
#define HTRACE 48
static unsigned hl_n, hl_late[4], hl_resync, hl_worst, hl_worst_blk;
static const char *hl_worst_what = "";
static unsigned blk_t;                  /* the longest step since the last half (E-clock ticks) */
static const char *blk_what = "";
static struct { unsigned short late, blk; const char *what; } hl_tr[HTRACE];
static unsigned hl_trn;
static void blk(const char *what, unsigned t)
{
    if (t > blk_t) {
        blk_t = t;
        blk_what = what;
    }
}
/* -v: the processor's time while playing, by process (100 Hz ticks, from the kernel's counts) */
#define CPUN 64                         /* the kernel's process slots at most (kernel.h NPROC_MAX) */
static struct { unsigned pid, cpu; char name[16]; } cpu0[CPUN];
static void cpu_take(int end)
{
    struct uproc pr;
    for (unsigned k = 0; k < CPUN; k++) {
        if (sys_procinfo(k, &pr) < 0 || (!pr.state && k))
            continue;
        if (!end) {
            cpu0[k].pid = pr.pid;
            cpu0[k].cpu = pr.cpu;
            memcpy(cpu0[k].name, pr.name, 16);
        } else if (cpu0[k].pid == pr.pid && pr.cpu - cpu0[k].cpu >= 10)
            dprintf(1, "%s: the processor while playing: %.15s %u ticks\n", ME, k ? pr.name : "idle", pr.cpu - cpu0[k].cpu);
    }
}
/* -v -v -v: a timeline of the loop's work (E-clock ms since the start, what, two numbers), printed at the end */
#define TLN 700
static struct tle { unsigned t; char what; unsigned short a, b; } *tl;   /* (allocated with -v -v -v only) */
static unsigned tln, tl_t0;
static void tlog(char what, unsigned a, unsigned b)
{
    if (verbose < 3 || tln >= TLN || (!tl && !(tl = malloc(TLN * sizeof *tl))))
        return;
    unsigned ec = si.eclock ? si.eclock : 709379;
    tl[tln].t = (unsigned)((unsigned long long)(sys_hrtime() - tl_t0) * 1000u / ec);
    tl[tln].what = what;
    tl[tln].a = (unsigned short)(a > 65535 ? 65535 : a);
    tl[tln++].b = (unsigned short)(b > 65535 ? 65535 : b);
}
static unsigned tk_ms(unsigned t) { return (unsigned)((unsigned long long)t * 1000u / (si.eclock ? si.eclock : 709379)); }
static void half_said(unsigned late)
{
    unsigned ms = tk_ms(late), b = tk_ms(blk_t);
    hl_n++;
    hl_late[ms < 20 ? 0 : ms < 100 ? 1 : ms < 160 ? 2 : 3]++;
    if (ms > hl_worst) {
        hl_worst = ms;
        hl_worst_blk = b;
        hl_worst_what = blk_what;
    }
    if (ms >= 20 && hl_trn < HTRACE) {
        hl_tr[hl_trn].late = (unsigned short)(ms > 65535 ? 65535 : ms);
        hl_tr[hl_trn].blk = (unsigned short)(b > 65535 ? 65535 : b);
        hl_tr[hl_trn++].what = blk_what;
    }
    blk_t = 0;
    blk_what = "";
}
/* sndd's half, in frames and E-clock ticks: its own rule (sndd.c, SND_OPEN: the stream's real rate times the ms, even;
 * a half lasts its frames times the period over 5, the E-clock being Paula's clock / 5). A write must be exactly one
 * such half: the file's rate gave 3,528 frames against sndd's 3,524 at 11,025 Hz, the 4 left over made every write
 * wait for the next half to end (a whole half, ~310 ms, the loop stalled: docs/d78-media.md 12.5) */
static unsigned half_fr, half_tk;
static unsigned hfr(void) { return half_fr ? half_fr : orate * (unsigned)HALF_MS / 1000u; }    /* frames a half */
static unsigned htk(void) { return half_tk ? half_tk : (si.eclock ? si.eclock : 709379) / 1000u * (unsigned)HALF_MS; }
/* one half (or the end of the sound) from the queue -> 1 written, 0 not enough queued, -1 the stream failed */
static int write_half(void)
{
    unsigned want = hfr(), frames = aq_have() / chans;
    if (frames < want) {
        if (!media_end || !frames)
            return 0;
        want = frames;                  /* (the end: what is left) */
    }
    unsigned left = want * chans;
    while (left) {
        unsigned at = aq_r % aq_cap, n = left;
        if (at + n > aq_cap)
            n = aq_cap - at;
        int k = snd_write(snd, aq + at, n);
        if (k < 0) {
            say(ZTI_WARN, "sound: %s", snd_why(k));
            snd = -1;
            ck_snd = 0;
            return -1;
        }
        aq_r += n;
        left -= n;
    }
    sw_frames += want;
    return 1;
}
static void snd_feed(void)
{
    if (snd < 0 || !ck_run)
        return;
    unsigned ec = si.eclock ? si.eclock : 709379;
    if (!synced) {                      /* halves until one waits for the ring: then the beat */
        for (int k = 0; k < 3 && snd >= 0; k++) {
            unsigned long before = sw_frames;
            unsigned t0 = sys_hrtime();
            int r = write_half();
            unsigned t1 = sys_hrtime();
            tlog('U', (unsigned)r, tk_ms(t1 - t0));
            if (r <= 0)
                return;
            if (t1 - t0 > ec / 200 && before >= hfr()) {    /* it waited (more than 5 ms): a half began now */
                ck_base = sw_base + (unsigned long)((unsigned long long)(before - hfr()) * 1000u / orate);
                ck_t0 = t1;
                due = t1 + htk() + ec / 200;
                synced = 1;
                return;
            }
        }
        return;
    }
    unsigned now = sys_hrtime();
    if ((int)(now - due) < 0)
        return;
    if ((int)(now - due) > (int)(htk() / 2)) {   /* late: a gap may have been; the beat again (a waiting write) */
        tlog('Y', tk_ms(now - due), 0);
        half_said(now - due);
        hl_resync++;
        synced = 0;
        snd_feed();
        return;
    }
    unsigned tw0 = sys_hrtime();
    if (write_half() > 0) {
        tlog('H', tk_ms(now - due), tk_ms(sys_hrtime() - tw0));
        half_said(now - due);
        due += htk();
    }
    if (sys_ticks() - info_at >= 50) {  /* sndd's underruns, counted for -v */
        info_at = sys_ticks();
        if (snd_info(&si, 0) >= 0)
            last_under = si.underruns;
    }
}
/* between two pieces of the loop's work (a packet, a read, a decode, a picture): a half that has come due is written
 * now, so the sound waits at most for the longest piece, not for a whole pass of the loop (docs/d78-media.md 12.5) */
static void feed(void)
{
    if (st == P_PLAY && snd >= 0 && synced)
        snd_feed();
}
/* ticks (100 Hz) until the next half is due (25 when none) */
static int snd_wait(void)
{
    if (snd < 0 || !synced)
        return snd >= 0 ? 1 : 25;
    int d = (int)(due - sys_hrtime());
    unsigned ec = si.eclock ? si.eclock : 709379;
    return d <= 0 ? 0 : (int)((unsigned)d / (ec / 100));
}
/* playing from resume_ms: the stream opened (or none: the clock alone) */
static void go(void)
{
    snd_stop();
    if (orate && aq_have()) {
        snd = snd_open(orate, chans == 2 ? SNDF_STEREO : 0, muted ? 0 : (unsigned)vol, (unsigned)HALF_MS);
        if (snd < 0) {
            say(ZTI_WARN, "no sound: %s", snd_why(snd));
            snd = -1;
        } else {
            struct sndinfo hi = {0};
            snd_info(&hi, snd);
            real_rate = hi.rate ? hi.rate : orate;
            half_fr = half_tk = 0;
            if (hi.rate && hi.period) {
                unsigned h = (hi.rate * (unsigned)HALF_MS / 1000u + 1) & ~1u;
                half_fr = h < 256 ? 256 : h > 32768 ? 32768 : h;
                half_tk = half_fr * hi.period / 5u;
            }
            if (verbose)
                dprintf(1, "%s: sound stream at %lu ms: %u Hz x%u, sndd plays %u Hz\n", ME, resume_ms, orate, chans,
                        real_rate);
            if (snd_info(&si, 0) >= 0)
                last_under = si.underruns;
            info_at = sys_ticks();
        }
    }
    sw_base = resume_ms;
    sw_frames = 0;
    ck_base = resume_ms;
    ck_t0 = sys_hrtime();
    ck_run = 1;
    ck_snd = snd >= 0;
    synced = 0;
    st = P_PLAY;
    for (int k = 0; k < 2 && snd >= 0; k++)     /* the ring's two halves at once (it is empty: no wait) */
        if (write_half() <= 0)
            break;
    ck_t0 = sys_hrtime();               /* (until the beat: the clock from here) */
}
/* stopped where the sound would go on (pause, buffering) */
static void halt(int to)
{
    if (st == P_PLAY) {
        clock_stop();
        resume_ms = snd >= 0 ? written_ms() : ck_base;
    }
    snd_stop();
    st = to;
}

/* ================================================================ the queues */
/* n bytes (interleaved) into the sound queue, one in step frames of k channels kept (step 1: a copy in two parts; no
 * division a byte: a 68020's divu.l is 44 cycles, as much as a second of 22 kHz sound's ADPCM per second) */
static void aq_put(const signed char *src, unsigned frames, unsigned step)
{
    unsigned at = aq_w % aq_cap;
    if (step == 1) {
        unsigned n = frames * chans, a = aq_cap - at < n ? aq_cap - at : n;
        memcpy(aq + at, src, a);
        memcpy(aq, src + a, n - a);
        aq_w += n;
        return;
    }
    for (unsigned i = 0; i < frames; i += step)
        for (unsigned c = 0; c < chans; c++) {
            aq[at++] = src[i * chans + c];
            if (at == aq_cap)
                at = 0;
            aq_w++;
        }
}
static void queues_clear(void)
{
    vq_n = vq_h = 0;
    vb_head = 0;
    aq_r = aq_w = 0;
}
static int vq_alloc(unsigned n, unsigned *off)
{
    if (vq_n == VQMAX || n > vb_cap)
        return -1;
    if (!vq_n)
        *off = 0;
    else {
        unsigned tail = vq[vq_h].off;
        if (vb_head >= tail) {
            if (vb_cap - vb_head >= n) *off = vb_head;
            else if (tail > n) *off = 0;
            else return -1;
        } else if (tail - vb_head > n)
            *off = vb_head;
        else
            return -1;
    }
    vb_head = *off + n;
    return 0;
}
static void vq_push(const unsigned char *d, unsigned n, unsigned fno, int ispal, int key, unsigned off)
{
    struct vq *e = &vq[(vq_h + vq_n) % VQMAX];
    memcpy(vbuf + off, d, n);
    e->off = off;
    e->len = n;
    e->fno = fno;
    e->ispal = (unsigned char)ispal;
    e->key = (unsigned char)key;
    vq_n++;
}
static void vq_pop(void) { vq_h = (vq_h + 1) % VQMAX; vq_n--; }
static struct vq *vq_at(int i) { return &vq[(vq_h + i) % VQMAX]; }
static int vq_frames(void)
{
    int n = 0;
    for (int i = 0; i < vq_n; i++)
        n += !vq_at(i)->ispal;
    return n;
}

/* ================================================================ reading a ZMV stream */
static void stop_media(const char *why)
{
    say(ZTI_ERROR, "%s: %s", mname, why);
    halt(P_STOP);
    src_close(&S);
    media_end = 1;
}
static int zmv_begin(void)
{
    const char *why = 0;
    if (zmv_header(&H, src_ptr(&S), src_have(&S), &why) < 0) {
        stop_media(why ? why : "not a ZMV file");
        return -1;
    }
    unsigned fbs = H.bw * 4 * H.bh * 4;
    free(fb);
    free(IX);
    IX = 0;
    fb = calloc(fbs, 1);
    unsigned vw = H.bps < VQBYTES / 3 ? H.bps * 3 : VQBYTES;   /* (sized by the film: an 8 MB machine is full) */
    if (vw < 32768) vw = 32768;
    if (vw < H.pktmax * 2) vw = H.pktmax * 2;
    free(vbuf);
    vbuf = 0;
    for (unsigned c = vw; !vbuf && c >= vw / 4 && c >= H.pktmax; c /= 2)   /* (no such block: a smaller queue) */
        if ((vbuf = malloc(c)) != 0)
            vb_cap = c;
    rate = H.rate;
    chans = H.codec ? H.chans : 0;
    adiv = 1;
    if (rate && si.clock) {
        unsigned maxr = si.clock / SND_MINPER;
        adiv = (rate + maxr - 1) / maxr;
    }
    orate = rate ? rate / adiv : 0;
    if (!si.clock)                      /* no sound server: the picture alone */
        orate = 0;
    free(aq);
    aq = 0;
    aq_cap = orate ? orate * chans * 2 : 0;
    if (aq_cap && aq_cap < 8192)
        aq_cap = 8192;
    unsigned ac = H.pktmax * 2 + 16;
    if (aud_cap < ac) {
        free(aud_tmp);
        aud_tmp = malloc(ac);
        aud_cap = aud_tmp ? ac : 0;
    }
    if (aq_cap)
        aq = malloc(aq_cap);
    unsigned need = H.dataoff + H.pktmax + 64;  /* (the index and the largest packet fit the buffer) */
    if (S.net && H.bps < (128u << 10) && H.bps * 4 > S.cap && H.bps * 4 > need) {
        unsigned char *nb = realloc(S.buf, H.bps * 4);  /* (a stream: about 4 s of it, if there is room) */
        if (nb) {
            S.buf = nb;
            S.cap = H.bps * 4;
        }
    }
    if (need > S.cap) {
        unsigned char *nb = need <= (4u << 20) ? realloc(S.buf, need) : 0;
        if (!nb) {
            stop_media("its index or packets are too large for this player");
            return -1;
        }
        S.buf = nb;
        S.cap = need;
    }
    if (!fb || !vbuf || (aq_cap && !aq) || !aud_tmp) {
        stop_media("not enough memory for this video");
        return -1;
    }
    dur_ms = frame_ms(H.frames);
    stage = 1;
    if (verbose)
        dprintf(1, "%s: %s: ZMV %ux%u, %u frames at %u/%u fps, sound %s %u Hz x%u%s\n", ME, mname, H.w, H.h, H.frames,
                H.fnum, H.fden, H.codec == ZMVA_ADPCM ? "adpcm" : H.codec ? "pcm8" : "none", H.rate, H.chans,
                rate && !orate ? " (no sound server: not played)" : "");
    return 0;
}
/* the packets that are there taken while the queues have room -> 1 something taken */
static int zmv_take(void)
{
    int any = 0;
    if (stage == 0) {
        if (src_have(&S) < ZMV_HDR)
            return 0;
        if (zmv_begin() < 0)
            return 0;
        src_take(&S, ZMV_HDR);
    }
    if (stage == 1) {
        if (H.nidx) {
            if (S.pos < H.idxoff) {
                unsigned k = (unsigned)(H.idxoff - S.pos);
                if (src_have(&S) < k) return 0;
                src_take(&S, k);
            }
            if (src_have(&S) < H.nidx * 8)
                return 0;
            IX = malloc(H.nidx * sizeof *IX);
            if (!IX || zmv_index(&H, src_ptr(&S), IX) < 0) {
                free(IX);
                IX = 0;
                H.nidx = 0;
                say(ZTI_WARN, "%s: the index is damaged: seeking works only from the start", mname);
            }
            src_take(&S, H.nidx * 8);
        }
        if (S.pos < H.dataoff) {
            unsigned k = (unsigned)(H.dataoff - S.pos);
            if (src_have(&S) < k) return 0;
            src_take(&S, k);
        }
        stage = 2;
        broken = 1;
        t0_due = 1;
    }
    while (src_have(&S) >= 8 && !media_end) {
        unsigned tag, len;
        int k = zmv_packet(&H, src_ptr(&S), &tag, &len);
        if (k < 0) {
            stop_media("damaged: a packet longer than its header allows");
            return any;
        }
        if (src_have(&S) < (unsigned)k)
            break;
        const unsigned char *d = src_ptr(&S) + 8;
        if (tag == ZMV_PAL || tag == ZMV_VID) {
            unsigned fno = 0, fl = 0, off, o = 0;
            if (tag == ZMV_VID) {
                int r = zmv_video_info(d, len, &fno, &fl);
                if (r < 0) { refused++; src_take(&S, (unsigned)k); continue; }
                o = (unsigned)r;
                if (fno >= H.frames) { refused++; src_take(&S, (unsigned)k); continue; }
                next_vid = fno + 1;
            }
            if (vq_alloc(len - o, &off) < 0)
                break;
            vq_push(d + o, len - o, fno, tag == ZMV_PAL, (int)(fl & 1), off);
        } else if (tag == ZMV_AUD && aq) {
            unsigned first, fr;
            if (zmv_audio_info(&H, d, len, &first, &fr) < 0) { refused++; src_take(&S, (unsigned)k); continue; }
            unsigned keep = (fr + adiv - 1) / adiv;
            if (aq_cap - aq_have() < keep * chans)
                break;
            int r = zmv_audio(&H, d, len, aud_tmp, aud_cap);
            if (r > 0) {
                if (t0_due) {
                    resume_ms = (unsigned long)((unsigned long long)first * 1000u / rate);
                    t0_due = 0;
                }
                aq_put(aud_tmp, (unsigned)r, adiv);
            }
            src_take(&S, (unsigned)k);
            any = 1;
            feed();                     /* (a packet's sound decoded: a half due meanwhile written now) */
            continue;
        } else if (tag == ZMV_END)
            media_end = 1;
        src_take(&S, (unsigned)k);
        any = 1;
    }
    if (src_done(&S) && !media_end && src_have(&S) < 8 + 0u) {
        if (S.state == SRC_FAIL)
            stop_media(S.why ? S.why : "the stream failed");
        else
            media_end = 1;              /* (cut short: what came plays) */
    }
    if (src_done(&S) && !media_end && S.state == SRC_END) {
        unsigned tag, len;              /* a last packet longer than what is left: the file is cut short */
        if (src_have(&S) >= 8 && zmv_packet(&H, src_ptr(&S), &tag, &len) > (int)src_have(&S))
            media_end = 1;
    }
    return any;
}

/* ================================================================ a sound file */
static int sd_rd(void *ctx, void *buf, int n)
{
    struct sdsrc *s = ctx;
    if (s->npre) {
        int k = n < s->npre ? n : s->npre;
        memcpy(buf, s->pre, (u32)k);
        s->pre += k;
        s->npre -= k;
        return k;
    }
    return sys_read(s->fd, buf, (u32)n);
}
static void sd_close(void)
{
    if (sds.fd >= 0) {
        sdec_close(&sd);
        sys_close(sds.fd);
    }
    sds.fd = -1;
}
/* the file opened again and read up to the output frame skip -> 0, -1 (said) */
static int sd_open(unsigned long skip)
{
    static const char *const fn[] = { "raw", "WAV", "8SVX", "AIFF" };
    sd_close();
    sds.fd = sys_open(mpath, O_RDONLY);
    if (sds.fd < 0) {
        say(ZTI_ERROR, "%s: %s", mname, zstrerror(sds.fd) ? zstrerror(sds.fd) : "cannot open");
        return -1;
    }
    int n = 0;
    while (n < 12) {
        int r = sys_read(sds.fd, sd_head + n, (u32)(12 - n));
        if (r <= 0) break;
        n += r;
    }
    memset(&sd, 0, sizeof sd);
    sds.pre = sd_head;
    sds.npre = n;
    sd.rd = sd_rd;
    sd.ctx = &sds;
    sd.fmt = sdec_sniff(sd_head, n);
    if (sd.fmt == SDF_RAW || sdec_open(&sd) < 0) {
        say(ZTI_ERROR, "%s: %s", mname, sd.fmt == SDF_RAW ? "not a ZMV, WAV, 8SVX or AIFF file" : sd.why);
        sd_close();
        return -1;
    }
    sdec_out(&sd, si.clock ? si.clock / SND_MINPER : 28000, 0);
    orate = sd.outrate;
    chans = sd.mono ? 1 : 2;
    rate = orate;
    adiv = 1;
    unsigned bps = (unsigned)sd.chans * (unsigned)(sd.bits / 8);
    unsigned long frames = bps ? sd.left / bps : 0;
    if (sd.fib)
        frames = (unsigned long)sd.left * 2 / (unsigned)sd.chans;
    dur_ms = sd.rate ? (unsigned long)((unsigned long long)frames * 1000u / sd.rate) : 0;
    snprintf(sd_desc, sizeof sd_desc, "%s, %d-bit %s, %u Hz (played at %u Hz)", fn[sd.fmt], sd.bits,
             sd.chans == 2 ? "stereo" : "mono", sd.rate, orate);
    while (skip) {
        signed char tmp[1024];
        int k = sdec_read(&sd, tmp, (int)(skip < 512 ? skip : 512));
        if (k <= 0) break;
        skip -= (unsigned long)k;
    }
    return 0;
}
static int sd_take(void)
{
    if (sds.fd < 0 || media_end)
        return 0;
    int any = 0;
    for (int round = 0; round < 8; round++) {
        unsigned room = (aq_cap - aq_have()) / chans;
        if (room < 512)
            break;
        static signed char tmp[2048];
        int k = sdec_read(&sd, tmp, 1024 < (int)room ? 1024 : (int)room);
        if (k < 0) {
            say(ZTI_ERROR, "%s: %s", mname, sd.why);
            media_end = 1;
            break;
        }
        if (!k) {
            media_end = 1;
            break;
        }
        aq_put(tmp, (unsigned)k, 1);
        any = 1;
    }
    return any;
}

/* ================================================================ the picture */
struct geo { int win, x, y, s, sx, sy, vw, vh; };
static int geo(struct geo *g)
{
    if (kind != 1 || !fb)
        return 0;
    if (fsw >= 0) {
        int s = 1;
        while (s < 4 && (int)H.w * (s + 1) <= fsw_w && (int)H.h * (s + 1) <= fsw_h)
            s++;
        g->win = fsw;
        g->s = s;
        g->vw = (int)H.w * s <= fsw_w ? (int)H.w : fsw_w / s;
        g->vh = (int)H.h * s <= fsw_h ? (int)H.h : fsw_h / s;
        g->x = (fsw_w - g->vw * s) / 2;
        g->y = (fsw_h - g->vh * s) / 2;
    } else {
        if (!zw || !cv || cv->w <= 0 || cv->h <= 0)
            return 0;
        int s = dbl > 0 ? dbl : zt_cpu_fast() ? 2 : 1;     /* (automatic: doubled on a 68040/060 or Emu68) */
        if (s > 1 && ((int)H.w * s > cv->w || (int)H.h * s > cv->h))
            s = 1;
        g->win = zw->id;
        g->s = s;
        g->vw = (int)H.w * s <= cv->w ? (int)H.w : cv->w / s;
        g->vh = (int)H.h * s <= cv->h ? (int)H.h : cv->h / s;
        g->x = cv->x + (cv->w - g->vw * s) / 2;
        g->y = cv->y + (cv->h - g->vh * s) / 2;
    }
    if (!px_ok)
        g->s = 1;                       /* (an image is drawn at its size) */
    g->sx = ((int)H.w - g->vw) / 2;
    g->sy = ((int)H.h - g->vh) / 2;
    return g->vw > 0 && g->vh > 0;
}
static void present(void)
{
    struct geo g;
    if (!have_frame || !geo(&g))
        return;
    unsigned t = sys_hrtime();
    unsigned stride = H.bw * 4;
    if (px_ok) {                        /* (one request: each has a large cost of its own in the server, so bands made
                                         * a picture slower; the sound's halves are long enough instead) */
        int r = dpy_pixels(g.win, fb + (unsigned)g.sy * stride + (unsigned)g.sx, (int)stride, g.vw, g.vh, pal, g.x,
                           g.y, g.s);
        if (r < 0 && verbose)
            say(ZTI_WARN, "the frame was refused: %s", zstrerror(r) ? zstrerror(r) : "?");
    } else {                            /* an older server: the frame as an image, drawn and freed */
        if (!argb)
            argb = malloc(H.w * H.h * 4);
        if (!argb)
            return;
        for (int y = 0; y < g.vh; y++)
            for (int x = 0; x < g.vw; x++)
                argb[y * g.vw + x] = 0xFF000000u | pal[fb[(unsigned)(g.sy + y) * stride + (unsigned)(g.sx + x)]];
        int id = dpy_image_argb(g.vw, g.vh, argb);
        if (id > 0) {
            dpy_rimage(g.win, id, 0, 0, g.vw, g.vh, g.x, g.y, 255);
            dpy_flush();
            dpy_image_free(id);
        }
    }
    t = sys_hrtime() - t;
    tlog('S', tk_ms(t), (unsigned)g.s);
    blk("a picture", t);
    t_pres += t;
    pres_cost = (unsigned)((unsigned long long)t * 1000u / (si.eclock ? si.eclock : 709379));
}
static void fs_paint(void)
{
    if (fsw < 0)
        return;
    dpy_rfill(fsw, 0, 0, fsw_w, fsw_h, 0xFF000000u);
    dpy_flush();
    present();
}
static void canvas_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    (void)x; (void)y; (void)ww; (void)hh;
    int win = w->win->id;
    struct geo g;
    if (kind == 1 && have_frame && fsw < 0 && geo(&g)) {     /* black around the picture; the picture after the kit */
        int pw = g.vw * g.s, ph = g.vh * g.s;
        zt_fill(win, w->x, w->y, w->w, g.y - w->y, 0);
        zt_fill(win, w->x, g.y + ph, w->w, w->y + w->h - g.y - ph, 0);
        zt_fill(win, w->x, g.y, g.x - w->x, ph, 0);
        zt_fill(win, g.x + pw, g.y, w->x + w->w - g.x - pw, ph, 0);
        present_due = 1;
        return;
    }
    zt_fill(win, w->x, w->y, w->w, w->h, 0);
    const char *l1 = kind == 2 ? mname : kind == 1 ? (fsw >= 0 ? "(full screen)" : "") : "No file: Ctrl+O opens one";
    const char *l2 = kind == 2 ? sd_desc : "";
    int fh = zt_font[ZF_UI].height, cy = w->y + w->h / 2 - fh;
    if (*l1) {
        int tw = zt_textw(ZF_HEAD, l1, (int)strlen(l1));
        zt_text(win, ZF_HEAD, w->x + (w->w - tw) / 2, cy, 0xE0E0E0, -1, l1, (int)strlen(l1));
    }
    if (*l2) {
        int tw = zt_textw(ZF_UI, l2, (int)strlen(l2));
        zt_text(win, ZF_UI, w->x + (w->w - tw) / 2, cy + fh * 2, 0xA0A0A0, -1, l2, (int)strlen(l2));
    }
}

/* ================================================================ playing */
static void show_time(void)
{
    if (!l_time)
        return;
    unsigned long t = now_ms() / 1000, d = dur_ms / 1000;
    char nb[48];
    snprintf(nb, sizeof nb, "%lu:%02lu / %lu:%02lu%s", t / 60, t % 60, d / 60, d % 60,
             st == P_BUFFER && kind ? " ..." : "");
    if (strcmp(nb, timebuf)) {
        strcpy(timebuf, nb);
        zt_settext(l_time, timebuf);
    }
    if (sl_seek && seek_drag < 0 && dur_ms) {
        int v = (int)((unsigned long long)now_ms() * 1000u / dur_ms);
        if (v != sl_seek->value)
            zt_set(sl_seek, v);
    }
}
static void play_label(void)
{
    if (b_play)
        zt_settext(b_play, st == P_PLAY || st == P_BUFFER ? "Pause" : "Play");
}
static long seek_later = -1;            /* a seek asked before the stream's header came: done when it is there */
static void seek_to(unsigned long ms)
{
    if (kind == 1 && stage < 2 && !media_end) {
        seek_later = (long)ms;
        return;
    }
    if (!kind || (kind == 1 && stage < 2))
        return;
    if (ms > dur_ms)
        ms = dur_ms;
    int was = st == P_PLAY || st == P_BUFFER;
    halt(P_PAUSE);
    queues_clear();
    media_end = 0;
    if (kind == 2) {
        if (sd_open((unsigned long)((unsigned long long)ms * orate / 1000u)) < 0)
            return;
        resume_ms = ms;
    } else {
        unsigned long off = H.dataoff;
        unsigned fr = 0;
        for (unsigned i = 0; i < H.nidx && IX; i++)
            if (frame_ms(IX[i].frame) <= ms) {
                off = IX[i].off;
                fr = IX[i].frame;
            }
        if (S.net && S.noranges && off != H.dataoff)
            say(ZTI_INFO, "this server sends no parts of files: read again up to the place");
        if (verbose)
            dprintf(1, "%s: seek to %lu ms: the keyframe %u at %lu\n", ME, ms, fr, off);
        if (src_seek(&S, off) < 0) {
            stop_media(S.why ? S.why : "cannot seek");
            return;
        }
        stage = 2;
        broken = 1;
        t0_due = 1;
        next_vid = fr;
        resume_ms = frame_ms(fr);
    }
    ck_base = resume_ms;
    st = was ? P_BUFFER : P_PAUSE;
    show_one = !was;
    play_label();
    show_time();
}
static void toggle(void)
{
    if (!kind)
        return;
    if (st == P_PLAY || st == P_BUFFER)
        halt(P_PAUSE);
    else if (st == P_END)
        seek_to(0), st = P_BUFFER;
    else
        st = P_BUFFER;                  /* (goes when enough is there) */
    play_label();
}
static int ready(void)
{
    if (media_end || vq_n >= VQMAX - 1)     /* (the pictures' queue full: nothing more can be read until they go) */
        return 1;
    if (kind == 2 || orate)
        return aq_ms() >= (unsigned long)(S.net ? START_MS * 5 / 2 : START_MS) || aq_have() * 2 > aq_cap;
    return vq_frames() >= (S.net ? 25 : 8) || vq_n == VQMAX;
}
/* the frames whose time has come: decoded, the last one shown */
static void video_step(void)
{
    unsigned long now = now_ms();
    if (vq_n > 1 && st == P_PLAY) {     /* far behind: on from the last keyframe due (its palette before it) */
        int k = -1;
        for (int i = 0; i < vq_n; i++) {
            struct vq *e = vq_at(i);
            if (!e->ispal && e->key && frame_ms(e->fno) <= now)
                k = i;
        }
        struct vq *h0 = 0;
        for (int i = 0; i < vq_n && !h0; i++)
            if (!vq_at(i)->ispal)
                h0 = vq_at(i);
        if (k > 0 && h0 && frame_ms(h0->fno) + 1000 < now) {
            if (vq_at(k - 1)->ispal)
                k--;
            for (int i = 0; i < k; i++) {
                skipped += !vq_at(0)->ispal;
                vq_pop();
            }
        }
    }
    int decoded = 0;
    static unsigned said;
    if (verbose == 2 && sys_ticks() - said >= 50 && vq_n) {
        said = sys_ticks();
        dprintf(1, "%s: video at %lu ms: state %d, %d queued, the first %u%s%s, broken %d\n", ME, now, st, vq_n,
                vq_at(0)->fno, vq_at(0)->ispal ? " (palette)" : "", vq_at(0)->key ? " (key)" : "", broken);
    }
    while (vq_n) {
        struct vq *e = vq_at(0);
        if (e->ispal) {
            if (zmv_palette(pal, vbuf + e->off, e->len, 1) < 0)
                refused++;
            vq_pop();
            continue;
        }
        if (st != P_PLAY && !show_one)
            break;
        if (st == P_PLAY && frame_ms(e->fno) > now)
            break;
        int late = 0;
        if (st == P_PLAY)
            for (int i = 1; i < vq_n; i++) {
                struct vq *n = vq_at(i);
                if (!n->ispal) {
                    late = frame_ms(n->fno) <= now;
                    break;
                }
            }
        if (broken && !e->key) {
            skipped++;
            vq_pop();
            continue;
        }
        feed();
        unsigned t = sys_hrtime();
        int r = zmv_frame(fb, H.bw, H.bh, vbuf + e->off, e->len, e->key);
        t = sys_hrtime() - t;
        tlog('D', e->fno, tk_ms(t));
        blk("a decode", t);
        t_dec += t;
        if (verbose == 2)
            dprintf(1, "%s: frame %u at %lu ms: %s%s\n", ME, e->fno, now, r < 0 ? "refused" : "decoded",
                    late ? ", late" : "");
        vq_pop();
        if (r < 0) {
            broken = 1;
            refused++;
            continue;
        }
        broken = 0;
        have_frame = 1;
        decoded++;
        int tight = 0;                  /* (the next half due before this picture could be shown: it waits) */
        if (st == P_PLAY && !show_one && ck_snd && synced && pres_cost + 40 < (unsigned)HALF_MS) {
            unsigned ec = si.eclock ? si.eclock : 709379;
            int d = (int)(due - sys_hrtime()), need = (int)((pres_cost + 20) * (ec / 1000));
            tight = d > 0 && d < need;
        }
        if (late || tight || (st == P_PLAY && !show_one && now < next_pres)) {
            tlog('X', late ? 1 : tight ? 2 : 3, 0);
            dropped++;                  /* (decoded: the next frame is drawn over it) */
            continue;
        }
        feed();
        present();
        shown++;
        next_pres = now_ms() + pres_cost / 2;   /* a slow machine shows fewer pictures and stays usable */
        if (show_one) {
            show_one = 0;
            break;
        }
    }
    (void)decoded;
}
static int ended(void)
{
    if (!media_end || vq_frames())
        return 0;
    if (snd >= 0 && (aq_have() || now_ms() < written_ms()))
        return 0;
    if (kind == 1 && now_ms() < dur_ms && !orate)
        return 0;
    return 1;
}
static void step(void)
{
    if (!kind)
        return;
    feed();
    unsigned tr = sys_hrtime();
    if (kind == 1 && (S.state != SRC_IDLE))
        src_pump(&S);
    blk("a read", sys_hrtime() - tr);
    tlog('R', tk_ms(sys_hrtime() - tr), 0);
    for (int i = 0; i < 4; i++) {
        feed();
        tr = sys_hrtime();
        int k = kind == 1 ? zmv_take() : sd_take();
        blk("the packets", sys_hrtime() - tr);
        tlog('P', tk_ms(sys_hrtime() - tr), (unsigned)k);
        if (!k)
            break;
        if (kind != 1)
            continue;
        feed();
        tr = sys_hrtime();
        k = src_pump(&S);
        blk("a read", sys_hrtime() - tr);
        tlog('r', tk_ms(sys_hrtime() - tr), k > 0 ? (unsigned)k : 0);
        if (k <= 0)
            break;
    }
    if (st == P_BUFFER && ready())
        go();
    if (st == P_PLAY) {
        if (snd < 0 && orate)           /* (no sound stream: the sound is dropped as its time passes) */
            aq_r = aq_w;
        snd_feed();
        if (ended()) {
            halt(P_END);
            ck_base = dur_ms;
            play_label();
        } else if (!media_end && vq_n < VQMAX - 1 && ((orate && snd >= 0 && aq_have() / chans < hfr() && now_ms() + 20 >= written_ms()) ||
                                  (!orate && !vq_frames()))) {
            if (verbose) {
                unsigned tag = 0, len = 0;
                if (kind == 1 && src_have(&S) >= 8)
                    zmv_packet(&H, src_ptr(&S), &tag, &len);
                dprintf(1, "%s: buffering at %lu ms (sound queued %u, frames %d, bytes read ahead %u, next %08x %u, "
                        "source %d, at %lu)\n", ME, now_ms(), aq_have(), vq_n, src_have(&S), tag, len, S.state, S.pos);
            }
            halt(P_BUFFER);             /* the stream cannot keep up: wait for more */
            play_label();
        }
    }
    if (kind == 1 && stage == 2 && seek_later >= 0) {
        unsigned long ms = (unsigned long)seek_later;
        seek_later = -1;
        seek_to(ms);
    }
    if (kind == 1)
        video_step();
}

/* ================================================================ opening */
static void media_close(void)
{
    seek_later = -1;
    halt(P_STOP);
    src_close(&S);
    sd_close();
    queues_clear();
    kind = 0;
    have_frame = 0;
    media_end = 0;
    stage = 0;
    dur_ms = 0;
    ck_base = 0;
    ck_run = 0;
    free(argb);
    argb = 0;
}
static int media_open(const char *path)
{
    media_close();
    snprintf(mpath, sizeof mpath, "%s", path);
    mname = strrchr(mpath, '/') ? strrchr(mpath, '/') + 1 : mpath;
    if (!*mname)
        mname = mpath;
    int net = !strncmp(path, "http://", 7) || !strncmp(path, "https://", 8);
    if (!net) {                         /* a sound file? (its first bytes) */
        unsigned char h[12];
        int fd = sys_open(path, O_RDONLY), n = fd < 0 ? fd : sys_read(fd, h, 12);
        if (fd >= 0)
            sys_close(fd);
        if (fd < 0) {
            say(ZTI_ERROR, "%s: %s", path, zstrerror(fd) ? zstrerror(fd) : "cannot open");
            return -1;
        }
        if (n >= 4 && memcmp(h, "ZMV1", 4)) {
            if (sd_open(0) < 0)
                return -1;
            free(aq);
            aq_cap = orate * chans * 2;
            aq = malloc(aq_cap);
            if (!aq) {
                sd_close();
                say(ZTI_ERROR, "%s: not enough memory", mname);
                return -1;
            }
            kind = 2;
            resume_ms = 0;
            st = P_BUFFER;
            goto opened;
        }
    }
    if (src_open(&S, path, 0, net ? NETBUF : FILEBUF) < 0) {
        say(ZTI_ERROR, "%s: %s", path, S.why ? S.why : "cannot open");
        return -1;
    }
    kind = 1;
    stage = 0;
    st = P_BUFFER;
    resume_ms = 0;
opened:
    if (zw)
        dpy_title(zw->id, mname);
    if (zw)
        zt_draw(cv);
    play_label();
    timebuf[0] = 0;
    show_time();
    if (verbose)
        dprintf(1, "%s: %s opened\n", ME, mpath);
    return 0;
}

/* ================================================================ fullscreen */
static void full_leave(void)
{
    if (fsw < 0)
        return;
    dpy_destroy(fsw);
    fsw = -1;
    if (zw)
        zt_draw(cv);
}
static void full(void)
{
    if (fsw >= 0) {
        full_leave();
        return;
    }
    fsw = dpy_window(WK_OVERLAY, ME, 0, 0, dpy_w, dpy_h, 0);
    if (fsw < 0) {
        say(ZTI_WARN, "full screen: %s", zstrerror(fsw) ? zstrerror(fsw) : "refused");
        fsw = -1;
        return;
    }
    struct dpyinfo in;
    fsw_w = dpy_w;
    fsw_h = dpy_h;
    if (dpy_info(fsw, &in) == 0) {
        fsw_w = in.w;
        fsw_h = in.h;
    }
    fs_paint();
}

/* ================================================================ keys */
enum { A_NONE, A_PLAY, A_BACK, A_FWD, A_BACK30, A_FWD30, A_VUP, A_VDOWN, A_MUTE, A_FULL, A_DOUBLE, A_OPEN, A_HELP,
       A_QUIT, A_CANCEL, A_N };
static const char *const actname[A_N] = { "none", "play-pause", "seek-back", "seek-forward", "seek-back-more",
                                          "seek-forward-more", "volume-up", "volume-down", "mute", "full", "double",
                                          "open", "help", "quit", "cancel" };
static const char defkeys[] =
    "# zenith-player's keys (docs/man/zenith-player.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<Space> play-pause\np play-pause\n<Left> seek-back\n<Right> seek-forward\n<S-Left> seek-back-more\n"
    "<S-Right> seek-forward-more\n<Up> volume-up\n+ volume-up\n<Down> volume-down\n- volume-down\nm mute\nf full\n"
    "<Return> full\nx double\no open\n<C-o> open\n? help\n<Help> help\n<F1> help\nq quit\n<C-c> quit\n<Esc> cancel\n";
static struct kbind binds[48];
static struct keyset K = { actname, A_N, binds, 0, 48, "" };
static int prefix;
static struct zt_win *helpw;
static void set_volume(void)
{
    if (snd >= 0)
        snd_volume(snd, muted ? 0 : (unsigned)vol);
    if (sl_vol && sl_vol->value != vol)
        zt_set(sl_vol, vol);
}
static const char *help_item(struct zt_w *w, int i)
{
    (void)w;
    static char b[80];
    int k = 0;
    for (int j = 0; j < K.n; j++)
        if (K.b[j].act && k++ == i) {
            char n1[12], n2[12] = "";
            keys_name(K.b[j].k1, n1);
            if (K.b[j].k2) keys_name(K.b[j].k2, n2);
            snprintf(b, sizeof b, "%-10s%-4s %s", n1, n2, actname[K.b[j].act]);
            return b;
        }
    return "";
}
static void help_close(struct zt_win *z) { (void)z; if (helpw) zt_close(helpw); helpw = 0; }
static void help_key(struct zt_win *z, int k) { if (k == 27 || k == 'q') help_close(z); }
static void help(void)
{
    if (helpw)
        return;
    int n = 0;
    for (int j = 0; j < K.n; j++)
        n += K.b[j].act != 0;
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head("Keys"));
    zt_add(box, zt_label("~/.config/zenith-player/keys changes them. Esc closes this."))->flags |= ZWF_DIM | ZWF_SMALL;
    struct zt_w *l = zt_add(box, zt_list(n, help_item, 0));
    l->sh = (short)(10 * zt_th.row);
    helpw = zt_window("zenith-player keys", box, 0, 0);
    if (helpw) {
        helpw->close = help_close;
        helpw->key = help_key;
        helpw->focus = l;
    }
}
static void opened_cb(const char *path)
{
    if (path)
        media_open(path);
}
static void act(int a)
{
    switch (a) {
    case A_PLAY: toggle(); break;
    case A_BACK: case A_BACK30: {
        unsigned long d = a == A_BACK ? 5000 : 30000, t = now_ms();
        seek_to(t > d ? t - d : 0);
        break;
    }
    case A_FWD: case A_FWD30: seek_to(now_ms() + (a == A_FWD ? 5000 : 30000)); break;
    case A_VUP: vol = vol + 8 > 64 ? 64 : vol + 8; muted = 0; set_volume(); break;
    case A_VDOWN: vol = vol < 8 ? 0 : vol - 8; set_volume(); break;
    case A_MUTE: muted = !muted; set_volume(); say(ZTI_INFO, muted ? "sound off" : "sound on"); break;
    case A_FULL: full(); break;
    case A_DOUBLE: {
        struct geo g;
        dbl = geo(&g) && g.s == 2 ? 1 : 2;
        if (zw) zt_draw(cv);
        break;
    }
    case A_OPEN: zt_choose("Open a video or a sound", "/", 0, 0, opened_cb); break;
    case A_HELP: help(); break;
    case A_QUIT: quit = 1; zt_quit(); break;
    case A_CANCEL: full_leave(); break;
    }
}
static int key(const struct dpyev *e)
{
    int k = keys_code(e);
    if (!k)
        return 0;
    const struct kbind *b;
    if (prefix) {
        b = keys_find(&K, prefix, k);
        prefix = 0;
    } else if (keys_prefix(&K, k)) {
        prefix = k;
        return 1;
    } else
        b = keys_find(&K, k, 0);
    if (!b || !b->act)
        return 0;
    act(b->act);
    return 1;
}
static int hook(struct dpyev *e)
{
    if (verbose > 1 && e->type == EV_KEY)
        dprintf(1, "%s: key 0x%02x (qualifiers 0x%x) for window %u (ours %d, full screen %d)\n", ME, e->code, e->qual,
                e->win, zw ? zw->id : -1, fsw);
    if (fsw >= 0 && e->win == fsw) {
        if (e->type == EV_KEY) {
            if (!(e->code & 0x80))
                key(e);
        } else if (e->type == EV_EXPOSE)
            fs_paint();
        else if (e->type == EV_BUTTON && !(e->code & 0x80))
            full_leave();
        return 1;
    }
    if (zw && e->win == zw->id && e->type == EV_KEY && !(e->code & 0x80))
        return key(e);
    return 0;
}

/* ================================================================ the window */
static void b_play_fn(struct zt_w *w) { (void)w; toggle(); }
static void b_full_fn(struct zt_w *w) { (void)w; full(); }
static void b_open_fn(struct zt_w *w) { (void)w; act(A_OPEN); }
static void seek_fn(struct zt_w *w) { seek_drag = w->value; }
static void vol_fn(struct zt_w *w) { vol = w->value; muted = 0; set_volume(); }
static void build(int ax, int ay, int ww, int wh)
{
    struct zt_w *root = zt_vbox();
    int pw = kind == 1 && H.w ? (int)H.w * 2 : 320, ph = kind == 1 && H.h ? (int)H.h * 2 : 180;
    if (pw > dpy_w * 3 / 4) pw /= 2, ph /= 2;
    cv = zt_add(root, zt_canvas(pw, ph, canvas_paint, 0));
    bar = zt_add(root, zt_infobar());
    bar->flags |= ZWF_FILL;
    struct zt_w *row = zt_add(root, zt_hbox());
    row->flags |= ZWF_FILL;
    b_play = zt_add(row, zt_button("Play", b_play_fn));
    l_time = zt_add(row, zt_label("0:00 / 0:00"));
    l_time->sw = (short)zt_textw(ZF_UI, "00:00 / 00:00 ...", 17);
    sl_seek = zt_add(row, zt_slider(0, 1000, 0, seek_fn));
    sl_seek->flags |= ZWF_GROW;
    sl_seek->sw = (short)zt_px(30);
    sl_vol = zt_add(row, zt_slider(0, 64, vol, vol_fn));
    sl_vol->sw = (short)zt_px(16);
    zt_add(row, zt_button("Open", b_open_fn));
    zt_add(row, zt_button("Full", b_full_fn));
    zw = ax >= 0 ? zt_window_at(mname[0] ? mname : "Player", root, ax, ay, ww, wh)
                 : zt_window(mname[0] ? mname : "Player", root, ww, wh);
}

/* ================================================================ -B: decode every frame, time it */
static unsigned crc_t[256];
static unsigned crc(unsigned c, const unsigned char *p, unsigned n)
{
    if (!crc_t[1])
        for (unsigned i = 0; i < 256; i++) {
            unsigned v = i;
            for (int k = 0; k < 8; k++)
                v = v >> 1 ^ (0xEDB88320u & (0u - (v & 1)));
            crc_t[i] = v;
        }
    c = ~c;
    while (n--)
        c = crc_t[(c ^ *p++) & 255] ^ c >> 8;
    return ~c;
}
static int bench(const char *path, int usec)
{
    u32 len;
    unsigned char *f = (unsigned char *)zslurp(path, 64u << 20, &len);
    if (!f) {
        dprintf(2, "%s: %s: %s\n", ME, path, zwhy("cannot read it"));
        return 1;
    }
    const char *why = 0;
    if (zmv_header(&H, f, len, &why) < 0) {
        dprintf(2, "%s: %s: %s\n", ME, path, why);
        return 1;
    }
    unsigned fbs = H.bw * 4 * H.bh * 4, n = 0, acrc = 0;
    unsigned char *frame = calloc(fbs, 1);
    signed char *as = malloc(H.pktmax * 2 + 16);
    if (!frame || !as) {
        dprintf(2, "%s: not enough memory\n", ME);
        return 1;
    }
    unsigned long long dec = 0, adec = 0;
    unsigned dmin = ~0u, dmax = 0, ec = si.eclock ? si.eclock : 709379;
    int (*fn)(unsigned char *, unsigned, unsigned, const unsigned char *, unsigned, int) = usec ? zmv_frame_c : zmv_frame;
    for (unsigned p = H.dataoff; p + 8 <= len;) {
        unsigned tag, l;
        int k = zmv_packet(&H, f + p, &tag, &l);
        if (k < 0 || l > len - p - 8) {
            dprintf(2, "%s: %s: damaged at %u\n", ME, path, p);
            return 1;
        }
        const unsigned char *d = f + p + 8;
        if (tag == ZMV_END)
            break;
        if (tag == ZMV_VID) {
            unsigned fno, fl;
            int o = zmv_video_info(d, l, &fno, &fl);
            unsigned t = sys_hrtime();
            int r = o < 0 ? o : fn(frame, H.bw, H.bh, d + o, l - (unsigned)o, (int)(fl & 1));
            t = sys_hrtime() - t;
            if (r < 0) {
                dprintf(1, "%u refused\n", fno);
            } else {
                dec += t;
                if (t < dmin) dmin = t;
                if (t > dmax) dmax = t;
                dprintf(1, "%u %08x\n", fno, crc(0, frame, fbs));
            }
            n++;
        } else if (tag == ZMV_AUD && H.codec) {
            unsigned t = sys_hrtime();
            int r = zmv_audio(&H, d, l, as, H.pktmax * 2 + 16);
            adec += sys_hrtime() - t;
            if (r > 0)
                acrc = crc(acrc, (const unsigned char *)as, (unsigned)r * H.chans);
        }
        p += (unsigned)k;
    }
    dprintf(1, "audio %08x\n", acrc);
    unsigned long us = n ? (unsigned long)(dec * 1000000u / ec / n) : 0;
    dprintf(1, "%s: bench: %u frames of %ux%u decoded (%s), %lu us a frame (least %lu, most %lu), sound %lu us a "
            "second of it\n", ME, n, H.w, H.h, usec ? "C" : "assembler", us,
            (unsigned long)((unsigned long long)dmin * 1000000u / ec), (unsigned long)((unsigned long long)dmax * 1000000u / ec),
            H.frames && H.rate ? (unsigned long)(adec * 1000000u / ec / ((unsigned long long)H.frames * H.fden / H.fnum + 1)) : 0);
    return 0;
}

/* ================================================================ main */
static const char USAGE[] = "usage: zenith-player [-v] [-f] [-x] [-at X Y] [-size W H] [FILE | URL]\n"
                            "       zenith-player -K\n"
                            "       zenith-player -B [-c] FILE\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int ax = -1, ay = -1, ww = 0, wh = 0, fs = 0, i = 1, bmode = 0, bc = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        sys_write(1, defkeys, sizeof defkeys - 1);
        return 0;
    }
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-v")) verbose++;
        else if (!strcmp(o, "-f")) fs = 1;
        else if (!strcmp(o, "-x")) dbl = 2;
        else if (!strcmp(o, "-B")) bmode = 1;
        else if (!strcmp(o, "-c")) bc = 1;
        else if (!strcmp(o, "-at") && i + 2 < argc) { ax = atoi(argv[i + 1]); ay = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(o, "-size") && i + 2 < argc) { ww = atoi(argv[i + 1]); wh = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(o, "--")) { i++; break; }
        else zbadopt(o, USAGE);
    }
    if (argc - i > 1 || (bmode && argc - i != 1) || (bc && !bmode))
        zusage(USAGE);
    signal(SIGPIPE, SIG_IGN);
    if (snd_info(&si, 0) < 0)
        memset(&si, 0, sizeof si);      /* (no sound server: pictures only) */
    if (bmode)
        return bench(argv[i], bc);
    src_verbose = verbose;
    if (keys_load(&K, defkeys, sizeof defkeys - 1, ME) && verbose)
        dprintf(1, "%s: wrote ~/.config/zenith-player/keys\n", ME);
    if (K.bad[0])
        dprintf(2, "%s: keys: %s\n", ME, K.bad);
    int r = zt_open(ME);
    if (r < 0) {
        dprintf(2, "%s: the display server: %s\n", ME, zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    if (!zt_rgb) {
        dprintf(2, "%s: needs Zenith's desktop on a graphics card\n", ME);
        zt_end();
        return 1;
    }
    px_ok = (zt_caps.flags & DPYCAP_PIXELS) != 0;
    if (verbose && !px_ok)
        dprintf(1, "%s: an older display server: frames drawn as images (slower)\n", ME);
    zt_event_hook = hook;
    if (i < argc) {
        media_open(argv[i]);
        for (int k = 0; k < (S.net ? 10 : 50) && kind == 1 && stage < 1 && !src_done(&S); k++) {   /* the header
                                         * first: the picture's size (a stream: at most 0.1 s, the window comes first) */
            struct pollfd pf = { S.fd, (short)src_events(&S), 0 };
            if (pf.events) sys_evwait(&pf, 1, 10);
            src_pump(&S);
            zmv_take();
        }
    }
    build(ax, ay, ww, wh);
    if (!zw) {
        dprintf(2, "%s: the window: %s\n", ME, zwhy("refused"));
        return 1;
    }
    zw->focus = b_play;
    play_label();
    show_time();
    if (fs)
        full();
    unsigned last_ui = 0;
    underruns0 = si.underruns;
    if (verbose)
        cpu_take(0);
    tl_t0 = sys_hrtime();
    while (!quit) {
        /* the wait: the display, the stream, and the next thing due */
        int ticks = 25;
        if (st == P_PLAY) {
            ticks = snd_wait();
            if (ticks > 2 && !ck_snd)
                ticks = 2;
            if (vq_n) {
                long d = (long)frame_ms(vq_at(0)->fno) - (long)now_ms();
                if (d / 10 < ticks) ticks = d <= 0 ? 0 : (int)(d / 10);
            }
        } else if (st == P_BUFFER || show_one)
            ticks = 1;
        struct pollfd pf[2] = { { dpy_port(), POLLPORT | POLLRDBAND, 0 }, { S.fd, (short)src_events(&S), 0 } };
        int np = kind == 1 && pf[1].events && S.fd >= 0 ? 2 : 1;
        unsigned tw = sys_hrtime();
        if (ticks)
            sys_evwait(pf, (u32)np, ticks);
        tw = sys_hrtime() - tw;
        tlog('W', (unsigned)ticks, tk_ms(tw));
        if (tw > (unsigned)ticks * ((si.eclock ? si.eclock : 709379) / 100u))
            blk("the wait", tw - (unsigned)ticks * ((si.eclock ? si.eclock : 709379) / 100u));
        tw = sys_hrtime();
        int zs = zt_step(0);
        blk("the window", sys_hrtime() - tw);
        if (sys_hrtime() - tw > (si.eclock ? si.eclock : 709379) / 200)
            tlog('Z', tk_ms(sys_hrtime() - tw), 0);
        if (zs <= 0 || quit)
            break;
        if (zw && zw->gone)
            break;
        if (seek_drag >= 0 && zw->press != sl_seek) {
            unsigned long t = (unsigned long)((unsigned long long)dur_ms * (unsigned)seek_drag / 1000u);
            seek_drag = -1;
            seek_to(t);
        }
        step();
        if (present_due) {
            present_due = 0;
            present();
        }
        if (sys_ticks() - last_ui >= 25) {
            last_ui = sys_ticks();
            show_time();
        }
        dpy_flush();
    }
    if (verbose) {
        unsigned ec = si.eclock ? si.eclock : 709379;
        struct sndinfo e = si;          /* (the last one read: a new question would start sndd again) */
        dprintf(1, "%s: shown %u, dropped %u, skipped %u, refused %u; decoding %lu us and showing %lu us a frame; "
                "sound underruns %u\n", ME, shown, dropped, skipped, refused,
                shown + dropped ? (unsigned long)((unsigned long long)t_dec * 1000000u / ec / (shown + dropped)) : 0,
                shown ? (unsigned long)((unsigned long long)t_pres * 1000000u / ec / shown) : 0, e.underruns - underruns0);
        cpu_take(1);
        if (hl_n)
            dprintf(1, "%s: halves written %u: late under 20 ms %u, 20-100 %u, 100-160 %u, more %u; the beat taken "
                    "again %u; the latest %u ms (after %s, %u ms)\n", ME, hl_n, hl_late[0], hl_late[1], hl_late[2],
                    hl_late[3], hl_resync, hl_worst, hl_worst_what, hl_worst_blk);
        for (unsigned k = 0; k < tln; k++)
            dprintf(1, "%s: tl %u %c %u %u\n", ME, tl[k].t, tl[k].what, tl[k].a, tl[k].b);
        for (unsigned k = 0; k < hl_trn; k++)
                dprintf(1, "%s: a half %u ms late, after %s (%u ms)\n", ME, hl_tr[k].late, hl_tr[k].what, hl_tr[k].blk);
    }
    full_leave();
    media_close();
    zt_end();
    return 0;
}
