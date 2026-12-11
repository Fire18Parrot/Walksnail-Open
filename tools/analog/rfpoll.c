/* rfpoll CHIP REG N [BAUD]: read one AR8003S register N times straight over the RF SPI controller (DesignWare SSI at
 * 0x60681000, chip select = BB_CTRL bits 10:8: 5 = chip 0, 7 = chip 1, 2 = idle), the same sequence as the RTOS's
 * rf8003s_spi_read. Logs per read: time (us), value, 4-chain gain sum (0x408-0x410). Summary: us/read, distinct
 * values, how often the value changes, and how often it changes together with the gain word. BAUD (optional)
 * temporarily replaces SSI BAUDR (stock read back and restored). Shares the bus with the RTOS: a colliding
 * access can glitch one RF read/write, as seen with rtcmd (reads of 0). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <time.h>
#include <sys/mman.h>
static volatile uint32_t *bb, *ssi;
#define CTRLR0 (0x00/4)
#define SSIENR (0x08/4)
#define SER    (0x10/4)
#define BAUDR  (0x14/4)
#define SR     (0x28/4)
#define DR     (0x60/4)
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
static uint8_t rd(int cs, int reg) {
  uint32_t c = bb[0]; bb[0] = (c & ~0x700u & ~1u) | (cs << 8);
  ssi[SSIENR] = 1; ssi[DR] = 0; ssi[DR] = (reg & 0x7f) << 1; ssi[DR] = (reg & 0x7f) << 1; ssi[SER] = 1;
  uint32_t s; int g = 0; do { s = ssi[SR]; } while ((!(s & 4) || (s & 1)) && ++g < 1000000);
  (void)ssi[DR]; (void)ssi[DR]; uint8_t v = ssi[DR];
  ssi[SER] = 0; ssi[SSIENR] = 0;
  c = bb[0]; bb[0] = (c & ~0x700u & ~1u) | 0x200;
  return v;
}
int main(int c, char **v) {
  if (c < 4) { fprintf(stderr, "usage: rfpoll CHIP REG N [BAUD]\n"); return 2; }
  int cs = atoi(v[1]) ? 7 : 5, reg = strtoul(v[2], 0, 0), n = atoi(v[3]);
  if (reg < 0 || reg > 0x7f || n < 1 || n > 1000000) return 2;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  bb = mmap(0, 0x2000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) return 1;
  ssi = bb + 0x1000 / 4;
  uint32_t baud0 = ssi[BAUDR];
  if (c > 4) { uint32_t b = strtoul(v[4], 0, 0); if (b < 2 || b > 4000) return 2; ssi[SSIENR] = 0; ssi[BAUDR] = b; }
  fprintf(stderr, "ctrlr0 %08x baudr %u (now %u)\n", ssi[CTRLR0], baud0, ssi[BAUDR]);
  static double t[1000000]; static uint8_t val[1000000]; static uint32_t gs[1000000];
  double t0 = now();
  for (int i = 0; i < n; i++) { val[i] = rd(cs, reg); gs[i] = bb[0x408/4] + bb[0x40c/4] + bb[0x410/4]; t[i] = now() - t0; }
  ssi[SSIENR] = 0; ssi[BAUDR] = baud0;
  int hist[256] = {0}, ch = 0, both = 0, gch = 0;
  for (int i = 0; i < n; i++) { hist[val[i]]++; if (i) { int a = val[i] != val[i-1], b = gs[i] != gs[i-1]; ch += a; gch += b; both += a && b; } }
  printf("reg %02x chip %d: %d reads in %.0f us = %.2f us/read; value changes %d, gain changes %d, both %d\n",
         reg, cs == 7, n, t[n-1], t[n-1] / n, ch, gch, both);
  printf("values:"); for (int k = 0; k < 256; k++) if (hist[k]) printf(" %02x:%d", k, hist[k]); printf("\n");
  if (getenv("DUMP")) for (int i = 0; i < n && i < 400; i++) printf("%.2f %02x %08x\n", t[i], val[i], gs[i]);
  return 0;
}
