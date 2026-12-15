/* clkagc PIN MS ADDR VAL [ADDR VAL ...]: measure the gain-loop period with a candidate clock register
 * set to VAL. For each pair: print "@ADDR=VAL orig" (flushed, so a hang is attributable), write VAL,
 * measure the gain loop for MS ms (RX LO slot 0x0d8 pinned to PIN, like bbsweep), restore the original
 * value, verify readback, print stats. Measurement is identical to bbsweep's: four-chain gain sum,
 * changes grouped within 1.5 us, median interval in ns. Stock period is ~5330-5390 ns; a faster
 * sample clock shows as a smaller med. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
static volatile uint32_t *m;
static uint32_t pin;
static int fd;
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
  unsigned f = 0; for (unsigned i = 0; i < k; i++) if (iv[i] < 250 * 42 / 10) f++;   /* < 4.2 us */
  qsort(iv, k, sizeof iv[0], cmpu);
  *nup = n; *med_ns = k ? iv[k / 2] * 4 : 0; *fast = f; *steps = st;
}
/* /dev/mem pread/pwrite EFAULTs here, so map pages like busybox devmem does. */
#define MAXMAP 16
static struct { uint32_t base; volatile uint32_t *p; } maps[MAXMAP];
static int nmaps;
static volatile uint32_t *mapword(uint32_t a) {
  uint32_t pg = a & ~0xfffU;
  for (int i = 0; i < nmaps; i++) if (maps[i].base == pg) return maps[i].p + ((a & 0xfff) >> 2);
  if (nmaps == MAXMAP) { fprintf(stderr, "too many maps\n"); exit(1); }
  volatile uint32_t *p = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, pg);
  if (p == MAP_FAILED) { perror("mmap"); exit(1); }
  maps[nmaps].base = pg; maps[nmaps].p = p; nmaps++;
  return p + ((a & 0xfff) >> 2);
}
static uint32_t rd(uint32_t a) { return *mapword(a); }
static void wr(uint32_t a, uint32_t v) { *mapword(a) = v; }
/* Targets must be aligned and inside the clock controller; anything else is a mistake (a shifted
 * argument list once aimed this tool at physical 0x7 and hung the SoC). */
static int target_ok(uint32_t a) {
  if (a % 4) { printf("refuse %08x: unaligned\n", a); return 0; }
  if (a < 0x60630000 || a > 0x60635ffc) { printf("refuse %08x: outside clock controller\n", a); return 0; }
  return 1;
}
int main(int c, char **v) {
  if (c < 5 || (c - 3) % 2) { fprintf(stderr, "usage: clkagc PIN MS ADDR VAL [ADDR VAL ...]\n"); return 2; }
  pin = strtoul(v[1], 0, 0); unsigned ms = strtoul(v[2], 0, 0);
  printf("clkagc: pin %08x ms %u, %d candidate(s):\n", pin, ms, (c - 3) / 2);
  for (int a = 3; a < c; a += 2) printf("  [%08x] = %lu\n", (unsigned)strtoul(v[a], 0, 0), strtoul(v[a + 1], 0, 0));
  fflush(stdout);
  for (int a = 3; a < c; a += 2)
    if (!target_ok(strtoul(v[a], 0, 0))) { fprintf(stderr, "bad target, stopping\n"); return 2; }
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[0xd8 / 4];
  { unsigned n, md, f, st; measure(ms, &n, &md, &f, &st);
    printf("base        up %u med %u fast %u steps %u\n", n, md, f, st); fflush(stdout); }
  for (int a = 3; a < c; a += 2) {
    uint32_t addr = strtoul(v[a], 0, 0), val = strtoul(v[a + 1], 0, 0);
    uint32_t orig = rd(addr);
    printf("@%08x=%u orig %08x\n", addr, val, orig); fflush(stdout);
    wr(addr, val); uint32_t rb = rd(addr);
    unsigned n, md, f, st;
    measure(ms, &n, &md, &f, &st);
    wr(addr, orig); uint32_t rr = rd(addr);
    printf("%08x=%-3u rb %08x up %u med %u fast %u steps %u restore %08x%s\n",
           addr, val, rb, n, md, f, st, rr, rr == orig ? "" : " RESTORE-MISMATCH");
    fflush(stdout);
  }
  m[0xd8 / 4] = before;
  { unsigned n, md, f, st; measure(ms, &n, &md, &f, &st);
    printf("base        up %u med %u fast %u steps %u\n", n, md, f, st); fflush(stdout); }
  return 0;
}
