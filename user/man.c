/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
#include "zcolors.h"
/* man [--color[=WHEN]] [-k word] name...: show a manual page (in the pager); -k lists the pages whose text mentions the
 * word. Colours (DESIGN D64): the pages are plain text whose conventions mark what is coloured - the title line and
 * the headings (a capital first, no small letter), the command at the start of a SYNOPSIS line, options (-x, --word)
 * and references (name(N)); man writes the coloured page into a pipe to less (-R, its status line naming the page). */
#define DIR "/usr/man/"
static int color;
static char c_hd[ZC_MAX], c_nm[ZC_MAX], c_op[ZC_MAX], c_rf[ZC_MAX];
static int wfd;                                         /* where the coloured page goes: the pipe to less */
static char ob[512]; static u32 on;
static void put(const char *s, u32 n)
{
    while (n) {
        u32 k = n < sizeof ob - on ? n : sizeof ob - on;
        memcpy(ob + on, s, k); on += k; s += k; n -= k;
        if (on == sizeof ob) { sys_write(wfd, ob, on); on = 0; }
    }
}
static void puts0(const char *s) { put(s, strlen(s)); }
static void span(const char *c, const char *s, u32 n) { if (*c) puts0(c); put(s, n); if (*c) puts0("\033[m"); }
static int is_word(char c) { return isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-' || c == '+'; }
/* one line of a page (without its newline), coloured */
static void color_line(const char *l, u32 n, int first, int synopsis)
{
    u32 i = 0, k;
    int lower = 0;
    for (k = 0; k < n; k++) if (islower((unsigned char)l[k])) lower = 1;
    if (first || (n && isupper((unsigned char)l[0]) && !lower)) { span(c_hd, l, n); return; }
    if (synopsis && n > 4 && !memcmp(l, "    ", 4) && is_word(l[4]) && l[4] != '-') {   /* the command's name */
        for (k = 4; k < n && l[k] != ' '; k++) ;
        if (l[k - 1] != ':') { put(l, 4); span(c_nm, l + 4, k - 4); i = k; }   /* ("options:" is not a command) */
    }
    while (i < n) {
        char p = i ? l[i - 1] : ' ';
        int start = p == ' ' || p == '[' || p == '|' || p == '(' || p == ',' || p == '\t';
        if (start && l[i] == '-' && i + 1 < n && (isalnum((unsigned char)l[i + 1]) ||
                                                  (l[i + 1] == '-' && i + 2 < n && isalnum((unsigned char)l[i + 2])))) {
            int inner = 0;
            for (k = i + 1; k < n && !strchr(" \t,[]|()=\"'", l[k]); k++) inner |= k > i + 1 && l[k] == '-';
            if (l[k - 1] == '.') k--;
            if (!inner || l[i + 1] == '-') { span(c_op, l + i, k - i); i = k; continue; }   /* (not -rwxr-xr-x) */
            put(l + i, k - i); i = k; continue;
        }
        if (start && is_word(l[i])) {                   /* a word: a reference when name(N) follows */
            for (k = i; k < n && is_word(l[k]); k++) ;
            if (k + 2 < n && l[k] == '(' && isdigit((unsigned char)l[k + 1]) && l[k + 2] == ')') { span(c_rf, l + i, k + 3 - i); i = k + 3; continue; }
            put(l + i, k - i); i = k; continue;
        }
        put(l + i, 1); i++;
    }
}
static int show(const char *name)
{
    char path[100]; snprintf(path, sizeof path, DIR "%s.txt", name);
    struct ustat st;
    if (sys_stat(path, &st) < 0) { dprintf(2, "man: no manual entry for %s\n", name); return 1; }
    char title[48]; snprintf(title, sizeof title, "-Pman %s", name);
    char *av[4] = { "less", path, 0, 0 };
    int fds[2] = { -1, -1 }, in = -1;
    if (color && (in = sys_open(path, O_RDONLY)) >= 0) {
        if (sys_pipe(fds) < 0) { sys_close(in); in = -1; }  /* no pipe: the page without colour */
        else { av[1] = title; av[2] = "-R"; }
    }
    int io[3] = { fds[0], 1, 2 };
    int pid = sys_spawn("/bin/less", av, in >= 0 ? io : 0);
    if (in >= 0) sys_close(fds[0]);
    if (pid < 0) { dprintf(2, "man: cannot run the pager\n"); if (in >= 0) { sys_close(fds[1]); sys_close(in); } return 1; }
    if (in >= 0) {                                      /* the page, line by line, into the pipe */
        static char line[160], buf[512];                /* (a page's lines are 78 columns; a longer one is cut in two) */
        int ln = 0, no = 0, syn = 0, n, cont = 0;     /* cont: the line is the rest of a cut one */
        wfd = fds[1]; on = 0;
        while ((n = sys_read(in, buf, sizeof buf)) > 0)
            for (int k = 0; k < n; k++) {
                if (buf[k] != '\n' && ln < (int)sizeof line - 1) { line[ln++] = buf[k]; continue; }
                line[ln] = 0;
                if (!cont && line[0] && line[0] != ' ') syn = !strcmp(line, "SYNOPSIS");
                color_line(line, (u32)ln, no++ == 0, syn);
                if (buf[k] == '\n') put("\n", 1);
                else line[0] = buf[k];
                ln = cont = buf[k] != '\n';
            }
        if (ln) color_line(line, (u32)ln, no == 0, syn);
        if (on) sys_write(wfd, ob, on);
        sys_close(in); sys_close(fds[1]);
    }
    int rc = sys_wait(pid);             /* the pager is in our job's group, the terminal's foreground (DESIGN D16) */
    return rc;
}
static int keyword(const char *w)
{
    int fd = sys_open(DIR, O_RDONLY); if (fd < 0) return 1;
    char *names[400]; int n = 0; struct udirent d;
    while (sys_readdir(fd, &d) > 0 && n < 400) if (strstr(d.name, ".txt") && (names[n] = strdup(d.name))) n++;
    sys_close(fd);
    for (int i = 1; i < n; i++) { char *t = names[i]; int j = i; while (j > 0 && strcmp(names[j - 1], t) > 0) { names[j] = names[j - 1]; j--; } names[j] = t; }
    int found = 0;
    for (int i = 0; i < n; i++) {
        char path[100]; snprintf(path, sizeof path, DIR "%s", names[i]);
        int f = sys_open(path, O_RDONLY); if (f < 0) continue;
        char text[2048]; int len = sys_read(f, text, sizeof text - 1); sys_close(f); if (len < 0) len = 0; text[len] = 0;
        char lw[40], lt[2048]; u32 k;
        for (k = 0; w[k] && k < 39; k++)
            lw[k] = (char)tolower((unsigned char)w[k]);
        lw[k] = 0;
        for (int q = 0; q <= len; q++) lt[q] = (char)tolower((unsigned char)text[q]);
        if (strstr(lt, lw)) {
            char *sum = strstr(text, "SYNOPSIS AND DESCRIPTION"); sum = sum ? strchr(sum, '\n') : 0;
            char line[100]; k = 0; if (sum) { sum++; while (*sum == ' ') sum++; while (*sum && *sum != '\n' && k < 90) line[k++] = *sum++; } line[k] = 0;
            char nm[40]; strncpy(nm, names[i], 39); nm[39] = 0; char *dot = strstr(nm, ".txt"); if (dot) *dot = 0;
            if (*c_nm) dprintf(1, "%s%-14s\033[m %s\n", c_nm, nm, line);
            else dprintf(1, "%-14s %s\n", nm, line);
            found = 1;
        }
    }
    return found ? 0 : 1;
}
static const char USAGE[] = "usage: man [--color[=when]] name...   |   man -k word\n";
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int i = 1, cmode = 2;
    for (; i < argc && argv[i][0] == '-' && argv[i][1] == '-'; i++) {
        if (!argv[i][2]) { i++; break; }
        if (!zcoloropt(argv[i], 2, &cmode)) zbadopt(argv[i], USAGE);
    }
    if ((color = zcolor_on(cmode))) {
        zcolor(ZC_HEADING, c_hd); zcolor(ZC_NAME, c_nm); zcolor(ZC_OPTION, c_op); zcolor(ZC_REF, c_rf);
    }
    if (i >= argc || (!strcmp(argv[i], "-k") && i + 1 >= argc)) zusage(USAGE);
    if (!strcmp(argv[i], "-k")) return keyword(argv[i + 1]);
    if (argv[i][0] == '-' && argv[i][1]) zbadopt(argv[i], USAGE);
    int rc = 0;
    for (; i < argc; i++) rc |= show(argv[i]);
    return rc;
}
