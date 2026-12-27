/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write's window on the PC, without a display (tools/write-host-test.sh; DESIGN D127, docs/d127-office.md 21):
 * display/office/write.c and wextra.c built as they are, the kit and the display library stood in for by this file.
 * Every drawing order is checked to lie inside what was asked to be drawn; the parts (PDF, .docx and .odt, spelling)
 * are linked in and "loaded" by name. Commands on stdin, one a line; `fuzz SEED N` presses keys at random. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "wdoc.h"
#include "wview.h"
#include "wfile.h"
#include "wprint.h"
#include "wspell.h"
#include "../display/zt/zt.h"
#include "../display/keys.h"
#include "../display/lib/zpart.h"
#include "../display/imgload.h"

/* the allocations of everything built here (tools/write-host-build.sh): with `nomem N` each fails once in N times */
#undef malloc
#undef calloc
#undef realloc
extern void *malloc(size_t n);
extern void *calloc(size_t a, size_t b);
extern void *realloc(void *p, size_t n);
static unsigned fail_one_in, fail_rs = 12345, fail_count;
static int fail_now(void) { if (!fail_one_in) return 0; fail_rs = fail_rs * 1103515245u + 12345u; if ((fail_rs >> 8) % fail_one_in) return 0; fail_count++; return 1; }
void *t_malloc(size_t n);
void *t_calloc(size_t a, size_t b);
void *t_realloc(void *p, size_t n);
void *t_malloc(size_t n) { return fail_now() ? 0 : malloc(n); }
void *t_calloc(size_t a, size_t b) { return fail_now() ? 0 : calloc(a, b); }
void *t_realloc(void *p, size_t n) { return fail_now() ? 0 : realloc(p, n); }

/* ---- what write.c gives the test (WRITE_HOST) ---- */
int write_main(int argc, char **argv);
void wv_test_act(int a);
void wv_test_type(const char *t, int n);
int wv_test_action(const char *name);
const char *wv_test_name(int a);
int wv_test_answer(const char *t);
struct zt_w *wv_test_view(void);
struct zt_w *wv_test_ruler(void);
void wv_test_open(const char *p);
void wv_test_quit(void);
int wv_test_changed(void);

/* ---- the kit ---- */
struct zt_theme zt_th;
struct zt_look zt_lk;
struct dpyfont zt_font[ZF_N];
struct dpycaps zt_caps;
int zt_rgb = 1;
unsigned short dpy_w = 800, dpy_h = 600, dpy_depth = 24, dpy_scale = 2;
int (*zt_event_hook)(struct dpyev *e);
void (*zt_theme_hook)(void);
static struct zt_win W;
static char *clip_text_;
static int stepping;
static struct zt_w *bar, *docv, *rulerw;
static int fails, orders, outside;
static int clip[4];                     /* what is being drawn: orders must meet it (x0, y0, x1, y1; x1 0: nothing is) */
static unsigned rs = 1;
static unsigned rn(unsigned n) { rs = rs * 1103515245u + 12345u; return (rs >> 8) % (n ? n : 1); }
static void bad(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("FAIL ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    fails++;
}
static void order(int x, int y, int w, int h)
{
    orders++;
    if (!clip[2]) { outside++; if (outside < 4) bad("drawn while nothing was asked to be drawn (%d %d %d %d)", x, y, w, h); return; }
    if (w < 0 || h < 0 || w > 20000 || h > 20000 || x < -20000 || y < -20000 || x > 20000 || y > 20000) bad("a drawing order of no sense: %d %d %d %d", x, y, w, h);
}
static struct zt_w *made[64];
static int nmade;
struct zt_w *zt_new(int kind, const char *text) { struct zt_w *w = calloc(1, sizeof *w); w->kind = (unsigned char)kind; w->text = text; w->win = &W; if (nmade < 64) made[nmade++] = w; return w; }
struct zt_w *zt_add(struct zt_w *box, struct zt_w *w) { w->parent = box; return w; }
struct zt_w *zt_vbox(void) { return zt_new(ZW_VBOX, 0); }
struct zt_w *zt_hbox(void) { return zt_new(ZW_HBOX, 0); }
struct zt_w *zt_label(const char *t) { return zt_new(ZW_LABEL, t); }
struct zt_w *zt_button(const char *t, zt_cb fn) { struct zt_w *w = zt_new(ZW_BUTTON, t); w->fn = fn; return w; }
struct zt_w *zt_field(char *buf, int cap, zt_cb fn) { struct zt_w *w = zt_new(ZW_FIELD, 0); w->buf = buf; w->cap = (unsigned short)cap; w->fn = fn; return w; }
struct zt_w *zt_infobar(void) { bar = zt_new(ZW_INFOBAR, 0); bar->flags |= ZWF_HIDE; return bar; }
struct zt_w *zt_canvas(int cw, int ch, void (*paint)(struct zt_w *, int, int, int, int), int (*input)(struct zt_w *, const struct dpyev *))
{
    struct zt_w *w = zt_new(ZW_CANVAS, 0);
    w->paint = paint; w->input = input; w->sw = (short)cw; w->sh = (short)ch;
    if (!docv) rulerw = w;
    return w;
}
struct zt_w *zt_docview(void (*paint)(struct zt_w *, int, int, int, int), int (*input)(struct zt_w *, const struct dpyev *), zt_cb fn)
{
    docv = zt_new(ZW_CANVAS, 0);
    docv->paint = paint; docv->input = input; docv->fn = fn; docv->xflags |= ZWX_DOC;
    return docv;
}
static int win_w = 730, win_h = 500;
static void lay(void)
{
    int top = 36 + ((rulerw && !(rulerw->flags & ZWF_HIDE)) ? 16 : 0);
    if (rulerw) { rulerw->x = 0; rulerw->y = 36; rulerw->w = (short)win_w; rulerw->h = 16; }
    docv->x = 0; docv->y = (short)top; docv->w = (short)win_w; docv->h = (short)(win_h - top - 16);
}
struct zt_win *zt_window_at(const char *title, struct zt_w *root, int x, int y, int w, int h)
{
    (void)x; (void)y; (void)title;
    W.id = 1; W.root = root; W.w = (short)(w ? w : win_w); W.h = (short)(h ? h : win_h);
    win_w = W.w; win_h = W.h;
    lay();
    return &W;
}
void zt_relayout(struct zt_win *w) { (void)w; lay(); }
int zt_menu(struct zt_win *w, const char *m) { (void)w; (void)m; return 0; }
void zt_accept_drops(struct zt_win *w, void (*fn)(struct zt_win *, const char *)) { (void)w; (void)fn; }
int zt_open(const char *prog)
{
    (void)prog;
    static const unsigned pens[16] = { 0xAAAAAA, 0x000000, 0xFFFFFF, 0x6688BB, 0x666666, 0xDDDDDD, 0xBB3333, 0x33AA55, 0xEEBB22, 0x99BBEE, 0x884499, 0xFF8833, 0x226644, 0x99DDDD, 0x553311, 0x444488 };
    memset(&zt_th, 0, sizeof zt_th);
    zt_th.unit = 4; zt_th.q = 2; zt_th.scrollbar = 12; zt_th.pad = 4; zt_th.gap = 4;
    zt_th.col[ZC_FIELD] = 0xFFFFFF; zt_th.col[ZC_FIELD_TEXT] = 0x1E222A; zt_th.col[ZC_WINDOW] = 0xEEEEEE; zt_th.col[ZC_BORDER] = 0xC9CDD4; zt_th.col[ZC_SELECT] = 0x3366CC;
    zt_th.col[ZC_SELECT_TEXT] = 0xFFFFFF; zt_th.col[ZC_ACCENT] = 0x3366CC; zt_th.col[ZC_DIM] = 0x777777;
    for (int i = 0; i < 16; i++) zt_th.classic[i] = pens[zt_rgb ? i : i & 3];
    for (int i = 0; i < ZF_N; i++) { zt_font[i].height = 13; zt_font[i].baseline = 10; zt_font[i].id = (unsigned short)(2 + i); memset(zt_font[i].adv, 7, 256); }
    zt_caps.flags = zt_rgb ? DPYCAP_RGB | DPYCAP_ALPHA | DPYCAP_FRAC : 0;
    if (!zt_rgb) { dpy_w = 640; dpy_h = 256; dpy_depth = 2; }
    return 0;
}
void zt_end(void) { for (int i = 0; i < nmade; i++) free(made[i]); nmade = 0; free(clip_text_); }
void zt_fill(int win, int x, int y, int w, int h, unsigned rgb) { (void)win; (void)rgb; order(x, y, w, h); }
void zt_text(int win, int f, int x, int y, unsigned fg, int bg, const char *s, int n) { (void)win; (void)f; (void)fg; (void)bg; (void)s; order(x, y, n, 1); }
int zt_textw(int f, const char *s, int n) { (void)f; (void)s; return 7 * n; }
int zt_px(int u) { return u * 4; }
static struct { char text[400]; const char *const *b; int nb; zt_cb fn; } info;
void zt_info(struct zt_w *w, int kind, const char *text, const char *const *buttons, int nbtn, zt_cb fn)
{
    (void)kind;
    info.b = buttons; info.nb = text ? nbtn : 0; info.fn = text ? fn : 0;
    snprintf(info.text, sizeof info.text, "%s", text ? text : "");
    w->flags = (unsigned char)(text ? w->flags & ~ZWF_HIDE : w->flags | ZWF_HIDE);
    if (text && nbtn) W.focus = w;
}
void zt_info_timeout(struct zt_w *w, int t) { (void)w; (void)t; }
void zt_settext(struct zt_w *w, const char *t) { w->text = t; }
/* what is asked to be drawn again: painted at the next step, as the kit does */
static struct { struct zt_w *w; int x, y, ww, hh; } dmg[64];
static int ndmg;
void zt_draw_part(struct zt_w *w, int x, int y, int ww, int hh)
{
    if (ndmg == 64) { dmg[0].w = w; dmg[0].x = w->x; dmg[0].y = w->y; dmg[0].ww = w->w; dmg[0].hh = w->h; ndmg = 1; }
    else { dmg[ndmg].w = w; dmg[ndmg].x = x; dmg[ndmg].y = y; dmg[ndmg].ww = ww; dmg[ndmg].hh = hh; ndmg++; }
    W.dirty = 1;
}
void zt_draw(struct zt_w *w) { if (w->paint) zt_draw_part(w, w->x, w->y, w->w, w->h); }
static void (*chosen_fn)(const char *);
static char choose_next[300] = "-";
struct zt_win *zt_choose(const char *title, const char *dir, const char *name, int save, void (*done)(const char *path))
{
    (void)title; (void)dir; (void)name; (void)save;
    chosen_fn = done;
    return &W;
}
/* ---- the display library ---- */
int dpy_title(int win, const char *t) { (void)win; (void)t; return 0; }
void dpy_clip(int win, int x, int y, int w, int h) { (void)win; (void)x; (void)y; (void)w; (void)h; }
void dpy_xor(int win, int x, int y, int w, int h) { (void)win; order(x, y, w, h); }
void dpy_copy(int win, int sx, int sy, int w, int h, int dx, int dy)
{
    (void)win; (void)dx; (void)dy;
    if (sx < docv->x || sy < docv->y || sx + w > docv->x + docv->w || sy + h > docv->y + docv->h || dy < docv->y || dy + h > docv->y + docv->h || w <= 0 || h <= 0) bad("a copy outside the view: %d %d %d %d to %d %d", sx, sy, w, h, dx, dy);
}
void dpy_rtext(int win, const struct dpyfont *f, int x, int y, unsigned fg, unsigned bg, int attr, const char *s, int n) { (void)win; (void)fg; (void)bg; (void)attr; (void)s; if (!f || !f->height) bad("text in no font"); order(x, y, n, 1); }
void dpy_textf(int win, const struct dpyfont *f, int x, int y, int fg, int bg, int attr, const char *s, int n) { (void)win; (void)attr; (void)s; if (!f || fg == bg) bad("text in the pen of its ground"); order(x, y, n, 1); }
void dpy_rimage(int win, int id, int sx, int sy, int w, int h, int dx, int dy, int alpha) { (void)win; (void)id; (void)sx; (void)sy; (void)alpha; order(dx, dy, w, h); }
int dpy_image_argb(int w, int h, const unsigned *argb) { (void)w; (void)h; (void)argb; return 7; }
int dpy_image_free(int id) { (void)id; return 0; }
int dpy_flush(void) { return 0; }
static char menu_now[DPY_MENUBIG + 1];
int dpy_menu(int win, const char *m, int n)
{
    (void)win;
    if (n > DPY_MENUBIG) { bad("a menu of %d bytes: the server takes %d", n, DPY_MENUBIG); return -EINVAL; }
    memcpy(menu_now, m, (size_t)n);
    menu_now[n] = 0;
    return 0;
}
static int fonts_held;
int dpy_fontload(const char *name, int size, int flags, struct dpyfont *f)
{
    (void)name; (void)flags;
    if (fonts_held >= 5) return -ENOSPC;            /* (a client holds 12, the kit 7) */
    if (size < 4 || size > 64) return -EINVAL;
    fonts_held++;
    memset(f, 0, sizeof *f);
    f->id = (unsigned short)(20 + fonts_held); f->height = (unsigned short)size; f->baseline = (unsigned short)(size * 3 / 4);
    memset(f->adv, size / 2, 256);
    return f->id;
}
int dpy_fontfree(int id) { (void)id; if (fonts_held <= 0) bad("a font given back that was not held"); fonts_held--; return 0; }
int zt_font_held(int id) { return id < 20; }
int dpy_rtextw(int font, const char *s, int n) { (void)font; (void)s; return 6 * n; }
int dpy_textw(const struct dpyfont *f, const char *s, int n) { (void)f; (void)s; return 6 * n; }
static unsigned clip_n, clip_serial;
#define clip_text clip_text_
int dpy_clip_set(const char *type, const void *data, unsigned n) { (void)type; free(clip_text); clip_text = malloc(n + 1); memcpy(clip_text, data, n); clip_n = n; return (int)++clip_serial; }
int dpy_clip_get(char *type16, void *buf, unsigned room, unsigned *len) { strcpy(type16, CLIP_TEXT); unsigned k = clip_n < room ? clip_n : room; memcpy(buf, clip_text, k); *len = clip_n; return (int)k; }
int dpy_call(int type, unsigned a0, unsigned a1, unsigned a2, unsigned a3)
{
    (void)a0; (void)a2; (void)a3; (void)a1; (void)type;
    return -ENODEV;                     /* (the pointer a real program hands over does not fit a PC's int: as the chipset's server, no clipboard) */
}
/* ---- the tools' frame, the keys, the clock, the parts, the pictures ---- */
void zx_kit_app(const char *prog, void (*setting)(const char *key, const char *value), int *w, int *h) { (void)prog; (void)w; (void)h; if (getenv("WV_SPELL") && *getenv("WV_SPELL")) setting("spelling", "yes"); if (getenv("WV_SAVE")) setting("autosave", getenv("WV_SAVE")); }
void zx_setting_set(const char *key, const char *value) { (void)key; (void)value; }
void zx_size_save(const char *prog, int w, int h) { (void)prog; (void)w; (void)h; }
int keys_load(struct keyset *ks, const char *def, unsigned deflen, const char *prog) { (void)ks; (void)def; (void)deflen; (void)prog; return 0; }
int keys_prefix(const struct keyset *ks, int k) { (void)ks; (void)k; return 0; }
const struct kbind *keys_find(const struct keyset *ks, int k1, int k2) { (void)ks; (void)k1; (void)k2; return 0; }
int keys_code(const struct dpyev *e) { (void)e; return 0; }
u32 wv_later;
u32 zlocal(u32 t) { return t; }         /* (the library's local time) */
const unsigned long wpdfimp_n, wpdfimp_hash, wfilesimp_n, wfilesimp_hash, spellimp_n, spellimp_hash;
char *const wpdfimp_tab[1], *const wfilesimp_tab[1], *const spellimp_tab[1];
wpdf_fn office_wpdf_start(void);
wfile_fn office_wfiles_start(void);
const struct spellapi *office_spell_start(void);
static int parts_loaded;
void *zpart_load(const char *path, const struct zpart_imports *imp, const char **why)
{
    (void)imp;
    *why = "is not there";
    parts_loaded++;
    if (strstr(path, "wpdf")) return (void *)office_wpdf_start;
    if (strstr(path, "wfiles")) return (void *)office_wfiles_start;
    if (strstr(path, "spell")) return (void *)office_spell_start;
    parts_loaded--;
    return 0;
}
void zpart_unload(void *entry) { (void)entry; parts_loaded--; }
/* a picture's decoder: a grey slope of the size asked for */
int imgl_start(struct imgload *l, const char *path, int how, int w, int h, int cx, int cy, int cw, int ch)
{
    (void)path; (void)how; (void)cx; (void)cy; (void)cw; (void)ch;
    if (w <= 0 || h <= 0 || w > 4000 || h > 4000) return -EINVAL;
    l->w = w; l->h = h;
    return 0;
}
int imgl_wait(struct imgload *l)
{
    unsigned char *row = malloc((size_t)l->w * 4);
    if (l->head) l->head(l);
    for (int y = 0; y < l->h; y++) { for (int x = 0; x < l->w; x++) { row[4 * x] = 255; row[4 * x + 1] = row[4 * x + 2] = row[4 * x + 3] = (unsigned char)(x + y); } if (l->row) l->row(l, y, row); }
    free(row);
    l->y = l->h;
    return 1;
}
void imgl_stop(struct imgload *l) { (void)l; }

/* ---- the run ---- */
static int step1(void);
static char line[1 << 16];
static int fuzz_left, quit_asked;
static const char *dir;
static void paint_all(void)
{
    for (int i = 0; i < ndmg; i++) {
        struct zt_w *w = dmg[i].w;
        int x = dmg[i].x, y = dmg[i].y, x1 = x + dmg[i].ww, y1 = y + dmg[i].hh, wx1 = w->x + w->w - (w->xflags & ZWX_DOC ? zt_th.scrollbar : 0);
        if (x < w->x) x = w->x;
        if (y < w->y) y = w->y;
        if (x1 > wx1) x1 = wx1;
        if (y1 > w->y + w->h) y1 = w->y + w->h;
        if (x1 <= x || y1 <= y || (w->flags & ZWF_HIDE)) continue;
        clip[0] = x; clip[1] = y; clip[2] = x1; clip[3] = y1;
        w->paint(w, x, y, x1 - x, y1 - y);
        clip[2] = 0;
    }
    ndmg = 0;
    W.dirty = 0;
}
static void state(void)
{
    const struct wpara *p = D->p[cur.p];
    printf("at %d %d of %d paragraphs, %d pages%s, %s%s, top %d of %d, \"%.*s\"\n", cur.p, cur.o, D->np, D->npg, wd_cmp(cur, anc) ? ", chosen" : "", D->st[p->ps].name,
           p->tb ? " in a cell" : "", docv->top, docv->count, p->n > 60 ? 60 : p->n, p->t);
}
static void click(int x, int y, int dbl, int shift)
{
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.type = EV_BUTTON; e.code = 1; e.win = 1; e.x = (short)x; e.y = (short)y; e.arg = (unsigned short)(dbl ? 2 : 1); e.qual = (unsigned short)(shift ? GQ_LSHIFT : 0);
    docv->input(docv, &e);
}
static void drag_to(int x, int y)
{
    struct dpyev e;
    memset(&e, 0, sizeof e);
    e.type = EV_MOTION; e.win = 1; e.x = (short)x; e.y = (short)y; e.qual = GQ_LBUTTON;
    docv->input(docv, &e);
    e.type = EV_BUTTON; e.code = 0x81;
    docv->input(docv, &e);
}
static void press(int n)
{
    zt_cb fn = info.fn;
    if (!fn || n >= info.nb) return;
    info.fn = 0; info.nb = 0;
    bar->value = n;
    fn(bar);
}
static void one_random(void)
{
    static const char *const words[] = { "the ", "lake ", "Thiss ", "räksmörgås ", "a", "b", ". ", "x-y ", "\t", "1234 ", "W", "sjukhus ", "å" };
    static const char *const files[] = { "v.zwrite", "v.docx", "v.odt", "v.md", "v.txt", "v.pdf", "pic.png", "-" };
    unsigned r = rn(100);
    const char *f = files[rn(8)];
    if (f[0] == '-') strcpy(choose_next, "-"); else snprintf(choose_next, sizeof choose_next, "%s/%s", dir, f);
    if (info.fn && rn(3)) { press((int)rn((unsigned)info.nb)); return; }
    if (r < 40) { const char *w = words[rn(sizeof words / sizeof *words)]; int k; for (int i = 0; w[i]; i += k) { k = (unsigned char)w[i] < 0x80 ? 1 : (unsigned char)w[i] < 0xE0 ? 2 : 3; wv_test_type(w + i, k); } }
    else if (r < 80) {
        int a = 1 + (int)rn(200);
        const char *n = wv_test_name(a);
        if (!strcmp(n, "none") || !strcmp(n, "close") || (!strcmp(n, "new") && rn(4)) || (!strcmp(n, "open") && rn(3))) return;
        wv_test_act(a);
        if (rn(2)) {
            static const char *const ans[] = { "lake", "3 2", "A4 20 20 25 25", "letter L 10", "left | mid &P | right &N", "14", "2", "Go Mono", "x", "", "12 12", "99999", "A5", "0" };
            wv_test_answer(ans[rn(sizeof ans / sizeof *ans)]);
        }
    } else if (r < 90) click(docv->x + (int)rn((unsigned)docv->w), docv->y + (int)rn((unsigned)docv->h), rn(5) == 0, rn(4) == 0);
    else if (r < 95) { click(docv->x + (int)rn((unsigned)docv->w), docv->y + (int)rn((unsigned)docv->h), 0, 0); drag_to(docv->x + (int)rn((unsigned)docv->w), docv->y - 20 + (int)rn((unsigned)docv->h + 40)); }
    else if (r < 97 && rulerw) { struct dpyev e; memset(&e, 0, sizeof e); e.type = EV_BUTTON; e.code = 1; e.x = (short)rn(730); e.y = 40; rulerw->input(rulerw, &e); }
    else if (r < 98) { docv->top = (int)rn((unsigned)(docv->count > docv->h ? docv->count - docv->h : 1)); if (docv->fn) docv->fn(docv); zt_draw(docv); }
    else if (r < 99) { win_w = 300 + (int)rn(600); win_h = 200 + (int)rn(500); W.w = (short)win_w; W.h = (short)win_h; lay(); zt_draw(docv); }
    else wv_test_answer("abc");
}
int zt_step(int ticks)
{
    (void)ticks;
    if (stepping) { paint_all(); return 1; }    /* (called while a file is read or written: the window is drawn, nothing else comes) */
    stepping = 1;
    int r = step1();
    stepping = 0;
    return r;
}
static int step1(void)
{
    paint_all();
    if (chosen_fn) {                    /* a chooser answers at the next step */
        void (*f)(const char *) = chosen_fn;
        chosen_fn = 0;
        f(strcmp(choose_next, "-") ? choose_next : 0);
        return 1;
    }
    int bad_doc = wd_check(D);
    if (bad_doc) { bad("the document is not in order (wdoc.c line %d)", bad_doc); exit(1); }
    if (cur.p < 0 || cur.p >= D->np || cur.o < 0 || cur.o > D->p[cur.p]->n || anc.p < 0 || anc.p >= D->np || anc.o > D->p[anc.p]->n) { bad("the cursor is outside the document"); exit(1); }
    if (docv->top < 0 || (docv->count > docv->h && docv->top > docv->count - docv->h)) bad("the view is scrolled past its end: %d of %d", docv->top, docv->count);
    if (fuzz_left > 0) {
        fuzz_left--;
        one_random();
        if (!fuzz_left) { strcpy(choose_next, "-"); fail_one_in = 0; printf("fuzz done: %d drawing orders, %d outside, %u allocations failed\n", orders, outside, fail_count); }
        return 1;
    }
    if (quit_asked) { wv_test_quit(); return 1; }
    while (fgets(line, sizeof line, stdin)) {
        char *a = line + strcspn(line, " \n"), *arg = *a == ' ' ? a + 1 : a;
        *a = 0;
        arg[strcspn(arg, "\n")] = 0;
        if (!strcmp(line, "act")) { int k = wv_test_action(arg); if (!k) printf("ERR no action %s\n", arg); else wv_test_act(k); }
        else if (!strcmp(line, "type")) {
            for (int i = 0, k; arg[i]; i += k) {
                k = (unsigned char)arg[i] < 0x80 ? 1 : (unsigned char)arg[i] < 0xE0 ? 2 : 3;
                if (arg[i] == '\\' && arg[i + 1] == 'n') { wv_test_act(wv_test_action("newline")); k = 2; }
                else if (arg[i] == '\\' && arg[i + 1] == 't') { wv_test_act(wv_test_action("tab")); k = 2; }
                else wv_test_type(arg + i, k);
            }
        } else if (!strcmp(line, "answer")) { if (!wv_test_answer(arg)) puts("ERR nothing is asked"); }
        else if (!strcmp(line, "button")) press(atoi(arg));
        else if (!strcmp(line, "wait")) wv_later += (u32)atoi(arg);
        else if (!strcmp(line, "die")) { printf("closed 0, %d failures: died\n", fails); fflush(stdout); _exit(fails ? 1 : 0); }     /* (a reset: nothing more is done) */
        else if (!strcmp(line, "gone")) { fflush(stdout); return -1; }      /* (the display went away) */
        else if (!strcmp(line, "choose")) snprintf(choose_next, sizeof choose_next, "%s", arg);
        else if (!strcmp(line, "click")) { int x = 0, y = 0, d = 0; sscanf(arg, "%d %d %d", &x, &y, &d); click(x, y, d, 0); }
        else if (!strcmp(line, "drag")) { int x = 0, y = 0; sscanf(arg, "%d %d", &x, &y); drag_to(x, y); }
        else if (!strcmp(line, "open")) wv_test_open(arg);
        else if (!strcmp(line, "recent") && arg[0]) {      /* File, Recent: its Nth picked, as the server says it */
            struct dpyev e;
            memset(&e, 0, sizeof e);
            e.type = EV_MENU; e.win = 1; e.code = 0; e.arg = (unsigned short)(2 | atoi(arg) << 8);
            if (!zt_event_hook(&e)) bad("a pick in Recent is not taken");
        } else if (!strcmp(line, "recent")) {               /* what the menu shows there */
            const char *p = strstr(menu_now, "\tOpen...\tRecent\x06"), *q = p ? strchr(p + 9, '\t') : 0;
            printf("recent");
            for (p = p ? strchr(p, 6) : 0; p && p < q; p++) if (*p == 6) printf(" "); else if (*p == '/') { const char *z = strpbrk(p + 1, "/\6\t"); if (*z != '/') while (++p < z) putchar(*p); else p = z - 1; if (*z != '/') p--; } else if (*p == '(') { printf("none"); break; }
            puts(q && !strncmp(q, "\tSave\t", 6) ? "" : " ERR");
        }
        else if (!strcmp(line, "state")) { paint_all(); state(); }
        else if (!strcmp(line, "bar")) printf("bar %s%s\n", info.text, info.nb ? " [buttons]" : "");
        else if (!strcmp(line, "status")) { paint_all(); printf("status %s\n", "(the label)"); }
        else if (!strcmp(line, "size")) { sscanf(arg, "%d %d", &win_w, &win_h); W.w = (short)win_w; W.h = (short)win_h; lay(); zt_draw(docv); }
        else if (!strcmp(line, "orders")) { paint_all(); printf("orders %d\n", orders); orders = 0; }
        else if (!strcmp(line, "repaint")) { zt_draw(docv); if (rulerw) zt_draw(rulerw); }
        else if (!strcmp(line, "fuzz")) { unsigned s = 1; int n = 100; sscanf(arg, "%u %d", &s, &n); rs = s * 2654435761u + 1; fuzz_left = n; return 1; }
        else if (!strcmp(line, "parts")) printf("parts %d fonts %d\n", parts_loaded, fonts_held);
        else if (!strcmp(line, "nomem")) { fail_one_in = (unsigned)atoi(arg); if (!fail_one_in) printf("nomem: %u allocations failed\n", fail_count); }
        else if (line[0]) printf("ERR command %s\n", line);
        fflush(stdout);
        return 1;
    }
    quit_asked = 1;
    /* the document let go as the user would: Close, and "Do not save" when it asks */
    wv_test_act(wv_test_action("close"));
    if (info.fn) press(1);
    return 1;
}
int main(int argc, char **argv)
{
    char *av[4] = { "zenith-write", "-v", 0, 0 };
    int ac = 1;
    if (argc < 2) { fprintf(stderr, "usage: wview DIR [pens] [FILE]\n"); return 2; }
    dir = argv[1];
    setenv("HOME", dir, 1);             /* (the keys, the clipboard's side file, the user's words: all in the test's folder) */
    for (int i = 2; i < argc; i++) { if (!strcmp(argv[i], "pens")) zt_rgb = 0; else if (!strcmp(argv[i], "-v")) ac = 2; else { av[ac] = argv[i]; ac++; } }
    int r = write_main(ac, av);
    printf("closed %d, %d failures, parts %d, fonts held %d\n", r, fails, parts_loaded, fonts_held);
    return fails ? 1 : r;
}
