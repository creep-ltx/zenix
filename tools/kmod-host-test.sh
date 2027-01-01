#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DESIGN D68 (docs/d68-debugger-on-demand.md section 11): the debugger's kernel part on the PC.
#  - the build's /lib/zdb/dbg.kmod: its BLAKE2s-256 and its length are the ones in kernel.bin (kmod_pin), its magic
#    ZKMD, every relocation inside the image; the same for D105's /lib/fpu/fpsp040.kmod and fpsp060.kmod;
#  - the same file in the kernel for a ZenixFS root (kernel-zfs, whose symbols lie elsewhere): its pin too, and the part
#    with that kernel's words put in is byte for byte the part linked against that kernel;
#  - tools/mkkmod.py --check refuses each kind of part it is there to refuse, naming the symbol: a tail call into the
#    kernel (PC-relative: built without -fno-optimize-sibling-calls), a reference into a span given back at boot (kmain,
#    .zinit), a symbol the kernel does not define, a global the part defines (it would shadow the kernel's), writable
#    data in the image; and accepts the build's own part.
# ZENIX_BUILD names the build directory (default build), which must hold kernel.elf, dbgmod.elf and dbg.kmod (make).
cd "$(dirname "$0")/.." || exit 1
B=${ZENIX_BUILD:-build}
P=${TOOLPREFIX:-$(command -v m68k-elf-gcc >/dev/null && echo m68k-elf- || echo "$HOME/opt/m68k-elf/bin/m68k-elf-")}
export TOOLPREFIX=$P
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-kmod.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
fail=0
for f in kernel.elf kernel.bin kernel-zfs.elf kernel-zfs.bin dbgmod.o dbgmod.elf dbg.kmod fpsp040.kmod fpsp060.kmod; do
    [ -f "$B/$f" ] || { echo "FAIL $B/$f missing (make)"; exit 1; }
done
python3 - "$B" "$P" <<'PY' || fail=1
import hashlib, struct, subprocess, sys
b, p = sys.argv[1], sys.argv[2]
import os, tempfile
def pin(e): return next(int(l.split()[0], 16) for l in subprocess.run([p + "nm", b + "/" + e], capture_output=True, text=True,
                                                        check=True).stdout.splitlines() if l.endswith(" kmod_pin"))
kernels = [(n, open(b + "/" + n + ".bin", "rb").read(), pin(n + ".elf")) for n in ("kernel", "kernel-zfs")]
ok = True
def check(c, what):
    global ok
    print(("PASS " if c else "FAIL ") + what)
    ok &= bool(c)
for i, f in enumerate(("dbg.kmod", "fpsp040.kmod", "fpsp060.kmod")):     # (the order of kernel.h's KMOD_*)
    m = open(b + "/" + f, "rb").read()
    for n, k, a in kernels:
        a += 36 * i
        check(k[a:a + 32] == hashlib.blake2s(m, digest_size=32).digest(), "%s.bin carries %s's BLAKE2s-256" % (n, f))
        check(struct.unpack(">I", k[a + 32:a + 36])[0] == len(m), "%s.bin carries %s's length (%d)" % (n, f, len(m)))
    check(m[4:8] == b"ZKMD", "%s: the part's magic is ZKMD (never taken for a program)" % f)
    img, mem, n, ro = struct.unpack(">IIII", m[8:24])
    rel = struct.unpack(">%dI" % n, m[ro:ro + 4 * n])
    nk = sum(r & 1 for r in rel)
    alt = struct.unpack(">%dI" % nk, m[ro + 4 * n:ro + 4 * n + 4 * nk])
    check(ro == img and ro + 4 * n + 4 * nk == len(m) and struct.unpack(">I", m[28:32])[0] == nk and mem >= img and all((r & ~1) + 4 <= img for r in rel),
          "%s: every relocation inside the image (%d, %d of them to the kernel)" % (f, n, nk))
    with tempfile.TemporaryDirectory() as t:            # (the kernel's own code: kernel/dbg.c kmod_load, KERNEL_ZFSD)
        o = b + "/" + ("dbgmod.o" if i == 0 else f[:7] + ".o")
        subprocess.run([p + "gcc", "-m68020-60", "-msoft-float", "-nostdlib", "-nostartfiles", "-T", "link/kmod.ld", "-Wl,--build-id=none",
                        "-Wl,-e," + ("dbgmod_entry" if i == 0 else "fpspmod_entry"), "-Wl,--just-symbols=" + b + "/kernel-zfs.elf",
                        o, "-o", t + "/e"], check=True, stderr=subprocess.DEVNULL)
        subprocess.run([p + "objcopy", "-O", "binary", t + "/e", t + "/b"], check=True)
        want = open(t + "/b", "rb").read()
    got, j = bytearray(m[:img]), 0
    for r in rel:
        if r & 1:
            got[r & ~1:(r & ~1) + 4] = struct.pack(">I", alt[j]); j += 1
    check(len(want) > 32 and got[32:len(want)] == want[32:], "%s: in kernel-zfs it is the part linked against kernel-zfs" % f)
sys.exit(0 if ok else 1)
PY
CF="-m68020-60 -msoft-float -ffreestanding -fno-builtin -nostdlib -Os -Ikernel"
hdr='__asm__(".section .text.start,\"ax\"\n\tbra.w dbgmod_entry\n\t.long 0x5a455845\n\t.space 24\n\t.text");'
case_() {   # NAME EXPECT(ok|refused) PATTERN CFLAGS-EXTRA C-BODY
    local name=$1 want=$2 pat=$3 extra=$4 body=$5
    printf '#define DBGMOD\n#include "kernel.h"\n%s\n%s\n' "$hdr" "$body" > "$T/$name.c"
    if ! "${P}gcc" $CF $extra -c "$T/$name.c" -o "$T/$name.o" 2>"$T/$name.cc" ||
       ! "${P}gcc" -m68020-60 -nostdlib -nostartfiles -T link/kmod.ld -Wl,--build-id=none -Wl,-q \
            -Wl,--just-symbols="$B/kernel.elf" "$T/$name.o" -o "$T/$name.elf" 2>>"$T/$name.cc"; then
        if [ "$want" = undefined ] && grep -q "undefined reference" "$T/$name.cc"; then
            echo "PASS $name: refused (the link: undefined reference)"; return; fi
        echo "FAIL $name: the case does not build"; cat "$T/$name.cc"; fail=1; return
    fi
    out=$(python3 tools/mkkmod.py --check "$B/kernel.elf" "$T/$name.o" "$T/$name.elf" 2>&1); st=$?
    if [ "$want" = ok ]; then
        [ $st = 0 ] && echo "PASS $name: accepted" || { echo "FAIL $name: refused: $out"; fail=1; }
    elif [ $st != 0 ] && echo "$out" | grep -q -- "$pat"; then
        echo "PASS $name: refused ($(echo "$out" | grep -m1 -- "$pat" | sed 's/^ *//'))"
    else
        echo "FAIL $name: not refused as expected ($pat): $out"; fail=1
    fi
}
entry='static const struct dbgops o; const struct dbgops *dbgmod_entry(void); const struct dbgops *dbgmod_entry(void) { return &o; }'
case_ plain ok '' '' "$entry"
case_ tailcall refused 'PC-relative reference into the kernel' '' \
    "$entry __attribute__((used)) static void u(struct proc *p) { if (p) proc_cont(p); }"
# a function of the boot span (.zinit), read from the kernel (kmain today)
zf=$("${P}objdump" -t "$B/kernel.elf" | awk '$2 == "g" && $4 == ".zinit" && $3 == "F" && $6 !~ /^\./ { print $6; exit }')
case_ span refused 'inside a span' '' "$entry __asm__(\".section .rodata\\n\\t.long $zf\\n\\t.text\");"
case_ notkernel undefined '' '' "$entry void no_such_kernel_fn(void); static int r(void) { no_such_kernel_fn(); return 0; } int (*rr)(void) = r;"
case_ shadow refused 'a global the part defines' '' "$entry u8 ndbg;"
case_ data refused 'writable data in the image' '' "$entry static int counter = 5; int *cp(void); int *cp(void) { return &counter; }"
python3 tools/mkkmod.py --check "$B/kernel.elf" "$B/dbgmod.o" "$B/dbgmod.elf" >/dev/null 2>&1 && echo "PASS the build's part: accepted" ||
    { echo "FAIL the build's part refused"; fail=1; }
[ $fail = 0 ] && echo "kmod-host-test: ok"
exit $fail
