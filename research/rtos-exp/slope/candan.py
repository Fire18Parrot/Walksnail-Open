import numpy as np,glob
S='./cand/'
fields={'b0':(0,0x3f),'b1':(8,0x3f),'b2':(16,0x3f),'b3':(24,0x3f),'lo16':(0,0xffff),'hi16':(16,0xffff),'w':(0,0xffffffff)}
for f in sorted(glob.glob(S+'*.bin')):
    raw=open(f,'rb').read(); n=1048576
    d=np.frombuffer(raw[:4*n],'<u4').astype(np.int64); ts=np.frombuffer(raw[4*n:],'<u8').astype(float)
    t=np.interp(np.arange(n),np.arange(0,n,256),ts)/1e9; t-=t[0]
    fs=4e6; tu=np.arange(0,t[-1],1/fs); idx=np.searchsorted(t,tu,side='right')-1
    res=[]
    for name,(sh,mk) in fields.items():
        x=((d>>sh)&mk).astype(float)
        if x.std()==0: continue
        xc=np.flatnonzero(np.diff(x))
        gap=np.median(np.diff(t[xc]))*1e6 if len(xc)>3 else 0
        y=x[idx]; y=y-y.mean(); m=len(y)
        sp=np.abs(np.fft.rfft(y*np.hanning(m)))**2; fr=np.fft.rfftfreq(m,1/fs)
        bnd=(fr>15700)&(fr<15770); loc=(fr>12000)&(fr<20000)
        h=[sp[(fr>k*15734-30)&(fr<k*15734+30)].max()/np.median(sp[(fr>k*15734-3000)&(fr<k*15734+3000)]) for k in (1,3,6,10)]
        res.append(f'{name}: chg {len(xc)} gap {gap:.1f}us tone {h[0]:.0f} h3 {h[1]:.0f} h6 {h[2]:.0f} h10 {h[3]:.0f}')
    print(f.split('/')[-1][:-4], ' | '.join(res))
