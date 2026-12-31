/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* What the names of disk images say (docs/d138-adf.md 8.9): for `zine install` and Zenith's "Add disks..." */

/* the game's name out of the name of one of its n images: "Monkey Island (1990)(Disk 1 of 4).adf" -> "Monkey Island";
 * only letters, digits, . - + and single spaces, at most 30; may come out empty */
void dk_name(const char *file, char *out, unsigned cap, int n);
/* like strcmp for two paths' last names: letters in either case, runs of digits by their number (Disk 2 before Disk 10) */
int dk_order(const char *a, const char *b);
/* 1 when two images are disks of one game by their names: they differ in one number or single letter only, which
 * stands after the word disk (disc) or at the name's end */
int dk_mates(const char *a, const char *b);
