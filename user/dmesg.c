/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
#include "klogread.h"
#include "zcolors.h"

/* dmesg: print the kernel's message log (what the kernel printed on the serial port since boot).
 * dmesg -p: the log of the previous boot, if it survived the reset (audit A12; KLOG_PREV in the offset).
 * Read from where the log is held (klogread.h: after the ring has wrapped, never a chunk twice, audit F10).
 * Colours (DESIGN D64; the log has no levels): a line's part name (a word of up to 12 letters, digits, - _ . then ':',
 * or [kernel]) in subsys; a line with error, fail, panic, overflow, did not, no answer, corrupt or "bad " in error, one
 * with warn in warning. */

static int rd(unsigned off, void *b, unsigned n) { return sys_klog(off, b, n); }
static int color;
static char c_sub[ZC_MAX], c_err[ZC_MAX], c_warn[ZC_MAX], ln[256];
static unsigned lnn;
static char ob[512]; static unsigned on;
static void w(const char *s, unsigned n)   /* buffered output (not libz's: its error reports would double the size) */
{
    for (unsigned i = 0; i < n; i++) { ob[on++] = s[i]; if (on == sizeof ob) { sys_write(1, ob, on); on = 0; } }
}
static int has(const char *w)
{
    for (unsigned i = 0, n = strlen(w); i + n <= lnn; i++) {
        unsigned k = 0;
        while (k < n && tolower((unsigned char)ln[i + k]) == w[k]) k++;
        if (k == n) return 1;
    }
    return 0;
}
static void line_out(void)              /* the line in ln (its newline too, if it had one), coloured */
{
    unsigned p = 0, body = lnn && ln[lnn - 1] == '\n' ? lnn - 1 : lnn;
    while (p < body && p < 13 && (isalnum((unsigned char)ln[p]) || ln[p] == '-' || ln[p] == '_' || ln[p] == '.')) p++;
    if (!(p && p < 13 && p < body && ln[p] == ':')) p = body >= 8 && !memcmp(ln, "[kernel]", 8) ? 8 : 0;
    else p++;
    const char *c = has("error") || has("fail") || has("panic") || has("overflow") || has("did not") || has("no answer") ||
                    has("corrupt") || has("bad ") ? c_err : has("warn") ? c_warn : "";
    if (p && *c_sub) { w(c_sub, strlen(c_sub)); w(ln, p); w("\033[m", 3); } else w(ln, p);
    if (*c && body > p) { w(c, strlen(c)); w(ln + p, body - p); w("\033[m", 3); } else w(ln + p, body - p);
    w(ln + body, lnn - body);
    lnn = 0;
}
static void out(const char *s, unsigned n)
{
    if (!color) { sys_write(1, s, n); return; }
    for (unsigned i = 0; i < n; i++) {
        ln[lnn++] = s[i];
        if (s[i] == '\n' || lnn == sizeof ln) line_out();
    }
}

static const char USAGE[] = "usage: dmesg [-p] [--color[=when]]\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    static char buf[512];
    u32 flag = 0;
    int cmode = 2;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-p")) flag = KLOG_PREV;
        else if (zcoloropt(argv[i], 2, &cmode)) ;
        else if (argv[i][0] == '-') zbadopt(argv[i], USAGE);
        else zusage(USAGE);
    }
    if ((color = zcolor_on(cmode))) { zcolor(ZC_SUBSYS, c_sub); zcolor(ZC_ERROR, c_err); zcolor(ZC_WARNING, c_warn); }
    unsigned got = klog_dump(rd, flag, out, buf, sizeof buf);
    if (lnn) line_out();
    if (on) sys_write(1, ob, on);
    if (flag && !got) {
        dprintf(2, "dmesg: no log from a previous boot\n");
        return 1;
    }
    return 0;
}
