/* SPDX-License-Identifier: GPL-2.0-only */
/* gfxcard: a graphics card's driver into the kernel, and what the card shows (DESIGN D65, docs/d65-native-rtg.md 11,
 * docs/man/gfxcard.txt).
 *   gfxcard          (root; init runs it at boot when the kernel's CARD_PROBE finds a board a driver may serve) the
 *                    first /lib/card/NAME.card whose CRC is right and that the kernel takes, then /etc/screen's
 *                    console-card line: the consoles on the card (auto, a size) or left on the chipset (off), with
 *                    its console-cell line (D66: the text's cell, auto the driver's choice)
 * What the card can show is screenprefs --list's (the modes) and stty's (the consoles' size).
 * The driver is kernel code: the kernel checks the file again, on its own copy, and loads it only until init closes
 * the door (CARD_CLOSE). Cold: -Os, on the disk only. */
#include "libz.h"
#include "../kernel/cardproto.h"
#include "../display/screenfile.h"
typedef unsigned char u8;
typedef unsigned short u16;

static const char USAGE[] = "usage: gfxcard\n";
#define CARD_DIR "/lib/card"
#define CARD_MAX (64u << 10)

static int card(u32 req, struct ucard *u) { return sys3(89, CON_CARD, (u32)u, req); }

static u32 crc32(const u8 *p, u32 n)
{
    u32 c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
    }
    return ~c;
}
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* one driver file: its CRC, then the kernel -> 0 loaded, 1 not this machine's card, -1 refused (said) */
static int try_load(const char *path)
{
    u32 len;
    u8 *f = (u8 *)zslurp(path, CARD_MAX, &len);
    if (!f) {
        dprintf(2, "gfxcard: %s: %s\n", path, zwhy("cannot be read"));
        return -1;
    }
    int r = -1;
    if (len < 96 || be32(f + 32) != 0x5A435244u) {
        dprintf(2, "gfxcard: %s: %s\n", path, "not a card driver");
        goto out;
    }
    u32 want = be32(f + 40);
    f[40] = f[41] = f[42] = f[43] = 0;
    if (crc32(f, len) != want) {
        dprintf(2, "gfxcard: %s: %s\n", path, "damaged (its checksum is wrong)");
        goto out;
    }
    f[40] = (u8)(want >> 24), f[41] = (u8)(want >> 16), f[42] = (u8)(want >> 8), f[43] = (u8)want;
    struct ucard u;
    memset(&u, 0, sizeof u);
    u.size = sizeof u;
    u.data = (u32)f;
    u.len = len;
    int k = card(CARD_LOAD, &u);
    if (k == 0)
        r = 0;
    else if (k == -ENODEV)
        r = 1;
    else if (k == -EEXIST)
        r = 0;
    else
        dprintf(2, "gfxcard: %s: %s\n", path, zstrerror(k) ? zstrerror(k) : "refused");
out:
    free(f);
    return r;
}

static int load(void)
{
    struct zdir *d = zdir_open(CARD_DIR);
    if (!d) {
        dprintf(2, "gfxcard: %s: %s\n", CARD_DIR, zwhy("cannot be read"));
        return 1;
    }
    char path[64];
    int done = 0;
    for (const struct udirx *e; !done && (e = zdir_next(d));) {
        u32 l = strlen(e->name);
        if (l < 6 || l > 40 || strcmp(e->name + l - 5, ".card"))
            continue;
        strcpy(path, CARD_DIR "/");
        strcat(path, e->name);
        done = try_load(path) == 0;
    }
    zdir_close(d);
    if (!done)
        dprintf(1, "gfxcard: no driver in %s takes this machine's boards: the consoles stay on the chipset\n", CARD_DIR);
    return done ? 0 : 1;
}

static void say(const struct ucard *u)
{
    dprintf(1, "gfxcard: %s, %u KB", u->name, u->vram >> 10);
    if (u->flags & UCARDF_CON)
        dprintf(1, ": the consoles at %ux%u, %ux%u, %ux%u cells\n", u->w, u->h, u->cols, u->rows, u->cellw, u->cellh);
    else
        dprintf(1, ": the consoles on the chipset\n");
}

static int boot(void)
{
    if (sys_getuid() != 0) {
        dprintf(2, "gfxcard: loading a driver: %s\n", "permission denied");
        return 1;
    }
    struct ucard u;
    memset(&u, 0, sizeof u);
    u.size = sizeof u;
    if (card(CARD_INFO, &u) < 0 && load())
        return 1;
    struct dpyscreen s;
    dpy_screenfile(SCREEN_SYS, &s, "gfxcard");
    if (s.cc >= 0) {
        memset(&u, 0, sizeof u);
        u.size = sizeof u;
        u.w = (u16)(s.cc ? s.ccw : 0);
        u.h = (u16)(s.cc ? s.cch : 0);
        u.cellw = (u8)s.ccell;          /* D66: console-cell (0 x 0: the driver's auto) */
        u.cellh = (u8)(s.ccell >> 8);
        int r = card(CARD_CON, &u);
        if (r < 0)
            dprintf(2, "gfxcard: the consoles on the card%s: %s\n", s.cc ? " at the size in /etc/screen" : "",
                    zstrerror(r) ? zstrerror(r) : "refused");
    }
    memset(&u, 0, sizeof u);
    u.size = sizeof u;
    if (card(CARD_INFO, &u) == 0)
        say(&u);
    return 0;
}

int main(int argc, char **argv)
{
    znoargs(argc, argv, USAGE);
    return boot();
}
