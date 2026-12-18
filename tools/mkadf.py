#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build a bootable Amiga floppy image (ADF) from bootblock code + kernel.

Layout: sectors 0-1 = bootblock ('DOS\\0', checksum, kernel size, code),
kernel image from byte offset 1024. Bootblock offset 8 carries the
512-rounded kernel size, read by the bootblock code at boot time.
A fifth argument "hd" makes a 1.76 MB HD image (22 sectors a track; the
bootblock reads it through trackdisk as it does a DD one: D97, the mount
tests' floppy).
usage: mkadf.py BOOTBLOCK KERNEL OUT.adf [RAMDISK [hd]]
"""
import struct
import sys

ADF_SIZE = 901120          # 80 cyl * 2 heads * 11 sectors * 512 bytes (an HD image: 22 sectors, twice that)
BB_SIZE = 1024
HDR = 12                   # 'DOS\0' + checksum + kernel size; the code starts at 12 (Kickstart's entry)
RD_OFF = 1020              # ramdisk size, last long of the bootblock


def carry_sum(data: bytes) -> int:
    s = 0
    for (v,) in struct.iter_unpack(">I", data):
        s += v
        if s > 0xFFFFFFFF:
            s = (s & 0xFFFFFFFF) + 1
    return s


def main() -> None:
    global ADF_SIZE
    bootcode_path, kernel_path, out_path = sys.argv[1:4]
    if len(sys.argv) > 5:
        if sys.argv[5] != "hd":
            sys.exit(f"mkadf.py: the fifth argument is hd, not {sys.argv[5]!r}")
        ADF_SIZE = 2 * 901120
    ramdisk = open(sys.argv[4], "rb").read() if len(sys.argv) > 4 else b""
    bootcode = open(bootcode_path, "rb").read()
    kernel = open(kernel_path, "rb").read()

    if len(bootcode) > RD_OFF - HDR:
        sys.exit(f"bootblock code too big: {len(bootcode)} > {RD_OFF - HDR}")

    ksize = (len(kernel) + 511) & ~511
    rsize = (len(ramdisk) + 511) & ~511
    if BB_SIZE + ksize + rsize > ADF_SIZE:
        sys.exit(f"{out_path}: kernel + ramdisk too big for the floppy: the kernel is {len(kernel)} bytes, "
                 f"{len(kernel) - (ADF_SIZE - BB_SIZE - rsize)} over the {ADF_SIZE - BB_SIZE - rsize} left beside "
                 f"the {rsize}-byte ramdisk")

    bb = bytearray(BB_SIZE)
    bb[0:4] = b"DOS\0"
    bb[8:12] = struct.pack(">I", ksize)
    bb[RD_OFF:RD_OFF + 4] = struct.pack(">I", rsize)
    bb[HDR:HDR + len(bootcode)] = bootcode
    # checksum: full 1024-byte carry-wrapping sum must equal 0xFFFFFFFF
    bb[4:8] = struct.pack(">I", 0xFFFFFFFF - carry_sum(bytes(bb)))
    assert carry_sum(bytes(bb)) == 0xFFFFFFFF

    adf = bytearray(ADF_SIZE)
    adf[0:BB_SIZE] = bb
    adf[BB_SIZE:BB_SIZE + len(kernel)] = kernel
    adf[BB_SIZE + ksize:BB_SIZE + ksize + len(ramdisk)] = ramdisk
    open(out_path, "wb").write(adf)
    print(f"{out_path}: bootblock {len(bootcode) + HDR}B, "
          f"kernel {len(kernel)}B ({ksize}B on disk), ramdisk {len(ramdisk)}B")


if __name__ == "__main__":
    main()
