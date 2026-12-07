/* SPDX-License-Identifier: GPL-2.0-only */
/* what the compiler may call in the guest runtime's own libraries (DESIGN D57 14.4): no C library there */
typedef unsigned int size_t;
void *memset(void *d, int c, size_t n)
{
    unsigned char *p = d;
    while (n--)
        *p++ = (unsigned char)c;
    return d;
}
void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}
