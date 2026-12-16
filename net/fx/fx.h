/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * The file-transfer protocols' core (DESIGN D79, docs/d79-transfer.md 3): SFTP version 3 (sftp.c) and FTP (ftp.c)
 * over the caller's connection, and the listing both give (list.c). No system calls: shared by the Zenix programs
 * (user/fxconn.c for sftp, ftp and zenith-transfer) and the PC's tests (tools/host/fx-test.sh). Everything from a server
 * is untrusted: every length is checked against what arrived, names are cleaned before anyone sees them, and a name
 * that could leave a folder (with '/', or "." or "..") is never given to the caller as an entry.
 */
#ifndef FX_H
#define FX_H

#ifdef FX_HOST
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned int u32;
#else
#include "../../user/libz.h"
#endif

#define FX_VERSION  "0.1b1"
#define FX_NAMEMAX  255                 /* a name's bytes (a longer one is dropped from a listing) */
#define FX_PATHMAX  1024                /* a remote path's bytes */
#define FX_LISTMAX  4000                /* entries of one listing (more: the first ones and full set) */
#define FX_ERRMAX   160

/* the answers: 0 or more, or one of these */
#define FX_ENET    -1                   /* the connection is gone (or went silent) */
#define FX_EPROTO  -2                   /* the server broke the protocol: the connection is dropped */
#define FX_ESRV    -3                   /* the server refused (err says what it said) */
#define FX_ENOMEM  -4
#define FX_ELOCAL  -5                   /* the caller's sink or source failed */
#define FX_ELOGIN  -6                   /* the user name or the password was refused */
#define FX_EBIG    -7                   /* a file of 4 GB or more */
#define FX_ENOENT  -8                   /* (FX_ESRV:) no such file */

enum { FXK_FILE, FXK_DIR, FXK_LINK, FXK_OTHER };
struct fxent {
    u32 name;                           /* its offset in the list's pool */
    u32 size, mtime;                    /* bytes (big: 4 GB or more); seconds since 1970, 0 unknown */
    unsigned short mode;                /* the permission bits (0777 and the set-id bits), 0 unknown */
    unsigned char kind, big;
};
struct fxlist {
    struct fxent *e;
    int n, cap, full;                   /* full: more than FX_LISTMAX, or memory ran out (the rest dropped) */
    char *pool;
    u32 pn, pcap;
    int dropped;                        /* names refused (unsafe or not cleanable) */
};
/* an entry: the name cleaned (fx_clean) and refused when unsafe (fx_badname) -> 0, 1 dropped, FX_ENOMEM */
int fx_add(struct fxlist *l, const char *name, u32 nlen, u32 size, int big, u32 mtime, int mode, int kind);
static inline const char *fx_name(const struct fxlist *l, int i) { return l->pool + l->e[i].name; }
void fx_free(struct fxlist *l);
enum { FXS_NAME, FXS_SIZE, FXS_TIME };
void fx_sort(struct fxlist *l, int by, int desc);      /* folders first (links to folders count as files), then by */
/* n bytes of a server's text for the screen: valid UTF-8 kept, every control character and invalid byte '?';
 * at most cap - 1 bytes and a NUL -> the length */
u32 fx_clean(char *dst, u32 cap, const char *src, u32 n);
int fx_badname(const char *s);          /* 1: empty, ".", "..", or with a '/' (not a plain name in a folder) */
int fx_join(char *out, u32 cap, const char *dir, const char *name);   /* dir/name (name absolute: itself) -> 0, -1 */
const char *fx_base(const char *path); /* the last part of a path (after the last '/', trailing '/'s ignored: "" when none) */
u32 fx_days(int y, int m, int d);       /* days from 1970-01-01 (m 1-12) */

/* a copy's ends: the sink takes bytes at an offset, the source gives them (0: the end) -> 0 / bytes, or < 0 */
typedef int (*fx_sink)(void *u, u32 off, const char *b, u32 n);
typedef int (*fx_source)(void *u, u32 off, char *b, u32 n);
typedef void (*fx_prog)(void *u, u32 done, u32 total);

/* ---- SFTP version 3 (sftp.c) ---- */
#define SFTP_BLOCK   16384              /* a READ's or WRITE's bytes */
#define SFTP_INFLIGHT 4                 /* requests a copy keeps in flight */
#define SFTP_PKTMAX  (65536 + 16)       /* a packet longer than this ends the session */
struct sftp {
    void *u;
    int (*rd)(void *u, char *b, int n);         /* some bytes (> 0), 0 the end, < 0 an error or cancelled */
    int (*wr)(void *u, const char *b, int n);   /* all n bytes: 0, or < 0 */
    /* the session's */
    unsigned char *pkt;                 /* a received packet (SFTP_PKTMAX), malloc'd at sftp_init */
    u32 plen;
    unsigned char *sb;                  /* the packet being sent (SFTP_BLOCK + 1 KB) */
    u32 id;
    int version, dead;
    int st;                             /* the last status code (SSH_FX_*) */
    char err[FX_ERRMAX];
};
int sftp_init(struct sftp *s);          /* INIT, VERSION -> 0, < 0 */
void sftp_free(struct sftp *s);         /* (the buffers; the connection is the caller's) */
int sftp_realpath(struct sftp *s, const char *path, char *out, u32 cap);
int sftp_stat(struct sftp *s, const char *path, struct fxent *e);  /* follows links; e->name unused */
int sftp_list(struct sftp *s, const char *path, struct fxlist *l);
int sftp_mkdir(struct sftp *s, const char *path);
int sftp_rmdir(struct sftp *s, const char *path);
int sftp_remove(struct sftp *s, const char *path);
int sftp_rename(struct sftp *s, const char *from, const char *to);
/* a whole file: get into sink (size: what the listing said, for progress; 0 unknown), put from source (size known)
 * -> the bytes copied, < 0 */
long sftp_get(struct sftp *s, const char *path, u32 size, fx_sink sink, fx_prog prog, void *u);
long sftp_put(struct sftp *s, const char *path, u32 size, fx_source src, fx_prog prog, void *u);

/* ---- FTP (ftp.c) ---- */
#define FTP_LINEMAX 1024
#define FTP_BLOCK   4096                /* the data connection's reads and writes */
enum { FTPF_MLSD = 1, FTPF_SIZE = 2, FTPF_EPSV = 4, FTPF_UTF8 = 8, FTPF_AUTH = 16 };
struct ftp {
    void *u;
    /* the control connection */
    int (*rd)(void *u, char *b, int n);
    int (*wr)(void *u, const char *b, int n);
    int (*starttls)(void *u, char *err, int errn);
    /* the data connection: connected to the control connection's host at port -> 0, < 0 (err); TLS on it; its
     * bytes; closed (abort 1: the copy is given up) */
    int (*dopen)(void *u, int port, char *err, int errn);
    int (*dtls)(void *u, char *err, int errn);
    int (*drd)(void *u, char *b, int n);
    int (*dwr)(void *u, const char *b, int n);
    void (*dclose)(void *u, int abort);
    void (*trace)(void *u, int out, const char *l);     /* every control line both ways, PASS hidden (may be 0) */
    u32 now;                            /* the time (LIST's dates without a year) */
    /* the session's */
    char b[1024];
    int bp, bn, dead;
    int code;                           /* the last reply's code */
    char msg[256];                      /* its first line's text, cleaned */
    int feat, prot, noepsv, tls;
    char err[FX_ERRMAX];
};
int ftp_greet(struct ftp *f);           /* the server's 220 */
/* tls: AUTH TLS first (and PROT P); user and pass -> 0, FX_ELOGIN, < 0 */
int ftp_login(struct ftp *f, const char *user, const char *pass, int tls);
int ftp_pwd(struct ftp *f, char *out, u32 cap);
int ftp_cwd(struct ftp *f, const char *dir);
int ftp_list(struct ftp *f, struct fxlist *l);          /* the current folder (MLSD, else LIST) */
int ftp_size(struct ftp *f, const char *name, u32 *size);
int ftp_mkdir(struct ftp *f, const char *name);
int ftp_rmdir(struct ftp *f, const char *name);
int ftp_remove(struct ftp *f, const char *name);
int ftp_rename(struct ftp *f, const char *from, const char *to);
long ftp_get(struct ftp *f, const char *name, u32 size, fx_sink sink, fx_prog prog, void *u);
long ftp_put(struct ftp *f, const char *name, u32 size, fx_source src, fx_prog prog, void *u);
void ftp_quit(struct ftp *f);
int ftp_cmd(struct ftp *f, const char *fmt, ...);       /* a command and its final reply -> the code, < 0 */
/* one line of LIST (a Unix ls -l line) or of MLSD into l (now: LIST's year) -> 0 added, 1 not an entry, < 0 */
int ftp_parse_list(struct fxlist *l, const char *line, u32 now);
int ftp_parse_mlsd(struct fxlist *l, const char *line);

#endif
