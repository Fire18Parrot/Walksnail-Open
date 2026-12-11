/* plltest PIN MS BLOCK MUL: does the AGC period follow a PLL? Reprograms the PLL at BLOCK (0x60610000 = A7 cluster,
 * the SPL's "CA7 freq" PLL) to multiplier MUL with the SPL's own sequence (bypass bits 27/26/24 around the change,
 * bits 15:8 = multiplier, ~1000-loop lock wait), measures the gain-update intervals for MS ms, then restores the
 * original control word the same way. Prints the median interval before/during/after. Reversible; a freeze needs
 * a power-cycle. Measurement as in gainhist (4-chain sum of 0x408-0x410 changes). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/mman.h>
static volatile uint32_t *bb, *pll;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
static uint32_t sum(void) { uint32_t s = 0; for (int i = 0; i < 3; i++) s += bb[(0x408 >> 2) + i]; return s; }
static char *pinarg;
static double loopus(void) { double t = now(); for (volatile int i = 0; i < 20000000; i++); return now() - t; }
static void measure(unsigned ms, const char *tag) {
  printf("%s cpu loop %.0f us\n", tag, loopus());
  char cmd[128]; printf("%s: ", tag); fflush(stdout);
  for (int k = 0; k < 3; k++) { snprintf(cmd, sizeof cmd, "SUMMARY=1 ./gainhist %s %u", pinarg, ms); system(cmd); }
}
static void measure_old(unsigned ms, const char *tag) {
  static double iv[200000]; int n = 0; uint32_t last = sum(); double t0 = now(), tl = t0, end = t0 + ms * 1000.0;
  for (double t = t0; t < end; t = now()) { uint32_t s = sum(); if (s != last) { if (t - tl > 1.5 && n < 200000) iv[n++] = t - tl; if (t - tl > 1.5) tl = t; last = s; } }
  int h[200] = {0}; for (int i = 0; i < n; i++) { int b = iv[i] * 4; if (b < 200) h[b]++; }
  int c = 0, med = -1; for (int b = 0; b < 200 && med < 0; b++) { c += h[b]; if (c * 2 >= n) med = b; }
  printf("%s: updates %d, median %.2f us\n", tag, n, med / 4.0 + 0.125); fflush(stdout);
}
static void setmul(uint32_t ctrl_target) {   /* SPL sequence */
  uint32_t r = pll[0];
  pll[0] = r | 0x0c000000; pll[0] = r | 0x0d000000;
  pll[0] = (pll[0] & ~0xff00u) | (ctrl_target & 0xff00);
  for (volatile int i = 0; i < 1000; i++);
  usleep(1000);
  pll[0] = pll[0] & ~0x01000000u; pll[0] = pll[0] & ~0x04000000u;
}
int main(int c, char **v) {
  if (c < 5) { fprintf(stderr, "usage: plltest PIN MS BLOCK MUL\n"); return 2; }
  pinarg = v[1]; unsigned ms = strtoul(v[2], 0, 0); uint32_t blk = strtoul(v[3], 0, 0), mul = strtoul(v[4], 0, 0);
  /* allowed: A7 PLL 0x60610000 (stock mul 100) MUL 0x50-0x78; CEVA PLL 0x64570000 (stock mul 50) MUL 0x28-0x3c */
  if (!((blk == 0x60610000 && mul >= 0x50 && mul <= 0x78) || (blk == 0x64570000 && mul >= 0x28 && mul <= 0x3c))) {
    fprintf(stderr, "refused: 0x60610000 MUL 0x50-0x78 or 0x64570000 MUL 0x28-0x3c\n"); return 2; }
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000);
  pll = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, blk);
  if (bb == MAP_FAILED || pll == MAP_FAILED) return 1;
  uint32_t orig = pll[0];
  printf("ctrl %08x (mul %u) -> mul %u\n", orig, (orig >> 8) & 0xff, mul); fflush(stdout);
  measure(ms, "before");
  printf("@set\n"); fflush(stdout);
  setmul((orig & ~0xff00u) | (mul << 8));
  printf("ctrl now %08x\n", pll[0]); fflush(stdout);
  measure(ms, "during");
  setmul(orig);
  printf("restored %08x%s\n", pll[0], pll[0] == orig ? "" : " MISMATCH"); fflush(stdout);
  measure(ms, "after");
  return 0;
}
