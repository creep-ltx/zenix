/* SPDX-License-Identifier: GPL-2.0-only */
/* A filter's question (filtui.h): the column's values with a box each, one or two conditions, or the largest ones. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "filtui.h"

#define T zt_th
#define MOST 5000                       /* values listed at most */
static struct filterjob J;
static struct zt_win *win;
static struct zt_w *page[3], *mode, *view, *op1, *op2, *both, *f1, *f2, *side, *num, *pct, *note;
static struct fkeys keys;               /* the column's values; row[i]: where the first cell that has it is; ord: sorted */
static int *row, *ord, nval, cur;       /* cur: the line the keys are on, 0 (All) */
static u8 *on;
static char t1[120], t2[120], tn[12], title[60], said[80];
static const char *const modes[] = { "Values", "Condition", "Largest" }, *const joins[] = { "And", "Or" }, *const sides[] = { "Largest", "Smallest" };
/* the conditions: their words, what stands before and after the text */
static const struct { const char *n, *a, *z; } ops[] = { { "(no condition)", "", "" }, { "is", "=", "" }, { "is not", "<>", "" }, { "contains", "=*", "*" },
    { "does not contain", "<>*", "*" }, { "begins with", "=", "*" }, { "ends with", "=*", "" }, { "greater than", ">", "" }, { "at least", ">=", "" },
    { "less than", "<", "" }, { "at most", "<=", "" }, { "is empty", "=", 0 }, { "is not empty", "<>", 0 } };
#define NOPS ((int)(sizeof ops / sizeof *ops))

static const struct cell *at(int r) { return bk_cell(J.b, J.sh, r, J.col); }
static int cmp(const void *a, const void *b)    /* numbers, days, texts; the empty ones first */
{
    const struct cell *x = at(row[*(const int *)a]), *y = at(row[*(const int *)b]);
    int ex = !x || x->v.t == VT_EMPTY, ey = !y || y->v.t == VT_EMPTY;
    if (ex || ey) return ey - ex;
    return fx_cmp(&x->v, &y->v);
}
static void drop(void)
{
    fk_free(&keys);
    free(row);
    free(ord);
    free(on);
    row = ord = 0;
    on = 0;
    nval = 0;
}
static int gather(void)                 /* the column's values, each once -> 0, -ENOMEM */
{
    const struct filter *f = J.b->sh[J.sh]->flt;
    char t[FL_KEY];
    const char *s;
    int cap = 0;
    for (int r = f->r0 + 1; r <= f->r1 && nval < MOST; r++) {
        int n = fl_key(J.b, at(r), t, &s), k = fk_add(&keys, s, n);
        if (k < 0) return k;
        if (k < nval) continue;
        if (nval == cap) {
            cap = cap ? cap * 2 : 64;
            int *p = realloc(row, (size_t)cap * sizeof *p);
            if (!p) return -ENOMEM;
            row = p;
        }
        row[nval++] = r;
    }
    ord = malloc((size_t)(nval + 1) * sizeof *ord);
    on = malloc((size_t)nval + 1);
    if (!ord || !on) return -ENOMEM;
    for (int i = 0; i < nval; i++) { ord[i] = i; on[i] = 1; }
    if (nval > 1) qsort(ord, (size_t)nval, sizeof *ord, cmp);
    return 0;
}
static const char *value(int i, int *n) { *n = keys.at[i + 1] - keys.at[i] - 1; return keys.text + keys.at[i]; }

/* ================================================================ the list of values */
static void paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = w->win->id, rh = T.row, W = w->w - T.scrollbar, b = zt_font[ZF_UI].height + 1 < rh - 3 ? zt_font[ZF_UI].height + 1 : rh - 3, in = b < 11 ? 2 : 3, all = 1, th = zt_font[ZF_UI].height;
    (void)x; (void)ww;
    for (int i = 0; i < nval; i++) all &= on[i];
    zt_fill(id, w->x, y, W, hh, T.col[ZC_FIELD]);
    for (int i = (y - w->y + w->top) / rh; i <= nval; i++) {
        int ry = w->y + i * rh - w->top, by = ry + (rh - b) / 2, bx = w->x + 2 * T.unit, sel = i == cur && win && win->focus == w, set = i ? on[ord[i - 1]] : all, n;
        if (ry >= y + hh) break;
        const char *s = i ? value(ord[i - 1], &n) : "(All)";
        if (!i) n = 5;
        else if (!n) { s = "(Empty)"; n = 7; }
        else if (*s == 1) { s++; n--; }
        for (int k = 0; k < n; k++) if (s[k] == '\n') n = k;
        if (sel) zt_fill(id, w->x, ry, W, rh, T.col[ZC_SELECT]);
        unsigned fg = T.col[sel ? ZC_SELECT_TEXT : ZC_FIELD_TEXT];
        zt_fill(id, bx, by, b, b, fg);
        zt_fill(id, bx + 1, by + 1, b - 2, b - 2, T.col[ZC_FIELD]);
        if (set) zt_fill(id, bx + in, by + in, b - 2 * in, b - 2 * in, sel ? T.col[ZC_FIELD_TEXT] : T.col[ZC_ACCENT]);
        zt_text(id, ZF_UI, bx + b + 2 * T.unit, ry + (rh - th + 1) / 2, fg, -1, s, n > 200 ? 200 : n);
    }
}
static void show(void)                  /* the line the keys are on, in view */
{
    int y = cur * T.row, top = view->top;
    if (y < top) top = y;
    if (y + T.row > top + view->h) top = y + T.row - view->h;
    zt_docview_set(view, (nval + 1) * T.row, top);
}
static void toggle(int i)
{
    if (i) on[ord[i - 1]] ^= 1;
    else {
        int all = 1;
        for (int k = 0; k < nval; k++) all &= on[k];
        memset(on, !all, (size_t)nval);
    }
    zt_draw(view);
}
static int input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type == EV_BUTTON && e->code == 1) {
        int i = (e->y - w->y + w->top) / T.row;
        if (i > nval) return 1;
        cur = i;
        toggle(i);
        return 1;
    }
    if (e->type != EV_KEY || e->code & 0x80) return 0;
    int k = keys_code(e), c = (u8)e->ch[0], pg = w->h / T.row, was = cur;
    if (k == ' ' || c == ' ') { toggle(cur); return 1; }
    if (k == ZK_UP) cur--;
    else if (k == ZK_DOWN) cur++;
    else if (k == ZK_SUP) cur -= pg;
    else if (k == ZK_SDOWN) cur += pg;
    else if (c > ' ' && c != 0x7F && !(e->qual & (GQ_CTRL | GQ_LAMIGA | GQ_RAMIGA)))    /* a letter: the next value that begins with it */
        for (int i = 1; i <= nval; i++) {
            int j = (cur + i - 1) % nval, n;
            const char *s = value(ord[j], &n);
            if (*s == 1) s++;
            if (tolower((u8)*s) == tolower(c)) { cur = j + 1; break; }
        }
    else return 0;
    cur = cur < 0 ? 0 : cur > nval ? nval : cur;
    if (cur != was) show();
    return 1;
}

/* ================================================================ the window */
static const char *op_name(struct zt_w *w, int i) { (void)w; return i >= 0 && i < NOPS ? ops[i].n : 0; }
static void to_mode(int m)
{
    for (int i = 0; i < 3; i++) page[i]->flags = (u8)(i == m ? page[i]->flags & ~ZWF_HIDE : page[i]->flags | ZWF_HIDE);
    mode->value = m;
    if (!win) return;
    win->focus = !m ? view : m == 1 ? op1 : num;
    zt_relayout(win);
}
static void on_mode(struct zt_w *w) { to_mode(w->value); }
static void finish(int how, struct fcol *f)
{
    void (*d)(int, struct fcol *) = J.done;
    if (win) zt_close(win);
    win = 0;
    drop();
    if (d) d(how, f);
}
static void cancel(struct zt_w *w) { (void)w; finish(0, 0); }
static void closed(struct zt_win *w) { (void)w; finish(0, 0); }
static void keyed(struct zt_win *w, int k) { (void)w; if (k == 27) finish(0, 0); }
static void complain(const char *t)
{
    snprintf(said, sizeof said, "%s", t);
    zt_settext(note, said);
}
/* the condition a list and its field say, as COUNTIF writes it -> 0 none */
static int condition(const struct zt_w *op, const char *t, char *o, int cap)
{
    int i = op->value;
    struct val v;
    char d[48];
    if (i < 1 || i >= NOPS) return 0;
    if (!ops[i].z) t = "";
    else if (!*ops[i].z && ops[i].a[strlen(ops[i].a) - 1] != '*') {     /* a number, a day: exact, with a point */
        nf_input(t, (int)strlen(t), J.b->point, &v);
        if (v.t == VT_NUM) { dec_text(&v.d, 18, '.', d); t = d; }
    }
    snprintf(o, (size_t)cap, "%s%s%s", ops[i].a, t, ops[i].z ? ops[i].z : "");
    return 1;
}
static void ok(struct zt_w *w)
{
    struct fcol *f = 0;
    (void)w;
    if (mode->value == 0) {
        int n = 0;
        for (int i = 0; i < nval; i++) n += on[i];
        if (!n) { complain("Choose at least one value"); return; }
        if (n < nval) {
            const char **t = malloc((size_t)n * sizeof *t);
            int k = 0, l;
            for (int i = 0; t && i < nval; i++) if (on[ord[i]]) t[k++] = value(ord[i], &l);
            f = t ? fl_new(J.col, FK_LIST, t, n) : 0;
            free(t);
            if (!f) { complain("Not enough memory"); return; }
        }
    } else if (mode->value == 1) {
        char a[2][160];
        int n = condition(op1, t1, a[0], sizeof a[0]);
        n += condition(op2, t2, a[n], sizeof a[0]);
        const char *t[2] = { a[0], a[1] };
        if (n && !(f = fl_new(J.col, FK_COND, t, n))) { complain("Not enough memory"); return; }
        if (f) f->both = n < 2 || both->value == 0;
    } else {
        int n = atoi(tn);
        if (n < 1 || n > (pct->value ? 100 : 2000)) { complain(pct->value ? "A number from 1 to 100" : "A number from 1 to 2000"); return; }
        if (!(f = fl_new(J.col, FK_TOP, 0, n))) { complain("Not enough memory"); return; }
        f->top = (u8)((side->value ? FT_BOTTOM : 0) | (pct->value ? FT_PERCENT : 0));
    }
    finish(1, f);
}
static void all_shown(struct zt_w *w) { (void)w; finish(1, 0); }
/* a condition's text back into its list and field */
static void unsay(const char *s, struct zt_w *op, char *t, int cap)
{
    int best = 1, bl = -1, n = (int)strlen(s);
    for (int i = 1; i < NOPS; i++) {
        int a = (int)strlen(ops[i].a), z = ops[i].z ? (int)strlen(ops[i].z) : 0;
        if (n < a + z || strncmp(s, ops[i].a, (size_t)a) || (z && s[n - 1] != '*') || (!ops[i].z && n != a) || (a + z <= bl && ops[i].z)) continue;
        if (a == 1 && s[0] != '=' && s[1] == '=') continue;
        if (a == 1 && s[0] == '<' && s[1] == '>') continue;
        best = i;
        bl = a + z;
    }
    op->value = best;
    op->top = best > 3 ? best - 3 : 0;
    int a = (int)strlen(ops[best].a), z = ops[best].z ? (int)strlen(ops[best].z) : 0;
    snprintf(t, (size_t)cap, "%.*s", n - a - z, s + a);
    struct val v;
    nf_input(t, (int)strlen(t), '.', &v);
    if (v.t != VT_NUM || a > 2 || z) return;
    const struct filter *f = J.b->sh[J.sh]->flt;        /* (days show as days when the column's do) */
    const struct cell *k = at(f->r0 + 1);
    if (k && nf_isdate(J.b->fmt[J.b->style[k->style].fmt])) nf_format("yyyy-mm-dd", &v, J.b->point, t, cap, 0);
    else dec_text(&v.d, 18, J.b->point, t);
}
static struct zt_w *field(struct zt_w *box, char *t, int cap)
{
    struct zt_w *w = zt_add(box, zt_field(t, cap, ok));
    w->flags |= ZWF_FILL;
    w->len = w->cur = (unsigned short)strlen(t);
    return w;
}
static int ask(struct filterjob *j)
{
    if (!j) { J.done = 0; if (win) finish(0, 0); return 0; }
    J = *j;
    const struct filter *flt = J.b->sh[J.sh]->flt;
    const struct fcol *c = fl_col(flt, J.col);
    const char *s;
    char t[FL_KEY];
    int e = gather(), m = 0, low = dpy_h > 0 && dpy_h < 300;
    if (e) { drop(); return e; }
    int n = fl_key(J.b, at(flt->r0), t, &s);
    if (n) snprintf(title, sizeof title, "Filter: %.*s", n > 40 ? 40 : n, s + (*s == 1));
    else { fx_colname(J.col, t); snprintf(title, sizeof title, "Filter: column %s", t); }
    cur = 0;
    t1[0] = t2[0] = said[0] = 0;
    strcpy(tn, "10");
    struct zt_w *root = zt_vbox(), *r, *b;
    mode = zt_add(root, zt_segment(modes, 3, 0, on_mode));
    page[0] = zt_add(root, zt_vbox());
    page[0]->flags |= ZWF_FILL | ZWF_GROW;
    view = zt_add(page[0], zt_docview(paint, input, 0));
    view->flags |= ZWF_FILL | ZWF_GROW;
    view->sw = (short)(108 * T.unit);       /* (as wide as the conditions beside each other: the pages share the window) */
    view->sh = (short)(T.row * (low ? 6 : 10));
    page[1] = zt_add(root, zt_hbox());
    page[1]->flags |= ZWF_FILL | ZWF_HIDE;
    for (int i = 0; i < 2; i++) {
        b = zt_add(page[1], zt_vbox());
        b->flags |= ZWF_GROW | ZWF_FILL;
        struct zt_w *l = zt_add(b, zt_list(NOPS, op_name, 0)), *f;
        zt_rows(l, low ? 6 : 8);
        l->value = !i;
        l->sw = (short)(38 * T.unit);
        f = field(b, i ? t2 : t1, sizeof t1);
        if (i) { op2 = l; f2 = f; } else {
            op1 = l;
            f1 = f;
            both = zt_add(page[1], zt_segment(joins, 2, 0, 0));
        }
    }
    page[2] = zt_add(root, zt_vbox());
    page[2]->flags |= ZWF_FILL | ZWF_HIDE;
    side = zt_add(page[2], zt_segment(sides, 2, 0, 0));
    r = zt_add(page[2], zt_hbox());
    zt_add(r, zt_label("How many"));
    num = zt_add(r, zt_field(tn, sizeof tn, ok));
    num->sw = (short)(24 * T.unit);
    pct = zt_add(r, zt_check("per cent of them", 0, 0));
    note = zt_add(root, zt_label(nval == MOST ? "Only the first 5000 values are listed" : said));
    note->flags |= ZWF_FILL | ZWF_DIM;
    r = zt_add(root, zt_hbox());
    r->flags |= ZWF_FILL;
    zt_add(r, zt_button("Show all", all_shown));
    zt_add(r, zt_space());
    zt_add(r, zt_button("Cancel", cancel));
    zt_add(r, zt_button("Filter", ok))->flags |= ZWF_DEFAULT;
    if (c && c->kind == FK_LIST) {
        struct fkeys k;
        memset(&k, 0, sizeof k);
        const char *p = c->t;
        for (int i = 0; i < c->n; i++, p += strlen(p) + 1) fk_add(&k, p, (int)strlen(p));
        for (int i = 0; i < nval; i++) { s = value(i, &n); on[i] = fk_find(&k, s, n) >= 0; }
        fk_free(&k);
    } else if (c && c->kind == FK_COND) {
        m = 1;
        unsay(c->t, op1, t1, sizeof t1);
        if (c->n > 1) unsay(c->t + strlen(c->t) + 1, op2, t2, sizeof t2);
        both->value = !c->both;
        f1->len = f1->cur = (unsigned short)strlen(t1);
        f2->len = f2->cur = (unsigned short)strlen(t2);
    } else if (c) {
        m = 2;
        snprintf(tn, sizeof tn, "%d", c->n);
        side->value = (c->top & FT_BOTTOM) != 0;
        pct->value = (c->top & FT_PERCENT) != 0;
    }
    num->len = num->cur = (unsigned short)strlen(tn);
    win = zt_window(title, root, 0, 0);
    if (!win) { drop(); return -ENOMEM; }
    win->close = closed;
    win->key = keyed;
    to_mode(m);
    zt_docview_set(view, (nval + 1) * T.row, 0);
    return 0;
}
filter_fn office_filter_start(void);
filter_fn office_filter_start(void) { return ask; }
