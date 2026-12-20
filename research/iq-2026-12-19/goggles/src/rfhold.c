/* rfhold SEL REG VAL MS : keep RF reg REG on chip SEL at VAL by rewriting it every ~0.5 ms for MS ms, then restore
 * the value read at the start. Logs to /record/wo-hunt.log first. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static volatile uint32_t *bb, *sp; static uint32_t b0; static int SEL;
static inline uint64_t nowns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000000000ull+t.tv_nsec;}
static void on(void){ bb[0]=(b0&~0x700u)|(SEL<<8); } static void off(void){ bb[0]=(b0&~0x700u)|0x200; }
static int rd(int reg){ on(); sp[2]=1; sp[0x18]=0; sp[0x18]=(reg<<1)&0xfe; sp[0x18]=(reg<<1)&0xfe; sp[4]=1;
  int g=0; uint32_t s; do { s=sp[10]; if(++g>100000){ off(); return -1; } } while(!(s&4)||(s&1));
  (void)sp[0x18]; (void)sp[0x18]; int v=sp[0x18]&0xff; sp[4]=0; sp[2]=0; off(); return v; }
static void wr(int reg,int val){ on(); sp[2]=1; sp[0x18]=0x80; sp[0x18]=(reg<<1)&0xfe; sp[0x18]=val&0xff; sp[4]=1;
  int g=0; uint32_t s; do { s=sp[10]; if(++g>100000) break; } while(!(s&4)||(s&1)); sp[4]=0; sp[2]=0; off(); }
int main(int c,char**v){ if(c<5){ fprintf(stderr,"usage: rfhold SEL REG VAL MS\n"); return 2; }
  SEL=atoi(v[1]); int reg=strtol(v[2],0,0), val=strtol(v[3],0,0); long ms=atol(v[4]);
  int fd=open("/dev/mem",O_RDWR|O_SYNC); bb=mmap(0,0x2000,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0x60680000); sp=bb+0x1000/4;
  b0=bb[0]; if((b0&0x700)!=0x200) return 1;
  int a=rd(reg), b=rd(reg), old=(a==b)?a:rd(reg);
  int lf=open("/record/wo-hunt.log",O_WRONLY|O_CREAT|O_APPEND,0644); char m[96];
  snprintf(m,sizeof m,"rfhold sel %d reg %02x %02x -> %02x for %ld ms\n",SEL,reg,old,val,ms); write(lf,m,strlen(m)); fsync(lf);
  uint64_t e=nowns()+ms*1000000ull; long n=0; while(nowns()<e){ wr(reg,val); n++; usleep(500); }
  wr(reg,old); printf("rfhold %02x %02x->%02x %ld writes, restored %02x (rb %02x)\n",reg,old,val,n,old,rd(reg)); return 0; }
