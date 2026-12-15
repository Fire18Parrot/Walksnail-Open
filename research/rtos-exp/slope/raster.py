import numpy as np,sys
from PIL import Image
S='./'
tag=sys.argv[1]; t0,t1=float(sys.argv[2]),float(sys.argv[3])
raw=open(S+'s2/'+tag+'.bin','rb').read(); n=2097152
d=np.frombuffer(raw[:4*n],'<u4'); ts=np.frombuffer(raw[4*n:],'<u8').astype(float)
t=np.interp(np.arange(n),np.arange(0,n,256),ts)/1e9; t-=t[0]
a=((d>>24)&0x3f).astype(float); b=((d>>8)&0x3f).astype(float)
fs=4e6; tu=np.arange(t0,t1,1/fs); idx=np.searchsorted(t,tu,side='right')-1; x=(a+b)[idx]
# fine line-frequency search: maximise folded-profile variance
def fold(f,nb=128):
    ph=(np.arange(len(x))*f/fs)%1.0; bi=(ph*nb).astype(int)
    return np.bincount(bi,x,nb)/np.maximum(np.bincount(bi,minlength=nb),1)
best=max(np.arange(15700,15770,0.25),key=lambda f:fold(f).var())
best=max(np.arange(best-0.3,best+0.3,0.01),key=lambda f:fold(f).var())
prof=fold(best); print('line freq %.2f Hz, folded profile:'%best, ' '.join(f'{v:.0f}' for v in prof[::4]))
# raster: rows = lines, 64 px per line (period 4e6/best samples)
spl=fs/best; nl=int(len(x)/spl)-1; W=64
rows=np.array([np.interp(np.linspace(0,spl,W,endpoint=False)+k*spl+np.argmin(prof)*spl/128,np.arange(len(x)),x) for k in range(nl)])
# frame period: field = 262.5 lines; look for vertical blanking as periodic row-mean pattern
rm=rows.mean(1); rm-=rm.mean(); sp=np.abs(np.fft.rfft(rm))**2; fr=np.fft.rfftfreq(len(rm),1/best)
m=(fr>20)&(fr<80); print('row-mean strongest 20-80 Hz: %.2f Hz'%fr[m][sp[m].argmax()])
def save(img,name):
    lo,hi=np.percentile(img,1),np.percentile(img,99); im=np.clip((img-lo)/(hi-lo+1e-9),0,1)
    Image.fromarray((im*255).astype(np.uint8)).resize((img.shape[1]*8,img.shape[0]*2),Image.NEAREST).save(name); print('saved',name,img.shape)
L=525
nf=nl//L
fr_img=rows[:nf*L].reshape(nf,L,W)
save(rows[:1100],S+f'{tag}_lines.png')
save(fr_img.mean(0),S+f'{tag}_frame_avg.png')
save(fr_img[0],S+f'{tag}_frame0.png')
