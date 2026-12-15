/* bbscan: with the RX LO slot 0x0d8 pinned to PIN, rank baseband words by activity, read-only otherwise.
 *   bbscan PIN PASSES          - PASSES round-robin passes over 0x000-0x7fc; per word: changes, toggled bits
 *   bbscan PIN cap OFF N       - N back-to-back reads of OFF (pinning between every 32), raw u32 + u64 ns stamps per 256
 *   bbscan PIN agc N           - N rounds of reading 0x408, 0x40c, 0x410 (3 u32 per round) + u64 ns stamp per 256 rounds
 *   bbscan PIN agc2 N          - N rounds of reading 0x408, 0x40c (2 u32 per round) + u64 ns stamp per 64 rounds */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
static uint64_t ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec; }
int main(int c, char **v) {
  if (c < 3) { fprintf(stderr, "usage: bbscan PIN PASSES | bbscan PIN cap OFF N\n"); return 2; }
  uint32_t pin = strtoul(v[1], 0, 0);
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("mem"); return 1; }
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[0xd8 / 4];
  if (!strcmp(v[2], "cap") && c > 4) {
    uint32_t off = strtoul(v[3], 0, 0) & 0x7fc, n = strtoul(v[4], 0, 0) & ~255u;
    uint32_t *b = calloc(n, 4); uint64_t *ts = calloc(n / 256, 8); volatile uint32_t *p = m + off / 4;
    for (uint32_t k = 0; k < n; k += 256) { ts[k / 256] = ns(); for (uint32_t j = 0; j < 256; j++) { if (!(j & 31)) m[0xd8 / 4] = pin; b[k + j] = *p; } }
    m[0xd8 / 4] = before; fwrite(b, 4, n, stdout); fwrite(ts, 8, n / 256, stdout); return 0;
  }
  if (!strcmp(v[2], "agc") && c > 3) {
    uint32_t n = strtoul(v[3], 0, 0) & ~255u; uint32_t *b = calloc((size_t)n * 3, 4); uint64_t *ts = calloc(n / 256, 8);
    for (uint32_t k = 0; k < n; k += 256) {
      ts[k / 256] = ns();
      for (uint32_t j = 0; j < 256; j++) {
        if (!(j & 15)) m[0xd8 / 4] = pin;
        uint32_t *o = b + 3 * (size_t)(k + j); o[0] = m[0x408 / 4]; o[1] = m[0x40c / 4]; o[2] = m[0x410 / 4];
      }
    }
    m[0xd8 / 4] = before; fwrite(b, 4, (size_t)n * 3, stdout); fwrite(ts, 8, n / 256, stdout); return 0;
  }
  if (!strcmp(v[2], "agc2") && c > 3) {
    uint32_t n = strtoul(v[3], 0, 0) & ~63u; uint32_t *b = calloc((size_t)n * 2, 4); uint64_t *ts = calloc(n / 64, 8);
    for (uint32_t k = 0; k < n; k += 64) {
      ts[k / 64] = ns(); m[0xd8 / 4] = pin;
      for (uint32_t j = 0; j < 64; j++) { uint32_t *o = b + 2 * (size_t)(k + j); o[0] = m[0x408 / 4]; o[1] = m[0x40c / 4]; }
    }
    m[0xd8 / 4] = before; fwrite(b, 4, (size_t)n * 2, stdout); fwrite(ts, 8, n / 64, stdout); return 0;
  }
  int P = atoi(v[2]); uint32_t first[512], last[512], ch[512] = { 0 }, tg[512] = { 0 };
  m[0xd8 / 4] = pin;
  for (int i = 0; i < 512; i++) first[i] = last[i] = m[i];
  uint64_t t0 = ns();
  for (int r = 0; r < P; r++) {
    m[0xd8 / 4] = pin;
    for (int i = 0; i < 512; i++) { if (!(i & 31)) m[0xd8 / 4] = pin; uint32_t x = m[i]; ch[i] += x != last[i]; tg[i] |= x ^ first[i]; last[i] = x; }
  }
  double dt = (ns() - t0) * 1e-9; m[0xd8 / 4] = before;
  fprintf(stderr, "%d passes in %.3f s (%.1f us per pass)\n", P, dt, dt * 1e6 / P);
  for (int i = 0; i < 512; i++) if (ch[i]) printf("%03x %u %08x %08x\n", 4 * i, ch[i], tg[i], last[i]);
  return 0;
}
