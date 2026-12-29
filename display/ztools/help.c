/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-help: Zenith's help and fonts (DESIGN D71 4.6, docs/d71-zenith-tools.md; docs/man/zenith-help.txt). A sidebar
 * (Manual pages / Documents / Fonts, a search, the list) and the page: a manual page (/usr/man/NAME.txt) turned into
 * the Markdown model and drawn by mdr.c, as a document (/usr/share/doc) is; NAME(N) references are links. The Fonts
 * view shows every TrueType and Amiga bitmap font in samples of several sizes and installs a font file.
 * D112 (docs/d112-zenith-prefs.md 10.4 A): made of the kit's classes (a toolbar row, the inline bar, a password row,
 * segments, a search field, a list, a document view, the fonts' install row); only the page and the fonts' samples
 * are drawn here, each inside its content class. */
#include "libz.h"
#include "../zt/zt.h"
#include "../keys.h"
#include "mdr.h"
#include "zrun.h"
#include <stdarg.h>

typedef unsigned char u8;
#define ME "zenith-help"
int zx_copy(const char *text);          /* (zx.c: the clipboard, the remembered size) */
void zx_size_load(const char *prog, int *w, int *h);
void zx_size_save(const char *prog, int w, int h);
static int verbose, quit;
static void say(const char *fmt, ...)
{
    if (!verbose)
        return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    dprintf(1, "%s: %s\n", ME, b);
}
static const char USAGE[] = "usage: zenith-help [-v] [-at X Y] [-size W H] [PAGE | FILE | -f]\n       zenith-help -K\n";
#define MANDIR "/usr/man"
#define DOCDIR "/usr/share/doc"
#define TTFDIR "/usr/share/fonts/truetype"
#define AMIDIR "/usr/share/fonts/amiga"

/* ================================================================ the lists */
enum { V_MAN, V_DOC, V_FONT };
struct item { char name[48]; char *about; char path[ZPATH_MAX]; u8 kind; };   /* kind (fonts): 0 TrueType, 1 Amiga */
static struct item *IT[3];
static int nit[3], have_about;
static struct zt_w *list;               /* (the list of the view: filter() sets its rows) */
static int view;
static int order[1024], norder;
static int item_cmp(const void *a, const void *b) { return strcmp(((const struct item *)a)->name, ((const struct item *)b)->name); }
static void list_add(int v, const char *name, const char *path, int kind)
{
    if (!(nit[v] & 63)) {
        struct item *q = realloc(IT[v], (u32)(nit[v] + 64) * sizeof *q);
        if (!q) return;
        IT[v] = q;
    }
    struct item *it = &IT[v][nit[v]++];
    memset(it, 0, sizeof *it);
    snprintf(it->name, sizeof it->name, "%s", name);
    snprintf(it->path, sizeof it->path, "%s", path);
    it->kind = (u8)kind;
}
static void read_dir(int v, const char *dir, int depth)
{
    char **names = 0;
    int err = 0, n = dir_list_some(dir, &names, &err);
    for (int i = 0; i < n; i++) {
        char *p = path_join(dir, names[i]);
        if (!p) continue;
        struct ustat st;
        if (v == V_MAN && zext(names[i], ".txt")) { char nm[48]; snprintf(nm, sizeof nm, "%.*s", (int)strlen(names[i]) - 4, names[i]); list_add(v, nm, p, 0); }
        else if (v == V_DOC && (zext(names[i], ".md") || zext(names[i], ".txt"))) {
            char nm[48];
            const char *rel = p + strlen(DOCDIR) + 1;
            snprintf(nm, sizeof nm, "%s", rel);
            list_add(v, nm, p, 0);
        } else if (v == V_DOC && depth < 3 && sys_stat(p, &st) == 0 && (st.mode & S_IFMT) == S_IFDIR)
            read_dir(v, p, depth + 1);
        free(p);
    }
    if (names) dir_free(names, n);
}
static void read_fonts(void)
{
    for (int i = 0; i < nit[V_FONT]; i++) free(IT[V_FONT][i].about);
    nit[V_FONT] = 0;
    char **names = 0;
    int err = 0, n = dir_list_some(TTFDIR, &names, &err);
    for (int i = 0; i < n; i++)
        if (zext(names[i], ".ttf")) {
            char nm[48], p[ZPATH_MAX];
            snprintf(nm, sizeof nm, "%.*s", (int)strlen(names[i]) - 4, names[i]);
            snprintf(p, sizeof p, "%s/%s", TTFDIR, names[i]);
            list_add(V_FONT, nm, p, 0);
        }
    if (names) dir_free(names, n);
    names = 0;
    n = dir_list_some(AMIDIR, &names, &err);
    for (int i = 0; i < n; i++)
        if (zext(names[i], ".font")) {
            char nm[48], p[ZPATH_MAX];
            snprintf(nm, sizeof nm, "%.*s", (int)strlen(names[i]) - 5, names[i]);
            snprintf(p, sizeof p, "%s/%s", AMIDIR, nm);
            list_add(V_FONT, nm, p, 1);
        }
    if (names) dir_free(names, n);
    qsort(IT[V_FONT], (size_t)nit[V_FONT], sizeof **IT, item_cmp);
}
static void read_lists(void)
{
    nit[V_MAN] = nit[V_DOC] = 0;
    read_dir(V_MAN, MANDIR, 0);
    read_dir(V_DOC, DOCDIR, 0);
    qsort(IT[V_MAN], (size_t)nit[V_MAN], sizeof **IT, item_cmp);
    qsort(IT[V_DOC], (size_t)nit[V_DOC], sizeof **IT, item_cmp);
    read_fonts();
}
static void read_abouts(void)           /* a manual page's NAME line (its second line: "    name - what it does") */
{
    if (have_about) return;
    have_about = 1;
    char *b = malloc(400);
    if (!b) return;
    for (int i = 0; i < nit[V_MAN]; i++) {
        int fd = sys_open(IT[V_MAN][i].path, O_RDONLY);
        if (fd < 0) continue;
        int n = sys_read(fd, b, 399);
        sys_close(fd);
        if (n <= 0) continue;
        b[n] = 0;
        char *d = strstr(b, " - ");
        if (!d) continue;
        char *e = strchr(d, '\n');
        if (e) *e = 0;
        IT[V_MAN][i].about = strdup(d + 3);
    }
    free(b);
}
static int has(const char *s, const char *w)
{
    if (!s) return 0;
    for (; *s; s++) {
        int i = 0;
        while (w[i] && s[i] && tolower((u8)s[i]) == tolower((u8)w[i])) i++;
        if (!w[i]) return 1;
    }
    return 0;
}


/* ================================================================ the window: the kit's classes */
static struct zt_win *win;
static struct zt_w *back_b, *title_l, *find_f, *bar, *passrow, *pass_f, *side, *seg, *search_f, *page,
                   *fontsbox, *inst_f, *inst_b, *sample_f, *fontview;
static char searchbuf[48], searched[48] = "\x01", findbuf[64], found[64], instbuf[ZPATH_MAX], samplebuf[128], passbuf[96];
static char sample[128] = "The quick brown fox jumps over the lazy dog";
static const char *const tabn[] = { "Manuals", "Documents", "Fonts" };
static int lastkind;
static void info(int kind, int secs, const char *fmt, ...)
{
    static char msg[300];
    lastkind = kind;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, msg, 0, 0, 0);
    if (secs) zt_info_timeout(bar, secs * 100);
    say("bar %s", msg);
}
static void filter(void)
{
    norder = 0;
    const char *w = searchbuf;
    if (*w && view == V_MAN) read_abouts();
    for (int pass = 0; pass < 2; pass++)      /* names first, then the summaries */
        for (int i = 0; i < nit[view] && norder < 1024; i++) {
            int byname = !*w || has(IT[view][i].name, w);
            if (pass == 0 ? byname : !byname && has(IT[view][i].about, w)) order[norder++] = i;
        }
    if (list) {
        zt_setcount(list, norder);
        if (list->value >= norder) zt_set(list, norder - 1);
    }
}
static const char *item_of(struct zt_w *w, int r) { (void)w; return r >= 0 && r < norder ? IT[view][order[r]].name : 0; }
static const char *icon_of(struct zt_w *w, int r) { (void)w; (void)r; return view == V_FONT ? "font" : view == V_MAN ? "text" : "document"; }


/* ================================================================ a manual page as Markdown */
struct buf { char *b; u32 n, cap; };
static void put(struct buf *o, const char *s, u32 n)
{
    if (o->n + n + 1 > o->cap) {
        u32 nc = o->cap ? o->cap * 2 : 8192;
        while (nc < o->n + n + 1) nc *= 2;
        char *q = realloc(o->b, nc);
        if (!q) return;
        o->b = q;
        o->cap = nc;
    }
    memcpy(o->b + o->n, s, n);
    o->n += n;
    o->b[o->n] = 0;
}
static void puts_(struct buf *o, const char *s) { put(o, s, (u32)strlen(s)); }
/* text with Markdown's signs escaped and NAME(N) made a link */
static void put_text(struct buf *o, const char *s, u32 n)
{
    for (u32 i = 0; i < n; i++) {
        char c = s[i];
        if (isalnum((u8)c) && (i == 0 || !(isalnum((u8)s[i - 1]) || s[i - 1] == '_' || s[i - 1] == '-' || s[i - 1] == '.'))) {
            u32 k = i;
            while (k < n && (isalnum((u8)s[k]) || s[k] == '_' || s[k] == '-' || s[k] == '.')) k++;
            if (k + 2 < n && s[k] == '(' && s[k + 1] >= '1' && s[k + 1] <= '9' && s[k + 2] == ')') {
                put(o, "[", 1); put(o, s + i, k + 3 - i); put(o, "](man:", 6); put(o, s + i, k - i); put(o, ")", 1);
                i = k + 2;
                continue;
            }
        }
        if (strchr("\\`*_[]<>|#~!", c)) put(o, "\\", 1);
        put(o, &c, 1);
    }
}
static char *man2md(const char *t, u32 len, u32 *olen)
{
    struct buf o = { 0, 0, 0 };
    int para = 0, def = 0, code = 0, defcol = 0, syn = 0;
    u32 pos = 0;
    int first = 1;
    while (pos < len) {
        u32 e = pos;
        while (e < len && t[e] != '\n') e++;
        const char *l = t + pos;
        u32 n = e - pos;
        pos = e < len ? e + 1 : e;
        while (n && (l[n - 1] == ' ' || l[n - 1] == '\r')) n--;
        if (first) { first = 0; if (strstr(l, "Zenix manual") && (u32)(strstr(l, "Zenix manual") - l) < n) continue; }
        int ind = 0;
        while ((u32)ind < n && l[ind] == ' ') ind++;
        if (!n || (u32)ind == n) {
            if (code && !syn) puts_(&o, "\n");
            if (para || def) puts_(&o, "\n\n");
            para = def = 0;
            continue;
        }
        const char *s = l + ind;
        u32 sn = n - (u32)ind;
        if (!ind) {                     /* a section's title */
            int caps = 1;
            for (u32 i = 0; i < sn; i++) if (islower((u8)s[i])) caps = 0;
            if (code) { puts_(&o, "```\n"); code = 0; }
            if (para || def) puts_(&o, "\n");
            para = def = 0;
            if (caps) { puts_(&o, "\n## "); put_text(&o, s, sn); puts_(&o, "\n\n"); syn = sn == 8 && !memcmp(s, "SYNOPSIS", 8); continue; }
        }
        if (syn) {                      /* the synopsis: its lines as they are */
            if (!code) { puts_(&o, "```\n"); code = 1; }
            put(&o, s, sn);
            puts_(&o, "\n");
            continue;
        }
        if (code && ind >= 8) { put(&o, l + 8, n - 8); puts_(&o, "\n"); continue; }
        if (code) { puts_(&o, "```\n"); code = 0; }
        if (def && ind >= defcol - 2 && defcol) {   /* more of a definition's text */
            puts_(&o, " ");
            put_text(&o, s, sn);
            continue;
        }
        /* TERM  text: a term from the left (within 8 columns), two spaces or more, then its text */
        u32 g = 0;
        int term = 0;
        if (ind <= 8 && !para) {
            while (g + 1 < sn && !(s[g] == ' ' && s[g + 1] == ' ')) g++;
            if (g + 1 < sn && g > 0 && g < 28) {
                u32 k = g;
                while (k < sn && s[k] == ' ') k++;
                if (k < sn) term = 1;
                if (term) {
                    if (def) puts_(&o, "\n");
                    put(&o, "\x01", 1);
                    put(&o, s, g);
                    put(&o, "\x02", 1);
                    put_text(&o, s + k, sn - k);
                    def = 1;
                    defcol = ind + (int)k;
                    continue;
                }
            }
        }
        if (ind >= 8 && !para && !def) {    /* an example: as it is, in the code font */
            puts_(&o, "```\n");
            put(&o, l + 8, n - 8);
            puts_(&o, "\n");
            code = 1;
            continue;
        }
        if (def) { puts_(&o, "\n"); def = 0; }
        if (para) puts_(&o, " ");
        if (!para && (s[0] == '-' || s[0] == '+') && sn > 1 && s[1] == ' ') puts_(&o, "\\");
        put_text(&o, s, sn);
        para = 1;
    }
    if (code) puts_(&o, "```\n");
    *olen = o.n;
    return o.b;
}


/* ================================================================ the page */
static struct md_doc *doc;
static int cur = -1, curview = -1, nmatch;
static char title[96], cur_name[48];
#define NHIST 16
static struct { int view; char name[48]; int sy; } hist[NHIST];
static int nhist;
static int colw(void)
{
    int room = page->w - zt_th.scrollbar - 12 * zt_th.unit, cw = room > 180 * zt_th.unit ? 180 * zt_th.unit : room;
    return cw < 40 * zt_th.unit ? room : cw;
}
static void scroll_to(int y) { if (doc) zt_docview_set(page, doc->height, y); }
static void show_fonts(int on)          /* the fonts' view in place of the page */
{
    int was = !(fontsbox->flags & ZWF_HIDE);
    if (was == on) return;
    fontsbox->flags = (u8)(on ? fontsbox->flags & ~ZWF_HIDE : fontsbox->flags | ZWF_HIDE);
    page->flags = (u8)(on ? page->flags | ZWF_HIDE : page->flags & ~ZWF_HIDE);
    find_f->flags = (u8)(on ? find_f->flags | ZWF_HIDE : find_f->flags & ~ZWF_HIDE);
    zt_relayout(win);
}
static void fonts_free(void);
static int open_item(int v, int i, int push)
{
    struct item *it = &IT[v][i];
    if (push && cur >= 0 && curview != V_FONT) {
        if (nhist == NHIST) { memmove(&hist[0], &hist[1], sizeof hist[0] * (NHIST - 1)); nhist--; }
        hist[nhist].view = curview; snprintf(hist[nhist].name, sizeof hist[0].name, "%s", cur_name);
        hist[nhist].sy = page->top;
        nhist++;
    }
    cur = i;
    curview = v;
    snprintf(cur_name, sizeof cur_name, "%s", it->name);
    zt_enable(back_b, nhist > 0);
    if (v == V_FONT) {
        md_free(doc);
        doc = 0;
        fonts_free();
        snprintf(title, sizeof title, "%s", it->name);
        zt_settext(title_l, title);
        show_fonts(1);
        zt_draw(fontview);
        say("font %s (%s)", it->name, it->kind ? "Amiga" : "TrueType");
        return 0;
    }
    show_fonts(0);
    u32 len = 0, t0 = sys_hrtime();
    char *t = zslurp(it->path, 2u << 20, &len);
    if (!t) { info(ZTI_ERROR, 0, "%s: %s", it->path, zwhy("cannot be read")); return -1; }
    char *md = t;
    u32 mlen = len;
    char sec = '1';                     /* (a manual page's section, from its first line: "INIT(8)") */
    for (u32 i = 0; i + 2 < len && t[i] != '\n'; i++)
        if (t[i] == '(' && t[i + 1] >= '1' && t[i + 1] <= '9' && t[i + 2] == ')') { sec = t[i + 1]; break; }
    if (v == V_MAN || zext(it->path, ".txt")) { md = man2md(t, len, &mlen); free(t); t = md; }
    char dir[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", it->path);
    char *sl = strrchr(dir, '/');
    if (sl) *sl = 0;
    md_free(doc);
    doc = md ? md_parse(md, mlen, dir) : 0;
    free(t);
    snprintf(title, sizeof title, v == V_MAN ? "%s(%c)" : "%s", it->name, sec);
    zt_settext(title_l, title);
    if (findbuf[0] && doc) snprintf(doc->find, sizeof doc->find, "%s", findbuf);
    if (doc) md_layout(doc, page->w > 0 ? colw() : 160 * zt_th.unit);
    zt_docview_set(page, doc ? doc->height : 0, 0);
    if (doc && verbose) {
        char *x = md_text_of(doc, 0, 3);
        say("opened %s in %u ms: %s", it->name, (sys_hrtime() - t0) / 709u, x ? x : "");
        free(x);
    }
    return 0;
}
static int find_item(int v, const char *name)
{
    for (int i = 0; i < nit[v]; i++) if (!strcmp(IT[v][i].name, name)) return i;
    return -1;
}
/* the page: inside the document view (content) */
static void paint_page(struct zt_w *w, int x, int y, int ww, int hh)
{
    unsigned bg = zt_th.col[ZC_FIELD];
    int id = w->win->id, cw = w->w - zt_th.scrollbar;
    if (!doc) {
        zt_fill(id, x, y, ww, hh, bg);
        const char *m = "Choose a page at the left, or type a few letters to search the manual.";
        zt_text(id, ZF_HEAD, w->x + 6 * zt_th.unit, w->y + 6 * zt_th.unit, zt_th.col[ZC_TEXT], (int)bg, "Help", 4);
        zt_text(id, ZF_UI, w->x + 6 * zt_th.unit, w->y + 7 * zt_th.unit + zt_font[ZF_HEAD].height, zt_th.col[ZC_DIM],
                (int)bg, m, (int)strlen(m));
        return;
    }
    int col = colw(), cx = w->x + (cw - col) / 2;
    if (doc->width != col) {
        md_layout(doc, col);
        w->count = doc->height;
        if (w->top > w->count - w->h) w->top = w->count - w->h;
        if (w->top < 0) w->top = 0;
    }
    zt_fill(id, w->x, w->y, cx - w->x, w->h, bg);
    zt_fill(id, cx + col, w->y, w->x + cw - cx - col, w->h, bg);
    md_draw(doc, id, cx, w->y, col, w->h, w->top, bg);
}
static void follow(const char *l);
static int page_input(struct zt_w *w, const struct dpyev *e)
{
    if (!doc || e->type != EV_BUTTON || (e->code & 0x80) || (e->code & 0x7F) != 1) return 0;
    int col = colw(), cx = w->x + (w->w - zt_th.scrollbar - col) / 2;
    int l = md_link_at(doc, e->x - cx, e->y - w->y + w->top);
    if (l >= 0) follow(md_link(doc, l));
    return 1;
}

/* ---- the fonts' samples: drawn inside their canvas (content) ---- */
static struct dpyfont sf[6];
static int nsf, sfsize[6];
static void fonts_free(void)
{
    for (int i = 0; i < nsf; i++) if (sf[i].id && !zt_font_held(sf[i].id)) dpy_fontfree(sf[i].id);
    nsf = 0;
}
static void fonts_load(void)
{
    if (nsf || cur < 0 || curview != V_FONT) return;
    struct item *it = &IT[V_FONT][cur];
    int sizes[6], n = 0;
    if (it->kind == 0) { static const int ts[5] = { 12, 14, 18, 24, 32 }; for (int i = 0; i < 5; i++) sizes[n++] = ts[i]; }
    else {                              /* an Amiga font: the sizes its folder has */
        char **names = 0;
        int err = 0, k = dir_list_some(it->path, &names, &err);
        for (int i = 0; i < k && n < 6; i++) { int s = atoi(names[i]); if (s > 0 && s < 100) sizes[n++] = s; }
        if (names) dir_free(names, k);
        for (int a = 1; a < n; a++) for (int b = a; b > 0 && sizes[b - 1] > sizes[b]; b--) { int x = sizes[b]; sizes[b] = sizes[b - 1]; sizes[b - 1] = x; }
    }
    u32 t0 = sys_hrtime();
    for (int i = 0; i < n; i++) {
        memset(&sf[nsf], 0, sizeof sf[nsf]);
        sf[nsf].size = sizeof sf[nsf];
        int id = dpy_fontload(it->name, sizes[i], it->kind ? 0 : DPYFN_SMOOTH, &sf[nsf]);
        if (id > 0) { sf[nsf].id = (u16)id; sfsize[nsf++] = sizes[i]; }
    }
    say("font %s: %d sizes loaded in %u ms", it->name, nsf, (sys_hrtime() - t0) / 709u);
}
static void paint_fonts(struct zt_w *w, int x0, int y0, int ww, int hh)
{
    unsigned bg = zt_th.col[ZC_FIELD], dim = zt_th.col[ZC_DIM];
    int id = w->win->id, x = w->x + 4 * zt_th.unit, y = w->y + 2 * zt_th.unit, u = zt_th.unit, x1 = w->x + w->w;
    zt_fill(id, x0, y0, ww, hh, bg);
    if (cur < 0 || curview != V_FONT) {
        zt_text(id, ZF_HEAD, x, y, dim, (int)bg, "Choose a font at the left", 25);
        return;
    }
    struct item *it = &IT[V_FONT][cur];
    fonts_load();
    zt_text(id, ZF_HEAD, x, y, zt_th.col[ZC_TEXT], (int)bg, it->name, (int)strlen(it->name));
    y += zt_font[ZF_HEAD].height;
    const char *k = it->kind ? "Amiga bitmap font: drawn sharp at the sizes it has" : "TrueType: drawn smooth at any size";
    zt_text(id, ZF_SMALL, x, y, dim, (int)bg, k, (int)strlen(k));
    y += zt_font[ZF_SMALL].height + 3 * u;
    const char *s = samplebuf[0] ? samplebuf : sample;
    for (int i = 0; i < nsf && y + sf[i].height <= w->y + w->h; i++) {
        char l[16];
        int ln = snprintf(l, sizeof l, "%d", sfsize[i]);
        zt_text(id, ZF_SMALL, x + 8 * u - zt_textw(ZF_SMALL, l, ln), y + sf[i].baseline - zt_font[ZF_SMALL].baseline, dim,
                (int)bg, l, ln);
        int n = (int)strlen(s), tx = x + 11 * u;
        if (zt_rgb) dpy_rtext(id, &sf[i], tx, y, zt_th.col[ZC_FIELD_TEXT] | 0xFF000000u, bg | 0xFF000000u, 0, s, n);
        else dpy_textf(id, &sf[i], tx, y, 1, 0, 0, s, n);
        y += sf[i].height + 3 * u;
    }
    if (nsf) {                          /* the letters, at the second size */
        static const char *const rows[2] = { "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz", "0123456789 !?&@#%()[]{} \xc3\x85\xc3\x84\xc3\x96\xc3\xa5\xc3\xa4\xc3\xb6\xc3\xa9\xc3\xbc\xc3\x9f" };
        struct dpyfont *f = &sf[nsf > 1 ? 1 : 0];
        for (int r = 0; r < 2 && y + f->height <= w->y + w->h; r++) {
            if (zt_rgb) dpy_rtext(id, f, x, y, dim | 0xFF000000u, bg | 0xFF000000u, 0, rows[r], (int)strlen(rows[r]));
            y += f->height + u;
        }
    }
    (void)x1;
}

/* ---- installing a font file ---- */
static struct zrun job;
static char job_dir[ZPATH_MAX], job_src[ZPATH_MAX];
static int job_step, asking;
static void job_line(struct zrun *r, const char *l)
{
    (void)r;
    say("install: %s", l);
    if (*l && strncmp(l, "[sudo]", 6)) info(ZTI_ERROR, 0, "%s", l);
}
static void install(const char *src)
{
    struct ustat st;
    if (!*src) { info(ZTI_ERROR, 0, "Type the font file's path, or drop it here"); return; }
    if (sys_stat(src, &st) < 0) { info(ZTI_ERROR, 0, "%s: %s", src, zwhy("not found")); return; }
    int ttf = zext(src, ".ttf"), amiga = zext(src, ".font");
    if (!ttf && !amiga) { info(ZTI_ERROR, 0, "Not a font file: a .ttf (TrueType) or an Amiga .font"); return; }
    snprintf(job_src, sizeof job_src, "%s", src);
    snprintf(job_dir, sizeof job_dir, "%s/", ttf ? TTFDIR : AMIDIR);
    job.on_line = job_line;
    if (ttf) {                          /* (NAME.TTF as NAME.ttf: the lists look for that) */
        const char *b = strrchr(src, '/');
        b = b ? b + 1 : src;
        snprintf(job_dir, sizeof job_dir, "%s/%.*s.ttf", TTFDIR, (int)strlen(b) - 4, b);
    }
    char *av[] = { "/bin/cp", job_src, job_dir, 0 };
    job_step = amiga ? 1 : 0;           /* (an Amiga font: its folder copied after the .font) */
    int r = zrun_start(&job, zrun_root(av));
    if (r < 0) info(ZTI_ERROR, 0, "cp did not start");
    else info(ZTI_INFO, 0, "Installing %s...", src);
    zt_enable(inst_b, 0);
}
static void install_done(void)
{
    say("install ended: status %d", job.status);
    if (job.status == 0 && job_step == 1) {     /* the Amiga font's folder */
        static char dsrc[ZPATH_MAX];
        snprintf(dsrc, sizeof dsrc, "%.*s", (int)strlen(job_src) - 5, job_src);
        char *av[] = { "/bin/cp", "-r", dsrc, job_dir, 0 };
        job_step = 0;
        if (zrun_start(&job, zrun_root(av)) == 0) return;
    }
    if (job.status == 0) {
        read_fonts();
        filter();
        info(ZTI_OK, 6, "Installed: every program can use it now");
    } else if (lastkind != ZTI_ERROR)
        info(ZTI_ERROR, 0, "Not installed (cp's status %d)", job.status);
    zt_enable(inst_b, 1);
}
static void pass_show(int on)
{
    asking = on;
    passrow->flags = (u8)(on ? passrow->flags & ~ZWF_HIDE : passrow->flags | ZWF_HIDE);
    zt_relayout(win);
    win->focus = on ? pass_f : list;
}
static void pass_answer(int ok)
{
    if (ok) zrun_answer(&job, passbuf); else zrun_stop(&job);
    volatile char *v = passbuf;
    for (u32 i = 0; i < sizeof passbuf; i++) v[i] = 0;
    pass_f->len = pass_f->cur = 0;
    pass_show(0);
}
static void pass_enter(struct zt_w *w) { (void)w; pass_answer(1); }

/* ================================================================ views, links, keys */
static void set_view(int v)
{
    if (v == view) return;
    view = v;
    zt_set(seg, v);
    zt_set(list, 0);
    filter();
    if (v == V_FONT && curview != V_FONT && nit[V_FONT]) open_item(V_FONT, 0, 0);
}
static void seg_changed(struct zt_w *w) { set_view(w->value); }
static void follow(const char *l)
{
    say("link %s", l);
    if (!strncmp(l, "man:", 4)) {
        int i = find_item(V_MAN, l + 4);
        if (i < 0) { info(ZTI_ERROR, 0, "No manual page %s", l + 4); return; }
        open_item(V_MAN, i, 1);
        return;
    }
    if (l[0] == '#') { int y = md_anchor(doc, l + 1); if (y >= 0) scroll_to(y); return; }
    if (strstr(l, "://")) { zx_copy(l); info(ZTI_OK, 6, "Copied the address %s", l); return; }
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s/%s", doc ? doc->dir : ".", l);
    for (int i = 0; i < nit[V_DOC]; i++) if (!strcmp(IT[V_DOC][i].path, p)) { open_item(V_DOC, i, 1); return; }
    info(ZTI_ERROR, 0, "%s is not a page here", l);
}
static void back(void)
{
    if (!nhist) return;
    nhist--;
    int i = find_item(hist[nhist].view, hist[nhist].name), s = hist[nhist].sy;
    if (i >= 0 && open_item(hist[nhist].view, i, 0) == 0) scroll_to(s);
}
static void list_chosen(struct zt_w *w)
{
    if (w->value >= 0 && w->value < norder) open_item(view, order[w->value], view != V_FONT);
}
static void inst_go(struct zt_w *w) { (void)w; install(instbuf); }
enum { A_NONE, A_UP, A_DOWN, A_PGUP, A_PGDN, A_TOP, A_END, A_BACK, A_SEARCH, A_FIND, A_NEXT, A_MAN, A_DOC, A_FONT,
       A_HELP, A_QUIT, A_CANCEL, A_INSTALL, A_N };
static const char *const actname[A_N] = { "none", "up", "down", "page-up", "page-down", "top", "end", "back", "search",
                                          "find", "next", "manuals", "documents", "fonts", "help", "quit", "cancel",
                                          "install" };
static const char defaults[] =
    "# zenith-help's keys (docs/man/zenith-help.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# Letters typed in the list search it.\n[main]\n"
    "<S-Up> page-up\n<S-Down> page-down\n<Space> page-down\n<C-Up> top\n<C-Down> end\n<BS> back\n<S-Left> back\n"
    "<C-l> search\n<C-f> find\n<C-o> install\n<F3> next\n<F2> manuals\n<F4> documents\n<F5> fonts\n<F1> help\n<Help> help\n"
    "<C-q> quit\n<C-w> quit\n<Esc> cancel\n";
static struct kbind binds[40];
static struct keyset K = { actname, A_N, binds, 0, 40, "" };
static void find_go(void)
{
    if (!doc) return;
    snprintf(doc->find, sizeof doc->find, "%s", findbuf);
    nmatch = md_matches(doc);
    int y = md_find_next(doc, 1);
    if (y >= 0) scroll_to(y - page->h / 3);
    say("find \"%s\": %d", findbuf, nmatch);
    zt_draw(page);
}
static void find_enter(struct zt_w *w) { (void)w; find_go(); }
static void act(int a)
{
    int line = zt_font[ZF_UI].height + zt_th.unit, ph = page->h, sy = page->top;
    switch (a) {
    case A_UP: scroll_to(sy - 3 * line); break;
    case A_DOWN: scroll_to(sy + 3 * line); break;
    case A_PGUP: scroll_to(sy - ph + line); break;
    case A_PGDN: scroll_to(sy + ph - line); break;
    case A_TOP: scroll_to(0); break;
    case A_END: scroll_to(doc ? doc->height : 0); break;
    case A_BACK: back(); break;
    case A_SEARCH: win->focus = search_f; zt_draw(search_f); break;
    case A_FIND: if (curview != V_FONT) { win->focus = find_f; zt_draw(find_f); } break;
    case A_NEXT: if (findbuf[0] && doc) { int y = md_find_next(doc, 1); if (y >= 0) scroll_to(y - ph / 3); zt_draw(page); } break;
    case A_MAN: set_view(V_MAN); break;
    case A_DOC: set_view(V_DOC); break;
    case A_FONT: set_view(V_FONT); break;
    case A_HELP: info(ZTI_INFO, 12, "Type to search, Return opens, BS back, Ctrl+F find in the page, F2/F4/F5 the views"); break;
    case A_INSTALL: set_view(V_FONT); win->focus = inst_f; zt_draw(inst_f); break;
    case A_QUIT: quit = 1; break;
    case A_CANCEL:
        if (bar->text) zt_info(bar, 0, 0, 0, 0, 0);
        else if (win->focus == find_f) { win->focus = list; findbuf[0] = found[0] = 0; find_f->len = find_f->cur = 0; if (doc) doc->find[0] = 0; zt_draw(page); }
        else if (searchbuf[0]) { searchbuf[0] = 0; search_f->len = search_f->cur = 0; zt_draw(search_f); filter(); win->focus = list; }
        else quit = 1;
        break;
    }
}
static int prefix;
static int keyhook(struct dpyev *e)
{
    if (e->type != EV_KEY || !win || e->win != (unsigned)win->id)
        return 0;
    int k = keys_code(e);
    if (!k) return 0;
    struct zt_w *f = win->focus;
    int infield = f == search_f || f == find_f || f == inst_f || f == sample_f || f == pass_f;
    if (asking) {                       /* sudo's question: Return answers, Esc cancels, the rest typed */
        if (k == 13 || k == 27) { pass_answer(k == 13); return 1; }
        return 0;
    }
    if (infield && k == 13) {
        if (f == find_f) find_go();
        else if (f == inst_f) install(instbuf);
        else if (f == search_f && list->value >= 0) list_chosen(list);
        return 1;
    }
    if (infield && k != 27 && k != KM_F1 + 2 && !(e->qual & (GQ_CTRL)) && k < KM_F1)
        return 0;                       /* (typing in a field: the field's) */
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (b && b->act) { act(b->act); return 1; }
    if (infield) return 0;
    if (k == 9 && doc && curview != V_FONT) {   /* Tab: the page's next link; Return follows it */
        int y = md_link_next(doc, 1);
        if (y >= 0 && (y < page->top || y > page->top + page->h - 4 * zt_th.unit)) scroll_to(y - page->h / 3);
        zt_draw(page);
        return 1;
    }
    if (k == 13 && doc && doc->hl >= 0) { follow(md_link(doc, doc->hl)); return 1; }
    if ((k >= 32 && k < 127) || k == 8) {      /* typing searches the list: into the search field */
        win->focus = search_f;
        zt_draw(search_f);
        return 0;
    }
    return 0;
}
static void b_back(struct zt_w *w) { (void)w; back(); }
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[2][5] = { { A_BACK, A_FIND, A_NEXT, A_QUIT }, { A_MAN, A_DOC, A_FONT } };
    if (m >= 0 && m < 2 && item >= 0 && item < 5 && map[m][item]) act(map[m][item]);
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }
static void on_drop(struct zt_win *w, const char *paths)
{
    (void)w;
    char p[ZPATH_MAX];
    const char *nl = strchr(paths, '\n');
    snprintf(p, sizeof p, "%.*s", nl ? (int)(nl - paths) : (int)strlen(paths), paths);
    if (zext(p, ".ttf") || zext(p, ".font")) {
        set_view(V_FONT);
        snprintf(instbuf, sizeof instbuf, "%s", p);
        inst_f->len = inst_f->cur = (unsigned short)strlen(instbuf);
        zt_draw(inst_f);
        install(p);
    } else if (zext(p, ".md") || zext(p, ".txt")) {
        list_add(V_DOC, strrchr(p, '/') ? strrchr(p, '/') + 1 : p, p, 0);
        open_item(V_DOC, nit[V_DOC] - 1, 1);
    }
}
static int last_choice = -1;
static char last_sample[128];
static void idle(void)
{
    if (job.pid && !job.done) {
        zrun_poll(&job);
        if (job.asked && !asking) {
            info(ZTI_WARN, 0, "Installing a font needs your password (sudo)");
            pass_show(1);
        }
        if (job.done) install_done();
    }
    if (doc && md_pics_step(doc)) { zt_docview_set(page, doc->height, page->top); zt_draw(page); }
    if (strcmp(searchbuf, searched)) {  /* the search field changed: the list again */
        snprintf(searched, sizeof searched, "%s", searchbuf);
        zt_set(list, 0);
        filter();
    }
    if (strcmp(findbuf, found)) {
        snprintf(found, sizeof found, "%s", findbuf);
        if (doc) { doc->fpc = -1; if (findbuf[0]) find_go(); else { doc->find[0] = 0; zt_draw(page); } }
    }
    if (view == V_FONT && list->value != last_choice && list->value >= 0 && list->value < norder)
        open_item(V_FONT, order[list->value], 0);
    last_choice = list->value;
    if (strcmp(samplebuf, last_sample)) { snprintf(last_sample, sizeof last_sample, "%s", samplebuf); zt_draw(fontview); }
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, fonts = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-f")) fonts = 1;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    u32 t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);
    read_lists();
    say("%d manual pages, %d documents, %d fonts", nit[V_MAN], nit[V_DOC], nit[V_FONT]);

    int u = zt_th.unit;
    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox());
    back_b = zt_add(head, zt_button("<", b_back));
    title_l = zt_add(head, zt_label("Help"));
    title_l->flags |= ZWF_GROW;
    find_f = zt_add(head, zt_field(findbuf, sizeof findbuf, find_enter));
    find_f->sw = (short)(40 * u);
    bar = zt_add(root, zt_infobar());
    passrow = zt_add(root, zt_hbox());
    passrow->flags |= ZWF_HIDE;
    zt_add(passrow, zt_label("Password (sudo)"));
    pass_f = zt_add(passrow, zt_field(passbuf, sizeof passbuf, pass_enter));
    pass_f->flags |= ZWF_GROW;
    zt_secret(pass_f, 1);
    struct zt_w *body = zt_add(root, zt_hbox());
    body->flags |= ZWF_GROW | ZWF_FILL;
    side = zt_add(body, zt_vbox());
    side->flags |= ZWF_FILL;
    seg = zt_add(side, zt_segment(tabn, 3, 0, seg_changed));
    search_f = zt_add(side, zt_field(searchbuf, sizeof searchbuf, 0));
    search_f->flags |= ZWF_FILL;
    list = zt_add(side, zt_list(0, item_of, list_chosen));
    list->icon = icon_of;
    list->flags |= ZWF_GROW | ZWF_FILL;
    list->sw = (short)(36 * u);
    struct zt_w *right = zt_add(body, zt_vbox());
    right->flags |= ZWF_GROW | ZWF_FILL;
    page = zt_add(right, zt_docview(paint_page, page_input, 0));
    fontsbox = zt_add(right, zt_vbox());
    fontsbox->flags |= ZWF_GROW | ZWF_FILL | ZWF_HIDE;
    zt_add(fontsbox, zt_head("Install a font file"));
    struct zt_w *irow = zt_add(fontsbox, zt_hbox());
    inst_f = zt_add(irow, zt_field(instbuf, sizeof instbuf, inst_go));
    inst_f->flags |= ZWF_GROW;
    inst_b = zt_add(irow, zt_button("Install", inst_go));
    struct zt_w *note = zt_add(fontsbox, zt_label("A .ttf, or an Amiga .font with its folder; or drop the file on this window."));
    note->flags |= ZWF_SMALL | ZWF_DIM;
    zt_add(fontsbox, zt_sep());
    sample_f = zt_add(fontsbox, zt_field(samplebuf, sizeof samplebuf, 0));
    fontview = zt_add(fontsbox, zt_canvas(0, 0, paint_fonts, 0));
    zt_enable(back_b, 0);
    filter();

    if (ww <= 0 || wh <= 0) {          /* (the size it had when it last closed, else a default) */
        int sw = 190 * u, sh = 140 * u;
        zx_size_load(ME, &sw, &sh);
        ww = ww > 0 ? ww : sw;
        wh = wh > 0 ? wh : sh;
    }
    if (ww < 100 * u) side->flags |= ZWF_HIDE;      /* (a narrow window: the page alone) */
    win = zt_window_at("Help", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = list;
    zt_event_hook = keyhook;
    zt_accept_drops(win, on_drop);
    zt_menu(win, "Help\tBack\tFind\tFind next\tQuit\nView\tManual pages\tDocuments\tFonts\n");
    zt_step(0);
    if (fonts) set_view(V_FONT);
    else if (a < argc) {                /* a page by its name, or a file */
        int i = find_item(V_MAN, argv[a]);
        if (i >= 0) open_item(V_MAN, i, 0);
        else if (zext(argv[a], ".ttf") || zext(argv[a], ".font")) {   /* a font file from Files: ready to install */
            set_view(V_FONT);
            snprintf(instbuf, sizeof instbuf, "%s", argv[a]);
            inst_f->len = inst_f->cur = (unsigned short)strlen(instbuf);
            info(ZTI_INFO, 0, "Install puts %s with the system's fonts", argv[a]);
        }
        else if (argv[a][0] == '/' || zext(argv[a], ".md")) { list_add(V_DOC, argv[a], argv[a], 0); open_item(V_DOC, nit[V_DOC] - 1, 0); }
        else info(ZTI_ERROR, 0, "No manual page %s", argv[a]);
    }
    zt_step(0);
    say("shown in %u ms", (sys_hrtime() - t0) / 709u);
    while (!quit && zt_step((job.pid && !job.done) || (doc && md_pics_left(doc)) ? 5 : -1) > 0)    /* (asleep until an
                                         * event unless a job runs or a page's pictures are still being read) */
        idle();
    if (job.pid && !job.done) zrun_stop(&job);
    fonts_free();
    md_free(doc);
    zx_size_save(ME, win->w, win->h);
    zt_end();
    return 0;
}
