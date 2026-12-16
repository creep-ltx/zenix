/* SPDX-License-Identifier: GPL-2.0-only */
/* ftp [-s] [-P PORT] [-u USER] [-v] [-b FILE] host[:PORT][/DIR]: copy files over FTP, passive mode, -s explicit FTPS
 * (AUTH TLS through the TLS helper) (DESIGN D79, docs/d79-transfer.md 4; docs/man/ftp.txt): net/fx/ftp.c over
 * user/fxconn.c, the commands of user/fxcli.c (the same as sftp's). */
#include "fxcli.h"

static const char USAGE[] = "usage: ftp [-s] [-P PORT] [-u USER] [-v] [-b FILE] [user@]host[:PORT][/DIR]\n";

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    static struct fxc c;
    fxc_init(&c);
    c.proto = FXP_FTP;
    const char *bfile = 0, *user = 0;
    int i = 1, port = 0, tls = 0;
    for (; zisopt(argc, argv, &i, USAGE); i++) {
        const char *o = argv[i];
        if (!strcmp(o, "-P") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(o, "-u") && i + 1 < argc) user = argv[++i];
        else if (!strcmp(o, "-b") && i + 1 < argc) bfile = argv[++i];
        else if (!strcmp(o, "-s")) tls = 1;
        else if (!strcmp(o, "-v")) c.verbose = 1;
        else zbadopt(o, USAGE);
    }
    if (i + 1 != argc || port < 0 || port > 65535) zusage(USAGE);
    static char dir[FX_PATHMAX];
    if (fxc_parse(&c, argv[i], dir, sizeof dir) < 0 || c.proto == FXP_SFTP) zusage(USAGE);
    if (tls) c.proto = FXP_FTPS;
    if (port) c.port = port;
    if (user) snprintf(c.user, sizeof c.user, "%s", user);
    return fxcli_run(&c, "ftp", dir, bfile, c.verbose);
}
