/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Player (DESIGN D78, docs/d78-media.md 6-8): the byte source shared by the window (zplayer.c) and its reader
 * of files and http:// streams (zpsrc.c). */
#pragma once
#include "libz.h"
#include "../../net/http/http.h"

/* a file or an HTTP stream read into a straight buffer: the bytes [rd, wr) are there, the first at the file's offset
 * pos; the window's loop calls src_pump when the source's descriptor is ready (or now and then for a file) */
enum { SRC_IDLE, SRC_CONNECT, SRC_SEND, SRC_BODY, SRC_END, SRC_FAIL };
struct zsrc {
    int fd;                             /* the file, or the socket (-1 none) */
    int net;                            /* an http:// stream */
    int state;                          /* SRC_* */
    unsigned char *buf;
    unsigned cap, rd, wr;
    unsigned long pos;                  /* the file offset of buf[rd] */
    unsigned long total;                /* the file's size (0: not known) */
    unsigned long skip;                 /* body bytes still to drop (a server without ranges: read up to the place) */
    int noranges;                       /* the server answered a range with the whole file */
    const char *why;                    /* SRC_FAIL's reason */
    char whyb[64];
    struct http_url u;
    struct http_resp r;
    int hops;
    unsigned long from;                 /* the range asked for */
    char req[HTTP_PATHMAX + HTTP_HOSTMAX + 256];
    int reqlen, sent;
    unsigned t0, tlast;                 /* (sys_ticks) the connection's start, the last bytes' arrival */
};
int src_open(struct zsrc *s, const char *name, unsigned long from, unsigned cap);   /* -> 0, -errno (s->why) */
int src_pump(struct zsrc *s);           /* reads what is there without waiting -> bytes added, 0, -1 failed (s->why) */
int src_seek(struct zsrc *s, unsigned long off);    /* from off on (a stream: asked again) -> 0, -1 (s->why) */
void src_close(struct zsrc *s);
static inline unsigned src_have(const struct zsrc *s) { return s->wr - s->rd; }
static inline const unsigned char *src_ptr(const struct zsrc *s) { return s->buf + s->rd; }
static inline void src_take(struct zsrc *s, unsigned n) { s->rd += n; s->pos += n; }
static inline int src_done(const struct zsrc *s) { return s->state == SRC_END || s->state == SRC_FAIL; }
/* the poll entry's events while the stream waits for the network (0: none, a file) */
int src_events(const struct zsrc *s);
extern int src_verbose;                 /* (-v: the connections said) */
