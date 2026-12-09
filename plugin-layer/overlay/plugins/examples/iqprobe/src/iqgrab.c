/*
 * iqgrab -- after iqflip finds baseband control bits that make a candidate
 * sample sink (the RX packet SRAM at 0x60648000) churn, iqgrab latches those
 * bits and captures the sink so we can tell whether the bytes landing there
 * are raw/filtered I/Q (two interleaved 8-bit streams, noise-like) or decoded
 * packet data.
 *
 * Safety, same fence as iqflip:
 *   - Control-bit writes are confined to the baseband block
 *     0x60680000-0x606807ff and refused for any DENY offset (tx/power/FEM/
 *     LNA/RF-chip/reset/DMA-base registers).
 *   - Every control register's original value is journalled to the SD card
 *     (fsync'd) BEFORE it is changed, and restored after the capture. A
 *     left-over latch is undone by `iqflip restore` (same journal format).
 *   - Refuses to run without --i-have-rf-containment: latching an unknown bit
 *     could change what the radio emits.
 *
 *   iqgrab --set ADDR:MASK [--set ADDR:MASK ...] --i-have-rf-containment
 *          [--sink ADDR] [--words N] [--frames K] [--settle-ms N]
 *          [--gap-ms N] [--out FILE] [--journal FILE] [--mem DEV]
 *
 * Output .bin: 32-byte header {magic 'IQGRAB\0\0', sink, words, frames, u_per_frame}
 * then K frames, each: u64 t_ns, then words*4 bytes raw snapshot.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define BB_LO  0x60680000u
#define BB_HI  0x60680800u
#define MAP_LO 0x60680000u
#define MAP_HI 0x60681000u
#define RX_SRAM 0x60648000u

/* DENY offsets: never written (mirror of iqflip/allowlist deny intent). */
static const uint32_t DENY[] = {0x000,0x01C,0x0C0,0x308,0x340,0x344,0x4E4};

#define MAX_SET 32

static const char *mem_path = "/dev/mem";

struct setreq { uint32_t addr, mask, orig; };
static struct setreq sets[MAX_SET];
static int n_set;

static void die(const char *m){ fprintf(stderr,"iqgrab: %s: %s\n",m,strerror(errno)); exit(1); }

static void usage(void){
    fputs("usage: iqgrab --set ADDR:MASK [--set ...] --i-have-rf-containment\n"
          "       [--sink ADDR] [--words N] [--frames K] [--settle-ms N]\n"
          "       [--gap-ms N] [--out FILE] [--journal FILE] [--mem DEV]\n"
          "Latches allowlisted, non-deny baseband bits and dumps the sink.\n",stderr);
    exit(2);
}

static uint32_t parse_u32(const char *s,const char *what){
    char *e; errno=0; unsigned long v=strtoul(s,&e,0);
    if(errno||!*s||*e||v>0xffffffffUL){fprintf(stderr,"iqgrab: bad %s: %s\n",what,s);exit(2);}
    return (uint32_t)v;
}
static uint64_t now_ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000ull+(uint64_t)t.tv_nsec;}

static int is_deny(uint32_t off){
    for(size_t i=0;i<sizeof DENY/sizeof*DENY;i++) if(DENY[i]==off) return 1;
    return 0;
}

static volatile uint32_t *map_rw(void){
    int fd=open(mem_path,O_RDWR|O_SYNC); void *p;
    if(fd<0) die(mem_path);
    p=mmap(NULL,MAP_HI-MAP_LO,PROT_READ|PROT_WRITE,MAP_SHARED,fd,(off_t)MAP_LO);
    if(p==MAP_FAILED) die("mmap bb");
    close(fd); return (volatile uint32_t*)p;
}
static volatile uint32_t *map_ro(uint32_t base,size_t words_n){
    int fd=open(mem_path,O_RDONLY|O_SYNC); void *p;
    if(fd<0) die(mem_path);
    p=mmap(NULL,words_n*4,PROT_READ,MAP_SHARED,fd,(off_t)base);
    if(p==MAP_FAILED) die("mmap sink");
    close(fd); return (volatile uint32_t*)p;
}

/* journal: one "addr orig" line per set, fsync'd, before any write */
static void journal_all(const char *jpath){
    FILE *f=fopen(jpath,"w");
    if(!f) die(jpath);
    for(int i=0;i<n_set;i++) fprintf(f,"%08x %08x\n",sets[i].addr,sets[i].orig);
    fflush(f); if(fsync(fileno(f))) die("journal fsync"); fclose(f);
}
static void journal_clear(const char *jpath){ FILE *f=fopen(jpath,"w"); if(f){fsync(fileno(f));fclose(f);} }

int main(int argc,char **argv){
    uint32_t sink=RX_SRAM, words=4096, frames=256, settle_ms=20, gap_ms=0;
    const char *out="/record/iqprobe/grab.bin";
    const char *jpath="/record/iqprobe/flip.journal";
    int armed=0;

    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"--set")&&i+1<argc){
            if(n_set>=MAX_SET){fprintf(stderr,"iqgrab: too many --set\n");return 2;}
            char *c=strchr(argv[i+1],':'); if(!c){fprintf(stderr,"iqgrab: --set wants ADDR:MASK\n");return 2;}
            *c=0; sets[n_set].addr=parse_u32(argv[i+1],"set addr");
            sets[n_set].mask=parse_u32(c+1,"set mask"); n_set++; i++;
        } else if(!strcmp(argv[i],"--i-have-rf-containment")) armed=1;
        else if(!strcmp(argv[i],"--sink")&&i+1<argc) sink=parse_u32(argv[++i],"sink");
        else if(!strcmp(argv[i],"--words")&&i+1<argc) words=parse_u32(argv[++i],"words");
        else if(!strcmp(argv[i],"--frames")&&i+1<argc) frames=parse_u32(argv[++i],"frames");
        else if(!strcmp(argv[i],"--settle-ms")&&i+1<argc) settle_ms=parse_u32(argv[++i],"settle-ms");
        else if(!strcmp(argv[i],"--gap-ms")&&i+1<argc) gap_ms=parse_u32(argv[++i],"gap-ms");
        else if(!strcmp(argv[i],"--out")&&i+1<argc) out=argv[++i];
        else if(!strcmp(argv[i],"--journal")&&i+1<argc) jpath=argv[++i];
        else if(!strcmp(argv[i],"--mem")&&i+1<argc) mem_path=argv[++i];
        else usage();
    }
    if(n_set==0) usage();
    if(!armed){fprintf(stderr,"iqgrab: refusing without --i-have-rf-containment\n");return 2;}

    /* validate control sets: baseband block, aligned, non-deny */
    for(int i=0;i<n_set;i++){
        uint32_t a=sets[i].addr;
        if(a<BB_LO||a>=BB_HI||(a&3)){fprintf(stderr,"iqgrab: set addr %08x out of writable block\n",a);return 2;}
        if(is_deny(a-BB_LO)){fprintf(stderr,"iqgrab: set addr %08x is DENY, refused\n",a);return 2;}
    }

    volatile uint32_t *bb=map_rw();
    for(int i=0;i<n_set;i++) sets[i].orig=bb[(sets[i].addr-MAP_LO)/4];
    journal_all(jpath);

    /* latch bits */
    for(int i=0;i<n_set;i++){
        uint32_t idx=(sets[i].addr-MAP_LO)/4;
        bb[idx]=sets[i].orig|sets[i].mask;
        (void)bb[idx];
    }
    usleep(settle_ms*1000);

    volatile uint32_t *sp=map_ro(sink,words);
    uint32_t *buf=malloc((size_t)words*4);
    if(!buf) die("malloc");

    int ofd=open(out,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(ofd<0) die(out);
    uint8_t hdr[32]; memset(hdr,0,sizeof hdr);
    memcpy(hdr,"IQGRAB\0\0",8);
    memcpy(hdr+8,&sink,4); memcpy(hdr+12,&words,4); memcpy(hdr+16,&frames,4);
    uint32_t uframe=8+words*4; memcpy(hdr+20,&uframe,4);
    if(write(ofd,hdr,sizeof hdr)!=(ssize_t)sizeof hdr) die("write hdr");

    /* capture + per-frame stats */
    uint32_t *prev=calloc(words,4); if(!prev) die("calloc");
    uint64_t t0=now_ns();
    uint32_t tot_changed=0; double sumv_lo=0,sumv_hi=0; uint32_t nz_frames=0;
    for(uint32_t f=0;f<frames;f++){
        uint64_t ts=now_ns();
        for(uint32_t w=0;w<words;w++) buf[w]=sp[w];
        if(write(ofd,&ts,8)!=8) die("write ts");
        if(write(ofd,buf,(size_t)words*4)!=(ssize_t)(words*4)) die("write frame");
        /* stats: changed words vs prev frame; variance of interleaved bytes */
        uint32_t ch=0; double mlo=0,mhi=0,s2lo=0,s2hi=0; uint32_t n2=words*2;
        for(uint32_t w=0;w<words;w++){
            if(buf[w]!=prev[w]) ch++;
            /* treat 32-bit word as two 16-bit I/Q samples: lo8=I hi8=Q */
            uint16_t s0=buf[w]&0xffff, s1=buf[w]>>16;
            int i0=(int8_t)(s0&0xff), q0=(int8_t)(s0>>8);
            int i1=(int8_t)(s1&0xff), q1=(int8_t)(s1>>8);
            mlo+=i0+i1; mhi+=q0+q1;
            s2lo+=(double)i0*i0+(double)i1*i1; s2hi+=(double)q0*q0+(double)q1*q1;
        }
        mlo/=n2; mhi/=n2;
        double vlo=s2lo/n2-mlo*mlo, vhi=s2hi/n2-mhi*mhi;
        if(f>0){ tot_changed+=ch; if(ch) nz_frames++; sumv_lo+=vlo; sumv_hi+=vhi; }
        memcpy(prev,buf,(size_t)words*4);
        if(gap_ms) usleep(gap_ms*1000);
    }
    uint64_t t1=now_ns();
    close(ofd); munmap((void*)sp,(size_t)words*4);

    /* restore */
    for(int i=0;i<n_set;i++){ uint32_t idx=(sets[i].addr-MAP_LO)/4; bb[idx]=sets[i].orig; (void)bb[idx]; }
    journal_clear(jpath);

    double secs=(double)(t1-t0)/1e9;
    printf("iqgrab: sink=0x%08x words=%u frames=%u in %.3fs (%.0f frames/s)\n",
           sink,words,frames,secs,frames/secs);
    printf("iqgrab: frames_with_change=%u/%u  avg_changed_words/frame=%.1f (of %u)\n",
           nz_frames,frames-1,frames>1?(double)tot_changed/(frames-1):0.0,words);
    printf("iqgrab: mean I-stream var=%.1f  Q-stream var=%.1f (8-bit, 0=static)\n",
           frames>1?sumv_lo/(frames-1):0.0, frames>1?sumv_hi/(frames-1):0.0);
    printf("iqgrab: set:");
    for(int i=0;i<n_set;i++) printf(" %08x|=%08x", sets[i].addr, sets[i].mask);
    printf("  -> restored\n");
    printf("iqgrab: wrote %s\n", out);
    free(buf); free(prev);
    return 0;
}
