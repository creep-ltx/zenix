/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-write: pictures, tables and the spelling's side in the window (wview.h; DESIGN D127, docs/d127-office.md
 * 17.4, 17.6). */
#include "libz.h"
#include "../zt/zt.h"
#include "wview.h"
#include "../imgload.h"
#include "../ztools/zx.h"
#include "../lib/zpart.h"
#include "wspell.h"

void wv_picture_chosen(const char *path) { if (path) wv_picture(path); }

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
    snprintf(p, sizeof p - 60, "%s/.cache", home ? home : "");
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

/* ================================================================ spelling: the checker is a part, loaded while it is on */
int wv_spell_on;
extern const unsigned long spellimp_n, spellimp_hash;
extern char *const spellimp_tab[];
static const struct spellapi *SA;
static void *sp_entry;
static struct spell *SP;
static char sp_lang[4];
/* a paragraph's wrong words: byte stretches, kept by the paragraph's address until it changes */
#define NMARK 128
#define PERPARA 24
static struct marks { const struct wpara *p; u16 n; u16 r[PERPARA][2]; } *mk;
static const struct wpara *pend;         /* typed in: looked at again when the keys rest */
static struct marks *marks_of(const struct wpara *p, int make)
{
    if (!mk) return 0;
    unsigned h = (unsigned)((unsigned long)p >> 4) % NMARK;
    for (unsigned k = 0; k < 8; k++) {
        struct marks *m = &mk[(h + k) % NMARK];
        if (m->p == p) return m;
        if (!m->p && make) { m->p = p; m->n = 0; return m; }
    }
    if (!make) return 0;
    /* the table is full around there: everything forgotten, every paragraph looked at again when it is drawn */
    memset(mk, 0, NMARK * sizeof *mk);
    for (int i = 0; i < D->np; i++) D->p[i]->spell = 0;
    mk[h].p = p;
    return &mk[h];
}
static void marks_clear(void)
{
    if (mk) memset(mk, 0, NMARK * sizeof *mk);
    for (int i = 0; D && i < D->np; i++) D->p[i]->spell = 0;
    pend = 0;
}
static int letter(unsigned c) { return c >= 0x80 ? c != 0xA0 && c != 0xD7 && c != 0xF7 && !(c >= 0xA1 && c <= 0xBF) && !(c >= 0x2000 && c <= 0x206F) && c != WD_OBJ && c != 0x20AC : ((c | 32) >= 'a' && (c | 32) <= 'z') || (c >= '0' && c <= '9'); }
/* the word that begins at or after byte o of p -> its end (o moved to its beginning), 0: none */
static int word_at(const struct wpara *p, int *o)
{
    int i = *o, k;
    while (i < p->n && !letter(wd_utf8(p->t + i, p->n - i, &k))) i += k;
    if (i >= p->n) return 0;
    int e = i;
    while (e < p->n) {
        unsigned c = wd_utf8(p->t + e, p->n - e, &k);
        if (letter(c)) { e += k; continue; }
        /* an apostrophe, a hyphen or a colon inside a word is the word's (don't, e-mail, tv:n) */
        int k2;
        if ((c == '\'' || c == 0x2019 || c == '-' || c == ':') && e + k < p->n && letter(wd_utf8(p->t + e + k, p->n - e - k, &k2))) { e += k; continue; }
        break;
    }
    *o = i;
    return e;
}
void wv_spell_para(int i)
{
    struct wpara *p = D->p[i];
    if (!SP) return;
    struct marks *m = marks_of(p, 1);
    if (!m) return;
    m->n = 0;
    for (int o = 0, e; (e = word_at(p, &o)) != 0; o = e)
        if (!SA->check(SP, p->t + o, e - o) && m->n < PERPARA) { m->r[m->n][0] = (u16)o; m->r[m->n][1] = (u16)e; m->n++; }
    p->spell = (u8)(m->n ? 2 : 1);
    if (!m->n) m->p = 0;
}
/* a wavy line under the wrong part of a piece of text */
void wv_spell_marks(int para, const struct wseg *s, int x, int y, int xe)
{
    const struct wpara *p = D->p[para];
    const struct marks *m = marks_of(p, 0);
    const struct wmetric *me = m ? wl_metric(&L, s->cs) : 0;
    if (!me) return;
    for (int k = 0; k < m->n; k++) {
        int a = m->r[k][0], b = m->r[k][1], j;
        if (b <= s->o || a >= s->o + s->n) continue;
        int xa = x, xb = xe, w = 0;
        if (a > s->o || b < s->o + s->n) {      /* a part of the piece: measured */
            int wa = 0, wb = 0;
            for (int o = s->o; o < s->o + s->n; o += j) { int ad = wl_adv(me, wd_utf8(p->t + o, s->o + s->n - o, &j)); if (o < a) wa += ad; if (o < b) wb += ad; w += ad; }
            xa = x + (w ? (int)((long long)(xe - x) * wa / w) : 0);
            xb = x + (w ? (int)((long long)(xe - x) * wb / w) : 0);
        }
        unsigned c = zt_rgb ? 0xD03030 : zt_th.col[ZC_FIELD_TEXT];
        for (int q = xa; q < xb; q += 2) zt_fill(win->id, q, y + ((q >> 1) & 1), q + 2 > xb ? xb - q : 2, 1, c);
    }
}
/* after a key in paragraph `para` at byte `at` that made it `delta` bytes longer: the marks move with the text; the
 * word that is being typed loses its mark until the keys rest */
void wv_spell_typed(int para, int at, int delta)
{
    struct wpara *p = D->p[para];
    struct marks *m = marks_of(p, 0);
    int k = 0;
    pend = p;
    if (!m) { p->spell = 1; return; }
    for (int i = 0; i < m->n; i++) {
        int a = m->r[i][0], b = m->r[i][1];
        if (a <= at + (delta < 0 ? -delta : 0) && b >= at) continue;      /* (the word touched) */
        if (a >= at) { a += delta; b += delta; }
        if (a < 0 || b > p->n || a >= b) continue;
        m->r[k][0] = (u16)a; m->r[k][1] = (u16)b; k++;
    }
    m->n = (u16)k;
    p->spell = (u8)(k ? 2 : 1);
    if (!k) m->p = 0;
}
void wv_spell_idle(void)
{
    if (!pend || !SP) return;
    for (int i = cur.p > 2 ? cur.p - 2 : 0; i < D->np && i < cur.p + 3; i++)
        if (D->p[i] == pend) {
            const struct marks *m = marks_of(pend, 0);
            struct marks was;
            was.n = 0;
            if (m) was = *m;
            wv_spell_para(i);
            m = marks_of(pend, 0);
            if ((m ? m->n : 0) != was.n || (m && memcmp(m->r, was.r, m->n * sizeof m->r[0]))) wv_damage_para(i);
        }
    pend = 0;
}
static void spell_off(void)
{
    if (SP) SA->close(SP);
    SP = 0;
    if (sp_entry) zpart_unload(sp_entry);
    sp_entry = 0;
    SA = 0;
    free(mk);
    mk = 0;
    wv_spell_on = 0;
    for (int i = 0; D && i < D->np; i++) D->p[i]->spell = 0;
}
static const char *lang_name(const char *l) { return !strcmp(l, "sv") ? "Swedish" : "English"; }
static int spell_open(void)
{
    static const struct zpart_imports imp = { &spellimp_n, &spellimp_hash, spellimp_tab, 0 };
    const char *w, *lang = !strcmp(D->su.lang, "sv") ? "sv" : "en", *home = getenv("HOME");
    char f[300], u[300];
    if (!sp_entry) {
        spell_fn start = (spell_fn)zpart_load(SPELL_PART, &imp, &w);
        if (!start) { wv_info(ZTI_ERROR, 0, "No spelling: " SPELL_PART " %s (the package zenith-write brings it)", w); return -1; }
        sp_entry = (void *)start;
        SA = start();
    }
    if (!mk && !(mk = calloc(NMARK, sizeof *mk))) { wv_info(ZTI_ERROR, 0, "No spelling: not enough memory"); spell_off(); return -1; }
    if (SP) SA->close(SP);
    snprintf(u, sizeof u, "%s/.config", home ? home : "");
    sys_mkdir(u);
    strcat(u, "/zenith-write");
    sys_mkdir(u);
    strcat(u, "/words");
    snprintf(f, sizeof f, SPELL_DIR "%s.zsd", lang);
    unsigned t0 = sys_hrtime();
    SP = SA->open(f, u, &w);
    if (!SP) { wv_info(ZTI_WARN, 0, "No spelling in %s: %s %s (the package zenith-spell-%s brings it)", lang_name(lang), f, w, lang); spell_off(); return -1; }
    strcpy(sp_lang, lang);
    marks_clear();
    wv_say("spelling %s: %u bytes in %u ms", lang, SA->mem(SP, 0), (sys_hrtime() - t0) / 709u);
    return 0;
}
void wv_spell_newdoc(void)              /* another document: nothing of the last one's is kept; its language may be another */
{
    if (!wv_spell_on) return;
    marks_clear();
    if (strcmp(sp_lang, !strcmp(D->su.lang, "sv") ? "sv" : "en")) { wv_spell_on = !spell_open(); }
}
void wv_spell_toggle(void)
{
    if (wv_spell_on && SP) { spell_off(); wv_info(ZTI_INFO, 300, "Spelling is not checked"); }
    else if (!spell_open()) { wv_spell_on = 1; wv_info(ZTI_OK, 400, "Spelling is checked in %s", lang_name(sp_lang)); }
    zx_setting_set("spelling", wv_spell_on ? "yes" : "no");
    wv_redraw(0);
}
void wv_spell_start(void) { if (wv_spell_on && !SP) wv_spell_on = !spell_open(); }     /* (the setting said yes) */
void wv_spell_lang(const char *lang)
{
    if (strcmp(D->su.lang, lang)) {
        struct wsetup s = D->su;
        snprintf(s.lang, sizeof s.lang, "%s", lang);
        wd_begin(D);
        if (wd_setup(D, &s) < 0) return;
        D->changed_from = D->np;        /* (no line moves for it) */
    }
    if (!spell_open()) { wv_spell_on = 1; wv_info(ZTI_OK, 400, "This document is in %s", lang_name(sp_lang)); }
    wv_redraw(0);
}
/* the wrong word the cursor is in or at, else what is chosen -> its stretch in *a, *b; 0: none */
static int word_here(struct wpos *a, struct wpos *b)
{
    const struct wpara *p = D->p[cur.p];
    if (anc.p == cur.p && anc.o != cur.o) { *a = anc.o < cur.o ? anc : cur; *b = anc.o < cur.o ? cur : anc; return 1; }
    for (int o = 0, e; (e = word_at(p, &o)) != 0; o = e)
        if (cur.o >= o && cur.o <= e) { a->p = b->p = cur.p; a->o = o; b->o = e; return 1; }
    return 0;
}
void wv_spell_next(void)
{
    if (!SP) { wv_spell_toggle(); if (!SP) return; }
    for (int i = cur.p; i < D->np; i++) {
        struct wpara *p = D->p[i];
        if (!p->spell || p == pend) wv_spell_para(i);
        const struct marks *m = p->spell == 2 ? marks_of(p, 0) : 0;
        for (int k = 0; m && k < m->n; k++)
            if (i > cur.p || m->r[k][0] >= (anc.p == cur.p && anc.o > cur.o ? anc.o : cur.o)) {
                struct wpos a = { i, m->r[k][0] }, b = { i, m->r[k][1] };
                wv_go(a, b);
                return;
            }
    }
    wv_info(ZTI_OK, 400, "No word after the cursor that the dictionary does not know");
}
static struct { struct wpos a, b; int n; char w[9][SPELL_WORD]; } menu;
void wv_spell_suggest(void)
{
    static char t[400];
    struct wpos a, b;
    if (!SP) { wv_spell_toggle(); if (!SP) return; }
    if (!word_here(&a, &b)) { wv_info(ZTI_INFO, 300, "The cursor is not in a word"); return; }
    const struct wpara *p = D->p[a.p];
    if (SA->check(SP, p->t + a.o, b.o - a.o)) { wv_info(ZTI_OK, 300, "\"%.*s\" is in the dictionary", b.o - a.o, p->t + a.o); return; }
    unsigned t0 = sys_hrtime();
    menu.n = SA->suggest(SP, p->t + a.o, b.o - a.o, menu.w, 9);
    wv_say("suggest %.*s: %d in %u ms", b.o - a.o, p->t + a.o, menu.n, (sys_hrtime() - t0) / 709u);
    menu.a = a; menu.b = b;
    wv_go(a, b);
    int n = snprintf(t, sizeof t, "\"%.*s\"%s", b.o - a.o > 40 ? 40 : b.o - a.o, p->t + a.o, menu.n ? ": press" : ": nothing like it is in the dictionary (Alt+A adds the word)");
    for (int i = 0; i < menu.n && n < (int)sizeof t - 80; i++) n += snprintf(t + n, sizeof t - (unsigned)n, "  %d %s", i + 1, menu.w[i]);
    wv_info(ZTI_INFO, 0, "%s", t);
}
int wv_spell_menu_off(void) { int was = menu.n; menu.n = 0; if (was) wv_info(ZTI_INFO, 1, " "); return was; }
int wv_spell_key(int c)                 /* a number while suggestions are shown: that one takes the word's place */
{
    if (!menu.n) return 0;
    int k = c - '1';
    if (k < 0 || k >= menu.n) { menu.n = 0; return 0; }
    menu.n = 0;
    wv_put(menu.a, menu.b, menu.w[k], (int)strlen(menu.w[k]));
    wv_info(ZTI_OK, 200, "%s", menu.w[k]);
    pend = D->p[cur.p];
    return 1;
}
void wv_spell_add(void)
{
    struct wpos a, b;
    if (!SP) { wv_spell_toggle(); if (!SP) return; }
    if (!word_here(&a, &b)) { wv_info(ZTI_INFO, 300, "The cursor is not in a word"); return; }
    const struct wpara *p = D->p[a.p];
    int r = SA->add(SP, p->t + a.o, b.o - a.o);
    if (r < 0) { wv_info(ZTI_ERROR, 0, "The word was not added: %s", zstrerror(r) ? zstrerror(r) : "failed"); return; }
    wv_info(ZTI_OK, 400, "\"%.*s\" is in your own word list now", b.o - a.o, p->t + a.o);
    menu.n = 0;
    marks_clear();
    wv_redraw(0);
}

/* ================================================================ tables: paragraphs that name their table, row and column */
static int col_left(const struct wpara *p)      /* a cell's left edge from the text column's, twips */
{
    const struct wtable *t = wd_table(D, p->tb);
    int x = 0;
    for (int c = 0; t && c < p->col && c < t->ncol; c++) x += t->colw[c];
    return x;
}
int wv_cell_x(const struct wpara *p) { return p->tb ? wv_tx(col_left(p) + 100) : 0; }
int wv_cell_hit(const struct wpara *p, int xm)
{
    const struct wtable *t = wd_table(D, p->tb);
    if (!t) return 1;
    int l = col_left(p) * 50, r = l + (p->col < t->ncol ? t->colw[p->col] : 0) * 50;
    return (xm >= l || p->col == 0) && (xm < r || p->col == t->ncol - 1);
}
void wv_cell_frame(int para, int px, int top, int a, int b)
{
    const struct wpara *p = D->p[para];
    const struct wtable *t = wd_table(D, p->tb);
    int s, e, h = t ? wl_row(&L, para, &s, &e) : -1, w = 0, id = win->id;
    if (h < 0 || para != s) return;
    int x = px + wv_tx(D->su.ml), y0 = top + wv_ty(D->su.mt + p->y - WL_CELLPAD), y1 = top + wv_ty(D->su.mt + p->y - WL_CELLPAD + h);
    unsigned c = zt_th.col[ZC_FIELD_TEXT];
    if (y1 < a || y0 > b) return;
    for (int k = 0; k < t->ncol; k++) w += t->colw[k];
    zt_fill(id, x, y0, wv_tx(w) + 1, 1, c);
    zt_fill(id, x, y1, wv_tx(w) + 1, 1, c);
    for (int k = 0, cx = 0; k <= t->ncol; k++) { zt_fill(id, x + wv_tx(cx), y0, 1, y1 - y0, c); if (k < t->ncol) cx += t->colw[k]; }
}
static void bar_error(int r) { wv_info(ZTI_ERROR, 0, "Not done: %s", r == -ENOMEM ? "not enough memory" : zstrerror(r) ? zstrerror(r) : "failed"); D->nomem = 0; }
/* n rows of cells for table tb, numbered from `row`, put in after paragraph `after` (its end) -> 0, -errno */
static int rows_in(int after, int tb, int row, int n, int cols, int tail)
{
    int np = n * cols + (tail ? 1 : 0), r = -ENOMEM, body = D->st[0].cs;
    struct wrun run = { 0, (u16)body };
    struct wfrag f;
    f.n = np + 1;
    if (!(f.p = calloc((unsigned)f.n, sizeof *f.p))) return r;
    for (int i = 0; i < f.n; i++) {
        struct wfpara *q = &f.p[i];
        q->t = (char *)"";
        q->r = &run;
        q->nr = 1;
        q->ps = 0;
        q->pf = D->st[0].pf;
        if (i >= 1 && i <= n * cols) { q->tb = (u16)tb; q->row = (u8)(row + (i - 1) / cols); q->col = (u8)((i - 1) % cols); }
    }
    struct wpos at = { after, D->p[after]->n };
    r = wd_edit(D, at, at, &f, 0);
    free(f.p);
    return r;
}
void wv_table(int rows, int cols)
{
    u16 cw[64];
    if (rows < 1 || cols < 1 || rows > 100 || cols > 12) { wv_info(ZTI_WARN, 600, "A table has 1 to 100 rows and 1 to 12 columns: \"3 4\""); return; }
    if (D->p[cur.p]->tb) { wv_info(ZTI_WARN, 500, "A table does not go into a table's cell"); return; }
    for (int i = 0; i < cols; i++) cw[i] = (u16)(L.textw / cols);
    int tb = wd_table_new(D, cols, cw), at = cur.p;
    if (tb < 0) { bar_error(tb); return; }
    wd_begin(D);
    int r = rows_in(at, tb, 0, rows, cols, at + 1 >= D->np || D->p[at + 1]->tb);       /* (a paragraph after it, to go on writing) */
    if (r < 0) { bar_error(r); return; }
    wv_redraw(at);
    struct wpos a = { at + 1, 0 };
    wv_go(a, a);
    wv_say("table %d: %d rows, %d columns", tb, rows, cols);
}
void wv_row(int d)
{
    const struct wpara *p = D->p[cur.p];
    const struct wtable *t = wd_table(D, p->tb);
    int s, e, last;
    if (!t) { wv_info(ZTI_INFO, 400, "The cursor is not in a table"); return; }
    if (wl_row(&L, cur.p, &s, &e) < 0) return;
    for (last = e; last < D->np && D->p[last]->tb == p->tb; last++) ;
    wd_begin(D);
    if (d > 0) {
        if (p->row >= 254) { wv_info(ZTI_WARN, 400, "A table has 255 rows at most"); return; }
        int r = last > e ? wd_row_shift(D, e, last - 1, 1) : 0, row = p->row + 1, tb = p->tb;
        if (r >= 0) r = rows_in(e - 1, tb, row, 1, t->ncol, 0);
        if (r < 0) { bar_error(r); return; }
        wv_redraw(s);
        struct wpos a = { e, 0 };
        wv_go(a, a);
    } else {
        if (s == 0) { wv_info(ZTI_WARN, 500, "The first row of a document that begins with a table stays"); return; }
        int tb = p->tb, only = (s == 0 || D->p[s - 1]->tb != tb) && last == e;
        struct wpos a = { s - 1, D->p[s - 1]->n }, b = { e - 1, D->p[e - 1]->n }, end;
        int r = last > e ? wd_row_shift(D, e, last - 1, -1) : 0;
        if (r >= 0) r = wd_edit(D, a, b, 0, &end);
        if (r < 0) { bar_error(r); return; }
        (void)only;
        wv_redraw(s - 1);
        struct wpos g = { s < D->np ? s : D->np - 1, 0 };
        wv_go(g, g);
    }
}
void wv_cell_next(int d)
{
    const struct wpara *p = D->p[cur.p];
    int i = cur.p;
    if (d > 0) {
        while (i < D->np && D->p[i]->tb == p->tb && D->p[i]->row == p->row && D->p[i]->col == p->col) i++;
        if (i >= D->np || D->p[i]->tb != p->tb) { wv_row(1); return; }      /* after the last cell: another row */
    } else {
        while (i >= 0 && D->p[i]->tb == p->tb && D->p[i]->row == p->row && D->p[i]->col == p->col) i--;
        if (i < 0 || D->p[i]->tb != p->tb) return;
        const struct wpara *q = D->p[i];
        while (i > 0 && D->p[i - 1]->tb == q->tb && D->p[i - 1]->row == q->row && D->p[i - 1]->col == q->col) i--;
    }
    struct wpos a = { i, 0 }, b = { i, D->p[i]->n };
    wv_go(a, b);                        /* (the cell's first paragraph chosen: typing takes its place) */
}
