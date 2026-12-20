/* chact WIN_MS N: per RX chain (c0 = 0x408 b2+b3, c1 = 0x40c b0+b1, c2 = 0x40c b2+b3, c3 = 0x410 b0+b1, bytes & 0x3f)
 * changes per window and mean value. Read-only. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
static uint64_t us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000000ull+t.tv_nsec/1000;}
int main(int c,char**v){ int win=c>1?atoi(v[1]):100, n=c>2?atoi(v[2]):3;
  int fd=open("/dev/mem",O_RDONLY|O_SYNC); volatile uint32_t *bb=mmap(0,0x1000,PROT_READ,MAP_SHARED,fd,0x60680000);
  for(int k=0;k<n;k++){ long ch[4]={0}, sum[4]={0}, cnt=0; int prev[4]={-1,-1,-1,-1}; uint64_t t0=us();
    while(us()-t0<(uint64_t)win*1000){ uint32_t a=bb[0x408/4], b=bb[0x40c/4], e=bb[0x410/4]; int g[4];
      g[0]=((a>>16)&0x3f)+((a>>24)&0x3f); g[1]=(b&0x3f)+((b>>8)&0x3f); g[2]=((b>>16)&0x3f)+((b>>24)&0x3f); g[3]=(e&0x3f)+((e>>8)&0x3f);
      for(int i=0;i<4;i++){ if(g[i]!=prev[i]){ if(prev[i]>=0) ch[i]++; prev[i]=g[i]; } sum[i]+=g[i]; } cnt++; }
    printf("chg"); for(int i=0;i<4;i++) printf(" c%d %5ld",i,ch[i]); printf("   mean"); for(int i=0;i<4;i++) printf(" %5.1f",(double)sum[i]/cnt); printf("\n"); fflush(stdout); }
  return 0; }
