/* wo -- tiny static /dev/mem tool for the goggles (ARMv7, no libc, raw EABI syscalls).
 *   wo snap  ADDR LEN FILE        copy LEN bytes of physical memory to FILE
 *   wo diff  ADDR LEN MS [N]      N snapshots MS apart; per round: changed words, first offsets
 *   wo poll  ADDR N               read 32-bit ADDR N times: changes, distinct-ish, reads/s
 *   wo rd    ADDR [COUNT]         print COUNT words
 *   wo wr    ADDR VAL             write one word
 *   wo cap   ADDR N FILE          read ADDR N times into FILE (u32 each), print reads/s
 * Build: see goggles/build-wo.sh
 */
typedef unsigned int u32; typedef unsigned long long u64;
static long sc(long n,long a,long b,long c,long d,long e,long f){
  register long r7 asm("r7")=n; register long r0 asm("r0")=a; register long r1 asm("r1")=b;
  register long r2 asm("r2")=c; register long r3 asm("r3")=d; register long r4 asm("r4")=e; register long r5 asm("r5")=f;
  asm volatile("svc 0":"+r"(r0):"r"(r7),"r"(r1),"r"(r2),"r"(r3),"r"(r4),"r"(r5):"memory"); return r0; }
#define SYS_exit 1
#define SYS_write 4
#define SYS_open 5
#define SYS_close 6
#define SYS_munmap 91
#define SYS_nanosleep 162
#define SYS_mmap2 192
#define SYS_clock_gettime 263
#define SYS_fsync 118
static void wr(int fd,const char*s,int n){ sc(SYS_write,fd,(long)s,n,0,0,0); }
static int sl(const char*s){int n=0;while(s[n])n++;return n;}
static void ps(const char*s){ wr(1,s,sl(s)); }
static void phex(u32 v){ char b[11]="0x00000000"; for(int i=0;i<8;i++){int d=(v>>(28-4*i))&15; b[2+i]=d<10?'0'+d:'a'+d-10;} wr(1,b,10); }
static void pdec(u64 v){ char b[24]; int i=23; b[i]=0; if(!v) b[--i]='0'; while(v){ b[--i]='0'+v%10; v/=10;} ps(b+i); }
static u32 num(const char*s){ u32 v=0; if(s[0]=='0'&&(s[1]=='x'||s[1]=='X')){ s+=2; while(*s){ char c=*s++; v=v*16+(c<='9'?c-'0':(c|32)-'a'+10);} } else while(*s) v=v*10+(*s++-'0'); return v; }
static u64 now_ns(void){ long t[2]; sc(SYS_clock_gettime,1,(long)t,0,0,0,0); return (u64)t[0]*1000000000ULL+(u32)t[1]; }
static void msleep(u32 ms){ long t[2]={ms/1000,(ms%1000)*1000000}; sc(SYS_nanosleep,(long)t,0,0,0,0,0); }
static int memfd=-1;
static volatile u32* map(u32 pa,u32 len,u32*base_off){
  if(memfd<0) memfd=sc(SYS_open,(long)"/dev/mem",2|0x101000 /*O_RDWR|O_SYNC*/,0,0,0,0);
  if(memfd<0){ ps("open /dev/mem failed\n"); sc(SYS_exit,1,0,0,0,0,0); }
  u32 pg=pa&~0xfffu, off=pa-pg; u32 ml=(len+off+0xfff)&~0xfffu;
  long p=sc(SYS_mmap2,0,ml,3,1,memfd,pg>>12);
  if(p<0&&p>-4096){ ps("mmap failed\n"); sc(SYS_exit,1,0,0,0,0,0); }
  *base_off=off; return (volatile u32*)(p+off);
}
static char buf[1<<20];
int main(int argc,char**argv){
  if(argc<3){ ps("wo snap|diff|poll|rd|wr|cap ...\n"); return 1; }
  const char*c=argv[1]; u32 a=num(argv[2]), o;
  if(c[0]=='r'&&c[1]=='d'){ u32 n=argc>3?num(argv[3]):1; volatile u32*m=map(a,n*4,&o);
    for(u32 i=0;i<n;i++){ phex(a+4*i); ps(" "); phex(m[i]); ps("\n"); } return 0; }
  if(c[0]=='w'&&c[1]=='r'){ volatile u32*m=map(a,4,&o); m[0]=num(argv[3]); phex(m[0]); ps("\n"); return 0; }
  if(c[0]=='s'&&c[1]=='n'){ u32 len=num(argv[3]); volatile u32*m=map(a,len,&o);
    int fd=sc(SYS_open,(long)argv[4],0x241,0644,0,0,0); u32 done=0;
    while(done<len){ u32 k=len-done>sizeof buf?sizeof buf:len-done; for(u32 i=0;i<k/4;i++) ((u32*)buf)[i]=m[(done/4)+i]; wr(fd,buf,k); done+=k; }
    sc(SYS_close,fd,0,0,0,0,0); return 0; }
  if(c[0]=='d'&&c[1]=='i'){ u32 len=num(argv[3]), ms=num(argv[4]), rounds=argc>5?num(argv[5]):3; if(len>sizeof buf) len=sizeof buf;
    volatile u32*m=map(a,len,&o); u32*p=(u32*)buf; for(u32 i=0;i<len/4;i++) p[i]=m[i];
    for(u32 r=0;r<rounds;r++){ msleep(ms); u32 ch=0,first=0xffffffff,last=0;
      for(u32 i=0;i<len/4;i++){ u32 v=m[i]; if(v!=p[i]){ ch++; if(first==0xffffffff) first=i*4; last=i*4; p[i]=v; } }
      ps("round "); pdec(r); ps(" changed_words "); pdec(ch); ps(" first "); phex(first); ps(" last "); phex(last); ps("\n"); }
    return 0; }
  if(c[0]=='p'){ u32 n=num(argv[3]); volatile u32*m=map(a,4,&o); u32 last=m[0], ch=0, mn=last, mx=last;
    u64 t0=now_ns(); for(u32 i=0;i<n;i++){ u32 v=*m; if(v!=last){ch++; last=v;} if(v<mn)mn=v; if(v>mx)mx=v; } u64 t1=now_ns();
    ps("changes "); pdec(ch); ps("/"); pdec(n); ps(" min "); phex(mn); ps(" max "); phex(mx);
    ps(" reads/s "); pdec((u64)n*1000000000ULL/(t1-t0+1)); ps("\n"); return 0; }
  if(c[0]=='c'&&c[1]=='a'){ u32 n=num(argv[3]); if(n>sizeof buf/4) n=sizeof buf/4; volatile u32*m=map(a,4,&o); u32*p=(u32*)buf;
    u64 t0=now_ns(); for(u32 i=0;i<n;i++) p[i]=*m; u64 t1=now_ns();
    int fd=sc(SYS_open,(long)argv[4],0x241,0644,0,0,0); wr(fd,buf,n*4); sc(SYS_close,fd,0,0,0,0,0);
    ps("reads/s "); pdec((u64)n*1000000000ULL/(t1-t0+1)); ps("\n"); return 0; }
  /* hunt BBPAGE_ADDR OFFLIST TARGET LEN DWELL_MS : for each offset (hex, comma list) and bit, flip, dwell,
     scan TARGET..+LEN for words != 0xffffffff, restore; refill on hit. */
  if(c[0]=='h'){ const char*lst=argv[3]; u32 tg=num(argv[4]), len=num(argv[5]), dw=num(argv[6]); int b0=argc>7?(int)num(argv[7]):0;
    volatile u32*bb=map(a,0x100,&o); volatile u32*t=map(tg,len,&o);
    int logfd=sc(SYS_open,(long)"/record/wo-hunt.log",0x441 /*O_WRONLY|O_CREAT|O_APPEND*/,0644,0,0,0);
    for(u32 i=0;i<len/4;i++) t[i]=0xffffffff;
    while(*lst){ char tmp[16]; int k=0; while(*lst&&*lst!=','&&k<15) tmp[k++]=*lst++; tmp[k]=0; if(*lst==',') lst++;
      u32 off=num(tmp); u32 orig=bb[off/4];
      for(int b=b0;b<32;b++){
        if(logfd>=0){ char m[24]="off 0x000 bit 00\n"; m[6]="0123456789abcdef"[(off>>8)&15]; m[7]="0123456789abcdef"[(off>>4)&15]; m[8]="0123456789abcdef"[off&15];
          m[14]='0'+b/10; m[15]='0'+b%10; wr(logfd,m,17); sc(SYS_fsync,logfd,0,0,0,0,0); }
        bb[off/4]=orig^(1u<<b); msleep(dw); bb[off/4]=orig;
        u32 hits=0,first=0; for(u32 i=0;i<len/4;i++) if(t[i]!=0xffffffff){ if(!hits) first=i*4; hits++; }
        if(hits){ ps("HIT off "); phex(off); ps(" bit "); pdec(b); ps(" words "); pdec(hits); ps(" first "); phex(tg+first);
          ps(" val "); phex(t[first/4]); ps("\n"); for(u32 i=0;i<len/4;i++) t[i]=0xffffffff; } }
      ps("done "); phex(off); ps(" now "); phex(bb[off/4]); ps("\n"); }
    return 0; }
  /* gper N : gain-loop period. Polls BB 0x40c and 0x410 N times, groups changes closer than ~1.5 us into one
     update, and reports the median update interval plus the mean of intervals within +-25% of it (ns). */
  if(c[0]=='g'&&c[1]=='p'){ u32 n=num(argv[2]); static u32 ev[200000]; u32 ne=0;
    volatile u32*bb=map(0x60680400,0x20,&o); u32 a0=bb[3], b0=bb[4], last=0;
    u64 t0=now_ns();
    static u32 vh[256];
    for(u32 i=0;i<n;i++){ u32 a1=bb[3], b1=bb[4]; if(a1!=a0||b1!=b0){ a0=a1;b0=b1; vh[(b1>>0)&0xff]++; if(ne<200000) ev[ne++]=i; } }
    u64 t1=now_ns(); u64 nspr1000=(t1-t0)*1000/n; /* ns per read, x1000 */
    u32 gapns=argc>3?num(argv[3]):1500; u32 gap=(u32)((u64)gapns*1000ULL/(nspr1000+1))+1; u32 ng=0; static u32 g[200000];
    for(u32 i=0;i<ne;i++){ if(!ng || ev[i]-last>gap){ g[ng++]=ev[i]; } last=ev[i]; }
    static u32 h[4096]; u32 nd=0; for(u32 i=1;i<ng;i++){ u32 v=g[i]-g[i-1]; if(v<4096){ h[v]++; nd++; } }
    u32 m=0, acc=0; for(u32 v=0;v<4096;v++){ acc+=h[v]; if(acc*2>=nd){ m=v; break; } }
    u64 s=0; u32 k=0; for(u32 v=0;v<4096;v++) if(v*4>=m*3 && v*4<=m*5){ s+=(u64)v*h[v]; k+=h[v]; }
    ps("updates "); pdec(ng); ps(" median_ns "); pdec((u64)m*nspr1000/1000); ps(" mean_ns "); pdec(k?(s*nspr1000/1000/k):0);
    ps(" n "); pdec(k); ps(" ns/read "); pdec(nspr1000/1000); { u32 nv=0,lo=255,hi=0; for(u32 v=0;v<256;v++) if(vh[v]){ nv++; if(v<lo)lo=v; if(v>hi)hi=v; } ps(" gain410lo distinct "); pdec(nv); ps(" range "); pdec(lo); ps("-"); pdec(hi); } ps("\n"); return 0; }
  /* fper ADDR MS : time every change of ADDR for MS ms; print the median change interval (ns) and the mean of
     intervals within +-10% of it. On BB 0x528 that is the radio frame period, a precise baseband-clock gauge. */
  if(c[0]=='f'&&c[1]=='p'){ u32 ms=num(argv[3]); volatile u32*m=map(a,4,&o); static u32 iv[20000]; u32 ni=0;
    u32 last=*m; u64 tend=now_ns()+(u64)ms*1000000ULL, tl=0;
    while(1){ u32 v=*m; if(v!=last){ u64 t=now_ns(); last=v; if(tl&&ni<20000) iv[ni++]=(u32)(t-tl); tl=t; if(t>tend) break; }
      else if((ni&0)==0){ static u32 k; if(++k>=4096){ k=0; if(now_ns()>tend) break; } } }
    static u32 h[2048]; for(u32 i=0;i<ni;i++){ u32 b=iv[i]/10000; if(b<2048) h[b]++; } /* 10 us bins */
    u32 mb=0,acc=0; for(u32 b=0;b<2048;b++){ acc+=h[b]; if(acc*2>=ni){ mb=b; break; } }
    u64 s=0; u32 k=0; u64 med=(u64)mb*10000+5000; for(u32 i=0;i<ni;i++){ u64 x=iv[i]; if(x*10>=med*9 && x*10<=med*11){ s+=x; k++; } }
    ps("changes "); pdec(ni); ps(" median_ns "); pdec(med); ps(" mean_ns "); pdec(k?s/k:0); ps(" n "); pdec(k); ps("\n"); return 0; }
  /* gcap PIN N FILE : pin the RX LO word (BB 0x0d8) like avlive and record N gain events: u32 read index and
     u32 four-chain gain sum per event, preceded by a header u32 ns/read x1000. For line-rate (video) analysis. */
  if(c[0]=='g'&&c[1]=='c'){ u32 pin=a, n=num(argv[3]); if(n>sizeof buf/8) n=sizeof buf/8;
    volatile u32*bb=map(0x60680000,0x800,&o); u32*p=(u32*)buf; u32 k=0, last=0xffff, i=0; u32 od8=bb[0xd8/4]; int lazy=c[4]=='l'; u32 spin=argc>5?num(argv[5]):0;   /* optional SPIN: idle loops between reads */   /* gcapl: write 0x0d8 only when it differs from PIN */
    bb[0xd8/4]=pin; u64 t0=now_ns();
    while(k<n && (i&0xffff || now_ns()-t0<3000000000ull)){ if(!lazy || bb[0xd8/4]!=pin) bb[0xd8/4]=pin; for(int j=0;j<32;j++,i++){ for(volatile u32 q=0;q<spin;q++); u32 A=bb[0x408/4], B=bb[0x40c/4], E=bb[0x410/4];
        u32 x=((A>>24)&0x3f)+((B>>24)&0x3f)+((B>>8)&0x3f)+((E>>8)&0x3f);
        if(x!=last){ last=x; if(k<n){ p[2*k]=i; p[2*k+1]=x; k++; } } } }
    u64 t1=now_ns(); bb[0xd8/4]=od8; u32 hdr=(u32)((t1-t0)*1000/i);
    int fd=sc(SYS_open,(long)argv[4],0x241,0644,0,0,0); wr(fd,(char*)&hdr,4); wr(fd,buf,k*8); sc(SYS_close,fd,0,0,0,0,0);
    ps("events "); pdec(k); ps(" reads "); pdec(i); ps(" ps/read "); pdec(hdr); ps("\n"); return 0; }
  /* msnap PIN K FILE : pin BB 0x0d8 = PIN, then K rounds of all 512 BB words 0x000-0x7fc (u32 each,
     round-major), re-pinning every round; restores 0x0d8. For offset-dependent register hunts. */
  if(c[0]=='m'&&c[1]=='s'){ u32 pin=a, k=num(argv[3]); if(k>sizeof buf/2048) k=sizeof buf/2048;
    volatile u32*bb=map(0x60680000,0x800,&o); u32*p=(u32*)buf; u32 od8=bb[0xd8/4];
    bb[0xd8/4]=pin; u64 t0=now_ns(); while(now_ns()-t0<50000000ull) bb[0xd8/4]=pin;   /* settle 50 ms */
    t0=now_ns();
    u32 w0=argc>5?num(argv[5])/4:0, w1=argc>6?num(argv[6])/4:512;   /* optional word range [LO,HI) to read; others stored 0 */
    for(u32 r=0;r<k;r++){ bb[0xd8/4]=pin; for(u32 w=0;w<512;w++) p[r*512+w]=(w>=w0&&w<w1)||w==0x102||w==0x103||w==0x104?bb[w]:0; }
    u64 t1=now_ns(); bb[0xd8/4]=od8;
    int fd=sc(SYS_open,(long)argv[4],0x241,0644,0,0,0); wr(fd,buf,k*2048); sc(SYS_close,fd,0,0,0,0,0);
    ps("rounds "); pdec(k); ps(" us/round "); pdec((u32)((t1-t0)/1000/k)); ps("\n"); return 0; }
  /* dmascan SRC [MS] : DW AXI DMAC 0x60620000 channel 1, per->mem with hardware handshake on SRC_PER 0..15.
     Source fixed at SRC (32-bit reads), destination 0x9ff00000 (16 KiB, cleared first). Reports blocks/items
     moved per request line, then disables the channel and the DMAC. */
  if(c[0]=='d'&&c[1]=='m'){ u32 src=a, ms=argc>3?num(argv[3]):20;
    volatile u32*d=map(0x60620000,0x1000,&o); volatile u32*m=map(0x9ff00000,0x4000,&o);
    int mm=argc>4&&argv[4][0]=='m';   /* 'm': one memory-to-memory copy as a positive control */
    for(u32 n=0;n<(mm?1u:16u);n++){
      for(int i=0;i<4096;i++) m[i]=0xdeadbeef;
      d[0x10/4]=1;                                   /* DMAC_EN */
      d[0x100/4]=src; d[0x104/4]=0; d[0x108/4]=0x9ff00000; d[0x10c/4]=0;
      d[0x110/4]=4095;                               /* BLOCK_TS: 4096 items */
      d[0x118/4]=(1<<4)|(2<<8)|(2<<11); d[0x11c/4]=0; /* SINC fixed, DINC incr, 32-bit both, MSIZE 1 */
      d[0x120/4]=0; d[0x124/4]=mm?(0|(1<<3)|(1<<4)|(7<<17)):(2|(1<<4)|(n<<7)|(7<<17)); /* per->mem DMAC FC, HS src = hw, SRC_PER n */
      d[0x18/4]=0x101;                               /* CH1_EN + write-enable */
      u64 t0=now_ns(); while(now_ns()-t0<(u64)ms*1000000ull);
      u32 st=d[0x130/4], ch=d[0x18/4]; int moved=0; for(int i=0;i<4096;i++) if(m[i]!=0xdeadbeef) moved++;
      d[0x18/4]=0x100;                               /* CH1 disable */
      t0=now_ns(); while(now_ns()-t0<2000000ull);
      d[0x10/4]=0;
      ps("per "); pdec(n); ps(" status "); phex(st); ps(" chen "); phex(ch); ps(" words "); pdec(moved); ps("\n"); }
    return 0; }
  /* xcap PIN ADDR N FILE : pin 0x0d8, then N interleaved pairs (gain sum u16 | word low16) -> u32 each.
     Common time base for gain vs another register; header u32 ps/pair. Restores 0x0d8. */
  if(c[0]=='x'&&c[1]=='c'){ u32 pin=a, ad=num(argv[3]), n=num(argv[4]); if(n>sizeof buf/4) n=sizeof buf/4;
    volatile u32*bb=map(0x60680000,0x800,&o); u32 o2; volatile u32*w=map(ad,4,&o2); u32*p=(u32*)buf; u32 od8=bb[0xd8/4];
    bb[0xd8/4]=pin; u64 t0=now_ns();
    for(u32 i=0;i<n;i++){ if((i&31)==0) bb[0xd8/4]=pin; u32 A=bb[0x408/4], B=bb[0x40c/4], E=bb[0x410/4];
      u32 x=((A>>24)&0x3f)+((B>>24)&0x3f)+((B>>8)&0x3f)+((E>>8)&0x3f); p[i]=(x<<16)|(*w&0xffff); }
    u64 t1=now_ns(); bb[0xd8/4]=od8; u32 hdr=(u32)((t1-t0)*1000/n);
    int fd=sc(SYS_open,(long)argv[5],0x241,0644,0,0,0); wr(fd,(char*)&hdr,4); wr(fd,buf,n*4); sc(SYS_close,fd,0,0,0,0,0);
    ps("ps/pair "); pdec(hdr); ps("\n"); return 0; }
  /* xscan PIN LO HI N FILE : for each BB word offset LO..HI (step 4): N interleaved pairs (gain sum, full word),
     u32 each; per-word header (offset, ps/pair). LO pinned throughout, restored at the end. */
  if(c[0]=='x'&&c[1]=='s'){ u32 pin=a, lo=num(argv[3]), hi=num(argv[4]), n=num(argv[5]); if(n>sizeof buf/8) n=sizeof buf/8;
    volatile u32*bb=map(0x60680000,0x800,&o); u32*p=(u32*)buf; u32 od8=bb[0xd8/4];
    int fd=sc(SYS_open,(long)argv[6],0x241,0644,0,0,0);
    for(u32 off=lo; off<=hi; off+=4){ volatile u32*w=&bb[off/4]; bb[0xd8/4]=pin; u64 t0=now_ns();
      for(u32 i=0;i<n;i++){ if((i&31)==0) bb[0xd8/4]=pin; u32 A=bb[0x408/4], B=bb[0x40c/4], E=bb[0x410/4];
        p[2*i]=((A>>24)&0x3f)+((B>>24)&0x3f)+((B>>8)&0x3f)+((E>>8)&0x3f); p[2*i+1]=*w; }
      u64 t1=now_ns(); u32 h[2]={off,(u32)((t1-t0)*1000/n)}; wr(fd,(char*)h,8); wr(fd,buf,n*8); }
    sc(SYS_close,fd,0,0,0,0,0); bb[0xd8/4]=od8; ps("xscan done\n"); return 0; }
  /* ccap PIN N FILE : like gcap but per chain: on any change of the four 6-bit gain fields record
     (read index, packed chains c0|c1<<8|c2<<16|c3<<24). Header u32 ps/read. 3 s cap. Restores 0x0d8. */
  if(c[0]=='c'&&c[1]=='c'){ u32 pin=a, n=num(argv[3]); if(n>sizeof buf/8) n=sizeof buf/8;
    volatile u32*bb=map(0x60680000,0x800,&o); u32*p=(u32*)buf; u32 k=0, last=0xffffffff, i=0, od8=bb[0xd8/4];
    bb[0xd8/4]=pin; u64 t0=now_ns();
    while(k<n && (i&0xffff || now_ns()-t0<3000000000ull)){ bb[0xd8/4]=pin; for(int j=0;j<32;j++,i++){ u32 A=bb[0x408/4], B=bb[0x40c/4], E=bb[0x410/4];
        u32 x=((A>>24)&0x3f)|(((B>>24)&0x3f)<<8)|(((B>>8)&0x3f)<<16)|(((E>>8)&0x3f)<<24);
        if(x!=last){ last=x; if(k<n){ p[2*k]=i; p[2*k+1]=x; k++; } } } }
    u64 t1=now_ns(); bb[0xd8/4]=od8; u32 hdr=(u32)((t1-t0)*1000/i);
    int fd=sc(SYS_open,(long)argv[4],0x241,0644,0,0,0); wr(fd,(char*)&hdr,4); wr(fd,buf,k*8); sc(SYS_close,fd,0,0,0,0,0);
    ps("events "); pdec(k); ps(" reads "); pdec(i); ps(" ps/read "); pdec(hdr); ps("\n"); return 0; }
  /* act ADDR WIN_MS N : N windows of WIN_MS, print the number of value changes of ADDR in each (activity trace) */
  if(c[0]=='a'&&c[1]=='c'){ u32 win=num(argv[3]), n=num(argv[4]); volatile u32*m=map(a,4,&o);
    for(u32 k=0;k<n;k++){ u32 last=*m, ch=0; u64 t0=now_ns(); while(now_ns()-t0<(u64)win*1000000ull){ u32 v=*m; if(v!=last){ch++; last=v;} }
      pdec(ch); ps((k%10)==9?"\n":" "); }
    ps("\n"); return 0; }
  /* slotlog PIN WIN_MS N : pin 0x0d8 continuously; per window print gain changes and BB 0x0c0..0x0fc that differ
     from the previous window (radio slot/LO state). Restores 0x0d8. */
  if(c[0]=='s'&&c[1]=='l'){ u32 pin=a, win=num(argv[3]), n=num(argv[4]); volatile u32*bb=map(0x60680000,0x800,&o); u32 od8=bb[0xd8/4];
    u32 prev[16]; for(int j=0;j<16;j++) prev[j]=bb[(0xc0/4)+j];
    ps("init"); for(int j=0;j<16;j++){ ps(" "); phex(prev[j]); } ps("\n");
    for(u32 k=0;k<n;k++){ u32 last=bb[0x408/4], ch=0; u64 t0=now_ns(); u32 it=0;
      while(now_ns()-t0<(u64)win*1000000ull){ if((it++&31)==0) bb[0xd8/4]=pin; u32 v=bb[0x408/4]; if(v!=last){ch++; last=v;} }
      pdec(k); ps(" act "); pdec(ch);
      for(int j=0;j<16;j++){ u32 v=bb[(0xc0/4)+j]; if(v!=prev[j]&&j!=6){ ps(" "); phex(0xc0+4*j); ps("="); phex(v); prev[j]=v; } }
      ps("\n"); }
    bb[0xd8/4]=od8; return 0; }
  /* fill ADDR LEN VAL : fill LEN bytes of physical memory with VAL. cnt ADDR LEN VAL : count words != VAL,
     print first/last changed offsets and the first 8 changed words. */
  if(c[0]=='f'&&c[1]=='i'){ u32 len=num(argv[3]), v=num(argv[4]); volatile u32*m=map(a,len,&o);
    for(u32 i=0;i<len/4;i++) m[i]=v; ps("filled\n"); return 0; }
  if(c[0]=='c'&&c[1]=='n'){ u32 len=num(argv[3]), v=num(argv[4]); volatile u32*m=map(a,len,&o);
    u32 n=0, f=0xffffffff, l=0, shown=0;
    for(u32 i=0;i<len/4;i++) if(m[i]!=v){ n++; if(f==0xffffffff) f=i*4; l=i*4; if(shown<8){ ps("  +"); phex(i*4); ps(" "); phex(m[i]); ps("\n"); shown++; } }
    ps("changed "); pdec(n); ps(" first "); phex(f); ps(" last "); phex(l); ps("\n"); return 0; }
  ps("unknown\n"); return 1;
}
__attribute__((naked,noreturn)) void _start(void){
  asm volatile("ldr r0,[sp]\n add r1,sp,#4\n bl main\n mov r7,#1\n svc 0\n");
}
