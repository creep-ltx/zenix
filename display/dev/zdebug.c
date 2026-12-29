/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-debug: zdb in a window (DESIGN D74 6, docs/d74-zenith-dev.md; docs/man/zenith-debug.txt). The source with
 * its breakpoints (a click in the margin), steps by lines (step, next, finish), continue and pause, the calls, the
 * variables and registers, the program's output; a crash opened at its line (-c). zdb does the debugging (zdb -O:
 * commands on its input, replies on its output ending in "(zdb)", the program's output on its error stream); the
 * lines, functions and variables come from PROG.dbg (zld --debug, tcc -g), the addresses by name+offset from zdb's
 * own map (PROG.map), so nothing depends on where the program was loaded. */
#include "libz.h"
#include "zt.h"
#include "../keys.h"

static const char USAGE[] = "usage: zenith-debug [-v] PROGRAM [ARGUMENT...]\n       zenith-debug -c PROGRAM\n"
                            "       zenith-debug -K\n";
static int verbose;
#define V(...) do { if (verbose) dprintf(1, "zenith-debug: " __VA_ARGS__); } while (0)

/* ================================================================ PROG.dbg */
struct dfile { char *path, *text; int nl; u32 *ls; };         /* the text read when first shown, its lines' starts */
struct dfunc { char *name; u32 start, end; int file, v0, nv; };
struct dline { u32 off; int line, file; };
struct dvar { char name[24]; int off, size; char kind, arg; };
static struct dfile *files; static int nfiles;
static struct dfunc *funcs; static int nfuncs;
static struct dline *lines; static int nlines;
static struct dvar *vars; static int nvars;
static void *grow(void *p, int n, int sz) { if (!(n & 63)) { p = realloc(p, (u32)(n + 64) * (u32)sz); if (!p) { dprintf(2, "zenith-debug: out of memory\n"); sys_exit(1); } } return p; }
static int load_dbg(const char *prog)
{
    char *p = path_join("", prog), *t;
    if (!p) return -1;
    char *m = malloc(strlen(prog) + 5);
    if (!m) return -1;
    strcpy(m, prog);
    strcat(m, ".dbg");
    t = zslurp(m, 4u << 20, 0);
    free(m);
    free(p);
    if (!t || strncmp(t, "ZDBG 1", 6)) { free(t); return -1; }
    int cf = -1, fn = -1;
    for (char *l = t, *e; *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        char *a = l + 2;
        if (l[0] == 'F' && l[1] == ' ') {
            cf = -1;
            for (int i = 0; i < nfiles; i++) if (!strcmp(files[i].path, a)) cf = i;
            if (cf < 0) {
                files = grow(files, nfiles, sizeof *files);
                memset(&files[nfiles], 0, sizeof *files);
                files[nfiles].path = strdup(a);
                cf = nfiles++;
            }
        } else if (l[0] == 'f' && l[1] == ' ' && cf >= 0) {
            char *s1 = strchr(a, ' ');
            if (!s1) continue;
            *s1++ = 0;
            funcs = grow(funcs, nfuncs, sizeof *funcs);
            struct dfunc *f = &funcs[nfuncs];
            f->name = strdup(a);
            f->start = (u32)strtoul(s1, &s1, 16);
            f->end = (u32)strtoul(s1, 0, 16);
            f->file = cf;
            f->v0 = nvars;
            f->nv = 0;
            fn = nfuncs++;
        } else if (l[0] == 'L' && l[1] == ' ' && cf >= 0) {
            char *q;
            lines = grow(lines, nlines, sizeof *lines);
            lines[nlines].off = (u32)strtoul(a, &q, 16);
            lines[nlines].line = (int)strtol(q, 0, 10);
            lines[nlines].file = cf;
            nlines++;
        } else if ((l[0] == 'a' || l[0] == 'v') && l[1] == ' ' && fn >= 0) {
            char *s1 = strchr(a, ' ');
            if (!s1) continue;
            *s1++ = 0;
            vars = grow(vars, nvars, sizeof *vars);
            struct dvar *v = &vars[nvars];
            snprintf(v->name, sizeof v->name, "%s", a);
            v->off = (int)strtol(s1, &s1, 10);
            v->size = (int)strtol(s1, &s1, 10);
            while (*s1 == ' ') s1++;
            v->kind = *s1 ? *s1 : 's';
            v->arg = l[0] == 'a';
            nvars++;
            funcs[fn].nv++;
        }
    }
    free(t);
    V("%d files, %d functions, %d lines, %d variables\n", nfiles, nfuncs, nlines, nvars);
    return 0;
}
static int func_named(const char *n) { for (int i = 0; i < nfuncs; i++) if (!strcmp(funcs[i].name, n)) return i; return -1; }
static int func_at(u32 off) { for (int i = 0; i < nfuncs; i++) if (off >= funcs[i].start && off < funcs[i].end) return i; return -1; }
/* the line of the code at off (the last line entry at or before it inside its function) -> its index, -1 */
static int line_at(u32 off)
{
    int f = func_at(off), best = -1;
    if (f < 0) return -1;
    for (int i = 0; i < nlines; i++)
        if (lines[i].off <= off && lines[i].off >= funcs[f].start && lines[i].off < funcs[f].end &&
            (best < 0 || lines[i].off >= lines[best].off))
            best = i;
    return best;
}
/* the first code of a line of a file (or the next line that has code) -> its offset, the line in *got; -1 none */
static int code_of(int file, int line, int *got)
{
    int best = -1;
    for (int i = 0; i < nlines; i++)
        if (lines[i].file == file && lines[i].line >= line &&
            (best < 0 || lines[i].line < lines[best].line || (lines[i].line == lines[best].line && lines[i].off < lines[best].off)))
            best = i;
    if (best < 0) return -1;
    *got = lines[best].line;
    return (int)lines[best].off;
}
static struct dfile *file_text(int f)
{
    struct dfile *d = &files[f];
    if (d->text || d->nl < 0) return d->nl > 0 ? d : 0;
    u32 len = 0;
    d->text = zslurp(d->path, 4u << 20, &len);
    if (!d->text) { d->nl = -1; return 0; }
    d->nl = 0;
    for (u32 i = 0; i <= len; i++)
        if (i == 0 || d->text[i - 1] == '\n') {
            d->ls = grow(d->ls, d->nl, sizeof *d->ls);
            d->ls[d->nl++] = i;
        }
    if (d->nl > 1 && d->ls[d->nl - 1] == len) d->nl--;  /* (no empty line after the last newline) */
    return d;
}

/* ================================================================ zdb */
static int zpid = -1, cmdfd = -1, repfd = -1, outfd = -1;
static char *prog, **pargv;
static char rep[8192];                  /* a reply being read, its lines */
static int replen;
static void (*cont)(char *reply);       /* what to do when the reply is whole */
static int busy, running, ended;
static void say(const char *fmt, ...);
static void show_output(const char *s, int n);
static int start_zdb(void)
{
    int pc[2], pr[2], po[2];
    if (sys_pipe(pc) < 0 || sys_pipe(pr) < 0 || sys_pipe(po) < 0) { say("%s", zwhy("no pipe")); return -1; }
    int n = 0;
    while (pargv[n]) n++;
    char **av = malloc((u32)(n + 4) * sizeof *av);
    if (!av) return -1;
    av[0] = "/bin/zdb";
    av[1] = "-O";
    for (int i = 0; i <= n; i++) av[2 + i] = pargv[i];
    int io[3] = { pc[0], pr[1], po[1] };
    zpid = sys_spawn(av[0], av, io);
    free(av);
    sys_close(pc[0]); sys_close(pr[1]); sys_close(po[1]);
    if (zpid < 0) {
        sys_close(pc[1]); sys_close(pr[0]); sys_close(po[0]);
        say("zdb: %s", zwhy("cannot start (the package devel)"));
        return -1;
    }
    cmdfd = pc[1]; repfd = pr[0]; outfd = po[0];
    replen = 0;
    ended = 0;
    return 0;
}
static void send(const char *cmd, void (*then)(char *reply))
{
    if (cmdfd < 0 || ended) { busy = 0; return; }
    V("> %s\n", cmd);
    char b[96];
    int n = snprintf(b, sizeof b, "%s\n", cmd);
    sys_write(cmdfd, b, (u32)n);
    cont = then;
    busy = 1;
}
static void zdb_gone(void)
{
    if (cmdfd >= 0) sys_close(cmdfd);
    if (repfd >= 0) sys_close(repfd);
    if (outfd >= 0) sys_close(outfd);
    cmdfd = repfd = outfd = -1;
    if (zpid >= 0) sys_wait(zpid);
    zpid = -1;
    ended = 1;
    busy = running = 0;
}
static void poll_pipes(void)
{
    char b[512];
    for (int k = 0; k < 8 && outfd >= 0; k++) {
        struct pollfd pf = { outfd, POLLIN, 0 };
        if (poll(&pf, 1, 0) <= 0) break;
        int n = sys_read(outfd, b, sizeof b);
        if (n <= 0) { sys_close(outfd); outfd = -1; break; }
        show_output(b, n);
    }
    while (repfd >= 0) {
        struct pollfd pf = { repfd, POLLIN, 0 };
        if (poll(&pf, 1, 0) <= 0) return;
        int n = sys_read(repfd, rep + replen, sizeof rep - 1 - (u32)replen);
        if (n <= 0) {                   /* zdb ended: the program too */
            rep[replen] = 0;
            void (*c)(char *) = cont;
            cont = 0;
            zdb_gone();
            if (c) c(rep);
            return;
        }
        replen += n;
        rep[replen] = 0;
        char *end = strstr(rep, "(zdb)\n");
        if (end || replen >= (int)sizeof rep - 1) {
            if (end) *end = 0;
            V("< %s", rep);
            void (*c)(char *) = cont;
            cont = 0;
            busy = 0;
            running = 0;
            static char done[8192];
            strcpy(done, rep);
            int rest = end ? replen - (int)(end + 6 - rep) : 0;
            if (rest > 0) memmove(rep, end + 6, (u32)rest);
            replen = rest > 0 ? rest : 0;
            rep[replen] = 0;
            if (c) c(done);
        }
    }
}

/* ================================================================ the program's state */
static int cur_line = -1;               /* the line entry the program stands at (-1: none known) */
static u32 cur_off;                     /* its offset in the program, when known */
static int cur_known;
static u32 cur_abs;                     /* the address zdb named (for the temporary breakpoints) */
static u32 regs[18];                    /* d0-d7, a0-a7, pc, sr (from r) */
static int have_regs;
static int vfile = -1, vtop;            /* the file shown, its first row shown */
static int cursor = -1;                 /* the line chosen by a click (F9 sets a breakpoint there) */
#define NBP 16
static struct { int file, line; u32 off; } bps[NBP];
static int nbps;
static char stopwhy[96];
/* "... 0xADDR (name+0xOFF)" -> the program's offset of name+OFF when name is a function of PROG.dbg -> 1 */
static int place_of(const char *l, u32 *off)
{
    const char *p = strchr(l, '(');
    if (!p) return 0;
    char n[64];
    int k = 0;
    p++;
    while (*p && *p != '+' && *p != ')' && k < 63) n[k++] = *p++;
    n[k] = 0;
    u32 o = 0;
    if (*p == '+') o = (u32)strtoul(p + 1, 0, 16);
    int f = func_named(n);
    if (f < 0) return 0;
    *off = funcs[f].start + o;
    return 1;
}
static int is_stop(const char *l)
{
    return !strncmp(l, "breakpoint 0x", 13) || !strncmp(l, "step 0x", 7) || !strncmp(l, "started", 7) ||
           !strncmp(l, "stopped", 7) || !strncmp(l, "at 0x", 5);
}
/* a reply's stop: the place, or the end -> 1 stopped in the program (cur_* set), 0 elsewhere, -1 ended */
static int parse_stop(char *r)
{
    int got = 0, inprog = 0;
    for (char *l = r, *e; *l; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        if (!strncmp(l, "exited", 6) || !strncmp(l, "zdb: the process is gone", 24)) {
            snprintf(stopwhy, sizeof stopwhy, "The program %s", l[0] == 'e' ? l : "has ended");
            ended = 1;
            return -1;
        }
        if (!strncmp(l, "fault:", 6)) snprintf(stopwhy, sizeof stopwhy, "%s", l);
        if (is_stop(l)) {
            got = 1;
            char *hx = strstr(l, "0x");
            cur_abs = hx ? (u32)strtoul(hx + 2, 0, 16) : 0;
            if (!strncmp(l, "breakpoint", 10)) snprintf(stopwhy, sizeof stopwhy, "Stopped at a breakpoint");
            else if (!strncmp(l, "stopped by SIGINT", 17)) snprintf(stopwhy, sizeof stopwhy, "Paused");
            else if (!strncmp(l, "step", 4) && strncmp(stopwhy, "fault", 5)) stopwhy[0] = 0;
            u32 o;
            inprog = place_of(l, &o);
            if (inprog) { cur_off = o; cur_known = 1; cur_line = line_at(o); }
            else { cur_known = 0; cur_line = -1; }
        }
        if (e[-1] == 0 && e > l) e[-1] = '\n';
    }
    return got ? inprog : 0;
}

/* ================================================================ the window */
static struct zt_win *win;
static struct zt_w *src, *calls, *varw, *outl, *status, *bcont, *bpause, *bnext, *bstep, *bfin;
static char stext[160];
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(stext, sizeof stext, fmt, ap);
    va_end(ap);
    if (status) zt_settext(status, stext);
    V("status: %s\n", stext);
}
#define NOUT 500
static char *outs[NOUT];
static int nouts;
static char opart[256];
static int opn;
static const char *out_item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < nouts ? outs[i] : 0; }
static void out_line(void)
{
    if (nouts == NOUT) { free(outs[0]); memmove(outs, outs + 1, (NOUT - 1) * sizeof *outs); nouts--; }
    opart[opn] = 0;
    outs[nouts++] = strdup(opart);
    opn = 0;
}
static void show_output(const char *s, int n)
{
    int before = nouts;
    for (int i = 0; i < n; i++) {
        if (s[i] == '\n' || opn == (int)sizeof opart - 1) out_line();
        else if (s[i] != '\r') opart[opn++] = s[i];
    }
    if (nouts != before && outl) {
        zt_setcount(outl, nouts);
        zt_set(outl, nouts - 1);        /* (the last line in view) */
    }
    if (verbose) dprintf(1, "zenith-debug: output: %.*s", n, s);
}
/* the source view: rows of the mono font, a gutter (numbers, a breakpoint's dot, the current line's mark) */
static int rowh(void) { return zt_font[ZF_MONO].height + 2; }
static int gutw(void) { return zt_font[ZF_MONO].xsize * 6 + zt_px(4); }
static int is_bp(int file, int line) { for (int i = 0; i < nbps; i++) if (bps[i].file == file && bps[i].line == line) return 1; return 0; }
static void paint_src(struct zt_w *w, int x, int y, int ww, int hh)
{
    int wid = w->win->id, rh = rowh(), gw = gutw();
    zt_fill(wid, x, y, ww, hh, zt_th.col[ZC_FIELD]);
    struct dfile *d = vfile >= 0 ? file_text(vfile) : 0;
    if (!d) {
        const char *m = vfile >= 0 ? "(the source file cannot be read)" : nfuncs ? "(no source here: the code has no lines)" :
                        "(no PROG.dbg: build with tcc -g for lines and variables)";
        zt_text(wid, ZF_UI, w->x + zt_px(2), w->y + zt_px(2), zt_th.col[ZC_DIM], -1, m, (int)strlen(m));
        return;
    }
    int r0 = (y - w->y) / rh, r1 = (y + hh - w->y + rh - 1) / rh;
    for (int r = r0; r < r1; r++) {
        int ln = vtop + r, ry = w->y + r * rh;
        if (ln >= d->nl) break;
        int here = cur_line >= 0 && lines[cur_line].file == vfile && lines[cur_line].line == ln + 1;
        unsigned bg = here ? zt_th.col[ZC_SELECT] : ln == cursor ? zt_th.syn[ZS_LINE] : zt_th.col[ZC_FIELD];
        unsigned fg = here ? zt_th.col[ZC_SELECT_TEXT] : zt_th.col[ZC_FIELD_TEXT];
        zt_fill(wid, w->x + gw, ry, w->w - gw, rh, bg);
        zt_fill(wid, w->x, ry, gw, rh, zt_th.syn[ZS_GUTTER] ? zt_th.syn[ZS_GUTTER] : zt_th.col[ZC_WINDOW]);
        char num[12];
        int nn = snprintf(num, sizeof num, "%4d", ln + 1);
        zt_text(wid, ZF_MONO, w->x + zt_px(1), ry + 1, zt_th.col[ZC_DIM], -1, num, nn);
        if (is_bp(vfile, ln + 1)) {
            int s = rh - 4;
            zt_fill(wid, w->x + gw - s - zt_px(1), ry + 2, s, s, zt_th.col[ZC_DANGER]);
        }
        if (here) zt_text(wid, ZF_MONO, w->x + gw - zt_font[ZF_MONO].xsize * 2, ry + 1, zt_th.col[ZC_ACCENT], -1, ">", 1);
        const char *t = d->text + d->ls[ln];
        int n = 0;
        char b[200];
        for (const char *q = t; *q && *q != '\n' && n < (int)sizeof b - 4; q++)
            if (*q == '\t') do b[n++] = ' '; while (n % 4 && n < (int)sizeof b - 4);
            else if (*q != '\r') b[n++] = *q;
        zt_text(wid, ZF_MONO, w->x + gw + zt_px(1), ry + 1, fg, -1, b, n);
    }
}
static int src_rows(void) { return src && src->h > 0 ? src->h / rowh() : 20; }
static void draw_line(int file, int line)       /* one row of the view drawn again, if shown */
{
    if (file != vfile || line < 1 || !src) return;
    int r = line - 1 - vtop;
    if (r < 0 || r >= src_rows() + 1) return;
    zt_draw_part(src, src->x, src->y + r * rowh(), src->w, rowh());
}
static void show_line(int file, int line)       /* a file's line in view (the view scrolled only when it is not) */
{
    if (file < 0) return;
    int rows = src_rows();
    if (file != vfile || line - 1 < vtop || line - 1 >= vtop + rows - 1) {
        vfile = file;
        vtop = line - 1 - rows / 3;
        if (vtop < 0) vtop = 0;
        if (src) zt_draw(src);
    }
}
static void toggle_bp(int file, int line);
static int src_input(struct zt_w *w, const struct dpyev *e)
{
    if (keys_wheel(e) && vfile >= 0) {
        struct dfile *f = file_text(vfile);
        int t = vtop + keys_wheel(e), mx = f ? f->nl - 1 : 0;
        vtop = t > mx ? mx : t < 0 ? 0 : t;
        if (vtop < 0) vtop = 0;
        zt_draw(src);
        return 1;
    }
    if (e->type != EV_BUTTON || (e->code & 0x80) || vfile < 0) return 0;
    int ln = vtop + (e->y - w->y) / rowh() + 1;
    struct dfile *d = file_text(vfile);
    if (!d || ln > d->nl) return 1;
    int was = cursor;
    cursor = ln - 1;
    if (was >= 0) draw_line(vfile, was + 1);
    draw_line(vfile, ln);
    if (e->x - w->x < gutw()) toggle_bp(vfile, ln);
    return 1;
}

/* the calls and the variables */
#define NCALL 32
static char callt[NCALL][96];
static int ncalls;
static const char *call_item(struct zt_w *w, int i) { (void)w; return i >= 0 && i < ncalls ? callt[i] : 0; }
static void call_chosen(struct zt_w *w)
{
    int i = w->value;
    if (i < 0 || i >= ncalls) return;
    char *at = strrchr(callt[i], ':');
    char *sp = strrchr(callt[i], ' ');
    if (!at || !sp) return;
    *at = 0;
    for (int f = 0; f < nfiles; f++) {
        const char *b = strrchr(files[f].path, '/');
        if (!strcmp(b ? b + 1 : files[f].path, sp + 1)) { show_line(f, atoi(at + 1)); cursor = atoi(at + 1) - 1; zt_draw(src); }
    }
    *at = ':';
}
#define NVROW 48
static char vname[NVROW][24], vval[NVROW][48];
static int nvrows;
static const struct zt_col vcols[2] = { { "Name", 0, 0 }, { "Value", 0, 0 } };
static const char *var_cell(struct zt_w *w, int row, int col)
{
    (void)w;
    if (row < 0 || row >= nvrows) return 0;
    return col ? vval[row] : vname[row];
}
static void set_buttons(void)
{
    int on = !ended && !busy;
    zt_enable(bcont, on);
    zt_enable(bnext, on && cur_known);
    zt_enable(bstep, on && cur_known);
    zt_enable(bfin, on && cur_known);
    zt_enable(bpause, running && !ended);
}

/* ================================================================ the steps (a reply's continuation each) */
static int step_line, step_func, step_n;
static char step_cmd[2];                /* "s" or "n" while a step by lines goes on, "" for finish */
static u32 fin_ret;                     /* the return address a temporary breakpoint waits at */
static char bcmd[40];
static void after_stop(char *r);
static void refresh(void);
static void out_of_lib(char *r);
static void stepped(char *r)
{
    int s = parse_stop(r);
    if (s < 0 || ++step_n > 4000) { after_stop(r); return; }
    if (!s) {                           /* outside the program's lines (the library, libgcc): back to the caller */
        send("x $sp 1", out_of_lib);
        return;
    }
    int f = func_at(cur_off);
    if (cur_line < 0 || (cur_line == step_line && f == step_func)) {   /* the same line: on */
        send(step_cmd, stepped);
        return;
    }
    if (lines[cur_line].off != cur_off && f != step_func) {      /* back in a caller, inside its line: to its next */
        step_line = cur_line;
        step_func = f;
        send(step_cmd, stepped);
        return;
    }
    after_stop(r);
}
static void fin_after_d(char *r)
{
    (void)r;
    if (step_cmd[0] && cur_abs == fin_ret && cur_known && cur_line >= 0 && lines[cur_line].off != cur_off) {
        step_line = cur_line;           /* a step that came back inside a line goes on to the next line */
        step_func = func_at(cur_off);
        send(step_cmd, stepped);
        return;
    }
    after_stop(0);
}
static void fin_cont(char *r)
{
    if (parse_stop(r) < 0) { after_stop(r); return; }
    snprintf(bcmd, sizeof bcmd, "d 0x%x", fin_ret);
    send(bcmd, fin_after_d);
}
static void fin_set(char *r) { (void)r; running = 1; set_buttons(); send("c", fin_cont); }
static void out_of_lib(char *r)         /* x $sp 1: the return address on top of the stack */
{
    char *p = strchr(r, ':');
    fin_ret = p ? (u32)strtoul(p + 1, 0, 16) : 0;
    if (!fin_ret) { after_stop(r); return; }
    snprintf(bcmd, sizeof bcmd, "b 0x%x", fin_ret);
    send(bcmd, fin_set);
}
static void finish_bt(char *r)
{
    char *p = strstr(r, "#1 0x");
    if (!p) { busy = 0; say("No caller to return to"); set_buttons(); return; }
    fin_ret = (u32)strtoul(p + 3, 0, 16);
    snprintf(bcmd, sizeof bcmd, "b 0x%x", fin_ret);
    send(bcmd, fin_set);
}

/* after a stop: the registers, the calls, the variables (three replies), then the window */
static char vbuf[2048];
static void got_vars(char *r);
static void got_bt(char *r)
{
    ncalls = 0;
    for (char *l = r, *e; *l && ncalls < NCALL; l = e) {
        e = strchr(l, '\n');
        if (e) *e++ = 0; else e = l + strlen(l);
        if (l[0] != '#' && strncmp(l, "scan", 4)) continue;
        char *s = strchr(l, '(');
        u32 o;
        char where[64] = "";
        if (place_of(l, &o)) {
            int li = line_at(o);
            if (li >= 0) {
                const char *b = strrchr(files[lines[li].file].path, '/');
                snprintf(where, sizeof where, " %s:%d", b ? b + 1 : files[lines[li].file].path, lines[li].line);
            }
        }
        snprintf(callt[ncalls++], sizeof callt[0], "%.60s%s", s ? s + 1 : l, where);
        char *cp = strchr(callt[ncalls - 1], ')');
        if (cp) memmove(cp, cp + 1, strlen(cp));
    }
    zt_setcount(calls, ncalls);
    zt_set(calls, ncalls ? 0 : -1);
    zt_draw(calls);
    int f = cur_known ? func_at(cur_off) : -1;
    if (f < 0 || !funcs[f].nv || !have_regs) { got_vars(0); return; }
    int lo = 0x7fffffff, hi = -0x7fffffff;
    for (int i = funcs[f].v0; i < funcs[f].v0 + funcs[f].nv; i++) {
        if (vars[i].off < lo) lo = vars[i].off;
        if (vars[i].off + vars[i].size > hi) hi = vars[i].off + vars[i].size;
    }
    lo &= ~3;
    int n = (hi - lo + 3) / 4;
    if (n < 1) n = 1;
    if (n > 64) n = 64;
    char c[48];
    snprintf(c, sizeof c, "x 0x%x %d", regs[14] + (u32)lo, n);
    vbuf[0] = 0;
    snprintf(vbuf, sizeof vbuf, "%d", lo);   /* (the span's first offset, for got_vars) */
    send(c, got_vars);
}
static void got_vars(char *r)
{
    static unsigned char mem[256];
    int lo = atoi(vbuf), nb = 0;
    if (r)
        for (char *l = r, *e; *l; l = e) {
            e = strchr(l, '\n');
            if (e) *e++ = 0; else e = l + strlen(l);
            char *p = strchr(l, ':');
            if (!p || strncmp(l, "0x", 2)) continue;
            p++;
            for (int k = 0; k < 4 && nb + 4 <= (int)sizeof mem; k++) {
                while (*p == ' ') p++;
                if (!*p) break;
                u32 v = (u32)strtoul(p, &p, 16);
                mem[nb++] = (unsigned char)(v >> 24); mem[nb++] = (unsigned char)(v >> 16); mem[nb++] = (unsigned char)(v >> 8); mem[nb++] = (unsigned char)v;
            }
        }
    nvrows = 0;
    int f = cur_known ? func_at(cur_off) : -1;
    if (f >= 0 && r)
        for (int i = funcs[f].v0; i < funcs[f].v0 + funcs[f].nv && nvrows < NVROW - 20; i++) {
            struct dvar *v = &vars[i];
            int at = v->off - lo;
            snprintf(vname[nvrows], sizeof vname[0], "%s%s", v->name, v->arg ? " (arg)" : "");
            if (at < 0 || at + (v->size > 0 ? v->size : 1) > nb) { strcpy(vval[nvrows++], "?"); continue; }
            u32 x = 0;
            for (int k = 0; k < v->size && k < 4; k++) x = x << 8 | mem[at + k];
            char *o = vval[nvrows];
            switch (v->kind) {
            case 'i': snprintf(o, 48, "%d", v->size == 1 ? (int)(signed char)x : v->size == 2 ? (int)(short)x : (int)x); break;
            case 'u': snprintf(o, 48, "%u", x); break;
            case 'c': snprintf(o, 48, x >= 32 && x < 127 ? "%d '%c'" : "%d", (int)(signed char)x, (int)x); break;
            case 'p': snprintf(o, 48, "0x%08x", x); break;
            default: {
                int n = snprintf(o, 48, "(%d bytes)", v->size);
                for (int k = 0; k < v->size && k < 8 && n < 44; k++) n += snprintf(o + n, 48 - (u32)n, " %02x", mem[at + k]);
            }
            }
            nvrows++;
        }
    static const char *const rn[18] = { "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "a0", "a1", "a2", "a3", "a4",
                                        "a5", "a6 (frame)", "sp", "pc", "sr" };
    if (have_regs)
        for (int i = 0; i < 18; i++) {
            snprintf(vname[nvrows], sizeof vname[0], "%s", rn[i]);
            snprintf(vval[nvrows], sizeof vval[0], i == 17 ? "0x%04x" : "0x%08x", regs[i]);
            nvrows++;
        }
    zt_setcount(varw, nvrows);
    zt_draw(varw);
    for (int i = 0; verbose && i < nvrows; i++)
        V("var %s = %s\n", vname[i], vval[i]);
    busy = 0;
    set_buttons();
    if (cur_line >= 0) {
        const char *b = strrchr(files[lines[cur_line].file].path, '/');
        say("%s%s%s:%d (%s)", stopwhy, stopwhy[0] ? ": " : "", b ? b + 1 : files[lines[cur_line].file].path,
            lines[cur_line].line, funcs[func_at(cur_off)].name);
    } else if (!stopwhy[0])
        say("Stopped outside the program's lines");
    else
        say("%s", stopwhy);
}
static void got_regs(char *r)
{
    int k = 0;
    have_regs = 0;
    for (char *p = r; *p && k < 18; ) {
        char *x = strstr(p, " 0x");
        if (!x) break;
        regs[k++] = (u32)strtoul(x + 3, &p, 16);
    }
    if (k >= 18) { u32 t = regs[16]; regs[16] = regs[17]; regs[17] = t; }   /* (r says sr before pc) */
    have_regs = k >= 18;
    send("bt", got_bt);
}
static void refresh(void) { send("r", got_regs); }
static int prev_line = -1, prev_file = -1;
static void after_stop(char *r)
{
    (void)r;
    running = 0;
    if (ended) {
        say("%s", stopwhy[0] ? stopwhy : "The program has ended");
        if (prev_line >= 0) draw_line(prev_file, prev_line);
        cur_line = -1;
        set_buttons();
        return;
    }
    if (prev_line >= 0) draw_line(prev_file, prev_line);
    if (cur_line >= 0) {
        show_line(lines[cur_line].file, lines[cur_line].line);
        draw_line(lines[cur_line].file, lines[cur_line].line);
        prev_file = lines[cur_line].file;
        prev_line = lines[cur_line].line;
        V("at line %d\n", lines[cur_line].line);
    }
    refresh();
}
static void stopped_reply(char *r) { parse_stop(r); after_stop(r); }

/* ================================================================ actions */
enum { A_NONE, A_CONT, A_NEXT, A_STEP, A_FINISH, A_BREAK, A_PAUSE, A_STOP, A_RESTART, A_QUIT, A_UP, A_DOWN, A_HELP, A_N };
static const char *const actname[A_N] = { "none", "continue", "next", "step", "finish", "breakpoint", "pause", "stop",
                                          "restart", "quit", "up", "down", "help" };
static const char defaults[] =
    "# zenith-debug's keys (docs/man/zenith-debug.txt): KEYS ACTION, one a line; ACTION none takes a key away.\n[main]\n"
    "<F5> continue\n<F6> next\n<F7> step\n<F8> finish\n<F9> breakpoint\n<S-F9> pause\n<S-F5> stop\n<C-r> restart\n"
    "<C-q> quit\n<Up> up\n<Down> down\n<F1> help\n<Help> help\n";
static struct kbind binds[32];
static struct keyset K = { actname, A_N, binds, 0, 32, "" };
static void act(int a);
static void b_cont(struct zt_w *w) { (void)w; act(A_CONT); }
static void b_pause(struct zt_w *w) { (void)w; act(A_PAUSE); }
static void b_next(struct zt_w *w) { (void)w; act(A_NEXT); }
static void b_step(struct zt_w *w) { (void)w; act(A_STEP); }
static void b_fin(struct zt_w *w) { (void)w; act(A_FINISH); }
static void b_restart(struct zt_w *w) { (void)w; act(A_RESTART); }
static void b_stop(struct zt_w *w) { (void)w; act(A_STOP); }
static void bp_reply(char *r)
{
    busy = 0;
    if (strstr(r, "zdb:")) say("The breakpoint was refused: %s", strstr(r, "zdb:") + 5);
    set_buttons();
}
static void toggle_bp(int file, int line)
{
    if (busy || running || ended) { say("Breakpoints are set while the program is stopped"); return; }
    for (int i = 0; i < nbps; i++)
        if (bps[i].file == file && bps[i].line == line) {
            char c[40];
            int f = func_at(bps[i].off);
            snprintf(c, sizeof c, "d %s+0x%x", funcs[f].name, bps[i].off - funcs[f].start);
            bps[i] = bps[--nbps];
            draw_line(file, line);
            send(c, bp_reply);
            say("Breakpoint at line %d taken out", line);
            return;
        }
    int got;
    int off = code_of(file, line, &got);
    if (off < 0) { say("No code at line %d or after it", line); return; }
    if (nbps == NBP) { say("At most %d breakpoints", NBP); return; }
    int f = func_at((u32)off);
    if (f < 0) return;
    char c[40];
    snprintf(c, sizeof c, "b %s+0x%x", funcs[f].name, (u32)off - funcs[f].start);
    bps[nbps].file = file; bps[nbps].line = got; bps[nbps].off = (u32)off; nbps++;
    draw_line(file, got);
    send(c, bp_reply);
    say("Breakpoint at line %d", got);
}
static void begin(char *r);
static void act(int a)
{
    switch (a) {
    case A_CONT:
        if (busy || ended) return;
        running = 1; stopwhy[0] = 0;
        set_buttons();
        say("Running");
        send("c", stopped_reply);
        return;
    case A_NEXT: case A_STEP:
        if (busy || ended || !cur_known) return;
        step_cmd[0] = a == A_NEXT ? 'n' : 's'; step_cmd[1] = 0;
        step_line = cur_line; step_func = func_at(cur_off); step_n = 0; stopwhy[0] = 0;
        set_buttons();
        send(step_cmd, stepped);
        busy = 1;
        return;
    case A_FINISH:
        if (busy || ended || !cur_known) return;
        step_cmd[0] = 0;
        {                               /* at a function's first instruction the return address is on the stack's top */
            int f = func_at(cur_off);
            if (f >= 0 && cur_off == funcs[f].start) send("x $sp 1", out_of_lib);
            else send("bt", finish_bt);
        }
        return;
    case A_BREAK:
        if (cursor >= 0 && vfile >= 0) toggle_bp(vfile, cursor + 1);
        else if (cur_line >= 0) toggle_bp(lines[cur_line].file, lines[cur_line].line);
        return;
    case A_PAUSE:
        if (running && zpid >= 0) sys_killsig(zpid, SIGINT);
        return;
    case A_STOP:
        if (ended) return;
        if (running && zpid >= 0) sys_killsig(zpid, SIGINT);
        send("k", stopped_reply);
        return;
    case A_RESTART:
        if (!ended) { send("q", 0); for (int i = 0; i < 300 && !ended; i++) { sys_evwait(0, 0, 1); poll_pipes(); } }
        if (zpid >= 0) { sys_killsig(zpid, SIGKILL); zdb_gone(); }
        nbps = 0; cur_line = -1; cur_known = 0;
        if (start_zdb() == 0) { cont = begin; busy = 1; }
        zt_draw(src);
        return;
    case A_QUIT: zt_quit(); return;
    case A_UP: if (vtop > 0) { vtop--; zt_draw(src); } return;
    case A_DOWN: vtop++; zt_draw(src); return;
    case A_HELP: say("F5 continue, F6 next, F7 step, F8 finish, F9 a breakpoint, Shift-F9 pause (keys: ~/.config/zenith-debug/keys)"); return;
    }
}
static void key(struct zt_win *z, int code)
{
    (void)z;
    const struct kbind *b = keys_find(&K, code, 0);
    if (b && b->act) act(b->act);
}
/* the start: zdb's first reply (the program stopped at its entry): to main's first line */
static void at_main(char *r) { stopped_reply(r); }
static void main_bp(char *r) { (void)r; running = 1; set_buttons(); send("c", at_main); }
static void begin(char *r)
{
    busy = 0;
    if (ended || strstr(r, "zdb: ")) { say("zdb: %s", strstr(r, "zdb: ") ? strstr(r, "zdb: ") + 5 : "it ended"); set_buttons(); return; }
    int m = func_named("main");
    if (m < 0) { parse_stop(r); after_stop(r); return; }
    u32 at = funcs[m].start;                    /* main's first statement (after its frame is made), else its start */
    for (int i = 0; i < nlines; i++)
        if (lines[i].off > funcs[m].start && lines[i].off < funcs[m].end && (at == funcs[m].start || lines[i].off < at))
            at = lines[i].off;
    char c[48];
    snprintf(c, sizeof c, "b main+0x%x", at - funcs[m].start);
    fin_ret = 0;
    send(c, main_bp);
}

/* ================================================================ a crash: zdb -c over the kernel log */
static int crash_mode(const char *p)
{
    char cmd[ZPATH_MAX + 64];
    snprintf(cmd, sizeof cmd, "dmesg | /bin/zdb -c - '%s'", p);
    char *av[] = { "/bin/sh", "-c", cmd, 0 };
    int pr[2];
    if (sys_pipe(pr) < 0) return -1;
    int io[3] = { -1, pr[1], pr[1] };
    int pid = sys_spawn(av[0], av, io);
    sys_close(pr[1]);
    if (pid < 0) { sys_close(pr[0]); return -1; }
    static char b[8192];
    int n = 0, k;
    while (n < (int)sizeof b - 1 && (k = sys_read(pr[0], b + n, sizeof b - 1 - (u32)n)) > 0) n += k;
    b[n] = 0;
    sys_close(pr[0]);
    sys_wait(pid);
    show_output(b, n);
    ended = 1;
    char *at = strstr(b, "\nat 0x");
    if (!at) { say("No crash of %s in the kernel's log", p); return 0; }
    u32 o;
    char *crash = strstr(b, "crash: ");
    if (place_of(at + 1, &o)) {
        cur_off = o; cur_known = 1; cur_line = line_at(o);
    }
    if (cur_line >= 0) {
        show_line(lines[cur_line].file, lines[cur_line].line);
        draw_line(lines[cur_line].file, lines[cur_line].line);
    }
    snprintf(stopwhy, sizeof stopwhy, "%.90s", crash ? crash + 7 : "a crash");
    char *nl = strchr(stopwhy, '\n');
    if (nl) *nl = 0;
    if (cur_line >= 0) say("Crash (%s) at %s:%d", stopwhy, strrchr(files[lines[cur_line].file].path, '/') + 1,
                           lines[cur_line].line);
    else say("Crash (%s), not at a line of the program", stopwhy);
    got_bt(b);
    return 0;
}

int main(int argc, char **argv)
{
    zopt(argc, argv, USAGE);
    int a = 1, crash = 0;
    if (argc == 2 && !strcmp(argv[1], "-K")) { dprintf(1, "%s", defaults); return 0; }
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "-v")) verbose = 1;
        else if (!strcmp(argv[a], "-c")) crash = 1;
        else if (!strcmp(argv[a], "--")) { a++; break; }
        else zbadopt(argv[a], USAGE);
    }
    if (a >= argc) zusage(USAGE);
    char path[ZPATH_MAX];
    if (!path_find(argv[a], path, sizeof path)) { dprintf(2, "zenith-debug: %s: %s\n", argv[a], zwhy("not found")); return 1; }
    prog = path;
    pargv = argv + a;
    pargv[0] = path;
    if (load_dbg(path) < 0)
        dprintf(2, "zenith-debug: %s.dbg: %s\n", path, zwhy("no lines (build with tcc -g)"));
    if (keys_load(&K, defaults, sizeof defaults - 1, "zenith-debug") && verbose)
        dprintf(1, "zenith-debug: wrote ~/.config/zenith-debug/keys\n");
    if (K.bad[0]) dprintf(2, "zenith-debug: keys: %s\n", K.bad);
    if (zt_open("zenith-debug") < 0) { dprintf(2, "zenith-debug: %s\n", zwhy("no desktop")); return 1; }

    struct zt_w *root = zt_vbox(), *bar = zt_add(root, zt_hbox());
    bar->flags |= ZWF_FILL;
    bcont = zt_add(bar, zt_button("Continue", b_cont));
    bpause = zt_add(bar, zt_button("Pause", b_pause));
    bnext = zt_add(bar, zt_button("Next", b_next));
    bstep = zt_add(bar, zt_button("Step", b_step));
    bfin = zt_add(bar, zt_button("Finish", b_fin));
    zt_add(bar, zt_button("Restart", b_restart));
    zt_add(bar, zt_button("Stop", b_stop));
    struct zt_w *mid = zt_add(root, zt_hbox());
    mid->flags |= ZWF_GROW | ZWF_FILL;
    src = zt_add(mid, zt_canvas(zt_px(110), zt_px(56), paint_src, src_input));
    struct zt_w *side = zt_add(mid, zt_vbox());
    side->flags |= ZWF_FILL;
    side->sw = (short)zt_px(56);
    zt_add(side, zt_head("Calls"));
    calls = zt_add(side, zt_list(0, call_item, call_chosen));
    calls->flags |= ZWF_FILL;
    calls->sh = (short)zt_px(16);
    zt_add(side, zt_head("Variables"));
    varw = zt_add(side, zt_table(vcols, 2, 0, var_cell, 0));
    varw->flags |= ZWF_GROW | ZWF_FILL;
    outl = zt_add(root, zt_list(0, out_item, 0));
    outl->flags |= ZWF_FILL;
    outl->sh = (short)zt_px(12);
    status = zt_add(root, zt_label(""));
    status->flags |= ZWF_FILL | ZWF_DIM;
    char title[80];
    const char *bn = strrchr(path, '/');
    snprintf(title, sizeof title, "%s - zenith-debug", bn ? bn + 1 : path);
    win = zt_window(title, root, 0, 0);
    if (!win) { dprintf(2, "zenith-debug: %s\n", zwhy("no window")); zt_end(); return 1; }
    win->key = key;
    int m = func_named("main");
    if (m >= 0) { int li = -1; for (int i = 0; i < nlines; i++) if (lines[i].off == funcs[m].start) li = i;
                  if (li >= 0) show_line(lines[li].file, lines[li].line); }
    if (crash) crash_mode(path);
    else if (start_zdb() == 0) { cont = begin; busy = 1; say("Starting %s", bn ? bn + 1 : path); }
    set_buttons();
    while (zt_step(busy || running ? 2 : 25) > 0)
        poll_pipes();
    if (zpid >= 0) {
        if (cmdfd >= 0) sys_write(cmdfd, "q\n", 2);
        zdb_gone();
    }
    zt_end();
    return 0;
}
