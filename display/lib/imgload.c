/* SPDX-License-Identifier: GPL-2.0-only */
/* Pictures through the decoder programs (DESIGN D70 stage 10, docs/d70-zenith.md 26; display/imgload.h): the format
 * by the file's first bytes (display/img/imgkind.c), /lib/img/NAME started with the size wanted, its ZIM1 stream
 * (display/img/img.h) read from a pipe as it comes. Every number in the stream is checked before use (a decoder is a
 * program like any other: its header could be anything). */
#include "libz.h"
#include "../imgload.h"
#include "../img/img.h"

typedef unsigned char u8;
typedef unsigned int u32;

enum { IL_HEAD, IL_ROWS, IL_TAIL, IL_DONE, IL_FAIL };

static u32 be(const u8 *p, int n) { u32 v = 0; for (int i = 0; i < n; i++) v = v << 8 | p[i]; return v; }

const char *imgl_kind(const char *path)
{
    u8 b[32];
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    int n = sys_read(fd, b, sizeof b);
    sys_close(fd);
    return n > 0 ? img_kind(b, (unsigned)n) : 0;
}

static int fail(struct imgload *l, const char *why, int err)
{
    snprintf(l->why, sizeof l->why, "%s", why);
    l->state = IL_FAIL;
    return err;
}

int imgl_start(struct imgload *l, const char *path, int how, int w, int h, int cx, int cy, int cw, int ch)
{
    void (*hd)(struct imgload *) = l->head;
    void (*rw)(struct imgload *, int, const u8 *) = l->row;
    void *ctx = l->ctx;
    unsigned mp = l->maxpx;
    int qk = l->quick;
    memset(l, 0, sizeof *l);
    l->quick = qk;
    l->rq[0] = how, l->rq[1] = w, l->rq[2] = h, l->rq[3] = cx, l->rq[4] = cy, l->rq[5] = cw, l->rq[6] = ch;
    l->head = hd;
    l->row = rw;
    l->ctx = ctx;
    l->maxpx = mp;
    l->pid = l->fd = -1;
    const char *k = imgl_kind(path);
    if (!k)
        return fail(l, "not a picture Zenith reads (JPEG, PNG, BMP, IFF ILBM, GIF)", -EINVAL);
    char prog[32], a[8][12], *av[18];
    int n = 0;
    snprintf(prog, sizeof prog, "/lib/img/%s", k);
    av[n++] = prog;
    av[n++] = how == IMGL_EXACT ? "-z" : "-s";
    snprintf(a[0], 12, "%d", w);
    snprintf(a[1], 12, "%d", h);
    av[n++] = a[0];
    av[n++] = a[1];
    if (how == IMGL_FIT && qk)
        av[n++] = "-q";
    if (how == IMGL_FIT && mp >= 16) {
        av[n++] = "-m";
        snprintf(a[6], 12, "%u", mp);
        av[n++] = a[6];
    }
    if (cw > 0) {
        av[n++] = "-c";
        snprintf(a[2], 12, "%d", cx);
        snprintf(a[3], 12, "%d", cy);
        snprintf(a[4], 12, "%d", cw);
        snprintf(a[5], 12, "%d", ch);
        for (int i = 2; i < 6; i++)
            av[n++] = a[i];
    }
    av[n++] = "--";
    av[n++] = (char *)path;
    av[n] = 0;
    int fd[2];
    if (sys_pipe(fd) < 0)
        return fail(l, zwhy("no pipe"), -zerrno);
    int io[3] = { -1, fd[1], 2 };
    int pid = sys_spawn(prog, av, io);
    sys_close(fd[1]);
    if (pid < 0) {
        sys_close(fd[0]);
        char m[64];
        snprintf(m, sizeof m, "%s: %s", prog, zstrerror(pid) ? zstrerror(pid) : "cannot be started");
        return fail(l, m, pid);
    }
    l->pid = pid;
    l->fd = fd[0];
    l->hneed = 8;
    return 0;
}

/* the bytes b (n) of the stream taken in; -> 0 go on, 1 done, -1 failed */
static int take(struct imgload *l, const u8 *b, u32 n)
{
    while (n) {
        if (l->state == IL_HEAD || l->state == IL_TAIL) {
            u32 k = l->hneed - l->hn < n ? l->hneed - l->hn : n;
            if (l->hn + k > sizeof l->hdr) {        /* (a reason or a header longer than we keep: the rest skipped) */
                u32 keep = l->hn < sizeof l->hdr ? (u32)sizeof l->hdr - l->hn : 0;
                if (keep > k) keep = k;
                memcpy(l->hdr + l->hn, b, keep);
            } else
                memcpy(l->hdr + l->hn, b, k);
            l->hn += k; b += k; n -= k;
            if (l->hn < l->hneed)
                continue;
            if (l->hneed == 8) {                    /* the tag and its length */
                u32 len = be(l->hdr + 4, 4);
                if (!memcmp(l->hdr, "ZIME", 4)) {
                    if (len > 4096) len = 4096;
                    l->hneed = 8 + len;
                    if (!len) goto reason;
                    continue;
                }
                if (l->state == IL_TAIL && !memcmp(l->hdr, "ZIMD", 4)) {
                    l->state = IL_DONE;
                    return 1;
                }
                if (l->state == IL_HEAD && !memcmp(l->hdr, "ZIM1", 4) && len >= ZIM_HDR && len <= 4096) {
                    l->hneed = len;
                    continue;
                }
                return fail(l, "the decoder said something else", -1);
            }
            if (!memcmp(l->hdr, "ZIME", 4)) {
reason:;
                u32 len = l->hn - 8, max = sizeof l->hdr - 8;
                if (len > max) len = max;
                if (len > sizeof l->why - 1) len = sizeof l->why - 1;
                memcpy(l->why, l->hdr + 8, len);
                l->why[len] = 0;
                for (u32 i = 0; i < len; i++)
                    if ((u8)l->why[i] < 32) l->why[i] = ' ';
                l->state = IL_FAIL;
                return -1;
            }
            /* the header: every number checked */
            const u8 *p = l->hdr;
            l->w = (int)be(p + 8, 2); l->h = (int)be(p + 10, 2);
            l->fw = (int)be(p + 12, 2); l->fh = (int)be(p + 14, 2);
            l->aw = (int)be(p + 16, 2); l->ah = (int)be(p + 18, 2);
            l->x0 = (int)be(p + 20, 2); l->y0 = (int)be(p + 22, 2);
            l->dw = (int)be(p + 24, 2); l->dh = (int)be(p + 26, 2);
            l->flags = (int)be(p + 28, 2); l->shrink = (int)be(p + 30, 2);
            memcpy(l->fmt, p + 32, 8);
            l->fmt[8] = 0;
            memcpy(l->mode, p + 40, 47);
            l->mode[47] = 0;
            for (int i = 0; l->fmt[i]; i++) if ((u8)l->fmt[i] < 32 || (u8)l->fmt[i] > 126) l->fmt[i] = '?';
            for (int i = 0; l->mode[i]; i++) if ((u8)l->mode[i] < 32 || (u8)l->mode[i] > 126) l->mode[i] = '?';
            if (l->w < 1 || l->h < 1 || l->w > IMG_MAXOUT || l->h > IMG_MAXOUT || l->dw < 1 || l->dh < 1 ||
                l->dw > IMG_MAXOUT || l->dh > IMG_MAXOUT || l->x0 + l->w > l->dw || l->y0 + l->h > l->dh)
                return fail(l, "the decoder gave a size out of range", -1);
            /* and the size asked for: a client allocates by it (a decoder is a program like any other) */
            int bad;
            if (l->rq[5] > 0)
                bad = l->x0 != l->rq[3] || l->y0 != l->rq[4] || l->w != l->rq[5] || l->h != l->rq[6];
            else
                bad = l->x0 || l->y0 || l->w != l->dw || l->h != l->dh;
            if (l->rq[0] == IMGL_EXACT)
                bad |= l->dw != l->rq[1] || l->dh != l->rq[2];
            else if (l->quick)          /* (a JPEG's own scaled size: less than half as large again) */
                bad |= l->dw * 2 > l->rq[1] * 3 + 2 || l->dh * 2 > l->rq[2] * 3 + 2;
            else
                bad |= l->dw > l->rq[1] || l->dh > l->rq[2];
            if (l->maxpx >= 16)
                bad |= (u32)l->dw * (u32)l->dh > l->maxpx;
            if (bad)
                return fail(l, "the decoder gave another size than asked", -1);
            l->rowbuf = malloc((u32)l->w * 4);
            if (!l->rowbuf)
                return fail(l, zwhy("no memory"), -1);
            l->state = IL_ROWS;
            l->hn = 0;
            if (l->head)
                l->head(l);
            continue;
        }
        if (l->state == IL_ROWS) {
            u32 rb = (u32)l->w * 4, k = rb - l->rowpos < n ? rb - l->rowpos : n;
            memcpy(l->rowbuf + l->rowpos, b, k);
            l->rowpos += k; b += k; n -= k;
            if (l->rowpos == rb) {
                if (l->row)
                    l->row(l, l->y, l->rowbuf);
                l->rowpos = 0;
                if (++l->y == l->h) {
                    l->state = IL_TAIL;
                    l->hn = 0;
                    l->hneed = 8;
                }
            }
            continue;
        }
        return l->state == IL_DONE ? 1 : -1;
    }
    return 0;
}

static int ended(struct imgload *l)
{
    if (l->pid > 0 && l->state != IL_DONE)
        sys_killsig(l->pid, SIGTERM);   /* (refused or cut: it may be decoding on without writing) */
    sys_close(l->fd);
    l->fd = -1;
    if (l->pid > 0)
        sys_wait(l->pid);
    l->pid = -1;
    if (l->state == IL_DONE)
        return 1;
    if (l->state != IL_FAIL) {
        snprintf(l->why, sizeof l->why, "%s", l->state == IL_HEAD ? "the decoder ended without a word" :
                                                "the decoder ended early");
        l->state = IL_FAIL;
    }
    return -1;
}

int imgl_step(struct imgload *l)
{
    if (l->state == IL_DONE)
        return 1;
    if (l->fd < 0)
        return -1;
    static u8 b[4096];
    for (int loops = 0; loops < 64; loops++) {
        struct pollfd p = { l->fd, POLLIN, 0 };
        if (sys_evwait(&p, 1, 0) <= 0)
            return 0;
        int n = sys_read(l->fd, b, sizeof b);
        if (n <= 0)
            return ended(l);
        int r = take(l, b, (u32)n);
        if (r)
            return ended(l) > 0 ? 1 : -1;
    }
    return 0;
}

int imgl_wait(struct imgload *l)
{
    static u8 b[4096];
    while (l->fd >= 0) {
        int n = sys_read(l->fd, b, sizeof b);
        if (n <= 0)
            return ended(l);
        int r = take(l, b, (u32)n);
        if (r)
            return ended(l) > 0 ? 1 : -1;
    }
    return l->state == IL_DONE ? 1 : -1;
}

void imgl_stop(struct imgload *l)
{
    if (l->pid > 0) {
        sys_killsig(l->pid, SIGTERM);
        sys_close(l->fd);
        l->fd = -1;
        sys_wait(l->pid);
        l->pid = -1;
    }
    if (l->fd >= 0)
        sys_close(l->fd);
    l->fd = -1;
    free(l->rowbuf);
    l->rowbuf = 0;
}
