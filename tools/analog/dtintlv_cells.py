import numpy as np
def cells(path, L=262144, nbytes=147456, step=1):
    d=open(path,'rb').read(); n=len(d)//(L+8); out=[]
    for i in range(0,n,step):
        w=np.frombuffer(d[i*(L+8)+8:i*(L+8)+8+nbytes],'<u8')
        e=np.stack([(w>>np.uint64(21*k))&np.uint64(0x1fffff) for k in range(3)],1).reshape(-1)   # 3 entries per word, in order
        def s7(v): v=(v&np.uint64(0x7f)).astype(np.int16); return np.where(v>=64,v-128,v)
        I=s7(e); Q=s7(e>>np.uint64(7)); C=((e>>np.uint64(14))&np.uint64(0x7f)).astype(np.int16)
        out.append((I,Q,C))
    return out
