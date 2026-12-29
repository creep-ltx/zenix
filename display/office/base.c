/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-base: Zenith's database (DESIGN D127 6.3 and 17, docs/d127-office.md; docs/man/zenith-base.txt). One window
 * of the kit's classes: the tools, a line that shows the cursor's field whole and takes the answers to questions, the
 * sheet grid (a table's rows under its fields' names; one record as a form, a field a row; a query's totals), the
 * tables' names and a status line. The records are the store's (zdb.h): on the disk when a field is left. */
#include "libz.h"
#include "../recent.h"
#include "../zt/ztsheet.h"
#include "../keys.h"
#include "../ztools/zx.h"
#include "zdb.h"
#include "basex.h"
#include "../lib/zpart.h"
#include <stdarg.h>

#define ME "zenith-base"
static const char USAGE[] = "usage: zenith-base [-v] [-at X Y] [-size W H] [FILE [CSV-OR-SHEET]]\n       zenith-base -K\n";
static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose) return;
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}

/* ================================================================ the state */
enum { M_TABLE, M_FORM, M_TOTALS };
static struct zbase *B;                 /* the database (0: none is open) */
static int T = -1;                      /* the table shown: its place in B->t */
#define TP (B->t[T])
static struct zview V;                  /* its rows in their order */
static struct zquery Q;                 /* the conditions in force (ncond 0: all rows) */
static struct ztotals TOT;
static int mode, form_row;              /* form_row: the row of V the form shows (its count: a new record) */
static char path[256];
static char ebuf[ZB_TEXT + 1];          /* the cursor's field as text: the line and the cell edited in place share it */
static u8 *wrec;                        /* a record being put together (ZB_REC) */
static int editing, typed_in, busy, stop, cache_pages, tools_on = -1, status_due = 1;
static int asking;                      /* a question is being answered in the line (Q_*) */
static char point = '.';
static unsigned key_t;

static struct zt_win *win;
static struct zt_w *toolbar, *name_l, *form_f, *bar, *grid, *tabs, *stat_l;
static struct zt_sheet G;
static char name_t[40], stat_t[200], title[300];
static const char *tab_name[ZB_TABLES];

static unsigned usec(unsigned t) { return t < 4000000u ? t * 1000u / 709u : t / 709u * 1000u; }
static void info(int kind, int ticks, const char *fmt, ...)
{
    static char m[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, m, 0, 0, 0);
    if (ticks) zt_info_timeout(bar, ticks);
    say("bar %s", m);
}
static const char *recs(int n) { return n == 1 ? "record" : "records"; }
static const char *base_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static void show_title(void)
{
    static char t[300];
    snprintf(t, sizeof t, "%s - Base", path[0] ? base_of(path) : "No database");
    if (!win || !strcmp(t, title)) return;
    strcpy(title, t);
    dpy_title(win->id, title);
}
static void label(struct zt_w *w, char *buf, int cap, const char *t)
{
    if (!strcmp(buf, t)) return;
    snprintf(buf, (size_t)cap, "%s", t);
    zt_settext(w, buf);
}
static int have(void) { return B && T >= 0 && T < B->nt; }

/* ================================================================ the file */
static struct { int fd[2]; char jpath[264], lpath[264]; } F = { { -1, -1 }, "", "" };
static int f_read(void *ctx, int file, unsigned off, void *p, unsigned n)
{
    (void)ctx;
    if (F.fd[file] < 0) return 0;
    int r = sys_lseek(F.fd[file], (int)off, 0), got = 0;
    while (r >= 0 && (unsigned)got < n && (r = sys_read(F.fd[file], (char *)p + got, n - (unsigned)got)) > 0) got += r;
    return r < 0 ? r : got;
}
static int f_write(void *ctx, int file, unsigned off, const void *p, unsigned n)
{
    (void)ctx;
    if (F.fd[file] < 0 && (F.fd[file] = sys_open(F.jpath, O_RDWR | O_CREAT)) < 0) return F.fd[file];
    int r = sys_lseek(F.fd[file], (int)off, 0);
    if (r < 0) return r;
    r = sys_write(F.fd[file], p, n);
    return r < 0 ? r : (unsigned)r == n ? 0 : -ENOSPC;
}
static int f_sync(void *ctx) { (void)ctx; return sys_sync(); }
static int today(void)
{
    return (int)(zlocal(sys_time()) / 86400) + 25569;     /* (local time, as the panel shows it: D128) */
}
static int step(int done, int of)       /* long work: said now and then; Esc ends it */
{
    static unsigned last;
    unsigned now = sys_ticks();
    if (now - last < 50) return stop;
    last = now;
    busy = 1;
    char t[80];
    if (of) snprintf(t, sizeof t, "Working: %d of %d records (Esc stops)", done, of); else snprintf(t, sizeof t, "Working: %d records (Esc stops)", done);
    zt_info(bar, ZTI_INFO, t, 0, 0, 0);
    zt_step(0);
    return stop;
}
static void work_done(void) { if (busy) zt_info(bar, 0, 0, 0, 0, 0); busy = stop = 0; }
/* one Base at a time on a database (two would write over each other's pages): NAME.zbase-l holds the number of the one
 * that has it open; one left behind by a power cut or a crash names no living Base and is taken -> 0, -errno (-EBUSY) */
static int lock(void)
{
    for (int t = 0; t < 2; t++) {
        int fd = sys_open(F.lpath, O_WRONLY | O_CREAT | O_EXCL), pid = 0, r;
        char b[16];
        if (fd >= 0) {
            int n = snprintf(b, sizeof b, "%d\n", sys_getpid());
            r = sys_write(fd, b, (u32)n);
            sys_close(fd);
            if (r == n) return 0;
            sys_unlink(F.lpath);
            return r < 0 ? r : -ENOSPC;
        }
        if (fd != -EEXIST) return fd;
        if ((fd = sys_open(F.lpath, O_RDONLY)) >= 0) { r = sys_read(fd, b, sizeof b - 1); sys_close(fd); b[r > 0 ? r : 0] = 0; pid = atoi(b); }
        struct uproc p;
        for (u32 i = 0; pid > 0 && pid != sys_getpid() && i < 256; i++)
            if (!sys_procinfo(i, &p) && p.state && p.pid == (u32)pid && !strcmp(p.name, ME)) return -EBUSY;
        if ((r = sys_unlink(F.lpath)) < 0) return r;
    }
    return -EBUSY;
}
static void close_db(void)
{
    if (!B) return;
    zv_free(&V);
    zq_totals_free(&TOT);
    if (B->db->tx) zdb_rollback(B->db);
    int keep = B->db->dead;             /* (a failed save that could not be put back: the journal does it at the next opening) */
    zb_close(B);
    B = 0;
    T = -1;
    for (int i = 0; i < 2; i++) { if (F.fd[i] >= 0) sys_close(F.fd[i]); F.fd[i] = -1; }
    if (!keep) sys_unlink(F.jpath);     /* (saved whole: the journal has nothing to say) */
    sys_unlink(F.lpath);
    path[0] = 0;
}

/* ================================================================ the rows and their cells */
#define RC 64
static struct { int row, len, cap; unsigned id; u8 *rec; } rc[RC];
static unsigned rc_seq;
static int vn;                          /* V's rows */
static const u8 *row_rec(int row, int *len, unsigned *id)       /* 0: no such row */
{
    if (!have() || row < 0 || row >= vn) return 0;
    if (rc_seq != B->db->seq) { for (int i = 0; i < RC; i++) rc[i].row = -1; rc_seq = B->db->seq; }
    typeof(rc[0]) *e = &rc[row % RC];
    if (e->row != row || !e->rec) {
        unsigned rid;
        e->row = -1;
        if (zv_id(&V, row, &rid) != 1) return 0;
        int n = zb_read(B, T, rid, e->rec, e->cap);
        if (n < 0) return 0;
        if (n > e->cap || !e->rec) {
            u8 *p = realloc(e->rec, (size_t)n + 64);
            if (!p) return 0;
            e->rec = p;
            e->cap = n + 64;
            if ((n = zb_read(B, T, rid, e->rec, e->cap)) < 0) return 0;
        }
        e->row = row;
        e->id = rid;
        e->len = n;
    }
    *len = e->len;
    if (id) *id = e->id;
    return e->rec;
}
static int nfields(void) { return have() ? TP->nf : 0; }
/* the grid's cell as the table has it: its field's place (-1: none), its row of V */
static int cell_field(int r, int c, int *row)
{
    if (mode == M_TABLE) { *row = r; return c < nfields() ? c : -1; }
    *row = form_row;
    return mode == M_FORM && c == 1 && r < nfields() ? r : -1;
}
static int cell_text(int r, int c, char *o, int cap, int *right)
{
    int row, len, f;
    o[0] = 0;
    *right = 0;
    if (!have()) return 0;
    if (mode == M_TOTALS) { *right = c > 0; return zq_total_text(B, TP, &TOT, r, c, o, cap); }
    if (mode == M_FORM && c == 0) return r < TP->nf ? snprintf(o, (size_t)cap, "%s", TP->f[r].name) : 0;
    if ((f = cell_field(r, c, &row)) < 0) return 0;
    const u8 *rec = row_rec(row, &len, 0);
    if (!rec) return 0;
    *right = TP->f[f].kind == ZFK_NUM || TP->f[f].kind == ZFK_CALC ? 1 : TP->f[f].kind == ZFK_BOOL ? 2 : 0;
    return zb_text(B, TP, &TP->f[f], rec, len, o, cap);
}
static const u8 kindw[ZFK_N] = { 0, 176, 88, 96, 64, 112, 240, 160, 96 };       /* a column's width by its kind, 1/8 digits */
static int field_w(int f) { return TP->f[f].width ? TP->f[f].width : kindw[TP->f[f].kind]; }
static int col_w(struct zt_w *w, int c)
{
    int d = zt_font[ZF_UI].adv['0'], pad = 2 * zt_th.unit;
    if (!have()) return 40 * d;
    if (mode == M_TOTALS) return (c == 0 ? 22 : c == 1 ? 8 : 13) * d + pad;
    if (mode == M_FORM) {
        static int lw, seq = -1, tab = -1;
        if (seq != (int)B->db->seq || tab != T) {       /* the widest name */
            lw = 0;
            for (int i = 0; i < TP->nf; i++) { int v = zt_textw(ZF_BOLD, TP->f[i].name, (int)strlen(TP->f[i].name)); if (v > lw) lw = v; }
            seq = (int)B->db->seq;
            tab = T;
        }
        if (c == 0) return lw + 2 * pad;
        int room = (w ? w->w : 400) - G.hw - lw - 2 * pad - zt_th.scrollbar - 4;
        return room < 20 * d ? 20 * d : room;
    }
    return c < TP->nf ? field_w(c) * d / 8 + pad : 30 * d;
}
static int draw_cell(struct zt_w *w, int r, int c, int x, int y, int ww, int hh, int sel)
{
    static char t[600];
    int id = w->win->id, pad = zt_th.unit, right, n = cell_text(r, c, t, sizeof t, &right), f = ZF_UI;
    unsigned fg = sel ? zt_th.col[ZC_SELECT_TEXT] : zt_th.col[ZC_FIELD_TEXT];
    if (mode == M_FORM && c == 0) { f = ZF_BOLD; if (!sel) zt_fill(id, x, y, ww, hh, zt_th.col[ZC_GROUP]), fg = zt_th.col[ZC_TEXT]; }
    if (!B && !r) { n = snprintf(t, sizeof t, "File - New database, or Open"); fg = zt_th.col[ZC_DIM]; }
    else if (have() && !TP->nf && !r && mode == M_TABLE) { n = snprintf(t, sizeof t, "Table - Add a field"); fg = zt_th.col[ZC_DIM]; }
    if (!n) return 0;
    for (int i = 0; i < n; i++) if (t[i] == '\n') { n = i; break; }
    int wide = right ? zt_textw(f, t, n) : 0, tx = x + pad;
    if (right == 1 && wide <= ww - 2 * pad) tx = x + ww - pad - wide;
    if (right == 2 && wide <= ww - 2 * pad) tx = x + (ww - wide) / 2;
    zt_text(id, f, tx, y + (hh - zt_font[ZF_UI].height + 1) / 2, fg, -1, t, n);
    return 0;
}
static int head(struct zt_w *w, int c, const char **t)
{
    static char h[64];
    static const char *const tot[4] = { "Sum", "Average", "Least", "Largest" };
    (void)w;
    h[0] = 0;
    *t = h;
    if (!have()) return 0;
    if (mode == M_TOTALS) {
        const struct zfield *g = Q.group ? zb_field(TP, Q.group) : 0;
        if (c == 0) snprintf(h, sizeof h, "%s", g ? g->name : "All");
        else if (c == 1) snprintf(h, sizeof h, "Records");
        else if ((c - 2) / 4 < TOT.nnum) { const struct zfield *f = zb_field(TP, TOT.fid[(c - 2) / 4]); snprintf(h, sizeof h, "%s: %s", f ? f->name : "", tot[(c - 2) % 4]); }
        return 0;
    }
    if (mode == M_FORM) {
        if (c == 0) snprintf(h, sizeof h, "%s", TP->name);
        else if (form_row >= vn) snprintf(h, sizeof h, "A new record");
        else snprintf(h, sizeof h, "Record %d of %d", form_row + 1, vn);
        return 0;
    }
    if (c >= TP->nf) return 0;
    *t = TP->f[c].name;
    return V.sort == c ? 1 + (V.desc != 0) : 0;
}
static int can_add(void) { return have() && mode != M_TOTALS && TP->nf; }
static void shape(void)                 /* the grid's rows and columns as the view has them now */
{
    vn = have() ? zv_count(&V) : 0;
    if (vn < 0) { info(ZTI_ERROR, 0, "%s: %s", base_of(path), zb_why(vn)); vn = 0; }
    if (mode == M_FORM && form_row > vn) form_row = vn;
    G.rows = !have() ? 1 : mode == M_TOTALS ? (TOT.nrow ? TOT.nrow : 1) : mode == M_FORM ? (TP->nf ? TP->nf : 1) : vn + (can_add() ? 1 : !vn);
    G.cols = !have() ? 1 : mode == M_TOTALS ? 2 + 4 * TOT.nnum : mode == M_FORM ? 2 : TP->nf ? TP->nf : 1;
    G.urows = G.rows;
    G.ucols = G.cols;
    if (G.cr >= G.rows) G.cr = G.ar = G.rows - 1;
    if (G.cc >= G.cols) G.cc = G.ac = G.cols - 1;
    if (G.ar >= G.rows) G.ar = G.cr;
    if (G.ac >= G.cols) G.ac = G.cc;
    if (G.top >= G.rows) G.top = 0;
    if (G.left >= G.cols) G.left = 0;
    status_due = 1;
}
static void tabs_show(void)
{
    int n = B ? B->nt : 0;
    for (int i = 0; i < n; i++) tab_name[i] = B->t[i]->name;
    if (!n) tab_name[0] = "-";
    tabs->nlab = n ? n : 1;
    tabs->value = T < 0 ? 0 : T;
    if (win) zt_relayout(win);
}
static void status(void)
{
    char t[200], q[120];
    int n = 0;
    status_due = 0;
    t[0] = 0;
    if (have()) {
        int all = zb_count(B, T);
        if (mode == M_TOTALS) n = snprintf(t, sizeof t, "Totals of %d %s%s", vn, recs(vn), TOT.more ? " (more groups than fit)" : "");
        else if (mode == M_FORM && form_row >= vn) n = snprintf(t, sizeof t, "A new record (%d there)", vn);
        else if (mode == M_FORM) n = snprintf(t, sizeof t, "Record %d of %d", form_row + 1, vn);
        else n = snprintf(t, sizeof t, "%d record%s", vn, vn == 1 ? "" : "s");
        if (Q.ncond) { zq_words(B, &Q, q, sizeof q); n += snprintf(t + n, sizeof t - (size_t)n, " of %d where %s", all, q); }
        if (V.sort >= 0 && V.sort < TP->nf && n < 150) snprintf(t + n, sizeof t - (size_t)n, ", by %s%s", TP->f[V.sort].name, V.desc ? " down" : "");
    }
    label(stat_l, stat_t, sizeof stat_t, t);
}
static void cell_show(void)             /* the line above the grid: the cursor's field's name, its whole text */
{
    int row, right, f = have() ? cell_field(G.cr, G.cc, &row) : -1;
    if (editing || asking) return;
    label(name_l, name_t, sizeof name_t, f >= 0 ? TP->f[f].name : mode == M_TOTALS ? "Totals" : "");
    cell_text(G.cr, G.cc, ebuf, sizeof ebuf, &right);
    form_f->len = (unsigned short)strlen(ebuf);
    form_f->cur = 0;
    form_f->top = 0;
    zt_draw(form_f);
}
static int moving;
static void moved(struct zt_w *w)
{
    (void)w;
    if (mode == M_FORM && G.cc != 1 && !moving) { moving = 1; zt_sheet_goto(grid, G.cr, 1, 0); moving = 0; }
    cell_show();
    if (verbose > 1) say("cursor row %d column %d", G.cr + 1, G.cc + 1);
}
/* the view made again: all rows by the table's sort, or the query's rows; the cursor back on the record `keep` */
static int reopen(unsigned keep)
{
    unsigned t0 = sys_hrtime();
    int r, sf = -1;
    if (!have()) { shape(); zt_draw(grid); return 0; }
    for (int i = 0; i < TP->nf; i++) if (TP->f[i].id == TP->sort) sf = i;
    rc_seq = B->db->seq - 1;            /* (the rows kept are another view's) */
    zv_free(&V);
    zq_totals_free(&TOT);
    Q.table = (u8)TP->id;
    Q.sort = sf < 0 ? 0 : TP->sort;
    Q.desc = TP->desc;
    B->step = step;
    r = Q.ncond ? zv_run(&V, B, &Q) : zv_open(&V, B, T, sf, TP->desc);
    if (r >= 0 && mode == M_TOTALS) r = zq_totals(B, &V, Q.group, &TOT);
    work_done();
    if (r < 0) {
        info(r == -EINTR ? ZTI_INFO : ZTI_ERROR, 0, r == -EINTR ? "Stopped: all records are shown" : "%s", zb_why(r));
        Q.ncond = 0;
        if (mode == M_TOTALS) mode = M_TABLE;
        if (!have() || zv_open(&V, B, T, -1, 0) < 0) memset(&V, 0, sizeof V);
    }
    shape();
    if (keep && mode != M_TOTALS) {
        int len, row;
        u8 *rec = malloc(ZB_REC);
        if (rec && (len = zb_read(B, T, keep, rec, ZB_REC)) >= 0 && (row = zv_row(&V, keep, rec, len)) >= 0) {
            if (mode == M_FORM) form_row = row; else { G.cr = G.ar = row; if (row < G.top || row >= G.top + zt_sheet_page(grid, 0)) G.top = row > 3 ? row - 3 : 0; }
        }
        free(rec);
    }
    zt_draw(grid);
    cell_show();
    if (Q.ncond || mode == M_TOTALS) say("%s: %d of %d records in %u ms", mode == M_TOTALS ? "totals" : "query", vn, zb_count(B, T), (sys_hrtime() - t0) / 709u);
    return r;
}
static unsigned cur_id(void)            /* the record under the cursor (0: none, or a new one) */
{
    int len;
    unsigned id = 0;
    row_rec(mode == M_FORM ? form_row : G.cr, &len, &id);
    return mode == M_TOTALS ? 0 : id;
}
static void table_show(int t)
{
    T = B && t >= 0 && t < B->nt ? t : -1;
    memset(&Q, 0, sizeof Q);
    if (mode == M_TOTALS) mode = M_TABLE;
    G.cr = G.cc = G.ar = G.ac = G.top = G.left = 0;
    form_row = 0;
    if (mode == M_FORM) G.cc = G.ac = 1;
    tabs_show();
    reopen(0);
    if (have()) say("table %s: %d records, %d fields", TP->name, vn, TP->nf);
}

/* ================================================================ undo: the records as they were */
struct ustep { struct ustep *next; unsigned tid, id, group; int oldn, newn; u8 d[]; };     /* d: the old bytes, then the new (n -1: no record) */
static struct ustep *undo_s, *redo_s;
static unsigned ugroup;
static int ubytes;
#define UMAX (256 << 10)
static void ufree(struct ustep **s) { while (*s) { struct ustep *n = (*s)->next; free(*s); *s = n; } }
static void umove(struct ustep **from, struct ustep **to, int n)        /* the n last steps, the last first */
{
    while (n-- > 0 && *from) { struct ustep *u = *from; *from = u->next; u->next = *to; *to = u; }
}
static void udrop(unsigned group)       /* the steps of a group that was not saved */
{
    while (undo_s && undo_s->group == group) {
        struct ustep *u = undo_s;
        undo_s = u->next;
        ubytes -= (u->oldn > 0 ? u->oldn : 0) + (u->newn > 0 ? u->newn : 0) + 32;
        free(u);
    }
}
static void upush(struct ustep **s, unsigned id, const u8 *old, int oldn, const u8 *new, int newn)
{
    int a = oldn > 0 ? oldn : 0, b = newn > 0 ? newn : 0;
    struct ustep *u = malloc(sizeof *u + (size_t)(a + b));
    if (!u) return;
    *u = (struct ustep){ *s, TP->id, id, ugroup, oldn, newn };
    if (a) memcpy(u->d, old, (size_t)a);
    if (b) memcpy(u->d + a, new, (size_t)b);
    *s = u;
    if (s != &undo_s) return;
    ubytes += a + b + 32;
    while (ubytes > UMAX) {             /* the oldest go */
        struct ustep **p = &undo_s;
        while ((*p)->next) p = &(*p)->next;
        if (*p == u) break;
        ubytes -= ((*p)->oldn > 0 ? (*p)->oldn : 0) + ((*p)->newn > 0 ? (*p)->newn : 0) + 32;
        free(*p);
        *p = 0;
    }
}
/* a record written (n -1: removed), remembered for undo -> 0, or the failure (said) */
static int put(unsigned *id, const u8 *rec, int n)
{
    u8 *old = 0;
    int oldn = -1, r;
    if (*id && (oldn = zb_read(B, T, *id, 0, 0)) != -ENOENT) {
        if (oldn >= 0) oldn = !(old = malloc((size_t)oldn + 1)) ? -ENOMEM : zb_read(B, T, *id, old, oldn);
        if (oldn < 0) {                 /* (what it was must be known, or Undo would take the record away) */
            info(ZTI_ERROR, 0, "Not saved: %s", zb_why(oldn));
            free(old);
            if (B->db->tx) B->db->err = B->db->err ? B->db->err : oldn;
            return oldn;
        }
    }
    r = n < 0 ? zb_delete(B, T, *id) : zb_write(B, T, id, rec, n);
    if (r < 0) info(ZTI_ERROR, 0, "Not saved: %s", zb_why(r));
    else { upush(&undo_s, *id, old, old ? oldn : -1, rec, n); ufree(&redo_s); }
    free(old);
    return r;
}
static void unredo(int redo)
{
    struct ustep **from = redo ? &redo_s : &undo_s, **to = redo ? &undo_s : &redo_s, *u = *from;
    unsigned g, keep = 0;
    int n = 0, t;
    if (!u || !B) { info(ZTI_INFO, 300, redo ? "Nothing to do again" : "Nothing to undo"); return; }
    if ((t = zb_table_find(B, u->tid)) < 0) { ufree(from); return; }
    g = u->group;
    zdb_begin(B->db);
    for (; u && u->group == g; u = *from, n++) {
        int a = u->oldn > 0 ? u->oldn : 0;
        unsigned id = u->id;
        /* undo: the old bytes back; again: the new ones */
        int len = redo ? u->newn : u->oldn, r = len < 0 ? zb_delete(B, t, id) : zb_write(B, t, &id, redo ? u->d + a : u->d, len);
        if (r < 0 && r != -ENOENT) { info(ZTI_ERROR, 0, "%s", zb_why(r)); break; }
        if (len >= 0) keep = id;
        umove(from, to, 1);
    }
    int e = zb_commit(B);
    if (e < 0) { info(ZTI_ERROR, 0, "Not saved: %s", zb_why(e)); umove(to, from, n); n = 0; }
    if (t != T) table_show(t);
    reopen(keep);
    say("%s %d record%s", redo ? "did again" : "undid", n, n == 1 ? "" : "s");
}

/* ================================================================ a field edited in place */
static void redraw_row(int r) { if (mode == M_FORM) zt_draw(grid); else zt_sheet_cells(grid, r, 0, r, G.cols - 1); }
static int commit(void)                 /* the edited text taken -> 0: it is wrong and stays open */
{
    int row, len = 0, n, f;
    unsigned id = 0, t0 = sys_hrtime();
    struct zval v;
    if (!editing) return 1;
    if (!have() || (f = cell_field(G.cr, G.cc, &row)) < 0) { editing = 0; zt_sheet_edit(grid, 0, 0, 0); return 1; }
    const u8 *old = row_rec(row, &len, &id);
    if (zb_parse(B, TP, &TP->f[f], ebuf, (int)strlen(ebuf), &v, 0, 0) < 0) {
        info(ZTI_ERROR, 0, "%s", B->why);
        zt_sheet_edit(grid, ebuf, sizeof ebuf, 1);
        win->focus = grid;
        return 0;
    }
    editing = 0;
    zt_sheet_edit(grid, 0, 0, 0);
    if (win->focus == form_f) win->focus = grid;
    if (bar->group == ZTI_ERROR && !(bar->flags & ZWF_HIDE)) zt_info(bar, 0, 0, 0, 0, 0);
    if (old) memcpy(wrec, old, (size_t)len);
    if (TP->f[f].kind == ZFK_CHOICE && v.kind) zb_choice_add(B, T, f, v.s, v.n);
    n = zr_set(wrec, len, ZB_REC, TP->f[f].id, &v);
    if (n < 0) { info(ZTI_ERROR, 0, "The record would be larger than %d bytes", ZB_REC); cell_show(); return 1; }
    if ((old && n == len && !memcmp(old, wrec, (size_t)n)) || (!old && !n)) { cell_show(); return 1; }
    ugroup++;
    if (put(&id, wrec, n) < 0) { cell_show(); return 1; }
    int was = vn, at = row;
    if (V.ids) {                        /* a query's rows: the record stays where it is shown; a new one goes last */
        if (!old) { unsigned *p = realloc(V.ids, (size_t)(V.n + 1) * sizeof *p); if (p) { V.ids = p; p[V.n++] = id; } }
    } else at = zv_row(&V, id, wrec, n);
    shape();
    if (at >= 0 && at != row) {
        if (mode == M_FORM) form_row = at; else { moving = 1; zt_sheet_goto(grid, at, G.cc, 0); moving = 0; }
        zt_draw(grid);
    } else if (vn != was) zt_draw(grid);
    else redraw_row(G.cr);
    cell_show();
    if (verbose) { char s[80]; int right; cell_text(G.cr, G.cc, s, sizeof s, &right); say("record %u %s '%.60s' shows '%s' in %u ms", id, TP->f[f].name, ebuf, s, (sys_hrtime() - t0) / 709u); }
    return 1;
}
static void leave(void)
{
    if (!editing) return;
    editing = 0;
    zt_sheet_edit(grid, 0, 0, 0);
    if (win->focus == form_f) win->focus = grid;
    if (!(bar->flags & ZWF_HIDE)) zt_info(bar, 0, 0, 0, 0, 0);
    cell_show();
}
static void begin(int fresh)
{
    int row, f;
    if (editing || !have()) return;
    if ((f = cell_field(G.cr, G.cc, &row)) < 0) { if (mode == M_TOTALS) info(ZTI_INFO, 300, "Totals are not typed in: Esc shows the records"); return; }
    if (TP->f[f].kind == ZFK_CALC) { info(ZTI_INFO, 300, "%s is calculated", TP->f[f].name); return; }
    if (fresh) ebuf[0] = 0;
    else {                              /* the text as it is typed: a number without its padding zeros stays as shown */
        int len, right;
        const u8 *rec = row_rec(row, &len, 0);
        if (rec) cell_text(G.cr, G.cc, ebuf, sizeof ebuf, &right); else ebuf[0] = 0;
    }
    editing = 1;
    typed_in = fresh;
    zt_sheet_edit(grid, ebuf, sizeof ebuf, 0);
}
static void on_typed(struct zt_w *w)    /* the text edited in the cell: the line shows it too, drawn as far as it goes or went */
{
    static int was;
    (void)w;
    if (!editing) return;
    form_f->len = grid->len;
    form_f->cur = grid->cur;
    if (win->focus == form_f) return;
    int n = form_f->top ? form_f->w : zt_textw(ZF_UI, ebuf, form_f->len) + 4 * zt_th.unit + 4, m = n > was ? n : was;
    was = n;
    zt_draw_part(form_f, form_f->x, form_f->y, m < form_f->w ? m : form_f->w, form_f->h);
}
static int on_ended(struct zt_w *w, int how) { (void)w; (void)how; return commit(); }
static void choose_value(void);
static void on_open(struct zt_w *w)
{
    int row, f = have() ? cell_field(G.cr, G.cc, &row) : -1;
    (void)w;
    if (f >= 0 && (TP->f[f].kind == ZFK_CHOICE || TP->f[f].kind == ZFK_LINK)) choose_value(); else begin(0);
}
static void on_resize(struct zt_w *w, int c, int px)
{
    int d = zt_font[ZF_UI].adv['0'], u;
    (void)w;
    if (!have() || mode != M_TABLE || c >= TP->nf) return;
    if (px == 0) { zb_table_save(B, T); return; }       /* let go: kept */
    if (px == -1) {                     /* a double click: what the rows shown need */
        static char t[600];
        int most = zt_textw(ZF_SMALL, TP->f[c].name, (int)strlen(TP->f[c].name)) + 12, right;
        for (int r = G.top; r < G.top + 60 && r < vn; r++) { int v = zt_textw(ZF_UI, t, cell_text(r, c, t, sizeof t, &right)); if (v > most) most = v; }
        u = ((most + zt_th.unit + 1) * 8 + d - 1) / d;
    } else u = ((px - 2 * zt_th.unit) * 8 + d / 2) / d;
    TP->f[c].width = (u16)(u < 16 ? 16 : u > 1200 ? 1200 : u);
    if (px == -1) { zb_table_save(B, T); zt_draw(grid); }
}

/* ================================================================ a list to pick from, in a window of its own */
static struct zt_win *pwin;
static struct zt_w *plist;
static char **pitem;
static int pn, pcap;
static void (*pdone)(int i);
static const char *p_item(struct zt_w *w, int i) { (void)w; return i < pn ? pitem[i] : ""; }
static void pick_add(const char *t)
{
    if (pn == pcap) { char **p = realloc(pitem, (size_t)(pcap = pcap * 2 + 32) * sizeof *p); if (!p) { pcap = pn; return; } pitem = p; }
    if ((pitem[pn] = malloc(strlen(t) + 1))) strcpy(pitem[pn++], t);
}
static void pick_end(int i)
{
    void (*f)(int) = pdone;
    if (pwin) zt_close(pwin);
    pwin = 0;
    pdone = 0;
    if (i >= 0 && i < pn && f) f(i);
    for (int k = 0; k < pn; k++) free(pitem[k]);
    pn = 0;
    if (win) win->focus = grid;
}
static void p_ok(struct zt_w *w) { (void)w; pick_end(plist->value); }
static void p_cancel(struct zt_w *w) { (void)w; pick_end(-1); }
static void p_closed(struct zt_win *w) { (void)w; pick_end(-1); }
static void p_key(struct zt_win *w, int code) { (void)w; if (code == 0x45) pick_end(-1); }
static void pick(const char *title, void (*done)(int), int sel)    /* the items were added before */
{
    if (pwin || !pn) { for (int k = 0; k < pn; k++) free(pitem[k]); pn = 0; return; }
    struct zt_w *root = zt_vbox(), *r;
    plist = zt_add(root, zt_list(pn, p_item, p_ok));
    plist->flags |= ZWF_GROW | ZWF_FILL;
    plist->value = sel >= 0 && sel < pn ? sel : 0;
    zt_rows(plist, pn < 4 ? 4 : pn > (dpy_h < 300 ? 7 : 12) ? (dpy_h < 300 ? 7 : 12) : pn);
    r = zt_add(root, zt_hbox());
    zt_add(r, zt_space());
    zt_add(r, zt_button("Cancel", p_cancel));
    zt_add(r, zt_button("Choose", p_ok))->flags |= ZWF_DEFAULT;
    pdone = done;
    if (!(pwin = zt_window(title, root, 0, 0))) { pick_end(-1); return; }
    pwin->close = p_closed;
    pwin->key = p_key;
    pwin->focus = plist;
    say("pick %s: %d", title, pn);
}

/* ================================================================ a question answered in the line above the grid */
enum { Q_NONE, Q_FIND, Q_GOTO, Q_TABLE, Q_TRENAME, Q_FIELD, Q_FRENAME, Q_CHOICES, Q_PLACES, Q_CONTAINS, Q_QSAVE, Q_NEWCHOICES };
static char findt[80], newname[ZB_NAME];
static int newkind, newtab;
static void ask(int q, const char *text, const char *words)
{
    leave();
    asking = q;
    snprintf(ebuf, sizeof ebuf, "%s", text);
    form_f->len = form_f->cur = (unsigned short)strlen(ebuf);
    form_f->top = 0;
    form_f->xflags |= ZWX_ALL;
    win->focus = form_f;
    label(name_l, name_t, sizeof name_t, words);
    zt_draw(form_f);
}
static void answered(void)
{
    asking = 0;
    ebuf[0] = 0;
    form_f->xflags &= (u8)~ZWX_ALL;
    win->focus = grid;
    cell_show();
}
static void failed(int r) { if (r < 0) info(ZTI_ERROR, 0, "%s", r == -EINVAL ? "A name has 1 to 31 letters" : zb_why(r)); }
static int cur_field(void) { int row; return have() ? cell_field(G.cr, mode == M_FORM ? 1 : G.cc, &row) : -1; }
static void schema_changed(void) { ufree(&undo_s); ufree(&redo_s); ubytes = 0; shape(); tabs_show(); reopen(0); }

/* ---- find ---- */
static u8 *fbits;
static unsigned fnbits, fseq;
static int fcount;
static void find_next(void)
{
    if (!have() || mode == M_TOTALS) return;
    if (!findt[0]) { ask(Q_FIND, "", "Find"); return; }
    if (!fbits || fseq != B->db->seq) {
        unsigned t0 = sys_hrtime();
        free(fbits);
        fbits = 0;
        B->step = step;
        fcount = zb_find(B, T, findt, &fbits, &fnbits);
        work_done();
        if (fcount < 0) { fbits = 0; if (fcount != -EINTR) failed(fcount); return; }
        fseq = B->db->seq;
        say("find '%s': %d records in %u ms", findt, fcount, (sys_hrtime() - t0) / 709u);
    }
    int at = mode == M_FORM ? form_row : G.cr, row = zv_next(&V, at, 1, fbits, fnbits);
    if (row < 0) row = zv_next(&V, -1, 1, fbits, fnbits);       /* round to the top */
    if (row < 0) { info(ZTI_INFO, 400, "\"%s\" is in no record shown", findt); return; }
    if (mode == M_FORM) { form_row = row; shape(); zt_draw(grid); cell_show(); } else zt_sheet_goto(grid, row, G.cc, 0);
    say("found row %d (%d records have it)", row + 1, fcount);
}

/* ---- queries ---- */
static void add_cond(int op, const char *text)
{
    int f = cur_field();
    if (f < 0 || mode == M_TOTALS) return;
    if (Q.ncond >= ZB_CONDS) { info(ZTI_INFO, 500, "A query takes %d conditions: Query - Show all begins again", ZB_CONDS); return; }
    if (strlen(text) >= sizeof Q.c[0].text) { info(ZTI_INFO, 500, "A condition takes %d bytes of text: use \"has\" with a part of it", (int)sizeof Q.c[0].text - 1); return; }
    struct zcond *c = &Q.c[Q.ncond++];
    c->fid = TP->f[f].id;
    c->op = (u8)op;
    snprintf(c->text, sizeof c->text, "%s", text);
    Q.id = 0;
    G.cr = G.ar = G.top = 0;
    form_row = 0;
    reopen(0);
}
static void cond_here(int op)
{
    static char t[600];
    int right, n = cell_text(G.cr, G.cc, t, sizeof t, &right);
    if (!n) op = op == ZO_NOT ? ZO_FULL : ZO_EMPTY;
    add_cond(op, t);
}
static void query_picked(int i)
{
    int t = i < B->nq ? zb_table_find(B, B->q[i]->table) : -1;
    if (t < 0) return;
    T = t;
    Q = *B->q[i];
    mode = Q.totals ? M_TOTALS : mode == M_TOTALS ? M_TABLE : mode;
    TP->sort = Q.sort;
    TP->desc = Q.desc;
    G.cr = G.cc = G.ar = G.ac = G.top = G.left = 0;
    form_row = 0;
    tabs_show();
    reopen(0);
    say("query %s", Q.name);
}
static void sort_by(int dir)            /* 0: as entered */
{
    int f = cur_field();
    unsigned id = cur_id(), t0 = sys_hrtime();
    if (!have() || mode == M_TOTALS || (dir && f < 0)) return;
    TP->sort = dir ? TP->f[f].id : 0;
    TP->desc = dir < 0;
    zb_table_save(B, T);
    reopen(id);
    say("sorted by %s%s in %u ms (%d heaps of keys sorted for a new index)", dir ? TP->f[f].name : "nothing", dir < 0 ? " down" : "", (sys_hrtime() - t0) / 709u, zb_heaps);
    zb_heaps = 0;
}

/* ---- records ---- */
static void set_text(const char *s)     /* the cursor's field gets this text */
{
    if (editing && !commit()) return;
    snprintf(ebuf, sizeof ebuf, "%s", s);
    editing = 1;
    commit();
}
static void new_record(void)
{
    if (!can_add()) { if (have() && !TP->nf) info(ZTI_INFO, 500, "The table has no fields yet: Table - Add a field"); return; }
    if (mode == M_FORM) { form_row = vn; G.cr = G.ar = 0; shape(); zt_draw(grid); cell_show(); }
    else zt_sheet_goto(grid, vn, 0, 0);
}
static int del_r0, del_r1;
static void delete_now(void)
{
    int k = del_r1 - del_r0 + 1, done = 0;
    unsigned *ids = malloc((size_t)k * sizeof *ids);
    if (!ids) { failed(-ENOMEM); return; }
    for (int r = del_r0; r <= del_r1; r++) if (zv_id(&V, r, &ids[done]) == 1) done++;
    ugroup++;
    zdb_begin(B->db);
    for (int i = 0; i < done; i++) {
        if (k > 500) { if (zb_delete(B, T, ids[i]) < 0) break; }       /* (too many to keep for undo: said before) */
        else if (put(&ids[i], 0, -1) < 0) break;
    }
    int r = zb_commit(B);
    if (r < 0) { udrop(ugroup); done = 0; }
    if (k > 500) { ufree(&undo_s); ufree(&redo_s); ubytes = 0; }
    free(ids);
    if (r < 0) failed(r);
    if (mode == M_FORM && form_row >= vn - done && form_row) form_row--;
    G.ar = G.cr = del_r0;
    reopen(0);
    say("deleted %d record%s", done, done == 1 ? "" : "s");
}
static void del_answer(struct zt_w *w) { int v = w->value; zt_info(bar, 0, 0, 0, 0, 0); win->focus = grid; if (v == 0) delete_now(); }
static void delete_records(void)
{
    static const char *const b[] = { "Delete", "Cancel" };
    static char t[120];
    if (!have() || mode == M_TOTALS) return;
    del_r0 = mode == M_FORM ? form_row : G.cr < G.ar ? G.cr : G.ar;
    del_r1 = mode == M_FORM ? form_row : G.cr < G.ar ? G.ar : G.cr;
    if (del_r1 >= vn) del_r1 = vn - 1;
    if (del_r0 > del_r1) return;
    if (del_r0 == del_r1) { delete_now(); return; }
    snprintf(t, sizeof t, "Delete %d records?%s", del_r1 - del_r0 + 1, del_r1 - del_r0 >= 500 ? " So many cannot be brought back by Undo." : "");
    zt_info(bar, ZTI_WARN, t, b, 2, del_answer);
}
static void form_step(int d)
{
    if (editing && !commit()) return;
    if (form_row + d < 0 || form_row + d > vn - !can_add()) return;
    form_row += d;
    shape();
    zt_draw(grid);
    cell_show();
}
static void set_mode(int m)
{
    if (!have() || m == mode) return;
    unsigned id = cur_id();
    if (mode == M_TABLE) form_row = G.cr;
    int was = mode;
    mode = m;
    G.top = G.left = 0;
    if (m == M_FORM) { G.cr = G.ar = 0; G.cc = G.ac = 1; }
    else { G.cr = G.ar = was == M_FORM ? form_row : 0; G.cc = G.ac = 0; if (G.cr > 5) G.top = G.cr - 5; }
    if (was == M_TOTALS || m == M_TOTALS) reopen(id); else { shape(); zt_draw(grid); cell_show(); }
    say("view %s", m == M_FORM ? "form" : m == M_TOTALS ? "totals" : "table");
}

/* ---- a choice's or a link's value from a list ---- */
static unsigned *link_ids;
static void value_picked(int i)
{
    char t[24];
    if (link_ids) { snprintf(t, sizeof t, "#%u", link_ids[i]); set_text(t); } else set_text(pitem[i]);
    free(link_ids);
    link_ids = 0;
}
static void choose_value(void)
{
    int f = cur_field(), n = 0;
    static char t[200];
    if (f < 0) return;
    struct zfield *F = &TP->f[f];
    if (editing) leave();
    free(link_ids);
    link_ids = 0;
    if (F->kind == ZFK_CHOICE) for (const char *c = F->choices; c && *c; c += strlen(c) + 1) pick_add(c);
    else if (F->kind == ZFK_LINK) {
        struct zview v;
        int tt = zb_table_find(B, F->tab), sf = -1;
        unsigned id;
        u8 *rec = malloc(ZB_REC);
        if (tt < 0 || !rec) { free(rec); info(ZTI_ERROR, 0, "%s links to a table that is gone", F->name); return; }
        for (int i = 0; i < B->t[tt]->nf; i++) if (B->t[tt]->f[i].id == F->show) sf = i;
        if (sf < 0 || zv_open(&v, B, tt, sf, 0) < 0) { free(rec); return; }
        n = zv_count(&v);
        if (n > 500) info(ZTI_INFO, 800, "%s has %d records: the first 500 are listed; type a name's beginning for the others", B->t[tt]->name, n);
        link_ids = malloc(500 * sizeof *link_ids);
        for (int r = 0; link_ids && r < n && r < 500 && zv_id(&v, r, &id) == 1; r++) {
            int len = zb_read(B, tt, id, rec, ZB_REC);
            if (len < 0) continue;
            zb_text(B, B->t[tt], &B->t[tt]->f[sf], rec, len, t, sizeof t);
            link_ids[pn] = id;
            pick_add(t);
        }
        zv_free(&v);
        free(rec);
        if (!pn) info(ZTI_INFO, 600, "%s has no records yet", B->t[tt]->name);
    } else { begin(0); return; }
    pick(F->name, value_picked, -1);
}

/* ---- tables and fields ---- */
static const u8 kinds[] = { ZFK_TEXT, ZFK_NUM, ZFK_DATE, ZFK_BOOL, ZFK_CHOICE, ZFK_LONG, ZFK_LINK };
static void field_make(const char *choices)
{
    int show = newkind == ZFK_LINK && newtab >= 0 && B->t[newtab]->nf ? B->t[newtab]->f[0].id : 0;
    int r = zb_field_add(B, T, newname, newkind, choices, choices ? (int)strlen(choices) : 0, newkind == ZFK_LINK ? (int)B->t[newtab]->id : 0, show);
    failed(r);
    if (r < 0) return;
    schema_changed();
    if (mode == M_TABLE) zt_sheet_goto(grid, G.cr, r, 0);
    say("field %s (%s) added", newname, zb_kindname[newkind]);
}
static int link_tabs[ZB_TABLES];
static void link_picked(int i) { newtab = link_tabs[i]; field_make(0); }
static void kind_picked(int i)
{
    newkind = kinds[i];
    if (newkind == ZFK_CHOICE) { ask(Q_NEWCHOICES, "", "Choices, commas between"); return; }
    if (newkind != ZFK_LINK) { field_make(0); return; }
    int n = 0;
    for (int t = 0; t < B->nt; t++) if (t != T && B->t[t]->nf) { link_tabs[n++] = t; pick_add(B->t[t]->name); }
    if (!n) { info(ZTI_INFO, 800, "A link needs another table with a field: its first field is what the link shows"); return; }
    pick("Link to a record of", link_picked, 0);
}
static void rekind_picked(int i)
{
    int f = cur_field(), r;
    if (f < 0) return;
    failed(r = zb_field_set(B, T, f, 0, kinds[i]));
    if (r >= 0) { schema_changed(); say("field %s is now %s", TP->f[f].name, zb_kindname[kinds[i]]); }
}
static void pick_kind(int all, void (*done)(int))
{
    for (int i = 0; i < (all ? 7 : 6); i++) pick_add(zb_kindname[kinds[i]]);
    pick("The field's kind", done, 0);
}
static void template_picked(int i)
{
    int n = B->nt, r = zb_template(B, i);
    failed(r);
    tabs_show();
    if (r >= 0) table_show(n < B->nt ? B->nt - 1 : T);
}
static int gone_what;
static void gone_answer(struct zt_w *w)
{
    int v = w->value, r, f = cur_field();
    zt_info(bar, 0, 0, 0, 0, 0);
    win->focus = grid;
    if (v || !have()) return;
    if (gone_what) { failed(r = zb_table_del(B, T)); ufree(&undo_s); ufree(&redo_s); if (r >= 0) table_show(T < B->nt ? T : B->nt - 1); return; }
    if (f < 0) return;
    failed(zb_field_del(B, T, f));
    schema_changed();
}
static void ask_gone(int table)
{
    static const char *const b[] = { "Remove", "Cancel" };
    static char t[160];
    int f = cur_field();
    if (!have() || (!table && f < 0)) return;
    gone_what = table;
    if (table) snprintf(t, sizeof t, "Remove the table %s and its %d %s? This is not undone.", TP->name, zb_count(B, T), recs(zb_count(B, T)));
    else snprintf(t, sizeof t, "Remove the field %s from all %d %s? This is not undone.", TP->f[f].name, zb_count(B, T), recs(zb_count(B, T)));
    zt_info(bar, ZTI_WARN, t, b, 2, gone_answer);
}
static void take_answer(void)
{
    static char t[ZB_CHOICES + 2];
    int q = asking, f, r = 0;
    snprintf(t, sizeof t, "%s", ebuf);
    answered();
    f = cur_field();
    switch (q) {
    case Q_FIND: snprintf(findt, sizeof findt, "%s", t); free(fbits); fbits = 0; if (t[0]) find_next(); break;
    case Q_GOTO: r = atoi(t); if (r >= 1 && r <= G.rows) { if (mode == M_FORM) { form_row = r - 1 > vn ? vn : r - 1; shape(); zt_draw(grid); cell_show(); } else zt_sheet_goto(grid, r - 1, G.cc, 0); } r = 0; break;
    case Q_TABLE: if ((r = zb_table_add(B, t)) >= 0) { table_show(r); info(ZTI_INFO, 800, "The table %s is there: Table - Add a field gives it its fields", t); } break;
    case Q_TRENAME: if (have() && (r = zb_table_rename(B, T, t)) >= 0) tabs_show(); break;
    case Q_FIELD:
        if (!t[0] || strlen(t) >= ZB_NAME) { r = -EINVAL; break; }
        strcpy(newname, t);
        pick_kind(1, kind_picked);
        break;
    case Q_NEWCHOICES: field_make(t); break;
    case Q_FRENAME: if (f >= 0 && (r = zb_field_set(B, T, f, t, 0)) >= 0) schema_changed(); break;
    case Q_CHOICES: if (f >= 0 && (r = zb_choices_set(B, T, f, t, (int)strlen(t))) >= 0) say("choices of %s set", TP->f[f].name); break;
    case Q_PLACES:
        if (f < 0) break;
        TP->f[f].dec = t[0] >= '0' && t[0] <= '9' && atoi(t) <= 12 ? (u8)atoi(t) : 255;
        r = zb_table_save(B, T);
        zt_draw(grid);
        break;
    case Q_CONTAINS: if (t[0]) add_cond(ZO_HAS, t); break;
    case Q_QSAVE:
        snprintf(Q.name, sizeof Q.name, "%.31s", t);
        Q.totals = mode == M_TOTALS;
        if ((r = zq_save(B, &Q)) >= 0) { info(ZTI_OK, 400, "The query %s is kept: Query - Saved queries opens it", Q.name); r = 0; }
        break;
    }
    failed(r);
}

/* ================================================================ files */
static void start_bar(void);
static int open_db(const char *p, int create)
{
    struct zdb_io io = { f_read, f_write, f_sync, 0 };
    int err = 0;
    unsigned t0 = sys_hrtime();
    leave();
    if (B) close_db();
    ufree(&undo_s); ufree(&redo_s); ubytes = 0;
    static char full[256];              /* (its own name, not a link's: the journal and the lock lie beside the file itself) */
    if (strlen(p) >= sizeof path) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), zstrerror(-ENAMETOOLONG)); goto none; }
    if (zrealpath(p, full, sizeof full) >= 0) p = full;
    snprintf(F.jpath, sizeof F.jpath, "%s-j", p);
    snprintf(F.lpath, sizeof F.lpath, "%s-l", p);
    if ((F.fd[0] = sys_open(p, O_RDWR | (create ? O_CREAT : 0))) < 0) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), zwhy("not opened")); goto none; }
    if ((err = lock()) < 0) {
        info(ZTI_ERROR, 0, err == -EBUSY ? "%s is open in another Base window" : "%s: %s", base_of(p), zstrerror(err));
        sys_close(F.fd[0]);
        F.fd[0] = -1;
        goto none;
    }
    F.fd[1] = sys_open(F.jpath, O_RDWR);
    if (F.fd[1] < 0 && F.fd[1] != -ENOENT) {    /* (a journal that is there and cannot be read may hold the half of a step) */
        info(ZTI_ERROR, 0, "%s: %s", base_of(F.jpath), zstrerror(F.fd[1]));
        sys_close(F.fd[0]);
        F.fd[0] = F.fd[1] = -1;
        sys_unlink(F.lpath);
        goto none;
    }
    if (!(B = zb_open(&io, cache_pages, create, sys_hrtime() ^ (unsigned)sys_time(), &err))) {
        info(ZTI_ERROR, 0, "%s: %s", base_of(p), err == -ENOENT ? "an empty file" : zb_why(err));
        for (int i = 0; i < 2; i++) { if (F.fd[i] >= 0) sys_close(F.fd[i]); F.fd[i] = -1; }
        sys_unlink(F.lpath);
        goto none;
    }
    B->point = point;
    B->today = today;
    snprintf(path, sizeof path, "%s", p);
    show_title();
    zx_setting_set("last", path);
    say("opened %s: %d tables, %u pages in %u ms (cache %d pages)", base_of(p), B->nt, B->db->npages, (sys_hrtime() - t0) / 709u, cache_pages);
    table_show(B->nt ? 0 : -1);
    if (!B->nt && !create) info(ZTI_INFO, 0, "The database is empty: Table - New table, or From a template");
    return 0;
none:
    show_title();
    table_show(-1);
    start_bar();
    return -1;
}
static int new_tpl = -1;
static void created(const char *p)
{
    char t[256];
    struct ustat st;
    if (!p) { start_bar(); return; }
    snprintf(t, sizeof t, "%s%s", p, strstr(base_of(p), ".zbase") ? "" : ".zbase");
    if (sys_stat(t, &st) >= 0 && st.size) { info(ZTI_ERROR, 0, "%s is there already: open it, or choose another name", base_of(t)); return; }
    if (open_db(t, 1) < 0) return;
    if (new_tpl >= 0 && new_tpl < 3) { failed(zb_template(B, new_tpl)); table_show(B->nt ? B->nt - 1 : -1); }
    else info(ZTI_INFO, 0, "An empty database: Table - New table makes its first table");
}
static const char *dir_now(void)
{
    static char d[256];
    if (path[0] && strrchr(path, '/')) { snprintf(d, sizeof d, "%s", path); char *s = strrchr(d, '/'); s[s == d] = 0; return d; }
    const char *h = getenv("HOME");
    return h ? h : "/";
}
static void start_new(int v)             /* 0-2: a template; 3: empty */
{
    static const char *const names[4] = { "addresses.zbase", "collection.zbase", "inventory.zbase", "database.zbase" };
    new_tpl = v < 3 ? v : -1;
    zt_choose("Keep the new database as", dir_now(), names[v > 3 ? 3 : v], 1, created);
}
static void opened(const char *p) { if (p) open_db(p, 0); else if (!B) start_bar(); }
static void start_answer(struct zt_w *w)
{
    int v = w->value;
    zt_info(bar, 0, 0, 0, 0, 0);
    win->focus = grid;
    if (v == 0) { for (int i = 0; i < 3; i++) pick_add(zb_templates[i]); pick("A new database from a template", start_new, 0); }
    else if (v == 1) start_new(3);
    else zt_choose("Open a database", dir_now(), 0, 0, opened);
}
static void start_bar(void)
{
    static const char *const b[] = { "From a template", "Empty", "Open..." };
    if (B) return;
    static char t[340];                 /* why the one asked for did not open stands before the question */
    if (!(bar->flags & ZWF_HIDE) && bar->nlab) return;          /* (asked already) */
    int bad = !(bar->flags & ZWF_HIDE) && bar->group == ZTI_ERROR && bar->text;
    if (bad) snprintf(t, sizeof t, "%s. Instead:", bar->text);
    zt_info(bar, bad ? ZTI_ERROR : ZTI_INFO, bad ? t : "No database is open. A new one:", b, 3, start_answer);
}
static int rd_fd(void *ctx, char *p, int cap) { return sys_read(*(int *)ctx, p, (u32)cap); }
static int wr_fd(void *ctx, const char *p, int n) { int r = sys_write(*(int *)ctx, p, (u32)n); return r < 0 ? r : r == n ? 0 : -ENOSPC; }
struct mem { const char *p; int n, at; };
static int rd_mem(void *ctx, char *p, int cap) { struct mem *m = ctx; int k = m->n - m->at < cap ? m->n - m->at : cap; memcpy(p, m->p + m->at, (size_t)k); m->at += k; return k; }
/* the part that knows sheets: loaded for the job, given back */
extern const unsigned long sheetsimp_n, sheetsimp_hash;
extern char *const sheetsimp_tab[];
static void bx_step(int pct) { char t[60]; snprintf(t, sizeof t, "Working: %d%%", pct); zt_info(bar, ZTI_INFO, t, 0, 0, 0); zt_step(0); }
static int bridge(struct bxjob *j)
{
    static const struct zpart_imports imp = { &sheetsimp_n, &sheetsimp_hash, sheetsimp_tab, 0 };
    const char *w;
    basex_fn (*start)(void) = (basex_fn (*)(void))zpart_load(SHEETS_PART, &imp, &w);
    if (!start) { snprintf(j->why, sizeof j->why, SHEETS_PART " %s (the package zenith-base brings it)", w); return -ENOENT; }
    busy = 1;
    j->step = bx_step;
    int r = start()(j);
    zpart_unload((void *)start);
    busy = 0;
    zt_info(bar, 0, 0, 0, 0, 0);
    return r;
}
static int bx_cell(int r, int c, struct zval *v, char *buf, int cap)
{
    const char *h;
    int row, len, right, f;
    memset(v, 0, sizeof *v);
    v->kind = ZV_TEXT;
    v->s = buf;
    if (r == 0) { head(0, c, &h); v->n = snprintf(buf, (size_t)cap, "%s", h); return v->n > 0; }
    r--;
    if (mode == M_TOTALS || (mode == M_FORM && c == 0)) {
        struct zfield num = { .kind = ZFK_NUM };
        struct zval x;
        v->n = cell_text(r, c, buf, cap, &right);
        if (right && v->n && zb_parse(B, TP, &num, buf, v->n, &x, 0, 0) >= 0) *v = x;
        return v->n > 0 || v->kind != ZV_TEXT;
    }
    if ((f = cell_field(r, c, &row)) < 0) return 0;
    const u8 *rec = row_rec(row, &len, 0);
    if (!rec || !zb_value(B, TP, &TP->f[f], rec, len, v, buf, cap)) return 0;
    if (v->kind == ZV_LINK) { v->kind = ZV_TEXT; v->s = buf; v->n = zb_text(B, TP, &TP->f[f], rec, len, buf, cap); }
    return v->kind != ZV_TEXT || v->n > 0;
}
static int bx_width(int c) { return mode == M_TABLE && c < TP->nf ? field_w(c) : mode == M_FORM ? (c ? 400 : 160) : c ? 104 : 176; }
static int bx_places(int c) { return mode == M_TABLE && c < TP->nf && TP->f[c].kind == ZFK_NUM ? TP->f[c].dec : 255; }
static int out_op, out_kind, out_land;
static void out_to(const char *p)
{
    static const char *const ext[] = { ".zsheet", ".xlsx", ".ods", ".pdf", ".csv" };
    char t[256], name[100];
    unsigned t0 = sys_hrtime();
    int k = out_op == BX_PDF ? 3 : out_op < 0 ? 4 : out_kind, r;
    if (!p || !have()) return;
    snprintf(t, sizeof t, "%s%s", p, strchr(base_of(p), '.') ? "" : ext[k]);
    struct ustat a, b;
    if (strstr(base_of(t), ".zbase") || (!sys_stat(t, &a) && !sys_fstat(F.fd[0], &b) && a.ino == b.ino && a.size == b.size)) {
        info(ZTI_ERROR, 0, "%s is a database: choose another name", base_of(t));
        return;
    }
    if (out_op < 0) {                   /* CSV: straight from the store, any number of rows */
        int fd = sys_open(t, O_WRONLY | O_CREAT | O_TRUNC);
        unsigned t1 = sys_hrtime();
        if (fd < 0) { info(ZTI_ERROR, 0, "%s: %s", base_of(t), zwhy("not written")); return; }
        B->step = step;
        r = zb_csv_out(B, &V, strstr(t, ".tsv") ? '\t' : point == ',' ? ';' : ',', wr_fd, &fd);
        work_done();
        sys_close(fd);
        if (r < 0) info(ZTI_ERROR, 0, "%s: %s", base_of(t), zb_why(r)); else info(ZTI_OK, 400, "%s: %d %s", base_of(t), vn, recs(vn));
        say("csv %s: %d records in %u ms (%u of them the file made)", base_of(t), vn, (sys_hrtime() - t0) / 709u, (t1 - t0) / 709u);
        return;
    }
    snprintf(name, sizeof name, "%s", TP->name);
    struct bxjob j = { out_op, out_kind, out_land, t, name, (mode == M_TABLE ? vn : G.rows) + 1, G.cols, bx_cell, bx_width, bx_places, 0, 0, 0, 0, "" };
    r = bridge(&j);
    if (r) info(ZTI_ERROR, 0, "%s was not written: %s", base_of(t), j.why);
    else if (out_op == BX_PDF) info(ZTI_OK, 600, "%s: %d page%s", base_of(t), j.pages, j.pages == 1 ? "" : "s");
    else info(ZTI_OK, 400, "%s: %d rows", base_of(t), j.rows - 1);
    say("%s %s: %d rows in %u ms%s", out_op == BX_PDF ? "pdf" : "sheet", base_of(t), j.rows - 1, (sys_hrtime() - t0) / 709u, r ? " (failed)" : "");
}
static void out_ask(int op, int kind, int land)
{
    static const char *const ext[] = { ".zsheet", ".xlsx", ".ods", ".pdf", ".csv" };
    char t[80];
    if (!have()) return;
    if (editing && !commit()) return;
    out_op = op; out_kind = kind; out_land = land;
    snprintf(t, sizeof t, "%.60s%s", TP->name, ext[op == BX_PDF ? 3 : op < 0 ? 4 : kind]);
    zt_choose(op == BX_PDF ? land ? "PDF of what is shown, on its side" : "PDF of what is shown" : "Write what is shown as", dir_now(), t, 1, out_to);
}
static void import_from(const char *p)
{
    char name[ZB_NAME];
    const char *e;
    int rows = 0, r, fd;
    unsigned t0 = sys_hrtime();
    if (!p || !B) return;
    snprintf(name, sizeof name, "%.31s", base_of(p));
    if ((e = strrchr(name, '.'))) name[e - name] = 0;
    e = strrchr(base_of(p), '.');
    B->step = step;
    if (e && (!strcmp(e, ".zsheet") || !strcmp(e, ".xlsx") || !strcmp(e, ".ods"))) {
        struct bxjob j = { .op = BX_IMPORT, .path = p };
        if ((r = bridge(&j))) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), j.why); return; }
        struct mem m = { j.csv, j.ncsv, 0 };
        r = zb_csv_in(B, name, rd_mem, &m, &rows);
        free(j.csv);
    } else {
        if ((fd = sys_open(p, O_RDONLY)) < 0) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), zwhy("not opened")); return; }
        r = zb_csv_in(B, name, rd_fd, &fd, &rows);
        sys_close(fd);
    }
    work_done();
    if (r < 0) { info(ZTI_ERROR, 0, "%s: %s", base_of(p), r == -ENOENT ? "nothing in it" : r == -E2BIG ? "a line, a text or its columns (64 at most) are more than Base takes" : zb_why(r)); tabs_show(); reopen(0); return; }
    schema_changed();
    table_show(r);
    info(ZTI_OK, 600, "%d %s read into the new table %s", rows, recs(rows), TP->name);
    say("read %s: %d records, %d fields in %u ms", base_of(p), rows, TP->nf, (sys_hrtime() - t0) / 709u);
}

/* ================================================================ the clipboard: cells as text with tabs between */
static void copy(void)
{
    char *t = malloc(ZB_REC);           /* (a text is never longer than its record) */
    int r0 = G.cr < G.ar ? G.cr : G.ar, r1 = G.cr < G.ar ? G.ar : G.cr, c0 = G.cc < G.ac ? G.cc : G.ac, c1 = G.cc < G.ac ? G.ac : G.cc, n = 0, cap = 4096, right;
    char *o = malloc((size_t)cap);
    if (!have() || !o || !t) { free(o); free(t); return; }
    if (mode == M_TABLE && r1 >= vn) r1 = vn - 1;
    for (int r = r0; r <= r1 && o; r++) for (int c = c0; c <= c1; c++) {
        int k = cell_text(r, c, t, ZB_REC, &right);
        if (n + k + 2 > cap) { char *p = cap > (512 << 10) ? 0 : realloc(o, (size_t)(cap = cap * 2 + k)); if (!p) { free(o); o = 0; info(ZTI_ERROR, 0, "Too much to copy at once"); break; } o = p; }
        for (int i = 0; i < k; i++) o[n++] = t[i] == '\t' || t[i] == '\n' ? ' ' : t[i];
        o[n++] = c == c1 ? '\n' : '\t';
    }
    free(t);
    if (!o) return;
    int r = dpy_clip_set(CLIP_TEXT, o, (unsigned)n);
    free(o);
    if (r < 0) info(ZTI_INFO, 400, "This desktop has no clipboard"); else info(ZTI_OK, 200, "Copied %d row%s", r1 - r0 + 1, r1 == r0 ? "" : "s");
    say("copied %d rows, %d bytes", r1 - r0 + 1, n);
}
static void paste(void)
{
    char ty[16], *t = malloc(65536);
    unsigned len = 0;
    int row = mode == M_FORM ? form_row : G.cr, f0 = cur_field(), bad = 0, done = 0, fresh = 0;
    if (!t || f0 < 0 || dpy_clip_get(ty, t, 65535, &len) < 0 || strcmp(ty, CLIP_TEXT) || !len) { free(t); info(ZTI_INFO, 400, "Nothing to paste here"); return; }
    if (len >= 65535) { free(t); info(ZTI_ERROR, 0, "Too much to paste at once: 64 KB at most"); return; }
    t[len] = 0;
    int lines = 1;
    for (unsigned i = 0; i + 1 < len; i++) lines += t[i] == '\n';
    if (mode == M_FORM) lines = 1;
    unsigned *ids = calloc((size_t)lines, sizeof *ids);        /* the records the rows are now: writing may move them */
    if (!ids) { free(t); return; }
    for (int i = 0; i < lines && row + i < vn; i++) zv_id(&V, row + i, &ids[i]);
    ugroup++;
    zdb_begin(B->db);
    char *line = t;
    for (int i = 0; i < lines && line && *line; i++) {
        char *e = strchr(line, '\n'), *c = line;
        unsigned id = ids[i];
        int rlen = id ? zb_read(B, T, id, wrec, ZB_REC) : 0, n;
        if (e) *e++ = 0;
        if (rlen < 0) rlen = 0, id = 0;
        n = rlen;
        for (int f = f0; c && f < TP->nf; f++) {
            char *x = mode == M_FORM ? 0 : strchr(c, '\t');
            struct zval v;
            if (x) *x++ = 0;
            if (zb_parse(B, TP, &TP->f[f], c, (int)strlen(c), &v, 0, 0) < 0) bad++;
            else { int m = zr_set(wrec, n, ZB_REC, TP->f[f].id, &v); if (m >= 0) n = m; }
            c = x;
        }
        if ((ids[i] || n) && put(&id, wrec, n) < 0) break;
        if (!ids[i] && n) { fresh++; if (V.ids) { unsigned *p = realloc(V.ids, (size_t)(V.n + 1) * sizeof *p); if (p) { V.ids = p; p[V.n++] = id; } } }
        done++;
        line = e;
    }
    free(ids);
    free(t);
    int e = zb_commit(B);
    if (e < 0) {
        udrop(ugroup);
        info(ZTI_ERROR, 0, "Nothing pasted: %s", zb_why(e));
        reopen(0);
        return;
    }
    shape();
    zt_draw(grid);
    cell_show();
    if (bad) info(ZTI_WARN, 0, "Pasted %d rows; %d values were not their field's kind and were left out", done, bad);
    say("pasted %d rows (%d new), %d values refused", done, fresh, bad);
}

/* ================================================================ what the keys and menus do */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_SUP, A_SDOWN, A_SLEFT, A_SRIGHT, A_PGUP, A_PGDN, A_START, A_LAST, A_EDIT, A_ENTER, A_NEXT, A_PREV, A_CANCEL,
       A_CLEAR, A_UNDO, A_REDO, A_COPY, A_PASTE, A_NEWREC, A_DELREC, A_FIND, A_FINDNEXT, A_GOTO, A_CHOOSE, A_SORTUP, A_SORTDOWN, A_SORTNONE, A_ONLY, A_NOT,
       A_ATLEAST, A_ATMOST, A_CONTAINS, A_EMPTY, A_ANY, A_ALL, A_TOTALS, A_TOTALSALL, A_QSAVE, A_QUERIES, A_QDEL, A_FORM, A_NEW, A_OPEN, A_IMPORT, A_CSV, A_SHEET,
       A_XLSX, A_ODS, A_PDF, A_PDFSIDE, A_CLOSE, A_TABLE, A_TEMPLATE, A_TRENAME, A_TDEL, A_FIELD, A_FRENAME, A_FKIND, A_CHOICES, A_PLACES, A_FLEFT, A_FRIGHT,
       A_FDEL, A_TNEXT, A_TPREV, A_TOOLS, A_FIT, A_HELP, A_N };
static const char *const actname[A_N] = { "none", "up", "down", "left", "right", "select-up", "select-down", "select-left", "select-right", "page-up", "page-down",
    "start", "end", "edit", "enter", "next", "previous", "cancel", "clear", "undo", "redo", "copy", "paste", "new-record", "delete-record", "find", "find-next",
    "go-to", "choose", "sort-up", "sort-down", "sort-none", "only-this", "not-this", "at-least", "at-most", "contains", "is-empty", "any-or-all", "show-all",
    "totals", "totals-all", "save-query", "queries", "delete-query", "form", "new", "open", "import", "export-csv", "export-sheet", "export-xlsx", "export-ods",
    "pdf", "pdf-landscape", "close", "new-table", "template", "rename-table", "delete-table", "add-field", "rename-field", "field-kind", "choices", "decimals",
    "field-left", "field-right", "remove-field", "next-table", "previous-table", "tools", "fit-column", "help" };
static const char defaults[] =
    "# zenith-base's keys (docs/man/zenith-base.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# Other keys begin a field's text. While a field is edited the line editor's keys hold (Left, Right, Ctrl+A ...).\n[main]\n"
    "<Up> up\n<Down> down\n<Left> left\n<Right> right\n<S-Up> select-up\n<S-Down> select-down\n<S-Left> select-left\n<S-Right> select-right\n"
    "<M-Up> page-up\n<M-Down> page-down\n<C-Up> start\n<C-Down> end\n<Return> enter\n<Tab> next\n<S-Tab> previous\n<Esc> cancel\n<Del> clear\n"
    "<F1> help\n<Help> help\n<F2> edit\n<F3> find-next\n<F4> choose\n<F5> go-to\n<F6> next-table\n<S-F6> previous-table\n<F7> form\n<F10> tools\n"
    "<C-z> undo\n<C-y> redo\n<C-c> copy\n<C-v> paste\n<C-n> new-record\n<C-d> delete-record\n<C-f> find\n<C-o> open\n<C-w> close\n<C-q> close\n"
    "<C-p> pdf\n<C-e> export-csv\n<M-i> import\n<C-l> only-this\n<C-k> contains\n<C-s> save-query\n<M-a> show-all\n<M-s> sort-up\n<M-z> sort-down\n"
    "<M-t> totals\n<M-q> queries\n<M-f> add-field\n<M-n> new-table\n<M-e> export-sheet\n<M-x> export-xlsx\n<M-o> export-ods\n";
static void zq_del_at(int i);
static struct kbind binds[96];
static struct keyset K = { actname, A_N, binds, 0, 96, "" };
static void act(int a)
{
    int f = cur_field();
    if (editing && a > A_CLEAR && !commit()) return;
    if (!B && a != A_NEW && a != A_OPEN && a != A_CLOSE && a != A_HELP && a != A_TOOLS) { if (a > A_CANCEL) start_bar(); return; }
    if (!have() && a > A_CANCEL && a != A_NEW && a != A_OPEN && a != A_CLOSE && a != A_HELP && a != A_TOOLS && a != A_TABLE && a != A_TEMPLATE && a != A_IMPORT && a != A_QUERIES) {
        info(ZTI_INFO, 600, "No table yet: Table - New table, or From a template");
        return;
    }
    switch (a) {
    case A_UP: zt_sheet_goto(grid, G.cr - 1, G.cc, 0); break;
    case A_DOWN: zt_sheet_goto(grid, G.cr + 1, G.cc, 0); break;
    case A_LEFT: zt_sheet_goto(grid, G.cr, G.cc - 1, 0); break;
    case A_RIGHT: zt_sheet_goto(grid, G.cr, G.cc + 1, 0); break;
    case A_SUP: if (mode == M_TABLE) zt_sheet_goto(grid, G.ar - 1, G.ac, 1); break;
    case A_SDOWN: if (mode == M_TABLE) zt_sheet_goto(grid, G.ar + 1, G.ac, 1); break;
    case A_SLEFT: if (mode == M_TABLE) zt_sheet_goto(grid, G.ar, G.ac - 1, 1); break;
    case A_SRIGHT: if (mode == M_TABLE) zt_sheet_goto(grid, G.ar, G.ac + 1, 1); break;
    case A_PGUP: case A_PGDN:
        if (mode == M_FORM) { form_step(a == A_PGUP ? -1 : 1); break; }
        { int p = zt_sheet_page(grid, 0) * (a == A_PGUP ? -1 : 1), r = G.cr + p; zt_sheet_scroll(grid, G.top + p < 0 ? 0 : G.top + p, G.left); zt_sheet_goto(grid, r < 0 ? 0 : r >= G.rows ? G.rows - 1 : r, G.cc, 0); }
        break;
    case A_START: if (mode == M_FORM) form_step(-form_row); else zt_sheet_goto(grid, 0, G.cc, 0); break;
    case A_LAST: if (mode == M_FORM) form_step(vn - 1 - form_row); else zt_sheet_goto(grid, vn ? vn - 1 : 0, G.cc, 0); break;
    case A_EDIT: begin(0); break;
    case A_ENTER: case A_NEXT: case A_PREV:
        if (mode == M_FORM) zt_sheet_goto(grid, G.cr + (a == A_PREV ? -1 : 1), 1, 0);
        else if (a == A_ENTER) zt_sheet_goto(grid, G.cr + 1, G.cc, 0);
        else if (a == A_NEXT && G.cc + 1 >= G.cols && G.cr + 1 < G.rows) zt_sheet_goto(grid, G.cr + 1, 0, 0);     /* past the last field: the next record */
        else zt_sheet_goto(grid, G.cr, G.cc + (a == A_PREV ? -1 : 1), 0);
        break;
    case A_CANCEL:
        if (!(bar->flags & ZWF_HIDE) && B) zt_info(bar, 0, 0, 0, 0, 0);
        else if (mode == M_TOTALS) set_mode(M_TABLE);
        break;
    case A_CLEAR: if (f >= 0) set_text(""); break;
    case A_UNDO: unredo(0); break;
    case A_REDO: unredo(1); break;
    case A_COPY: copy(); break;
    case A_PASTE: if (mode != M_TOTALS) paste(); break;
    case A_NEWREC: new_record(); break;
    case A_DELREC: delete_records(); break;
    case A_FIND: ask(Q_FIND, findt, "Find"); break;
    case A_FINDNEXT: find_next(); break;
    case A_GOTO: ask(Q_GOTO, "", "Record number"); break;
    case A_CHOOSE: choose_value(); break;
    case A_SORTUP: sort_by(1); break;
    case A_SORTDOWN: sort_by(-1); break;
    case A_SORTNONE: sort_by(0); break;
    case A_ONLY: cond_here(ZO_IS); break;
    case A_NOT: cond_here(ZO_NOT); break;
    case A_ATLEAST: cond_here(ZO_GE); break;
    case A_ATMOST: cond_here(ZO_LE); break;
    case A_CONTAINS: if (f >= 0) ask(Q_CONTAINS, "", "Contains"); break;
    case A_EMPTY: if (f >= 0) add_cond(ZO_EMPTY, ""); break;
    case A_ANY: Q.any = !Q.any; reopen(0); info(ZTI_INFO, 400, Q.any ? "Records where any one condition holds" : "Records where every condition holds"); break;
    case A_ALL: Q.ncond = 0; Q.id = 0; Q.name[0] = 0; if (mode == M_TOTALS) mode = M_TABLE; reopen(cur_id()); break;
    case A_TOTALS: case A_TOTALSALL:
        if (mode == M_TOTALS) { set_mode(M_TABLE); break; }
        Q.group = a == A_TOTALS && f >= 0 ? TP->f[f].id : 0;
        set_mode(M_TOTALS);
        break;
    case A_QSAVE: ask(Q_QSAVE, Q.name, "Keep the query as"); break;
    case A_QUERIES: case A_QDEL:
        if (!B->nq) { info(ZTI_INFO, 600, "No query is kept yet: Query - Keep the query"); break; }
        for (int i = 0; i < B->nq; i++) { char t[80]; int tt = zb_table_find(B, B->q[i]->table); snprintf(t, sizeof t, "%s (%s)", B->q[i]->name, tt < 0 ? "?" : B->t[tt]->name); pick_add(t); }
        if (a == A_QDEL) pick("Forget the query", zq_del_at, 0); else pick("Saved queries", query_picked, 0);
        break;
    case A_FORM: set_mode(mode == M_FORM ? M_TABLE : M_FORM); break;
    case A_NEW: leave(); if (B) close_db(); show_title(); table_show(-1); start_bar(); break;
    case A_OPEN: zt_choose("Open a database", dir_now(), 0, 0, opened); break;
    case A_IMPORT: zt_choose("Read a CSV file or a sheet into a new table", dir_now(), 0, 0, import_from); break;
    case A_CSV: out_ask(-1, 0, 0); break;
    case A_SHEET: out_ask(BX_EXPORT, BXK_SHEET, 0); break;
    case A_XLSX: out_ask(BX_EXPORT, BXK_XLSX, 0); break;
    case A_ODS: out_ask(BX_EXPORT, BXK_ODS, 0); break;
    case A_PDF: case A_PDFSIDE: out_ask(BX_PDF, 0, a == A_PDFSIDE); break;
    case A_CLOSE: quit = 1; break;
    case A_TABLE: ask(Q_TABLE, "", "The new table's name"); break;
    case A_TEMPLATE: for (int i = 0; i < 3; i++) pick_add(zb_templates[i]); pick("Tables from a template", template_picked, 0); break;
    case A_TRENAME: ask(Q_TRENAME, TP->name, "The table's name"); break;
    case A_TDEL: ask_gone(1); break;
    case A_FIELD: if (TP->nf >= ZB_FIELDS) info(ZTI_INFO, 600, "A table takes %d fields", ZB_FIELDS); else ask(Q_FIELD, "", "The new field's name"); break;
    case A_FRENAME: if (f >= 0) ask(Q_FRENAME, TP->f[f].name, "The field's name"); break;
    case A_FKIND: if (f >= 0 && TP->f[f].kind != ZFK_LINK) pick_kind(0, rekind_picked); else if (f >= 0) info(ZTI_INFO, 600, "A link stays a link: remove the field and add another"); break;
    case A_CHOICES: {
        static char t[ZB_CHOICES + 200];
        int n = 0;
        if (f < 0 || TP->f[f].kind != ZFK_CHOICE) { info(ZTI_INFO, 500, "Put the cursor in a choice field"); break; }
        for (const char *c = TP->f[f].choices; c && *c; c += strlen(c) + 1) n += snprintf(t + n, sizeof t - (size_t)n, "%s%s", n ? ", " : "", c);
        t[n] = 0;
        ask(Q_CHOICES, t, "Choices, commas between");
        break; }
    case A_PLACES: if (f >= 0 && TP->f[f].kind == ZFK_NUM) ask(Q_PLACES, "2", "Decimals (0-12; empty: as typed)"); else info(ZTI_INFO, 500, "Put the cursor in a number field"); break;
    case A_FLEFT: case A_FRIGHT:
        if (f < 0) break;
        failed(zb_field_move(B, T, f, f + (a == A_FLEFT ? -1 : 1)));
        shape();
        if (mode == M_FORM) zt_sheet_goto(grid, G.cr + (a == A_FLEFT ? -1 : 1), 1, 0); else zt_sheet_goto(grid, G.cr, G.cc + (a == A_FLEFT ? -1 : 1), 0);
        zt_draw(grid);
        break;
    case A_FDEL: ask_gone(0); break;
    case A_TNEXT: case A_TPREV: if (B->nt > 1) table_show((T + (a == A_TNEXT ? 1 : B->nt - 1)) % B->nt); break;
    case A_TOOLS: toolbar->flags ^= ZWF_HIDE; zt_relayout(win); break;
    case A_FIT: on_resize(grid, G.cc, -1); break;
    case A_HELP: info(ZTI_INFO, 2000, "Type to fill a field; F7 one record as a form; Ctrl+L only this value, Alt+A all; Alt+S sort; Alt+T totals; all keys: man zenith-base"); break;
    }
    status_due = 1;
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    int mine = win && e->win == (unsigned)win->id, press = e->type == EV_KEY || (e->type == EV_BUTTON && !(e->code & 0x80)) || e->type == EV_MENU || e->type == EV_CLOSE || e->type == EV_DROP;
    if (busy) { if (e->type == EV_KEY && !(e->code & 0x80) && (e->code & 0x7F) == 0x45) stop = 1; return press; }
    if (pwin && mine && press) return 1;
    const char *old = win ? recent_pick(e, win->id) : 0;
    if (old) { if (old[0] && (!editing || commit())) opened(old); return 1; }
    if (e->type != EV_KEY || !mine || (e->code & 0x80)) return 0;
    int k = keys_code(e);
    key_t = sys_hrtime();
    if (win->focus == bar) {            /* a question: its buttons have the keys, but the window can still be closed, a database opened */
        const struct kbind *q = k ? keys_find(&K, k, 0) : 0;
        if (!q || (q->act != A_CLOSE && (B || (q->act != A_NEW && q->act != A_OPEN && q->act != A_HELP)))) return 0;
        act(q->act);
        return 1;
    }
    if (win->focus != grid && win->focus != form_f) win->focus = grid;
    const struct kbind *b = 0;
    if (k) {
        if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
        else if (!editing && keys_prefix(&K, k)) { prefix = k; return 1; }
        else b = keys_find(&K, k, 0);
    }
    int a = b ? b->act : 0;
    if (asking) {
        if (a == A_CANCEL) answered();
        else if (a == A_ENTER) take_answer();
        else return 0;
        return 1;
    }
    if (editing) {
        if (a == A_CANCEL) { leave(); return 1; }
        if (a == A_ENTER || a == A_NEXT || a == A_PREV) { if (commit()) act(a); return 1; }
        if (a >= A_UP && a <= A_RIGHT && win->focus == grid) {
            if (typed_in || a == A_UP || a == A_DOWN) { if (commit()) act(a); return 1; }
            return 0;
        }
        if (a == A_CHOOSE || a == A_CLOSE || a == A_UNDO) { if (a == A_UNDO) leave(); else act(a); return 1; }
        return 0;
    }
    if (win->focus == form_f) return 0;
    if (a) { unsigned t0 = sys_hrtime(); act(a); if (verbose > 1) { zt_step(0); say("%s in %u us", actname[a], usec(sys_hrtime() - t0)); } return 1; }
    int c = (u8)e->ch[0], f = cur_field();
    if (c < 0x20 || c == 0x7F || (e->qual & (GQ_LAMIGA | GQ_RAMIGA | GQ_CTRL)) || f < 0) return c >= 0x20 && f < 0;
    if (c == ' ' && TP->f[f].kind == ZFK_BOOL) {       /* the space bar turns yes into no */
        char t[8];
        int right;
        cell_text(G.cr, G.cc, t, sizeof t, &right);
        set_text(t[0] == 'Y' ? "No" : "Yes");
        return 1;
    }
    begin(1);
    return 0;                           /* (the kit puts the letter in) */
}
static void zq_del_at(int i) { if (B && i < B->nq) { say("query %s forgotten", B->q[i]->name); zq_del(B, i); } }
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[5][18] = {
        { A_NEW, A_OPEN, 0, A_IMPORT, A_CSV, A_SHEET, A_XLSX, A_ODS, A_PDF, A_PDFSIDE, A_CLOSE },
        { A_UNDO, A_REDO, A_COPY, A_PASTE, A_CLEAR, A_NEWREC, A_DELREC, A_CHOOSE, A_FIND, A_FINDNEXT, A_GOTO },
        { A_TABLE, A_TEMPLATE, A_TRENAME, A_TDEL, A_FIELD, A_FRENAME, A_FKIND, A_CHOICES, A_PLACES, A_FLEFT, A_FRIGHT, A_FDEL },
        { A_ONLY, A_NOT, A_ATLEAST, A_ATMOST, A_CONTAINS, A_EMPTY, A_ANY, A_ALL, A_SORTUP, A_SORTDOWN, A_SORTNONE, A_TOTALS, A_TOTALSALL, A_QSAVE, A_QUERIES, A_QDEL },
        { A_FORM, A_TNEXT, A_TPREV, A_TOOLS, A_FIT, A_HELP } };
    if (m >= 0 && m < 5 && item >= 0 && item < 18 && map[m][item]) act(map[m][item]);
}
static const char MENUS[] =
    "File\tNew database...\tOpen...\tRead a CSV file or a sheet...\tWrite as CSV...\tWrite for Sheet...\tWrite for Excel...\tWrite for LibreOffice...\tPDF...\tPDF on its side...\tClose\n"
    "Edit\tUndo\tRedo\tCopy\tPaste\tClear the field\tNew record\tDelete records\tChoose from the list...\tFind...\tFind next\tGo to a record...\n"
    "Table\tNew table...\tFrom a template...\tRename the table...\tRemove the table\tAdd a field...\tRename the field...\tThe field's kind...\tChoices...\tDecimals...\tMove the field left\tMove the field right\tRemove the field\n"
    "Query\tOnly this value\tNot this value\tAt least this\tAt most this\tContains...\tIs empty\tAny or all conditions\tShow all\tSort up\tSort down\tAs entered\tTotals by this field\tTotals of all\tKeep the query...\tSaved queries...\tForget a query...\n"
    "View\tForm or table\tNext table\tPrevious table\tTools\tFit the column\tHelp\n";
static void on_close(struct zt_win *w) { (void)w; act(A_CLOSE); }
static void b_act(struct zt_w *w) { act((int)(long)w->user); if (win->focus != bar && !asking) win->focus = grid; }
static void tab_chosen(struct zt_w *w)
{
    int v = w->value;
    win->focus = grid;
    if (!B || !commit()) { w->value = T < 0 ? 0 : T; zt_draw(w); return; }
    table_show(v);
}
static void f_return(struct zt_w *w) { (void)w; if (asking) take_answer(); else if (editing && commit()) act(A_ENTER); }
static char lastpath[256];
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "tools")) tools_on = strcmp(v, "no") != 0;
    else if (!strcmp(k, "cache-pages")) cache_pages = atoi(v);
    else if (!strcmp(k, "decimal-sign")) point = v[0] == ',' ? ',' : '.';
    else if (!strcmp(k, "last")) snprintf(lastpath, sizeof lastpath, "%s", v);
}
static char drop_p[256];
static void on_drop(struct zt_win *w, const char *paths)
{
    (void)w;
    snprintf(drop_p, sizeof drop_p, "%s", paths);
    char *n = strchr(drop_p, '\n');
    if (n) *n = 0;
    if (strstr(drop_p, ".zbase")) open_db(drop_p, 0); else if (B) import_from(drop_p);
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    u32 mem[4] = { 0 };
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 2) zusage(USAGE);
    unsigned t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    int u = zt_th.unit, sw = dpy_w >= 800 ? 190 * u : dpy_w - 24, sh = dpy_h >= 560 ? 120 * u : dpy_h - (dpy_h < 300 ? 60 : 110);
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw > dpy_w - 16 ? dpy_w - 16 : sw;
    if (wh <= 0) wh = sh > dpy_h - 50 ? dpy_h - 50 : sh;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: keys: %s\n", ME, K.bad);
    sys_meminfo(mem);
    if (cache_pages < ZDB_MINCACHE) cache_pages = mem[0] + mem[1] > (8u << 20) ? 256 : 32;      /* (19.4: 128 KB on a small machine, 1 MB with room) */
    if (!(wrec = malloc(ZB_REC))) { dprintf(2, "%s: not enough memory\n", ME); zt_end(); return 1; }

    struct zt_w *root = zt_vbox();
    toolbar = zt_add(root, zt_hbox());
    static const struct { const char *t; int a; } tb[] = { { "Form", A_FORM }, { "New", A_NEWREC }, { "Delete", A_DELREC }, { "Find", A_FIND }, { "Only this", A_ONLY },
        { "All", A_ALL }, { "A-Z", A_SORTUP }, { "Z-A", A_SORTDOWN }, { "Totals", A_TOTALS }, { "Undo", A_UNDO } };
    for (int i = 0; i < (int)(sizeof tb / sizeof *tb); i++) zt_add(toolbar, zt_button(tb[i].t, b_act))->user = (void *)(long)tb[i].a;
    struct zt_w *fr = zt_add(root, zt_hbox());
    fr->flags |= ZWF_FILL;
    name_l = zt_add(fr, zt_label(""));
    name_l->sw = (short)(zt_textw(ZF_UI, "Serial number  ", 15) + 2 * u);
    form_f = zt_add(fr, zt_field(ebuf, sizeof ebuf > 65535 ? 65535 : sizeof ebuf, f_return));
    form_f->flags |= ZWF_GROW;
    bar = zt_add(root, zt_infobar());
    G.rows = G.cols = 1;
    G.lines = 1;
    G.colw = col_w;
    G.cell = draw_cell;
    G.moved = moved;
    G.resize = on_resize;
    G.ended = on_ended;
    G.typed = on_typed;
    G.head = head;
    grid = zt_add(root, zt_sheet(&G, on_open));
    struct zt_w *fo = zt_add(root, zt_hbox());
    fo->flags |= ZWF_FILL;
    tab_name[0] = "-";
    tabs = zt_add(fo, zt_segment(tab_name, 1, 0, tab_chosen));
    stat_l = zt_add(fo, zt_label(""));
    stat_l->flags |= ZWF_GROW | ZWF_RIGHT | ZWF_DIM | ZWF_SMALL;
    if (tools_on < 0 ? wh < 260 : !tools_on) toolbar->flags |= ZWF_HIDE;
    strcpy(title, "No database - Base");
    win = zt_window_at(title, root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = grid;
    zt_event_hook = keyhook;
    recent_load(ME);
    recent_menu(win->id, MENUS);
    zt_accept_drops(win, on_drop);
    struct ustat st;
    if (a < argc) { if (open_db(argv[a], 0) == 0 && a + 1 < argc) import_from(argv[a + 1]); }
    else if (lastpath[0] && sys_stat(lastpath, &st) >= 0) open_db(lastpath, 0);
    else start_bar();
    zt_step(0);
    say("shown in %u ms (%dx%d)", (sys_hrtime() - t0) / 709u, win->w, win->h);
    while (!quit) {
        recent_see(path, win->id, MENUS);
        if (status_due) status();
        if (zt_step(50) < 0) break;
        if (asking && win->focus != form_f) answered();
        if (win->focus == form_f && !editing && !asking) { begin(0); if (editing) { win->focus = form_f; typed_in = 0; } else win->focus = grid; }
        if (editing && win->focus == form_f && (form_f->len != grid->len || form_f->cur != grid->cur)) {
            grid->len = form_f->len;
            grid->cur = form_f->cur;
            zt_sheet_edit(grid, 0, -1, 0);
            dpy_flush();
        }
        if (key_t && verbose) say("key to screen %u us%s", usec(sys_hrtime() - key_t), editing ? " (typing)" : "");
        key_t = 0;
    }
    if (editing) commit();
    zx_size_save(ME, win->w, win->h);
    close_db();
    say("closed");
    zt_end();
    return 0;
}
