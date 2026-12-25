/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"

/* conmirror off|on: stop or start the serial copy of the console on the screen (SYS_ttymirror, root only). With the
 * copy off the screen never waits for the 115200-baud port; the kernel's own log still goes to the port.
 * conmirror input off|on: the other direction (D131, audit CON-11): what the port receives typed on the console, or not.
 * Until the next start; /etc/console's "serial-input off" is init's. */
static void say(const char *s) { sys_write(2, s, strlen(s)); }

static const char USAGE[] = "usage: conmirror [input] off|on\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int in = argc == 3 && !strcmp(argv[1], "input");
    const char *w = argc == 2 + in ? argv[1 + in] : "";
    int on = !strcmp(w, "on"), off = !strcmp(w, "off");
    if (!on && !off) {
        if (argc > 1 && argv[1][0] == '-') zbadopt(argv[1], USAGE);
        zusage(USAGE);
    }
    int r = in ? sys_serialin(on) : sys_ttymirror(on);
    if (r < 0) {
        say(r == -EACCES ? "conmirror: only root can switch the serial port\n" : "conmirror: refused by the kernel\n");
        return 1;
    }
    return 0;
}
