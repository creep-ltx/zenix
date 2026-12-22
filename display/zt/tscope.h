/* SPDX-License-Identifier: GPL-2.0-only */
/* D123 (docs/decisions.md D123, docs/man/zenith.txt "Lines per theme"): the look lines that belong to a theme.
 * "[NAME] KEY VALUE" counts only while the theme NAME is in use; Settings and Look file every line of what things
 * look like (fonts, colours, backgrounds, the accent, the wallpaper, the frames' styles, the title bars, the scroll
 * arrows) under the theme in use, so a font chosen under Daylight never spoils WB 1.3. Plain C, no system calls:
 * included by display/zt/theme.c and by tools/host/tscope-test.c. */

/* a line's first word (ended by a space, a tab, a CR, an LF or the end) is one of a theme's -> 1 */
static inline int ts_themed(const char *w)
{
    static const char *const key[] = { "font-", "colour-", "background-", "frame-", "accent", "wallpaper",
                                       "button-style", "slider-style", "menu-style", "tab-style", "scrollbar-style",
                                       "title-height", "title-align", "gadgets", "window-gadgets", "scroll-arrows", 0 };
    unsigned n = 0;
    while (w[n] && w[n] != ' ' && w[n] != '\t' && w[n] != '\r' && w[n] != '\n') n++;
    for (int i = 0; key[i]; i++) {
        unsigned k = (unsigned)strlen(key[i]);
        if ((key[i][k - 1] == '-' ? n > k : n == k) && !strncmp(w, key[i], k))
            return 1;
    }
    return 0;
}
/* l starts with "[NAME]" and a space or a tab -> NAME's length (1-23; *name, *rest: the line after it), 0 not */
static inline int ts_scope(const char *l, const char **name, const char **rest)
{
    int n = 1;
    if (*l != '[')
        return 0;
    while (l[n] && l[n] != ']' && l[n] != ' ' && l[n] != '\t' && l[n] != '\n' && l[n] != '/' && n < 25) n++;
    if (l[n] != ']' || n < 2 || n > 24 || (l[n + 1] != ' ' && l[n + 1] != '\t'))
        return 0;
    const char *r = l + n + 1;
    while (*r == ' ' || *r == '\t') r++;
    *name = l + 1;
    *rest = r;
    return n - 1;
}
/* the line l (ended by an LF or the end) starts with the words of key ("font-ui", "[wb13] font-ui",
 * "@zenith-mail spacing") and a value follows -> 1 */
static inline int ts_keymatch(const char *l, const char *k)
{
    while (*l == ' ' || *l == '\t') l++;
    for (;;) {
        while (*k && *k != ' ' && *l == *k) { l++; k++; }
        if (*k && *k != ' ')
            return 0;
        if (*l && *l != ' ' && *l != '\t')
            return 0;                   /* (the line's word is longer, or the line ended) */
        if (!*k)
            return *l == ' ' || *l == '\t';
        while (*k == ' ') k++;
        while (*l == ' ' || *l == '\t') l++;
    }
}
/* the text's last "theme NAME" line's NAME into out (24 bytes) -> 1 found */
static inline int ts_theme_of(const char *f, char *out)
{
    int got = 0;
    for (const char *l = f; l && *l;) {
        while (*l == ' ' || *l == '\t') l++;
        if (!strncmp(l, "theme", 5) && (l[5] == ' ' || l[5] == '\t')) {
            const char *v = l + 5;
            int n = 0;
            while (*v == ' ' || *v == '\t') v++;
            while (v[n] && v[n] != ' ' && v[n] != '\t' && v[n] != '\r' && v[n] != '\n' && v[n] != '/') n++;
            if (n > 0 && n < 24 && v[n] != '/') {
                memcpy(out, v, (unsigned)n);
                out[n] = 0;
                got = 1;
            }
        }
        l = strchr(l, '\n');
        if (l) l++;
    }
    return got;
}
/* the text f has the line "[T] WORD ..." (WORD: w's first word) -> 1 */
static inline int ts_has(const char *f, const char *t, const char *w)
{
    char k[64];
    int n = 0;
    while (w[n] && w[n] != ' ' && w[n] != '\t' && w[n] != '\r' && w[n] != '\n' && n < 32) n++;
    snprintf(k, sizeof k, "[%s] %.*s", t, n, w);
    for (const char *l = f; l && *l;) {
        if (ts_keymatch(l, k))
            return 1;
        l = strchr(l, '\n');
        if (l) l++;
    }
    return 0;
}
/* the line x and an LF at b (a theme's under t) -> its length */
static inline unsigned ts_put(char *b, const char *x, const char *t)
{
    while (*x == ' ' || *x == '\t') x++;
    if (*x != '[' && *x != '@' && ts_themed(x))
        return (unsigned)sprintf(b, "[%s] %s\n", t, x);
    return (unsigned)sprintf(b, "%s\n", x);
}
/* the settings text old (0: none) rewritten: every unscoped line of a theme's (ts_themed) filed under told, the
 * theme in use before (dropped when told has that line already: the scoped one wins); then every line whose key is
 * one of key[0..nk) replaced by lines[0..nl) in the first one's place, else at the end. A key or a line of a theme's
 * without a scope is filed under the theme the lines set ("theme NAME" among them), else told. Comments and other
 * lines kept. -> a malloc'd text of *len bytes, 0 no memory */
static inline char *ts_rewrite(const char *old, const char *told, const char *const *key, int nk,
                               const char *const *lines, int nl, unsigned *len)
{
    char tnew[24];
    strcpy(tnew, told);
    for (int i = 0; i < nl; i++)
        ts_theme_of(lines[i], tnew);
    unsigned cap = 64 + (old ? (unsigned)strlen(old) : 0), n = 0, tl = (unsigned)strlen(told) + 3;
    for (const char *l = old; l && *l; l++)
        if (*l == '\n') cap += tl;
    cap += tl;                          /* (a last line without an LF) */
    for (int i = 0; i < nl; i++)
        cap += (unsigned)strlen(lines[i]) + (unsigned)strlen(tnew) + 4;
    char *b = malloc(cap), *kb = malloc((unsigned)(nk > 0 ? nk : 1) * 64);
    const char **kp = malloc((unsigned)(nk > 0 ? nk : 1) * sizeof *kp);
    if (!b || !kb || !kp) {
        free(b); free(kb); free(kp);
        return 0;
    }
    for (int i = 0; i < nk; i++) {      /* (the keys of a theme's filed as their lines are) */
        kp[i] = key[i];
        if (key[i][0] != '[' && key[i][0] != '@' && ts_themed(key[i]) && strlen(key[i]) < 32) {
            snprintf(kb + i * 64, 64, "[%s] %s", tnew, key[i]);
            kp[i] = kb + i * 64;
        }
    }
    int done = 0;
    for (const char *l = old, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        unsigned ll = e ? (unsigned)(e - l) : (unsigned)strlen(l);
        e = e ? e + 1 : l + ll;
        const char *w = l;
        while (*w == ' ' || *w == '\t') w++;
        unsigned at = n;
        if (*w != '@' && *w != '[' && *w != '#' && ts_themed(w)) {     /* (an old file's: filed under told) */
            if (ts_has(old, told, w))
                continue;
            n += (unsigned)sprintf(b + n, "[%s] ", told);
            ll -= (unsigned)(w - l);
            l = w;
        }
        memcpy(b + n, l, ll);
        n += ll;
        b[n] = 0;
        int mine = 0;
        for (int i = 0; i < nk && !mine; i++)
            mine = ts_keymatch(b + at, kp[i]);
        if (!mine) {
            b[n++] = '\n';
            continue;
        }
        n = at;
        for (int i = 0; i < nl && !done; i++)
            n += ts_put(b + n, lines[i], tnew);
        done = 1;
    }
    for (int i = 0; i < nl && !done; i++)
        n += ts_put(b + n, lines[i], tnew);
    free(kb);
    free(kp);
    b[n] = 0;
    *len = n;
    return b;
}
