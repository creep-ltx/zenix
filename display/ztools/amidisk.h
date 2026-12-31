/* SPDX-License-Identifier: GPL-2.0-only */
/* "Add disks..." (docs/d138-adf.md 8.9), part of zenith-amiga: the images of a game's or a demo's disks put in order,
 * named, and given to `zine install`. */
#pragma once
/* the window, with n images in it already (or in the one that is open); done(name) once they are installed */
void amidisk_open(char *const *image, int n, void (*done)(const char *name));
int amidisk_tick(void);     /* once a round of the program's loop -> 1: at work, come again soon */
void amidisk_close(void);   /* (not while it works: the installation ends first) */
int amidisk_busy(void);
