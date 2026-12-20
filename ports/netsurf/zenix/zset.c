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
    { "logins-save", T_BOOL, 0, O(logins_save), 0, 0, 0, "yes" },
    { "logins-fill", T_ENUM, 0, O(logins_fill_auto), 0, 0, "ask auto", "auto" },
    { "script-source", T_BOOL, 0, O(script_source), 0, 0, 0, "no" },     /* (D116) */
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

/* the n-th word (0 or 1) of an enum's words -> its length, at w */
static int word(const char *words, int k, const char **w)
{
    const char *sp = strchr(words, ' ');
    if (!k) { *w = words; return (int)(sp - words); }
    *w = sp + 1;
    return (int)strlen(sp + 1);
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
        for (int j = 0; j < 2; j++) {
            const char *w;
            int l = word(k->words, j, &w);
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
    int n = *(const int *)(const void *)f, r;
    const char *w;
    switch (k->kind) {
    case T_BOOL: r = snprintf(out, (size_t)room, "%s", n ? "yes" : "no"); break;
    case T_ENUM: { int l = word(k->words, n != 0, &w); r = snprintf(out, (size_t)room, "%.*s", l, w); break; }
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
