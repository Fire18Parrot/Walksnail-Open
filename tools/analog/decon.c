/* decon PIN [STEP]: try to put the baseband into the "decoder runs without a digital transmitter" state found by
 * the 2026-12-10 frame-detector sweep (analysis/rtos-iq-hunt.md). With the RX LO slot 0x0d8 pinned to PIN:
 *   1. avlive's frame change: 0x0a0 bits 0-15 = 0x0200, 0x0a4 bits 16-31 = 0x8000 (RX slot stretched to 20.97 ms)
 *   2. flip 0x100 bit 0 for 30 ms, restore it
 * and print the broadcast-frame-end interrupt counter (RTOS RAM 0x8a4ac868) over 2 s after each step.
 * STEP 1 = only step 1, 2 = only step 2 (no frame change), default both. RESTORE=1 env: undo the frame change
 * and the LO pin at the end (default: leave the frame change in place, it may be needed by the state). */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static volatile uint32_t *bb, *rt;
static uint32_t pin;
static void hold(unsigned ms) {
  struct timespec t0, t; clock_gettime(CLOCK_MONOTONIC, &t0);
  do { bb[0xd8 / 4] = pin; for (volatile int i = 0; i < 200; i++); clock_gettime(CLOCK_MONOTONIC, &t); }
  while ((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000 < (long)ms);
}
static void report(const char *what) {
  uint32_t a = rt[0x868 / 4]; hold(2000); uint32_t b = rt[0x868 / 4];
  printf("%-28s frame-end interrupts in 2 s: %u  (0x0a0 %08x 0x0a4 %08x 0x100 %08x 0x408 %08x)\n", what, b - a,
         bb[0xa0 / 4], bb[0xa4 / 4], bb[0x100 / 4], bb[0x408 / 4]); fflush(stdout);
}
int main(int c, char **v) {
  if (c < 2) { fprintf(stderr, "usage: decon PIN [STEP]\n"); return 2; }
  pin = strtoul(v[1], 0, 0); int step = c > 2 ? atoi(v[2]) : 0;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000);
  rt = mmap(0, 0x1000, PROT_READ, MAP_SHARED, fd, 0x8a4ac000);
  if (bb == MAP_FAILED || rt == MAP_FAILED) return 1;
  uint32_t d8 = bb[0xd8 / 4], a0 = bb[0xa0 / 4], a4 = bb[0xa4 / 4];
  report("start (LO pinned)");
  if (step != 2) {
    bb[0xa0 / 4] = (a0 & 0xffff0000u) | 0x0200; bb[0xa4 / 4] = (a4 & 0x0000ffffu) | 0x80000000u;
    report("after frame change");
  }
  if (step != 1) {
    uint32_t o = bb[0x100 / 4]; bb[0x100 / 4] = o ^ 1; hold(30); bb[0x100 / 4] = o;
    report("after 0x100 bit 0 pulse");
  }
  report("again");
  if (getenv("RESTORE")) { bb[0xa0 / 4] = a0; bb[0xa4 / 4] = a4; bb[0xd8 / 4] = d8; printf("restored 0x0a0/0x0a4/0x0d8\n"); }
  return 0;
}
