/* rfdump PIN: pins the RX LO slot 0x0d8 to PIN, settles 50 ms, then reads all 128 registers of both AR8003S chips
 * (5 reads each, majority vote, re-pinning before every read) and prints them as "chip reg value". Based on rfpoll:: read one AR8003S register N times straight over the RF SPI controller (DesignWare SSI at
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
  if (c < 2) { fprintf(stderr, "usage: rfdump PIN\n"); return 2; }
  uint32_t pin = strtoul(v[1], 0, 0);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  bb = mmap(0, 0x2000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) return 1;
  ssi = bb + 0x1000 / 4;
  uint32_t d8 = bb[0xd8/4];
  double t = now(); while (now() - t < 50000) bb[0xd8/4] = pin;
  for (int chip = 0; chip < 2; chip++) for (int r = 0; r < 128; r++) {
    int h[256] = {0}, best = 0;
    for (int k = 0; k < 5; k++) { bb[0xd8/4] = pin; h[rd(chip ? 7 : 5, r)]++; }
    for (int x = 0; x < 256; x++) if (h[x] > h[best]) best = x;
    printf("%d %02x %02x%s\n", chip, r, best, h[best] < 3 ? " ?" : "");
  }
  bb[0xd8/4] = d8;
  return 0;
}
