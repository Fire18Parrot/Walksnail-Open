/* eqsweep PIN FIRST LAST [SKIP]: with the RX LO slot 0x0d8 pinned to PIN (so the decoder keeps writing the
 * de-interleave buffer at 0x30170000), flip each bit of BB registers FIRST..LAST (0x60680000 + off) one at a
 * time, let ~5 decodes happen, and print statistics of the first 16 KiB of decoder output: mean |I|, mean |Q|,
 * fraction of I/Q at the +-63 rail, mean of the 3rd 7-bit field, and whether the buffer is still being written.
 * Looking for a bit that stops the per-carrier equalisation: score K (|z| peakiness across the 192 carriers of a chunk)
 * and R (adjacent-chunk |z| profile correlation); both sign-flip invariant. Refuses the registers bbsweep refuses.
 * Safety: registers whose value looks like an address (0x30xxxxxx, 0x8xxxxxxx) are skipped, as are 0x370 and
 * 0x0d8 itself. Each bit is restored right after the measurement; a register whose readback after restore differs
 * is reported. If the decoder stops writing for 1 s after a restore the sweep stops (prints DEAD + resume SKIP). */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <math.h>
#include <signal.h>
static volatile uint32_t *bb, *dt;
static uint32_t pin;
static volatile int cur_off = -1; static volatile uint32_t cur_orig;
static void on_sig(int sg) { if (cur_off >= 0) bb[cur_off / 4] = cur_orig; _exit(128 + sg); }   /* never leave a bit flipped */
static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
static void hold(unsigned ms) { uint64_t e = now_ms() + ms; while (now_ms() < e) { bb[0xd8 / 4] = pin; for (volatile int i = 0; i < 200; i++); } }
static uint32_t hsum(void) { uint32_t h = 0; for (int i = 0; i < 1024; i++) h = h * 31 + dt[i]; return h; }
/* stats over the first 16 KiB = 6144 cells = 32 chunks of 192 consecutive carriers.
 * ai/aq: mean |I|,|Q|; rl: rail fraction; c: peakiness K = mean over chunks of <|z|^4>/<|z|^2>^2 across the 192
 * carriers (sign flips do not change it; ~2 for noise-like cells, higher if energy bunches at a few carriers);
 * r: mean correlation of |z| profiles of adjacent chunks (~0 if each chunk is independent noise). */
static double lastR;
static void stats(double *ai, double *aq, double *rail, double *c) {
  static float m[32][192]; long si = 0, sq = 0, r = 0, n = 0;
  for (int w = 0; w < 4096; w += 2) {
    uint64_t v = dt[w] | (uint64_t)dt[w + 1] << 32;
    for (int k = 0; k < 3; k++) {
      uint32_t e = (v >> (21 * k)) & 0x1fffff; int I = e & 0x7f, Q = (e >> 7) & 0x7f;
      if (I >= 64) I -= 128;
      if (Q >= 64) Q -= 128;
      si += abs(I); sq += abs(Q); r += (abs(I) >= 63) + (abs(Q) >= 63);
      m[n / 192][n % 192] = sqrtf((float)(I * I + Q * Q)); n++;
    }
  }
  double K = 0, R = 0;
  for (int ch = 0; ch < 32; ch++) {
    double s2 = 0, s4 = 0; for (int p = 0; p < 192; p++) { double x = m[ch][p] * m[ch][p]; s2 += x; s4 += x * x; }
    s2 /= 192; s4 /= 192; K += s2 > 0 ? s4 / (s2 * s2) : 0;
  }
  for (int ch = 0; ch < 31; ch++) {
    double ma = 0, mb = 0, ab = 0, aa = 0, bb2 = 0;
    for (int p = 0; p < 192; p++) { ma += m[ch][p]; mb += m[ch + 1][p]; } ma /= 192; mb /= 192;
    for (int p = 0; p < 192; p++) { double a = m[ch][p] - ma, b = m[ch + 1][p] - mb; ab += a * b; aa += a * a; bb2 += b * b; }
    R += (aa > 0 && bb2 > 0) ? ab / sqrt(aa * bb2) : 0;
  }
  *ai = (double)si / n; *aq = (double)sq / n; *rail = (double)r / (2 * n); *c = K / 32; lastR = R / 31;
}
/* average stats over up to 8 fresh decodes (buffer hash changed), polling for at most 600 ms; returns decodes seen */
static int measure(double *ai, double *aq, double *rl, double *c) {
  double a = 0, b = 0, r = 0, cc = 0, rr = 0, x, y, z, w; int n = 0; uint32_t h = hsum(); uint64_t end = now_ms() + 1500;
  while (n < 8 && now_ms() < end) {
    hold(3); uint32_t h2 = hsum(); if (h2 == h) continue;
    hold(2); h = hsum(); stats(&x, &y, &z, &w); a += x; b += y; r += z; cc += w; rr += lastR; n++;   /* 2 ms settle: burst done */
  }
  if (n) { *ai = a / n; *aq = b / n; *rl = r / n; *c = cc / n; lastR = rr / n; } else { *ai = *aq = *rl = *c = 0; lastR = 0; }
  return n;
}
static int alive(void) { double a, b, c, d; return measure(&a, &b, &c, &d) > 0; }
int main(int argc, char **argv) {
  if (argc < 4) { fprintf(stderr, "usage: eqsweep PIN FIRST LAST [SKIP]\n"); return 2; }
  pin = strtoul(argv[1], 0, 0); unsigned first = strtoul(argv[2], 0, 0), last = strtoul(argv[3], 0, 0);
  unsigned skip = argc > 4 ? strtoul(argv[4], 0, 0) : 0, trial = 0;
  /* EQ_LIST="off,off,...": sweep exactly these registers in this order (FIRST/LAST ignored), bypassing the refusal
   * list. Still never touched: the DMA/address words 0x01c 0x308 0x340 0x35c 0x364 and the LO slots 0x0d0-0x0f8. */
  unsigned list[256], nl = 0; char *el = getenv("EQ_LIST");
  if (el) { for (char *t = el; *t && nl < 256; ) { list[nl++] = strtoul(t, &t, 0); while (*t == ',') t++; } }
  else { if (first < 0x100 || last > 0x3fc || (first & 3) || (last & 3)) { fprintf(stderr, "range must be within 0x100..0x3fc\n"); return 2; }
         for (unsigned o = first; o <= last && nl < 256; o += 4) list[nl++] = o; }
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("/dev/mem"); return 1; }
  bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000);
  dt = mmap(0, 0x4000, PROT_READ, MAP_SHARED, fd, 0x30170000);
  if (bb == MAP_FAILED || dt == MAP_FAILED) { perror("mmap"); return 1; }
  signal(SIGTERM, on_sig); signal(SIGINT, on_sig); signal(SIGHUP, on_sig);
  hold(300);
  double ai, aq, rl, c; int nd;
  for (int k = 0; k < 4; k++) { nd = measure(&ai, &aq, &rl, &c); printf("baseline |I| %.2f |Q| %.2f rail %.3f K %.2f R %.3f n %d\n", ai, aq, rl, c, lastR, nd); }
  fflush(stdout);
  for (unsigned li = 0; li < nl; li++) {
    unsigned off = list[li];
    if ((off & 3) || off > 0x3fc || off == 0x01c || off == 0x308 || off == 0x340 || off == 0x35c || off == 0x364 ||
        (off >= 0x0d0 && off <= 0x0f8)) { printf("%03x never\n", off); trial += 32; continue; }
    uint32_t orig = bb[off / 4], top = orig >> 24;
    static const unsigned refuse[] = { 0x104, 0x108, 0x128, 0x12c, 0x144, 0x148, 0x14c, 0x190, 0x198, 0x1a4, 0x1b0, 0x1b4,
      0x1b8, 0x1f8, 0x1fc, 0x200, 0x300, 0x308, 0x30c, 0x310, 0x320, 0x324, 0x340, 0x370 };
    int bad = 0; for (unsigned i = 0; i < sizeof refuse / sizeof *refuse; i++) bad |= off == refuse[i];
    int addr_like = top == 0x30 || (top >= 0x80 && top <= 0x8f);
    if (!el && (bad || addr_like)) { printf("%03x skip %08x\n", off, orig); trial += 32; continue; }
    if (trial + 32 <= skip) { trial += 32; continue; }
    nd = measure(&ai, &aq, &rl, &c);
    printf("%03x base %08x |I| %.2f |Q| %.2f rail %.3f K %.2f R %.3f n %d\n", off, orig, ai, aq, rl, c, lastR, nd); fflush(stdout);
    for (int bit = 0; bit < 32; bit++, trial++) {
      if (trial < skip) continue;
      printf("@%03x %d\n", off, bit); fflush(stdout);
      cur_orig = orig; cur_off = off; bb[off / 4] = orig ^ (1u << bit);
      hold(30); nd = measure(&ai, &aq, &rl, &c);
      bb[off / 4] = orig; cur_off = -1; uint32_t rb = bb[off / 4];
      printf("%03x %2d |I| %.2f |Q| %.2f rail %.3f K %.2f R %.3f n %d%s\n", off, bit, ai, aq, rl, c, lastR, nd, rb != orig ? " RB-MISMATCH" : ""); fflush(stdout);
      if (!alive()) {
        hold(1000);
        if (!alive()) { printf("DEAD after %03x %d: resume with SKIP %u\n", off, bit, trial + 1); return 4; }
      }
    }
  }
  printf("done\n");
  return 0;
}
