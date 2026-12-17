/* SPDX-License-Identifier: GPL-2.0-only */
/* upstream's build writes this from its git checkout (utils/git-testament.pl); Zenix builds a pinned release copy
 * (ports/netsurf/README), so the testament names the release and no machine (about:testament) */
#pragma once
#define USERNAME "zenix"
#define GECOS "Zenix"
#define WT_ROOT "ports/netsurf"
#define WT_HOSTNAME "zenix"
#define WT_COMPILEDATE __DATE__
#define WT_BRANCHPATH "release/3.11"
#define WT_BRANCHISTAG 1
#define WT_TAGIS "release/3.11"
#define WT_REVID "release/3.11"
#define WT_MODIFIED 0
#define WT_MODIFICATIONS {{ "", "" }}
#define WT_NO_GIT 1
