#!/usr/bin/env python3
"""Add function starts the symbol table misses: code only reached through pointers.

find_functions.py main.dol MAP.txt GENERATED_FUNCTIONS_DIR   (updates MAP.txt in place)
Run it after a first translation, then translate again."""
import struct,sys,bisect,re,glob,os
DOL,MAP,GEN=sys.argv[1:4]
D=open(DOL,'rb').read()
o=struct.unpack('>18I',D[0:72]);a=struct.unpack('>18I',D[72:144]);s=struct.unpack('>18I',D[144:216])
sec=[(a[i],s[i],o[i],i<7) for i in range(18) if s[i]]
W={}
for A,S,O,t in sec:
    for k,w in enumerate(struct.unpack('>%dI'%(S//4),D[O:O+S//4*4])): W[A+4*k]=w
text=[(A,A+S) for A,S,O,t in sec if t]
T0,T1=max(text,key=lambda x:x[1]-x[0])
known=set(int(l.split()[0],16) for l in open(MAP))
# starts the translator already discovered
for f in glob.glob(os.path.join(GEN,'*.cpp')):
    m=re.search(r'(8[0-9A-Fa-f]{7})',os.path.basename(f))
    if m: known.add(int(m[1],16))
KS=sorted(known)
sx=lambda v,b:(v^(1<<(b-1)))-(1<<(b-1))
data=set();code=set();mat=[]
for A,S,O,t in sec:
    if not t:
        for x in range(A,A+S//4*4,4):
            if T0<=W[x]<T1 and W[x]%4==0: data.add(W[x])
# calls + address materialisation
hi={}
for x in range(T0,T1,4):
    w=W[x];op=w>>26
    if op==18:
        t=(sx(w&0x3fffffc,26)+(0 if w&2 else x))
        if w&1 and T0<=t<T1: code.add(t)
    elif op==15 and (w>>16)&31==0: hi[(w>>21)&31]=((w&0xffff)<<16,x)
    elif op==14:
        r=(w>>16)&31
        if r in hi and x-hi[r][1]<160:
            v=(hi[r][0]+sx(w&0xffff,16))&0xffffffff
            if T0<=v<T1 and v%4==0: code.add(v)
            elif v in W: mat.append((x,v))
for A,S,O,t in sec:
    if A in(0x8040D940,0x8040DE80):
        for x in range(A,A+S,4):
            if T0<=W[x]<T1: code.add(W[x])
labels=set()
import bisect as _b
_m=sorted(mat)
def table_labels(f,e):
    L=set()
    for x,v in _m[_b.bisect_left(_m,(f,0)):_b.bisect_left(_m,(e,0))]:
        n=0
        while v in W and f<W[v]<e and W[v]%4==0 and n<2000: L.add(W[v]); v+=4; n+=1
    return L
def reach(st,end):
    seen=set();st=[st];sw=False
    while st:
        x=st.pop()
        while x<end and x not in seen:
            seen.add(x);w=W[x];op=w>>26
            if op==18 and not w&1:
                t=sx(w&0x3fffffc,26)+x
                if t not in seen: st.append(t)
                break
            if op==16 and not w&1: st.append(sx(w&0xfffc,16)+x)
            if op==19:
                xo=(w>>1)&1023;bo=(w>>21)&31
                if xo in(16,528) and not w&1:
                    if xo==528: sw=True
                    if bo&20==20: break
                if xo==50: break
            x+=4
    return seen,sw
new=[]
cand=sorted((data|code)-known)
for t in cand:
    i=bisect.bisect_right(KS,t)-1; f=KS[i]; e=KS[i+1] if i+1<len(KS) else T1
    seen,sw=reach(f,e)
    if t in seen: continue
    p=W.get(t-4,0); q=W[t]
    if q==0: continue
    ended = p in(0x4e800020,0,0x4e800420,0x4c000064) or (p>>26)==18 and not p&1
    if not ended: continue
    if sw and t not in code and t in table_labels(f,e): continue
    new.append(t); KS.insert(i+1,t); known.add(t)
print(len(cand),'candidates',len(new),'new')
rows=open(MAP).read().rstrip('\n').splitlines()+['%08x func_%08X'%(t,t) for t in new]
rows.sort(key=lambda l:int(l.split()[0],16))
open(MAP,'w').write('\n'.join(rows)+'\n')
