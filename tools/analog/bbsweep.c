/* bbsweep PIN MS SKIP OFF...: single-bit sweep for a faster gain loop.
 * With the RX LO slot 0x0d8 pinned to PIN (firmware running), for each OFF and each bit 0..31: print
 * "@OFF BIT" (flushed, so a hang is attributable), flip that bit, measure the gain loop for MS ms, restore,
 * and print the update statistics. A baseline (no write) is measured before every word.
 * SKIP: number of (word, bit) trials to skip from the start (resume after a hang).
 * Stats: gain updates (changes of the four-chain gain sum, grouped within 1.5 us), median interval between
 * updates in ns, and how many intervals were shorter than 4.2 us (the stock loop never updates faster than
 * every ~5.16 us; a faster loop shows up here first). */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
static volatile uint32_t *m;
static uint32_t pin;
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
static int cmpu(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
#define MAXI 20000
static uint32_t iv[MAXI];
static void measure(unsigned ms, unsigned *nup, unsigned *med_ns, unsigned *fast, unsigned *steps) {
  const uint64_t T = 250000000ull, grp = T * 15 / 10000000, end = cntvct() + T * ms / 1000;
  uint32_t last = 0xffff; uint64_t lastchg = 0, pend_t = 0, prev_up = 0; int pend = 0; unsigned n = 0, k = 0, st = 0;
  while (1) {
    m[0xd8 / 4] = pin;
    for (int j = 0; j < 16; j++) {
      uint32_t a = m[0x408 / 4], b = m[0x40c / 4], e = m[0x410 / 4]; uint64_t t = cntvct();
      uint32_t x = (a >> 24 & 0x3f) + (b >> 24 & 0x3f) + (b >> 8 & 0x3f) + (e >> 8 & 0x3f);
      if (x != last) { if (!pend) { pend = 1; pend_t = t; } if (last != 0xffff) st += x > last ? x - last : last - x; last = x; lastchg = t; }
      else if (pend && t - lastchg > grp) {
        pend = 0; if (prev_up && k < MAXI) iv[k++] = (uint32_t)(pend_t - prev_up); prev_up = pend_t; n++;
      }
    }
    if (cntvct() > end) break;
  }
  unsigned f = 0; for (unsigned i = 0; i < k; i++) if (iv[i] < 250 * 42 / 10) f++;   /* < 4.2 us (ticks of 4 ns) */
  qsort(iv, k, sizeof iv[0], cmpu);
  *nup = n; *med_ns = k ? iv[k / 2] * 4 : 0; *fast = f; *steps = st;
}
int main(int c, char **v) {
  if (c < 5) { fprintf(stderr, "usage: bbsweep PIN MS SKIP OFF...\n"); return 2; }
  pin = strtoul(v[1], 0, 0); unsigned ms = strtoul(v[2], 0, 0), skip = strtoul(v[3], 0, 0), trial = 0;
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[0xd8 / 4];
  for (int a = 4; a < c; a++) {
    char *e_; uint32_t off = strtoul(v[a], &e_, 0) & 0x7fc; int fsh = -1, fw = 0;
    if (*e_ == ':') { fsh = strtoul(e_ + 1, &e_, 0); if (*e_ == ':') fw = strtoul(e_ + 1, 0, 0); if (fw < 1 || fw > 8 || fsh + fw > 32) return 2; }
    /* hard refusals: frame program, 0x1f8, transmit/power/RF-chip/lock words, the LO slots, outside 0x100-0x1ff */
    if (off < 0x100 || off >= 0x200 || off == 0x1f8 || off == 0x104 || off == 0x108 || off == 0x128 || off == 0x12c ||
        off == 0x144 || off == 0x148 || off == 0x14c || off == 0x190 || off == 0x198 || off == 0x1a4 ||
        off == 0x1b0 || off == 0x1b4 || off == 0x1b8 || off == 0x1fc) { printf("%03x refused\n", off); trial += 32; continue; }
    uint32_t orig = m[off / 4]; unsigned n, md, f, st;
    if (trial + 32 <= skip) { trial += 32; continue; }
    measure(ms, &n, &md, &f, &st);
    printf("%03x base %08x up %u med %u fast %u steps %u\n", off, orig, n, md, f, st); fflush(stdout);
    if (fsh >= 0) {                                      /* field mode: every value of bits fsh..fsh+fw-1 */
      uint32_t mask = ((1u << fw) - 1) << fsh;
      for (uint32_t fv = 0; fv < (1u << fw); fv++) {
        uint32_t val = (orig & ~mask) | fv << fsh; if (val == orig) continue;
        printf("@%03x f%d:%d=%u\n", off, fsh, fw, fv); fflush(stdout);
        m[off / 4] = val; uint32_t rb = m[off / 4];
        measure(ms, &n, &md, &f, &st);
        m[off / 4] = orig; uint32_t rr = m[off / 4];
        printf("%03x f%d:%d=%-3u %08x rb %08x up %u med %u fast %u steps %u%s\n", off, fsh, fw, fv, val, rb, n, md, f, st, rr != orig ? " RESTORE-MISMATCH" : "");
        fflush(stdout);
      }
      continue;
    }
    for (int bit = 0; bit < 32; bit++, trial++) {
      if (trial < skip) continue;
      printf("@%03x %d\n", off, bit); fflush(stdout);
      uint32_t val = orig ^ (1u << bit);
      m[off / 4] = val; uint32_t rb = m[off / 4];
      measure(ms, &n, &md, &f, &st);
      m[off / 4] = orig; uint32_t rr = m[off / 4];
      printf("%03x %2d %08x rb %08x up %u med %u fast %u steps %u%s\n", off, bit, val, rb, n, md, f, st, rr != orig ? " RESTORE-MISMATCH" : "");
      fflush(stdout);
    }
  }
  m[0xd8 / 4] = before; return 0;
}
