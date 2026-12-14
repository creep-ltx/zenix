/* SPDX-License-Identifier: GPL-2.0-only */
/* A command and its output for Zenith's small tools (zrun.c; DESIGN D71 3): read whole (a short query), or line by
 * line in the program's own loop (a long job), with sudo's password question answered from the program's field. */
#pragma once
#include "libz.h"

/* the program's output (both streams) whole: at most max bytes -> malloc'd, NUL-terminated (0: not started), its
 * length in *len, its exit status in *status (-errno: not started) */
char *zrun_read(char *const *argv, u32 max, u32 *len, int *status);

/* the same into the caller's buffer (cap bytes; the rest read and dropped) -> 0, -errno */
int zrun_readinto(char *const *argv, void *buf, u32 cap, u32 *len, int *status);

/* the program started with its output on a pipe (*fd) -> its pid, -errno; read it, then zrun_close -> its status */
int zrun_open(char *const *argv, int *fd);
int zrun_close(int pid, int fd);
int zrun_full(int fd, void *buf, u32 n);   /* exactly n bytes read -> 0, -1 (the end came first) */

/* a long job */
struct zrun {
    int pid, out, in;                   /* the child; our ends of its output and input pipes (-1: closed) */
    char line[512];                     /* the line read so far */
    int n;
    int done, status;
    int asked;                          /* sudo asked for a password (the line so far is its question) */
    void (*on_line)(struct zrun *r, const char *line);
};
int zrun_start(struct zrun *r, char *const *argv);  /* -> 0, -errno */
int zrun_poll(struct zrun *r);          /* what is there read (never waits) -> 1 something happened */
void zrun_answer(struct zrun *r, const char *secret);   /* a line written to its input (then cleared by the caller) */
void zrun_stop(struct zrun *r);         /* SIGTERM, and waited for */
/* the program's way to change the system: root runs argv itself, another user through sudo -> argv for zrun_start
 * (a static array; av[0] the program's path) */
char *const *zrun_root(char *const *argv);
