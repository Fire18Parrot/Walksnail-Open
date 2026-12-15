/* bbtry PIN N OFF...: with RX LO slot 0x0d8 pinned to PIN and the firmware running, for each OFF write
 * 0xffffffff then 0x0 (one trial each, plus a no-write baseline before every word), read 0x408 N times,
 * restore OFF, and print the chain-A gain field's (bits 24-29) change count and summed |step|. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
static volatile uint32_t *m;
static uint32_t pin;
static void run(uint32_t n, unsigned *ch, unsigned *sum) {
  uint32_t last = m[0x408 / 4] >> 24 & 0x3f; *ch = *sum = 0;
  for (uint32_t k = 0; k < n; k++) {
    if (!(k & 15)) m[0xd8 / 4] = pin;
    uint32_t g = m[0x408 / 4] >> 24 & 0x3f;
    if (g != last) { (*ch)++; *sum += g > last ? g - last : last - g; last = g; }
  }
}
int main(int c, char **v) {
  if (c < 4) return 2;
  pin = strtoul(v[1], 0, 0); uint32_t n = strtoul(v[2], 0, 0);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[0xd8 / 4];
  for (int a = 3; a < c; a++) {
    uint32_t off = strtoul(v[a], 0, 0) & 0x7fc, orig = m[off / 4]; unsigned ch, sum;
    run(n, &ch, &sum); printf("%03x base %08x %u %u", off, orig, ch, sum);
    const uint32_t val[2] = { 0xffffffffu, 0 };
    for (int i = 0; i < 2; i++) {
      m[off / 4] = val[i]; uint32_t rb = m[off / 4];
      run(n, &ch, &sum); m[off / 4] = orig;
      printf(" | %08x rb %08x %u %u", val[i], rb, ch, sum);
    }
    printf("\n"); fflush(stdout);
  }
  m[0xd8 / 4] = before; return 0;
}
