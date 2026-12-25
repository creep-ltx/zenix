// SPDX-License-Identifier: GPL-2.0-only
#include "libz.h"

/* tar c|x|t [v] [p] [f archive] [-C dir] [file...]   (ustar; archive defaults to standard output/input; use a pipe
 * through gzip for .tgz). Handles files, directories and symbolic links. x gives a member its permission bits only:
 * the set-user-id, set-group-id and sticky bits and the owner are restored with p, by root (audit 2026-12-24
 * userland-21: every x kept the set-id bits, and the file was the unpacker's: root's) */
static int afd, verbose, add_rc, keep_all;              /* add_rc: 1 when tar c could not add something */
/* the archive goes in pieces of 16 KB (zbigbuf; without memory 512 bytes): 512 a request made a small tree take most of its
 * time in requests. c: obuf holds on bytes to write; x and t: in bytes from the archive, ip of them taken */
static char small[512], *obuf = small;
static u32 obn = sizeof small, on, ip, in;
static void out_flush(void)
{
    u32 o = 0; int w = 0;
    while (o < on && (w = sys_write(1, obuf + o, on - o)) > 0) o += (u32)w;
    if (o < on) { dprintf(2, "tar: cannot write the archive: %s\n", zwhy("write error")); _zexit(2); }
    on = 0;
}
static void out_block(const void *b)                /* one 512-byte block of the archive being written */
{
    if (on == obn) out_flush();
    memcpy(obuf + on, b, 512); on += 512;
}
/* the header's checksum: the sum of its bytes with the checksum field counted as spaces */
static u32 hsum(const unsigned char *h) { u32 sum = 0; for (int i = 0; i < 512; i++) sum += (i >= 148 && i < 156) ? ' ' : h[i]; return sum; }
/* up to want bytes of the archive where they lie (*p): what is left of the piece read last, or of the next */
static u32 rd_some(char **p, u32 want)
{
    if (ip == in) { int r = sys_read(afd, obuf, obn); if (r <= 0) return 0; in = (u32)r; ip = 0; }
    if (want > in - ip) want = in - ip;
    *p = obuf + ip; ip += want;
    return want;
}
static int rd_full(void *b, int n) { int g = 0; char *p; u32 r; while (g < n && (r = rd_some(&p, (u32)(n - g)))) { memcpy((char *)b + g, p, r); g += (int)r; } return g; }
static int skip_blocks(u32 blocks)                         /* -> 0, or -1: the archive ends in them */
{
    char *p; u32 r;
    for (u32 left = blocks * 512; left; left -= r) if (!(r = rd_some(&p, left))) return -1;
    return 0;
}

static void put_oct(char *f, int w, u32 v) { for (int i = w - 2; i >= 0; i--) { f[i] = '0' + (v & 7); v >>= 3; } f[w - 1] = 0; }
static u32 get_oct(const char *f, int w) { u32 v = 0; for (int i = 0; i < w && f[i] >= '0' && f[i] <= '7'; i++) v = v * 8 + (f[i] - '0'); return v; }

static int write_header(const char *name, const struct ustat *st, char type, const char *link, u32 size)
{
    unsigned char h[512]; memset(h, 0, 512);
    u32 nl = strlen(name);
    if (nl > 100) { u32 cut = nl - 101; while (cut < nl && name[cut] != '/') cut++; if (cut >= nl || cut > 155) { dprintf(2, "tar: %s: name too long\n", name); add_rc = 1; return -1; }
                    memcpy(h + 345, name, cut); memcpy(h, name + cut + 1, nl - cut - 1); }
    else memcpy(h, name, nl);
    if (link && strlen(link) > 100) { dprintf(2, "tar: %s: link target too long\n", name); add_rc = 1; return -1; }
    put_oct((char *)h + 100, 8, st->mode & 07777); put_oct((char *)h + 108, 8, st->uid); put_oct((char *)h + 116, 8, st->gid);
    put_oct((char *)h + 124, 12, size); put_oct((char *)h + 136, 12, st->mtime);
    memset(h + 148, ' ', 8); h[156] = type;
    if (link) memcpy(h + 157, link, strlen(link));          /* up to 100 bytes, as ustar allows */
    memcpy(h + 257, "ustar", 5); h[262] = 0; h[263] = '0'; h[264] = '0';
    u32 sum = 0; for (int i = 0; i < 512; i++) sum += h[i];
    put_oct((char *)h + 148, 7, sum); h[154] = 0; h[155] = ' ';
    out_block(h);
    return 0;
}

/* the parts of add() that need buffers are separate functions, so the recursion (one add() per directory level)
 * carries none of them */
static void __attribute__((noinline)) add_link(const char *path, const struct ustat *st)
{
    char l[102]; int n = sys_readlink(path, l, sizeof l - 1);
    if (n < 0) { dprintf(2, "tar: %s: %s\n", path, zwhy("cannot read the link")); add_rc = 1; return; }
    if (n > 100) { dprintf(2, "tar: %s: link target longer than 100 bytes (the tar header's limit): skipped\n", path); add_rc = 1; return; }
    l[n] = 0;
    write_header(path, st, '2', l, 0);
}
static void __attribute__((noinline)) add_file(const char *path, const struct ustat *st)
{
    int fd = sys_open(path, O_RDONLY); if (fd < 0) { dprintf(2, "tar: %s: %s\n", path, zwhy("cannot open")); add_rc = 1; return; }
    if (write_header(path, st, '0', 0, st->size)) { sys_close(fd); return; }
    u32 left = st->size; int shrank = 0;
    while (left) {                                     /* exactly the size in the header: a short read is padded and said */
        if (on == obn) out_flush();
        char *b = obuf + on;                           /* (read into the piece itself, whole blocks) */
        u32 room = obn - on, want = left > room ? room : left, got = 0, all = (want + 511) & ~511u;
        while (got < want && !shrank) { int r = sys_read(fd, b + got, want - got); if (r <= 0) break; got += (u32)r; }
        memset(b + got, 0, all - got);
        if (got < want && !shrank) { dprintf(2, "tar: %s: %s: the rest is padded with zeros\n", path, got ? "file shrank" : zwhy("read error or file shrank")); shrank = add_rc = 1; }
        on += all;
        left -= want;
    }
    sys_close(fd);
}
static void add(const char *path)
{
    struct ustat st;
    if (sys_lstat(path, &st) < 0) { dprintf(2, "tar: %s: %s\n", path, zwhy("cannot stat")); add_rc = 1; return; }
    u32 t = st.mode & S_IFMT;
    if (verbose) dprintf(2, "%s\n", path);
    if (t == S_IFDIR) {
        u32 pl = strlen(path);
        char *nm = malloc(pl + 2);
        if (!nm) { dprintf(2, "tar: %s: out of memory\n", path); add_rc = 1; return; }
        memcpy(nm, path, pl); nm[pl] = '/'; nm[pl + 1] = 0;
        write_header(nm, &st, '5', 0, 0);
        free(nm);
        char **names; int nn = dir_list(path, &names);        /* heap, not stack: one level per directory */
        if (nn < 0) { dprintf(2, "tar: %s: %s\n", path, zwhy("cannot read")); add_rc = 1; return; }
        for (int i = 0; i < nn; i++) {
            char *c = path_join(path, names[i]);
            if (c) add(c); else { dprintf(2, "tar: %s/%s: %s\n", path, names[i], zwhy("cannot add")); add_rc = 1; }
            free(c);
        }
        dir_free(names, nn);
    } else if (t == S_IFLNK) add_link(path, &st);
    else if (t == S_IFREG) add_file(path, &st);
}

/* the folders on the way to p, made when missing. -1 when a part that is there is not a folder: a symbolic link that
 * stood in the directory before is not followed either (audit 2026-12-24 userland-21: a member x/f was written
 * through a link x; only the archive's own links were refused), as unlha does it */
static int mkpath(char *p)
{
    for (char *s = p + 1; *s; s++)
        if (*s == '/') {
            struct ustat st;
            *s = 0;
            int e = sys_lstat(p, &st), bad = e == 0 ? (st.mode & S_IFMT) != S_IFDIR : sys_mkdir(p) < 0;
            if (bad) dprintf(2, "tar: %s: on the way is not a directory (a link is not followed)\n", p);
            *s = '/';
            if (bad) return -1;
        }
    return 0;
}
/* what stands at the member's own name: a symbolic link there is removed, never written or changed through */
static void __attribute__((noinline)) unlink_link(const char *name)
{
    struct ustat st;
    if (sys_lstat(name, &st) == 0 && (st.mode & S_IFMT) == S_IFLNK) sys_unlink(name);
}

/* A member name made safe to extract (audit D), in place: leading slashes are dropped (the archive lands under the
 * current directory, as GNU tar does), "." parts and doubled slashes go. 0, or -1 for a name with a ".." part, which is
 * refused: it could reach outside the directory. */
static int safe_name(char *name)
{
    char *o = name, *p = name;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        char *e = p;
        while (*e && *e != '/') e++;
        u32 len = (u32)(e - p);
        if (len == 2 && p[0] == '.' && p[1] == '.') return -1;
        if (!(len == 1 && p[0] == '.')) {
            if (o != name) *o++ = '/';
            memmove(o, p, len); o += len;
        }
        p = e;
    }
    *o = 0;
    return 0;
}

/* the symbolic links this archive created: nothing later in it may be written through one of them (a member
 * "x -> /etc" followed by "x/passwd" would otherwise write /etc/passwd) */
static char **links; static u32 nlinks;
static void remember_link(const char *name)
{
    char **n = realloc(links, (nlinks + 1) * sizeof *n);
    char *c = strdup(name);
    if (!n || !c) { dprintf(2, "tar: %s: out of memory for the list of links: stopped\n", name); _zexit(1); }  /* never
                                         * forget one: a later member could be written through it */
    links = n; links[nlinks++] = c;
}
/* does NAME go through (or is it) a link this archive made? Letters compared without their case: on FFS, FAT and
 * PFS3 "X/f" is "x/f" (audit 2026-11-14 F3) */
static int same_ci(const char *a, const char *b, u32 l)
{
    for (u32 k = 0; k < l; k++) {
        char x = a[k], y = b[k];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}
static const char *through_link(const char *name)
{
    for (u32 i = 0; i < nlinks; i++) {
        u32 l = strlen(links[i]);
        if (strlen(name) >= l && same_ci(name, links[i], l) && (name[l] == '/' || name[l] == 0)) return links[i];
    }
    return 0;
}

static const char USAGE[] = "usage: tar c|x|t [v] [p] [f archive] [-C dir] [file...]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    char mode = 0; const char *file = 0, *dir = 0; int i = 1;
    for (; i < argc; i++) {
        const char *a = argv[i]; if (a[0] != '-' && i > 1) break;
        if (a[0] == '-' && a[1] == '-') zbadopt(a, USAGE);
        if (a[0] == '-') a++;
        if (!strcmp(argv[i], "-C")) { dir = argv[++i]; continue; }
        for (; *a; a++) { if (*a == 'c' || *a == 'x' || *a == 't') mode = *a; else if (*a == 'v') verbose = 1; else if (*a == 'p') keep_all = 1; else if (*a == 'f') file = argv[++i]; else if (*a == 'C') dir = argv[++i]; else zbadch(*a, USAGE); }
    }
    if (!mode) zusage(USAGE);
    obuf = zbigbuf(small, &obn);
    if (mode == 'c') {
        if (file && strcmp(file, "-")) { int fd = sys_open(file, O_WRONLY | O_CREAT | O_TRUNC); if (fd < 0) { dprintf(2, "tar: %s: %s\n", file, zwhy("cannot write")); return 1; } sys_dup2(fd, 1); sys_close(fd); }
        if (dir && sys_chdir(dir) < 0) { dprintf(2, "tar: %s: cannot enter\n", dir); return 1; }
        if (i >= argc) { dprintf(2, "tar: nothing to archive\n"); return 2; }
        for (; i < argc; i++) add(argv[i]);
        char z[512]; memset(z, 0, sizeof z); out_block(z); out_block(z); out_flush();
        return add_rc;
    }
    afd = 0;
    if (file && strcmp(file, "-")) { afd = sys_open(file, O_RDONLY); if (afd < 0) { dprintf(2, "tar: %s: %s\n", file, zwhy("cannot open")); return 1; } }
    if (mode == 'x' && dir && sys_chdir(dir) < 0) { dprintf(2, "tar: %s: cannot enter\n", dir); return 1; }
    unsigned char h[512]; int rc = 0; u32 blockno = 0;
    #define SKIP(nb) do { if (skip_blocks(nb)) { dprintf(2, "tar: unexpected end of the archive\n"); return 2; } blockno += (nb); } while (0)
    for (;;) {
        int got = rd_full(h, 512);
        if (got == 0) break;                                      /* no end blocks: accepted, as GNU tar does */
        if (got != 512) { dprintf(2, "tar: unexpected end of the archive\n"); return 2; }
        if (!h[0]) break;
        if (get_oct((char *)h + 148, 8) != hsum(h)) {             /* not a header: a damaged archive or not a tar file */
            dprintf(2, "tar: damaged archive: wrong header checksum at block %u\n", blockno);
            return 2;
        }
        blockno++;
        char name[300]; name[0] = 0;
        if (h[345]) { strncpy(name, (char *)h + 345, 155); name[155] = 0; strcat(name, "/"); }
        u32 nl = strlen(name); strncpy(name + nl, (char *)h, 100); name[nl + 100] = 0;
        u32 size = get_oct((char *)h + 124, 12), mode_bits = get_oct((char *)h + 100, 8) & 07777, mt = get_oct((char *)h + 136, 12); char type = h[156] ? h[156] : '0';
        u32 l = strlen(name); while (l > 1 && name[l - 1] == '/') name[--l] = 0;
        if (mode == 't' || verbose) {       /* (on a terminal a control character in a name is a '?', as ls shows it) */
            char shown[300];
            if (sys_isatty(1)) zname_tty(name, shown, sizeof shown); else strcpy(shown, name);
            dprintf(1, "%s%s\n", shown, type == '5' ? "/" : "");
        }
        u32 blocks = (size + 511) / 512;
        if (mode == 'x') {
            const char *lk = 0;
            char *orig = strdup(name);
            int skip = 1;
            if (safe_name(name)) { dprintf(2, "tar: %s: refused: a \"..\" part could reach outside the directory\n", orig ? orig : name); rc = 1; }
            else if (!name[0]) ;                                        /* "/" or "." alone: nothing to make */
            else if ((lk = through_link(name))) { dprintf(2, "tar: %s: refused: it goes through the symbolic link %s from this archive\n", name, lk); rc = 1; }
            else skip = 0;
            free(orig);
            if (skip) { SKIP(blocks); continue; }
        }
        if (mode == 't') { SKIP(blocks); continue; }
        int own = keep_all && sys_geteuid() == 0;       /* (p, and root: the owner and every mode bit) */
        u32 uid = get_oct((char *)h + 108, 8), gid = get_oct((char *)h + 116, 8);
        if (!own) mode_bits &= 0777;
        if (mkpath(name)) { rc = 1; SKIP(blocks); continue; }
        if (type != '5') unlink_link(name);
        if (type == '5') {
            struct ustat st;
            sys_mkdir(name);
            if (sys_lstat(name, &st) < 0 || (st.mode & S_IFMT) != S_IFDIR) { dprintf(2, "tar: %s: is there and not a directory\n", name); rc = 1; }
            else { if (own) sys_chown(name, uid, gid); sys_chmod(name, mode_bits); }
        }
        else if (type == '2') { char lk[101]; strncpy(lk, (char *)h + 157, 100); lk[100] = 0; sys_unlink(name); if (sys_symlink(lk, name) < 0) { dprintf(2, "tar: %s: cannot link\n", name); rc = 1; } else remember_link(name); }
        else if (type == '0') {
            int fd = sys_open(name, O_WRONLY | O_CREAT | O_TRUNC);
            if (fd < 0) { dprintf(2, "tar: %s: %s\n", name, zwhy("cannot create")); rc = 1; }
            u32 left = size, all = blocks * 512, n, w;
            for (char *b; all; all -= n) {
                if (!(n = rd_some(&b, all))) { dprintf(2, "tar: %s: unexpected end of the archive\n", name); if (fd >= 0) sys_close(fd); return 2; }
                w = n < left ? n : left;                /* (the last block's rest is padding) */
                if (fd >= 0 && w && sys_write(fd, b, w) != (int)w) { dprintf(2, "tar: %s: %s\n", name, zwhy("write error")); sys_close(fd); fd = -1; rc = 1; }
                left -= w;
            }
            blockno += blocks;
            if (fd >= 0) { sys_close(fd); if (own) sys_chown(name, uid, gid); sys_chmod(name, mode_bits); sys_utimes(name, mt); }
        } else SKIP(blocks);
    }
    return rc;
}
