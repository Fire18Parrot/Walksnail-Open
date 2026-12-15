/* rfwatch REG [MS] — how fast does an AR8003 register change, read through the baseband's
 * 3-wire RF window (BB 0x3c00 + 4*reg, path A)?
 *
 * The BB's AGC gain index is the only fast signal-following word found in the baseband block,
 * and it is limited to ~200 kS/s. The RF chip has its own RSSI/AGC machinery; if any of its
 * registers follows the signal, it is a second detector with its own timing. Nothing in the
 * earlier BB-only scans would have seen it. Read-only.
 *
 * usage: rfwatch REG [MS]
 */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define BB_BASE 0x60680000u
#define RF_WIN 0x3c00u
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
static volatile int stop;
static void onsig(int s) { (void)s; stop = 1; }

int main(int c, char **v) {
  if (c < 2) { fprintf(stderr, "usage: rfwatch REG [MS]\n"); return 2; }
  unsigned reg = strtoul(v[1], 0, 0) & 0xff;
  int ms = c > 2 ? atoi(v[2]) : 100;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("/dev/mem"); return 1; }
  volatile uint32_t *bb = mmap(0, 0x4000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, BB_BASE);
  close(fd);
  if (bb == MAP_FAILED) { perror("mmap"); return 1; }
  signal(SIGINT, onsig); signal(SIGTERM, onsig);
  volatile uint32_t *p = bb + (RF_WIN + 4 * reg) / 4;
  uint32_t last = *p;
  uint64_t tend = cntvct() + (uint64_t)ms * 250000u;
  long n = 0, ch = 0;
  uint32_t vals[8]; int nv = 0;
  vals[nv++] = last;
  while (!stop && cntvct() < tend) {
    uint32_t x = *p;
    if (x != last) {
      ch++; last = x;
      int s = 0; for (int k = 0; k < nv; k++) if (vals[k] == x) { s = 1; break; }
      if (!s && nv < 8) vals[nv++] = x;
    }
    n++;
  }
  double us = (double)ms * 1000.0;
  printf("rf %02x: %ld reads (%.2f us/read), %ld changes (%.0f/s)", reg, n, us / (n ? n : 1), ch, ch / (us / 1e6));
  printf(" values:");
  for (int k = 0; k < nv; k++) printf(" %08x", vals[k]);
  printf("\n");
  return 0;
}
