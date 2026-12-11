/* gainhist PIN MS: histogram of the intervals between gain updates (four-chain gain sum, changes grouped
 * within 1 us), 0.25 us bins up to 24 us. A 5.33 us AGC window gives peaks at multiples of 5.33 us; a
 * 2.67 us window would add peaks at 2.67, 8.0, ... us. Pins the RX LO like avlive; read-only otherwise. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
int main(int c, char **v) {
  if (c < 3) { fprintf(stderr, "usage: gainhist PIN MS\n"); return 2; }
  uint32_t pin = strtoul(v[1], 0, 0); unsigned ms = strtoul(v[2], 0, 0);
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[0xd8 / 4];
  const uint64_t T = 250000000ull, grp = T / 1000000, end = cntvct() + T * ms / 1000;   /* grp: 1 us */
  static unsigned h[96]; unsigned n = 0, over = 0, reads = 0;
  uint32_t last = 0xffff; uint64_t lastchg = 0, pend_t = 0, prev = 0; int pend = 0;
  while (cntvct() < end) {
    if (pin) m[0xd8 / 4] = pin;
    for (int j = 0; j < 16; j++) {
      uint32_t a = m[0x408 / 4], b = m[0x40c / 4], e = m[0x410 / 4]; uint64_t t = cntvct(); reads++;
      uint32_t x = (a >> 24 & 0x3f) + (b >> 24 & 0x3f) + (b >> 8 & 0x3f) + (e >> 8 & 0x3f);
      if (x != last) { if (!pend) { pend = 1; pend_t = t; } last = x; lastchg = t; }
      else if (pend && t - lastchg > grp) {
        pend = 0;
        if (prev) { uint64_t d = pend_t - prev; unsigned bin = (unsigned)(d * 4 * 1000000 / T); if (bin < 96) h[bin]++; else over++; }
        prev = pend_t; n++;
      }
    }
  }
  if (pin) m[0xd8 / 4] = before;
  if (getenv("SUMMARY")) {      /* one line: updates, median interval, counts in the 2.2-3.2 and 7.4-8.6 us bins */
    unsigned tot = 0, half = 0, med = 0, b3 = 0, b8 = 0;
    for (int i = 0; i < 96; i++) tot += h[i];
    for (int i = 0; i < 96; i++) { half += h[i]; if (half * 2 >= tot) { med = i; break; } }
    for (int i = 9; i < 13; i++) b3 += h[i];
    for (int i = 30; i < 34; i++) b8 += h[i];
    printf("S up %u med %.2f us 2.7us %u 8.0us %u\n", n, med / 4.0 + 0.125, b3, b8);
    return 0;
  }
  printf("updates %u, reads %u (%.2f us/read), over 24us %u\n", n, reads, ms * 1000.0 / reads, over);
  for (int i = 0; i < 96; i++) if (h[i]) printf("%5.2f-%5.2f us %6u %s\n", i / 4.0, (i + 1) / 4.0, h[i], h[i] * 60 / (n ? n : 1) ? "#" : "");
  return 0;
}
