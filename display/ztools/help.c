/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-help: Zenith's help and fonts (DESIGN D71 4.6, docs/d71-zenith-tools.md; docs/man/zenith-help.txt). A sidebar
 * (a search, Manual pages / Documents / Fonts, the list) and the page: a manual page (/usr/man/NAME.txt) turned into
 * the Markdown model and drawn by mdr.c, as a document (/usr/share/doc) is; NAME(N) references are links. The Fonts
 * view shows every TrueType and Amiga bitmap font in samples of several sizes and installs a font file. */
#include "zx.h"
#include "mdr.h"
#include "zrun.h"

static const char USAGE[] = "usage: zenith-help [-v] [-at X Y] [-size W H] [PAGE | -f]\n       zenith-help -K\n";
#define MANDIR "/usr/man"
#define DOCDIR "/usr/share/doc"
#define TTFDIR "/usr/share/fonts/truetype"
#define AMIDIR "/usr/share/fonts/amiga"

/* ================================================================ the lists */
enum { V_MAN, V_DOC, V_FONT };
struct item { char name[48]; char *about; char path[ZPATH_MAX]; u8 kind; };   /* kind (fonts): 0 TrueType, 1 Amiga */
static struct item *IT[3];
static int nit[3], have_about;
static int view;
static int order[1024], norder;
static struct zx_field search, findf, inst;
static int focus;                       /* 0 the list, 1 the search, 2 find, 3 the font path */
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
static int ends(const char *s, const char *e) { u32 n = strlen(s), k = strlen(e); return n > k && !strcmp(s + n - k, e); }
static void read_dir(int v, const char *dir, int depth)
{
    char **names = 0;
    int err = 0, n = dir_list_some(dir, &names, &err);
    for (int i = 0; i < n; i++) {
        char *p = path_join(dir, names[i]);
        if (!p) continue;
        struct ustat st;
        if (v == V_MAN && ends(names[i], ".txt")) { char nm[48]; snprintf(nm, sizeof nm, "%.*s", (int)strlen(names[i]) - 4, names[i]); list_add(v, nm, p, 0); }
        else if (v == V_DOC && (ends(names[i], ".md") || ends(names[i], ".txt"))) {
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
        if (ends(names[i], ".ttf")) {
            char nm[48], p[ZPATH_MAX];
            snprintf(nm, sizeof nm, "%.*s", (int)strlen(names[i]) - 4, names[i]);
            snprintf(p, sizeof p, "%s/%s", TTFDIR, names[i]);
            list_add(V_FONT, nm, p, 0);
        }
    if (names) dir_free(names, n);
    names = 0;
    n = dir_list_some(AMIDIR, &names, &err);
    for (int i = 0; i < n; i++)
        if (ends(names[i], ".font")) {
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
static struct zx_col lcols[] = { { "Page", 0, 0 } };
static struct zx_table T = { 0, 0, 0, 0, lcols, 1, 0, -1, 0, -1, 0, -1, 0, 0, 0, { 0 }, { 0 } };
static void filter(void)
{
    norder = 0;
    const char *w = search.e.b;
    if (*w && view == V_MAN) read_abouts();
    for (int pass = 0; pass < 2; pass++)      /* names first, then the summaries */
        for (int i = 0; i < nit[view] && norder < 1024; i++) {
            int byname = !*w || has(IT[view][i].name, w);
            if (pass == 0 ? byname : !byname && has(IT[view][i].about, w)) order[norder++] = i;
        }
    T.count = norder;
    if (T.sel >= norder) T.sel = norder - 1;
    T.top = 0;
}
static const char *cell(int r, int c) { (void)c; return IT[view][order[r]].name; }
static int icon(int r) { return zt_icon(view == V_FONT ? "font" : view == V_MAN ? "text" : "document", 16) + 0 * r; }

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
static int sy, cur = -1, curview = -1;
static char title[96], cur_name[48];
#define NHIST 16
static struct { int view; char name[48]; int sy; } hist[NHIST];
static int nhist;
static struct zx_bar bar;
static struct zx_scroll psb;
static int nmatch;
enum { D_HEAD = 1, D_BAR = 2, D_SIDE = 4, D_PAGE = 8 };
static int hh, sidew, py0, ph, colx, colw, hot = -1;
static struct zx_seg tabs;
static const char *const tabn[] = { "Manuals", "Documents", "Fonts" };
static void layout(void);
static void fonts_free(void);
static int open_item(int v, int i, int push)
{
    struct item *it = &IT[v][i];
    if (push && cur >= 0 && curview != V_FONT) {
        if (nhist == NHIST) { memmove(&hist[0], &hist[1], sizeof hist[0] * (NHIST - 1)); nhist--; }
        hist[nhist].view = curview; snprintf(hist[nhist].name, sizeof hist[0].name, "%s", cur_name); hist[nhist].sy = sy;
        nhist++;
    }
    cur = i;
    curview = v;
    snprintf(cur_name, sizeof cur_name, "%s", it->name);
    sy = 0;
    if (v == V_FONT) {
        md_free(doc);
        doc = 0;
        fonts_free();
        snprintf(title, sizeof title, "%s", it->name);
        zx_dirty = ZX_ALL;
        zx_say_verbose("font %s (%s)", it->name, it->kind ? "Amiga" : "TrueType");
        return 0;
    }
    u32 len = 0, t0 = sys_hrtime();
    char *t = zslurp(it->path, 2u << 20, &len);
    if (!t) { zx_bar_set(&bar, ZXI_ERR, "%s: %s", it->path, zwhy("cannot be read")); return -1; }
    char *md = t;
    u32 mlen = len;
    if (v == V_MAN || ends(it->path, ".txt")) { md = man2md(t, len, &mlen); free(t); t = md; }
    char dir[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", it->path);
    char *sl = strrchr(dir, '/');
    if (sl) *sl = 0;
    md_free(doc);
    doc = md ? md_parse(md, mlen, dir) : 0;
    free(t);
    snprintf(title, sizeof title, v == V_MAN ? "%s(1)" : "%s", it->name);
    if (findf.e.n && doc) snprintf(doc->find, sizeof doc->find, "%s", findf.e.b);
    layout();
    if (doc && zx_verbose) {
        char *x = md_text_of(doc, 0, 3);
        zx_say_verbose("opened %s in %u ms: %s", it->name, (sys_hrtime() - t0) / 709u, x ? x : "");
        free(x);
    }
    zx_dirty = ZX_ALL;
    return 0;
}
static int find_item(int v, const char *name)
{
    for (int i = 0; i < nit[v]; i++) if (!strcmp(IT[v][i].name, name)) return i;
    return -1;
}

/* ---- the fonts' samples ---- */
static struct dpyfont sf[6];
static int nsf, sfsize[6];
static char sample[128] = "The quick brown fox jumps over the lazy dog";
static struct zx_field samplef;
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
    zx_say_verbose("font %s: %d sizes loaded in %u ms", it->name, nsf, (sys_hrtime() - t0) / 709u);
}

/* ---- installing a font file ---- */
static struct zrun job;
static char job_dir[ZPATH_MAX], job_src[ZPATH_MAX];
static int job_step;
static struct zx_field pass;
static void job_line(struct zrun *r, const char *l)
{
    (void)r;
    zx_say_verbose("install: %s", l);
    if (*l && strncmp(l, "[sudo]", 6)) zx_bar_set(&bar, ZXI_ERR, "%s", l);
}
static void install(const char *src)
{
    struct ustat st;
    if (!*src) { zx_bar_set(&bar, ZXI_ERR, "Type the font file's path, or drop it here"); return; }
    if (sys_stat(src, &st) < 0) { zx_bar_set(&bar, ZXI_ERR, "%s: %s", src, zwhy("not found")); return; }
    int ttf = ends(src, ".ttf") || ends(src, ".TTF"), amiga = ends(src, ".font");
    if (!ttf && !amiga) { zx_bar_set(&bar, ZXI_ERR, "Not a font file: a .ttf (TrueType) or an Amiga .font"); return; }
    snprintf(job_src, sizeof job_src, "%s", src);
    snprintf(job_dir, sizeof job_dir, "%s/", ttf ? TTFDIR : AMIDIR);
    job.on_line = job_line;
    char *av[] = { "/bin/cp", job_src, job_dir, 0 };
    job_step = amiga ? 1 : 0;           /* (an Amiga font: its folder copied after the .font) */
    int r = zrun_start(&job, zrun_root(av));
    zx_bar_set(&bar, ZXI_INFO, r < 0 ? "cp did not start" : "Installing %s...", src);
    bar.until = 0;
}
static void install_done(void)
{
    zx_say_verbose("install ended: status %d", job.status);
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
        zx_bar_set(&bar, ZXI_OK, "Installed: every program can use it now");
    } else if (bar.kind != ZXI_ERR)
        zx_bar_set(&bar, ZXI_ERR, "Not installed (cp's status %d)", job.status);
    layout();
    zx_dirty = ZX_ALL;
}

/* ================================================================ layout and drawing */
static int inst_bx, inst_bw;
static void layout(void)
{
    int ch = zt_th.control, sbw = zt_th.scrollbar > 0 ? zt_th.scrollbar : 3 * U;
    hh = zx_head_h();
    sidew = zx_W >= 150 * U ? 44 * U : zx_W >= 100 * U ? 36 * U : 0;     /* (D108: 240 -> 176 at 14 lines) */
    py0 = hh + (bar.kind ? zx_bar_h() : 0);
    ph = zx_H - py0;
    tabs.x = 3 * U; tabs.y = py0 + 2 * U; tabs.h = ch; tabs.n = 3; tabs.label = tabn; tabs.sel = view;
    int segw = zx_segw(tabn, 3);
    if (sidew && segw + 6 * U > sidew) sidew = segw + 6 * U;
    search.x = 3 * U; search.y = tabs.y + ch + 2 * U; search.w = sidew - 6 * U; search.h = ch;
    T.x = 0; T.y = search.y + ch + 2 * U; T.w = sidew; T.h = zx_H - T.y;
    T.cell = cell; T.icon = icon;
    lcols[0].name = view == V_FONT ? "Font" : view == V_DOC ? "Document" : "Page";
    int room = zx_W - sidew - sbw - 12 * U;
    colw = room > 180 * U ? 180 * U : room;
    colx = sidew + (zx_W - sidew - sbw - colw) / 2;
    findf.h = ch; findf.w = 40 * U; findf.x = zx_W - 3 * U - findf.w; findf.y = (hh - ch) / 2;
    if (doc && doc->width != colw) md_layout(doc, colw);
    psb = (struct zx_scroll){ zx_W - sbw, py0, sbw, ph, doc ? doc->height : 0, ph, sy, psb.drag, psb.dy };
    zx_scroll_clamp(&psb);
    sy = psb.pos;
    inst_bw = zx_buttonw("Install");
}
static void draw_head(void)
{
    unsigned bg = C(ZC_WINDOW);
    int ch = zt_th.control, y = (hh - ch) / 2, bw = ch + 2 * U;
    zt_fill(zx_win, 0, 0, zx_W, hh, bg);
    zt_fill(zx_win, 0, hh - 1, zx_W, 1, C(ZC_BORDER));
    zx_button(3 * U, y, bw, ch, "<", (nhist ? 0 : ZXB_OFF) | (hot == 1 ? ZXB_HOT : 0), bg);
    int tx = 6 * U + bw;
    zx_text(ZF_BOLD, tx, zx_ty(ZF_BOLD, y, ch), findf.x - tx - 3 * U, C(ZC_TEXT), (int)bg, title[0] ? title : "Help");
    if (curview != V_FONT) { findf.focus = focus == 2; zx_field_draw(&findf, bg); }
}
static void draw_side(void)
{
    if (!sidew) return;
    unsigned bg = C(ZC_GROUP);
    zt_fill(zx_win, 0, py0, sidew, T.y - py0, bg);
    zt_fill(zx_win, sidew - 1, py0, 1, zx_H - py0, C(ZC_BORDER));
    tabs.sel = view;
    zx_seg_draw(&tabs, bg);
    search.focus = focus == 1;
    zx_field_draw(&search, bg);
    if (!norder) {
        zt_fill(zx_win, 0, T.y, sidew - 1, T.h, bg);
        const char *t = search.e.n ? "Nothing matches." : view == V_DOC ? "No documents in /usr/share/doc." :
                        view == V_FONT ? "No fonts installed." : "No manual pages.";
        zx_text(ZF_SMALL, 3 * U, T.y + 2 * U, sidew - 6 * U, C(ZC_DIM), (int)bg, t);
        return;
    }
    T.w = sidew - 1;
    T.sel = curview == view ? -1 : T.sel;
    for (int k = 0; k < norder; k++) if (curview == view && order[k] == cur) T.sel = k;
    zx_table_draw(&T);
}
static void draw_fonts(void)
{
    unsigned bg = C(ZC_FIELD);
    int x = sidew + 6 * U, w = zx_W - x - 6 * U, y = py0 + 4 * U, ch = zt_th.control;
    zt_fill(zx_win, sidew, py0, zx_W - sidew, ph, bg);
    /* installing: a path and the button, at the top */
    zt_text(zx_win, ZF_BOLD, x, y, C(ZC_TEXT), (int)bg, "Install a font file", 19);
    y += zx_fh(ZF_BOLD) + 2 * U;
    inst.x = x; inst.y = y; inst.h = ch; inst.w = w - inst_bw - 2 * U;
    if (inst.w > 100 * U) inst.w = 100 * U;
    inst.focus = focus == 3;
    zx_field_draw(&inst, bg);
    inst_bx = inst.x + inst.w + 2 * U;
    zx_button(inst_bx, y, inst_bw, ch, "Install", (job.pid && !job.done ? ZXB_OFF : ZXB_DEF) | (hot == 5 ? ZXB_HOT : 0), bg);
    y += ch + U;
    zx_text(ZF_SMALL, x, y, w, C(ZC_DIM), (int)bg, "A .ttf, or an Amiga .font with its folder; or drop the file on this window.");
    y += zx_fh(ZF_SMALL) + 5 * U;
    zt_fill(zx_win, x, y, w, 1, C(ZC_BORDER));
    y += 4 * U;
    if (cur < 0 || curview != V_FONT) {
        zx_text(ZF_HEAD, x, y, w, C(ZC_DIM), (int)bg, "Choose a font at the left");
        return;
    }
    struct item *it = &IT[V_FONT][cur];
    fonts_load();
    zt_text(zx_win, ZF_HEAD, x, y, C(ZC_TEXT), (int)bg, it->name, (int)strlen(it->name));
    y += zx_fh(ZF_HEAD);
    zx_text(ZF_SMALL, x, y, w, C(ZC_DIM), (int)bg, it->kind ? "Amiga bitmap font: drawn sharp at the sizes it has" :
            "TrueType: drawn smooth at any size");
    y += zx_fh(ZF_SMALL) + 3 * U;
    samplef.x = x; samplef.y = y; samplef.w = w > 100 * U ? 100 * U : w; samplef.h = ch;
    samplef.focus = focus == 4;
    zx_field_draw(&samplef, bg);
    y += ch + 4 * U;
    const char *s = samplef.e.n ? samplef.e.b : sample;
    for (int i = 0; i < nsf && y + sf[i].height <= zx_H - 2 * U; i++) {
        char l[16];
        snprintf(l, sizeof l, "%d", sfsize[i]);
        zx_textr(ZF_SMALL, x + 8 * U, y + sf[i].baseline - zt_font[ZF_SMALL].baseline, C(ZC_DIM), (int)bg, l);
        int n = (int)strlen(s), tx = x + 11 * U;
        dpy_clip(zx_win, tx, y, zx_W - tx - 4 * U, sf[i].height);
        if (zt_rgb) dpy_rtext(zx_win, &sf[i], tx, y, C(ZC_FIELD_TEXT) | 0xFF000000u, bg | 0xFF000000u, 0, s, n);
        else dpy_textf(zx_win, &sf[i], tx, y, 1, 0, 0, s, n);
        dpy_clip(zx_win, 0, 0, 0, 0);
        y += sf[i].height + 3 * U;
    }
    if (y + 2 * zx_fh(ZF_UI) <= zx_H && nsf) {     /* the letters, at the second size */
        static const char *const rows[2] = { "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz", "0123456789 !?&@#%()[]{} \xc3\x85\xc3\x84\xc3\x96\xc3\xa5\xc3\xa4\xc3\xb6\xc3\xa9\xc3\xbc\xc3\x9f" };
        struct dpyfont *f = &sf[nsf > 1 ? 1 : 0];
        for (int r = 0; r < 2 && y + f->height <= zx_H - 2 * U; r++) {
            dpy_clip(zx_win, x, y, zx_W - x - 4 * U, f->height);
            if (zt_rgb) dpy_rtext(zx_win, f, x, y, C(ZC_DIM) | 0xFF000000u, bg | 0xFF000000u, 0, rows[r], (int)strlen(rows[r]));
            dpy_clip(zx_win, 0, 0, 0, 0);
            y += f->height + U;
        }
    }
}
static void draw_page(void)
{
    if (view == V_FONT || curview == V_FONT) { if (curview == V_FONT || view == V_FONT) { draw_fonts(); return; } }
    unsigned bg = C(ZC_FIELD);
    if (!doc) {
        zt_fill(zx_win, sidew, py0, zx_W - sidew, ph, bg);
        int x = sidew + 6 * U;
        zx_text(ZF_HEAD, x, py0 + 6 * U, zx_W - x - 4 * U, C(ZC_TEXT), (int)bg, "Help");
        zx_text(ZF_UI, x, py0 + 7 * U + zx_fh(ZF_HEAD), zx_W - x - 4 * U, C(ZC_DIM), (int)bg,
                "Choose a page at the left, or type a few letters to search the manual.");
        return;
    }
    zt_fill(zx_win, sidew, py0, colx - sidew, ph, bg);
    zt_fill(zx_win, colx + colw, py0, psb.x - colx - colw, ph, bg);
    md_draw(doc, zx_win, colx, py0, colw, ph, sy, bg);
    psb.total = doc->height; psb.view = ph; psb.pos = sy;
    zx_scroll_draw(&psb, bg);
}
static void draw(unsigned d)
{
    if (d & D_HEAD) draw_head();
    if (d & D_BAR) { bar.x = 0; bar.y = hh; bar.w = zx_W; bar.h = bar.kind ? zx_bar_h() : 0; zx_bar_draw(&bar); }
    if (d & D_SIDE) draw_side();
    if (d & D_PAGE) draw_page();
}
static void scroll_to(int y)
{
    if (!doc) return;
    int o = sy;
    sy = y > doc->height - ph ? doc->height - ph : y;
    if (sy < 0) sy = 0;
    if (sy != o) zx_dirty |= D_PAGE;
}
static void set_view(int v)
{
    if (v == view) return;
    view = v;
    T.sel = -1;
    filter();
    if (v == V_FONT && (curview != V_FONT) && nit[V_FONT]) open_item(V_FONT, 0, 0);
    zx_dirty = ZX_ALL;
}

/* ================================================================ links, keys, the mouse */
static void follow(const char *l)
{
    zx_say_verbose("link %s", l);
    if (!strncmp(l, "man:", 4)) {
        int i = find_item(V_MAN, l + 4);
        if (i < 0) { zx_bar_set(&bar, ZXI_ERR, "No manual page %s", l + 4); return; }
        open_item(V_MAN, i, 1);
        return;
    }
    if (l[0] == '#') { int y = md_anchor(doc, l + 1); if (y >= 0) scroll_to(y); return; }
    if (strstr(l, "://")) { zx_copy(l); zx_bar_set(&bar, ZXI_OK, "Copied the address %s", l); return; }
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s/%s", doc ? doc->dir : ".", l);
    for (int i = 0; i < nit[V_DOC]; i++) if (!strcmp(IT[V_DOC][i].path, p)) { open_item(V_DOC, i, 1); return; }
    zx_bar_set(&bar, ZXI_ERR, "%s is not a page here", l);
}
static void back(void)
{
    if (!nhist) return;
    nhist--;
    int i = find_item(hist[nhist].view, hist[nhist].name), s = hist[nhist].sy;
    if (i >= 0 && open_item(hist[nhist].view, i, 0) == 0) { sy = s; layout(); zx_dirty = ZX_ALL; }
}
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
    snprintf(doc->find, sizeof doc->find, "%s", findf.e.b);
    nmatch = md_matches(doc);
    int y = md_find_next(doc, 1);
    if (y >= 0) scroll_to(y - ph / 3);
    zx_say_verbose("find \"%s\": %d", findf.e.b, nmatch);
    zx_dirty |= D_PAGE;
}
static void act(int a)
{
    int line = zx_fh(ZF_UI) + U;
    switch (a) {
    case A_UP: scroll_to(sy - 3 * line); break;
    case A_DOWN: scroll_to(sy + 3 * line); break;
    case A_PGUP: scroll_to(sy - ph + line); break;
    case A_PGDN: scroll_to(sy + ph - line); break;
    case A_TOP: scroll_to(0); break;
    case A_END: scroll_to(doc ? doc->height : 0); break;
    case A_BACK: back(); break;
    case A_SEARCH: focus = 1; break;
    case A_FIND: focus = 2; break;
    case A_NEXT: if (findf.e.n && doc) { int y = md_find_next(doc, 1); if (y >= 0) scroll_to(y - ph / 3); zx_dirty |= D_PAGE; } break;
    case A_MAN: set_view(V_MAN); break;
    case A_DOC: set_view(V_DOC); break;
    case A_FONT: set_view(V_FONT); break;
    case A_HELP:
        zx_bar_set(&bar, ZXI_INFO, "Type to search, Return opens, BS back, Ctrl+F find in the page, F2/F4/F5 the views");
        bar.until = sys_ticks() + 1200;
        break;
    case A_INSTALL: set_view(V_FONT); focus = 3; break;
    case A_QUIT: zx_quit = 1; break;
    case A_CANCEL:
        if (bar.kind) bar.kind = 0;
        else if (focus == 2) { focus = 0; if (doc) doc->find[0] = 0; }
        else if (search.e.n) { zx_field_set(&search, ""); filter(); }
        else zx_quit = 1;
        break;
    }
    layout();
    zx_dirty = ZX_ALL;
}
static void key(const struct dpyev *e, int code)
{
    (void)e;
    if (bar.field) {
        if (code == 13 || code == 27) {
            if (code == 13) zrun_answer(&job, pass.e.b); else zrun_stop(&job);
            memset(pass.buf, 0, sizeof pass.buf);
            zx_field_set(&pass, "");
            bar.field = 0;
            bar.kind = ZXI_INFO;
            bar.nbtn = 0;
        } else zx_field_key(&pass, code);
        zx_dirty = ZX_ALL;
        return;
    }
    if (focus >= 2) {                   /* find, the font's path, the sample */
        struct zx_field *f = focus == 2 ? &findf : focus == 3 ? &inst : &samplef;
        if (code == 13) { if (focus == 2) find_go(); else if (focus == 3) install(inst.e.b); zx_dirty = ZX_ALL; return; }
        if (code != 27) {
            int r = zx_field_key(f, code);
            if (r != ZLED_OTHER) { if (focus == 2 && r == ZLED_MORE) { if (doc) doc->fpc = -1; find_go(); } zx_dirty = ZX_ALL; return; }
        }
    }
    int a = zx_action(&K, code);
    if (a) { act(a); return; }
    if (code == 9 && doc) {             /* Tab: the page's next link; Return follows it */
        int y = md_link_next(doc, 1);
        if (y >= 0 && (y < sy || y > sy + ph - 4 * U)) scroll_to(y - ph / 3);
        zx_dirty |= D_PAGE;
        return;
    }
    if (code == 13 && doc && doc->hl >= 0) { follow(md_link(doc, doc->hl)); return; }
    if (code == 13 && T.sel >= 0 && T.sel < norder) { open_item(view, order[T.sel], 1); return; }
    if (zx_table_key(&T, code)) { zx_dirty |= D_SIDE; if (view == V_FONT && T.sel >= 0) open_item(V_FONT, order[T.sel], 0); return; }
    if (code == KM_UP || code == KM_DOWN) { act(code == KM_UP ? A_UP : A_DOWN); return; }
    if ((code >= 32 && code < 127) || code == 8) {     /* typing searches the list */
        focus = 1;
        zx_field_key(&search, code);
        T.sel = 0;
        filter();
        zx_dirty = ZX_ALL;
    }
}
static int hit(int x, int y)
{
    int ch = zt_th.control, by = (hh - ch) / 2;
    if (y >= by && y < by + ch && x >= 3 * U && x < 3 * U + ch + 2 * U) return 1;
    if (curview != V_FONT && y >= by && y < by + ch && x >= findf.x) return 2;
    if (sidew && x < sidew && y >= search.y && y < search.y + ch) return 3;
    if (curview == V_FONT || view == V_FONT) {
        if (y >= inst.y && y < inst.y + ch && x >= inst.x && x < inst.x + inst.w) return 4;
        if (y >= inst.y && y < inst.y + ch && x >= inst_bx && x < inst_bx + inst_bw) return 5;
        if (y >= samplef.y && y < samplef.y + ch && x >= samplef.x && x < samplef.x + samplef.w) return 6;
    }
    return -1;
}
static void button(const struct dpyev *e)
{
    if ((e->code & 0x7F) != 1) return;
    int x = e->x, y = e->y, b;
    if (e->code & 0x80) {
        if (psb.drag) psb.drag = 0;
        if (T.sb.drag) T.sb.drag = 0;
        return;
    }
    if ((b = zx_bar_at(&bar, x, y)) >= 0) { bar.kind = 0; layout(); zx_dirty = ZX_ALL; return; }
    int h = hit(x, y);
    focus = h == 2 ? 2 : h == 3 ? 1 : h == 4 ? 3 : h == 6 ? 4 : 0;
    if (h == 1) { back(); return; }
    if (h == 5) { install(inst.e.b); zx_dirty = ZX_ALL; return; }
    if (h >= 2) { zx_field_click(h == 2 ? &findf : h == 3 ? &search : h == 4 ? &inst : &samplef, x); zx_dirty = ZX_ALL; return; }
    if ((b = zx_seg_at(&tabs, x, y)) >= 0) { set_view(b); return; }
    if (sidew && x < sidew) {
        if (zx_scroll_press(&T.sb, x, y)) { T.top = T.sb.pos; zx_dirty |= D_SIDE; return; }
        int r = zx_table_at(&T, x, y);
        if (r >= 0) { T.sel = r; open_item(view, order[r], view != V_FONT); }
        return;
    }
    if (doc && zx_scroll_press(&psb, x, y)) { scroll_to(psb.pos); return; }
    if (doc && y >= py0) {
        int l = md_link_at(doc, x - colx, y - py0 + sy);
        if (l >= 0) follow(md_link(doc, l));
    }
    zx_dirty |= D_HEAD | D_SIDE;
}
static void motion(const struct dpyev *e)
{
    if (psb.drag) { if (zx_scroll_motion(&psb, e->y)) scroll_to(psb.pos); return; }
    if (T.sb.drag) { if (zx_scroll_motion(&T.sb, e->y)) { T.top = T.sb.pos; zx_dirty |= D_SIDE; } return; }
    int h = hit(e->x, e->y), s = zx_seg_at(&tabs, e->x, e->y);
    if (h != hot || s != tabs.hot) { hot = h; tabs.hot = s; zx_dirty |= D_HEAD | D_SIDE | (view == V_FONT ? D_PAGE : 0); }
    int r = sidew && e->x < sidew ? zx_table_at(&T, e->x, e->y) : -1;
    if (r != T.hot) { int o = T.hot; T.hot = r; zx_table_row(&T, o); zx_table_row(&T, r); }
}
static void dropped(const char *paths)
{
    char p[ZPATH_MAX];
    const char *nl = strchr(paths, '\n');
    snprintf(p, sizeof p, "%.*s", nl ? (int)(nl - paths) : (int)strlen(paths), paths);
    if (ends(p, ".ttf") || ends(p, ".font")) { set_view(V_FONT); zx_field_set(&inst, p); install(p); }
    else if (ends(p, ".md") || ends(p, ".txt")) {
        list_add(V_DOC, strrchr(p, '/') ? strrchr(p, '/') + 1 : p, p, 0);
        open_item(V_DOC, nit[V_DOC] - 1, 1);
    }
    zx_dirty = ZX_ALL;
}
static int lastbar;
static void idle(void)
{
    if (job.pid && !job.done) {
        zrun_poll(&job);
        if (job.asked && !bar.field) {
            zx_bar_set(&bar, ZXI_ASK, "Installing a font needs your password (sudo)");
            bar.field = &pass;
            pass.secret = 1;
            pass.focus = 1;
            bar.btn[0] = "OK"; bar.nbtn = 1;
            layout();
            zx_dirty = ZX_ALL;
        }
        if (job.done) install_done();
    }
    if (doc && md_pics_step(doc)) { layout(); zx_dirty |= D_PAGE; }
    if (zx_bar_tick(&bar) || (bar.kind != 0) != lastbar) { lastbar = bar.kind != 0; layout(); zx_dirty = ZX_ALL; }
}
static void menu(int m, int item)
{
    static const u8 map[2][5] = { { A_BACK, A_FIND, A_NEXT, A_QUIT }, { A_MAN, A_DOC, A_FONT } };
    if (m >= 0 && m < 2 && item >= 0 && item < 5 && map[m][item]) act(map[m][item]);
}
static struct zx_app app = { "zenith-help", "Help", 0, 0, 0, 0, layout, draw, key, button, motion, menu, dropped, idle, 0 };

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0, fonts = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
        else if (!strcmp(argv[a], "-f")) fonts = 1;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    u32 t0 = sys_hrtime();
    zx_field_init(&search, "", "Search");
    zx_field_init(&findf, "", "Find in the page");
    zx_field_init(&inst, "", "/path/to/font.ttf");
    zx_field_init(&samplef, "", "Type a sample");
    zx_field_init(&pass, "", "Password");
    app.w = 190 * 4;
    app.h = 140 * 4;
    app.minw = 80 * 4;
    app.minh = 50 * 4;
    if (zx_open(&app, ax, ay, ww, wh) < 0)
        return 1;
    zx_keys(&K, defaults, sizeof defaults - 1);
    static const char m[] = "Help\tBack\tFind\tFind next\tQuit\nView\tManual pages\tDocuments\tFonts\n";
    dpy_menu(zx_win, m, (int)sizeof m - 1);
    read_lists();
    zx_say_verbose("%d manual pages, %d documents, %d fonts", nit[V_MAN], nit[V_DOC], nit[V_FONT]);
    filter();
    if (fonts) { set_view(V_FONT); }
    else if (a < argc) {                /* a page by its name, or a file */
        int i = find_item(V_MAN, argv[a]);
        if (i >= 0) open_item(V_MAN, i, 0);
        else if (ends(argv[a], ".ttf") || ends(argv[a], ".font")) {   /* a font file from Files: ready to install */
            set_view(V_FONT);
            zx_field_set(&inst, argv[a]);
            zx_bar_set(&bar, ZXI_INFO, "Install puts %s with the system's fonts", argv[a]);
        }
        else if (argv[a][0] == '/' || ends(argv[a], ".md")) { list_add(V_DOC, argv[a], argv[a], 0); open_item(V_DOC, nit[V_DOC] - 1, 0); }
        else zx_bar_set(&bar, ZXI_ERR, "No manual page %s", argv[a]);
    }
    layout();
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms", (sys_hrtime() - t0) / 709u);
    for (;;) {
        int fds[2], n = 0;
        if (doc && md_pics_fd(doc) >= 0) fds[n++] = md_pics_fd(doc);
        if (job.pid && !job.done && job.out >= 0) fds[n++] = job.out;
        if (!zx_step(fds, n, 50)) break;
    }
    if (job.pid && !job.done) zrun_stop(&job);
    fonts_free();
    md_free(doc);
    zx_end();
    return 0;
}
