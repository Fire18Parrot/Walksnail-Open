import numpy as np,sys
from PIL import Image
# recon.py DIR TAG [W]: accumulate every sample into a 525-line x W frame grid at the measured NTSC timing
S='./'
d_,tag=sys.argv[1],sys.argv[2]; W=int(sys.argv[3]) if len(sys.argv)>3 else 160
raw=open(S+d_+'/'+tag+'.bin','rb').read(); n=(len(raw)//(4*256+8))*256
d=np.frombuffer(raw[:4*n],'<u4'); ts=np.frombuffer(raw[4*n:4*n+8*(n//256)],'<u8').astype(float)
if len(ts)<n//256 or ts[-1]==0:                     # truncated file: stamps missing -> skip
    print(tag,'no timestamps'); sys.exit()
t=np.interp(np.arange(n),np.arange(0,n,256),ts)/1e9; t-=t[0]
x=(((d>>24)&0x3f)+((d>>8)&0x3f)).astype(float)
def score(fl):                                      # line fold contrast on a 0.3 s subset
    m=t<0.3; ph=(t[m]*fl)%1; bi=(ph*64).astype(int)
    p=np.bincount(bi,x[m],64)/np.maximum(np.bincount(bi,minlength=64),1); return p.var()
fl=max(np.arange(15725,15745,0.05),key=score); fl=max(np.arange(fl-0.06,fl+0.06,0.002),key=score)
line=t*fl; li=np.floor(line).astype(np.int64); ph=line-li
row=li%525; col=np.minimum((ph*W).astype(int),W-1)
g=np.bincount(row*W+col,x,525*W)/np.maximum(np.bincount(row*W+col,minlength=525*W),1)
img=g.reshape(525,W)
# interlace: field A = even frame lines, field B = odd; NTSC frame of 525 lines = two 262.5-line fields
np.save(S+f'{d_}_{tag}_frame.npy',img); print(tag,'line %.3f Hz, %.2f s, %d samples'%(fl,t[-1],n))
