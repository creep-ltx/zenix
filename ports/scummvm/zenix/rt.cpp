/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdlib.h>
#include <unistd.h>
#include <new>
void *operator new(size_t n) { void *p = malloc(n ? n : 1); if (!p) { static const char m[] = "out of memory\n"; write(2, m, sizeof m - 1); exit(1); } return p; }
void *operator new[](size_t n) { return operator new(n); }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
void operator delete[](void *p, size_t) noexcept { free(p); }
extern "C" void __cxa_pure_virtual() { abort(); }
extern "C" { __attribute__((visibility("hidden"))) void *__dso_handle = 0; }
