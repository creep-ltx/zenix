/* SPDX-License-Identifier: GPL-2.0-only */
/* The office programs' unsaved work kept (display/office/keep.h; docs/d127-office.md 22). The file is the document as the
 * program saves it, then its own file's name and 32 bytes: a program can read it as it is. Cold code: -Os. */
#include "iff.h"
#include "keep.h"

#define MAGIC 0x5A4B5031u               /* 'ZKP1', the last long */
#define TAIL 32                         /* longs: pid, when, the own file's size and time, the name's length, the document's, 0, MAGIC */
#define REST 300                        /* ticks without a change: the hands rest */

int keep_minutes = 1;
static char me[16], dir[290], mine[340];
static unsigned seen, seen_at, kept_edits, kept_at, first_at;
static int have, waiting, said, forced;
static unsigned asked_when = 0xFFFFFFFFu;       /* the ones as new as this have been asked about */
static char asked_file[340];

static void file_marks(const char *path, unsigned *size, unsigned *time)
{
    struct ustat st;
    *size = *time = 0xFFFFFFFFu;
    if (path[0] && sys_stat(path, &st) == 0) *size = st.size, *time = st.mtime;
}
int keep_setting(const char *k, const char *v)
{
    if (strcmp(k, "autosave")) return 0;
    keep_minutes = atoi(v);
    if (keep_minutes < 0) keep_minutes = 0;
    if (keep_minutes > 60) keep_minutes = 60;
    return 1;
}
void keep_start(const char *prog)
{
    const char *h = getenv("HOME");
    snprintf(me, sizeof me, "%s", prog);
    if (!h || !h[0] || strlen(h) > 200) { keep_minutes = 0; return; }
    snprintf(dir, sizeof dir, "%s/.cache", h);
    sys_mkdir(dir);
    strcat(dir, "/zenith-office");
    sys_mkdir(dir);
    strcat(dir, "/unsaved");
    if (sys_mkdir(dir) == 0) sys_chmod(dir, 0700);
}
static void lb(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static unsigned bl(const unsigned char *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }

int keep_now(const char *path, int (*pack)(unsigned char **))
{
    unsigned char *p;
    int n = pack(&p);
    static char full[256];              /* (its whole name: the next start may be in another directory) */
    unsigned l, size, time;
    if (n < 0) return n;
    if (path[0] && path[0] != '/' && sys_getcwd(full, sizeof full) >= 0 && (l = (unsigned)strlen(full)) + strlen(path) + 2 < sizeof full) {
        if (l && full[l - 1] != '/') full[l++] = '/';
        strcpy(full + l, path);
        path = full;
    }
    l = (unsigned)strlen(path);
    unsigned char *q = realloc(p, (unsigned)n + l + TAIL);
    if (!q) { free(p); return -ENOMEM; }
    memcpy(q + n, path, l);
    unsigned char *t = q + (unsigned)n + l;
    file_marks(path, &size, &time);
    lb(t, (unsigned)sys_getpid());
    lb(t + 4, sys_time());
    lb(t + 8, size);
    lb(t + 12, time);
    lb(t + 16, l);
    lb(t + 20, (unsigned)n);
    lb(t + 24, 0);
    lb(t + 28, MAGIC);
    if (!mine[0]) snprintf(mine, sizeof mine, "%s/%s-%x-%x", dir, me, sys_time(), sys_hrtime());
    int r = iff_save(mine, q, (unsigned)n + l + TAIL);
    free(q);
    if (r == 0) have = 1;
    return r;
}
/* when the next one is due, from now: 0 at once. Three seconds after the last change and a minute after the last one kept;
 * hands that never rest wait three times as long at most */
static int due_in(void)
{
    unsigned t = sys_ticks(), gap = (unsigned)keep_minutes * 6000u;
    if (forced) return 0;
    int g = have || said ? (int)(kept_at + gap - t) : 0, r = (int)(seen_at + REST - t), a = (int)(first_at + 3 * gap - t);
    if (r < 0) r = 0;
    if (a < 0) r = 0;
    return g > r ? g : r;
}
int keep_tick(int changed, unsigned edits, const char *path, int (*pack)(unsigned char **))
{
    if (!keep_minutes || !dir[0]) return 0;
    if (!changed) {
        if (have && !forced) keep_drop();       /* (undone back to what its file has) */
        waiting = 0;
        return 0;
    }
    if (have && edits == kept_edits && !forced) { waiting = 0; return 0; }
    if (!waiting) { waiting = 1; first_at = seen_at = sys_ticks(); seen = edits; }
    if (edits != seen) { seen = edits; seen_at = sys_ticks(); }
    if (due_in() > 0) return 0;
    unsigned t0 = sys_ticks();
    int r = keep_now(path, pack);
    unsigned took = sys_ticks() - t0;
    forced = 0;
    waiting = 0;
    kept_edits = edits;
    /* a big document on a slow disk: at most a fiftieth of the time goes to this */
    kept_at = sys_ticks();
    if (took * 50 > (unsigned)keep_minutes * 6000u) kept_at += took * 50 - (unsigned)keep_minutes * 6000u;
    if (r < 0) {
        have = have || mine[0];
        if (said) return 0;
        said = 1;
        return r;
    }
    said = 0;
    return 1;
}
int keep_wait(void)
{
    int t = waiting ? due_in() : -1;
    return t == 0 ? 1 : t;
}
void keep_drop(void)
{
    if (mine[0]) sys_unlink(mine);
    mine[0] = 0;
    have = waiting = said = forced = 0;
}

/* ---- the ones left behind ---- */
static int runs(unsigned pid)           /* the program that keeps it still runs (this one's number: an older run's file) */
{
    struct uproc p;
    if (pid == (unsigned)sys_getpid()) return 0;
    for (unsigned k = 1; sys_procinfo(k, &p) == 0; k++)
        if (p.pid == pid && p.state && p.state != 5 && !strncmp(p.name, me, sizeof p.name - 1)) return 1;
    return 0;
}
static int look(const char *file, struct kept *k)       /* its last bytes -> 1: a whole one, of a program that ended */
{
    unsigned char t[TAIL];
    unsigned size, time;
    int fd = sys_open(file, O_RDONLY), ok = 0;
    if (fd < 0) return 0;
    int end = sys_lseek(fd, 0, 2);
    if (end > TAIL && sys_lseek(fd, end - TAIL, 0) >= 0 && sys_read(fd, t, TAIL) == TAIL && bl(t + 28) == MAGIC) {
        unsigned l = bl(t + 16), n = bl(t + 20);
        if (l < sizeof k->path && n < (unsigned)end && n + l + TAIL == (unsigned)end && !runs(bl(t)) &&
            sys_lseek(fd, (int)n, 0) >= 0 && sys_read(fd, k->path, l) == (int)l) {
            k->path[l] = 0;
            k->when = bl(t + 4);
            k->n = n;
            file_marks(k->path, &size, &time);
            k->same = size == bl(t + 8) && time == bl(t + 12);
            snprintf(k->file, sizeof k->file, "%s", file);
            ok = 1;
        }
    }
    sys_close(fd);
    return ok;
}
int keep_find(struct kept *best)
{
    char **names, f[340];
    static struct kept k;
    unsigned ml = (unsigned)strlen(me);
    int found = 0, n = dir[0] ? dir_list(dir, &names) : -1;
    if (n < 0) return 0;
    for (int i = 0; i < n; i++) {
        unsigned nl = (unsigned)strlen(names[i]);
        if (strncmp(names[i], me, ml) || names[i][ml] != '-' || nl > 40) continue;
        snprintf(f, sizeof f, "%s/%s", dir, names[i]);
        if (nl > 4 && !strcmp(names[i] + nl - 4, ".new")) {     /* half a copy: cleared away when it is an hour old */
            struct ustat st;
            if (sys_stat(f, &st) == 0 && st.mtime + 3600 < sys_time()) sys_unlink(f);
            continue;
        }
        if (!strcmp(f, mine) || !look(f, &k)) continue;
        if (k.when > asked_when || (k.when == asked_when && strcmp(f, asked_file) >= 0)) continue;     /* (asked already) */
        if (found && (k.when < best->when || (k.when == best->when && strcmp(f, best->file) < 0))) continue;
        *best = k;
        found = 1;
    }
    dir_free(names, n);
    if (found) { asked_when = best->when; strcpy(asked_file, best->file); }
    return found;
}
unsigned char *keep_read(const struct kept *k)
{
    unsigned n = 0;
    char *d = zslurp(k->file, 32u << 20, &n);
    if (d && n < k->n) { free(d); d = 0; }
    return (unsigned char *)d;
}
void keep_own(const struct kept *k)
{
    snprintf(mine, sizeof mine, "%s", k->file);
    have = forced = 1;                  /* (written again at once: with this program's number in it) */
    said = 0;
}

/* ---- the question ---- */
static const struct keep_ui *ui;
static struct kept asked;
static unsigned asked_edits;
static char words[340];
static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static void get_back(void)
{
    char *d = (char *)keep_read(&asked);
    if (!d) {
        snprintf(words, sizeof words, "The copy was not read: %s", zwhy("damaged"));
        zt_info(ui->bar, ZTI_ERROR, words, 0, 0, 0);
        return;
    }
    int r = ui->take(asked.same ? asked.path : "", (unsigned char *)d, asked.n);
    free(d);
    if (r < 0) return;
    keep_own(&asked);
    if (!asked.same) snprintf(words, sizeof words, "%.80s was changed or removed since then: this is an untitled copy of the unsaved work", base(asked.path));
    else snprintf(words, sizeof words, "The unsaved work is back. It is in no file until you save it");
    zt_info(ui->bar, asked.same ? ZTI_OK : ZTI_WARN, words, 0, 0, 0);
}
static void answered(struct zt_w *w)
{
    int v = w->value;
    zt_info(ui->bar, 0, 0, 0, 0, 0);
    if (ui->done) ui->done();
    if (v == 0) {                       /* (what the program itself changed since its start, a day's recurring items, is nothing to ask about) */
        if (ui->edits() == asked_edits) get_back();
        else ui->unless(get_back);
        return;
    }
    if (v == 1) sys_unlink(asked.file);
    keep_ask(ui);
}
void keep_ask(const struct keep_ui *u)
{
    static const char *const b[] = { "Get it back", "Throw away", "Later" };
    struct zdt z;
    ui = u;
    if (!keep_find(&asked)) return;
    asked_edits = u->edits();
    zldate(asked.when, &z);
    snprintf(words, sizeof words, "%.80s has work that was never saved, from %d-%02d-%02d %02d:%02d", asked.path[0] ? base(asked.path) : "An untitled document",
             z.year, z.mon, z.day, z.hour, z.min);
    zt_info(u->bar, ZTI_WARN, words, b, 3, answered);
}
