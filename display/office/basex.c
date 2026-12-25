/* SPDX-License-Identifier: GPL-2.0-only */
/* The part /usr/lib/zenith-office/sheets (basex.h; DESIGN D127 19.5): Base's rows as a sheet, written as Sheet's own
 * document, by the part `files` as .xlsx or .ods, or by the part `pdf`; a sheet read and given back as CSV. Linked with
 * the office core (fx.h), which those two parts ask of their program: here this part is their program. */
#include "fx.h"
#include "iff.h"
#include "zdoc.h"
#include "print.h"
#include "basex.h"
#include "../lib/zpart.h"

extern const unsigned long filesimp_n, filesimp_hash, pdfimp_n, pdfimp_hash;
extern char *const filesimp_tab[], *const pdfimp_tab[];
static int other(struct filejob *f, struct bxjob *j)
{
    static const struct zpart_imports imp = { &filesimp_n, &filesimp_hash, filesimp_tab, 0 };
    const char *w;
    file_fn (*start)(void) = (file_fn (*)(void))zpart_load(FILES_PART, &imp, &w);
    if (!start) { snprintf(j->why, sizeof j->why, FILES_PART " %s", w); return -ENOENT; }
    f->step = j->step;
    int r = start()(f);
    zpart_unload((void *)start);
    if (r) snprintf(j->why, sizeof j->why, "%s", f->why);
    return r;
}
static int build(struct bxjob *j, struct book **out)
{
    struct book *b = bk_new();
    struct style head = { 0, 0, ST_BOLD | ST_LINE_B, 0, 0 }, date = { FMT_DATE, 0, 0, 0, 0 };
    char *buf = malloc(33000);
    int r = b && buf ? 0 : -ENOMEM, hs = 0, ds = 0, ns[16], np[16], nn = 0;
    if (!r) { hs = bk_mkstyle(b, &head); date.fmt = (u16)bk_mkfmt(b, "yyyy-mm-dd"); ds = bk_mkstyle(b, &date); }
    if (hs < 0 || ds < 0) r = -ENOMEM;
    for (int c = 0; !r && c < j->cols && c < FX_COLS; c++) {
        int w = j->width ? j->width(c) : 0, p = j->places ? j->places(c) : 255, st = 0;
        if (p > 0 && p <= 12) {             /* a style for each count of decimals met */
            int k = 0;
            while (k < nn && np[k] != p) k++;
            if (k == nn && nn < 16) {
                char code[20] = "0.";
                struct style s = { 0, 0, 0, 0, 0 };
                for (int i = 0; i < p; i++) code[2 + i] = '0';
                code[2 + p] = 0;
                s.fmt = (u16)bk_mkfmt(b, code);
                np[nn] = p;
                ns[nn++] = bk_mkstyle(b, &s);
            }
            if (k < nn && ns[k] > 0) st = ns[k];
        }
        for (int row = 0; !r && row < j->rows && row < FX_ROWS; row++) {
            struct zval z;
            struct val v;
            if (!j->cell(row, c, &z, buf, 33000)) continue;
            int style = row ? st : hs;
            if (z.kind == ZV_TEXT) v_str(&v, z.s, z.n > FX_STR ? FX_STR : z.n);
            else if (z.kind == ZV_NUM) { v.d = z.d; v.t = VT_NUM; }
            else if (z.kind == ZV_DATE) { v_int(&v, z.i); style = ds; }
            else if (z.kind == ZV_BOOL) v_bool(&v, z.i);
            else continue;
            r = bk_put(b, 0, row, c, &v, 0, 0, row ? style : hs);
        }
        if (!r && w) { bk_begin(b, "w"); bk_colw(b, 0, c, w); bk_end(b); }
        if (j->step) j->step(100 * (c + 1) / (j->cols + 1));
    }
    free(buf);
    if (!r) { bk_forget(b); b->sh[0]->fr = 1; snprintf(b->sh[0]->name, sizeof b->sh[0]->name, "%.31s", j->title ? j->title : "Table"); }
    for (char *c = b && !r ? b->sh[0]->name : 0; c && *c; c++) if (strchr("[]!:*?/\\'", *c)) *c = ' ';
    if (r) { bk_free(b); b = 0; }
    *out = b;
    if (r) snprintf(j->why, sizeof j->why, "not enough memory for a sheet of these rows");
    return r;
}
static int run(struct bxjob *j)
{
    struct book *b = 0;
    struct filejob f;
    int r;
    j->why[0] = 0;
    memset(&f, 0, sizeof f);
    f.path = j->path;
    if (j->op == BX_IMPORT) {
        unsigned n = 0;
        u8 h[40];
        int fd = sys_open(j->path, O_RDONLY), k = fd < 0 ? 0 : sys_read(fd, h, sizeof h);
        if (fd >= 0) sys_close(fd);
        if (k == 40 && h[0] == 'P' && h[1] == 'K') {
            f.kind = !memcmp(h + 30, "mimetype", 8) ? ZD_ODS : ZD_XLSX;
            if ((r = other(&f, j))) return r;
            b = f.b;
        } else {
            char *d = zslurp(j->path, 16u << 20, &n);
            if (!d) { snprintf(j->why, sizeof j->why, "%s", zwhy("not read")); return -EIO; }
            b = n >= 12 && !memcmp(d, "FORM", 4) ? bk_unpack((u8 *)d, n) : 0;
            free(d);
            if (!b) { snprintf(j->why, sizeof j->why, "%s", bk_why ? bk_why : "not a sheet"); return -EINVAL; }
        }
        /* numbers as they are, dates as year-month-day: what Base reads back without guessing */
        struct style ds = { 0, 0, 0, 0, 0 };
        int rows, cols, iso;
        ds.fmt = (u16)bk_mkfmt(b, "yyyy-mm-dd");
        iso = bk_mkstyle(b, &ds);
        bk_extent(b, 0, &rows, &cols);
        for (int c = 0; c < cols; c++) for (int row = 0; row < rows; row++) {
            struct cell *k2 = bk_cell(b, 0, row, c);
            if (!k2) { row |= CHUNK - 1; continue; }
            if (k2->v.t == VT_NUM) k2->style = (u16)(k2->style < b->nstyle && b->style[k2->style].fmt < b->nfmt && nf_isdate(b->fmt[b->style[k2->style].fmt]) && iso > 0 ? iso : 0);
        }
        b->point = '.';
        j->ncsv = csv_write(b, 0, ',', &j->csv);
        bk_free(b);
        if (j->ncsv < 0) { snprintf(j->why, sizeof j->why, "not enough memory"); return j->ncsv; }
        return 0;
    }
    if ((r = build(j, &b))) return r;
    if (j->op == BX_PDF) {
        static const struct zpart_imports imp = { &pdfimp_n, &pdfimp_hash, pdfimp_tab, 0 };
        const char *w;
        pdf_fn (*start)(void) = (pdf_fn (*)(void))zpart_load(PDF_PART, &imp, &w);
        if (!start) { snprintf(j->why, sizeof j->why, PDF_PART " %s", w); r = -ENOENT; }
        else {
            struct pdfjob p = { j->path, j->title, 0, j->landscape, 42520, 1, 0, 0, 0 };
            r = start()(b, &p);
            zpart_unload((void *)start);
            j->pages = p.pages;
            if (r) snprintf(j->why, sizeof j->why, "%s", r == -ENOENT ? "the font Go is not there" : r == -ENOMEM ? "not enough memory" : "not written");
        }
    } else if (j->kind == BXK_SHEET) {
        u8 *d;
        int n = bk_pack(b, &d);
        r = n < 0 ? n : iff_save(j->path, d, (unsigned)n);
        if (n >= 0) free(d);
        if (r) snprintf(j->why, sizeof j->why, "%s", r == -ENOMEM ? "not enough memory" : zstrerror(r) ? zstrerror(r) : "not written");
    } else {
        f.kind = j->kind == BXK_ODS ? ZD_ODS : ZD_XLSX;
        f.write = 1;
        f.b = b;
        r = other(&f, j);
    }
    bk_free(b);
    return r;
}
basex_fn office_sheets_start(void);
basex_fn office_sheets_start(void) { return run; }
