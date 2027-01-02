/* SPDX-License-Identifier: GPL-2.0-only */
/* On the PC that builds ScummVM (tools/scummvm-build.sh): the tables of its AdLib chip (audio/softsynth/opl/mame.cpp's
 * OPLOpenTable, the same sums), which a 68k without a floating-point unit would need most of a minute for at every start */
#include <math.h>
#include <stdio.h>
#define TL_BITS 26
#define EG_ENT 4096
#define EG_STEP (96.0 / EG_ENT)
#define SIN_ENT 2048
#define LFO 512
#define VIB_RATE 256
static int n;
static void begin(const char *type, const char *name, int k) { printf("static const %s %s[%d] = {", type, name, k), n = 0; }
static void put(int v) { printf("%s%d,", n++ % 16 ? " " : "\n\t", v); }
static void end(void) { printf("\n};\n"); }
int main(void)
{
    begin("int", "oplTL", EG_ENT);
    for (int t = 0; t < EG_ENT; t++)
        put((int)(((1 << TL_BITS) - 1) / pow(10.0, EG_STEP * t / 20)));
    end();
    begin("short", "oplSin", SIN_ENT / 4 + 1);
    put(0);
    for (int s = 1; s <= SIN_ENT / 4; s++)
        put((int)(20 * log10(1 / sin(2 * M_PI * s / SIN_ENT)) / EG_STEP));
    end();
    begin("short", "oplAttack", EG_ENT);
    for (int i = 0; i < EG_ENT; i++)
        put((int)(pow((double)(EG_ENT - 1 - i) / EG_ENT, 8) * EG_ENT));
    end();
    begin("short", "oplAms", 2 * LFO);
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < LFO; i++)
            put((int)((k ? 4.8 : 1.0) / EG_STEP * ((1.0 + sin(2 * M_PI * i / LFO)) / 2)));
    end();
    begin("short", "oplVib", 2 * LFO);
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < LFO; i++)
            put((int)(VIB_RATE + VIB_RATE * 0.06 * sin(2 * M_PI * i / LFO) * (k ? 0.14 : 0.07)));
    end();
    /* the short loop's (zChannel): a quarter of a sine, and the level of an envelope in steps of 4 */
    begin("short", "oplQuarter", 129);
    for (int i = 0; i <= 128; i++)
        put((int)(32767 * sin(2 * M_PI * (i < 128 ? i : 128) / 512) + .5));
    end();
    begin("short", "oplLevel", EG_ENT / 4);
    for (int i = 0; i < EG_ENT / 4; i++)
        put((int)(32767 / pow(10.0, EG_STEP * 4 * i / 20)));
    end();
    return 0;
}
