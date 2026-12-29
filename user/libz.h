/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "usys.h"
#define S_IFCHR 0020000                     /* a device in /dev, beside usys.h's S_IFDIR and S_IFLNK */
#include <stdarg.h>
typedef __SIZE_TYPE__ size_t;            /* the compiler's, as the C library's (DESIGN D27 6 step 2) */
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
char *strcpy(char *d, const char *s);
char *strchr(const char *s, int c);
char *strstr(const char *h, const char *n);
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
void *memmove(void *d, const void *s, size_t n);
void *malloc(size_t n);
void free(void *p);
void *rheap_alloc(u32 n);                 /* the region heap: small first-fit blocks, for servers (libz.c) */
void rheap_free(void *p);
u32 rheap_size(const void *p);             /* the bytes a block holds (with its header) */
void *xmalloc(u32 n);                     /* malloc, or "NAME: out of memory" and exit status 1 */
void *calloc(size_t n, size_t size);   /* zeroed; NULL on overflow or no memory */
void *realloc(void *p, size_t n);  /* in place if it fits; copies only the old block; NULL leaves p as it was */
int dprintf(int fd, const char *fmt, ...);   /* POSIX's: unbuffered, straight to fd (DESIGN D27 6 step 2) */
int atoi(const char *s);
const char *zwhy(const char *dflt);   /* the text of the last failure's error number (zerrno: "permission denied" ...), else dflt */
const char *zstrerror(int e);         /* strerror: the text of an error number (either sign), 0 if unknown */

/* directories and paths: every directory walker uses these (no name arrays or path buffers on the stack) */
#define ZPATH_MAX 256                         /* system calls take paths of at most 255 bytes (FS_PATHMAX) */
char *path_join(const char *dir, const char *name);   /* malloc'd "dir/name"; NULL: too long (zerrno 36) or no memory (12) */
int dir_list(const char *path, char ***names);  /* malloc'd, NULL-terminated names without . and ..; count or -1 */
int dir_list_some(const char *path, char ***names, int *err);  /* the same, but a failure part way: the names so far, and *err */
/* DESIGN D49: and each name's lstat where the server gave it (*stats one a name, malloc'd or NULL; mode 0: not given) */
int dir_list_stat(const char *path, char ***names, struct ustat **stats, int *err);
/* a directory read in batches (D49): zdir_next gives the next record (kernel/udirx.h), NULL at the end or on an
 * error (zdir_err: 0 or the errno); the old one-a-call path by itself where the kernel or the server lacks the batch */
struct zdir;
struct zdir *zdir_open(const char *path);     /* NULL and zerrno: cannot open */
const struct udirx *zdir_next(struct zdir *d);
int zdir_err(const struct zdir *d);
int zdir_fd(const struct zdir *d);
void zdir_rewind(struct zdir *d);             /* forget the buffered records (the caller put the descriptor back at 0) */
void zdir_close(struct zdir *d);              /* also the descriptor */
/* D49 8: is PATH (links followed) the file open on FD, the same device and inode? (cp, mv: never copy onto itself) */
int same_file(int fd, const char *path);
void dir_free(char **names, int n);
/* the absolute name of a path with ., .. and symbolic links resolved as the kernel follows them (DESIGN D26: at most
 * 40 links; the path need not exist): 0 and out (cap bytes, at most ZPATH_MAX used), -1 when it cannot be resolved (a loop,
 * a link that cannot be read, a name too long). Its buffers are on the stack (about 1.5 KB, no recursion) */
int zrealpath(const char *in, char *out, size_t cap);
/* one line of /etc/svctab or /etc/daemons (DESIGN D11 4.4, D24 7): "NAME NICE PROGRAM [ARGUMENTS]", cut in place (tabs
 * made spaces: the kernel splits a program's words at spaces). 1: *name, *nice and *prog set; 0: blank or a # comment;
 * -EINVAL: a bad line (*name its first word, for the message). One parser for boot and init */
int svc_line(char *l, char **name, int *nice, char **prog);
/* the service tables' drop-ins (DESIGN D70 4.2): the files of /etc/svctab.d/ (root's, not writable by others; names of
 * 1-15 letters, digits, - and _, read in byte order, at most SVCD_MAX; plain files of at most 2 KB, root's, not
 * writable by others; svctab's lines), whose lines may only change the program and nice of a port registered before
 * (/etc/svctab's; never disk, fs, fs.*, net) to an existing program given by its absolute path; the last line for a
 * port wins. Each skipped line, file or name is said, and each line applied, through out ("WHO: ...\n"). init
 * at its start (boot has read /etc/svctab just before); svc_tables: /etc/svctab's lines too (svc_line's rules; nice
 * -20..19), zup after a live transaction, so a removed drop-in's port gets its base program back at once */
#define SVCD_MAX 8
void svc_dropins(const char *who, void (*out)(const char *));
void svc_tables(const char *who, void (*out)(const char *));
/* a drop-in folder walked by svc_dropins' rules (dlogin's /etc/dlogin.d too, D70 stage 6): the folder root's and not
 * writable by others; names of 1-15 letters, digits, - and _ in byte order, at most SVCD_MAX; each a root's plain file
 * of at most 2 KB not writable by others, given whole (0-ended) to each; every skip said through out ("WHO: ...\n");
 * dropin_say(A, B, C): "WHO: A: B: C" the same way (B, C may be 0), for each's own messages */
#define DROPIN_MAX 2048
void dropin_walk(const char *dir, const char *who, void (*out)(const char *), void (*each)(const char *path, char *text));
void dropin_say(const char *a, const char *b, const char *c);

/* the one-system helpers (docs/audit-2026-11-23-one-system.md section 3; user/zhelp.c, the C library's too) */
void zopt(int argc, char **argv, const char *usage);   /* first in main: --help (the usage to the output, status 0),
                                                       * --version ("NAME VERSION", status 0); sets zprogname */
void zusage(const char *usage) __attribute__((noreturn, cold));   /* the usage to the error stream, status 2 */
void zbadopt(const char *opt, const char *usage) __attribute__((noreturn, cold));  /* "NAME: unknown option OPT", the usage, 2 */
void zbadch(int c, const char *usage) __attribute__((noreturn, cold));      /* the same for the letter c: "unknown option -c" */
void znoargs(int argc, char **argv, const char *usage);   /* zopt, then any argument refused (status 2) */
/* POSIX's getopt over opts ("ab:": b takes a value, zoptval), -1 at the first operand (argv[zoptnext]) or after "--";
 * an unknown option or a missing value ends the program with the message and the usage (status 2) */
int zoptget(int argc, char **argv, const char *opts, const char *usage);
extern int zoptnext;
extern char *zoptval;
int zisopt(int argc, char **argv, int *i, const char *usage);  /* a hand-written loop's test: argv[*i] is an option
                                                       * (0 at an operand, or after "--", skipped; --word refused with a usage) */
void zoperands(int *argc, char ***argv, const char *usage);  /* zopt for a program without options: one is
                                                       * refused, "--" skipped, argv moved to the first operand at [1] */
char *zslurpfd(int fd, u32 max, u32 *len);             /* the same from an open descriptor (left open) */
/* the screen (user/zscr.c; docs/audit-2026-11-23-one-system.md OS-33): over the buffered output (oputn, oflush) */
extern int zscr_rows, zscr_cols;      /* the terminal's size: 80 x 25 when it gives none */
void zscr_init(void);                 /* the size now; a SIGWINCH from now on noted for zscr_resized */
int zscr_size(void);                  /* the size read again: 1 if it changed */
int zscr_resized(void);               /* 1 once after a SIGWINCH (the size read again): draw everything anew */
void zscr_second(int on);             /* 1: the terminal's second screen (blank; the program clears it all the same: a
                                       * terminal may have none); 0: what stood there before is shown again */
void zscr_at(int row, int col);       /* the cursor to row, col (1-based) */
int zscr_move(char *b, int row, int col);   /* the same escape into b (24 bytes): its length */
void zscr_putw(const char *s, int w); /* s in exactly w columns: cut on whole characters, then spaces */
void zscr_bar(int row, const char *s);   /* a line in reverse video (a title) */
void zscr_status(const char *s);      /* the status line: reverse video, the bottom row */
const char *zprogname(void);                          /* argv[0]'s last part, as zopt saw it */
struct zdt { int year, mon, day, hour, min, sec, wday, yday; };  /* mon 1-12, day 1-31, wday 0 = Sunday, yday 0-365 */
void zdate(u32 t, struct zdt *d);                     /* seconds since 1970 (UTC, to 2106) as a date */
long zdays(int y, int m, int d);                      /* the days from 1970-01-01 to a date (m 1-12) */
static inline int zext(const char *p, const char *e)     /* does the name end so (".jpg", in small letters)? capitals are the same */
{
    unsigned n = strlen(p), m = strlen(e);
    if (n <= m) return 0;
    for (p += n - m; *p; p++, e++)
        if ((*p >= 'A' && *p <= 'Z' ? *p + 32 : *p) != *e) return 0;
    return 1;
}
/* CRC-32 (gzip's, zip's, PNG's; start with 0, feed the result back in to go on): zcrc32 (user/zcrc.c) by its 1 KB
 * table, for data; zcrc32s without a table, a bit a step and inline: for one small file checked once */
unsigned zcrc32(unsigned crc, const void *p, unsigned n);
static inline unsigned zcrc32s(unsigned crc, const void *p, unsigned n)
{
    const unsigned char *s = (const unsigned char *)p;
    unsigned c = ~crc;
    while (n--) {
        c ^= *s++;
        for (int k = 0; k < 8; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}
/* base64 (user/zenc.c): zb64enc: n bytes with the padding, 0-ended, into out (4 * ((n + 2) / 3) + 1 bytes), its
 * length; zb64dec: the bytes of n characters into out (n * 3 / 4 + 3 bytes at least), forgiving (what is not of the
 * alphabet is skipped, the first '=' ends it); zb64val: a character's six bits, -1 if it has none */
int zb64enc(const void *in, unsigned n, char *out);
unsigned zb64dec(const char *in, unsigned n, void *out);
int zb64val(int c);
/* the character of UTF-8 at s (n >= 1 bytes; user/zenc.c): its bytes and *cp its code point; 0 no character (wrong,
 * overlong, a surrogate, above U+10FFFF), -1 n ends before it does. (zu8next below: the console's columns) */
int zu8cp(const void *s, unsigned n, unsigned *cp);
/* local time (DESIGN D128, user/ztz.h: the zone's lookup; every time shown goes through these): */
u32 zlocal(u32 t);                                    /* UTC -> local seconds, for zdate */
void zldate(u32 t, struct zdt *d);                    /* zdate of the local time */
u32 zutc(u32 l);                                      /* local seconds (a time typed) -> UTC */
const char *zlzone(u32 t);                            /* "CET", "CEST", "+0530" (until the next call) */
char *zslurp(const char *path, u32 max, u32 *len);    /* the whole file, malloc'd and NUL-terminated; 0 and zerrno
                                                       * (EFBIG: more than max bytes, refused, never cut) */
int zdbgload(void);                                   /* D68: the debugger's kernel part loaded: 0; 1 the file
                                                       * unreadable, 2 the kernel refused it (zerrno set either way) */

/* the keys' codes beyond a byte (display/keys.h's KM_ names are these): the arrows, Shift and Ctrl with them, Help, F1 */
#define ZK_UP 300
#define ZK_DOWN 301
#define ZK_LEFT 302
#define ZK_RIGHT 303
#define ZK_SUP 304
#define ZK_SDOWN 305
#define ZK_SLEFT 306
#define ZK_SRIGHT 307
#define ZK_HELP 308
#define ZK_F1 310
#define ZK_CUP 320
#define ZK_CDOWN 321
#define ZK_CLEFT 322
#define ZK_CRIGHT 323
/* the line editor (libz.c; docs/audit-2026-11-23-one-system.md OS-34): one typed line's keys for every program, the
 * shell's: characters (a UTF-8 byte as 0x10000 + it), Left/Right and Ctrl-B/F, Home/End and Ctrl-A/E, Ctrl with the
 * arrows a word, BS, Del and Ctrl-D, Ctrl-K, Ctrl-U, Ctrl-W, Ctrl-T, Return, Esc, Ctrl-G and Ctrl-C (a history is the
 * program's: Up and Down come back as ZLED_OTHER) */
struct zled { char *b; int n, pos, max; };
enum { ZLED_MORE, ZLED_DONE, ZLED_CANCEL, ZLED_EOF, ZLED_OTHER, ZLED_FULL };
void zled_init(struct zled *e, char *buf, int max, const char *init);
void zled_set(struct zled *e, const char *t);
int zled_insert(struct zled *e, const char *s, int n);  /* 0, or -1 when it does not fit (nothing inserted) */
void zled_cut(struct zled *e, int from, int to);       /* the bytes from..to taken out */
int zled_key(struct zled *e, int k);                     /* ZLED_OTHER: a key that is not the editor's (Tab...) */
void zled_show(const struct zled *e, int row, int col, int width, const char *prompt);

/* more of the C library */
char *strdup(const char *s);
char *strcat(char *d, const char *s);
char *strncpy(char *d, const char *s, size_t n);
char *strrchr(const char *s, int c);
int memcmp(const void *a, const void *b, size_t n);
long strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *));
int snprintf(char *buf, size_t max, const char *fmt, ...);
int sprintf(char *buf, const char *fmt, ...);
int vsnprintf(char *buf, size_t max, const char *fmt, va_list ap);
int vdprintf(int fd, const char *fmt, va_list ap);
int isdigit(int c); int isalpha(int c); int isalnum(int c); int isspace(int c);
int isupper(int c); int islower(int c); int toupper(int c); int tolower(int c);
char *getenv(const char *name);
int path_find(const char *name, char *out, size_t max);   /* a program by name through $PATH, as sh does: 1 = found (out) */
char *bre_to_ere(const char *bre);   /* a basic regular expression in the extended syntax of regex.c (malloc'd) */
int setenv(const char *name, const char *value, int overwrite);
int unsetenv(const char *name);
/* colours (DESIGN D14): color_auto(fd): colour is wanted (fd a terminal, TERM set and not "dumb", NO_COLOR not set);
 * color_arg(arg, bare): --color / --colour [=WHEN]: 0 never, 1 always, 2 auto (bare: `bare`), -1 not such an option,
 * -2 an unknown WHEN */
int color_auto(int fd);
int color_rule(int fd, const char *term, const char *no_color);   /* the same rule with these values (sh: its variables) */
int color_arg(const char *arg, int bare);
/* DESIGN D64: the colour NAME (ZENIX_COLORS, /etc/colors, else def; user/zcolors.h gives NAME, def) as ESC [ .. m in
 * out (ZC_MAX bytes); its length, 0 when it is no colour */
#define ZC_MAX 20
int zcolor(const char *name, const char *def, char *out);
int zcolor_from(const char *zc, const char *name, const char *def, char *out);   /* the same with ZENIX_COLORS's value given (sh: its variable) */
int zcoloropt(const char *arg, int bare, int *mode);   /* argv's --color[=WHEN] into *mode: 1 = it was (a bad WHEN: status 2) */
int zcolor_on(int mode);                                /* 0 never, 1 always, 2 auto (color_auto(1)) */
extern char **environ;
int getpriority(int which, int who);            /* POSIX: the nice value (-20..19); -1 and zerrno set on failure */
int setpriority(int which, int who, int nice);  /* POSIX: 0, or -1 and zerrno (EACCES: only root may raise) */

/* buffered line reader */
struct rd { int fd; int pos, len, eof; char buf[2048]; int err; };    /* err: the end was not the file's (a read error, no memory) */
void rd_init(struct rd *r, int fd);
/* next line into *line (malloc'd, grown as needed, without the newline); returns its length, or -1 at the end */
int rd_getline(struct rd *r, char **line, u32 *cap);
int rd_getc(struct rd *r);

/* buffered standard output: oputs/oprintf collect, oflush writes; _zexit (called when main returns) flushes */
void oputs(const char *s);
void oputn(const char *s, u32 n);
void oputc(int c);
int oprintf(const char *fmt, ...);
void oflush(void);
void _zexit(int status) __attribute__((noreturn));

/* signals and waiting for several things (DESIGN D16, docs/d16-events-and-signals.md); numbers in usys.h */
typedef void (*sighandler_t)(int);
#define SIG_DFL ((sighandler_t)0)
#define SIG_IGN ((sighandler_t)1)
#define SIG_ERR ((sighandler_t)-1)
typedef u32 sigset_t;
struct sigaction { sighandler_t sa_handler; sigset_t sa_mask; int sa_flags; };
int sigaction(int sig, const struct sigaction *act, struct sigaction *old);
sighandler_t signal(int sig, sighandler_t h);  /* BSD style, as glibc: the handler stays, calls restart (SA_RESTART) */
int sigprocmask(int how, const sigset_t *set, sigset_t *old);
#define sigemptyset(s)    (*(s) = 0, 0)
#define sigfillset(s)     (*(s) = ~1u, 0)
#define sigaddset(s, n)   (*(s) |= 1u << (n), 0)
#define sigdelset(s, n)   (*(s) &= ~(1u << (n)), 0)
#define sigismember(s, n) ((*(s) >> (n)) & 1)
int kill(int pid, int sig);                     /* pid 0: own group, -g: group g; sig 0: does it exist? */
int raise(int sig);
unsigned alarm(unsigned seconds);               /* the seconds the previous alarm had left */
int pause(void);                                /* until a handler ran: -1, zerrno EINTR */
int setpgid(int pid, int pgid);
int getpgid(int pid);                           /* 0: the caller */
int getpgrp(void);
int tcsetpgrp(int fd, int pgrp);                /* the foreground process group of the caller's terminal */
int poll(struct pollfd *fds, u32 n, int ms);    /* ms -1: no limit; also ports (POLLPORT) */
#define FD_SETSIZE 32
typedef struct { u32 bits; } fd_set;
#define FD_ZERO(s)     ((s)->bits = 0)
#define FD_SET(n, s)   ((s)->bits |= 1u << (n))
#define FD_CLR(n, s)   ((s)->bits &= ~(1u << (n)))
#define FD_ISSET(n, s) (((s)->bits >> (n)) & 1)
struct timeval { long tv_sec, tv_usec; };
int select(int nfds, fd_set *rd, fd_set *wr, fd_set *ex, struct timeval *tv);
int zsig_num(const char *name);                 /* "TERM", "SIGTERM" or "15" -> 15; -1 if unknown */
const char *zsig_name(int sig);                 /* 15 -> "TERM"; 0 if none */
/* DESIGN D28: UTF-8 as the console decodes it, and its widths (kernel/cwidth.h: the same function and table), so a
 * program lays out its columns as the console draws them. A byte that is not part of a character is one cell of one
 * column (the console's Latin-1 fallback); a C1 control written as UTF-8 and a zero-width character take none. */
int zu8next(const char *s, u32 n, int *cols);   /* bytes of the character at s (1-4; n >= 1), *cols its columns */
u32 zu8prev(const char *s, u32 pos);            /* where the character before pos starts (pos > 0) */
int zu8width(u32 c);                            /* a code point's columns: -1, 0, 1 or 2 */
int zu8cols(const char *s, u32 n);              /* the columns of n bytes */
u32 zu8fit(const char *s, u32 n, int cols);     /* the bytes of whole characters that fit in cols columns */
u32 zname_tty(const char *s, char *out, u32 cap);   /* a name for a terminal: each control character a '?' -> length */

/* pseudo-terminals (DESIGN D20 7.2, user/zpty.c): /dev/ptmx and /dev/pts/N; the window size through ioctl (zsock.c) */
#ifndef TIOCGWINSZ
struct winsize { unsigned short ws_row, ws_col, ws_xpixel, ws_ypixel; };   /* Linux's, the kernel's struct uwinsize */
#define TIOCSCTTY  0x540E               /* Linux's numbers (libz's own, not a system call's) */
#define TIOCGWINSZ 0x5413
#define TIOCSWINSZ 0x5414
#endif
int ioctl(int fd, unsigned long req, ...);      /* TIOCGWINSZ, TIOCSWINSZ, TIOCSCTTY; FIONREAD, FIONBIO on a socket */
int posix_openpt(int flags);                    /* a new pty's master (O_RDWR, O_NONBLOCK) */
int grantpt(int fd);                            /* nothing to do: 0 on a master */
int unlockpt(int fd);
char *ptsname(int fd);                          /* "/dev/pts/N" (a static buffer), 0 if fd is no master */
int ptsname_r(int fd, char *buf, size_t len);   /* 0, or the error number */
int openpty(int *amaster, int *aslave, char *name, const void *termp, const struct winsize *winp);
int setsid(void);                               /* own group; leader of fd 0's terminal if nobody leads it */

/* DESIGN D60 (docs/d60-full-protection.md 5.5, 11): a server asking for the bytes of its client it is about to read
 * (peer_rd) or write (peer_wr): 1 if it may, 0 if not. With full memory protection the kernel lends the range for the
 * rest of the request (a system service, or a server that could debug the client, may ask for any range; any other
 * server only for what the client declared); otherwise no system call is made: 1 */
int prot_full(void);                            /* full memory protection is on (SYS_meminfo's fifth word, read once) */
int peer_rd(struct umsg *m, u32 addr, u32 len);
int peer_wr(struct umsg *m, u32 addr, u32 len);
int peer_str(struct umsg *m, u32 addr, u32 max);    /* a string there: peer_rd of the longest range of at most max
                                                 * bytes that is the client's; 1 if it holds the string's 0 (or is max
                                                 * bytes: the caller stops there) */

/* Whole files in big pieces: each read and write of a file is a request to its server, whatever its size, so 1 KB
 * pieces cost sixteen times the requests of 16 KB. The caller starts with a small buffer of its own and asks here when
 * a read has filled it (a short file never pays for the big one): 16 KB of the process's own memory (whole pages with
 * memory protection on, lent to the server as they are), kept for its next file; b itself when there is none. After
 * 128 KB, where 4 MB of fast RAM are free, 64 KB: nfscd sends a request's 32 KB pieces side by side (D23 3.4) */
#define ZBIG 16384u
#define ZBIG2 65536u
static inline void *zbigbuf(void *b, u32 *n)
{
    static void *p;
    static u32 pn, full;
    if (*n >= ZBIG) {
        u32 mi[4];
        void *q;
        if (b != p || pn != ZBIG || ++full != 8 || sys_meminfo(mi) < 0 || mi[1] < 4u << 20 || !(q = sys_memalloc(ZBIG2))) return b;
        sys_memfree(p);
        p = q;
        pn = ZBIG2;
    } else if (!p) {
        if (!(p = sys_memalloc(ZBIG))) return b;
        pn = ZBIG;
    }
    *n = pn;
    return p;
}
