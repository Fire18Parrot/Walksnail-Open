/* pinlo2 PIN SECONDS SLOT...: hold the BB LO slots (e.g. 0x0d8 0x0d0 0x0d4) = PIN for SECONDS, then restore each. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
int main(int c, char **v) {
  if (c < 4) { fprintf(stderr, "usage: pinlo2 PIN SECONDS SLOT...\n"); return 2; }
  uint32_t pin = strtoul(v[1], 0, 0); long s = atol(v[2]); int n = c - 3; unsigned off[8]; uint32_t old[8];
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  volatile uint32_t *bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) return 1;
  for (int i = 0; i < n && i < 8; i++) { off[i] = strtoul(v[3 + i], 0, 0); if (off[i] < 0xd0 || off[i] > 0xf8 || (off[i] & 3)) return 2; old[i] = bb[off[i] / 4]; }
  struct timespec t0, t; clock_gettime(CLOCK_MONOTONIC, &t0);
  do { for (int i = 0; i < n; i++) bb[off[i] / 4] = pin; for (volatile int k = 0; k < 200; k++); clock_gettime(CLOCK_MONOTONIC, &t); }
  while (t.tv_sec - t0.tv_sec < s);
  for (int i = 0; i < n; i++) bb[off[i] / 4] = old[i];
  return 0;
}
