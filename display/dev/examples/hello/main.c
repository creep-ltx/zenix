/* SPDX-License-Identifier: GPL-2.0-only */
/* hello: a Zenith window with a label and a button (DESIGN D74; the guide, /usr/share/doc/zenith-dev/guide.md).
 * Build it with make (tcc -zenith), run it with make run. */
#include "libz.h"
#include "zt.h"

static struct zt_w *label;
static int presses;
static char text[48];

static void pressed(struct zt_w *w)
{
    (void)w;
    presses++;
    snprintf(text, sizeof text, "Pressed %d time%s", presses, presses == 1 ? "" : "s");
    zt_settext(label, text);            /* the kit draws the label again, nothing else */
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    if (zt_open("hello") < 0) {         /* the display, the theme, its fonts */
        dprintf(2, "hello: %s\n", zwhy("no desktop"));
        return 1;
    }
    struct zt_w *box = zt_vbox();
    zt_add(box, zt_head("Hello, Zenith"));
    label = zt_add(box, zt_label("Not pressed yet"));
    zt_add(box, zt_button("Press me", pressed))->flags |= ZWF_DEFAULT;
    if (!zt_window("Hello", box, 0, 0)) {
        dprintf(2, "hello: %s\n", zwhy("no window"));
        zt_end();
        return 1;
    }
    zt_run();                           /* until the window's close gadget (zt_quit) */
    zt_end();
    return 0;
}
