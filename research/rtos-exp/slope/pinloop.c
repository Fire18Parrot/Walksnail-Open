/* pinloop SECONDS PIN MASK: hold chosen baseband LO slots at PLL word PIN for SECONDS, then restore
 * each slot to the value it had before. MASK bits: 1=0x0d0 2=0x0d4 4=0x0d8 8=0x0e8 16=0x0f8.
 * Rewrites every ~2 us while the firmware runs (it keeps reprogramming 0x0d4 during search). */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
static const uint32_t slot[5] = { 0xd0, 0xd4, 0xd8, 0xe8, 0xf8 };
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
int main(int c, char **v) {
  if (c < 4) { fprintf(stderr, "usage: pinloop SECONDS PIN MASK\n"); return 2; }
  double secs = atof(v[1]); uint32_t pin = strtoul(v[2], 0, 0), mask = strtoul(v[3], 0, 0) & 31;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("mem"); return 1; }
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000);
  if (m == MAP_FAILED) { perror("mmap"); return 1; }
  uint32_t before[5];
  for (int i = 0; i < 5; i++) before[i] = m[slot[i] / 4];
  double t0 = now(), end = t0 + secs; unsigned long n = 0;
  while (now() < end)
    for (int k = 0; k < 256; k++, n++) for (int i = 0; i < 5; i++) if (mask >> i & 1) m[slot[i] / 4] = pin;
  for (int i = 0; i < 5; i++) if ((mask >> i & 1) && i != 1) m[slot[i] / 4] = before[i];  /* 0x0d4: firmware rewrites it */
  fprintf(stderr, "pinned mask %u to %08x for %.1f s (%lu rounds)\n", mask, pin, now() - t0, n);
  return 0;
}
