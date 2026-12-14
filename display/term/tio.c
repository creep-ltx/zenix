/* SPDX-License-Identifier: GPL-2.0-only */
/* term's and zenith-term's keys and drops (display/term/tio.h). */
#include "libz.h"
#include "tio.h"

int tio_key(const struct dpyev *e, int ckm, char *s)
{
    if (e->code & 0x80)
        return 0;
    int c = e->code, shift = e->qual & (GQ_LSHIFT | GQ_RSHIFT), ctrl = e->qual & GQ_CTRL,
        alt = e->qual & (GQ_LALT | GQ_RALT), mods = (shift ? 1 : 0) | (alt ? 2 : 0) | (ctrl ? 4 : 0);
    int n = 0;
    if (c >= 0x4C && c <= 0x4F) {
        s[n++] = 27;
        s[n++] = !mods && ckm ? 'O' : '[';
        if (mods) { s[n++] = '1'; s[n++] = ';'; s[n++] = (char)('1' + mods); }
        s[n++] = "ABCD"[c - 0x4C];
    } else if (c >= 0x50 && c <= 0x59) {
        static const char *const fk[10] = { "\033OP", "\033OQ", "\033OR", "\033OS", "\033[15~", "\033[17~", "\033[18~",
                                            "\033[19~", "\033[20~", "\033[21~" };
        strcpy(s, fk[c - 0x50]);
        n = (int)strlen(s);
    } else if (c == 0x46) { strcpy(s, "\033[3~"); n = 4; }          /* Del */
    else if (c == 0x5F) { strcpy(s, "\033[2~"); n = 4; }            /* Help = Insert */
    else if (c == 0x42 && shift) { strcpy(s, "\033[Z"); n = 3; }    /* Shift+Tab */
    else if (c == 0x41) s[n++] = 127;                               /* Backspace: DEL, as the console in raw mode */
    else
        for (int i = 0; i < 4 && e->ch[i]; i++)
            s[n++] = (char)e->ch[i];
    return n;
}

/* D70 stage 9: paths dropped on the window (Zenith's file manager): typed for the program, each quoted for the shell
 * and a blank after it, as a user would type them */
void tio_drop(int handle, void (*put)(const char *s, int n))
{
    static char buf[DPY_DNDMAX + 1];
    struct dpydnd q;
    memset(&q, 0, sizeof q);
    q.size = sizeof q;
    q.data = (unsigned)buf;
    q.len = DPY_DNDMAX;
    int n = dpy_call(DPY_DND, DND_GET, (unsigned)handle, (unsigned)&q, 0);
    if (n < 0 || strcmp(q.type, DND_PATHS))
        return;
    buf[n < DPY_DNDMAX ? n : DPY_DNDMAX] = 0;
    char *o = malloc(4 * DPY_DNDMAX + 4);   /* (all of it typed as one piece: never half a quoted name) */
    int on = 0;
    if (!o)
        return;
    for (char *l = buf, *nl; *l; l = nl + 1) {
        if (!(nl = strchr(l, '\n')))
            break;
        *nl = 0;
        int ctl = 0;                    /* (a name with control bytes is never typed: Ctrl-U, Return...) */
        for (const char *c = l; *c; c++)
            ctl |= (unsigned char)*c < 0x20 || *c == 0x7F;
        if (ctl)
            continue;
        o[on++] = '\'';
        for (char *c = l; *c; c++)
            if (*c == '\'') {
                memcpy(o + on, "'\\''", 4);
                on += 4;
            } else
                o[on++] = *c;
        o[on++] = '\'';
        o[on++] = ' ';
    }
    if (on)
        put(o, on);
    free(o);
}
