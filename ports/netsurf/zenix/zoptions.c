/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-options: Zenith Web's options window (DESIGN D110, docs/d110-web-options.md 5; docs/man/zenith-web-options.txt).
 * A kit window with tabs; each change is written at once into ~/.config/zenith-web/settings (zset.c, one line at a
 * time) and, when the browser started it (-p), said on the standard output, a pipe the browser reads: "settings" (read
 * the file again), "clear history", "clear cookies", "clear cache", "logins". Undo puts back what the tab had when
 * the window opened. Started by hand it only writes the file (the browsers read it when their window is chosen).
 *   zenith-web-options [-v] [-K] [-p] [-u URL] [-t TAB]
 * -v says on the error stream what happens and where the controls are (the tests read it); -K prints the keys; -p the
 * browser's pipe on the output; -u the page the browser shows (the home page's "This page"); -t the tab shown first
 * (general, pages, scripts, privacy, logins, rendering). Cold code: -Os. */
#include "libz.h"
#include "zt.h"
#include "keys.h"
#include "zset.h"
#include "zkr.h"
#include "socket.h"

#define PROG "zenith-web-options"
#define USAGE "usage: " PROG " [-v] [-K] [-p] [-u URL] [-t TAB]\n"
#define DDG "https://html.duckduckgo.com/html/?q=%s"
#define WIKI "https://en.wikipedia.org/w/index.php?search=%s"

static struct zset S, S0;               /* the settings now, and as the window opened (Undo) */
static int verbose, piped;
static const char *page_url;            /* -u */
static struct zt_win *W;
static struct zt_w *tabs, *bar;
#define NTAB 6
static struct zt_w *first_of[NTAB];     /* each tab's first control: it has the keys when the tab is chosen */
static struct { const char *name; struct zt_w *w; } named[16];   /* (-v) the buttons' places too */
static int nnamed;
static struct zt_w *name_w(const char *name, struct zt_w *w)
{
    if (nnamed < 16) { named[nnamed].name = name; named[nnamed++].w = w; }
    return w;
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    if (!verbose) return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
    b[n++] = '\n';
    sys_write(2, b, (u32)n);
}
static void tell(const char *line)      /* a line to the browser (-p) */
{
    if (!piped) return;
    char b[64];
    int n = snprintf(b, sizeof b, "%s\n", line);
    if (sys_write(1, b, (u32)n) < 0)
        piped = 0;                      /* (the browser has gone: the file is still written) */
}

/* one setting of S written; the browser told */
static int store(const char *key)
{
    char v[ZSET_STRMAX];
    if (zset_value(&S, key, v, sizeof v) < 0) return -EINVAL;
    int r = zset_set(key, v);
    if (r < 0) {
        zt_info(bar, ZTI_ERROR, "The settings could not be saved", 0, 0, 0);
        say(PROG ": %s: %s", key, zstrerror(r));
        return r;
    }
    say(PROG ": set %s %s", key, v);
    tell("settings");
    return 0;
}

/* ---- the controls: each one names its setting ---- */
enum { C_CHECK, C_SEG, C_FIELD, C_SIZE };
struct ctl {
    const char *key;
    unsigned char kind, tab;
    struct zt_w *w;
    char buf[ZSET_STRMAX];              /* a field's text */
};
#define NCTL 32
static struct ctl ctl[NCTL];
static int nctl;
static struct zt_w *size_label;
static char size_text[16];
static struct zt_w *search_seg, *search_field;

static int *ival(const char *key)      /* an int setting's place in S (the kinds the controls use) */
{
#define K(n, f) if (!strcmp(key, n)) return &S.f
    K("javascript", javascript); K("https-first", https_first); K("download-ask", download_ask);
    K("popups", popups); K("referer", referer); K("cookies", cookies_session); K("font-size", font_size);
    K("font-min-size", font_min); K("zoom", zoom); K("pictures", pictures); K("animations", animations);
    K("adverts", adverts_block); K("logins-save", logins_save); K("logins-fill", logins_fill_auto);
    K("script-time", script_time); K("script-memory", script_memory); K("cache", cache_kb);
    K("script-source", script_source);
    K("render", render); K("render-pick", render_pick); K("render-colours", render_colours);
    K("render-dither", render_dither); K("render-zoom", render_zoom); K("render-rate", render_rate);
    K("render-typing", render_typing); K("render-sound", render_sound); K("render-volume", render_volume);
    K("render-scale", render_scale); K("render-encrypt", render_encrypt);
#undef K
    return 0;
}
static char *sval(const char *key)
{
    if (!strcmp(key, "font-sans")) return S.font_sans;
    if (!strcmp(key, "font-serif")) return S.font_serif;
    if (!strcmp(key, "font-mono")) return S.font_mono;
    if (!strcmp(key, "home")) return S.home;
    if (!strcmp(key, "search")) return S.search;
    if (!strcmp(key, "downloads")) return S.downloads;
    if (!strcmp(key, "language")) return S.language;
    return 0;
}

/* a segment's pieces and their values */
struct seg { const char *key; const char *const *labels; const int *vals; int n; };
static const char *const minl[] = { "Off", "7", "9", "10", "12" };
static const int minv[] = { 0, 7, 9, 10, 12 };
static const char *const zooml[] = { "100 %", "150 %", "200 %" };
static const int zoomv[] = { 100, 150, 200 };
static const char *const timel[] = { "5 s", "10 s", "30 s", "1 min", "10 min" };
static const int timev[] = { 5, 10, 30, 60, 600 };
static const char *const meml[] = { "Auto", "4 MB", "16 MB", "32 MB", "64 MB" };    /* (Auto: D109's, 8-32 MB) */
static const int memv[] = { 0, 4096, 16384, 32768, 65536 };
static const char *const cookl[] = { "Keep them", "Until the browser closes" };
static const int cookv[] = { 0, 1 };
static const char *const cachel[] = { "256 KB", "512 KB", "1 MB", "2 MB", "4 MB" };
static const int cachev[] = { 256, 512, 1024, 2048, 4096 };
/* (D119) external rendering */
static const char *const rendl[] = { "On this Amiga", "Listed sites", "Every site" };
static const int rendv[] = { 0, 1, 2 };
static const char *const pickl[] = { "The quickest", "In this order" };
static const int pickv[] = { 0, 1 };
static const char *const rcoll[] = { "Auto", "16", "64", "256" };
static const int rcolv[] = { 0, 16, 64, 256 };
static const char *const rzooml[] = { "50", "75", "100", "150" };
static const int rzoomv[] = { 50, 75, 100, 150 };
static const char *const rratel[] = { "After input", "2", "5", "10", "25" };
static const int rratev[] = { 0, 2, 5, 10, 25 };
/* (D124, docs/d124-remote-full.md 11) */
static const char *const rsndl[] = { "Off", "8-bit", "ADPCM" };
static const int rsndv[] = { 0, 1, 2 };
static const char *const rscal[] = { "Full", "Half" };
static const int rscav[] = { 1, 2 };
static const char *const rencl[] = { "Auto", "Off", "Private", "All" };
static const int rencv[] = { 0, 1, 2, 3 };
static const struct seg SEG[] = {
    { "render", rendl, rendv, 3 },
    { "render-pick", pickl, pickv, 2 },
    { "render-colours", rcoll, rcolv, 4 },
    { "render-zoom", rzooml, rzoomv, 4 },
    { "render-rate", rratel, rratev, 5 },
    { "render-sound", rsndl, rsndv, 3 },
    { "render-scale", rscal, rscav, 2 },
    { "render-encrypt", rencl, rencv, 4 },
    { "cookies", cookl, cookv, 2 },
    { "cache", cachel, cachev, 5 },
    { "font-min-size", minl, minv, 5 },
    { "zoom", zooml, zoomv, 3 },
    { "script-time", timel, timev, 5 },
    { "script-memory", meml, memv, 5 },
};
static const struct seg *seg_of(const char *key)
{
    for (unsigned i = 0; i < sizeof SEG / sizeof SEG[0]; i++)
        if (!strcmp(SEG[i].key, key)) return &SEG[i];
    return 0;
}
static int seg_index(const struct seg *g, int v)     /* the piece of value v; else the nearest below it */
{
    int best = 0;
    for (int i = 0; i < g->n; i++)
        if (g->vals[i] <= v) best = i;
    return best;
}

static void show_size(void)
{
    snprintf(size_text, sizeof size_text, "%d pt", S.font_size);
    if (size_label) zt_settext(size_label, size_text);
}

static void on_check(struct zt_w *w)
{
    struct ctl *c = w->user;
    *ival(c->key) = w->value != 0;
    store(c->key);
}
static void rs_read(void);
static void on_seg(struct zt_w *w)
{
    struct ctl *c = w->user;
    const struct seg *g = seg_of(c->key);
    if (g && w->value >= 0 && w->value < g->n) {
        *ival(c->key) = g->vals[w->value];
        store(c->key);
        if (!strcmp(c->key, "render-encrypt")) rs_read();     /* (D124: the list's first line says what it leaves) */
    }
}
/* a field's text taken (Return, or the window closing) -> 1 kept, 0 refused (said) */
static int field_take(struct ctl *c, int quiet)
{
    char *dst = sval(c->key), old[ZSET_STRMAX];
    if (!strcmp(c->buf, dst)) return 1;
    snprintf(old, sizeof old, "%s", dst);
    char tmp[512];
    if (zset_edit(0, c->key, c->buf, tmp, sizeof tmp) < 0) {    /* (the file's own rule says what is good) */
        if (!quiet) {
            const char *why = !strcmp(c->key, "search") ? "The search address needs %s where the words go (https://...)" :
                              !strcmp(c->key, "downloads") ? "The folder must start with / or ~/" :
                              !strcmp(c->key, "home") ? "Not an address" : "Letters, commas and ;q= only";
            zt_info(bar, ZTI_ERROR, why, 0, 0, 0);
        }
        say(PROG ": %s refused", c->key);
        return 0;
    }
    snprintf(dst, ZSET_STRMAX, "%s", c->buf);
    if (store(c->key) < 0) {
        snprintf(dst, ZSET_STRMAX, "%s", old);
        return 0;
    }
    return 1;
}
static void search_seg_sync(void);
static void on_field(struct zt_w *w)
{
    struct ctl *c = w->user;
    if (field_take(c, 0)) {
        zt_info(bar, ZTI_OK, "Kept", 0, 0, 0);
        zt_info_timeout(bar, 150);
        if (!strcmp(c->key, "search")) search_seg_sync();
    }
}
static void field_set(struct ctl *c, const char *text)
{
    snprintf(c->buf, sizeof c->buf, "%s", text);
    c->w->len = c->w->cur = (unsigned short)strlen(c->buf);
    c->w->top = 0;
    zt_draw(c->w);
}

static struct ctl *add_ctl(const char *key, int kind, int tab, struct zt_w *w)
{
    if (nctl >= NCTL) return 0;         /* (NCTL is the table's size: a programming error, caught by the -v count) */
    struct ctl *c = &ctl[nctl++];
    c->key = key;
    c->kind = (unsigned char)kind;
    c->tab = (unsigned char)tab;
    c->w = w;
    w->user = c;
    return c;
}
static struct zt_w *row(struct zt_w *page, const char *label)
{
    struct zt_w *r = zt_add(page, zt_hbox());
    r->flags |= ZWF_FILL;
    if (label) {
        struct zt_w *l = zt_add(r, zt_label(label));
        l->sw = (short)zt_px(28);       /* (D110 5.1: a column of labels, 28 units) */
    }
    return r;
}
static struct zt_w *check(struct zt_w *box, int tab, const char *key, const char *text)
{
    struct zt_w *w = zt_add(box, zt_check(text, *ival(key), on_check));
    add_ctl(key, C_CHECK, tab, w);
    return w;
}
static struct zt_w *segment(struct zt_w *box, int tab, const char *key)
{
    const struct seg *g = seg_of(key);
    struct zt_w *w = zt_add(box, zt_segment(g->labels, g->n, seg_index(g, *ival(key)), on_seg));
    add_ctl(key, C_SEG, tab, w);
    return w;
}
static struct zt_w *field(struct zt_w *box, int tab, const char *key)
{
    struct zt_w *w = zt_add(box, zt_field(ctl[nctl].buf, ZSET_STRMAX, on_field));
    struct ctl *c = add_ctl(key, C_FIELD, tab, w);
    w->flags |= ZWF_GROW;
    field_set(c, sval(key));
    return w;
}

/* ---- General ---- */
static struct ctl *ctl_of(const char *key)
{
    for (int i = 0; i < nctl; i++)
        if (!strcmp(ctl[i].key, key)) return &ctl[i];
    return 0;
}
static void search_seg_sync(void)
{
    int i = !strcmp(S.search, DDG) ? 0 : !strcmp(S.search, WIKI) ? 1 : 2;
    if (search_seg && search_seg->value != i) zt_set(search_seg, i);
}
static void on_search_seg(struct zt_w *w)
{
    struct ctl *c = ctl_of("search");
    if (w->value == 2) {                /* Other: the field is the user's */
        zt_info(bar, ZTI_INFO, "Type a search address with %s where the words go, then Return", 0, 0, 0);
        return;
    }
    field_set(c, w->value == 0 ? DDG : WIKI);
    field_take(c, 0);
}
static void on_this_page(struct zt_w *w)
{
    (void)w;
    struct ctl *c = ctl_of("home");
    if (!page_url || !*page_url) return;
    field_set(c, page_url);
    field_take(c, 0);
}
static struct zt_w *page_general(void)
{
    struct zt_w *p = zt_vbox(), *r;
    r = row(p, "Home page");
    first_of[0] = field(r, 0, "home");
    struct zt_w *tp = name_w("thispage", zt_add(r, zt_button("This page", on_this_page)));
    if (!page_url || !*page_url || !strncmp(page_url, "about:query/", 12)) zt_enable(tp, 0);
    static const char *const sl[] = { "DuckDuckGo", "Wikipedia", "Other" };
    r = row(p, "Search with");
    search_seg = zt_add(r, zt_segment(sl, 3, 0, on_search_seg));
    search_seg_sync();
    r = row(p, "");
    search_field = field(r, 0, "search");
    r = row(p, "");
    check(r, 0, "https-first", "Try https first");
    r = row(p, "Downloads");
    field(r, 0, "downloads");
    r = row(p, "");
    check(r, 0, "download-ask", "Ask where to save each file");
    r = row(p, "Language");
    field(r, 0, "language");
    return p;
}

/* ---- Pages ---- */
static void on_size(struct zt_w *w)
{
    int d = (int)(long)w->user;
    int n = S.font_size + d;
    if (n < 8 || n > 24) return;
    S.font_size = n;
    show_size();
    store("font-size");
}
/* (D110 step 9) the fonts: a button a role, a click steps to the next installed TrueType face
 * (/usr/share/fonts/truetype/NAME.ttf, not its -medium, -bold or -italic files) */
static char **faces;
static int nfaces;
static char face_text[3][40];
static struct zt_w *face_btn[3];
static const char *const face_key[3] = { "font-sans", "font-serif", "font-mono" };
static const char *const face_role[3] = { "Text", "Serif", "Fixed" };
static int variant(const char *n)
{
    static const char *const v[] = { "-medium.ttf", "-bold.ttf", "-italic.ttf", "-bolditalic.ttf" };
    int l = (int)strlen(n);
    for (int i = 0; i < 4; i++) {
        int k = (int)strlen(v[i]);
        if (l > k && !strcmp(n + l - k, v[i])) return 1;
    }
    return l < 5 || strcmp(n + l - 4, ".ttf");
}
static void faces_read(void)
{
    char **names = 0;
    int n = dir_list("/usr/share/fonts/truetype", &names);
    faces = malloc(sizeof *faces * (size_t)(n > 0 ? n : 1));
    for (int i = 0; faces && i < n; i++)
        if (!variant(names[i])) {
            names[i][strlen(names[i]) - 4] = 0;
            faces[nfaces++] = names[i];
        }
    say(PROG ": %d TrueType faces", nfaces);
}
static void face_show(int k, struct zt_w *w)
{
    snprintf(face_text[k], sizeof face_text[k], "%s: %s", face_role[k], sval(face_key[k]));
    zt_settext(w, face_text[k]);
    if (W) zt_relayout(W);              /* (a longer name: the button wider) */
}
static void on_face(struct zt_w *w)
{
    int k = (int)(long)w->user;
    char *cur = sval(face_key[k]);
    if (!nfaces) {
        zt_info(bar, ZTI_INFO, "No TrueType fonts in /usr/share/fonts/truetype", 0, 0, 0);
        return;
    }
    int at = -1;
    for (int i = 0; i < nfaces; i++)
        if (!strcmp(faces[i], cur)) at = i;
    snprintf(cur, ZSET_STRMAX < 24 ? ZSET_STRMAX : 24, "%s", faces[(at + 1) % nfaces]);
    face_show(k, w);
    store(face_key[k]);
}
static struct zt_w *page_pages(void)
{
    struct zt_w *p = zt_vbox(), *r;
    r = row(p, "Text size");
    first_of[1] = name_w("size-", zt_add(r, zt_button("-", on_size)));
    first_of[1]->user = (void *)-1L;
    show_size();
    size_label = zt_add(r, zt_label(size_text));
    name_w("size+", zt_add(r, zt_button("+", on_size)))->user = (void *)1L;
    r = row(p, "Fonts");
    faces_read();
    for (int k = 0; k < 3; k++) {
        struct zt_w *b = face_btn[k] = name_w(face_key[k], zt_add(r, zt_button(face_text[k], on_face)));
        b->user = (void *)(long)k;
        face_show(k, b);
    }
    r = row(p, "Smallest text");
    segment(r, 1, "font-min-size");
    r = row(p, "Zoom");
    segment(r, 1, "zoom");
    r = row(p, "");
    check(r, 1, "pictures", "Pictures");
    check(r, 1, "animations", "Animations");
    check(r, 1, "adverts", "Hide adverts");
    return p;
}

/* ---- Scripts ---- */
void zweb_js_keys(char *out, int room);    /* (D120, zoptkeys.c) the browser's keys for JavaScript, as its keys file binds them */
#define JS_SOFT "/lib/zenith-web/js"           /* (D120: zenith-web's JavaScript part, zjsmod.h) */
#define JS_FPU "/usr/lib/fpu/zenith-web/js"
/* (D120) the sites with their own scripts rule (~/.config/zenith-web/script-sites, written by the browser's F6):
 * how many, and Forget them (the file removed; the browser asks the file at every page) */
static char ss_text[80];
static int ss_n;
static struct zt_w *ss_label, *ss_forget;
static void sites_text_set(void)
{
    static char hs[64][100];
    static int vs[64];
    ss_n = zset_script_sites(hs, vs, 64);
    if (ss_n < 0) ss_n = 0;
    int on = 0;
    for (int i = 0; i < ss_n; i++) on += vs[i];
    if (!ss_n) snprintf(ss_text, sizeof ss_text, "No site has a rule of its own");
    else snprintf(ss_text, sizeof ss_text, "%d site%s with a rule of their own (%d with scripts)", ss_n,
                  ss_n == 1 ? "" : "s", on);
}
static void on_forget_sites(struct zt_w *w)
{
    (void)w;
    char p[ZSET_STRMAX + 64];
    if (zset_path("script-sites", p, sizeof p, 0) == 0) sys_unlink(p);
    say(PROG ": the sites' scripts rules forgotten");
    tell("settings");
    sites_text_set();
    zt_settext(ss_label, ss_text);
    zt_enable(ss_forget, 0);
    zt_relayout(W);
}
static struct zt_w *page_scripts(void)
{
    struct zt_w *p = zt_vbox(), *r;
    struct ustat st;
    int soft = sys_stat(JS_SOFT, &st) == 0, fpu = sys_stat(JS_FPU, &st) == 0;
    int i = fpu && !getenv("ZENIX_NOFPU") ? sys3(104, 0, 0, 0) : 0;     /* (D105: fpu(FPU_INFO), as zenith-web asks) */
    r = row(p, "");
    first_of[2] = check(r, 2, "javascript", "Use JavaScript on every site");
    r = row(p, "");
    static char kt[160], keys[100];     /* (D120: which build, and the browser's keys for it: one line, the tab's rows) */
    zweb_js_keys(keys, sizeof keys);
    snprintf(kt, sizeof kt, "%s. %s", !soft ? "Needs the package zenith-web-js (Software)" :
             fpu && i > 0 && (i & 0x300) ? "The FPU build runs here" : "The standard build runs here", keys);
    struct zt_w *l = zt_add(r, zt_label(kt));
    l->flags |= ZWF_DIM | ZWF_SMALL;
    if (!soft) zt_enable(first_of[2], 0);
    r = row(p, "A script may run");
    segment(r, 2, "script-time");
    r = row(p, "Scripts' memory");
    segment(r, 2, "script-memory");
    r = row(p, "");
    check(r, 2, "popups", "Pop-ups (new tabs)");
    check(r, 2, "script-source", "Keep full script source");   /* (D116: off, a source over 256 bytes is not kept) */
    r = row(p, "");                     /* (D120) the sites with a rule of their own (F6 in the browser) */
    sites_text_set();
    ss_label = zt_add(r, zt_label(ss_text));
    ss_label->flags |= ZWF_SMALL | ZWF_DIM;
    zt_add(r, zt_space());
    name_w("forgetsites", ss_forget = zt_add(r, zt_button("Forget them", on_forget_sites)));
    if (!ss_n) zt_enable(ss_forget, 0);
    return p;
}

/* ---- Privacy ---- */
static const char *clearing;            /* what the bar asks to clear ("history", "cookies", "cache") */
static void clear_answer(struct zt_w *w)
{
    if (w->value == 0 && clearing) {
        char l[32];
        snprintf(l, sizeof l, "clear %s", clearing);
        tell(l);
        say(PROG ": %s", l);
        zt_info(bar, ZTI_OK, "Cleared", 0, 0, 0);
        zt_info_timeout(bar, 200);
    }
    clearing = 0;
}
static void on_clear(struct zt_w *w)
{
    static const char *const b[] = { "Clear", "Cancel" };
    static char q[64];
    clearing = w->user;
    snprintf(q, sizeof q, "Clear the %s?", clearing);
    zt_info(bar, ZTI_WARN, q, b, 2, clear_answer);
}
static struct zt_w *page_privacy(void)
{
    struct zt_w *p = zt_vbox(), *r;
    r = row(p, "Cookies");
    first_of[3] = segment(r, 3, "cookies");
    r = row(p, "Clear");
    static const char *const what[] = { "history", "cookies", "cache" }, *const lab[] = { "History", "Cookies", "Cache" };
    for (int i = 0; i < 3; i++) {
        struct zt_w *b = name_w(what[i], zt_add(r, zt_button(lab[i], on_clear)));
        b->user = (void *)what[i];
        if (!piped) zt_enable(b, 0);    /* (the browser holds them: only it clears them) */
    }
    if (!piped) {
        struct zt_w *l = zt_add(r, zt_label("(from the browser's own options)"));
        l->flags |= ZWF_DIM | ZWF_SMALL;
    }
    r = row(p, "Memory cache");
    segment(r, 3, "cache");
    r = row(p, "");
    struct zt_w *l = zt_add(r, zt_label("The cache's size counts from the browser's next start."));
    l->flags |= ZWF_DIM | ZWF_SMALL;
    r = row(p, "");
    check(r, 3, "referer", "Tell sites which page a link was on (Referer)");
    return p;
}

/* ---- Logins (the keyring's web entries: site and user, never a password) ---- */
#define NLOGIN 256
static struct login { char svc[16], user[64], host[64], site[80]; } *lg;
static int nlg, nkr, krstate;
static struct zt_w *lg_table, *lg_never, *lg_count;
static char count_text[96], never_text[64];
static int lg_sel = -1;                 /* the row chosen (until the table holds it) */
static int never_count(void)
{
    char p[ZSET_STRMAX + 64];
    int n = 0;
    if (zset_path("logins-never", p, sizeof p, 0) < 0) return 0;
    char *t = zslurp(p, 16384, 0);
    for (char *c = t; c && *c; c++) n += *c == '\n';
    free(t);
    return n;
}
static void logins_read(void)
{
    nlg = nkr = 0;
    krstate = zkr_state(-1);
    if (!lg && !(lg = malloc(NLOGIN * sizeof *lg))) return;
    char *l = krstate == KRS_OPEN ? malloc(ZKR_LISTMAX) : 0;
    if (l && zkr_list(l, ZKR_LISTMAX) > 0)
        for (char *p = l, *e; *p; p = e + 1) {
            if (!(e = strchr(p, '\n'))) break;
            *e = 0;
            char *u = strchr(p, '\t'), *h = u ? strchr(u + 1, '\t') : 0;
            if (!u || !h) continue;
            *u++ = 0;
            *h++ = 0;
            nkr++;
            if (strcmp(p, "web-form") && strcmp(p, "web-form-http") && strcmp(p, "web")) continue;
            if (nlg >= NLOGIN) continue;
            struct login *x = &lg[nlg++];
            snprintf(x->svc, sizeof x->svc, "%s", p);
            snprintf(x->user, sizeof x->user, "%s", u);
            snprintf(x->host, sizeof x->host, "%s", h);
            const char *colon = strchr(h, ':');
            int https = !strcmp(p, "web-form"), n = colon ? (int)(colon - h) : (int)strlen(h);
            const char *port = h + n;          /* (the scheme's own port left out) */
            snprintf(x->site, sizeof x->site, "%.*s%s%s", n, h,
                     (https && !strcmp(port, ":443")) || (!https && !strcmp(port, ":80")) ? "" : port,
                     !strcmp(p, "web") ? " (page login)" : https ? "" : " (http)");
        }
    free(l);
    if (krstate != KRS_OPEN)
        snprintf(count_text, sizeof count_text, krstate == KRS_STALE ? "The keyring needs its old password: "
                 "Settings, Passwords" : "The keyring is locked (log in with a password)");
    else
        snprintf(count_text, sizeof count_text, "Site and user: %d saved here, %d of 256 in the keyring", nlg, nkr);
    snprintf(never_text, sizeof never_text, "Forget %d never asked", never_count());
    if (lg_never) zt_settext(lg_never, never_text);
    if (lg_count) zt_settext(lg_count, count_text);
    if (lg_sel >= nlg) lg_sel = nlg - 1;
    if (lg_table) {
        zt_setcount(lg_table, nlg);
        if (lg_table->value >= nlg) zt_set(lg_table, nlg - 1);
    }
    say(PROG ": logins %d, keyring %d entries", nlg, nkr);
}
/* the list: the kit's table, three rows high (D112: zt_rows; the tab fits a 640 x 256 screen), site and user a row,
 * the keyring's state or count above it; Up, Down, Del, a click */
#define LG_ROWS 3
static const struct zt_col lg_cols[2] = { { "Site", 0, ZTC_NOSORT }, { "User", 30, ZTC_NOSORT } };
static const char *lg_cell(struct zt_w *w, int row, int col)
{
    (void)w;
    return row < 0 || row >= nlg ? 0 : col ? lg[row].user : lg[row].site;
}
static void on_remove(struct zt_w *w);
static int remove_one(int i)
{
    int r = zkr_del(lg[i].svc, lg[i].user, lg[i].host);
    say(PROG ": removed a login: %s", r < 0 ? zkr_why(r) : "ok");     /* (no site or user said) */
    return r;
}
static void on_remove(struct zt_w *w)
{
    (void)w;
    int i = lg_table ? lg_table->value : lg_sel;
    if (i < 0 || i >= nlg) {
        zt_info(bar, ZTI_INFO, "Choose a login in the list first", 0, 0, 0);
        return;
    }
    int r = remove_one(i);
    if (r < 0) zt_info(bar, ZTI_ERROR, zkr_why(r), 0, 0, 0);
    logins_read();
    tell("logins");
}
static void remove_all_answer(struct zt_w *w)
{
    if (w->value != 0) return;
    int bad = 0;
    for (int i = 0; i < nlg; i++) bad += remove_one(i) < 0;
    logins_read();
    tell("logins");
    zt_info(bar, bad ? ZTI_ERROR : ZTI_OK, bad ? "Some logins could not be removed" : "Removed", 0, 0, 0);
}
static void on_remove_all(struct zt_w *w)
{
    (void)w;
    static const char *const b[] = { "Remove all", "Cancel" };
    if (nlg) zt_info(bar, ZTI_WARN, "Remove every saved web login?", b, 2, remove_all_answer);
}
static void on_forget_never(struct zt_w *w)
{
    (void)w;
    char p[ZSET_STRMAX + 64];
    if (zset_path("logins-never", p, sizeof p, 0) == 0) sys_unlink(p);
    say(PROG ": the never list emptied");
    logins_read();
}
static struct zt_w *page_logins(void)
{
    struct zt_w *p = zt_vbox(), *r;
    logins_read();
    r = row(p, 0);
    first_of[4] = check(r, 4, "logins-save", "Offer to save");
    check(r, 4, "logins-fill", "Fill in by itself");
    zt_add(r, zt_space());
    name_w("remove", zt_add(r, zt_button("Remove", on_remove)));
    zt_add(r, zt_button("Remove all", on_remove_all));
    lg_never = zt_add(r, zt_button(never_text, on_forget_never));
    lg_count = zt_add(p, zt_label(count_text));
    lg_count->flags |= ZWF_SMALL | ZWF_DIM;
    lg_table = zt_add(p, zt_table(lg_cols, 2, nlg, lg_cell, 0));
    zt_rows(lg_table, LG_ROWS);
    lg_table->flags |= ZWF_FILL;
    name_w("loginlist", lg_table);
    return p;
}

/* ---- (D119) Rendering: external rendering, the render servers, the sites (docs/d119-remote-render.md 7) ---- */
#define RS_ROWS 2                       /* the servers shown, under a line of words in the small font */
#define RS_HEAD (zt_font[ZF_SMALL].height + 3)      /* (that line, no higher than it must be: the tab fits 640 x 256) */
static struct zsrv rs[ZSRV_MAX];
static char rs_ping[ZSRV_MAX][24];      /* Test's answer for each */
static int nrs, rs_sel = -1, rs_top, rs_open;
static struct zt_w *rs_list;
static char rs_name[32], rs_host[100], rs_token[96], rs_text[120];
static struct zt_w *rs_fname, *rs_fhost, *rs_ftoken;
static void rs_read(void)
{
    nrs = zset_servers(rs, ZSRV_MAX, &rs_open);
    if (nrs < 0) nrs = 0;
    if (rs_sel >= nrs) rs_sel = nrs - 1;
    /* (the list's first line says plainly what crosses the network in the clear, the partner's condition, 2026-12-20;
     * D124: by the setting render-encrypt) */
    static const char *const enc[] = {
        "Encrypted; pictures, sound and files too on a fast Amiga, not a 68020/030 (Encrypt: Auto)",
        "Not encrypted: what you type, passwords too, crosses your network in the clear (Encrypt: Off)",
        "Encrypted, but the pages' pictures, sound and files' bytes are clear (Encrypt: Private)",
        "Everything encrypted, pictures and sound too: slower on a 68020/030 (Encrypt: All)" };
    snprintf(rs_text, sizeof rs_text, "%s", rs_open ? "The list can be read by others: Add or Remove makes it private" :
             enc[S.render_encrypt >= 0 && S.render_encrypt < 4 ? S.render_encrypt : 0]);
    if (rs_list) zt_draw(rs_list);
}
static void rs_paint(struct zt_w *w, int x, int y, int ww, int hh)
{
    int id = w->win->id, rh = zt_th.row, half = w->w * 2 / 5;
    (void)x; (void)y; (void)ww; (void)hh;
    zt_part(id, ZP_LIST, w->x, w->y, w->w, w->h);
    zt_text(id, ZF_SMALL, w->x + zt_th.unit, w->y + 2, zt_th.col[ZC_DIM], -1, rs_text, (int)strlen(rs_text));
    if (!nrs) {
        static const char t[] = "No render server yet: add the one zenith-render printed (a name, its address, its token)";
        int ty = w->y + RS_HEAD + (rh - zt_font[ZF_UI].height) / 2;
        zt_text(id, ZF_UI, w->x + zt_th.unit * 2, ty, zt_th.col[ZC_DIM], -1, t, (int)sizeof t - 1);
    }
    for (int r = 0; r < RS_ROWS; r++) {
        int i = rs_top + r, ry = w->y + RS_HEAD + r * rh;
        if (i >= nrs) break;
        int sel = i == rs_sel;
        if (sel) zt_part(id, ZP_ROWSEL, w->x + 1, ry, w->w - 2, rh);
        unsigned fg = zt_th.col[sel ? ZC_SELECT_TEXT : ZC_FIELD_TEXT];
        int ty = ry + (rh - zt_font[ZF_UI].height) / 2;
        char hp[120];
        int n = snprintf(hp, sizeof hp, rs[i].port == ZSRV_PORT ? "%s" : "%s:%d", rs[i].host, rs[i].port);
        zt_text(id, ZF_UI, w->x + zt_th.unit * 2, ty, fg, -1, rs[i].name, (int)strlen(rs[i].name));
        zt_text(id, ZF_UI, w->x + half / 2, ty, fg, -1, hp, n);
        zt_text(id, ZF_UI, w->x + half + half / 2, ty, fg, -1, rs_ping[i], (int)strlen(rs_ping[i]));
    }
}
static void rs_choose(int i)
{
    if (!nrs) return;
    rs_sel = i < 0 ? 0 : i >= nrs ? nrs - 1 : i;
    if (rs_sel < rs_top) rs_top = rs_sel;
    if (rs_sel >= rs_top + RS_ROWS) rs_top = rs_sel - (RS_ROWS - 1);
    zt_draw(rs_list);
}
static void rs_save(void)
{
    int r = zset_servers_write(rs, nrs);
    if (r < 0) zt_info(bar, ZTI_ERROR, "The list of render servers could not be saved", 0, 0, 0);
    say(PROG ": render servers %d saved: %s", nrs, r < 0 ? zstrerror(r) : "ok");
    tell("settings");
    for (int i = 0; i < ZSRV_MAX; i++) rs_ping[i][0] = 0;
    rs_read();
}
static void on_rs_remove(struct zt_w *w)
{
    (void)w;
    if (rs_sel < 0 || rs_sel >= nrs) { zt_info(bar, ZTI_INFO, "Choose a server in the list first", 0, 0, 0); return; }
    memmove(&rs[rs_sel], &rs[rs_sel + 1], sizeof rs[0] * (size_t)(nrs - rs_sel - 1));
    nrs--;
    rs_save();
}
static void on_rs_up(struct zt_w *w)
{
    (void)w;
    if (rs_sel <= 0 || rs_sel >= nrs) return;
    struct zsrv t = rs[rs_sel];
    rs[rs_sel] = rs[rs_sel - 1];
    rs[rs_sel - 1] = t;
    rs_sel--;
    rs_save();
    rs_choose(rs_sel);
}
static int has_space(const char *t)       /* (libz has no strpbrk) */
{
    for (; *t; t++)
        if (*t == ' ' || *t == '\t' || *t == '#') return 1;
    return 0;
}
static void on_rs_add(struct zt_w *w)
{
    (void)w;
    char hp[100];
    snprintf(hp, sizeof hp, "%s", rs_host);
    if (!rs_name[0] || !hp[0] || !rs_token[0] || has_space(rs_name) || has_space(hp) || has_space(rs_token)) {
        zt_info(bar, ZTI_ERROR, "A name, the server's address and its token, each one word", 0, 0, 0);
        return;
    }
    if (nrs >= ZSRV_MAX) { zt_info(bar, ZTI_ERROR, "16 render servers at most", 0, 0, 0); return; }
    struct zsrv *v = &rs[nrs];
    memset(v, 0, sizeof *v);
    snprintf(v->name, sizeof v->name, "%s", rs_name);
    snprintf(v->token, sizeof v->token, "%s", rs_token);
    v->port = ZSRV_PORT;
    char *c = strrchr(hp, ':');
    if (c && c != hp && !strchr(c, ']') && atoi(c + 1) > 0 && atoi(c + 1) < 65536) { v->port = atoi(c + 1); *c = 0; }
    snprintf(v->host, sizeof v->host, "%s", hp);
    nrs++;
    memset(rs_token, 0, sizeof rs_token);
    rs_name[0] = rs_host[0] = 0;
    struct zt_w *f[3] = { rs_fname, rs_fhost, rs_ftoken };
    for (int i = 0; i < 3; i++) { f[i]->len = f[i]->cur = 0; f[i]->top = 0; zt_draw(f[i]); }
    rs_save();
    rs_choose(nrs - 1);
}
/* Test: each server's round trip, as the browser measures it (its hello, then 3 pings; the token is not tried) */
static void on_rs_test(struct zt_w *w)
{
    (void)w;
    zt_info(bar, ZTI_INFO, "Testing...", 0, 0, 0);
    zt_step(0);
    for (int i = 0; i < nrs; i++) {
        const char *why = 0;
        int fd = zconnect(rs[i].host, rs[i].port, 0, &why), ok = 0;
        unsigned best = ~0u;
        if (fd >= 0) {
            unsigned char b[128];
            int n = 0;
            for (int ping = 0; ping <= 3 && fd >= 0; ping++) {
                u32 t0 = 0;
                if (ping) {
                    unsigned char m[9] = { 0, 0, 0, 5, 5, 0, 0, 0, (unsigned char)ping };
                    t0 = sys_ticks();
                    sys_write(fd, m, 9);
                }
                struct pollfd q = { fd, POLLIN, 0 };
                n = 0;
                while (n < 5 || n < 4 + (int)((unsigned)b[2] << 8 | b[3])) {
                    if (poll(&q, 1, 3000) <= 0) { why = "no answer within 3 s"; break; }
                    int r = sys_read(fd, b + n, (u32)(sizeof b - (unsigned)n));
                    if (r <= 0) { why = "it closed the connection"; break; }
                    n += r;
                }
                if (n < 5) { ok = 0; break; }
                if (!ping) { ok = b[4] == 1 && b[5] == 'Z' && b[6] == 'W' && b[7] == 'R' && b[8] == 'S'; if (!ok) { why = "not a render server"; break; } }
                else if (b[4] != 6) { ok = 0; why = "not a render server"; break; }
                else { unsigned t = (unsigned)(sys_ticks() - t0); if (t < best) best = t; }
            }
            sys_close(fd);
        }
        if (ok) snprintf(rs_ping[i], sizeof rs_ping[i], best ? "%u ms" : "under 10 ms", best * 10);
        else snprintf(rs_ping[i], sizeof rs_ping[i], "%.23s", why ? why : "no answer");
        say(PROG ": test %s: %s", rs[i].name, rs_ping[i]);
        zt_draw(rs_list);
        zt_step(0);
    }
    zt_info(bar, ZTI_OK, nrs ? "Tested (the token is checked when a page opens)" : "No server to test", 0, 0, 0);
}
static int rs_input(struct zt_w *w, const struct dpyev *e)
{
    if (e->type == EV_BUTTON && !(e->code & 0x80)) {
        int y = e->y - w->y - RS_HEAD, r = y / zt_th.row;
        if (y >= 0 && r < RS_ROWS) rs_choose(rs_top + r);
        return 1;
    }
    if (e->type != EV_KEY || (e->code & 0x80)) return 0;
    int k = keys_code(e), d = keys_wheel(e) / 3;
    if (d) {                            /* the wheel (D135): the rows, the chosen one stays */
        if (rs_top + d >= 0 && rs_top + d <= nrs - RS_ROWS) { rs_top += d; zt_draw(rs_list); }
        return 1;
    }
    if (k == ZK_UP) { rs_choose(rs_sel - 1); return 1; }
    if (k == ZK_DOWN) { rs_choose(rs_sel + 1); return 1; }
    if (k == 127) { on_rs_remove(0); return 1; }
    return 0;
}
static struct zt_w *small_field(struct zt_w *r, char *buf, int cap, int units, const char *name)
{
    struct zt_w *f = name_w(name, zt_add(r, zt_field(buf, cap, 0)));
    f->sw = (short)zt_px(units);
    return f;
}
static struct zt_w *page_rendering(void)
{
    struct zt_w *p = zt_vbox(), *r;
    rs_read();
    r = row(p, "Render pages");
    first_of[5] = segment(r, 5, "render");
    zt_add(r, zt_label("Zoom %"));
    segment(r, 5, "render-zoom");
    rs_list = zt_add(p, zt_canvas(zt_px(100), RS_HEAD + zt_th.row * RS_ROWS + 1, rs_paint, rs_input));
    rs_list->flags |= ZWF_FILL;
    name_w("serverlist", rs_list);
    r = row(p, 0);
    rs_fname = small_field(r, rs_name, sizeof rs_name, 14, "srvname");
    rs_fhost = small_field(r, rs_host, sizeof rs_host, 24, "srvhost");
    rs_fhost->flags |= ZWF_GROW;
    rs_ftoken = small_field(r, rs_token, sizeof rs_token, 24, "srvtoken");
    zt_secret(rs_ftoken, 1);
    name_w("srvadd", zt_add(r, zt_button("Add", on_rs_add)));
    name_w("srvremove", zt_add(r, zt_button("Remove", on_rs_remove)));
    name_w("srvup", zt_add(r, zt_button("Up", on_rs_up)));
    name_w("srvtest", zt_add(r, zt_button("Test", on_rs_test)));
    r = row(p, "Use");
    segment(r, 5, "render-pick");
    check(r, 5, "render-dither", "Dither photos");
    check(r, 5, "render-typing", "Every key to the page");
    r = row(p, "Colours");
    segment(r, 5, "render-colours");
    zt_add(r, zt_label("Updates a s"));
    segment(r, 5, "render-rate");
    r = row(p, "Picture");                      /* (D124) */
    segment(r, 5, "render-scale");
    zt_add(r, zt_label("Sound"));
    segment(r, 5, "render-sound");
    zt_add(r, zt_label("Encrypt"));
    segment(r, 5, "render-encrypt");
    return p;
}

/* ---- Undo: the tab's settings as the window opened ---- */
static void on_undo(struct zt_w *w)
{
    (void)w;
    int t = tabs->value, n = 0;
    for (int i = 0; i < nctl; i++) {
        struct ctl *c = &ctl[i];
        if (c->tab != t) continue;
        char a[ZSET_STRMAX], b[ZSET_STRMAX];
        zset_value(&S, c->key, a, sizeof a);
        zset_value(&S0, c->key, b, sizeof b);
        if (!strcmp(a, b)) continue;
        if (c->kind == C_FIELD) {
            field_set(c, b);
            field_take(c, 1);
        } else {
            int *v = ival(c->key);
            *v = *(int *)((char *)&S0 + ((char *)v - (char *)&S));
            if (c->kind == C_CHECK) zt_set(c->w, *v != 0);
            else if (c->kind == C_SEG) zt_set(c->w, seg_index(seg_of(c->key), *v));
            store(c->key);
        }
        n++;
    }
    for (int k = 0; t == 1 && k < 3; k++)     /* (the font buttons) */
        if (strcmp(sval(face_key[k]), (const char *)&S0 + ((const char *)sval(face_key[k]) - (const char *)&S))) {
            snprintf(sval(face_key[k]), 24, "%s", (const char *)&S0 + ((const char *)sval(face_key[k]) - (const char *)&S));
            store(face_key[k]);
            face_show(k, face_btn[k]);
            n++;
        }
    if (t == 1 && S.font_size != S0.font_size) {
        S.font_size = S0.font_size;
        show_size();
        store("font-size");
        n++;
    }
    if (t == 0) search_seg_sync();
    zt_info(bar, ZTI_INFO, n ? "Put back as it was when this window opened" : "Nothing changed here", 0, 0, 0);
    zt_info_timeout(bar, 300);
}

static void on_tab(struct zt_w *w);
/* ---- keys, the end ---- */
enum { A_NONE, A_CLOSE, A_NEXT, A_PREV, A_HELP, A_N };
static const char *const actname[A_N] = { "none", "close", "next_tab", "prev_tab", "help" };
static const char defkeys[] =
    "# zenith-web-options' keys (docs/man/zenith-web-options.txt): KEYS ACTION, one a line; ACTION none takes a key"
    " away.\n# In a text field the typing keys type.\n"
    "[main]\n<Esc> close\nq close\n<C-Tab> next_tab\n<F1> help\n<Help> help\n";
static struct kbind binds[24];
static struct keyset KS = { actname, A_N, binds, 0, 24, "" };
static const char helptext[] = "Tab moves, Space or Return changes, Ctrl+Tab the next tab, Esc closes "
                               "(keys: ~/.config/" PROG "/keys)";

static void closing(void)
{
    for (int i = 0; i < nctl; i++)      /* a field typed into and not yet taken: taken now if it is good */
        if (ctl[i].kind == C_FIELD) field_take(&ctl[i], 1);
    zt_quit();
}
static void on_close_btn(struct zt_w *w) { (void)w; closing(); }
static void on_close(struct zt_win *z) { (void)z; closing(); }
static void key(struct zt_win *z, int code)
{
    if (code == 127 && lg_table && z->focus == lg_table) { on_remove(0); return; }  /* (Del in the logins' table) */
    const struct kbind *b = keys_find(&KS, code, 0);
    switch (b ? b->act : A_NONE) {
    case A_CLOSE: closing(); break;
    case A_NEXT: zt_set(tabs, (tabs->value + 1) % NTAB); on_tab(tabs); break;
    case A_PREV: zt_set(tabs, (tabs->value + NTAB - 1) % NTAB); on_tab(tabs); break;
    case A_HELP: zt_info(bar, ZTI_INFO, helptext, 0, 0, 0); zt_info_timeout(bar, 1000); break;
    }
}

/* (-v) every control's place: "zenith-web-options: at KEY X Y W H" (window coordinates), and the window's */
static void places(void)
{
    say(PROG ": window %dx%d, tab %d", W->w, W->h, tabs->value);
    for (int i = 0; i < nctl; i++) {
        struct zt_w *w = ctl[i].w;
        if (!(w->flags & ZWF_HIDE) && w->w > 0 && ctl[i].tab == tabs->value)
            say(PROG ": at %s %d %d %d %d", ctl[i].key, w->x, w->y, w->w, w->h);
    }
    for (int i = 0; i < nnamed; i++)
        if (named[i].w->w > 0)
            say(PROG ": at %s %d %d %d %d", named[i].name, named[i].w->x, named[i].w->y, named[i].w->w, named[i].w->h);
}
static void on_tab(struct zt_w *w)
{
    (void)w;
    struct zt_w *f = tabs->value >= 0 && tabs->value < NTAB ? first_of[tabs->value] : 0, *o = W ? W->focus : 0;
    if (W && f && o != f) {             /* (the tab's first control has the keys, not one on a hidden page) */
        W->focus = f;
        if (o) zt_draw(o);
        zt_draw(f);
    }
    if (verbose) places();
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int first = 0;
    for (int i = 1; i < argc; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "--")) { if (i + 1 < argc) zusage(USAGE); break; }
        if (!strcmp(o, "-v")) verbose = 1;
        else if (!strcmp(o, "-K")) { sys_write(1, defkeys, sizeof defkeys - 1); return 0; }
        else if (!strcmp(o, "-p")) piped = 1;
        else if (!strcmp(o, "-u") && i + 1 < argc) page_url = argv[++i];
        else if (!strcmp(o, "-t") && i + 1 < argc) {
            const char *t = argv[++i];
            static const char *const tn[NTAB] = { "general", "pages", "scripts", "privacy", "logins", "rendering" };
            first = -1;
            for (int k = 0; k < NTAB; k++)
                if (!strcmp(t, tn[k])) first = k;
            if (first < 0) zusage(USAGE);
        } else zusage(USAGE);
    }
    int bad = 0, r = zset_read(&S, &bad);
    if (r < 0) say(PROG ": the settings: %s (the defaults shown)", zstrerror(r));
    S0 = S;
    if (zt_open(PROG) < 0) {
        dprintf(2, PROG ": %s\n", zwhy("no desktop"));
        return 1;
    }
    if (keys_load(&KS, defkeys, sizeof defkeys - 1, PROG)) say(PROG ": wrote ~/.config/" PROG "/keys");
    struct zt_w *root = zt_vbox();
    tabs = zt_add(root, zt_tabs(on_tab));
    tabs->flags |= ZWF_GROW | ZWF_FILL;
    zt_tab(tabs, "General", page_general());
    zt_tab(tabs, "Pages", page_pages());
    zt_tab(tabs, "Scripts", page_scripts());
    zt_tab(tabs, "Privacy", page_privacy());
    zt_tab(tabs, "Logins", page_logins());
    zt_tab(tabs, "Rendering", page_rendering());
    struct zt_w *bot = zt_add(root, zt_hbox());    /* (the bar between the buttons: the window keeps its height) */
    bot->flags |= ZWF_FILL;
    name_w("undo", zt_add(bot, zt_button("Undo", on_undo)));
    bar = zt_add(bot, zt_infobar());
    bar->flags |= ZWF_GROW;
    zt_add(bot, zt_space());
    name_w("close", zt_add(bot, zt_button("Close", on_close_btn)))->flags |= ZWF_DEFAULT;
    zt_set(tabs, first);
    W = zt_window("Zenith Web options", root, zt_px(150), 0);    /* (600 pixels at the default text size) */
    if (!W) {
        dprintf(2, PROG ": %s\n", zwhy("no window"));
        zt_end();
        return 1;
    }
    W->close = on_close;
    W->key = key;
    on_tab(tabs);
    if (KS.bad[0]) zt_info(bar, ZTI_WARN, KS.bad, 0, 0, 0);
    else if (bad) zt_info(bar, ZTI_WARN, "Some lines of the settings file were not right: their defaults are shown", 0, 0, 0);
    zt_step(0);
    if (verbose) places();              /* (laid out now: the places are real) */
    zt_run();
    say(PROG ": closed");
    zt_end();
    return 0;
}
