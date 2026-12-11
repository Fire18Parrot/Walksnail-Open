/* pllsweep PIN FIRST LAST [XOR]: look for the AR8003S PLL registers of RF chip 1. Pins the RX LO slot 0x0d8 to PIN
 * (an LO on a filter slope, so every chain carries the video line tone), then for each register FIRST..LAST of chip
 * 1 (skipping 0x00 and 0x40): 100 ms normal, 100 ms with the register = orig ^ XOR (default 0xff) rewritten every
 * ~1 ms over the RF SPI (to outlast a hardware PLL push), then restores orig (and re-reads it). Streams binary
 * records {float t_us, u8 gain[4], u8 reg, u8 phase, u16 pad} for every 3rd poll to stdout; analyse with
 * pllsweepan.py. A PLL register detunes one chain pair (one chip) and leaves the other. Orig values are read
 * first (5-read majority). Chip select: BB_CTRL bits 10:8 (5 chip 0, 7 chip 1, 2 idle). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <time.h>
#include <sys/mman.h>
static volatile uint32_t *bb, *ssi;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
static void cs(int c) { uint32_t x = bb[0]; bb[0] = (x & ~0x700u & ~1u) | (c << 8); }
static void wait_idle(void) { uint32_t s; int g = 0; do { s = ssi[0x28/4]; } while ((!(s & 4) || (s & 1)) && ++g < 1000000); }
static uint8_t rd(int reg) {
  cs(7); ssi[2] = 1; ssi[0x60/4] = 0; ssi[0x60/4] = (reg & 0x7f) << 1; ssi[0x60/4] = (reg & 0x7f) << 1; ssi[4] = 1;
  wait_idle(); (void)ssi[0x60/4]; (void)ssi[0x60/4]; uint8_t v = ssi[0x60/4]; ssi[4] = 0; ssi[2] = 0; cs(2); return v;
}
static void wr(int reg, uint8_t val) {
  cs(7); ssi[2] = 1; ssi[0x60/4] = 0x80; ssi[0x60/4] = (reg & 0x7f) << 1; ssi[0x60/4] = val; ssi[4] = 1;
  wait_idle(); ssi[4] = 0; ssi[2] = 0; cs(2);
}
struct rec { float t; uint8_t g[4]; uint8_t reg, ph; uint16_t pad; };
int main(int c, char **v) {
  if (c < 4) { fprintf(stderr, "usage: pllsweep PIN FIRST LAST [XOR]\n"); return 2; }
  uint32_t pin = strtoul(v[1], 0, 0); int first = strtoul(v[2], 0, 0), last = strtoul(v[3], 0, 0);
  uint8_t x = c > 4 ? strtoul(v[4], 0, 0) : 0xff;
  if (first < 1 || last > 0x7f || first > last) return 2;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  bb = mmap(0, 0x2000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) return 1;
  ssi = bb + 0x1000 / 4;
  uint32_t d8 = bb[0xd8/4];
  uint8_t orig[128];
  for (int r = first; r <= last; r++) { int h[256] = {0}, b = 0; for (int k = 0; k < 5; k++) h[rd(r)]++; for (int y = 0; y < 256; y++) if (h[y] > h[b]) b = y; orig[r] = b; }
  for (int r = first; r <= last; r++) fprintf(stderr, "%02x:%02x%c", r, orig[r], r % 16 == 15 ? '\n' : ' ');
  fprintf(stderr, "\n");
  double t0 = now(); long n = 0; struct rec R;
  for (int r = first; r <= last; r++) {
    if (r == 0x40) continue;
    for (int ph = 0; ph < 2; ph++) {
      double end = now() + 100000, lw = 0;
      if (ph) { wr(r, orig[r] ^ x); lw = now(); }
      for (double t = now(); t < end; t = now()) {
        bb[0xd8/4] = pin;
        if (ph && t - lw > 1000) { wr(r, orig[r] ^ x); lw = now(); }
        uint32_t a = bb[0x408/4], b = bb[0x40c/4], d = bb[0x410/4];
        if (++n % 3) continue;
        R.t = now() - t0; R.g[0] = (a >> 24) & 0x3f; R.g[1] = (b >> 8) & 0x3f; R.g[2] = (b >> 24) & 0x3f; R.g[3] = (d >> 8) & 0x3f;
        R.reg = r; R.ph = ph; R.pad = 0; fwrite(&R, sizeof R, 1, stdout);
      }
      if (ph) { wr(r, orig[r]); uint8_t back = rd(r); if (back != orig[r]) { wr(r, orig[r]); fprintf(stderr, "reg %02x restore read %02x, rewrote\n", r, back); } }
    }
  }
  bb[0xd8/4] = d8;
  fprintf(stderr, "done\n");
  return 0;
}
