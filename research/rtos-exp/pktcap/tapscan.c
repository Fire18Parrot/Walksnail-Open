/* tapscan SECONDS: repeatedly read every 32-bit word of the 2 KiB baseband block (0x60680000-0x606807ff) and
 * report, per word, how often it changed between consecutive sweeps, how many distinct low-16 values it took
 * (up to 4096 tracked), and min/max. A sample-rate tap shows up as a word that changes on (nearly) every sweep
 * with many distinct values. Read-only. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#define NW 512
static uint8_t seen[NW][8192];   /* bitmap of low-16 values */
int main(int c, char **v) {
  double secs = c > 1 ? atof(v[1]) : 1;
  int fd = open("/dev/mem", O_RDONLY | O_SYNC); if (fd < 0) return 1;
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  static uint32_t last[NW], chg[NW], nd[NW], mn[NW], mx[NW];
  for (int i = 0; i < NW; i++) { last[i] = m[i]; mn[i] = 0xffffffff; }
  struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); unsigned sweeps = 0;
  for (;;) {
    for (int i = 0; i < NW; i++) {
      uint32_t x = m[i];
      if (x != last[i]) { chg[i]++; last[i] = x; }
      uint16_t lo = x & 0xffff; if (!(seen[i][lo >> 3] & (1 << (lo & 7)))) { seen[i][lo >> 3] |= 1 << (lo & 7); nd[i]++; }
      if (x < mn[i]) mn[i] = x; if (x > mx[i]) mx[i] = x;
    }
    sweeps++;
    if ((sweeps & 63) == 0) { clock_gettime(CLOCK_MONOTONIC, &b); if ((b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) * 1e-9 > secs) break; }
  }
  clock_gettime(CLOCK_MONOTONIC, &b);
  double el = (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) * 1e-9;
  printf("# %u sweeps in %.2f s (%.1f us per sweep)\n", sweeps, el, el / sweeps * 1e6);
  for (int i = 0; i < NW; i++) if (chg[i]) printf("%03x chg %6.2f%% distinct16 %5u min %08x max %08x\n", i * 4, 100.0 * chg[i] / sweeps, nd[i], mn[i], mx[i]);
  return 0;
}
