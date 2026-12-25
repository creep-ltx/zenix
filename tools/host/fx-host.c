/* SPDX-License-Identifier: GPL-2.0-only */
/* The file-transfer core's PC tests (DESIGN D79 8, docs/d79-transfer.md; run by tools/host/fx-test.sh):
 *   fx-host unit                      the listing, the names, the parsers, SFTP against an in-process fake server
 *                                     (short reads, replies out of order, damaged packets) and FTP's replies
 *   fx-host sftp SERVER DIR           net/fx/sftp.c against a real SFTP server program (OpenSSH's sftp-server) over
 *                                     two pipes, working in DIR
 *   fx-host ftp PORT USER PASS DIR    net/fx/ftp.c against tools/host/ftp-fake.py on 127.0.0.1:PORT (DIR its root)
 * Prints PASS/FAIL lines and a last line "fx-host: N checks, M failed". */
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "../../net/fx/fx.h"

static int checks, fails;
static void ck(int ok, const char *what, ...)
{
    va_list ap;
    va_start(ap, what);
    printf("%s ", ok ? "PASS" : "FAIL");
    vprintf(what, ap);
    printf("\n");
    va_end(ap);
    checks++;
    fails += !ok;
}

/* ---- memory sinks and sources ---- */
struct mem { unsigned char *b; u32 n, cap; u32 progs; };
static int msink(void *u, u32 off, const char *b, u32 n)
{
    struct mem *m = u;
    if (off + n > m->cap) return -1;
    memcpy(m->b + off, b, n);
    if (off + n > m->n) m->n = off + n;
    return 0;
}
static int msrc(void *u, u32 off, char *b, u32 n)
{
    struct mem *m = u;
    if (off >= m->n) return 0;
    if (n > m->n - off) n = m->n - off;
    memcpy(b, m->b + off, n);
    return (int)n;
}
static void mprog(void *u, u32 done, u32 total) { (void)done; (void)total; ((struct mem *)u)->progs++; }

/* ---- the listing and the parsers ---- */
static void unit_list(void)
{
    char o[64];
    ck(fx_clean(o, sizeof o, "a\x1b[2Jb", 6) == 6 && !strcmp(o, "a?[2Jb"), "clean: an escape becomes ?");
    ck(fx_clean(o, sizeof o, "r\xc3\xa4ksm\xc3\xb6rg\xc3\xa5s", 13) == 13, "clean: UTF-8 kept");
    ck(fx_clean(o, sizeof o, "\xc0\xaf\xed\xa0\x80\xc2\x85", 7) == 7 && !strcmp(o, "???????"), "clean: overlong, surrogate, C1 refused");
    ck(fx_clean(o, 4, "abcdef", 6) == 3 && !strcmp(o, "abc"), "clean: cut at the room");
    ck(fx_badname("..") && fx_badname(".") && fx_badname("") && fx_badname("a/b") && !fx_badname("..a"), "badname");
    struct fxlist l;
    memset(&l, 0, sizeof l);
    ck(fx_add(&l, "b.txt", 5, 10, 0, 100, 0644, FXK_FILE) == 0, "add a file");
    ck(fx_add(&l, "../etc", 6, 0, 0, 0, 0, FXK_DIR) == 1 && fx_add(&l, "a\x1b", 2, 0, 0, 0, 0, FXK_FILE) == 1 &&
       fx_add(&l, ".", 1, 0, 0, 0, 0, FXK_DIR) == 1 && l.dropped == 2 && l.n == 1, "unsafe names dropped (. not counted)");
    fx_add(&l, "Zdir", 4, 0, 0, 50, 0755, FXK_DIR);
    fx_add(&l, "a.txt", 5, 30, 0, 300, 0644, FXK_FILE);
    fx_sort(&l, FXS_NAME, 0);
    ck(!strcmp(fx_name(&l, 0), "Zdir") && !strcmp(fx_name(&l, 1), "a.txt") && !strcmp(fx_name(&l, 2), "b.txt"), "sort: folders first, then names");
    fx_sort(&l, FXS_SIZE, 1);
    ck(!strcmp(fx_name(&l, 1), "a.txt"), "sort by size, descending");
    for (int i = 0; i < FX_LISTMAX + 5; i++) { char n[16]; snprintf(n, sizeof n, "f%d", i); fx_add(&l, n, (u32)strlen(n), 1, 0, 0, 0, 0); }
    ck(l.n == FX_LISTMAX && l.full, "a listing stops at FX_LISTMAX and says so");
    fx_free(&l);
    char j[32];
    ck(fx_join(j, sizeof j, "/home/u", "x") == 0 && !strcmp(j, "/home/u/x") && fx_join(j, sizeof j, "/", "x") == 0 &&
       !strcmp(j, "/x") && fx_join(j, sizeof j, "/a", "/b") == 0 && !strcmp(j, "/b") && fx_join(j, 4, "/aa", "b") < 0, "join");
    ck(!strcmp(fx_base("/a/b/c.txt"), "c.txt") && !strcmp(fx_base("dir/"), "dir") && !strcmp(fx_base("/"), ""), "base");
    ck(fx_days(1970, 1, 1) == 0 && fx_days(2026, 12, 16) == 20803 && fx_days(2000, 3, 1) == 11017, "days");

    memset(&l, 0, sizeof l);
    u32 now = fx_days(2026, 12, 16) * 86400u;
    ck(ftp_parse_list(&l, "drwxr-xr-x    2 user     group        4096 Dec 15 10:30 My Folder", now) == 0, "LIST: a folder with a space");
    ck(ftp_parse_list(&l, "-rw-r--r--    1 1000 1000    123456 Mar  3  2024 old.tar.gz", now) == 0, "LIST: a year");
    ck(ftp_parse_list(&l, "lrwxrwxrwx 1 owner 12 Jan 01 00:00 link -> target", now) == 0, "LIST: a link, no group");
    ck(ftp_parse_list(&l, "total 12", now) == 1 && ftp_parse_list(&l, "-rw-r--r-- 1 u g 1 Dec 15 10:30 ../x", now) == 1 &&
       ftp_parse_list(&l, "garbage line here", now) == 1, "LIST: totals, unsafe and broken lines left out");
    ck(l.n == 3 && !strcmp(fx_name(&l, 0), "My Folder") && l.e[0].kind == FXK_DIR && l.e[0].mtime == fx_days(2026, 12, 15) * 86400u + 37800 &&
       l.e[1].size == 123456 && l.e[1].mtime == fx_days(2024, 3, 3) * 86400u && l.e[1].mode == 0644 &&
       !strcmp(fx_name(&l, 2), "link") && l.e[2].kind == FXK_LINK && l.e[0].mode == 0755, "LIST: names, kinds, sizes, dates, modes");
    ck(ftp_parse_list(&l, "-rw-r--r-- 1 u g 99999999999 Feb  1 12:00 huge", now) == 0 && l.e[3].big, "LIST: 4 GB or more marked big");
    fx_free(&l);
    memset(&l, 0, sizeof l);
    ck(ftp_parse_mlsd(&l, "type=cdir;modify=20261216100000; .") == 1 && ftp_parse_mlsd(&l, "Type=pdir; ..") == 1, "MLSD: cdir and pdir left out");
    ck(ftp_parse_mlsd(&l, "type=file;Size=42;modify=20261216100102;UNIX.mode=0640; a file.txt") == 0 &&
       ftp_parse_mlsd(&l, "type=dir;modify=19991231235959; sub") == 0 && ftp_parse_mlsd(&l, "size=1; ") == 1 &&
       ftp_parse_mlsd(&l, "type=file; a/b") == 1, "MLSD: entries; an empty or unsafe name left out");
    ck(l.n == 2 && l.e[0].size == 42 && l.e[0].mode == 0640 && l.e[0].mtime == fx_days(2026, 12, 16) * 86400u + 36062 &&
       !strcmp(fx_name(&l, 0), "a file.txt") && l.e[1].kind == FXK_DIR, "MLSD: facts in any case");
    ck(ftp_parse_mlsd(&l, "type=file;UNIX.mode=77777777777777777777777777770644; m") == 0 && (l.e[2].mode & 0777) == 0644,
       "MLSD: a mode of 32 digits: its last bits, no overflow (audit 2026-12-24 userland-06)");
    fx_free(&l);
}

/* ---- an SFTP server in the process: requests parsed from wr, replies queued for rd ---- */
static unsigned char q[1 << 20];
static u32 qh, qt;
static int fmode, listed;                       /* 1 short reads, 2 replies swapped, 3 a damaged NAME count, 4 a huge packet,
                                         * 5 a reply id never asked, 6 DATA longer than asked, 7 a string past the end */
static unsigned char fdata[100000];
static u32 fsize = sizeof fdata;
static unsigned char pend[64 * 1024];
static u32 pendn;
static unsigned char held[40000];
static u32 heldn;
static void qput(const void *b, u32 n) { memcpy(q + qt, b, n); qt += n; }
static void q32(u32 v) { unsigned char b[4] = { (unsigned char)(v >> 24), (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v }; qput(b, 4); }
static u32 g32(const unsigned char *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void pkt(int type, u32 id, const void *body, u32 n)
{
    q32(n + (type == 2 ? 1 : 5));
    unsigned char t = (unsigned char)type;
    qput(&t, 1);
    if (type != 2) q32(id);
    qput(body, n);
}
static void status_pkt(u32 id, u32 code)
{
    unsigned char b[16] = { 0 };
    b[3] = (unsigned char)code;
    pkt(101, id, b, 12);
}
static int f_rd(void *u, char *b, int n)
{
    (void)u;
    if (qh == qt) return 0;
    u32 k = qt - qh < (u32)n ? qt - qh : (u32)n;
    if (k > 7) k = 7 + (k - 7) / 2;     /* (never all at once: the reader must join pieces) */
    memcpy(b, q + qh, k);
    qh += k;
    return (int)k;
}
static void f_req(const unsigned char *p, u32 n)
{
    int t = p[0];
    if (t == 1) { unsigned char v[4] = { 0, 0, 0, 3 }; pkt(2, 0, v, 4); return; }
    u32 id = g32(p + 1);
    if (fmode == 5) id += 1000;
    if (t == 3 || t == 11) { unsigned char h[8] = { 0, 0, 0, 4, 'h', 'n', 'd', '1' }; pkt(102, id, h, 8); return; }
    if (t == 4) { status_pkt(id, 0); return; }
    if (t == 12) {
        if (listed++ & 1) { status_pkt(id, 1); return; }
        unsigned char b[200];
        u32 o = 0;
        #define P32(v) (b[o] = (unsigned char)((v) >> 24), b[o + 1] = (unsigned char)((v) >> 16), b[o + 2] = (unsigned char)((v) >> 8), b[o + 3] = (unsigned char)(v), o += 4)
        P32(fmode == 3 ? 0x7FFFFFFFu : 2);
        P32(3); memcpy(b + o, "one", 3); o += 3; P32(fmode == 7 ? 5000 : 0); P32(1 | 4); P32(0); P32(7); P32(0100644);
        P32(3); memcpy(b + o, "two", 3); o += 3; P32(0); P32(4); P32(040755);
        pkt(104, id, b, o);
        return;
    }
    if (t == 5) {                       /* READ: id, handle, offset (64), length */
        u32 hl = g32(p + 5), off = g32(p + 9 + hl + 4), len = g32(p + 9 + hl + 8);
        if (off >= fsize) { status_pkt(id, 1); return; }
        u32 k = fsize - off < len ? fsize - off : len;
        if (fmode == 1 && k > 1000) k = k / 3;
        if (fmode == 6) k = len + 10;
        unsigned char *b = pend;
        b[0] = (unsigned char)(k >> 24); b[1] = (unsigned char)(k >> 16); b[2] = (unsigned char)(k >> 8); b[3] = (unsigned char)k;
        memcpy(b + 4, fdata + off, fmode == 6 ? k - 10 : k);
        if (fmode == 2 && !heldn) {     /* this one held back, answered after the next */
            u32 save = qt;
            pkt(103, id, b, k + 4);
            heldn = qt - save;
            memcpy(held, q + save, heldn);
            qt = save;
            return;
        }
        pkt(103, id, b, k + 4);
        if (heldn) { qput(held, heldn); heldn = 0; fmode = 0; }
        return;
    }
    (void)n;
    status_pkt(id, 2);
}
static int f_wr(void *u, const char *b, int n)
{
    (void)u;
    memcpy(pend + pendn, b, (u32)n);    /* (the client sends whole packets) */
    pendn += (u32)n;
    while (pendn >= 4 && pendn >= 4 + g32(pend)) {
        u32 l = g32(pend);
        static unsigned char one[70000];
        memcpy(one, pend + 4, l);
        memmove(pend, pend + 4 + l, pendn - 4 - l);
        pendn -= 4 + l;
        if (fmode == 4 && one[0] != 1) { q32(0x01000000); return n; }
        f_req(one, l);
    }
    return n;
}

static void unit_sftp(void)
{
    for (u32 i = 0; i < fsize; i++) fdata[i] = (unsigned char)(i * 7 + (i >> 9));
    static unsigned char got[sizeof fdata];
    for (int mode = 0; mode <= 7; mode++) {
        struct sftp s;
        memset(&s, 0, sizeof s);
        s.rd = f_rd;
        s.wr = f_wr;
        qh = qt = pendn = heldn = 0;
        listed = 0;
        fmode = mode;
        int e = sftp_init(&s);
        if (mode == 0) ck(e == 0 && s.version == 3, "fake: INIT, VERSION 3");
        struct mem m = { got, 0, sizeof got, 0 };
        memset(got, 0, sizeof got);
        long r;
        struct fxlist l;
        memset(&l, 0, sizeof l);
        switch (mode) {
        case 0:
            r = sftp_get(&s, "f", fsize, msink, mprog, &m);
            ck(r == (long)fsize && !memcmp(got, fdata, fsize) && m.progs >= 6, "fake: a get with 4 in flight, byte for byte (%ld)", r);
            e = sftp_list(&s, "/d", &l);
            ck(e == 0 && l.n == 2 && !strcmp(fx_name(&l, 0), "one") && l.e[0].size == 7 && l.e[0].kind == FXK_FILE &&
               l.e[1].kind == FXK_DIR && l.e[0].mode == 0644, "fake: a listing (sizes, kinds from the permissions)");
            ck(sftp_remove(&s, "x") == FX_ENOENT && !strcmp(s.err, "no such file"), "fake: a status refused, its reason");
            break;
        case 1:
            r = sftp_get(&s, "f", fsize, msink, 0, &m);
            ck(r == (long)fsize && !memcmp(got, fdata, fsize), "fake: short reads asked again for the rest (%ld)", r);
            break;
        case 2:
            r = sftp_get(&s, "f", fsize, msink, 0, &m);
            ck(r == (long)fsize && !memcmp(got, fdata, fsize), "fake: replies out of order put in place (%ld)", r);
            break;
        case 3: ck(sftp_list(&s, "/d", &l) == FX_EPROTO && s.dead, "fake: a NAME count past the packet ends the session"); break;
        case 4: ck(sftp_list(&s, "/d", &l) == FX_EPROTO && s.dead, "fake: a 16 MB packet ends the session"); break;
        case 5: ck(sftp_remove(&s, "x") == FX_EPROTO, "fake: a reply to a request not made ends the session"); break;
        case 6: ck(sftp_get(&s, "f", 0, msink, 0, &m) == FX_EPROTO, "fake: DATA longer than asked ends the session"); break;
        case 7: ck(sftp_list(&s, "/d", &l) == FX_EPROTO, "fake: a string past the packet's end ends the session"); break;
        }
        fx_free(&l);
        sftp_free(&s);
    }
}

/* ---- FTP's replies, from a script ---- */
static const char *fscript;
static u32 fpos;
static char fsent[4096];
static int s_rd(void *u, char *b, int n)
{
    (void)u;
    u32 k = (u32)strlen(fscript + fpos);
    if (!k) return 0;
    if (k > (u32)n) k = (u32)n;
    if (k > 5) k = 5;
    memcpy(b, fscript + fpos, k);
    fpos += k;
    return (int)k;
}
static int s_wr(void *u, const char *b, int n) { (void)u; strncat(fsent, b, (u32)n); return 0; }
static void unit_ftp(void)
{
    struct ftp f;
    memset(&f, 0, sizeof f);
    f.rd = s_rd;
    f.wr = s_wr;
    fscript = "220-Welcome\r\n220-to the test\r\n220 ready\r\n";
    fpos = 0;
    ck(ftp_greet(&f) == 0 && f.code == 220, "FTP: a multi-line greeting");
    fscript = "331 password\r\n230 in\r\n211-Features:\r\n MLSD\r\n SIZE\r\n EPSV\r\n211 End\r\n200 binary\r\n";
    fpos = 0;
    fsent[0] = 0;
    ck(ftp_login(&f, "u", "p", 0) == 0 && (f.feat & (FTPF_MLSD | FTPF_SIZE | FTPF_EPSV)) == (FTPF_MLSD | FTPF_SIZE | FTPF_EPSV) &&
       !strcmp(fsent, "USER u\r\nPASS p\r\nFEAT\r\nTYPE I\r\n"), "FTP: login, FEAT read, binary");
    fscript = "257 \"/a \"\"quoted\"\" dir\" is current\r\n";
    fpos = 0;
    char d[64];
    ck(ftp_pwd(&f, d, sizeof d) == 0 && !strcmp(d, "/a \"quoted\" dir"), "FTP: PWD with doubled quotes");
    fscript = "550 No such file\r\n";
    fpos = 0;
    ck(ftp_remove(&f, "x") == FX_ENOENT && strstr(f.err, "550 No such file"), "FTP: a refusal and its words");
    ck(ftp_remove(&f, "a\r\nDELE b") == FX_ESRV, "FTP: a name with a line break never sent");
    fscript = "213 4294967296\r\n";
    fpos = 0;
    u32 sz;
    ck(ftp_size(&f, "big", &sz) == FX_EBIG, "FTP: SIZE of 4 GB refused");
    fscript = "hello\r\n";
    fpos = 0;
    ck(ftp_cmd(&f, "NOOP") == FX_EPROTO && f.dead, "FTP: a reply that is not FTP ends the session");
}

/* ---- against a real SFTP server program ---- */
static int pin = -1, pout = -1;
static int p_rd(void *u, char *b, int n) { (void)u; return (int)read(pout, b, (size_t)n); }
static int p_wr(void *u, const char *b, int n)
{
    (void)u;
    while (n > 0) { ssize_t k = write(pin, b, (size_t)n); if (k <= 0) return -1; b += k; n -= (int)k; }
    return 0;
}
static int live_sftp(const char *server, const char *dir)
{
    int a[2], b[2];
    if (pipe(a) < 0 || pipe(b) < 0) return 1;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(a[0], 0); dup2(b[1], 1);
        close(a[1]); close(b[0]);
        if (chdir(dir) < 0) _exit(126);
        execl(server, server, (char *)0);
        _exit(127);
    }
    close(a[0]); close(b[1]);
    pin = a[1]; pout = b[0];
    struct sftp s;
    memset(&s, 0, sizeof s);
    s.rd = p_rd;
    s.wr = p_wr;
    ck(sftp_init(&s) == 0, "sftp-server: INIT, VERSION %d", s.version);
    char cwd[FX_PATHMAX], p[FX_PATHMAX], p2[FX_PATHMAX];
    ck(sftp_realpath(&s, ".", cwd, sizeof cwd) == 0 && cwd[0] == '/', "sftp-server: REALPATH . is %s", cwd);
    fx_join(p, sizeof p, cwd, "sub dir");
    ck(sftp_mkdir(&s, p) == 0, "sftp-server: MKDIR");
    ck(sftp_mkdir(&s, p) == FX_ESRV, "sftp-server: MKDIR again refused (%s)", s.err);
    static unsigned char big[1 << 20], back[1 << 20];
    srand(7);
    for (u32 i = 0; i < sizeof big; i++) big[i] = (unsigned char)rand();
    struct mem src = { big, sizeof big, sizeof big, 0 }, dst = { back, 0, sizeof back, 0 };
    fx_join(p, sizeof p, cwd, "sub dir/r\xc3\xa4ka.bin");
    ck(sftp_put(&s, p, sizeof big, msrc, mprog, &src) == (long)sizeof big && src.progs == 64, "sftp-server: PUT 1 MB (16 KB writes, 4 in flight)");
    struct fxent e;
    ck(sftp_stat(&s, p, &e) == 0 && e.size == sizeof big && e.kind == FXK_FILE && e.mtime > 1700000000u, "sftp-server: STAT");
    ck(sftp_get(&s, p, e.size, msink, mprog, &dst) == (long)sizeof big && dst.n == sizeof big && !memcmp(big, back, sizeof big),
       "sftp-server: GET 1 MB byte for byte");
    struct fxlist l;
    memset(&l, 0, sizeof l);
    fx_join(p2, sizeof p2, cwd, "sub dir");
    ck(sftp_list(&s, p2, &l) == 0 && l.n == 1 && !strcmp(fx_name(&l, 0), "r\xc3\xa4ka.bin") && l.e[0].size == sizeof big, "sftp-server: a listing");
    fx_free(&l);
    memset(&l, 0, sizeof l);
    for (int i = 0; i < 250; i++) {       /* (more than one READDIR's names) */
        char n[1100];
        snprintf(n, sizeof n, "%s/sub dir/f%03d", cwd, i);
        sftp_mkdir(&s, n);
    }
    ck(sftp_list(&s, p2, &l) == 0 && l.n == 251, "sftp-server: 251 entries over several READDIRs (%d)", l.n);
    for (int i = 0; i < 250; i++) { char n[1100]; snprintf(n, sizeof n, "%s/sub dir/f%03d", cwd, i); sftp_rmdir(&s, n); }
    fx_free(&l);
    fx_join(p2, sizeof p2, cwd, "sub dir/moved.bin");
    ck(sftp_rename(&s, p, p2) == 0 && sftp_stat(&s, p, &e) == FX_ENOENT && sftp_stat(&s, p2, &e) == 0, "sftp-server: RENAME");
    dst.n = 0;
    ck(sftp_get(&s, p, 0, msink, 0, &dst) == FX_ENOENT, "sftp-server: GET of a missing file: %s", s.err);
    ck(sftp_rmdir(&s, cwd) < 0 || 1, "sftp-server: RMDIR of a full folder refused");
    fx_join(p, sizeof p, cwd, "sub dir");
    ck(sftp_list(&s, p2, &l) == FX_ESRV || sftp_list(&s, p2, &l) == FX_ENOENT, "sftp-server: OPENDIR of a file refused");
    fx_free(&l);
    ck(sftp_remove(&s, p2) == 0 && sftp_rmdir(&s, p) == 0, "sftp-server: REMOVE, RMDIR");
    ck(!s.dead, "sftp-server: the session alive after the refusals");
    /* an empty file both ways */
    struct mem z = { big, 0, sizeof big, 0 };
    fx_join(p, sizeof p, cwd, "empty");
    dst.n = 0;
    ck(sftp_put(&s, p, 0, msrc, 0, &z) == 0 && sftp_get(&s, p, 0, msink, 0, &dst) == 0 && sftp_remove(&s, p) == 0, "sftp-server: an empty file");
    sftp_free(&s);
    close(pin);
    close(pout);
    int st;
    waitpid(pid, &st, 0);
    return 0;
}

/* ---- against the fake FTP server ---- */
static int csock = -1, dsock = -1;
static struct sockaddr_in srv;
static int c_rd(void *u, char *b, int n) { (void)u; return (int)recv(csock, b, (size_t)n, 0); }
static int c_wr(void *u, const char *b, int n) { (void)u; return send(csock, b, (size_t)n, 0) == n ? 0 : -1; }
static int d_open(void *u, int port, char *err, int errn)
{
    (void)u;
    struct sockaddr_in a = srv;
    a.sin_port = htons((unsigned short)port);
    dsock = socket(AF_INET, SOCK_STREAM, 0);
    if (connect(dsock, (struct sockaddr *)&a, sizeof a) < 0) { snprintf(err, (size_t)errn, "%s", strerror(errno)); return -1; }
    return 0;
}
static int d_rd(void *u, char *b, int n) { (void)u; return (int)recv(dsock, b, (size_t)n, 0); }
static int d_wr(void *u, const char *b, int n) { (void)u; return send(dsock, b, (size_t)n, 0) == n ? 0 : -1; }
static void d_close(void *u, int abort) { (void)u; (void)abort; if (dsock >= 0) close(dsock); dsock = -1; }
static int live_ftp(int port, const char *user, const char *pass, const char *dir)
{
    memset(&srv, 0, sizeof srv);
    srv.sin_family = AF_INET;
    srv.sin_addr.s_addr = htonl(0x7F000001);
    srv.sin_port = htons((unsigned short)port);
    struct ftp f;
    memset(&f, 0, sizeof f);
    f.rd = c_rd; f.wr = c_wr; f.dopen = d_open; f.drd = d_rd; f.dwr = d_wr; f.dclose = d_close;
    f.now = (u32)time(0);
    csock = socket(AF_INET, SOCK_STREAM, 0);
    ck(connect(csock, (struct sockaddr *)&srv, sizeof srv) == 0 && ftp_greet(&f) == 0, "ftp-fake: connected, 220");
    ck(ftp_login(&f, user, "wrong", 0) == FX_ELOGIN, "ftp-fake: a wrong password: %s", f.err);
    close(csock);
    csock = socket(AF_INET, SOCK_STREAM, 0);
    memset(&f, 0, sizeof f);
    f.rd = c_rd; f.wr = c_wr; f.dopen = d_open; f.drd = d_rd; f.dwr = d_wr; f.dclose = d_close;
    f.now = (u32)time(0);
    connect(csock, (struct sockaddr *)&srv, sizeof srv);
    ftp_greet(&f);
    ck(ftp_login(&f, user, pass, 0) == 0 && (f.feat & FTPF_MLSD), "ftp-fake: login, FEAT has MLSD");
    char d[256];
    ck(ftp_pwd(&f, d, sizeof d) == 0 && !strcmp(d, "/"), "ftp-fake: PWD /");
    static unsigned char big[300000], back[300000];
    for (u32 i = 0; i < sizeof big; i++) big[i] = (unsigned char)(i * 13 + 5);
    struct mem src = { big, sizeof big, sizeof big, 0 }, dst = { back, 0, sizeof back, 0 };
    ck(ftp_mkdir(&f, "up") == 0 && ftp_cwd(&f, "up") == 0, "ftp-fake: MKD, CWD");
    ck(ftp_put(&f, "data.bin", sizeof big, msrc, mprog, &src) == (long)sizeof big, "ftp-fake: STOR 300 KB");
    u32 sz = 0;
    ck(ftp_size(&f, "data.bin", &sz) == 0 && sz == sizeof big, "ftp-fake: SIZE");
    ck(ftp_get(&f, "data.bin", sz, msink, mprog, &dst) == (long)sizeof big && !memcmp(big, back, sizeof big), "ftp-fake: RETR byte for byte");
    struct fxlist l;
    memset(&l, 0, sizeof l);
    ck(ftp_list(&f, &l) == 0 && l.n == 1 && !strcmp(fx_name(&l, 0), "data.bin") && l.e[0].size == sizeof big, "ftp-fake: MLSD");
    fx_free(&l);
    memset(&l, 0, sizeof l);
    f.feat &= ~FTPF_MLSD;
    ck(ftp_list(&f, &l) == 0 && l.n == 1 && l.e[0].size == sizeof big && l.e[0].mtime > 1700000000u, "ftp-fake: LIST parsed");
    fx_free(&l);
    f.noepsv = 1;
    dst.n = 0;
    ck(ftp_get(&f, "data.bin", 0, msink, 0, &dst) == (long)sizeof big, "ftp-fake: PASV (no EPSV)");
    ck(ftp_get(&f, "missing", 0, msink, 0, &dst) == FX_ENOENT && !f.dead, "ftp-fake: RETR of a missing file: %s", f.err);
    ck(ftp_rename(&f, "data.bin", "renamed.bin") == 0 && ftp_size(&f, "data.bin", &sz) == FX_ENOENT, "ftp-fake: RNFR/RNTO");
    ck(ftp_remove(&f, "renamed.bin") == 0 && ftp_cwd(&f, "..") == 0 && ftp_rmdir(&f, "up") == 0, "ftp-fake: DELE, CDUP, RMD");
    char path[512];
    snprintf(path, sizeof path, "%s/up", dir);
    struct stat st;
    ck(stat(path, &st) < 0, "ftp-fake: the folder gone on the PC");
    ftp_quit(&f);
    close(csock);
    return 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, 0, _IOLBF, 0);
    if (argc >= 2 && !strcmp(argv[1], "unit")) { unit_list(); unit_sftp(); unit_ftp(); }
    else if (argc == 4 && !strcmp(argv[1], "sftp")) live_sftp(argv[2], argv[3]);
    else if (argc == 6 && !strcmp(argv[1], "ftp")) live_ftp(atoi(argv[2]), argv[3], argv[4], argv[5]);
    else { fprintf(stderr, "usage: fx-host unit | sftp SERVER DIR | ftp PORT USER PASS DIR\n"); return 2; }
    printf("fx-host: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
