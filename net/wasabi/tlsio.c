/* SPDX-License-Identifier: GPL-2.0-only */
/* wasabid's optional encryption (DESIGN D24, docs/d24-remote.md "Parity with the AmigaOS Wasabi"), as the AmigaOS
 * Wasabi's: when /etc/wasabid/ holds amiga.crt, amiga.key (root's, mode 600) and ca.crt (made by the owner's
 * `wasabi keys amiga NAME`), a connection whose first byte is 0x16 is TLS 1.3 with both sides' certificates
 * (crypto/zc/zc_tls13s.h); a plain one is then refused with ERR, unless it comes from 127/8 or /etc/wasabid.conf says
 * "plain yes". Without the files every connection is plain, as before (a TLS one is closed: the client's sign to go
 * plain). The core's socket reads and writes of a connection go through here (tio_*). */
#include "wasabi_int.h"
#include "../../crypto/zc/zc_tls13s.h"

struct tio {
    int mode;                           /* 0 undecided, 1 plain, 2 TLS */
    uint8_t raw[2048];                  /* bytes from the network zt13_in has not taken yet */
    uint32_t rawn, rawoff;
    struct zt13 t;
};

static struct {
    int on;
    uint8_t *cert, *ca;
    uint32_t certn, can;
    uint8_t seed[32];
} K;

/* a whole file into a heap block (at most cap bytes) -> its length, or < 0; key: root's, mode 600 */
static long load(const char *path, uint8_t **out, uint32_t cap, int key)
{
    struct wsb_stat st;
    int fd = wsb_os_open(path, WSB_O_READ, 0);
    if (fd < 0)
        return fd;
    long n = -EINVAL;
    if (!wsb_os_fstat(fd, &st) && (st.mode & 0170000) == 0100000 && st.size && st.size <= cap &&
        (!key || (st.uid == 0 && !(st.mode & 077))) && (*out = wsb_os_alloc(st.size + 1))) {
        uint32_t got = 0;
        long r = 1;
        while (got < st.size && (r = wsb_os_read(fd, *out + got, (long)(st.size - got))) > 0)
            got += (uint32_t)r;
        n = got == st.size ? (long)got : -EIO;
        if (n < 0) {
            wsb_os_free(*out);
            *out = 0;
        }
    }
    wsb_os_close(fd);
    return n;
}

/* the keys, at the start: 1 encryption on, 0 off (no files), -1 files that cannot be used (said) */
int tio_init(void)
{
    uint8_t *kt = 0;
    long cn = load(WSB_TLSDIR "/amiga.crt", &K.cert, 16384, 0), an, kn;
    if (cn == -ENOENT) {                /* (said too: the key that gives a root shell then crosses the network as it
                                         * is, readable on the same segment; audit 2026-12-24 userland-20) */
        say(WSB_TLSDIR ":", "no amiga.crt: PLAIN ONLY, the key is sent unencrypted (wasabi keys amiga NAME makes the files)");
        return 0;
    }
    an = load(WSB_TLSDIR "/ca.crt", &K.ca, 16384, 0);
    kn = load(WSB_TLSDIR "/amiga.key", &kt, 4096, 1);
    long cd = cn > 0 ? zt13_pem((char *)K.cert, (uint32_t)cn, "CERTIFICATE") : -1;
    long ad = an > 0 ? zt13_pem((char *)K.ca, (uint32_t)an, "CERTIFICATE") : -1;
    long kd = kn > 0 ? zt13_pem((char *)kt, (uint32_t)kn, "PRIVATE KEY") : -1;
    uint8_t pk[32];
    const uint8_t *tb, *sg;
    uint32_t tn;
    int ok = cd > 0 && ad > 0 && kd > 0 && !zt13_pkcs8_seed(kt, (uint32_t)kd, K.seed) &&
             !zt13_cert_pk(K.cert, (uint32_t)cd, pk, &tb, &tn, &sg) && !zt13_cert_pk(K.ca, (uint32_t)ad, pk, &tb, &tn, &sg);
    if (kt) {
        for (long i = 0; i < kn; i++)
            kt[i] = 0;
        wsb_os_free(kt);
    }
    if (!ok) {
        say(WSB_TLSDIR ":", "amiga.crt, amiga.key (root's, mode 600) and ca.crt are not a usable Ed25519 set "
            "(wasabi keys amiga NAME makes one): plain only");
        wsb_os_free(K.cert);
        wsb_os_free(K.ca);
        K.cert = K.ca = 0;
        return -1;
    }
    K.certn = (uint32_t)cd;
    K.can = (uint32_t)ad;
    K.on = 1;
    return 1;
}
int tio_on(void) { return K.on; }

void tio_free(struct conn *c)
{
    if (c->tls) {
        if (((struct tio *)c->tls)->mode == 2)
            memset(c->tls, 0, sizeof(struct tio));  /* (the session's keys; a plain one's block is smaller) */
        wsb_os_free(c->tls);
        c->tls = 0;
    }
}

static void flush(struct conn *c)
{
    struct tio *s = c->tls;
    while (s && s->t.outn > s->t.outoff) {
        long k = wsb_os_send(c->fd, s->t.out + s->t.outoff, (long)(s->t.outn - s->t.outoff));
        if (k <= 0)
            return;
        s->t.outoff += (uint32_t)k;
    }
    if (s && s->t.outn == s->t.outoff)
        s->t.outn = s->t.outoff = 0;
}
int tio_pending(struct conn *c) { struct tio *s = c->tls; return s && s->mode == 2 && s->t.outn > s->t.outoff; }
int tio_readable(struct conn *c)
{
    struct tio *s = c->tls;
    return s && s->mode == 2 && (s->t.ptn || (s->rawn > s->rawoff && s->t.st != ZT13S_DEAD));
}

/* the connection's bytes as the core reads them: plaintext -> bytes, -EAGAIN none now, -EPROTO (dropped),
 * WSB_TIO_PLAINREF (a plain client where only encryption is taken: the core says so and closes), 0 closed */
long tio_recv(struct conn *c, uint8_t *b, long n)
{
    struct tio *s = c->tls;
    if (!s) {                                   /* the first bytes decide */
        if (!K.on)
            return wsb_os_recv(c->fd, b, n);
        long got = wsb_os_recv(c->fd, b, n);
        if (got <= 0)
            return got;
        if (b[0] != 0x16) {
            if (!g.conf.plain && (c->peer >> 24) != 127)
                return WSB_TIO_PLAINREF;
            if (!(c->tls = wsb_os_alloc(sizeof(struct tio) - sizeof(struct zt13))))
                return -ENOMEM;
            ((struct tio *)c->tls)->mode = 1;
            return got;
        }
        uint8_t rnd[64];
        if (wsb_os_random(rnd, 64)) {           /* (never keys from a pool not yet seeded: no session, said) */
            say("a TLS connection refused:", "the random pool is not seeded yet (a key typed, the network's traffic, "
                "or the seed file of the next boot seeds it)");
            return -EPROTO;
        }
        if (got > (long)sizeof s->raw || !(s = wsb_os_alloc(sizeof *s)))
            return -EPROTO;
        memset(s, 0, sizeof *s - sizeof s->t);
        if (zt13_init(&s->t, K.cert, K.certn, K.seed, K.ca, K.can, rnd)) {
            wsb_os_free(s);
            return -EPROTO;
        }
        memset(rnd, 0, sizeof rnd);
        s->mode = 2;
        memcpy(s->raw, b, (uint32_t)got);
        s->rawn = (uint32_t)got;
        c->tls = s;
        say("a TLS connection", 0);
    } else if (s->mode == 1)
        return wsb_os_recv(c->fd, b, n);
    for (;;) {
        if (s->t.ptn)
            return (long)zt13_read(&s->t, b, (uint32_t)n);
        if (s->rawoff == s->rawn) {
            long got = wsb_os_recv(c->fd, s->raw, sizeof s->raw);
            if (got <= 0)
                return got;
            s->rawn = (uint32_t)got;
            s->rawoff = 0;
        }
        int was = s->t.st;
        long u = zt13_in(&s->t, s->raw + s->rawoff, s->rawn - s->rawoff);
        if (s->t.st != was) {                   /* (a handshake step: seconds of arithmetic on a 68020) */
            g.now = wsb_os_now();
            c->last = g.now;                    /* (the time computing is not the peer's silence (3.2)) */
            if (s->t.st == ZT13S_OPEN)
                c->born = g.now;                /* (HELLO's 30 s count from the end of the handshake) */
        }
        flush(c);
        if (u < 0)
            return u == ZT13_ECLOSED ? 0 : -EPROTO;
        s->rawoff += (uint32_t)u;
        if (!u && !s->t.ptn)
            return -EPROTO;                     /* (cannot be: zt13_in takes bytes unless plaintext waits) */
    }
}

/* the core's bytes to send -> bytes taken, -EAGAIN not now, < 0 broken */
long tio_send(struct conn *c, const uint8_t *b, long n)
{
    struct tio *s = c->tls;
    if (!s || s->mode != 2)
        return wsb_os_send(c->fd, b, n);
    flush(c);
    if (s->t.outn > s->t.outoff)
        return -EAGAIN;
    if (s->t.st != ZT13S_OPEN)
        return s->t.st == ZT13S_DEAD ? -EPIPE : -EAGAIN;
    uint32_t k = zt13_write(&s->t, b, (uint32_t)n);
    flush(c);
    return k ? (long)k : -EAGAIN;
}

/* a farewell before the close: close_notify, sent if it goes at once */
void tio_bye(struct conn *c)
{
    struct tio *s = c->tls;
    if (s && s->mode == 2 && s->t.st == ZT13S_OPEN) {
        zt13_close(&s->t);
        flush(c);
    }
}
