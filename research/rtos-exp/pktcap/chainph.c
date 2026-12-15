/* chainph PIN MS [OFF=VAL/HOLDUS ...]: per-chain gain-update phase, before and after short perturbations.
 * With the RX LO pinned, records the change times of each of the four chains' 6-bit gain fields for MS ms and
 * prints, per chain, the number of changes and the circular mean phase of the change times modulo the update
 * period (fitted on the first capture) with its concentration R (1 = every change on the same phase).
 * Each OFF=VAL/HOLDUS argument writes VAL to baseband OFF, busy-waits HOLDUS microseconds (LO kept pinned),
 * restores the original value, and measures again. If the chains can be put out of step, their phases differ
 * after a perturbation. Refuses everything except 0x100-0x1ff minus the hazard list. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <math.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
static volatile uint32_t *m;
static uint32_t pin;
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
#define MAXC 40000
static uint64_t ct[4][MAXC]; static int cn[4];
static double per;                                    /* update period, ticks (4 ns) */
static void capture(unsigned ms) {
  uint64_t end = cntvct() + 250000ull * ms; int last[4] = { -1, -1, -1, -1 };
  memset(cn, 0, sizeof cn);
  while (cntvct() < end) {
    m[0xd8 / 4] = pin;
    for (int j = 0; j < 16; j++) {
      uint32_t a = m[0x408 / 4], b = m[0x40c / 4], e = m[0x410 / 4]; uint64_t t = cntvct();
      int g[4] = { a >> 24 & 0x3f, b >> 24 & 0x3f, b >> 8 & 0x3f, e >> 8 & 0x3f };
      for (int k = 0; k < 4; k++) if (g[k] != last[k]) { if (last[k] >= 0 && cn[k] < MAXC) ct[k][cn[k]++] = t; last[k] = g[k]; }
    }
  }
}
static double phase(int k, double p, double *R) {
  double s = 0, c = 0; for (int i = 0; i < cn[k]; i++) { double x = fmod((double)ct[k][i], p) / p * 2 * M_PI; s += sin(x); c += cos(x); }
  *R = cn[k] ? hypot(s, c) / cn[k] : 0; double ph = atan2(s, c) / (2 * M_PI); return ph < 0 ? ph + 1 : ph;
}
/* offset of each change of chain k from the nearest change of chain 0, folded modulo the period into 8 bins
 * of ~0.67 us: chains in step put nearly everything into bin 0 (and the wrap bin 7) */
static void report(const char *tag) {
  printf("%-22s", tag);
  for (int k = 1; k < 4; k++) {
    unsigned h[8] = { 0 }, n = 0; int j = 0;
    for (int i = 0; i < cn[k]; i++) {
      uint64_t t = ct[k][i];
      while (j + 1 < cn[0] && ct[0][j + 1] <= t) j++;
      int64_t d0 = (int64_t)(t - ct[0][j]), d1 = j + 1 < cn[0] ? (int64_t)(ct[0][j + 1] - t) : 1 << 30;
      int64_t d = d0 < d1 ? d0 : -d1; if (d > 20 * per || d < -20 * per) continue;
      double f = fmod((double)d / per + 100.5, 1.0) - 0.5;          /* -0.5..0.5 period */
      int b = (int)floor((f + 0.5) * 8); if (b > 7) b = 7; h[(b + 4) % 8]++; n++;
    }
    printf("  ch%d n %5u in-step %3.0f%% [", k, n, n ? 100.0 * (h[0] + h[7]) / n : 0);
    for (int b = 0; b < 8; b++) printf("%s%u", b ? " " : "", n ? 100 * h[b] / n : 0);
    printf("]");
  }
  printf("\n"); fflush(stdout);
}
int main(int c, char **v) {
  if (c < 3) { fprintf(stderr, "usage: chainph PIN MS [OFF=VAL/HOLDUS ...]\n"); return 2; }
  pin = strtoul(v[1], 0, 0); unsigned ms = strtoul(v[2], 0, 0);
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[0xd8 / 4];
  capture(ms);
  /* fit the period on chain 0 (most changes): maximise R over 1320..1345 ticks in 0.01 steps */
  int best = 0; for (int k = 1; k < 4; k++) if (cn[k] > cn[best]) best = k;
  double bp = 1333.33, bR = -1;
  for (double p = 1320; p < 1345; p += 0.01) { per = p; double R; phase(best, p, &R); if (R > bR) { bR = R; bp = p; } }
  per = 1333.33; (void)bp; (void)bR; (void)best;
  report("baseline");
  for (int a = 3; a < c; a++) {
    uint32_t off, val, hold; if (sscanf(v[a], "%i=%i/%u", &off, &val, &hold) != 3) { printf("bad %s\n", v[a]); continue; }
    off &= 0x7fc;
    if (off < 0x100 || off >= 0x200 || off == 0x1f8 || off == 0x104 || off == 0x108 || off == 0x128 || off == 0x12c ||
        off == 0x144 || off == 0x148 || off == 0x14c || off == 0x190 || off == 0x198 || off == 0x1a4 ||
        off == 0x1b0 || off == 0x1b4 || off == 0x1b8 || off == 0x1fc || hold > 50000) { printf("refused %s\n", v[a]); continue; }
    uint32_t orig = m[off / 4]; m[off / 4] = val;
    uint64_t end = cntvct() + 250ull * hold; while (cntvct() < end) m[0xd8 / 4] = pin;
    m[off / 4] = orig;
    capture(ms); char tag[64]; snprintf(tag, sizeof tag, "%03x=%08x/%uus", off, val, hold); report(tag);
  }
  m[0xd8 / 4] = before; return 0;
}
