#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Turn a linked ELF (linked at address 0, with -Wl,-q) into a ZEXE image.

ZEXE = flat image + relocation table, loadable at any address:
  +0   bra.w to the entry code
  +4   'ZEXE'
  +8   u32 image_size   bytes of code+data in the file
  +12  u32 mem_size     bytes of memory the image needs (image + bss)
  +16  u32 nreloc
  +20  u32 reloc_off    file offset of the relocation table
  +24  u32 stack_size   stack the program wants (0 = loader default)
  +28  u32 stage0   file offset of position-independent code the bootblock calls (0 = none)
After the image: nreloc big-endian u32 offsets of 32-bit words that hold
link-time (base 0) addresses; the loader adds the load address to each.
Only R_68K_32 needs relocating; PC-relative references stay valid, and so
does an R_68K_32 to an absolute symbol (a number: --defsym, .set).

--split (DESIGN D129, docs/d129-process-memory.md 3; ZEXE and ZEXL programs started from files): 16 more bytes after
the tables, the split record, so that the kernel can load the code and the data as blocks of their own:
  +0   'ZSPL'
  +4   u32 text_size   the image's first text_size bytes are code and constants (where the first writable section
                       starts; even)
  +8   u32 nrel_code   the table's first nrel_code relocations point into the code part, the others into the data part
  +12  u32 flags       1 (--chipdata, DESIGN D139 14): the data part, .data and .bss, is loaded into chip RAM, for a
                       program whose own arrays the blitter or the display reads; the stack is made big enough
                       that the kernel looks at the record (SPLIT_MIN). A kernel before it refuses the program
The header, the image and the table's entries are unchanged (the table is in another order: targets in code first,
each group sorted), so a loader that does not know the record loads the file as ever. Every relocation is classified
by the section of its target symbol, never by its value. No record is written (the reason is printed, the program
is an ordinary one) when a read-only section lies above a writable one or a PC-relative reference crosses text_size.

The kernel image (--delta, kernel.bin only; start.S relocates it): the table is a byte stream of the distances
between successive relocated words, in units of 2 bytes, from offset 0: a byte 1-127 is one distance; a byte with
bit 7 set is the top 7 bits of a 23-bit distance whose low 16 bits follow (big-endian); a 0 byte ends the table.
The stream is padded with zeros to a multiple of 4, and nreloc is its length in longwords (so a loader that checks
nreloc * 4 against the file - zenixboot - accepts it). About a quarter of the plain table's size. The kernel file
ends with 8 more bytes, "ZSUM" and the sum of everything before them (ksum below): zenixboot refuses a file whose
sum is wrong and starts the previous kernel (audit 2026-12-24 DRV-18); tools/kopts.py writes it anew.

ZEX2 (DESIGN D13, docs/d13-shared-code.md section 4): a program with shared code. Linked with link/pure.ld from
objects built with -msep-data (tools/purecc.sh): code and constants first (the shared part, one copy for every
process running the program), then, from text_size (16-aligned), the data part: the address table .got, .got.plt,
.data and .bss. The code reaches every global through the table, whose start the kernel puts in a5.
  +0   bra.w to the entry code
  +4   'ZEX2'
  +8   u32 text_size  bytes of the shared part (file offsets 0..text_size; also the link address of the data part)
  +12  u32 data_size  bytes of the data image in the file, at offset text_size (table + .data)
  +16  u32 mem_size   bytes of the data part in memory (data image + bss)
  +20  u32 nrel_code  relocations whose target is in the shared part (the loader adds the code's address)
  +24  u32 nrel_data  relocations whose target is in the data part (it adds data address - text_size)
  +28  u32 reloc_off  file offset of the two lists: nrel_code, then nrel_data big-endian u32 link addresses of
                      32-bit words, all inside the data image (stage 1: no relocation in the shared part)
  +32  u32 stack_size
  +36  u32 reserved (0)
Every relocation is classified by the section of its target symbol, never by its value: the table's slots through
the R_68K_GOT16O/GOT32O relocations in the code that name them (a static -q link lists no .rela.got, so this tool adds
one relocation per slot). Refused, with the symbol named: a relocation placed in the shared part (stage 1), a
PC-relative reference between the parts (shared-to-data), a value equal to text_size (ambiguous), an undefined weak
or an absolute symbol, a table slot no relocation names.
"""
import os
import re
import struct
import subprocess
import sys

PFX = os.environ.get("TOOLPREFIX", "m68k-elf-")    # the Makefile exports it; default: m68k-elf-objcopy from PATH
HDR_MAGIC_OFF = 4
SPLIT_MIN = 65536                       # kernel/kernel.h's: a smaller program is one block, its split record not read
STACK_DEFAULT = 0


def run(*a):
    return subprocess.run(a, check=True, capture_output=True, text=True).stdout


def ksum(data):
    """the kernel file's sum (boot/zenixboot.c kernel_ok, tools/kopts.py): every big-endian long added to the sum
    rotated left by one"""
    s = 0
    for (w,) in struct.iter_unpack(">I", data):
        s = (((s << 1) | (s >> 31)) + w) & 0xFFFFFFFF
    return s


def delta_table(relocs):
    """the kernel's relocation table as byte distances (see the module text)"""
    t = bytearray()
    pos = 0
    for r in relocs:
        d = r - pos
        if d <= 0 or d & 1 or d // 2 >= 1 << 23:
            sys.exit(f"relocation at {r:#x}: distance {d} cannot be coded")
        d //= 2
        if d < 128:
            t.append(d)
        else:
            t += bytes((0x80 | d >> 16, (d >> 8) & 0xFF, d & 0xFF))
        pos = r
    t.append(0)
    while len(t) % 4:
        t.append(0)
    return bytes(t)


def main():
    argv = sys.argv[1:]
    exports = None
    if "--exports" in argv:                     # a library (ZLB1): its export list in slot order (tools/mklib.py)
        i = argv.index("--exports")
        exports = [n.strip() for n in open(argv[i + 1]) if n.strip()]
        del argv[i:i + 2]
    ctors = "--ctors" in argv               # (D74) a ZEXL program whose main runs its own constructors (zenith-lua)
    split = "--split" in argv               # (D129) the split record, when the program can be split
    chipdata = "--chipdata" in argv         # (D139 14) ... and its data part (.data, .bss) goes into chip RAM
    split = split or chipdata
    args = [a for a in argv if a not in ("--delta", "--ctors", "--split", "--chipdata")]
    delta = "--delta" in argv
    elf, out = args[0:2]
    stack = int(args[2]) if len(args) > 2 else STACK_DEFAULT
    subprocess.run([PFX + "objcopy", "-O", "binary", elf, out + ".img"], check=True)
    img = bytearray(open(out + ".img", "rb").read())
    if img[4:8] == b"ZEX2":
        return main_v2(elf, out, stack, img)
    if img[4:8] == b"ZLB1":
        if exports is None:
            sys.exit(f"{elf}: a library (ZLB1) needs --exports LIST")
        return main_v2(elf, out, stack, img, exports)
    zexl = img[4:8] == b"ZEXL"
    if img[4:8] != b"ZEXE" and not zexl:
        sys.exit("no ZEXE header at offset 4 (start.S header missing)")

    syms = {}
    for line in run(PFX + "nm", elf).splitlines():
        p = line.split()
        if len(p) == 3:
            syms[p[2]] = int(p[0], 16)
    bss_end = syms["__bss_end"]

    # the relocations of the loaded sections (those of .debug, .comment... are no addresses), by their symbols
    relocs = []
    imports = []                            # ZEXL (D72): (place, slot << 16 | addend), sorted by place

    def import_slot(sym):
        """a library program's import: an absolute symbol of the import range (tools/mklib.py's .imp.ld)"""
        v = sym["value"]
        if zexl and sym["shndx"] == SHN_ABS and sym["name"] and IMP_BASE <= v < IMP_BASE + 0x10000000 and not v & 0xFFFF:
            return (v - IMP_BASE) >> 16
        return None

    errs = []
    E = Elf(elf)
    # D129: where the data part starts (the first writable section), and why the program cannot be split (None: it can)
    wr = [x for x in E.secs if x["flags"] & SHF_ALLOC and x["flags"] & SHF_WRITE and x["size"]]
    ts = min((x["addr"] for x in wr), default=None)
    nosplit = None if split else "not asked for"
    if split and (ts is None or ts & 1 or ts < (56 if zexl else 32)):
        nosplit = "no writable section, or it starts at an odd address or inside the header"
    for x in E.secs if not nosplit else ():
        if x["flags"] & SHF_ALLOC and not x["flags"] & SHF_WRITE and x["size"] and x["addr"] + x["size"] > ts:
            nosplit = f"read-only section {x['name']} lies above the first writable one"

    def part(sym):
        """the part a defined symbol's section lies in"""
        x = E.secs[sym["shndx"]] if sym["shndx"] < len(E.secs) else None
        return None if x is None else "data" if x["addr"] >= ts else "code"

    to_code = set()
    for sec, off, typ, sym, add in E.relas():
        slot = import_slot(sym)
        if slot is not None:
            what = f"R_68K_{R_NAMES.get(typ, typ)} at {off:#x} in {sec['name']} to {sym['name']}"
            ex = sec["flags"] & 4               # (SHF_EXECINSTR: only code holds branches to rewrite)
            op = bytes(img[off - 2:off]) if typ == 4 and off >= 2 and ex else b""
            if op in (b"\x60\xff", b"\x61\xff") and not off & 1 and add == 0:
                # gcc's tail call (jra: bra.l) or bsr.l to an import: the same 6 bytes as jmp/jsr abs.l, made so
                img[off - 2:off] = b"\x4e\xf9" if op == b"\x60\xff" else b"\x4e\xb9"
                imports.append((off, slot << 16))
            elif typ != 1:
                errs.append(f"{what}: only a 32-bit address may name a library's symbol")
            elif off + 4 > len(img) or off & 1:
                errs.append(f"{what}: not an even word of the image")
            elif not -0x8000 <= add < 0x8000:
                errs.append(f"{what}: addend {add} outside 16 bits")
            else:
                imports.append((off, slot << 16 | (add & 0xFFFF)))
            continue
        if typ == 1:
            if sym["shndx"] == SHN_UNDEF and sym["name"]:
                # an undefined weak symbol is address 0; relocated, it would be the program's own start (as ZEX2:
                # refused)
                sys.exit(f"{elf}: undefined (weak) symbol {sym['name']} at {off:#x}: its address would be 0")
            if sym["shndx"] == SHN_ABS:
                continue                    # a number (--defsym, .set): the load address is not added (as zld)
            if off + 4 > len(img):
                continue                    # inside bss: nothing to patch
            relocs.append(off)
            if not nosplit:
                pt = part(sym)
                if pt is None:
                    nosplit = f"the relocation at {off:#x} names {sym['name'] or '?'}, a symbol in no section"
                elif pt == "code":
                    to_code.add(off)
        elif typ in (4, 5, 6):              # R_68K_PC32, PC16, PC8: valid wherever the program is - in one block
            if not nosplit and sym["shndx"] != SHN_ABS and part(sym) != ("data" if off >= ts else "code"):
                nosplit = (f"a PC-relative reference at {off:#x} in {sec['name']} to {sym['name'] or 'a section'} "
                           f"crosses from one part to the other")
        else:
            sys.exit(f"unsupported relocation R_68K_{R_NAMES.get(typ, typ)} at {off:#x} in .rela{sec['name']}")
    relocs.sort()
    imports.sort()
    if zexl:                                # a5 is the library's (D72 2.7): no code of the program's may name it
        for a in (() if ctors else ("init", "fini")):          # (link/user.ld gathers them into .data between these symbols)
            if syms.get(f"__{a}_array_start", 0) != syms.get(f"__{a}_array_end", 0):
                errs.append(f".{a}_array: a library program's start (_zlstart) runs no constructors or destructors")
        # libgcc's own functions are exempt (they save and restore a5 and call nothing of the kit): exactly the
        # names libgcc.a defines, never every "__" name
        lg = os.environ.get("LIBGCC") or run(PFX + "gcc", "-m68020-60", "-msoft-float", "-print-libgcc-file-name").strip()
        libgcc = {l.split()[-1] for l in run(PFX + "nm", "--defined-only", lg).splitlines() if len(l.split()) == 3}
        regno = lambda r: 14 if r == "fp" else 15 if r == "sp" else (8 if r[0] == "a" else 0) + int(r[1])
        fn, table, past = None, False, 0
        for line in run(PFX + "objdump", "-d", "--no-show-raw-insn", elf).splitlines():
            if line.endswith(">:"):
                fn, table = line.split("<", 1)[1][:-2], False
                continue
            at = re.match(r" *([0-9a-f]+):", line)
            if table and at:            # a switch's table after its jump: words from the table's start, up to the first
                table, t = False, int(at[1], 16)        # code one of them names. objdump shows them as instructions
                past, a = 1 << 32, t
                while a < past and a + 2 <= len(img):
                    past = min(past, t + int.from_bytes(img[a:a + 2], "big"))
                    a += 2
            if at and int(at[1], 16) < past:
                continue
            past, table = 0, "jmp %pc@(" in line and ",%" in line
            if not fn or fn in libgcc or fn == "_zl_abi_ref":   # (crt0-zl.S's version mark: data, not code)
                continue
            ranges = re.findall(r"%([ad][0-7]|fp|sp)-%([ad][0-7]|fp|sp)", line)   # movem lists: %d2/%a2-%fp
            if "%a5" in line or any(regno(a) <= 13 <= regno(b) for a, b in ranges):
                errs.append(f"{fn} uses a5 ({line.strip()}): build its object with -ffixed-a5")
                fn = None                       # (once a function)
    if errs:
        for e in errs[:20]:
            print(f"{elf}: {e}", file=sys.stderr)
        os.unlink(out + ".img")
        sys.exit(f"{elf}: cannot be a ZEXL program ({len(errs)} problems)")

    if not nosplit and len(img) < ts:       # (no initialised data: the image ends where the data part starts)
        img += bytes(ts - len(img))
    while len(img) % 4:
        img.append(0)
    if not nosplit:                         # targets in code first; each group sorted (a loader without the record
        relocs = sorted(r for r in relocs if r in to_code) + sorted(r for r in relocs if r not in to_code)   # sees no difference)
    image_size = len(img)
    reloc_off = image_size
    table = delta_table(relocs) if delta else b"".join(struct.pack(">I", r) for r in relocs)
    total = image_size + len(table)
    mem_size = max(bss_end, total)
    mem_size = (mem_size + 3) & ~3
    if chipdata:
        if nosplit:
            sys.exit(f"{elf}: --chipdata needs a program that can be split: {nosplit}")
        stack = max(stack, (SPLIT_MIN - mem_size + 15) & ~15)      # (the loader reads the record of a program this big)
    img[8:12] = struct.pack(">I", image_size)
    img[12:16] = struct.pack(">I", mem_size)
    img[16:20] = struct.pack(">I", len(table) // 4 if delta else len(relocs))
    img[20:24] = struct.pack(">I", reloc_off)
    img[24:28] = struct.pack(">I", stack)
    if delta and "stage0_blob" not in syms:   # the kernel: its loaders call stage0 through +28 (0 = none, silently)
        sys.exit(f"{elf}: no stage0_blob (dropped by the link? DESIGN D45: section .zinit.stage0)")
    if zexl:
        img[28:32] = struct.pack(">I", len(imports))
        path = bytes(img[32:56]).split(b"\0")[0]
        if not path.startswith(b"/lib/") or b".." in path or b"//" in path or len(path) > 23:
            sys.exit(f"{elf}: the library's path {path!r} is not one under /lib/ (crt0-zl.S)")
        table += b"".join(struct.pack(">II", p, v) for p, v in imports)
    else:
        img[28:32] = struct.pack(">I", syms.get("stage0_blob", 0))
    if delta:                               # audit 2026-12-24 DRV-18: the kernel file's own sum (zenixboot checks it)
        table += b"ZSUM" + struct.pack(">I", ksum(bytes(img) + table))
    note = ""
    if split and nosplit:
        note = f"; one block: {nosplit}"
    elif split:
        table += struct.pack(">4sIII", b"ZSPL", ts, len(to_code), 1 if chipdata else 0)
        note = f"; split at {ts:#x}, {len(to_code)} relocs to code" + (", the data in chip RAM" if chipdata else "")
    open(out, "wb").write(bytes(img) + table)
    if zexl:
        print(f"{out}: ZEXL image {image_size}B, {len(relocs)} relocs, {len(imports)} imports from "
              f"{path.decode()}, mem {mem_size}B{note}")
        return
    print(f"{out}: image {image_size}B, {len(relocs)} relocs{f' ({len(table)} bytes, by distance)' if delta else ''}, mem {mem_size}B{note}")


# ---- ZEX2 ----
R_NAMES = {0: "NONE", 1: "32", 2: "16", 3: "8", 4: "PC32", 5: "PC16", 6: "PC8", 7: "GOT32", 8: "GOT16", 9: "GOT8",
           10: "GOT32O", 11: "GOT16O", 12: "GOT8O", 13: "PLT32", 14: "PLT16", 15: "PLT8"}
SHF_WRITE, SHF_ALLOC = 1, 2
SHT_SYMTAB, SHT_RELA, SHT_NOBITS = 2, 4, 8
SHN_UNDEF, SHN_ABS = 0, 0xFFF1
IMP_BASE = 0xE0000000                       # tools/mklib.py's import symbols: IMP_BASE + slot << 16


class Elf:
    """just enough of a 32-bit big-endian ELF: sections, symbols, RELA relocations"""

    def __init__(self, path):
        d = self.d = open(path, "rb").read()
        if d[:4] != b"\x7fELF" or d[4] != 1 or d[5] != 2:
            sys.exit(f"{path}: not a 32-bit big-endian ELF file")
        shoff, = struct.unpack(">I", d[32:36])
        shentsize, shnum, shstrndx = struct.unpack(">HHH", d[46:52])
        self.secs = []
        for i in range(shnum):
            f = struct.unpack(">10I", d[shoff + i * shentsize:shoff + i * shentsize + 40])
            self.secs.append(dict(name_off=f[0], type=f[1], flags=f[2], addr=f[3], off=f[4], size=f[5], link=f[6],
                                  info=f[7], entsize=f[9], idx=i))
        st = self.secs[shstrndx]
        for s in self.secs:
            s["name"] = self.cstr(st["off"] + s["name_off"])
        self.syms = []
        for s in self.secs:
            if s["type"] == SHT_SYMTAB:
                strs = self.secs[s["link"]]["off"]
                for o in range(s["off"], s["off"] + s["size"], 16):
                    name, value, size, info, other, shndx = struct.unpack(">IIIBBH", d[o:o + 16])
                    self.syms.append(dict(name=self.cstr(strs + name), value=value, shndx=shndx, bind=info >> 4,
                                          type=info & 15))

    def cstr(self, o):
        return self.d[o:self.d.index(b"\0", o)].decode("latin1")

    def sec(self, name):
        return next((s for s in self.secs if s["name"] == name), None)

    def relas(self):
        """(section the relocations apply to, offset, type, symbol, addend) for every loaded section"""
        for s in self.secs:
            if s["type"] != SHT_RELA or not (self.secs[s["info"]]["flags"] & SHF_ALLOC):
                continue
            for o in range(s["off"], s["off"] + s["size"], 12):
                off, info, addend = struct.unpack(">IIi", self.d[o:o + 12])
                yield self.secs[s["info"]], off, info & 0xFF, self.syms[info >> 8], addend


def main_v2(elf, out, stack, img, exports=None):
    """ZEX2, or with exports a library (ZLB1, DESIGN D72): the same layout and rules, its own header (+32 exp_off,
    +36 nexp instead of the stack and the spare word) and the export table (link addresses, slot order) written into the shared part"""
    E = Elf(elf)
    syms = {s["name"]: s["value"] for s in E.syms if s["name"]}
    text_size, bss_end = syms.get("__text_end"), syms.get("__bss_end")
    if text_size is None or bss_end is None or text_size % 16:
        sys.exit(f"{elf}: no 16-aligned __text_end / no __bss_end (not linked with link/pure.ld)")
    got = E.sec(".got")
    got_lo, got_hi = (got["addr"], got["addr"] + got["size"]) if got else (text_size, text_size)
    if got and got_lo != text_size:
        sys.exit(f"{elf}: the table (.got) must start the data part ({got_lo:#x}, not {text_size:#x})")
    errs = []

    def part_of(a):
        return "code" if a < text_size else "data" if a <= bss_end else None

    for s in E.secs:                                    # every loaded section lies wholly in one part
        if not (s["flags"] & SHF_ALLOC) or s["size"] == 0:
            continue
        lo, hi = s["addr"], s["addr"] + s["size"]
        if hi <= text_size:
            if s["flags"] & SHF_WRITE:
                errs.append(f"writable section {s['name']} in the shared part")
        elif lo < text_size or hi > bss_end:
            errs.append(f"section {s['name']} ({lo:#x}-{hi:#x}) is not inside one part")

    def target(sym, addend, what):
        """the part a relocation's target symbol lies in (by its section), or None after naming why not"""
        name = sym["name"]
        if not name:                            # a section symbol: the symbol at the target, else section+offset
            at = (sym["value"] + addend) & 0xFFFFFFFF
            near = [t for t in E.syms if t["name"] and t["shndx"] == sym["shndx"] and t["type"] in (0, 1, 2)
                    and t["value"] <= at]          # (a PC-relative addend carries the PC's offset: the nearest below)
            if near:
                t = max(near, key=lambda t: t["value"])
                name = t["name"] + (f"+{at - t['value']:#x}" if at != t["value"] else "")
            else:
                sec = E.secs[sym["shndx"]] if sym["shndx"] < len(E.secs) else None
                name = f"{sec['name']}+{at - sec['addr']:#x}" if sec else "?"
        if sym["shndx"] == SHN_UNDEF:
            errs.append(f"{what}: undefined (weak) symbol {name}: its address would be 0")
            return None, name
        if sym["shndx"] >= len(E.secs):         # SHN_ABS, SHN_COMMON ...
            errs.append(f"{what}: absolute symbol {name}")
            return None, name
        s = E.secs[sym["shndx"]]
        return ("code" if s["addr"] + s["size"] <= text_size and s["addr"] < text_size else "data"), name

    def word(a):
        return struct.unpack(">I", img[a:a + 4])[0] if a + 4 <= len(img) else None

    rel = {"code": [], "data": []}

    def add(place, part, val, name, what):
        if val == text_size:
            errs.append(f"{what}: value {val:#x} equals text_size (ambiguous) ({name})")
        elif part == "code" and not val < text_size:
            errs.append(f"{what}: {name} is in the shared part but the value {val:#x} lies outside it")
        elif part == "data" and not text_size < val <= bss_end:
            errs.append(f"{what}: {name} is in the data part but the value {val:#x} lies outside it")
        else:
            rel[part].append(place)

    slots = {}
    for sec, off, typ, sym, addend in E.relas():
        tname = "R_68K_" + R_NAMES.get(typ, str(typ))
        what = f"{tname} at {off:#x} in {sec['name']}"
        if typ == 0:
            continue
        if typ == 1:                                    # R_68K_32: an address
            part, name = target(sym, addend, what)
            if part is None:
                continue
            if off < text_size:
                errs.append(f"{what}: a relocation in the shared part ({name}{'; shared-to-data' if part == 'data' else ''})")
                continue
            if got_lo <= off < got_hi:
                errs.append(f"{what}: a listed relocation inside the table")
                continue
            if off + 4 > len(img):
                continue                                # inside bss: nothing to patch
            if off & 1:
                errs.append(f"{what}: at an odd address")
                continue
            val = word(off)
            if val != (sym["value"] + addend) & 0xFFFFFFFF:
                errs.append(f"{what}: the word holds {val:#x}, not {name} + {addend}")
                continue
            add(off, part, val, name, what)
        elif typ in (4, 5, 6):                          # PC-relative: only inside one part
            part, name = target(sym, addend, what)
            if part is not None and part != part_of(off):
                errs.append(f"{what}: a PC-relative reference from the {part_of(off)} part to {name} in the {part} part"
                            f"{' (shared-to-data)' if part == 'data' else ''}")
        elif typ in (10, 11, 12):                       # a table slot, named by the code that reads it
            part, name = target(sym, addend, what)
            n = {10: 4, 11: 2, 12: 1}[typ]
            if off + n > len(img):
                errs.append(f"{what}: outside the image")
                continue
            disp = int.from_bytes(img[off:off + n], "big", signed=True)
            slot = got_lo + disp
            if not (got_lo <= slot < got_hi) or slot & 3:
                errs.append(f"{what}: names table slot {disp} outside the table")
                continue
            if part is None:
                continue
            val = word(slot)
            if val != (sym["value"] + addend) & 0xFFFFFFFF:
                errs.append(f"{what}: table slot {slot:#x} holds {val:#x}, not {name} + {addend}")
                continue
            if slot in slots and slots[slot][0] != part:
                errs.append(f"{what}: table slot {slot:#x} is named for both parts")
            slots[slot] = (part, name, val)
        elif typ in (13, 14, 15):                       # a call: PC-relative, into code
            part, name = target(sym, addend, what)
            if part is not None and part != "code":
                errs.append(f"{what}: a call to {name} in the data part")
        else:
            errs.append(f"{what}: unsupported relocation")
    for slot in range(got_lo, got_hi, 4):
        if slot not in slots:
            errs.append(f"table slot {slot:#x} (holding {word(slot):#x}) is named by no relocation: cannot classify it")
            continue
        part, name, val = slots[slot]
        add(slot, part, val, name, f"table slot {slot:#x}")
    gp = E.sec(".got.plt")
    if gp and any(img[gp["addr"]:gp["addr"] + gp["size"]]):
        errs.append(".got.plt is not all zero (no lazy binding here)")
    if errs:
        for e in errs[:20]:
            print(f"{elf}: {e}", file=sys.stderr)
        if len(errs) > 20:
            print(f"{elf}: ... and {len(errs) - 20} more", file=sys.stderr)
        os.unlink(out + ".img")
        sys.exit(f"{elf}: cannot be a ZEX2 program ({len(errs)} problems)")

    if len(img) < text_size:
        img += bytes(text_size - len(img))
    data = img[text_size:]
    while len(data) % 4:
        data.append(0)
    mem_size = (bss_end - text_size + 3) & ~3
    mem_size = max(mem_size, len(data))
    rc, rd = sorted(rel["code"]), sorted(rel["data"])
    reloc_off = text_size + len(data)
    body = bytearray(img[:text_size])
    if exports is not None:
        exp_off = syms.get("__zl_exports")
        nexp = struct.unpack(">I", body[36:40])[0]
        if exp_off is None or exp_off & 3 or nexp != len(exports) or exp_off + 4 * nexp > text_size:
            os.unlink(out + ".img")
            sys.exit(f"{elf}: no export table of {len(exports)} slots (tools/mklib.py's header)")
        bad = []
        for i, n in enumerate(exports):
            v = syms.get(n)
            s = next((t for t in E.syms if t["name"] == n and t["bind"] in (1, 2)), None)
            if v is None or s is None or s["shndx"] in (SHN_UNDEF, SHN_ABS) or s["shndx"] >= len(E.secs) \
                    or not (v < text_size or text_size < v < bss_end) or v == text_size:
                bad.append(n)
                continue
            body[exp_off + 4 * i:exp_off + 4 * i + 4] = struct.pack(">I", v)
        if bad:
            os.unlink(out + ".img")
            sys.exit(f"{elf}: exports not defined in the library: {' '.join(bad[:20])}")
        body[8:40] = struct.pack(">8I", text_size, len(data), mem_size, len(rc), len(rd), reloc_off, exp_off, nexp)
    else:
        body[8:40] = struct.pack(">8I", text_size, len(data), mem_size, len(rc), len(rd), reloc_off, stack, 0)
    table = b"".join(struct.pack(">I", r) for r in rc + rd)
    open(out, "wb").write(bytes(body) + bytes(data) + table)
    os.unlink(out + ".img")
    print(f"{out}: {'ZLB1' if exports is not None else 'ZEX2'} shared {text_size}B, data {len(data)}B, mem {mem_size}B, "
          f"{len(rc)} relocs to code, {len(rd)} to data, {len(slots)} table slots")


if __name__ == "__main__":
    main()
