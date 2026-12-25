// SPDX-License-Identifier: GPL-2.0-only
/* zenith's desktop (DESIGN D70 section 10; docs/d70-zenith.md 22, 24): a WK_DESKTOP window with the theme's wallpaper.
 * A gradient (2-4 colours, evenly from the top to the bottom) is a picture one pixel wide and the screen's height,
 * made once a theme and stretched across by the server (one order an expose: each row is one fill there); a tile is
 * the theme's picture repeated; else the desktop colour. The theme's art (wallpaper-art) is put over the bottom of
 * that once here, at the theme's change, and uploaded opaque: the server only copies it, repeated across. */
#include "zenith.h"
#include "../imgload.h"

static int grad_id, tile_id, tile_w, tile_h, gh, art_w, art_h;
/* the art in strips of ART_ROWS (D73: no single block of a few hundred KB in the session or the server, which a
 * long-running desktop with fragmented memory cannot always give: zsession-test's third theme switch on 8 MB) */
#define ART_ROWS 32
#define ART_N 40
static int art_ids[ART_N];
/* D70 stage 12 (docs/d70-zenith.md 28.3): the user's wallpaper (zenith-settings): a colour, or a picture decoded by
 * the picture decoders (/lib/img, as zenith-view) while the session runs on, shown as tiles of at most 64 rows; the
 * theme's wallpaper (or the colour) until it has come. Fill: as large as covers the screen, the middle of it; fit:
 * all of it on the desktop's colour; centre: its own size in the middle; tile: repeated */
static struct zt_prefs wp;              /* the settings the wallpaper was made for */
static struct imgload wl;               /* the picture's decoder (pid -1: none running) */
static int wl_run, wl_hdr, wl_head, pic_x, pic_y, pic_w, pic_h, pic_rows;
static unsigned *prow;
static int pic_setup(void);
static void pic_head(struct imgload *l)    /* (the rows' size: the tile's buffer before the first row comes) */
{
    wl_head = 1;
    if (!wl_hdr && !pic_w && l->w > 0 && l->h > 0)
        pic_setup();
}
#define PTILES 40                       /* tiles of 64 rows: 2,560 rows at most */
static int ptile[PTILES];
                                        /* prow: the tile being filled (pic_w x 64) */
static void pic_free(void)
{
    if (wl_run)
        imgl_stop(&wl);
    wl_run = wl_hdr = 0;
    for (int i = 0; i < PTILES; i++)
        if (ptile[i] > 0)
            dpy_image_free(ptile[i]);
    memset(ptile, 0, sizeof ptile);
    free(prow);
    prow = 0;
    pic_w = pic_h = pic_rows = 0;
}
static void pic_row(struct imgload *l, int y, const unsigned char *argb)
{
    (void)l;
    if (!prow || y < 0 || y >= pic_h || y / 64 >= PTILES)
        return;
    unsigned *o = prow + (u32)(y % 64) * (u32)pic_w;
    for (int x = 0; x < pic_w; x++, argb += 4)      /* (A R G B bytes, premultiplied: as the server's longs) */
        o[x] = (u32)argb[0] << 24 | (u32)argb[1] << 16 | (u32)argb[2] << 8 | argb[3];
    pic_rows = y + 1;
    if (y % 64 == 63 || y == pic_h - 1) {           /* a tile complete: to the server, and onto the desktop */
        int th = y % 64 + 1, id = dpy_image_argb(pic_w, th, prow);
        ptile[y / 64] = id > 0 ? id : 0;
        if (wp.wallfit == 3) {
            if (y == pic_h - 1)         /* (tiled: shown once, whole: each tile is many orders) */
                desk_draw(0, 0, dpy_w, dpy_h);
        } else
            desk_draw(pic_x, pic_y + y / 64 * 64, pic_w, th);
    }
}
/* the picture asked of the decoder: fill and fit need its size first (its header: a first, short start) */
static void pic_start(void)
{
    pic_free();
    if (wp.wallkind != 2 || dpy_w <= 0 || dpy_h <= 0)
        return;
    int r;
    wl.row = pic_row;
    wl.head = pic_head;
    wl_head = 0;
    if (wp.wallfit == 0 || wp.wallfit == 1) {
        r = imgl_start(&wl, wp.wallpath, IMGL_FIT, 4096, 4096, 0, 0, 0, 0);    /* (only its header is read) */
        wl_hdr = 1;
    } else
        r = imgl_start(&wl, wp.wallpath, IMGL_FIT, wp.wallfit == 2 ? dpy_w : 1024,
                       wp.wallfit == 2 ? dpy_h : 1024, 0, 0, 0, 0);
    if (r < 0) {
        dprintf(2, "zenith: the wallpaper %s: %s\n", wp.wallpath, wl.why[0] ? wl.why : zstrerror(r) ? zstrerror(r) : "?");
        return;
    }
    wl_run = 1;
}
static int pic_setup(void)
{
    pic_w = wl.w;
    pic_h = wl.h > PTILES * 64 ? PTILES * 64 : wl.h;
    pic_x = wp.wallfit == 3 ? 0 : (dpy_w - pic_w) / 2;
    pic_y = wp.wallfit == 3 ? 0 : (dpy_h - pic_h) / 2;
    if (!(prow = calloc((u32)pic_w * 64, 4))) {
        dprintf(2, "zenith: the wallpaper %s: %s\n", wp.wallpath, zwhy("out of memory"));
        pic_w = pic_h = 0;
        return -ENOMEM;
    }
    return 0;
}
int desk_busy(void) { return wl_run; }
void desk_step(void)
{
    if (!wl_run)
        return;
    if (wl_hdr) {                       /* the header's sizes: then the decode at the size it is shown */
        if (imgl_step(&wl) == 0 && !wl_head)
            return;
        int aw = wl.aw, ah = wl.ah;
        imgl_stop(&wl);
        wl_run = wl_hdr = 0;
        if (aw <= 0 || ah <= 0) {
            dprintf(2, "zenith: the wallpaper %s: %s\n", wp.wallpath, wl.why[0] ? wl.why : "not a picture");
            return;
        }
        int r;
        if (wp.wallfit == 0) {          /* fill: scaled to cover, the middle part */
            u32 sw = (u32)dpy_w, sh = (u32)ah * (u32)dpy_w / (u32)aw;
            if (sh < (u32)dpy_h) {
                sh = (u32)dpy_h;
                sw = (u32)aw * (u32)dpy_h / (u32)ah;
            }
            if (sw > 4096) sw = 4096;
            if (sh > 4096) sh = 4096;
            r = imgl_start(&wl, wp.wallpath, IMGL_EXACT, (int)sw, (int)sh, ((int)sw - dpy_w) / 2,
                           ((int)sh - dpy_h) / 2, dpy_w, dpy_h);
        } else
            r = imgl_start(&wl, wp.wallpath, IMGL_FIT, dpy_w, dpy_h, 0, 0, 0, 0);
        if (r < 0)
            return;
        wl_run = 1;
        return;
    }
    int r = imgl_step(&wl);
    if (r != 0) {
        if (r < 0)
            dprintf(2, "zenith: the wallpaper %s: %s\n", wp.wallpath, wl.why);
        imgl_stop(&wl);
        wl_run = 0;
        free(prow);
        prow = 0;
        if (verbose)
            dprintf(1, "zenith: wallpaper %s: %d x %d shown\n", wp.wallpath, pic_w, pic_rows);
    }
}
static unsigned *gcol;                  /* the gradient's rows (the art's background) */

/* (audit 2026-12-24, desktop-14; docs/d70-zenith.md 12: "the wallpaper is a solid colour or a pattern below 24 MB")
 * The theme's art, a picture laid over the wallpaper's bottom (Daylight's: 344 KB in the server and as much read by
 * the publisher), is left out on a machine short of memory: one with less than 14 MB of fast RAM free as the session
 * starts (a machine of 16 MB with a card; one of 24 MB has about 18 free then). The gradient (one column of pixels)
 * or the theme's tile stays; a picture the user chose in Settings is the user's choice. */
static int wall_gone;                   /* the publisher's tile and art were given back (desk_theme) */
int desk_art(void)
{
    static int art = -1;
    if (art < 0) {
        u32 mi[4] = { 0, 0, 0, 0 };
        sys_meminfo(mi);
        art = mi[1] >= (14u << 20);
        if (!art)
            dprintf(1, "zenith: %u KB of fast RAM free: the wallpaper without the theme's picture\n", mi[1] >> 10);
    }
    return art;
}
/* the screen has a new size: 1 when the theme must be published again for the wallpaper's pictures */
int desk_resized(void) { return wall_gone && (zt_th.wallkind == 2 || (zt_th.wallart[0] && desk_art())); }
static void wall_free(void)
{
    if (grad_id > 0)
        dpy_image_free(grad_id);
    if (tile_id > 0)
        dpy_image_free(tile_id);
    for (int i = 0; i < ART_N; i++)
        if (art_ids[i] > 0)
            dpy_image_free(art_ids[i]);
    memset(art_ids, 0, sizeof art_ids);
    grad_id = tile_id = art_w = art_h = 0;
    free(gcol);
    gcol = 0;
}
/* row y's colour of the gradient: between the two of its stops, each gun rounded (tools/zsmodel.py's rule) */
static unsigned grad_at(int y, int H)
{
    int n = zt_th.nwall >= 2 && zt_th.nwall <= 4 ? zt_th.nwall : 2, s = 0;
    while (s + 1 < n - 1 && y > (s + 1) * (H - 1) / (n - 1))
        s++;
    int p0 = s * (H - 1) / (n - 1), p1 = (s + 1) * (H - 1) / (n - 1), d = p1 - p0 > 0 ? p1 - p0 : 1;
    unsigned a = zt_th.wall[s], b = zt_th.wall[s + 1], c = 0xFF000000u;
    if (p1 == p0)
        return a | 0xFF000000u;         /* (a screen lower than the stops: no segment) */
    for (int k = 0; k < 24; k += 8) {
        int ca = (int)(a >> k & 255), cb = (int)(b >> k & 255);
        c |= (unsigned)((ca * (p1 - y) + cb * (y - p0) + d / 2) / d) << k;
    }
    return c;
}
/* each gun of v times k / 255, rounded (deep.h's dp_mul: the server's own blend) */
static unsigned scale3(unsigned v, unsigned k)
{
    unsigned o = 0;
    for (int sh = 0; sh < 24; sh += 8) {
        unsigned t = (v >> sh & 255) * k + 128;
        o |= ((t + (t >> 8)) >> 8) << sh;
    }
    return o;
}
/* the theme's art over the wallpaper's bottom rows, once: as wide as the art (whole tiles under it) or the screen */
static void art_make(void)
{
    const unsigned *ap = zt_wall_px[1];
    int aw = zt_wall_w[1], ah = zt_wall_h[1], H = dpy_h, y0 = H - ah, cy = 0;
    if (!ap || aw <= 0 || ah <= 0 || H <= 0)
        return;
    if (y0 < 0) {                       /* (a low screen: the art's bottom part) */
        cy = -y0;
        y0 = 0;
    }
    const unsigned *tp = zt_th.wallkind == 2 ? zt_wall_px[0] : 0;
    int tw = zt_wall_w[0], th = zt_wall_h[0];
    int W = !tp || (tw > 0 && aw % tw == 0) ? aw : dpy_w, rows = ah - cy;
    if (rows > ART_N * ART_ROWS)
        rows = ART_N * ART_ROWS;
    unsigned *o = malloc((u32)W * ART_ROWS * 4);
    if (!o) {
        dprintf(2, "zenith: the wallpaper's art (%d x %d): %s\n", W, rows, zwhy("no memory"));
        return;
    }
    /* (no divide a pixel: the art's and the tile's columns and the tile's row are counted along; an opaque art pixel
     * is copied, a clear one is the background, only the edges blend) */
    int ty = tp ? (y0 % th) : 0;
    for (int y = 0; y < rows; y++) {
        const unsigned *arow = ap + (u32)(cy + y) * (u32)aw, *trow = tp ? tp + (u32)ty * (u32)tw : 0;
        unsigned bgc = gcol ? gcol[y0 + y] & 0xFFFFFF : zt_th.col[ZC_DESKTOP] & 0xFFFFFF;
        unsigned *orow = o + (u32)(y % ART_ROWS) * (u32)W;
        for (int x = 0, ax = 0, tx = 0; x < W; x++) {
            unsigned bg = trow ? trow[tx] & 0xFFFFFF : bgc;     /* (a tile's premultiplied pixel: over black) */
            unsigned s = arow[ax], a = s >> 24;
            orow[x] = 0xFF000000u | (a == 255 ? s : a ? ((s & 0xFFFFFF) + scale3(bg, 255 - a)) & 0xFFFFFF : bg);
            if (++ax == aw)
                ax = 0;
            if (trow && ++tx == tw)
                tx = 0;
        }
        if (tp && ++ty == th)
            ty = 0;
        if (y % ART_ROWS == ART_ROWS - 1 || y == rows - 1) {    /* a strip done: to the server */
            int id = dpy_image_argb(W, y % ART_ROWS + 1, o);
            if (id <= 0) {              /* (said: a desktop without its art is otherwise silent) */
                dprintf(2, "zenith: the wallpaper's art (%d x %d, rows %d-%d): %s\n", W, rows, y / ART_ROWS * ART_ROWS,
                        y, zstrerror(id) ? zstrerror(id) : "refused");
                id = 0;
            }
            art_ids[y / ART_ROWS] = id;
        }
    }
    free(o);
    art_w = W;
    art_h = rows;
}
void desk_theme(void)
{
    struct zt_prefs np;
    zt_prefs_read(&np);
    if (np.wallkind != 2 || wp.wallkind != 2 || strcmp(np.wallpath, wp.wallpath) || np.wallfit != wp.wallfit ||
        !pic_w || pic_rows < pic_h)     /* (the same picture already shown: kept) */
        pic_free();
    int again = np.wallkind == 2 && !pic_w && !wl_run;
    wp = np;
    if (again)
        pic_start();
    /* (the pictures already made of this theme at this size, their source given back below: kept. A publish leaves
     * its source, so a changed theme never comes here; the session's start does, by the theme's own event) */
    static char made[24];
    static int made_w, made_h;
    if (wall_gone && !zt_wall_px[0] && !zt_wall_px[1] && (zt_th.wallkind == 2 || zt_th.wallart[0]) &&
        !strcmp(made, zt_th.name) && made_w == dpy_w && made_h == dpy_h)
        return;
    strcpy(made, zt_th.name);
    made_w = dpy_w;
    made_h = dpy_h;
    wall_free();
    if (zt_th.wallkind == 1) {
        int H = dpy_h > 1 ? dpy_h : 2;
        gcol = malloc((u32)H * 4);
        if (gcol) {
            for (int y = 0; y < H; y++)
                gcol[y] = grad_at(y, H);
            grad_id = dpy_image_argb(1, H, gcol);
            gh = H;
        }
        if (grad_id <= 0)
            grad_id = 0;
    } else if (zt_th.wallkind == 2 && zt_wall_px[0]) {
        tile_id = zt_tile_px(zt_wall_px[0], zt_wall_w[0], zt_wall_h[0], &tile_w, &tile_h);
        if (tile_id <= 0 || tile_w <= 0 || tile_h <= 0)
            tile_id = 0;
    }
    if (zt_th.wallart[0] && desk_art())
        art_make();
    free(gcol);                         /* (only the art's background) */
    gcol = 0;
    /* (audit 2026-12-24, desktop-14) the theme's tile as the publisher read it is in the server now: on a machine
     * short of memory its source is given back, and a new screen size publishes the theme again to have it
     * (desk_resized). Elsewhere the sources stay (Daylight's art: 344 KB of the 14 MB or more that were free):
     * publishing again took a 14 MHz 68020 so long that the menu's keys went to the window below (zsettings-test) */
    for (int k = 0; k < 2 && !desk_art(); k++) {
        if (zt_wall_px[k])
            wall_gone = 1;
        free(zt_wall_px[k]);
        zt_wall_px[k] = 0;
    }
}
static void desk_wall(int x, int y, int w, int h)     /* the wallpaper's part x, y, w, h */
{
    if (desk_id <= 0)
        return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > dpy_w ? dpy_w : x + w, y1 = y + h > dpy_h ? dpy_h : y + h;
    int ay = art_h ? dpy_h - art_h : dpy_h, by1 = y1 < ay ? y1 : ay;     /* (the art's rows: only the art) */
    if (x0 >= x1 || y0 >= y1)
        return;
    if (wp.wallkind == 1 || (wp.wallkind == 2 && pic_w && (wp.wallfit != 3 || pic_rows >= pic_h))) {
                                        /* D70 stage 12: the user's colour, and the picture's tiles over it (the
                                         * theme's wallpaper until a picture's first rows have come) */
        dpy_clip(desk_id, x0, y0, x1 - x0, y1 - y0);
        unsigned bgc = wp.wallkind == 1 ? wp.wallcol : zt_th.col[ZC_DESKTOP];
        int cover = wp.wallkind == 2 && pic_w && pic_rows >= pic_h && pic_x <= x0 && pic_y <= y0 &&
                    pic_x + pic_w >= x1 && pic_y + pic_h >= y1 && wp.wallfit != 3;
        if (!cover)
            zt_fill(desk_id, x0, y0, x1 - x0, y1 - y0, bgc);
        for (int t = 0; wp.wallkind == 2 && t < PTILES; t++) {
            if (ptile[t] <= 0)
                continue;
            int th = t * 64 + 64 > pic_h ? pic_h - t * 64 : 64;
            if (wp.wallfit == 3) {      /* tile: the picture repeated across the screen */
                for (int ty = t * 64; ty < y1; ty += pic_h)
                    for (int tx = 0; tx < x1; tx += pic_w)
                        if (ty + th > y0 && tx + pic_w > x0)
                            dpy_rimage(desk_id, ptile[t], 0, 0, pic_w, th, tx, ty, 255);
            } else
                dpy_rimage(desk_id, ptile[t], 0, 0, pic_w, th, pic_x, pic_y + t * 64, 255);
        }
        dpy_clip(desk_id, 0, 0, 0, 0);
        dpy_flush();
        return;
    }
    if (y0 < by1) {
        dpy_clip(desk_id, x0, y0, x1 - x0, by1 - y0);
        if (grad_id)
            dpy_nine(desk_id, grad_id, 0, 0, 0, 0, 0, 0, dpy_w, gh, 255);
        else if (tile_id && (u32)((x1 - x0) / tile_w + 2) * (u32)((by1 - y0) / tile_h + 2) > 4096)
            zt_fill(desk_id, x0, y0, x1 - x0, by1 - y0, zt_th.col[ZC_DESKTOP]);   /* (a tiny tile: too many orders) */
        else if (tile_id)
            for (int ty = y0 / tile_h * tile_h; ty < by1; ty += tile_h)
                for (int tx = x0 / tile_w * tile_w; tx < x1; tx += tile_w)
                    dpy_rimage(desk_id, tile_id, 0, 0, tile_w, tile_h, tx, ty, 255);
        else
            zt_fill(desk_id, x0, y0, x1 - x0, by1 - y0, zt_th.col[ZC_DESKTOP]);
    }
    if (art_h && y1 > ay) {             /* the art: the server copies it (opaque), repeated across, strip by strip */
        int ty = y0 > ay ? y0 : ay;
        dpy_clip(desk_id, x0, ty, x1 - x0, y1 - ty);
        for (int k = (ty - ay) / ART_ROWS; k < ART_N && ay + k * ART_ROWS < y1; k++) {
            int sh = art_h - k * ART_ROWS < ART_ROWS ? art_h - k * ART_ROWS : ART_ROWS;
            if (art_ids[k] > 0 && sh > 0)
                for (int ax = x0 / art_w * art_w; ax < x1; ax += art_w)
                    dpy_rimage(desk_id, art_ids[k], 0, 0, art_w, sh, ax, ay + k * ART_ROWS, 255);
        }
    }
    dpy_clip(desk_id, 0, 0, 0, 0);
    dpy_flush();
}
/* ---- D122 (docs/d122-workbench-themes.md 3.2): iconified windows' icons, in columns from the desktop's top right
 * corner downwards (where AmigaOS puts AppIcons), in the order they were iconified; this workspace's only ---- */
static int icell_w(void) { int w = 18 * zt_th.unit; return w < 64 ? 64 : w; }
static int icell_h(void) { return zt_iconpx(32) + zt_font[ZF_SMALL].height + 3 * zt_th.unit; }
static int icon_cols;                   /* the columns drawn last (the area drawn again when they change) */
#define NIC NZW
static int icons_list(struct zw **o)     /* this workspace's iconified windows in their order -> how many */
{
    int n = 0;
    for (int i = 0; i < NZW; i++)
        if (zws[i].id && zws[i].icon && zws[i].ws == cur_ws) {
            int k = n++;
            while (k > 0 && o[k - 1]->icon > zws[i].icon) {
                o[k] = o[k - 1];
                k--;
            }
            o[k] = &zws[i];
        }
    return n;
}
static void icon_rect(int k, int *x, int *y)    /* icon k's cell */
{
    int ch = icell_h(), per = (area_y1 - area_y0 - 2 * zt_th.unit) / ch;
    if (per < 1) per = 1;
    *x = dpy_w - (k / per + 1) * icell_w() - zt_th.unit;
    *y = area_y0 + 2 * zt_th.unit + k % per * ch;
}
static void icons_draw(int x0, int y0, int x1, int y1)
{
    struct zw *o[NIC];
    int n = icons_list(o), cw = icell_w(), ch = icell_h(), ip = zt_iconpx(32);
    for (int k = 0; k < n; k++) {
        int x, y;
        icon_rect(k, &x, &y);
        if (x >= x1 || x + cw <= x0 || y >= y1 || y + ch <= y0)
            continue;
        dpy_clip(desk_id, x0, y0, x1 - x0, y1 - y0);
        int id = zt_icon(o[k]->iname, 32);
        if (!id) id = zt_icon("program", 32);
        zt_icon_draw(desk_id, id, 32, x + (cw - ip) / 2, y + zt_th.unit);
        const char *t = o[k]->title[0] ? o[k]->title : "?";
        int len = (int)strlen(t), room = cw - 2 * zt_th.unit;
        while (len > 0 && zt_textw(ZF_SMALL, t, len) > room) {
            len--;
            while (len > 0 && ((u8)t[len] & 0xC0) == 0x80) len--;
        }
        int tw = zt_textw(ZF_SMALL, t, len), tx = x + (cw - tw) / 2, ty = y + zt_th.unit + ip + zt_th.unit;
        zt_fill(desk_id, tx - 1, ty, tw + 2, zt_font[ZF_SMALL].height, zt_th.col[ZC_WINDOW]);  /* (readable on every
                                         * wallpaper: the label on the window's colour, as a Workbench label) */
        zt_text(desk_id, ZF_SMALL, tx, ty, zt_th.col[ZC_TEXT], (int)zt_th.col[ZC_WINDOW], t, len);
    }
    dpy_clip(desk_id, 0, 0, 0, 0);
    dpy_flush();
}
void desk_draw(int x, int y, int w, int h)     /* the part x, y, w, h (an expose) */
{
    desk_wall(x, y, w, h);
    if (desk_id > 0 && icon_cols)
        icons_draw(x < 0 ? 0 : x, y < 0 ? 0 : y, x + w, y + h);
}
void desk_icons(void)
{
    struct zw *o[NIC];
    int n = icons_list(o), per = (area_y1 - area_y0 - 2 * zt_th.unit) / icell_h();
    if (per < 1) per = 1;
    int cols = (n + per - 1) / per, c = cols > icon_cols ? cols : icon_cols;
    icon_cols = cols;
    if (c && desk_id > 0) {
        int x = dpy_w - c * icell_w() - zt_th.unit;
        desk_wall(x, area_y0, dpy_w - x, area_y1 - area_y0);
        if (cols)
            icons_draw(x, area_y0, dpy_w, area_y1);
    }
    if (verbose)
        for (int k = 0; k < n; k++) {   /* (the tests: where each icon is) */
            int x, y;
            icon_rect(k, &x, &y);
            dprintf(1, "zenith: icon %d \"%s\" at %d %d %d %d\n", o[k]->id, o[k]->iname, x, y, icell_w(), icell_h());
        }
}
int desk_icon_at(int x, int y)
{
    struct zw *o[NIC];
    int n = icons_list(o);
    for (int k = 0; k < n; k++) {
        int ix, iy;
        icon_rect(k, &ix, &iy);
        if (x >= ix && x < ix + icell_w() && y >= iy && y < iy + icell_h())
            return o[k]->id;
    }
    return 0;
}
void desk_open(void)
{
    desk_theme();
    desk_id = dpy_window(WK_DESKTOP, "desktop", 0, 0, dpy_w, dpy_h, WF_DROP);
    if (desk_id < 0) {
        dprintf(2, "zenith: the desktop's window: %s\n", zstrerror(desk_id) ? zstrerror(desk_id) : "refused");
        desk_id = 0;
    }
}
/* D70 stage 9: files dragged onto the desktop are opened, each with its program (zenith-files -o: one copy of the
 * rule that says which program; there are no icons on the desktop to drop among yet) */
void desk_drop(int handle)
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
    buf[n] = 0;
    char *av[18];
    int k = 0;
    av[k++] = "/bin/zenith-files";
    av[k++] = "-o";
    for (char *l = buf, *nl; *l && k < 17; l = nl + 1) {
        if (!(nl = strchr(l, '\n')))
            break;
        *nl = 0;
        int il = (int)strlen(l);
        if (l[0] == '/' && !(il > 5 && !strcmp(l + il - 5, ".info")))     /* (an Amiga icon goes with its file) */
            av[k++] = l;
    }
    av[k] = 0;
    if (k != 3) {                       /* (one file opens; several let go on the desktop are a cancel, not 15 programs) */
        if (verbose)
            dprintf(1, "zenith: dropped %d on the desktop: not opened (one at a time)\n", k - 2);
        return;
    }
    {
        int pid = sys_spawn(av[0], av, 0);
        if (verbose)
            dprintf(1, "zenith: dropped %d on the desktop: opened (%d)\n", k - 2, pid);
    }
}
