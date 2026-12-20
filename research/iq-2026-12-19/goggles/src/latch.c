/* latch N: wait for BB 0x560 to change, then dump words 0x500-0x5fc (64 words) + timestamp; N blocks; binary to stdout. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
static inline uint64_t nowns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000000000ull+t.tv_nsec;}
int main(int c,char**v){ int n=c>1?atoi(v[1]):100;
  int fd=open("/dev/mem",O_RDONLY|O_SYNC); volatile uint32_t *bb=mmap(0,0x1000,PROT_READ,MAP_SHARED,fd,0x60680000);
  uint32_t prev=bb[0x560/4], blk[66]; uint64_t tl=nowns();
  for(int i=0;i<n;){ uint32_t x=bb[0x560/4]; uint64_t t=nowns();
    if(x!=prev){ for(volatile int d=0;d<2000;d++); for(int k=0;k<64;k++) blk[k+2]=bb[(0x500/4)+k];
      blk[0]=(uint32_t)(t/1000); blk[1]=0; fwrite(blk,4,66,stdout); prev=blk[2+(0x60/4)]; i++; tl=t; }
    if(t-tl>3000000000ull){ fprintf(stderr,"timeout after %d\n",i); break; } }
  return 0; }
