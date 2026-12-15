# live_sim.py CAPTURE [sign]: what a live receiver would show. Line rate from the capture itself, vertical
# sync from the field fold, then every field drawn from its own samples only (no averaging over frames).
import numpy as np,sys
from PIL import Image
S='./'
path=sys.argv[1]; sign=float(sys.argv[2]) if len(sys.argv)>2 else 1
raw=open(path,'rb').read(); n=(len(raw)//(8*64+8))*64
a=np.frombuffer(raw[:8*n],'<u4').reshape(n,2).astype(np.int64); ts=np.frombuffer(raw[8*n:8*n+8*(n//64)],'<u8').astype(float)
t=np.interp(np.arange(n),np.arange(0,n,64),ts)/1e9; t-=t[0]
x=sign*(((a[:,0]>>24)&0x3f)+((a[:,1]>>24)&0x3f)+((a[:,1]>>8)&0x3f)).astype(float)
# events: first read after any change; value = new value, time = read time
ev=np.flatnonzero(np.diff(x))+1; te,xe=t[ev],x[ev]
def score(fl):
    m=t<0.4; ph=(t[m]*fl)%1; bi=(ph*96).astype(int)
    p=np.bincount(bi,x[m],96)/np.maximum(np.bincount(bi,minlength=96),1); return p.var()
fl=max(np.arange(15728,15742,0.05),key=score); fl=max(np.arange(fl-0.06,fl+0.06,0.002),key=score)
ph=(t*fl)%1; prof=np.bincount((ph*96).astype(int),x,96)/np.bincount((ph*96).astype(int),minlength=96)
h0=(np.argmax(np.abs(prof-np.median(prof)))/96)              # blanking phase
line=t*fl-h0; li=np.floor(line).astype(np.int64)
rm=np.bincount(li%525,x,525)/np.maximum(np.bincount(li%525,minlength=525),1)
hp=rm-np.convolve(np.r_[rm[-6:],rm,rm[:6]],np.ones(13)/13,'valid')
vs=int(min(range(525),key=lambda r:hp[r]+hp[(r+262)%525]))
W=48; H=240
def field(k, src_t, src_x, hold):
    # field k starts at line vs + 10 + 262.5*k (integer part); returns H x W
    L0=vs+10+int(262.5*k); out=np.full((H,W),np.nan)
    lt=src_t*fl-h0
    lo=np.searchsorted(lt,L0); hi=np.searchsorted(lt,L0+H)
    if hi-lo<10: return None
    lt_s,x_s=lt[lo:hi],src_x[lo:hi]
    r=np.floor(lt_s).astype(int)-L0; c=((lt_s-np.floor(lt_s))*W).astype(int)
    s=np.bincount(r*W+c,x_s,H*W); cnt=np.bincount(r*W+c,minlength=H*W)
    g=(s/np.maximum(cnt,1)).reshape(H,W); cnt=cnt.reshape(H,W)
    for i in range(H):                                       # fill empty cells along the line
        ok=cnt[i]>0
        if ok.sum()>=2: g[i]=np.interp(np.arange(W),np.flatnonzero(ok),g[i][ok],period=W)
    return g
out=[]
for k in range(0,int(t[-1]*59.94)-2):
    f=field(k,t,x,True)
    if f is not None: out.append(f)
out=np.array(out); print(path.split('/')[-1],'line %.3f Hz, %d fields'%(fl,len(out)))
np.save(path[:-4]+'_fields.npy',out)
def save(img,name):
    img=img[:, W//6:]
    lo,hi=np.percentile(img,1),np.percentile(img,99); u=np.clip((img-lo)/(hi-lo+1e-9),0,1)
    Image.fromarray((u*255).astype(np.uint8)).resize((320,240),Image.BICUBIC).save(name)
tag=path.split('/')[-1][:-4]
for k in (0,1,40,80): save(out[k],S+f'live_{tag}_f{k}.png')
save(out[:4].mean(0),S+f'live_{tag}_avg4.png')
row=np.hstack([np.array(Image.open(S+f'live_{tag}_f{k}.png')) for k in (0,40,80)]+[np.array(Image.open(S+f'live_{tag}_avg4.png'))])
Image.fromarray(row).save(S+f'live_{tag}_strip.png')
