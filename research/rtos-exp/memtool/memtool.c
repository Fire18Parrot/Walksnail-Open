/* memtool: read-only /dev/mem helper.
 *   memtool dump ADDR LEN        -> raw bytes to stdout
 *   memtool usage ADDR LEN BLK   -> per-block count of nonzero bytes
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <stdint.h>
static volatile uint8_t *map(int fd, uint64_t a, size_t len, size_t *off, size_t *mlen){
    long pg=sysconf(_SC_PAGESIZE); uint64_t base=a&~(uint64_t)(pg-1);
    *off=a-base; *mlen=(*off+len+pg-1)&~(size_t)(pg-1);
    void *p=mmap(0,*mlen,PROT_READ,MAP_SHARED,fd,(off_t)base);
    if(p==MAP_FAILED){perror("mmap");exit(1);} return (volatile uint8_t*)p;
}
int main(int c,char**v){
    if(c<4){fprintf(stderr,"usage: memtool dump ADDR LEN | usage ADDR LEN BLK\n");return 2;}
    uint64_t a=strtoull(v[2],0,0); size_t len=strtoull(v[3],0,0);
    int fd=open("/dev/mem",O_RDONLY|O_SYNC); if(fd<0){perror("/dev/mem");return 1;}
    if(!strcmp(v[1],"dump")){
        size_t done=0; static uint8_t buf[65536];
        while(done<len){ size_t n=len-done>sizeof buf?sizeof buf:len-done, off,ml;
            volatile uint8_t*p=map(fd,a+done,n,&off,&ml);
            for(size_t i=0;i<n;i+=4){uint32_t w=*(volatile uint32_t*)(p+off+i); memcpy(buf+i,&w,4);}
            fwrite(buf,1,n,stdout); munmap((void*)p,ml); done+=n; }
    } else if(!strcmp(v[1],"usage") && c>4){
        size_t blk=strtoull(v[4],0,0);
        for(size_t b=0;b<len;b+=blk){ size_t off,ml; volatile uint8_t*p=map(fd,a+b,blk,&off,&ml);
            size_t nz=0; for(size_t i=0;i<blk;i+=4){uint32_t w=*(volatile uint32_t*)(p+off+i); nz+=(w&0xff)!=0;nz+=(w>>8&0xff)!=0;nz+=(w>>16&0xff)!=0;nz+=(w>>24)!=0;}
            printf("%08llx %zu\n",(unsigned long long)(a+b),nz); munmap((void*)p,ml);}
    } else return 2;
    return 0;
}
