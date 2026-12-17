/* SPDX-License-Identifier: GPL-2.0-only */
/* display/lib/imgload.c in zenith-web (a C library program): what it takes from user/libz.h besides the system calls
 * (Lua's shim gives those): snprintf and zwhy, from the C library (netsurf.mk force-includes this) */
#pragma once
#include <stdio.h>
const char *zwhy(const char *dflt);
