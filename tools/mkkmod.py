#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""DESIGN D68 (docs/d68-debugger-on-demand.md section 4): the debugger's kernel part as a file the kernel loads on
first use, and its hash written into the kernel.

The part (kernel/dbgmod.c) is linked at 0 against the kernel's own symbols (ld --just-symbols KERNEL.elf, -q). This
tool turns that ELF into a ZEXE image whose relocation table holds two kinds of offsets: bit 0 clear, a word to which
the part's load address is added (its own code and data); bit 0 set, a word (at the offset without bit 0) to which
the kernel's load address is added (a reference to a kernel symbol: its link address, the kernel being linked at 0).
Refused, naming the symbol: a reference to a kernel symbol inside a span given back at boot (D45: from __zinit_start
to __bss_start) or one the kernel does not define; a PC-relative reference into the kernel; an undefined (weak)
symbol; any relocation type but R_68K_32 and, inside the part, R_68K_PC32/16/8; a relocated word inside the bss.
Then the file's BLAKE2s-256 and its length are written into KERNEL.elf at the symbol dbgmod_pin (36 bytes, linked as zeros): the
kernel accepts only this file (DBG_LOAD). The bytes of the hash move no address, so the part's links stay right.

usage: tools/mkkmod.py KERNEL.elf PART.o PART.elf OUT.kmod      (TOOLPREFIX for objcopy)
       tools/mkkmod.py --check KERNEL.elf PART.o PART.elf       (the refusals only; tools/kmod-host-test.sh)"""
import hashlib
import os
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mkzexe import Elf, R_NAMES, SHN_UNDEF, SHN_ABS     # noqa: E402

PFX = os.environ.get("TOOLPREFIX", "m68k-elf-")
SUM = "dbgmod_pin"                       # kernel/dbg.c: struct dbgpin { u8 sum[32]; u32 len; }
ENTRY = "dbgmod_entry"
SHT_PROGBITS = 1


def die(msg):
    sys.exit("mkkmod: " + msg)


def kernel_syms(K):
    """the kernel's defined symbols: name -> (value, is_abs)"""
    out = {}
    for s in K.syms:                    # the globals only: a static of the same name elsewhere is not what ld bound
        if s["name"] and s["shndx"] != SHN_UNDEF and s["type"] not in (3, 4) and s["bind"] in (1, 2):
            out.setdefault(s["name"], (s["value"], s["shndx"] == SHN_ABS))
    return out


def build(kelf, pobj, pelf, check_only=False):
    K, P, O = Elf(kelf), Elf(pelf), Elf(pobj)
    ks = kernel_syms(K)
    for need in ("__zinit_start", "__bss_start", "_end", SUM):
        if need not in ks:
            die(f"{kelf}: no symbol {need}")
    span_lo, span_hi, kend = ks["__zinit_start"][0], ks["__bss_start"][0], ks["_end"][0]
    psyms = {s["name"]: s["value"] for s in P.syms if s["name"]}
    errs = []
    # the part's own globals: only its entry. With --just-symbols a global the part defines too silently wins inside
    # the part (a leftover "u8 ndbg;" would leave the kernel's at 0 forever): refused
    # (read in the object: in the linked part the kernel's ABS symbol of the same name hides the part's own)
    for sy in O.syms:
        if sy["name"] and sy["bind"] in (1, 2) and sy["shndx"] not in (SHN_UNDEF, SHN_ABS) and sy["type"] != 3 \
                and sy["name"] != ENTRY:
            errs.append(f"{sy['name']}: a global the part defines (only {ENTRY} may be; make it static)")
    # no writable data in the image (only bss): ZINE's check sums the part's image after the load (D68 section 7)
    for sec in P.secs:
        if sec["type"] == SHT_PROGBITS and (sec["flags"] & 3) == 3 and sec["size"]:
            errs.append(f"{sec['name']}: writable data in the image ({sec['size']} bytes): only bss may change")
    if "__bss_end" not in psyms:
        die(f"{pelf}: no __bss_end (not linked with link/kmod.ld)")
    img = bytearray(subprocess.run([PFX + "objcopy", "-O", "binary", pelf, "/dev/stdout"], check=True,
                                   capture_output=True).stdout)
    if img[4:8] != b"ZEXE":
        die(f"{pelf}: no ZEXE header at offset 4 (dbgmod.c's .text.start)")
    rel = []
    for sec, off, typ, sym, add in P.relas():
        name = sym["name"] or sec["name"]
        if typ == 0:
            continue
        if sym["shndx"] == SHN_UNDEF:
            errs.append(f"undefined symbol {name} at {off:#x}")
            continue
        kern = sym["shndx"] == SHN_ABS
        if kern:
            if name not in ks:
                errs.append(f"{name} at {off:#x}: an absolute symbol the kernel does not define")
                continue
            if ks[name][1]:
                continue                                # a number in the kernel too: nothing to add
            v = sym["value"] + add
            if not (0 <= v < span_lo or span_hi <= v < kend):
                errs.append(f"{name}+{add} at {off:#x}: inside a span the kernel gives back at boot, or outside it")
                continue
        if typ == 1:
            if off + 4 > len(img):
                errs.append(f"{name} at {off:#x}: a relocated word inside the bss")
                continue
            if off & 1:
                errs.append(f"{name} at {off:#x}: an odd place")
                continue
            rel.append(off | (1 if kern else 0))
        elif typ in (4, 5, 6):
            if kern:
                errs.append(f"{name} at {off:#x}: a PC-relative reference into the kernel (R_68K_{R_NAMES[typ]})")
        else:
            errs.append(f"{name} at {off:#x}: unsupported relocation R_68K_{R_NAMES.get(typ, typ)}")
    if errs:
        die(f"{pelf}:\n  " + "\n  ".join(errs))
    if check_only:
        return None, None
    rel.sort()
    while len(img) % 4:
        img.append(0)
    image_size = len(img)
    mem_size = (max(psyms["__bss_end"], image_size) + 3) & ~3
    img[8:12] = struct.pack(">I", image_size)
    img[12:16] = struct.pack(">I", mem_size)
    img[16:20] = struct.pack(">I", len(rel))
    img[20:24] = struct.pack(">I", image_size)
    img[24:32] = bytes(8)
    img[4:8] = b"ZKMD"                  # never mistaken for a program (the kernel checks the hash, not this)
    data = bytes(img) + b"".join(struct.pack(">I", r) for r in rel)
    return data, (K, ks)


def patch(kelf, K, ks, digest, n):
    a = ks[SUM][0]
    digest = digest + struct.pack(">I", n)
    for s in K.secs:
        if s["type"] == SHT_PROGBITS and s["flags"] & 2 and s["addr"] <= a and a + 36 <= s["addr"] + s["size"]:
            if s["flags"] & 1:
                die(f"{SUM} lies in a writable section ({s['name']}): it must be read-only data")
            o = s["off"] + a - s["addr"]
            with open(kelf, "r+b") as f:
                f.seek(o)
                f.write(digest)
            return
    die(f"{kelf}: {SUM} at {a:#x} is in no loaded section")


def main():
    a = sys.argv[1:]
    if a[:1] == ["--check"] and len(a) == 4:
        build(a[1], a[2], a[3], True)
        print("mkkmod: ok")
        return
    if len(a) != 4:
        sys.exit(__doc__.split("\n\n")[-1])
    kelf, pobj, pelf, out = a
    data, (K, ks) = build(kelf, pobj, pelf)
    digest = hashlib.blake2s(data, digest_size=32).digest()
    patch(kelf, K, ks, digest, len(data))        # (first: the file is newer than the ELF, as make wants)
    with open(out, "wb") as f:
        f.write(data)
    print(f"{out}: {len(data)} bytes, mem {struct.unpack('>I', data[12:16])[0]}, "
          f"{struct.unpack('>I', data[16:20])[0]} relocations; BLAKE2s-256 {digest.hex()[:16]}... into {kelf}")


if __name__ == "__main__":
    main()
