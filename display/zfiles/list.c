/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-files: the folder (zfiles.h). Read in steps (D49's batches: a record with its lstat where the filesystem
 * gives it), so a folder of thousands of entries shows its first ones at once and the window answers meanwhile;
 * sorted once when read (folders first, then the name without case: a 32-bit key of its first four bytes decides
 * most compares); the filter is a list of indexes, the entries themselves never move again. */
#include "zfiles.h"

struct list L;
int show_hidden, sort_by;

static u8 low(u8 c) { return c >= 'A' && c <= 'Z' ? (u8)(c + 32) : c; }
static u32 key_of(const char *s)
{
    u32 k = 0;
    for (int i = 0; i < 4; i++) {
        k = k << 8 | low((u8)*s);
        if (*s)
            s++;
    }
    return k;
}
void list_free(void)
{
    if (L.z)
        zdir_close(L.z);
    free(L.dir);
    free(L.e);
    free(L.pool);
    free(L.vis);
    memset(&L, 0, sizeof L);
}
char *ent_path(int i)
{
    return path_join(L.dir, NM(&L, i));
}
void ent_stat(int i)
{
    struct ent *e = &L.e[i];
    if (e->fl & F_STAT)
        return;
    e->fl |= F_STAT;
    char *p = ent_path(i);
    struct ustat st;
    if (p && sys_lstat(p, &st) == 0) {
        e->size = st.size;
        e->mtime = st.mtime;
        e->mode = (u16)st.mode;
        if (!e->type)
            e->type = (st.mode & S_IFMT) == S_IFDIR ? 2 : (st.mode & S_IFMT) == S_IFLNK ? 7 : 1;
        e->kind = (u8)kind_of_name(NM(&L, i), e->type, e->mode);
    }
    free(p);
}

/* ---- kinds by name (the contents are read only when a file is opened: main.c) ---- */
static const struct { const char *ext; u8 kind; } exts[] = {
    { "txt", K_TEXT }, { "md", K_TEXT }, { "c", K_TEXT }, { "h", K_TEXT }, { "s", K_TEXT }, { "asm", K_TEXT },
    { "py", K_SCRIPT }, { "sh", K_SCRIPT }, { "lua", K_SCRIPT }, { "rexx", K_SCRIPT }, { "awk", K_SCRIPT },
    { "doc", K_DOCUMENT }, { "guide", K_DOCUMENT }, { "html", K_DOCUMENT }, { "pdf", K_DOCUMENT },
    { "png", K_PNG }, { "iff", K_PICTURE }, { "ilbm", K_PICTURE }, { "gif", K_PICTURE }, { "jpg", K_PICTURE },
    { "jpeg", K_PICTURE }, { "bmp", K_PICTURE }, { "pic", K_PICTURE },
    { "wav", K_SOUND }, { "8svx", K_SOUND }, { "aiff", K_SOUND }, { "aif", K_SOUND }, { "mp3", K_SOUND },
    { "mod", K_MODULE }, { "xm", K_MODULE }, { "s3m", K_MODULE }, { "it", K_MODULE }, { "med", K_MODULE },
    { "lha", K_ARCHIVE }, { "lzh", K_ARCHIVE }, { "lzx", K_ARCHIVE }, { "zip", K_ARCHIVE }, { "tar", K_ARCHIVE },
    { "gz", K_ARCHIVE }, { "tgz", K_ARCHIVE }, { "adf", K_ARCHIVE },
    { "ttf", K_FONT }, { "font", K_FONT }, { "psf", K_FONT }, { "zup", K_PACKAGE },
    { "conf", K_CONFIG }, { "cfg", K_CONFIG }, { "ini", K_CONFIG }, { "prefs", K_CONFIG },
};
int kind_of_name(const char *n, int type, int mode)
{
    if (type == 2)
        return K_DIR;
    if (type == 7)
        return K_LINK;
    const char *d = strrchr(n, '.');
    if (d && d != n) {
        char x[8];
        int k = 0;
        for (d++; *d && k < 7; d++)
            x[k++] = (char)low((u8)*d);
        x[k] = 0;
        if (!*d)
            for (u32 i = 0; i < sizeof exts / sizeof exts[0]; i++)
                if (!strcmp(exts[i].ext, x))
                    return exts[i].kind;
    }
    if (mode & 0111)
        return K_PROGRAM;
    return K_FILE;
}
const char *kind_icon(int k)
{
    static const char *const ic[K_N] = { "file", "folder", "text", "picture", "sound", "module", "archive", "program",
                                         "script", "font", "package", "config", "document", "picture", "file" };
    return k >= 0 && k < K_N ? ic[k] : "file";
}
const char *kind_word(int k)
{
    static const char *const w[K_N] = { "File", "Folder", "Text", "Picture", "Sound", "Module", "Archive", "Program",
                                        "Script", "Font", "Package", "Settings", "Document", "PNG picture", "Link" };
    return k >= 0 && k < K_N ? w[k] : "File";
}

/* ---- reading ---- */
int list_open(const char *dir)
{
    list_free();
    struct ustat st;
    if (sys_stat(dir, &st) < 0)
        return -zerrno;
    if (!(L.z = zdir_open(dir)))
        return -zerrno;
    L.dmtime = st.mtime;
    L.dir = strdup(dir);
    L.cap = 128;
    L.pcap = 4096;
    L.e = malloc((u32)L.cap * sizeof *L.e);
    L.pool = malloc(L.pcap);
    L.vis = malloc((u32)L.cap * sizeof *L.vis);
    if (!L.dir || !L.e || !L.pool || !L.vis) {
        list_free();
        return -ENOMEM;
    }
    return 0;
}
static int ent_cmp(const struct ent *a, const struct ent *b)
{
    int da = a->type == 2, db = b->type == 2;
    if (da != db)
        return db - da;                 /* folders first */
    if (sort_by == 1 && a->size != b->size)
        return a->size < b->size ? 1 : -1;      /* the biggest first */
    if (sort_by == 2 && a->mtime != b->mtime)
        return a->mtime < b->mtime ? 1 : -1;    /* the newest first, as ls -t */
    if (a->key != b->key)
        return a->key < b->key ? -1 : 1;
    const char *na = L.pool + a->name, *nb = L.pool + b->name;
    for (int i = 0;; i++) {
        int x = low((u8)na[i]), y = low((u8)nb[i]);
        if (x != y || !x)
            return x != y ? x - y : strcmp(na, nb);
    }
}
static void sort_all(void)              /* a merge sort of the entries (stable; no recursion on the small stack) */
{
    int n = L.n;
    struct ent *t = n > 1 ? malloc((u32)n * sizeof *t) : 0;
    if (!t) {                           /* (no memory: insertion, slow but right) */
        for (int i = 1; i < n; i++)
            for (int j = i; j > 0 && ent_cmp(&L.e[j - 1], &L.e[j]) > 0; j--) {
                struct ent x = L.e[j];
                L.e[j] = L.e[j - 1];
                L.e[j - 1] = x;
            }
        return;
    }
    struct ent *a = L.e, *b = t;
    for (int w = 1; w < n; w *= 2) {
        for (int lo = 0; lo < n; lo += 2 * w) {
            int mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n, i = lo, j = mid, k = lo;
            while (i < mid && j < hi)
                b[k++] = ent_cmp(&a[j], &a[i]) < 0 ? a[j++] : a[i++];
            while (i < mid)
                b[k++] = a[i++];
            while (j < hi)
                b[k++] = a[j++];
        }
        struct ent *x = a;
        a = b;
        b = x;
    }
    if (a != L.e)
        memcpy(L.e, a, (u32)n * sizeof *a);
    free(t);
}
/* NAME.info beside NAME: NAME shows its Amiga icon, the .info is not listed (a hash of the names: no n x n) */
static u32 hname(const char *s, int n)
{
    u32 h = 2166136261u;
    for (int i = 0; i < n; i++)
        h = (h ^ (u8)s[i]) * 16777619u;
    return h;
}
static void info_pairs(void)
{
    u32 hs = 64;
    while (hs < 2u * (u32)L.n)
        hs *= 2;
    int *tab = malloc(hs * sizeof *tab);
    if (!tab)
        return;
    for (u32 i = 0; i < hs; i++)
        tab[i] = -1;
    for (int i = 0; i < L.n; i++) {
        const char *nm = NM(&L, i);
        u32 h = hname(nm, (int)strlen(nm)) & (hs - 1);
        while (tab[h] >= 0)
            h = (h + 1) & (hs - 1);
        tab[h] = i;
    }
    for (int i = 0; i < L.n; i++) {
        const char *nm = NM(&L, i);
        int nl = (int)strlen(nm);
        if (nl <= 5 || strcmp(nm + nl - 5, ".info"))
            continue;
        for (u32 h = hname(nm, nl - 5) & (hs - 1); tab[h] >= 0; h = (h + 1) & (hs - 1)) {
            const char *b = NM(&L, tab[h]);
            if ((int)strlen(b) == nl - 5 && !strncmp(b, nm, (u32)(nl - 5))) {
                L.e[tab[h]].fl |= F_INFO;
                L.e[i].fl |= F_ICONF;
                break;
            }
        }
    }
    free(tab);
}
int list_step(int many)
{
    if (!L.z)
        return 0;
    const struct udirx *d;
    for (int k = 0; k < many; k++) {
        if (!(d = zdir_next(L.z))) {
            zdir_close(L.z);
            L.z = 0;
            if (sort_by)
                for (int i = 0; i < L.n; i++)
                    ent_stat(i);
            sort_all();
            info_pairs();
            return 0;
        }
        if (d->name[0] == '.' && (!show_hidden || !d->name[1] || (d->name[1] == '.' && !d->name[2])))
            continue;
        u32 nl = (u32)strlen(d->name) + 1;
        if (L.n == MAXENT || L.used + nl > MAXPOOL) {
            L.cut = 1;
            continue;                   /* (the rest counted as cut, the reading ends normally) */
        }
        if (L.n == L.cap) {
            struct ent *ne = realloc(L.e, (u32)L.cap * 2 * sizeof *L.e);
            int *nv = ne ? realloc(L.vis, (u32)L.cap * 2 * sizeof *L.vis) : 0;
            if (ne)
                L.e = ne;
            if (!nv) { L.cut = 1; continue; }
            L.vis = nv;
            L.cap *= 2;
        }
        if (L.used + nl > L.pcap) {
            u32 nc = L.pcap * 2 > MAXPOOL ? MAXPOOL : L.pcap * 2;
            char *np = realloc(L.pool, nc);
            if (!np) { L.cut = 1; continue; }
            L.pool = np;
            L.pcap = nc;
        }
        struct ent *e = &L.e[L.n];
        memset(e, 0, sizeof *e);
        e->name = L.used;
        memcpy(L.pool + L.used, d->name, nl);
        L.used += nl;
        e->key = key_of(d->name);
        e->type = d->type == 1 || d->type == 2 || d->type == 7 ? (u8)d->type : d->type ? 1 : 0;
        if (d->flags & UDX_STAT) {
            e->size = d->st.size;
            e->mtime = d->st.mtime;
            e->mode = (u16)d->st.mode;
            e->fl = F_STAT;
            if (!e->type)
                e->type = (d->st.mode & S_IFMT) == S_IFDIR ? 2 : (d->st.mode & S_IFMT) == S_IFLNK ? 7 : 1;
        }
        L.n++;
        if (!e->type)
            ent_stat(L.n - 1);
        e->kind = (u8)kind_of_name(d->name, e->type, e->mode);
    }
    return 1;
}
int list_find(const char *name)
{
    for (int i = 0; i < L.n; i++)
        if (!strcmp(NM(&L, i), name))
            return i;
    return -1;
}
/* the filter: entries whose name holds f (case-insensitive); .info files beside their own file hidden */
void list_filter(const char *f)
{
    int fl = (int)strlen(f);
    L.nvis = 0;
    for (int i = 0; i < L.n; i++) {
        const char *nm = NM(&L, i);
        int nl = (int)strlen(nm);
        if (!show_hidden && (L.e[i].fl & F_ICONF))
            continue;                   /* (an icon whose file is here: the file shows it) */
        int ok = !fl;
        for (int s = 0; !ok && s + fl <= nl; s++) {
            int k = 0;
            while (k < fl && low((u8)nm[s + k]) == low((u8)f[k]))
                k++;
            ok = k == fl;
        }
        if (ok)
            L.vis[L.nvis++] = i;
    }
}
