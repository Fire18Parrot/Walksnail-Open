/* chainlag MS [PIN] — mean time lag between the four gain chains' updates.
 *
 * avlive sums the four 6-bit chain gains into one sample per AGC update. If the chains are
 * updated one after the other inside the ~5.1 us loop, each chain's update is an extra sample
 * of the same video at a different instant: interleaving them would multiply the horizontal
 * resolution (16 -> up to 64 samples per line).
 *
 * Each of the three words is timestamped separately (~0.4 us apart), so a chain's transition
 * time is known to ~1 us; matching transitions across chains over thousands of loops and
 * averaging gives the lag to ~0.01 us. Prints, per chain, the mean signed lag against chain 0
 * and its standard error.
 *
 * Fields: 0 = 0x408 bits 24-29, 1 = 0x40c bits 24-29, 2 = 0x40c bits 8-13, 3 = 0x410 bits 8-13.
 * usage: chainlag MS [PIN]      (reads only; 0x0d8 pinned to PIN if given and restored)
 */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

#define BB_BASE 0x60680000u
#define MAXN (1 << 18)
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
static volatile int stop;
static void onsig(int s) { (void)s; stop = 1; }

static double ft[4][MAXN];
static int fn[4];

int main(int c, char **v) {
  if (c < 2) { fprintf(stderr, "usage: chainlag MS [PIN]\n"); return 2; }
  int ms = atoi(v[1]);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("/dev/mem"); return 1; }
  volatile uint32_t *bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, BB_BASE);
  close(fd);
  if (bb == MAP_FAILED) { perror("mmap"); return 1; }
  uint32_t orig = 0; int pinned = 0;
  if (c > 2) { orig = bb[0xd8 / 4]; bb[0xd8 / 4] = (uint32_t)strtoul(v[2], 0, 0); pinned = 1; }
  signal(SIGINT, onsig); signal(SIGTERM, onsig);

  int last[4], have[4] = { 0, 0, 0, 0 };
  double ptt[4];
  uint64_t tend = cntvct() + (uint64_t)ms * 250000u;
  long iters = 0;
  double t0us = 0;
  while (!stop && cntvct() < tend) {
    uint64_t a0 = cntvct();
    uint32_t w1 = bb[0x408 / 4];
    uint64_t a1 = cntvct();
    uint32_t w2 = bb[0x40c / 4];
    uint64_t a2 = cntvct();
    uint32_t w3 = bb[0x410 / 4];
    uint64_t a3 = cntvct();
    if (!iters) t0us = a0 / 250.0;
    double t[3] = { (a0 + a1) / 500.0 - t0us, (a1 + a2) / 500.0 - t0us, (a2 + a3) / 500.0 - t0us };
    int val[4] = { (int)((w1 >> 24) & 0x3f), (int)((w2 >> 24) & 0x3f), (int)((w2 >> 8) & 0x3f), (int)((w3 >> 8) & 0x3f) };
    const double tt[4] = { t[0], t[1], t[1], t[2] };
    for (int f = 0; f < 4; f++) {
      if (!have[f]) { last[f] = val[f]; ptt[f] = tt[f]; have[f] = 1; continue; }
      if (val[f] != last[f]) {
        if (fn[f] < MAXN) ft[f][fn[f]++] = 0.5 * (ptt[f] + tt[f]);
        last[f] = val[f];
      }
      ptt[f] = tt[f];
    }
    iters++;
  }
  if (pinned) bb[0xd8 / 4] = orig;
  fprintf(stderr, "%ld iterations in %d ms (%.2f us per iteration)\n", iters, ms,
          iters ? (double)ms * 1000.0 / iters : 0.0);
  for (int f = 0; f < 4; f++) fprintf(stderr, "field %d: %d transitions (%.0f/s)\n", f, fn[f], fn[f] * 1000.0 / ms);

  /* match chain f's transitions to the nearest chain-0 transition within +-2.5 us */
  for (int f = 1; f < 4; f++) {
    if (!fn[0] || !fn[f]) continue;
    double sum = 0, sum2 = 0; long n = 0;
    int j = 0;
    for (int i = 0; i < fn[0]; i++) {
      while (j + 1 < fn[f] && ft[f][j + 1] < ft[0][i]) j++;
      double best = 0; int have_best = 0;
      for (int k = j; k <= j + 1 && k < fn[f]; k++) {
        double d = ft[f][k] - ft[0][i];
        if (d > -2.6 && d < 2.6 && (!have_best || (d < 0 ? -d : d) < (best < 0 ? -best : best))) { best = d; have_best = 1; }
      }
      if (have_best) { sum += best; sum2 += best * best; n++; }
    }
    if (n > 2) {
      double mean = sum / n;
      double var = sum2 / n - mean * mean; if (var < 0) var = 0;
      fprintf(stderr, "chain %d - chain 0: mean lag %+7.3f us  sd %.3f  se %.3f  (%ld matches)\n",
              f, mean, var > 0 ? sqrt(var) : 0.0, sqrt(var / n), n);
    }
  }
  /* period estimate from chain 0's intervals */
  if (fn[0] > 10) {
    static double iv[MAXN];
    for (int i = 1; i < fn[0]; i++) iv[i - 1] = ft[0][i] - ft[0][i - 1];
    int m = fn[0] - 1;
    for (int i = 1; i < m; i++) { double k = iv[i]; int j = i; while (j > 0 && iv[j - 1] > k) { iv[j] = iv[j - 1]; j--; } iv[j] = k; }
    fprintf(stderr, "chain 0 median interval %.3f us\n", iv[m / 2]);
  }
  return 0;
}
