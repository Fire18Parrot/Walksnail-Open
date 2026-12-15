/* chainfast WORD MS [PIN] — how fast does ONE gain field change, and when within the loop period?
 *
 * The four chain gain fields live in 0x408 and 0x40c and are summed by avlive into one sample per
 * update. If the chains change at *staggered* instants inside the ~4.5 us AGC loop, their individual
 * change times are extra samples of the same line (up to 4x the horizontal resolution). The older
 * chainph tool polls three words per iteration (2.4 us), which cannot resolve a 2 us stagger.
 * This one polls a single word in a tight loop (~0.6 us), timestamps every change with CNTVCT and
 * prints the interval histogram plus the change phase within the period.
 *
 * usage: chainfast WORD MS [PIN]   (WORD in 0x000..0x7fc, 4-byte aligned)
 * Reads only; the LO slot 0x0d8 is pinned to PIN if given and restored at exit.
 */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <math.h>
#include <unistd.h>

#define BB_BASE 0x60680000u
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
static volatile int stop;
static void onsig(int s) { (void)s; stop = 1; }

int main(int c, char **v) {
  if (c < 3) { fprintf(stderr, "usage: chainfast WORD MS [PIN]\n"); return 2; }
  uint32_t word = strtoul(v[1], 0, 0) & 0x7fc;
  int ms = atoi(v[2]);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("/dev/mem"); return 1; }
  volatile uint32_t *bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, BB_BASE);
  close(fd);
  if (bb == MAP_FAILED) { perror("mmap"); return 1; }
  uint32_t orig = 0; int pinned = 0;
  if (c > 3) { orig = bb[0xd8 / 4]; bb[0xd8 / 4] = (uint32_t)strtoul(v[3], 0, 0); pinned = 1; }
  signal(SIGINT, onsig); signal(SIGTERM, onsig);
  enum { N = 1 << 19 };
  static uint64_t t[N];
  static uint32_t x[N];
  int n = 0;
  uint32_t last = ~0u;
  uint64_t t_end = cntvct() + (uint64_t)ms * 250000u;
  uint64_t t_first = 0, t_last = 0;
  while (!stop && cntvct() < t_end && n < N) {
    uint64_t a = cntvct();
    uint32_t w = bb[word / 4];
    uint64_t b = cntvct();
    uint32_t val = w;
    if (val != last) {
      if (n == 0) t_first = a;
      t[n] = (a + b) / 2; x[n] = val; n++;
      last = val;
    }
    t_last = b;
  }
  if (pinned) bb[0xd8 / 4] = orig;
  if (n < 8) { fprintf(stderr, "%03x: only %d changes in %d ms (radio idle?)\n", word, n, ms); return 3; }
  /* intervals */
  double per = (double)(t_last - t_first) / 250.0;  /* us */
  static double iv[N];
  for (int i = 1; i < n; i++) iv[i - 1] = (double)(t[i] - t[i - 1]) / 250.0;
  int m = n - 1;
  for (int i = 1; i < m; i++) { double key = iv[i]; int j = i; while (j > 0 && iv[j - 1] > key) { iv[j] = iv[j - 1]; j--; } iv[j] = key; }
  double med = iv[m / 2];
  fprintf(stderr, "%03x: %d changes in %.1f ms (%.0f/s), median interval %.3f us, period estimate %.3f us\n",
          word, n, per / 1000.0, n / (per / 1000.0), med, med);
  /* histogram of intervals in 0.25 us bins to 8 us */
  int h[32] = { 0 };
  for (int i = 0; i < m; i++) { int k = (int)(iv[i] / 0.25); if (k > 31) k = 31; h[k]++; }
  fprintf(stderr, "  interval histogram (0.25 us bins):\n  ");
  for (int k = 0; k < 32; k++) if (h[k]) fprintf(stderr, "%.2f:%d ", k * 0.25, h[k]);
  fprintf(stderr, "\n");
  /* phase of each change within the median period */
  int hp[40] = { 0 };
  for (int i = 0; i < n; i++) {
    double ph = fmod((double)(t[i] - t[0]) / 250.0, med) / med;
    int k = (int)(ph * 20); if (k > 19) k = 19; hp[k]++;
  }
  fprintf(stderr, "  phase within the period (20 bins): ");
  for (int k = 0; k < 20; k++) fprintf(stderr, "%d ", hp[k]);
  fprintf(stderr, "\n");
  /* distinct 6-bit field values seen (bits 24-29 and 8-13) */
  int nv = 0; uint32_t vals[64];
  for (int i = 0; i < n; i++) { uint32_t q = x[i]; int s = 0;
    for (int k = 0; k < nv; k++) if (vals[k] == q) { s = 1; break; }
    if (!s && nv < 64) vals[nv++] = q; }
  fprintf(stderr, "  distinct words: %d\n", nv);
  return 0;
}
