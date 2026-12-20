/* pulse370 MS...: for each MS, pulse BB 0x370 bit 0 for MS milliseconds (busy-wait, then restore).
 * Before/after each pulse: count changed words in 0x30140000-0x301cffff and print BB 0x300-0x37c.
 * Every pulse is logged + fsynced to /record/wo-hunt.log BEFORE the write. Memory note: bit 0 held with the radio
 * running froze the SoC (2026-12-19 section 12); this tests short pulses only. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#define SN (0x90000/4)
static uint64_t ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000000000ull+t.tv_nsec;}
int main(int c,char**v){
  int fd=open("/dev/mem",O_RDWR|O_SYNC); volatile uint32_t *bb=mmap(0,0x1000,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0x60680000);
  volatile uint32_t *sr=mmap(0,0x90000,PROT_READ,MAP_SHARED,fd,0x30140000); if(bb==MAP_FAILED||sr==MAP_FAILED) return 1;
  int lf=open("/record/wo-hunt.log",O_WRONLY|O_CREAT|O_APPEND,0644); static uint32_t a[SN],b[SN]; char s[128];
  for(int i=1;i<c;i++){ int ms=atoi(v[i]);
    for(int k=0;k<SN;k++) a[k]=sr[k];
    uint32_t o=bb[0x370/4]; snprintf(s,sizeof s,"pulse370 %d ms: 0x370 %08x bit0 set now\n",ms,o); write(lf,s,strlen(s)); fsync(lf);
    usleep(20000); uint64_t t0=ns(); if(ms>=0) bb[0x370/4]=o|1; if(ms>=0){ while(ns()-t0<(uint64_t)ms*1000000ull); bb[0x370/4]=o; }
    snprintf(s,sizeof s,"pulse370 %d ms: restored, alive\n",ms); write(lf,s,strlen(s)); fsync(lf);
    usleep(50000); for(int k=0;k<SN;k++) b[k]=sr[k];
    int ch[9]={0}; for(int k=0;k<SN;k++) if(a[k]!=b[k]) ch[k/(0x10000/4)]++;
    printf("pulse %d ms: changed words per 64KiB from 0x30140000:",ms); for(int j=0;j<9;j++) printf(" %d",ch[j]); printf("\n  BB 300-37c:");
    for(int r=0x300;r<0x380;r+=4) printf(" %08x",bb[r/4]); printf("\n"); fflush(stdout); sleep(2); }
  return 0; }
