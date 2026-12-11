/* chainph MS: do the gain chains update at the same instant? Polls 0x408/0x40c/0x410 back to back for MS ms and
 * timestamps changes of each 16-bit half (6 fields). For every field, histograms the delay from the most recent
 * change of field 0 (0x408 low half), in 0.25 us bins up to 6 us, and prints the peak bins. Staggered chains
 * (peaks away from 0 and 5.33 us) could be interleaved for more samples per line. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <time.h>
#include <sys/mman.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
int main(int c, char **v) {
  unsigned ms = c > 1 ? strtoul(v[1], 0, 0) : 100;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  volatile uint32_t *bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) return 1;
  /* optional LO pins: argv[2..] = OFF=VAL (only the LO slots 0x0d0-0x0ec), rewritten every poll, restored at exit */
  int np = 0; uint32_t po[8], pv[8], porig[8];
  for (int a = 2; a < c && np < 8; a++) { char *e; po[np] = strtoul(v[a], &e, 0); if (*e != '=') return 2; pv[np] = strtoul(e + 1, 0, 0);
    if (po[np] < 0xd0 || po[np] > 0xec || (po[np] & 3)) { fprintf(stderr, "refused %x\n", po[np]); return 2; } porig[np] = bb[po[np]/4]; np++; }
  uint32_t ao = 0, av = 0, aorig = 0; if (getenv("ALT")) { char *e; ao = strtoul(getenv("ALT"), &e, 0); av = strtoul(e + 1, 0, 0);
    if (ao < 0xd0 || ao > 0xec || (ao & 3)) return 2; aorig = bb[ao/4]; }
  for (int k = 0; k < np; k++) if (po[k] == ao) aorig = pv[k];   /* ALT on a pinned slot: normal = the pin */
  /* C0CLR=MASK: clear these bits of 0x0c0 (only bits 16-23 allowed) after the 30 ms pre-pin, restore at exit */
  uint32_t c0 = bb[0xc0/4], c0clr = getenv("C0CLR") ? strtoul(getenv("C0CLR"), 0, 0) : 0;
  if (c0clr & ~0x00ff0000u) return 2;
  if (getenv("DBG")) fprintf(stderr, "alt slot %x val %08x orig %08x\n", ao, av, aorig);
  uint32_t sa0 = bb[0xa0/4], sa4 = bb[0xa4/4]; int fm = getenv("FRAME") != 0;
  if (fm) { bb[0xa0/4] = (sa0 & 0xffff0000u) | 0x0200; bb[0xa4/4] = (sa4 & 0xffffu) | 0x80000000u; }   /* as avlive */
  for (double t = now(), e = t + 30000; t < e; t = now()) for (int k = 0; k < np; k++) bb[po[k]/4] = pv[k];
  if (getenv("PRE")) {               /* PRE=VAL: hold 0x0d8 at VAL for 200 ms, clear the C0CLR bits while still holding */
    uint32_t pre = strtoul(getenv("PRE"), 0, 0);
    for (double t = now(), e = t + 200000; t < e; t = now()) bb[0xd8/4] = pre;
    if (c0clr) bb[0xc0/4] = c0 & ~c0clr;
    for (double t = now(), e = t + 20000; t < e; t = now()) bb[0xd8/4] = pre;
  }
  if (c0clr) bb[0xc0/4] = c0 & ~c0clr;
  uint32_t last[3]; for (int w = 0; w < 3; w++) last[w] = bb[0x408/4 + w];
  double t0 = now(), end = t0 + ms * 1000.0, lastf0 = -1; long reads = 0;
  static unsigned h[6][24], si[6][48]; unsigned cnt[6] = {0}; double lf[6] = {-1,-1,-1,-1,-1,-1}; int REF = getenv("REF") ? atoi(getenv("REF")) : 4;
  for (double t = t0; t < end; ) {
    for (int k = 0; k < np; k++) bb[po[k]/4] = pv[k];
    int alt = ao && ((long)((t - t0) / 100000) & 1); if (ao) bb[ao/4] = alt ? av : aorig;
    uint32_t x[3]; for (int w = 0; w < 3; w++) x[w] = bb[0x408/4 + w];
    t = now(); reads++;
    if (getenv("RAW")) { static float buf[4]; buf[0] = alt ? -(t - t0) : (t - t0); uint8_t g[4] = { (x[0] >> 24) & 0x3f, (x[1] >> 8) & 0x3f, (x[1] >> 24) & 0x3f, (x[2] >> 8) & 0x3f };
      fwrite(buf, 4, 1, stdout); fwrite(g, 1, 4, stdout); }
    for (int w = 0; w < 3; w++) {
      uint32_t d = x[w] ^ last[w]; last[w] = x[w];
      for (int half = 0; half < 2; half++) if (d & (0xffffu << (16 * half))) {
        int f = w * 2 + half; cnt[f]++;
        if (lf[f] >= 0) { int b = (t - lf[f]) * 4; if (b < 48) si[f][b]++; } lf[f] = t;
        if (f == REF) lastf0 = t;
        else if (lastf0 >= 0) { int b = (t - lastf0) * 4; if (b < 24) h[f][b]++; }
      }
    }
  }
  for (int k = 0; k < np; k++) bb[po[k]/4] = porig[k];
  if (ao) bb[ao/4] = aorig;
  if (c0clr) bb[0xc0/4] = c0;
  if (fm) { bb[0xa0/4] = sa0; bb[0xa4/4] = sa4; }
  if (getenv("RAW")) return 0;
  if (getenv("BRIEF")) { printf("chains 408hi/40clo/40chi/410lo changes: %u %u %u %u\n", cnt[1], cnt[2], cnt[3], cnt[4]); return 0; }
  printf("%ld reads in %u ms (%.2f us per 3-word read)\n", reads, ms, ms * 1000.0 / reads);
  for (int f = 0; f < 6; f++) {
    printf("field %d (0x%03x %s): %u changes; delay from REF field:", f, 0x408 + 4 * (f / 2), f & 1 ? "hi" : "lo", cnt[f]);
    if (f != REF) for (int b = 0; b < 24; b++) if (h[f][b] * 20 > cnt[f]) printf(" %.2f:%u", b / 4.0, h[f][b]);
    printf("\n    own intervals:"); for (int b = 0; b < 48; b++) if (si[f][b] * 20 > cnt[f]) printf(" %.2f:%u", b / 4.0, si[f][b]);
    printf("\n");
  }
  return 0;
}
