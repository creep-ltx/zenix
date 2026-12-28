/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-files: the pictures of the entries on view, looked for one a pass of the loop (the window answers meanwhile):
 * an Amiga NAME.info's picture (read here: small), a picture's thumbnail (JPEG, PNG, BMP, IFF ILBM, GIF: made by the
 * picture's decoder program, /lib/img/NAME through display/lib/imgload.c, already reduced to the thumbnail's size (a
 * JPEG decoded at 1/8), its stream read a piece a pass so a big picture never stops the window; kept in
 * ~/.cache/zenith/thumbs/, named by the file's path, size and time). At most PICMAX pictures held: the server's image
 * table is shared by every program. Amiga icons: the colour picture of 3.5 and later when there is one (amicon.c), else the
 * planes, are read from the RKRM's DiskObject layout with the NDK's numbers (as
 * ZINE's icon.library, user/zine/libs/icon.c). */
#include "zfiles.h"
#include "../imgload.h"
#include "amicon.h"

#define PICMAX 32
extern int vis_first, vis_count;        /* the entries on view (main.c), indexes into L.vis */
static int held;                        /* pictures held now */
static int th_on, th_ent = -1;          /* a decoder at work, and for which entry */
static char th_out[ZPATH_MAX];
static struct imgload TL;
static u8 *th_px;                       /* its thumbnail: "ZTH1", w, h, then the pixels (64 x 64 at most) */

static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* ---- Amiga icons ---- */
#define DO_SIZEOF 78                    /* struct DiskObject */
#define DO_RENDER (4 + 18)              /* its Gadget's GadgetRender */
#define DO_DRAWER 66                    /* do_DrawerData */
#define DD_FILE 56                      /* the DrawerData in the file */
/* the colours of Workbench's first eight pens (2.0's four, then MagicWB's usual four), pen 0 see-through */
static const u32 wbpal[8] = { 0, 0xFF000000, 0xFFFFFFFF, 0xFF3B67A2, 0xFF7B7B7B, 0xFFAFAFAF, 0xFFAA907C, 0xFFFFA997 };
int info_image(const char *path, int *ow, int *oh)
{
    u32 n;
    u8 *f = (u8 *)zslurp(path, 64u << 10, &n);
    if (!f)
        return -zerrno;
    int r = -EINVAL;
    u32 o = DO_SIZEOF, bw = (u32)zt_iconpx(32) * 3 / 2, bh = (u32)zt_iconpx(32), cw, ch;
    u32 *cp = n >= DO_SIZEOF && be16(f) == 0xE310 ? amicon(f, n, &cw, &ch, malloc, free) : 0;
    if (cp) {                           /* its colour picture, made for square pixels: fitted in the same box */
        u32 tw = cw, th = ch;
        if (tw > bw) { th = th * bw / tw; tw = bw; }
        if (th > bh) { tw = tw * bh / th; th = bh; }
        if (!tw) tw = 1;
        if (!th) th = 1;
        u32 *px = malloc(tw * th * 4);
        r = -ENOMEM;
        if (px) {
            amicon_fit(cp, cw, ch, px, tw, th);
            r = dpy_image_argb((int)tw, (int)th, px);
            *ow = (int)tw, *oh = (int)th;
        }
        free(px);
        free(cp);
        goto out;
    }
    if (n < DO_SIZEOF + 20 || be16(f) != 0xE310 || be16(f + 2) != 1 || !be32(f + DO_RENDER))
        goto out;
    if (be32(f + DO_DRAWER))
        o += DD_FILE;
    if (n - o < 20 || o > n)
        goto out;
    u32 w = be16(f + o + 4), h = be16(f + o + 6), d = be16(f + o + 8), pick = f[o + 14], onoff = f[o + 15];
    u32 bpr = (w + 15) / 16 * 2, have = 0;
    for (u32 k = 0; k < 8; k++)
        have += k < d && (pick >> k & 1);
    if (!w || !h || w > 256 || h > 128 || !d || d > 8 || (unsigned long long)bpr * h * have > n - o - 20)
        goto out;
    /* tall pixels (a hires screen's) on a square-pixel card: each row twice; then fitted in a box of 48 x 32 x the
     * scale */
    u32 H2 = 2 * h, tw = w, th = H2;
    if (tw > bw) { th = th * bw / tw; tw = bw; }
    if (th > bh) { tw = tw * bh / th; th = bh; }
    if (!tw) tw = 1;
    if (!th) th = 1;
    u32 *px = malloc(tw * th * 4);
    if (!px) {
        r = -ENOMEM;
        goto out;
    }
    const u8 *pl = f + o + 20;
    for (u32 y = 0; y < th; y++) {
        u32 sy = y * H2 / th / 2;
        for (u32 x = 0; x < tw; x++) {
            u32 sx = x * w / tw, pen = 0, plane = 0;
            for (u32 k = 0; k < d && k < 8; k++)
                if (pick >> k & 1)
                    pen |= (u32)(pl[(plane++ * h + sy) * bpr + sx / 8] >> (7 - sx % 8) & 1) << k;
                else
                    pen |= (onoff >> k & 1) << k;
            px[y * tw + x] = pen < 8 ? wbpal[pen] : 0xFF000000u | (pen * 0x10101u);
        }
    }
    r = dpy_image_argb((int)tw, (int)th, px);
    free(px);
    *ow = (int)tw;
    *oh = (int)th;
out:
    free(f);
    return r;
}

/* ---- thumbnails ---- */
static void th_head(struct imgload *l)
{
    free(th_px);
    th_px = l->w <= 64 && l->h <= 64 ? malloc(8 + (u32)l->w * (u32)l->h * 4) : 0;
    if (th_px) {
        memcpy(th_px, "ZTH1", 4);
        th_px[4] = (u8)(l->w >> 8), th_px[5] = (u8)l->w, th_px[6] = (u8)(l->h >> 8), th_px[7] = (u8)l->h;
    }
}
static void th_row(struct imgload *l, int y, const u8 *argb)
{
    if (th_px && y < l->h)
        memcpy(th_px + 8 + (u32)y * (u32)l->w * 4, argb, (u32)l->w * 4);
}
/* the thumbnail made: written to the cache (beside, then renamed) -> 0 */
static int th_write(const char *out)
{
    u32 len = 8 + (u32)TL.w * (u32)TL.h * 4;
    char tmp[ZPATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.new", out);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_TRUNC);
    int w = fd < 0 ? -1 : sys_write(fd, th_px, len);
    if (fd >= 0)
        sys_close(fd);
    if (w != (int)len || sys_rename(tmp, out) < 0) {
        sys_unlink(tmp);
        return -1;
    }
    return 0;
}
/* the cache's name for entry i: its path, size and time folded */
static int thumb_path(int i, char *out, int cap)
{
    const char *h = getenv("HOME");
    char *p = ent_path(i);
    if (!h || !p || strlen(h) > 120) {
        free(p);
        return -1;
    }
    u32 a = 2166136261u, b = 5381;
    for (const u8 *s = (const u8 *)p; *s; s++) {
        a = (a ^ *s) * 16777619u;
        b = b * 33 + *s;
    }
    free(p);
    snprintf(out, (u32)cap, "%s/.cache/zenith/thumbs/%08x%08x-%x-%x%s", h, a, b, L.e[i].size, L.e[i].mtime,
             zt_th.x2 ? "-2x" : "");
    return 0;
}
static int thumb_load(int i, const char *path)
{
    u32 n;
    u8 *f = (u8 *)zslurp(path, 64u << 10, &n);
    if (!f)
        return -1;
    int w = n >= 8 ? f[4] << 8 | f[5] : 0, h = n >= 8 ? f[6] << 8 | f[7] : 0, id = -1;
    if (n >= 8 && !memcmp(f, "ZTH1", 4) && w > 0 && h > 0 && w <= 64 && h <= 64 && n == 8 + (u32)w * (u32)h * 4)
        id = dpy_image_argb(w, h, (const unsigned *)(f + 8));
    free(f);
    if (id > 0) {
        L.e[i].img = (u16)id;
        L.e[i].iw = (u8)w;
        L.e[i].ih = (u8)h;
        held++;
    }
    return id;
}
static void drop_far(void)              /* over the limit: the pictures of entries far from the view go */
{
    for (int i = 0; i < L.n && held >= PICMAX; i++) {
        if (!L.e[i].img)
            continue;
        int on = 0;
        for (int k = vis_first; k < vis_first + vis_count && k < L.nvis && !on; k++)
            on = L.vis[k] == i;
        if (!on) {
            dpy_image_free(L.e[i].img);
            L.e[i].img = 0;
            L.e[i].fl &= (u8)~F_TRIED;
            held--;
        }
    }
}
int pics_busy(void) { return th_on; }
int pics_fd(void) { return th_on ? TL.fd : -1; }
void pics_forget(void)
{
    for (int i = 0; i < L.n; i++)
        if (L.e[i].img)
            dpy_image_free(L.e[i].img);
    held = 0;
    if (th_on)
        imgl_stop(&TL);
    th_on = 0;
    th_ent = -1;
    free(th_px);
    th_px = 0;
}
void pics_step(void)
{
    if (!zt_rgb || L.z)
        return;
    if (th_on) {                        /* the decoder's stream, as much as has come */
        int st = imgl_step(&TL);
        if (!st)
            return;
        th_on = 0;
        imgl_stop(&TL);
        if (th_ent >= 0 && th_ent < L.n && st > 0 && th_px && th_write(th_out) == 0) {
            drop_far();
            if (thumb_load(th_ent, th_out) > 0)
                redraw();
        } else if (verbose)
            dprintf(1, "zenith-files: no thumbnail of %s: %s\n", th_ent >= 0 && th_ent < L.n ? NM(&L, th_ent) : "?",
                    TL.why[0] ? TL.why : "cannot be made");
        free(th_px);
        th_px = 0;
        th_ent = -1;
    }
    if (held >= PICMAX)
        drop_far();
    for (int k = vis_first; k < vis_first + vis_count && k < L.nvis; k++) {
        int i = L.vis[k];
        struct ent *e = &L.e[i];
        if (e->fl & F_TRIED || held >= PICMAX)
            continue;
        e->fl |= F_TRIED;
        if (e->fl & F_INFO) {           /* an Amiga icon */
            char *p = ent_path(i), *q = p ? malloc(strlen(p) + 6) : 0;
            int w, h, id = -1;
            if (q) {
                strcpy(q, p);
                strcat(q, ".info");
                id = info_image(q, &w, &h);
            }
            free(p);
            free(q);
            if (id > 0) {
                e->img = (u16)id;
                e->iw = (u8)w;
                e->ih = (u8)h;
                held++;
                redraw();
            }
            return;
        }
        if ((e->kind == K_PNG || e->kind == K_PICTURE) && e->size && e->size <= (24u << 20)) {
            char tp[ZPATH_MAX];
            if (thumb_path(i, tp, sizeof tp) < 0)
                continue;
            if (thumb_load(i, tp) > 0) {
                redraw();
                return;
            }
            char d[ZPATH_MAX];          /* the cache's folders, then the helper */
            snprintf(d, sizeof d, "%s/.cache", getenv("HOME"));
            sys_mkdir(d);
            strcat(d, "/zenith");
            sys_mkdir(d);
            strcat(d, "/thumbs");
            sys_mkdir(d);
            char *src = ent_path(i);
            int S = zt_iconpx(32);
            TL.head = th_head;
            TL.row = th_row;
            th_on = src && imgl_start(&TL, src, IMGL_FIT, S, S, 0, 0, 0, 0) == 0;
            free(src);
            if (th_on) {
                th_ent = i;
                snprintf(th_out, sizeof th_out, "%s", tp);
                if (verbose)
                    dprintf(1, "zenith-files: thumbnail %s\n", NM(&L, i));
            }
            return;
        }
    }
}
