/* SPDX-License-Identifier: GPL-2.0-only */
/* the TrueType part's table of functions (zttfpart.c; display/ttf/ttf.h says what each does) */
#ifndef ZTTF_H
#define ZTTF_H
struct ttf;
struct ttf_grey;
struct zttf_api {
    const char *(*open)(struct ttf *t, const unsigned char *d, unsigned n);
    unsigned (*index)(const struct ttf *t, unsigned cp);
    const char *(*hmetrics)(const struct ttf *t, unsigned gi, int *adv, int *lsb);
    const char *(*grey)(const struct ttf *t, unsigned gi, int em64, int emx64, int h, int base, void *work,
                        struct ttf_grey *g);
};
#endif
