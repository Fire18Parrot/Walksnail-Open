/* pwr MODE MS [CAPWORD FILE]
 *   Per-word change counts of BB 0x470..0x4ac (and gain word 0x408) over MS ms with the LO pinned at 5905.
 *   MODE: -1 = leave 0x230 alone; 0 = hold 0x230 bit 7 clear; 1 = hold it set. 0x230 and 0x0d8 restored.
 *   With CAPWORD (offset, e.g. 0x470): also log (tick, value) on each change of that word to FILE (u64 tick, u32 val). */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include <time.h>
static inline uint64_t cnt(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint64_t)t.tv_sec*250000000ull+(uint64_t)t.tv_nsec/4; }
#define NW 17
int main(int c,char**v){
  if(c<3){ fprintf(stderr,"usage: pwr MODE MS [CAPWORD FILE]\n"); return 2; }
  int mode=atoi(v[1]); double ms=atof(v[2]); unsigned cw=c>4?strtoul(v[3],0,0):0; FILE*f=c>4?fopen(v[4],"wb"):0;
  int fd=open("/dev/mem",O_RDWR|O_SYNC); volatile uint32_t*bb=mmap(0,0x1000,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0x60680000);
  if(bb==MAP_FAILED) return 1;
  unsigned off[NW]; for(int i=0;i<16;i++) off[i]=0x470+4*i; off[16]=0x408;
  uint32_t last[NW], ch[NW]={0}, o230=bb[0x230/4], od8=bb[0xd8/4], pin=0xaaaa6a62;
  for(int i=0;i<NW;i++) last[i]=bb[off[i]/4];
  static uint64_t ct[1<<20]; static uint32_t cv[1<<20]; unsigned cn=0;
  uint64_t t0=cnt(), tend=t0+(uint64_t)(ms*250000.0); unsigned long it=0;
  while(cnt()<tend){
    if((it&15)==0){ bb[0xd8/4]=pin; if(mode>=0){ uint32_t x=bb[0x230/4]; x=mode?(x|0x80):(x&~0x80u); bb[0x230/4]=x; } }
    for(int i=0;i<NW;i++){ uint32_t x=bb[off[i]/4]; if(x!=last[i]){ ch[i]++; last[i]=x; if(f&&off[i]==cw&&cn<(1u<<20)){ ct[cn]=cnt(); cv[cn]=x; cn++; } } }
    it++;
  }
  double el=(cnt()-t0)/250e3;
  bb[0x230/4]=o230; bb[0xd8/4]=od8;
  printf("mode %d %.0f ms sweeps %lu (%.2f us/sweep) 0x230 was %08x\n",mode,el,it,el*1000/it,o230);
  for(int i=0;i<NW;i++) printf("  %03x %8.1f/ms  last %08x\n",off[i],ch[i]/el,last[i]);
  if(f){ for(unsigned i=0;i<cn;i++){ fwrite(&ct[i],8,1,f); fwrite(&cv[i],4,1,f); } fclose(f); printf("cap %03x events %u\n",cw,cn); }
  return 0;
}
