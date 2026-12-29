/* SPDX-License-Identifier: GPL-2.0-only */
/* Markdown laid out for Zenith (mdr.h; DESIGN D71 5). */
#include "mdr.h"

/* a font of the page: the theme's, the mono one fixed width (zx_mono) */
static const struct dpyfont *FT(int f) { return f == ZF_MONO ? zx_mono() : &zt_font[f]; }
static int TW(int f, const char *s, int n) { return f == ZF_MONO ? zx_ftextw(zx_mono(), s, n) : zt_textw(f, s, n); }

enum { B_PARA, B_HEAD, B_CODE, B_ITEM, B_HR, B_TABLE, B_PIC, B_DEF };
struct md_blk {
    u8 kind, level, quote, task;        /* level: a heading's 1-6, an item's 0-7; task 0 none, 1 open, 2 done */
    short num;                          /* an ordered item's number (0: a bullet) */
    u32 off, len;                       /* its text in the pool (a table: rows "\n", cells "\x1f"; a definition: the
                                         * term, MD_DEFSEP, the text) */
    u8 ncol, align[16];                 /* a table's columns: 0 left, 1 centre, 2 right */
    short pic;                          /* a picture's index (-1 none) */
    int y;                              /* laid out: its top */
};
#define S_B 1
#define S_I 2
#define S_CODE 4
#define S_LINK 8
#define S_STRIKE 16
struct md_pc { int y; short x, w; u8 font, fg, bg, st; short link; u32 off; u16 n; };
struct md_rc { int y, h; short x, w; u8 kind, role; short arg; };   /* kind: 0 fill, 1 a check box (arg 0/1), 2 a picture */
#define NOMEM(d) ((d)->failed = 1)

/* ================================================================ growing arrays */
static int grow(void **p, int *cap, int n, u32 size)
{
    if (n < *cap) return 0;
    int nc = *cap ? *cap * 2 : 64;
    void *q = realloc(*p, (u32)nc * size);
    if (!q) return -1;
    *p = q;
    *cap = nc;
    return 0;
}
static u32 pool_add(struct md_doc *d, const char *s, u32 n)
{
    if (d->npool + n + 1 > d->cpool) {
        u32 nc = d->cpool ? d->cpool * 2 : 4096;
        while (nc < d->npool + n + 1) nc *= 2;
        char *q = realloc(d->pool, nc);
        if (!q) { NOMEM(d); return d->npool; }
        d->pool = q;
        d->cpool = nc;
    }
    memcpy(d->pool + d->npool, s, n);
    d->npool += n;
    d->pool[d->npool] = 0;
    return d->npool;
}
static struct md_blk *blk_new(struct md_doc *d, int kind, int quote)
{
    if (grow((void **)&d->b, &d->cb, d->nb, sizeof *d->b) < 0) { NOMEM(d); return 0; }
    struct md_blk *b = &d->b[d->nb++];
    memset(b, 0, sizeof *b);
    b->kind = (u8)kind;
    b->quote = (u8)quote;
    b->off = d->npool;
    b->pic = -1;
    return b;
}
static void blk_text(struct md_doc *d, struct md_blk *b, const char *s, u32 n)   /* (b the last block) */
{
    pool_add(d, s, n);
    b->len = d->npool - b->off;
}
static int add_link(struct md_doc *d, const char *s, u32 n)
{
    for (int i = 0; i < d->nlink; i++)
        if (strlen(d->link[i]) == n && !memcmp(d->link[i], s, n)) return i;
    if (d->nlink >= 2000 || !(d->nlink & 31)) {
        if (d->nlink >= 2000) return -1;
        char **q = realloc(d->link, (u32)(d->nlink + 32) * sizeof *q);
        if (!q) return -1;
        d->link = q;
    }
    char *c = malloc(n + 1);
    if (!c) return -1;
    memcpy(c, s, n);
    c[n] = 0;
    d->link[d->nlink] = c;
    return d->nlink++;
}

/* ================================================================ parsing: the blocks */
static int has_bar(const char *t, u32 n) { for (u32 i = 0; i < n; i++) if (t[i] == '|') return 1; return 0; }
static int is_hr(const char *t, u32 n)
{
    int k = 0;
    char c = 0;
    for (u32 i = 0; i < n; i++) {
        if (t[i] == ' ') continue;
        if (t[i] != '-' && t[i] != '*' && t[i] != '_') return 0;
        if (c && t[i] != c) return 0;
        c = t[i];
        k++;
    }
    return k >= 3;
}
static int all_of(const char *t, u32 n, char c)
{
    u32 k = 0;
    while (n && t[n - 1] == ' ') n--;
    for (u32 i = 0; i < n; i++) if (t[i] != c) return 0; else k++;
    return k >= 2;
}
static int delim_row(const char *t, u32 n, u8 *align, int *ncol)   /* |---|:--:|---: */
{
    int c = 0, dash = 0;
    u32 i = 0;
    while (i < n && t[i] == ' ') i++;
    if (i < n && t[i] == '|') i++;
    while (i < n) {
        int l = 0, r = 0, k = 0;
        while (i < n && t[i] == ' ') i++;
        if (i < n && t[i] == ':') { l = 1; i++; }
        while (i < n && t[i] == '-') { k++; i++; }
        if (i < n && t[i] == ':') { r = 1; i++; }
        while (i < n && t[i] == ' ') i++;
        if (!k) return 0;
        dash = 1;
        if (c < 16) align[c] = (u8)(l && r ? 1 : r ? 2 : 0);
        c++;
        if (i < n && t[i] == '|') i++;
        else if (i < n) return 0;
        while (i < n && t[i] == ' ') i++;
    }
    *ncol = c > 16 ? 16 : c;
    return dash;
}
static void table_row(struct md_doc *d, struct md_blk *b, const char *t, u32 n)
{
    u32 i = 0;
    while (i < n && t[i] == ' ') i++;
    if (i < n && t[i] == '|') i++;
    while (n && (t[n - 1] == ' ' || t[n - 1] == '|')) { if (t[n - 1] == '|' && n > 1 && t[n - 2] == '\\') break; n--; }
    int c = 0;
    while (i <= n && c < 16) {
        u32 s = i;
        while (i < n && !(t[i] == '|' && (i == 0 || t[i - 1] != '\\'))) i++;
        u32 e = i;
        while (s < e && t[s] == ' ') s++;
        while (e > s && t[e - 1] == ' ') e--;
        if (c) blk_text(d, b, "\x1f", 1);
        blk_text(d, b, t + s, e - s);
        c++;
        i++;
        if (i > n) break;
    }
    blk_text(d, b, "\n", 1);
}
static int pic_only(const char *t, u32 n, u32 *a0, u32 *an, u32 *s0, u32 *sn)   /* the text is one ![alt](src) */
{
    if (n < 5 || t[0] != '!' || t[1] != '[') return 0;
    u32 i = 2;
    while (i < n && t[i] != ']') i++;
    if (i + 1 >= n || t[i + 1] != '(' || t[n - 1] != ')') return 0;
    *a0 = 2; *an = i - 2;
    *s0 = i + 2; *sn = n - 1 - (i + 2);
    for (u32 k = *s0; k < *s0 + *sn; k++) if (t[k] == ' ') { *sn = k - *s0; break; }   /* (a title after it) */
    return 1;
}
struct md_doc *md_parse(const char *text, u32 len, const char *dir)
{
    struct md_doc *d = calloc(1, sizeof *d);
    if (!d) return 0;
    snprintf(d->dir, sizeof d->dir, "%s", dir ? dir : ".");
    d->fpc = -1;
    d->hl = d->hlpc = -1;
    pool_add(d, "", 0);
    struct md_blk *open = 0;            /* a paragraph or item taking more lines */
    struct md_blk *code = 0;            /* a code block taking more lines */
    char fence = 0;
    int fence_n = 0;
    u32 pos = 0;
    while (pos < len && !d->failed) {
        u32 e = pos;
        while (e < len && text[e] != '\n') e++;
        const char *L = text + pos;
        u32 n = e - pos;
        u32 next = e < len ? e + 1 : e;
        if (n && L[n - 1] == '\r') n--;
        /* the quote's depth */
        int q = 0;
        u32 i = 0;
        for (;;) {
            u32 k = i;
            while (k < n && k - i < 3 && L[k] == ' ') k++;
            if (k < n && L[k] == '>') { if (q < 32) q++; i = k + 1; if (i < n && L[i] == ' ') i++; } else break;     /* (32 deep: more draws as 32; it was a byte that wrapped) */
        }
        if (fence) {                    /* inside ``` code */
            u32 k = i;
            while (k < n && L[k] == ' ') k++;
            int f = 0;
            while (k + (u32)f < n && L[k + (u32)f] == fence) f++;
            if (f >= fence_n) { fence = 0; code = 0; }
            else if (code) { if (code->len) blk_text(d, code, "\n", 1); blk_text(d, code, L + i, n - i); }
            pos = next;
            continue;
        }
        const char *t = L + i;
        u32 tn = n - i;
        int ind = 0;
        while ((u32)ind < tn && (t[ind] == ' ' || t[ind] == '\t')) ind += 1;
        int indw = 0;
        for (int k = 0; k < ind; k++) indw += t[k] == '\t' ? 4 - indw % 4 : 1;
        const char *s = t + ind;
        u32 sn = tn - (u32)ind;
        if (!sn) {                      /* a blank line */
            open = 0;
            if (code && !fence) { pos = next; blk_text(d, code, "\n", 1); continue; }
            pos = next;
            continue;
        }
        if (code && !fence && indw < 4) {   /* an indented code block ends (its trailing blank lines dropped) */
            while (code->len && d->pool[code->off + code->len - 1] == '\n') code->len--;
            code = 0;
        }
        if (sn >= 3 && (s[0] == '`' || s[0] == '~') && s[1] == s[0] && s[2] == s[0]) {
            fence = s[0];
            fence_n = 0;
            while ((u32)fence_n < sn && s[fence_n] == fence) fence_n++;
            open = 0;
            code = blk_new(d, B_CODE, q);
            pos = next;
            continue;
        }
        if (indw >= 4 && !open && !code) {
            code = blk_new(d, B_CODE, q);
            u32 skip = 0;
            for (int w = 0; skip < tn && w < 4; skip++) w += t[skip] == '\t' ? 4 : 1;
            if (code) blk_text(d, code, t + skip, tn - skip);
            pos = next;
            continue;
        }
        if (code && !fence) {           /* (indented: more of it) */
            u32 skip = 0;
            for (int w = 0; skip < tn && w < 4; skip++) w += t[skip] == '\t' ? 4 : 1;
            blk_text(d, code, "\n", 1);
            blk_text(d, code, t + skip, tn - skip);
            pos = next;
            continue;
        }
        if (s[0] == MD_DEF) {           /* a definition (the manual pages') */
            open = blk_new(d, B_DEF, q);
            if (open) { open->level = (u8)(indw / 4 > 7 ? 7 : indw / 4); blk_text(d, open, s + 1, sn - 1); }
            pos = next;
            continue;
        }
        if (s[0] == '#') {
            int h = 0;
            while ((u32)h < sn && s[h] == '#') h++;
            if (h <= 6 && ((u32)h == sn || s[h] == ' ')) {
                u32 a = (u32)h, b = sn;
                while (a < b && s[a] == ' ') a++;
                while (b > a && (s[b - 1] == '#' || s[b - 1] == ' ')) b--;
                struct md_blk *x = blk_new(d, B_HEAD, q);
                if (x) { x->level = (u8)h; blk_text(d, x, s + a, b - a); }
                open = 0;
                pos = next;
                continue;
            }
        }
        if (open && open->kind == B_PARA && (all_of(s, sn, '=') || all_of(s, sn, '-'))) {   /* setext */
            open->kind = B_HEAD;
            open->level = s[0] == '=' ? 1 : 2;
            open = 0;
            pos = next;
            continue;
        }
        if (is_hr(s, sn)) {
            blk_new(d, B_HR, q);
            open = 0;
            pos = next;
            continue;
        }
        /* a list item */
        u32 m = 0;
        int num = 0, item = 0;
        if ((s[0] == '-' || s[0] == '*' || s[0] == '+') && sn >= 2 && s[1] == ' ') { item = 1; m = 2; }
        else {
            while (m < sn && m < 9 && s[m] >= '0' && s[m] <= '9') num = num * 10 + (s[m++] - '0');
            if (m && m + 1 < sn && (s[m] == '.' || s[m] == ')') && s[m + 1] == ' ') { item = 2; m += 2; }
            else num = 0;
        }
        if (item) {
            struct md_blk *x = blk_new(d, B_ITEM, q);
            if (x) {
                x->level = (u8)(indw / 2 > 7 ? 7 : indw / 2);
                x->num = (short)(item == 2 ? (num ? num : 1) : 0);
                while (m < sn && s[m] == ' ') m++;
                if (m + 3 <= sn && s[m] == '[' && (s[m + 1] == ' ' || s[m + 1] == 'x' || s[m + 1] == 'X') && s[m + 2] == ']') {
                    x->task = s[m + 1] == ' ' ? 1 : 2;
                    m += 3;
                    while (m < sn && s[m] == ' ') m++;
                }
                blk_text(d, x, s + m, sn - m);
            }
            open = x;
            pos = next;
            continue;
        }
        /* a table: this line and a row of dashes under it */
        if (has_bar(s, sn) && next < len) {
            u32 e2 = next;
            while (e2 < len && text[e2] != '\n') e2++;
            u8 al[16];
            int nc = 0;
            const char *L2 = text + next;
            u32 n2 = e2 - next;
            if (n2 && L2[n2 - 1] == '\r') n2--;
            u32 i2 = 0;
            for (int qq = 0; qq < q && i2 < n2; qq++) { while (i2 < n2 && L2[i2] == ' ') i2++; if (i2 < n2 && L2[i2] == '>') i2++; if (i2 < n2 && L2[i2] == ' ') i2++; }
            if (delim_row(L2 + i2, n2 - i2, al, &nc)) {
                struct md_blk *x = blk_new(d, B_TABLE, q);
                if (x) {
                    x->ncol = (u8)nc;
                    memcpy(x->align, al, 16);
                    table_row(d, x, s, sn);
                    pos = e2 < len ? e2 + 1 : e2;
                    while (pos < len && !d->failed) {   /* the rows, to a line without a bar */
                        u32 e3 = pos;
                        while (e3 < len && text[e3] != '\n') e3++;
                        const char *L3 = text + pos;
                        u32 n3 = e3 - pos, i3 = 0;
                        if (n3 && L3[n3 - 1] == '\r') n3--;
                        for (int qq = 0; qq < q && i3 < n3; qq++) { while (i3 < n3 && L3[i3] == ' ') i3++; if (i3 < n3 && L3[i3] == '>') i3++; if (i3 < n3 && L3[i3] == ' ') i3++; }
                        if (!has_bar(L3 + i3, n3 - i3)) break;
                        table_row(d, x, L3 + i3, n3 - i3);
                        pos = e3 < len ? e3 + 1 : e3;
                    }
                }
                open = 0;
                continue;
            }
        }
        /* a paragraph, or more of the one (or the item) before */
        if (open && open->quote == q && d->nb && open == &d->b[d->nb - 1]) {
            if (n >= 2 && L[n - 1] == ' ' && L[n - 2] == ' ') blk_text(d, open, " ", 1);
            blk_text(d, open, " ", 1);
            blk_text(d, open, s, sn);
        } else {
            open = blk_new(d, B_PARA, q);
            if (open) blk_text(d, open, s, sn);
        }
        pos = next;
    }
    d->parsed = d->npool;
    /* pictures alone in their paragraph */
    for (int k = 0; k < d->nb; k++) {
        struct md_blk *b = &d->b[k];
        u32 a0, an, s0, sn;
        if (b->kind != B_PARA || !pic_only(d->pool + b->off, b->len, &a0, &an, &s0, &sn) || d->npic >= 8) continue;
        const char *src = d->pool + b->off + s0;
        if (sn >= 4 && (!memcmp(src, "http", 4) || !memcmp(src, "ftp:", 4))) continue;
        if (sn + strlen(d->dir) + 2 > ZPATH_MAX) continue;     /* (a path too long: the paragraph stays as text) */
        struct md_pic *p = &d->pic[d->npic];
        memset(p, 0, sizeof *p);
        p->L.fd = p->L.pid = -1;
        if (src[0] == '/') snprintf(p->path, sizeof p->path, "%.*s", (int)sn, src);
        else snprintf(p->path, sizeof p->path, "%s/%.*s", d->dir, (int)sn, src);
        b->kind = B_PIC;
        b->pic = (short)d->npic++;
        b->off += a0;                   /* its text: the alt */
        b->len = an;
    }
    return d;
}

/* ================================================================ inline runs */
struct run { u32 off; u16 n; u8 st; short link; };
#define NRUN 768
static struct run runs[NRUN];
static int nrun;
static void run_add(u32 off, u32 n, int st, int link)
{
    if (!n) return;
    if (nrun && runs[nrun - 1].st == st && runs[nrun - 1].link == link && runs[nrun - 1].off + runs[nrun - 1].n == off &&
        runs[nrun - 1].n + n < 60000) { runs[nrun - 1].n = (u16)(runs[nrun - 1].n + n); return; }
    if (nrun >= NRUN) {                 /* no room for another look: the rest in the last one's, its marks shown, but no text lost */
        if (off < runs[nrun - 1].off) return;       /* (a note's own text: its place in the pool is another) */
        u32 all = off + n - runs[nrun - 1].off;
        runs[nrun - 1].n = (u16)(all > 60000 ? 60000 : all);
        return;
    }
    runs[nrun++] = (struct run){ off, (u16)(n > 60000 ? 60000 : n), (u8)st, (short)link };
}
static int punct(char c) { return c && strchr("\\`*_{}[]()#+-.!|~<>\"'", c) != 0; }
static void inline_runs(struct md_doc *d, u32 off, u32 len, int st0)
{
    const char *t = d->pool;
    u32 i = off, end = off + len, s = off;
    int st = st0;
#define FLUSH(at) do { run_add(s, (at) - s, st, -1); } while (0)
    while (i < end) {
        char c = t[i];
        if (c == '\\' && i + 1 < end && punct(t[i + 1])) { FLUSH(i); s = i + 1; i += 2; continue; }
        if (c == '`') {
            u32 k = i + 1;
            while (k < end && t[k] != '`') k++;
            if (k < end) { FLUSH(i); run_add(i + 1, k - i - 1, st | S_CODE, -1); i = k + 1; s = i; continue; }
        }
        if ((c == '*' || c == '_') && i + 1 < end && t[i + 1] == c) {
            FLUSH(i); st ^= S_B; i += 2; s = i; continue;
        }
        if (c == '*' || (c == '_' && (i == off || t[i - 1] == ' ' || (st & S_I)) &&
                         (!(st & S_I) || i + 1 >= end || t[i + 1] == ' ' || punct(t[i + 1])))) {
            if (!(st & S_I) && (i + 1 >= end || t[i + 1] == ' ')) { i++; continue; }   /* (a lone star: text) */
            FLUSH(i); st ^= S_I; i++; s = i; continue;
        }
        if (c == '~' && i + 1 < end && t[i + 1] == '~') { FLUSH(i); st ^= S_STRIKE; i += 2; s = i; continue; }
        if ((c == '[' || (c == '!' && i + 1 < end && t[i + 1] == '[')) ) {
            u32 a = i + (c == '!' ? 2 : 1), k = a;
            int depth = 1;
            while (k < end && depth) { if (t[k] == '[') depth++; else if (t[k] == ']') depth--; if (depth) k++; }
            if (k + 1 < end && t[k + 1] == '(') {
                u32 u = k + 2, ue = u;
                while (ue < end && t[ue] != ')') ue++;
                if (ue < end) {
                    u32 un = ue - u;
                    for (u32 z = u; z < ue; z++) if (t[z] == ' ') { un = z - u; break; }
                    FLUSH(i);
                    int l = add_link(d, t + u, un);
                    if (c == '!') {     /* a picture in the text: its alt, as a link to it */
                        run_add(a, k - a ? k - a : 0, st | S_LINK | S_I, l);
                        if (k == a) run_add(u, un, st | S_LINK | S_I, l);
                    } else
                        run_add(a, k - a, st | S_LINK, l);
                    i = ue + 1;
                    s = i;
                    continue;
                }
            }
        }
        if (c == '<' && i + 8 < end && (!memcmp(t + i + 1, "http", 4) || !memcmp(t + i + 1, "mailto:", 7))) {
            u32 k = i + 1;
            while (k < end && t[k] != '>' && t[k] != ' ') k++;
            if (k < end && t[k] == '>') {
                FLUSH(i);
                int l = add_link(d, t + i + 1, k - i - 1);
                run_add(i + 1, k - i - 1, st | S_LINK, l);
                i = k + 1;
                s = i;
                continue;
            }
        }
        if ((c == 'h' && (i == off || t[i - 1] == ' ' || t[i - 1] == '(')) && i + 8 < end &&
            (!memcmp(t + i, "http://", 7) || !memcmp(t + i, "https://", 8))) {
            u32 k = i;
            while (k < end && t[k] != ' ' && t[k] != ')') k++;
            while (k > i && (t[k - 1] == '.' || t[k - 1] == ',')) k--;
            FLUSH(i);
            int l = add_link(d, t + i, k - i);
            run_add(i, k - i, st | S_LINK, l);
            i = k;
            s = i;
            continue;
        }
        i++;
    }
    FLUSH(end);
#undef FLUSH
}

/* ================================================================ layout */
static struct md_doc *D;
static int lx0, lmax;                   /* the line's left edge and right edge */
static int cx, cy, lh, lbase;            /* the pen; the line's height and baseline so far */
static int line_first;                   /* the line's first piece */
static int pending_space;
static void piece(int x, int w, int font, int fg, int bg, int st, int link, u32 off, u32 n)
{
    if (grow((void **)&D->p, &D->cp, D->np, sizeof *D->p) < 0) { NOMEM(D); return; }
    D->p[D->np++] = (struct md_pc){ cy, (short)x, (short)w, (u8)font, (u8)fg, (u8)bg, (u8)st, (short)link, off, (u16)n };
    if (FT(font)->height > lh) lh = FT(font)->height;
    if (FT(font)->baseline > lbase) lbase = FT(font)->baseline;
}
static void rect(int x, int y, int w, int h, int kind, int role, int arg)
{
    if (grow((void **)&D->r, &D->cr, D->nr, sizeof *D->r) < 0) { NOMEM(D); return; }
    D->r[D->nr++] = (struct md_rc){ y, h, (short)x, (short)w, (u8)kind, (u8)role, (short)arg };
}
static void line_end(int extra)
{
    if (!lh) lh = FT(ZF_UI)->height;
    for (int i = line_first; i < D->np; i++)      /* every piece on one baseline */
        D->p[i].y = cy + lbase - zt_font[D->p[i].font].baseline;
    cy += lh + extra;
    cx = lx0;
    lh = lbase = 0;
    line_first = D->np;
    pending_space = 0;
}
static int font_of(int st, int head)
{
    if (st & S_CODE) return ZF_MONO;
    if (head) return head <= 2 ? ZF_HEAD : ZF_BOLD;
    return st & S_B ? ZF_BOLD : ZF_UI;
}
/* the runs flowed between lx0 and lmax from cx, cy, words wrapped; fg/bg the colour roles */
static void flow(int head, int fg, int bg, int lspace)
{
    const char *t = D->pool;
    for (int r = 0; r < nrun && !D->failed; r++) {
        struct run *R = &runs[r];
        int font = font_of(R->st, head), col = R->st & S_LINK ? ZC_ACCENT : R->st & S_I ? ZC_DIM : fg;
        int spw = FT(font)->adv[' '] ? FT(font)->adv[' '] : 4;
        u32 i = R->off, end = R->off + R->n;
        while (i < end) {
            if (t[i] == ' ') { pending_space = 1; i++; continue; }
            u32 w0 = i;                 /* a word (to a space or the run's end) */
            while (i < end && t[i] != ' ') i++;
            int ww = TW(font, t + w0, (int)(i - w0)), sp = pending_space && cx > lx0 ? spw : 0;
            if (cx + sp + ww > lmax && cx > lx0) { line_end(lspace); sp = 0; }
            while (ww > lmax - lx0 && i - w0 > 1) {     /* longer than a line: cut it */
                u32 k = (u32)zx_fit(font, t + w0, (int)(i - w0), lmax - cx);
                if (!k) { if (cx > lx0) { line_end(lspace); continue; } k = 1; }
                piece(cx, TW(font, t + w0, (int)k), font, col, bg, R->st, R->link, w0, k);
                line_end(lspace);
                w0 += k;
                ww = TW(font, t + w0, (int)(i - w0));
            }
            struct md_pc *last = D->np > line_first ? &D->p[D->np - 1] : 0;
            if (last && last->font == font && last->st == R->st && last->link == R->link && last->fg == col &&
                last->off + last->n + (sp ? 1 : 0) == w0 && last->n + (i - w0) + 1 < 60000) {
                last->n = (u16)(w0 + (i - w0) - last->off);     /* the word joins the piece before (the space too) */
                last->w = (short)(cx + sp + ww - last->x);
            } else
                piece(cx + sp, ww, font, col, bg, R->st, R->link, w0, i - w0);
            cx += sp + ww;
            pending_space = 0;
        }
    }
}
static void text_block(u32 off, u32 len, int head, int fg, int bg, int lspace)
{
    nrun = 0;
    inline_runs(D, off, len, 0);
    flow(head, fg, bg, lspace);
    if (D->np > line_first || cx > lx0) line_end(0);
}
static int cell_lines_h;
static void table_layout(struct md_blk *b, int x0, int w)
{
    int nc = b->ncol ? b->ncol : 1, pad = 2 * U;
    int nat[16] = { 0 }, minw[16] = { 0 };
    const char *t = D->pool;
    /* the columns' natural widths (the widest cell) */
    for (u32 i = b->off, end = b->off + b->len, row = 0; i < end; row++) {
        int c = 0;
        while (i < end && t[i] != '\n') {
            u32 s = i;
            while (i < end && t[i] != '\x1f' && t[i] != '\n') i++;
            int cw = TW(row ? ZF_UI : ZF_BOLD, t + s, (int)(i - s)) + 2 * pad;
            if (c < 16 && cw > nat[c]) nat[c] = cw;
            if (c < 16 && minw[c] < 12 * U) minw[c] = 12 * U;
            c++;
            if (i < end && t[i] == '\x1f') i++;
        }
        if (i < end) i++;
    }
    int sum = 0;
    for (int c = 0; c < nc; c++) sum += nat[c];
    if (sum > w) for (int c = 0; c < nc; c++) { nat[c] = (int)((long)nat[c] * w / sum); if (nat[c] < minw[c]) nat[c] = minw[c]; }
    sum = 0;
    for (int c = 0; c < nc; c++) sum += nat[c];
    int y0 = cy, row = 0;
    for (u32 i = b->off, end = b->off + b->len; i < end; row++) {
        int rowy = cy, rowh = 0, x = x0;
        if (row == 0) rect(x0, cy, sum, 1, 0, ZC_BORDER, 0);
        for (int c = 0; c < nc; c++) {
            u32 s = i;
            while (i < end && t[i] != '\x1f' && t[i] != '\n') i++;
            int cw = c < 16 ? nat[c] : 20 * U;
            lx0 = x + pad; lmax = x + cw - pad; cx = lx0; cy = rowy + pad / 2 + 1;
            lh = lbase = 0; line_first = D->np; pending_space = 0;
            nrun = 0;
            inline_runs(D, s, i - s, row == 0 ? S_B : 0);
            int p0 = D->np;
            flow(0, ZC_FIELD_TEXT, row == 0 ? ZC_GROUP : ZC_FIELD, 0);
            if (D->np > line_first || cx > lx0) line_end(0);
            int al = c < 16 ? b->align[c] : 0;
            if (al) {                   /* centred or right: the cell's one-line pieces moved */
                int right = 0;
                for (int k = p0; k < D->np; k++) if (D->p[k].x + D->p[k].w > right) right = D->p[k].x + D->p[k].w;
                int sh = (lmax - right) / (al == 1 ? 2 : 1);
                if (sh > 0 && D->np - p0 <= 3) for (int k = p0; k < D->np; k++) D->p[k].x = (short)(D->p[k].x + sh);
            }
            if (cy - rowy > rowh) rowh = cy - rowy;
            x += cw;
            if (i < end && t[i] == '\x1f') i++;
            else for (int z = c + 1; z < nc; z++) x += z < 16 ? nat[z] : 0, c = nc;
        }
        while (i < end && t[i] != '\n') i++;
        if (i < end) i++;
        rowh += pad / 2 + 1;
        if (row == 0)                   /* the header's background (rectangles are drawn before the text) */
            rect(x0, rowy + 1, sum, rowh - 1, 0, ZC_GROUP, 0);
        rect(x0, rowy + rowh, sum, 1, 0, ZC_BORDER, 0);
        cy = rowy + rowh + 1;
    }
    rect(x0, y0, 1, cy - y0, 0, ZC_BORDER, 0);
    int x = x0;
    for (int c = 0; c < nc; c++) { x += c < 16 ? nat[c] : 0; rect(x - 1, y0, 1, cy - y0, 0, ZC_BORDER, 0); }
    cell_lines_h = cy - y0;
}
int md_layout(struct md_doc *d, int width)
{
    D = d;
    d->npool = d->parsed;               /* (the list numbers and notes of the last layout dropped) */
    d->np = d->nr = 0;
    d->fpc = -1;
    d->hlpc = -1;                       /* (the chosen link stays, its piece is found again) */
    d->width = width;
    int gap = 2 * U;                    /* (D108: between blocks, 12 -> 8 at 14 lines) */
    cy = 2 * U;
    lh = lbase = 0;
    line_first = 0;
    for (int k = 0; k < d->nb && !d->failed; k++) {
        struct md_blk *b = &d->b[k];
        int qx = b->quote * 5 * U, fg = b->quote ? ZC_DIM : ZC_FIELD_TEXT, y0;
        if (qx > width / 2) qx = width / 2;     /* (quotes deeper than the window is wide: half of it stays for the text) */
        lx0 = qx;
        lmax = width - (b->quote ? 2 * U : 0);
        cx = lx0;
        line_first = d->np;
        pending_space = 0;
        b->y = cy;
        y0 = cy;
        switch (b->kind) {
        case B_HEAD:
            if (k) cy += b->level <= 2 ? 3 * U : 2 * U;
            b->y = cy;
            text_block(b->off, b->len, b->level, ZC_FIELD_TEXT, ZC_FIELD, U);
            if (b->level <= 2) { cy += U; rect(qx, cy, lmax - qx, 1, 0, ZC_BORDER, 0); cy += 1; }
            cy += 2 * U;
            break;
        case B_PARA:
            text_block(b->off, b->len, 0, fg, ZC_FIELD, U / 2);
            cy += gap;
            break;
        case B_ITEM: {
            int ind = qx + (b->level + 1) * 6 * U, bx = ind - 4 * U;
            lx0 = cx = ind;
            int bh = FT(ZF_UI)->height;
            if (b->task) {
                int s = bh - 2 > 4 * U ? 4 * U : bh - 2;
                rect(bx - U, cy + (bh - s) / 2, s, s, 1, 0, b->task == 2);
            } else if (b->num) {
                char nb[8];
                int nn = snprintf(nb, sizeof nb, "%d.", b->num);
                u32 o = pool_add(d, nb, (u32)nn) - (u32)nn;    /* (the number's text kept in the pool) */
                int nw = TW(ZF_UI, nb, nn);
                piece(ind - U - nw, nw, ZF_UI, ZC_DIM, ZC_FIELD, 0, -1, o, (u32)nn);
            } else {
                int s = U + 2;
                rect(bx, cy + FT(ZF_UI)->baseline - FT(ZF_UI)->baseline / 2 - s / 2, s, s, 0,
                     b->level ? ZC_DIM : ZC_FIELD_TEXT, 0);
            }
            text_block(b->off, b->len, 0, b->task == 2 ? ZC_DIM : fg, ZC_FIELD, U / 2);
            int nextitem = k + 1 < d->nb && d->b[k + 1].kind == B_ITEM;
            cy += nextitem ? U : gap;
            break;
        }
        case B_DEF: {                   /* TERM, its text beside it (or under it when the term is long) */
            const char *t = d->pool + b->off;
            u32 sep = 0;
            while (sep < b->len && t[sep] != MD_DEFSEP) sep++;
            int ind = qx + b->level * 6 * U, col = ind + 30 * U;
            if (col > width / 2) col = ind + width / 4;
            int tw = TW(ZF_MONO, t, (int)sep);
            lx0 = cx = ind;
            piece(ind, tw, ZF_MONO, ZC_FIELD_TEXT, ZC_FIELD, S_CODE, -1, b->off, sep);
            if (ind + tw + 2 * U > col) line_end(0);
            lx0 = cx = col;
            if (sep < b->len) {
                nrun = 0;
                inline_runs(d, b->off + sep + 1, b->len - sep - 1, 0);
                flow(0, fg, ZC_FIELD, U / 2);
            }
            if (d->np > line_first || cx > lx0) line_end(0);
            cy += U + U / 2;
            break;
        }
        case B_CODE: {
            int pad = 2 * U, top = cy;
            rect(qx, cy, width - qx, 0, 0, ZC_GROUP, 0);     /* (its height set below) */
            int ri = d->nr - 1;
            cy += pad;
            const char *t = d->pool;
            int lh0 = FT(ZF_MONO)->height, cw = FT(ZF_MONO)->adv['m'] ? FT(ZF_MONO)->adv['m'] : 8;
            for (u32 i = b->off, end = b->off + b->len; i <= end && !d->failed;) {
                u32 s = i;
                while (i < end && t[i] != '\n') i++;
                int x = qx + pad;
                for (u32 a = s; a < i;) {   /* tabs to every fourth column */
                    u32 z = a;
                    while (z < i && t[z] != '\t') z++;
                    if (z > a) {
                        int ww = TW(ZF_MONO, t + a, (int)(z - a));
                        if (grow((void **)&d->p, &d->cp, d->np, sizeof *d->p) < 0) { NOMEM(d); break; }
                        d->p[d->np++] = (struct md_pc){ cy, (short)x, (short)ww, ZF_MONO, ZC_FIELD_TEXT, ZC_GROUP, S_CODE, -1, a, (u16)(z - a > 60000 ? 60000 : z - a) };
                        x += ww;
                    }
                    if (z < i) { int col = (x - qx - pad) / cw; x = qx + pad + (col / 4 + 1) * 4 * cw; z++; }
                    a = z;
                }
                cy += lh0;
                if (i >= end) break;
                i++;
            }
            cy += pad;
            d->r[ri].h = cy - top;
            cy += gap;
            break;
        }
        case B_HR:
            cy += U;
            rect(qx, cy, width - qx, 1, 0, ZC_BORDER, 0);
            cy += 1 + 2 * U;
            break;
        case B_TABLE:
            table_layout(b, qx, width - qx);
            cy += gap;
            break;
        case B_PIC: {
            struct md_pic *p = &d->pic[b->pic];
            if (p->w > 0 && p->h > 0) {
                rect(qx, cy, p->w, p->h, 2, 0, b->pic);
                cy += p->h;
            } else {                    /* (not decoded yet, or failed: its alt and why) */
                nrun = 0;
                char m[80];
                int mn = snprintf(m, sizeof m, p->state == 3 ? " (not shown: %s)" : " (loading)", p->L.why[0] ? p->L.why : "?");
                u32 o = pool_add(d, m, (u32)mn) - (u32)mn;
                run_add(b->off, b->len, S_I, -1);
                run_add(o, (u32)mn, S_I, -1);
                flow(0, ZC_DIM, ZC_FIELD, 0);
                if (d->np > line_first || cx > lx0) line_end(0);
            }
            cy += gap;
            break;
        }
        }
        if (b->quote) rect((b->quote - 1) * 5 * U, y0, U, cy - y0 - (b->kind == B_PARA ? gap : 0), 0, ZC_ACCENT, 0);
    }
    d->height = cy + 2 * U;
    return d->height;
}

/* ================================================================ drawing */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int match_at(const char *s, u32 n, const char *w, u32 from)  /* -> the byte of a match from "from", -1 */
{
    u32 wn = (u32)strlen(w);
    if (!wn || wn > n) return -1;
    for (u32 i = from; i + wn <= n; i++) {
        u32 k = 0;
        while (k < wn && lower((u8)s[i + k]) == lower((u8)w[k])) k++;
        if (k == wn) return (int)i;
    }
    return -1;
}
void md_draw(struct md_doc *d, int win, int x0, int y0, int w, int h, int sy, unsigned bg)
{
    dpy_clip(win, x0 - 2 * U, y0, w + 4 * U, h);
    zt_fill(win, x0 - 2 * U, y0, w + 4 * U, h, bg);
    for (int i = 0; i < d->nr; i++) {
        struct md_rc *r = &d->r[i];
        if (r->y + r->h < sy || r->y >= sy + h) continue;
        int ry = y0 + r->y - sy;
        if (r->kind == 0) zt_fill(win, x0 + r->x, ry, r->w, r->h, C(r->role));
        else if (r->kind == 1) zt_part(win, r->arg ? ZP_CHECK1 : ZP_CHECK0, x0 + r->x, ry, r->w, r->h);
        else {
            struct md_pic *p = &d->pic[r->arg];
            for (int t = 0; t < p->ntiles; t++)
                if (p->tiles[t] > 0) {
                    int th = t * p->th + p->th > p->h ? p->h - t * p->th : p->th;
                    dpy_rimage(win, p->tiles[t], 0, 0, p->w, th, x0 + r->x, ry + t * p->th, 255);
                }
        }
    }
    /* the pieces in view (they rise in y: a halving search for the first) */
    int lo = 0, hi = d->np;
    while (lo < hi) { int m = (lo + hi) / 2; if (d->p[m].y + 64 < sy) lo = m + 1; else hi = m; }
    for (int i = lo; i < d->np; i++) {
        struct md_pc *p = &d->p[i];
        if (p->y >= sy + h) break;
        int fh = FT(p->font)->height;
        if (p->y + fh < sy) continue;
        int px = x0 + p->x, py = y0 + p->y - sy;
        const char *s = d->pool + p->off;
        unsigned pb = C(p->bg) == C(ZC_FIELD) ? bg : C(p->bg);
        int hl = 0;
        if (d->find[0]) {               /* the matches marked under the text */
            int m = -1;
            while ((m = match_at(s, p->n, d->find, (u32)(m + 1))) >= 0) {
                int mx = TW(p->font, s, m), mw = TW(p->font, s + m, (int)strlen(d->find));
                zt_fill(win, px + mx, py, mw, fh, i == d->fpc && m == d->foff ? C(ZC_ACCENT) : C(ZC_SELECT));
                hl = 1;
            }
        }
        if (p->link >= 0 && p->link == d->hl) {     /* the link chosen by the keyboard */
            zt_fill(win, px - 1, py, p->w + 2, fh, C(ZC_SELECT));
            hl = 1;
        }
        unsigned fg = C(p->fg);
        if (p->font == ZF_MONO) zx_ftext(win, zx_mono(), px, py, fg, hl ? -1 : (int)pb, s, p->n);
        else zt_text(win, p->font, px, py, fg, hl ? -1 : (int)pb, s, p->n);
        if (p->st & S_LINK) zt_fill(win, px, py + FT(p->font)->baseline + 1, p->w, 1, zx_mix(pb, fg, 160));
        if (p->st & S_STRIKE) zt_fill(win, px, py + fh / 2, p->w, 1, fg);
    }
    dpy_clip(win, 0, 0, 0, 0);
}
int md_link_at(struct md_doc *d, int x, int y)
{
    for (int i = 0; i < d->np; i++) {
        struct md_pc *p = &d->p[i];
        if (p->y > y) break;
        if (p->link >= 0 && x >= p->x && x < p->x + p->w && y >= p->y && y < p->y + FT(p->font)->height)
            return p->link;
    }
    return -1;
}
const char *md_link(struct md_doc *d, int i) { return i >= 0 && i < d->nlink ? d->link[i] : 0; }
int md_anchor(struct md_doc *d, const char *name)
{
    for (int k = 0; k < d->nb; k++) {
        struct md_blk *b = &d->b[k];
        if (b->kind != B_HEAD) continue;
        char slug[96];
        int n = 0;
        for (u32 i = 0; i < b->len && n < 95; i++) {     /* GitHub's way: lower case, spaces to -, the rest dropped */
            char c = d->pool[b->off + i];
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') slug[n++] = c;
            else if (c >= 'A' && c <= 'Z') slug[n++] = (char)(c + 32);
            else if (c == ' ') slug[n++] = '-';
            else if ((u8)c >= 0x80) slug[n++] = c;
        }
        slug[n] = 0;
        if (!strcmp(slug, name)) return b->y;
    }
    return -1;
}
int md_matches(struct md_doc *d)
{
    int n = 0;
    if (!d->find[0]) return 0;
    for (int i = 0; i < d->np; i++) if (match_at(d->pool + d->p[i].off, d->p[i].n, d->find, 0) >= 0) n++;
    return n;
}
int md_find_next(struct md_doc *d, int dir)
{
    if (!d->find[0] || !d->np) return -1;
    int i = d->fpc < 0 ? (dir > 0 ? 0 : d->np - 1) : d->fpc, off = d->fpc < 0 ? (dir > 0 ? -1 : 1 << 30) : d->foff;
    for (int k = 0; k <= d->np; k++) {
        struct md_pc *p = &d->p[i];
        const char *s = d->pool + p->off;
        if (dir > 0) {
            int m = match_at(s, p->n, d->find, (u32)(off + 1));
            if (m >= 0) { d->fpc = i; d->foff = m; return p->y; }
            i = (i + 1) % d->np;
            off = -1;
        } else {
            int best = -1, m = -1;
            while ((m = match_at(s, p->n, d->find, (u32)(m + 1))) >= 0 && m < off) best = m;
            if (best >= 0) { d->fpc = i; d->foff = best; return p->y; }
            i = (i + d->np - 1) % d->np;
            off = 1 << 30;
        }
    }
    return -1;
}
int md_link_next(struct md_doc *d, int dir)
{
    int start = d->hlpc;
    if (start < 0 && d->hl >= 0)        /* (laid out again: the chosen link's first piece) */
        for (int i = 0; i < d->np && start < 0; i++) if (d->p[i].link == d->hl) start = i;
    for (int k = 1; k <= d->np; k++) {
        int i = start < 0 ? (dir > 0 ? k - 1 : d->np - k) : (start + dir * k + d->np * 2) % d->np;
        if (d->p[i].link >= 0 && d->p[i].link != d->hl) {
            while (i > 0 && d->p[i - 1].link == d->p[i].link) i--;   /* (its first piece) */
            d->hl = d->p[i].link;
            d->hlpc = i;
            return d->p[i].y;
        }
    }
    return -1;
}
char *md_text_of(struct md_doc *d, int y, int lines)
{
    u32 cap = 2048, n = 0;
    char *o = malloc(cap);
    if (!o) return 0;
    int ly = -1, k = 0;
    for (int i = 0; i < d->np && k <= lines && n + 3 < cap; i++) {   /* (full: what fits) */
        struct md_pc *p = &d->p[i];
        if (p->y < y) continue;
        if (p->y != ly) { if (ly >= 0) o[n++] = '|'; ly = p->y; k++; if (k > lines) break; }
        u32 c = p->n < cap - n - 2 ? p->n : cap - n - 2;
        memcpy(o + n, d->pool + p->off, c);
        n += c;
        if (n < cap - 1) o[n++] = ' ';
    }
    o[n] = 0;
    return o;
}

/* ================================================================ the pictures */
static struct md_doc *PD;
static void pic_flush(struct md_pic *p)
{
    if (!p->sn || p->ntiles >= 32) { p->sn = 0; return; }
    int id = dpy_image_argb(p->w, p->sn, p->strip);
    p->tiles[p->ntiles++] = id > 0 ? id : 0;
    p->sy += p->sn;
    p->sn = 0;
}
static void pic_head(struct imgload *l)
{
    struct md_pic *p = l->ctx;
    p->w = l->w;
    p->h = l->h;
    p->th = 64;
    p->sy = p->sn = p->ntiles = 0;
    free(p->strip);
    p->strip = p->w > 0 ? malloc((u32)p->w * (u32)p->th * 4) : 0;
    if (PD) md_layout(PD, PD->width);   /* its room in the layout now */
}
static void pic_row(struct imgload *l, int y, const unsigned char *argb)
{
    struct md_pic *p = l->ctx;
    (void)y;
    if (!p->strip) return;
    memcpy(p->strip + (u32)p->sn * (u32)p->w, argb, (u32)p->w * 4);
    if (++p->sn == p->th) pic_flush(p);
}
int md_pics_fd(struct md_doc *d)
{
    return d->picnow < d->npic && d->pic[d->picnow].state == 1 ? d->pic[d->picnow].L.fd : -1;
}
int md_pics_left(const struct md_doc *d) { return d->picnow < d->npic; }
int md_pics_step(struct md_doc *d)
{
    PD = d;
    while (d->picnow < d->npic) {
        struct md_pic *p = &d->pic[d->picnow];
        if (p->state == 0) {
            p->L.head = pic_head;
            p->L.row = pic_row;
            p->L.ctx = p;
            int r = imgl_start(&p->L, p->path, IMGL_FIT, d->width > 16 ? d->width : 640, 2048, 0, 0, 0, 0);
            if (r < 0) {
                p->state = 3;
                if (!p->L.why[0]) snprintf(p->L.why, sizeof p->L.why, "%s", zstrerror(r) ? zstrerror(r) : "no picture");
                d->picnow++;
                md_layout(d, d->width);
                return 1;
            }
            p->state = 1;
            return 1;
        }
        if (p->state == 1) {
            int was = p->ntiles, wasw = p->w;
            int r = imgl_step(&p->L);
            if (r != 0) {
                pic_flush(p);
                free(p->strip);
                p->strip = 0;
                imgl_stop(&p->L);
                p->state = r > 0 ? 2 : (p->ntiles ? 2 : 3);
                if (p->state == 3) { p->w = p->h = 0; md_layout(d, d->width); }
                d->picnow++;
                return 1;
            }
            return p->ntiles != was || p->w != wasw;
        }
        d->picnow++;
    }
    return 0;
}
void md_pics_stop(struct md_doc *d)
{
    for (int i = 0; i < d->npic; i++) {
        struct md_pic *p = &d->pic[i];
        if (p->state == 1) imgl_stop(&p->L);
        free(p->strip);
        p->strip = 0;
        for (int t = 0; t < p->ntiles; t++) if (p->tiles[t] > 0) dpy_image_free(p->tiles[t]);
        p->ntiles = 0;
    }
}
void md_free(struct md_doc *d)
{
    if (!d) return;
    md_pics_stop(d);
    for (int i = 0; i < d->nlink; i++) free(d->link[i]);
    free(d->link);
    free(d->pool);
    free(d->b);
    free(d->p);
    free(d->r);
    free(d);
}
