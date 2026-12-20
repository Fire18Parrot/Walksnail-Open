/* rfspi SEL N REG...: read RF8003S registers over the BB SPI master (0x60681000) like the RTOS helper 0x8a095eb4.
 * For each REG: N back-to-back reads; prints reads/s, distinct values, number of changes, first values.
 * Also: rfspi SEL N trace REG -> raw values with ns timestamps to stdout (binary u32 t_us,u8 v... as text). */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static volatile uint32_t *bb, *sp;
static inline uint64_t nowns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000000000ull+t.tv_nsec;}
static int rd(int reg){
  sp[0x08/4]=1; sp[0x60/4]=0; sp[0x60/4]=(reg<<1)&0xfe; sp[0x60/4]=(reg<<1)&0xfe; sp[0x10/4]=1;
  int g=0; uint32_t s; do { s=sp[0x28/4]; if(++g>100000) return -1; } while(!(s&4) || (s&1));
  (void)sp[0x60/4]; (void)sp[0x60/4]; int v=sp[0x60/4]&0xff; sp[0x10/4]=0; sp[0x08/4]=0; return v;
}
static void wr(int reg,int val){
  sp[0x08/4]=1; sp[0x60/4]=0x80; sp[0x60/4]=(reg<<1)&0xfe; sp[0x60/4]=val&0xff; sp[0x10/4]=1;
  int g=0; uint32_t s; do { s=sp[0x28/4]; if(++g>100000) break; } while(!(s&4) || (s&1));
  sp[0x10/4]=0; sp[0x08/4]=0;
}
int main(int c,char**v){
  if(c<4){fprintf(stderr,"usage: rfspi SEL N REG... | rfspi SEL N trace REG\n");return 2;}
  int sel=atoi(v[1]); long n=atol(v[2]);
  int fd=open("/dev/mem",O_RDWR|O_SYNC); bb=mmap(0,0x2000,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0x60680000); sp=bb+0x1000/4;
  printf("BAUDR %u CTRLR0 %08x SR %08x BB0 %08x\n",sp[0x14/4],sp[0],sp[0x28/4],bb[0]);
  uint32_t b0=bb[0]; bb[0]=(b0&~0x700u)|(sel<<8);
  if(!strcmp(v[3],"w")){ /* rfspi SEL 0 w REG VAL [REG VAL]...: write, then read each back */
    int lf=open("/record/wo-hunt.log",O_WRONLY|O_CREAT|O_APPEND,0644); char m[96];
    for(int a=4;a+1<c;a+=2){ int reg=strtol(v[a],0,0), val=strtol(v[a+1],0,0); int old=rd(reg);
      snprintf(m,sizeof m,"rfspi w sel %d reg %02x %02x -> %02x\n",sel,reg,old,val); write(lf,m,strlen(m)); fsync(lf);
      wr(reg,val); printf("sel %d reg %02x: %02x -> %02x, readback %02x\n",sel,reg,old,val,rd(reg)); }
    bb[0]=(b0&~0x700u)|0x200; return 0; }
  if(!strcmp(v[3],"lo")){ /* rfspi 0 N lo: N times, LO regs 6c-6f of both chips, with time in us */
    uint64_t t0=nowns(); for(long i=0;i<n;i++){ printf("%7lu",(unsigned long)((nowns()-t0)/1000)); for(int s5=5;s5<=7;s5+=2){ bb[0]=(b0&~0x700u)|(s5<<8);
      printf("  c%d %02x %02x %02x %02x",s5,rd(0x6c),rd(0x6d),rd(0x6e),rd(0x6f)); } printf("  bb0d8 %08x bb0d4 %08x\n",bb[0xd8/4],bb[0xd4/4]); }
    bb[0]=(b0&~0x700u)|0x200; return 0; }
  if(!strcmp(v[3],"trace")){ int reg=strtol(v[4],0,0); uint8_t *val=malloc(n); uint32_t *t=malloc(4*n); uint64_t t0=nowns();
    for(long i=0;i<n;i++){ val[i]=rd(reg); t[i]=(nowns()-t0)/1000; }
    bb[0]=(b0&~0x700u)|0x200; for(long i=0;i<n;i++) printf("%u %u\n",t[i],val[i]); return 0; }
  for(int a=3;a<c;a++){ int reg=strtol(v[a],0,0); int hist[257]={0}; long ch=0; int prev=-2; int first[12]; int nf=0;
    uint64_t t0=nowns(); for(long i=0;i<n;i++){ int x=rd(reg); hist[x<0?256:x]++; if(x!=prev){ if(prev!=-2) ch++; if(nf<12) first[nf++]=x; prev=x; } }
    double s=(nowns()-t0)/1e9; int nd=0; for(int k=0;k<257;k++) nd+=hist[k]>0;
    printf("reg %02x: %.0f reads/s distinct %d changes %ld (%.0f/s) vals",reg,n/s,nd,ch,ch/s); for(int k=0;k<nf;k++) printf(" %02x",first[k]); printf("\n"); fflush(stdout); }
  bb[0]=(b0&~0x700u)|0x200; return 0;
}
