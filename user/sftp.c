/* SPDX-License-Identifier: GPL-2.0-only */
/* sftp [-P PORT] [-i KEY] [-v] [-b FILE] [user@]host[:DIR]: copy files over SSH (DESIGN D79, docs/d79-transfer.md 4;
 * docs/man/sftp.txt). OpenSSH's way: ssh runs the session (`ssh -Z -s HOST sftp`, its keys and known hosts), this
 * program speaks SFTP through it (net/fx/sftp.c, user/fxconn.c) with the commands of user/fxcli.c. */
#include "fxcli.h"

static const char USAGE[] = "usage: sftp [-P PORT] [-i KEY] [-v] [-b FILE] [user@]host[:DIR]\n";

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    static struct fxc c;
    fxc_init(&c);
    c.proto = FXP_SFTP;
    const char *bfile = 0;
    int i = 1, port = 0;
    for (; zisopt(argc, argv, &i, USAGE); i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-P") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(o, "-i") && i + 1 < argc) c.keyfile = argv[++i];
        else if (!strcmp(o, "-b") && i + 1 < argc) bfile = argv[++i];
        else if (!strcmp(o, "-v")) c.verbose = 1;
        else zbadopt(o, USAGE);
    }
    if (i + 1 != argc || port < 0 || port > 65535 || !strncmp(argv[i], "ftp", 3)) zusage(USAGE);
    static char dir[FX_PATHMAX];
    if (fxc_parse(&c, argv[i], dir, sizeof dir) < 0 || c.proto != FXP_SFTP) zusage(USAGE);
    if (port) c.port = port;
    return fxcli_run(&c, "sftp", dir, bfile, c.verbose);
}
