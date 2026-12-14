/* SPDX-License-Identifier: GPL-2.0-only */
/* Pictures through the decoder programs (DESIGN D70 stage 10, docs/d70-zenith.md 26; display/lib/imgload.c): the
 * file's format by its first bytes, /lib/img/NAME started for it, its ZIM1 stream (display/img/img.h) read as it
 * comes, row by row, without waiting (a window keeps answering while a big picture decodes), or all at once. */
#pragma once

#define IMGL_FIT   0                    /* made smaller to fit W x H (never larger) */
#define IMGL_EXACT 1                    /* made exactly W x H */

struct imgload {
    int pid, fd;                        /* the decoder and its output; -1 none */
    int state;                          /* IL_* (imgload.c) */
    unsigned char hdr[96];
    unsigned hn, hneed;
    int w, h;                           /* the rows given: w x h, at x0, y0 of a picture of dw x dh */
    int fw, fh, aw, ah, x0, y0, dw, dh, flags, shrink;
    char fmt[9], mode[48];
    char why[96];                       /* the reason (nothing, or the rows given were cut short) */
    int y;                              /* rows complete */
    unsigned rowpos;
    unsigned char *rowbuf;              /* one row, w * 4 bytes A R G B premultiplied */
    void (*head)(struct imgload *l);    /* the header read: w, h ... known (may be 0) */
    void (*row)(struct imgload *l, int y, const unsigned char *argb);
    void *ctx;
    unsigned maxpx;                     /* IMGL_FIT: also at most this many pixels (0: no limit; kept by imgl_start) */
    int quick;                          /* IMGL_FIT: a JPEG at its scaled decode's size (-q; kept by imgl_start) */
    int rq[7];                          /* what was asked (how, w, h, cx, cy, cw, ch): the header must agree */
};
/* the decoder for path started: how (IMGL_FIT or IMGL_EXACT) w x h, and of that only the part cx, cy, cw x ch (cw 0:
 * all) -> 0, or -errno and why set ("not a picture Zenith reads", the decoder missing ...) */
int imgl_start(struct imgload *l, const char *path, int how, int w, int h, int cx, int cy, int cw, int ch);
/* what has come, without waiting -> 0 more to come, 1 complete, -1 a reason (why; rows given before it stay) */
int imgl_step(struct imgload *l);
/* all of it, waiting -> as imgl_step's end */
int imgl_wait(struct imgload *l);
/* the decoder stopped (if still running) and everything given back */
void imgl_stop(struct imgload *l);
/* its kind by the first bytes of the file ("jpeg", "png", "bmp", "ilbm", "gif") or 0 */
const char *imgl_kind(const char *path);
