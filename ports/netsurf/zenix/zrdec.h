/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote's decoders (DESIGN D119, docs/d119-remote-render.md section 6): S_PIXELS' codings 1 (runs) and
 * 2 (the LZ4 block format) into exactly n bytes. Everything they read is untrusted: a broken stream fails, never
 * writes past n. Pure C (no Zenix calls): tools/host/zrdec-test.c builds them on the PC. */
#pragma once

/* coding 1: c 0-127 then c + 1 literal bytes; c 129-255 then a byte repeated 257 - c times -> 0, -1 broken */
int zr_unruns(const unsigned char *p, unsigned len, unsigned char *out, unsigned n);
/* coding 2: LZ4's block format (offsets low byte first, within what is decoded) -> 0, -1 broken */
int zr_unlz4(const unsigned char *p, unsigned len, unsigned char *out, unsigned n);
/* (D124, docs/d124-remote-full.md 6) S_AUDIO's coding 1, IMA ADPCM: n samples (interleaved when ch is 2) from the
 * nibbles at p (the low nibble first), each channel's predictor and step index in pred[] and ix[] (carried on), into
 * 8-bit signed samples (the predictor's high byte) */
void zr_adpcm(const unsigned char *p, int n, int ch, int pred[2], int ix[2], signed char *out);
