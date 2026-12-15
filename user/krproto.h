/* SPDX-License-Identifier: GPL-2.0-only */
/* The keyring's protocol (DESIGN D75, docs/d75-keyring.md 4; claimed in docs/claims.md, frozen once shipped): port
 * `keyring`, the D11 service /sbin/keyringd. Every request a sys_callv with its buffers declared: a[0], a[1] the input
 * bytes, a[2], a[3] the output buffer, unless said. "The file" in an input is a u32 length (big-endian; 0 none) and that
 * many bytes of the store file. */
#pragma once
#define KR_PORT "keyring"
#define KR_UNLOCK 1     /* in: u8 n, password, the file (or its first KR_HDR bytes); a[2] uid, a[3] the session's
                         * pid -> 0 open, 1 open and new (no file yet), -EACCES the password does not open it (stale) */
#define KR_LOCK   2     /* a[0] uid, a[1] pid (0: every session) -> 0 */
#define KR_STATE  3     /* a[0] uid -> KRS_* */
#define KR_GET    4     /* in: the file, service, user, host (each NUL-ended); out: the password -> its length, -ENOENT */
#define KR_LIST   5     /* in: the file; out: "service\tuser\thost\n" lines -> bytes */
#define KR_PUT    6     /* in: the file (or none), service, user, host, password; out: the new file -> its length */
#define KR_DEL    7     /* in: the file, service, user, host; out: the new file -> its length, -ENOENT */
#define KR_CHANGE 8     /* in: u8 n, old password, u8 n, new password, the file; out: the new file -> its length */
#define KR_REPAIR 9     /* in: u8 mode (KRR_*), u8 n, old password, the file; out: the new file -> its length */
#define KRR_OLD   0     /* the store opened with the old password, wrapped for the login's password */
#define KRR_NEW   1     /* a new empty store under the login's password */
#define KRS_LOCKED 0    /* locked, or no keyring */
#define KRS_OPEN   1
#define KRS_STALE  2    /* the login's password did not open it: KR_REPAIR */
