/* SPDX-License-Identifier: GPL-2.0-only */
/* The keyring's client (DESIGN D75, docs/d75-keyring.md 2, 5): the user's store file ~/.local/share/keyring/store read
 * and written here, as the user; the keys only in /sbin/keyringd (port `keyring`, user/krproto.h). Linked into the
 * programs that save passwords (zkr.uo; zkr.no for Zenith's programs). Every answer 0 or more, or -errno: -EACCES the
 * keyring is locked (or the password does not open it), -ENOENT no such entry, -ECONNRESET/-ENOENT from the port: no
 * keyring service. Passwords handed in are not kept; buffers holding one are wiped before they are freed. */
#pragma once
#include "krproto.h"

#define ZKR_PWMAX 127                   /* a saved password's bytes (krstore.h KR_PWMAX) */
#define ZKR_LISTMAX (256 * 160 + 1)     /* (D110) room for zkr_list's answer with every entry: krstore.h KR_LISTMAX + 1 */

/* at a login (login, dlogin): unlock UID's keyring with the password, for the session of process PID; HOME the user's
 * home (the store is used only when it is a regular file owned by UID) -> 0 open, 1 open and new, -EACCES stale */
int zkr_unlock(const char *home, int uid, const char *pw, int pid);
int zkr_lock(int uid, int pid);         /* the session PID ended (0: every session of UID) */
int zkr_state(int uid);                 /* KRS_LOCKED, KRS_OPEN, KRS_STALE; uid -1: one's own */
/* the caller's own keyring ($HOME's store) */
int zkr_get(const char *svc, const char *user, const char *host, char *pw, int room);   /* -> the length */
int zkr_put(const char *svc, const char *user, const char *host, const char *pw);
int zkr_del(const char *svc, const char *user, const char *host);
int zkr_list(char *out, int room);      /* "service\tuser\thost\n" lines, NUL-ended -> bytes */
int zkr_change(const char *oldpw, const char *newpw);    /* passwd: the store wrapped for the new password */
int zkr_repair(int mode, const char *oldpw);             /* KRR_OLD (asks the old password), KRR_NEW (store.old kept) */
int zkr_exists(void);                   /* a store file is there */
const char *zkr_why(int e);             /* the plain reason for an answer of these */
