import numpy as np,sys
from PIL import Image
S='./'
tag=sys.argv[1]; t0,t1=float(sys.argv[2]),float(sys.argv[3]); fl=15734.5
raw=open(S+sys.argv[4]+'/'+tag+'.bin','rb').read(); n=2097152
d=np.frombuffer(raw[:4*n],'<u4'); ts=np.frombuffer(raw[4*n:],'<u8').astype(float)
t=np.interp(np.arange(n),np.arange(0,n,256),ts)/1e9; t-=t[0]
x=(((d>>24)&0x3f)+((d>>8)&0x3f)).astype(float)
fs=4e6; tu=np.arange(t0,t1,1/fs); x=x[np.searchsorted(t,tu,side='right')-1]
spl=fs/fl; W=48
ph=(np.arange(len(x))*fl/fs)%1; prof=np.bincount((ph*W).astype(int),x,W)/np.bincount((ph*W).astype(int),minlength=W)
start=(np.argmax(prof)-W//6)%W                      # put the blanking pulse near the left edge
nl=int(len(x)/spl)-2
rows=np.array([np.interp(np.arange(W)*spl/W+k*spl+start*spl/W,np.arange(len(x)),x) for k in range(nl)])
# field search: fold row means at period P lines and pick the P near 262.5 with most structure
rm=rows.mean(1)
def ff(P,nb=64):
    ph=(np.arange(len(rm))/P)%1; bi=(ph*nb).astype(int); return np.bincount(bi,rm,nb)/np.maximum(np.bincount(bi,minlength=nb),1)
P=float(sys.argv[5]) if len(sys.argv)>5 else max(np.arange(255,270,0.05),key=lambda p:ff(p).var()); print('field period %.2f lines (%.3f Hz)'%(P,fl/P))
# build field stack: resample each field to 263 rows
nf=int(len(rows)/P)-1; fields=[]
for k in range(nf):
    r0=k*P; fields.append(np.array([rows[min(int(r0+i),len(rows)-1)] for i in range(263)]))
fields=np.array(fields)
def save(img,name):
    lo,hi=np.percentile(img,2),np.percentile(img,98); im=np.clip((img-lo)/(hi-lo+1e-9),0,1)
    Image.fromarray((im*255).astype(np.uint8)).resize((img.shape[1]*10,img.shape[0]*2),Image.BILINEAR).save(name); print('saved',name)
save(fields.mean(0),S+f'{sys.argv[4]}_{tag}_field_avg.png')
save(np.hstack(list(fields[:6])),S+f'{sys.argv[4]}_{tag}_fields.png')
avg=fields.mean(0); act=avg[:, W//3:]                     # columns after the blanking pulse
rmean=act.mean(1); print('row means of active video, 263 rows in 16 chunks:')
print('  ', ' '.join(f'{v:.1f}' for v in [rmean[i*16:(i+1)*16].mean() for i in range(17)]))
np.save(S+f'{sys.argv[4]}_{tag}_avg.npy', avg)
prof=ff(P,263); print('field-folded row mean (263 rows, every 8th):', ' '.join(f'{v:.1f}' for v in prof[::8]))
