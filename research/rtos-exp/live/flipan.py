import struct,sys
S='./flip/'
recs=[];labels=[]
for tag in sys.argv[1:]:
    d=open(S+tag+'.bin','rb').read(); idx=[l.rstrip('\n') for l in open(S+tag+'.idx') if not l.startswith('TIMEOUT')]
    R=0x2100
    for k in range(len(d)//R): recs.append(d[k*R:(k+1)*R]); labels.append(idx[k])
known={0x408,0x40c,0x410}
base=set()
for lab,r in zip(labels,recs):
    if lab=='':
        for i in range(512):
            if struct.unpack_from('<I',r,0x100+16*i+8)[0]: base.add((4*i)&~0x200 if 4*i>=0x600 else 4*i)
print(len(recs),'runs; baseline-active words:',sorted(hex(b) for b in base))
hits=0
for lab,r in zip(labels,recs):
    rounds=struct.unpack_from('<I',r,20)[0]; nw=struct.unpack_from('<I',r,16)[0]
    fast=[];new=[]
    for i in range(512):
        first,last,ch,tg=struct.unpack_from('<4I',r,0x100+16*i); o=4*i; m=o-0x200 if o>=0x600 else o
        if not ch: continue
        if ch>rounds/3 and m not in known: fast.append((hex(o),ch))
        if m not in base: new.append((hex(o),ch,hex(tg)))
    wroff=struct.unpack_from('<I',r,0x40)[0] if nw else None
    new=[x for x in new if wroff is None or int(x[0],16) not in (wroff, wroff+0x200)]
    if fast or new: hits+=1; print(f'{lab:22s} r={rounds:3d} fast={fast} new={new[:6]}')
print('runs with something new:',hits)
