import numpy as np,sys
from PIL import Image
S='./'
W=192
def frame(path):
    raw=open(path,'rb').read(); n=(len(raw)//(12*256+8))*256
    a=np.frombuffer(raw[:12*n],'<u4').reshape(n,3).astype(np.int64); ts=np.frombuffer(raw[12*n:12*n+8*(n//256)],'<u8').astype(float)
    t=np.interp(np.arange(n),np.arange(0,n,256),ts)/1e9; t-=t[0]
    x=(((a[:,0]>>24)&0x3f)+((a[:,1]>>24)&0x3f)+((a[:,1]>>8)&0x3f)+((a[:,2]>>8)&0x3f)).astype(float)
    def score(fl):
        m=t<0.4; ph=(t[m]*fl)%1; bi=(ph*96).astype(int)
        p=np.bincount(bi,x[m],96)/np.maximum(np.bincount(bi,minlength=96),1); return p.var()
    fl=max(np.arange(15728,15742,0.05),key=score); fl=max(np.arange(fl-0.06,fl+0.06,0.002),key=score)
    # refine the line rate over the whole capture via frame-fold contrast
    def fscore(fl):
        line=t*fl; li=np.floor(line).astype(np.int64); col=np.minimum(((line-li)*48).astype(int),47); row=li%525
        k=row*48+col; g=np.bincount(k,x,525*48)/np.maximum(np.bincount(k,minlength=525*48),1); return g.var()
    fl=max(np.arange(fl-0.01,fl+0.01,0.0005),key=fscore)
    line=t*fl; li=np.floor(line).astype(np.int64); col=np.minimum(((line-li)*W).astype(int),W-1); row=li%525
    k=row*W+col; cnt=np.bincount(k,minlength=525*W); g=np.bincount(k,x,525*W)/np.maximum(cnt,1)
    print(path.split('/')[-1],'line %.4f Hz, %.2f s, min samples per cell %d'%(fl,t[-1],cnt.min()))
    g=g.reshape(525,W); return (g-g.mean())/g.std()
tags=sys.argv[1:]
F=[frame(S+'lg/'+t+'.bin') for t in tags]
ref=F[0]; acc=ref.copy()
for t,f in zip(tags[1:],F[1:]):
    best=None
    for sgn in (1,-1):
        c=np.real(np.fft.ifft2(np.fft.fft2(ref)*np.conj(np.fft.fft2(sgn*f))))
        i=np.unravel_index(np.argmax(c),c.shape)
        if best is None or c[i]>best[0]: best=(c[i],sgn,i)
    _,sgn,(dr,dc)=best; acc+=sgn*np.roll(np.roll(f,dr,0),dc,1); print(t,'aligned: sign %+d, shift rows %d cols %d, corr %.2f'%(sgn,dr,dc,best[0]/ref.size))
acc/=len(F)
# horizontal: put the blanking (largest column deviation) at the left edge
cm=acc.mean(0); hb=int(np.argmax(np.abs(cm-np.median(cm))))
acc=np.roll(acc,-(hb-W//20),1)
# vertical: vblank = 20-row window whose blanking-column value matches the active area most (sync level across rows)
blank_level=acc[:, :W//10].mean(1); act=acc[:, W//5:].mean(1)
sm=np.convolve(np.r_[act,act[:20]],np.ones(20)/20,'valid')[:525]
diff=np.abs(sm-np.convolve(np.r_[blank_level,blank_level[:20]],np.ones(20)/20,'valid')[:525])
vb=int(np.argmin(diff[:263]))
acc=np.roll(acc,-(vb+20),0)
np.save(S+'recon2.npy',acc)
fA=acc[:243]; fB=np.roll(acc,-262,0)[:243]          # two fields, 262.5 lines apart (half-line ignored)
inter=np.empty((486,W)); inter[0::2]=fA; inter[1::2]=fB
img=inter[:, W//6:]                                    # drop the horizontal blanking
for name,im in (('recon2_frame.png',img),('recon2_frame_inv.png',-img)):
    lo,hi=np.percentile(im,1),np.percentile(im,99); u=np.clip((im-lo)/(hi-lo),0,1)
    Image.fromarray((u*255).astype(np.uint8)).resize((640,486),Image.BICUBIC).save(S+name)
full=acc; lo,hi=np.percentile(full,1),np.percentile(full,99)
Image.fromarray((np.clip((full-lo)/(hi-lo),0,1)*255).astype(np.uint8)).resize((W*3,525),Image.BICUBIC).save(S+'recon2_raw.png')
print('vblank row',vb)
