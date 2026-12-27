/* SPDX-License-Identifier: GPL-2.0-only */
#include "zhost.h"
/* hostname: the machine's name (zhost.h) */
int main(int argc, char **argv)
{
    char b[64];
    znoargs(argc, argv, "usage: hostname\n");
    dprintf(1, "%s\n", zhostname(b));
    return 0;
}
