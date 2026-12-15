/* wcap BASE NWORDS ROUNDS: read NWORDS consecutive 32-bit words at BASE, ROUNDS times back to back, on CPU 3;
 * write raw u32 rounds plus one u64 CLOCK_MONOTONIC ns stamp per 64 rounds (after the data) to stdout. Read-only. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
int main(int c, char **v) {
  if (c < 4) return 2;
  uint32_t base = strtoul(v[1], 0, 0); int nw = atoi(v[2]); long n = atol(v[3]);
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  int fd = open("/dev/mem", O_RDONLY | O_SYNC); if (fd < 0) return 1;
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ, MAP_SHARED, fd, base & ~0xfffu); if (m == MAP_FAILED) return 1;
  m += (base & 0xfff) / 4;
  uint32_t *d = malloc((size_t)n * nw * 4); uint64_t *ts = malloc((n / 64 + 1) * 8); if (!d || !ts) return 1;
  struct timespec t;
  for (long r = 0; r < n; r++) {
    if (!(r & 63)) { clock_gettime(CLOCK_MONOTONIC, &t); ts[r >> 6] = (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec; }
    for (int i = 0; i < nw; i++) d[r * nw + i] = m[i];
  }
  fwrite(d, 4, (size_t)n * nw, stdout); fwrite(ts, 8, n / 64, stdout);
  return 0;
}
