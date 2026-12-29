/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote: Zenith Web's external rendering (DESIGN D119, docs/d119-remote-render.md; docs/man/zenith-web.txt
 * "External rendering"). A render server (zenith-render, on a PC or a NAS) draws the page with Firefox; this program
 * shows what changed, keeps the links and text fields of the view so hovering and typing are local, and sends the
 * input back (protocol version 1, the note's section 5). The same window, menus, keys file, settings, bookmarks and
 * history as zenith-web, which hands it the pages (and takes them back: "Show on this Amiga").
 *   zenith-web-remote [-v] [-K] [-H] [-t N] [-at X Y] [-s SERVER] [URL...]
 * -v says what happens on the error stream (the tests read it); -K prints the built-in keys; -H started by zenith-web
 * (the hand-over); several URLs open as tabs, -t N shows the Nth; -at X Y the window's frame there; -s a server by its name in the list, or HOST[:PORT] of the list.
 * The servers: ~/.config/zenith-web/render-servers, `NAME HOST[:PORT] TOKEN` lines (mode 600: the tokens). */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zenix.h>
#define ZENIX_LIBC 1
#include "usys.h"
#include <sys/socket.h>
#ifndef POLLRDBAND
#define POLLRDBAND 0x0080
#endif
#include "zt.h"
#ifndef ZK_UP
#define ZK_UP 300
#define ZK_DOWN 301
#define ZK_LEFT 302
#define ZK_RIGHT 303
#define ZK_SUP 304
#define ZK_SDOWN 305
#define ZK_SLEFT 306
#define ZK_SRIGHT 307
#define ZK_HELP 308
#define ZK_F1 310
#define ZK_CUP 320
#define ZK_CDOWN 321
#define ZK_CLEFT 322
#define ZK_CRIGHT 323
#endif
#include "keys.h"
#include "zset.h"
#include "zweb.h"
#include "zrdec.h"
#include "sha256.h"
#include "zrint.h"

#define PROG "zenith-web-remote"
#define NATIVE "/bin/zenith-web"
#define USAGE "usage: " PROG " [-v] [-K] [-H] [-t N] [-at X Y] [-s SERVER] [URL...]\n"
#define HOME "about:blank"
#define MAXMSG 32768                    /* the biggest message the server may send (C_HELLO's maxmsg) */
#define DECMAX 65536                    /* a S_PIXELS rectangle's pixels at most (the server's bands) */
#define NSRV 16
#define NLINK 512
#define NFIELD 64

/* the protocol (docs/d119-remote-render.md section 5, docs/d124-remote-full.md section 7: zrint.h) */
#define MAGIC_S 0x5A575253u
#define MAGIC_C 0x5A575243u

int zweb_verbose;
struct zset zweb_set;
static int quitting;

unsigned long long zr_now_us(void);
static unsigned long long log_t0;       /* -v: each line ends with the ms since the start (timings on the machine) */

void zweb_log(const char *fmt, ...)
{
    if (!zweb_verbose) return;
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b - 1, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
    if (!log_t0) log_t0 = zr_now_us();
    dprintf(2, PROG ": %.*s @%llu ms\n", n, b, (zr_now_us() - log_t0) / 1000);
}

static unsigned long long now_us(void) { return zr_now_us(); }
unsigned long long zr_now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000u + (unsigned long)ts.tv_nsec / 1000u;
}

/* ---- the window ---- */
static struct zt_win *Z;
static struct zt_w *b_back, *b_fwd, *b_reload, *b_stop, *field, *bar, *canvas, *status;
static char urlbuf[1024], statusbuf[200];
static int sbw;                         /* the scroll bar's width */
static int view_w(void) { return canvas->w - sbw > 16 ? canvas->w - sbw : 16; }

void zweb_status(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(statusbuf, sizeof statusbuf, fmt, ap);
    va_end(ap);
    if (status) { zt_settext(status, statusbuf); zt_draw(status); }
}
void zweb_info(int kind, const char *const *buttons, int nbtn, void (*fn)(struct zt_w *), const char *fmt, ...)
{
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    zweb_log("bar: %s", b);
    if (bar) zt_info(bar, kind, b, buttons, nbtn, fn);
}
bool zweb_busy(void) { return false; }
static void menus(void);

/* ---- the servers (section 7) ---- */
struct srv {
    char name[32], host[96], token[96];
    int port;
    int fd, st;                         /* a ping's socket; 0 not tried, 1 connecting, 2 hello read, 3 pinging, 4 done, -1 failed */
    unsigned long long t0, rtt[3];
    int pings;
    unsigned char rx[128];
    int rxn;
    unsigned char nonce[16];            /* S_HELLO's */
    unsigned char cnonce[16];           /* ours, new for every hello (protocol 2: the seal's keys hang on both) */
    const char *why;
};
static struct srv S[NSRV];
static int ns, cur_srv = -1;
static const char *pick_only;           /* -s */

static int read_servers(void)
{
    struct zsrv v[ZSRV_MAX];
    int open = 0, n = zset_servers(v, ZSRV_MAX, &open);
    ns = 0;
    if (open)
        zweb_info(ZTI_WARN, 0, 0, 0, "render-servers can be read by others: make it private (chmod 600)");
    for (int i = 0; i < n && ns < NSRV; i++) {
        char hp[110];
        snprintf(hp, sizeof hp, "%s:%d", v[i].host, v[i].port);
        if (pick_only && strcmp(pick_only, v[i].name) && strcmp(pick_only, v[i].host) && strcmp(pick_only, hp))
            continue;
        struct srv *s = &S[ns++];
        memset(s, 0, sizeof *s);
        memcpy(s->name, v[i].name, sizeof s->name);
        memcpy(s->host, v[i].host, sizeof s->host);
        memcpy(s->token, v[i].token, sizeof s->token);
        s->port = v[i].port;
        s->fd = -1;
    }
    memset(v, 0, sizeof v);             /* (the tokens not left on the stack) */
    return ns;
}


static int write_all(int fd, const void *b, int n)
{
    const char *p = b;
    while (n > 0) {
        int w = (int)write(fd, p, (size_t)n);
        if (w < 0 && errno == EAGAIN) {
            struct pollfd q = { fd, POLLOUT, 0 };
            if (poll(&q, 1, 10000) <= 0)
                return -ETIMEDOUT;
            continue;
        }
        if (w <= 0)
            return w < 0 ? -errno : -EPIPE;
        p += w;
        n -= w;
    }
    return 0;
}

/* the choice of server: every listed one at once, 3 pings each (section 7) -> its index, -1 none answered */
static int ping_all(int skip)
{
    unsigned long long start = now_us();
    for (int i = 0; i < ns; i++) {
        struct srv *s = &S[i];
        s->st = 0; s->pings = 0; s->rxn = 0; s->why = 0;
        if (i == skip) { s->st = -1; s->why = "it went away"; continue; }
        const char *why = 0;
        s->fd = zconnect_begin(s->host, s->port, ZC_NONBLOCK, &why);
        s->st = s->fd >= 0 ? 1 : -1;
        s->why = why;
    }
    int chosen = -1;
    for (;;) {
        struct pollfd p[NSRV];
        int k = 0, idx[NSRV];
        for (int i = 0; i < ns; i++) {
            struct srv *s = &S[i];
            if (s->st >= 1 && s->st <= 3) {
                p[k] = (struct pollfd){ s->fd, (short)(s->st == 1 ? POLLOUT : POLLIN), 0 };
                idx[k++] = i;
            }
        }
        if (!k) break;
        unsigned long long el = (now_us() - start) / 1000;
        if (el > 15000 || (zweb_set.render_pick == 1 && chosen >= 0)) break;
        if (zweb_set.render_pick == 1) {     /* (the list's order: the first one in it that is done, the others before it failed) */
            int first = -1;
            for (int i = 0; i < ns; i++)
                if (S[i].st != -1) { first = i; break; }
            if (first >= 0 && S[first].st == 4) { chosen = first; break; }
        }
        poll(p, (nfds_t)k, 100);
        for (int j = 0; j < k; j++) {
            struct srv *s = &S[idx[j]];
            if (!p[j].revents) continue;
            if (s->st == 1) {
                const char *why = 0;
                int r = zconnect_end(s->fd, 0, &why);
                if (r < 0) { s->st = -1; s->fd = -1; s->why = why; zweb_log("ping %s: %s", s->name, why); continue; }
                if (r == 0) continue;
                s->st = 2;
                zweb_log("ping %s: connected after %llu ms", s->name, (now_us() - start) / 1000);
                continue;
            }
            int n = (int)read(s->fd, s->rx + s->rxn, sizeof s->rx - (size_t)s->rxn);
            zweb_log("ping %s: read %d (state %d, %d bytes held, errno %d) after %llu ms", s->name, n, s->st, s->rxn,
                     n < 0 ? errno : 0, (now_us() - start) / 1000);
            if (n <= 0) { if (n < 0 && errno == EAGAIN) continue; s->st = -1; s->why = "it closed the connection"; close(s->fd); s->fd = -1; continue; }
            s->rxn += n;
            while (s->rxn >= 5) {
                unsigned long len = get32(s->rx);
                if (len < 1 || len > 120) { s->st = -1; s->why = "not a render server"; break; }
                if ((unsigned long)s->rxn < len + 4) break;
                int t = s->rx[4];
                if (t == S_HELLO && s->st == 2 && len >= 1 + 4 + 2 + 2 + 16 && get32(s->rx + 5) == MAGIC_S && get16(s->rx + 9) != ZR_PROTO) {
                    /* (said in words: a server of protocol 1 derives the seal's keys from its own nonce alone) */
                    s->st = -1; s->why = get16(s->rx + 9) < ZR_PROTO ? "an older zenith-render: update it on the PC" : "a newer zenith-render: update Zenith Web";
                } else if (t == S_HELLO && s->st == 2 && len >= 1 + 4 + 2 + 2 + 16 && get32(s->rx + 5) == MAGIC_S) {
                    memcpy(s->nonce, s->rx + 13, 16);
                    s->st = 3;
                } else if (t == S_PONG && s->st == 3 && s->pings < 3) {
                    s->rtt[s->pings++] = now_us() - s->t0;
                } else {
                    s->st = -1; s->why = get32(s->rx + 5) == MAGIC_S ? "a newer protocol" : "not a render server";
                }
                memmove(s->rx, s->rx + 4 + len, (size_t)(s->rxn - 4 - (int)len));
                s->rxn -= 4 + (int)len;
                if (s->st == 3) {
                    if (s->pings == 3) { s->st = 4; break; }
                    unsigned char m[9];
                    put32(m, 5);
                    m[4] = C_PING;
                    put32(m + 5, (unsigned long)s->pings + 1);
                    s->t0 = now_us();
                    if (write_all(s->fd, m, 9) < 0) { s->st = -1; s->why = "it closed the connection"; }
                }
            }
            if (s->st == -1 && s->fd >= 0) { close(s->fd); s->fd = -1; }
        }
    }
    unsigned long long best = ~0ull;
    for (int i = 0; i < ns; i++) {
        struct srv *s = &S[i];
        if (s->st != 4) {
            if (s->fd >= 0) { close(s->fd); s->fd = -1; }
            if (s->st > 0) s->why = "no answer within 15 s";
            zweb_log("server %s (%s:%d): %s (state %d)", s->name, s->host, s->port, s->why ? s->why : "not tried", s->st);
            continue;
        }
        unsigned long long a = s->rtt[0], b = s->rtt[1], c = s->rtt[2], med = a > b ? (b > c ? b : a > c ? c : a)
                                                                                    : (a > c ? a : b > c ? c : b);
        s->rtt[0] = med;
        zweb_log("server %s (%s:%d): round trip %llu.%02llu ms", s->name, s->host, s->port, med / 1000, med % 1000 / 10);
        if (chosen < 0 && zweb_set.render_pick == 0 && med < best) { best = med; }
    }
    if (zweb_set.render_pick == 0)
        for (int i = 0; i < ns; i++)
            if (S[i].st == 4 && S[i].rtt[0] == best) { chosen = i; break; }
    for (int i = 0; i < ns; i++)
        if (i != chosen && S[i].fd >= 0) { close(S[i].fd); S[i].fd = -1; }
    return chosen;
}

/* ---- the connection ---- */
static int fd = -1;
static unsigned char *rx, *dec;          /* the receive buffer (MAXMSG + 5), the decode buffer (DECMAX) */
static int rxn;
static unsigned pal[256];
static int mode;                        /* 0 a palette a rectangle, 1 the screen's pens */
static int npens;
static unsigned pens[256];
static int vw, vh;                      /* the view the server draws (the canvas less the scroll bar) */
static unsigned long frame_id;
static unsigned long scr_y, page_h;
static int in_frame, connected;
static int d124;                        /* (D124) the server welcomed D124's messages */
static int seal_level;                  /* (D124) SW_SEALPRIV, SW_SEALALL or 0 */
static int asked_seal;                  /* what the hello asked: CF_SEAL* or 0 */
static int fscale = 1;                  /* (D124) the picture's scale of the frame being drawn */
static char page_url[1024], page_title[200];
static int page_flags;                  /* S_STATE's: 1 loading, 2 back, 4 forward, 8 https */
static unsigned char *links_msg, *fields_msg;    /* the last S_LINKS and S_FIELDS (their payloads, kept) */
static int nlinks, nfields;
static struct { short x, y; unsigned short w, h; const char *url; unsigned short ul; } L[NLINK];
static struct fld { unsigned short id; short x, y; unsigned short w, h; unsigned char kind, flags; unsigned short max;
                    unsigned char px; unsigned fg, bg; const char *v; unsigned short vl; } F[NFIELD];
static unsigned long long frame_t0, stat_bytes;  /* (-v) a frame's start; bytes received */
static unsigned long frame_at;          /* (D124) the frame's capture time (the server's ms; 0 not said) */
static unsigned long nshown;            /* (-v) frames shown, the first's and the last's time */
static unsigned long long shown0, shown1;
static int ntabs = 1, curtab;
static char **more_urls;               /* the command line's other URLs: tabs once connected */
static int nmore, show_tab;

static int send_msg(int type, const unsigned char *p, int n)
{
    if (fd < 0) return -ENOTCONN;
    if (zrs_on() && type != C_HELLO && type != C_PING && (type != C_UPDATA || seal_level & SW_SEALALL)) {
        /* (D124: everything after the welcome sealed; a file's bytes only with "all": the 68020 seals 10-20 KB/s) */
        const unsigned char *b;
        int len = zrs_seal(type, p, n, &b);
        return len < 0 ? len : write_all(fd, b, len);
    }
    unsigned char h[5];
    put32(h, (unsigned long)n + 1);
    h[4] = (unsigned char)type;
    int r = write_all(fd, h, 5);
    if (r == 0 && n) r = write_all(fd, p, n);
    return r;
}
int zr_connected;
struct zt_win *zr_win;
int zr_send(int type, const void *p, int n) { return send_msg(type, p, n); }
static void send_text(int type, const char *pre, int pn, const char *s)
{
    int l = (int)strlen(s);
    if (l > 8000) l = 8000;
    unsigned char *b = malloc((size_t)(pn + l + 2));
    if (!b) return;
    if (pn) memcpy(b, pre, (size_t)pn);
    put16(b + pn, (unsigned)l);
    memcpy(b + pn + 2, s, (size_t)l);
    send_msg(type, b, pn + 2 + l);
    free(b);
}
void zr_send_text(int type, const char *pre, int pn, const char *s) { send_text(type, pre, pn, s); }

/* HMAC-SHA256(token, nonce "zenith-render 1") */
static void proof(const char *token, const unsigned char *nonce, unsigned char out[32])
{
    unsigned char k[64], h[32];
    struct sha256 c;
    unsigned tl = (unsigned)strlen(token);
    memset(k, 0, sizeof k);
    if (tl > 64) sha256(token, tl, k);
    else memcpy(k, token, tl);
    for (int i = 0; i < 64; i++) k[i] ^= 0x36;
    sha256_init(&c);
    sha256_update(&c, k, 64);
    sha256_update(&c, nonce, 16);
    sha256_update(&c, "zenith-render 1", 15);
    sha256_final(&c, h);
    for (int i = 0; i < 64; i++) k[i] ^= 0x36 ^ 0x5C;
    sha256_init(&c);
    sha256_update(&c, k, 64);
    sha256_update(&c, h, 32);
    sha256_final(&c, out);
}

static void view_size(void)
{
    vw = view_w();
    vh = canvas->h;
}

/* the hello on the chosen server's open connection -> 0, -1 (the bar says why) */
/* (D124 section 8) the seal asked: render-encrypt, or by this Amiga's speed (auto: all when the seal runs at
 * SEAL_ALL_KBS or more, measured once) */
#define SEAL_ALL_KBS 300
static int seal_wanted(void)
{
    switch (zweb_set.render_encrypt) {
    case 1: return 0;
    case 2: return CF_SEALPRIV;
    case 3: return CF_SEALALL;
    }
    unsigned kbs = zrs_speed();
    zweb_log("the seal runs at %u KB/s here: %s", kbs, kbs >= SEAL_ALL_KBS ? "all sealed" : "the pictures and sound not");
    return kbs >= SEAL_ALL_KBS ? CF_SEALALL : CF_SEALPRIV;
}

static int hello(struct srv *s)
{
    unsigned char b[32 + 40 + 768 + 128];
    int k = 0;
    asked_seal = seal_wanted();
    put32(b, MAGIC_C); k = 4;
    put16(b + k, ZR_PROTO); k += 2;
    put16(b + k, 3 | CF_D124 | (unsigned)asked_seal); k += 2;    /* (the codings: 1 runs, 2 LZ4; D124) */
    proof(s->token, s->nonce, b + k); k += 32;
    {   /* our own 16 random bytes, new for every hello: without them no hello (a nonce that repeats would bring
         * the replayed S_HELLO's key stream back, audit 2026-12-24 userland-05) */
        int rf = open("/dev/random", O_RDONLY), got = 0;
        while (rf >= 0 && got < 16) { int r = (int)read(rf, s->cnonce + got, (size_t)(16 - got)); if (r <= 0) break; got += r; }
        if (rf >= 0) close(rf);
        if (got < 16) { zweb_log("hello to %s: no random bytes for the link's keys", s->name); close(s->fd); s->fd = -1; return -1; }
    }
    memcpy(b + k, s->cnonce, 16); k += 16;
    view_size();
    put16(b + k, (unsigned)vw); k += 2;
    put16(b + k, (unsigned)vh); k += 2;
    b[k++] = (unsigned char)mode;
    if (mode == 1) {
        put16(b + k, (unsigned)npens); k += 2;
        for (int i = 0; i < npens; i++) {
            b[k++] = (unsigned char)(pens[i] >> 16);
            b[k++] = (unsigned char)(pens[i] >> 8);
            b[k++] = (unsigned char)pens[i];
        }
    } else {
        put16(b + k, (unsigned)(zweb_set.render_colours ? zweb_set.render_colours : 256)); k += 2;
    }
    put32(b + k, MAXMSG); k += 4;
    put16(b + k, (unsigned)zweb_set.render_zoom); k += 2;
    b[k++] = (unsigned char)zweb_set.render_rate;
    b[k++] = (unsigned char)((zweb_set.render_dither ? 1 : 0) | 2 | 4 | (zweb_set.render_typing ? 0 : 8));
    int ll = (int)strlen(zweb_set.language);
    put16(b + k, (unsigned)ll); k += 2;
    memcpy(b + k, zweb_set.language, (size_t)ll); k += ll;
    static const char me[] = "Zenith Web (Zenix)";
    put16(b + k, sizeof me - 1); k += 2;
    memcpy(b + k, me, sizeof me - 1); k += (int)sizeof me - 1;
    b[k++] = (unsigned char)zweb_set.render_scale;      /* (D124: the trailing scale) */
    fd = s->fd;
    s->fd = -1;
    if (send_msg(C_HELLO, b, k) < 0) { close(fd); fd = -1; return -1; }
    rxn = 0;
    zweb_log("hello to %s: view %dx%d, mode %d (%d pens), zoom %d, rate %d", s->name, vw, vh, mode, npens,
             zweb_set.render_zoom, zweb_set.render_rate);
    return 0;
}

static void on_reconnect(struct zt_w *w);
static void hand_native(const char *why);
static void bar_answer_native(struct zt_w *w);
static void bar_answer(struct zt_w *w)
{
    if (w->value == 0) on_reconnect(w);
    else if (w->value == 1) hand_native(0);
}

/* connect: choose a server (skip: the one that went), hello -> 0, -1 */
static int connect_render(int skip)
{
    static const char *const b[] = { "Try again", "Show on this Amiga" };
    if (!read_servers()) {
        zweb_info(ZTI_WARN, b + 1, 1, bar_answer, "No render server is listed (Options, Rendering)");
        return -1;
    }
    zweb_status("Looking for a render server...");
    dpy_flush();
    int i = ping_all(skip);
    if (i < 0) {
        zweb_info(ZTI_ERROR, b, 2, bar_answer, "No render server answers (%s)", ns == 1 && S[0].why ? S[0].why : "none of the list");
        zweb_status("%s", "");
        return -1;
    }
    cur_srv = i;
    if (hello(&S[i]) < 0) {
        zweb_info(ZTI_ERROR, b, 2, bar_answer, "The render server %s went away", S[i].name);
        return -1;
    }
    unsigned long long r = S[i].rtt[0];
    zweb_status("External: %s (%llu.%llu ms)", S[i].name, r / 1000, r % 1000 / 100);
    return 0;
}

static void disconnect(void)
{
    if (fd >= 0) { send_msg(C_BYE, 0, 0); close(fd); }
    fd = -1;
    connected = zr_connected = 0;
    in_frame = 0;
    d124 = seal_level = 0;
    zrx_end();
    zrsnd_end();
    zrs_off();
}

/* ---- local typing (section 1: typed here, sent on Return or leaving the field) ---- */
static struct {
    int on, id, kind, x, y, w, h;
    unsigned fg, bg;
    char buf[1024];
    int len, cur;
} E;

static void edit_draw(void)
{
    if (!E.on || !Z) return;
    int win = Z->id, x = canvas->x + E.x, y = canvas->y + E.y, w = E.w, h = E.h;
    if (E.x < 0 || E.y < 0 || E.x + w > vw || E.y + h > vh) return;
    dpy_clip(win, x, y, w, h);
    zt_fill(win, x + 2, y + 2, w - 4, h - 4, E.bg);
    char shown[1024];
    const char *t = E.buf;
    int n = E.len, c = E.cur;
    if (E.kind == 2) {                  /* a password: stars */
        n = 0;
        for (int i = 0; i < E.len && n < (int)sizeof shown - 1; i++)
            if (((unsigned char)E.buf[i] & 0xC0) != 0x80) { if (i < E.cur) c = n + 1; shown[n++] = '*'; }
        if (!E.cur) c = 0;
        t = shown;
    }
    int f = ZF_UI, th = zt_font[f].height, ty = y + (h - th) / 2, x0 = x + 4, room = w - 10;
    int skip = 0;                       /* (the text's start shown: the cursor stays in view) */
    while (skip < c && zt_textw(f, t + skip, c - skip) > room) {
        skip++;
        while (skip < c && ((unsigned char)t[skip] & 0xC0) == 0x80) skip++;
    }
    zt_text(win, f, x0, ty, E.fg, -1, t + skip, n - skip);
    int cx = x0 + zt_textw(f, t + skip, c - skip);
    zt_fill(win, cx, ty, 1, th, E.fg);
    dpy_clip(win, 0, 0, Z->w, Z->h);
}

static void edit_commit(int enter)
{
    if (!E.on) return;
    E.on = 0;
    unsigned char pre[3];
    put16(pre, (unsigned)E.id);
    pre[2] = (unsigned char)(enter ? 1 : 0);
    char *v = E.buf;
    E.buf[E.len] = 0;
    send_text(C_FIELD, (const char *)pre, 3, v);
    {   /* the field as the page draws it: our own drawing of it never stays (render-test compares exactly) */
        unsigned char b[8];
        put16(b, (unsigned)(short)E.x); put16(b + 2, (unsigned)(short)E.y); put16(b + 4, (unsigned)E.w); put16(b + 6, (unsigned)E.h);
        send_msg(C_REFRESH, b, 8);
    }
    zweb_log("field %d sent (%d bytes)%s", E.id, E.len, enter ? " with Return" : "");
    memset(E.buf, 0, sizeof E.buf);     /* (a password not kept) */
}

static void edit_start(const struct fld *f)
{
    E.on = 1;
    E.id = f->id; E.kind = f->kind; E.x = f->x; E.y = f->y; E.w = f->w; E.h = f->h; E.fg = f->fg; E.bg = f->bg;
    E.len = f->vl < sizeof E.buf - 1 ? f->vl : (int)sizeof E.buf - 1;
    memcpy(E.buf, f->v, (size_t)E.len);
    E.cur = E.len;
    zweb_log("field %d typed here (kind %d)", E.id, E.kind);
    edit_draw();
}

static const struct fld *field_at(int x, int y)
{
    for (int i = 0; i < nfields; i++)
        if (x >= F[i].x && x < F[i].x + F[i].w && y >= F[i].y && y < F[i].y + F[i].h && !(F[i].flags & 2))
            return &F[i];
    return 0;
}

/* ---- the picture ---- */
static void sb_draw(void)
{
    if (!Z) return;
    int win = Z->id, x = canvas->x + view_w(), h = canvas->h;
    unsigned long total = page_h > (unsigned long)h ? page_h : (unsigned long)h;
    int th = (int)((unsigned long)h * (unsigned long)h / total);
    if (th < zt_px(6)) th = zt_px(6);
    if (th > h) th = h;
    unsigned long range = total - (unsigned long)h;
    int ty = canvas->y + (range ? (int)((unsigned long)(h - th) * (scr_y < range ? scr_y : range) / range) : 0);
    dpy_clip(win, x, canvas->y, sbw, h);
    zt_fill(win, x, canvas->y, sbw, h, zt_th.col[ZC_PANEL]);
    zt_part(win, ZP_TRACK, x, canvas->y, sbw, h);
    zt_part(win, ZP_THUMB, x, ty, sbw, th);
    dpy_clip(win, 0, 0, Z->w, Z->h);
}

/* (D124) what the display server lost since the kit last drew (EV_EXPOSE, the window's own coordinates): only that is
 * asked for again; a redraw of the kit's own leaves the picture (the canvas is ZWX_OWN: the kit does not fill it) */
static short lost[8][4];
static int nlost, lost_all;
static short canvas_was[4];

static void note_lost(int x, int y, int w, int h)
{
    if (nlost == 8) { lost_all = 1; return; }
    lost[nlost][0] = (short)x, lost[nlost][1] = (short)y, lost[nlost][2] = (short)(x + w), lost[nlost][3] = (short)(y + h);
    nlost++;
}

static int was_lost(int x, int y, int w, int h)
{
    if (lost_all) return 1;
    if (canvas->x != canvas_was[0] || canvas->y != canvas_was[1] || canvas->w != canvas_was[2] ||
        canvas->h != canvas_was[3]) {   /* (the canvas moved or changed size: nothing on it is right) */
        canvas_was[0] = canvas->x, canvas_was[1] = canvas->y, canvas_was[2] = canvas->w, canvas_was[3] = canvas->h;
        lost_all = 1;
        return 1;
    }
    for (int i = 0; i < nlost; i++)
        if (lost[i][0] < x + w && lost[i][2] > x && lost[i][1] < y + h && lost[i][3] > y) return 1;
    return 0;
}

static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    (void)w;
    /* the server keeps no copy for us and we keep none: a lost part is filled and asked for again (C_REFRESH) */
    int vx = x - canvas->x, vy = y - canvas->y;
    if (!was_lost(x, y, ww, hh)) {
        if (x + ww > canvas->x + view_w())
            sb_draw();
        return;
    }
    zt_fill(Z->id, x, y, ww, hh, zt_th.col[ZC_WINDOW]);    /* (never garbage while it comes) */
    if (connected && vx < vw) {
        unsigned char b[8];
        int rw = vx + ww > vw ? vw - vx : ww;
        put16(b, (unsigned)(short)vx); put16(b + 2, (unsigned)(short)vy); put16(b + 4, (unsigned)rw); put16(b + 6, (unsigned)hh);
        send_msg(C_REFRESH, b, 8);
        zweb_log("drawn again by the kit: %d %d %dx%d asked of the server", vx, vy, rw, hh);
    }
    if (x + ww > canvas->x + view_w())
        sb_draw();
}

static int rect_ok(int x, int y, int w, int h)
{
    return x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= vw && y + h <= vh;
}

static int pixels(const unsigned char *p, int n)
{
    if (n < 16) return -1;
    int x = (short)get16(p), y = (short)get16(p + 2), w = (int)get16(p + 4), h = (int)get16(p + 6), coding = p[8];
    int nc = (int)get16(p + 10), k = 12, sc = d124 && p[9] ? p[9] : 1;     /* (D124: a picture of w/sc x h/sc) */
    if (!rect_ok(x, y, w, h) || sc > 4 || w % sc || h % sc) return -1;
    w /= sc;
    h /= sc;
    if ((long)w * h > DECMAX || nc > 256 || (mode == 0 && nc < 1)) return -1;
    if (k + nc * 3 + 4 > n) return -1;
    if (nc) {
        for (int i = 0; i < nc; i++, k += 3)
            pal[i] = (unsigned)p[k] << 16 | (unsigned)p[k + 1] << 8 | p[k + 2];
    } else
        memcpy(pal, pens, sizeof pal);
    unsigned long len = get32(p + k);
    k += 4;
    if (len > (unsigned long)(n - k)) return -1;
    unsigned px = (unsigned)(w * h);
    const unsigned char *src = p + k;
    if (coding == 0) {
        if (len != px) return -1;
        memcpy(dec, src, px);
    } else if (coding == 1) {
        if (zr_unruns(src, (unsigned)len, dec, px) < 0) return -1;
    } else if (coding == 2) {
        if (zr_unlz4(src, (unsigned)len, dec, px) < 0) return -1;
    } else
        return -1;
    if (nc && nc < 256)                 /* (a byte past the palette shows its last colour, never memory past it) */
        for (unsigned i = 0; i < px; i++)
            if (dec[i] >= nc) dec[i] = (unsigned char)(nc - 1);
    if (mode == 1)
        for (unsigned i = 0; i < px; i++)
            if (dec[i] >= npens) dec[i] = 0;
    return dpy_pixels(Z->id, dec, w, w, h, pal, canvas->x + x, canvas->y + y, sc) < 0 ? -2 : 0;
}

static void keep_links(const unsigned char *p, int n)
{
    free(links_msg);
    links_msg = malloc((size_t)n + 1);
    nlinks = 0;
    if (!links_msg || n < 2) return;
    memcpy(links_msg, p, (size_t)n);
    int c = (int)get16(links_msg), k = 2;
    for (int i = 0; i < c && nlinks < NLINK && k + 10 <= n; i++) {
        unsigned ul = get16(links_msg + k + 8);
        if (k + 10 + (int)ul > n) break;
        L[nlinks].x = (short)get16(links_msg + k);
        L[nlinks].y = (short)get16(links_msg + k + 2);
        L[nlinks].w = (unsigned short)get16(links_msg + k + 4);
        L[nlinks].h = (unsigned short)get16(links_msg + k + 6);
        L[nlinks].url = (const char *)links_msg + k + 10;
        L[nlinks].ul = (unsigned short)ul;
        nlinks++;
        k += 10 + (int)ul;
    }
}

static void keep_fields(const unsigned char *p, int n)
{
    free(fields_msg);
    fields_msg = malloc((size_t)n + 1);
    nfields = 0;
    if (!fields_msg || n < 2) return;
    memcpy(fields_msg, p, (size_t)n);
    int c = (int)get16(fields_msg), k = 2;
    for (int i = 0; i < c && nfields < NFIELD && k + 23 <= n; i++) {
        const unsigned char *q = fields_msg + k;
        struct fld *f = &F[nfields];
        f->id = (unsigned short)get16(q);
        f->x = (short)get16(q + 2); f->y = (short)get16(q + 4);
        f->w = (unsigned short)get16(q + 6); f->h = (unsigned short)get16(q + 8);
        f->kind = q[10]; f->flags = q[11]; f->max = (unsigned short)get16(q + 12); f->px = q[14];
        f->fg = (unsigned)q[15] << 16 | (unsigned)q[16] << 8 | q[17];
        f->bg = (unsigned)q[18] << 16 | (unsigned)q[19] << 8 | q[20];
        f->vl = (unsigned short)get16(q + 21);
        if (k + 23 + f->vl > n) break;
        f->v = (const char *)q + 23;
        k += 23 + f->vl;
        if (rect_ok(f->x, f->y, f->w, f->h))
            nfields++;
    }
}

static void buttons(void)
{
    zt_enable(b_back, (page_flags & 2) != 0);
    zt_enable(b_fwd, (page_flags & 4) != 0);
    zt_enable(b_stop, (page_flags & 1) != 0);
}

static char shown_url[1024];
static void show_url(void)
{
    if (Z->focus == field || !strcmp(shown_url, page_url)) return;
    snprintf(shown_url, sizeof shown_url, "%s", page_url);
    snprintf(urlbuf, sizeof urlbuf, "%s", page_url);
    field->len = (unsigned short)strlen(urlbuf);
    field->cur = 0;
    field->top = 0;
    zt_draw(field);
}

static void hand_native(const char *why);
static int site_listed(const char *url);
static char visited[1024];

static void dialog_answer(struct zt_w *w)
{
    unsigned char b[3] = { (unsigned char)(w->value == 0 ? 1 : 0), 0, 0 };
    send_msg(C_DIALOG, b, 3);
}

/* one message from the server -> 0, -1 a broken message (the connection is dropped) */
static int handle(int t, const unsigned char *p, int n)
{
    switch (t) {
    case S_WELCOME: {
        int wf = n >= 6 ? (int)get16(p + 4) : 0;
        if (asked_seal && !(wf & (SW_SEALPRIV | SW_SEALALL))) {   /* (never a silent downgrade) */
            static const char *const b[] = { "Show on this Amiga" };
            zweb_info(ZTI_ERROR, b, 1, bar_answer_native, "The render server does not encrypt: update it, or set "
                      "Encryption to Off in Options, Rendering");
            disconnect();
            return 0;
        }
        connected = zr_connected = 1;
        d124 = (wf & SW_D124) != 0;
        seal_level = wf & (SW_SEALPRIV | SW_SEALALL);
        if (seal_level && cur_srv >= 0) zrs_keys(S[cur_srv].token, S[cur_srv].nonce, S[cur_srv].cnonce);
        zweb_log("welcome: session %lu, D124 %d, sealed %d", n >= 4 ? get32(p) : 0, d124, seal_level);
        if (d124) zrsnd_start();
        if (page_url[0]) send_text(C_OPEN, 0, 0, page_url);
        for (int i = 0; i < nmore; i++) { unsigned char b = 1; send_text(C_TAB, (const char *)&b, 1, more_urls[i]); }
        if (nmore && show_tab >= 1 && show_tab <= nmore + 1) {
            unsigned char b[2] = { 2, (unsigned char)(show_tab - 1) };
            send_msg(C_TAB, b, 2);
        }
        nmore = 0;                      /* (a reconnection opens only the page shown) */
        return 0;
    }
    case S_REFUSE: {
        static const char *const b[] = { "Try again", "Show on this Amiga" };
        char why[120];
        int l = n >= 3 ? (int)get16(p + 1) : 0;
        if (l > n - 3) l = n - 3;
        if (l > (int)sizeof why - 1) l = sizeof why - 1;
        memcpy(why, p + 3, (size_t)(l > 0 ? l : 0));
        why[l > 0 ? l : 0] = 0;
        zweb_info(ZTI_ERROR, b, 2, bar_answer, "The render server refused: %s", why);
        disconnect();
        return 0;
    }
    case S_PONG:
        return 0;
    case S_FRAME:
        if (n < 24) return -1;
        frame_id = get32(p);
        if ((int)get16(p + 4) != vw || (int)get16(p + 6) != vh) { in_frame = 2; return 0; }   /* (an old size: dropped) */
        scr_y = get32(p + 12);
        page_h = get32(p + 20);
        in_frame = 1;
        frame_t0 = now_us();
        fscale = 1;
        frame_at = 0;
        if (d124 && n >= 29) {          /* (D124: the capture's time, the scale) */
            frame_at = get32(p + 24);
            fscale = p[28] >= 1 && p[28] <= 4 ? p[28] : 1;
        }
        if (fscale > 1 && (vw % fscale || vh % fscale)) {     /* (the strips the scaled picture does not reach) */
            unsigned c = mode == 1 ? 2 : 0xFFFFFF;
            int rw = vw % fscale, rh = vh % fscale;
            dpy_clip(Z->id, canvas->x, canvas->y, vw, vh);
            if (mode == 1) {
                if (rw) dpy_fill(Z->id, canvas->x + vw - rw, canvas->y, rw, vh, c < (unsigned)npens ? c : 0);
                if (rh) dpy_fill(Z->id, canvas->x, canvas->y + vh - rh, vw, rh, c < (unsigned)npens ? c : 0);
            } else {
                if (rw) zt_fill(Z->id, canvas->x + vw - rw, canvas->y, rw, vh, c);
                if (rh) zt_fill(Z->id, canvas->x, canvas->y + vh - rh, vw, rh, c);
            }
        }
        return 0;
    case S_FILL: {
        if (n < 12) return -1;
        if (in_frame != 1) return 0;
        int x = (short)get16(p), y = (short)get16(p + 2), w = (int)get16(p + 4), h = (int)get16(p + 6);
        if (!rect_ok(x, y, w, h)) return -1;
        dpy_clip(Z->id, canvas->x, canvas->y, vw, vh);
        if (mode == 1)
            dpy_fill(Z->id, canvas->x + x, canvas->y + y, w, h, p[8] < npens ? p[8] : 0);
        else
            zt_fill(Z->id, canvas->x + x, canvas->y + y, w, h, (unsigned)p[8] << 16 | (unsigned)p[9] << 8 | p[10]);
        return 0;
    }
    case S_COPY: {
        if (n < 12) return -1;
        if (in_frame != 1) return 0;
        int sx = (short)get16(p), sy = (short)get16(p + 2), w = (int)get16(p + 4), h = (int)get16(p + 6);
        int dx = (short)get16(p + 8), dy = (short)get16(p + 10);
        if (!rect_ok(sx, sy, w, h) || !rect_ok(dx, dy, w, h)) return -1;
        dpy_clip(Z->id, canvas->x, canvas->y, vw, vh);
        dpy_copy(Z->id, canvas->x + sx, canvas->y + sy, w, h, canvas->x + dx, canvas->y + dy);
        return 0;
    }
    case S_PIXELS: {
        if (in_frame != 1) return 0;
        int r = pixels(p, n);
        if (r == -2) {
            zweb_info(ZTI_ERROR, 0, 0, 0, "The display server cannot show the page's pictures (%s)", zwhy("not supported"));
            return -1;
        }
        return r;
    }
    case S_END: {
        unsigned char b[4];
        if (n < 4) return -1;
        unsigned long id = get32(p);
        if (in_frame == 1) {
            dpy_clip(Z->id, 0, 0, Z->w, Z->h);
            sb_draw();
            edit_draw();
            dpy_flush();
            if (zweb_verbose)
                zweb_log("frame %lu shown in %llu ms", id, (now_us() - frame_t0) / 1000);
            if (frame_at) zrsnd_frame(frame_at, 1);
            shown1 = now_us();
            if (!nshown++) shown0 = shown1;
        }
        in_frame = 0;
        put32(b, id);
        send_msg(C_ACK, b, 4);
        return 0;
    }
    case S_LINKS:
        keep_links(p, n);
        return 0;
    case S_FIELDS:
        keep_fields(p, n);
        if (E.on) {                     /* the field moved (a scroll) or went */
            int still = 0;
            for (int i = 0; i < nfields; i++)
                if (F[i].id == E.id) { E.x = F[i].x; E.y = F[i].y; E.w = F[i].w; E.h = F[i].h; still = 1; }
            if (!still) edit_commit(0);
        }
        return 0;
    case S_STATE: {
        if (n < 5) return -1;
        page_flags = p[0];
        int ul = (int)get16(p + 1);
        if (3 + ul + 2 > n) return -1;
        int tl = (int)get16(p + 3 + ul);
        if (5 + ul + tl > n) return -1;
        snprintf(page_url, sizeof page_url, "%.*s", ul, (const char *)p + 3);
        snprintf(page_title, sizeof page_title, "%.*s", tl, (const char *)p + 5 + ul);
        zweb_log("page: %s \"%s\"%s", page_url, page_title, page_flags & 1 ? " (loading)" : "");
        char title[240];
        snprintf(title, sizeof title, "%s%sZenith Web", page_title, page_title[0] ? " - " : "");
        dpy_title(Z->id, title);
        show_url();
        buttons();
        {
            static int was = -1;
            int now = zset_site_listed(page_url);
            if (now != was) { was = now; menus(); }
        }
        if (!(page_flags & 1) && strncmp(page_url, "about:", 6) && (strcmp(visited, page_url) || page_title[0])) {
            if (strcmp(visited, page_url)) zstore_visit(page_url, page_title);
            else zstore_title(page_url, page_title);
            snprintf(visited, sizeof visited, "%s", page_url);
        }
        if (zweb_set.render == ZR_SITES && !(page_flags & 1) && page_url[0] && strncmp(page_url, "about:", 6) &&
            !site_listed(page_url)) {
            static const char *const b[] = { "Show it on this Amiga" };
            static char said[1024];
            if (strcmp(said, page_url)) {
                snprintf(said, sizeof said, "%s", page_url);
                zweb_info(ZTI_INFO, b, 1, bar_answer_native, "This site is not in your list for external rendering");
            }
        }
        return 0;
    }
    case S_STATUS: {
        int l = n >= 2 ? (int)get16(p) : 0;
        if (l > n - 2) l = n - 2;
        zweb_status("%.*s", l, (const char *)p + 2);
        return 0;
    }
    case S_ERROR: {
        int l = n >= 3 ? (int)get16(p + 1) : 0;
        if (l > n - 3) l = n - 3;
        zweb_info(ZTI_ERROR, 0, 0, 0, "%.*s", l, (const char *)p + 3);
        return 0;
    }
    case S_DIALOG: {
        if (n < 3) return -1;
        int k = p[0], l = (int)get16(p + 1);
        if (l > n - 3) l = n - 3;
        static const char *const ok[] = { "OK" }, *const oc[] = { "OK", "Cancel" };
        zweb_info(ZTI_INFO, k == 1 ? ok : oc, k == 1 ? 1 : 2, dialog_answer, "%.*s", l, (const char *)p + 3);
        return 0;
    }
    case S_TABS:
        if (n >= 2) { ntabs = p[0]; curtab = p[1]; }
        return 0;
    case S_BYE: {
        static const char *const b[] = { "Try again", "Show on this Amiga" };
        zweb_info(ZTI_WARN, b, 2, bar_answer, "The render server is stopping");
        disconnect();
        return 0;
    }
    case S_DLBEGIN: case S_DLDATA: case S_DLEND: case S_FILEASK: case S_CLIP:
        return d124 ? zrx_message(t, p, n) : 0;
    case S_AUDIO: case S_SOUND:
        return d124 ? zrsnd_message(t, p, n) : 0;
    }
    return 0;                           /* (a later version's message: skipped) */
}

/* the socket readable: whole messages handled */
static void net_read(void)
{
    if (fd < 0) return;
    unsigned long long t0 = now_us();
    for (;;) {
        unsigned long long tr = zweb_verbose ? now_us() : 0;
        int n = (int)read(fd, rx + rxn, (size_t)(MAXMSG + 5 - rxn));
        if (zweb_verbose) zrsnd_note(201, now_us() - tr);
        if (n < 0 && errno == EAGAIN) break;
        if (n <= 0) {
            static const char *const b[] = { "Try again", "Show on this Amiga" };
            zweb_log("the server closed the connection");
            disconnect();
            if (connect_render(cur_srv) < 0)
                zweb_info(ZTI_ERROR, b, 2, bar_answer, "The render server went away");
            else
                zweb_info(ZTI_WARN, 0, 0, 0, "The render server went away: the page was opened again on %s",
                          S[cur_srv].name);
            return;
        }
        rxn += n;
        stat_bytes += (unsigned)n;
        int o = 0;
        while (rxn - o >= 5) {
            unsigned long len = get32(rx + o);
            if (len < 1 || len > MAXMSG) { zweb_log("a message of %lu bytes: dropped", len); disconnect(); return; }
            if ((unsigned long)(rxn - o) < len + 4) break;
            int t = rx[o + 4], pl = (int)len - 1;
            if (t & SEALED) {           /* (D124: opened in place) */
                if (!zrs_on() || (pl = zrs_open(t, rx + o + 5, pl)) < 0) {
                    zweb_log("a sealed message did not open (type %d): the connection dropped", t & 127);
                    zweb_info(ZTI_ERROR, 0, 0, 0, "The link to the render server was tampered with or broken");
                    disconnect();
                    return;
                }
                t &= 127;
            } else if (zrs_on() && (seal_level & SW_SEALALL || !(t == S_FRAME || t == S_FILL || t == S_COPY ||
                                                               t == S_PIXELS || t == S_END || t == S_AUDIO || t == S_DLDATA))) {
                zweb_log("an unsealed message (type %d) in a sealed session: the connection dropped", t);
                zweb_info(ZTI_ERROR, 0, 0, 0, "The link to the render server was tampered with or broken");
                disconnect();
                return;
            }
            unsigned long long th = zweb_verbose ? now_us() : 0;
            int hr = handle(t, rx + o + 5, pl);
            if (zweb_verbose) zrsnd_note(t, now_us() - th);
            if (hr < 0) {
                zweb_log("a broken message (type %d): the connection dropped", rx[o + 4]);
                zweb_info(ZTI_ERROR, 0, 0, 0, "The render server sent a broken picture: %s", zwhy("bad message"));
                disconnect();
                return;
            }
            if (fd < 0) return;
            zrsnd_pump();               /* (D124: a big frame's rectangles do not starve the sound) */
            o += 4 + (int)len;
        }
        if (o) { memmove(rx, rx + o, (size_t)(rxn - o)); rxn -= o; }
        if (n < MAXMSG / 2 || now_us() - t0 > 60000) break;    /* (D124: the window's events between, under a stream) */
    }
}

/* ---- input ---- */
static unsigned long long move_t;
static int move_x = -1, move_y, move_sent_x = -1, move_sent_y;
static int sb_drag = -1;

static void pointer(int kind, int btn, unsigned q, int x, int y)
{
    unsigned char b[8];
    unsigned m = (q & (GQ_LSHIFT | GQ_RSHIFT) ? 1 : 0) | (q & GQ_CTRL ? 2 : 0) | (q & (GQ_LALT | GQ_RALT) ? 4 : 0);
    b[0] = (unsigned char)kind; b[1] = (unsigned char)btn;
    put16(b + 2, m); put16(b + 4, (unsigned)(short)x); put16(b + 6, (unsigned)(short)y);
    send_msg(C_POINTER, b, 8);
}

static void scroll_at(int x, int y, int dy)
{
    unsigned char b[8];
    put16(b, (unsigned)x); put16(b + 2, (unsigned)y); put16(b + 4, 0); put16(b + 6, (unsigned)(short)dy);
    send_msg(C_SCROLL, b, 8);
}
static void scroll_by(int dy) { scroll_at(vw / 2, vh / 2, dy); }

static void hover(int x, int y)
{
    static int said = -2;
    int at = -1;
    for (int i = 0; i < nlinks; i++)
        if (x >= L[i].x && x < L[i].x + L[i].w && y >= L[i].y && y < L[i].y + L[i].h) { at = i; break; }
    if (at == said) return;
    said = at;
    if (at >= 0) zweb_status("%.*s", L[at].ul > 190 ? 190 : L[at].ul, L[at].url);
    else zweb_status("%s", "");
}

static int canvas_input(struct zt_w *w, const struct dpyev *e)
{
    (void)w;
    int x = e->x - canvas->x, y = e->y - canvas->y;
    if (e->type == EV_BUTTON) {
        int up = (e->code & 0x80) != 0, b = e->code & 0x7F;
        if (x >= vw || sb_drag >= 0) {  /* the scroll bar: a press pages, a drag moves */
            if (up) { sb_drag = -1; return 1; }
            sb_drag = y;
            unsigned long total = page_h > (unsigned long)vh ? page_h : (unsigned long)vh;
            int th = (int)((unsigned long)vh * (unsigned long)vh / total), range = (int)(total - (unsigned long)vh);
            int ty = range ? (int)((long)(vh - th) * (long)scr_y / range) : 0;
            if (y < ty) { scroll_by(-vh * 9 / 10); sb_drag = -1; }
            else if (y > ty + th) { scroll_by(vh * 9 / 10); sb_drag = -1; }
            return 1;
        }
        if (b != 1 && b != 3) return 1;     /* (the right button is the menus') */
        if (!up && b == 1) {
            const struct fld *f = zweb_set.render_typing ? 0 : field_at(x, y);
            if (E.on && (!f || f->id != E.id)) edit_commit(0);
            pointer(1, 0, e->qual, x, y);
            pointer(2, 0, e->qual, x, y);
            if (f && !E.on) edit_start(f);
            if (Z->focus) { struct zt_w *o = Z->focus; Z->focus = 0; zt_draw(o); }   /* (the address field left) */
        } else
            pointer(up ? 3 : 2, b == 1 ? 0 : 1, e->qual, x, y);
        return 1;
    }
    if (e->type == EV_MOTION) {
        if (sb_drag >= 0) {
            unsigned long total = page_h > (unsigned long)vh ? page_h : (unsigned long)vh;
            int th = (int)((unsigned long)vh * (unsigned long)vh / total);
            if (vh > th) {
                long dy = (long)(y - sb_drag) * (long)(total - (unsigned long)vh) / (vh - th);
                if (dy) { scroll_by((int)dy); sb_drag = y; }
            }
            return 1;
        }
        if (x < vw) { hover(x, y); move_x = x; move_y = y; }
        return 1;
    }
    return 0;
}

/* ---- (D124) keys to the page: pressed and released, a held key stays held ---- */
static unsigned key_char(const struct dpyev *e);
#define key_char_of key_char
static struct { unsigned char raw; unsigned long key; } held[8];

/* a key event's page code (C_KEY's): a character, or 0x10000 + Return 1, Tab 2, Backspace 3, Delete 4, Esc 5, the
 * arrows 6-9, Page Up/Down 10/11, Home/End 12/13, F1-F12 15-26 -> 0: none */
static unsigned long page_code(int k, const struct dpyev *e)
{
    switch (k) {
    case 13: return 0x10000 + 1;
    case 9: return 0x10000 + 2;
    case 8: return 0x10000 + 3;
    case 127: return 0x10000 + 4;
    case 27: return 0x10000 + 5;
    case KM_UP: return 0x10000 + 6;
    case KM_DOWN: return 0x10000 + 7;
    case KM_LEFT: return 0x10000 + 8;
    case KM_RIGHT: return 0x10000 + 9;
    }
    if (k >= KM_F1 && k < KM_F1 + 10) return 0x10000 + 15 + (unsigned long)(k - KM_F1);
    return key_char_of(e);
}

static unsigned qual_of(const struct dpyev *e)
{
    unsigned q = e->qual;
    return (q & (GQ_LSHIFT | GQ_RSHIFT) ? 1 : 0) | (q & GQ_CTRL ? 2 : 0) | (q & (GQ_LALT | GQ_RALT) ? 4 : 0);
}

/* the key pressed: to the page (C_KEYEV), its release remembered -> 1 sent */
static int page_press(unsigned long code, const struct dpyev *e)
{
    if (!code || !connected) return 0;
    unsigned char b[7];
    b[0] = 1;
    put32(b + 1, code);
    put16(b + 5, qual_of(e) & (code < 0x10000 ? ~1u : ~0u));   /* (a character is already shifted: no Shift with it) */
    send_msg(C_KEYEV, b, 7);
    int i, free_i = -1, raw = e->code & 0x7F;
    for (i = 0; i < 8; i++) {
        if (held[i].key && held[i].raw == raw) break;
        if (!held[i].key && free_i < 0) free_i = i;
    }
    if (i == 8 && free_i >= 0) i = free_i;
    if (i < 8) { held[i].raw = (unsigned char)raw; held[i].key = code; }
    return 1;
}

/* a key's release: the page's key it pressed let go -> 1 taken */
static int page_release(const struct dpyev *e)
{
    int raw = e->code & 0x7F;
    for (int i = 0; i < 8; i++)
        if (held[i].key && held[i].raw == raw) {
            unsigned char b[7];
            b[0] = 2;
            put32(b + 1, held[i].key);
            put16(b + 5, 0);
            send_msg(C_KEYEV, b, 7);
            held[i].key = 0;
            return 1;
        }
    return 0;
}

/* ---- keys and menus (zenith-web's keys file, the same actions) ---- */
#include "zwebkeys.h"                   /* (D120: zenith-web's actions and built-in keys, one table) */
enum { A_NATIVE = A_RSWITCH, A_SITE = A_RSITE };     /* (here: back to this Amiga, the site's line) */
static struct kbind binds[64];
static struct keyset K = { actname, A_N, binds, 0, 64, "" };

static void focus(struct zt_w *w)
{
    struct zt_w *o = Z->focus;
    if (o == w) return;
    Z->focus = w;
    if (o) zt_draw(o);
    if (w) zt_draw(w);
}

static void nav(int op)
{
    unsigned char b = (unsigned char)op;
    send_msg(C_NAV, &b, 1);
}
static void on_back(struct zt_w *w) { (void)w; nav(1); }
static void on_fwd(struct zt_w *w) { (void)w; nav(2); }
static void on_reload(struct zt_w *w) { (void)w; nav(3); }
static void on_stop(struct zt_w *w) { (void)w; nav(4); }

/* (D110's rules, as zweb.c's go()) words are searched, a name without a scheme gets https:// */
static void go(const char *text)
{
    char b[sizeof urlbuf + 8];
    if (!*text) return;
    if (!strstr(text, "://") && strncmp(text, "about:", 6)) {
        int words = strchr(text, ' ') || (!strchr(text, '.') && !strchr(text, ':') && strcmp(text, "localhost") &&
                                          strncmp(text, "localhost/", 10));
        if (words) {
            if (zset_search_url(&zweb_set, text, b, sizeof b) < 0) { zweb_status("Too long to search for"); return; }
        } else
            snprintf(b, sizeof b, "%s%s", zweb_set.https_first ? "https://" : "http://", text);
    } else
        snprintf(b, sizeof b, "%s", text);
    snprintf(page_url, sizeof page_url, "%s", b);
    zweb_log("open %s", b);
    if (connected) send_text(C_OPEN, 0, 0, b);
}
void zweb_open(const char *url, int tab)
{
    if (tab && connected) { unsigned char b = 1; send_text(C_TAB, (const char *)&b, 1, url); return; }
    go(url);
}

static void on_field(struct zt_w *w) { go(w->buf); shown_url[0] = 0; focus(0); }
static void on_reconnect(struct zt_w *w)
{
    (void)w;
    disconnect();
    connect_render(-1);
}

static void bar_answer_native(struct zt_w *w) { if (w->value == 0) hand_native(0); }

/* ---- the hand-over to zenith-web (the page shown, the window's place) ---- */
static int handover;
static void hand_native(const char *why)
{
    (void)why;
    if (access(NATIVE, X_OK) != 0) {
        zweb_info(ZTI_WARN, 0, 0, 0, "Zenith Web itself is not installed (zpkg install zenith-web)");
        return;
    }
    handover = 1;
    quitting = 1;
}

static int site_listed(const char *url) { return zset_site_listed(url); }

/* Page > Render this site externally: the site added to the list (the setting made "sites" when it was "native"), or
 * taken off it (and, when only listed sites are rendered here, the page goes back to this Amiga) */
static void site_toggle(void)
{
    char host[100];
    if (!zset_host(page_url, host, sizeof host)) return;
    int on = !zset_site_listed(page_url), r = zset_site_set(page_url, on);
    if (r < 0) { zweb_info(ZTI_ERROR, 0, 0, 0, "The site list could not be saved: %s", strerror(-r)); return; }
    if (on && zweb_set.render == ZR_NATIVE && zset_set("render", "sites") == 0) zweb_set.render = ZR_SITES;
    zweb_log("site %s %s the list", host, on ? "added to" : "taken off");
    menus();
    if (!on && zweb_set.render == ZR_SITES) hand_native(0);
    else zweb_info(ZTI_OK, 0, 0, 0, on ? "%s is rendered externally from now on" : "%s is no longer in the list", host);
}

/* (D124) a scrolling action: the key Firefox scrolls with (the key itself when it is a plain arrow or Space: a game
 * gets it), pressed now, let go with the key; an older server: D119's scroll by pixels */
static int scroll_key(int a, const struct dpyev *e)
{
    if (!d124 || !e) return 0;
    static const unsigned char own[] = { [A_UP] = 6, [A_DOWN] = 7, [A_LEFT] = 8, [A_RIGHT] = 9, [A_PGUP] = 10,
                                         [A_PGDN] = 11, [A_TOP] = 12, [A_END] = 13 };
    int k = keys_code(e);
    unsigned long code = (k == KM_UP || k == KM_DOWN || k == KM_LEFT || k == KM_RIGHT || k == ' ') && !(qual_of(e) & 3)
                         ? page_code(k, e) : 0x10000ul + own[a];
    return page_press(code, e);
}

static void paste(void)
{
    char *b = malloc(8001);
    int n = b ? zrx_paste(b, 8001) : 0;
    if (n > 0 && E.on) {                /* (a field typed here: into it) */
        for (int i = 0; i < n && E.len < (int)sizeof E.buf - 1; i++)
            if ((unsigned char)b[i] >= 0x20) {
                memmove(E.buf + E.cur + 1, E.buf + E.cur, (size_t)(E.len - E.cur));
                E.buf[E.cur++] = b[i];
                E.len++;
            }
        edit_draw();
        dpy_flush();
    } else if (n > 0) {
        unsigned char op = 2;
        send_text(C_CLIP, (const char *)&op, 1, b);
    } else
        zweb_status("The clipboard holds no text");
    free(b);
}

static void act(int a, const char *arg, const struct dpyev *ev)
{
    int line = zt_px(10) * 2, pg = vh * 9 / 10;
    if (a >= A_UP && a <= A_END && scroll_key(a, ev))
        return;
    switch (a) {
    case A_BACK: nav(1); break;
    case A_FWD: nav(2); break;
    case A_RELOAD: nav(3); break;
    case A_STOP: nav(4); zt_info(bar, 0, 0, 0, 0, 0); if (ev) page_press(0x10000 + 5, ev); break;
    case A_HOME: go(zweb_set.home[0] && strncmp(zweb_set.home, "about:", 6) ? zweb_set.home : HOME); break;
    case A_ADDRESS:                     /* (as Firefox's Ctrl-L: the address chosen whole, typing replaces it) */
        focus(field);
        field->xflags |= ZWX_ALL;
        field->cur = field->len;
        zt_draw(field);
        break;
    case A_NEWTAB: { unsigned char b = 1; send_text(C_TAB, (const char *)&b, 1, "about:blank"); focus(field); break; }
    case A_CLOSETAB: { unsigned char b[2] = { 3, (unsigned char)curtab }; send_msg(C_TAB, b, 2); break; }
    case A_NEXTTAB: if (ntabs > 1) { unsigned char b[2] = { 2, (unsigned char)((curtab + 1) % ntabs) }; send_msg(C_TAB, b, 2); } break;
    case A_PREVTAB: if (ntabs > 1) { unsigned char b[2] = { 2, (unsigned char)((curtab + ntabs - 1) % ntabs) }; send_msg(C_TAB, b, 2); } break;
    case A_TAB: if (arg && atoi(arg) >= 1 && atoi(arg) <= ntabs) { unsigned char b[2] = { 2, (unsigned char)(atoi(arg) - 1) }; send_msg(C_TAB, b, 2); } break;
    case A_BMADD:
        if (page_url[0]) {
            int r = zstore_bookmark_add(page_url, page_title);
            if (r < 0) zweb_info(ZTI_ERROR, 0, 0, 0, "The bookmark could not be saved: %s", strerror(-r));
            else zweb_info(ZTI_OK, 0, 0, 0, r ? "Bookmarked: %s" : "Already bookmarked: %s", page_title[0] ? page_title : page_url);
            if (bar) zt_info_timeout(bar, 400);
        }
        break;
    case A_BOOKMARKS: zstore_list(0); break;
    case A_HISTORY: zstore_list(1); break;
    case A_DOWNLOADS: zdl_show_folder(); break;
    case A_SOUND: zrsnd_mute(); break;
    case A_VOLDN: zrsnd_volume(-1); break;
    case A_VOLUP: zrsnd_volume(1); break;
    case A_COPY: case A_CUT: if (d124) zrx_copy(a == A_CUT); break;
    case A_PASTE: if (d124 || E.on) paste(); break;
    case A_UP: scroll_by(-line); break;
    case A_DOWN: scroll_by(line); break;
    case A_LEFT: case A_RIGHT: break;
    case A_PGUP: scroll_by(-pg); break;
    case A_PGDN: scroll_by(pg); break;
    case A_TOP: scroll_by(-30000); break;
    case A_END: scroll_by(30000); break;
    case A_HELP:
        zweb_info(ZTI_INFO, 0, 0, 0, "External rendering: Ctrl+L address, Ctrl+D bookmark, Ctrl+B bookmarks, Ctrl+H history, "
                  "Alt+Left back, F7 show on this Amiga, Ctrl+O options, Ctrl+Q quit (keys: ~/.config/zenith-web/keys)");
        break;
    case A_QUIT: quitting = 1; break;
    case A_JSRELOAD: case A_JSSTOP: case A_JSSET:
        zweb_info(ZTI_INFO, 0, 0, 0, "Pages rendered externally always run their scripts (on the render server)");
        break;
    case A_OPTIONS: {
        char *av[] = { (char *)"/bin/zenith-web-options", (char *)"-t", (char *)"rendering", 0 };
        if (sys_spawn(av[0], av, 0) < 0)
            zweb_info(ZTI_ERROR, 0, 0, 0, "The options window could not start");
        break;
    }
    case A_NATIVE: hand_native(0); break;
    case A_SITE: site_toggle(); break;
    }
}

static void menu(struct zt_win *z, int m, int item)
{
    (void)z;
    static const unsigned char map[3][10] = {
        { A_NEWTAB, A_CLOSETAB, A_ADDRESS, A_RELOAD, A_STOP, A_NATIVE, A_SITE, A_DOWNLOADS, A_OPTIONS, A_QUIT },
        { A_BACK, A_FWD, A_HOME, A_HISTORY },
        { A_BMADD, A_BOOKMARKS },
    };
    if (m >= 0 && m < 3 && item >= 0 && item < 10 && map[m][item])
        act(map[m][item], 0, 0);
}

static void menus(void)
{
    char b[300];
    if (!Z) return;
    snprintf(b, sizeof b, "Page\tNew tab\tClose tab\tAddress\tReload\tStop\tShow on this Amiga\t%cRender this site externally\t"
             "Downloads\tOptions...\tQuit\nGo\tBack\tForward\tHome\tHistory\nBookmarks\tAdd this page\tShow bookmarks\n",
             zset_site_listed(page_url) ? MNU_CHECKED : MNU_CHECKIT);
    zt_menu(Z, b);
}

static unsigned key_char(const struct dpyev *e)
{
    const unsigned char *c = e->ch;
    if (!c[0] || c[0] < 0x20 || c[0] == 0x7F) return 0;
    if (c[0] < 0x80) return c[0];
    if ((c[0] & 0xE0) == 0xC0 && (c[1] & 0xC0) == 0x80) return (c[0] & 0x1Fu) << 6 | (c[1] & 0x3F);
    if ((c[0] & 0xF0) == 0xE0 && (c[1] & 0xC0) == 0x80 && (c[2] & 0xC0) == 0x80)
        return (c[0] & 0x0Fu) << 12 | (c[1] & 0x3Fu) << 6 | (c[2] & 0x3F);
    return 0;
}

/* a key in the local field -> 1 taken */
static int edit_key(int k, const struct dpyev *e)
{
    unsigned u = key_char(e);
    if (k == 13) { edit_commit(1); return 1; }
    if (k == 27) {                      /* Esc: nothing sent; the page's own field drawn again */
        unsigned char b[8];
        E.on = 0;
        memset(E.buf, 0, sizeof E.buf);
        put16(b, (unsigned)(short)E.x); put16(b + 2, (unsigned)(short)E.y); put16(b + 4, (unsigned)E.w); put16(b + 6, (unsigned)E.h);
        send_msg(C_REFRESH, b, 8);
        return 1;
    }
    if (k == 9 || k == KM_STAB) {
        unsigned char b[6];
        edit_commit(0);
        put32(b, 0x10000u + 2);
        put16(b + 4, k == KM_STAB ? 1 : 0);
        send_msg(C_KEY, b, 6);
        return 1;
    }
    if (k == 8) {
        if (E.cur > 0) {
            int s = E.cur - 1;
            while (s > 0 && ((unsigned char)E.buf[s] & 0xC0) == 0x80) s--;
            memmove(E.buf + s, E.buf + E.cur, (size_t)(E.len - E.cur));
            E.len -= E.cur - s; E.cur = s;
        }
    } else if (k == 127) {
        if (E.cur < E.len) {
            int s = E.cur + 1;
            while (s < E.len && ((unsigned char)E.buf[s] & 0xC0) == 0x80) s++;
            memmove(E.buf + E.cur, E.buf + s, (size_t)(E.len - s));
            E.len -= s - E.cur;
        }
    } else if (k == KM_LEFT) {
        if (E.cur > 0) { E.cur--; while (E.cur > 0 && ((unsigned char)E.buf[E.cur] & 0xC0) == 0x80) E.cur--; }
    } else if (k == KM_RIGHT) {
        if (E.cur < E.len) { E.cur++; while (E.cur < E.len && ((unsigned char)E.buf[E.cur] & 0xC0) == 0x80) E.cur++; }
    } else if (k == KM_SLEFT || k == KM_UP) E.cur = 0;
    else if (k == KM_SRIGHT || k == KM_DOWN) E.cur = E.len;
    else if (u) {
        char c[4];
        int n = u < 0x80 ? 1 : u < 0x800 ? 2 : 3;
        if (n == 1) c[0] = (char)u;
        else if (n == 2) { c[0] = (char)(0xC0 | u >> 6); c[1] = (char)(0x80 | (u & 63)); }
        else { c[0] = (char)(0xE0 | u >> 12); c[1] = (char)(0x80 | (u >> 6 & 63)); c[2] = (char)(0x80 | (u & 63)); }
        int max = 0;
        for (int i = 0; i < nfields; i++) if (F[i].id == E.id) max = F[i].max;
        if (E.len + n >= (int)sizeof E.buf - 1 || (max && E.len + n > max * 3)) return 1;
        memmove(E.buf + E.cur + n, E.buf + E.cur, (size_t)(E.len - E.cur));
        memcpy(E.buf + E.cur, c, (size_t)n);
        E.len += n; E.cur += n;
    } else
        return 0;
    edit_draw();
    dpy_flush();
    return 1;
}

static int typing(int k)
{
    return (k >= ' ' && k < 0x7F) || (k >= 0xA0 && k < ZK_UP) || k >= 0x10000 || k == 8 || k == 127 || k == 13 ||
           k == 9 || k == KM_STAB || k == KM_UP || k == KM_DOWN || k == KM_LEFT || k == KM_RIGHT || k == KM_SLEFT ||
           k == KM_SRIGHT;
}

/* a key sent to the page (render-typing page, or a page's own focus the map does not cover) */
static int page_key(int k, const struct dpyev *e)
{
    unsigned u = key_char(e), code = 0;
    switch (k) {
    case 13: code = 0x10000 + 1; break;
    case 9: code = 0x10000 + 2; break;
    case 8: code = 0x10000 + 3; break;
    case 127: code = 0x10000 + 4; break;
    case KM_UP: code = 0x10000 + 6; break;
    case KM_DOWN: code = 0x10000 + 7; break;
    case KM_LEFT: code = 0x10000 + 8; break;
    case KM_RIGHT: code = 0x10000 + 9; break;
    default: code = u;
    }
    if (!code) return 0;
    unsigned char b[6];
    put32(b, code);
    put16(b + 4, (e->qual & (GQ_LSHIFT | GQ_RSHIFT)) ? 1 : 0);
    send_msg(C_KEY, b, 6);
    return 1;
}

static int exposed;                     /* the window's first expose came (the manager shows it whole) */
static int drop_x, drop_y;              /* (D124) where files were let go (EV_DROP), for the kit's drop callback */
static void dropped(struct zt_win *z, const char *paths)
{
    (void)z;
    int x = drop_x - canvas->x, y = drop_y - canvas->y;
    if (!d124 || x < 0 || y < 0 || x >= vw || y >= vh) {
        zweb_info(ZTI_INFO, 0, 0, 0, d124 ? "Drop files on the page itself" : "The render server does not take files yet");
        return;
    }
    zrx_drop(x, y, paths);
}

static int hook(struct dpyev *e)
{
    if (Z && e->win == Z->id && e->type == EV_EXPOSE) {
        exposed = 1;
        note_lost(e->x, e->y, e->w, e->h);
    }
    if (Z && e->win == Z->id && (e->type == EV_RESIZE || e->type == EV_SCREEN))
        lost_all = 1;
    if (Z && e->win == Z->id && e->type == EV_DROP) {
        drop_x = e->x;
        drop_y = e->y;
        return 0;                       /* (the kit reads the paths and calls dropped) */
    }
    if (Z && e->win == Z->id && e->type == EV_KEY && (e->code & 0x80))
        return page_release(e);         /* (D124: a key the page got let go) */
    if (Z && e->win == Z->id && e->type == EV_FOCUS && !e->arg)
        for (int i = 0; i < 8; i++)     /* (the window lost the keys: none stays held on the page) */
            if (held[i].key) {
                struct dpyev r = *e;
                r.code = (unsigned char)(held[i].raw | 0x80);
                page_release(&r);
            }
    if (zweb_verbose && Z && e->win == Z->id && (e->type == EV_EXPOSE || e->type == EV_RESIZE))
        zweb_log("%s %d %d %dx%d", e->type == EV_EXPOSE ? "expose" : "resize", e->x, e->y, e->w, e->h);
    if (zstore_key(e))
        return 1;
    /* the page's pointer: the canvas takes no input of the kit's (a focusable canvas is filled and ringed by the kit
     * at every change of focus: the whole page asked for again each click) */
    if ((e->type == EV_BUTTON || e->type == EV_MOTION) && Z && e->win == Z->id && canvas &&
        (sb_drag >= 0 || (e->x >= canvas->x && e->x < canvas->x + canvas->w && e->y >= canvas->y &&
                          e->y < canvas->y + canvas->h)))
        return canvas_input(canvas, e) || e->type == EV_BUTTON;
    if (e->type != EV_KEY || (e->code & 0x80) || !Z || e->win != Z->id)
        return 0;
    if (keys_wheel(e)) {                /* (D135) what is under the pointer scrolls */
        int x = canvas ? e->x - canvas->x : -1, y = canvas ? e->y - canvas->y : -1;
        if (x >= 0 && y >= 0 && x < canvas->w && y < vh) scroll_at(x < vw ? x : vw - 1, y, keys_wheel(e) * zt_px(5));
        return 1;
    }
    int k = keys_code(e);
    if (!k && key_char(e)) k = 0x10000 + (int)key_char(e);
    if (!k) return 0;
    if (Z->focus == field && typing(k))
        return 0;                       /* (the address field types it) */
    if (E.on && edit_key(k, e))
        return 1;
    if (!E.on && Z->focus != field && typing(k)) {
        const struct fld *f = 0;        /* a field the page has focused (autofocus, a click): typed here */
        for (int i = 0; i < nfields; i++) if (F[i].flags & 1) f = &F[i];
        if (f && !zweb_set.render_typing && !(f->flags & 2) && k != 9 && k != KM_STAB) {
            edit_start(f);
            if (edit_key(k, e)) return 1;
        }
        if (f && zweb_set.render_typing && page_key(k, e))
            return 1;
    }
    const struct kbind *b = keys_find(&K, k, 0);
    if (b && b->act != A_NONE) {
        act(b->act, b->arg, e);
        return 1;
    }
    /* (D124) a key with no action of its own: the page's (games, demos, a page's own focus); an older server only had
     * the fields' */
    if (d124 && Z->focus != field && page_press(page_code(k, e), e))
        return 1;
    return 0;
}

static void on_close(struct zt_win *z) { (void)z; quitting = 1; }

/* (crt0-zl.S starts main through the kit's _zlstart: the C library's state set as its own start sets it, as
 * zenith-lua's lzt.c does) */
extern unsigned __zstart_tick;
void __libc_init_array(void);
int main(int argc, char **argv)
{
    __zstart_tick = (unsigned)sys_ticks();
    __libc_init_array();
    zopt(argc, argv, USAGE);
    int i = 1, handed = 0, ax = -1, ay = -1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        if (!strcmp(argv[i], "-v")) { zweb_verbose = 1; log_t0 = zr_now_us(); }
        else if (!strcmp(argv[i], "-K")) { (void)!write(1, defkeys, sizeof defkeys - 1); return 0; }
        else if (!strcmp(argv[i], "-H")) handed = 1;
        else if (!strcmp(argv[i], "-at") && i + 2 < argc) { ax = atoi(argv[i + 1]); ay = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) pick_only = argv[++i];
        else if (!strcmp(argv[i], "-t") && i + 1 < argc && atoi(argv[i + 1]) >= 1) show_tab = atoi(argv[++i]);
        else zusage(USAGE);
    }
    if (argc - i > 16) zusage(USAGE);
    (void)handed;
    if (i < argc) snprintf(page_url, sizeof page_url, "%s", argv[i]);
    if (argc - i > 1) { more_urls = argv + i + 1; nmore = argc - i - 1; }
    int bad = 0;
    if (zset_read(&zweb_set, &bad) < 0) zweb_log("settings: the defaults");
    rx = malloc(MAXMSG + 8);
    dec = malloc(DECMAX);
    if (!rx || !dec) { dprintf(2, PROG ": %s\n", zwhy("no memory")); return 1; }
    signal(SIGPIPE, SIG_IGN);           /* (a send to a server that is gone: said in the bar, with Try again) */
    if (zt_open(PROG) < 0) { dprintf(2, PROG ": %s\n", zwhy("no desktop")); return 1; }
    if (!(zt_caps.flags & DPYCAP_PIXELS)) {
        dprintf(2, PROG ": the display server cannot show external pages (no DPY_PIXELS)\n");
        zt_end();
        return 1;
    }
    if (zt_rgb && zt_caps.bits > 8) mode = 0;
    else {                              /* the chipset's screen (or an 8-bit card's pens): the screen's pens */
        unsigned short p12[256];
        int depth = dpy_palette(p12, 256);
        npens = depth > 0 && depth <= 8 ? 1 << depth : 16;
        for (int j = 0; j < npens; j++) {
            unsigned c = p12[j];
            pens[j] = ((c >> 8) & 15) * 0x110000u | ((c >> 4) & 15) * 0x1100u | (c & 15) * 0x11u;
        }
        mode = 1;
        if (zweb_set.render_colours && zweb_set.render_colours < npens) npens = zweb_set.render_colours;
    }
    if (keys_load(&K, defkeys, sizeof defkeys - 1, "zenith-web"))
        zweb_log("wrote ~/.config/zenith-web/keys");
    zstore_load(1);

    sbw = zt_th.scrollbar > 0 ? zt_th.scrollbar : zt_px(4);
    struct zt_w *box = zt_vbox(), *tb = zt_add(box, zt_hbox());
    tb->flags |= ZWF_FILL;
    b_back = zt_add(tb, zt_button("Back", on_back));
    b_fwd = zt_add(tb, zt_button("Forward", on_fwd));
    b_reload = zt_add(tb, zt_button("Reload", on_reload));
    b_stop = zt_add(tb, zt_button("Stop", on_stop));
    field = zt_add(tb, zt_field(urlbuf, sizeof urlbuf, on_field));
    field->flags |= ZWF_GROW;
    struct zt_w *ext = zt_add(tb, zt_label("External"));    /* (where the page is drawn) */
    ext->flags |= ZWF_DIM | ZWF_SMALL;
    bar = zt_add(box, zt_infobar());
    bar->flags |= ZWF_FILL;
    canvas = zt_add(box, zt_canvas(zt_px(160), zt_px(40), paint, 0));
    canvas->flags |= ZWF_GROW | ZWF_FILL;
    canvas->xflags |= ZWX_OWN;          /* (D124: the kit leaves the picture alone; paint fills only what was lost) */
    status = zt_add(box, zt_label(statusbuf));
    status->flags |= ZWF_DIM | ZWF_SMALL | ZWF_FILL;
    {   /* (672 x 496 at 1x, as zenith-web's; on a small screen, the chipset's 640 x 256, what fits under the panel and
         * the title: the window manager puts the inside about 58 lines down, docs/d110 notes) */
        int ww = zt_px(168), wh = zt_px(124);
        if (dpy_w && ww > dpy_w - 16) ww = dpy_w - 16;
        if (dpy_h && wh > dpy_h - 60) wh = dpy_h - 60;
        Z = zt_window_at("Zenith Web", box, ax, ay, ww, wh);
    }
    if (!Z) { dprintf(2, PROG ": %s\n", zwhy("no window")); return 1; }
    Z->close = on_close;
    Z->menu = menu;
    menus();
    zt_event_hook = hook;
    zr_win = Z;
    zt_accept_drops(Z, dropped);        /* (D124: files dropped on the page are sent to it) */
    zt_step(0);
    zweb_log("window %dx%d: back %d %d, address %d %d %dx%d, page %d %d %dx%d, mode %d", Z->w, Z->h,
             b_back->x + b_back->w / 2, b_back->y + b_back->h / 2, field->x, field->y, field->w, field->h,
             canvas->x, canvas->y, canvas->w, canvas->h, mode);
    if (K.bad[0]) zweb_info(ZTI_WARN, 0, 0, 0, "%s", K.bad);
    buttons();
    if (!page_url[0]) snprintf(page_url, sizeof page_url, "%s", zweb_set.home[0] && strncmp(zweb_set.home, "about:", 6) ? zweb_set.home : HOME);
    snprintf(urlbuf, sizeof urlbuf, "%s", page_url);
    field->len = (unsigned short)strlen(urlbuf);
    zt_draw(field);
    /* the window manager shows a new window whole (an expose of all of it) a moment after it is made: the first page
     * waits for it, or the first frame would be drawn, wiped by the kit and fetched again */
    for (unsigned long long t0 = now_us(); !exposed && now_us() - t0 < 2000000u; )
        zt_step(5);
    connect_render(-1);

    int was_active = Z->active;
    while (!quitting) {
        struct pollfd p[2];
        int k = 0;
        p[k++] = (struct pollfd){ dpy_port(), POLLPORT | POLLRDBAND, 0 };
        if (fd >= 0) p[k++] = (struct pollfd){ fd, POLLIN, 0 };
        /* (sys_evwait counts 100 Hz ticks: while sound waits in the ring for sndd's room, a look every 20 ms) */
        int wait = zrsnd_busy() ? 2 : move_x >= 0 || zrx_busy() ? 10 : 100;
        unsigned long long ts = zweb_verbose ? now_us() : 0;
        sys_evwait(p, (u32)k, wait);
        if (zweb_verbose) { zrsnd_note(202, now_us() - ts); ts = now_us(); }
        if (zt_step(0) < 0) break;
        if (zweb_verbose) { zrsnd_note(200, now_us() - ts); ts = now_us(); }
        nlost = lost_all = 0;           /* (D124: the kit has drawn what was lost) */
        if (fd >= 0) net_read();
        if (zweb_verbose) zrsnd_note(203, now_us() - ts);
        zrx_pump();                     /* (D124: an upload's next piece; the sound's ring into sndd) */
        zrsnd_pump();
        if (Z->active != was_active) {  /* the window chosen: the settings read again (the options window wrote them) */
            was_active = Z->active;
            if (was_active) {
                int z0 = zweb_set.render_zoom, s0 = zweb_set.render_scale;
                zset_read(&zweb_set, 0);
                if (connected && zweb_set.render_zoom != z0) {
                    unsigned char b[2];
                    put16(b, (unsigned)zweb_set.render_zoom);
                    send_msg(C_ZOOM, b, 2);
                }
                if (connected && d124 && zweb_set.render_scale != s0) {    /* (D124) */
                    unsigned char b = (unsigned char)zweb_set.render_scale;
                    send_msg(C_SCALE, &b, 1);
                }
                menus();
            }
        }
        if (connected && (canvas->w - sbw != vw || canvas->h != vh)) {     /* the window's new size */
            view_size();
            unsigned char b[4];
            put16(b, (unsigned)vw); put16(b + 2, (unsigned)vh);
            send_msg(C_SIZE, b, 4);
            E.on = 0;
            zweb_log("view %dx%d", vw, vh);
        }
        unsigned long long t = now_us();
        if (connected && move_x >= 0 && t - move_t > 150000 && (move_x != move_sent_x || move_y != move_sent_y)) {
            pointer(1, 0, 0, move_x, move_y);   /* (the page's hover, at most every 150 ms) */
            move_sent_x = move_x; move_sent_y = move_y; move_t = t;
            move_x = -1;
        }
    }
    zweb_log("received %llu bytes; shown %lu frames in %llu ms", stat_bytes, nshown, (shown1 - shown0) / 1000);
    zdl_abort_all();
    disconnect();
    char *av[10];
    char sx[12], sy[12];
    int k = 0;
    if (handover) {
        struct dpyinfo in;
        memset(&in, 0, sizeof in);
        in.size = sizeof in;
        av[k++] = (char *)NATIVE;
        if (zweb_verbose) av[k++] = (char *)"-v";
        av[k++] = (char *)"-H";
        av[k++] = (char *)"-R";
        if (dpy_info(Z->id, &in) == 0) {
            snprintf(sx, sizeof sx, "%d", in.x);
            snprintf(sy, sizeof sy, "%d", in.y);
            av[k++] = (char *)"-at"; av[k++] = sx; av[k++] = sy;
        }
        if (page_url[0]) av[k++] = page_url;
        av[k] = 0;
        zweb_log("handing %s to %s", page_url, NATIVE);
    }
    zt_end();
    if (handover && sys_spawn(NATIVE, av, 0) < 0) {
        dprintf(2, PROG ": %s: %s\n", NATIVE, zwhy("cannot start"));
        return 1;
    }
    return 0;
}
