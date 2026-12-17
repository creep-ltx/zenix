/* SPDX-License-Identifier: GPL-2.0-only */
/* Amiga Programs' catalogue lines (DESIGN D88 4, display/ztools/amicat.c): a line's command read as sh reads its
 * words, and what it does. No system calls (the PC's host test builds it as it is). */
#pragma once

enum { AK_TAKE, AK_GUEST, AK_CMD };     /* the whole machine (after the question), a window, a plain command */
#define AK_MAXW 24                      /* words a line may have (more: a command) */

/* cmd's kind; buf (strlen(cmd) + 1 bytes) holds its words. A line that needs the shell (; | $ ~ ...) and names zine
 * is AK_TAKE with av "/bin/sh -c CMD" (asked about, never started without the question). For AK_TAKE, or with
 * whole for AK_GUEST (zine -t on the guest's program), av gets /bin/zine's arguments (av[0] "/bin/zine", 0-ended, AK_MAXW + 3 slots); *path the
 * program's path ("" when there is none). hunk(path) says whether a file is an AmigaOS program (a line naming one
 * alone runs through zine, as the kernel would run it) */
int amicat_kind(const char *cmd, char *buf, char **av, int whole, int (*hunk)(const char *), const char **path);
