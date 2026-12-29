/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-edit, Zenith's text editor (DESIGN D70 stage 13, docs/d70-zenith.md 30, docs/man/zenith-edit.txt): tabs of
 * files over buf.c's gap buffers, syntax colours from syn.c's rule files, drawn in the theme's way with libzt; only
 * the rows that changed are drawn (docs/d70-zenith.md 29), a few rows of a scroll copied by the server. */
#include "libz.h"
#include "../recent.h"
#include "zt.h"
#include "../keys.h"
#include "edit.h"

#define C(r) (zt_th.col[r])
#define NDOC 16
#define NROWS 160                       /* rows on screen at most (a 1200-line screen of 8-line text) */
#define OUTMAX 400                      /* the output pane's lines kept */

struct doc {
    struct ebuf b;
    char path[ZPATH_MAX];               /* "" a new file */
    struct syn *syn;
    u8 latin1, crlf;
    u32 cur, anc;                       /* the cursor, the selection's other end (== cur: none) */
    int want;                           /* the x a move up or down keeps (-1: the cursor's) */
    u32 top;                            /* the first line shown */
    int tsub;                           /* (wrapped) its first row shown */
    int hx;                             /* (not wrapped) pixels scrolled to the right */
    u8 *cp;                             /* syntax states at every 32nd line's start */
    u32 ncp, cpok;                      /* its room, how many are known */
    u32 mtime;
};
static struct doc *docs[NDOC];
static int ndoc, cd, verbose, win = -1, W, H, quit, active = 1;
#define D (docs[cd])
/* settings (30.4) */
static int tabw = 4, spaces, wrap, numbers = 1, curline = 1;
/* the view's measures */
static int U, lh, fh, gut, tx0, ty0, tw, th, nrow, tbh, sth, bbh, oph, sbw;
static int blink_on = 1, msg_t;
static u32 blink_t, key_t;
#define BLINK_FOR 1000                  /* ticks the cursor blinks after the last key or click; then it is on, still */
static u32 act_t;                       /* the last key or click */
static char msg[160];
/* the bars: 0 none, 1 find, 2 find and replace, 3 go to line; the field with the keys (1 find, 2 replace, 3 line) */
static int bar, bfield;
static char fstr[128], rstr[128], gstr[16];
static int fcase;                       /* find: case matters */
static int bsel;                        /* the field's text is selected: the first typed letter replaces it */
static u32 fstart;                      /* where an incremental find started */
/* the output pane */
static char *outl[OUTMAX];
static int nout, otop, oerr = -1, outon;
static int bpid = -1, bfd = -1, brun;   /* a build or a run: its process (group), its pipe; brun: a run */
static char bdir[ZPATH_MAX], bpart[256];
static int bpartn;
static u32 bstart;
static struct zt_dmg dmg;
static int dirty = 1;                   /* everything drawn again */
static unsigned rowk[NROWS];            /* each row's state as drawn (a hash) */
static unsigned tabk, statk, bark, outk, sbk;
static int mdown, mclicks;              /* the mouse: held in the text; 1 a click, 2 words, 3 lines */
static u32 msa, msb;                    /* the first word's or line's range of a double or triple click */
static u32 mlast_t;
static int mlast_x, mlast_y;
static struct zt_win *askw, *helpw;
/* the toolbar at the tab bar's right (icon buttons, a tooltip under the one the pointer rests on) */
#define NTOOL 7
struct tool { const char *icon, *tip; u8 act; };
static const struct tool tools[NTOOL];
static int drew;                        /* rows and bars drawn this pass (the overlay drawn again over them) */
static int thot = -1;
static u32 thot_t;
/* an overlay inside the window: 1 a tooltip, 2 the context menu (its rectangle, the item under the pointer) */
static int ov, ox, oy, ow, oh, ohot = -1;
/* errors from the last build, shown on their lines (inline) */
#define NERR 24
static struct { char path[ZPATH_MAX]; int line; char msg[80]; } errs[NERR];
static int nerrs;
static const char *err_on(u32 line)
{
    for (int i = 0; i < nerrs; i++)
        if (errs[i].line == (int)line + 1 && !strcmp(errs[i].path, D->path))
            return errs[i].msg;
    return 0;
}
static void (*ask_then)(int answer);

static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_t = (int)sys_ticks();
    if (verbose)
        dprintf(1, "zenith-edit: %s\n", msg);
}
static int fw(void) { return zt_font[ZF_MONO].xsize ? zt_font[ZF_MONO].xsize : 8; }
static int cpw(u32 cp)
{
    const struct dpyfont *f = &zt_font[ZF_MONO];
    return cp < 256 ? f->adv[cp] : (f->flags & DPYFF_PROP) ? f->other : f->xsize;
}
/* the next code point of s[*i..n) (a broken sequence: its first byte, as Latin-1) */
static u32 cpat(const char *s, int n, int *i)
{
    u32 c = (u8)s[*i];
    int k = c < 0x80 ? 1 : c >= 0xC2 && c <= 0xDF ? 2 : c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 1;
    if (k > 1 && *i + k <= n) {
        u32 v = c & (0x7Fu >> k);
        for (int j = 1; j < k; j++) {
            if (((u8)s[*i + j] & 0xC0) != 0x80) { k = 1; break; }
            v = v << 6 | ((u8)s[*i + j] & 0x3F);
        }
        if (k > 1) c = v;
    } else
        k = 1;
    *i += k;
    return c;
}

/* ================================================================ settings, recent files, the session */
static char cfgdir[ZPATH_MAX];
static void cfgpath(char *p, const char *name) { snprintf(p, ZPATH_MAX, "%s/%s", cfgdir, name); }
static void settings_read(void)
{
    char p[ZPATH_MAX];
    cfgpath(p, "settings");
    char *f = zslurp(p, 4096, 0);
    for (char *l = f, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        while (*l == ' ' || *l == '\t') l++;
        char *v = strchr(l, ' ');
        if (!v || *l == '#') continue;
        *v++ = 0;
        int yes = !strcmp(v, "yes");
        if (!strcmp(l, "tab-width") && atoi(v) >= 1 && atoi(v) <= 16) tabw = atoi(v);
        else if (!strcmp(l, "spaces")) spaces = yes;
        else if (!strcmp(l, "wrap")) wrap = yes;
        else if (!strcmp(l, "line-numbers")) numbers = yes;
        else if (!strcmp(l, "current-line")) curline = yes;
    }
    free(f);
}
static void mkcfg(void)
{
    char p[ZPATH_MAX];
    const char *h = getenv("HOME");
    snprintf(p, sizeof p, "%s/.config", h ? h : "");
    sys_mkdir(p);
    sys_mkdir(cfgdir);
}
static int write_file(const char *path, const char *t, u32 n)
{
    char tmp[ZPATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.new~", path);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0)
        return fd;
    u32 done = 0;
    while (done < n) {
        int k = sys_write(fd, t + done, n - done > 32768 ? 32768 : n - done);
        if (k <= 0) {
            sys_close(fd);
            sys_unlink(tmp);
            return k < 0 ? k : -ENOSPC;
        }
        done += (u32)k;
    }
    if (sys_close(fd) < 0) {
        sys_unlink(tmp);
        return -EIO;
    }
    int r = sys_rename(tmp, path);
    if (r < 0)
        sys_unlink(tmp);
    return r;
}
static void settings_save(void)
{
    char p[ZPATH_MAX], t[200];
    mkcfg();
    cfgpath(p, "settings");
    int n = snprintf(t, sizeof t, "# zenith-edit's settings (docs/man/zenith-edit.txt)\ntab-width %d\nspaces %s\nwrap %s\n"
                     "line-numbers %s\ncurrent-line %s\n", tabw, spaces ? "yes" : "no", wrap ? "yes" : "no",
                     numbers ? "yes" : "no", curline ? "yes" : "no");
    write_file(p, t, (u32)n);
}
static void menus(void);

/* ================================================================ documents */
static const char *base_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static const char *doc_name(const struct doc *d) { return d->path[0] ? base_of(d->path) : "Untitled"; }
static void syn_reset(struct doc *d) { d->cpok = 0; }
static void lang_pick(struct doc *d)
{
    char first[80];
    u32 n = eb_end(&d->b, 0);
    if (n > sizeof first) n = sizeof first;
    eb_copy(&d->b, 0, n, first);
    syn_free(d->syn);
    d->syn = syn_for(d->path[0] ? d->path : "untitled", first, (int)n);
    syn_reset(d);
}
static struct doc *doc_new(void)
{
    if (ndoc >= NDOC) {
        say("At most %d files are open at once", NDOC);
        return 0;
    }
    struct doc *d = calloc(1, sizeof *d);
    if (!d || eb_init(&d->b, 4096) < 0) {
        free(d);
        say("Out of memory");
        return 0;
    }
    d->want = -1;
    docs[ndoc] = d;
    cd = ndoc++;
    dirty = 1;
    return d;
}
static void doc_free(int i)
{
    struct doc *d = docs[i];
    eb_free(&d->b);
    syn_free(d->syn);
    free(d->cp);
    free(d);
    memmove(docs + i, docs + i + 1, (u32)(ndoc - i - 1) * sizeof *docs);
    ndoc--;
    if (cd >= ndoc) cd = ndoc - 1;
    if (cd < 0) cd = 0;
    dirty = 1;
}
/* the file's bytes as text: UTF-8 kept, else Latin-1 made UTF-8; CR LF made LF (remembered) -> 0, -EINVAL (a NUL:
 * not text) */
static int decode(struct doc *d, char **tp, u32 *np, u32 *capp)
{
    char *t = *tp;
    u32 n = *np, high = 0, bad = 0, crlf = 0, lf = 0;
    for (u32 i = 0; i < n; i++) {
        u8 c = (u8)t[i];
        if (!c) return -EINVAL;
        if (c == '\n') { lf++; crlf += i && t[i - 1] == '\r'; }
        if (c < 0x80) continue;
        high++;
        int k = c >= 0xC2 && c <= 0xDF ? 1 : c >= 0xE0 && c <= 0xEF ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : -1;
        if (k < 0 || i + (u32)k >= n + 0) { bad++; continue; }
        for (int j = 1; j <= k; j++)
            if (((u8)t[i + (u32)j] & 0xC0) != 0x80) { bad++; k = 0; break; }
        i += (u32)(k > 0 ? k : 0);
    }
    d->crlf = lf && crlf == lf;
    if (d->crlf) {                      /* (every line CR LF: kept so when saved) */
        u32 o = 0;
        for (u32 i = 0; i < n; i++)
            if (!(t[i] == '\r' && i + 1 < n && t[i + 1] == '\n'))
                t[o++] = t[i];
        n = o;
    }
    d->latin1 = bad != 0;
    if (d->latin1) {                    /* each byte past 127 two bytes of UTF-8 */
        u32 cap = n + high + 65536;
        char *u = malloc(cap);
        if (!u) return -ENOMEM;
        u32 o = 0;
        for (u32 i = 0; i < n; i++) {
            u8 c = (u8)t[i];
            if (c < 0x80) u[o++] = (char)c;
            else { u[o++] = (char)(0xC0 | c >> 6); u[o++] = (char)(0x80 | (c & 0x3F)); }
        }
        free(t);
        *tp = u;
        *np = o;
        *capp = cap;
        return 0;
    }
    *np = n;
    return 0;
}
static int doc_load(struct doc *d, const char *path)
{
    u32 t0 = sys_hrtime();
    struct ustat st;
    if (sys_stat(path, &st) < 0)
        return -ENOENT;
    if ((st.mode & S_IFMT) == S_IFDIR)
        return -EISDIR;
    if (st.size > 64u << 20)
        return -EFBIG;
    int fd = sys_open(path, O_RDONLY);
    if (fd < 0)
        return fd;
    u32 cap = st.size + 4096, n = 0;    /* (room to type in; the gap grows when it is used up) */
    char *t = malloc(cap);
    if (!t) {
        sys_close(fd);
        return -ENOMEM;
    }
    for (;;) {
        int k = sys_read(fd, t + n, cap - n > 262144 ? 262144 : cap - n);
        if (k < 0) {                    /* (half a file is never shown: a save would cut the rest off) */
            sys_close(fd);
            free(t);
            return k;
        }
        if (!k) break;
        n += (u32)k;
        if (n == cap) break;
    }
    sys_close(fd);
    u32 t1 = sys_hrtime();
    struct ebuf nb;
    int fl = 0;
    if (eb_take(&nb, t, n, cap, &fl) < 0) {     /* (one pass: the lines, and whether it needs decoding) */
        free(t);
        return -ENOMEM;
    }
    d->latin1 = d->crlf = 0;
    if (fl) {                           /* a NUL, CR or a byte past 127: decoded, the lines found again */
        free(nb.ls);
        int r = fl & EB_NUL ? -EINVAL : decode(d, &t, &n, &cap);
        if (r < 0 || eb_take(&nb, t, n, cap, 0) < 0) {
            free(t);
            return r < 0 ? r : -ENOMEM;
        }
    }
    eb_free(&d->b);
    d->b = nb;
    u32 t2 = sys_hrtime();
    d->mtime = st.mtime;
    snprintf(d->path, sizeof d->path, "%s", path);
    d->cur = d->anc = 0;
    d->top = 0;
    d->tsub = d->hx = 0;
    lang_pick(d);
    if (verbose)
        dprintf(1, "zenith-edit: opened %s: %u bytes, %u lines, %s%s, %s, in %u ms (read %u, lines %u; an emulator's "
                "figure)\n", path, n, eb_lines(&d->b), d->latin1 ? "Latin-1" : "UTF-8", d->crlf ? " CR LF" : "",
                syn_name(d->syn), (sys_hrtime() - t0) / 709u, (t1 - t0) / 709u, (t2 - t1) / 709u);
    return 0;
}
static int doc_save(struct doc *d, const char *path)
{
    u32 n = eb_len(&d->b), nl = eb_lines(&d->b);
    char *t = eb_flat(&d->b), *o = t;
    u32 on = n;
    if (d->latin1 || d->crlf) {         /* back as it came */
        o = malloc(n + (d->crlf ? nl : 0) + 1);
        if (!o) { say("%s: out of memory", base_of(path)); return -ENOMEM; }
        on = 0;
        for (int i = 0; i < (int)n;) {
            if (t[i] == '\n' && d->crlf) o[on++] = '\r';
            if (d->latin1 && ((u8)t[i] & 0x80)) {
                int j = i;
                u32 c = cpat(t, (int)n, &j);
                if (c > 255) {
                    free(o);
                    u32 line = eb_line(&d->b, (u32)i);
                    say("%s: line %u has a character Latin-1 cannot hold (the file was Latin-1)", base_of(path), line + 1);
                    return -EINVAL;
                }
                o[on++] = (char)c;
                i = j;
            } else
                o[on++] = t[i++];
        }
    }
    struct ustat st;
    int had = sys_stat(path, &st) == 0;
    int r = write_file(path, o, on);
    if (o != t) free(o);
    if (r < 0) {
        say("%s: %s", base_of(path), zwhy("cannot be written"));
        return r;
    }
    if (had) {
        sys_chown(path, st.uid, st.gid);        /* (root's edit of another's file; else refused) */
        sys_chmod(path, st.mode & 07777);
    }
    if (sys_stat(path, &st) == 0)
        d->mtime = st.mtime;
    if (strcmp(d->path, path)) {
        snprintf(d->path, sizeof d->path, "%s", path);
        lang_pick(d);
    }
    d->b.saved = d->b.nu;
    d->b.typing = 0;
    if (recent_add(path)) menus();
    say("Saved %s (%u lines)", base_of(path), nl);
    dirty = 1;
    return 0;
}
static int doc_find(const char *path)
{
    for (int i = 0; i < ndoc; i++)
        if (!strcmp(docs[i]->path, path))
            return i;
    return -1;
}
static void open_path(const char *path, int line)
{
    char real[ZPATH_MAX];
    if (zrealpath(path, real, sizeof real) < 0)
        snprintf(real, sizeof real, "%s", path);
    int i = doc_find(real);
    if (i >= 0) {
        cd = i;
    } else {
        struct doc *d = ndoc == 1 && !D->path[0] && !eb_len(&D->b) && !eb_dirty(&D->b) ? D : doc_new();
        if (!d)
            return;
        int r = doc_load(d, real);
        if (r == -ENOENT) {             /* a new file by that name: made when saved */
            snprintf(d->path, sizeof d->path, "%s", real);
            lang_pick(d);
            say("%s: a new file", base_of(real));
        } else if (r < 0) {
            say("%s: %s", base_of(real), r == -EINVAL ? "not a text file (it has NUL bytes)" : r == -EISDIR ?
                "a folder" : zstrerror(r) ? zstrerror(r) : "cannot be read");
            if (!eb_len(&d->b) && !d->path[0] && ndoc > 1)
                doc_free(cd);
            return;
        } else
            if (recent_add(real)) menus();
    }
    if (line > 0) {
        u32 l = (u32)line - 1 < eb_lines(&D->b) ? (u32)line - 1 : eb_lines(&D->b) - 1;
        D->cur = D->anc = eb_start(&D->b, l);
        D->top = l > 3 ? l - 3 : 0;
        D->tsub = 0;
    }
    dirty = 1;
}

/* ================================================================ the text's geometry */
static char *lb;                        /* a line's bytes (lb_get), its room */
static u32 lbcap;
static u8 *lst;                         /* its styles */
static int lb_get(u32 line, u32 *start)
{
    u32 s = eb_start(&D->b, line), e = eb_end(&D->b, line), n = e - s;
    if (n > 65536) n = 65536;           /* (a longer line: its first 64 KB shown) */
    if (n + 1 > lbcap) {
        u32 c = n + 256;
        char *p = realloc(lb, c);
        u8 *q = realloc(lst, c);
        if (p) lb = p;
        if (q) lst = q;
        if (!p || !q) return 0;
        lbcap = c;
    }
    eb_copy(&D->b, s, n, lb);
    lb[n] = 0;
    if (start) *start = s;
    return (int)n;
}
/* the x of byte k of a line's bytes (tabs to their stops) from byte s0 at x0 */
static int xat(const char *t, int s0, int k, int x0)
{
    int x = x0, sw = cpw(' ') * tabw;
    for (int i = s0; i < k;) {
        if (t[i] == '\t') {
            x = sw ? (x / sw + 1) * sw : x + 8;
            i++;
        } else
            x += cpw(cpat(t, k, &i));
    }
    return x;
}
/* the byte of a line's bytes nearest x (from byte s0 at 0, at most e) */
static int byte_at(const char *t, int s0, int e, int x)
{
    int px = 0, sw = cpw(' ') * tabw;
    for (int i = s0; i < e;) {
        int j = i, nx;
        if (t[i] == '\t') { nx = sw ? (px / sw + 1) * sw : px + 8; j++; }
        else nx = px + cpw(cpat(t, e, &j));
        if (x < (px + nx + 1) / 2)
            return i;
        px = nx;
        i = j;
    }
    return e;
}
/* wrapped: the starts of a line's rows (at most max) -> how many */
static int wraps(const char *t, int n, int *rs, int max)
{
    int k = 0, x = 0, lastsp = -1, sw = cpw(' ') * tabw, room = tw - fw();
    rs[k++] = 0;
    if (!wrap || room < fw() * 4)
        return 1;
    for (int i = 0; i < n;) {
        int j = i, cwid;
        if (t[i] == '\t') { cwid = (sw ? (x / sw + 1) * sw : x + 8) - x; j++; }
        else cwid = cpw(cpat(t, n, &j));
        if (x + cwid > room && i > rs[k - 1]) {
            int b = lastsp > rs[k - 1] ? lastsp + 1 : i;
            if (k >= max) return k;
            rs[k++] = b;
            x = xat(t, b, i, 0);
            lastsp = -1;
            continue;
        }
        if (t[i] == ' ') lastsp = i;
        x += cwid;
        i = j;
    }
    return k;
}
#define MAXSUB 64
/* the rows of a line (wrapped or not): their starts in rs (byte offsets), the count */
static int line_rows(u32 line, int *rs)
{
    if (!wrap) { rs[0] = 0; return 1; }
    int n = lb_get(line, 0);
    return wraps(lb, n, rs, MAXSUB);
}
/* the row holding the cursor and its x: its line, its row within, x */
static void cur_where(u32 *line, int *sub, int *x)
{
    *line = eb_line(&D->b, D->cur);
    u32 s;
    int n = lb_get(*line, &s), rs[MAXSUB], nr = wrap ? wraps(lb, n, rs, MAXSUB) : 1, k = (int)(D->cur - s);
    if (!wrap) rs[0] = 0;
    int r = 0;
    while (r + 1 < nr && rs[r + 1] <= k) r++;
    *sub = r;
    *x = xat(lb, rs[r], k > n ? n : k, 0);
}
/* rows from (line, sub) to the cursor's row (negative: the cursor above) */
static long rows_between(u32 l0, int s0, u32 l1, int s1)
{
    if (!wrap) return (long)l1 - (long)l0 + s1 - s0;
    long n = 0;
    int rs[MAXSUB];
    if (l1 < l0 || (l1 == l0 && s1 < s0)) return -rows_between(l1, s1, l0, s0);
    for (u32 l = l0; l < l1 && n < 100000; l++)
        n += line_rows(l, rs);
    return n - s0 + s1;
}
/* the view moved so the cursor is on it */
static void show_cursor(void)
{
    u32 line;
    int sub, x;
    cur_where(&line, &sub, &x);
    if (line < D->top || (line == D->top && sub < D->tsub)) {
        D->top = line;
        D->tsub = sub;
    } else {
        long r = line - D->top > (u32)nrow * 2 ? (long)nrow * 2 : rows_between(D->top, D->tsub, line, sub);
        while (r >= nrow && (D->top < line || D->tsub < sub)) {     /* (down by rows until it is the last) */
            int rs[MAXSUB], nr = line_rows(D->top, rs);
            if (r - nrow + 1 >= nr - D->tsub && D->top < line) {
                r -= nr - D->tsub;
                D->top++;
                D->tsub = 0;
            } else {
                D->tsub++;
                r--;
            }
            if (line - D->top > (u32)nrow * 2) {
                D->top = line - (u32)nrow + 1;
                D->tsub = 0;
                r = rows_between(D->top, 0, line, sub);
            }
        }
    }
    if (!wrap) {
        if (x - D->hx > tw - fw() * 2) D->hx = x - tw + fw() * 8;
        if (x < D->hx) D->hx = x - fw() * 8 < 0 ? 0 : x - fw() * 8;
    } else
        D->hx = 0;
}
/* the position (a byte of the text) at the view's x, y */
static u32 pos_at(int x, int y)
{
    int r = (y - ty0) / lh;
    if (r < 0) r = 0;
    u32 line = D->top;
    int sub = D->tsub, rs[MAXSUB];
    for (int i = 0; i < r; i++) {
        int nr = line_rows(line, rs);
        if (sub + 1 < nr) sub++;
        else if (line + 1 < eb_lines(&D->b)) { line++; sub = 0; }
        else break;
    }
    u32 s;
    int n = lb_get(line, &s);
    int nr = wrap ? wraps(lb, n, rs, MAXSUB) : 1;
    if (!wrap) rs[0] = 0;
    if (sub >= nr) sub = nr - 1;
    int e = sub + 1 < nr ? rs[sub + 1] : n;
    int k = byte_at(lb, rs[sub], e, x - tx0 + D->hx);
    if (sub + 1 < nr && k == e && k > rs[sub]) k--;     /* (a wrapped row's end is the next row's start) */
    return s + (u32)k;
}

/* ================================================================ syntax states */
static int state_at(u32 line)
{
    struct doc *d = D;
    if (!syn_multi(d->syn) || !line)
        return 0;
    u32 want = line / 32;
    if (want + 1 > d->ncp) {
        u32 nc = want + 64;
        u8 *p = realloc(d->cp, nc);
        if (!p) return 0;
        d->cp = p;
        d->ncp = nc;
    }
    if (!d->cpok) { d->cp[0] = 0; d->cpok = 1; }
    u32 k = want < d->cpok - 1 ? want : d->cpok - 1;
    int st = d->cp[k];
    for (u32 l = k * 32; l < line; l++) {
        int n = lb_get(l, 0);
        st = syn_line(d->syn, lb, n, st, lst);
        if ((l + 1) % 32 == 0 && (l + 1) / 32 >= d->cpok) {
            d->cp[(l + 1) / 32] = (u8)st;
            d->cpok = (l + 1) / 32 + 1;
        }
    }
    return st;
}
static void edited_at(u32 pos)          /* the states after pos's line are not known any more */
{
    u32 k = eb_line(&D->b, pos) / 32 + 1;
    if (D->cpok > k) D->cpok = k;
}

/* ================================================================ layout and drawing */
/* the find bar's label column: its widest label and a gap (D108: was a fixed 64 pixels) */
static int labw(void) { return zt_textw(ZF_UI, "Replace", 7) + 2 * U; }
static void layout(void)
{
    U = zt_th.unit;
    fh = zt_font[ZF_MONO].height;
    lh = fh + (zt_th.q > 2 ? 3 : 2);
    tbh = zt_th.control + 2;            /* (D108: the kit's tabs, bar and status line) */
    sth = zt_lk.status > 0 ? zt_lk.status : zt_font[ZF_SMALL].height + 2 * U;
    bbh = !bar ? 0 : bar == 2 ? 2 * (zt_th.control + U) + U : zt_lk.bar > 0 ? zt_lk.bar : zt_th.control + 2 * U;
    oph = outon ? 8 * (zt_font[ZF_SMALL].height + 1) + 2 * U : 0;
    sbw = zt_th.scrollbar;
    char d[12];
    int nl = (int)eb_lines(&D->b), dg = snprintf(d, sizeof d, "%d", nl < 100 ? 100 : nl);
    gut = numbers ? dg * cpw('0') + 4 * U : U;
    tx0 = gut + 2 * U;
    ty0 = tbh;
    tw = W - tx0 - sbw - U;
    th = H - tbh - sth - bbh - oph;
    nrow = th / lh;
    if (nrow > NROWS) nrow = NROWS;
    if (nrow < 1) nrow = 1;
}
static unsigned hmix(unsigned h, unsigned v) { return (h ^ v) * 16777619u; }
static unsigned hbytes(unsigned h, const char *s, int n) { for (int i = 0; i < n; i++) h = hmix(h, (u8)s[i]); return h; }
static unsigned mixc(unsigned a, unsigned b, int k)
{
    unsigned r = 0;
    for (int s = 0; s < 24; s += 8)
        r |= (((a >> s & 255) * (unsigned)k + (b >> s & 255) * (unsigned)(256 - k)) >> 8) << s;
    return r;
}
static unsigned style_col(int s)
{
    static const u8 map[SY_N] = { 0, ZS_KEYWORD, ZS_TYPE, ZS_COMMENT, ZS_STRING, ZS_NUMBER, ZS_PREPROC, ZS_SPECIAL,
                                  ZS_ADD, ZS_DELETE };
    return s ? zt_th.syn[map[s]] : C(ZC_FIELD_TEXT);
}
/* does the text at p match the find string (fcase) */
static int match_at(const char *t, int n, int i)
{
    int k = (int)strlen(fstr);
    if (!k || i + k > n) return 0;
    for (int j = 0; j < k; j++) {
        int a = (u8)t[i + j], b = (u8)fstr[j];
        if (!fcase) { if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; }
        if (a != b) return 0;
    }
    return 1;
}
/* one row of the view: line's bytes t (n), its row from rs0 to rs1, at y; state its styles' state; first: the line's
 * first row (its number) */
static void draw_row(int y, u32 line, const char *t, int n, int r0, int r1, u32 s, int first)
{
    u32 a = D->cur < D->anc ? D->cur : D->anc, b = D->cur < D->anc ? D->anc : D->cur;
    u32 cl = eb_line(&D->b, D->cur);
    int iscur = line == cl && curline && a == b;
    unsigned bg = iscur ? zt_th.syn[ZS_LINE] : C(ZC_FIELD), gbg = mixc(C(ZC_TEXT), C(ZC_FIELD), zt_th.dark ? 8 : 6);
    zt_fill(win, 0, y, gut, lh, gbg);
    zt_fill(win, gut, y, tx0 - gut, lh, bg);
    zt_fill(win, tx0, y, W - sbw - tx0, lh, bg);
    drew++;
    const char *em = first ? err_on(line) : 0;
    if (em)                             /* (an error of the last build on this line: a mark in the gutter) */
        zt_fill(win, U / 2, y + 2, U, lh - 4, C(ZC_DANGER));
    if (numbers && first) {
        char d[12];
        int k = snprintf(d, sizeof d, "%u", line + 1);
        zt_text(win, ZF_MONO, gut - 2 * U - k * cpw('0'), y + (lh - fh) / 2, line == cl ? C(ZC_TEXT) :
                zt_th.syn[ZS_GUTTER], (int)gbg, d, k);
    }
    dpy_clip(win, tx0, y, W - sbw - tx0 - U / 2, lh);
    int x = tx0 - D->hx + (r0 ? 0 : 0), i = r0, ty = y + (lh - fh) / 2, sw = cpw(' ') * tabw, fl = (int)strlen(fstr);
    int px = 0;                         /* the x within the row (tabs count from the row's start) */
    while (i < r1) {
        if (x > W) break;
        u32 p = s + (u32)i;
        int sel = p >= a && p < b, mt = bar && fl && match_at(t, n, i);
        if (mt) {                       /* a match: its bytes on the match colour */
            int e = i + fl > r1 ? r1 : i + fl, wd = xat(t, i, e, px) - px;
            unsigned mb = sel ? C(ZC_SELECT) : mixc(C(ZC_ACCENT), bg, 90);
            zt_fill(win, x, y + 1, wd, lh - 2, mb);
            for (int j = i; j < e;) {
                int k = j;
                while (k < e && t[k] != '\t' && lst[k] == lst[j]) k++;
                if (k > j) {
                    int ww = xat(t, j, k, 0);
                    zt_text(win, ZF_MONO, x, ty, sel ? C(ZC_SELECT_TEXT) : style_col(lst[j]), (int)mb, t + j, k - j);
                    x += ww; px += ww;
                    j = k;
                } else { int nx = sw ? (px / sw + 1) * sw : px + 8; x += nx - px; px = nx; j++; }
            }
            i = e;
            continue;
        }
        if (t[i] == '\t') {
            int nx = sw ? (px / sw + 1) * sw : px + 8;
            if (sel) zt_fill(win, x, y, nx - px, lh, C(ZC_SELECT));
            x += nx - px;
            px = nx;
            i++;
            continue;
        }
        int k = i;                      /* a run: one style, one selection state, no tab, no match start */
        while (k < r1 && t[k] != '\t' && lst[k] == lst[i] && ((s + (u32)k >= a && s + (u32)k < b) == sel) &&
               !(bar && fl && k > i && match_at(t, n, k)))
            k++;
        while (i < k && (u8)t[i] < 0x80 && x + cpw((u8)t[i]) < 0) {  /* (scrolled sideways: what is left of the view) */
            x += cpw((u8)t[i]);
            px += cpw((u8)t[i]);
            i++;
        }
        if (i == k)
            continue;
        int room = (W - x) / (cpw('i') > 0 ? cpw('i') : 1) + 2;    /* (a long line: only what the window shows; the
                                         * rest of a 3,000-byte line was sent, past the server's range) */
        if (k - i > room * 4) {
            k = i + room * 4;
            while (k > i + 1 && ((u8)t[k] & 0xC0) == 0x80)
                k--;
        }
        int ww = xat(t, i, k, 0);
        if (sel) zt_fill(win, x, y, ww, lh, C(ZC_SELECT));
        zt_text(win, ZF_MONO, x, ty, sel ? C(ZC_SELECT_TEXT) : style_col(lst[i]), (int)(sel ? C(ZC_SELECT) : bg),
                t + i, k - i);
        x += ww;
        px += ww;
        i = k;
    }
    if (r1 == n && b > s + (u32)n && a <= s + (u32)n && line + 1 < eb_lines(&D->b))   /* the newline selected */
        zt_fill(win, x, y, cpw(' '), lh, C(ZC_SELECT));
    if (em && r1 == n) {                /* the error's words after the line's end (inline), as room allows */
        int mx = x + 4 * cpw(' ');
        zt_text(win, ZF_SMALL, mx, y + (lh - zt_font[ZF_SMALL].height) / 2, C(ZC_DANGER), (int)bg, em, (int)strlen(em));
    }
    /* the cursor */
    if (D->cur >= s + (u32)r0 && (D->cur < s + (u32)r1 || (D->cur == s + (u32)r1 && r1 == n)) && blink_on &&
        active && !(bar && bfield)) {
        int cx = tx0 - D->hx + xat(t, r0, (int)(D->cur - s), 0);
        zt_fill(win, cx, y + 1, zt_th.q > 2 ? 2 : 2, lh - 2, C(ZC_ACCENT));
    }
    dpy_clip(win, 0, 0, 0, 0);
}
/* the view's rows: drawn where their state changed (29); a scroll copies what stays */
static void draw_text(int all)
{
    static u32 otop;
    static int osub = -1, odoc = -1;
    u32 line = D->top;
    int sub = D->tsub, rs[MAXSUB];
    if (!all && odoc == cd && osub >= 0 && !wrap && line != otop && D->hx == 0) {
        long d = (long)line - (long)otop;   /* scrolled by d rows: the rows that stay moved by the server */
        if (d > 0 && d < nrow) {
            dpy_copy(win, 0, ty0 + (int)d * lh, W - sbw, (nrow - (int)d) * lh, 0, ty0);
            memmove(rowk, rowk + d, (u32)(nrow - d) * sizeof *rowk);
            for (int i = nrow - (int)d; i < nrow; i++) rowk[i] = 0;
        } else if (d < 0 && -d < nrow) {
            dpy_copy(win, 0, ty0, W - sbw, (nrow + (int)d) * lh, 0, ty0 - (int)d * lh);
            memmove(rowk - d, rowk, (u32)(nrow + d) * sizeof *rowk);
            for (int i = 0; i < -d; i++) rowk[i] = 0;
        }
    }
    otop = line;
    osub = sub;
    odoc = cd;
    u32 a = D->cur < D->anc ? D->cur : D->anc, b = D->cur < D->anc ? D->anc : D->cur, cl = eb_line(&D->b, D->cur);
    unsigned glob = hmix(hmix(hmix(hmix(hmix(hmix(1, (unsigned)tabw), (unsigned)numbers), (unsigned)curline),
                                    (unsigned)D->hx), (unsigned)gut), bar ? hbytes((unsigned)fcase, fstr, (int)strlen(fstr)) : 7);
    int st = state_at(line), r = 0;
    while (r < nrow) {
        u32 s;
        int n = line < eb_lines(&D->b) ? lb_get(line, &s) : -1;
        if (n < 0) {                    /* past the end: empty rows */
            for (; r < nrow; r++) {
                unsigned k = hmix(glob, 0xE0F);
                if (all || rowk[r] != k) {
                    unsigned bg = C(ZC_FIELD), gbg = mixc(C(ZC_TEXT), C(ZC_FIELD), zt_th.dark ? 8 : 6);
                    zt_fill(win, 0, ty0 + r * lh, gut, lh, gbg);
                    zt_fill(win, gut, ty0 + r * lh, W - sbw - gut, lh, bg);
                    rowk[r] = k;
                }
            }
            break;
        }
        int nst = syn_line(D->syn, lb, n, st, lst);
        int nr = wrap ? wraps(lb, n, rs, MAXSUB) : 1;
        if (!wrap) rs[0] = 0;
        for (int q = sub; q < nr && r < nrow; q++, r++) {
            int r0 = rs[q], r1 = q + 1 < nr ? rs[q + 1] : n;
            unsigned k = hbytes(hmix(hmix(hmix(glob, line), (unsigned)r0), (unsigned)st), lb + r0, r1 - r0);
            k = hmix(k, (unsigned)(line == cl) * 3 + (q + 1 == nr) + (q == 0 && err_on(line) ? 16 : 0));
            if (a != b && a < s + (u32)n + 1 && b >= s + (u32)r0)
                k = hmix(hmix(k, a - s + 1000), b - s);
            if (D->cur >= s + (u32)r0 && D->cur <= s + (u32)r1)   /* (the cursor's row: its place, its blink) */
                k = hmix(hmix(k, D->cur - s + 77), (unsigned)(active && blink_on && !(bar && bfield)) * 2 + (a != b));
            if (all || rowk[r] != k) {
                draw_row(ty0 + r * lh, line, lb, n, r0, r1, s, q == 0);
                rowk[r] = k;
            }
        }
        st = nst;
        line++;
        sub = 0;
    }
}
static int tools_x(void) { return W - NTOOL * (zt_th.control + U / 2) - U; }
static const char *const ctxname[6] = { "Undo", "Cut", "Copy", "Paste", "Select all", "Find" };
static void draw_overlay(void)
{
    if (!ov) return;
    if (ov == 1) {
        zt_part(win, ZP_TOOLTIP, ox, oy, ow, oh);
        const char *t = tools[thot >= 0 ? thot : 0].tip;
        zt_text(win, ZF_SMALL, ox + 2 * U, oy + U, C(ZC_WINDOW), -1, t, (int)strlen(t));
        return;
    }
    zt_part(win, ZP_MENU, ox, oy, ow, oh);
    int rh = zt_th.row;
    for (int i = 0; i < 6; i++) {
        int y = oy + U + i * rh;
        if (i == ohot) zt_part(win, ZP_MENUSEL, ox + U, y, ow - 2 * U, rh);
        zt_text(win, ZF_UI, ox + 3 * U, y + (rh - zt_font[ZF_UI].height) / 2, i == ohot ? C(ZC_SELECT_TEXT) : C(ZC_TEXT),
                -1, ctxname[i], (int)strlen(ctxname[i]));
    }
}
static void ov_close(void)
{
    if (!ov) return;
    zt_dmg_add(&dmg, ox, oy, ow, oh);
    ov = 0;
    ohot = -1;
}
static void ov_open(int kind, int x, int y)
{
    ov_close();
    ov = kind;
    if (kind == 1) {
        const char *t = tools[thot].tip;
        ow = zt_textw(ZF_SMALL, t, (int)strlen(t)) + 4 * U;
        oh = zt_font[ZF_SMALL].height + 2 * U;
    } else {
        ow = 40 * U;
        oh = 6 * zt_th.row + 2 * U;
    }
    ox = x + ow > W - U ? W - U - ow : x;
    oy = y + oh > H - U ? y - oh : y;
    if (ox < 0) ox = 0;
    if (oy < 0) oy = 0;
    draw_overlay();
}
static void draw_tabs(void)
{
    unsigned k = hmix(hmix(hmix(7, (unsigned)cd), (unsigned)W), (unsigned)thot);
    for (int i = 0; i < ndoc; i++)
        k = hmix(hbytes(k, doc_name(docs[i]), (int)strlen(doc_name(docs[i]))), (unsigned)eb_dirty(&docs[i]->b));
    if (k == tabk && !dirty)
        return;
    tabk = k;
    drew++;
    zt_part(win, ZP_TABBAR, 0, 0, W, tbh);
    int x = U, ih = zt_th.control, iy = tbh - ih, tl = tools_x();
    for (int i = 0; i < NTOOL; i++) {   /* the toolbar: icon buttons at the right */
        int bx = tl + i * (ih + U / 2);
        if (i == thot) zt_part(win, ZP_BUTTON_H, bx, iy, ih, ih);
        int ip = zt_iconpx(16);
        zt_icon_draw(win, zt_icon(tools[i].icon, 16), 16, bx + (ih - ip) / 2, iy + (ih - ip) / 2);
    }
    for (int i = 0; i < ndoc; i++) {
        char t[80];
        int n = snprintf(t, sizeof t, "%s%s", doc_name(docs[i]), eb_dirty(&docs[i]->b) ? " *" : "");
        int w = zt_textw(ZF_UI, t, n) + 6 * U;
        if (x + w > tl - 2 * U) w = tl - 2 * U - x;
        if (w < 4 * U) break;
        if (i == cd) zt_part(win, ZP_TAB_A, x, iy, w, ih);
        dpy_clip(win, x, iy, w - 2 * U, ih);
        zt_text(win, ZF_UI, x + 3 * U, iy + (ih - zt_font[ZF_UI].height) / 2, i == cd ? C(ZC_TEXT) : C(ZC_DIM), -1, t, n);
        dpy_clip(win, 0, 0, 0, 0);
        x += w;
    }
}
static int sbdrag = -1;                 /* the scroll bar's thumb held: the press's place in it */
static int sb_geom(int *ty)             /* the thumb: its place, its length (0: it all shows) */
{
    u32 nl = eb_lines(&D->b);
    if (nl <= (u32)nrow) return 0;
    int len = (int)((long)th * nrow / (long)nl);
    if (len < 2 * U + 4) len = 2 * U + 4;
    *ty = ty0 + (int)((long)(th - len) * D->top / (long)(nl - 1));
    return len;
}
static void draw_sbar(void)
{
    u32 nl = eb_lines(&D->b);
    unsigned k = hmix(hmix(hmix(3 + (sbdrag >= 0), D->top), nl), (unsigned)(nrow + H * 7 + W));
    if (k == sbk && !dirty) return;
    sbk = k;
    int x = W - sbw, y = ty0;
    zt_fill(win, x - U, y, U, th, C(ZC_FIELD));
    zt_part(win, ZP_TRACK, x, y, sbw, th);
    int ty, len = sb_geom(&ty);
    if (len) zt_part(win, sbdrag >= 0 ? ZP_THUMB_H : ZP_THUMB, x, ty, sbw, len);
}
static const char *fieldtxt(int f) { return f == 1 ? fstr : f == 2 ? rstr : gstr; }
static void draw_bar(void)
{
    if (!bar) return;
    unsigned k = hmix(hbytes(hbytes(hbytes(hmix(hmix(11, (unsigned)bar), (unsigned)bfield), fstr, (int)strlen(fstr)),
                                    rstr, (int)strlen(rstr)), gstr, (int)strlen(gstr)), (unsigned)(fcase * 2 + blink_on + 4 * bsel));
    if (k == bark && !dirty) return;
    bark = k;
    drew++;
    int y = H - sth - bbh, ch = zt_th.control;
    zt_fill(win, 0, y, W, bbh, C(ZC_WINDOW));
    zt_fill(win, 0, y, W, 1, C(ZC_BORDER));
    int rows = bar == 2 ? 2 : 1;
    for (int r = 0; r < rows; r++) {
        int f = bar == 3 ? 3 : r + 1, fy = y + U + r * (ch + U), lw = labw();
        const char *lab = f == 1 ? "Find" : f == 2 ? "Replace" : "Line";
        zt_text(win, ZF_UI, 2 * U, fy + (ch - zt_font[ZF_UI].height) / 2, C(ZC_TEXT), (int)C(ZC_WINDOW), lab,
                (int)strlen(lab));
        int fx = 2 * U + lw, fwid = W / 2 - fx;
        if (fwid < 40 * U) fwid = W - fx - 50 * U > 20 * U ? W - fx - 50 * U : 20 * U;
        zt_part(win, bfield == f ? ZP_FIELD_F : ZP_FIELD, fx, fy, fwid, ch);
        const char *t = fieldtxt(f);
        int n = (int)strlen(t), cx = fx + 2 * U + zt_textw(ZF_UI, t, n);
        dpy_clip(win, fx + 2 * U, fy, fwid - 4 * U, ch);
        if (bsel && f == 1 && n)        /* (the text selected: typing replaces it) */
            zt_fill(win, fx + 2 * U, fy + U, cx - fx - 2 * U, ch - 2 * U, C(ZC_SELECT));
        zt_text(win, ZF_UI, fx + 2 * U, fy + (ch - zt_font[ZF_UI].height) / 2, bsel && f == 1 ? C(ZC_SELECT_TEXT) :
                C(ZC_FIELD_TEXT), -1, t, n);
        if (bfield == f && blink_on)
            zt_fill(win, cx, fy + U, 1 + (zt_th.q > 2), ch - 2 * U, C(ZC_ACCENT));
        dpy_clip(win, 0, 0, 0, 0);
        int bx = fx + fwid + 2 * U;     /* buttons: Next / Previous / Case on the find row; Replace / All on the next */
        static const char *const b1[3] = { "Previous", "Next", "Aa" }, *const b2[2] = { "Replace", "All" };
        int nb = f == 1 ? 3 : f == 2 ? 2 : 0;
        for (int i = 0; i < nb; i++) {
            const char *bt = f == 1 ? b1[i] : b2[i];
            int bw = zt_textw(ZF_BOLD, bt, (int)strlen(bt)) + 4 * U;
            if (bx + bw > W - U) break;
            zt_part(win, (f == 1 && i == 2 && fcase) || (f == 1 && i == 1) ? ZP_DEF : ZP_BUTTON, bx, fy, bw, ch);
            zt_text(win, ZF_BOLD, bx + 2 * U, fy + (ch - zt_font[ZF_BOLD].height) / 2,
                    (f == 1 && i == 2 && fcase) || (f == 1 && i == 1) ? zt_deftext(ZP_DEF) : C(ZC_TEXT), -1, bt,
                    (int)strlen(bt));
            bx += bw + U;
        }
    }
}
static void draw_out(void)
{
    if (!outon) return;
    unsigned k = hmix(hmix(hmix(hmix(5, (unsigned)nout), (unsigned)otop), (unsigned)oerr), (unsigned)(bpid >= 0));
    if (nout) k = hbytes(k, outl[nout - 1], (int)strlen(outl[nout - 1]));
    if (k == outk && !dirty) return;
    outk = k;
    drew++;
    int y = H - sth - bbh - oph, rh = zt_font[ZF_SMALL].height + 1, n = (oph - 2 * U) / rh;
    zt_fill(win, 0, y, W, oph, C(ZC_FIELD));
    zt_fill(win, 0, y, W, 1, C(ZC_BORDER));
    if (nout - otop > n) otop = nout - n;
    if (otop < 0) otop = 0;
    for (int i = 0; i < n && otop + i < nout; i++) {
        int li = otop + i, ry = y + U + i * rh;
        const char *t = outl[li];
        int iserr = 0;
        const char *c = strchr(t, ':');
        if (c && c[1] >= '0' && c[1] <= '9') iserr = 1;
        if (li == oerr) zt_fill(win, 0, ry, W, rh, C(ZC_SELECT));
        dpy_clip(win, 2 * U, ry, W - 4 * U, rh);
        zt_text(win, ZF_SMALL, 2 * U, ry, li == oerr ? C(ZC_SELECT_TEXT) : iserr ? zt_th.syn[ZS_DELETE] : C(ZC_FIELD_TEXT),
                (int)(li == oerr ? C(ZC_SELECT) : C(ZC_FIELD)), t, (int)strlen(t));
        dpy_clip(win, 0, 0, 0, 0);
    }
}
static void draw_status(void)
{
    u32 line;
    int sub, x;
    cur_where(&line, &sub, &x);
    u32 s = eb_start(&D->b, line);
    int col = 1, n = lb_get(line, 0), k = (int)(D->cur - s), px = 0;
    for (int i = 0; i < k && i < n;) {  /* (the column as the eye counts it: tabs to their stops) */
        if (lb[i] == '\t') { px = (px / tabw + 1) * tabw; i++; }
        else { cpat(lb, n, &i); px++; }
    }
    col = px + 1;
    char t[200], r[120];
    const char *m = msg[0] ? msg : bpid >= 0 ? (brun ? "Running... (Esc stops it)" : "Building... (Esc stops it)") : "";
    int tn = snprintf(t, sizeof t, "%s", m);
    int rn = snprintf(r, sizeof r, "Ln %u, Col %d   %s   %s%s   %s %d%s", line + 1, col, syn_title(D->syn),
                      D->latin1 ? "Latin-1" : "UTF-8", D->crlf ? " CR LF" : "", spaces ? "Spaces" : "Tab", tabw,
                      wrap ? "   Wrap" : "");
    unsigned hk = hbytes(hbytes(hmix(13, (unsigned)W), t, tn), r, rn);
    if (hk == statk && !dirty) return;
    statk = hk;
    drew++;
    int y = H - sth;
    unsigned bg = mixc(C(ZC_TEXT), C(ZC_WINDOW), zt_th.dark ? 10 : 12);
    zt_fill(win, 0, y, W, sth, bg);
    zt_fill(win, 0, y, W, 1, C(ZC_BORDER));
    int rw = zt_textw(ZF_SMALL, r, rn);
    zt_text(win, ZF_SMALL, W - rw - 3 * U, y + U, C(ZC_DIM), (int)bg, r, rn);
    dpy_clip(win, 3 * U, y, W - rw - 8 * U, sth);
    zt_text(win, ZF_SMALL, 3 * U, y + U, C(ZC_TEXT), (int)bg, t, tn);
    dpy_clip(win, 0, 0, 0, 0);
}
static void title_set(void)
{
    static char last[DPY_TITLE];
    char t[DPY_TITLE];
    snprintf(t, sizeof t, "%s%s - Editor", eb_dirty(&D->b) ? "*" : "", doc_name(D));
    if (strcmp(t, last)) {
        strcpy(last, t);
        dpy_title(win, t);
    }
}
static void paint(int x, int y, int w, int h)
{
    if (y < tbh) { tabk = 0; draw_tabs(); }
    if (y + h > ty0 && y < ty0 + th) { memset(rowk, 0, sizeof rowk); draw_text(1); sbk = 0; draw_sbar(); }
    if (y + h > ty0 + nrow * lh && y < ty0 + th)
        zt_fill(win, 0, ty0 + nrow * lh, W - sbw, th - nrow * lh, C(ZC_FIELD));
    if (outon && y + h > H - sth - bbh - oph) { outk = 0; draw_out(); }
    if (bar && y + h > H - sth - bbh) { bark = 0; draw_bar(); }
    if (y + h > H - sth) { statk = 0; draw_status(); }
    if (ov && x < ox + ow && x + w > ox && y < oy + oh && y + h > oy) draw_overlay();
}
static void draw(void)
{
    if (win < 0)
        return;
    if (dirty) {
        layout();
        zt_dmg_add(&dmg, 0, 0, W, H);
        dirty = 0;
    }
    drew = 0;
    if (dmg.n) {
        zt_dmg_draw(win, &dmg, paint);
    } else {
        draw_tabs();
        draw_text(0);
        draw_sbar();
        draw_out();
        draw_bar();
        draw_status();
        if (ov && drew) draw_overlay();
    }
    title_set();
    if (verbose > 1 && drew)
        dprintf(1, "zenith-edit: drew %d (top %u, cursor %u)\n", drew, D->top, D->cur);
    dpy_flush();
}

/* ================================================================ editing */
static void sel_range(u32 *a, u32 *b) { *a = D->cur < D->anc ? D->cur : D->anc; *b = D->cur < D->anc ? D->anc : D->cur; }
static int has_sel(void) { return D->cur != D->anc; }
static void moved(int keep_sel)         /* the cursor moved: the selection follows or goes */
{
    if (!keep_sel) D->anc = D->cur;
    show_cursor();
    blink_on = 1;
    blink_t = sys_ticks();
}
static int del_sel(void)
{
    u32 a, b;
    sel_range(&a, &b);
    if (a == b) return 0;
    edited_at(a);
    eb_delete(&D->b, a, b - a, D->cur);
    D->cur = D->anc = a;
    return 1;
}
static void insert(const char *s, u32 n, int typed)
{
    int had = has_sel();
    if (had) { del_sel(); eb_join(&D->b); }
    edited_at(D->cur);
    if (eb_insert(&D->b, D->cur, s, n, D->cur, typed && !had) < 0) {
        say("Out of memory: not inserted");
        return;
    }
    D->cur += n;
    D->anc = D->cur;
    D->want = -1;
    if (e_chr(s, '\n', n)) layout();
    moved(0);
}
static int is_word(int c) { return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80; }
static u32 prev_char(u32 p) { while (p > 0 && ((u8)eb_at(&D->b, --p) & 0xC0) == 0x80) ; return p; }
static u32 next_char(u32 p) { u32 n = eb_len(&D->b); if (p < n) p++; while (p < n && ((u8)eb_at(&D->b, p) & 0xC0) == 0x80) p++; return p; }
static u32 word_left(u32 p)
{
    while (p > 0 && !is_word((u8)eb_at(&D->b, p - 1))) p--;
    while (p > 0 && is_word((u8)eb_at(&D->b, p - 1))) p--;
    return p;
}
static u32 word_right(u32 p)
{
    u32 n = eb_len(&D->b);
    while (p < n && !is_word((u8)eb_at(&D->b, p))) p++;
    while (p < n && is_word((u8)eb_at(&D->b, p))) p++;
    return p;
}
/* the cursor rows up (d < 0) or down, keeping its x */
static void vmove(int d, int keep)
{
    u32 line;
    int sub, x, rs[MAXSUB];
    cur_where(&line, &sub, &x);
    if (D->want < 0) D->want = x;
    while (d) {
        int nr = line_rows(line, rs);
        if (d < 0) {
            if (sub > 0) sub--;
            else if (line > 0) { line--; sub = line_rows(line, rs) - 1; }
            else { D->cur = 0; break; }
            d++;
        } else {
            if (sub + 1 < nr) sub++;
            else if (line + 1 < eb_lines(&D->b)) { line++; sub = 0; }
            else { D->cur = eb_len(&D->b); break; }
            d--;
        }
        if (!d) {
            u32 s;
            int n = lb_get(line, &s), nr2 = wrap ? wraps(lb, n, rs, MAXSUB) : 1;
            if (!wrap) rs[0] = 0;
            int e = sub + 1 < nr2 ? rs[sub + 1] : n, k = byte_at(lb, rs[sub], e, D->want);
            if (sub + 1 < nr2 && k == e && k > rs[sub]) k--;
            D->cur = s + (u32)k;
        }
    }
    int w = D->want;
    moved(keep);
    D->want = w;
}
static void newline(void)
{
    u32 line = eb_line(&D->b, D->cur), s = eb_start(&D->b, line);
    char ind[130];
    int k = 0;
    ind[k++] = '\n';
    for (u32 p = s; p < D->cur && k < 128; p++) {      /* (the line's indent kept) */
        char c = eb_at(&D->b, p);
        if (c != ' ' && c != '\t') break;
        ind[k++] = c;
    }
    insert(ind, (u32)k, 0);
}
static void tab_key(int back)
{
    u32 a, b;
    sel_range(&a, &b);
    u32 la = eb_line(&D->b, a), lbn = eb_line(&D->b, b ? b - (b > a && b == eb_start(&D->b, eb_line(&D->b, b))) : 0);
    if (!back && la == lbn) {
        if (spaces) {
            u32 s = eb_start(&D->b, la);
            int n = lb_get(la, 0), col = 0, k = (int)(D->cur - s);
            for (int i = 0; i < k && i < n; i++) col = lb[i] == '\t' ? (col / tabw + 1) * tabw : col + 1;
            char sp[17] = "                ";
            insert(sp, (u32)(tabw - col % tabw), 0);
        } else
            insert("\t", 1, 0);
        return;
    }
    int first = 1;                      /* the lines indented or unindented, one undo step */
    for (u32 l = la; l <= lbn; l++) {
        u32 s = eb_start(&D->b, l);
        if (!back) {
            if (eb_end(&D->b, l) == s) continue;
            if (!first) eb_join(&D->b);
            eb_insert(&D->b, s, spaces ? "                " : "\t", spaces ? (u32)tabw : 1, D->cur, 0);
        } else {
            u32 n = 0;
            while (n < (u32)tabw && s + n < eb_end(&D->b, l) && eb_at(&D->b, s + n) == ' ') n++;
            if (!n && eb_at(&D->b, s) == '\t' && s < eb_end(&D->b, l)) n = 1;
            if (!n) continue;
            if (!first) eb_join(&D->b);
            eb_delete(&D->b, s, n, D->cur);
        }
        first = 0;
    }
    edited_at(eb_start(&D->b, la));
    D->anc = eb_start(&D->b, la);
    D->cur = lbn + 1 < eb_lines(&D->b) ? eb_start(&D->b, lbn + 1) : eb_len(&D->b);
    moved(1);
}
static void copy_sel(int cut)
{
    u32 a, b;
    sel_range(&a, &b);
    if (a == b) {                       /* no selection: the line */
        u32 l = eb_line(&D->b, D->cur);
        a = eb_start(&D->b, l);
        b = l + 1 < eb_lines(&D->b) ? eb_start(&D->b, l + 1) : eb_len(&D->b);
    }
    if (b - a > DPY_CLIPMAX) {
        say("The selection is larger than the clipboard's %u KB", DPY_CLIPMAX / 1024);
        return;
    }
    char *t = malloc(b - a + 1);
    if (!t) return;
    eb_copy(&D->b, a, b - a, t);
    int r = dpy_clip_set(CLIP_TEXT, t, b - a);
    free(t);
    if (r < 0) {
        say("The clipboard: %s", zstrerror(r) ? zstrerror(r) : "refused");
        return;
    }
    if (verbose) dprintf(1, "zenith-edit: %s %u bytes\n", cut ? "cut" : "copied", b - a);
    if (cut) {
        D->cur = b, D->anc = a;
        del_sel();
        moved(0);
    }
}
static void paste(void)
{
    char ty[16];
    unsigned len = 0;
    char *t = malloc(DPY_CLIPMAX + 1);
    if (!t) return;
    int n = dpy_clip_get(ty, t, DPY_CLIPMAX, &len);
    if (n > 0 && !strcmp(ty, CLIP_TEXT)) {
        int o = 0;                      /* (CR LF as LF, NUL dropped) */
        for (int i = 0; i < n; i++)
            if (t[i] && !(t[i] == '\r' && i + 1 < n && t[i + 1] == '\n'))
                t[o++] = t[i];
        insert(t, (u32)o, 0);
        if (len > (unsigned)n) say("Only the first %u KB of the clipboard were pasted", (unsigned)n / 1024);
        if (verbose) dprintf(1, "zenith-edit: pasted %d bytes\n", o);
    } else
        say("The clipboard holds no text");
    free(t);
}
static void undo(int redo)
{
    u32 c = D->cur;
    if (redo ? eb_redo(&D->b, &c) : eb_undo(&D->b, &c)) {
        D->cur = D->anc = c > eb_len(&D->b) ? eb_len(&D->b) : c;
        D->cpok = 0;
        layout();
        moved(0);
        if (verbose) dprintf(1, "zenith-edit: %s (%u bytes now)\n", redo ? "redo" : "undo", eb_len(&D->b));
    } else
        say(redo ? "Nothing to redo" : "Nothing to undo");
}

/* ================================================================ find, replace, go to line */
static int find_from(u32 from, int back, u32 *at)
{
    int k = (int)strlen(fstr);
    if (!k) return 0;
    char *t = eb_flat(&D->b);
    int n = (int)eb_len(&D->b);
    for (int pass = 0; pass < 2; pass++) {      /* (round the end once) */
        if (!back) {
            for (int i = pass ? 0 : (int)from; i + k <= n; i++)
                if (match_at(t, n, i)) { *at = (u32)i; return 1; }
        } else {
            for (int i = pass ? n - k : (int)from - 1; i >= 0; i--)
                if (match_at(t, n, i)) { *at = (u32)i; return 1; }
        }
    }
    return 0;
}
static void find_go(int back, int incremental)
{
    u32 at, from = incremental ? fstart : back ? (D->cur < D->anc ? D->cur : D->anc) : (D->cur > D->anc ? D->cur : D->anc);
    if (!fstr[0]) return;
    if (find_from(from, back, &at)) {
        D->anc = at;
        D->cur = at + (u32)strlen(fstr);
        moved(1);
        u32 l = eb_line(&D->b, at);
        if (verbose) dprintf(1, "zenith-edit: found \"%s\" at line %u\n", fstr, l + 1);
        msg[0] = 0;
    } else
        say("\"%s\" is not in %s", fstr, doc_name(D));
}
static void replace_one(void)
{
    u32 a, b;
    sel_range(&a, &b);
    if (a == b || b - a != strlen(fstr)) { find_go(0, 0); return; }
    char *t = malloc(b - a + 1);
    if (!t) return;
    eb_copy(&D->b, a, b - a, t);
    t[b - a] = 0;
    int same = 1;
    for (u32 i = 0; i <= b - a && same; i++) {
        int x = (u8)t[i], y = (u8)fstr[i];
        if (!fcase) { if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; }
        same = x == y;
    }
    free(t);
    if (!same) { find_go(0, 0); return; }
    del_sel();
    if (rstr[0]) { eb_join(&D->b); insert(rstr, (u32)strlen(rstr), 0); }
    find_go(0, 0);
}
static void replace_all(void)
{
    int k = (int)strlen(fstr), rn = (int)strlen(rstr), count = 0, cap = 0;
    if (!k) return;
    u32 *at = 0;
    char *t = eb_flat(&D->b);           /* every match found first, then replaced from the end backwards: the gap */
    int n = (int)eb_len(&D->b);         /* moves once through the text, whatever the count */
    for (int i = 0; i + k <= n; i++)
        if (match_at(t, n, i)) {
            if (count == cap) {
                u32 *q = realloc(at, (u32)(cap = cap * 2 + 64) * 4);
                if (!q) break;
                at = q;
            }
            at[count++] = (u32)i;
            i += k - 1;
        }
    for (int c = count - 1; c >= 0; c--) {
        if (c != count - 1) eb_join(&D->b);
        eb_delete(&D->b, at[c], (u32)k, D->cur);
        if (rn) { eb_join(&D->b); eb_insert(&D->b, at[c], rstr, (u32)rn, D->cur, 0); }
    }
    free(at);
    D->cpok = 0;
    if (D->cur > eb_len(&D->b)) D->cur = eb_len(&D->b);
    D->anc = D->cur;
    layout();
    moved(0);
    say("%d replaced", count);
}
static void goto_line(void)
{
    int l = atoi(gstr);
    if (l < 1) return;
    u32 line = (u32)l - 1 < eb_lines(&D->b) ? (u32)l - 1 : eb_lines(&D->b) - 1;
    D->cur = eb_start(&D->b, line);
    D->top = line > (u32)nrow / 2 ? line - (u32)nrow / 2 : 0;
    D->tsub = 0;
    moved(0);
    if (verbose) dprintf(1, "zenith-edit: line %u\n", line + 1);
}
static void bar_open(int b)
{
    bar = b;
    bfield = b == 3 ? 3 : 1;
    if (b != 3 && has_sel()) {          /* the selection is what to find */
        u32 a, e;
        sel_range(&a, &e);
        if (e - a < sizeof fstr && e - a > 0) {
            char t[sizeof fstr];
            eb_copy(&D->b, a, e - a, t);
            t[e - a] = 0;
            if (!strchr(t, '\n')) strcpy(fstr, t);
        }
    }
    bsel = b != 3 && fstr[0];          /* (as current editors: the text there, selected; typing replaces it) */
    if (b == 3) gstr[0] = 0;
    fstart = D->cur < D->anc ? D->cur : D->anc;
    dirty = 1;
}
static void bar_close(void) { bar = bfield = 0; dirty = 1; }

/* ================================================================ files: open, save, close */
static void after_open(const char *p) { if (p) open_path(p, 0); dirty = 1; }
static void chooser_open(void)
{
    char dir[ZPATH_MAX];
    if (D->path[0]) {
        snprintf(dir, sizeof dir, "%s", D->path);
        char *s = strrchr(dir, '/');
        if (s && s != dir) *s = 0; else strcpy(dir, "/");
    } else if (sys_getcwd(dir, sizeof dir) < 0)
        strcpy(dir, "/");
    zt_choose("Open", dir, 0, 0, after_open);
}
static int save_then;                   /* after a Save as: 1 close the tab, 2 quit */
static void close_tab(int force);
static void quit_all(int force);
static void after_save_as(const char *p)
{
    int then = save_then;
    save_then = 0;
    if (!p) return;
    if (doc_save(D, p) == 0) {
        if (then == 1) close_tab(1);
        else if (then == 2) quit_all(0);
    }
}
static void save_as(int then)
{
    char dir[ZPATH_MAX];
    if (D->path[0]) {
        snprintf(dir, sizeof dir, "%s", D->path);
        char *s = strrchr(dir, '/');
        if (s && s != dir) *s = 0; else strcpy(dir, "/");
    } else if (sys_getcwd(dir, sizeof dir) < 0)
        strcpy(dir, "/");
    save_then = then;
    zt_choose("Save as", dir, D->path[0] ? base_of(D->path) : "untitled.txt", 1, after_save_as);
}
static int save(int then)
{
    if (!D->path[0]) {
        save_as(then);
        return 1;
    }
    return doc_save(D, D->path) == 0 ? 0 : -1;
}
/* a question in a window of the kit: Save, Discard, Cancel -> ask_then(1 save, 2 discard, 0 cancel) */
static void ask_end(int a)
{
    void (*t)(int) = ask_then;
    ask_then = 0;
    if (askw) zt_close(askw);
    askw = 0;
    if (t) t(a);
}
static void ask_save(struct zt_w *w) { (void)w; ask_end(1); }
static void ask_discard(struct zt_w *w) { (void)w; ask_end(2); }
static void ask_cancel(struct zt_w *w) { (void)w; ask_end(0); }
static void ask_closed(struct zt_win *z) { (void)z; ask_end(0); }
static void ask_key(struct zt_win *z, int k) { (void)z; if (k == 27) ask_end(0); }
static char askq[160];
static void ask(const char *q, void (*then)(int))
{
    if (askw) ask_end(0);
    snprintf(askq, sizeof askq, "%s", q);
    ask_then = then;
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head("Unsaved changes"));
    zt_add(box, zt_label(askq));
    struct zt_w *r = zt_add(box, zt_hbox());
    r->flags |= ZWF_FILL;
    zt_add(r, zt_button("Discard", ask_discard));
    zt_add(r, zt_space());
    zt_add(r, zt_button("Cancel", ask_cancel));
    zt_add(r, zt_button("Save", ask_save))->flags |= ZWF_DEFAULT;
    askw = zt_window("Editor", box, 0, 0);
    if (askw) {
        askw->close = ask_closed;
        askw->key = ask_key;
    }
    if (verbose) dprintf(1, "zenith-edit: asked: %s\n", q);
}
static void close_answer(int a)
{
    if (a == 1) { if (save(1) == 0) close_tab(1); }
    else if (a == 2) close_tab(1);
}
static void close_tab(int force)
{
    if (!force && eb_dirty(&D->b)) {
        char q[160];
        snprintf(q, sizeof q, "%s has changes. Save them?", doc_name(D));
        ask(q, close_answer);
        return;
    }
    if (ndoc == 1) {                    /* the last tab: an empty one */
        doc_free(0);
        doc_new();
    } else
        doc_free(cd);
    dirty = 1;
}
static void quit_answer(int a)
{
    if (a == 1) { if (save(2) == 0) quit_all(0); }
    else if (a == 2) { D->b.saved = D->b.nu; quit_all(0); }
}
static void session_save(void);
static void quit_all(int force)
{
    for (int i = 0; i < ndoc && !force; i++)
        if (eb_dirty(&docs[i]->b)) {
            cd = i;
            dirty = 1;
            char q[160];
            snprintf(q, sizeof q, "%s has changes. Save them before closing?", doc_name(D));
            ask(q, quit_answer);
            return;
        }
    session_save();
    quit = 1;
}
static void session_save(void)
{
    char p[ZPATH_MAX], *t = malloc(NDOC * (ZPATH_MAX + 24) + 64);
    if (!t) return;
    int n = snprintf(t, 64, "window %d %d\n", W, H);
    for (int i = 0; i < ndoc; i++)
        if (docs[i]->path[0])
            n += snprintf(t + n, ZPATH_MAX + 24, "file %s %u\n", docs[i]->path, eb_line(&docs[i]->b, docs[i]->cur) + 1);
    n += snprintf(t + n, 24, "current %d\n", cd);
    mkcfg();
    cfgpath(p, "session");
    write_file(p, t, (u32)n);
    free(t);
}
static void session_read(int *w, int *h, int files)
{
    char p[ZPATH_MAX];
    cfgpath(p, "session");
    char *f = zslurp(p, 16384, 0);
    int cur = -1;
    for (char *l = f, *e; l && *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        if (!strncmp(l, "window ", 7)) {
            int a = atoi(l + 7);
            char *s = strchr(l + 7, ' ');
            if (a >= 200 && a <= 4096 && s && atoi(s) >= 120 && atoi(s) <= 4096) { *w = a; *h = atoi(s); }
        } else if (files && !strncmp(l, "file /", 6)) {
            char *sp = strrchr(l + 5, ' ');
            int line = sp ? atoi(sp + 1) : 0;
            if (sp) *sp = 0;
            struct ustat st;
            if (sys_stat(l + 5, &st) == 0)
                open_path(l + 5, line);
        } else if (!strncmp(l, "current ", 8))
            cur = atoi(l + 8);
    }
    free(f);
    if (files && cur >= 0 && cur < ndoc) cd = cur;
}

/* ================================================================ Build and Run (30.5) */
static void out_add(const char *s, int n)
{
    if (nout == OUTMAX) {
        free(outl[0]);
        memmove(outl, outl + 1, (OUTMAX - 1) * sizeof *outl);
        nout--;
        if (oerr > 0) oerr--;
    }
    char *t = malloc((u32)n + 1);
    if (!t) return;
    memcpy(t, s, (u32)n);
    t[n] = 0;
    for (int i = 0; i < n; i++) if ((u8)t[i] < 32 && t[i] != '\t') t[i] = ' ';
    outl[nout++] = t;
    if (verbose) dprintf(1, "zenith-edit: output: %s\n", t);
}
static void out_clear(void)
{
    for (int i = 0; i < nout; i++) free(outl[i]);
    nout = otop = 0;
    oerr = -1;
}
static int out_place(int i, char *path, int *line);
static void stop_job(void)
{
    if (bpid < 0) return;
    sys_killsig(-bpid, SIGTERM);
    u32 t0 = sys_ticks();
    while (sys_waitnb(bpid) == -2 && sys_ticks() - t0 < 200)
        sys_evwait(0, 0, 5);
    if (sys_waitnb(bpid) == -2) sys_killsig(-bpid, SIGKILL), sys_wait(bpid);
    if (bfd >= 0) sys_close(bfd);
    bfd = bpid = -1;
    out_add("[stopped]", 9);
}
/* the folder with a Makefile: the file's, or a parent's up to $HOME -> 1 (dir set) */
static int make_dir(const char *file, char *dir)
{
    const char *h = getenv("HOME");
    snprintf(dir, ZPATH_MAX, "%s", file);
    for (;;) {
        char *s = strrchr(dir, '/');
        if (!s) return 0;
        *s = 0;
        char p[ZPATH_MAX + 10];
        struct ustat st;
        snprintf(p, sizeof p, "%s/Makefile", dir[0] ? dir : "");
        if (sys_stat(p, &st) == 0) { if (!dir[0]) strcpy(dir, "/"); return 1; }
        snprintf(p, sizeof p, "%s/makefile", dir[0] ? dir : "");
        if (sys_stat(p, &st) == 0) { if (!dir[0]) strcpy(dir, "/"); return 1; }
        if (!dir[0] || (h && !strcmp(dir, h))) return 0;
    }
}
static void start_job(char **av, const char *dir, int run)
{
    if (bpid >= 0) stop_job();
    int pf[2];
    if (sys_pipe(pf) < 0) { say("Build: %s", zwhy("no pipe")); return; }
    int nul = sys_open("/dev/null", O_RDONLY);
    int io[3] = { nul >= 0 ? nul : 0, pf[1], pf[1] };
    char cwd[ZPATH_MAX];
    int back = sys_getcwd(cwd, sizeof cwd) >= 0;
    sys_chdir(dir);
    int pid = sys_spawn(av[0], av, io);
    if (back) sys_chdir(cwd);
    sys_close(pf[1]);
    if (nul >= 0) sys_close(nul);
    if (pid < 0) {
        sys_close(pf[0]);
        say("%s: %s", av[0], zwhy("cannot start"));
        return;
    }
    sys_setpgid(pid, pid);
    bpid = pid;
    bfd = pf[0];
    brun = run;
    bpartn = 0;
    bstart = sys_hrtime();
    snprintf(bdir, sizeof bdir, "%s", dir);
    out_clear();
    if (!run) nerrs = 0;
    char l[300];
    int n = snprintf(l, sizeof l, "%s:", dir);
    for (int i = 0; av[i] && n < (int)sizeof l - 2; i++) n += snprintf(l + n, sizeof l - (u32)n, " %s", av[i]);
    if (n > (int)sizeof l - 1) n = (int)sizeof l - 1;   /* (snprintf's sum is what it would have written) */
    out_add(l, n);
    outon = 1;
    dirty = 1;
}
static void job_poll(void)
{
    if (bpid < 0) return;
    char b[512];
    for (;;) {
        struct pollfd pf = { bfd, POLLIN, 0 };
        if (poll(&pf, 1, 0) <= 0) break;
        int k = sys_read(bfd, b, sizeof b);
        if (k <= 0) break;
        for (int i = 0; i < k; i++) {
            if (b[i] == '\n' || bpartn >= (int)sizeof bpart - 1) {
                out_add(bpart, bpartn);
                bpartn = 0;
            } else if (b[i] != '\r')
                bpart[bpartn++] = b[i];
        }
    }
    int st = sys_waitnb(bpid);
    if (st == -2) return;
    for (;;) {                          /* (the rest the pipe holds) */
        struct pollfd pf = { bfd, POLLIN, 0 };
        if (poll(&pf, 1, 0) <= 0) break;
        int k = sys_read(bfd, b, sizeof b);
        if (k <= 0) break;
        for (int i = 0; i < k; i++)
            if (b[i] == '\n' || bpartn >= (int)sizeof bpart - 1) { out_add(bpart, bpartn); bpartn = 0; }
            else if (b[i] != '\r') bpart[bpartn++] = b[i];
    }
    if (bpartn) { out_add(bpart, bpartn); bpartn = 0; }
    sys_close(bfd);
    bfd = bpid = -1;
    if (!brun) {                        /* the build's errors on their lines (inline) */
        nerrs = 0;
        for (int i = 0; i < nout && nerrs < NERR; i++) {
            int ln;
            if (!out_place(i, errs[nerrs].path, &ln)) continue;
            char real[ZPATH_MAX];
            if (zrealpath(errs[nerrs].path, real, sizeof real) == 0) strcpy(errs[nerrs].path, real);
            errs[nerrs].line = ln;
            const char *m = strchr(outl[i], ':') + 1;
            while (*m >= '0' && *m <= '9') m++;
            if (*m == ':') { m++; while (*m >= '0' && *m <= '9') m++; if (*m == ':') m++; }
            while (*m == ' ') m++;
            snprintf(errs[nerrs].msg, sizeof errs[nerrs].msg, "%s", m);
            nerrs++;
        }
    }
    int nerr = 0;
    for (int i = 0; i < nout; i++) { const char *c = strchr(outl[i], ':'); nerr += c && c[1] >= '0' && c[1] <= '9'; }
    char l[120];
    int n = snprintf(l, sizeof l, "[%s %s, %d line%s with a place, %u ms]", brun ? "ended:" : "build:",
                     st == 0 ? "ok" : "failed", nerr, nerr == 1 ? "" : "s", (sys_hrtime() - bstart) / 709u);
    out_add(l, n);
    say("%s %s%s", brun ? "The run" : "The build", st == 0 ? "ended well" : "failed",
        nerr && !brun ? ": F8 goes to the first error" : "");
}
static int lang_is(const char *n) { return D->syn && !strcmp(syn_name(D->syn), n); }
static void build(int then_run)
{
    if (!D->path[0]) { say("Save the file first (it has no name)"); return; }
    if (eb_dirty(&D->b) && doc_save(D, D->path) < 0) return;
    char dir[ZPATH_MAX], name[ZPATH_MAX], file[ZPATH_MAX];
    snprintf(file, sizeof file, "%s", base_of(D->path));
    snprintf(dir, sizeof dir, "%s", D->path);
    char *s = strrchr(dir, '/');
    if (s && s != dir) *s = 0; else strcpy(dir, "/");
    char md[ZPATH_MAX];
    if (make_dir(D->path, md)) {
        char *av[] = { "/bin/make", then_run ? "run" : 0, 0 };
        start_job(av, md, then_run);
        return;
    }
    snprintf(name, sizeof name, "%s", file);
    char *dot = strrchr(name, '.');
    if (lang_is("c") && dot && !strcmp(dot, ".c")) {
        *dot = 0;
        if (then_run) {                 /* (built first when the program is older than the file) */
            char prog[ZPATH_MAX + 4];
            struct ustat a, b;
            snprintf(prog, sizeof prog, "%s/%s", dir, name);
            if (sys_stat(prog, &a) == 0 && sys_stat(D->path, &b) == 0 && a.mtime >= b.mtime) {
                char *av[] = { prog, 0 };
                start_job(av, dir, 1);
                return;
            }
            say("Building first (the program is older than the file): F5 again runs it");
        }
        char *av[] = { "/bin/tcc", "-o", name, file, 0 };
        start_job(av, dir, 0);
    } else if (lang_is("lua")) {           /* (D74 5: zenith-lua when installed: plain Lua and Zenith's zt both run) */
        struct ustat zl;
        char *av[] = { sys_stat("/bin/zenith-lua", &zl) == 0 ? "/bin/zenith-lua" : "/bin/lua", file, 0 };
        if (then_run) start_job(av, dir, 1); else say("Lua is run, not built: F5 runs it");
    } else if (lang_is("sh")) {
        char *av[] = { "/bin/sh", then_run ? file : "-n", then_run ? 0 : file, 0 };
        start_job(av, dir, then_run);
    } else if (lang_is("asm")) {
        if (then_run) { say("Run an assembler program through its Makefile"); return; }
        char *av[] = { "/bin/zas", file, 0 };
        start_job(av, dir, 0);
    } else
        say("Nothing to build for %s (no Makefile, not C, Lua, shell or assembler)", doc_name(D));
}
static void run_in_term(void)
{
    if (!D->path[0]) { say("Save the file first (it has no name)"); return; }
    if (eb_dirty(&D->b) && doc_save(D, D->path) < 0) return;
    char dir[ZPATH_MAX], cmd[160], n[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", D->path);
    char *s = strrchr(dir, '/');
    if (s && s != dir) *s = 0; else strcpy(dir, "/");
    const char *f = base_of(D->path);
    char md[ZPATH_MAX];
    /* (the names are the shell's $1 and $2, never part of its text: a name may hold any character) */
    const char *run;
    snprintf(n, sizeof n, "%s", f);
    char *d = strrchr(n, '.');
    if (make_dir(D->path, md)) { run = "cd \"$1\" && make run"; f = md; }
    else if (lang_is("c") && d) { *d = 0; run = "tcc -o \"./$2\" \"./$1\" && \"./$2\""; }
    else if (lang_is("lua")) run = "lua \"./$1\"";
    else if (lang_is("asm")) { say("Run an assembler program through its Makefile"); return; }
    else run = "sh \"./$1\"";
    snprintf(cmd, sizeof cmd, "%s; echo; echo '[ended: Return closes]'; read x", run);
    char *av[] = { "/bin/zenith-term", "-e", "/bin/sh", "-c", cmd, "sh", (char *)f, n, 0 };
    char cwd[ZPATH_MAX];
    int back = sys_getcwd(cwd, sizeof cwd) >= 0;
    sys_chdir(dir);
    int pid = sys_spawn(av[0], av, 0);
    if (back) sys_chdir(cwd);
    say(pid < 0 ? "The terminal could not start" : "Running in a terminal window");
}
/* (D74 6.3) Debug: `make debug` where a Makefile is, else the lone C file built with -g and zenith-debug on it */
static void debug_it(void)
{
    if (!D->path[0]) { say("Save the file first (it has no name)"); return; }
    if (eb_dirty(&D->b) && doc_save(D, D->path) < 0) return;
    char dir[ZPATH_MAX], md[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", D->path);
    char *s = strrchr(dir, '/');
    if (s && s != dir) *s = 0; else strcpy(dir, "/");
    const char *f = base_of(D->path);
    if (make_dir(D->path, md)) {
        char *av[] = { "/bin/make", "debug", 0 };
        start_job(av, md, 1);
        say("make debug: the program opens in zenith-debug");
        return;
    }
    if (!lang_is("c")) { say("Debug needs a Makefile with a debug target, or a C file"); return; }
    char n[ZPATH_MAX];
    snprintf(n, sizeof n, "%s", f);
    char *d = strrchr(n, '.');
    if (d) *d = 0;
    if (!d) { say("A C file's name ends in .c"); return; }
    char *av[] = { "/bin/sh", "-c", "tcc -g -o \"./$2\" \"./$1\" && exec zenith-debug \"./$2\"", "sh", (char *)f, n, 0 };
    start_job(av, dir, 1);
    say("Building with -g, then zenith-debug");
}
/* (D74 4) Build -> New Zenith app: a folder and the app's name in the chooser, zenith-new there, its main.c opened */
static void after_new_app(const char *p)
{
    if (!p) return;
    char dir[ZPATH_MAX], name[64], cwd[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", p);
    char *s = strrchr(dir, '/');
    if (!s) return;
    snprintf(name, sizeof name, "%s", s + 1);
    if (s == dir) strcpy(dir, "/"); else *s = 0;
    char *av[] = { "/bin/zenith-new", name, 0 };
    int back = sys_getcwd(cwd, sizeof cwd) >= 0;
    sys_chdir(dir);
    int pid = sys_spawn(av[0], av, 0), st = pid < 0 ? -1 : sys_wait(pid);
    if (back) sys_chdir(cwd);
    if (st != 0) {
        if (pid < 0) say("zenith-new is missing (the package zenith-dev)");
        else say("zenith-new refused the name %s (letters, digits, - and _; not an existing folder)", name);
        return;
    }
    char m[ZPATH_MAX + 80];
    snprintf(m, sizeof m, "%s/%s/main.c", strcmp(dir, "/") ? dir : "", name);
    open_path(m, 0);
    say("A new Zenith app: F7 builds it, F5 runs it, Shift-F7 debugs it");
}
static void new_app(void)
{
    char dir[ZPATH_MAX];
    const char *h = getenv("HOME");
    if (D->path[0]) {
        snprintf(dir, sizeof dir, "%s", D->path);
        char *s = strrchr(dir, '/');
        if (s && s != dir) *s = 0; else strcpy(dir, "/");
    } else
        snprintf(dir, sizeof dir, "%s", h && *h ? h : "/");
    zt_choose("New Zenith app (a folder of this name)", dir, "myapp", 1, after_new_app);
}
/* an output line's place: FILE:LINE: -> 1 (the path made whole against the build's folder) */
static int out_place(int i, char *path, int *line)
{
    const char *t = outl[i], *c = strchr(t, ':');
    if (!c || c == t || !(c[1] >= '0' && c[1] <= '9')) return 0;
    int k = (int)(c - t);
    while (k > 0 && t[k - 1] == ' ') k--;
    const char *f = t;
    while (*f == ' ') f++, k--;
    if (k <= 0 || k >= ZPATH_MAX - 2) return 0;
    if (f[0] == '/') snprintf(path, ZPATH_MAX, "%.*s", k, f);
    else snprintf(path, ZPATH_MAX, "%s/%.*s", bdir, k, f);
    *line = atoi(c + 1);
    return *line > 0;
}
static void err_go(int i)
{
    char p[ZPATH_MAX];
    int line;
    if (i < 0 || i >= nout || !out_place(i, p, &line)) return;
    oerr = i;
    struct ustat st;
    if (sys_stat(p, &st) < 0) { say("%s: no such file", p); return; }
    open_path(p, line);
    if (verbose) dprintf(1, "zenith-edit: error: %s line %d\n", base_of(p), line);
    moved(0);
}
static void err_step(int d)
{
    char p[ZPATH_MAX];
    int line;
    for (int i = oerr + d, k = 0; k < nout; k++, i += d) {
        if (i < 0) i = nout - 1;
        if (i >= nout) i = 0;
        if (out_place(i, p, &line)) { err_go(i); return; }
    }
    say("No errors in the output");
}

/* ================================================================ keys and menus */
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_SUP, A_SDOWN, A_SLEFT, A_SRIGHT, A_WLEFT, A_WRIGHT, A_SWLEFT,
       A_SWRIGHT, A_HOME, A_END, A_PGUP, A_PGDN, A_TOP, A_BOTTOM, A_RETURN, A_BS, A_DEL, A_TAB, A_UNTAB, A_ALL, A_COPY,
       A_CUT, A_PASTE, A_UNDO, A_REDO, A_SAVE, A_SAVEAS, A_OPEN, A_NEW, A_CLOSE, A_QUIT, A_FIND, A_REPLACE, A_NEXT,
       A_PREV, A_GOTO, A_WRAP, A_NUMBERS, A_NEXTTAB, A_PREVTAB, A_BUILD, A_RUN, A_RUNTERM, A_NEXTERR, A_PREVERR,
       A_HELP, A_CANCEL, A_DELWORD, A_DEBUG, A_NEWAPP, A_N };
static const char *const actname[A_N] = {
    "none", "up", "down", "left", "right", "select-up", "select-down", "select-left", "select-right", "word-left",
    "word-right", "select-word-left", "select-word-right", "line-start", "line-end", "page-up", "page-down",
    "file-start", "file-end", "newline", "backspace", "delete", "indent", "unindent", "select-all", "copy", "cut",
    "paste", "undo", "redo", "save", "save-as", "open", "new", "close", "quit", "find", "replace", "find-next",
    "find-previous", "go-to-line", "wrap", "line-numbers", "next-tab", "previous-tab", "build", "run",
    "run-in-terminal", "next-error", "previous-error", "help", "cancel", "delete-word", "debug", "new-zenith-app" };
static const char defaults[] =
    "# zenith-edit's keys (docs/man/zenith-edit.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "# Letters typed without a key of their own are inserted.\n[main]\n"
    "<Up> up\n<Down> down\n<Left> left\n<Right> right\n<S-Up> select-up\n<S-Down> select-down\n<S-Left> select-left\n"
    "<S-Right> select-right\n<C-Left> word-left\n<C-Right> word-right\n<C-S-Left> select-word-left\n"
    "<C-S-Right> select-word-right\n<M-Left> line-start\n<M-Right> line-end\n<M-Up> page-up\n<M-Down> page-down\n"
    "<C-Up> file-start\n<C-Down> file-end\n<Return> newline\n<BS> backspace\n<Del> delete\n<Tab> indent\n"
    "<S-Tab> unindent\n<C-a> select-all\n<C-c> copy\n<C-x> cut\n<C-v> paste\n<C-z> undo\n<C-y> redo\n<C-s> save\n"
    "<F2> save\n<C-o> open\n<C-n> new\n<C-w> close\n<C-q> quit\n<C-f> find\n<C-r> replace\n<F3> find-next\n"
    "<S-F3> find-previous\n<C-h> replace\n<C-Tab> next-tab\n<C-g> go-to-line\n<F9> wrap\n<F10> line-numbers\n<F6> next-tab\n<S-F6> previous-tab\n"
    "<F7> build\n<F5> run\n<S-F5> run-in-terminal\n<F8> next-error\n<S-F8> previous-error\n<F1> help\n<Help> help\n"
    "<Esc> cancel\n<C-d> delete-word\n<S-F7> debug\n";
static const struct tool tools[NTOOL] = {
    { "file", "New (Ctrl-N)", A_NEW }, { "folder-open", "Open (Ctrl-O)", A_OPEN }, { "disk", "Save (Ctrl-S)", A_SAVE },
    { "search", "Find (Ctrl-F)", A_FIND }, { "editor", "Replace (Ctrl-H)", A_REPLACE },
    { "package", "Build (F7)", A_BUILD }, { "program", "Run (F5)", A_RUN } };
static struct kbind binds[96];
static struct keyset K = { actname, A_N, binds, 0, 96, "" };
static void help(void);
static void act(int a)
{
    u32 n = eb_len(&D->b), l;
    if (a != A_FIND && a != A_REPLACE && a != A_NEXT && a != A_PREV && a != A_CANCEL) msg[0] = 0;
    switch (a) {
    case A_UP: case A_SUP: vmove(-1, a == A_SUP); return;
    case A_DOWN: case A_SDOWN: vmove(1, a == A_SDOWN); return;
    case A_PGUP: vmove(-(nrow - 1), 0); return;
    case A_PGDN: vmove(nrow - 1, 0); return;
    case A_LEFT: if (has_sel()) { u32 x, y; sel_range(&x, &y); D->cur = x; } else D->cur = prev_char(D->cur); break;
    case A_RIGHT: if (has_sel()) { u32 x, y; sel_range(&x, &y); D->cur = y; } else D->cur = next_char(D->cur); break;
    case A_SLEFT: D->cur = prev_char(D->cur); D->want = -1; moved(1); return;
    case A_SRIGHT: D->cur = next_char(D->cur); D->want = -1; moved(1); return;
    case A_WLEFT: D->cur = word_left(D->cur); break;
    case A_WRIGHT: D->cur = word_right(D->cur); break;
    case A_SWLEFT: D->cur = word_left(D->cur); D->want = -1; moved(1); return;
    case A_SWRIGHT: D->cur = word_right(D->cur); D->want = -1; moved(1); return;
    case A_HOME: {
        l = eb_line(&D->b, D->cur);
        u32 s = eb_start(&D->b, l), p = s;      /* the first non-space, then the line's start */
        while (p < eb_end(&D->b, l) && (eb_at(&D->b, p) == ' ' || eb_at(&D->b, p) == '\t')) p++;
        D->cur = D->cur == p ? s : p;
        break;
    }
    case A_END: D->cur = eb_end(&D->b, eb_line(&D->b, D->cur)); break;
    case A_TOP: D->cur = 0; break;
    case A_BOTTOM: D->cur = n; break;
    case A_RETURN: newline(); return;
    case A_BS:
        if (!del_sel() && D->cur > 0) {
            u32 p = prev_char(D->cur);
            edited_at(p);
            eb_delete(&D->b, p, D->cur - p, D->cur);
            D->cur = D->anc = p;
            layout();
        }
        D->want = -1;
        moved(0);
        return;
    case A_DEL:
        if (!del_sel() && D->cur < n) {
            edited_at(D->cur);
            eb_delete(&D->b, D->cur, next_char(D->cur) - D->cur, D->cur);
            layout();
        }
        moved(0);
        return;
    case A_DELWORD: {
        u32 e = word_right(D->cur);
        if (e > D->cur) { edited_at(D->cur); eb_delete(&D->b, D->cur, e - D->cur, D->cur); layout(); }
        moved(0);
        return;
    }
    case A_TAB: tab_key(0); return;
    case A_UNTAB: tab_key(1); return;
    case A_ALL: D->anc = 0; D->cur = n; moved(1); return;
    case A_COPY: copy_sel(0); return;
    case A_CUT: copy_sel(1); layout(); return;
    case A_PASTE: paste(); return;
    case A_UNDO: undo(0); return;
    case A_REDO: undo(1); return;
    case A_SAVE: save(0); return;
    case A_SAVEAS: save_as(0); return;
    case A_OPEN: chooser_open(); return;
    case A_NEW: if (doc_new()) lang_pick(D); return;
    case A_CLOSE: close_tab(0); return;
    case A_QUIT: quit_all(0); return;
    case A_FIND: bar_open(1); return;
    case A_REPLACE: bar_open(2); return;
    case A_GOTO: bar_open(3); return;
    case A_NEXT: find_go(0, 0); return;
    case A_PREV: find_go(1, 0); return;
    case A_WRAP: wrap = !wrap; D->hx = 0; D->tsub = 0; settings_save(); dirty = 1; menus(); say(wrap ? "Word wrap on" : "Word wrap off"); moved(1); return;
    case A_NUMBERS: numbers = !numbers; settings_save(); dirty = 1; menus(); return;
    case A_NEXTTAB: if (ndoc > 1) { cd = (cd + 1) % ndoc; dirty = 1; } return;
    case A_PREVTAB: if (ndoc > 1) { cd = (cd + ndoc - 1) % ndoc; dirty = 1; } return;
    case A_BUILD: build(0); return;
    case A_RUN: if (bpid >= 0 && brun) stop_job(); else build(1); return;
    case A_RUNTERM: run_in_term(); return;
    case A_DEBUG: debug_it(); return;
    case A_NEWAPP: new_app(); return;
    case A_NEXTERR: err_step(1); return;
    case A_PREVERR: err_step(-1); return;
    case A_HELP: help(); return;
    case A_CANCEL:
        if (bar) bar_close();
        else if (bpid >= 0) stop_job();
        else if (has_sel()) { D->anc = D->cur; }
        else if (outon) { outon = 0; dirty = 1; }
        else quit_all(0);       /* (nothing to cancel: the window closes, asking first for unsaved changes) */
        return;
    default: return;
    }
    D->want = -1;
    moved(0);
}
static void bar_key(int k, const struct dpyev *e)
{
    char *t = bfield == 1 ? fstr : bfield == 2 ? rstr : gstr;
    int was_sel = bsel;
    bsel = 0;
    int cap = bfield == 3 ? (int)sizeof gstr : (int)sizeof fstr, l = (int)strlen(t);
    if (k == 27) { bar_close(); return; }
    if (k == 9) { if (bar == 2) bfield = bfield == 1 ? 2 : 1; return; }
    if (k == 13) {
        if (bfield == 3) { goto_line(); bar_close(); }
        else if (bfield == 2) replace_one();
        else find_go(0, 0);
        return;
    }
    if (k == KM_UP || k == KM_SF1 + 2) { find_go(1, 0); return; }
    if (k == KM_DOWN || k == KM_F1 + 2) { find_go(0, 0); return; }
    if ((k == 8 || k == 127) && was_sel && bfield == 1) {
        t[0] = 0;
    } else if (k == 8 || k == 127) {
        if (l > 0) { while (l > 0 && ((u8)t[--l] & 0xC0) == 0x80) ; t[l] = 0; }
    } else {
        int n = 0;
        while (n < 4 && e->ch[n]) n++;
        if (!n || (u8)e->ch[0] < 0x20 || e->ch[0] == 0x7F) {
            const struct kbind *b = keys_find(&K, k, 0);     /* (the editor's keys that make sense here) */
            if (b && (b->act == A_REPLACE || b->act == A_FIND || b->act == A_GOTO || b->act == A_SAVE ||
                      b->act == A_QUIT || b->act == A_HELP))
                act(b->act);
            return;
        }
        if (bfield == 3 && (e->ch[0] < '0' || e->ch[0] > '9')) return;
        if (was_sel && bfield == 1) { t[0] = 0; l = 0; }
        if (l + n < cap) { memcpy(t + l, e->ch, (u32)n); t[l + n] = 0; }
    }
    if (bfield == 1) {                  /* incremental: from where the find began */
        if (fstr[0]) find_go(0, 1);
        else { D->cur = D->anc = fstart; moved(0); }
    }
}
static int prefix;
static void key(const struct dpyev *e)
{
    if (e->code & 0x80)
        return;
    int k = keys_code(e), d = keys_wheel(e);
    if (d) {                            /* (D135) the text scrolls, the cursor stays */
        u32 nl = eb_lines(&D->b);
        if (d < 0) D->top = D->top > (u32)-d ? D->top + d : 0;
        else if (nl > (u32)nrow) D->top = D->top + d < nl ? D->top + d : nl - 1;
        D->tsub = 0;
        if (verbose) dprintf(1, "zenith-edit: wheel: line %u on top\n", D->top + 1);
        return;
    }
    if (!k) return;
    key_t = sys_ticks();
    if (bar && bfield) { bar_key(k, e); return; }
    const struct kbind *b = 0;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return; }
    else b = keys_find(&K, k, 0);
    if (b && b->act) {
        act(b->act);
        return;
    }
    int n = 0;
    while (n < 4 && e->ch[n]) n++;
    if (n && (u8)e->ch[0] >= 0x20 && e->ch[0] != 0x7F && !(e->qual & GQ_CTRL))
        insert((const char *)e->ch, (u32)n, 1);
}
static void menus(void)
{
    if (win < 0) return;
    char m[2400];
    int n = snprintf(m, sizeof m, "File\tNew\x05" "Ctrl-N\tOpen...\x05" "Ctrl-O\tRecent");
    n += recent_items(m + n, (int)sizeof m - 500 - n);     /* (what follows takes 460) */
    n += snprintf(m + n, sizeof m - (u32)n, "\t\x04-\tSave\x05" "Ctrl-S\tSave as...\tClose\x05" "Ctrl-W\t\x04-\tQuit\x05"
                  "Ctrl-Q\nEdit\tUndo\x05" "Ctrl-Z\tRedo\x05" "Ctrl-Y\t\x04-\tCut\x05" "Ctrl-X\tCopy\x05" "Ctrl-C\tPaste\x05"
                  "Ctrl-V\tSelect all\x05" "Ctrl-A\t\x04-\tFind...\x05" "Ctrl-F\tReplace...\x05" "Ctrl-R\tFind next\x05"
                  "F3\tGo to line...\x05" "Ctrl-G\nView\t%cWord wrap\x05" "F9\t%cLine numbers\x05" "F10\t%cCurrent line\t"
                  "Tab width\x06%c2\x06%c4\x06%c8\t%cSpaces for tabs\nBuild\tBuild\x05" "F7\tRun\x05" "F5\tRun in a terminal"
                  "\x05" "Shift-F5\t\x04-\tNext error\x05" "F8\tPrevious error\x05" "Shift-F8\tShow the output\t\x04-\t"
                  "Debug\x05" "Shift-F7\tNew Zenith app...\n",
                  wrap ? 3 : 2, numbers ? 3 : 2, curline ? 3 : 2, tabw == 2 ? 3 : 2, tabw == 4 ? 3 : 2,
                  tabw == 8 ? 3 : 2, spaces ? 3 : 2);
    dpy_menu(win, m, n);
}
static void menu_pick(int m, int item, int sub)
{
    static const u8 file[] = { A_NEW, A_OPEN, 0, 0, A_SAVE, A_SAVEAS, A_CLOSE, 0, A_QUIT },
                    edit[] = { A_UNDO, A_REDO, 0, A_CUT, A_COPY, A_PASTE, A_ALL, 0, A_FIND, A_REPLACE, A_NEXT, A_GOTO },
                    bld[] = { A_BUILD, A_RUN, A_RUNTERM, 0, A_NEXTERR, A_PREVERR };
    if (m == 0 && item == 2) {          /* Recent */
        if (recent_at(sub)) open_path(recent_at(sub), 0);
        return;
    }
    if (m == 0 && item < (int)sizeof file && file[item]) act(file[item]);
    else if (m == 1 && item < (int)sizeof edit && edit[item]) act(edit[item]);
    else if (m == 2) {
        if (item == 0) act(A_WRAP);
        else if (item == 1) act(A_NUMBERS);
        else if (item == 2) { curline = !curline; settings_save(); dirty = 1; menus(); }
        else if (item == 3 && sub >= 0 && sub < 3) { tabw = sub == 0 ? 2 : sub == 1 ? 4 : 8; settings_save(); dirty = 1; menus(); }
        else if (item == 4) { spaces = !spaces; settings_save(); menus(); dirty = 1; }
    } else if (m == 3) {
        if (item < (int)sizeof bld && bld[item]) act(bld[item]);
        else if (item == 6) { outon = !outon; dirty = 1; }
        else if (item == 8) act(A_DEBUG);
        else if (item == 9) act(A_NEWAPP);
    }
}
static const char *help_item(struct zt_w *w, int i)
{
    (void)w;
    static char b[64];
    if (i < 0 || i >= K.n) return 0;
    char k1[12], k2[12];
    keys_name(K.b[i].k1, k1);
    k2[0] = 0;
    if (K.b[i].k2) keys_name(K.b[i].k2, k2);
    snprintf(b, sizeof b, "%-12s %s", strcat(k1, k2), K.b[i].act < A_N ? actname[K.b[i].act] : "?");
    return b;
}
static void help_close(struct zt_win *z) { (void)z; if (helpw) zt_close(helpw); helpw = 0; }
static void help_key(struct zt_win *z, int k) { if (k == 27 || k == 'q') help_close(z); }
static void help(void)
{
    if (helpw) return;
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head("Editor keys"));
    struct zt_w *l = zt_add(box, zt_list(K.n, help_item, 0));
    l->flags |= ZWF_GROW | ZWF_FILL;
    l->sw = (short)zt_px(90);
    l->sh = (short)zt_px(80);
    zt_add(box, zt_label("~/.config/zenith-edit/keys changes them. Esc closes this."))->flags |= ZWF_DIM | ZWF_SMALL;
    helpw = zt_window("zenith-edit keys", box, 0, 0);
    if (helpw) { helpw->close = help_close; helpw->key = help_key; }
}

/* ================================================================ the mouse, drops */
static int in_text(int x, int y) { return x >= gut && x < W - sbw && y >= ty0 && y < ty0 + nrow * lh; }
static void select_unit(u32 p, int unit)        /* a double click: the word; a triple: the line */
{
    if (unit == 2) {
        u32 a = p, b = p, n = eb_len(&D->b);
        while (a > 0 && is_word((u8)eb_at(&D->b, a - 1))) a--;
        while (b < n && is_word((u8)eb_at(&D->b, b))) b++;
        if (a == b && b < n) b = next_char(b);
        D->anc = a, D->cur = b;
    } else {
        u32 l = eb_line(&D->b, p);
        D->anc = eb_start(&D->b, l);
        D->cur = l + 1 < eb_lines(&D->b) ? eb_start(&D->b, l + 1) : eb_len(&D->b);
    }
}
static void act(int a);
static void click(const struct dpyev *e)
{
    int x = e->x, y = e->y, down = !(e->code & 0x80), b = e->code & 0x7F;
    if (ov == 2 && down) {              /* the context menu: an item, or a click elsewhere closes it */
        int i = x >= ox && x < ox + ow && y >= oy + U && y < oy + oh - U ? (y - oy - U) / zt_th.row : -1;
        ov_close();
        static const u8 ca[6] = { A_UNDO, A_CUT, A_COPY, A_PASTE, A_ALL, A_FIND };
        if (i >= 0 && i < 6) act(ca[i]);
        return;
    }
    if (ov == 1) ov_close();
    if (b == 2 && down && in_text(x, y)) {      /* the right button in the text: the context menu */
        u32 p = pos_at(x, y), a0, b0;
        sel_range(&a0, &b0);
        if (p < a0 || p > b0) { D->cur = D->anc = p; moved(0); }
        ov_open(2, x, y);
        return;
    }
    if (b != 1) return;
    if (!down) { mdown = 0; sbdrag = -1; return; }
    if (y < tbh && x >= tools_x()) {   /* a tool */
        int i = (x - tools_x()) / (zt_th.control + U / 2);
        if (i >= 0 && i < NTOOL) act(tools[i].act);
        return;
    }
    if (y < tbh) {                      /* a tab */
        int tx = U;
        for (int i = 0; i < ndoc; i++) {
            char t[80];
            int n = snprintf(t, sizeof t, "%s%s", doc_name(docs[i]), eb_dirty(&docs[i]->b) ? " *" : "");
            int w = zt_textw(ZF_UI, t, n) + 6 * U;
            if (x >= tx && x < tx + w) { cd = i; dirty = 1; return; }
            tx += w;
        }
        return;
    }
    if (bar && y >= H - sth - bbh && y < H - sth) {     /* the bar: a field or a button */
        int ch = zt_th.control, r = (y - (H - sth - bbh) - U) / (ch + U), f = bar == 3 ? 3 : r + 1;
        int fx = 2 * U + labw(), fwid = W / 2 - fx;
        if (fwid < 40 * U) fwid = W - fx - 50 * U > 20 * U ? W - fx - 50 * U : 20 * U;
        if (x < fx + fwid) { bfield = f; return; }
        int bx = fx + fwid + 2 * U;
        static const char *const b1[3] = { "Previous", "Next", "Aa" }, *const b2[2] = { "Replace", "All" };
        for (int i = 0; i < (f == 1 ? 3 : f == 2 ? 2 : 0); i++) {
            const char *bt = f == 1 ? b1[i] : b2[i];
            int bw = zt_textw(ZF_BOLD, bt, (int)strlen(bt)) + 4 * U;
            if (x >= bx && x < bx + bw) {
                if (f == 1) { if (i == 0) find_go(1, 0); else if (i == 1) find_go(0, 0); else fcase = !fcase; }
                else { if (i == 0) replace_one(); else replace_all(); }
                return;
            }
            bx += bw + U;
        }
        return;
    }
    if (outon && y >= H - sth - bbh - oph && y < H - sth - bbh) {   /* an output line */
        int rh = zt_font[ZF_SMALL].height + 1, i = otop + (y - (H - sth - bbh - oph) - U) / rh;
        if (i >= 0 && i < nout) err_go(i);
        return;
    }
    if (x >= W - sbw && y >= ty0 && y < ty0 + th) {      /* the scroll bar: the thumb held, or a page */
        u32 nl = eb_lines(&D->b), pg = nrow > 2 ? (u32)nrow - 1 : 1;
        int ty, len = sb_geom(&ty);
        if (!len) return;
        if (y >= ty && y < ty + len) { sbdrag = y - ty; return; }
        if (y < ty) D->top = D->top > pg ? D->top - pg : 0;
        else D->top = D->top + pg < nl ? D->top + pg : nl - 1;
        D->tsub = 0;
        return;
    }
    if (!in_text(x, y)) return;
    if (bar) bfield = 0;
    u32 p = pos_at(x, y);
    u32 now = sys_ticks();
    int near = x - mlast_x < 5 && mlast_x - x < 5 && y - mlast_y < 5 && mlast_y - y < 5;
    mclicks = e->arg == 2 ? 2 : (mclicks == 2 && near && now - mlast_t < 50) ? 3 : 1;
    mlast_t = now, mlast_x = x, mlast_y = y;
    if (mclicks >= 2) { select_unit(p, mclicks); msa = D->anc; msb = D->cur; }
    else {
        D->cur = p;
        if (!(e->qual & (GQ_LSHIFT | GQ_RSHIFT))) D->anc = p;
    }
    D->want = -1;
    mdown = 1;
    moved(1);
}
static void motion(const struct dpyev *e)
{
    int th2 = e->y < tbh && e->x >= tools_x() ? (e->x - tools_x()) / (zt_th.control + U / 2) : -1;
    if (th2 >= NTOOL) th2 = -1;
    if (th2 != thot) {                  /* (the toolbar's hover; its tooltip after a moment) */
        thot = th2;
        thot_t = sys_ticks();
        if (ov == 1) ov_close();
    }
    if (ov == 2) {
        int i = e->x >= ox && e->x < ox + ow && e->y >= oy + U && e->y < oy + oh - U ? (e->y - oy - U) / zt_th.row : -1;
        if (i >= 6) i = -1;
        if (i != ohot) { ohot = i; draw_overlay(); }
        return;
    }
    if (sbdrag >= 0) {
        int ty, len = sb_geom(&ty);
        long nl = (long)eb_lines(&D->b), t;
        if (!len || !(e->qual & GQ_LBUTTON)) { sbdrag = -1; return; }
        t = th > len ? (long)(e->y - sbdrag - ty0) * (nl - 1) / (th - len) : 0;
        D->top = t < 0 ? 0 : t > nl - 1 ? (u32)(nl - 1) : (u32)t;
        D->tsub = 0;
        return;
    }
    if (!mdown || !(e->qual & GQ_LBUTTON)) { mdown = 0; return; }
    int y = e->y;
    if (y < ty0) { vmove(-1, 1); return; }      /* (beyond the text: it scrolls) */
    if (y >= ty0 + nrow * lh) { vmove(1, 1); return; }
    u32 p = pos_at(e->x, y);
    if (mclicks >= 2) {                 /* (whole words or lines from the first) */
        select_unit(p, mclicks);
        u32 ua = D->anc, ub = D->cur;
        if (ua < msa) D->anc = msb, D->cur = ua;
        else D->anc = msa, D->cur = ub;
    } else
        D->cur = p;
    moved(1);
}
static void drop_event(const struct dpyev *e)
{
    if (e->code != DROP_DROP) return;
    struct dpydnd q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    char *buf = malloc(DPY_DNDMAX + 1);
    if (!buf) return;
    q.data = (unsigned)buf;
    q.len = DPY_DNDMAX;
    int r = dpy_call(DPY_DND, DND_GET, e->arg, (unsigned)&q, 0);
    if (r >= 0 && !strcmp(q.type, DND_PATHS)) {
        buf[r] = 0;
        for (char *l = buf, *nl; l && *l; l = nl) {
            nl = strchr(l, '\n');
            if (nl) *nl++ = 0;
            if (l[0] == '/') {
                if (verbose) dprintf(1, "zenith-edit: dropped %s\n", l);
                open_path(l, 0);
            }
        }
    }
    free(buf);
}

static int event(struct dpyev *e)
{
    if (e->type == EV_KEY || e->type == EV_BUTTON || e->type == EV_FOCUS || e->type == EV_MENU)
        act_t = sys_ticks();            /* (the cursor blinks again) */
    if (e->win != (unsigned)win || win < 0)
        return 0;
    switch (e->type) {
    case EV_EXPOSE: zt_dmg_add(&dmg, e->x, e->y, e->w, e->h); break;
    case EV_RESIZE: W = e->w; H = e->h; dirty = 1; break;
    case EV_FOCUS: active = e->arg; break;
    case EV_ENTER: if (!e->arg) { thot = -1; if (ov == 1) ov_close(); } break;
    case EV_KEY: if (ov && !(e->code & 0x80)) { ov_close(); if (keys_code(e) == 27) break; } key(e); break;
    case EV_BUTTON: click(e); break;
    case EV_MOTION: motion(e); break;
    case EV_DROP: drop_event(e); break;
    case EV_CLOSE: quit_all(0); break;
    case EV_MENU: menu_pick(e->code, e->arg & 0xFF, (e->arg >> 8) - 1); break;
    }
    return 1;
}
static void theme_changed(void) { dirty = 1; }

static const char USAGE[] = "usage: zenith-edit [-v] [-n] [+LINE] [FILE...]\n       zenith-edit -K\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, line = 0, fresh = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) {
        dprintf(1, "%s", defaults);
        return 0;
    }
    for (; a < argc && (argv[a][0] == '-' || argv[a][0] == '+') && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) verbose++;
        else if (!strcmp(argv[a], "-n")) fresh = 1;
        else if (argv[a][0] == '+' && atoi(argv[a] + 1) > 0) line = atoi(argv[a] + 1);
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    const char *h = getenv("HOME");
    snprintf(cfgdir, sizeof cfgdir, "%s/.config/zenith-edit", h ? h : "");
    int r = zt_open("zenith-edit");
    if (r < 0) {
        dprintf(2, "zenith-edit: the display server: %s\n", zstrerror(r) ? zstrerror(r) : "not reachable");
        return 1;
    }
    if (keys_load(&K, defaults, sizeof defaults - 1, "zenith-edit") && verbose)
        dprintf(1, "zenith-edit: wrote ~/.config/zenith-edit/keys\n");
    if (K.bad[0])
        dprintf(2, "zenith-edit: keys: %s\n", K.bad);
    settings_read();
    recent_load("zenith-edit");
    W = dpy_w >= 800 ? 600 * zt_th.q / 2 : dpy_w - 24;
    H = dpy_h >= 600 ? 420 * zt_th.q / 2 : dpy_h - (dpy_h < 300 ? 84 : 110);
    session_read(&W, &H, 0);
    if (W > dpy_w - 16) W = dpy_w - 16;
    if (H > dpy_h - 80) H = dpy_h - 80 > 120 ? dpy_h - 80 : 120;
    if (!doc_new()) return 1;
    u32 t0 = sys_hrtime();
    win = dpy_window(WK_NORMAL, "Editor", -1, -1, W, H, WF_DROP | WF_MOTION | WF_RMB);
    if (win < 0) {
        dprintf(2, "zenith-edit: the window: %s\n", zstrerror(win) ? zstrerror(win) : "refused");
        return 1;
    }
    struct dpyinfo in;
    if (dpy_info(win, &in) == 0) {
        W = in.w;
        H = in.h;
    }
    zt_event_hook = event;
    zt_theme_hook = theme_changed;
    zt_lost_hook = theme_changed;
    layout();
    if (a < argc)
        for (; a < argc; a++) open_path(argv[a], line);
    else if (!fresh)
        session_read(&W, &H, 1);
    if (!D->syn) lang_pick(D);
    layout();
    show_cursor();
    menus();
    draw();
    if (verbose && dpy_info(win, &in) == 0)
        dprintf(1, "zenith-edit: window %d at %d,%d inside %dx%d, %d rows, %d files, shown in %u ms\n", win, in.ix, in.iy,
                W, H, nrow, ndoc, (sys_hrtime() - t0) / 709u);
    blink_t = act_t = sys_ticks();
    while (!quit) {
        /* (audit 2026-12-24, desktop-16: the loop woke four times a second for ever, and each time went through the
         * whole window's drawing: a fifth of a 14 MHz machine for a cursor.) It wakes when something is due: the
         * cursor's next blink while it blinks (ten seconds after the last key or click, then it stays on), a
         * message's end, a tool's hint; else it sleeps until an event. */
        u32 was = sys_ticks();
        int wait = -1;
        if (was - act_t < BLINK_FOR) wait = 53 - (int)(was - blink_t);
        if (msg[0] && bpid < 0 && (wait < 0 || wait > 100)) wait = 100;
        if (thot >= 0 && !ov && (wait < 0 || wait > 10)) wait = 10;
        if (wait >= 0 && wait < 1) wait = 1;
        if (bpid >= 0) {
            struct pollfd pf[2] = { { dpy_port(), POLLPORT | POLLRDBAND, 0 }, { bfd, POLLIN, 0 } };
            sys_evwait(pf, 2, 25);
            if (zt_step(0) < 0) break;
            job_poll();
        } else if (zt_step(wait) < 0)
            break;
        u32 now = sys_ticks();
        if (now - key_t < 50) {         /* (typing: the cursor stays on) */
            if (!blink_on) blink_on = 1;
            blink_t = now;
        } else if (now - act_t >= BLINK_FOR) {
            blink_on = 1;               /* (left alone: on, and still) */
        } else if (now - blink_t >= 53) {
            blink_on = !blink_on;
            blink_t = now;
        }
        if (msg[0] && (int)now - msg_t > 800 && bpid < 0) msg[0] = 0;
        if (thot >= 0 && !ov && now - thot_t > 40)
            ov_open(1, tools_x() + thot * (zt_th.control + U / 2), tbh + U / 2);
        if (D->top >= eb_lines(&D->b)) D->top = eb_lines(&D->b) - 1, D->tsub = 0;
        draw();
    }
    if (bpid >= 0) stop_job();
    if (verbose) dprintf(1, "zenith-edit: closed\n");
    zt_end();
    return 0;
}
