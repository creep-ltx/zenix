/* SPDX-License-Identifier: GPL-2.0-only */
/* The guest runtime's audio.device (DESIGN D57, docs/d57-zine-guest.md 22, 23.27). Three ways, chosen by what the program does:
 *  - it allocates channels and writes Paula's registers itself, as players do: the four channels are taken from Zenix's sound
 *    server (a frames stream that is never given a frame, so the server leaves the chip alone) and the chip's page is granted;
 *  - it writes Paula's registers and never asked for channels (many players of the 1990s): the same stream, and the kernel passes
 *    on those writes alone (GUEST_CHIPS 2, 23.33), so that the rest of the chips stays closed to it;
 *  - it plays with CMD_WRITE: the four channels are mixed here into one stereo stream of the server, which needs no
 *    permission. The server fetches the sound from a ring here (SND_RING, d141 5), so that nothing has to be asked of it
 *    while it plays: a guest's interrupt inside another server's call could not. The stream has the first write's period, so one sound alone is played byte for byte as it is.
 * Written from the RKRM Devices ("Audio Device"), the autodocs and the NDK's names and numbers (devices/audio.h). IOAudio:
 * io_Unit 24 (the channels, a mask), io_Command 28, io_Flags 30, io_Error 31, ioa_AllocKey 32, ioa_Data 34, ioa_Length 38,
 * ioa_Period 42, ioa_Volume 44, ioa_Cycles 46, ioa_WriteMsg 48. */
#include "guest.h"
#include "../sndlib.h"

enum { CMD_RESET = 1, CMD_READ, CMD_WRITE, CMD_UPDATE, CMD_CLEAR, CMD_STOP, CMD_START, CMD_FLUSH, ADCMD_FREE, ADCMD_SETPREC,
       ADCMD_FINISH, ADCMD_PERVOL, ADCMD_LOCK, ADCMD_WAITCYCLE, ADCMD_ALLOCATE = 32 };
#define ADIOF_PERVOL 0x10
#define ADIOF_SYNCCYCLE 0x20
#define ADIOF_WRITEMESSAGE 0x80
#define ADIOERR_NOALLOCATION (-10)
#define ADIOERR_ALLOCFAILED (-11)
#define IOERR_ABORTED (-2)
#define IOERR_NOCMD (-3)
#define FOREVER 0xFFFFFFFFu
#define HALF 30                         /* ms: the server's halves ... */
#define AHEAD 90                        /* ... and what is mixed ahead of what is heard, in the server and the ring together */
#define SLOWEST 360                     /* the stream's longest period (9,850 a second): a slower sound's bytes are repeated */
#define CHUNK 128                       /* frames mixed at a time */
#define RING 4096u                      /* frames in the ring: more than AHEAD at the highest rate */
#define EARLY 70                        /* ms that a write with a next one behind it is replied before its end */
#define STEP 2                          /* ticks between two looks without a server */

u8 *gx_audio;
u8 gx_audio_on;                         /* CMD_WRITEs are playing: gx_ints calls gx_audio_tick */
static int snd = -1;                    /* the frames stream of a program that has the chip itself */
u8 gx_chip;
static u16 key[4], lastkey;             /* a channel's allocation, 0: free */
static struct zlist locks;              /* the ADCMD_LOCKs, each done when one of its channels is freed (d29 16.53) */
static struct ch {
    struct zlist q;                     /* the writes, in order: those that have been mixed but not heard yet are first */
    u8 *play;                           /* the one being mixed, 0: none */
    const s8 *d;
    u32 len, at, left;                  /* its bytes, the next one, the cycles after this one */
    u16 frac, per, vol;
    u8 stopped, fresh;                  /* CMD_STOP; not a byte of it mixed yet */
    u8 *cyc;                            /* an ADCMD_WAITCYCLE */
} ch[4];
/* what is to be replied when a frame has been heard */
enum { E_WRITE, E_MSG, E_PLAIN };
#define NEV 32
static struct ev { u8 *io; u32 at; u8 kind, early; } ev[NEV];
static u32 nev;
static int h = -1;                      /* the stream; -1: none could be had, the time passes in silence */
static u32 per0, rate, fed, ahead, tl;  /* its period and rate; frames mixed, not yet heard; the tick of the last look */
static struct sndring *rg;              /* the ring; a side's bytes at side[] */
static s8 *side[2];
static u32 eclk = 709379;
static int rport = -1;

/* inside another server's call, cut by an interrupt: nothing can be asked now (a server's own -EBUSY means something else) */
static int cut(void) { return gx_async && sys_getpid() == -EBUSY; }
/* no pretend interrupt and no other task in here; then whoever was woken meanwhile, if he is better */
static int hold(void)
{
    int was = gx_ints_hold(1);
    P8(G.exec, ZO_ExecBase_IDNestCnt)++;
    return was;
}
static void unhold(int was)
{
    P8(G.exec, ZO_ExecBase_IDNestCnt)--;
    gx_ints_hold(was);
    if (gx_held && !was && !gx_async)
        gx_resched();
}

static void reply(u8 *io, s32 e)
{
    P8(io, 31) = (u8)e;
    c_ReplyMsg(io);
}
static int event(u8 *io, u32 at, u8 kind)
{
    if (nev == NEV)
        return 0;
    ev[nev++] = (struct ev){ io, at, kind, 0 };
    return 1;
}
static void events(u32 heard)
{
    for (u32 i = 0; i < nev;)
        if ((s32)(heard - ev[i].at) >= 0) {
            struct ev e = ev[i];
            nev--;
            for (u32 k = i; k < nev; k++)
                ev[k] = ev[k + 1];
            if (e.kind == E_WRITE) {
                c_Remove((struct znode *)e.io);
                for (u32 k = 0; k < nev; k++)
                    if (ev[k].io == e.io + 48) {        /* (its own "it starts" message first: the request is the program's from here on) */
                        nev--;
                        for (; k < nev; k++)
                            ev[k] = ev[k + 1];
                        c_ReplyMsg(e.io + 48);
                    }
            }
            if (e.kind == E_MSG)
                c_ReplyMsg(e.io);
            else
                reply(e.io, 0);
        } else
            i++;
}
static void forget(const u8 *io)        /* no event of this request any more */
{
    u32 n = 0;
    for (u32 i = 0; i < nev; i++)
        if (ev[i].io != io && ev[i].io != io + 48)
            ev[n++] = ev[i];
    nev = n;
}

/* A write with another behind it is replied as long before it is heard as the server works ahead, or the one the program
 * sends then would come too late (two in turn, as players and AHI do). The last is replied when it was heard; when a write
 * comes after it meanwhile, it is one with another behind it (d141) */
static void early(u32 unit)
{
    for (u32 i = 0; i < nev; i++)
        if (ev[i].kind == E_WRITE && !ev[i].early && P32(ev[i].io, 24) == unit)
            ev[i].early = 1, ev[i].at -= EARLY * rate / 1000;
}

static void pervol(struct ch *c, const u8 *io)
{
    c->per = P16(io, 42) ? P16(io, 42) : 65535;
    c->vol = P16(io, 44) > 64 ? 64 : P16(io, 44);
}
static void begin(struct ch *c, u8 *io) /* this write is the next to be mixed */
{
    c->play = io;
    if (!io)
        return;
    c->d = (const s8 *)P32(io, 34);
    c->len = P32(io, 38) > 131072 ? 131072 : P32(io, 38) < 2 ? 2 : P32(io, 38);
    c->fresh = 1;
    c->at = c->frac = 0;
    c->left = P16(io, 46) ? P16(io, 46) - 1u : FOREVER;
    if (P8(io, 30) & ADIOF_PERVOL)
        pervol(c, io);
}
static u8 *after(u8 *io)
{
    struct znode *n = ((struct znode *)io)->succ;
    return n->succ ? (u8 *)n : 0;
}

static s16 acc[2 * CHUNK];
/* (d141) at most one sound a side, at the stream's period and full volume: its bytes as they are, l[] and r[] filled.
 * -> the frames done, never a sound's first or last one (mix() says what happens there); 0 and *few: mix() for that
 * many, or for a whole chunk when it is 0 */
static u32 straight(s8 *l, s8 *r, u32 n, u32 *few)
{
    struct ch *one[2] = { 0, 0 };
    *few = 0;
    for (int i = 0; i < 4; i++) {
        struct ch *c = &ch[i];
        if (!c->play || c->stopped)
            continue;
        struct ch **s = &one[i == 1 || i == 2];
        if (*s || c->per != per0 || c->vol != 64 || c->frac)
            return 0;
        *s = c;
        u32 left = c->fresh || c->at >= c->len ? 0 : c->len - c->at - 1;
        n = left < n ? left : n;
    }
    if (n < 8) {
        *few = n + 1;
        return 0;
    }
    for (int k = 0; k < 2; k++) {
        s8 *q = k ? r : l;
        if (one[k]) {
            memcpy(q, one[k]->d + one[k]->at, n);
            one[k]->at += n;
        } else
            memset(q, 0, n);
    }
    return n;
}
static void mix(struct ch *c, s16 *o, u32 n, u32 at)
{
    while (n && c->play) {
        if (c->fresh) {                 /* ioa_WriteMsg: replied as it starts */
            c->fresh = 0;
            if (P8(c->play, 30) & ADIOF_WRITEMESSAGE)
                event(c->play + 48, at, E_MSG);
        }
        u32 step = c->per == per0 ? 65536 : (per0 << 16) / c->per;
        const s8 *d = c->d;
        u32 i = c->at, f = c->frac, len = c->len;
        s32 v = c->vol;
        u32 m = n;
        if (step == 65536 && i < len) { /* (at the stream's period: no fraction) */
            u32 k = len - i < m ? len - i : m;
            const s8 *e = d + i;
            m -= k, i += k;
            for (; k; k--)
                *o += (s16)((s16)*e++ * (s16)v), o += 2;
        }
        while (m && i < len) {
            *o += (s16)((s16)d[i] * (s16)v);
            o += 2, m--;
            f += step;
            i += f >> 16, f &= 0xFFFF;
        }
        at += n - m, n = m;
        c->at = i, c->frac = (u16)f;
        if (i < len)
            return;
        if (c->cyc && event(c->cyc, at, E_PLAIN))
            c->cyc = 0;
        if (c->left) {                  /* its next cycle */
            c->at = i - len < len ? i - len : 0;
            if (c->left != FOREVER)
                c->left--;
            continue;
        }
        if (!event(c->play, at, E_WRITE))
            return;                     /* (more ends in the time ahead than there is room for: a little later) */
        u8 *io = c->play, *nx = after(io);
        begin(c, nx);
        if (nx)
            early(P32(io, 24));
    }
}

static u8 reopen;                       /* the stream is still to be opened (an interrupt's write, inside a server's call) */
static u8 refused, hungry;              /* hungry: room is left for the program's next write */
static u8 feeding;                      /* in feed(): a soft interrupt's stop or write is looked at when it ends */
static u32 looked, next;                /* the ticks of the last look and of the next */
static void quiet(void)
{
    if (h >= 0 && snd_close(h) < 0 && cut()) {
        next = gx_now() + 1;            /* (the server cannot hear it now: at the next tick, unless a write comes first) */
        hungry = 1;
        return;
    }
    h = -1, gx_audio_on = 0, nev = 0, ahead = fed = 0, reopen = 0;
}
static int busy(void)
{
    for (int i = 0; i < 4; i++)
        if (ch[i].play && !ch[i].stopped)
            return 1;
    return nev != 0;
}
/* the frames until no channel has anything to play any more, 0: none has; a next write or cycle counts as for ever */
static u32 dry(void)
{
    u32 most = 0;
    for (int i = 0; i < 4; i++) {
        const struct ch *c = &ch[i];
        if (!c->play || c->stopped)
            continue;
        u32 left = c->len > c->at ? c->len - c->at : 0;
        if (c->left || after(c->play) || left >= 4096)
            return FOREVER;
        u32 step = c->per == per0 ? 65536 : (per0 << 16) / c->per;
        left = left ? ((left << 16) - c->frac + step - 1) / step : 1;
        most = left > most ? left : most;
    }
    return most;
}
static u32 since;                       /* ms since the half that plays started (heard()) */
/* the frames heard by now: worked out from the server's words in the ring and the E-clock, which even an interrupt inside
 * a server's call may read */
static u32 heard(u32 now)
{
    if (h < 0) {
        u32 n = (now - looked) * rate / 100;
        return fed - ahead + (n < ahead ? n : ahead);
    }
    volatile struct sndring *v = rg;
    u32 from, n, t;
    do
        from = v->from, t = v->start, n = v->state ? v->count : 0;
    while (from != v->from || t != v->start);       /* (the server wrote them meanwhile) */
    t = sys_hrtime() - t;
    since = v->state ? t / (eclk / 1000) : 0;
    t = since > 2 * HALF ? n : (t >> 3) * rate / (eclk >> 3);
    return from + (t < n ? t : n);
}
static int stream(void)                 /* the server's stream, fed from the ring -> 0, or why not */
{
    h = snd_open(rate, SNDF_STEREO, 64, HALF);
    if (h < 0)
        return h;
    struct upostbuf b = { (u32)rg, SNDRING_HEAD + 2 * RING, sys_port_find(SND_PORT) };
    char name[16];
    snprintf(name, sizeof name, "snd.%d", (int)sys_getpid());
    memset(rg, 0, SNDRING_HEAD);
    rg->head = rg->from = fed;          /* (a stream opened again: what was mixed for the one before is gone) */
    s32 e = 0;
    if (rport < 0)
        e = rport = sys_port_create(name);
    if (e >= 0 && (e = sys_post(POST_BUF, rport, &b)) >= 0)
        e = snd_ring(h, rport, RING);
    if (e < 0)
        snd_close(h), h = e;
    return e < 0 ? e : 0;
}
/* what has been heard, replied; as much as is to be ahead, mixed */
static void feed1(void)
{
    u32 now = gx_now(), lead = AHEAD * rate / 1000;
    next = looked = now, refused = 0;
    if (h >= 0) {
        ahead = fed - heard(now);
        if (since > 1000)               /* it says nothing any more: it has ended, or hangs; the next one starts with the next call */
            reopen = 1;
    }
    if (reopen) {
        s32 e = h >= 0 ? snd_close(h) : 0;
        if (!cut())
            h = -1, e = stream();
        if (e < 0 && cut()) {           /* (the program is inside a server's call: again at the next tick) */
            refused = 1, next++;
            return;
        }
        reopen = 0;
        if (h < 0)
            h = -1, tl = now;
        else
            ahead = 0;
    }
    if (h < 0) {
        u32 n = (now - tl) * rate / 100;
        ahead = n < ahead ? ahead - n : 0;
        tl = now;
    }
    events(fed - ahead);
    if (!busy())
        return;
    u32 room = lead > ahead ? lead - ahead : 0;
    while (room) {
        if (nev)
            events(fed - ahead);        /* (one replied early: a soft interrupt's next write is mixed in this same round) */
        u32 few, at = fed & (RING - 1), most = room < RING - at ? room : RING - at, n, d = dry();
        if (!d)
            break;                      /* the program's next write comes when it hears of an end; the server fills up with silence */
        most = d < most ? d : most;
        s8 *l = side[0] + at, *r = side[1] + at;
        n = straight(l, r, most, &few);
        if (!n) {
            n = few && few < most ? few : most < CHUNK ? most : CHUNK;
            memset(acc, 0, n * 4);
            for (int i = 0; i < 4; i++) /* Paula's channels 0 and 3 are left, 1 and 2 right */
                if (!ch[i].stopped)
                    mix(&ch[i], acc + (i == 1 || i == 2), n, fed);
            const s16 *a = acc;
            for (u32 i = 0; i < n; i++) {
                s32 v = *a++ >> 6, w = *a++ >> 6;
                l[i] = (s8)(v > 127 ? 127 : v < -128 ? -128 : v);
                r[i] = (s8)(w > 127 ? 127 : w < -128 ? -128 : w);
            }
        }
        fed += n, ahead += n, room -= n;
        rg->head = fed;
    }
    if (h >= 0 && ahead && !((volatile struct sndring *)rg)->state) {      /* it rests: woken */
        s32 e = snd_ring(h, rport, 0);
        refused = e < 0 && cut();
        if (e < 0 && !refused)
            reopen = 1;                 /* (that server has ended) */
    }
    if (nev)
        events(fed - ahead);
    hungry = room != 0;                 /* (its next write is mixed at once: go()) */
    /* again when the half that plays has ended */
    next += h < 0 ? STEP : refused || reopen || since >= HALF ? 1 : (HALF - since) / 10 + 1;
}
static void hush(void)                  /* nothing plays any more: the stream closed; from an interrupt at the next look, as a */
{                                       /* server may not hear of it (-EBUSY) */
    if (!gx_audio_on || feeding || busy())
        return;
    if (gx_async)
        next = gx_now();
    else
        quiet();
}
static void feed(void)
{
    if (feeding)
        return;
    feeding = 1;
    feed1();
    feeding = 0;
    if (!refused && !busy())
        quiet();
}
s32 gx_audio_tick(u32 now)
{
    if ((s32)(now - next) >= 0)
        feed();
    else if (nev && !refused) {
        events(heard(now));
        if (hungry && dry())
            feed();
    }
    if (!gx_audio_on)
        return -1;
    s32 t = (s32)(next - now);
    if (!refused)
        for (u32 i = 0, at = heard(now); i < nev; i++) {        /* (a tick more: never before its last byte) */
            s32 d = (s32)(ev[i].at - at);
            d = d <= 0 ? 1 : (s32)((u32)d * 100 / rate) + 1;
            t = d < t ? d : t;
        }
    return t < 0 ? 0 : t;
}

static void chip_off(void)              /* the chip and its channels given back */
{
    if (snd < 0)
        return;
    sys3(103, GUEST_CHIPS_OP, 0, 0);
    snd_close(snd);                     /* (it turns the channels off) */
    snd = -1, gx_chip = 0;
}
static s32 chip_on(int how)             /* ... had: 1 the chips' page, 2 Paula's registers passed on; 0, or why not */
{
    if (snd < 0)
        snd = snd_open(0, SNDF_FRAMES, 64, 0);
    s32 e = snd < 0 ? snd : sys3(103, GUEST_CHIPS_OP, (u32)how, 0);
    if (e >= 0)
        gx_chip = (u8)how;
    return e;
}
/* (29.28) a program that takes the blitter too: with the chips' page its registers would start the real one, with addresses the
 * runtime gave it in fast RAM. From here on it has Paula's registers alone, and its blits are done in gblit.c */
static u8 blits;
void gx_player_blits(void)
{
    blits = 1;
    if (gx_chip == 1)
        chip_on(2);
}
static void why_not(s32 e)
{
    if (snd < 0)
        gx_say("audio.device: %s", snd_why(snd));
    else
        gx_say("the sound chip is not for this program: %s", e == -EPERM ?
               "with memory protection on, only root and the group zine may (and never with MMU=STRICT)" : zstrerror(e));
}
int gx_player(void)
{
    static u8 said;
    if (gx_chip || gx_audio_on)
        return 1;
    s32 e = chip_on(2);
    if (e >= 0)
        return 1;
    if (!said++)
        why_not(e);
    chip_off();
    return 0;
}
void gx_player_off(void)                /* its timer given back: the channels too, unless audio.device gave it some */
{
    if (gx_chip == 2 && !(key[0] | key[1] | key[2] | key[3]))
        chip_off();
}
static void go(void)                    /* a write or a start: the stream, when there is none */
{
    static u8 said;
    if (gx_audio_on) {
        if (hungry)
            next = looked;              /* (room was left for this write: at the next tick) */
        return;
    }
    if (!busy())
        return;
    u32 p = 0;
    for (int i = 0; i < 4 && !p; i++)
        if (ch[i].play && !ch[i].stopped)
            p = ch[i].per;
    p = p < SND_MINPER ? SND_MINPER : p;
    while (p > SLOWEST)
        p = (p + 1) / 2;
    struct sndinfo si;
    chip_off();
    s32 e = snd_info(&si, 0);
    u32 hz = e < 0 || !si.clock ? 3546895 : si.clock;
    rate = (hz + p / 2) / p, per0 = p;
    if (e >= 0)
        eclk = si.eclock;
    h = e;
    if (e >= 0)
        stream();
    reopen = h < 0 && cut();
    if (reopen)
        h = -1;
    else if (h < 0) {
        if (!said++)
            gx_say("audio.device: %s: its sounds are not heard", h == -EINVAL ? "the sound server is older than ZINE (restart)" :
                   snd_why(h));
        h = -1;
    } else if (getenv("ZINE_GDEBUG"))
        gx_say("audio.device: plays at period %u, %u a second", p, rate);
    gx_audio_on = 1, refused = hungry = 0, fed = ahead = 0, tl = gx_now();
    feed();
    gx_clock_go();
}
/* every request of the channels in m ended with an error; heard no more when nothing else plays */
static void flush(u32 m)
{
    for (int i = 0; i < 4; i++) {
        struct ch *c = &ch[i];
        if (!(m & 1u << i))
            continue;
        c->play = 0;
        struct zlist l;                 /* (apart first: a reply's soft interrupt may write anew) */
        zl_new(&l, NT_MESSAGE);
        for (struct znode *n; (n = c->q.head)->succ;) {
            forget((u8 *)n);
            c_Remove(n);
            c_AddTail(&l, n);
        }
        for (struct znode *n; (n = l.head)->succ;) {
            c_Remove(n);
            reply((u8 *)n, IOERR_ABORTED);
        }
        if (c->cyc) {
            u8 *w = c->cyc;
            c->cyc = 0;
            reply(w, IOERR_ABORTED);
        }
    }
    hush();
}

/* ADCMD_ALLOCATE, and at OpenDevice: the first of the wanted masks whose channels are free, else the first whose others
 * are held with the request's own key already (measured on AmigaOS 3.1, d29 16.57) */
static s32 allocate(u8 *io)
{
    const u8 *map = (const u8 *)P32(io, 34);
    u32 n = P32(io, 38), used = 0, own = 0;
    P32(io, 24) = 0;
    for (int i = 0; i < 4; i++)
        used |= key[i] ? 1u << i : 0, own |= key[i] && key[i] == P16(io, 32) ? 1u << i : 0;
    for (u32 j = 0; map && j < 2 * (n < 16 ? n : 16); j++) {
        u32 k = j % (n < 16 ? n : 16);
        u32 m = map[k] & 15, again = j != k ? own : 0;
        if ((m & used & ~again) || (!m && map[k]))
            continue;
        flush(m & again);               /* (given again: as CMD_RESET) */
        if (m && gx_chip != (blits ? 2 : 1) && !gx_audio_on) {        /* it may be a player: the chip too, when it can be had */
            s32 e = chip_on(blits ? 2 : 1);
            int all = m == 15 && n == 1;
            if (e < 0) {
                if (all)
                    why_not(e);
                chip_off();
                if (all)
                    return ADIOERR_ALLOCFAILED;
            }
        }
        if (!P16(io, 32))
            P16(io, 32) = ++lastkey ? lastkey : ++lastkey;      /* ioa_AllocKey: a new one, or the program's */
        for (int i = 0; i < 4; i++)
            if (m & 1u << i)
                key[i] = P16(io, 32), ch[i].stopped = 0;
        P32(io, 24) = m;                /* io_Unit: the channels */
        return 0;
    }
    return ADIOERR_ALLOCFAILED;
}
static u32 mine(const u8 *io)           /* the channels of io_Unit that this request's key holds */
{
    u32 m = P32(io, 24) & 15;
    for (int i = 0; i < 4; i++)
        if (!key[i] || key[i] != P16(io, 32))
            m &= ~(1u << i);
    return m;
}
static void release(u8 *io)
{
    u32 m = mine(io), used = 0;
    flush(m);
    for (int i = 0; i < 4; i++) {
        if (m & 1u << i)
            key[i] = 0, ch[i].stopped = 0;
        used |= key[i];
    }
    if (!used)
        chip_off();
    for (struct znode *n = locks.head, *nx; n && (nx = n->succ); n = nx)
        if (P32((u8 *)n, 24) & m) {
            c_Remove(n);
            reply((u8 *)n, 0);
        }
}

s32 gx_audio_open(u8 *io)
{
    if (!rg) {                          /* (now: an interrupt's write could not) */
        rg = (struct sndring *)malloc(SNDRING_HEAD + 2 * RING);
        if (!rg)
            return ADIOERR_ALLOCFAILED;
        side[0] = (s8 *)(rg + 1), side[1] = side[0] + RING;
    }
    if (!gx_audio) {
        extern void gs_ABeginIO(void), gs_AAbortIO(void);
        static const u16 lvo[] = { 30, 36 };
        static void (*const fn[])(void) = { gs_ABeginIO, gs_AAbortIO };
        gx_audio = gx_base_new("audio.device", NT_DEVICE, 6, 64, lvo, fn, 2);
        for (int i = 0; i < 4; i++)
            zl_new(&ch[i].q, NT_MESSAGE), ch[i].per = 428, ch[i].vol = 64;
        zl_new(&locks, NT_MESSAGE);
    }
    P32(io, 24) = 0;
    if (P32(io, 38)) {                  /* ioa_Length: channels wanted at once */
        int was = hold();
        s32 e = allocate(io);
        unhold(was);
        if (e)
            return e;
    }
    if (!P16(io, 32))                   /* the autodoc: a unique key whenever the open succeeds, channels or not */
        P16(io, 32) = ++lastkey ? lastkey : ++lastkey;
    P32(io, 20) = (u32)gx_audio;
    return 0;
}
void gx_audio_close(u8 *io)
{
    int was = hold();
    release(io);
    unhold(was);
    P32(io, 20) = 0;
}

/* a command: 1 when it is not done yet (replied later) */
static int command(u8 *io)
{
    u32 cmd = P16(io, 28), m = mine(io);
    int low = m & 1 ? 0 : m & 2 ? 1 : m & 4 ? 2 : m & 8 ? 3 : -1;
    struct ch *c = low < 0 ? 0 : &ch[low];
    if (cmd == ADCMD_ALLOCATE) {
        P8(io, 31) = (u8)allocate(io);
        return 0;
    }
    if (cmd > ADCMD_WAITCYCLE || !cmd) {
        P8(io, 31) = (u8)IOERR_NOCMD;
        return 0;
    }
    if (!m && cmd != CMD_UPDATE && cmd != CMD_CLEAR) {
        P8(io, 31) = (u8)ADIOERR_NOALLOCATION;  /* not this request's channels */
        P32(io, 24) = 0;
        return 0;
    }
    if (cmd != CMD_WRITE && cmd != CMD_READ && cmd != ADCMD_WAITCYCLE)
        P32(io, 24) = m;                /* the channels it was done for */
    switch (cmd) {
    case CMD_WRITE:
        P32(io, 24) = 1u << low;
        c_AddTail(&c->q, (struct znode *)io);
        if (!c->play) {
            begin(c, io);
            early(1u << low);
        }
        return 1;
    case CMD_READ:
        P32(io, 34) = (u32)c->play;
        break;
    case ADCMD_WAITCYCLE:
        if (!c->play || c->cyc)
            break;
        c->cyc = io;
        return 1;
    case ADCMD_LOCK:
        c_AddTail(&locks, (struct znode *)io);
        return 1;
    case ADCMD_FREE:
        release(io);
        break;
    case CMD_RESET:
    case CMD_FLUSH:
        flush(m);
    }
    for (int i = 0; i < 4; i++) {
        c = &ch[i];
        if (!(m & 1u << i))
            continue;
        if (cmd == ADCMD_PERVOL)
            pervol(c, io);
        else if (cmd == ADCMD_FINISH && c->play) {
            c->left = 0;                /* after this cycle, or at once */
            if (!(P8(io, 30) & ADIOF_SYNCCYCLE))
                c->at = c->len;
        } else if (cmd == CMD_STOP)
            c->stopped = 1;
        else if (cmd == CMD_START || cmd == CMD_RESET)
            c->stopped = 0;
    }
    return 0;
}
void g_AudioBeginIO(u8 *io)
{
    int was = hold();
    P8(io, 8) = NT_MESSAGE;
    P8(io, 31) = 0;
    int later = command(io);
    if (later)
        P8(io, 30) &= (u8)~1;           /* (not quick: replied) */
    go();
    unhold(was);
    if (!later && !(P8(io, 30) & 1))
        c_ReplyMsg(io);
}
void g_AudioAbortIO(u8 *io)
{
    int was = hold();
    for (struct znode *n = locks.head; io && n && n->succ; n = n->succ)
        if ((u8 *)n == io) {
            c_Remove(n);
            reply(io, IOERR_ABORTED);
            break;
        }
    for (int i = 0; io && i < 4; i++) {
        struct ch *c = &ch[i];
        if (c->cyc == io)
            c->cyc = 0, reply(io, IOERR_ABORTED);
        for (struct znode *n = c->q.head; n && n->succ; n = n->succ)
            if ((u8 *)n == io) {
                if (c->play == io)
                    begin(c, after(io));
                forget(io);
                c_Remove(n);
                reply(io, IOERR_ABORTED);
                break;
            }
    }
    hush();
    unhold(was);
}
