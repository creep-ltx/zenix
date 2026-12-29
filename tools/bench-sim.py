#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""A linked Zenix program in Musashi's 68020 (the Python package machine68k, not needed for anything else):
    tools/bench-sim.py build/bench.uelf [ARGUMENTS]
for bench (docs/d136-bench.md 6): a dozen system calls answered here, the E-clock made from the cycles at 14.18 MHz.
Its figures are no Amiga's (no wait states, no chip bus): it shows that the program runs, that its answers are right
and that the engine measures, in a minute and without an emulator. Status 77: machine68k is not installed."""
import sys, struct
try:
    import machine68k
    from machine68k import CPUType
except ImportError:
    print("bench-sim: machine68k is not installed"); sys.exit(77)
el=open(sys.argv[1],'rb').read()
m=machine68k.Machine(CPUType.M68020,8192); mem,cpu=m.mem,m.cpu
phoff,=struct.unpack('>I',el[28:32]); n,=struct.unpack('>H',el[44:46]); entry,=struct.unpack('>I',el[24:28])
BASE=0x10000
top=0
for i in range(n):
    t,o,v,p,fs,ms,fl,al=struct.unpack('>8I',el[phoff+i*32:phoff+i*32+32])
    if t!=1: continue
    for k in range(ms): mem.w8(BASE+v+k, el[o+k] if k<fs else 0)
    top=max(top,BASE+v+ms)
shoff,=struct.unpack('>I',el[32:36]); sn,=struct.unpack('>H',el[48:50])
for i in range(sn):
    h=struct.unpack('>10I',el[shoff+i*40:shoff+i*40+40])
    if h[1]!=4: continue
    tgt=struct.unpack('>10I',el[shoff+h[7]*40:shoff+h[7]*40+40])
    if not tgt[2]&2: continue
    for o in range(h[4],h[4]+h[5],12):
        a,inf,ad=struct.unpack('>3I',el[o:o+12])
        if inf&255==1: mem.w32(BASE+a,(mem.r32(BASE+a)+BASE)&0xffffffff)
heap=(top+0xffff)&~0xffff
H=0x500
# the trap: store d0-d3 at H, set flag, spin until python answers
code=bytes.fromhex('48f8000f0500' '21fc000000010510' '4ab80510' '66fa' '20380500' '4e73')
for i,b in enumerate(code): mem.w8(0x600+i,b)
for v in range(2,64): mem.w32(v*4,0x700)
mem.w32(32*4,0x600); mem.w16(0x700,0x4e72); mem.w16(0x702,0x2700)
SP=0x7f0000
argv = ['bench'] + sys.argv[2:]
p=0x7f1000; ptrs=[]
for a in argv:
    ptrs.append(p)
    for c in a.encode()+b'\0': mem.w8(p,c); p+=1
av=0x7f4000
for i,q in enumerate(ptrs+[0,0]): mem.w32(av+i*4,q)
mem.w32(SP,len(argv)); mem.w32(SP+4,av); mem.w32(SP+8,av+len(ptrs)*4)
mem.w32(0,SP); mem.w32(4,BASE+entry); cpu.pulse_reset()
cyc=0; free=heap; status=1
while True:
    cyc+=cpu.execute(200).cycles
    pc=cpu.r_pc()
    if 0x700<=pc<0x708: print('bench-sim: an exception'); break
    if mem.r32(0x510)!=1: continue
    d=[mem.r32(H+i*4) for i in range(4)]; r=(-38)&0xffffffff
    if d[0]==36: r=(cyc//20)&0xffffffff
    elif d[0]==1: status=d[1]&255; break
    elif d[0]==2:
        sys.stdout.write(''.join(chr(mem.r8(d[2]+i)) for i in range(d[3]))); sys.stdout.flush(); r=d[3]
    elif d[0]==18: r=free; free+=(d[1]+63)&~63
    elif d[0]==19: r=0
    elif d[0]==22: mem.w32(d[1],1<<20); mem.w32(d[1]+4,0); r=0
    mem.w32(H,r); mem.w32(0x510,0)
sys.stdout.flush(); sys.exit(status)
