/* SPDX-License-Identifier: GPL-2.0-only */
/* tools/ztools-host-test.sh's program (DESIGN D71 9): Zenith's small tools' pure parts on the PC.
 *   ztools-host-test calc          expressions on stdin ("mode PROG BITS SIGN BASE" lines switch the mode) -> results
 *   ztools-host-test png W H OUT   a test pattern written by pngw.c
 *   ztools-host-test md FILE       the document's blocks laid out at 400 pixels (a font of 7 pixels a character) */
#include "../display/ztools/calcnum.h"
#include "../display/ztools/pngw.h"
#include "../display/ztools/mdr.h"

/* the display and the kit, as mdr.c calls them: a font of 7 x 16 pixels, nothing drawn */
struct zt_theme zt_th;
struct dpyfont zt_font[ZF_N];
int U = 4;
int zt_textw(int f, const char *s, int n) { (void)f; (void)s; return n * 7; }
int zx_fit(int f, const char *s, int n, int room) { (void)f; (void)s; int k = room / 7; return k < n ? k : n; }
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

int main(int argc, char **argv)
{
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
    if (argc == 5 && !strcmp(argv[1], "png")) {
        int w = atoi(argv[2]), h = atoi(argv[3]);
        FILE *f = fopen(argv[4], "wb");
        struct pngw p;
        unsigned *row = malloc((size_t)w * 4);
        if (!f || !row || pngw_open(&p, w, h, out, f)) return 1;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++)
                row[x] = (unsigned)((x * 7 + y) & 255) << 16 | (unsigned)((y * 3) & 255) << 8 | (unsigned)(((x ^ y) * 5) & 255);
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
    fprintf(stderr, "usage: ztools-host-test calc | png W H OUT | md FILE\n");
    return 2;
}
