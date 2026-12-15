/* pktcap: read-only probe of the radio packet block 0x60640000-0x6067ffff from Linux.
 *   pktcap map  [ROUNDS]        - per word of 0x60640000..+0x40000: changes over ROUNDS full passes
 *   pktcap cap  ADDR N          - N back-to-back 32-bit reads of ADDR, raw u32 to stdout
 *   pktcap capr ADDR WORDS N    - N passes over WORDS consecutive words, raw to stdout       */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#define BASE 0x60640000u
#define SIZE 0x40000u
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
int main(int c, char **v) {
  int fd = open("/dev/mem", O_RDONLY | O_SYNC); if (fd < 0) { perror("mem"); return 1; }
  volatile uint32_t *m = mmap(0, SIZE, PROT_READ, MAP_SHARED, fd, BASE); if (m == MAP_FAILED) { perror("mmap"); return 1; }
  if (c >= 2 && !strcmp(v[1], "map")) {
    int R = c > 2 ? atoi(v[2]) : 8; uint32_t n = SIZE / 4;
    uint32_t *first = malloc(n * 4), *last = malloc(n * 4), *ch = calloc(n, 4), *tg = calloc(n, 4);
    for (uint32_t i = 0; i < n; i++) first[i] = last[i] = m[i];
    double t0 = now();
    for (int r = 0; r < R; r++) for (uint32_t i = 0; i < n; i++) { uint32_t x = m[i]; ch[i] += x != last[i]; tg[i] |= x ^ first[i]; last[i] = x; }
    fprintf(stderr, "%d passes in %.3f s\n", R, now() - t0);
    for (uint32_t i = 0; i < n; i++) if (ch[i]) printf("%08x %u %08x %08x\n", BASE + 4 * i, ch[i], tg[i], last[i]);
    return 0;
  }
  if (c >= 4 && !strcmp(v[1], "cap")) {
    uint32_t a = strtoul(v[2], 0, 0), N = strtoul(v[3], 0, 0); uint32_t *b = malloc(N * 4);
    volatile uint32_t *p = m + (a - BASE) / 4; double t0 = now();
    for (uint32_t k = 0; k < N; k++) b[k] = *p;
    fprintf(stderr, "%u reads in %.6f s\n", N, now() - t0); fwrite(b, 4, N, stdout); return 0;
  }
  if (c >= 5 && !strcmp(v[1], "capr")) {
    uint32_t a = strtoul(v[2], 0, 0), W = strtoul(v[3], 0, 0), N = strtoul(v[4], 0, 0); uint32_t *b = malloc((size_t)N * W * 4);
    volatile uint32_t *p = m + (a - BASE) / 4; double t0 = now();
    for (uint32_t k = 0; k < N; k++) for (uint32_t i = 0; i < W; i++) b[(size_t)k * W + i] = p[i];
    fprintf(stderr, "%u x %u reads in %.6f s\n", N, W, now() - t0); fwrite(b, 4, (size_t)N * W, stdout); return 0;
  }
  fprintf(stderr, "usage: pktcap map [R] | cap ADDR N | capr ADDR WORDS N\n"); return 2;
}
