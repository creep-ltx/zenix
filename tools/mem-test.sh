#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Host test of the kernel's allocator (kernel/mem.c) around the 1 GB line (MEM_LOW1G): tools/mem-test.sh
set -e
cd "$(dirname "$0")/.."
mkdir -p build
cc -m32 -fno-pie -no-pie -Wall -Wextra -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Wno-builtin-declaration-mismatch -O1 -g -fsanitize=undefined -Wl,--defsym,__zinit_start=0x20010100 -Wl,--defsym,__zinit_end=0x20018100 \
    -Wl,--defsym,__zhwcd_start=0x20018100 -Wl,--defsym,__zhwcd_end=0x20018400 \
    -Wl,--defsym,__zhwmmu_start=0x20018400 -Wl,--defsym,__zhwmmu_end=0x20019400 \
    -Wl,--defsym,__zhwcard_start=0x20019400 -Wl,--defsym,__zhwcard_end=0x20019400 -D_start=tk_start -D__bss_start=tk_bss -D__bss_end=tk_bss_end \
    -Wl,--defsym,tk_start=0x20010100 -Wl,--defsym,__kdat_last=0x200100fc -Wl,--defsym,tk_bss_end=tk_bss+16 -o build/mem-test tools/mem-test.c
build/mem-test
