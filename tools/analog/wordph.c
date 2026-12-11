/* wordph PIN MS OFF...: does any baseband word update at a different moment than the gain loop?
 * With the RX LO slot 0x0d8 pinned to PIN (as avlive does), reads the gain word 0x408 and one candidate word
 * back to back for MS ms per candidate (read-only apart from the pin). For each candidate prints: its number of
 * changes, the median interval between its changes, and how many of its changes were NOT within 1.5 us of a
 * 0x408 change ("offphase"). A word with many offphase changes updates on its own timer: a second sample stream. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
static int cmpu(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
#define MAXE 400000
static uint64_t tg[MAXE], tw[MAXE]; static uint32_t iv[MAXE];
int main(int c, char **v) {
  if (c < 4) { fprintf(stderr, "usage: wordph PIN MS OFF...\n"); return 2; }
  uint32_t pin = strtoul(v[1], 0, 0); unsigned ms = strtoul(v[2], 0, 0);
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[0xd8 / 4];
  const uint64_t T = 250000000ull, near = T * 15 / 10000000;     /* 1.5 us in 4 ns ticks */
  for (int a = 3; a < c; a++) {
    uint32_t off = strtoul(v[a], 0, 0) & 0xffc;
    if (off >= 0x1000) continue;
    unsigned ng = 0, nw = 0, reads = 0; uint32_t lg = m[0x408 / 4], lw = m[off / 4];
    uint64_t end = cntvct() + T * ms / 1000;
    while (cntvct() < end) {
      m[0xd8 / 4] = pin;
      for (int j = 0; j < 16; j++) {
        uint32_t g = m[0x408 / 4], w = m[off / 4]; uint64_t t = cntvct(); reads++;
        if (g != lg) { lg = g; if (ng < MAXE) tg[ng++] = t; }
        if (w != lw) { lw = w; if (nw < MAXE) tw[nw++] = t; }
      }
    }
    unsigned off_ph = 0, k = 0, gi = 0;
    for (unsigned i = 0; i < nw; i++) {
      while (gi + 1 < ng && tg[gi + 1] <= tw[i]) gi++;
      uint64_t d1 = ng ? (tw[i] > tg[gi] ? tw[i] - tg[gi] : tg[gi] - tw[i]) : ~0ull;
      uint64_t d2 = gi + 1 < ng ? tg[gi + 1] - tw[i] : ~0ull;
      if ((d1 < d2 ? d1 : d2) > near) off_ph++;
      if (i) iv[k++] = (uint32_t)(tw[i] - tw[i - 1]);
    }
    qsort(iv, k, sizeof iv[0], cmpu);
    printf("%03x changes %u (gain %u) med %u ns offphase %u (%.0f%%) reads %u\n", off, nw, ng, k ? iv[k / 2] * 4 : 0,
           off_ph, nw ? 100.0 * off_ph / nw : 0.0, reads);
    fflush(stdout);
  }
  m[0xd8 / 4] = before; return 0;
}
