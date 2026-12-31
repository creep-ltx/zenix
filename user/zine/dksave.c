/* SPDX-License-Identifier: GPL-2.0-only */
/* What a program wrote on the disks of its set, from the records the blob left in the volume's block (zvol.h struct zv_save),
 * put into the set's folders (docs/d138-adf.md 8.6). The records come from memory a program had in its reach: every number
 * and name is checked, folders on the way must be real ones, a file is written beside the old one and then renamed. The
 * caller has given up root. Built into zine, and on the PC for its test (tools/adf-host-test.py). */
#ifdef DKHOST
#include "../../tools/host/dkhost.h"
#else
#include "libz.h"
typedef unsigned char u8;
#endif
#include "zvol.h"
#include "disks.h"

/* the name inside dir that is n without regard to case (AmigaDOS's), as it is there, else n itself; in UTF-8. dir's own text
 * is o's start, l bytes; the name is added to it */
static int add_name(char *o, u32 max, const char *n8)
{
    char **nm, a[108], b[108];
    u32 l = strlen(o);
    const char *use = n8;
    int k = dir_list(o, &nm);
    if (k < 0)
        return 0;
    if (zv_latin1(n8, a, sizeof a))
        for (int i = 0; i < k; i++) {
            if (!strcmp(nm[i], n8)) {
                use = n8;
                break;
            }
            if (use == n8 && zv_latin1(nm[i], b, sizeof b) && zv_same(b, strlen(b), a))
                use = nm[i];
        }
    int ok = l + 1 + strlen(use) < max;
    if (ok) {
        o[l] = '/';
        strcpy(o + l + 1, use);
    }
    dir_free(nm, k);
    return ok;
}

/* the path p (n bytes, Latin-1) of disk d inside set into o: 1, or 0 when it is no path of ours or a folder is missing */
static int find(const char *set, u32 d, const u8 *p, u32 n, char *o, u32 max)
{
    struct ustat st;
    u32 depth = 0;
    if ((u32)snprintf(o, max, "%s/%u", set, d + 1) >= max || !n || n > 200)
        return 0;
    for (u32 i = 0; i < n;) {
        char n8[220];
        u32 k = 0;
        if (++depth > DK_DEPTH + 1 || sys_lstat(o, &st) || (st.mode & S_IFMT) != S_IFDIR)
            return 0;
        for (; i < n && p[i] != '/'; i++) {
            u8 c = p[i];
            if (c < 32 || (c >= 127 && c < 160) || c == ':' || k + 3 > sizeof n8)
                return 0;
            if (c < 128)
                n8[k++] = (char)c;
            else
                n8[k++] = (char)(0xC0 | c >> 6), n8[k++] = (char)(0x80 | (c & 0x3F));
        }
        n8[k] = 0;
        if (!k || k > 107 * 2 || !strcmp(n8, ".") || !strcmp(n8, "..") || (i < n && ++i == n))
            return 0;                   /* (an empty name: "a//b", or a '/' at the end) */
        if (!add_name(o, max, n8))
            return 0;
    }
    return 1;
}

static int write_file(const char *o, const u8 *data, u32 size)
{
    struct ustat st;
    static char t[1100];
    int have = !sys_lstat(o, &st), r;
    if (have && (st.mode & S_IFMT) != S_IFREG)
        return 0;
    if ((u32)snprintf(t, sizeof t, "%s", o) >= sizeof t - 16)
        return 0;
    char *b = strrchr(t, '/') + 1;
    strcpy(b, ".zine-saved");
    sys_unlink(t);
    int fd = sys_open(t, O_WRONLY | O_CREAT | O_EXCL);
    if (fd < 0)
        return 0;
    u32 at = 0;
    while (at < size && (r = sys_write(fd, data + at, size - at)) > 0)
        at += (u32)r;
    sys_close(fd);
    if (at == size) {
        sys_chmod(t, have ? st.mode & 0777 : 0644);
        if (sys_rename(t, o) >= 0)
            return 1;
    }
    sys_unlink(t);
    return 0;
}

int dk_keep(const char *set, const struct dk_set *s, const void *vol, u32 size, const struct zv_img *img)
{
    const struct zv_hdr *h = vol;
    const u8 *v = vol;
    static char o[1024], o8[430];
    int kept = 0, bad = 0, shown = 0;
    /* deleted files first, then folders, then files (one may stand where another of these was) */
    for (int pass = ZVS_GONE; pass; pass = pass == ZVS_GONE ? ZVS_DIR : pass == ZVS_DIR ? ZVS_FILE : 0) {
        u32 at = (sizeof *h + 3) & ~3u;
        for (u32 i = 0; i < h->nsave; i++) {
            struct zv_save r;
            if (at > size || size - at < sizeof r)
                return dprintf(2, "zine: what the program wrote cannot be read back: not kept\n"), -1;
            memcpy(&r, v + at, sizeof r);
            u32 room = size - at - sizeof r;
            if (r.nlen > room || r.size > room - r.nlen || r.kind < ZVS_FILE || r.kind > ZVS_DIR)
                return dprintf(2, "zine: what the program wrote cannot be read back: not kept\n"), -1;
            const u8 *n = v + at + sizeof r, *data = n + r.nlen;
            at += (sizeof r + r.nlen + r.size + 3) & ~3u;
            if (r.kind != pass)
                continue;
            struct ustat st;
            int ok = r.disk < (u32)s->n && find(set, r.disk, n, r.nlen, o, sizeof o - 16);
            if (ok && pass == ZVS_GONE)
                ok = sys_lstat(o, &st) || ((st.mode & S_IFMT) == S_IFREG && sys_unlink(o) >= 0);
            else if (ok && pass == ZVS_DIR)
                ok = sys_lstat(o, &st) ? sys_mkdir(o) >= 0 : (st.mode & S_IFMT) == S_IFDIR;
            else if (ok)
                ok = write_file(o, data, r.size);
            if (ok) {
                kept++;
                if (shown++ < 5)
                    dprintf(1, "%s%s%s", shown == 1 ? "ZINE: kept on the set's disks: " : ", ", o + strlen(set) + 1,
                            pass == ZVS_GONE ? " (deleted)" : "");
                continue;
            }
            bad++;
            u32 k = 0;                  /* (its name, shown safely) */
            for (u32 j = 0; j < r.nlen && k + 1 < sizeof o8; j++)
                o8[k++] = n[j] >= 32 && n[j] < 127 ? (char)n[j] : '?';
            o8[k] = 0;
            dprintf(2, "%szine: disk %u: %s could not be kept\n", shown ? "\n" : "", r.disk + 1u, o8);
            shown = 0;
        }
    }
    if (shown > 5)
        dprintf(1, " and %d more\n", shown - 5);
    else if (shown)
        dprintf(1, "\n");
    for (int d = 0; d < s->n; d++) {            /* (d138 9.7) the images it wrote to; img: as zine laid them out itself */
        if (!(h->dirty & 1u << d) || !img[d].size || img[d].nx)
            continue;
        struct ustat st;
        int ok = (u32)snprintf(o, sizeof o, "%s/%d.adf", set, d + 1) < sizeof o - 16 && !sys_lstat(o, &st) &&
                 st.size == img[d].size && write_file(o, v + img[d].off, img[d].size);
        if (ok)
            kept++, dprintf(1, "ZINE: what was written on disk %d is kept\n", d + 1);
        else
            bad++, dprintf(2, "zine: what was written on disk %d could not be kept\n", d + 1);
    }
    if (h->lost)
        dprintf(2, "zine: %u more of what the program wrote did not fit in memory: not kept\n", h->lost), bad++;
    return bad ? -1 : kept;
}
