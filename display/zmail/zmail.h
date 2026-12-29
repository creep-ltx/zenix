/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Mail (DESIGN D77, docs/d77-zenith-mail.md; docs/man/zenith-mail.txt): what its three files share. zmail.c the
 * window, the session and the reading pane; zmform.c the first-run account form; zmcomp.c the compose window. */
#pragma once
#include "libz.h"
#include "zt.h"
#include "../keys.h"
#include "../../net/mail/mail.h"
#include "../../user/mailconn.h"
#include "../../user/zkr.h"

#define ME "zenith-mail"
#define ZM_ATTMAX (4u << 20)            /* the files attached to one message, together */
#define ZM_NATT 16                      /* files attached to one message */

extern struct mail_cfg zm_cf;           /* ~/.config/mail/config (shared with mail) */
extern char zm_cfgpath[ZPATH_MAX];
extern int zm_verbose, zm_busy;
extern int zm_quiet;                    /* busy with the check for new mail nobody asked for: input goes on as ever */
extern void (*zm_later)(void);          /* what was asked for meanwhile and needs the connection: done after it */
extern struct keyset zm_keys;
enum { A_NONE, A_CHECK, A_WRITE, A_REPLY, A_ALL, A_FWD, A_DELETE, A_UNREAD, A_BACK, A_NEXT, A_PREV, A_QUIT, A_HELP,
       A_SEND, A_ATTACH, A_SAVE, A_N };

void zm_say(const char *fmt, ...);      /* -v: a line on standard output ("zenith-mail: ...") */
void zm_vsay(const char *fmt, ...);
int zm_cfg_load(void);                  /* zm_cf from zm_cfgpath -> 0, -1 (said in the bar or on stderr) */

/* zmform.c: the account form (first run, or the menu's Account); done(1) when saved, done(0) cancelled */
void zm_form_open(void (*done)(int saved));
extern char zm_form_pw[256];            /* the password typed there (wiped after use), and its tick */
extern int zm_form_remember;

/* zmcomp.c: a compose window; the message answered (0: a new one) */
enum { ZC_NEW = DRAFT_NEW, ZC_REPLY = DRAFT_REPLY, ZC_ALL = DRAFT_ALL, ZC_FWD = DRAFT_FWD };
void zm_compose(int kind, const struct mmsg *m, u32 uid);
int zm_compose_open(void);              /* a compose window is open */
/* zmail.c: the message built sent (SMTP), a copy appended to sent, the answered one marked -> 0, -1 (err) */
int zm_send(const char *msg, u32 n, char *const *rcpt, int nr, const char *from, u32 uid, int kind, char *err, int errn);
/* a canvas's text: rows of a wrapped UTF-8 text in font f, room pixels wide (zmcomp.c, shared with the reader) */
int zm_wrap(const char *s, int n, int f, int room, int *cut);    /* the bytes of the first row; *cut: a space ended it */
int zm_step(int ticks);                 /* the window's loop once (zt_step, the timers) */
int zm_form_tick(void);                 /* (zmform.c) the servers follow the address typed -> 1 while the form is open */
struct zt_w *zm_curbar(struct zt_w *b); /* progress and errors into b (0: the main window's bar) */
extern char *zm_raw;                    /* zmail.c: the message read, raw; ... */
extern unsigned zm_rawcut;              /* ... its bytes when only its first part was read, else 0 */
