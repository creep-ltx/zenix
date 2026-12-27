/* SPDX-License-Identifier: GPL-2.0-only */
/* The window that asks for a chart, or about one (chart.h). */
#include "libz.h"
#include "../zt/ztsheet.h"
#include "chart.h"

static struct chartjob J;
static struct zt_win *win;
static struct zt_w *kind, *f_title, *f_data, *way, *legend, *pile, *second, *note;
static char title[200], data[40], was[40], said[80];
static int was_way;
static const char *const kinds[] = { "Columns", "Bars", "Lines", "Pie", "Points" }, *const ways[] = { "In columns", "In rows" };

static void finish(int how, struct chart *c)
{
    void (*d)(int, struct chart *) = J.done;
    if (win) zt_close(win);
    win = 0;
    if (d) d(how, c);
}
static void cancel(struct zt_w *w) { (void)w; finish(0, 0); }
static void on_kind(struct zt_w *w)
{
    if (w->value == 3) zt_set(legend, 1);       /* (a pie's slices have no other names) */
    zt_enable(pile, w->value < 2);
    zt_enable(second, !w->value || w->value == 2);
}
static void closed(struct zt_win *w) { (void)w; finish(0, 0); }
static void keyed(struct zt_win *w, int k) { (void)w; if (k == 27) finish(0, 0); }
static void off(struct zt_w *w) { (void)w; finish(2, 0); }
static void complain(const char *t)
{
    snprintf(said, sizeof said, "%s", t);
    zt_settext(note, said);
}
static const struct chart *old(void) { return J.at < 0 ? 0 : J.b->sh[J.sh]->ch[J.at]; }
static void area_text(const struct area *a, char *t)
{
    int n = fx_refname(a->r0, a->c0, t);
    t[n++] = ':';
    fx_refname(a->r1, a->c1, t + n);
}
/* the one area whose series a chart has, when there is one -> 1 */
static int found(const struct chart *c, struct area *a, int *dir)
{
    const u8 *p = ch_code(c), *e = p + c->len;
    int any = 0;
    for (p += fx_toklen(p); p < e; p += fx_toklen(p)) {
        struct area t;
        if (p[0] == OP_MISS) continue;
        if (p[0] == OP_STR || !fx_area(p, J.sh, &t) || t.sh != J.sh) return 0;
        if (!any++) { *a = t; continue; }
        if (t.r0 < a->r0) a->r0 = t.r0;
        if (t.c0 < a->c0) a->c0 = t.c0;
        if (t.r1 > a->r1) a->r1 = t.r1;
        if (t.c1 > a->c1) a->c1 = t.c1;
    }
    for (int d = 0; any && d < 2; d++) {
        int w = d;
        struct chart *n = ch_make(J.b, a, &J.place, c->kind, 0, "", &w);
        int same = n && n->len == c->len && !memcmp(ch_code(n) + 13, ch_code(c) + 13, (size_t)c->len - 13);
        free(n);
        if (same) { *dir = d; return 1; }
    }
    return 0;
}
static void ok(struct zt_w *w)
{
    const struct chart *o = old();
    int fl = (legend->value ? CF_LEGEND : 0) | (pile->value && kind->value < 2 ? CF_STACK : 0) |
        (second->value && (!kind->value || kind->value == 2) ? CF_AXIS2 : 0), dir = way->value;
    struct chart *c;
    struct area a;
    (void)w;
    /* (points take their x from a column of numbers: a chart that becomes one, or was one, is made anew) */
    int same = !data[0] || (!strcmp(data, was) && dir == was_way && (kind->value + 1 == CH_POINTS) == (o && o->kind == CH_POINTS));
    if (o && same) c = ch_new(kind->value + 1, fl, title, (int)strlen(title), ch_code(o), o->len, o->nser);
    else {
        int n = (int)strlen(data);
        if (!n || fx_parse_area(data, n, &a) != n) { complain("The numbers: an area such as A3:D9"); return; }
        a.sh = J.sh;
        if (!(c = ch_make(J.b, &a, &J.place, kind->value + 1, fl, title, &dir))) { complain("There are no numbers in that area"); return; }
    }
    if (!c) { complain("Not enough memory"); return; }
    finish(1, c);
}
static struct zt_w *row(struct zt_w *root, const char *t)
{
    struct zt_w *r = zt_add(root, zt_hbox());
    r->flags |= ZWF_FILL;
    if (t) zt_add(r, zt_label(t))->sw = (short)(24 * zt_th.unit);
    return r;
}
static struct zt_w *field(struct zt_w *r, char *t, int cap)
{
    struct zt_w *w = zt_add(r, zt_field(t, cap, ok));
    w->flags |= ZWF_GROW;
    w->len = w->cur = (unsigned short)strlen(t);
    return w;
}
int chart_ask(struct chartjob *j)
{
    J = *j;
    const struct chart *c = old();
    struct area a = J.data;
    int dir = -1, one = 1, many = 1;
    title[0] = said[0] = data[0] = 0;
    if (c) {
        ch_place(c, &J.place);
        J.place.sh = J.sh;
        snprintf(title, sizeof title, "%s", ch_title(c));
        one = found(c, &a, &dir);
    } else {                            /* which way its series go; one alone: its name is the title */
        struct chart *n = ch_make(J.b, &a, &J.place, CH_COLUMN, 0, "", &dir);
        const u8 *t[3];
        struct area q;
        many = !n || n->nser > 1;
        if (n) ch_ser(n, 0, t);
        if (!many && t[0][0] == OP_REF && fx_area(t[0], J.sh, &q)) bk_shown(J.b, bk_cell(J.b, q.sh, q.r0, q.c0), title, 100, 0);
        free(n);
    }
    if (one) area_text(&a, data);
    if (dir < 0) dir = 0;
    strcpy(was, data);
    was_way = dir;
    struct zt_w *root = zt_vbox(), *r;
    kind = zt_add(root, zt_segment(kinds, 5, c ? c->kind - 1 : 0, on_kind));
    f_title = field(row(root, "Title"), title, sizeof title);
    f_data = field(row(root, "Cells"), data, sizeof data);
    r = row(root, "Series");
    way = zt_add(r, zt_segment(ways, 2, dir, 0));
    r = row(root, "");
    legend = zt_add(r, zt_check("Their names below", c ? c->flags & CF_LEGEND : many, 0));
    pile = zt_add(r, zt_check("Piled up", c && ch_stacks(c), 0));
    if (c && c->kind > CH_BAR) pile->flags |= ZWF_OFF;
    second = zt_add(row(root, ""), zt_check("Last one: axis to the right", c && c->flags & CF_AXIS2, 0));
    if (c && c->kind != CH_COLUMN && c->kind != CH_LINE) second->flags |= ZWF_OFF;
    note = zt_add(root, zt_label(one ? said : "Its cells are apart: left as they are unless an area is given"));
    note->flags |= ZWF_FILL | ZWF_DIM;
    r = row(root, 0);
    if (c) zt_add(r, zt_button("Delete", off));
    zt_add(r, zt_space());
    zt_add(r, zt_button("Cancel", cancel));
    zt_add(r, zt_button(c ? "Change" : "Insert", ok))->flags |= ZWF_DEFAULT;
    f_title->sw = (short)(70 * zt_th.unit);
    win = zt_window(c ? "Chart" : "New chart", root, 0, 0);
    if (!win) return -ENOMEM;
    win->close = closed;
    win->key = keyed;
    win->focus = f_title;
    return 0;
}
