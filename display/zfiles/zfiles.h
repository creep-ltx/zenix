/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-files, Zenith's file manager (DESIGN D70 11.2 and stage 9; docs/d70-zenith.md 25; docs/man/zenith-files.txt):
 * one window over libzt: places at the left, a path bar of the folder's parts, a filter typed into, the folder as a
 * grid of icons or a list (only what is on view is drawn; a big folder read in steps), the theme's icons, PNG
 * thumbnails (made by a helper process, cached), Amiga .info icons, copy, move, rename, the trash and delete with
 * progress (the system's commands cp, mv and rm, as files does), drag and drop between windows (DPY_DND), every key
 * from a keys file (display/keys.h, ~/.config/zenith-files/keys). */
#pragma once
#include "libz.h"
#include "zt.h"
#include "../keys.h"

typedef unsigned char u8;
typedef unsigned short u16;

/* ---- the folder (list.c) ---- */
#define MAXENT  20000                   /* entries a folder (past it the status line says so) */
#define MAXPOOL (512u * 1024)           /* bytes of names a folder */
struct ent {
    u32 name;                           /* offset into the pool */
    u32 size, mtime;
    u32 key;                            /* the name's first four bytes folded to lower case: most compares end here */
    u16 mode;
    u8 type;                            /* 1 file, 2 folder, 7 link (0: not known yet) */
    u8 fl;                              /* F_* */
    u16 img;                            /* its own picture (a thumbnail or an Amiga icon; 0 none) */
    u8 kind;                            /* K_* by its name (and mode) */
    u8 iw, ih;                          /* its picture's size */
    u8 pad;
};
#define F_STAT  1                       /* size, mtime, mode read */
#define F_SEL   2
#define F_INFO  4                       /* NAME.info is beside it */
#define F_TRIED 8                       /* its picture was looked for */
#define F_THUMB 16                      /* a picture with a thumbnail asked for */
#define F_ICONF 32                      /* an Amiga NAME.info whose NAME is here: not shown (NAME shows it) */
enum { K_FILE, K_DIR, K_TEXT, K_PICTURE, K_SOUND, K_MODULE, K_ARCHIVE, K_PROGRAM, K_SCRIPT, K_FONT, K_PACKAGE,
       K_CONFIG, K_DOCUMENT, K_PNG, K_LINK, K_N };
struct list {
    char *dir;                          /* absolute, malloc'd */
    struct ent *e;
    int n, cap;
    char *pool;
    u32 used, pcap;
    int cut;                            /* the folder had more than MAXENT entries or MAXPOOL of names */
    struct zdir *z;                     /* still being read (0: done) */
    u32 dmtime;                         /* the folder's own time when read (a change reads it again) */
    int *vis, nvis;                     /* the entries shown (the filter's), sorted */
};
#define NM(l, i) ((l)->pool + (l)->e[i].name)
extern struct list L;
extern int show_hidden, sort_by;        /* sort_by: 0 name, 1 size, 2 time */
int list_open(const char *dir);         /* -> 0, -errno: the reading starts (list_step goes on) */
int list_step(int n);                   /* up to n more records read -> 1 still reading, 0 done */
void list_free(void);
void list_filter(const char *f);        /* vis made again from the filter (case-insensitive substring) */
void ent_stat(int i);
int kind_of_name(const char *n, int type, int mode);
const char *kind_icon(int kind);
const char *kind_word(int kind);
char *ent_path(int i);                  /* malloc'd absolute path of entry i */
int list_find(const char *name);

/* ---- operations (ops.c) ---- */
enum { OP_COPY, OP_MOVE, OP_LINK, OP_DELETE, OP_TRASH };
int op_start(int what, char **src, int n, const char *dest);    /* -> 0 started, -errno (said) */
int op_busy(void);
void op_poll(void);                     /* the running command's output read, its end seen */
void op_cancel(void);
extern char op_line[96];                /* what it is doing, for the status line */
extern int op_done, op_total;           /* files done of total (0 total: not counted) */
int trash_dir(const char *path, char *out, int cap);   /* the trash's files folder for path */
int trash_restore(int *nok);            /* the selected entries of a trash folder back where they were */
int trash_empty(void);
int in_trash(void);

/* ---- pictures (pics.c): Amiga icons and PNG thumbnails ---- */
void pics_step(void);                   /* one picture of the entries on view looked for */
void pics_forget(void);                 /* the folder changed: its pictures freed */
int info_image(const char *path, int *w, int *h);   /* an Amiga NAME.info's picture uploaded -> its id, -errno */
int thumb_main(const char *src, const char *out, int size);   /* the helper: zenith-files -T SRC OUT SIZE */
int pics_busy(void);                    /* a helper still at work (its end is pics_step's to wait for) */

/* ---- the program (main.c) ---- */
extern int verbose, win, W, H;
void say(const char *fmt, ...);
void reload(void);
void redraw(void);
void draw_status(void);
void open_paths(char **p, int n);       /* each with its program */
