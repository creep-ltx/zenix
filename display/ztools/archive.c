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
        if (t) sys_utimes(path, t);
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
        if (!n) return 0;
        M = n; mcap = nc;
    }
    if (pused + l > pcap) {
        u32 nc = pcap ? pcap * 2 : 16384;
        while (nc < pused + l) nc *= 2;
        char *n = realloc(pool, nc);
        if (!n) return 0;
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
static struct zx_field search;
static int search_focus;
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
        if (search.e.n && !has(rest, len, search.e.b)) continue;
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

/* ================================================================ the window */
enum { D_HEAD = 1, D_BAR = 2, D_PATH = 4, D_TABLE = 8, D_STATUS = 16 };
static const struct zx_col cols[] = { { "Name", 0, 0 }, { "Size", 22, ZXT_RIGHT }, { "Packed", 22, ZXT_RIGHT }, { "Date", 34, 0 } };
static struct zx_table T = { 0, 0, 0, 0, cols, 4, 0, -1, 0, 0, 0, -1, 0, 0, 0, { 0 }, { 0 } };
static struct zx_bar bar;
static struct zx_field destf, namef, pass;
static int ask;                         /* what the bar asks: 1 extract where, 2 the new archive's name, 3 replace? */
static char **pending;                  /* paths waiting for ask 2 or 3 */
static int npending;
static int hh, ph, sh, hot = -1, ex_bx, add_bx, new_bx, bw_ex, bw_add, bw_new;
static struct zrun job;
static char job_what[80], job_dest[ZPATH_MAX], job_err[160];
static unsigned long job_done_b, job_total_b;
static int job_kind, job_fail;
static const char *cell(int r, int c)
{
    static char b[300];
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
static unsigned colour(int r, int c)
{
    if (R[r].mem >= 0 && M[R[r].mem].bad) return C(ZC_DANGER);
    return mark[r] && c == 0 ? C(ZC_ACCENT) : c ? C(ZC_DIM) : 0;
}
static int icon(int r)
{
    if (R[r].dir) return zt_icon("folder", 16);
    if (az_kind_by_name(R[r].name) != AZ_NONE) return zt_icon("archive", 16);
    const char *n = R[r].name, *dot = 0;
    for (int i = 0; i < R[r].nlen; i++) if (n[i] == '.') dot = n + i;
    if (dot && (!strncmp(dot, ".png", 4) || !strncmp(dot, ".jpg", 4) || !strncmp(dot, ".iff", 4) || !strncmp(dot, ".gif", 4)))
        return zt_icon("picture", 16);
    if (dot && (!strncmp(dot, ".txt", 4) || !strncmp(dot, ".md", 3) || !strncmp(dot, ".doc", 4) || !strncmp(dot, ".readme", 7)))
        return zt_icon("text", 16);
    return zt_icon("document", 16);
}
static void layout(void)
{
    int ch = zt_th.control;
    hh = zx_head_h();
    ph = have_arc ? ch + U : 0;
    sh = zx_fh(ZF_SMALL) + 2 * U;
    bw_ex = zx_buttonw("Extract");
    bw_add = zx_buttonw("Add");
    bw_new = zx_buttonw("New");
    ex_bx = zx_W - 3 * U - bw_ex;
    add_bx = ex_bx - 2 * U - bw_add;
    new_bx = add_bx - 2 * U - bw_new;
    search.y = (hh - ch) / 2; search.h = ch;
    search.w = zx_W >= 120 * U ? 44 * U : 0;
    search.x = new_bx - 3 * U - search.w;
    int by = hh, bh = bar.kind ? zx_bar_h() : 0;
    bar.x = 0; bar.y = by; bar.w = zx_W; bar.h = bh;
    if (bar.field) bar.field = ask == 1 ? &destf : ask == 2 || ask >= 5 ? &namef : &pass;
    T.x = 0; T.y = hh + bh + ph; T.w = zx_W; T.h = zx_H - T.y - sh;
    T.cell = cell; T.colour = colour; T.icon = icon;
    T.count = nr;
}
static void draw_head(void)
{
    unsigned bg = C(ZC_WINDOW);
    int ch = zt_th.control, y = (hh - ch) / 2, busy = job.pid && !job.done;
    zt_fill(zx_win, 0, 0, zx_W, hh, bg);
    zt_fill(zx_win, 0, hh - 1, zx_W, 1, C(ZC_BORDER));
    int tx = 3 * U;
    const char *t = have_arc ? base(arcpath) : "No archive";
    int room = (search.w ? search.x : new_bx) - tx - 3 * U;
    int fy = zx_ty(ZF_BOLD, 0, hh / 2 + U);
    zx_text(ZF_BOLD, tx, have_arc ? fy : zx_ty(ZF_BOLD, 0, hh), room, C(ZC_TEXT), (int)bg, t);
    if (have_arc) {
        char s[120], sz[16];
        zx_size(sz, (unsigned)tot_size);
        snprintf(s, sizeof s, "%s, %d member%s, %s%s", az_kind_word(A.kind), nm, nm == 1 ? "" : "s", sz,
                 az_writable(A.kind) ? "" : ", read only");
        zx_text(ZF_SMALL, tx, hh / 2 + U / 2, room, C(ZC_DIM), (int)bg, s);
    }
    if (search.w) { search.focus = search_focus; zx_field_draw(&search, bg); }
    zx_button(new_bx, y, bw_new, ch, "New", (busy ? ZXB_OFF : 0) | (hot == 3 ? ZXB_HOT : 0), bg);
    zx_button(add_bx, y, bw_add, ch, "Add", (busy || !have_arc ? ZXB_OFF : 0) | (hot == 2 ? ZXB_HOT : 0), bg);
    zx_button(ex_bx, y, bw_ex, ch, "Extract", (busy || !nm ? ZXB_OFF : ZXB_DEF) | (hot == 1 ? ZXB_HOT : 0), bg);
}
/* the path inside the archive: its parts as buttons */
static short pxs[16], pws[16], pcut[16];
static int nparts;
static void path_part(int *x, int y, const char *s, int n, int cut, int last)
{
    unsigned bg = C(ZC_GROUP);
    char part[64];
    snprintf(part, sizeof part, "%.*s", n, s);
    if (nparts) { zt_text(zx_win, ZF_UI, *x, zx_ty(ZF_UI, y, ph), C(ZC_DIM), (int)bg, ">", 1); *x += zx_tw(ZF_UI, ">") + U; }
    int w = zx_tw(ZF_UI, part) + 2 * U;
    zx_text(ZF_UI, *x + U, zx_ty(ZF_UI, y, ph), zx_W - *x, last ? C(ZC_TEXT) : C(ZC_ACCENT), (int)bg, part);
    pxs[nparts] = (short)*x; pws[nparts] = (short)w; pcut[nparts] = (short)cut;
    nparts++;
    *x += w + U;
}
static void draw_path(void)
{
    if (!ph) return;
    int y = T.y - ph, x = 3 * U;
    zt_fill(zx_win, 0, y, zx_W, ph, C(ZC_GROUP));
    zt_fill(zx_win, 0, y + ph - 1, zx_W, 1, C(ZC_BORDER));
    nparts = 0;
    const char *b = base(arcpath);
    path_part(&x, y, b, (int)strlen(b), 0, !cwd[0]);
    for (const char *s = cwd; *s && nparts < 16;) {
        const char *e = strchr(s, '/');
        int end = e ? (int)(e - cwd) : (int)strlen(cwd);
        path_part(&x, y, s, end - (int)(s - cwd), end, !e);
        s = e ? e + 1 : cwd + end;
    }
}
static void draw_table(void)
{
    if (!nr) {
        unsigned bg = C(ZC_FIELD);
        zt_fill(zx_win, T.x, T.y, T.w, T.h, bg);
        const char *t = !have_arc ? (listerr[0] ? listerr : "Open an archive, or drop files here to make a new one.") :
                        search.e.n ? "Nothing matches the search." : listerr[0] ? listerr : "This folder is empty.";
        zx_text(ZF_UI, T.x + 4 * U, T.y + 6 * U, T.w - 8 * U, C(ZC_DIM), (int)bg, t);
        if (!have_arc) {
            const char *h = "zip, tar, tar.gz and gz are made and changed; LhA and LZX are read.";
            zx_text(ZF_SMALL, T.x + 4 * U, T.y + 6 * U + zx_fh(ZF_UI) + 2 * U, T.w - 8 * U, C(ZC_DIM), (int)bg, h);
        }
        return;
    }
    T.sortcol = sortcol;
    T.desc = sortdesc;
    zx_table_draw(&T);
}
static void draw_status(void)
{
    unsigned bg = C(ZC_WINDOW);
    int y = zx_H - sh;
    zt_fill(zx_win, 0, y, zx_W, sh, bg);
    zt_fill(zx_win, 0, y, zx_W, 1, C(ZC_BORDER));
    char s[200];
    int nmk = 0;
    for (int i = 0; i < nr; i++) nmk += mark[i];
    if (job.pid && !job.done) {
        int pw = zx_W / 3;
        zx_progress(zx_W - pw - 3 * U, y + (sh - 2 * U) / 2, pw, (int)(job_done_b >> 10), (int)(job_total_b >> 10) + 1);
        snprintf(s, sizeof s, "%s", job_what);
        zx_text(ZF_SMALL, 3 * U, zx_ty(ZF_SMALL, y, sh), zx_W - pw - 9 * U, C(ZC_TEXT), (int)bg, s);
        return;
    }
    if (nmk) snprintf(s, sizeof s, "%d of %d marked", nmk, nr);
    else snprintf(s, sizeof s, "%d item%s here", nr, nr == 1 ? "" : "s");
    zx_text(ZF_SMALL, 3 * U, zx_ty(ZF_SMALL, y, sh), zx_W - 6 * U, C(ZC_DIM), (int)bg, s);
}
static void draw(unsigned d)
{
    if (d & D_HEAD) draw_head();
    if (d & D_BAR) zx_bar_draw(&bar);
    if (d & D_PATH) draw_path();
    if (d & D_TABLE) draw_table();
    if (d & D_STATUS) draw_status();
}
static void refresh(void)
{
    rows();
    T.count = nr;
    if (T.sel >= nr) T.sel = nr - 1;
    if (T.sel < 0 && nr) T.sel = 0;
    T.top = 0;
    layout();
    zx_dirty = ZX_ALL;
}
static void go_in(const char *dir)
{
    snprintf(cwd, sizeof cwd, "%s", dir);
    T.sel = 0;
    zx_field_set(&search, "");
    refresh();
    zx_say_verbose("folder \"%s\": %d items", cwd, nr);
}
static void go_up(void)
{
    char *s = strrchr(cwd, '/');
    if (s) *s = 0; else cwd[0] = 0;
    go_in(cwd);
}
/* the chosen members' full names: the marked rows, else the current one (a folder's name takes what is below it) */
static int chosen(char ***out)
{
    int n = 0, any = 0;
    for (int i = 0; i < nr; i++) any |= mark[i];
    char **v = calloc((u32)(nr + 1), sizeof *v);
    if (!v) return 0;
    for (int i = 0; i < nr; i++) {
        if (any ? !mark[i] : i != T.sel) continue;
        char *s = malloc(strlen(cwd) + (u32)R[i].nlen + 2);
        if (!s) break;
        sprintf(s, "%s%s%.*s", cwd, cwd[0] ? "/" : "", R[i].nlen, R[i].name);
        v[n++] = s;
    }
    *out = v;
    return n;
}
static void free_list(char **v, int n) { for (int i = 0; i < n; i++) free(v[i]); free(v); }

/* ---- a job: this program's command line in a child ---- */
static void on_line(struct zrun *r, const char *l)
{
    (void)r;
    if (l[0] == 'P' && l[1] == ' ') {
        char *e;
        job_done_b = strtoul(l + 2, &e, 10);
        job_total_b = strtoul(e, 0, 10);
        zx_dirty |= D_STATUS;
        return;
    }
    if (l[0] == 'D' && l[1] == ' ') { snprintf(job_dest, sizeof job_dest, "%s", l + 2); return; }
    if (l[0] == 'E' && l[1] == ' ') { job_fail = atoi(strchr(l + 2, ' ') ? strchr(l + 2, ' ') + 1 : "0"); return; }
    if (!strncmp(l, ME ": ", sizeof ME + 1)) { snprintf(job_err, sizeof job_err, "%s", l + sizeof ME + 1); job_fail++; }
    zx_say_verbose("job: %s", l);
}
static void start_job(int kind, char **argv, const char *what)
{
    if (job.pid && !job.done) { zx_bar_set(&bar, ZXI_ERR, "%s is still running", job_what); return; }
    snprintf(job_what, sizeof job_what, "%s", what);
    job_kind = kind;
    job_done_b = job_total_b = 0;
    job_fail = 0;
    job_err[0] = job_dest[0] = 0;
    job.on_line = on_line;
    int r = zrun_start(&job, argv);
    if (r < 0) zx_bar_set(&bar, ZXI_ERR, "%s: %s", what, zstrerror(r) ? zstrerror(r) : "cannot start");
    zx_say_verbose("job %s", what);
    zx_dirty = ZX_ALL;
}
static void job_end(void)
{
    zx_say_verbose("job %s ended: status %d, %d failed", job_what, job.status, job_fail);
    if (job_kind == 1) {                /* extract */
        if (job.status == 0) zx_bar_set(&bar, ZXI_OK, "Extracted into %s", job_dest);
        else zx_bar_set(&bar, ZXI_ERR, "%d not extracted%s%s", job_fail, job_err[0] ? ": " : "", job_err);
    } else {
        if (job.status == 0) zx_bar_set(&bar, ZXI_OK, "%s: done", job_what);
        else zx_bar_set(&bar, ZXI_ERR, "%s%s%s", job_what, job_err[0] ? ": " : " failed", job_err);
        if (job_kind == 3 && job.status != 2) {  /* a new archive: open it */
            load(arcpath);
            cwd[0] = 0;
        } else if (have_arc && job.status != 2) {
            char p[ZPATH_MAX];
            snprintf(p, sizeof p, "%s", arcpath);
            load(p);
        }
        refresh();
    }
    bar.until = sys_ticks() + 800;
    layout();
    zx_dirty = ZX_ALL;
}
static char self[] = "/bin/" ME;
static void extract_to(const char *dest)
{
    char **v;
    int n = chosen(&v), all = 1;
    for (int i = 0; i < nr; i++) if (mark[i]) all = 0;
    if (T.sel < 0) n = 0;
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
    zx_field_set(&destf, d);
    zx_bar_set(&bar, ZXI_ASK, "Extract into");
    bar.until = 0;
    bar.field = &destf;
    destf.focus = 1;
    bar.btn[0] = "Cancel"; bar.btn[1] = "Extract"; bar.nbtn = 2;
    ask = 1;
    layout();
    zx_dirty = ZX_ALL;
}
static void add_paths(char **p, int n)
{
    if (!have_arc) {                    /* a new archive: its name asked */
        char d[ZPATH_MAX];
        snprintf(d, sizeof d, "%s", p[0]);
        char *s = strrchr(d, '/');
        if (s && s != d) *s = 0;
        u32 l = strlen(d);
        snprintf(d + l, sizeof d - l, "/%s.zip", n == 1 ? base(p[0]) : "Archive");
        zx_field_set(&namef, d);
        zx_bar_set(&bar, ZXI_ASK, n == 1 ? "New archive of 1 item:" : "New archive of %d items:", n);
        bar.until = 0;
        bar.field = &namef;
        namef.focus = 1;
        bar.btn[0] = "Cancel"; bar.btn[1] = "Make"; bar.nbtn = 2;
        ask = 2;
    } else if (!az_writable(A.kind)) {
        char d[ZPATH_MAX];
        snprintf(d, sizeof d, "%s", arcpath);
        char *dot = strrchr(d, '.');
        if (dot && dot > strrchr(d, '/')) *dot = 0;
        snprintf(d + strlen(d), sizeof d - strlen(d), ".zip");
        zx_field_set(&namef, d);
        zx_bar_set(&bar, ZXI_ASK, "%s archives are read only. Make a zip:", az_kind_word(A.kind));
        bar.until = 0;
        bar.field = &namef;
        namef.focus = 1;
        bar.btn[0] = "Cancel"; bar.btn[1] = "Make"; bar.nbtn = 2;
        ask = 2;
    } else {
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
        return;
    }
    free_list(pending, npending);
    pending = calloc((u32)n + 1, sizeof *pending);
    npending = 0;
    for (int i = 0; pending && i < n; i++) if ((pending[npending] = strdup(p[i]))) npending++;
    layout();
    zx_dirty = ZX_ALL;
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
    if (!have_arc || !az_writable(A.kind) || T.sel < 0) return;
    char **v;
    int n = chosen(&v);
    if (!n) { free(v); return; }
    free_list(pending, npending);
    pending = v;
    npending = n;
    if (n == 1) zx_bar_set(&bar, ZXI_ASK, "Remove %s from the archive?", base(v[0]));
    else zx_bar_set(&bar, ZXI_ASK, "Remove %d items from the archive?", n);
    bar.until = 0;
    bar.btn[0] = "Cancel"; bar.btn[1] = "Remove"; bar.nbtn = 2;
    ask = 4;
    layout();
    zx_dirty = ZX_ALL;
}
static void bar_answer(int b)
{
    int a = ask;
    ask = 0;
    bar.field = 0;
    bar.kind = 0;
    if (a == 1 && b == 1) extract_to(destf.e.b);
    else if (a == 2 && b == 1) make_new(namef.e.b);
    else if (a == 4 && b == 1) {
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
    layout();
    zx_dirty = ZX_ALL;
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
static int drag_h, press_r = -1, press_x, press_y;
static void drag_out(void)
{
    char **v;
    int n = chosen(&v);
    if (!n) { free(v); return; }
    char *paths = malloc(DPY_DNDMAX);
    u32 t0 = sys_hrtime();
    int r = paths ? take_out(v, n, "drag", paths, DPY_DNDMAX) : -ENOMEM;
    zx_say_verbose("drag: %d items taken out in %u ms: %d", n, (sys_hrtime() - t0) / 709u, r);
    if (!r) {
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
        r = dpy_call(DPY_DND, DND_START, (unsigned)&q, 0, 0);
        drag_h = r > 0 ? r : 0;
        zx_say_verbose("drag %d items: %d", n, r);
        if (r == -EBUSY) zx_bar_set(&bar, ZXI_INFO, "Ready: drag again (the button was let go while they were taken out)");
        else if (r < 0) zx_bar_set(&bar, ZXI_ERR, "drag: %s", zstrerror(r) ? zstrerror(r) : "refused");
    } else
        zx_bar_set(&bar, ZXI_ERR, "Could not take them out: %s", az_err(r));
    free(paths);
    free_list(v, n);
    layout();
    zx_dirty = ZX_ALL;
}
static void open_member(void)
{
    if (T.sel < 0 || T.sel >= nr) return;
    if (R[T.sel].dir) {
        char d[256];
        snprintf(d, sizeof d, "%s%s%.*s", cwd, cwd[0] ? "/" : "", R[T.sel].nlen, R[T.sel].name);
        go_in(d);
        return;
    }
    char *v[1];
    char nmb[300];
    snprintf(nmb, sizeof nmb, "%s%s%.*s", cwd, cwd[0] ? "/" : "", R[T.sel].nlen, R[T.sel].name);
    v[0] = nmb;
    char paths[ZPATH_MAX + 4];
    int r = take_out(v, 1, "open", paths, sizeof paths);
    if (r) { zx_bar_set(&bar, ZXI_ERR, "%s: %s", base(nmb), az_err(r)); layout(); zx_dirty = ZX_ALL; return; }
    paths[strlen(paths) - 1] = 0;
    char *av[] = { "/bin/zenith-files", "-o", paths, 0 };
    int pid = sys_spawn(av[0], av, 0);
    zx_say_verbose("open %s: %d", paths, pid);
}

/* ---- keys and the mouse ---- */
enum { A_NONE, A_OPEN, A_NEW, A_EXTRACT, A_ADD, A_REMOVE, A_FIND, A_ENTER, A_UP, A_MARK, A_ALL, A_HELP, A_QUIT, A_CANCEL, A_N };
static const char *const actname[A_N] = { "none", "open", "new", "extract", "add", "remove", "find", "enter", "up",
                                          "mark", "mark-all", "help", "quit", "cancel" };
static const char defaults[] =
    "# zenith-archive's keys (docs/man/zenith-archive.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n"
    "[main]\n<C-o> open\n<C-n> new\n<C-e> extract\n<C-d> add\n<Del> remove\n<C-f> find\n/ find\n<Return> enter\n"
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
static void chose_open(const char *p)
{
    if (!p) return;
    cwd[0] = 0;
    if (load(p)) zx_bar_set(&bar, ZXI_ERR, "%s: %s", base(p), listerr);
    refresh();
}
static void chose_add(const char *p)
{
    if (!p) return;
    char *v[1] = { (char *)p };
    add_paths(v, 1);
    layout();
    zx_dirty = ZX_ALL;
}
static void act(int a)
{
    int busy = job.pid && !job.done;
    switch (a) {
    case A_OPEN: {                      /* the kit's file chooser (D70 stage 13) */
        char d[ZPATH_MAX];
        here_dir(d, sizeof d);
        zt_choose("Open an archive", d, 0, 0, chose_open);
        break;
    }
    case A_NEW:
        zx_bar_set(&bar, ZXI_INFO, "Drop files here to make a new archive");
        bar.until = sys_ticks() + 600; close_arc(); arcpath[0] = 0; cwd[0] = 0; refresh();
        break;
    case A_EXTRACT: if (!busy) ask_extract(); break;
    case A_ADD: {                       /* a file chosen (several: drop them on the window) */
        if (busy) break;
        char d[ZPATH_MAX];
        here_dir(d, sizeof d);
        zt_choose("Add to the archive", d, 0, 0, chose_add);
        break;
    }
    case A_REMOVE: if (!busy) remove_chosen(); break;
    case A_FIND: search_focus = 1; zx_dirty |= D_HEAD; break;
    case A_ENTER: open_member(); break;
    case A_UP: if (cwd[0]) go_up(); break;
    case A_MARK: if (T.sel >= 0 && T.sel < nr) { mark[T.sel] ^= 1; if (T.sel < nr - 1) T.sel++; zx_table_show(&T); } break;
    case A_ALL: { int any = 0; for (int i = 0; i < nr; i++) any |= !mark[i]; for (int i = 0; i < nr; i++) mark[i] = (u8)any; } break;
    case A_HELP:
        zx_bar_set(&bar, ZXI_INFO, "Return opens, Backspace goes up, Space marks, Ctrl+E extracts, Del removes, drop files to add");
        bar.until = sys_ticks() + 1200;
        break;
    case A_QUIT: zx_quit = 1; break;
    case A_CANCEL:
        if (busy) { zrun_stop(&job); zx_bar_set(&bar, ZXI_INFO, "%s: stopped", job_what); }
        else if (bar.kind == ZXI_ASK) bar_answer(0);
        else if (bar.kind) bar.kind = 0;
        else if (search.e.n) { zx_field_set(&search, ""); refresh(); }
        break;
    }
    layout();
    zx_dirty = ZX_ALL;
}
static void answer_field(int b)            /* ask 5 (open) and 6 (add) */
{
    int a = ask;
    char p[ZPATH_MAX];
    snprintf(p, sizeof p, "%s", namef.e.b);
    ask = 0; bar.field = 0; bar.kind = 0;
    if (b != 1 || !p[0]) { layout(); zx_dirty = ZX_ALL; return; }
    if (a == 5) {
        cwd[0] = 0;
        if (load(p)) zx_bar_set(&bar, ZXI_ERR, "%s: %s", base(p), listerr);
        refresh();
    } else {
        char *v[1] = { p };
        add_paths(v, 1);
    }
}
static void key(const struct dpyev *e, int code)
{
    (void)e;
    if (bar.field) {
        struct zx_field *f = bar.field;
        if (code == 13) { if (ask >= 5) answer_field(1); else bar_answer(bar.nbtn - 1); return; }
        if (code == 27) { if (ask >= 5) answer_field(0); else bar_answer(0); return; }
        zx_field_key(f, code);
        zx_dirty |= D_BAR;
        return;
    }
    if (bar.kind == ZXI_ASK && (code == 13 || code == 27)) { bar_answer(code == 13 ? bar.nbtn - 1 : 0); return; }
    if (search_focus) {
        if (code == 27 || code == 13 || code == KM_DOWN) { search_focus = 0; zx_dirty |= D_HEAD; if (code == 27) act(A_CANCEL); return; }
        int r = zx_field_key(&search, code);
        if (r == ZLED_MORE) refresh();
        if (r != ZLED_OTHER) return;
    }
    if (zx_table_key(&T, code)) { zx_dirty |= D_TABLE | D_STATUS; return; }
    int a = zx_action(&K, code);
    if (a) { act(a); return; }
    if (code > 32 && code < 127 && search.w) { search_focus = 1; zx_field_key(&search, code); refresh(); }
}
static int hit(int x, int y)
{
    int ch = zt_th.control;
    if (y < hh) {
        if (y < search.y || y >= search.y + ch) return -1;
        if (x >= ex_bx && x < ex_bx + bw_ex) return 1;
        if (x >= add_bx && x < add_bx + bw_add) return 2;
        if (x >= new_bx && x < new_bx + bw_new) return 3;
        if (search.w && x >= search.x && x < search.x + search.w) return 4;
        return -1;
    }
    if (ph && y >= T.y - ph && y < T.y)
        for (int k = 0; k < nparts; k++) if (x >= pxs[k] && x < pxs[k] + pws[k]) return 20 + k;
    return -1;
}
static int downh = -1;
static void button(const struct dpyev *e)
{
    if ((e->code & 0x7F) != 1) return;
    int x = e->x, y = e->y, h = hit(x, y), b;
    if (e->code & 0x80) {
        press_r = -1;
        if (T.sb.drag) { T.sb.drag = 0; zx_dirty |= D_TABLE; }
        if (bar.down >= 0) {
            int k = zx_bar_at(&bar, x, y), was = bar.down;
            bar.down = -1;
            if (k == was) { if (ask >= 5) answer_field(k); else bar_answer(k); }
            zx_dirty = ZX_ALL;
            return;
        }
        int was = downh;
        downh = -1;
        if (h != was) return;
        if (h == 1) act(A_EXTRACT);
        else if (h == 2) act(A_ADD);
        else if (h == 3) act(A_NEW);
        else if (h >= 20) {
            int k = h - 20;
            if (k == 0) go_in("");
            else { char d[256]; snprintf(d, sizeof d, "%.*s", pcut[k], cwd); go_in(d); }
        }
        return;
    }
    if ((b = zx_bar_at(&bar, x, y)) >= 0) { bar.down = b; zx_dirty |= D_BAR; return; }
    if (bar.field && x >= bar.field->x && x < bar.field->x + bar.field->w && y >= bar.field->y && y < bar.field->y + bar.field->h) {
        zx_field_click(bar.field, x);
        zx_dirty |= D_BAR;
        return;
    }
    downh = h;
    search_focus = h == 4;
    if (h == 4) zx_field_click(&search, x);
    zx_dirty |= D_HEAD;
    if (h >= 0) return;
    int hd = zx_table_head_at(&T, x, y);
    if (hd >= 0 && hd != 2) { if (sortcol == hd) sortdesc = !sortdesc; else { sortcol = hd; sortdesc = 0; } refresh(); return; }
    if (zx_scroll_press(&T.sb, x, y)) { T.top = T.sb.pos; zx_dirty |= D_TABLE; return; }
    int r = zx_table_at(&T, x, y);
    if (r >= 0) {
        if (e->qual & (GQ_CTRL)) mark[r] ^= 1;
        T.sel = r;
        press_r = r; press_x = x; press_y = y;
        zx_dirty |= D_TABLE | D_STATUS;
        if (e->arg == 2) act(A_ENTER);
    }
}
static void motion(const struct dpyev *e)
{
    if (T.sb.drag) { if (zx_scroll_motion(&T.sb, e->y)) { T.top = T.sb.pos; zx_dirty |= D_TABLE; } return; }
    if (press_r >= 0 && (e->qual & GQ_LBUTTON) && !drag_h && !(job.pid && !job.done) &&
        (e->x - press_x > 4 * U || press_x - e->x > 4 * U || e->y - press_y > 4 * U || press_y - e->y > 4 * U)) {
        press_r = -1;
        drag_out();
        return;
    }
    int h = hit(e->x, e->y);
    if (h != hot) { hot = h; zx_dirty |= D_HEAD; }
    int bh = zx_bar_at(&bar, e->x, e->y);
    if (bh != bar.hot) { bar.hot = bh; zx_dirty |= D_BAR; }
    int r = zx_table_at(&T, e->x, e->y);
    if (r != T.hot && nr) { int o = T.hot; T.hot = r; zx_table_row(&T, o); zx_table_row(&T, r); }
}
static void drop(const char *paths)
{
    if (job.pid && !job.done) { zx_bar_set(&bar, ZXI_ERR, "%s is still running", job_what); return; }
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
        if (load(v[0])) zx_bar_set(&bar, ZXI_ERR, "%s: %s", base(v[0]), listerr);
        refresh();
    } else if (n)
        add_paths(v, n);
    free_list(v, n);
}
static void menu(int m, int item)
{
    static const u8 map[2][6] = { { A_OPEN, A_NEW, A_EXTRACT, A_ADD, A_REMOVE, A_QUIT }, { A_FIND, A_MARK, A_ALL, A_UP, A_HELP } };
    if (m >= 0 && m < 2 && item >= 0 && item < 6 && map[m][item]) act(map[m][item]);
}
static int lastbar;
static void idle(void)
{
    if (job.pid && !job.done) {
        if (zrun_poll(&job)) zx_dirty |= D_STATUS;
        if (job.done) job_end();
    }
    if (zx_bar_tick(&bar) || (bar.kind != 0) != lastbar) { lastbar = bar.kind != 0; layout(); zx_dirty = ZX_ALL; }
}
static void setting(const char *k, const char *v)
{
    if (!strcmp(k, "sort")) { sortcol = atoi(v); if (sortcol < 0 || sortcol > 3 || sortcol == 2) sortcol = 0; }
    if (!strcmp(k, "sort-desc")) sortdesc = atoi(v) != 0;
}
static struct zx_app app = { ME, "Archives", 0, 0, 0, 0, layout, draw, key, button, motion, menu, drop, idle, setting };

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
    zx_field_init(&search, "", "Search");
    zx_field_init(&destf, "", "Folder");
    zx_field_init(&namef, "", "Path");
    zx_field_init(&pass, "", "Password");
    app.w = 170 * 4;
    app.h = 110 * 4;
    app.minw = 90 * 4;
    app.minh = 50 * 4;
    if (zx_open(&app, ax, ay, ww, wh) < 0) return 1;
    zx_keys(&K, defaults, sizeof defaults - 1);
    static const char m[] = "Archive\tOpen...\tNew\tExtract...\tAdd...\tRemove\tQuit\n"
                            "Edit\tFind\tMark\tMark all\tUp a folder\tKeys\n";
    dpy_menu(zx_win, m, (int)sizeof m - 1);
    cache_dir();
    char d[ZPATH_MAX];                  /* the drag cache of an earlier run goes */
    snprintf(d, sizeof d, "%s/drag", cache);
    rm_tree(d, 0);
    snprintf(d, sizeof d, "%s/open", cache);
    rm_tree(d, 0);
    layout();
    zx_step(0, 0, 0);
    zx_say_verbose("shown in %u ms", (sys_hrtime() - t0) / 709u);
    if (a < argc) {
        char p[ZPATH_MAX];
        if (argv[a][0] != '/' && sys_getcwd(p, sizeof p) >= 0) { u32 l = strlen(p); snprintf(p + l, sizeof p - l, "/%s", argv[a]); }
        else snprintf(p, sizeof p, "%s", argv[a]);
        if (load(p)) zx_bar_set(&bar, ZXI_ERR, "%s: %s", base(p), listerr);
        refresh();
        zx_say_verbose("listed in %u ms", (sys_hrtime() - t0) / 709u);
    }
    for (;;) {
        int fds[1] = { job.out };
        if (!zx_step(fds, job.pid && !job.done && job.out >= 0 ? 1 : 0, 20)) break;
    }
    if (job.pid && !job.done) zrun_stop(&job);
    char v[8];
    snprintf(v, sizeof v, "%d", sortcol);
    zx_setting_set("sort", v);
    zx_setting_set("sort-desc", sortdesc ? "1" : "0");
    close_arc();
    zx_end();
    return 0;
}
