/* SPDX-License-Identifier: GPL-2.0-only */
#include "libz.h"
static const char USAGE[] = "usage: tail [-n count | -count | -n +count] [-c bytes] [file...]\n";
/* tail [-n N | -N | -n +N] [-c N] [file...]: the last lines (default 10) or bytes */
/* A regular file is read from its end: backwards in blocks to where the last nl lines (or nc bytes, nc >= 0) start,
 * then that part is copied out. (Every byte of the file went through rd_getc or rd_getline and strdup: `tail -5` of
 * 200 KB took 3.1 s on a stock A1200 where head -5 takes 0.1, audit 2026-12-24 userland-12.) 1 done, 0: not a file
 * that can be read that way (a pipe, a terminal, a device): the caller reads it through */
static int tail_file(int fd, long nl, long nc)
{
    struct ustat st;
    static char b[4096];
    if (sys_fstat(fd, &st) < 0 || (st.mode & S_IFMT) != S_IFREG || sys_lseek(fd, 0, 2) != (int)st.size || (int)st.size < 0) return 0;
    u32 size = st.size, start = 0;
    if (nc >= 0) start = size > (u32)nc ? size - (u32)nc : 0;
    else if (!nl) start = size;
    else {
        long seen = 0;
        u32 pos = size;
        while (pos) {
            u32 n = pos > sizeof b ? sizeof b : pos;
            pos -= n;
            if (sys_lseek(fd, (int)pos, 0) < 0 || sys_read(fd, b, n) != (int)n) return sys_lseek(fd, 0, 0), 0;
            for (u32 k = n; k--; )
                if (b[k] == '\n' && pos + k + 1 != size && ++seen == nl) { start = pos + k + 1; pos = 0; break; }
        }
    }
    if (sys_lseek(fd, (int)start, 0) < 0) return sys_lseek(fd, 0, 0), 0;
    int n, last = '\n';
    while ((n = sys_read(fd, b, sizeof b)) > 0) { oputn(b, (u32)n); last = b[n - 1]; }
    if (nc < 0 && last != '\n') oputc('\n');      /* (a last line without its newline is given one, as the other way does) */
    return 1;
}
int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    long nl = 10, nc = -1; int from_start = 0, i = 1, rc = 0;
    for (; zisopt(argc, argv, &i, USAGE); i++) {
        if (!strcmp(argv[i], "-n") && i + 1 < argc) { i++; if (argv[i][0] == '+') { from_start = 1; nl = atoi(argv[i] + 1); } else nl = atoi(argv[i]); }
        else if (!strcmp(argv[i], "-c") && i + 1 < argc) nc = atoi(argv[++i]);
        else if (isdigit((unsigned char)argv[i][1])) nl = atoi(argv[i] + 1);
        else zbadopt(argv[i], USAGE);
    }
    int nfiles = argc - i;
    for (int f = 0; f < (nfiles ? nfiles : 1); f++) {
        int fd = 0; const char *name = "standard input";
        if (nfiles) { name = argv[i + f]; fd = sys_open(name, O_RDONLY); if (fd < 0) { dprintf(2, "tail: %s: %s\n", name, zwhy("cannot open")); rc = 1; continue; } }
        if (nfiles > 1) oprintf("%s==> %s <==\n", f ? "\n" : "", name);
        struct rd r; rd_init(&r, fd);
        if (!from_start && tail_file(fd, nl, nc)) ;       /* a file: from its end */
        else if (nc >= 0) {                                    /* the last nc bytes */
            char *ring = xmalloc((u32)nc + 1); long n = 0, head = 0; int c;
            while ((c = rd_getc(&r)) >= 0) { if (nc) { ring[head] = (char)c; head = (head + 1) % nc; if (n < nc) n++; } }
            for (long k = 0; k < n; k++) oputc(ring[(head - n + k + nc * 2) % nc]);
            free(ring);
        } else if (from_start) {
            char *line = 0; u32 cap = 0; long k = 1;
            while (rd_getline(&r, &line, &cap) >= 0) { if (k++ >= nl) { oputs(line); oputc('\n'); } }
            free(line);
        } else {
            char **ring = xmalloc((u32)(nl ? nl : 1) * sizeof(char *)); long n = 0, head = 0;
            for (long k = 0; k < nl; k++) ring[k] = 0;
            char *line = 0; u32 cap = 0; int len;
            while ((len = rd_getline(&r, &line, &cap)) >= 0) {
                if (!nl) continue;
                if (ring[head]) free(ring[head]);
                if (!(ring[head] = strdup(line))) { dprintf(2, "tail: out of memory\n"); _zexit(1); }
                head = (head + 1) % nl; if (n < nl) n++;
            }
            for (long k = 0; k < n; k++) { char *s = ring[(head - n + k + nl * 2) % nl]; oputs(s); oputc('\n'); }
            for (long k = 0; k < nl; k++) free(ring[k]);
            free(ring); free(line);
        }
        if (nfiles) sys_close(fd);
    }
    return rc;
}
