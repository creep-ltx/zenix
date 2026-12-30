// SPDX-License-Identifier: GPL-2.0-only
/* Amiga Programs' catalogue lines (DESIGN D88 4; amicat.h): the Amiga menu file's "LABEL = COMMAND" commands, as
 * zine install writes them (paths quoted as 'a'\''b') or a user does, sorted into a guest, the whole machine or a
 * plain command. A line that needs the shell (quotes aside) and names zine is asked about first and run by sh. */
#include <string.h>
#include "amicat.h"

/* the words as sh reads them ('...', "...", \x) -> how many (at most AK_MAXW), -1 when it needs the shell */
static int words(const char *s, char *o, char **w)
{
    int n = 0;
    while (*s) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        if (n == AK_MAXW) return -1;
        w[n++] = o;
        while (*s && *s != ' ' && *s != '\t') {
            if (strchr(";|&<>$`(){}*?[~#\n", *s)) return -1;
            if (*s == '\'') {
                const char *e = strchr(s + 1, '\'');
                if (!e) return -1;
                memcpy(o, s + 1, (size_t)(e - s - 1));
                o += e - s - 1;
                s = e + 1;
            } else if (*s == '"') {
                for (s++; *s && *s != '"'; s++) {
                    if (*s == '$' || *s == '`') return -1;
                    if (*s == '\\' && (s[1] == '"' || s[1] == '\\')) s++;
                    *o++ = *s;
                }
                if (*s != '"') return -1;
                s++;
            } else if (*s == '\\' && s[1]) {
                *o++ = s[1];
                s += 2;
            } else
                *o++ = *s++;
        }
        *o++ = 0;
    }
    w[n] = 0;
    return n;
}
static int is_zine(const char *w) { return !strcmp(w, "zine") || !strcmp(w, "/bin/zine"); }
static int opt(const char *w, const char *s, const char *l) { return !strcmp(w, s) || !strcmp(w, l); }

int amicat_kind(const char *cmd, char *buf, char **av, int whole, int (*hunk)(const char *), const char **path)
{
    char *w[AK_MAXW + 1];
    int n = words(cmd, buf, w), k = 0, i = 1, kind = AK_CMD;
    *path = "";
    av[0] = 0;
    if (n < 0 && strstr(cmd, "zine")) {   /* the shell's line that may start zine: asked first, run by sh */
        av[0] = "/bin/sh", av[1] = "-c", av[2] = (char *)cmd, av[3] = 0;
        return AK_TAKE;
    }
    if (n <= 0)
        return AK_CMD;
    if (is_zine(w[0])) {
        if (n >= 3 && (opt(w[1], "-g", "--guest") || opt(w[1], "-w", "--workbench")))
            kind = AK_GUEST;
        else if (n >= 2 && strcmp(w[1], "install") && strcmp(w[1], "uninstall") && strcmp(w[1], "list") &&
                 strcmp(w[1], "add") && strcmp(w[1], "workbench") && strcmp(w[1], "assign") && strcmp(w[1], "set") &&
                 !opt(w[1], "-K", "--help") && strcmp(w[1], "--version"))
            kind = AK_TAKE;
    } else if (hunk(w[0])) {            /* an AmigaOS program by its name: the kernel would run zine PATH ARGS */
        kind = AK_TAKE;
        i = 0;
    }
    if (kind == AK_CMD)
        return kind;
    if (kind == AK_GUEST) {             /* zine -g PROGRAM ARGS, zine -w PROGRAM FILES */
        *path = w[2];
        if (!whole)
            return kind;
        av[k++] = "/bin/zine";
        av[k++] = "-t";                 /* the whole machine: zine -t PROGRAM (a -g's ARGS kept) */
        av[k++] = w[2];
        if (!opt(w[1], "-w", "--workbench"))
            for (i = 3; i < n; i++) av[k++] = w[i];
        av[k] = 0;
        return kind;
    }
    av[k++] = "/bin/zine";
    for (; i < n; i++)
        av[k++] = w[i];
    av[k] = 0;
    for (int j = 1; j < k; j++)         /* the program: the first word after zine's options (or "--") */
        if (!strcmp(av[j], "--")) {
            *path = av[j + 1] ? av[j + 1] : "";
            break;
        } else if (av[j][0] != '-') {
            *path = av[j];
            break;
        }
    return kind;
}
