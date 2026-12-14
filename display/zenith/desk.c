// SPDX-License-Identifier: GPL-2.0-only
/* zenith's desktop (DESIGN D70 section 10; docs/d70-zenith.md 22, 24): a WK_DESKTOP window with the theme's wallpaper.
 * A gradient (2-4 colours, evenly from the top to the bottom) is a picture one pixel wide and the screen's height,
 * made once a theme and stretched across by the server (one order an expose: each row is one fill there); a tile is
 * the theme's picture repeated; else the desktop colour. The theme's art (wallpaper-art) is put over the bottom of
 * that once here, at the theme's change, and uploaded opaque: the server only copies it, repeated across. */
#include "zenith.h"

static int grad_id, tile_id, tile_w, tile_h, gh, art_id, art_w, art_h;
static unsigned *gcol;                  /* the gradient's rows (the art's background) */

static void wall_free(void)
{
    if (grad_id > 0)
        dpy_image_free(grad_id);
    if (tile_id > 0)
        dpy_image_free(tile_id);
    if (art_id > 0)
        dpy_image_free(art_id);
    grad_id = tile_id = art_id = 0;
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
    unsigned *o = malloc((u32)W * (u32)rows * 4);
    if (!o)
        return;
    /* (no divide a pixel: the art's and the tile's columns and the tile's row are counted along; an opaque art pixel
     * is copied, a clear one is the background, only the edges blend) */
    int ty = tp ? (y0 % th) : 0;
    for (int y = 0; y < rows; y++) {
        const unsigned *arow = ap + (u32)(cy + y) * (u32)aw, *trow = tp ? tp + (u32)ty * (u32)tw : 0;
        unsigned bgc = gcol ? gcol[y0 + y] & 0xFFFFFF : zt_th.col[ZC_DESKTOP] & 0xFFFFFF;
        unsigned *orow = o + (u32)y * (u32)W;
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
    }
    art_id = dpy_image_argb(W, rows, o);
    free(o);
    if (art_id <= 0)
        art_id = 0;
    art_w = W;
    art_h = rows;
}
void desk_theme(void)
{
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
    if (zt_th.wallart[0])
        art_make();
    free(gcol);                         /* (only the art's background) */
    gcol = 0;
}
void desk_draw(int x, int y, int w, int h)     /* the part x, y, w, h (an expose) */
{
    if (desk_id <= 0)
        return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > dpy_w ? dpy_w : x + w, y1 = y + h > dpy_h ? dpy_h : y + h;
    int ay = art_id ? dpy_h - art_h : dpy_h, by1 = y1 < ay ? y1 : ay;     /* (the art's rows: only the art) */
    if (x0 >= x1 || y0 >= y1)
        return;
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
    if (art_id && y1 > ay) {            /* the art: the server copies it (opaque), repeated across */
        int ty = y0 > ay ? y0 : ay;
        dpy_clip(desk_id, x0, ty, x1 - x0, y1 - ty);
        for (int ax = x0 / art_w * art_w; ax < x1; ax += art_w)
            dpy_rimage(desk_id, art_id, 0, 0, art_w, art_h, ax, ay, 255);
    }
    dpy_clip(desk_id, 0, 0, 0, 0);
    dpy_flush();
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
