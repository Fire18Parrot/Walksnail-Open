# live_replay.py CAPTURE SIGN OUT.gif: per-field rendering as a live viewer would do it. Only samples taken while the
# receiver is live (an AGC update within the last 12 us) are used; cells a field misses keep the previous field's value.
import numpy as np,sys
from PIL import Image
path,sign,out=sys.argv[1],float(sys.argv[2]),sys.argv[3]
raw=open(path,'rb').read(); n=(len(raw)//(8*64+8))*64
a=np.frombuffer(raw[:8*n],'<u4').reshape(n,2).astype(np.int64); ts=np.frombuffer(raw[8*n:8*n+8*(n//64)],'<u8').astype(float)
t=np.interp(np.arange(n),np.arange(0,n,64),ts)/1e9; t-=t[0]
x=sign*(((a[:,0]>>24)&0x3f)+((a[:,1]>>24)&0x3f)+((a[:,1]>>8)&0x3f)).astype(float)
evi=np.flatnonzero(np.diff(x))+1; te=t[evi]
k=np.searchsorted(te,t,side='right')-1; since=t-np.where(k>=0,te[np.maximum(k,0)],-1)
live=since<12e-6
def score(fl):
    m=(t<0.4)&live; ph=(t[m]*fl)%1; bi=(ph*96).astype(int)
    p=np.bincount(bi,x[m],96)/np.maximum(np.bincount(bi,minlength=96),1); return p.var()
fl=max(np.arange(15728,15742,0.05),key=score); fl=max(np.arange(fl-0.06,fl+0.06,0.002),key=score)
ph=(t[live]*fl)%1; prof=np.bincount((ph*96).astype(int),x[live],96)/np.maximum(np.bincount((ph*96).astype(int),minlength=96),1)
h0=np.argmax(np.abs(prof-np.median(prof)))/96
lt=t*fl-h0; li=np.floor(lt).astype(np.int64)
m=live; rm=np.bincount(li[m]%525,x[m],525)/np.maximum(np.bincount(li[m]%525,minlength=525),1)
hp=rm-np.convolve(np.r_[rm[-6:],rm,rm[:6]],np.ones(13)/13,'valid'); vs=int(min(range(525),key=lambda r:hp[r]+hp[(r+262)%525]))
W,H=40,240
img=np.full((H,W),np.nan); frames=[]
lo_,hi_=np.percentile(x[live],2),np.percentile(x[live],98)
for f in range(int(t[-1]*59.94)-1):
    L0=vs+10+int(262.5*f); a_=np.searchsorted(lt,L0); b_=np.searchsorted(lt,L0+H)
    sel=np.arange(a_,b_)[live[a_:b_]]
    if len(sel):
        r=np.floor(lt[sel]).astype(int)-L0; c=np.minimum(((lt[sel]-np.floor(lt[sel]))*W).astype(int),W-1)
        s=np.bincount(r*W+c,x[sel],H*W); cnt=np.bincount(r*W+c,minlength=H*W)
        upd=cnt>0; flat=img.reshape(-1); flat[upd]=s[upd]/cnt[upd]
    v=np.nan_to_num(img,nan=(lo_+hi_)/2)[:, W//6:]
    u=np.clip((v-lo_)/(hi_-lo_),0,1)
    frames.append(Image.fromarray((u*255).astype(np.uint8)).resize((320,240),Image.BILINEAR))
frames[0].save(out,save_all=True,append_images=frames[1:],duration=33,loop=0)
frames[len(frames)//2].save(out.replace('.gif','_mid.png'))
print(path.split('/')[-1],'line %.3f Hz, %d fields, live %.0f%%'%(fl,len(frames),live.mean()*100))
