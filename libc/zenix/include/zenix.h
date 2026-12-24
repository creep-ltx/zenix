/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenix's own helpers for C library programs (DESIGN D27 section 6, libzenix): the buffered standard output (a
 * 4 KB buffer for descriptor 1, written when full and at exit: one system call per screen), the error texts, the
 * helpers for paths, directories and colours, and the signals' names. The same code as libz's (user/zshare.h).
 * A program uses oputs or stdout's FILE functions, never both (two buffers would mix their order). */
#ifndef _ZENIX_H_
#define _ZENIX_H_
#include <stddef.h>
void oputs(const char *s);
void oputn(const char *s, unsigned n);
void oputc(int c);
void oflush(void);
const char *zstrerror(int e);           /* an error number's text (either sign), 0 if none */
const char *zwhy(const char *dflt);     /* the text of errno (the last failure), else dflt */
/* paths and directories: no name arrays or path buffers on a 16 KB stack */
#define ZPATH_MAX 256                   /* system calls take paths of at most 255 bytes */
char *path_join(const char *dir, const char *name);  /* malloc'd "dir/name"; 0: too long (ENAMETOOLONG) or ENOMEM */
int dir_list(const char *path, char ***names);  /* malloc'd, 0-terminated names without . and ..: their count or -1 */
void dir_free(char **names, int n);
/* a directory read in batches (DESIGN D49, user/zhelp.c; the records are kernel/udirx.h's) */
struct zdir;
struct udirx;
struct zdir *zdir_open(const char *path);
const struct udirx *zdir_next(struct zdir *d);
int zdir_err(const struct zdir *d);
int zdir_fd(const struct zdir *d);
void zdir_rewind(struct zdir *d);
void zdir_close(struct zdir *d);
int path_find(const char *name, char *out, size_t max);   /* a program through $PATH, as sh finds it: 1 found */
int zrealpath(const char *in, char *out, size_t cap);     /* ., .. and links resolved: 0, or -1 */
/* colours (DESIGN D14): auto means fd is a terminal, TERM set and not "dumb", NO_COLOR not set */
int color_auto(int fd);
int color_rule(int fd, const char *term, const char *no_color);
int color_arg(const char *arg, int bare);   /* --color[=WHEN]: 0 never, 1 always, 2 auto, -1 not it, -2 bad WHEN */
#define ZC_MAX 20
int zcolor(const char *name, const char *def, char *out);   /* DESIGN D64: the colour NAME as ESC [ .. m */
int zcolor_from(const char *zc, const char *name, const char *def, char *out);   /* the same with ZENIX_COLORS's value given (sh: its variable) */
int zcoloropt(const char *arg, int bare, int *mode);
int zcolor_on(int mode);
const char *zsig_name(int sig);         /* 15 -> "TERM"; 0 if none */
int zsig_num(const char *name);         /* "TERM", "SIGTERM" or "15" -> 15; -1 if unknown */
/* the one-system helpers (docs/audit-2026-11-23-one-system.md section 3, user/zhelp.c) */
void zopt(int argc, char **argv, const char *usage);   /* --help, --version: answered, the program ends with 0 */
void zusage(const char *usage) __attribute__((noreturn));
void zbadopt(const char *opt, const char *usage) __attribute__((noreturn));
void zbadch(int c, const char *usage) __attribute__((noreturn));
void znoargs(int argc, char **argv, const char *usage);
int zoptget(int argc, char **argv, const char *opts, const char *usage);
extern int zoptnext;
extern char *zoptval;
int zisopt(int argc, char **argv, int *i, const char *usage);
void zoperands(int *argc, char ***argv, const char *usage);
char *zslurpfd(int fd, unsigned int max, unsigned int *len);
extern int zscr_rows, zscr_cols;        /* the screen (user/zscr.c): the terminal's size, SIGWINCH, the cursor */
void zscr_init(void);
int zscr_size(void);
int zscr_resized(void);
void zscr_at(int row, int col);
int zscr_move(char *b, int row, int col);  /* the escape into b (24 bytes), for a program with its own buffer */
const char *zprogname(void);
struct zdt { int year, mon, day, hour, min, sec, wday, yday; };
void zdate(unsigned int t, struct zdt *d);
long zdays(int y, int m, int d);
unsigned int zlocal(unsigned int t);    /* local time (user/ztz.h): UTC -> local seconds, for zdate */
void zldate(unsigned int t, struct zdt *d);
unsigned int zutc(unsigned int l);
const char *zlzone(unsigned int t);
char *zslurp(const char *path, unsigned int max, unsigned int *len);
#endif
