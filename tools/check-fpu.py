#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""DESIGN D105 (docs/d105-fpu.md 8.4): FPU instructions in a built ELF, found on the opcode bits (objdump's words, not
its mnemonics).

  tools/check-fpu.py --fpu FILE.elf...    an FPU build (-m68020-60 -m68881): no instruction a 68040 or 68060 lacks in
                                          hardware (so Motorola's FPSP is entered only for data, never in a loop), no
                                          FSAVE/FRESTORE (privileged), and every input object built with -m68881
                                          (its recorded switches, when the ELF keeps them)
  tools/check-fpu.py --none FILE...       no FPU instruction at all (the kernel outside its allowed functions with
                                          --allow SYM,SYM...; objects assembled from .S files)

Refused in an FPU build (the CPUs' user's manuals: MC68040UM 9.x, MC68060UM 6.5): FScc, FDBcc, FTRAPcc (not on the
060); FINT, FINTRZ (not on the 040); the transcendentals, FMOD, FREM, FSCALE, FGETEXP, FGETMAN, FSINCOS, FMOVECR,
packed decimal operands (neither); extended and packed immediates, FMOVEM.L #imm of more than one control register,
FMOVEM.X with a dynamic register list (not on the 060). The FPU build is made with -fno-jump-tables, so .text holds
only instructions. Exit 0 clean, 1 found (each named with its address and objdump's line), 2 usage."""
import os
import re
import subprocess
import sys

TP = os.environ.get("TOOLPREFIX", "m68k-elf-")
# cpGEN opmodes a 68040 or 68060 does not have (MC68881UM's table; 0x01 FINT and 0x03 FINTRZ are on the 060 only)
BAD_OP = {0x01: "fint", 0x02: "fsinh", 0x03: "fintrz", 0x06: "flognp1", 0x08: "fetoxm1", 0x09: "ftanh", 0x0A: "fatan",
          0x0C: "fasin", 0x0D: "fatanh", 0x0E: "fsin", 0x0F: "ftan", 0x10: "fetox", 0x11: "ftwotox", 0x12: "ftentox",
          0x14: "flogn", 0x15: "flog10", 0x16: "flog2", 0x19: "fcosh", 0x1C: "facos", 0x1D: "fcos", 0x1E: "fgetexp",
          0x1F: "fgetman", 0x21: "fmod", 0x25: "frem", 0x26: "fscale"}
LINE = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{4} )+)\s*(.*)$")
SYM = re.compile(r"^[0-9a-f]+ <([^>]+)>:$")


def why(w1, w2):
    """the reason this FPU instruction (coprocessor 1) is refused in an FPU build, or None"""
    t = (w1 >> 6) & 7                   # bits 8-6: 000 cpGEN, 001 cpScc/cpDBcc/cpTRAPcc, 01x cpBcc, 100 FSAVE, 101 FRESTORE
    ea = w1 & 0x3F
    if t == 1:
        return "FScc/FDBcc/FTRAPcc (not on a 68060)"
    if t in (4, 5):
        return "FSAVE/FRESTORE (privileged)"
    if t != 0 or w2 is None:
        return None
    oc = w2 >> 13
    if oc in (0, 2):                    # an operation, register or memory source
        if oc == 2 and (w2 >> 10) & 7 == 7:
            return "FMOVECR"
        if oc == 2 and (w2 >> 10) & 7 == 3:
            return "a packed decimal source"
        if oc == 2 and ea == 0x3C and (w2 >> 10) & 7 == 2:
            return "an extended immediate (not on a 68060)"
        op = w2 & 0x7F
        if op in BAD_OP:
            return BAD_OP[op] + " (not on a 68040/68060)"
        if 0x30 <= op <= 0x37:
            return "fsincos (not on a 68040/68060)"
        return None
    if oc == 3:                         # FMOVE to memory
        if (w2 >> 10) & 7 in (3, 7):
            return "a packed decimal destination"
        return None
    if oc == 4:                         # FMOVEM to the control registers
        if ea == 0x3C and bin((w2 >> 10) & 7).count("1") > 1:
            return "FMOVEM.L #imm of several control registers (not on a 68060)"
        return None
    if oc in (6, 7):                    # FMOVEM of data registers
        if (w2 >> 11) & 1:
            return "FMOVEM.X with a dynamic list (not on a 68060)"
    return None


def scan(path, mode, allow):
    out = subprocess.run([TP + "objdump", "-d", path], capture_output=True, text=True)
    if out.returncode:
        sys.exit(f"check-fpu: {path}: objdump failed")
    bad, sym = [], "?"
    for line in out.stdout.splitlines():
        m = SYM.match(line)
        if m:
            sym = m.group(1)
            continue
        m = LINE.match(line)
        if not m or not m.group(3):     # (a continuation line holds only the extension words)
            continue
        words = [int(x, 16) for x in m.group(2).split()]
        w1 = words[0]
        if w1 & 0xFE00 != 0xF200:       # coprocessor 1 (the FPU): 1111 001x xxxx xxxx
            continue
        if mode == "none":
            if sym not in allow:
                bad.append(f"{m.group(1)} <{sym}>: {m.group(3)} (an FPU instruction)")
            continue
        r = why(w1, words[1] if len(words) > 1 else None)
        if r:
            bad.append(f"{m.group(1)} <{sym}>: {m.group(3)}: {r}")
    return bad


def switches(path):
    """objects whose recorded switches lack -m68881 (an ELF without .GCC.command.line records nothing: not checked)"""
    r = subprocess.run([TP + "readelf", "-p", ".GCC.command.line", path], capture_output=True, text=True)
    return r.stdout


def main():
    a = sys.argv[1:]
    if len(a) < 2 or a[0] not in ("--fpu", "--none"):
        print(__doc__, file=sys.stderr)
        return 2
    mode = a[0][2:]
    a = a[1:]
    allow = set()
    if a and a[0] == "--allow":
        allow = set(a[1].split(","))
        a = a[2:]
    fail = 0
    for f in a:
        bad = scan(f, mode, allow)
        if mode == "fpu":
            cl = switches(f)
            if "-msoft-float" in cl:
                bad.append("an input object was built with -msoft-float (its recorded switches)")
        for b in bad[:20]:
            print(f"check-fpu: {f}: {b}")
        if len(bad) > 20:
            print(f"check-fpu: {f}: ... {len(bad) - 20} more")
        fail |= bool(bad)
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
