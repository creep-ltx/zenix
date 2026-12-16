/* SPDX-License-Identifier: GPL-2.0-only */
/* The terminal file-transfer commands' loop (DESIGN D79 4; user/fxcli.c), shared by sftp and ftp. */
#pragma once
#include "fxconn.h"

/* connect c (its protocol, host, port, user filled in), go to dir (0: the server's start), then the commands from the
 * terminal, or from bfile ("-": standard input) -> the exit status */
int fxcli_run(struct fxc *c, const char *name, const char *dir, const char *bfile, int verbose);
