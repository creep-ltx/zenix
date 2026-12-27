/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
#include "regex.h"
#include "zcolors.h"
/* grep [-ivncloqhHrEFwxs] [-A N] [-B N] [-C N] [-e PAT] [--color[=WHEN]] PATTERN [file...]
 * Patterns are POSIX extended regular expressions (-F: fixed strings). Matches, file names, line numbers and
 * separators are coloured with GNU grep's sequences and colours (GREP_COLORS unset; DESIGN D64: from the one table), by default when the output is a
 * terminal (libz color_auto; GNU's own default is never). Groups of context lines are separated by "--", as GNU does. */
static int o_E, o_i, o_v, o_n, o_c, o_l, o_L, o_o, o_q, o_h, o_H, o_r, o_F, o_w, o_x, o_s, ctx_a, ctx_b, ctx, color;
static int last_out;                    /* with context: the last line number printed in this file (0: none) */
static int any_out;                     /* with context: something printed already (a "--" goes before the next group) */
static void *re; static const char *fixed; static u32 fixed_len; static int rc_found, rc_err;
static int multi;

static int word_edge(const char *s, int a, int b) { return (a == 0 || !isalnum((unsigned char)s[a - 1])) && !isalnum((unsigned char)s[b]) ; }

/* does the line match at or after `start`? start/end of the first such match go to *ms, *me */
static int matches(const char *line, int len, int start, int *ms, int *me)
{
    if (o_F) {
        u32 fl = fixed_len;
        for (int p = start; p + (int)fl <= len; p++) {
            int ok = 1;
            if (!o_i && fl) {           /* the next place the first byte stands, then the rest (the loop below restarted
                                         * at every byte: 45 KB/s on a stock A1200, audit 2026-12-24 userland-12) */
                const char *q = line + p, *e = line + len - (int)fl + 1;
                char c0 = fixed[0];
                while (q < e && *q != c0) q++;
                if (q >= e) return 0;
                p = (int)(q - line);
                ok = !memcmp(q, fixed, fl);
            } else
                for (u32 k = 0; k < fl; k++) { int a = (unsigned char)line[p + k], b = (unsigned char)fixed[k]; if (o_i) { a = tolower(a); b = tolower(b); } if (a != b) { ok = 0; break; } }
            if (ok && (!o_w || word_edge(line, p, p + (int)fl)) && (!o_x || (p == 0 && (int)fl == len))) { *ms = p; *me = p + (int)fl; return 1; }
        }
        return 0;
    }
    int caps[2 * RE_GROUPS], from = start;
    while (from <= len) {
        if (!re_exec(re, line, len, from, caps)) return 0;
        int s = caps[0], e = caps[1];
        if ((!o_w || word_edge(line, s, e)) && (!o_x || (s == 0 && e == len))) { *ms = s; *me = e; return 1; }
        from = s + 1;
    }
    return 0;
}

/* GNU's colours by default (DESIGN D64's table: fname 35, lineno 32, sep 36, match 01;31), each closed with ESC[m ESC[K */
static char c_fn[ZC_MAX], c_ln[ZC_MAX], c_se[ZC_MAX], c_mt[ZC_MAX];
static void col(const char *c, const char *s, int n)
{
    if (*c) { oputs(c); oputs("\033[K"); }
    oputn(s, (u32)n);
    if (*c) oputs("\033[m\033[K");
}
static void put_name(const char *name) { col(c_fn, name, (int)strlen(name)); }
static void put_sep(int sep) { char c = (char)sep; col(c_se, &c, 1); }
static void put_ln(int ln) { char b[12]; int n = snprintf(b, sizeof b, "%d", ln); col(c_ln, b, n); }
/* the "--" between groups of context lines (GNU: also between files, also with -A0) */
static void group(int ln)
{
    if (!ctx) return;
    if (any_out && (!last_out || ln > last_out + 1)) { col(c_se, "--", 2); oputc('\n'); }
    any_out = 1;
    last_out = ln;
}
/* the line with every match coloured (empty matches are not) */
static void put_line(const char *line, int len)
{
    int prev = 0, pos = 0, s, e;
    while (color && pos <= len && matches(line, len, pos, &s, &e)) {
        if (e == s) { pos = s + 1; continue; }
        oputn(line + prev, (u32)(s - prev));
        col(c_mt, line + s, e - s);
        prev = pos = e;
    }
    oputn(line + prev, (u32)(len - prev));
}
static void emit(const char *name, int ln, int sep, const char *line, int len)
{
    group(ln);
    if (multi && !o_h) { put_name(name); put_sep(sep); }
    if (o_n) { put_ln(ln); put_sep(sep); }
    put_line(line, len); oputc('\n');
}

static int grep_fd(int fd, const char *name)
{
    struct rd r; rd_init(&r, fd);
    char *line = 0; u32 cap = 0; int ln = 0, count = 0, after = 0;
    last_out = 0;
    int bsz = ctx_b ? ctx_b : 1;                       /* the -B lines: a ring as long as asked for */
    char **before = xmalloc((u32)bsz * sizeof(char *)); int nb = 0, bhead = 0, *bln = xmalloc((u32)bsz * sizeof(int));
    for (int k = 0; k < bsz; k++) before[k] = 0;
    int len;
    while ((len = rd_getline(&r, &line, &cap)) >= 0) {
        ln++;
        int ms = 0, me = 0, m = matches(line, len, 0, &ms, &me);
        if (o_v) m = !m;
        if (m) {
            count++; rc_found = 1;
            if (o_q) { for (int k = 0; k < bsz; k++) free(before[k]); free(before); free(bln); free(line); return 1; }
            if (o_l || o_L) break;
            if (!o_c) {
                if (nb) { for (int k = 0; k < nb; k++) { int idx = (bhead - nb + k + bsz) % bsz; emit(name, bln[idx], '-', before[idx], (int)strlen(before[idx])); } nb = 0; }
                if (o_o && !o_v) {
                    int from = ms;
                    group(ln);
                    for (;;) { if (multi && !o_h) { put_name(name); put_sep(':'); } if (o_n) { put_ln(ln); put_sep(':'); } col(c_mt, line + from, me - from); oputc('\n');
                        int s2, e2; if (me >= len || !matches(line, len, me, &s2, &e2)) break; from = s2; me = e2; if (me == from) break; }
                } else emit(name, ln, ':', line, len);
                after = ctx_a;
            }
        } else if (!o_c) {
            if (after > 0) { emit(name, ln, '-', line, len); after--; }
            else if (ctx_b) { int idx = bhead; if (before[idx]) free(before[idx]); if (!(before[idx] = strdup(line))) { dprintf(2, "grep: out of memory\n"); _zexit(2); } bln[idx] = ln; bhead = (bhead + 1) % bsz; if (nb < ctx_b) nb++; }
        }
    }
    if (o_c) { if (multi && !o_h) { put_name(name); put_sep(':'); } oprintf("%d\n", count); }
    if (o_l && count) { put_name(name); oputc('\n'); }
    if (o_L && !count) { put_name(name); oputc('\n'); }
    for (int k = 0; k < bsz; k++) free(before[k]);
    free(before); free(bln);
    free(line);
    return count != 0;
}

static void grep_path(const char *path, int top)
{
    struct ustat st;
    if (path[0] == '-' && !path[1] && top) { grep_fd(0, "(standard input)"); return; }     /* "-": standard input */
    if (sys_stat(path, &st) < 0) { if (!o_s) dprintf(2, "grep: %s: %s\n", path, zwhy("no such file or directory")); rc_err = 1; return; }
    if ((st.mode & S_IFMT) == S_IFDIR) {
        if (!o_r) { if (!o_s) dprintf(2, "grep: %s: is a directory\n", path); rc_err = 1; return; }
        char **names; int n = dir_list(path, &names);         /* heap, not stack: one level per directory */
        if (n < 0) { if (!o_s) dprintf(2, "grep: %s: %s\n", path, zwhy("cannot open")); rc_err = 1; return; }
        for (int i = 0; i < n; i++) {
            char *c = path_join(path, names[i]);
            if (c) grep_path(c, 0); else { if (!o_s) dprintf(2, "grep: %s/%s: %s\n", path, names[i], zwhy("cannot open")); rc_err = 1; }
            free(c);
        }
        dir_free(names, n);
        return;
    }
    if (!top && (st.mode & S_IFMT) == S_IFCHR) return;         /* met on the way (/dev/zero never ends): GNU grep's rule */
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0) { if (!o_s) dprintf(2, "grep: %s: %s\n", path, zwhy("cannot open")); rc_err = 1; return; }
    grep_fd(fd, path); sys_close(fd);
}

/* without -E a pattern whose ( and ) do not pair is taken as other greps' basic patterns take it: they are plain
 * characters (`grep "(crash"`, `grep "f("`) */
static void *lone_paren(const char *pat, int flags)
{
    char *e = malloc(2 * strlen(pat) + 1), *w = e; int cls = 0;
    if (!e) return 0;
    for (const char *p = pat; *p; p++) {
        if (*p == '\\' && p[1] && !cls) { *w++ = *p++; *w++ = *p; continue; }
        if (cls) { if (*p == ']' && p > pat + cls) cls = 0; }
        else if (*p == '[') cls = (int)(p - pat) + (p[1] == '^' ? 2 : 1);
        else if (*p == '(' || *p == ')') *w++ = '\\';
        *w++ = *p;
    }
    *w = 0;
    void *r = re_comp(e, flags);
    free(e);
    return r;
}

int main(int argc, char **argv)
{
    static const char USAGE[] = "usage: grep [-ivnclLoqhHrEFwxs] [-A n] [-B n] [-C n] [-e pattern] [--color[=when]] pattern [file...]\n";
    int i = 1, cmode = 2; const char *pat = 0;
    zopt(argc, argv, USAGE);
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) { i++; break; }
        if (argv[i][1] == '-') {
            if (!zcoloropt(argv[i], 2, &cmode)) zbadopt(argv[i], USAGE);
            continue;
        }
        if (!strcmp(argv[i], "-e") && i + 1 < argc) { pat = argv[++i]; continue; }
        if (argv[i][1] == 'A' || argv[i][1] == 'B' || argv[i][1] == 'C') {     /* -A2 or -A 2 */
            char opt = argv[i][1];
            const char *v = argv[i][2] ? argv[i] + 2 : (i + 1 < argc ? argv[++i] : "0");
            int k = atoi(v);
            if (opt == 'A' || opt == 'C') ctx_a = k;
            if (opt == 'B' || opt == 'C') ctx_b = k;
            ctx = 1;
            continue;
        }
        for (const char *p = argv[i] + 1; *p; p++) {
            switch (*p) {
            case 'i': o_i = 1; break; case 'v': o_v = 1; break; case 'n': o_n = 1; break; case 'c': o_c = 1; break;
            case 'l': o_l = 1; break; case 'L': o_L = 1; break; case 'o': o_o = 1; break; case 'q': o_q = 1; break;
            case 'h': o_h = 1; break; case 'H': o_H = 1; break; case 'r': case 'R': o_r = 1; break; case 'E': o_E = 1; break;
            case 'F': o_F = 1; break; case 'w': o_w = 1; break; case 'x': o_x = 1; break; case 's': o_s = 1; break;
            default: zbadch(*p, USAGE);
            }
        }
    }
    if (!pat) { if (i >= argc) zusage(USAGE); pat = argv[i++]; }
    if ((color = zcolor_on(cmode))) { zcolor(ZC_FNAME, c_fn); zcolor(ZC_LINENO, c_ln); zcolor(ZC_SEP, c_se); zcolor(ZC_MATCH, c_mt); }
    /* a pattern without any of . [ ] * + ? ( ) { } | ^ $ \ is a fixed string: compared as bytes, never through the
     * regular expression engine (which ran at every place of every line: `grep -c 'line 29'` did 18 KB/s on a stock
     * A1200 where cat reads 225, audit 2026-12-24 userland-12) */
    if (!o_F) { const char *q = pat; while (*q && !strchr(".[]*+?(){}|^$\\", *q)) q++; if (!*q) o_F = 1; }
    if (o_F) { fixed = pat; fixed_len = strlen(pat); }
    else { re = re_comp(pat, (o_i ? RE_ICASE : 0) | RE_LONGEST); if (!re && !o_E) re = lone_paren(pat, (o_i ? RE_ICASE : 0) | RE_LONGEST);
        if (!re) { dprintf(2, "grep: bad pattern %s\n", pat); return 2; } }
    int nfiles = argc - i;
    multi = nfiles > 1 || o_r || o_H;
    if (!nfiles) { if (o_r) grep_path(".", 1); else grep_fd(0, "(standard input)"); }
    else for (; i < argc; i++) grep_path(argv[i], 1);
    return rc_err && !(o_q && rc_found) ? 2 : rc_found ? 0 : 1;     /* as GNU grep: trouble is 2, unless -q found a match */
}
