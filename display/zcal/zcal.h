/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenith Calendar (DESIGN D80, docs/d80-calendar.md 5; docs/man/zenith-calendar.txt): what its three files share.
 * zcal.c the window, the store, the views and the helper (calsync -Z); zcedit.c the event window; zcform.c the
 * accounts and the forms. */
#pragma once
#include "libz.h"
#include "zt.h"
#include "../keys.h"
#include "../zenith/zclock.h"
#include "../zenith/ics.h"
#include "../../net/cal/cal.h"

#define ME "zenith-calendar"
#define ZK_NCAL 64                      /* calendars (the store's folders, D73's limit) */

struct zcal {                           /* a calendar: a folder of the store */
    char folder[80];
    char name[64];
    unsigned colour;                    /* 0x00RRGGBB */
    unsigned char readonly, synced, sub, other;   /* other: the .ics files right in the store */
};
struct zfile { unsigned short cal; char name[64]; };
extern struct zcal zk_cal[ZK_NCAL];
extern int zk_ncal;
extern struct zfile *zk_file;
extern int zk_nfile;
extern struct ics_store zk_st;          /* the events of the store (ics.c), src = the file's number */
extern struct zc_cfg zk_clock;          /* the panel clock's settings: its zone, 12/24, the week */
extern char zk_store[ZPATH_MAX];
extern int zk_verbose, zk_defcal;       /* defcal: the calendar new events go to */
extern struct keyset zk_keys;
enum { A_NONE, A_DAY, A_WEEK, A_PREV, A_NEXT, A_TODAY, A_MONTH, A_WEEKVIEW, A_DAYVIEW, A_NEW, A_EDIT, A_DELETE, A_SYNC,
       A_SCROLL, A_QUIT, A_HELP, A_SAVE, A_CANCEL, A_CALS, A_N };

void zk_vsay(const char *fmt, ...);     /* -v: "zenith-calendar: ..." on standard output */
void zk_say(int kind, const char *fmt, ...);    /* the main window's inline bar (ZTI_*) */
void zk_reload(void);                   /* the store read again, the view drawn again */
int zk_cal_of_file(int f);
/* the path of file f into p */
void zk_path(char *p, int cap, int cal, const char *name);
/* a sync of one folder (0: everything) through the helper; pw: a password to answer its question with (0: ask) */
void zk_sync(const char *folder, const char *account, const char *pw, int remember);
int zk_busy(void);                      /* the helper runs */
int zk_writable(int cal);
/* times: local (the clock's zone) seconds of a day */
int zk_tparse(const char *s, long *sec); /* "10:00", "9:05", "2:05 PM", "14" -> 0, -1 */
int zk_dparse(const char *s, long *day); /* "2026-12-16" -> 0, -1 */
void zk_dtext(char *o, int cap, long day);
void zk_ttext(char *o, int cap, long sec);

/* zcedit.c: the event window for occurrence (ev: zk_st's event; -1 new at day, sec), its day in the event's zone */
void zk_edit(int ev, long eday, long day, long sec, int allday);
int zk_edit_open(void);
void zk_edit_delete(void);              /* the open event window asks its delete question */
/* zcform.c */
void zk_accounts(void);                 /* the accounts window */
void zk_import(void);
void zk_export(void);
extern char zk_accpath[ZPATH_MAX];
