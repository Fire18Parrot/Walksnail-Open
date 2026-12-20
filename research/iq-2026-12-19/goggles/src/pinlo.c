/* pinlo PIN SECONDS: hold RX LO slot BB 0x0d8 = PIN for SECONDS, then restore the old value. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
int main(int c, char **v) {
  if (c < 3) { fprintf(stderr, "usage: pinlo PIN SECONDS\n"); return 2; }
  uint32_t pin = strtoul(v[1], 0, 0); long s = atol(v[2]);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  volatile uint32_t *bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000);
  if (bb == MAP_FAILED) return 1;
  uint32_t old = bb[0xd8 / 4]; struct timespec t0, t; clock_gettime(CLOCK_MONOTONIC, &t0);
  do { bb[0xd8 / 4] = pin; for (volatile int i = 0; i < 200; i++); clock_gettime(CLOCK_MONOTONIC, &t); }
  while (t.tv_sec - t0.tv_sec < s);
  bb[0xd8 / 4] = old; return 0;
}
