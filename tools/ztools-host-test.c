/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/ztools-host-test.sh's program (DESIGN D71 9): Zenith's small tools' pure parts on the PC.
 *   ztools-host-test calc          expressions on stdin ("mode PROG BITS SIGN BASE" lines switch the mode) -> results
 *   ztools-host-test png W H OUT   a test pattern written by pngw.c
 *   ztools-host-test md FILE       the document's blocks laid out at 400 pixels (a font of 7 pixels a character)
 *   ztools-host-test zdefl LEVEL IN OUT      IN as raw deflate by zdefl.c (D71 12.1)
 *   ztools-host-test arc l ARCHIVE           the members (size, the name, "!" refused) (D71 12.2)
 *   ztools-host-test arc x ARCHIVE DIR       every member that may be written, into DIR (none over a file)
 *   ztools-host-test arc c OUT FILE...       a new archive (its kind by its name) of the files and folders
 *   ztools-host-test arc r IN OUT            every member of IN copied into a new OUT (its kind by its name)
 *   ztools-host-test pdf FILE PAGE DPI OUT   the page drawn as a PPM at DPI, its text and notes on the output (D71 12.5) */
#include "../display/ztools/calcnum.h"
#include "../display/ztools/pngw.h"
#include "../display/ztools/mdr.h"
#include "../display/ztools/zdefl.h"
#include "../display/ztools/arcz.h"
#include "arcread.h"
#include "../display/ztools/pdfint.h"
#include "../display/ztools/amicat.h"

void *arc_alloc(unsigned long n) { return calloc(1, n ? n : 1); }
void arc_free(void *p) { free(p); }
static int fout(void *ctx, const void *p, unsigned n) { return fwrite(p, 1, n, ctx) == n ? 0 : -EIO; }
static int l_one(void *ctx, const struct arcent *e)
{
    (void)ctx;
    printf("%lu %s%s%s\n", e->size, e->name, e->isdir ? "/" : "", !az_safe(e->name) || (e->method == AM_REFUSED && !strstr(e->name, ".zip")) ? " !" : "");
    return 1;
}
struct xc { struct azarc *a; const char *dir; int fail; };
static int x_write(void *ctx, const void *p, long n) { return fwrite(p, 1, (size_t)n, ctx) == (size_t)n; }
static int x_one(void *ctx, const struct arcent *e)
{
    struct xc *x = ctx;
    if (e->isdir || !az_safe(e->name) || (x->a->kind != AZ_ZIP && e->method >= AM_DIR)) return 1;
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", x->dir, e->name);
    for (char *q = p + strlen(x->dir) + 1; (q = strchr(q, '/')); q++) { *q = 0; mkdir(p, 0755); *q = '/'; }
    FILE *f = fopen(p, "wx");
    if (!f) { x->fail++; return 1; }
    struct arcsink s = { x_write, f };
    int r = az_extract(x->a, e, &s);
    fclose(f);
    if (r) { printf("fail %s %d\n", e->name, r); x->fail++; }
    return 1;
}
struct rc { struct azw *w; struct azarc *a; int fail; };
static int r_one(void *ctx, const struct arcent *e)
{
    struct rc *c = ctx;
    if (!az_safe(e->name) || (c->a->kind != AZ_ZIP && (e->method == AM_REFUSED || e->method == AM_OTHER))) return 1;
    int r = azw_copy(c->w, c->a, e);
    if (r) { printf("copy %s %d\n", e->name, r); c->fail++; }
    return 1;
}
static int arc_main(int argc, char **argv)
{
    struct azarc a;
    if (argc >= 4 && !strcmp(argv[2], "l")) {
        int r = az_open(&a, argv[3]);
        if (r) { printf("open %d\n", r); return 1; }
        printf("kind %s\n", az_kind_word(a.kind));
        r = az_list(&a, l_one, 0);
        az_close(&a);
        arc_freetables();
        printf("list %d\n", r);
        return 0;
    }
    if (argc == 5 && !strcmp(argv[2], "x")) {
        int r = az_open(&a, argv[3]);
        if (r) { printf("open %d\n", r); return 1; }
        struct xc x = { &a, argv[4], 0 };
        r = az_list(&a, x_one, &x);
        az_close(&a);
        arc_freetables();
        printf("extract %d fail %d\n", r, x.fail);
        return 0;
    }
    if (argc >= 5 && !strcmp(argv[2], "c")) {
        struct azw *w = azw_open(argv[3], az_kind_by_name(argv[3]), -1);
        if (!w) { printf("open failed\n"); return 1; }
        int r = 0;
        for (int i = 4; i < argc && !r; i++) {
            const char *b = strrchr(argv[i], '/');
            r = azw_file(w, b ? b + 1 : argv[i], argv[i]);
        }
        if (r) { azw_abort(w); printf("add %d\n", r); return 1; }
        r = azw_close(w);
        printf("close %d\n", r);
        return r ? 1 : 0;
    }
    if (argc == 5 && !strcmp(argv[2], "r")) {
        int r = az_open(&a, argv[3]);
        if (r) { printf("open %d\n", r); return 1; }
        struct azw *w = azw_open(argv[4], az_kind_by_name(argv[4]), -1);
        if (!w) { az_close(&a); printf("open failed\n"); return 1; }
        struct rc c = { w, &a, 0 };
        r = az_list(&a, r_one, &c);
        az_close(&a);
        arc_freetables();
        int k = azw_close(w);
        printf("copy %d fail %d close %d\n", r, c.fail, k);
        return 0;
    }
    return 2;
}

/* the display and the kit, as mdr.c calls them: a font of 7 x 16 pixels, nothing drawn */
struct zt_theme zt_th;
struct dpyfont zt_font[ZF_N];
int U = 4;
int zt_textw(int f, const char *s, int n) { (void)f; (void)s; return n * 7; }
int zx_fit(int f, const char *s, int n, int room) { (void)f; (void)s; int k = room < 0 ? 0 : room / 7; return k < n ? k : n; }
void zt_fill(int a, int b, int c, int d, int e, unsigned f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void zt_part(int a, int b, int c, int d, int e, int f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void zt_text(int a, int b, int c, int d, unsigned e, int f, const char *g, int h) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; }
void dpy_clip(int a, int b, int c, int d, int e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
void dpy_rimage(int a, int b, int c, int d, int e, int f, int g, int h, int i) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; }
int dpy_image_argb(int w, int h, const unsigned *p) { (void)w; (void)h; (void)p; return 1; }
int dpy_image_free(int i) { (void)i; return 0; }
unsigned zx_mix(unsigned a, unsigned b, int t) { (void)b; (void)t; return a; }
const struct dpyfont *zx_mono(void) { return &zt_font[ZF_MONO]; }
int zx_ftextw(const struct dpyfont *f, const char *s, int n) { (void)f; (void)s; return n * 7; }
void zx_ftext(int win, const struct dpyfont *f, int x, int y, unsigned fg, int bg, const char *s, int n) { (void)win; (void)f; (void)x; (void)y; (void)fg; (void)bg; (void)s; (void)n; }
int imgl_start(struct imgload *l, const char *p, int how, int w, int h, int cx, int cy, int cw, int ch)
{ (void)p; (void)how; (void)w; (void)h; (void)cx; (void)cy; (void)cw; (void)ch; snprintf(l->why, sizeof l->why, "no decoders here"); return -2; }
int imgl_step(struct imgload *l) { (void)l; return -1; }
void imgl_stop(struct imgload *l) { (void)l; }

static int out(void *ctx, const void *p, unsigned n) { return fwrite(p, 1, n, ctx) == n ? 0 : -1; }

/* D88: Amiga Programs' catalogue lines: a file is an AmigaOS program when it starts 00 00 03 F3 */
static int host_hunk(const char *p)
{
    unsigned char b[4];
    FILE *f = fopen(p, "rb");
    size_t n = f ? fread(b, 1, 4, f) : 0;
    if (f) fclose(f);
    return n == 4 && !b[0] && !b[1] && b[2] == 3 && b[3] == 0xF3;
}

/* "-stack N": the rest of the command line run on a stack of N bytes with a page below it that cannot be written
 * (audit 2026-12-24, section 6: the PC's 8 MB stack hid recursion that overran a Zenix program's 16 KB). The test
 * builds this file a second time as 32-bit code without the sanitizers (frames about the 68k's size) and runs the
 * parsers of outside data this way with the stack their program has on Zenix: an overrun ends the run by SIGSEGV. */
#include <ucontext.h>
#include <sys/mman.h>
#include <unistd.h>
static int real_main(int argc, char **argv);
static int sm_argc, sm_rc;
static char **sm_argv;
static void sm_run(void) { sm_rc = real_main(sm_argc, sm_argv); }
int main(int argc, char **argv)
{
    if (argc < 4 || strcmp(argv[1], "-stack"))
        return real_main(argc, argv);
    size_t n = (size_t)atoi(argv[2]), pg = (size_t)sysconf(_SC_PAGESIZE), room = (n + pg - 1) / pg * pg;
    char *m = mmap(0, room + pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    static ucontext_t here, there;
    if (m == MAP_FAILED || mprotect(m, pg, PROT_NONE) || getcontext(&there))
        return 99;
    there.uc_stack.ss_sp = m + pg + (room - n);     /* (exactly n bytes above the page) */
    there.uc_stack.ss_size = n;
    there.uc_link = &here;
    sm_argc = argc - 2;
    sm_argv = argv + 2;
    sm_argv[0] = argv[0];
    makecontext(&there, sm_run, 0);
    if (swapcontext(&here, &there))
        return 99;
    return sm_rc;
}
static int real_main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "amicat")) {     /* each line: WHOLE COMMAND -> KIND|PATH|ARGV joined by | */
        char line[1024];
        while (fgets(line, sizeof line, stdin)) {
            line[strcspn(line, "\n")] = 0;
            char *buf = malloc(strlen(line) + 1), *av[AK_MAXW + 4];
            const char *path;
            int k = amicat_kind(line + 2, buf, av, line[0] == '1', host_hunk, &path);
            printf("%d|%s", k, path);
            for (int i = 0; av[i]; i++) printf("|%s", av[i]);
            printf("\n");
            free(buf);
        }
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "calc")) {
        char line[512];
        struct calc_mode m = { 0, 64, 1, 10 };
        while (fgets(line, sizeof line, stdin)) {
            line[strcspn(line, "\n")] = 0;
            if (!strncmp(line, "mode ", 5)) { sscanf(line + 5, "%d %d %d %d", &m.prog, &m.bits, &m.sign, &m.base); continue; }
            struct calc_val v;
            int e = calc_eval(line, &m, &v);
            char o[80];
            if (e) printf("error %d\n", e);
            else if (m.prog) { int_format(v.i, &m, 10, o); printf("%s", o); int_format(v.i, &m, 16, o); printf(" %s", o); int_format(v.i, &m, 2, o); printf(" %s\n", o); }
            else { dec_format(&v.d, o); printf("%s\n", o); }
        }
        return 0;
    }
    if ((argc == 5 || argc == 6) && !strcmp(argv[1], "png")) {
        extern int pngw_level;
        int flat = argc == 6;           /* (rows in runs of 8 alike: zdefl_repeat; the level the 6th word) */
        if (flat) pngw_level = atoi(argv[5]);
        int w = atoi(argv[2]), h = atoi(argv[3]);
        FILE *f = fopen(argv[4], "wb");
        struct pngw p;
        unsigned *row = malloc((size_t)w * 4);
        if (!f || !row || pngw_open(&p, w, h, out, f)) return 1;
        for (int y = 0; y < h; y++) {
            int yy = flat ? y / 8 : y;
            for (int x = 0; x < w; x++)
                row[x] = (unsigned)((x * 7 + yy) & 255) << 16 | (unsigned)((yy * 3) & 255) << 8 | (unsigned)(((x ^ yy) * 5) & 255);
            if (pngw_row(&p, row)) return 1;
        }
        int r = pngw_close(&p);
        fclose(f);
        free(row);
        return r ? 1 : 0;
    }
    if (argc == 3 && !strcmp(argv[1], "md")) {
        for (int i = 0; i < ZF_N; i++) { zt_font[i].height = 16; zt_font[i].baseline = 12; memset(zt_font[i].adv, 7, 256); }
        FILE *f = fopen(argv[2], "rb");
        static char b[1 << 20];
        size_t n = f ? fread(b, 1, sizeof b, f) : 0;
        struct md_doc *d = md_parse(b, (u32)n, ".");
        if (!d) return 1;
        md_layout(d, 400);
        char *t = md_text_of(d, 0, 1000);
        printf("height %d pictures %d links", d->height, d->npic);
        for (int i = 0; i < d->nlink; i++) printf(" %s", d->link[i]);
        printf("\n%s\n", t);
        snprintf(d->find, sizeof d->find, "beta");
        printf("matches %d anchor %d\n", md_matches(d), md_anchor(d, "lists-and-tasks"));
        free(t);
        md_free(d);
        return 0;
    }
    if (argc == 5 && !strcmp(argv[1], "zdefl")) {
        FILE *f = fopen(argv[3], "rb"), *o = fopen(argv[4], "wb");
        if (!f || !o) return 1;
        struct zdefl *z = zdefl_new(atoi(argv[2]), fout, o);
        static unsigned char b[7777];       /* (an odd size: the writes cross the buffer's edges) */
        size_t n;
        int r = 0;
        while (!r && (n = fread(b, 1, sizeof b, f)) > 0) r = zdefl_write(z, b, (unsigned)n);
        if (!r) r = zdefl_finish(z);
        zdefl_free(z);
        fclose(f);
        fclose(o);
        return r ? 1 : 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "arc")) return arc_main(argc, argv);
    if (argc == 6 && !strcmp(argv[1], "pdf")) {
        pdf_font_sans = "display/ttf/go.ttf";
        pdf_font_mono = "display/ttf/go-mono.ttf";
        struct pdf p;
        int r = pdf_open(&p, argv[2]);
        if (r) { printf("open %d %s\n", r, p.why); return 0; }
        int pg = atoi(argv[3]);
        printf("pages %u\n", p.npages);
        struct ptext t;
        int w, h;
        struct pdl *d = pdf_page(&p, (unsigned)pg, atoi(argv[4]) * 65536 / 72, &w, &h, &t);
        if (!d) { printf("page failed %s\n", p.why); pdf_close(&p); return 0; }
        unsigned *px = malloc((size_t)w * 32 * 4);
        FILE *o = fopen(argv[5], "wb");
        fprintf(o, "P6\n%d %d\n255\n", w, h);
        for (int y = 0; y < h; y += 32) {
            int n = h - y < 32 ? h - y : 32;
            pdl_draw(d, px, w, y, n);
            for (int i = 0; i < w * n; i++) { unsigned v = px[i]; fputc((int)(v >> 16 & 255), o); fputc((int)(v >> 8 & 255), o); fputc((int)(v & 255), o); }
        }
        fclose(o);
        int nk[3] = { 0, 0, 0 };
        for (unsigned i = 0; i < d->nit; i++) nk[d->it[i].kind]++;
        printf("size %d %d\nitems %d fills %d glyphs %d images\nnotes %s\ntext ", w, h, nk[0], nk[1], nk[2], pdl_notes(d));
        if (getenv("PDF_DUMP"))
            for (struct pfont *f = d->fonts; f; f = f->next)
                printf("font have %d embedded %d cid %d symbolic %d glyphs %u cmapfmt %u widths %d\n", f->have, f->embedded, f->cid, f->symbolic, f->t.nglyphs, f->t.cmapfmt, f->nw);
        if (getenv("PDF_DUMP")) {
            for (unsigned i = 0; i < d->nit; i++) {
                if (d->it[i].kind == IT_FILL) {
                    printf("fill %08x rows %d-%d clip %d,%d-%d,%d pts", d->it[i].colour, d->it[i].y0, d->it[i].y1, d->it[i].cx0, d->it[i].cy0, d->it[i].cx1, d->it[i].cy1);
                    for (unsigned k = 0; k < d->it[i].f.n && k < 12; k++) printf(" %d,%d", d->pt[d->it[i].f.first + 2 * k] / 16, d->pt[d->it[i].f.first + 2 * k + 1] / 16);
                    printf("\n");
                } else if (d->it[i].kind == IT_GLYPH && i < 40) printf("glyph %u em64 %d at %d,%d rows %d-%d\n", d->it[i].g.gid, d->it[i].g.em64, d->it[i].g.x / 16, d->it[i].g.y / 16, d->it[i].y0, d->it[i].y1);
            }
        }
        for (unsigned i = 0; i < t.n; i++) {
            unsigned c = t.ch[i];
            if (c < 0x80) putchar((int)c); else if (c < 0x800) { putchar(0xC0 | (c >> 6)); putchar(0x80 | (c & 63)); }
            else { putchar(0xE0 | (c >> 12)); putchar(0x80 | ((c >> 6) & 63)); putchar(0x80 | (c & 63)); }
        }
        printf("\n");
        ptext_free(&t);
        pdl_free(d);
        free(px);
        pdf_close(&p);
        return 0;
    }
    fprintf(stderr, "usage: ztools-host-test calc | png W H OUT | md FILE | zdefl L IN OUT | arc ...\n");
    return 2;
}
