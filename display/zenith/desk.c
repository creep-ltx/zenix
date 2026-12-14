// SPDX-License-Identifier: GPL-2.0-only
/* zenith's desktop (DESIGN D70 section 10): a WK_DESKTOP window with the theme's wallpaper. A gradient is a picture one
 * pixel wide and the screen's height, made once a theme and stretched across by the server (one order an expose: each
 * row is one fill there); a tile is the theme's picture repeated; else the desktop colour. */
#include "zenith.h"

static int grad_id, tile_id, tile_w, tile_h, gh;

static void wall_free(void)
{
    if (grad_id > 0)
        dpy_image_free(grad_id);
    if (tile_id > 0)
        dpy_image_free(tile_id);
    grad_id = tile_id = 0;
}
void desk_theme(void)
{
    wall_free();
    if (zt_th.wallkind == 1) {          /* each gun from the top's to the bottom's, rounded */
        int H = dpy_h > 1 ? dpy_h : 2;
        unsigned *g = malloc((u32)H * 4), a = zt_th.wall[0], b = zt_th.wall[1];
        if (g) {
            for (int y = 0; y < H; y++) {
                unsigned c = 0xFF000000u;
                for (int k = 0; k < 24; k += 8) {
                    int ca = (int)(a >> k & 255), cb = (int)(b >> k & 255);
                    c |= (unsigned)((ca * (H - 1 - y) + cb * y + (H - 1) / 2) / (H - 1)) << k;
                }
                g[y] = c;
            }
            grad_id = dpy_image_argb(1, H, g);
            gh = H;
            free(g);
        }
        if (grad_id <= 0)
            grad_id = 0;
    } else if (zt_th.wallkind == 2) {
        char path[180];
        snprintf(path, sizeof path, "%s/%s", zt_th.dir, zt_th.walltile);
        tile_id = zt_tile_upload(path, &tile_w, &tile_h);
        if (tile_id <= 0 || tile_w <= 0 || tile_h <= 0)
            tile_id = 0;
    }
}
void desk_draw(int x0, int y0, int w, int h)   /* the part x0, y0, w, h (an expose) */
{
    if (desk_id <= 0)
        return;
    int x1 = x0 + w, y1 = y0 + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > dpy_w) x1 = dpy_w;
    if (y1 > dpy_h) y1 = dpy_h;
    if (x0 >= x1 || y0 >= y1)
        return;
    dpy_clip(desk_id, x0, y0, x1 - x0, y1 - y0);
    if (grad_id)
        dpy_nine(desk_id, grad_id, 0, 0, 0, 0, 0, 0, dpy_w, gh, 255);
    else if (tile_id && (u32)((x1 - x0) / tile_w + 2) * (u32)((y1 - y0) / tile_h + 2) > 4096)
        zt_fill(desk_id, x0, y0, x1 - x0, y1 - y0, zt_th.col[ZC_DESKTOP]);   /* (a tiny tile: too many orders) */
    else if (tile_id)
        for (int y = y0 / tile_h * tile_h; y < y1; y += tile_h)
            for (int x = x0 / tile_w * tile_w; x < x1; x += tile_w)
                dpy_rimage(desk_id, tile_id, 0, 0, tile_w, tile_h, x, y, 255);
    else
        zt_fill(desk_id, x0, y0, x1 - x0, y1 - y0, zt_th.col[ZC_DESKTOP]);
    dpy_clip(desk_id, 0, 0, 0, 0);
    dpy_flush();
}
void desk_open(void)
{
    desk_theme();
    desk_id = dpy_window(WK_DESKTOP, "desktop", 0, 0, dpy_w, dpy_h, 0);
    if (desk_id < 0) {
        dprintf(2, "zenith: the desktop's window: %s\n", zstrerror(desk_id) ? zstrerror(desk_id) : "refused");
        desk_id = 0;
    }
}
