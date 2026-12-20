/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Player's byte source (DESIGN D78, docs/d78-media.md 8): a local file, or an http:// stream through the HTTP
 * core (net/http, shared with zpkg and wget) and the one connect helper, read without ever waiting so the window
 * stays alive. Everything from the network is untrusted: the core checks the response; this file only counts. */
#include "zplayer.h"
#include "socket.h"

#define STALL (30 * 100)
int src_verbose;                /* ticks without a byte from the server: the stream has stopped */

static void fail(struct zsrc *s, const char *why)
{
    snprintf(s->whyb, sizeof s->whyb, "%s", why);
    s->why = s->whyb;
    s->state = SRC_FAIL;
    if (s->fd >= 0)
        sys_close(s->fd);
    s->fd = -1;
}

static int connect_to(struct zsrc *s)
{
    const char *why = 0;
    if (s->fd >= 0)
        sys_close(s->fd);
    s->fd = zconnect_begin(s->u.host, (int)s->u.port, ZC_NONBLOCK, &why);
    if (s->fd < 0) {
        fail(s, why ? why : "cannot connect");
        return -1;
    }
    if (src_verbose)
        dprintf(1, "zenith-player: connecting to %s port %u (from byte %lu)\n", s->u.host, s->u.port, s->from);
    s->reqlen = http_request(s->req, sizeof s->req, &s->u, s->from, 1);
    if (s->reqlen < 0) {
        fail(s, "the address does not fit a request");
        return -1;
    }
    s->sent = 0;
    s->state = SRC_CONNECT;
    s->t0 = s->tlast = sys_ticks();
    return 0;
}

int src_open(struct zsrc *s, const char *name, unsigned long from, unsigned cap)
{
    unsigned char *keep = s->buf;
    unsigned kcap = s->cap;
    memset(s, 0, sizeof *s);
    s->fd = -1;
    s->buf = keep;
    s->cap = kcap;
    if (!s->buf || s->cap < cap) {
        free(s->buf);
        s->buf = 0;
        for (; !s->buf && cap >= 65536; cap /= 2)  /* (a full machine: a smaller buffer, the header grows it if
                                                     * its packets need more) */
            if ((s->buf = malloc(cap)) != 0)
                break;
        s->cap = s->buf ? cap : 0;
        if (!s->buf) {
            fail(s, "not enough memory for the buffer");
            return -ENOMEM;
        }
    }
    s->pos = s->from = from;
    if (!strncmp(name, "https://", 8)) {
        fail(s, "https streams are not played yet (use http:// on the home network)");
        return -EPROTONOSUPPORT;
    }
    if (!strncmp(name, "http://", 7)) {
        s->net = 1;
        if (http_url_parse(&s->u, name) < 0) {
            fail(s, "not an address this player reads");
            return -EINVAL;
        }
        return connect_to(s) < 0 ? -ECONNREFUSED : 0;
    }
    s->fd = sys_open(name, O_RDONLY);
    if (s->fd < 0) {
        int e = s->fd;
        fail(s, zstrerror(e) ? zstrerror(e) : "cannot open");
        return e;
    }
    struct ustat st;
    if (sys_fstat(s->fd, &st) == 0)
        s->total = st.size;
    if (from && sys_lseek(s->fd, (int)from, 0) < 0) {
        fail(s, "cannot seek in the file");
        return -EIO;
    }
    s->state = SRC_BODY;
    return 0;
}

void src_close(struct zsrc *s)
{
    if (s->fd >= 0)
        sys_close(s->fd);
    s->fd = -1;
    s->state = SRC_IDLE;
    s->rd = s->wr = 0;
}

int src_seek(struct zsrc *s, unsigned long off)
{
    s->rd = s->wr = 0;
    s->pos = off;
    if (!s->net) {
        if (s->fd < 0 || sys_lseek(s->fd, (int)off, 0) < 0) {
            fail(s, "cannot seek in the file");
            return -1;
        }
        s->state = SRC_BODY;
        return 0;
    }
    s->from = off;
    s->skip = 0;
    s->hops = 0;
    return connect_to(s);
}

int src_events(const struct zsrc *s)
{
    if (!s->net || s->fd < 0)
        return 0;
    if (s->state == SRC_CONNECT || s->state == SRC_SEND)
        return POLLOUT;
    if (s->state == SRC_BODY && s->cap - (s->wr - s->rd) >= 2048)
        return POLLIN;
    return 0;
}

/* room at the end for n more bytes (the bytes kept moved to the start) */
static unsigned room(struct zsrc *s)
{
    if (s->cap - s->wr < 16384 && s->rd) {
        memmove(s->buf, s->buf + s->rd, s->wr - s->rd);
        s->wr -= s->rd;
        s->rd = 0;
    }
    return s->cap - s->wr;
}

/* the body's bytes from the core */
static void body(struct zsrc *s, const unsigned char *b, unsigned n)
{
    if (s->skip) {
        unsigned k = n < s->skip ? n : (unsigned)s->skip;
        b += k;
        n -= k;
        s->skip -= k;
    }
    if (n > s->cap - s->wr)             /* (never: recv is asked for at most the room) */
        n = s->cap - s->wr;
    memcpy(s->buf + s->wr, b, n);
    s->wr += n;
}

static int head(struct zsrc *s)
{
    struct http_resp *r = &s->r;
    if (http_is_redirect(r->status)) {
        if (http_redirect(&s->u, r->location, &s->hops) < 0) {
            fail(s, "a redirect this player does not follow");
            return -1;
        }
        return connect_to(s) < 0 ? -1 : 1;
    }
    if (r->status == 206) {
        if (!r->has_range || r->range_first != s->from) {
            fail(s, "the server sent another part of the file");
            return -1;
        }
        s->total = r->range_total;
        return 0;
    }
    if (r->status == 200) {
        if (s->from) {                  /* no ranges: the whole file again, read up to the place */
            s->noranges = 1;
            s->skip = s->from;
        }
        if (r->has_len)
            s->total = r->len;
        return 0;
    }
    snprintf(s->whyb, sizeof s->whyb, "the server answered %d", r->status);
    fail(s, s->whyb);
    return -1;
}

int src_pump(struct zsrc *s)
{
    if (s->state == SRC_FAIL)
        return -1;
    if (s->state == SRC_END || s->fd < 0)
        return 0;
    if (!s->net) {
        unsigned n = room(s);
        if (n > 4096)
            n = 4096;                   /* (a disk's read is a kernel section nothing interrupts, sndd neither: on a
                                         * 68020 with PIO 32 KB at once made gaps in the sound; 4 KB a time) */
        if (!n)
            return 0;
        int k = sys_read(s->fd, s->buf + s->wr, n);
        if (k < 0) {
            fail(s, zstrerror(k) ? zstrerror(k) : "a read failed");
            return -1;
        }
        if (!k)
            s->state = SRC_END;
        s->wr += (unsigned)k;
        return k;
    }
    unsigned now = sys_ticks();
    if (s->state == SRC_CONNECT) {
        const char *why = 0;
        int r = zconnect_end(s->fd, 0, &why);
        if (r < 0) {
            s->fd = -1;                 /* (closed by the helper) */
            fail(s, why ? why : "cannot connect");
            return -1;
        }
        if (!r) {
            if (now - s->t0 > ZCONNECT_MS / 10)
                fail(s, "connection timed out");
            return s->state == SRC_FAIL ? -1 : 0;
        }
        s->state = SRC_SEND;
    }
    if (s->state == SRC_SEND) {
        int k = send(s->fd, s->req + s->sent, (unsigned)(s->reqlen - s->sent), MSG_DONTWAIT);
        if (k < 0 && zerrno != EAGAIN) {
            fail(s, zwhy("the request could not be sent"));
            return -1;
        }
        if (k > 0)
            s->sent += k;
        if (s->sent < s->reqlen)
            return 0;
        http_resp_init(&s->r, ~0UL, 0);
        s->state = SRC_BODY;
        s->tlast = now;
    }
    int added = 0;
    for (;;) {
        unsigned n = room(s);
        if (n < 2048)
            break;
        static unsigned char tmp[8192];
        if (n > sizeof tmp)
            n = sizeof tmp;
        int k = recv(s->fd, tmp, n, MSG_DONTWAIT);
        if (k < 0) {
            if (zerrno == EAGAIN) {
                if (now - s->tlast > STALL)
                    fail(s, "the server stopped sending");
                break;
            }
            fail(s, zwhy("the connection failed"));
            return -1;
        }
        s->tlast = now;
        if (!k) {
            if (http_resp_eof(&s->r) == HTTP_END)
                s->state = SRC_END;
            else
                fail(s, "the stream ended early");
            sys_close(s->fd);
            s->fd = -1;
            break;
        }
        const unsigned char *in = tmp, *b;
        size_t left = (size_t)k, used, bl;
        for (;;) {                      /* (until the core needs more: with nothing left it still says the end, a
                                         * Content-Length answer on a kept-alive connection has no other) */
            int ev = http_resp_feed(&s->r, in, left, &used, &b, &bl);
            in += used;
            left -= used;
            if (ev < 0) {
                fail(s, "the server's answer is not HTTP this player takes");
                return -1;
            }
            if (ev == HTTP_HEAD) {
                int h = head(s);
                if (h < 0)
                    return -1;
                if (h > 0)
                    return added;       /* (redirected: a new connection) */
            } else if (ev == HTTP_DATA) {
                unsigned w0 = s->wr;
                body(s, b, (unsigned)bl);
                added += (int)(s->wr - w0);
            } else if (ev == HTTP_END) {
                s->state = SRC_END;
                sys_close(s->fd);
                s->fd = -1;
                return added;
            } else if (ev == HTTP_NEED)
                break;
        }
        if (s->state != SRC_BODY || added)
            break;                      /* (one read with data a call: the player writes a due half of sound between
                                         * calls; draining 128 KB at once held its loop up to 1.7 s on a 68020) */
    }
    return added;
}
