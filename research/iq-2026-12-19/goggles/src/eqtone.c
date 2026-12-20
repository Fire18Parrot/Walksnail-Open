/* eqtone PIN FIRST LAST [SKIP]: paced single-bit sweep of BB words FIRST..LAST looking for an equalizer bypass.
 * The VTX sends a black frame (near-steady carrier). With the LO held at PIN (internal thread), every fresh decode in
 * the de-interleave buffer 0x30170000 (288 rows x 192 cells, 3 x 21-bit entries per u64) is scored:
 *   T  = median over rows of max|z|^2 / mean|z|^2   (random cells ~5.8; a spectral line per row -> large)
 *   Cp = max column power / median column power      (a steady line in one column -> large)
 * Pacing (the goggles froze on fast write bursts): every write is logged + fsynced to /record/eqtone.log first,
 * then SETTLE_MS (150) before measuring, REST_MS (400) after each restore, and the decoder must be alive again
 * before the next bit. DEAD -> exit 4 with the SKIP to resume. */
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static volatile uint32_t *bb; static const volatile uint64_t *dm; static uint32_t pin; static volatile int run = 1;
static int lf; static uint64_t buf[18432]; static uint32_t lastsig;
static void *pinner(void *a) { (void)a; while (run) { bb[0xd8 / 4] = pin; usleep(50); } return 0; }
static uint64_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
static void slp(int m) { usleep(m * 1000); }
static void lg(const char *s) { write(lf, s, strlen(s)); fsync(lf); }
static uint32_t sig(void) { uint32_t s = 0; for (int i = 0; i < 18432; i += 97) s = s * 31 + (uint32_t)dm[i] + (uint32_t)(dm[i] >> 32); return s; }
static int fresh(int tmo) { uint64_t t0 = ms(); while (ms() - t0 < (uint64_t)tmo) { uint32_t s = sig(); if (s != lastsig) { lastsig = s; return 1; } slp(2); } return 0; }
static int cmpf(const void *a, const void *b) { float x = *(float *)a, y = *(float *)b; return (x > y) - (x < y); }
static void score(float *T, float *Cp) {
  for (int i = 0; i < 18432; i++) buf[i] = dm[i];
  static float p[55296], col[192], r[288]; memset(col, 0, sizeof col);
  for (int i = 0; i < 18432; i++) for (int k = 0; k < 3; k++) {
    uint32_t e = (buf[i] >> (21 * k)) & 0x1fffff; int I = e & 0x7f, Q = (e >> 7) & 0x7f; if (I >= 64) I -= 128; if (Q >= 64) Q -= 128;
    p[i * 3 + k] = (float)(I * I + Q * Q); }
  for (int rw = 0; rw < 288; rw++) { float mx = 0, s = 0; for (int c = 0; c < 192; c++) { float v = p[rw * 192 + c]; s += v; col[c] += v; if (v > mx) mx = v; }
    r[rw] = s > 0 ? mx / (s / 192) : 0; }
  qsort(r, 288, 4, cmpf); *T = r[144];
  float cs[192]; memcpy(cs, col, sizeof cs); qsort(cs, 192, 4, cmpf); *Cp = cs[96] > 0 ? cs[191] / cs[96] : 0;
}
static int measure(float *T, float *Cp) { float st = 0, sc = 0; int n = 0;
  for (int k = 0; k < 3; k++) { if (!fresh(1500)) break; slp(1); float t, c; score(&t, &c); st += t; sc += c; n++; }
  *T = n ? st / n : 0; *Cp = n ? sc / n : 0; return n; }
int main(int c, char **v) {
  if (c < 4) { fprintf(stderr, "usage: eqtone PIN FIRST LAST [SKIP]\n"); return 2; }
  pin = strtoul(v[1], 0, 0); unsigned first = strtoul(v[2], 0, 0), last = strtoul(v[3], 0, 0), skip = c > 4 ? strtoul(v[4], 0, 0) : 0, trial = 0;
  int settle = getenv("SETTLE_MS") ? atoi(getenv("SETTLE_MS")) : 150, rest = getenv("REST_MS") ? atoi(getenv("REST_MS")) : 400;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000);
  dm = mmap(0, 147456, PROT_READ, MAP_SHARED, fd, 0x30170000); if (bb == MAP_FAILED || dm == MAP_FAILED) return 1;
  lf = open("/record/eqtone.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
  pthread_t th; pthread_create(&th, 0, pinner, 0); slp(1500); lastsig = sig();
  static const unsigned refuse[] = { 0x104, 0x108, 0x128, 0x12c, 0x144, 0x148, 0x14c, 0x190, 0x198, 0x1a4, 0x1b0, 0x1b4,
    0x1b8, 0x1f8, 0x1fc, 0x200, 0x300, 0x308, 0x30c, 0x310, 0x320, 0x324, 0x340, 0x35c, 0x364, 0x370 };
  char s[160];
  for (unsigned off = first; off <= last; off += 4) {
    uint32_t orig = bb[off / 4], top = orig >> 24; int bad = 0;
    for (unsigned i = 0; i < sizeof refuse / sizeof *refuse; i++) bad |= off == refuse[i];
    if (bad || top == 0x30 || (top >= 0x80 && top <= 0x8f)) { printf("%03x skip %08x\n", off, orig); fflush(stdout); trial += 32; continue; }
    if (trial + 32 <= skip) { trial += 32; continue; }
    float T, Cp; int n = measure(&T, &Cp);
    printf("%03x base %08x T %.2f Cp %.2f n %d\n", off, orig, T, Cp, n); fflush(stdout);
    if (!n) { printf("DEAD before %03x: resume with SKIP %u\n", off, trial); run = 0; return 4; }
    for (int bit = 0; bit < 32; bit++, trial++) {
      if (trial < skip) continue;
      uint32_t nv = orig ^ (1u << bit);
      snprintf(s, sizeof s, "W %03x %2d %08x->%08x trial %u\n", off, bit, orig, nv); lg(s);
      slp(20); bb[off / 4] = nv; slp(settle);
      n = measure(&T, &Cp);
      bb[off / 4] = orig; snprintf(s, sizeof s, "R %03x %2d\n", off, bit); lg(s);
      printf("%03x %2d T %6.2f Cp %6.2f n %d%s\n", off, bit, T, Cp, n, n ? "" : " stop"); fflush(stdout);
      slp(rest);
      if (!fresh(2000) && !fresh(5000)) { printf("DEAD after %03x %d: resume with SKIP %u\n", off, bit, trial + 1); lg("DEAD\n"); run = 0; return 4; }
    }
  }
  run = 0; pthread_join(th, 0); printf("SWEEP-DONE\n"); return 0;
}
