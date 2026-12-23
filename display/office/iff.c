/* SPDX-License-Identifier: GPL-2.0-only */
/* IFF chunks written and read (iff.h). */
#include "iff.h"

static int room(struct iffw *w, unsigned n)
{
    if (w->err) return 0;
    if (w->cap - w->n < n) {
        unsigned c = w->cap + w->cap / 2 + n + 256;
        u8 *p = c > w->cap ? realloc(w->p, c) : 0;
        if (!p) { w->err = -ENOMEM; return 0; }
        w->p = p;
        w->cap = c;
    }
    return 1;
}
void iw_put(struct iffw *w, const void *p, unsigned n) { if (room(w, n)) { memcpy(w->p + w->n, p, n); w->n += n; } }
void iw_8(struct iffw *w, unsigned v) { if (room(w, 1)) w->p[w->n++] = (u8)v; }
void iw_16(struct iffw *w, unsigned v) { u8 b[2] = { (u8)(v >> 8), (u8)v }; iw_put(w, b, 2); }
void iw_32(struct iffw *w, unsigned v) { u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v }; iw_put(w, b, 4); }
static void len_at(struct iffw *w, unsigned at, unsigned v)
{
    if (!w->err) for (int i = 0; i < 4; i++) w->p[at + (unsigned)i] = (u8)(v >> (24 - 8 * i));
}
void iw_begin(struct iffw *w, unsigned kind)
{
    memset(w, 0, sizeof *w);
    iw_32(w, IFF_ID('F', 'O', 'R', 'M'));
    iw_32(w, 0);
    iw_32(w, kind);
}
static void close_chunk(struct iffw *w)
{
    if (!w->at) return;
    len_at(w, w->at, w->n - w->at - 4);
    if (w->n & 1) iw_8(w, 0);
    w->at = 0;
}
void iw_chunk(struct iffw *w, unsigned id)
{
    close_chunk(w);
    iw_32(w, id);
    w->at = w->n;
    iw_32(w, 0);
}
int iw_end(struct iffw *w)
{
    close_chunk(w);
    len_at(w, 4, w->n - 8);
    if (w->err || w->n > 0x7FFFFFFFu) { free(w->p); w->p = 0; return -ENOMEM; }
    return (int)w->n;
}

const u8 *ir_get(struct iffr *r, unsigned n)
{
    if ((unsigned)(r->end - r->p) < n) { r->err = 1; r->p = r->end; return 0; }
    const u8 *p = r->p;
    r->p += n;
    return p;
}
unsigned ir_8(struct iffr *r) { const u8 *p = ir_get(r, 1); return p ? p[0] : 0; }
unsigned ir_16(struct iffr *r) { const u8 *p = ir_get(r, 2); return p ? (unsigned)p[0] << 8 | p[1] : 0; }
unsigned ir_32(struct iffr *r)
{
    const u8 *p = ir_get(r, 4);
    return p ? (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3] : 0;
}
int ir_begin(struct iffr *r, const u8 *p, unsigned n, unsigned kind)
{
    r->p = p;
    r->end = p + n;
    r->err = 0;
    unsigned id = ir_32(r), len = ir_32(r), k = ir_32(r);
    if (r->err || id != IFF_ID('F', 'O', 'R', 'M') || k != kind || len < 4) return -EINVAL;
    if (len - 4 < (unsigned)(r->end - r->p)) r->end = r->p + (len - 4);
    else if (len - 4 > (unsigned)(r->end - r->p)) r->err = 1;           /* cut short: what is there is read */
    return 0;
}
unsigned ir_next(struct iffr *r, struct iffr *c)
{
    if (r->end - r->p < 8) { if (r->end != r->p) r->err = 1; return 0; }
    unsigned id = ir_32(r), n = ir_32(r), left = (unsigned)(r->end - r->p);
    if (n > left) { r->err = 1; n = left; }
    c->p = r->p;
    c->end = r->p + n;
    c->err = 0;
    r->p += n + (n < left ? n & 1 : 0);
    return id ? id : 1;
}
int iff_save(const char *path, const void *p, unsigned n)
{
    char *t = malloc(strlen(path) + 5);
    if (!t) return -ENOMEM;
    strcpy(t, path);
    strcat(t, ".new");
    int fd = sys_open(t, O_WRONLY | O_CREAT | O_TRUNC), r = 0;
    if (fd < 0) { r = fd; goto out; }
    for (unsigned k = 0; k < n && r >= 0; ) {
        r = sys_write(fd, (const u8 *)p + k, n - k > 32768 ? 32768 : n - k);
        if (r == 0) r = -ENOSPC;
        if (r > 0) k += (unsigned)r;
    }
    int c = sys_close(fd);
    if (r >= 0 && c < 0) r = c;
    if (r >= 0) r = sys_rename(t, path);
    if (r < 0) sys_unlink(t);
out:
    free(t);
    return r < 0 ? r : 0;
}
