/* rfsweep SEL REGLO REGHI [SETTLE_MS [START_REG [START_BIT]]]
 * Paced single-bit sweep of RF8003S registers on one chip (sel 5 or 7), skipping the pushed LO regs 0x6c-0x6f.
 * Per trial: log to /record/rfsweep.log (fsync) BEFORE the write; write reg ^ (1<<bit); wait SETTLE_MS; measure
 * the four gain chains for 100 ms (changes and mean per chain) with the LO pinned at 5905; read the reg back;
 * restore the original value; rest 250 ms; alive check. Prints one line per trial. Exits 3 on a dead gain loop. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static volatile uint32_t *bb, *sp; static uint32_t b0idle; static int SEL;
static inline uint64_t nowns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000000000ull+t.tv_nsec;}
static void selon(void){ bb[0]=(b0idle&~0x700u)|(SEL<<8); } static void seloff(void){ bb[0]=(b0idle&~0x700u)|0x200; }
static int rd(int reg){ selon();
  sp[0x08/4]=1; sp[0x60/4]=0; sp[0x60/4]=(reg<<1)&0xfe; sp[0x60/4]=(reg<<1)&0xfe; sp[0x10/4]=1;
  int g=0; uint32_t s; do { s=sp[0x28/4]; if(++g>100000) { seloff(); return -1; } } while(!(s&4) || (s&1));
  (void)sp[0x60/4]; (void)sp[0x60/4]; int v=sp[0x60/4]&0xff; sp[0x10/4]=0; sp[0x08/4]=0; seloff(); return v; }
static void wr(int reg,int val){ selon();
  sp[0x08/4]=1; sp[0x60/4]=0x80; sp[0x60/4]=(reg<<1)&0xfe; sp[0x60/4]=val&0xff; sp[0x10/4]=1;
  int g=0; uint32_t s; do { s=sp[0x28/4]; if(++g>100000) break; } while(!(s&4) || (s&1));
  sp[0x10/4]=0; sp[0x08/4]=0; seloff(); }
static int rd3(int reg){ int a=rd(reg), b=rd(reg), c=rd(reg); return (a==b||a==c)?a:(b==c?b:a); }   /* vote out push collisions */
static const uint32_t PIN=0xaaaa6a62;
static void pinwait(int ms){ uint64_t e=nowns()+ms*1000000ull; while(nowns()<e){ bb[0xd8/4]=PIN; usleep(200); } }
static void meas(int ms,long ch[4],double mean[4]){
  uint32_t last[4]={99,99,99,99}; double s[4]={0}; long n=0; for(int k=0;k<4;k++) ch[k]=0;
  uint64_t e=nowns()+ms*1000000ull; unsigned it=0;
  while(nowns()<e){ if((it++&31)==0) bb[0xd8/4]=PIN; uint32_t A=bb[0x408/4],B=bb[0x40c/4],E=bb[0x410/4];
    uint32_t x[4]={(A>>24)&0x3f,(B>>24)&0x3f,(B>>8)&0x3f,(E>>8)&0x3f};
    for(int k=0;k<4;k++){ if(x[k]!=last[k]){ ch[k]++; last[k]=x[k]; } s[k]+=x[k]; } n++; }
  for(int k=0;k<4;k++) mean[k]=s[k]/n; }
int main(int c,char**v){
  if(c<4){ fprintf(stderr,"usage: rfsweep SEL REGLO REGHI [SETTLE_MS [START_REG [START_BIT]]]\n"); return 2; }
  SEL=atoi(v[1]); int lo=strtol(v[2],0,0), hi=strtol(v[3],0,0), settle=c>4?atoi(v[4]):150;
  int sreg=c>5?strtol(v[5],0,0):lo, sbit=c>6?atoi(v[6]):0;
  int fd=open("/dev/mem",O_RDWR|O_SYNC); bb=mmap(0,0x2000,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0x60680000); sp=bb+0x1000/4;
  b0idle=bb[0]; if((b0idle&0x700)!=0x200){ fprintf(stderr,"BB0 %08x not idle\n",b0idle); return 1; }
  uint32_t od8=bb[0xd8/4]; int lf=open("/record/rfsweep.log",O_WRONLY|O_CREAT|O_APPEND,0644); char m[160];
  long ch[4]; double mn[4]; pinwait(300);
  for(int r=0;r<3;r++){ meas(100,ch,mn); printf("base  ch %5ld %5ld %5ld %5ld  mean %5.1f %5.1f %5.1f %5.1f\n",ch[0],ch[1],ch[2],ch[3],mn[0],mn[1],mn[2],mn[3]); }
  fflush(stdout);
  for(int reg=sreg; reg<=hi; reg++){ if(reg>=0x6c&&reg<=0x6f) continue;
    for(int bit=(reg==sreg?sbit:0); bit<8; bit++){
      int old=rd3(reg); if(old<0){ printf("%02x %d readfail\n",reg,bit); continue; } int nv=old^(1<<bit);
      snprintf(m,sizeof m,"rfsweep sel %d reg %02x bit %d %02x -> %02x\n",SEL,reg,bit,old,nv); write(lf,m,strlen(m)); fsync(lf);
      wr(reg,nv); pinwait(settle); int rb=rd3(reg); meas(100,ch,mn); int rb2=rd3(reg);
      wr(reg,old); int rs=rd3(reg);
      printf("%02x %d %02x>%02x rb %02x/%02x rs %02x  ch %5ld %5ld %5ld %5ld  mean %5.1f %5.1f %5.1f %5.1f\n",reg,bit,old,nv,rb,rb2,rs,ch[0],ch[1],ch[2],ch[3],mn[0],mn[1],mn[2],mn[3]);
      fflush(stdout);
      pinwait(250); meas(50,ch,mn);
      if(ch[0]+ch[1]+ch[2]+ch[3]<100){ pinwait(1000); meas(100,ch,mn);
        if(ch[0]+ch[1]+ch[2]+ch[3]<100){ printf("DEAD after %02x %d\n",reg,bit); snprintf(m,sizeof m,"rfsweep DEAD after %02x %d\n",reg,bit); write(lf,m,strlen(m)); fsync(lf); bb[0xd8/4]=od8; return 3; } }
    } }
  bb[0xd8/4]=od8; printf("SWEEP-DONE\n"); return 0;
}
