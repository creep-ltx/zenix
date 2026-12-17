/* SPDX-License-Identifier: GPL-2.0-only */
/* Zenix has no curl (docs/d82-browser.md section 6): upstream's fetch.c registers the curl fetcher for http: and
 * https:; on Zenix that call registers zenix/fetch_http.c's (net/http's parser and /lib/tls/tlspipe) */
#pragma once
#include "utils/errors.h"
nserror zweb_http_register(void);
#define fetch_curl_register zweb_http_register
