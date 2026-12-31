/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* Sets of disk images (docs/d138-adf.md 8): an image's files unpacked, and the text file `disks` of a set */

#define DK_MAX      20                  /* disks in a set */
#define DK_DEPTH    8                   /* folders inside one another (zvol.h's ZV_DEPTH) */
#define DK_ENTS     2000                /* files and folders of one disk (ZV_MAXFILES) */
#define DK_VOL      64                  /* a volume's name in UTF-8: 30 Latin-1 letters and the end */
#define DK_FILES    1                   /* the kinds: its files are unpacked */
#define DK_ADF      2                   /* its image is (to be) kept: it may want to start itself */

struct dk_disk {
    int kind;                           /* DK_ bits */
    int own;                            /* dk_unpack only: its boot code is not AmigaDOS's own */
    char vol[DK_VOL];                   /* "" none */
};
/* 1 when path is a floppy's image: a file of 901,120 or 1,802,240 bytes */
int dk_image(const char *path);
/* Unpacks the image into the folder dir (made here), and says in d what it is; first: the set's disk 1. What is left out
 * is said. 0; a disk that is no AmigaDOS disk, or a damaged one, is 0 too with only DK_ADF (nothing of it stays in dir);
 * negative: an error of Zenix's own (said), nothing to go on with */
int dk_unpack(const char *image, const char *dir, int first, struct dk_disk *d);

/* A set (8.2): the folder with the disks' folders 1, 2, ... and the text file DK_SET */
#define DK_SET      "disks"
#define DK_WAY_DISK 1                   /* "start disk": from disk 1's boot block (step 2) */
struct dk_set {
    int n, way;                         /* disks; how it starts: 0, by its files */
    struct dk_disk d[DK_MAX];
};
/* dkset.c: the set in folder: 1 and s filled (s may be 0), or 0: it is none, or its file is no good */
int dk_read(const char *folder, struct dk_set *s);
int dk_write(const char *folder, const struct dk_set *s);       /* 0, or a negative error */
/* dksave.c: what the program wrote (the records in the volume's block, size bytes; the images marked dirty) into the set's
 * folders, as the user; said. How many, or -1 when something was not kept */
struct zv_img;                          /* zvol.h: where the images lie, from before the program ran */
int dk_keep(const char *set, const struct dk_set *s, const void *vol, u32 size, const struct zv_img *img);
