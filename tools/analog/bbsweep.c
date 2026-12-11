/* bbsweep PIN MS SKIP OFF...: single-bit sweep for a faster gain loop.
 * With the RX LO slot 0x0d8 pinned to PIN (firmware running), for each OFF and each bit 0..31: print
 * "@OFF BIT" (flushed, so a hang is attributable), flip that bit, measure the gain loop for MS ms, restore,
 * and print the update statistics. A baseline (no write) is measured before every word.
 * SKIP: number of (word, bit) trials to skip from the start (resume after a hang).
 * Stats: gain updates (changes of the four-chain gain sum, grouped within 1.5 us), median interval between
 * updates in ns, and how many intervals were shorter than 4.2 us (the stock loop never updates faster than
 * every ~5.16 us; a faster loop shows up here first).
 * BBSWEEP_P23=1 also allows 0x200-0x3ff (never swept before 2026-12-10). Refused there: the page headers
 * 0x200/0x300, the DMA buffer addresses 0x308/0x340 (a flipped bit would point the radio's DMA at random
 * memory) and the link hash ID 0x320/0x324. Words the firmware also writes at runtime (see p23sweep.sh)
 * may be rewritten by it during a trial: "rb" shows what was read back right after the write. */
#define _GNU_SOURCE
#include <unistd.h>
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
static volatile uint32_t *m;
static uint32_t pin;
/* BBSWEEP_BRC=1: second metric for the "trick the frame detector" sweep: the RTOS's broadcast-frame-end
 * interrupt counter (rx_br_end_isr, RTOS RAM 0x8a4ac868, identity-mapped) and a checksum of the first 4 KiB of
 * the RX de-interleave DMA buffer (0x30170000). Both are frozen while no digital frame is detected. */
static volatile uint32_t *brc_p, *dma_p;
static uint32_t dsum(void) { uint32_t h = 0; if (dma_p) for (int i = 0; i < 1024; i++) h = h * 31 + dma_p[i]; return h; }
static uint32_t brc(void) { return brc_p ? brc_p[0x868 / 4] : 0; }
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
/* is the gain loop running? If not, pulse the baseband reset (long pulses, settling time) up to 20 times. */
static int revive(unsigned ms, int rst) {
  unsigned n, md, f, st;
  usleep(200000); measure(ms, &n, &md, &f, &st);
  for (int k = 0; k < 20 && n < 50 && rst; k++) {
    uint32_t c = m[0]; m[0] = c | 1; usleep(50000); m[0] = c & ~1u; usleep(500000 + 100000 * k);
    measure(ms, &n, &md, &f, &st); printf("long reset %d: up %u\n", k, n); fflush(stdout);
  }
  return n >= 50;
}

int main(int c, char **v) {
  if (c < 5) { fprintf(stderr, "usage: bbsweep PIN MS SKIP OFF...\n"); return 2; }
  int p23 = getenv("BBSWEEP_P23") && atoi(getenv("BBSWEEP_P23"));
  /* BBSWEEP_P0=1: also the never-swept words of 0x060-0x0fc and the formerly refused 0x104, 0x108, 0x128, 0x12c,
   * 0x1a4, 0x1fc. Still refused there: frame program 0x040-0x05f, frame/sweep timing 0x0a0-0x0a4 and 0x0b0-0x0b4,
   * the RF-chip SPI/control word 0x0c0, the LO words 0x0d0-0x0f8. */
  int p0 = getenv("BBSWEEP_P0") && atoi(getenv("BBSWEEP_P0"));
  /* BBSWEEP_RESET=1: pulse the baseband reset (BB_CTRL bit 0) after each flip and after each restore, to catch
   * settings latched only at reset. A reset also revives a stopped gain loop, so kill bits cost no power-cycle.
   * In this mode 0x000 (BB_CTRL) itself may be swept: bit 0 is skipped, the flip is applied with the pulse. */
  int rst = getenv("BBSWEEP_RESET") && atoi(getenv("BBSWEEP_RESET"));
  pin = strtoul(v[1], 0, 0); unsigned ms = strtoul(v[2], 0, 0), skip = strtoul(v[3], 0, 0), trial = 0;
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[0xd8 / 4];
  if (getenv("BBSWEEP_BRC") && atoi(getenv("BBSWEEP_BRC"))) {
    int fr = open("/dev/mem", O_RDONLY | O_SYNC);
    brc_p = mmap(0, 0x1000, PROT_READ, MAP_SHARED, fr, 0x8a4ac000); dma_p = mmap(0, 0x1000, PROT_READ, MAP_SHARED, fr, 0x30170000);
    if (brc_p == MAP_FAILED || dma_p == MAP_FAILED) return 1;
  }
  for (int a = 4; a < c; a++) {
    char *e_; uint32_t off = strtoul(v[a], &e_, 0) & 0x7fc; int fsh = -1, fw = 0;
    if (*e_ == ':') { fsh = strtoul(e_ + 1, &e_, 0); if (*e_ == ':') fw = strtoul(e_ + 1, 0, 0); if (fw < 1 || fw > 8 || fsh + fw > 32) return 2; }
    /* BBSWEEP_FP=1: the frame program 0x040-0x05c (per-slot state codes; a bad value can hang the radio until a
     * power-cycle, so run with the log streamed off the goggles and resume with SKIP) */
    if (rst && off == 0x000) goto allowed;
    if (getenv("BBSWEEP_FP") && atoi(getenv("BBSWEEP_FP")) && off >= 0x040 && off < 0x060) goto allowed;
    if (p0 && ((off >= 0x060 && off < 0x100 && !(off >= 0x0a0 && off <= 0x0a4) && !(off >= 0x0b0 && off <= 0x0b4) &&
               off != 0x0c0 && !(off >= 0x0d0 && off <= 0x0f8)) ||
               off == 0x104 || off == 0x108 || off == 0x128 || off == 0x12c || off == 0x1a4 || off == 0x1fc)) goto allowed;
    /* hard refusals: frame program, 0x1f8, transmit/power/RF-chip/lock words, the LO slots, outside 0x100-0x1ff */
    if (off < 0x100 || off >= (p23 ? 0x400 : 0x200) || off == 0x1f8 || off == 0x200 || off == 0x300 ||
        off == 0x308 || off == 0x340 || off == 0x320 || off == 0x324 || off == 0x104 || off == 0x108 || off == 0x128 || off == 0x12c ||
        off == 0x144 || off == 0x148 || off == 0x14c || off == 0x190 || off == 0x198 || off == 0x1a4 ||
        off == 0x1b0 || off == 0x1b4 || off == 0x1b8 || off == 0x1fc) { printf("%03x refused\n", off); trial += 32; continue; }
  allowed:;
    uint32_t orig = m[off / 4]; unsigned n, md, f, st;
    if (trial + 32 <= skip) { trial += 32; continue; }
    if (getenv("BBSWEEP_STOPDEAD") && !revive(ms, rst)) { printf("DEAD before %03x: resume with SKIP %u\n", off, trial); return 4; }
    uint32_t b0 = brc(), d0 = dsum();
    measure(ms, &n, &md, &f, &st);
    printf("%03x base %08x up %u med %u fast %u steps %u br %u dma %d\n", off, orig, n, md, f, st, brc() - b0, dsum() != d0); fflush(stdout);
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
    int retried = 0;
    for (int bit = 0; bit < 32; bit++, trial++) {
      if (trial < skip) continue;
      if (off == 0x040 && bit == 3) { printf("040  3 skipped (stops the gain loop until a power-cycle)\n"); continue; }
      if (off == 0x370 && bit == 0 && rst) { printf("370  0 skipped (with a reset, freezes the goggles)\n"); continue; }
      if (off == 0x104 && bit == 0) { printf("104  0 skipped (stops the gain loop until a power-cycle)\n"); continue; }
      printf("@%03x %d\n", off, bit); fflush(stdout);
      uint32_t val = orig ^ (1u << bit);
      if (rst && off == 0x000 && bit == 0) { printf("000  0 skipped (the reset bit)\n"); printf("@000 0\n"); continue; }
      uint32_t b0 = brc(), d0 = dsum();
      m[off / 4] = val;
      if (rst) { uint32_t c = m[0]; m[0] = c | 1; usleep(2000); m[0] = c & ~1u; usleep(20000); }
      uint32_t rb = m[off / 4];
      measure(ms, &n, &md, &f, &st);
      uint32_t bd = brc() - b0; int dd = dsum() != d0;
      m[off / 4] = orig;
      if (rst) { uint32_t c = m[0]; m[0] = c | 1; usleep(2000); m[0] = c & ~1u; usleep(20000); }
      uint32_t rr = m[off / 4];
      printf("%03x %2d %08x rb %08x up %u med %u fast %u steps %u br %u dma %d%s%s\n", off, bit, val, rb, n, md, f, st, bd, dd,
             (bd || dd) ? " DETECT" : "", rr != orig ? " RESTORE-MISMATCH" : "");
      fflush(stdout);
      if (getenv("BBSWEEP_STOPDEAD") && n < 50) {     /* loop stalled: revive it, then retry the trial once */
        if (!revive(ms, rst)) { printf("DEAD after %03x bit %d: resume with SKIP %u\n", off, bit, trial + 1);
                                m[0xd8 / 4] = before; return 4; }
        if (!retried) { retried = 1; bit--; trial--; printf("retry\n"); continue; }
        printf("KILL %03x %d (dead twice)\n", off, bit);
      }
      retried = 0;
    }
  }
  m[0xd8 / 4] = before; return 0;
}
