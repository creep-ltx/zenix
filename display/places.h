/* SPDX-License-Identifier: GPL-2.0-only */
/* The remembered network places (display/lib/places.c; DESIGN D71 12.3, docs/d71-zenith-tools.md): the file
 * ~/.config/zenith-files/places, read by zenith-files (its sidebar) and written by zenith-connect. A line a place:
 *     nfs NAME HOST:/EXPORT [OPTIONS]
 * '#' comments and blank lines kept as they are; no password is ever in it. A place is mounted on ~/Network/NAME. */
#pragma once
#define PLACES_MAX 16
#define PLACE_NAME 24                   /* (the mount's path ~/Network/NAME must fit the kernel's 48 bytes) */
struct place { char kind[8], name[PLACE_NAME], addr[96], opts[48]; };
int places_load(struct place *p, int max);          /* -> how many (0 when there is no file) */
int places_save(const struct place *p, int n);      /* the file written again (its comments kept) -> 0, -errno */
int places_dir(const struct place *p, char *out, int room);   /* ~/Network/NAME -> 0, -ENAMETOOLONG */
int places_mounted(const struct place *p);          /* 1: its folder is a mount the kernel lists */
int places_valid(const char *kind, const char *name, const char *addr);   /* 1: a name of [A-Za-z0-9._-] and
                                                                         * an address HOST:/PATH */
