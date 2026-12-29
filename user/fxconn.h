/* SPDX-License-Identifier: GPL-2.0-only */
/* The file-transfer programs' connection (DESIGN D79 3, docs/d79-transfer.md; user/fxconn.c): SFTP through
 * `/bin/ssh -Z -s HOST sftp` (ssh's questions answered through the ask hook), FTP and FTPS through mailconn (the one
 * connect helper, the TLS helper), over net/fx/'s cores; local files read and written here. Passwords: the keyring
 * first (service sftp or ftp, the user, the host), then the ask hook; one the server accepted is saved when the ask
 * hook set remember. Shared by sftp and ftp (fxconn.uo) and zenith-transfer (fxconn.no, -ffixed-a5). */
#pragma once
#include "../net/fx/fx.h"
#include "mailconn.h"

enum { FXP_SFTP, FXP_FTP, FXP_FTPS };
/* the ask hook's questions: text is "new|other FINGERPRINT" (answer "yes"), a password's or a passphrase's prompt, or
 * keyboard-interactive's echoed prompt -> 0 with the answer in buf, -1 not answered (cancelled) */
enum { FXQ_HOSTKEY, FXQ_PASSWORD, FXQ_PASSPHRASE, FXQ_TEXT };

struct fxc {
    /* ---- the caller's ---- */
    int proto;                          /* FXP_* */
    char host[128];
    int port;                           /* 0: the protocol's (22, 21) */
    char user[64];                      /* "": SFTP: ssh's (the login name), FTP: anonymous */
    const char *keyfile;                /* ssh -i (0: ssh's own default) */
    int verbose;                        /* ssh -v (its lines on the error stream) */
    void (*say)(const char *msg);       /* what is going on ("connecting to ...", ssh's info lines); may be 0 */
    int (*wait)(int fd, int out, int ms);   /* as mailconn's: 1 ready, 0 not in time, < 0 cancelled; 0: poll */
    int (*ask)(int kind, const char *text, const char *note, char *buf, int cap);  /* note: "the saved password
                                         * was refused" and the like, or 0 */
    void (*prog)(u32 done, u32 total);  /* a copy's progress; may be 0 */
    int typed;                          /* (the caller's) a password was typed already: the ask hook first, not the keyring */
    int remember;                       /* (set by the ask hook) a password the server accepts is saved */
    /* ---- the connection's ---- */
    int up;                             /* connected and logged in */
    char cwd[FX_PATHMAX];               /* the remote folder (absolute) */
    char err[200];
    int pw_src;                         /* 0 none sent, 1 the keyring's, 2 typed */
    char pw[128];                       /* the last password sent (wiped once logged in) */
    struct sftp s;
    int pid, rfd, wfd;                  /* ssh and its pipes */
    struct ftp f;
    struct mlink ctl, dat;
    struct mconn *mc, *md;
    int lfd;                            /* the local file of a copy */
    u32 lpos;
};
void fxc_init(struct fxc *c);           /* zeroed, no connection */
/* "[sftp://|ftp://|ftps://][USER@]HOST[:PORT][/DIR]" or "USER@HOST:DIR" into c's protocol, user, host, port; the
 * folder into dir (cap bytes, "" none) -> 0, -1 not an address */
int fxc_parse(struct fxc *c, const char *addr, char *dir, int cap);
int fxc_open(struct fxc *c);            /* connected, logged in, cwd known -> 0, < 0 (err) */
void fxc_close(struct fxc *c, int hard);   /* hard: at once (a cancel), else a polite end */
int fxc_cd(struct fxc *c, const char *dir);     /* relative to cwd, or absolute; ".." */
int fxc_list(struct fxc *c, struct fxlist *l);  /* the current folder, sorted by name */
int fxc_size(struct fxc *c, const char *name, u32 *size, int *isdir);
/* a copy: remote name (in cwd) into the local path / the local path to the remote name; a half-made file is removed
 * -> bytes, < 0 */
long fxc_get(struct fxc *c, const char *name, const char *local, u32 size);
long fxc_put(struct fxc *c, const char *local, const char *name);
int fxc_mkdir(struct fxc *c, const char *name);
int fxc_rmdir(struct fxc *c, const char *name);
int fxc_rm(struct fxc *c, const char *name);
int fxc_rename(struct fxc *c, const char *from, const char *to);
const char *fxc_svc(const struct fxc *c);       /* the keyring's service: "sftp" or "ftp" */
