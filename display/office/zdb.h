/* SPDX-License-Identifier: GPL-2.0-only */
/* Base's record store (DESIGN D127 4.3 and 17, docs/d127-office.md): one file of 4 KB pages holding counted B+trees
 * (a key's place by its number, and the other way, in a few page reads), a cache of a few pages, and a rollback
 * journal beside it so that a power cut at any write leaves the last saved state.
 *   zdb.c     pages, the cache, the journal, the trees
 *   zbase.c   tables, fields and records over them; indexes; queries, totals; CSV
 * Built on the PC too (tools/base-host-test.sh). No recursion; every byte of a file is checked before it is used. */
#pragma once
#include "libz.h"
#include "../lib/zdec.h"

typedef unsigned char u8;
typedef unsigned short u16;

#define ZDB_PAGE 4096
#define ZDB_KEY 64                      /* a key's longest */
#define ZDB_INLINE 1000                 /* a value longer than this lies in pages of its own */
#define ZDB_VAL 70000                   /* a value's longest */
#define ZDB_DEPTH 12                    /* a tree's levels at most (a damaged file: more is refused) */
#define ZDB_MAXPAGES 0x80000u           /* 2 GB */
#define ZDB_MINCACHE 16

/* the two files: 0 the database, 1 its journal. The program's are descriptors; the tests' are memory that can stop
 * taking writes at any byte */
struct zdb_io {
    int (*read)(void *ctx, int file, unsigned off, void *p, unsigned n);        /* -> the bytes there (fewer at the end), -errno */
    int (*write)(void *ctx, int file, unsigned off, const void *p, unsigned n); /* 0, -errno */
    int (*sync)(void *ctx);             /* what was written is on the disk -> 0, -errno */
    void *ctx;
};
struct zpg { unsigned no, tick; u8 dirty, pin, used; short hnext; u8 *d; };
struct zdb {
    struct zdb_io io;
    unsigned npages, freehead, nfree, cat, id, commits;         /* the header (page 0) */
    struct zpg *pg; int ncache; short *hhead; int nh; unsigned tick;
    u8 *tmp, *cell, *jbuf;
    int tx, jopen, changed;             /* a step is open (how deep); a group of its journal is on the disk */
    unsigned tx_npages, tx_commits, nonce, seed, jgrp, jpos, jgn; u8 *jmap;   /* the journal: the open group's place, the end, its pages */
    int dead;                           /* a failed step could not be undone: the store is left alone, its journal is kept for the next opening */
    int err;                            /* the step's first failure: everything after it fails until it is rolled back */
    unsigned seq;                       /* counts the changes: a cursor of before is stale */
    unsigned reads, writes, syncs;      /* pages read and written, syncs (the tests and -v read them) */
};
/* -> the store (cache: pages kept in memory, at least ZDB_MINCACHE), a journal left by a power cut played back first;
 * create: an empty file becomes a new store. 0: *err (-EINVAL: not a store, or damaged; -ENOENT: empty) */
struct zdb *zdb_open(const struct zdb_io *io, int cache, int create, unsigned seed, int *err);
void zdb_close(struct zdb *db);         /* (a step left open is rolled back) */
int zdb_begin(struct zdb *db);          /* steps inside steps count: the outermost one saves */
int zdb_commit(struct zdb *db);         /* -> 0, or the step's failure: then all of it is undone */
int zdb_rollback(struct zdb *db);

/* a tree is named by its first page, which never moves */
unsigned bt_create(struct zdb *db);     /* 0: db->err */
int bt_drop(struct zdb *db, unsigned root);
int bt_count(struct zdb *db, unsigned root);
unsigned bt_user(struct zdb *db, unsigned root);        /* a word of the owner's kept with the tree */
int bt_setuser(struct zdb *db, unsigned root, unsigned v);
int bt_get(struct zdb *db, unsigned root, const void *key, int klen, void *val, int cap);      /* -> its length (what fits is copied), -ENOENT */
int bt_put(struct zdb *db, unsigned root, const void *key, int klen, const void *val, int vlen);
int bt_del(struct zdb *db, unsigned root, const void *key, int klen);
int bt_rank(struct zdb *db, unsigned root, const void *key, int klen);  /* how many keys lie below it */
struct btcur { unsigned root, seq, steps, pg[ZDB_DEPTH]; u16 at[ZDB_DEPTH]; int depth, ok; };
/* -> 1: at a key, 0: past the end, -errno (-ESTALE: the tree changed since the cursor was placed) */
int bt_seek(struct zdb *db, struct btcur *c, unsigned root, const void *key, int klen);        /* the first key not below it */
int bt_seek_rank(struct zdb *db, struct btcur *c, unsigned root, int n);        /* key number n, from 0 */
int bt_next(struct zdb *db, struct btcur *c);
int bt_prev(struct zdb *db, struct btcur *c);   /* (before the first: 0) */
int bt_key(struct zdb *db, const struct btcur *c, void *key);   /* -> its length (ZDB_KEY bytes of room) */
int bt_val(struct zdb *db, const struct btcur *c, void *val, int cap);
int zdb_check(struct zdb *db, unsigned *roots, int nroots);     /* the trees given and the free pages are sound and are the whole file -> 0, -EIO */

/* ================================================================ zbase.c: tables, records, queries */
#define ZB_TABLES 32
#define ZB_FIELDS 64                    /* of a table at one time */
#define ZB_NAME 32                      /* a name's bytes with its NUL */
#define ZB_TEXT 32767                   /* a text's longest */
#define ZB_CHOICES 2000                 /* a choice field's list, bytes */
#define ZB_QUERIES 64
#define ZB_CONDS 8
#define ZB_GROUPS 2000
enum { ZFK_TEXT = 1, ZFK_NUM, ZFK_DATE, ZFK_BOOL, ZFK_CHOICE, ZFK_LONG, ZFK_LINK, ZFK_CALC, ZFK_N };    /* (a file's numbers: frozen) */
extern const char *const zb_kindname[ZFK_N];
enum { ZV_NONE, ZV_TEXT, ZV_NUM, ZV_DATE, ZV_BOOL, ZV_LINK };   /* what a record keeps (a file's numbers: frozen) */
struct zval { int kind; const char *s; int n; struct dec d; int i; };   /* text s, n; a number d; a day, yes/no or a record's number i */
struct zfield {
    u8 id, kind, tab, show;             /* its number in the records (never used twice); a link's table and the field shown of it */
    u8 dec;                             /* a number's places after the point; 255: as typed */
    u16 width;                          /* the column's, in 1/8 digits (0: by its kind) */
    unsigned index;                     /* its index's tree (0: none) */
    char name[ZB_NAME];
    char *choices;                      /* a choice's list, or a calculated field's formula: NUL after each, "" ends (malloc's; 0 none) */
};
struct ztable {
    unsigned id, root;                  /* its number in the catalog; its records' tree */
    char name[ZB_NAME];
    int nf;
    struct zfield *f;                   /* in the order shown */
    u8 nextfid, sort, desc;             /* sort: the field's id the rows are shown by (0: as entered) */
};
struct zcond { u8 fid, op; char text[62]; };
enum { ZO_IS = 1, ZO_NOT, ZO_HAS, ZO_BEGINS, ZO_GT, ZO_LT, ZO_GE, ZO_LE, ZO_EMPTY, ZO_FULL, ZO_N };     /* (frozen) */
extern const char *const zb_opname[ZO_N];
struct zquery {
    unsigned id;                        /* 0: not saved */
    char name[ZB_NAME];
    u8 table, any, ncond, sort, desc, group, totals;    /* table: its id; any: one condition is enough; group: totals for each value of this field */
    struct zcond c[ZB_CONDS];
};
struct zbase {
    struct zdb *db;
    struct ztable *t[ZB_TABLES]; int nt;
    struct zquery *q[ZB_QUERIES]; int nq;
    char point;                         /* the decimal sign numbers are shown with */
    int (*step)(int done, int of);      /* told now and then during long work; 1: stop (0: nobody) */
    /* a calculated field's value: the formula engine's, when the program has loaded it (0: such fields are empty) */
    int (*calc)(struct zbase *b, struct ztable *t, const struct zfield *f, const u8 *rec, int len, struct zval *v, char *buf, int cap);
    int (*today)(void);                 /* the day's number here (0: "today" is not understood) */
    char why[120];                      /* the last failure in words */
};
struct zbase *zb_open(const struct zdb_io *io, int cache, int create, unsigned seed, int *err);
void zb_close(struct zbase *b);
const char *zb_why(int e);              /* an error in words */
int zb_commit(struct zbase *b);         /* zdb_commit for steps around the calls below: undone, the tables in memory are read again too */
/* each of these is a step of its own unless one is open (zdb_begin): saved when it returns */
int zb_table_add(struct zbase *b, const char *name);    /* -> its place in b->t, -errno */
int zb_table_del(struct zbase *b, int t);
int zb_table_rename(struct zbase *b, int t, const char *name);
int zb_table_save(struct zbase *b, int t);              /* what was changed in b->t[t] (widths, order, the sort) kept */
int zb_field_add(struct zbase *b, int t, const char *name, int kind, const char *choices, int nchoices, int tab, int show);     /* -> its place, -errno */
int zb_field_del(struct zbase *b, int t, int f);
int zb_field_move(struct zbase *b, int t, int f, int to);
int zb_field_set(struct zbase *b, int t, int f, const char *name, int kind);    /* renamed (0: kept), another kind (0: kept) */
int zb_choice_add(struct zbase *b, int t, int f, const char *s, int n);
int zb_choices_set(struct zbase *b, int t, int f, const char *s, int n);     /* the whole list, commas between */
int zb_index(struct zbase *b, int t, int f, int on);    /* its index made (all records read once) or dropped */
struct zfield *zb_field(struct ztable *t, int fid);     /* by its id; 0: none */
int zb_table_find(const struct zbase *b, unsigned id);  /* -> its place, -1 */

/* records: bytes of (u8 field id, u8 ZV_*, the value) one after the other */
#define ZB_REC 66000
int zr_get(const u8 *rec, int len, int fid, struct zval *v);    /* as kept -> 1, 0: empty */
int zr_set(u8 *rec, int len, int cap, int fid, const struct zval *v);   /* -> the new length, -E2BIG; ZV_NONE: taken out */
/* a field's value as its kind has it (a text kept where a number is asked is read as one ...) -> 1, 0: empty */
int zb_value(struct zbase *b, struct ztable *t, const struct zfield *f, const u8 *rec, int len, struct zval *v, char *buf, int cap);
int zb_text(struct zbase *b, struct ztable *t, const struct zfield *f, const u8 *rec, int len, char *o, int cap);       /* as shown -> its length */
/* typed text -> a value of the field's kind (v->s in s or in buf) -> 0, -EINVAL (b->why) */
int zb_parse(struct zbase *b, struct ztable *t, const struct zfield *f, const char *s, int n, struct zval *v, char *buf, int cap);
int zb_count(struct zbase *b, int t);
int zb_read(struct zbase *b, int t, unsigned id, u8 *rec, int cap);     /* -> its length, -ENOENT */
int zb_write(struct zbase *b, int t, unsigned *id, const u8 *rec, int len);     /* *id 0: a new record, given its number */
int zb_delete(struct zbase *b, int t, unsigned id);

/* the rows of a table in an order: all of them by a tree (nothing in memory), or the ones a query chose */
struct zview {
    struct zbase *b; int t;
    unsigned *ids; int n;               /* ids 0: all, through the tree */
    int sort, desc;                     /* the field's place (-1: as entered); its index is the order */
    int nfull;                          /* all rows: how many have the sort field filled in (the empty ones are last either way) */
    struct btcur cur; int cur_rank;     /* the key last looked at (-1: none) */
    unsigned seq;                       /* the store's count of changes when n and nfull were read */
};
int zv_open(struct zview *v, struct zbase *b, int t, int sortfield, int desc);  /* all rows (an index is made when the field has none) */
int zv_run(struct zview *v, struct zbase *b, const struct zquery *q);   /* the rows the query chooses, sorted as it says */
void zv_free(struct zview *v);
int zv_count(struct zview *v);          /* its rows now */
int zv_id(struct zview *v, int row, unsigned *id);      /* -> 1, 0: no such row, -errno */
int zv_row(struct zview *v, unsigned id, const u8 *rec, int len);       /* where a record is shown (all rows only) -> its row, -1 */
/* the records that have `what` in a field shown (without case): a bit a record's number -> how many; *bits malloc's, *nbits its bits */
int zb_find(struct zbase *b, int t, const char *what, u8 **bits, unsigned *nbits);
int zv_next(struct zview *v, int row, int dir, const u8 *bits, unsigned nbits);        /* the next row after `row` whose record is in bits -> it, -1 */
int zq_match(struct zbase *b, struct ztable *t, const struct zquery *q, const u8 *rec, int len);
int zq_save(struct zbase *b, struct zquery *q);         /* new (id 0) or again -> its place in b->q, -errno */
int zq_del(struct zbase *b, int q);
int zq_words(struct zbase *b, const struct zquery *q, char *o, int cap);        /* "Year at least 1980 and Artist is Kraftwerk" */

/* totals: a row for each value of the group field (one row when there is none), sorted; for every number field its
 * sum, average, least and largest */
struct ztotrow { char *key; int n; struct dec *sum, *min, *max; int *cnt; u8 sk[ZDB_KEY]; int skn; };
struct ztotals { int nrow, nnum; u8 *fid; struct ztotrow *row; int more; };       /* more: groups past ZB_GROUPS were left out */
int zq_totals(struct zbase *b, struct zview *v, int groupfid, struct ztotals *o);
void zq_totals_free(struct ztotals *o);
int zq_total_text(struct zbase *b, struct ztable *t, const struct ztotals *o, int row, int col, char *out, int cap);    /* col 0 the group, 1 the count, then 4 a number field */

/* CSV: rd gives the next bytes (0: the end), wr takes them */
typedef int (*zb_rd)(void *ctx, char *p, int cap);
typedef int (*zb_wr)(void *ctx, const char *p, int n);
int zb_csv_in(struct zbase *b, const char *name, zb_rd rd, void *ctx, int *rows);       /* a new table; the fields' kinds by what the first rows hold -> its place */
int zb_csv_out(struct zbase *b, struct zview *v, char sep, zb_wr wr, void *ctx);
int zb_day(int y, int m, int d);        /* days since 1899-12-30, as Sheet counts them */
void zb_ymd(int day, int *y, int *m, int *d);
int zb_template(struct zbase *b, int which);    /* 0 addresses, 1 a collection, 2 an inventory: its tables made -> 0 */
extern const char *const zb_templates[3];
extern int zb_sortmem, zb_heaps;        /* the memory a sort may take; the heaps of keys the last index was made of */
