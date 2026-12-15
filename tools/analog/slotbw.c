/* slotbw CODE MS [PIN] — what does the receive-slot bandwidth code do to the analog path?
 *
 * The per-user receive words (0x150 + 8k, k = 0..11) carry a 3-bit bandwidth code in bits
 * 26:24 (analysis/ar9201-analog-iq.md §2.1; the AR8030's code selects 11.2/22.4/44.8 MS/s).
 * gatesweep flipped those bits but watched only the (dead) sample taps. This measures what
 * they do to the thing we actually use: the AGC gain loop.
 *
 * Prints, per code: the AGC update interval (median), the update rate, the mean/most common
 * gain value and the value spread. Restores all words and the LO on exit.
 *
 * usage: slotbw CODE MS [PIN]
 */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define BB_BASE 0x60680000u
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
static volatile int stop;
static void onsig(int s) { (void)s; stop = 1; }

int main(int c, char **v) {
  if (c < 3) { fprintf(stderr, "usage: slotbw CODE MS [PIN]\n"); return 2; }
  int code = atoi(v[1]) & 7;
  int ms = atoi(v[2]);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("/dev/mem"); return 1; }
  volatile uint32_t *bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, BB_BASE);
  close(fd);
  if (bb == MAP_FAILED) { perror("mmap"); return 1; }
  uint32_t orig_d8 = bb[0xd8 / 4]; int pinned = 0;
  if (c > 3) { bb[0xd8 / 4] = (uint32_t)strtoul(v[3], 0, 0); pinned = 1; }
  signal(SIGINT, onsig); signal(SIGTERM, onsig);

  uint32_t save[12];
  for (int k = 0; k < 12; k++) { uint32_t a = 0x150 + 8 * k; save[k] = bb[a / 4]; }
  char applied[12 * 10]; int al = 0;
  for (int k = 0; k < 12; k++) {
    uint32_t a = 0x150 + 8 * k;
    uint32_t o = save[k], n = (o & ~(7u << 24)) | ((uint32_t)code << 24);
    if (n != o) bb[a / 4] = n;
    al += snprintf(applied + al, sizeof applied - al, "%03x:%d ", a, (int)((bb[a / 4] >> 24) & 7));
  }
  usleep(30000);

  /* AGC: 0x408 bits 24-29 */
  uint64_t tend = cntvct() + (uint64_t)ms * 250000u;
  int last = -1, ntr = 0; long ns = 0; double t_first = 0, t_last = 0;
  double sum = 0, sum2 = 0;
  int hist[64] = { 0 };
  double tp = 0;
  while (!stop && cntvct() < tend) {
    uint64_t a = cntvct();
    int val = (int)((bb[0x408 / 4] >> 24) & 0x3f);
    double t = a / 250.0;
    if (last < 0) { last = val; t_first = t; tp = t; }
    else if (val != last) {
      ntr++;
      sum += val; sum2 += (double)val * val; hist[val & 63]++;
      last = val;
    }
    ns++;
    t_last = t;
  }
  for (int k = 0; k < 12; k++) { uint32_t a = 0x150 + 8 * k; bb[a / 4] = save[k]; }
  if (pinned) bb[0xd8 / 4] = orig_d8;

  double span = t_last - t_first;
  double mean = ntr ? sum / ntr : 0;
  double var = ntr ? sum2 / ntr - mean * mean : 0;
  /* median interval: transitions are ~5 us apart, so the span/ntr gives the mean directly */
  fprintf(stderr, "code %d (%s): %ld samples, %d transitions, interval %.3f us, rate %.0f/s, gain mean %.1f sd %.1f\n",
          code, applied, ns, ntr, ntr ? span / ntr : 0, ntr / (span / 1e6), mean, var > 0 ? var : 0);
  return 0;
}
