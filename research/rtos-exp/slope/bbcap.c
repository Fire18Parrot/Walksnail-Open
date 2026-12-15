/* bbcap: back-to-back reads of one baseband word from Linux (read-only).
 *   bbcap OFF N [DELAY_MS [PIN]] - wait DELAY_MS, then N reads of 0x60680000+OFF; raw u32 to stdout,
 *                              with PIN (a PLL word): rewrite the LO slots 0x0d0/0d4/0d8/0e8/0f8 to PIN
 *                              before every 32 reads, so the running firmware's steps stay on that frequency;
 *                              optional MASK picks the slots (1=0d0 2=0d4 4=0d8 8=0e8 16=0f8; default 31);
 *                              then N/256 u64 CLOCK_MONOTONIC ns stamps (one before each 256 reads);
 *                              "N reads in S s" to stderr                                       */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
int main(int c, char **v) {
  if (c < 3) { fprintf(stderr, "usage: bbcap OFF N [DELAY_MS]\n"); return 2; }
  uint32_t off = strtoul(v[1], 0, 0), n = strtoul(v[2], 0, 0);
  if (off >= 0x800 || (off & 3)) { fprintf(stderr, "OFF must be < 0x800, aligned\n"); return 2; }
  uint32_t pin = c > 4 ? strtoul(v[4], 0, 0) : 0, mask = c > 5 ? strtoul(v[5], 0, 0) & 31 : 31;
  static const uint32_t slot[5] = { 0xd0, 0xd4, 0xd8, 0xe8, 0xf8 };
  uint32_t before[5] = { 0 };
  int fd = open("/dev/mem", (pin ? O_RDWR : O_RDONLY) | O_SYNC); if (fd < 0) { perror("mem"); return 1; }
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ | (pin ? PROT_WRITE : 0), MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) { perror("mmap"); return 1; }
  n &= ~255u; uint32_t *b = malloc((size_t)n * 4); uint64_t *ts = malloc((n / 256) * 8); if (!b || !ts) return 1;
  for (uint32_t k = 0; k < n; k++) b[k] = 0;                 /* fault the buffers in first */
  for (uint32_t k = 0; k < n / 256; k++) ts[k] = 0;
  if (c > 3) usleep(atoi(v[3]) * 1000);
  for (int i = 0; i < 5; i++) before[i] = m[slot[i] / 4];
  volatile uint32_t *p = m + off / 4; double t0 = now();
  struct timespec t;
  for (uint32_t k = 0; k < n; k += 256) {
    clock_gettime(CLOCK_MONOTONIC, &t); ts[k / 256] = (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
    for (uint32_t j = 0; j < 256; j++) {
      if (pin && !(j & 31)) for (int i = 0; i < 5; i++) if (mask >> i & 1) m[slot[i] / 4] = pin;
      b[k + j] = *p;
    }
  }
  fprintf(stderr, "%u reads in %.6f s\n", n, now() - t0);
  if (pin) for (int i = 0; i < 5; i++) if ((mask >> i & 1) && i != 1) m[slot[i] / 4] = before[i];  /* 0x0d4: the search rewrites it */
  fwrite(b, 4, n, stdout); fwrite(ts, 8, n / 256, stdout); return 0;
}
