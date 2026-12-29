/* SPDX-License-Identifier: GPL-2.0-only */
/* libzt's table, segments, inline bar and canvas (DESIGN D72, docs/d72-zenith-kit.md 4): the pieces Zenith's small
 * tools drew themselves (display/ztools/zx.c), as kit widgets. Drawn with D70 29's model: a change draws the widget's
 * own rectangle (a row, a header, a piece), clipped, in the pass's one batch; rows outside the rectangle being drawn
 * are skipped; a scroll copies the rows that stay (zt__scroll). zt.c calls in here for the kinds ZW_TABLE and on. */
#include "libz.h"
#include "ztint.h"
#include "../keys.h"

#define T zt_th
static int drag_dy;                     /* a table's thumb: the press's place in it */
static int drag_dx;                     /* (D112: a row pressed for a drag out: the press's x; y in drag_dy) */

static unsigned mix(unsigned a, unsigned b, int t)      /* a to b by t/256 */
{
    unsigned r = 0;
    for (int s = 0; s < 24; s += 8) {
        int x = (int)(a >> s & 255), y = (int)(b >> s & 255);
        r |= (unsigned)(x + (y - x) * t / 256) << s;
    }
    return r;
}
unsigned zt__stripe(void) { return mix(T.col[ZC_FIELD], T.col[ZC_FIELD_TEXT], 14); }   /* (D112: list-stripes' shade) */

/* ---- the table ---- */
static int head_h(void) { return T.row; }
static int trows(const struct zt_w *w) { int r = (w->h - 2 - head_h()) / T.row; return r < 1 ? 1 : r; }
static int tbar(const struct zt_w *w, int *bx, int *ty, int *th)      /* the scroll bar (0: none needed) */
{
    int rows = trows(w), sb = T.scrollbar;
    if (w->count <= rows)
        return 0;
    *bx = w->x + w->w - sb - 1;
    int y0 = w->y + 1 + head_h(), track = w->h - 2 - head_h() - 2 * zt__arw(), len = track * rows / w->count;
    if (len < 2 * T.unit + 4) len = 2 * T.unit + 4;
    int range = w->count - rows;
    *th = len;
    *ty = y0 + (track - len) * (w->top > range ? range : w->top) / range;
    return 1;
}
static int tright(const struct zt_w *w)  /* the rows' right edge (left of the scroll bar) */
{
    int bx, ty, th;
    return tbar(w, &bx, &ty, &th) ? bx : w->x + w->w - 1;
}
/* the columns' widths in pixels: the program's in units, the ones of 0 sharing what is left (at least 8 units) */
static void widths(struct zt_w *w)
{
    if (w->cw)
        return;
    if (!(w->cw = calloc(w->ncol ? w->ncol : 1, sizeof *w->cw)))
        return;
    int room = (w->w > 0 ? w->w : 60 * T.unit) - 2 - T.scrollbar, fixed = 0, flex = 0;
    for (int i = 0; i < w->ncol; i++) {
        if (w->cols[i].w) fixed += w->cols[i].w * T.unit;
        else flex++;
    }
    int each = flex ? (room - fixed) / flex : 0;
    if (each < 8 * T.unit) each = 8 * T.unit;
    for (int i = 0; i < w->ncol; i++)
        w->cw[i] = (short)(w->cols[i].w ? w->cols[i].w * T.unit : each);
}
static int col_x(const struct zt_w *w, int c)
{
    int x = w->x + 1;
    for (int i = 0; i < c && w->cw; i++)
        x += w->cw[i];
    return x;
}
static void arrow(int id, int x, int y, int down, unsigned c)   /* the sort order: a small triangle */
{
    int n = T.unit < 3 ? 3 : T.unit;
    for (int i = 0; i < n; i++) {
        int len = 2 * (down ? n - i : i + 1) - 1;
        zt_fill(id, x + n - (len + 1) / 2, y + i, len, 1, c);
    }
}
static void table_row(struct zt_w *w, int i, int id, int right)
{
    int k = w->top + i, ry = w->y + 1 + head_h() + i * T.row, ix = w->x + 1;
    if (k >= w->count || !zt__seen(ry, T.row))
        return;
    int sel = k == w->value || (w->marked && w->marked(w, k)), hov = w->hot && w->down == 2 + i;
    if (zt_lk.stripes && (k & 1) && !sel && !hov)   /* (D112 step 9: list-stripes) */
        zt_fill(id, ix + T.unit / 2, ry, right - ix - T.unit, T.row, zt__stripe());
    if (sel || hov)
        zt_part(id, sel ? ZP_ROWSEL : ZP_ROWHOV, ix + T.unit / 2, ry, right - ix - T.unit, T.row);
    for (int c = 0; c < w->ncol; c++) {
        int cx = col_x(w, c), cwid = c == w->ncol - 1 ? right - cx : w->cw[c];
        if (cwid <= 0 || cx >= right)
            break;
        if (cx + cwid > right) cwid = right - cx;
        int tx = cx + 2 * T.unit;
        if (!c && w->icon) {
            int ip = zt_iconpx(16);
            zt_icon_draw(id, zt_icon(w->icon(w, k), 16), 16, tx, ry + (T.row - ip) / 2);
            tx += ip + 2 * T.unit;
        }
        const char *s = w->cell ? w->cell(w, k, c) : 0;
        if (!s || !*s)
            continue;
        int f = w->font ? w->font(w, k, c) : ZF_UI;
        if (f < 0 || f >= ZF_N) f = ZF_UI;
        int n = (int)strlen(s), tw = zt_textw(f, s, n), room = cx + cwid - T.unit - tx;
        if (w->cols[c].flags & ZTC_RIGHT && tw <= room)
            tx = cx + cwid - 2 * T.unit - tw;
        unsigned fg = sel ? T.col[ZC_SELECT_TEXT] : w->colour && w->colour(w, k, c) ? w->colour(w, k, c) :
                      T.col[ZC_FIELD_TEXT];
        dpy_clip(id, cx, ry, cwid - T.unit, T.row);
        zt_text(id, f, tx, zt__text_y(f, ry, T.row), fg, -1, s, n);
        dpy_clip(id, 0, 0, 0, 0);
    }
}
static void table_draw(struct zt_w *w, int foc)
{
    int id = w->win->id, x = w->x, y = w->y, W = w->w, H = w->h, hh = head_h();
    widths(w);
    if (!w->cw)
        return;
    zt_part(id, ZP_LIST, x, y, W, H);
    if (zt_lk.bg[ZTBG_LIST])            /* (D112 step 8: the lists' picture under the rows) */
        zt_bg_draw(id, ZTBG_LIST, x + 1, y + 1, W - 2, H - 2, x + 1, y + 1, W - 2, H - 2);
    int right = tright(w);
    if (zt__seen(y + 1, hh)) {          /* the header: names, the sort arrow, the lines to drag */
        zt_fill(id, x + 1, y + 1, W - 2, hh, T.col[ZC_GROUP]);
        zt_fill(id, x + 1, y + hh, W - 2, 1, T.col[ZC_BORDER]);
        for (int c = 0; c < w->ncol; c++) {
            int cx = col_x(w, c), cwid = c == w->ncol - 1 ? x + W - 1 - cx : w->cw[c];
            if (cx >= x + W - 1)
                break;
            const char *nm = w->cols[c].name ? w->cols[c].name : "";
            int n = (int)strlen(nm), tw = zt_textw(ZF_BOLD, nm, n), ar = c == w->sortcol && !(w->cols[c].flags & ZTC_NOSORT);
            int tx = w->cols[c].flags & ZTC_RIGHT ? cx + cwid - 2 * T.unit - tw - (ar ? 3 * T.unit : 0) : cx + 2 * T.unit;
            dpy_clip(id, cx, y + 1, cwid - 1, hh - 1);
            zt_text(id, ZF_BOLD, tx, zt__text_y(ZF_BOLD, y + 1, hh - 1), T.col[ZC_DIM], -1, nm, n);
            if (ar)
                arrow(id, tx + tw + T.unit, y + 1 + (hh - T.unit) / 2, w->desc, T.col[ZC_DIM]);
            dpy_clip(id, 0, 0, 0, 0);
            if (c < w->ncol - 1)
                zt_fill(id, cx + cwid - 1, y + 1 + T.unit, 1, hh - 2 * T.unit, T.col[ZC_BORDER]);
        }
    }
    dpy_clip(id, x + 1, y + 1 + hh, W - 2, H - 2 - hh);
    for (int i = 0; i < trows(w); i++)        /* (whole rows only: a cell clips itself) */
        table_row(w, i, id, right);
    dpy_clip(id, 0, 0, 0, 0);
    int bx, ty, th;
    if (tbar(w, &bx, &ty, &th)) {
        zt_part(id, ZP_TRACK, bx, y + 1 + hh, T.scrollbar, H - 2 - hh - 2 * zt__arw());
        zt_part(id, w->hot && w->down == 1 ? ZP_THUMB_H : ZP_THUMB, bx, ty, T.scrollbar, th);
        zt__arrows(id, bx, y + H - 1);
    }
    if (foc)
        zt_part(id, ZP_FOCUS, x, y, W, H);
}
static void table_show(struct zt_w *w)  /* the choice in view */
{
    int rows = trows(w);
    if (w->value >= 0 && w->value < w->top) w->top = w->value;
    if (w->value >= w->top + rows) w->top = w->value - rows + 1;
    if (w->top > w->count - rows) w->top = w->count - rows;
    if (w->top < 0) w->top = 0;
}
/* the choice moved from old (and the view from otop): the two rows, the rows that scrolled in, else all */
static void table_choice(struct zt_w *w, int old, int otop)
{
    if (w->top != otop) {
        if (!zt__scroll(w, w->x + 1, tright(w) - w->x - 1, w->y + 1 + head_h(), T.row, trows(w), otop)) {
            zt_draw(w);
            return;
        }
        int bx, ty, th;
        if (tbar(w, &bx, &ty, &th))
            zt_draw_part(w, bx, w->y + 1 + head_h(), T.scrollbar, w->h - 2 - head_h());
    }
    if (old >= w->top) ztw_drawsub(w, 2 + old - w->top);
    if (w->value >= w->top) ztw_drawsub(w, 2 + w->value - w->top);
}
struct zt_w *zt_table(const struct zt_col *cols, int ncol, int count,
                      const char *(*cell)(struct zt_w *, int, int), zt_cb fn)
{
    struct zt_w *w = zt_new(ZW_TABLE, 0);
    if (w) {
        w->cols = cols;
        w->ncol = (unsigned char)(ncol < 0 ? 0 : ncol > 32 ? 32 : ncol);
        w->count = count;
        w->cell = cell;
        w->fn = fn;
        w->value = -1;
        w->flags = ZWF_FILL | ZWF_GROW;
    }
    return w;
}
void zt_table_widths(const struct zt_w *w, short *out)
{
    for (int i = 0; w && i < w->ncol; i++)
        out[i] = w->cw ? w->cw[i] : 0;
}
void zt_table_setwidths(struct zt_w *w, const short *px)
{
    if (!w || (!w->cw && !(w->cw = calloc(w->ncol ? w->ncol : 1, sizeof *w->cw))))
        return;
    for (int i = 0; i < w->ncol; i++)
        w->cw[i] = (short)(px[i] < 4 * T.unit ? 4 * T.unit : px[i]);
    zt_draw(w);
}

/* ---- segments ---- */
static int seg_w(const struct zt_w *w, int i)
{
    const char *s = w->labels[i];
    int pw = zt_textw(ZF_BOLD, s, (int)strlen(s)) + 6 * T.unit;
    return pw < 12 * T.unit ? 12 * T.unit : pw;
}
static int seg_at(const struct zt_w *w, int x)
{
    int sx = w->x;
    for (int i = 0; i < w->nlab; i++) {
        int pw = seg_w(w, i);
        if (x >= sx && x < sx + pw)
            return i;
        sx += pw;
    }
    return -1;
}
static void seg_draw(struct zt_w *w, int foc)
{
    int id = w->win->id, sx = w->x, off = (w->flags & ZWF_OFF) != 0;
    for (int i = 0; i < w->nlab; i++) {
        int pw = seg_w(w, i), on = i == w->value, hov = w->hot && w->down == 1 + i && !on;
        zt_part(id, off ? ZP_BUTTON_D : on ? ZP_DEF : hov ? ZP_BUTTON_H : ZP_BUTTON, sx, w->y, pw, w->h);
        const char *s = w->labels[i];
        int n = (int)strlen(s);
        zt_text(id, ZF_BOLD, sx + (pw - zt_textw(ZF_BOLD, s, n)) / 2, zt__text_y(ZF_BOLD, w->y, w->h),
                off ? T.col[ZC_DIM] : on ? zt_deftext(ZP_DEF) : T.col[ZC_TEXT], -1, s, n);
        if (on && foc)
            zt_part(id, ZP_FOCUS, sx, w->y, pw, w->h);
        sx += pw;
    }
}
struct zt_w *zt_segment(const char *const *labels, int n, int sel, zt_cb fn)
{
    struct zt_w *w = zt_new(ZW_SEGMENT, 0);
    if (w) {
        w->labels = labels;
        w->nlab = n < 0 ? 0 : n;
        w->value = sel;
        w->fn = fn;
    }
    return w;
}

/* ---- the inline bar ---- */
int zt__ntimed;                         /* bars with a time: ztw_tick walks the windows only then, and zt_step
                                         * wakes for them */
#define ntimed zt__ntimed
static unsigned kind_col(const struct zt_w *w)
{
    static const unsigned char role[4] = { ZC_ACCENT, ZC_OK, ZC_WARN, ZC_DANGER };
    return T.col[role[w->group & 3]];
}
static int btn_w(const char *s) { int b = zt_textw(ZF_BOLD, s, (int)strlen(s)) + 4 * T.pad; return b < 16 * T.unit ? 16 * T.unit : b; }
static int bar_btn(const struct zt_w *w, int i, int *bx)     /* button i's left edge, its width */
{
    int x = w->x + w->w - 2 * T.unit;
    for (int k = w->nlab - 1; k >= i; k--) {
        x -= btn_w(w->labels[k]);
        if (k > i) x -= T.gap;
    }
    *bx = x;
    return btn_w(w->labels[i]);
}
static void bar_draw(struct zt_w *w, unsigned bg, int foc)
{
    int id = w->win->id, x = w->x, y = w->y, W = w->w, H = w->h;
    unsigned c = kind_col(w);
    zt_fill(id, x, y, W, H, mix(bg, c, 40));
    zt_fill(id, x, y, T.unit, H, c);
    int bx = x + W, bh = T.control, by = y + (H - bh) / 2;
    if (w->nlab)
        bar_btn(w, 0, &bx);
    if (w->text) {
        int n = (int)strlen(w->text), room = bx - x - 4 * T.unit, ty = zt__text_y(ZF_UI, y, H);
        dpy_clip(id, x + 3 * T.unit, y, room, H);
        if (zt_textw(ZF_UI, w->text, n) > room) {  /* too long for the bar: what fits, then "..." */
            int ew = zt_textw(ZF_UI, "\xE2\x80\xA6", 3);
            while (n > 0 && zt_textw(ZF_UI, w->text, n) > room - ew) {
                n--;
                while (n > 0 && ((unsigned char)w->text[n] & 0xC0) == 0x80)
                    n--;
            }
            zt_text(id, ZF_UI, x + 3 * T.unit, ty, T.col[ZC_TEXT], -1, w->text, n);
            zt_text(id, ZF_UI, x + 3 * T.unit + zt_textw(ZF_UI, w->text, n), ty, T.col[ZC_TEXT], -1, "\xE2\x80\xA6", 3);
        } else
            zt_text(id, ZF_UI, x + 3 * T.unit, ty, T.col[ZC_TEXT], -1, w->text, n);
        dpy_clip(id, 0, 0, 0, 0);
    }
    for (int i = 0; i < w->nlab; i++) {
        int bw = bar_btn(w, i, &bx), hov = w->hot && w->down == 1 + i;
        zt_part(id, hov && w->min ? ZP_BUTTON_P : hov ? ZP_BUTTON_H : ZP_BUTTON, bx, by, bw, bh);
        const char *s = w->labels[i];
        int n = (int)strlen(s);
        zt_text(id, ZF_BOLD, bx + (bw - zt_textw(ZF_BOLD, s, n)) / 2, zt__text_y(ZF_BOLD, by, bh), T.col[ZC_TEXT], -1,
                s, n);
        if (foc && i == w->cur)         /* (D112: the button the keys would press) */
            zt_part(id, ZP_FOCUS, bx, by, bw, bh);
    }
}
struct zt_w *zt_infobar(void)
{
    struct zt_w *w = zt_new(ZW_INFOBAR, 0);
    if (w) {
        w->flags = ZWF_FILL | ZWF_HIDE;
        w->value = -1;
    }
    return w;
}
static struct zt_w *bar_q, *bar_back;  /* (D112) the bar asking, the focus it took */
static void bar_answered(struct zt_w *w)
{
    if (w != bar_q)
        return;
    if (w->win && w->win->focus == w) w->win->focus = bar_back;
    bar_q = bar_back = 0;
}
void zt_info(struct zt_w *w, int kind, const char *text, const char *const *buttons, int nbtn, zt_cb fn)
{
    if (!w)
        return;
    int was = !(w->flags & ZWF_HIDE);
    free(w->buf);
    w->buf = text ? strdup(text) : 0;
    w->text = w->buf;
    w->group = (unsigned char)(kind & 3);
    w->labels = buttons;
    w->nlab = buttons ? (nbtn < 0 ? 0 : nbtn > 3 ? 3 : nbtn) : 0;
    w->fn = fn;
    w->value = -1;
    w->cur = (unsigned short)(w->nlab ? w->nlab - 1 : 0);   /* (D112: the keys' button, the last: the answer) */
    if (w->win && w->nlab && w->text && w->win->focus != w) {    /* a question: the keys go to it, and come back */
        bar_back = w->win->focus;
        bar_q = w;
        w->win->focus = w;
    } else if (w->win && w == bar_q && !w->nlab) {
        if (w->win->focus == w) w->win->focus = bar_back;
        bar_q = bar_back = 0;
    }
    if (w->until)
        ntimed--;
    w->until = 0;
    int now = w->text != 0;
    w->flags = (unsigned char)(now ? w->flags & ~ZWF_HIDE : w->flags | ZWF_HIDE);
    if (w->win && !w->win->gone) {
        if (now != was)
            zt__relayout(w->win);       /* (shown or hidden: the window's room changes) */
        else if (now)
            zt_draw(w);
    }
}
void zt_info_timeout(struct zt_w *w, int ticks)
{
    if (!w || (w->flags & ZWF_HIDE))
        return;
    if (!w->until)
        ntimed++;
    w->until = sys_ticks() + (unsigned)(ticks > 0 ? ticks : 1);
    if (!w->until) w->until = 1;
}
static void tick_tree(struct zt_w *w, unsigned now)
{
    for (; w; w = w->next) {
        if (w->kind == ZW_INFOBAR && w->until && (int)(now - w->until) >= 0) {
            zt_cb fn = w->fn;
            zt_info(w, 0, 0, 0, 0, fn);
            if (fn) fn(w);              /* (value -1: it went by itself) */
        }
        if (w->child)
            tick_tree(w->child, now);
    }
}
void ztw_tick(struct zt_w *root)
{
    if (ntimed > 0 && root)
        tick_tree(root, sys_ticks());
}

/* ---- the canvas ---- */
struct zt_w *zt_canvas(int cw, int ch, void (*paint)(struct zt_w *, int, int, int, int),
                       int (*input)(struct zt_w *, const struct dpyev *))
{
    struct zt_w *w = zt_new(ZW_CANVAS, 0);
    if (w) {
        w->sw = (short)cw;
        w->sh = (short)ch;
        w->paint = paint;
        w->input = input;
        w->flags = ZWF_FILL | ZWF_GROW;
    }
    return w;
}
/* D112: a document view (ZWX_DOC): count the content's height, top its first line shown, the bar at the right */
static int doc_bx(const struct zt_w *w) { return w->x + w->w - T.scrollbar; }
static int doc_thumb(const struct zt_w *w, int *ty, int *th)    /* -> 0: no thumb (it all shows) */
{
    int tr = w->h - 2 * zt__arw();      /* (D122: the track above the arrows) */
    if (w->count <= w->h || w->h <= 0 || tr <= 0)
        return 0;
    int len = (int)((long)tr * w->h / w->count);
    if (len < 2 * T.unit) len = 2 * T.unit;
    if (len > tr) len = tr;
    *th = len;
    *ty = w->y + (int)((long)(tr - len) * w->top / (w->count - w->h));
    return 1;
}
struct zt_w *zt_docview(void (*paint)(struct zt_w *, int, int, int, int), int (*input)(struct zt_w *, const struct dpyev *),
                        zt_cb fn)
{
    struct zt_w *w = zt_canvas(0, 0, paint, input);
    if (w) {
        w->xflags |= ZWX_DOC;
        w->fn = fn;
    }
    return w;
}
void zt_rows(struct zt_w *w, int n)
{
    if (w && (w->kind == ZW_LIST || w->kind == ZW_TABLE)) {
        w->rows = (short)(n < 0 ? 0 : n > 60 ? 60 : n);
        if (w->win) zt__relayout(w->win);
    }
}
void zt_docview_set(struct zt_w *w, int total, int top)
{
    if (!w)
        return;
    w->count = total < 0 ? 0 : total;
    int most = w->count - w->h;
    w->top = top > most ? most : top;
    if (w->top < 0) w->top = 0;
    zt_draw(w);
}
static void doc_bar(struct zt_w *w)
{
    int bx = doc_bx(w), ty, th, id = w->win->id;
    zt_part(id, ZP_TRACK, bx, w->y, T.scrollbar, w->h - 2 * zt__arw());
    if (doc_thumb(w, &ty, &th))
        zt_part(id, w->down ? ZP_THUMB_H : ZP_THUMB, bx, ty, T.scrollbar, th);
    zt__arrows(id, bx, w->y + w->h);
}
static void doc_scroll(struct zt_w *w, int top)
{
    int most = w->count - w->h;
    top = top > most ? most : top;
    top = top < 0 ? 0 : top;
    if (top != w->top) {
        w->top = top;
        zt_draw(w);
        if (w->fn) w->fn(w);
    }
}
static void canvas_draw(struct zt_w *w)
{
    int x = w->x, y = w->y, x1 = x + w->w - (w->xflags & ZWX_DOC ? T.scrollbar : 0), y1 = y + w->h;
    if (w->xflags & ZWX_DOC)
        doc_bar(w);
    if (zt__clip[2]) {                  /* only the part being drawn */
        if (zt__clip[0] > x) x = zt__clip[0];
        if (zt__clip[1] > y) y = zt__clip[1];
        if (zt__clip[2] < x1) x1 = zt__clip[2];
        if (zt__clip[3] < y1) y1 = zt__clip[3];
    }
    if (x1 <= x || y1 <= y || !w->paint)
        return;
    dpy_clip(w->win->id, x, y, x1 - x, y1 - y);
    w->paint(w, x, y, x1 - x, y1 - y);
    dpy_clip(w->win->id, 0, 0, 0, 0);
}

void zt_secret(struct zt_w *f, int on)
{
    if (f) {
        f->xflags = (unsigned char)(on ? f->xflags | ZWX_SECRET : f->xflags & ~ZWX_SECRET);
        zt_draw(f);
    }
}

/* ---- zt.c's calls ---- */
void ztw_measure(struct zt_w *w, int *mw, int *mh)
{
    switch (w->kind) {
    case ZW_TABLE: *mw = 60 * T.unit; *mh = head_h() + (w->rows > 0 ? w->rows : 6) * T.row + 2; break;
    case ZW_SEGMENT: {
        int s = 0;
        for (int i = 0; i < w->nlab; i++) s += seg_w(w, i);
        *mw = s;
        break;
    }
    case ZW_INFOBAR: {
        int s = w->text ? zt_textw(ZF_UI, w->text, (int)strlen(w->text)) + 6 * T.unit : 0;
        for (int i = 0; i < w->nlab; i++) s += btn_w(w->labels[i]) + T.gap;
        *mw = s;
        *mh = zt_lk.bar;                    /* (D108) */
        break;
    }
    case ZW_CANVAS: *mw = *mh = 0; break;
    case ZW_SHEET: ZTS(w)->measure(w, mw, mh); break;
    }
}
void ztw_draw(struct zt_w *w, int foc, unsigned bg)
{
    switch (w->kind) {
    case ZW_TABLE: table_draw(w, foc); break;
    case ZW_SEGMENT: seg_draw(w, foc); break;
    case ZW_INFOBAR: bar_draw(w, bg, foc); break;
    case ZW_SHEET: ZTS(w)->draw(w, foc); break;
    case ZW_CANVAS:
        canvas_draw(w);
        if (foc)
            zt_part(w->win->id, ZP_FOCUS, w->x, w->y, w->w, w->h);
        break;
    }
}
int ztw_sub(struct zt_w *w, int x, int y)
{
    switch (w->kind) {
    case ZW_TABLE: {
        int bx, ty, th;
        if (tbar(w, &bx, &ty, &th) && x >= bx)
            return y >= ty && y < ty + th ? 1 : 0;
        if (y < w->y + 1 + head_h())
            return 0;
        int i = (y - w->y - 1 - head_h()) / T.row;
        return w->top + i < w->count && i < 240 ? 2 + i : 0;
    }
    case ZW_SEGMENT: {
        int i = seg_at(w, x);
        return i >= 0 ? 1 + i : 0;
    }
    case ZW_INFOBAR:
        for (int i = 0; i < w->nlab; i++) {
            int bx, bw = bar_btn(w, i, &bx);
            if (x >= bx && x < bx + bw)
                return 1 + i;
        }
        return 0;
    }
    return 0;
}
void ztw_drawsub(struct zt_w *w, int sub)
{
    if (w->kind == ZW_TABLE && sub >= 2)
        zt_draw_part(w, w->x + 1, w->y + 1 + head_h() + (sub - 2) * T.row, w->w - 2, T.row);
    else if (w->kind == ZW_TABLE && sub == 1) {
        int bx, ty, th;
        if (tbar(w, &bx, &ty, &th))
            zt_draw_part(w, bx, w->y + 1 + head_h(), T.scrollbar, w->h - 2 - head_h());
    } else if (w->kind == ZW_SEGMENT && sub >= 1) {
        int sx = w->x;
        for (int i = 0; i < sub - 1 && i < w->nlab; i++) sx += seg_w(w, i);
        if (sub - 1 < w->nlab)
            zt_draw_part(w, sx - zt__outset(), w->y - zt__outset(), seg_w(w, sub - 1) + 2 * zt__outset(),
                         w->h + 2 * zt__outset());
    } else if (w->kind == ZW_INFOBAR && sub >= 1 && sub - 1 < w->nlab) {
        int bx, bw = bar_btn(w, sub - 1, &bx);
        zt_draw_part(w, bx, w->y, bw, w->h);
    } else if (sub)
        zt_draw(w);
}
void ztw_press(struct zt_win *z, struct zt_w *w, int x, int y, int dbl)
{
    switch (w->kind) {
    case ZW_TABLE: {
        int hh = head_h(), bx, ty, th;
        z->press = 0;
        if (!w->cw)
            return;
        if (y < w->y + 1 + hh) {        /* the header: a column's edge dragged, or a column to sort by */
            for (int c = 0; c < w->ncol; c++) {
                int edge = col_x(w, c) + w->cw[c];
                if (c < w->ncol - 1 && x >= edge - T.unit - 1 && x <= edge + T.unit) {
                    w->xflags |= ZWX_DRAG;
                    w->min = c;
                    w->max = x - w->cw[c];
                    z->press = w;
                    return;
                }
                if (x < edge || c == w->ncol - 1) {
                    if (w->cols[c].flags & ZTC_NOSORT)
                        return;
                    w->desc = (unsigned char)(c == w->sortcol ? !w->desc : 0);
                    w->sortcol = (unsigned char)c;
                    if (w->sort) w->sort(w, c, w->desc);
                    zt_draw(w);
                    return;
                }
            }
            return;
        }
        if (tbar(w, &bx, &ty, &th) && x >= bx) {
            int ar = zt__arrow_at(y, w->y + w->h - 1);
            if (ar) {                   /* (D122: an arrow: a row up or down) */
                int ot = w->top, range = w->count - trows(w);
                w->top = w->top + ar < 0 ? 0 : w->top + ar > range ? range : w->top + ar;
                if (w->top != ot) zt_draw(w);
            } else if (y >= ty && y < ty + th) {
                w->down = 1;
                drag_dy = y - ty;
                z->press = w;
                ztw_drawsub(w, 1);
            } else {
                int ot = w->top, range = w->count - trows(w);   /* (a page; the choice stays, seen or not) */
                w->top += y < ty ? -trows(w) : trows(w);
                w->top = w->top < 0 ? 0 : w->top > range ? range : w->top;
                if (w->top != ot) zt_draw(w);
            }
            return;
        }
        int i = w->top + (y - w->y - 1 - hh) / T.row;
        if (i >= 0 && i < w->count) {
            int old = w->value, otop = w->top;
            if ((zt__qual & GQ_CTRL) && w->mark) {  /* (D112) a Ctrl+click marks the row */
                w->mark(w, i);
                zt_draw(w);
            }
            if (w->dragout) {           /* (D112) a drag out may begin: kept pressed, its place noted */
                w->xflags |= ZWX_PEND;
                drag_dy = y;
                drag_dx = x;
                z->press = w;
            }
            if (i != old) {
                w->value = i;
                table_show(w);
                table_choice(w, old, otop);
            }
            if (dbl && w->fn)
                w->fn(w);
        }
        return;
    }
    case ZW_SEGMENT: {
        int i = seg_at(w, x), old = w->value;
        z->press = 0;
        if (i >= 0 && i != old) {
            w->value = i;
            ztw_drawsub(w, 1 + old);
            ztw_drawsub(w, 1 + i);
            if (w->fn) w->fn(w);
        }
        return;
    }
    case ZW_INFOBAR: {
        int s = ztw_sub(w, x, y);
        if (s) {
            w->min = 1;                 /* (pressed: drawn so until the release) */
            w->down = (unsigned char)s;
            ztw_drawsub(w, s);
        } else
            z->press = 0;
        return;
    }
    case ZW_CANVAS:
        if ((w->xflags & ZWX_DOC) && x >= doc_bx(w)) {    /* the bar: the thumb dragged, the track pages */
            int ty, th, ar = zt__arrow_at(y, w->y + w->h);
            if (ar)                     /* (D122: an arrow: a few lines up or down) */
                doc_scroll(w, w->top + ar * 3 * zt_font[ZF_UI].height);
            else if (doc_thumb(w, &ty, &th)) {
                if (y >= ty && y < ty + th) {
                    w->down = 1;
                    drag_dy = y - ty;
                    zt_draw(w);
                } else
                    doc_scroll(w, w->top + (y < ty ? -w->h : w->h) * 9 / 10);
            }
            if (!w->down)
                z->press = 0;
            return;
        }
        if (!w->input)
            z->press = 0;
        return;
    case ZW_SHEET: ZTS(w)->press(z, w, x, y, dbl); return;
    }
}
void ztw_motion(struct zt_win *z, struct zt_w *w, const struct dpyev *e)
{
    (void)z;
    if (w->kind == ZW_SHEET) { ZTS(w)->motion(w, e); return; }
    if (w->kind == ZW_TABLE && (w->xflags & ZWX_PEND)) {    /* (D112) a pressed row dragged: the program's drag */
        int d = 4 * T.unit;
        if (e->x - drag_dx > d || drag_dx - e->x > d || e->y - drag_dy > d || drag_dy - e->y > d) {
            w->xflags &= (unsigned char)~ZWX_PEND;
            if (w->dragout && w->value >= 0) w->dragout(w, w->value);
        }
        return;
    }
    if (w->kind == ZW_TABLE && (w->xflags & ZWX_DRAG) && w->cw) {
        int nw = e->x - w->max;
        if (nw < 4 * T.unit) nw = 4 * T.unit;
        if (nw != w->cw[w->min]) {
            w->cw[w->min] = (short)nw;
            zt_draw(w);
        }
    } else if (w->kind == ZW_TABLE && w->down == 1) {
        int bx, ty, th;
        if (!tbar(w, &bx, &ty, &th))
            return;
        int rows = trows(w), track = w->h - 2 - head_h() - 2 * zt__arw() - th, range = w->count - rows;
        int top = track > 0 ? (int)((long)(e->y - drag_dy - w->y - 1 - head_h()) * range / track) : 0;
        top = top < 0 ? 0 : top > range ? range : top;
        if (top != w->top) {
            int ot = w->top;
            w->top = top;
            if (!zt__scroll(w, w->x + 1, tright(w) - w->x - 1, w->y + 1 + head_h(), T.row, rows, ot))
                zt_draw(w);
            else
                ztw_drawsub(w, 1);
        }
    } else if (w->kind == ZW_CANVAS && (w->xflags & ZWX_DOC) && w->down) {
        int ty, th;
        if (doc_thumb(w, &ty, &th) && w->h - 2 * zt__arw() > th)
            doc_scroll(w, (int)((long)(e->y - drag_dy - w->y) * (w->count - w->h) / (w->h - 2 * zt__arw() - th)));
    } else if (w->kind == ZW_CANVAS && w->input)
        w->input(w, e);
}
void ztw_release(struct zt_win *z, struct zt_w *w, const struct dpyev *e)
{
    (void)z;
    if (w->kind == ZW_SHEET) { ZTS(w)->release(w); return; }
    w->xflags &= (unsigned char)~ZWX_PEND;
    if (w->kind == ZW_TABLE) {
        int was = w->down;
        w->xflags &= (unsigned char)~ZWX_DRAG;
        if (was == 1) {
            w->down = 0;
            ztw_drawsub(w, 1);
        }
    } else if (w->kind == ZW_INFOBAR) {
        int s = w->down, at = ztw_sub(w, e->x, e->y);
        w->min = 0;
        ztw_drawsub(w, s);
        if (s && s == at) {
            w->value = s - 1;
            bar_answered(w);
            if (w->fn) w->fn(w);
        }
    } else if (w->kind == ZW_CANVAS && (w->xflags & ZWX_DOC) && w->down) {
        w->down = 0;
        zt_draw(w);
    } else if (w->kind == ZW_CANVAS && w->input)
        w->input(w, e);
}
void ztw_wheel(struct zt_w *w, const struct dpyev *e, int d)
{
    if (w->kind == ZW_SHEET) ZTS(w)->key(w, 0, e);      /* (a program's older sheet: key 0, nothing) */
    else if (w->kind == ZW_CANVAS && w->xflags & ZWX_DOC) doc_scroll(w, w->top + d * zt_font[ZF_UI].height);
    else if (w->kind == ZW_CANVAS && w->input) w->input(w, e);
    else if (w->kind == ZW_TABLE) {
        int ot = w->top, range = w->count - trows(w), top = ot + d;
        top = top > range ? range : top;
        w->top = top < 0 ? 0 : top;
        if (w->hot) w->down = 0;
        if (w->top == ot) return;
        if (zt__scroll(w, w->x + 1, tright(w) - w->x - 1, w->y + 1 + head_h(), T.row, trows(w), ot)) ztw_drawsub(w, 1);
        else zt_draw(w);
    }
}
int ztw_key(struct zt_win *z, struct zt_w *f, int k, const struct dpyev *e)
{
    (void)z;
    if (f->kind == ZW_SHEET) return ZTS(f)->key(f, k, e);
    if (f->kind == ZW_INFOBAR && f->nlab) {     /* (D112) its buttons by the keys: Left, Right, Return or Space */
        if (k == ZK_LEFT || k == ZK_RIGHT) {
            int c = f->cur + (k == ZK_LEFT ? -1 : 1);
            if (c >= 0 && c < f->nlab) { f->cur = (unsigned short)c; zt_draw(f); }
            return 1;
        }
        if (k == 13 || k == ' ') {
            f->value = f->cur;
            bar_answered(f);
            if (f->fn) f->fn(f);
            return 1;
        }
        return 0;
    }
    if (f->kind == ZW_TABLE) {
        int rows = trows(f), d = k == ZK_UP ? -1 : k == ZK_DOWN ? 1 : k == ZK_SUP ? -rows : k == ZK_SDOWN ? rows :
                                k == ZK_CUP ? -f->count : k == ZK_CDOWN ? f->count : 0;
        if (d) {
            int v = f->value + d;
            v = v < 0 ? 0 : v >= f->count ? f->count - 1 : v;
            if (v != f->value) {
                int old = f->value, otop = f->top;
                f->value = v;
                table_show(f);
                table_choice(f, old, otop);
            }
            return 1;
        }
        if (k == 13 && f->value >= 0) {
            if (f->fn) f->fn(f);
            return 1;
        }
        if (k == ' ' && f->mark && f->value >= 0) {     /* (D112) Space marks the row chosen */
            f->mark(f, f->value);
            zt_draw(f);
            return 1;
        }
        return 0;
    }
    if (f->kind == ZW_SEGMENT && (k == ZK_LEFT || k == ZK_RIGHT)) {
        int v = f->value + (k == ZK_LEFT ? -1 : 1), old = f->value;
        if (v >= 0 && v < f->nlab) {
            f->value = v;
            ztw_drawsub(f, 1 + old);
            ztw_drawsub(f, 1 + v);
            if (f->fn) f->fn(f);
        }
        return 1;
    }
    if (f->kind == ZW_CANVAS && f->input)
        return f->input(f, e);
    return 0;
}
