/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-archive: archives (DESIGN D71 12.2, docs/d71-zenith-tools.md; docs/man/zenith-archive.txt). A window that opens
 * tar, tar.gz, gz, zip, LhA and LZX archives (arcz.c over the system's readers), shows the members folder by folder
 * with a search, extracts all or the chosen ones (asking where, inline), adds files dropped on it and removes members
 * (zip, tar, tar.gz), drags members out to Files, and makes new archives. The long work runs as this program's own
 * command line in a child (-x, -a, -c, -d) whose progress lines the window reads, so the window always answers. */
#include "zx.h"
#include "zrun.h"
#include "arcz.h"
#include "arcread.h"
#include "../zt/zt.h"
#include "../keys.h"
#include <stdarg.h>

static const char USAGE[] =
    "usage: zenith-archive [-v] [-at X Y] [-size W H] [ARCHIVE]\n"
    "       zenith-archive -l ARCHIVE\n"
    "       zenith-archive -x ARCHIVE [-C DIR] [-f] [-P] [NAME...]\n"
    "       zenith-archive -c|-a ARCHIVE [-P] FILE...\n"
    "       zenith-archive -d ARCHIVE [-P] NAME...\n"
    "       zenith-archive -K\n";
#define ME "zenith-archive"

void *arc_alloc(unsigned long n)
{
    void *p = malloc(n);
    if (p) memset(p, 0, n);
    return p;
}
void arc_free(void *p) { free(p); }

/* ================================================================ the command line's work (also the window's child) */
static int progress_lines, cancelled;
static unsigned long done_bytes, total_bytes, last_said;
static int say_progress(unsigned long n)
{
    done_bytes += n;
    if (progress_lines && done_bytes - last_said >= 32768) {
        last_said = done_bytes;
        dprintf(1, "P %lu %lu\n", done_bytes, total_bytes);
    }
    return !cancelled;
}
static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static int is_dir(const char *p) { struct ustat st; return sys_stat(p, &st) == 0 && (st.mode & 0170000) == 0040000; }

/* the selection: no names = everything; a name also takes what is below it */
static char **want;
static int nwant;
static int wanted(const char *n)
{
    if (!nwant) return 1;
    for (int i = 0; i < nwant; i++) {
        u32 l = strlen(want[i]);
        while (l > 1 && want[i][l - 1] == '/') l--;
        if (!strncmp(n, want[i], l) && (!n[l] || n[l] == '/')) return 1;
    }
    return 0;
}

struct outf { int fd, failed; };
static int writefn(void *ctx, const void *b, long n)
{
    struct outf *o = ctx;
    while (n > 0) {
        int r = sys_write(o->fd, b, (u32)n);
        if (r <= 0) { o->failed = 1; return 0; }
        b = (const char *)b + r;
        n -= r;
    }
    return 1;
}
/* the folders on the way to path below root, made; a link or a file on the way is refused -> 0, -errno */
static int mkparents(char *path, u32 rootlen, int all)
{
    for (char *q = path + rootlen + 1;; q++) {
        char c = *q;
        if (c != '/' && c) continue;
        if (!c && !all) break;
        *q = 0;
        struct ustat st;
        int r = 0;
        if (sys_lstat(path, &st) == 0) { if ((st.mode & 0170000) != 0040000) r = -ENOTDIR; }
        else if (sys_mkdir(path) < 0) r = -(zerrno ? zerrno : EACCES);
        *q = c;
        if (r) return r;
        if (!c) break;
    }
    return 0;
}
/* one member into dest/NAME (or the path to): never over a file without force, never through a link -> 0, < 0 */
static int x_member(struct azarc *a, const struct arcent *e, const char *dest, const char *to, int force, int lha)
{
    char *path = malloc(ZPATH_MAX + 260);
    if (!path) return -ENOMEM;
    u32 rl = strlen(dest);
    if (to) snprintf(path, ZPATH_MAX + 260, "%s", to);
    else if (rl + 1 + strlen(e->name) >= ZPATH_MAX) { free(path); return -ENAMETOOLONG; }
    else snprintf(path, ZPATH_MAX + 260, "%s/%s", dest, e->name);
    int r = mkparents(path, to ? (u32)(strrchr(path, '/') - path) : rl, e->isdir);
    if (r || e->isdir) { free(path); return r; }
    struct ustat st;
    if (sys_lstat(path, &st) == 0) {
        if (!force || (st.mode & 0170000) == 0040000) { free(path); return -EEXIST; }
        if (sys_unlink(path) < 0) { free(path); return -EACCES; }
    }
    struct outf o = { sys_open(path, O_WRONLY | O_CREAT | O_EXCL), 0 };
    if (o.fd < 0) { r = o.fd; free(path); return r; }
    struct arcsink s = { writefn, &o };
    r = az_extract(a, e, &s);
    sys_close(o.fd);
    if (r) { sys_unlink(path); r = o.failed ? -EIO : r; }
    else {
        u32 t = ((u32)e->days || e->mins || e->ticks) ? ((u32)e->days + 2922u) * 86400u + (u32)e->mins * 60u + (u32)e->ticks / 50u : 0;
        if (t) sys_utimes(path, zutc(t));  /* (a member's date is local time: arcz.c) */
        u32 m = e->aux2 & 0x10000 && (lha || a->kind == AZ_TAR || a->kind == AZ_TGZ) ? e->aux2 & 0777 :
                (e->prot & 8 ? 0 : 0444) | (e->prot & 4 ? 0 : 0200) | (e->prot & 2 ? 0 : 0111);
        sys_chmod(path, m ? m & 0777 : 0644);
    }
    free(path);
    return r;
}
static const char *member_refused(struct azarc *a, const struct arcent *e)
{
    if (!az_safe(e->name)) return "refused: the name leads out of the folder";
    if (a->kind != AZ_ZIP && e->method == AM_REFUSED) return "refused: a link, or a name that leads out";
    if (a->kind != AZ_ZIP && e->method == AM_OTHER) return "a kind of member this program does not unpack";
    return 0;
}

struct xctx { struct azarc *a; const char *dest; int force, nfail, nfiles, top; char first[64]; };
static int x_count(void *ctx, const struct arcent *e)
{
    struct xctx *x = ctx;
    if (!wanted(e->name)) return 1;
    total_bytes += e->size;
    char t[64];
    const char *s = strchr(e->name, '/');
    snprintf(t, sizeof t, "%.*s", s ? (int)(s - e->name) : 63, e->name);
    if (!x->top) { snprintf(x->first, sizeof x->first, "%s", t); x->top = 1; }
    else if (strcmp(t, x->first) || (!s && !e->isdir)) x->top = 2;
    if (!s && !e->isdir) x->top = 2;
    return 1;
}
static int x_one(void *ctx, const struct arcent *e)
{
    struct xctx *x = ctx;
    if (!wanted(e->name)) return 1;
    const char *why = member_refused(x->a, e);
    int r = why ? 0 : x_member(x->a, e, x->dest, 0, x->force, x->a->kind == AZ_LHA);
    if (why || r) {
        dprintf(2, "%s: %s: %s\n", ME, e->name, why ? why : r == -EEXIST ? "already there (kept)" : az_err(r));
        x->nfail++;
    } else if (!e->isdir) x->nfiles++;
    return !cancelled;
}
/* the folder an archive goes into by default: its own folder when everything is in one top folder, else a folder named
 * after it (without its endings) beside it */
static void default_dest(const char *arc, int one_top, char *out, int room)
{
    snprintf(out, (u32)room, "%s", arc);
    char *s = strrchr(out, '/');
    if (one_top) { if (s && s != out) *s = 0; else snprintf(out, (u32)room, "%s", s ? "/" : "."); return; }
    char *dot = strrchr(s ? s : out, '.');
    if (dot && dot > (s ? s + 1 : out)) {
        *dot = 0;
        char *d2 = strrchr(s ? s : out, '.');
        if (d2 && !strcmp(d2, ".tar")) *d2 = 0;
    } else
        snprintf(out + strlen(out), (u32)(room - (int)strlen(out)), ".d");
}
static int cmd_extract(const char *arc, const char *dest, int force)
{
    struct azarc a;
    int r = az_open(&a, arc);
    if (r) { dprintf(2, "%s: %s: %s\n", ME, arc, az_err(r)); return 2; }
    struct xctx x = { &a, 0, force, 0, 0, 0, "" };
    az_progress = 0;
    r = az_list(&a, x_count, &x);
    if (r) { dprintf(2, "%s: %s: %s\n", ME, arc, az_err(r)); az_close(&a); return 2; }
    char d[ZPATH_MAX];
    if (dest) snprintf(d, sizeof d, "%s", dest);
    else default_dest(arc, x.top == 1, d, sizeof d);
    if (!is_dir(d) && sys_mkdir(d) < 0) { dprintf(2, "%s: %s: %s\n", ME, d, zwhy("cannot make the folder")); az_close(&a); return 2; }
    x.dest = d;
    if (progress_lines) dprintf(1, "D %s\nP 0 %lu\n", d, total_bytes);
    az_progress = say_progress;
    r = az_list(&a, x_one, &x);
    az_close(&a);
    arc_freetables();
    if (progress_lines) dprintf(1, "P %lu %lu\n", done_bytes, total_bytes);
    if (r && r != ARC_ESTOP) { dprintf(2, "%s: %s: %s\n", ME, arc, az_err(r)); return 2; }
    if (progress_lines) dprintf(1, "E %d %d\n", x.nfiles, x.nfail);
    return x.nfail || r ? 1 : 0;
}
static int l_one(void *ctx, const struct arcent *e)
{
    struct azarc *a = ctx;
    const char *why = member_refused(a, e);
    u32 t = ((u32)e->days || e->mins || e->ticks) ? ((u32)e->days + 2922u) * 86400u + (u32)e->mins * 60u : 0;
    struct zdt z;
    zdate(t, &z);
    dprintf(1, "%9lu %9lu %04d-%02d-%02d %02d:%02d %s%s%s\n", e->size, e->packed, t ? z.year : 0, t ? z.mon : 0, t ? z.day : 0,
            t ? z.hour : 0, t ? z.min : 0, e->name, e->isdir ? "/" : "", why ? "  (refused)" : "");
    return 1;
}
static int cmd_list(const char *arc)
{
    struct azarc a;
    int r = az_open(&a, arc);
    if (!r) r = az_list(&a, l_one, &a);
    if (r) dprintf(2, "%s: %s: %s\n", ME, arc, az_err(r));
    if (a.fd >= 0) az_close(&a);
    return r ? 2 : 0;
}
/* -c, -a, -d: a new file beside the archive, the old members copied (less the removed and the replaced), the files
 * added, then renamed over it */
struct cctx { struct azw *w; struct azarc *a; char **add; int nadd, del, nfail; };
static int c_one(void *ctx, const struct arcent *e)
{
    struct cctx *c = ctx;
    if (c->del && wanted(e->name)) return 1;
    for (int i = 0; i < c->nadd; i++) {                 /* replaced by an added file (or folder) of the same name */
        const char *b = base(c->add[i]);
        u32 l = strlen(b);
        if (!strncmp(e->name, b, l) && (!e->name[l] || e->name[l] == '/')) return 1;
    }
    int r = azw_copy(c->w, c->a, e);
    if (r) { dprintf(2, "%s: %s: %s\n", ME, e->name, az_err(r)); c->nfail++; return r != ARC_EUNSUP && r != ARC_ECRC; }
    return !cancelled;
}
static unsigned long sizes(const char *p, int depth)
{
    struct ustat st;
    if (depth > 16 || sys_lstat(p, &st) < 0) return 0;
    if ((st.mode & 0170000) != 0040000) return (st.mode & 0170000) == 0100000 ? st.size : 0;
    char **n;
    int k = dir_list(p, &n);
    unsigned long t = 0;
    for (int i = 0; i < k; i++) {
        char *c = path_join(p, n[i]);
        if (c) t += sizes(c, depth + 1);
        free(c);
    }
    if (k >= 0) dir_free(n, k);
    return t;
}
static int cmd_write(int op, const char *arc, char **files, int n)
{
    int kind = az_kind_by_name(arc), level = -1;
    struct azarc a;
    int have = 0;
    if (op != 'c') {
        int r = az_open(&a, arc);
        if (r) { dprintf(2, "%s: %s: %s\n", ME, arc, az_err(r)); return 2; }
        have = 1;
        kind = a.kind;
        if (!az_writable(kind)) {
            dprintf(2, "%s: %s: %s archives are read only here (make a .zip with -c)\n", ME, arc, az_kind_word(kind));
            az_close(&a);
            return 2;
        }
        total_bytes = a.size;
    } else {
        struct ustat st;
        if (kind == AZ_NONE || kind == AZ_LHA || kind == AZ_LZX) {
            dprintf(2, "%s: %s: name it .zip, .tar, .tar.gz, .tgz or .gz\n", ME, arc);
            return 2;
        }
        if (sys_lstat(arc, &st) == 0) { dprintf(2, "%s: %s: already there\n", ME, arc); return 2; }
        if (kind == AZ_GZ && (n != 1 || is_dir(files[0]))) { dprintf(2, "%s: a .gz holds one file\n", ME); return 2; }
    }
    if (op != 'd') for (int i = 0; i < n; i++) total_bytes += sizes(files[i], 0);
    char tmp[ZPATH_MAX];
    snprintf(tmp, sizeof tmp, "%s%s", arc, op == 'c' ? "" : ".new");
    if (op != 'c') sys_unlink(tmp);
    struct azw *w = azw_open(tmp, kind, level);
    if (!w) { dprintf(2, "%s: %s: %s\n", ME, tmp, zwhy("cannot make the file")); if (have) az_close(&a); return 2; }
    if (progress_lines) dprintf(1, "P 0 %lu\n", total_bytes);
    az_progress = say_progress;
    struct cctx c = { w, &a, op == 'd' ? 0 : files, op == 'd' ? 0 : n, op == 'd', 0 };
    int r = 0;
    if (have) {
        if (op == 'd') { want = files; nwant = n; }
        r = az_list(&a, c_one, &c);
        if (r == ARC_ESTOP && !cancelled) r = 0;
    }
    for (int i = 0; !r && op != 'd' && i < n; i++) {
        char full[ZPATH_MAX];
        if (files[i][0] != '/' && sys_getcwd(full, sizeof full) >= 0) {
            u32 l = strlen(full);
            snprintf(full + l, sizeof full - l, "/%s", files[i]);
        } else snprintf(full, sizeof full, "%s", files[i]);
        u32 l = strlen(full);
        while (l > 1 && full[l - 1] == '/') full[--l] = 0;
        r = azw_file(w, base(full), full);
        if (r) dprintf(2, "%s: %s: %s\n", ME, azw_failed[0] ? azw_failed : files[i], az_err(r));
    }
    if (have) az_close(&a);
    arc_freetables();
    if (r || cancelled) { azw_abort(w); return cancelled ? 1 : 2; }
    r = azw_close(w);
    if (r) { dprintf(2, "%s: %s: %s\n", ME, tmp, az_err(r)); return 2; }
    if (op != 'c' && sys_rename(tmp, arc) < 0) { dprintf(2, "%s: %s: %s\n", ME, arc, zwhy("cannot replace")); sys_unlink(tmp); return 2; }
    if (progress_lines) dprintf(1, "P %lu %lu\nE %d %d\n", done_bytes, total_bytes, n, c.nfail);
    return c.nfail ? 1 : 0;
}

/* ================================================================ the window: the archive's members */
struct mem { u32 name; u32 size, packed, time; u8 dir, bad; };
static struct mem *M;
static int nm, mcap;
static char *pool;
static u32 pused, pcap;
static struct azarc A;
static char arcpath[ZPATH_MAX];
static int have_arc;
static char listerr[160];
static unsigned long tot_size;
#define NAME(i) (pool + M[i].name)
static int m_add(void *ctx, const struct arcent *e)
{
    (void)ctx;
    if (nm >= 20000) { snprintf(listerr, sizeof listerr, "more than 20000 members: the rest are not shown"); return 0; }
    u32 l = strlen(e->name) + 1;
    if (nm == mcap) {
        int nc = mcap ? mcap * 2 : 256;
        struct mem *n = realloc(M, (u32)nc * sizeof *M);
        if (!n) { snprintf(listerr, sizeof listerr, "no memory for more than %d members", nm); return 0; }
        M = n; mcap = nc;
    }
    if (pused + l > pcap) {
        u32 nc = pcap ? pcap * 2 : 16384;
        while (nc < pused + l) nc *= 2;
        char *n = realloc(pool, nc);
        if (!n) { snprintf(listerr, sizeof listerr, "no memory for more than %d members", nm); return 0; }
        pool = n; pcap = nc;
    }
    memcpy(pool + pused, e->name, l);
    struct mem *m = &M[nm++];
    m->name = pused;
    pused += l;
    m->size = e->size;
    m->packed = e->packed;
    m->time = ((u32)e->days || e->mins || e->ticks) ? ((u32)e->days + 2922u) * 86400u + (u32)e->mins * 60u : 0;
    m->dir = e->isdir;
    m->bad = member_refused(&A, e) != 0;
    tot_size += e->size;
    return 1;
}
static void close_arc(void)
{
    if (have_arc) az_close(&A);
    have_arc = 0;
    nm = 0;
    pused = 0;
    tot_size = 0;
}
static int load(const char *p)
{
    close_arc();
    listerr[0] = 0;
    snprintf(arcpath, sizeof arcpath, "%s", p);
    u32 t0 = sys_hrtime();
    int r = az_open(&A, p);
    if (!r) {
        have_arc = 1;
        r = az_list(&A, m_add, 0);
        if (r == ARC_ESTOP) r = 0;
    }
    if (r) snprintf(listerr, sizeof listerr, "%s", az_err(r));
    zx_say_verbose("opened %s (%s): %d members, %lu bytes%s%s, in %u ms", p, az_kind_word(A.kind), nm, tot_size,
                   r ? ": " : "", r ? listerr : "", (sys_hrtime() - t0) / 709u);
    return r;
}

/* ---- the folder in view ---- */
static char cwd[256];                   /* inside the archive, "" the top, else "a/b" */
struct row { const char *name; int nlen; int mem; u8 dir; };   /* mem -1: a folder only implied by names */
static struct row *R;
static int nr, rcap;
static u8 *mark;                        /* marked rows (Space, Ctrl+click) */
static char searchbuf[48];             /* the search field's text */
static int sortcol, sortdesc;
static int rowcmp(const struct row *a, const struct row *b)
{
    if (a->dir != b->dir) return a->dir ? -1 : 1;
    int c = 0;
    if (sortcol == 1 && a->mem >= 0 && b->mem >= 0) c = (int)(M[a->mem].size > M[b->mem].size) - (int)(M[a->mem].size < M[b->mem].size);
    if (sortcol == 3 && a->mem >= 0 && b->mem >= 0) c = (int)(M[a->mem].time > M[b->mem].time) - (int)(M[a->mem].time < M[b->mem].time);
    if (!c) {
        int n = a->nlen < b->nlen ? a->nlen : b->nlen;
        for (int i = 0; i < n && !c; i++) c = tolower((u8)a->name[i]) - tolower((u8)b->name[i]);
        if (!c) c = a->nlen - b->nlen;
    }
    return sortdesc ? -c : c;
}
static int has(const char *s, int n, const char *w)
{
    for (int i = 0; i + (int)strlen(w) <= n; i++) {
        int k = 0;
        while (w[k] && tolower((u8)s[i + k]) == tolower((u8)w[k])) k++;
        if (!w[k]) return 1;
    }
    return !*w;
}
static void rows(void)
{
    nr = 0;
    u32 cl = strlen(cwd);
    for (int i = 0; i < nm; i++) {
        const char *n = NAME(i);
        if (cl && (strncmp(n, cwd, cl) || n[cl] != '/')) continue;
        const char *rest = cl ? n + cl + 1 : n;
        if (!*rest) continue;
        const char *sl = strchr(rest, '/');
        int len = sl ? (int)(sl - rest) : (int)strlen(rest), dir = sl || M[i].dir;
        if (searchbuf[0] && !has(rest, len, searchbuf)) continue;
        int k;
        for (k = 0; k < nr; k++)        /* (a folder's name once; its own member preferred) */
            if (R[k].nlen == len && !memcmp(R[k].name, rest, (u32)len)) break;
        if (k < nr) { if (!sl && M[i].dir) R[k].mem = i; continue; }
        if (nr == rcap) {
            int nc = rcap ? rcap * 2 : 128;
            struct row *q = realloc(R, (u32)nc * sizeof *R);
            u8 *mq = realloc(mark, (u32)nc);
            if (!q || !mq) { free(q == R ? 0 : q); break; }
            R = q; mark = mq; rcap = nc;
        }
        R[nr].name = rest; R[nr].nlen = len; R[nr].mem = sl ? -1 : i; R[nr].dir = (u8)dir;
        nr++;
    }
    for (int a = 1; a < nr; a++)        /* insertion sort: a folder of an archive is small */
        for (int b = a; b > 0 && rowcmp(&R[b - 1], &R[b]) > 0; b--) { struct row t = R[b]; R[b] = R[b - 1]; R[b - 1] = t; }
    if (nr) memset(mark, 0, (u32)nr);
}

/* ================================================================ the window: the kit's classes */
static const struct zt_col cols[] = { { "Name", 0, 0 }, { "Size", 22, ZTC_RIGHT }, { "Packed", 22, ZTC_RIGHT | ZTC_NOSORT },
                                      { "Date", 34, 0 } };
static struct zt_win *win;
static int quit;
static struct zt_w *title_l, *info_l, *search_f, *new_b, *add_b, *inst_b, *ex_b, *bar, *qrow, *q_l, *q_f, *q_ok, *pathrow,
                   *crumb[16], *sep_l[16], *table, *empty_l, *hint_l, *stat_l, *prog;
static char searched[48] = "\x01", qbuf[ZPATH_MAX], qtext[120], infotext[120], stattext[200],
            crumbt[16][64], emptytext[200];
static short pcut[16];
static int ask;                         /* the question: 1 extract where, 2 the new archive's name, 4 remove? */
static char **pending;                  /* paths waiting for ask 2 or 4 */
static int npending;
static struct zrun job;
static char job_what[80], job_dest[ZPATH_MAX], job_err[160];
static unsigned long job_done_b, job_total_b;
static int job_kind, job_fail;
static int busy(void) { return job.pid && !job.done; }
static int sel(void) { return table->value >= 0 && table->value < nr ? table->value : -1; }
static void info(int kind, int ticks, const char *fmt, ...)
{
    static char msg[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    zt_info(bar, kind, msg, 0, 0, 0);
    if (ticks) zt_info_timeout(bar, ticks);
    zx_say_verbose("bar %s", msg);
}
static const char *cell(struct zt_w *tw, int r, int c)
{
    (void)tw;
    static char b[300];
    if (r < 0 || r >= nr) return 0;
    struct row *w = &R[r];
    if (c == 0) { snprintf(b, sizeof b, "%s%.*s%s", mark[r] ? "+ " : "", w->nlen, w->name, w->dir ? "/" : ""); return b; }
    if (w->mem < 0 || w->dir) return "";
    struct mem *m = &M[w->mem];
    if (c == 1) { zx_size(b, m->size); return b; }
    if (c == 2) { if (!m->packed) return ""; zx_size(b, m->packed); return b; }
    if (!m->time) return "";
    struct zdt z;
    zdate(m->time, &z);
    snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", z.year, z.mon, z.day, z.hour, z.min);
    return b;
}
static unsigned colour(struct zt_w *w, int r, int c)
{
    (void)w;
    if (r < 0 || r >= nr) return 0;
    if (R[r].mem >= 0 && M[R[r].mem].bad) return zt_th.col[ZC_DANGER];
    return mark[r] && c == 0 ? zt_th.col[ZC_ACCENT] : c ? zt_th.col[ZC_DIM] : 0;
}
static const char *icon(struct zt_w *w, int r)
{
    (void)w;
    if (r < 0 || r >= nr) return "document";
    if (R[r].dir) return "folder";
    if (az_kind_by_name(R[r].name) != AZ_NONE) return "archive";
    const char *n = R[r].name, *dot = 0;
    for (int i = 0; i < R[r].nlen; i++) if (n[i] == '.') dot = n + i;
    if (dot && (!strncmp(dot, ".png", 4) || !strncmp(dot, ".jpg", 4) || !strncmp(dot, ".iff", 4) || !strncmp(dot, ".gif", 4)))
        return "picture";
    if (dot && (!strncmp(dot, ".txt", 4) || !strncmp(dot, ".md", 3) || !strncmp(dot, ".doc", 4) || !strncmp(dot, ".readme", 7)))
        return "text";
    return "document";
}
static void t_mark(struct zt_w *w, int r) { (void)w; if (r >= 0 && r < nr) mark[r] ^= 1; }
static int t_marked(struct zt_w *w, int r) { (void)w; return r >= 0 && r < nr && mark[r]; }
static void t_sort(struct zt_w *w, int col, int desc);
static void drag_out_row(struct zt_w *w, int r);

/* An AmigaOS program's archive can be installed for ZINE (docs/d57-zine-guest.md 26.4). */
static int can_install(void)
{
    struct ustat st;
    return have_arc && (A.kind == AZ_LHA || A.kind == AZ_LZX) && sys_stat("/bin/zine", &st) == 0;
}
static void set_status(void)
{
    int nmk = 0;
    for (int i = 0; i < nr; i++) nmk += mark[i];
    if (busy()) snprintf(stattext, sizeof stattext, "%s", job_what);
    else if (nmk) snprintf(stattext, sizeof stattext, "%d of %d marked", nmk, nr);
    else snprintf(stattext, sizeof stattext, "%d item%s here", nr, nr == 1 ? "" : "s");
    zt_settext(stat_l, stattext);
    int b = busy();
    if (((prog->flags & ZWF_HIDE) == 0) != b) {
        prog->flags = (u8)(b ? prog->flags & ~ZWF_HIDE : prog->flags | ZWF_HIDE);
        zt_relayout(win);
    }
    if (b) { prog->max = (int)(job_total_b >> 10) + 1; zt_set(prog, (int)(job_done_b >> 10)); }
    zt_enable(new_b, !b);
    zt_enable(add_b, !b && have_arc);
    zt_enable(ex_b, !b && nm);
    int in = can_install();
    if (((inst_b->flags & ZWF_HIDE) == 0) != in) { inst_b->flags ^= ZWF_HIDE; zt_relayout(win); }
    zt_enable(inst_b, !b);
}
static void set_head(void)
{
    zt_settext(title_l, have_arc ? base(arcpath) : "No archive");
    if (have_arc) {
        char sz[16];
        zx_size(sz, (unsigned)tot_size);
        snprintf(infotext, sizeof infotext, "%s, %d member%s, %s%s", az_kind_word(A.kind), nm, nm == 1 ? "" : "s", sz,
                 az_writable(A.kind) ? "" : ", read only");
    } else
        infotext[0] = 0;
    zt_settext(info_l, infotext);
}
static void set_path(void)              /* the path inside the archive: its parts as buttons */
{
    int n = 0, relay = 0, show = have_arc;
    if (show) {
        snprintf(crumbt[n], sizeof crumbt[0], "%s", base(arcpath));
        pcut[n++] = 0;
        for (const char *s = cwd; *s && n < 16;) {
            const char *e = strchr(s, '/');
            int end = e ? (int)(e - cwd) : (int)strlen(cwd);
            snprintf(crumbt[n], sizeof crumbt[0], "%.*s", end - (int)(s - cwd), s);
            pcut[n++] = (short)end;
            s = e ? e + 1 : cwd + end;
        }
    }
    for (int k = 0; k < 16; k++) {
        int on = k < n, sep = k > 0 && k < n;
        if (on) zt_settext(crumb[k], crumbt[k]);
        if (((crumb[k]->flags & ZWF_HIDE) == 0) != on) { crumb[k]->flags ^= ZWF_HIDE; relay = 1; }
        if (((sep_l[k]->flags & ZWF_HIDE) == 0) != sep) { sep_l[k]->flags ^= ZWF_HIDE; relay = 1; }
        zt_enable(crumb[k], k < n - 1);
    }
    if (((pathrow->flags & ZWF_HIDE) == 0) != show) { pathrow->flags ^= ZWF_HIDE; relay = 1; }
    if (relay) zt_relayout(win);
}
static void refresh(void)
{
    rows();
    zt_setcount(table, nr);
    if (table->value >= nr) zt_set(table, nr - 1);
    if (table->value < 0 && nr) zt_set(table, 0);
    table->top = 0;
    table->sortcol = (u8)sortcol;
    table->desc = (u8)sortdesc;
    snprintf(emptytext, sizeof emptytext, "%s", !have_arc ? (listerr[0] ? listerr : "Open an archive, or drop files here to make a new one.") :
             searchbuf[0] ? "Nothing matches the search." : listerr[0] ? listerr : "This folder is empty.");
    zt_settext(empty_l, emptytext);
    int show_empty = !nr, relay = 0;
    if (((empty_l->flags & ZWF_HIDE) == 0) != show_empty) { empty_l->flags ^= ZWF_HIDE; table->flags ^= ZWF_HIDE; relay = 1; }
    if (((hint_l->flags & ZWF_HIDE) == 0) != (show_empty && !have_arc)) { hint_l->flags ^= ZWF_HIDE; relay = 1; }
    if (relay) zt_relayout(win);
    zt_draw(table);
    set_head();
    set_path();
    set_status();
}
static void t_sort(struct zt_w *w, int col, int desc)
{
    (void)w;
    sortcol = col;
    sortdesc = desc;
    refresh();
}
static void go_in(const char *dir)
{
    snprintf(cwd, sizeof cwd, "%s", dir);
    zt_set(table, 0);
    searchbuf[0] = 0;
    search_f->len = search_f->cur = 0;
    snprintf(searched, sizeof searched, "%s", searchbuf);
    zt_draw(search_f);
    refresh();
    zx_say_verbose("folder \"%s\": %d items", cwd, nr);
}
static void go_up(void)
{
    char *s = strrchr(cwd, '/');
    if (s) *s = 0; else cwd[0] = 0;
    go_in(cwd);
}
static void crumb_pressed(struct zt_w *w)
{
    for (int k = 0; k < 16; k++)
        if (crumb[k] == w) {
            char d[256];
            snprintf(d, sizeof d, "%.*s", pcut[k], cwd);
            go_in(k ? d : "");
        }
}
/* the chosen members' full names: the marked rows, else the current one (a folder's name takes what is below it) */
static int chosen(char ***out)
{
    int n = 0, any = 0, s = sel();
    for (int i = 0; i < nr; i++) any |= mark[i];
    char **v = calloc((u32)(nr + 1), sizeof *v);
    if (!v) return 0;
    for (int i = 0; i < nr; i++) {
        if (any ? !mark[i] : i != s) continue;
        char *p = malloc(strlen(cwd) + (u32)R[i].nlen + 2);
        if (!p) break;
        sprintf(p, "%s%s%.*s", cwd, cwd[0] ? "/" : "", R[i].nlen, R[i].name);
        v[n++] = p;
    }
    *out = v;
    return n;
}
static void free_list(char **v, int n) { for (int i = 0; i < n; i++) free(v[i]); free(v); }

/* ---- the question row ---- */
static void q_answer(int ok);
static void q_show(int kind, const char *text, const char *value, const char *okname)
{
    ask = kind;
    snprintf(qtext, sizeof qtext, "%s", text);
    zt_settext(q_l, qtext);
    snprintf(qbuf, sizeof qbuf, "%s", value ? value : "");
    q_f->len = q_f->cur = (unsigned short)strlen(qbuf);
    q_f->top = 0;
    q_f->flags = (u8)(value ? q_f->flags & ~ZWF_HIDE : q_f->flags | ZWF_HIDE);
    zt_settext(q_ok, okname);
    qrow->flags &= (u8)~ZWF_HIDE;
    zt_info(bar, 0, 0, 0, 0, 0);
    zt_relayout(win);
    win->focus = value ? q_f : q_ok;
    zx_say_verbose("bar %s", qtext);
}
static void q_hide(void)
{
    ask = 0;
    qrow->flags |= ZWF_HIDE;
    zt_relayout(win);
    win->focus = table;
}
static void q_okb(struct zt_w *w) { (void)w; q_answer(1); }
static void q_cancelb(struct zt_w *w) { (void)w; q_answer(0); }
static void q_enter(struct zt_w *w) { (void)w; q_answer(1); }

/* ---- a job: this program's command line in a child ---- */
static void on_line(struct zrun *r, const char *l)
{
    (void)r;
    if (l[0] == 'P' && l[1] == ' ') {
        char *e;
        job_done_b = strtoul(l + 2, &e, 10);
        job_total_b = strtoul(e, 0, 10);
        set_status();
        return;
    }
    if (l[0] == 'D' && l[1] == ' ') { snprintf(job_dest, sizeof job_dest, "%s", l + 2); return; }
    if (l[0] == 'E' && l[1] == ' ') { job_fail = atoi(strchr(l + 2, ' ') ? strchr(l + 2, ' ') + 1 : "0"); return; }
    if (!strncmp(l, ME ": ", sizeof ME + 1)) { snprintf(job_err, sizeof job_err, "%s", l + sizeof ME + 1); job_fail++; }
    zx_say_verbose("job: %s", l);
}
static void start_job(int kind, char **argv, const char *what)
{
    if (busy()) { info(ZTI_ERROR, 0, "%s is still running", job_what); return; }
    snprintf(job_what, sizeof job_what, "%s", what);
    job_kind = kind;
    job_done_b = job_total_b = 0;
    job_fail = 0;
    job_err[0] = job_dest[0] = 0;
    job.on_line = on_line;
    int r = zrun_start(&job, argv);
    if (r < 0) info(ZTI_ERROR, 0, "%s: %s", what, zstrerror(r) ? zstrerror(r) : "cannot start");
    zx_say_verbose("job %s", what);
    set_status();
}
static void job_end(void)
{
    zx_say_verbose("job %s ended: status %d, %d failed", job_what, job.status, job_fail);
    if (job_kind == 1) {                /* extract */
        if (job.status == 0) info(ZTI_OK, 800, "Extracted into %s", job_dest);
        else info(ZTI_ERROR, 800, "%d not extracted%s%s", job_fail, job_err[0] ? ": " : "", job_err);
    } else {
        if (job.status == 0) info(ZTI_OK, 800, "%s: done", job_what);
        else info(ZTI_ERROR, 800, "%s%s%s", job_what, job_err[0] ? ": " : " failed", job_err);
        if (job_kind == 3 && job.status != 2) {  /* a new archive: open it */
            load(arcpath);
            cwd[0] = 0;
        } else if (have_arc && job.status != 2) {
            char p[ZPATH_MAX];
            snprintf(p, sizeof p, "%s", arcpath);
            load(p);
        }
    }
    refresh();
}
static char self[] = "/bin/" ME;
static void extract_to(const char *dest)
{
    char **v;
    int n = chosen(&v), all = 1;
    for (int i = 0; i < nr; i++) if (mark[i]) all = 0;
    if (sel() < 0) n = 0;
    if (all) { free_list(v, n); n = 0; v = 0; }    /* nothing marked: everything */
    char **av = calloc((u32)n + 8, sizeof *av);
    if (!av) { free_list(v, n); return; }
    int k = 0;
    av[k++] = self; av[k++] = "-x"; av[k++] = arcpath; av[k++] = "-P";
    if (dest && *dest) { av[k++] = "-C"; av[k++] = (char *)dest; }
    for (int i = 0; i < n; i++) av[k++] = v[i];
    av[k] = 0;
    start_job(1, av, n ? "Extracting the chosen" : "Extracting everything");
    free(av);
    free_list(v, n);
}
static void ask_extract(void)
{
    if (!nm) return;
    char d[ZPATH_MAX];
    int one = 1;
    char first[64] = "";
    for (int i = 0; i < nm && one; i++) {
        const char *n = NAME(i), *s = strchr(n, '/');
        char t[64];
        snprintf(t, sizeof t, "%.*s", s ? (int)(s - n) : 63, n);
        if (!s && !M[i].dir) one = 0;
        if (!first[0]) snprintf(first, sizeof first, "%s", t);
        else if (strcmp(first, t)) one = 0;
    }
    default_dest(arcpath, one, d, sizeof d);
    q_show(1, "Extract into", d, "Extract");
}
static void add_paths(char **p, int n)
{
    if (!have_arc || !az_writable(A.kind)) {    /* a new archive (or a zip in place of a read-only kind): its name */
        char d[ZPATH_MAX], t[120];
        if (!have_arc) {
            snprintf(d, sizeof d, "%s", p[0]);
            char *s = strrchr(d, '/');
            if (s && s != d) *s = 0;
            u32 l = strlen(d);
            snprintf(d + l, sizeof d - l, "/%s.zip", n == 1 ? base(p[0]) : "Archive");
            if (n == 1) snprintf(t, sizeof t, "New archive of 1 item:");
            else snprintf(t, sizeof t, "New archive of %d items:", n);
        } else {
            snprintf(d, sizeof d, "%s", arcpath);
            char *dot = strrchr(d, '.');
            if (dot && dot > strrchr(d, '/')) *dot = 0;
            snprintf(d + strlen(d), sizeof d - strlen(d), ".zip");
            snprintf(t, sizeof t, "%s archives are read only. Make a zip:", az_kind_word(A.kind));
        }
        free_list(pending, npending);
        pending = calloc((u32)n + 1, sizeof *pending);
        npending = 0;
        for (int i = 0; pending && i < n; i++) if ((pending[npending] = strdup(p[i]))) npending++;
        q_show(2, t, d, "Make");
        return;
    }
    char **av = calloc((u32)n + 6, sizeof *av);
    if (!av) return;
    int k = 0;
    av[k++] = self; av[k++] = "-a"; av[k++] = arcpath; av[k++] = "-P";
    for (int i = 0; i < n; i++) av[k++] = p[i];
    av[k] = 0;
    char w[80];
    snprintf(w, sizeof w, "Adding %d item%s", n, n == 1 ? "" : "s");
    start_job(2, av, w);
    free(av);
}
static void make_new(const char *name)
{
    char **av = calloc((u32)npending + 6, sizeof *av);
    if (!av) return;
    int k = 0;
    av[k++] = self; av[k++] = "-c"; av[k++] = (char *)name; av[k++] = "-P";
    for (int i = 0; i < npending; i++) av[k++] = pending[i];
    av[k] = 0;
    snprintf(arcpath, sizeof arcpath, "%s", name);
    close_arc();
    start_job(3, av, "Making the archive");
    free(av);
}
static void remove_chosen(void)
{
    if (!have_arc || !az_writable(A.kind) || sel() < 0) return;
    char **v;
    int n = chosen(&v);
    if (!n) { free(v); return; }
    free_list(pending, npending);
    pending = v;
    npending = n;
    char t[120];
    if (n == 1) snprintf(t, sizeof t, "Remove %s from the archive?", base(v[0]));
    else snprintf(t, sizeof t, "Remove %d items from the archive?", n);
    q_show(4, t, 0, "Remove");
}
static void q_answer(int ok)
{
    int a = ask;
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s", qbuf);
    q_hide();
    if (!ok) return;
    if (a == 1) extract_to(p);
    else if (a == 2) make_new(p);
    else if (a == 4) {
        char **av = calloc((u32)npending + 6, sizeof *av);
        if (av) {
            int k = 0;
            av[k++] = self; av[k++] = "-d"; av[k++] = arcpath; av[k++] = "-P";
            for (int i = 0; i < npending; i++) av[k++] = pending[i];
            av[k] = 0;
            start_job(4, av, "Removing");
            free(av);
        }
    }
}

/* ---- members out: the drag cache, opening one ---- */
static char cache[ZPATH_MAX];
static void cache_dir(void)
{
    const char *h = getenv("HOME");
    snprintf(cache, sizeof cache, "%s/.cache", h && *h ? h : "/tmp");
    sys_mkdir(cache);
    u32 l = strlen(cache);
    snprintf(cache + l, sizeof cache - l, "/zenith-archive");
    sys_mkdir(cache);
}
static void rm_tree(const char *p, int depth)
{
    struct ustat st;
    if (depth > 24 || sys_lstat(p, &st) < 0) return;
    if ((st.mode & 0170000) == 0040000) {
        char **n;
        int k = dir_list(p, &n);
        for (int i = 0; i < k; i++) { char *c = path_join(p, n[i]); if (c) rm_tree(c, depth + 1); free(c); }
        if (k >= 0) dir_free(n, k);
        sys_rmdir(p);
    } else sys_unlink(p);
}
/* the chosen members extracted here, in the window's own time (a drag holds the button): their paths, one a line */
struct gctx { char **names; int n; const char *dest; int nfail; };
static int g_one(void *ctx, const struct arcent *e)
{
    struct gctx *g = ctx;
    for (int i = 0; i < g->n; i++) {
        u32 l = strlen(g->names[i]);
        if (strncmp(e->name, g->names[i], l) || (e->name[l] && e->name[l] != '/')) continue;
        const char *cut = strrchr(g->names[i], '/');
        u32 skip = cut ? (u32)(cut - g->names[i]) + 1 : 0;   /* (the member's place below its folder in view) */
        char to[ZPATH_MAX];
        snprintf(to, sizeof to, "%s/%s", g->dest, e->name + skip);
        if (member_refused(&A, e) || x_member(&A, e, g->dest, to, 1, A.kind == AZ_LHA)) g->nfail++;
        break;
    }
    return 1;
}
static int take_out(char **v, int n, const char *sub, char *paths, u32 room)
{
    if (!cache[0]) cache_dir();
    char d[ZPATH_MAX];
    snprintf(d, sizeof d, "%s/%s", cache, sub);
    rm_tree(d, 0);
    if (sys_mkdir(d) < 0) return -EACCES;
    struct gctx g = { v, n, d, 0 };
    az_progress = 0;
    int r = az_list(&A, g_one, &g);
    if (r) return r;
    u32 o = 0;
    for (int i = 0; i < n; i++) {
        int k = snprintf(paths + o, room - o, "%s/%s\n", d, base(v[i]));
        if (k < 0 || o + (u32)k >= room) return -E2BIG;
        o += (u32)k;
    }
    return g.nfail ? -EIO : 0;
}
static void drag_out_row(struct zt_w *tw, int r)    /* the kit's table: a row dragged out (D112) */
{
    (void)tw; (void)r;
    if (busy()) return;
    char **v;
    int n = chosen(&v);
    if (!n) { free(v); return; }
    char *paths = malloc(DPY_DNDMAX);
    u32 t0 = sys_hrtime();
    int e = paths ? take_out(v, n, "drag", paths, DPY_DNDMAX) : -ENOMEM;
    zx_say_verbose("drag: %d items taken out in %u ms: %d", n, (sys_hrtime() - t0) / 709u, e);
    if (!e) {
        struct dpydnd q;
        memset(&q, 0, sizeof q);
        q.size = sizeof q;
        q.flags = n > 1 ? DNDF_MANY : 0;
        q.image = (u16)zt_icon("document", zt_iconpx(32) > 32 ? 16 : 32);
        q.dx = (signed char)(-zt_iconpx(32) / 2);
        q.dy = 4;
        q.count = (u16)n;
        strcpy(q.type, DND_PATHS);
        q.data = (unsigned)paths;
        q.len = strlen(paths);
        e = dpy_call(DPY_DND, DND_START, (unsigned)&q, 0, 0);
        zx_say_verbose("drag %d items: %d", n, e);
        if (e == -EBUSY) info(ZTI_INFO, 600, "Ready: drag again (the button was let go while they were taken out)");
        else if (e < 0) info(ZTI_ERROR, 0, "drag: %s", zstrerror(e) ? zstrerror(e) : "refused");
    } else
        info(ZTI_ERROR, 0, "Could not take them out: %s", az_err(e));
    free(paths);
    free_list(v, n);
}
static void open_member(void)
{
    int s = sel();
    if (s < 0) return;
    if (R[s].dir) {
        char d[256];
        snprintf(d, sizeof d, "%s%s%.*s", cwd, cwd[0] ? "/" : "", R[s].nlen, R[s].name);
        go_in(d);
        return;
    }
    char *v[1];
    char nmb[300];
    snprintf(nmb, sizeof nmb, "%s%s%.*s", cwd, cwd[0] ? "/" : "", R[s].nlen, R[s].name);
    v[0] = nmb;
    char paths[ZPATH_MAX + 4];
    int r = take_out(v, 1, "open", paths, sizeof paths);
    if (r) { info(ZTI_ERROR, 0, "%s: %s", base(nmb), az_err(r)); return; }
    paths[strlen(paths) - 1] = 0;
    char *av[] = { "/bin/zenith-files", "-o", paths, 0 };
    int pid = sys_spawn(av[0], av, 0);
    zx_say_verbose("open %s: %d", paths, pid);
}

/* ---- keys, buttons, the menu ---- */
enum { A_NONE, A_OPEN, A_NEW, A_EXTRACT, A_ADD, A_REMOVE, A_FIND, A_ENTER, A_UP, A_MARK, A_ALL, A_HELP, A_QUIT, A_CANCEL, A_INSTALL, A_N };
static const char *const actname[A_N] = { "none", "open", "new", "extract", "add", "remove", "find", "enter", "up",
                                          "mark", "mark-all", "help", "quit", "cancel", "install" };
static const char defaults[] =
    "# zenith-archive's keys (docs/man/zenith-archive.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<C-o> open\n<C-n> new\n<C-e> extract\n<M-i> install\n<C-d> add\n<Del> remove\n<C-f> find\n/ find\n<Return> enter\n"
    "<BS> up\n<A-Up> up\n<Space> mark\n<C-a> mark-all\n<F1> help\n<Help> help\n<C-q> quit\n<C-w> quit\n<Esc> cancel\n";
static struct kbind binds[40];
static struct keyset K = { actname, A_N, binds, 0, 40, "" };
static void here_dir(char *d, int room)  /* the archive's folder, else home */
{
    const char *h = getenv("HOME");
    snprintf(d, (u32)room, "%s", arcpath[0] ? arcpath : h && *h ? h : "/");
    char *s = arcpath[0] ? strrchr(d, '/') : 0;
    if (s && s != d) *s = 0;
}
/* p loaded and shown; what went wrong, or that not all of it is listed, in the bar */
static void open_arc(const char *p)
{
    int r = load(p);
    if (listerr[0]) info(r ? ZTI_ERROR : ZTI_WARN, 0, "%s: %s", base(p), listerr);
    refresh();
}
static void chose_open(const char *p)
{
    if (!p) return;
    cwd[0] = 0;
    open_arc(p);
}
static void chose_add(const char *p)
{
    if (!p) return;
    char *v[1] = { (char *)p };
    add_paths(v, 1);
}
static void act(int a)
{
    int b = busy(), s = sel();
    switch (a) {
    case A_OPEN: {                      /* the kit's file chooser (D70 stage 13) */
        char d[ZPATH_MAX];
        here_dir(d, sizeof d);
        zt_choose("Open an archive", d, 0, 0, chose_open);
        break;
    }
    case A_NEW:
        info(ZTI_INFO, 600, "Drop files here to make a new archive");
        close_arc(); arcpath[0] = 0; cwd[0] = 0; refresh();
        break;
    case A_EXTRACT: if (!b) ask_extract(); break;
    case A_INSTALL: {                   /* (in a terminal: what zine says stays to be read) */
        if (b) break;
        if (!can_install()) { info(ZTI_ERROR, 0, "only an LhA or LZX archive of an AmigaOS program, with ZINE here"); break; }
        char *av[] = { "/bin/zenith-term", "-t", "Install", "-e", "/bin/sh", "-c",
                       "zine install -- \"$1\"; echo; echo 'Return closes this window.'; read x", "sh", arcpath, 0 };
        if (sys_spawn(av[0], av, 0) < 0) info(ZTI_ERROR, 0, "zenith-term could not be started");
        break;
    }
    case A_ADD: {                       /* a file chosen (several: drop them on the window) */
        if (b) break;
        char d[ZPATH_MAX];
        here_dir(d, sizeof d);
        zt_choose("Add to the archive", d, 0, 0, chose_add);
        break;
    }
    case A_REMOVE: if (!b) remove_chosen(); break;
    case A_FIND: win->focus = search_f; zt_draw(search_f); break;
    case A_ENTER: open_member(); break;
    case A_UP: if (cwd[0]) go_up(); break;
    case A_MARK: if (s >= 0) { mark[s] ^= 1; if (s < nr - 1) zt_set(table, s + 1); zt_draw(table); set_status(); } break;
    case A_ALL: { int any = 0; for (int i = 0; i < nr; i++) any |= !mark[i]; for (int i = 0; i < nr; i++) mark[i] = (u8)any; zt_draw(table); set_status(); } break;
    case A_HELP: info(ZTI_INFO, 1200, "Return opens, Backspace goes up, Space marks, Ctrl+E extracts, Del removes, drop files to add"); break;
    case A_QUIT: quit = 1; break;
    case A_CANCEL:
        if (b) { zrun_stop(&job); info(ZTI_INFO, 0, "%s: stopped", job_what); }
        else if (ask) q_answer(0);
        else if (bar->text) zt_info(bar, 0, 0, 0, 0, 0);
        else if (searchbuf[0]) { searchbuf[0] = 0; search_f->len = search_f->cur = 0; zt_draw(search_f); }
        win->focus = table;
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
    if (f == bar) return 0;
    if (ask) {                          /* the question: Return answers, Esc cancels; the rest typed */
        if (k == 13) { q_answer(1); return 1; }
        if (k == 27) { q_answer(0); return 1; }
        return 0;
    }
    if (f == search_f) {
        if (k == 27 || k == 13 || k == ZK_DOWN) { win->focus = table; zt_draw(search_f); if (k == 27) act(A_CANCEL); return 1; }
        return 0;
    }
    if (f != table && f != 0) return 0; /* (a button or another field focused: the kit's keys) */
    const struct kbind *b;
    if (prefix) { b = keys_find(&K, prefix, k); prefix = 0; }
    else if (keys_prefix(&K, k)) { prefix = k; return 1; }
    else b = keys_find(&K, k, 0);
    if (b && b->act) { act(b->act); return 1; }
    if (k > 32 && k < 127) {            /* typing searches: into the search field */
        win->focus = search_f;
        zt_draw(search_f);
        return 0;
    }
    return 0;
}
static void b_new(struct zt_w *w) { (void)w; act(A_NEW); }
static void b_add(struct zt_w *w) { (void)w; act(A_ADD); }
static void b_extract(struct zt_w *w) { (void)w; act(A_EXTRACT); }
static void b_install(struct zt_w *w) { (void)w; act(A_INSTALL); }
static void t_chosen(struct zt_w *w) { (void)w; act(A_ENTER); }
static void on_menu(struct zt_win *w, int m, int item)
{
    (void)w;
    static const u8 map[2][7] = { { A_OPEN, A_NEW, A_EXTRACT, A_ADD, A_REMOVE, A_INSTALL, A_QUIT }, { A_FIND, A_MARK, A_ALL, A_UP, A_HELP } };
    if (m >= 0 && m < 2 && item >= 0 && item < 7 && map[m][item]) act(map[m][item]);
}
static void on_close(struct zt_win *w) { (void)w; quit = 1; }
static void on_drop(struct zt_win *w, const char *paths)
{
    (void)w;
    if (busy()) { info(ZTI_ERROR, 0, "%s is still running", job_what); return; }
    char **v = 0;
    int n = 0, cap = 0;
    for (const char *l = paths, *nl; *l; l = nl + 1) {
        if (!(nl = strchr(l, '\n'))) break;
        if (l[0] != '/') continue;
        if (n == cap) { cap = cap ? cap * 2 : 16; char **q = realloc(v, (u32)cap * sizeof *v); if (!q) break; v = q; }
        if ((v[n] = malloc((u32)(nl - l) + 1))) { memcpy(v[n], l, (u32)(nl - l)); v[n][nl - l] = 0; n++; }
    }
    zx_say_verbose("drop of %d paths", n);
    if (n == 1 && !have_arc && az_kind_by_name(v[0]) != AZ_NONE && !is_dir(v[0])) {   /* an archive dropped: opened */
        cwd[0] = 0;
        open_arc(v[0]);
    } else if (n)
        add_paths(v, n);
    free_list(v, n);
}
static void idle(void)
{
    if (busy()) {
        zrun_poll(&job);
        if (job.done) job_end();
    }
    if (strcmp(searchbuf, searched)) { snprintf(searched, sizeof searched, "%s", searchbuf); refresh(); }
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "sort")) { sortcol = atoi(v); if (sortcol < 0 || sortcol > 3 || sortcol == 2) sortcol = 0; }
    if (!strcmp(k, "sort-desc")) sortdesc = atoi(v) != 0;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    if (argc >= 2 && argv[1][0] == '-' && strchr("lxcad", argv[1][1]) && !argv[1][2]) {   /* the command line's work */
        int op = argv[1][1], force = 0, a = 3;
        const char *dest = 0;
        if (argc < 3) zusage(USAGE);
        for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
            if (!strcmp(argv[a], "-P")) progress_lines = 1;
            else if (!strcmp(argv[a], "-f") && op == 'x') force = 1;
            else if (!strcmp(argv[a], "-C") && op == 'x' && a + 1 < argc) dest = argv[++a];
            else if (!strcmp(argv[a], "--")) { a++; break; }
            else zbadopt(argv[a], USAGE);
        }
        if (op == 'l') return a < argc ? (zusage(USAGE), 2) : cmd_list(argv[2]);
        if (op == 'x') { want = argv + a; nwant = argc - a; return cmd_extract(argv[2], dest, force); }
        if (a >= argc) zusage(USAGE);
        return cmd_write(op, argv[2], argv + a, argc - a);
    }
    int a = 1, ax = -1, ay = -1, ww = 0, wh = 0;
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        if (!strcmp(argv[a], "-v")) zx_verbose++;
        else if (!strcmp(argv[a], "-at") && a + 2 < argc) { ax = atoi(argv[a + 1]); ay = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "-size") && a + 2 < argc) { ww = atoi(argv[a + 1]); wh = atoi(argv[a + 2]); a += 2; }
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (argc - a > 1) zusage(USAGE);
    u32 t0 = sys_hrtime();
    if (zt_open(ME) < 0) { dprintf(2, "%s: %s\n", ME, zwhy("no desktop")); return 1; }
    int u = zt_th.unit, sw = 170 * u, sh = 110 * u;
    zx_kit_app(ME, setting, &sw, &sh);
    if (ww <= 0) ww = sw;
    if (wh <= 0) wh = sh;
    if (keys_load(&K, defaults, sizeof defaults - 1, ME) && zx_verbose) dprintf(1, "%s: wrote ~/.config/%s/keys\n", ME, ME);
    if (K.bad[0]) dprintf(2, "%s: %s\n", ME, K.bad);

    struct zt_w *root = zt_vbox(), *head = zt_add(root, zt_hbox()), *tb = zt_add(head, zt_vbox());
    tb->flags |= ZWF_GROW;
    title_l = zt_add(tb, zt_label("No archive"));
    info_l = zt_add(tb, zt_label(""));
    info_l->flags |= ZWF_SMALL | ZWF_DIM;
    search_f = zt_add(head, zt_field(searchbuf, sizeof searchbuf, 0));
    search_f->sw = (short)(44 * u);
    if (ww < 120 * u) search_f->flags |= ZWF_HIDE;
    new_b = zt_add(head, zt_button("New", b_new));
    add_b = zt_add(head, zt_button("Add", b_add));
    inst_b = zt_add(head, zt_button("Install", b_install));
    inst_b->flags |= ZWF_HIDE;
    ex_b = zt_add(head, zt_button("Extract", b_extract));
    ex_b->flags |= ZWF_DEFAULT;
    bar = zt_add(root, zt_infobar());
    qrow = zt_add(root, zt_hbox());
    qrow->flags |= ZWF_HIDE | ZWF_FILL;
    q_l = zt_add(qrow, zt_label(""));
    q_f = zt_add(qrow, zt_field(qbuf, sizeof qbuf, q_enter));
    q_f->flags |= ZWF_GROW;
    zt_add(qrow, zt_button("Cancel", q_cancelb));
    q_ok = zt_add(qrow, zt_button("Extract", q_okb));
    pathrow = zt_add(root, zt_hbox());
    pathrow->flags |= ZWF_HIDE;
    for (int k = 0; k < 16; k++) {
        sep_l[k] = zt_add(pathrow, zt_label(">"));
        sep_l[k]->flags |= ZWF_DIM | ZWF_HIDE;
        crumb[k] = zt_add(pathrow, zt_button("", crumb_pressed));
        crumb[k]->flags |= ZWF_HIDE;
    }
    table = zt_add(root, zt_table(cols, 4, 0, cell, t_chosen));
    table->flags |= ZWF_GROW | ZWF_FILL;
    table->colour = colour;
    table->icon = icon;
    table->sort = t_sort;
    table->mark = t_mark;
    table->marked = t_marked;
    table->dragout = drag_out_row;
    empty_l = zt_add(root, zt_label(""));
    empty_l->flags |= ZWF_DIM | ZWF_HIDE;
    hint_l = zt_add(root, zt_label("zip, tar, tar.gz and gz are made and changed; LhA and LZX are read."));
    hint_l->flags |= ZWF_SMALL | ZWF_DIM | ZWF_HIDE;
    struct zt_w *st = zt_add(root, zt_hbox());
    st->flags |= ZWF_FILL;
    stat_l = zt_add(st, zt_label(""));
    stat_l->flags |= ZWF_SMALL | ZWF_DIM | ZWF_GROW;
    prog = zt_add(st, zt_progress(0, 1));
    prog->flags |= ZWF_HIDE;
    prog->sw = (short)(ww / 3);

    win = zt_window_at("Archives", root, ax, ay, ww, wh);
    if (!win) { dprintf(2, "%s: %s\n", ME, zwhy("no window")); zt_end(); return 1; }
    win->menu = on_menu;
    win->close = on_close;
    win->focus = table;
    zt_event_hook = keyhook;
    zt_accept_drops(win, on_drop);
    zt_menu(win, "Archive\tOpen...\tNew\tExtract...\tAdd...\tRemove\tInstall\tQuit\nEdit\tFind\tMark\tMark all\tUp a folder\tKeys\n");
    cache_dir();
    char d[ZPATH_MAX];                  /* the drag cache of an earlier run goes */
    snprintf(d, sizeof d, "%s/drag", cache);
    rm_tree(d, 0);
    snprintf(d, sizeof d, "%s/open", cache);
    rm_tree(d, 0);
    refresh();
    zt_step(0);
    zx_say_verbose("shown in %u ms", (sys_hrtime() - t0) / 709u);
    if (a < argc) {
        char p[ZPATH_MAX];
        if (argv[a][0] != '/' && sys_getcwd(p, sizeof p) >= 0) { u32 l = strlen(p); snprintf(p + l, sizeof p - l, "/%s", argv[a]); }
        else snprintf(p, sizeof p, "%s", argv[a]);
        open_arc(p);
        zx_say_verbose("listed in %u ms", (sys_hrtime() - t0) / 709u);
    }
    while (!quit && zt_step(busy() ? 20 : -1) > 0)     /* (asleep until an event while no job runs) */
        idle();
    if (busy()) zrun_stop(&job);
    char s[8];
    snprintf(s, sizeof s, "%d", sortcol);
    zx_setting_set("sort", s);
    zx_setting_set("sort-desc", sortdesc ? "1" : "0");
    zx_size_save(ME, win->w, win->h);
    close_arc();
    zt_end();
    return 0;
}
