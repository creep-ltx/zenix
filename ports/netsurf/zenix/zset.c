/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web's settings file (DESIGN D110, docs/d110-web-options.md 3; zset.h). One table names every setting, its
 * kind, its range and its default; the defaults are parsed from the table's text by the same code as the file, so a
 * default can never be out of its own range unnoticed (the PC test checks it). Written against libz (zenith-web-options)
 * and, for the browsers, through Lua's libz shim (as user/zkr.c); the PC test builds it with ZENIX_HOST. */
#ifdef ZENIX_HOST
#include "../../../tools/host/zkr-host.h"
#else
#include "libz.h"                       /* (the browsers: Lua's shim over the C library, which sets ZENIX_LIBC) */
#endif
#if defined(ZENIX_HOST) || defined(ZENIX_LIBC)
#include <stdio.h>
#endif
#include <stddef.h>
#include "zset.h"

enum { T_BOOL, T_INT, T_STR, T_ENUM };
enum { V_ANY, V_URL, V_SEARCH, V_DIR, V_FONT, V_LANG };      /* a text's rule */
struct key {
    const char *name;
    unsigned char kind, rule;
    unsigned short off, size;
    int min, max;                       /* T_INT's range; T_STR: the rule */
    const char *words;                  /* T_ENUM: "no-word yes-word" (the int is 0 or 1); T_INT: the word for 0 */
    const char *def;
};
#define O(f) (unsigned short)offsetof(struct zset, f), (unsigned short)sizeof(((struct zset *)0)->f)
static const struct key K[] = {
    { "javascript", T_BOOL, 0, O(javascript), 0, 0, 0, "no" },
    { "script-time", T_INT, 0, O(script_time), 1, 600, 0, "10" },
    { "script-memory", T_INT, 0, O(script_memory), 64, 65536, "auto", "auto" },     /* (D109: auto is 0) */
    { "home", T_STR, V_URL, O(home), 0, 0, 0, "about:welcome" },
    { "search", T_STR, V_SEARCH, O(search), 0, 0, 0, "https://html.duckduckgo.com/html/?q=%s" },
    { "https-first", T_BOOL, 0, O(https_first), 0, 0, 0, "yes" },
    { "downloads", T_STR, V_DIR, O(downloads), 0, 0, 0, "~/Downloads" },
    { "download-ask", T_BOOL, 0, O(download_ask), 0, 0, 0, "no" },
    { "language", T_STR, V_LANG, O(language), 0, 0, 0, "en" },
    { "popups", T_BOOL, 0, O(popups), 0, 0, 0, "yes" },
    { "referer", T_BOOL, 0, O(referer), 0, 0, 0, "yes" },
    { "cookies", T_ENUM, 0, O(cookies_session), 0, 0, "keep session", "keep" },
    { "font-size", T_INT, 0, O(font_size), 8, 24, 0, "12" },
    { "font-min-size", T_INT, 0, O(font_min), 0, 12, 0, "0" },
    { "font-sans", T_STR, V_FONT, O(font_sans), 0, 0, 0, "go" },
    { "font-serif", T_STR, V_FONT, O(font_serif), 0, 0, 0, "go" },
    { "font-mono", T_STR, V_FONT, O(font_mono), 0, 0, 0, "go-mono" },
    { "zoom", T_INT, 0, O(zoom), 100, 200, 0, "100" },
    { "pictures", T_BOOL, 0, O(pictures), 0, 0, 0, "yes" },
    { "animations", T_BOOL, 0, O(animations), 0, 0, 0, "yes" },
    { "adverts", T_ENUM, 0, O(adverts_block), 0, 0, "show block", "show" },
    { "cache", T_INT, 0, O(cache_kb), 256, 4096, 0, "1024" },
    { "page-max", T_INT, 0, O(page_max), 256, 1048576, "auto", "auto" },
    { "logins-save", T_BOOL, 0, O(logins_save), 0, 0, 0, "yes" },
    { "logins-fill", T_ENUM, 0, O(logins_fill_auto), 0, 0, "ask auto", "auto" },
    { "script-source", T_BOOL, 0, O(script_source), 0, 0, 0, "no" },     /* (D116) */
    /* (D119, docs/d119-remote-render.md section 7) external rendering */
    { "render", T_ENUM, 0, O(render), 0, 0, "native sites every", "native" },
    { "render-pick", T_ENUM, 0, O(render_pick), 0, 0, "fastest order", "fastest" },
    { "render-colours", T_INT, 0, O(render_colours), 2, 256, "auto", "auto" },
    { "render-dither", T_BOOL, 0, O(render_dither), 0, 0, 0, "yes" },
    { "render-zoom", T_INT, 0, O(render_zoom), 30, 300, 0, "100" },
    { "render-rate", T_INT, 0, O(render_rate), 0, 25, 0, "25" },    /* (D124: 25, was 5) */
    { "render-typing", T_ENUM, 0, O(render_typing), 0, 0, "local page", "local" },
    /* (D124, docs/d124-remote-full.md section 11) */
    { "render-sound", T_ENUM, 0, O(render_sound), 0, 0, "off pcm adpcm", "pcm" },
    { "render-volume", T_INT, 0, O(render_volume), 0, 64, 0, "64" },
    { "render-scale", T_INT, 0, O(render_scale), 1, 4, 0, "1" },
    { "render-encrypt", T_ENUM, 0, O(render_encrypt), 0, 0, "auto off private all", "auto" },
};
#define NK ((int)(sizeof K / sizeof K[0]))

int zset_count(void) { return NK; }
const char *zset_name(int i) { return i >= 0 && i < NK ? K[i].name : 0; }

static const struct key *find(const char *name, int n)
{
    for (int i = 0; i < NK; i++)
        if ((int)strlen(K[i].name) == n && !strncmp(K[i].name, name, (size_t)n))
            return &K[i];
    return 0;
}

/* the k-th word of an enum's words (D119: two or more, space apart) -> its length at w, -1 none */
static int word(const char *words, int k, const char **w)
{
    for (;;) {
        const char *sp = strchr(words, ' ');
        if (!k) { *w = words; return sp ? (int)(sp - words) : (int)strlen(words); }
        if (!sp) return -1;
        words = sp + 1;
        k--;
    }
}

static int num(const char *v, int *out)
{
    int n = 0, d = 0;
    if (!*v) return 0;
    for (; *v; v++, d++) {
        if (*v < '0' || *v > '9' || d > 6) return 0;
        n = n * 10 + (*v - '0');
    }
    *out = n;
    return 1;
}

/* a text by its rule -> 1 */
static int text_ok(const char *v, int rule, int size)
{
    int n = (int)strlen(v);
    if (n >= size) return 0;
    for (int i = 0; i < n; i++)
        if ((unsigned char)v[i] < 32 || v[i] == 127) return 0;
    switch (rule) {
    case V_URL: return n > 0 && !strchr(v, ' ');
    case V_SEARCH: {
        const char *p = strstr(v, "%s");
        return n > 2 && !strchr(v, ' ') && p && !strstr(p + 2, "%s") && (!strncmp(v, "https://", 8) ||
               !strncmp(v, "http://", 7));
    }
    case V_DIR: return n > 0 && (v[0] == '/' || (v[0] == '~' && (v[1] == '/' || !v[1])));
    case V_FONT:
        if (!n) return 0;
        for (int i = 0; i < n; i++)
            if (!((v[i] >= 'a' && v[i] <= 'z') || (v[i] >= 'A' && v[i] <= 'Z') || (v[i] >= '0' && v[i] <= '9') ||
                  v[i] == '-' || v[i] == '_'))
                return 0;               /* (a file's name: no folders, no dots) */
        return n < 24;
    case V_LANG:
        if (!n) return 0;
        for (int i = 0; i < n; i++)
            if (!((v[i] >= 'a' && v[i] <= 'z') || (v[i] >= 'A' && v[i] <= 'Z') || (v[i] >= '0' && v[i] <= '9') ||
                  strchr(",;=.-* ", v[i])))
                return 0;
        return 1;
    }
    return 1;
}

/* a value put into s (k's field) when it is good -> 1 */
static int put(struct zset *s, const struct key *k, const char *v)
{
    char *f = (char *)s + k->off;
    int n;
    switch (k->kind) {
    case T_BOOL:
        if (!strcmp(v, "yes")) n = 1;
        else if (!strcmp(v, "no")) n = 0;
        else return 0;
        *(int *)f = n;
        return 1;
    case T_ENUM:
        for (int j = 0; ; j++) {
            const char *w;
            int l = word(k->words, j, &w);
            if (l < 0) break;
            if ((int)strlen(v) == l && !strncmp(v, w, (size_t)l)) { *(int *)f = j; return 1; }
        }
        return 0;
    case T_INT:
        if (k->words && !strcmp(v, k->words)) { *(int *)f = 0; return 1; }
        if (!num(v, &n) || n < k->min || n > k->max) return 0;
        if (!strcmp(k->name, "script-memory") && n == 8192) n = 0;  /* (D109: the default older builds wrote: auto) */
        if (!strcmp(k->name, "font-min-size") && n > 0 && n < 7) return 0;  /* (off, or 7-12) */
        if (!strcmp(k->name, "zoom") && n % 50) return 0;     /* (the page's scale goes in halves: 100, 150, 200) */
        *(int *)f = n;
        return 1;
    case T_STR:
        if (!text_ok(v, k->rule, k->size)) return 0;
        memcpy(f, v, strlen(v) + 1);
        return 1;
    }
    return 0;
}

void zset_defaults(struct zset *s)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < NK; i++)
        put(s, &K[i], K[i].def);
}

/* one line: its key (kl bytes at *key) and its value (copied into v, room vr) -> 1 a setting's line */
static int line_kv(const char *l, int n, const char **key, int *kl, char *v, int vr)
{
    while (n && (l[n - 1] == '\r' || l[n - 1] == ' ' || l[n - 1] == '\t')) n--;
    int i = 0;
    while (i < n && (l[i] == ' ' || l[i] == '\t')) i++;
    if (i >= n || l[i] == '#') return 0;
    *key = l + i;
    while (i < n && l[i] != ' ' && l[i] != '\t') i++;
    *kl = (int)(l + i - *key);
    while (i < n && (l[i] == ' ' || l[i] == '\t')) i++;
    int m = n - i;
    if (m >= vr) m = vr - 1;
    memcpy(v, l + i, (size_t)m);
    v[m] = 0;
    return 1;
}

int zset_parse(struct zset *s, const char *t)
{
    int bad = 0;
    char v[ZSET_STRMAX + 8];
    while (*t) {
        const char *e = strchr(t, '\n');
        int n = e ? (int)(e - t) : (int)strlen(t);
        const char *key;
        int kl;
        if (line_kv(t, n, &key, &kl, v, sizeof v)) {
            const struct key *k = find(key, kl);
            if (k && !put(s, k, v)) bad++;      /* (an unknown line is another version's: kept, not counted) */
        }
        t += n + (e ? 1 : 0);
    }
    return bad;
}

int zset_path(const char *leaf, char *out, int room, int mk)
{
    const char *h = getenv("HOME");
    if (!h || h[0] != '/') return -ENOENT;
    const char *sl = h[1] ? "/" : "";
    if (snprintf(out, (size_t)room, "%s%s.config/zenith-web/%s", h, sl, leaf ? leaf : "") >= room)
        return -ENAMETOOLONG;
    if (mk) {
        char d[ZSET_STRMAX + 64];
        if (snprintf(d, sizeof d, "%s%s.config", h, sl) < (int)sizeof d) sys_mkdir(d);
        if (snprintf(d, sizeof d, "%s%s.config/zenith-web", h, sl) < (int)sizeof d) sys_mkdir(d);
    }
    return 0;
}

/* the file's text (malloc'd, NUL-ended; 0 with *err: 0 no file, -errno) */
static char *slurp(const char *path, int *err)
{
    *err = 0;
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) { *err = fd == -ENOENT ? 0 : fd; return 0; }
    char *b = malloc(ZSET_FILEMAX + 2);
    if (!b) { sys_close(fd); *err = -ENOMEM; return 0; }
    int n = 0, r = 1;
    while (n <= ZSET_FILEMAX && (r = sys_read(fd, b + n, (u32)(ZSET_FILEMAX + 1 - n))) > 0) n += r;
    sys_close(fd);
    if (r >= 0 && n > ZSET_FILEMAX) r = -EFBIG;     /* (never cut: a rewrite would lose its end) */
    if (r < 0) { free(b); *err = r; return 0; }
    b[n] = 0;
    return b;
}

int zset_read(struct zset *s, int *bad)
{
    char p[ZSET_STRMAX + 64];
    int e;
    zset_defaults(s);
    if (bad) *bad = 0;
    if ((e = zset_path("settings", p, sizeof p, 0)) < 0) return e;
    char *t = slurp(p, &e);
    if (!t) return e ? e : 1;
    int b = zset_parse(s, t);
    if (bad) *bad = b;
    free(t);
    return 0;
}

int zset_value(const struct zset *s, const char *key, char *out, int room)
{
    const struct key *k = find(key, (int)strlen(key));
    if (!k || room < 1) return -EINVAL;
    const char *f = (const char *)s + k->off;
    int n = *(const int *)(const void *)f, r = 0;
    const char *w;
    switch (k->kind) {
    case T_BOOL: r = snprintf(out, (size_t)room, "%s", n ? "yes" : "no"); break;
    case T_ENUM: { int l = word(k->words, n, &w); if (l < 0) return -EINVAL; r = snprintf(out, (size_t)room, "%.*s", l, w); break; }
    case T_INT: r = n || !k->words ? snprintf(out, (size_t)room, "%d", n) : snprintf(out, (size_t)room, "%s", k->words); break;
    default: r = snprintf(out, (size_t)room, "%s", f); break;
    }
    return r < room ? 0 : -E2BIG;
}

int zset_edit(const char *old, const char *key, const char *value, char *out, int room)
{
    const struct key *k = find(key, (int)strlen(key));
    struct zset tmp;
    if (!k || !put(&tmp, k, value)) return -EINVAL;
    int o = 0, done = 0;
    char v[ZSET_STRMAX + 8];
#define ADD(p, n) do { if (o + (n) >= room) return -E2BIG; memcpy(out + o, (p), (size_t)(n)); o += (n); } while (0)
    if (!old || !*old)
        old = "# zenith-web's settings (docs/man/zenith-web.txt): SETTING VALUE lines\n";
    for (const char *t = old; *t; ) {
        const char *e = strchr(t, '\n');
        int n = e ? (int)(e - t) : (int)strlen(t);
        const char *lk;
        int kl;
        if (line_kv(t, n, &lk, &kl, v, sizeof v) && kl == (int)strlen(key) && !strncmp(lk, key, (size_t)kl)) {
            if (!done) {                /* (the first one replaced; a second one of the same setting dropped) */
                ADD(key, (int)strlen(key)); ADD(" ", 1); ADD(value, (int)strlen(value)); ADD("\n", 1);
                done = 1;
            }
        } else {
            ADD(t, n);
            ADD("\n", 1);
        }
        t += n + (e ? 1 : 0);
    }
    if (!done) { ADD(key, (int)strlen(key)); ADD(" ", 1); ADD(value, (int)strlen(value)); ADD("\n", 1); }
    out[o] = 0;
#undef ADD
    return o;
}

int zset_set(const char *key, const char *value)
{
    char p[ZSET_STRMAX + 64], t[ZSET_STRMAX + 80];
    int e;
    if ((e = zset_path("settings", p, sizeof p, 1)) < 0) return e;
    char *old = slurp(p, &e);
    if (!old && e) return e;
    char *out = malloc(ZSET_FILEMAX + ZSET_STRMAX + 64);
    if (!out) { free(old); return -ENOMEM; }
    int n = zset_edit(old, key, value, out, ZSET_FILEMAX + ZSET_STRMAX + 64);
    free(old);
    if (n < 0) { free(out); return n; }
    snprintf(t, sizeof t, "%s.new~", p);
    sys_unlink(t);
    int fd = sys_open(t, O_WRONLY | O_CREAT | O_EXCL);
    if (fd < 0) { free(out); return fd; }
    int w = sys_write(fd, out, (u32)n), c = sys_close(fd);
    free(out);
    if (w != n || c < 0) { sys_unlink(t); return w < 0 ? w : c < 0 ? c : -ENOSPC; }
    if ((e = sys_rename(t, p)) < 0) sys_unlink(t);
    return e;
}

int zset_downloads(const struct zset *s, char *out, int room)
{
    const char *d = s->downloads;
    if (d[0] == '~') {
        const char *h = getenv("HOME");
        if (!h || h[0] != '/') return -ENOENT;
        return snprintf(out, (size_t)room, "%s%s", strcmp(h, "/") ? h : "", d[1] ? d + 1 : "") < room ? 0 : -ENAMETOOLONG;
    }
    return snprintf(out, (size_t)room, "%s", d) < room ? 0 : -ENAMETOOLONG;
}

int zset_search_url(const struct zset *s, const char *words, char *out, int room)
{
    static const char hex[] = "0123456789ABCDEF";
    const char *p = strstr(s->search, "%s");
    int o = 0, pre = (int)(p - s->search);
    if (!p || pre >= room) return -E2BIG;
    memcpy(out, s->search, (size_t)pre);
    o = pre;
    for (const unsigned char *w = (const unsigned char *)words; *w; w++) {
        if (o + 4 >= room) return -E2BIG;
        if ((*w >= 'a' && *w <= 'z') || (*w >= 'A' && *w <= 'Z') || (*w >= '0' && *w <= '9') || strchr("-_.~", *w))
            out[o++] = (char)*w;
        else if (*w == ' ')
            out[o++] = '+';
        else {
            out[o++] = '%';
            out[o++] = hex[*w >> 4];
            out[o++] = hex[*w & 15];
        }
    }
    int tail = (int)strlen(p + 2);
    if (o + tail >= room) return -E2BIG;
    memcpy(out + o, p + 2, (size_t)tail + 1);
    return 0;
}

/* ---- (D119) the render servers and the sites rendered externally ---- */
static int write_file(const char *leaf, const char *text, int n)
{
    char p[ZSET_STRMAX + 64], t[ZSET_STRMAX + 80];
    int e;
    if ((e = zset_path(leaf, p, sizeof p, 1)) < 0) return e;
    snprintf(t, sizeof t, "%s.new~", p);
    sys_unlink(t);
    int fd = sys_open(t, O_WRONLY | O_CREAT | O_EXCL);
    if (fd < 0) return fd;
    sys_chmod(t, 0600);
    int w = n ? sys_write(fd, text, (u32)n) : 0, c = sys_close(fd);
    if (w != n || c < 0) { sys_unlink(t); return w < 0 ? w : c < 0 ? c : -ENOSPC; }
    if ((e = sys_rename(t, p)) < 0) sys_unlink(t);
    return e;
}

static const char *next_word(const char *p, char *out, int room)
{
    while (*p == ' ' || *p == '\t') p++;
    int n = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' && *p != '#') {
        if (n < room - 1) out[n++] = *p;
        p++;
    }
    out[n] = 0;
    return p;
}

int zset_servers(struct zsrv *s, int max, int *open)
{
    char p[ZSET_STRMAX + 64];
    int e, n = 0;
    if (open) *open = 0;
    if ((e = zset_path("render-servers", p, sizeof p, 0)) < 0) return e;
    struct ustat st;
    if (open && sys_lstat(p, &st) == 0 && (st.mode & 077)) *open = 1;
    char *t = slurp(p, &e);
    if (!t) return e;
    for (const char *l = t; *l && n < max; ) {
        const char *end = strchr(l, '\n');
        char name[32], hp[96], tok[96];
        const char *q = next_word(l, name, sizeof name);
        if (name[0]) {
            q = next_word(q, hp, sizeof hp);
            next_word(q, tok, sizeof tok);
            if (hp[0] && tok[0]) {
                struct zsrv *v = &s[n];
                memset(v, 0, sizeof *v);
                memcpy(v->name, name, sizeof v->name);
                memcpy(v->token, tok, sizeof v->token);
                v->port = ZSRV_PORT;
                char *c = strrchr(hp, ':');
                if (c && c != hp && !strchr(c, ']')) {
                    int port = 0;
                    if (num(c + 1, &port) && port > 0 && port < 65536) { v->port = port; *c = 0; }
                }
                memcpy(v->host, hp, sizeof v->host);
                n++;
            }
        }
        if (!end) break;
        l = end + 1;
    }
    free(t);
    return n;
}

int zset_servers_write(const struct zsrv *s, int n)
{
    char *b = malloc((size_t)n * 240 + 200);
    if (!b) return -ENOMEM;
    int o = snprintf(b, 200, "# Zenith Web's render servers (docs/man/zenith-web.txt): NAME HOST[:PORT] TOKEN\n");
    for (int i = 0; i < n; i++) {
        if (s[i].port == ZSRV_PORT)
            o += snprintf(b + o, 240, "%s %s %s\n", s[i].name, s[i].host, s[i].token);
        else
            o += snprintf(b + o, 240, "%s %s:%d %s\n", s[i].name, s[i].host, s[i].port, s[i].token);
    }
    int r = write_file("render-servers", b, o);
    free(b);
    return r;
}

int zset_host(const char *url, char *out, int room)
{
    const char *h = strstr(url, "://");
    if (!h) { out[0] = 0; return 0; }
    h += 3;
    const char *at = h;
    while (*at && *at != '/' && *at != '@') at++;
    if (*at == '@') h = at + 1;             /* (a user name before the host) */
    int n = 0;
    while (h[n] && h[n] != '/' && h[n] != ':' && h[n] != '?' && h[n] != '#' && n < room - 1) {
        char c = h[n];
        out[n++] = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
    }
    out[n] = 0;
    return n;
}

/* the line's host covers host (the same, or host ends in "." line) */
static int covers(const char *line, const char *host, int hn)
{
    char s[100];
    next_word(line, s, sizeof s);
    int sl = (int)strlen(s);
    if (!sl) return 0;
    for (int i = 0; i < sl; i++) if (s[i] >= 'A' && s[i] <= 'Z') s[i] = (char)(s[i] + 32);
    return (hn == sl && !strcmp(host, s)) || (hn > sl && host[hn - sl - 1] == '.' && !strcmp(host + hn - sl, s));
}

int zset_site_listed(const char *url)
{
    char host[100], p[ZSET_STRMAX + 64];
    int hn = zset_host(url, host, sizeof host), e, hit = 0;
    if (!hn || zset_path("render-sites", p, sizeof p, 0) < 0) return 0;
    char *t = slurp(p, &e);
    if (!t) return 0;
    for (const char *l = t; *l && !hit; ) {
        const char *end = strchr(l, '\n');
        if (*l != '#') hit = covers(l, host, hn);
        if (!end) break;
        l = end + 1;
    }
    free(t);
    return hit;
}

int zset_site_set(const char *url, int on)
{
    char host[100], p[ZSET_STRMAX + 64];
    int hn = zset_host(url, host, sizeof host), e;
    if (!hn) return -EINVAL;
    if ((e = zset_path("render-sites", p, sizeof p, 0)) < 0) return e;
    char *t = slurp(p, &e);
    if (!t && e) return e;
    char *out = malloc(ZSET_FILEMAX + 128);
    if (!out) { free(t); return -ENOMEM; }
    int o = 0, had = 0;
    for (const char *l = t ? t : ""; *l; ) {
        const char *end = strchr(l, '\n');
        int n = end ? (int)(end - l) : (int)strlen(l);
        int c = *l != '#' && covers(l, host, hn);
        had |= c;
        if (!(c && !on) && o + n + 1 < ZSET_FILEMAX) { memcpy(out + o, l, (size_t)n); out[o + n] = '\n'; o += n + 1; }
        if (!end) break;
        l = end + 1;
    }
    free(t);
    if (on && !had) {
        if (!o) o = snprintf(out, 120, "# sites Zenith Web renders on a render server (docs/man/zenith-web.txt)\n");
        if (o + hn + 2 >= ZSET_FILEMAX) { free(out); return -EFBIG; }
        memcpy(out + o, host, (size_t)hn);
        o += hn;
        out[o++] = '\n';
    }
    e = had == on ? 0 : write_file("render-sites", out, o);
    free(out);
    return e;
}

/* ---- (D120, docs/d120-js-module.md 4) scripts per site: ~/.config/zenith-web/script-sites, `HOST yes|no` lines
 * (# comments); a line covers its host and every name under it, the longest covering host wins ---- */
#define SCRIPT_SITES "script-sites"

int zset_script_site(const char *url)
{
    char host[100], p[ZSET_STRMAX + 64], w[100], v[8];
    int hn = zset_host(url, host, sizeof host), e, best = -1, bestl = -1;
    if (!hn || zset_path(SCRIPT_SITES, p, sizeof p, 0) < 0) return -1;
    char *t = slurp(p, &e);
    if (!t) return -1;
    for (const char *l = t; *l; ) {
        const char *end = strchr(l, '\n');
        if (*l != '#' && covers(l, host, hn)) {
            const char *q = next_word(l, w, sizeof w);
            next_word(q, v, sizeof v);
            int wl = (int)strlen(w), val = !strcmp(v, "yes") ? 1 : !strcmp(v, "no") ? 0 : -1;
            if (val >= 0 && wl > bestl) { best = val; bestl = wl; }
        }
        if (!end) break;
        l = end + 1;
    }
    free(t);
    return best;
}

int zset_script_site_set(const char *url, int v)
{
    char host[100], p[ZSET_STRMAX + 64], w[100];
    int hn = zset_host(url, host, sizeof host), e;
    if (!hn || v < -1 || v > 1) return -EINVAL;
    if ((e = zset_path(SCRIPT_SITES, p, sizeof p, 0)) < 0) return e;
    char *t = slurp(p, &e);
    if (!t && e) return e;
    char *out = malloc(ZSET_FILEMAX + 128);
    if (!out) { free(t); return -ENOMEM; }
    int o = 0;
    for (const char *l = t ? t : ""; *l; ) {      /* every line kept but this host's own */
        const char *end = strchr(l, '\n');
        int n = end ? (int)(end - l) : (int)strlen(l);
        next_word(l, w, sizeof w);
        for (char *c = w; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
        int own = *l != '#' && !strcmp(w, host);
        if (!own) {
            if (o + n + 1 >= ZSET_FILEMAX) { free(t); free(out); return -EFBIG; }
            memcpy(out + o, l, (size_t)n); out[o + n] = '\n'; o += n + 1;
        }
        if (!end) break;
        l = end + 1;
    }
    free(t);
    if (v >= 0) {
        if (!o) o = snprintf(out, 120, "# the sites whose scripts run (yes) or not (no), whatever javascript says "
                             "(docs/man/zenith-web.txt)\n");
        if (o + hn + 6 >= ZSET_FILEMAX) { free(out); return -EFBIG; }
        o += snprintf(out + o, (size_t)(ZSET_FILEMAX + 128 - o), "%s %s\n", host, v ? "yes" : "no");
    }
    e = write_file(SCRIPT_SITES, out, o);
    free(out);
    return e;
}

int zset_script_sites(char (*hosts)[100], int *vals, int max)
{
    char p[ZSET_STRMAX + 64], v[8];
    int e, n = 0;
    if (zset_path(SCRIPT_SITES, p, sizeof p, 0) < 0) return 0;
    char *t = slurp(p, &e);
    if (!t) return e == -ENOENT ? 0 : e;
    for (const char *l = t; *l && n < max; ) {
        const char *end = strchr(l, '\n');
        if (*l != '#') {
            const char *q = next_word(l, hosts[n], 100);
            next_word(q, v, sizeof v);
            int val = !strcmp(v, "yes") ? 1 : !strcmp(v, "no") ? 0 : -1;
            if (hosts[n][0] && val >= 0) vals[n++] = val;
        }
        if (!end) break;
        l = end + 1;
    }
    free(t);
    return n;
}
