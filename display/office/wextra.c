/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write: pictures, tables and the spelling's side in the window (wview.h; DESIGN D127, docs/d127-office.md
 * 17.4, 17.6). */
#include "libz.h"
#include "../zt/zt.h"
#include "wview.h"
#include "../imgload.h"

int wv_spell_on;
int wv_cell_x(const struct wpara *p) { (void)p; return 0; }
int wv_cell_hit(const struct wpara *p, int xm) { (void)p; (void)xm; return 1; }
void wv_cell_frame(int para, int px, int top, int a, int b) { (void)para; (void)px; (void)top; (void)a; (void)b; }
void wv_spell_marks(int para, const struct wseg *s, int x, int y, int xe) { (void)para; (void)s; (void)x; (void)y; (void)xe; }
void wv_spell_para(int para) { (void)para; }
void wv_spell_typed(int para) { (void)para; }
void wv_picture_chosen(const char *path) { if (path) wv_picture(path); }
void wv_table(int rows, int cols) { (void)rows; (void)cols; }
void wv_row(int d) { (void)d; }
void wv_cell_next(int d) { (void)d; }
void wv_spell_toggle(void) { }
void wv_spell_lang(const char *lang) { (void)lang; }
void wv_spell_next(void) { }
void wv_spell_suggest(void) { }
void wv_spell_add(void) { }
int wv_spell_menu_off(void) { return 0; }

/* ================================================================ pictures */
int wv_pic_size(const unsigned char *d, unsigned n, int *w, int *h)
{
    if (n > 24 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) {
        *w = (int)((unsigned)d[16] << 24 | (unsigned)d[17] << 16 | (unsigned)d[18] << 8 | d[19]);
        *h = (int)((unsigned)d[20] << 24 | (unsigned)d[21] << 16 | (unsigned)d[22] << 8 | d[23]);
        return *w > 0 && *h > 0 && *w <= 30000 && *h <= 30000 ? 0 : -EINVAL;
    }
    if (n > 4 && d[0] == 0xFF && d[1] == 0xD8)
        for (unsigned i = 2; i + 9 < n; ) {
            if (d[i] != 0xFF) return -EINVAL;
            unsigned m = d[i + 1], len = (unsigned)d[i + 2] << 8 | d[i + 3];
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                *h = (int)((unsigned)d[i + 5] << 8 | d[i + 6]);
                *w = (int)((unsigned)d[i + 7] << 8 | d[i + 8]);
                return *w > 0 && *h > 0 ? 0 : -EINVAL;
            }
            if (m == 0xD9 || m == 0xDA || len < 2) break;
            i += 2 + len;
        }
    return -EINVAL;
}
/* the decoder programs read files: the picture's bytes go through one in the user's cache */
struct got { unsigned *px; int w, h; };
static void got_head(struct imgload *l)
{
    struct got *g = l->ctx;
    if (l->w > 0 && l->h > 0 && l->w <= 8192 && l->h <= 8192 && (g->px = malloc((unsigned)l->w * (unsigned)l->h * 4))) { g->w = l->w; g->h = l->h; }
}
static void got_row(struct imgload *l, int y, const unsigned char *p)
{
    struct got *g = l->ctx;
    if (!g->px || y < 0 || y >= g->h) return;
    unsigned *o = g->px + (unsigned)y * (unsigned)g->w;
    for (int x = 0; x < g->w; x++, p += 4) o[x] = (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
static unsigned *decode(const struct wobj *o, int how, int w, int h, unsigned maxpx, int *ow, int *oh)
{
    static struct imgload l;
    struct got g = { 0, 0, 0 };
    char p[300];
    const char *home = getenv("HOME");
    snprintf(p, sizeof p, "%s/.cache", home ? home : "");
    sys_mkdir(p);
    strcat(p, "/zenith-office");
    sys_mkdir(p);
    snprintf(p + strlen(p), 40, "/pic-%d", (int)sys_getpid());
    int fd = sys_open(p, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return 0;
    int r = sys_write(fd, o->data, o->len);
    sys_close(fd);
    memset(&l, 0, sizeof l);
    l.pid = l.fd = -1;
    l.head = got_head;
    l.row = got_row;
    l.ctx = &g;
    l.maxpx = maxpx;
    if (r == (int)o->len && !imgl_start(&l, p, how, w, h, 0, 0, 0, 0)) {
        if (imgl_wait(&l) != 1 && g.px && l.y < g.h / 2) { free(g.px); g.px = 0; }
        imgl_stop(&l);
    }
    sys_unlink(p);
    *ow = g.w;
    *oh = g.h;
    return g.px;
}
unsigned *wv_pic_rgb(const struct wobj *o, int *w, int *h)
{
    /* for paper: 150 pixels an inch of its size there, a million at most; on white */
    unsigned *px = decode(o, IMGL_FIT, o->w * 150 / 1440 + 1, o->h * 150 / 1440 + 1, 1000000, w, h);
    for (int i = 0; px && i < *w * *h; i++) {
        unsigned c = px[i], a = c >> 24, k = 255 - a;
        px[i] = a == 255 ? c & 0xFFFFFF : ((c >> 16 & 255) + k) << 16 | ((c >> 8 & 255) + k) << 8 | ((c & 255) + k);    /* (premultiplied) */
    }
    return px;
}
struct shown { int id, want, w, h; };    /* the picture at the size it was last asked in (id 0: it cannot be shown) */
void wv_obj_forget(void)
{
    for (int i = 0; D && i < D->nobj; i++) {
        struct shown *s = D->obj[i].cache;
        if (s) { if (s->id > 0) dpy_image_free(s->id); free(s); D->obj[i].cache = 0; }
    }
}
void wv_obj_draw(unsigned n, int x, int y, int w, int h)
{
    int id = win->id;
    if (n < 1 || n > (unsigned)D->nobj || w < 2 || h < 2) return;
    struct wobj *o = &D->obj[n - 1];
    struct shown *s = o->cache;
    if (zt_rgb && (zt_caps.flags & DPYCAP_ALPHA)) {
        if (!s) s = o->cache = calloc(1, sizeof *s);
        if (s && s->want != w) {        /* made for this zoom once */
            int pw = 0, ph = 0;
            if (s->id > 0) dpy_image_free(s->id);
            s->id = 0;
            s->want = w;
            unsigned *px = decode(o, IMGL_EXACT, w, h, 0, &pw, &ph);
            if (px) { int k = dpy_image_argb(pw, ph, px); s->id = k > 0 ? k : 0; s->w = pw; s->h = ph; }
            free(px);
            wv_say("picture %u: %d x %d pixels for the screen%s", n, pw, ph, s->id > 0 ? "" : " (not shown)");
        }
        if (s && s->id > 0) { dpy_rimage(id, s->id, 0, 0, w < s->w ? w : s->w, h < s->h ? h : s->h, x, y, 255); return; }
    }
    /* pens, or a picture that cannot be read: its frame */
    unsigned c = zt_th.col[ZC_BORDER];
    zt_fill(id, x, y, w, 1, c); zt_fill(id, x, y + h - 1, w, 1, c); zt_fill(id, x, y, 1, h, c); zt_fill(id, x + w - 1, y, 1, h, c);
    if (w > zt_textw(ZF_SMALL, "Picture", 7) + 8 && h > zt_font[ZF_SMALL].height + 4) zt_text(id, ZF_SMALL, x + 4, y + 2, zt_th.col[ZC_DIM], -1, "Picture", 7);
}
void wv_picture(const char *path)
{
    unsigned n;
    int pw, ph;
    unsigned char *d = (unsigned char *)zslurp(path, 8u << 20, &n);
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    if (!d) { wv_info(ZTI_ERROR, 0, "%s: %s", b, zwhy("not opened")); return; }
    if (wv_pic_size(d, n, &pw, &ph)) { free(d); wv_info(ZTI_ERROR, 0, "%s is not a PNG or JPEG picture", b); return; }
    /* 96 pixels an inch, and no wider than the text */
    int w = pw * 15, h = ph * 15, most = L.textw;
    if (w > most) { h = (int)((long long)h * most / w); w = most; }
    if (h > 60000) { w = (int)((long long)w * 60000 / h); h = 60000; }
    int k = wd_obj(D, 1, w < 20 ? 20 : w, h < 20 ? 20 : h, d, n);
    free(d);
    if (k < 0) { wv_info(ZTI_ERROR, 0, "%s: not enough memory", b); return; }
    struct wcs c = { 0, WC_OBJ, 22, (unsigned)k, 0 };
    int cs = wd_cs(D, &c);
    if (cs < 0) return;
    struct wrun r = { 0, (u16)cs };
    struct wfpara fp = { (char *)"\xEF\xBF\xBC", &r, 3, 1, 0, 0, 0, 0, 0 };
    struct wfrag f = { 1, &fp };
    struct wpos a = cur, e;
    wd_begin(D);
    if (wd_edit(D, cur, anc, &f, &e) < 0) { wv_info(ZTI_ERROR, 0, "%s: not enough memory", b); return; }
    wv_redraw(a.p < anc.p ? a.p : anc.p);
    wv_go(e, e);
    wv_say("picture %s: %d x %d pixels, %d x %d twips", b, pw, ph, w, h);
}
