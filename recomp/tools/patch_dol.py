#!/usr/bin/env python3
"""patch_dol.py ORIGINAL_DOL WIICOMPILED_DIR MAP.txt OUT_DOL

Make the private main.dol copy used for the recomp. Edits are data-driven, listed here:
 1. HomeButton::Init always takes the game's own no-HOME-menu path (homebutton.rso is not translated).
 2. Direct hardware-register reads/writes (not the GX FIFO) in functions the runtime does not replace
    become 'li rD,0' / 'nop', since the runtime has no device behind them.
 3. Two numbers in the middle of functions are read from unused memory, where natives put them for mods."""
import struct,re,sys,os
SRC,WII,MAP,OUT=sys.argv[1:5]
D=bytearray(open(SRC,'rb').read())
o=struct.unpack('>18I',D[0:72]);a=struct.unpack('>18I',D[72:144]);s=struct.unpack('>18I',D[144:216])
def off(A):
    i=[i for i in range(18) if a[i]<=A<a[i]+s[i]][0]; return o[i]+A-a[i]
def rd(A): return struct.unpack('>I',D[off(A):off(A)+4])[0]
def wr(A,v): D[off(A):off(A)+4]=struct.pack('>I',v)
wr(0x80065AF8,0x480000F0)
# r2 is 0x80820DA0, and nothing uses 0x8081EDD8 to 0x8081EDDF, between two parts of .sdata2.
def cell(r,A): return 0x80020000|r<<21|(A-0x80820DA0)&0xffff    # lwz r,A(r2)
def was(A,*v): assert tuple(rd(A+4*i) for i in range(len(v)))==v, hex(A)
was(0x8081EDD8,0,0)
# The cost of a three-star shop, 1000 (FsModBuildings).
for A,r in (0x800EACE4,4),(0x800FCA8C,31),(0x8015CEE0,3),(0x80160E8C,4):
    was(A,0x380003E8|r<<21); wr(A,cell(r,0x8081EDD8))
wr(0x8081EDD8,1000)
# How much stock a rival has to hold before a computer player sells its own to spite them, 99 (FS_CpuSellStock). The new
# steps do the same: nobody holds any if r7, the rival, isn't 0 to 3.
was(0x800A3B9C,0x2C070000,0x4180000C,0x2C070004,0x4180000C,0x38000000,0x4800000C,0x7C662A14,0x80030014,0x2C000063,0x4180008C)
for i,v in enumerate((0x28070004,0x408000AC,0x7C662A14,0x80030014,cell(3,0x8081EDDC),0x7C001800,0x41800098,0x60000000,0x60000000,0x60000000)):
    wr(0x800A3B9C+4*i,v)
wr(0x8081EDDC,99)
natives=set()
R=open(os.path.join(WII,'runtime/include/guest_abi/guest_versions.inc')).read()
for p,q,sg,d in re.findall(r'FortuneStreetUsa, (\w{8}), (\w{8}), ([+-])0x(\w+)',R):
    if p==q: natives.add(int(p,16)+(1 if sg=='+' else -1)*int(d,16))
m=sorted((int(l.split()[0],16),l.split(None,1)[1].strip()) for l in open(MAP))
sx=lambda v:(v&0x7fff)-(v&0x8000)
LD={32,33,34,35,40,41,42,43};ST={36,37,38,39,44,45}
n=0;rep={}
for k,(f,name) in enumerate(m):
    if f<0x80007480 or f in natives: continue
    e=m[k+1][0] if k+1<len(m) else f
    reg={}
    for x in range(f,min(e,0x8040d940),4):
        w=rd(x);op=w>>26;d=(w>>21)&31;ra=(w>>16)&31;im=sx(w&0xffff)
        if op==15 and ra==0: reg[d]=(w&0xffff)<<16; continue
        if op in LD|ST and ra in reg:
            v=(reg[ra]+im)&0xffffffff
            if (v>>16) in(0xCC00,0xCD00,0xCD80) and v!=0xCC008000 and (reg[ra]>>16) in (0xCC00,0xCD00,0xCD80,0xCC01) and not 0xCC008000<v<0xCC009000:
                wr(x,0x38000000|d<<21 if op in LD else 0x60000000); n+=1; rep.setdefault(name[:40],[]).append('%X'%(v))
        if op==14:
            if ra in reg: reg[d]=(reg[ra]+im)&0xffffffff
            else: reg.pop(d,None)
        elif op in LD: reg.pop(d,None)
        elif op in(31,20,21): reg.pop(ra,None) if op!=31 else None
open(OUT,'wb').write(D)
print(n,'hardware accesses neutralised'); 
for k,v in rep.items(): print(' ',k,sorted(set(v))[:5])
