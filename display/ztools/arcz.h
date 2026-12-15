/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-archive's archives (arcz.c; DESIGN D71 12.2, docs/d71-zenith-tools.md): one interface over every kind it opens.
 * LhA and LZX are D33's readers (user/arcread.h), zip is Ahiru's core reader (core/zip.h), gzip's inflate is miniz's
 * tinfl; tar and gz are read here, through the same struct arcsrc / arcsink (core/arc.h). Written: zip (zdefl), tar,
 * tar.gz and gz. An archive is untrusted: every reader checks lengths, a name that would lead out is refused here. */
#pragma once
#include "arc.h"

enum { AZ_NONE, AZ_TAR, AZ_TGZ, AZ_GZ, AZ_ZIP, AZ_LHA, AZ_LZX, AZ_N };
/* arcent.method for tar and gz members (as arcread's): 0 stored; AM_DIR, AM_OTHER, AM_REFUSED from arcread.h */

struct gzs;
struct azarc {
    int kind, fd;
    unsigned long size;                 /* the file's bytes */
    struct arcsrc file;                 /* the file itself */
    struct arcsrc src;                  /* what the readers read: the file, or the inflated stream (tgz, gz) */
    struct gzs *gz;
    char gzname[256];                   /* a .gz's one member: its stored name, or the archive's without .gz */
};
int az_kind_of(const char *path, const unsigned char *head, int n);   /* by the first bytes, then the name */
int az_kind_by_name(const char *path);  /* for a new archive: .zip .tar .tar.gz/.tgz .gz -> AZ_*, AZ_NONE */
const char *az_kind_word(int kind);     /* "zip", "tar.gz", ... */
int az_writable(int kind);              /* 1: members can be added and removed */
int az_open(struct azarc *a, const char *path);   /* -> 0, -errno, ARC_* (< 0 both: az_err says) */
int az_list(struct azarc *a, arc_addfn add, void *ctx);   /* -> ARC_OK, ARC_ESTOP, ARC_* */
int az_extract(struct azarc *a, const struct arcent *e, const struct arcsink *out);
void az_close(struct azarc *a);
const char *az_err(int r);              /* plain words for -errno or ARC_* */
int az_safe(const char *name);          /* 1: a relative name that stays below the folder (no "..", no "/x") */

/* progress of the long calls (extract, write): bytes since the last call; return 0 to stop (ARC_ESTOP) */
extern int (*az_progress)(unsigned long bytes);

/* ---- writing: a new archive in a new file (the caller renames it over the old) ---- */
struct azw;
struct azw *azw_open(const char *path, int kind, int level);   /* level: zdefl's (0-2) for zip and gzip, -1 default */
int azw_copy(struct azw *w, struct azarc *old, const struct arcent *e);   /* an old member as it is (zip: unpacked
                                                                           * not; the others through the stream) */
int azw_file(struct azw *w, const char *name, const char *path);  /* a file or a folder (with what is in it) */
int azw_close(struct azw *w);           /* the archive's end written, the file closed -> 0, < 0 (the file removed) */
void azw_abort(struct azw *w);          /* nothing kept */
extern char azw_failed[256];            /* the path a write failure was about */
