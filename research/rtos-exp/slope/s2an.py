import numpy as np,sys
S='./s2/'
def load(tag):
    raw=open(S+tag+'.bin','rb').read(); n=2097152
    d=np.frombuffer(raw[:4*n],'<u4'); ts=np.frombuffer(raw[4*n:],'<u8').astype(float)
    t=np.interp(np.arange(n), np.arange(0,n,256), ts)/1e9; t-=t[0]
    return d,t
for tag in sys.argv[1:]:
    d,t=load(tag); a=((d>>24)&0x3f).astype(float); b=((d>>8)&0x3f).astype(float)
    # hold window: where the LO is our value the gain behaviour changes; find via rate of changes per 1 ms
    rate=np.diff(t[::256]); 
    # uniform resample at 4 MHz using last-value
    fs=4e6; tu=np.arange(0,t[-1],1/fs); idx=np.searchsorted(t,tu,side='right')-1; x=(a+b)[idx]
    # segment spectrum per 50 ms chunks to see where the line tone lives
    out=[]
    for k in range(int(t[-1]/0.05)):
        seg=x[int(k*0.05*fs):int((k+1)*0.05*fs)]; seg=seg-seg.mean(); n=len(seg)
        sp=np.abs(np.fft.rfft(seg*np.hanning(n)))**2; fr=np.fft.rfftfreq(n,1/fs)
        m=(fr>15000)&(fr<16500); loc=(fr>10000)&(fr<21000)
        out.append((round(fr[m][sp[m].argmax()],0), round(sp[m].max()/np.median(sp[loc]),0)))
    print(tag, 'reads/us %.2f'%(len(t)/t[-1]/1e6), 'per-50ms (line Hz, strength):', out)
