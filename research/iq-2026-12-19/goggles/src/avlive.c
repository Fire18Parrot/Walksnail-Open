/* avlive: live analog (NTSC) FPV video from the goggles' own radio, drawn on /dev/fb0. ALPHA.
 *
 *   avlive PIN SIGN SECONDS [DRAW [ALPHA [PERSIST [FRAME [THR [SHARP]]]]]]
 *     PIN     PLL word for the receive LO slot 0x0d8, set 10 MHz above the VTX (5917 MHz VTX -> 0x8888c862)
 *     SIGN    -1 with the LO above the carrier, +1 below (polarity of the filter slope)
 *     SECONDS run time;  DRAW 0 = no drawing (stats only)
 *     ALPHA   gain-loop correction factor (0.55);  PERSIST temporal blend (0.375);  THR motion threshold (40)
 *     FRAME   1 (default) shortens the goggles' own broadcast slot and stretches the receive slot; restored on exit
 *     SHARP   horizontal sharpening (0.78)
 *   Environment: AVLIVE_STREAM=1 frames on stdout for avpreview.py; AVLIVE_DUMP=FILE raw events on exit;
 *   AVLIVE_VRAD=N vertical smoothing radius (1); AVLIVE_NOCLAMP / AVLIVE_NOFILL; AVLIVE_AB=1 A/B test.
 *
 * How it works (details: analysis/rtos-iq-hunt.md): the receiver is tuned 10 MHz off the analog carrier, so the
 * FM video moves the signal up and down the channel filter's slope and the radio's automatic gain control
 * follows it. The capture thread (CPU 2) re-pins the receive LO and reads the four RX chains' 6-bit gain
 * indexes (0x408/0x40c/0x410) at ~4 M reads/s; each gain update (every 5.16 us) is undone for the loop's
 * partial correction and written into a 48 x 240 cell field image at its line position. A tracker thread
 * (CPU 0) keeps line rate, phase and vertical sync locked to the blanking interval. The main thread draws
 * 960 x 720 on the goggles' screen at ~50 fps, ~40 ms behind the camera. Greyscale only, ~12 independent
 * samples per line: the gain loop's ~100 kHz bandwidth is the limit. Writes only 0x0d8, 0x0a0, 0x0a4 of the
 * baseband block and restores them on exit (SIGINT/SIGTERM/SIGHUP).  */
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define TICK 250e6                 /* CNTVCT Hz (measured 250.004) */
#define HOLD_US 12.0
#ifndef W
#define W 48
#endif
#define HMAX 288                  /* active rows per field: 240 NTSC, 288 PAL */
static int H = 240;
/* video standard, set at acquisition: NTSC 525 lines / 15734.26 Hz, PAL 625 / 15625 */
static int NL = 525, NLH = 262, VOFF = 10, is_pal;
static double FNOM = 15734.26;
#define RING (1u << 21)
#define OUT_W 960
#define OUT_H 720

static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }

static volatile uint32_t *bb;
static uint32_t pin, saved_d8, saved_a0, saved_a4;
static int frame_mod = 1;
static volatile int stop;
static uint64_t ev_t[RING];
static uint8_t ev_x[RING];
static volatile uint32_t ev_w;     /* events written (monotonic) */

static void on_sig(int s) { (void)s; stop = 1; }
/* AVLIVE_TLOG=FILE: flushed progress lines (survive a hang, for post-mortems) */
static void tlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
static void tlog(const char *fmt, ...) {
  static int fd = -2; if (fd == -2) fd = getenv("AVLIVE_TLOG") ? open(getenv("AVLIVE_TLOG"), O_WRONLY | O_CREAT | O_APPEND, 0644) : -1;
  if (fd < 0) return;
  char b[160]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
  if (n > 0 && write(fd, b, n > (int)sizeof b - 1 ? (int)sizeof b - 1 : n) > 0) fsync(fd);
}
static int cmpd0(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

/* timing published by the render thread for the capture thread (double-buffered) */
struct prm { uint64_t t0; double k, h0; int vs, on; };
static struct prm P[2];
static volatile int pcur;
static volatile int16_t img16[2][HMAX * W];  /* per field: corrected gain sum x4 per cell (capture thread) */
static volatile int forder;               /* 0: field 0 on even output rows, 1: field 1 on even rows */
static volatile uint32_t cellw;        /* cell writes (stats) */
static volatile uint16_t rowfr[2][HMAX];  /* frame number in which each field row was last written */
static volatile uint16_t curfr;        /* newest frame number seen by the capture thread */
static int clamp_on = 1, fill_on = 1, ab_mode, vrad = 1, denoise;
static volatile int ab_tag;
static int inv_alpha = 465;            /* 256 / loop correction factor (0.55) */
static int persist = 96;               /* temporal blend: a small change moves the cell by persist/256 of it */
static int thr = 40;                   /* a change larger than this (x4 units) is motion: the cell takes it at once */
/* Smooth temporal blend (denoise on): a change below mthr is taken as noise and averaged hard, above 2*mthr
 * it is motion and taken at once, linear in between. One noise sample is ~70 x4 units, so mthr = 2x that
 * keeps the static-scene averaging exactly as before while a moving edge no longer smears. */
static int mthr = 140;

static inline void put(const struct prm *p, double L, int v) {
  double fL = floor(L);
  long a = (long)fL - p->vs - VOFF, fr = a >= 0 ? a / NL : (a - NL + 1) / NL, r = a - fr * NL;
  int fld = r < NLH ? 0 : 1, row = fld ? (int)r - NLH : (int)r;   /* field 2 starts half a line later */
  if (row >= H) return;
  rowfr[fld][row] = (uint16_t)fr; curfr = (uint16_t)fr;
  int col = (int)((L - fL) * W); if (col >= W) col = W - 1;
  volatile int16_t *c = &img16[fld][row * W + col];
  int d = v - *c;
  if (persist >= 256) *c = v;
  else if (!denoise) *c = (d > thr || d < -thr) ? v : *c + ((d * persist) >> 8);
  else {
    int ad = d < 0 ? -d : d, w;
    if (ad <= mthr) w = persist;
    else if (ad >= 2 * mthr) w = 256;
    else w = persist + (int)(((long)(ad - mthr) * (256 - persist)) / mthr);
    *c = *c + ((d * w) >> 8);
  }
}

/* ---- tuning: LO word, channel table, filter-edge calibration, band scan ---- */
static uint32_t lo_word(double mhz) {          /* receive LO slot word: int(f/60) | byte-swapped 24-bit fraction << 8 */
  double x = mhz / 60.0; uint32_t i = (uint32_t)x, fr = (uint32_t)llround((x - i) * 16777216.0);
  if (fr >= (1u << 24)) { fr -= 1u << 24; i++; }
  uint32_t sw = ((fr & 0xff) << 16) | (fr & 0xff00) | ((fr >> 16) & 0xff);
  return (sw << 8) | (i & 0xff);
}
static double lo_mhz(uint32_t w) {
  uint32_t sw = w >> 8, fr = ((sw & 0xff) << 16) | (sw & 0xff00) | ((sw >> 16) & 0xff);
  return 60.0 * ((w & 0xff) + fr / 16777216.0);
}
static const struct { char band; int f[8]; } bands[] = {
  { 'A', { 5865, 5845, 5825, 5805, 5785, 5765, 5745, 5725 } },
  { 'B', { 5733, 5752, 5771, 5790, 5809, 5828, 5847, 5866 } },
  { 'E', { 5705, 5685, 5665, 5645, 5885, 5905, 5925, 5945 } },
  { 'F', { 5740, 5760, 5780, 5800, 5820, 5840, 5860, 5880 } },
  { 'R', { 5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917 } },
  { 'L', { 5362, 5399, 5436, 5473, 5510, 5547, 5584, 5621 } },
};
#define NBANDS (int)(sizeof bands / sizeof bands[0])
static char chname[8] = "";                    /* "R8" etc. for the OSD, empty if tuned by frequency */
static int vtx_mhz;                            /* VTX centre frequency, 0 if tuned by raw word */
static int chan_mhz(const char *s) {           /* "R8" -> 5917, also "r8"; 0 if not a channel name */
  if (!s[0] || !s[1] || s[2]) return 0;
  int n = s[1] - '1'; if (n < 0 || n > 7) return 0;
  for (int b = 0; b < NBANDS; b++) if ((s[0] & ~0x20) == bands[b].band) return bands[b].f[n];
  return 0;
}
static void chan_name(int mhz, char *out) {     /* first table entry with this frequency, or "" */
  out[0] = 0;
  for (int b = 0; b < NBANDS; b++) for (int n = 0; n < 8; n++) if (bands[b].f[n] == mhz) { out[0] = bands[b].band; out[1] = (char)('1' + n); out[2] = 0; return; }
}
/* typical four-chain gain index sum with the LO pinned at mhz: settle, then the median over ms. A median, not a
 * mean: transmit slots and radio housekeeping put bursts of unrelated values (0 or the 175 ceiling) into the
 * stream, which drag a 30-40 ms mean around by tens of units. Zero readings (no receive) are skipped. */
__attribute__((unused)) static double mean_gain(double mhz, int ms) {
  uint32_t w = lo_word(mhz); static long hist[256]; long n = 0; memset(hist, 0, sizeof hist);
  uint64_t t = cntvct(), tset = t + (uint64_t)(0.012 * TICK), tend = tset + (uint64_t)(ms * 1e-3 * TICK);
  while ((t = cntvct()) < tend) {
    bb[0xd8 / 4] = w;
    for (int k = 0; k < 32; k++) {
      uint32_t a = bb[0x408 / 4], b = bb[0x40c / 4], e = bb[0x410 / 4];
      if (t >= tset) { uint32_t x = (a >> 24 & 0x3f) + (b >> 24 & 0x3f) + (b >> 8 & 0x3f) + (e >> 8 & 0x3f); if (x) { hist[x]++; n++; } }
    }
  }
  if (!n) return 0;
  long acc = 0; for (int k = 0; k < 256; k++) { acc += hist[k]; if (2 * acc >= n) return k; }
  return 255;
}
/* video-tone measurement: collect gain events with the LO pinned for ms, then compare the duration-weighted fold
 * variance at the TV line rates with folds at nearby rates that carry no video (the noise floor). Only an analog
 * video carrier on the filter slope puts power at exactly the line rate; Wi-Fi, spurs and AGC mode changes move
 * the gain level but not this. */
#define TMAX 60000
static double tt_s[TMAX], tt_v[TMAX], tt_d[TMAX]; static int tt_n;
static void collect1(double mhz, int ms) {
  uint32_t w = lo_word(mhz), last = 0xffff; uint64_t t = cntvct(), tset = t + (uint64_t)(0.012 * TICK), tend = tset + (uint64_t)(ms * 1e-3 * TICK), tl = 0;
  tt_n = 0;
  while ((t = cntvct()) < tend && tt_n < TMAX) {
    bb[0xd8 / 4] = w;
    for (int k = 0; k < 32; k++) {
      uint32_t a = bb[0x408 / 4], b = bb[0x40c / 4], e = bb[0x410 / 4]; t = cntvct();
      uint32_t x = (a >> 24 & 0x3f) + (b >> 24 & 0x3f) + (b >> 8 & 0x3f) + (e >> 8 & 0x3f);
      if (t >= tset && x != last) {
        if (tt_n) { double d = (double)(t - tl) / TICK; tt_d[tt_n - 1] = d > HOLD_US * 1e-6 ? HOLD_US * 1e-6 : d; }
        if (tt_n < TMAX) { tt_s[tt_n] = (double)(t - tset) / TICK; tt_v[tt_n] = x; tt_n++; }
        tl = t;
      }
      last = x;
    }
  }
  if (tt_n) tt_d[tt_n - 1] = 0;
}
/* an LO with no signal on it gives very few gain changes (~0.4 per ms vs ~100-190 with a carrier): that is an
 * answer, not a stalled radio, so measure once */
static void collect(double mhz, int ms) {
  int tries = 0;
  collect1(mhz, ms);
  if (getenv("AVLIVE_TDEBUG")) fprintf(stderr, "    collect %.1f MHz: %d events, %d retries\n", mhz, tt_n, tries);
  tlog("collect %.1f %d %d\n", mhz, tt_n, tries);
}
static double tfold(double f) {
  enum { B = 32 }; double s[B] = { 0 }, n[B] = { 0 };
  for (int i = 0; i < tt_n; i++) { double ph = tt_s[i] * f; ph -= floor(ph); int k = (int)(ph * B); s[k] += tt_d[i] * tt_v[i]; n[k] += tt_d[i]; }
  double m = 0, v = 0; int c = 0;
  for (int k = 0; k < B; k++) if (n[k] > 0) { double p = s[k] / n[k]; m += p; v += p * p; c++; }
  return c > 1 ? v / c - (m / c) * (m / c) : 0;
}
/* line-tone score: max over NTSC/PAL (each searched +-1.5 Hz) divided by the median of 8 off-rate folds */
static double tone_score(int *pal) {
  if (tt_n < 200) { if (pal) *pal = 0; return 0; }
  double bn = 0, bp = 0;
  for (double d = -1.5; d <= 1.5; d += 0.5) { double a = tfold(15734.26 + d), b = tfold(15625.0 + d); if (a > bn) bn = a; if (b > bp) bp = b; }
  static const double off[8] = { 13900, 14300, 14700, 15100, 16200, 16600, 17000, 17400 }; double o[8];
  for (int i = 0; i < 8; i++) o[i] = tfold(off[i]);
  qsort(o, 8, sizeof o[0], cmpd0); double base = (o[3] + o[4]) / 2; if (base <= 0) base = 1e-9;
  if (pal) *pal = bp > bn;
  return (bp > bn ? bp : bn) / base;
}
/* absolute line-tone power (gain units^2): the line-rate fold variance, max over NTSC/PAL. Largest where the
 * filter slope is steepest, which is the best picture (2026-12-19 comparison: calibrated point = best fixed LO).
 * Needs a carrier on the slope: windows with few gain changes (plateau or no signal) count as 0. */
static double tone_amp(int ms) {
  if (tt_n < ms * 40) return 0;
  double b = 0; for (double d = -1.5; d <= 1.5; d += 0.5) { double a = tfold(15734.26 + d), p = tfold(15625.0 + d); if (a > b) b = a; if (p > b) b = p; }
  return b;
}
/* find the LO with the strongest line tone on one filter edge of a VTX at vtx MHz: upper edge (LO above the carrier)
 * for sign < 0, lower edge for sign > 0. Returns the LO in MHz. */
static double calibrate(int vtx, double sign) {
  enum { NP = 23 }; double off[NP], sc[NP], sm[NP];
  for (int i = 0; i < NP; i++) {
    off[i] = (sign < 0 ? 5.0 : -16.0) + 0.5 * i;
    collect(vtx + off[i], 60); double a = tone_amp(60), r = tone_score(0);
    collect(vtx + off[i], 60); double a2 = tone_amp(60), r2 = tone_score(0);
    sc[i] = (r + r2) / 2 >= 4 ? (a + a2) / 2 : 0;          /* must also stand clearly above the off-rate floor */
  }
  for (int i = 0; i < NP; i++) { int a = i ? i - 1 : i, b = i < NP - 1 ? i + 1 : i; sm[i] = (sc[a] + 2 * sc[i] + sc[b]) / 4; }
  int bi = 0; for (int i = 1; i < NP; i++) if (sm[i] > sm[bi]) bi = i;
  fprintf(stderr, "calibrate: VTX %d MHz, %s edge, tone score", vtx, sign < 0 ? "upper" : "lower");
  for (int i = 0; i < NP; i += 2) fprintf(stderr, " %+.0f:%.1f", off[i], sc[i]);
  if (sm[bi] <= 0) {
    double lo = vtx + (sign < 0 ? 11.0 : -10.0);
    fprintf(stderr, "\ncalibrate: no video tone found, using the default LO %.1f MHz\n", lo); return lo;
  }
  /* the tone power peaks ~1.5 MHz inside the best picture point (its swing includes the sync pulses, which clip
   * differently); the best picture (5928 for a 5917 VTX, measured) is where the power has fallen to half the peak
   * on the outer side of the edge. Walk outwards from the peak to that crossing and interpolate. */
  int pk = 0; for (int i = 1; i < NP; i++) if (sc[i] > sc[pk]) pk = i;
  int dir = sign < 0 ? 1 : -1; double half = 0.5 * sc[pk], lo = vtx + off[pk];
  for (int i = pk; i + dir >= 0 && i + dir < NP; i += dir)
    if (sc[i + dir] < half) { double f = (sc[i] - half) / (sc[i] - sc[i + dir] + 1e-9); lo = vtx + off[i] + dir * 0.5 * f; break; }
  lo = floor(lo * 4 + 0.5) / 4;                              /* 0.25 MHz steps */
  fprintf(stderr, "\ncalibrate: tone peak at %+.1f MHz (power %.1f), half power outside it -> LO %.2f MHz (%+.2f)\n", off[pk], sc[pk], lo, lo - vtx);
  return lo;
}
/* scan every table channel for an analog video carrier: LO 10.5 MHz above each channel (upper filter slope),
 * line-tone score. Returns the strongest channel's frequency, 0 if none has a clear tone. */
static int scan_bands(int verbose) {
  int fs[64], nf = 0; double sc[64]; int pl[64];
  for (int b = 0; b < NBANDS; b++) for (int n = 0; n < 8; n++) {
    int f = bands[b].f[n], dup = 0; for (int j = 0; j < nf; j++) if (fs[j] == f) dup = 1;
    if (!dup) fs[nf++] = f;
  }
  for (int j = 0; j < nf; j++) { collect(fs[j] + 10.5, 50); sc[j] = tone_score(&pl[j]); }
  /* a strong VTX close by also shows a tone at a second, off-channel LO (seen: 32 MHz below the real channel).
   * A real channel has the tone on both filter edges: confirm the four best on the lower edge (LO 10 MHz below)
   * and rank by the geometric mean of the two. */
  double lo_sc[64]; for (int j = 0; j < nf; j++) lo_sc[j] = -1;
  for (int r = 0; r < 4; r++) {
    int bj = -1; for (int j = 0; j < nf; j++) if (lo_sc[j] < 0 && sc[j] >= 6 && (bj < 0 || sc[j] > sc[bj])) bj = j;
    if (bj < 0) break;
    collect(fs[bj] - 10.0, 60); lo_sc[bj] = tone_score(0);
    char nm[8]; chan_name(fs[bj], nm);
    fprintf(stderr, "  confirm %-3s %d: upper edge %.1f, lower edge %.1f\n", nm, fs[bj], sc[bj], lo_sc[bj]);
  }
  for (int j = 0; j < nf; j++) sc[j] = lo_sc[j] < 0 ? 0 : sqrt(sc[j] * lo_sc[j]);
  int bj = 0; for (int j = 1; j < nf; j++) if (sc[j] > sc[bj]) bj = j;
  if (verbose) for (int j = 0; j < nf; j++) { char nm[8]; chan_name(fs[j], nm); fprintf(stderr, "  %-3s %d  tone %6.1f %s%s\n", nm, fs[j], sc[j], pl[j] ? "PAL " : "NTSC", j == bj ? "  <- strongest" : ""); }
  char nm[8]; chan_name(fs[bj], nm);
  fprintf(stderr, "scan: strongest %s %d MHz, tone score %.1f (%s)\n", nm, fs[bj], sc[bj], pl[bj] ? "PAL" : "NTSC");
  return sc[bj] >= 6 ? fs[bj] : 0;
}

static void *capture(void *arg) {
  (void)arg;
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  uint32_t last = 0xffff, w = 0, cw = 0; uint64_t lastchg = 0, pend_t = 0; int pend = 0;
  int prevg = -1, prevu = 0; uint64_t prev_t = 0; double prevL = 0;
  const uint64_t hold = (uint64_t)(HOLD_US * 1e-6 * TICK), grp = (uint64_t)((getenv("AVLIVE_GRP_US") ? atof(getenv("AVLIVE_GRP_US")) : 1.5) * 1e-6 * TICK);
  while (!stop) {
    bb[0xd8 / 4] = pin;
    const struct prm *p = &P[pcur];
    for (int k = 0; k < 32; k++) {
      uint32_t a = bb[0x408 / 4], b = bb[0x40c / 4], e = bb[0x410 / 4];
      uint64_t t = cntvct();
      uint32_t x = (a >> 24 & 0x3f) + (b >> 24 & 0x3f) + (b >> 8 & 0x3f) + (e >> 8 & 0x3f);   /* four RX chains */
      if (x != last) {
        uint32_t i = w & (RING - 1); ev_t[i] = t; ev_x[i] = (uint8_t)x; __sync_synchronize(); ev_w = ++w;
        if (!pend) { pend = 1; pend_t = t; }
        last = x; lastchg = t;
      } else if (pend && t - lastchg > grp) {
        /* one gain update finished (the chains change within ~1 us of each other): undo the loop's partial
         * correction, u_k = g_(k-1) + (g_k - g_(k-1)) / alpha, and fill the cells since the previous update
         * by linear interpolation; after a gap (TX slot) start fresh */
        pend = 0; int g = (int)last;
        int close = prevg >= 0 && pend_t - prev_t < hold;
        int u = close ? prevg * 4 + (((g - prevg) * 4 * inv_alpha) >> 8) : g * 4;
        if (p->on) {
          double L = (double)(int64_t)(pend_t - p->t0) * p->k - p->h0;
          if (close && L > prevL && L - prevL < 0.5) {
            for (double j = ceil(prevL * W - 0.5); (j + 0.5) / W < L; j += 1) {
              double pos = (j + 0.5) / W, f = (pos - prevL) / (L - prevL);
              put(p, pos, prevu + (int)((u - prevu) * f)); cw++;
            }
          } else { put(p, L, u); cw++; }
          prevL = L;
        }
        prevg = g; prevu = u; prev_t = pend_t;
      }
    }
    cellw = cw;
  }
  return 0;
}

/* timing model: line number L(t) = (t - t0) * fl - h0  (t in ticks, fl in lines per tick) */
static double fl_hz = 15734.5, h0;
static uint64_t t0;
static int vs;                     /* first active line of a field = vs + VOFF (mod NL) */
static double sgn = -1;


/* fold events i in [a,b) at line rate f: duration-weighted mean value in NB phase bins */
#define NB 96
#define MAXA 120000
static double fs_t[MAXA], fs_d[MAXA], fs_v[MAXA]; static int fs_n;
static void prep(uint32_t a, uint32_t b) {             /* event times (s since t0), held durations, values */
  fs_n = 0;
  for (uint32_t i = a; i + 1 < b && fs_n < MAXA; i++) {
    uint64_t ta = ev_t[i & (RING - 1)], tb = ev_t[(i + 1) & (RING - 1)];
    double d = (double)(tb - ta) / TICK; if (d > HOLD_US * 1e-6) d = HOLD_US * 1e-6;
    fs_t[fs_n] = (double)(int64_t)(ta - t0) / TICK; fs_d[fs_n] = d; fs_v[fs_n] = ev_x[i & (RING - 1)]; fs_n++;
  }
}
/* timing model: line L(t) = (t - t0) / TICK * fl_hz - h0. fs_t is relative to the anchor t0. */
static double fold_var(int a, int b, double f, double *prof) {
  double s[NB] = { 0 }, n[NB] = { 0 };
  for (int i = a; i < b; i++) {
    double ph = fs_t[i] * f - h0; ph -= floor(ph);
    int k = (int)(ph * NB); if (k >= NB) k = NB - 1; s[k] += fs_d[i] * fs_v[i]; n[k] += fs_d[i];
  }
  double m = 0, v = 0, c = 0;
  for (int k = 0; k < NB; k++) if (n[k] > 0) { double p = s[k] / n[k]; if (prof) prof[k] = p; m += p; v += p * p; c++; }
  if (!c) return 0;
  m /= c; return v / c - m * m;
}

static int cmpd(const void *a, const void *b) { double x = *(double *)a, y = *(double *)b; return x < y ? -1 : x > y; }

/* where the blanking interval starts, as a phase of the model line in [-0.5, 0.5): the stretch of the
 * line that is the same on every row (sync + porches do not depend on the picture) */
static double blank_phase_r(int i0, int i1, int *sync_sign) {
  static double gs[625][NB], gn[625][NB];
  memset(gs, 0, sizeof gs); memset(gn, 0, sizeof gn);
  for (int i = i0; i < i1; i++) {
    double L = fs_t[i] * fl_hz - h0; double fL = floor(L); int k = (int)((L - fL) * NB); if (k >= NB) k = NB - 1;
    int r = (int)(fL - NL * floor(fL / NL)); if (r < 0 || r >= NL) continue;
    gs[r][k] += fs_d[i] * fs_v[i]; gn[r][k] += fs_d[i];
  }
  double var[NB], mean[NB];
  for (int k = 0; k < NB; k++) {
    double m = 0, q = 0; int c = 0;
    for (int r = 0; r < NL; r++) if (gn[r][k] > 0) { double p = gs[r][k] / gn[r][k]; m += p; q += p * p; c++; }
    var[k] = c > 1 ? q / c - (m / c) * (m / c) : 1e9; mean[k] = c ? m / c : 0;
  }
  int kb = 0; double bvv = 1e30, svs[NB];
  for (int k = 0; k < NB; k++) { double sv = 0; for (int j = 0; j < 16; j++) sv += var[(k + j) % NB]; svs[k] = sv; if (sv < bvv) { bvv = sv; kb = k; } }
  /* sub-bin position: parabola through the minimum and its neighbours */
  double ym = svs[(kb + NB - 1) % NB], y0 = svs[kb], yp = svs[(kb + 1) % NB], den = ym - 2 * y0 + yp;
  double sub = den > 0 ? 0.5 * (ym - yp) / den : 0; if (sub > 0.5) sub = 0.5; if (sub < -0.5) sub = -0.5;
  double med[NB]; memcpy(med, mean, sizeof med); qsort(med, NB, sizeof med[0], cmpd);
  *sync_sign = mean[(kb + 8) % NB] - med[NB / 2] > 0 ? 1 : -1;
  double e = (kb + sub) / NB; if (e >= 0.5) e -= 1; if (e < -0.5) e += 1;
  return e;
}
static double blank_phase(int *sync_sign) { return blank_phase_r(0, fs_n, sync_sign); }

/* vertical sync: row means (model lines mod 525), high-passed; sharpest pair of rows 262 apart */
static int find_vsync(int sg) {
  double rs[625] = { 0 }, rn[625] = { 0 };
  for (int i = 0; i < fs_n; i++) {
    double L = floor(fs_t[i] * fl_hz - h0); int r = (int)(L - NL * floor(L / NL));
    if (r < 0 || r >= NL) continue;
    rs[r] += fs_d[i] * fs_v[i]; rn[r] += fs_d[i];
  }
  double rm[625], hp[625];
  for (int r = 0; r < NL; r++) rm[r] = rn[r] > 0 ? rs[r] / rn[r] : 0;
  for (int r = 0; r < NL; r++) { double s = 0; for (int k = -6; k <= 6; k++) s += rm[(r + k + NL) % NL]; hp[r] = rm[r] - s / 13; }
  double bs = -1e30; int best = 0;
  for (int r = 0; r <= NLH; r++) { double v = sg * (hp[r] + hp[(r + NLH) % NL]); if (v > bs) { bs = v; best = r; } }
  return best;
}

/* move the model's anchor to tick tn without changing L(t); keep L small (mod 525 keeps rows and phase) */
static void reanchor(uint64_t tn) {
  double L = (double)(int64_t)(tn - t0) / TICK * fl_hz - h0;
  L -= NL * floor(L / NL);
  t0 = tn; h0 = -L;
}

static void set_std(int pal) {
  is_pal = pal; NL = pal ? 625 : 525; NLH = pal ? 312 : 262; H = pal ? 288 : 240; VOFF = pal ? 13 : 10;
  FNOM = pal ? 15625.0 : 15734.26; fl_hz = FNOM;
}
static void acquire_full(uint32_t a, uint32_t b) {
  double best = fl_hz, bv = -1;
  reanchor(ev_t[(b - 1) & (RING - 1)]);
  prep(a, b);
  const char *std = getenv("AVLIVE_STD"); double bn = -1, fn = 15734, bp = -1, fp = 15625;
  if (!std || strcmp(std, "pal")) for (double f = 15729; f < 15740; f += 0.1) { double v = fold_var(0, fs_n, f, 0); if (v > bn) { bn = v; fn = f; } }
  if (!std || strcmp(std, "ntsc")) for (double f = 15620; f < 15631; f += 0.1) { double v = fold_var(0, fs_n, f, 0); if (v > bp) { bp = v; fp = f; } }
  set_std(bp > bn);
  best = is_pal ? fp : fn; bv = is_pal ? bp : bn;
  fprintf(stderr, "standard: %s (fold power NTSC %.3g, PAL %.3g)\n", is_pal ? "PAL" : "NTSC", bn, bp);
  double c = best; bv = -1;
  for (double f = c - 0.1; f < c + 0.1; f += 0.005) { double v = fold_var(0, fs_n, f, 0); if (v > bv) { bv = v; best = f; } }
  fl_hz = best;
  int sg; double e = blank_phase(&sg); h0 += e;           /* blanking now starts at phase 0 */
  vs = find_vsync(sg);
}

/* phase-locked tracking: continuous L(t). The line-rate error is measured directly each pass: the blanking
 * phase in the first and second half of the window drifts by (fl - true rate) lines per second. The phase
 * is then corrected by KP of the remaining error; vertical sync moves only when two passes agree. */
#define KP 0.7
#define KF 0.8
static uint64_t last_pass;
static int vs_cand = -1;
static double last_e, last_df;
static int settling = 1;
static void track_pass(uint32_t a, uint32_t b) {
  uint64_t tn = ev_t[(b - 1) & (RING - 1)];
  double dt = last_pass ? (double)(tn - last_pass) / TICK : 0; last_pass = tn;
  reanchor(tn);
  prep(a, b);
  (void)dt;
  int sg, s1, s2, h = fs_n / 2;
  if (fs_n > 2000) {
    double e1 = blank_phase_r(0, h, &s1), e2 = blank_phase_r(h, fs_n, &s2), d = e2 - e1;
    if (d > 0.5) d -= 1;
    if (d < -0.5) d += 1;
    double tspan = (fs_t[fs_n - 1] - fs_t[0]) / 2;       /* between the two halves' centres */
    /* settling: trust the measurement; locked: the transmitter's line rate is crystal-stable, so take only a small
     * share of each (noisy) measurement and ignore outliers */
    if (tspan > 0.05) { double df = d / tspan; last_df = df;
      if (settling) { if (df > 2) df = 2; if (df < -2) df = -2; fl_hz -= KF * df; }
      else if (fabs(df) < 0.15) fl_hz -= 0.2 * df; }
    if (fl_hz < FNOM - 10) fl_hz = FNOM - 10;
    if (fl_hz > FNOM + 10) fl_hz = FNOM + 10;
  }
  double e = blank_phase(&sg); last_e = e;
  h0 += KP * e;
  int v2 = find_vsync(sg), d = v2 - vs;
  if (d > NLH / 2) d -= NLH + 1;
  if (d < -NLH / 2) d += NLH + 1;
  if (d != 0 && abs(d) <= 3) { if (vs_cand == v2) { vs = v2; vs_cand = -1; } else vs_cand = v2; }
  else vs_cand = -1;
}

static uint32_t *fb; static int fb_stride; static int fbfd;

static int xi[OUT_W], xf[OUT_W];
static void draw_init(void) {
  const int c0 = W / 6;                                  /* skip the horizontal blanking columns */
  for (int x = 0; x < OUT_W; x++) { double fx = c0 + (double)x * (W - c0 - 1) / OUT_W; xi[x] = (int)fx; xf[x] = (int)((fx - xi[x]) * 256); }
}
static int sharp = 200;                 /* horizontal unsharp mask, /256 */
/* optional stream of the drawn picture on stdout ("AVF0", u16 w, u16 h, w*h grey bytes), for a host preview.
 * One-slot handoff to a writer thread: a slow reader drops frames instead of stalling the goggles display. */
static int stream_on;
#define SW (W - W / 6)
static uint8_t sbuf[2 * HMAX * SW];
static volatile int sfull;
static uint64_t slast;
static void *writer(void *arg) {
  (void)arg;
  static uint8_t out[8 + 2 * HMAX * SW];
  while (!stop) {
    if (!sfull) { usleep(2000); continue; }
    memcpy(out, "AVF0", 4); out[3] = (uint8_t)('0' + (ab_mode ? ab_tag : 0)); out[4] = SW & 255; out[5] = SW >> 8; out[6] = (2 * H) & 255; out[7] = (2 * H) >> 8;
    memcpy(out + 8, sbuf, (size_t)2 * H * SW); __sync_synchronize(); sfull = 0;
    size_t n = 0;
    size_t tot = 8 + (size_t)2 * H * SW;
    while (n < tot) { ssize_t k = write(1, out + n, tot - n); if (k <= 0) { stop = 1; return 0; } n += (size_t)k; }
  }
  return 0;
}
#define H2 (2 * H)
#define H2MAX (2 * HMAX)
static double lvl_lo = -1e9, lvl_hi;
/* tone curve over -0.5..1.5 of the range (x256 grey, 64-unit steps): linear in the middle, rolling off smoothly
 * into black and white over the outer 12 % so overshoots compress instead of clipping flat */
static int knee[2048];
static void knee_init(void) {
  for (int i = 0; i < 2048; i++) {
    double x = (i * 64 - 32768) / 65280.0, k = 0.12, y;
    if (x < k) y = k * exp((x - k) / k) ;                /* -> 0 smoothly, slope 1 at x = k */
    else if (x > 1 - k) y = 1 - k * exp((1 - k - x) / k);
    else y = x;
    knee[i] = (int)(y * 65280);
  }
}
static void draw(double lo_unused, double hi_unused) {
  (void)lo_unused; (void)hi_unused;
  struct fb_var_screeninfo v; if (ioctl(fbfd, FBIOGET_VSCREENINFO, &v)) return;
  /* brightness range, every frame: 1st/99th percentile of the picture area, followed quickly (half-way every third
   * frame, ~100 ms) so a sudden change of scene brightness does not saturate the picture for a second */
  static int lvl_n;
  if (lvl_n++ % 3 == 0) { static int hc[4096]; memset(hc, 0, sizeof hc); int n = 0, sg_ = sgn > 0 ? 1 : -1;
    for (int f = 0; f < 2; f++) for (int r = 4; r < H - 14; r += 2) for (int c = W / 6; c < W; c++) {   /* not the field ends (vertical blanking) */
      int q = sg_ * img16[f][r * W + c] + 2048; q = q < 0 ? 0 : q > 4095 ? 4095 : q; hc[q]++; n++; }
    int acc = 0, plo = 0, phi = 4095;
    for (int k = 0; k < 4096; k++) { acc += hc[k]; if (acc < n / 50) plo = k; if (acc < n - n / 50) phi = k; }
    if (phi - plo < 8) phi = plo + 8;
    double l = plo - 2048, h = phi - 2048, pad = 0.06 * (h - l); l -= pad; h += pad;
    if (lvl_lo < -1e8) { lvl_lo = l; lvl_hi = h; }
    else { lvl_lo += 0.5 * (l - lvl_lo); lvl_hi += 0.5 * (h - lvl_hi); }
  }
  double lo = lvl_lo, hi = lvl_hi;
  uint32_t *base = fb + (size_t)v.yoffset * fb_stride;
  int x0 = (1280 - OUT_W) / 2, y0 = (720 - OUT_H) / 2;
  int sc = (int)(255.0 * 65536 / (hi - lo > 1e-6 ? hi - lo : 1)), ilo = (int)lo, s = sgn > 0 ? 1 : -1, fo = forder;
  /* interleave the two fields (480 lines), map to grey (x256 fixed point), sharpen along the line */
  static int g[H2MAX][W];
  /* per-line clamp: the gain index is in dB, so a change of signal strength (fading, antenna angle) shifts a
   * whole line by a constant. Each line's blanking (porches + sync, the same on every line) is measured,
   * smoothed over +-4 lines of its field, and the line is shifted to the picture-wide blanking level. */
  static int boff[2][HMAX]; static uint8_t fresh[2][HMAX];
  uint16_t cf = curfr;
  for (int f = 0; f < 2; f++) {
    int bl[HMAX], med[HMAX], n = 0;
    for (int r = 0; r < H; r++) {
      fresh[f][r] = (uint16_t)(cf - rowfr[f][r]) < 2;
      int sum = 0; for (int c = 1; c < W / 6 - 1; c++) sum += img16[f][r * W + c];
      bl[r] = sum / (W / 6 - 2);
    }
    for (int r = 0; r < H; r++) if (fresh[f][r]) med[n++] = bl[r];
    int ref = 0;
    if (n) { for (int i = 1; i < n; i++) { int x = med[i], j = i; while (j > 0 && med[j - 1] > x) { med[j] = med[j - 1]; j--; } med[j] = x; } ref = med[n / 2]; }
    for (int r = 0; r < H; r++) {
      int sum = 0, k = 0;
      for (int j = r - 4; j <= r + 4; j++) if (j >= 0 && j < H && fresh[f][j]) { sum += bl[j]; k++; }
      int o = k ? sum / k - ref : 0;             /* soft threshold: leave offsets inside the estimate's noise */
      o = o > 8 ? o - 8 : o < -8 ? o + 8 : 0;
      boff[f][r] = clamp_on ? o : 0;
    }
  }
  static int m[H2MAX][W];
  for (int r = 0; r < H2; r++) {
    int f = (r & 1) ^ fo, fr_ = r >> 1;
    const volatile int16_t *src = img16[f] + fr_ * W;
    int t[W], bo = boff[f][fr_];
    /* rows the receiver missed (goggles' own transmit slot) would show an old picture: take them from the
     * neighbouring lines of the other field when those are fresh */
    int of = f ^ 1, ra = r - 1 >= 0 ? (r - 1) >> 1 : -1, rb = r + 1 < H2 ? (r + 1) >> 1 : -1;
    if (fill_on && !fresh[f][fr_] && ra >= 0 && rb >= 0 && fresh[of][ra] && fresh[of][rb]) {
      const volatile int16_t *A = img16[of] + ra * W, *B = img16[of] + rb * W; int oa = boff[of][ra], ob = boff[of][rb];
      for (int c = 0; c < W; c++) t[c] = (int)(((int64_t)(s * (((A[c] - oa) + (B[c] - ob)) >> 1) - ilo) * sc) >> 8);
    } else
      for (int c = 0; c < W; c++) t[c] = (int)(((int64_t)(s * (src[c] - bo) - ilo) * sc) >> 8);
    memcpy(m[r], t, sizeof t);
  }
  /* field matching: the two fields of a frame are received ~17 ms apart and their overall level can differ
   * (fading, AGC state), which shows as combing; shift them half-way towards each other, locally (+-12 lines) */
  if (clamp_on) {
    static int d[H2MAX]; int nd = 0;
    for (int r = 1; r < H2 - 1; r += 2) {          /* odd interleaved row vs mean of its two neighbours */
      int64_t sm = 0; for (int c = W / 6; c < W; c++) sm += 2 * m[r][c] - m[r - 1][c] - m[r + 1][c];
      d[nd++] = (int)(sm / (2 * (W - W / 6)));
    }
    for (int i = 0; i < nd; i++) {
      int64_t sm = 0; int k = 0; for (int j = i - 6; j <= i + 6; j++) if (j >= 0 && j < nd) { sm += d[j]; k++; }
      int o = (int)(sm / k) / 2, r = 2 * i + 1;
      for (int c = 0; c < W; c++) { m[r][c] -= o; m[r - 1][c] += o / 2; m[r + 1][c] += o / 2; }
    }
    /* line streaks: a whole line sitting above or below its neighbours of the same field (one noisy gain update
     * stretched over the line, or a sync slip) -> remove most of the line's median offset from those neighbours */
    static int off[H2MAX];
    for (int r = 0; r < H2; r++) {
      int a = r - 4 >= 0 ? r - 4 : r + 4, b = r - 2 >= 0 ? r - 2 : r + 2, cc = r + 2 < H2 ? r + 2 : r - 2, e = r + 4 < H2 ? r + 4 : r - 4;
      int dv[W], n = 0;
      for (int c = W / 6; c < W; c += 2) {             /* median of 4 = (sum - min - max) / 2 */
        int p0 = m[a][c], p1 = m[b][c], p2 = m[cc][c], p3 = m[e][c];
        int mn = p0 < p1 ? p0 : p1, mx = p0 < p1 ? p1 : p0;
        mn = p2 < mn ? p2 : mn; mx = p2 > mx ? p2 : mx; mn = p3 < mn ? p3 : mn; mx = p3 > mx ? p3 : mx;
        dv[n++] = m[r][c] - (p0 + p1 + p2 + p3 - mn - mx) / 2;
      }
      for (int i = 1; i < n; i++) { int x = dv[i], j = i; while (j > 0 && dv[j - 1] > x) { dv[j] = dv[j - 1]; j--; } dv[j] = x; }
      off[r] = dv[n / 2] * 3 / 4;
    }
    for (int r = 0; r < H2; r++) for (int c = 0; c < W; c++) m[r][c] -= off[r];
  }
  /* vertical smoothing: the picture has ~12 independent samples per line but 480 lines, so averaging a few
   * lines lowers the noise without visible loss of detail (gaussian, radius vrad lines of the 480) */
  static int wk[32]; static int wk_r = -1;   /* weights for offsets -vrad..vrad, summing to 4096 */
  if (wk_r != vrad) {
    double sg2 = vrad > 0 ? vrad * 0.6 : 1, w[32], sw = 0;
    for (int j = -vrad; j <= vrad; j++) { w[j + vrad] = exp(-j * j / (2 * sg2 * sg2)); sw += w[j + vrad]; }
    int tot = 0; for (int j = 0; j <= 2 * vrad; j++) { wk[j] = (int)(4096 * w[j] / sw); tot += wk[j]; }
    wk[vrad] += 4096 - tot; wk_r = vrad;
  }
  int von = vrad > 0 && (!ab_mode || clamp_on);
  for (int r = 0; r < H2; r++) {
    int t[W];
    if (von) {
      int acc[W]; memset(acc, 0, sizeof acc);
      for (int j = -vrad; j <= vrad; j++) {
        int rr = r + j; rr = rr < 0 ? 0 : rr >= H2 ? H2 - 1 : rr;
        const int *mr = m[rr], w_ = wk[j + vrad];
        for (int c = 0; c < W; c++) acc[c] += (mr[c] >> 4) * w_;      /* m < 2^17: (m>>4)*4096 < 2^25 per tap */
      }
      for (int c = 0; c < W; c++) t[c] = acc[c] >> 8;
    } else memcpy(t, m[r], sizeof t);
    if (denoise) {                                  /* 5-tap [1 4 6 4 1]/16 along the line: the noise is per cell */
      int b[W];
      b[0] = t[0]; b[1] = t[1];
      for (int c = 2; c < W - 2; c++) b[c] = (t[c - 2] + 4 * t[c - 1] + 6 * t[c] + 4 * t[c + 1] + t[c + 2] + 8) >> 4;
      b[W - 2] = t[W - 2]; b[W - 1] = t[W - 1];
      memcpy(t, b, sizeof t);
    }
    int sh = denoise ? sharp / 3 : sharp;           /* an unsharp mask would put the noise straight back */
    for (int c = 0; c < W; c++) {
      int l = t[c > 0 ? c - 1 : c], rr = t[c < W - 1 ? c + 1 : c];
      g[r][c] = t[c] + (((2 * t[c] - l - rr) * sh) >> 9);
    }
  }
  if (stream_on && !sfull && cntvct() - slast > (uint64_t)(TICK / 30)) {   /* <= 30 frames/s to the host */
    for (int r = 0; r < H2; r++) for (int c = 0; c < SW; c++) { int q = g[r][c + W / 6]; q = knee[((q < -32768 ? -32768 : q > 98303 ? 98303 : q) + 32768) >> 6] >> 8; sbuf[r * SW + c] = q < 0 ? 0 : q > 255 ? 255 : (uint8_t)q; }
    ab_tag = clamp_on; __sync_synchronize(); sfull = 1; slast = cntvct();
    if (ab_mode) { static int n; if (++n % 15 == 0) clamp_on = fill_on = !clamp_on; }
  }
  for (int y = 0; y < OUT_H; y++) {
    int sy = y * (H2 - 1) * 256 / (OUT_H - 1), r0 = sy >> 8, fy = sy & 255, r1 = r0 + 1 < H2 ? r0 + 1 : r0;
    int row[W];
    for (int c = 0; c < W; c++) {                       /* vertical blend, clamp to 0..255 (x256) once per cell */
      int q = (g[r0][c] * (256 - fy) + g[r1][c] * fy) >> 8;
      row[c] = knee[((q < -32768 ? -32768 : q > 98303 ? 98303 : q) + 32768) >> 6];
    }
    static uint32_t line[OUT_W] __attribute__((aligned(16)));
    for (int x = 0; x < OUT_W; x++) {
      uint32_t q = (uint32_t)(row[xi[x]] + (((row[xi[x] + 1] - row[xi[x]]) * xf[x]) >> 8)) >> 8;
      line[x] = 0xff000000u | q * 0x010101u;
    }
    memcpy(base + (size_t)(y0 + y) * fb_stride + x0, line, sizeof line);   /* one burst per line into the framebuffer */
  }
}

/* tracker thread (CPU 0): re-tracks phase, vsync and levels on the last ~80k events every 0.25 s */
static volatile double hist_lo, hist_hi, track_ms;
static void *tracker(void *arg) {
  (void)arg;
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(0, &cs); sched_setaffinity(0, sizeof cs, &cs);
  while (!stop) {
    usleep(750000);                                      /* ~0.5 s of work per pass on the UI core: keep it sparse */
    uint32_t b = ev_w, a2 = b > MAXA ? b - MAXA : 0; int ov = vs;
    uint64_t a0 = cntvct();
    track_pass(a2, b);
    int np = pcur ^ 1; P[np] = (struct prm){ t0, fl_hz / TICK, h0, vs, 1 }; __sync_synchronize(); pcur = np;
    { static int hc[4096]; memset(hc, 0, sizeof hc); int n = 0, sg_ = sgn > 0 ? 1 : -1;
      for (int f = 0; f < 2; f++) for (int r = 0; r < H; r++) for (int c = W / 6; c < W; c++) { int q = sg_ * img16[f][r * W + c] + 2048; if (q < 0) q = 0; if (q > 4095) q = 4095; hc[q]++; n++; }
      int acc = 0, plo = 0, phi = 4095;
      for (int k = 0; k < 4096; k++) { acc += hc[k]; if (acc < n / 50) plo = k; if (acc < n - n / 50) phi = k; }
      if (phi - plo < 8) phi = plo + 8;
      hist_lo = plo - 2048; hist_hi = phi - 2048; }
    { /* field order: field 1 lies between field-0 lines j and j+1 (order 0) or j-1 and j (order 1) */
      double c0 = 0, c1 = 0;
      for (int j = 1; j < H - 1; j++) for (int c = W / 6; c < W; c++) {
        int b1 = img16[1][j * W + c], a0_ = img16[0][j * W + c];
        c0 += abs(2 * b1 - a0_ - img16[0][(j + 1) * W + c]); c1 += abs(2 * b1 - a0_ - img16[0][(j - 1) * W + c]);
      }
      int nf = c0 <= c1 ? 0 : 1;
      if (nf != forder && fabs(c0 - c1) > 0.03 * (c0 + c1)) { forder = nf; fprintf(stderr, "field order %d (%.0f vs %.0f)\n", nf, c0, c1); }
    }
    track_ms = (double)(cntvct() - a0) / TICK * 1e3;
    fprintf(stderr, "track: line %.4f Hz, rate err %+.3f Hz, phase err %+.3f line%s\n", fl_hz, last_df, last_e, ov != vs ? ", vsync moved" : "");
  }
  return 0;
}

int main(int c, char **v) {
  int scan_only = c >= 2 && !strcmp(v[1], "scan");
  /* avlive tsweep VTX FROM TO STEP [MS] : line-tone measurement per LO offset (research tool, no frame changes) */
  if (c >= 6 && !strcmp(v[1], "tsweep")) {
    int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
    bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) return 1;
    uint32_t sd8 = bb[0xd8 / 4]; double vtx = atof(v[2]), a = atof(v[3]), b = atof(v[4]), st = atof(v[5]); int ms = c > 6 ? atoi(v[6]) : 100;
    for (double o = a; o <= b + 1e-9; o += st) {
      collect(vtx + o, ms); int pal; double sc = tone_score(&pal), am = tt_n >= 200 ? 0 : 0;
      double bn = 0, bp = 0; if (tt_n >= 200) for (double d = -1.5; d <= 1.5; d += 0.5) { double x = tfold(15734.26 + d), y = tfold(15625.0 + d); if (x > bn) bn = x; if (y > bp) bp = y; }
      am = bn > bp ? bn : bp;
      double r2 = 0; if (tt_n >= 200 && am > 0) { double m2 = 0; for (double d = -3; d <= 3; d += 1) { double x = tfold(31468.5 + d); if (x > m2) m2 = x; } r2 = m2 / am; }
      printf("off %+6.1f  events/ms %6.1f  tone score %7.1f  tone power %7.2f  2x/1x %.2f  %s\n", o, tt_n / (double)ms, sc, am, r2, pal ? "PAL" : "NTSC"); fflush(stdout);
    }
    bb[0xd8 / 4] = sd8; return 0;
  }
  if (c < 4 && !scan_only) {
    fprintf(stderr, "usage: avlive TUNE SIGN SECONDS [DRAW [ALPHA [PERSIST [FRAME [THR [SHARP]]]]]]\n"
                    "       TUNE = 0x... LO word | channel (R8, A1, ...) | VTX MHz (5917) | auto (scan first)\n"
                    "       avlive scan    (print every table channel's level and the strongest)\n"); return 2; }
  const char *tune = v[1]; int tune_auto = !strcmp(tune, "auto"), tune_mhz = 0;
  if (!scan_only && !tune_auto) {
    if ((tune_mhz = chan_mhz(tune))) snprintf(chname, sizeof chname, "%s", tune), chname[0] &= ~0x20;
    else if (strtol(tune, 0, 10) >= 4900 && strtol(tune, 0, 10) <= 6200 && strncmp(tune, "0x", 2)) tune_mhz = (int)strtol(tune, 0, 10);
    else pin = strtoul(tune, 0, 0);
  }
  sgn = scan_only ? -1 : atof(v[2]); double secs = scan_only ? 0 : atof(v[3]); int dodraw = c > 4 ? atoi(v[4]) : 1;
  if (scan_only) dodraw = 0;
  if (c > 5) inv_alpha = (int)(256 / atof(v[5]));
  if (c > 6) persist = (int)(256 * atof(v[6]));
  if (c > 7) frame_mod = atoi(v[7]);
  if (c > 8) thr = atoi(v[8]);
  if (c > 9) sharp = (int)(256 * atof(v[9]));
  if (getenv("AVLIVE_NOCLAMP")) clamp_on = 0;
  denoise = getenv("AVLIVE_NODENOISE") == 0;   /* on by default: 3-field blend + 5-tap, no smear */
  if (getenv("AVLIVE_NOFILL")) fill_on = 0;
  if (getenv("AVLIVE_VRAD")) vrad = atoi(getenv("AVLIVE_VRAD"));
  if (getenv("AVLIVE_MTHR")) mthr = atoi(getenv("AVLIVE_MTHR"));
  if (mthr < 8) mthr = 8;
  if (vrad > 15) vrad = 15;
  ab_mode = getenv("AVLIVE_AB") != 0;   /* alternate old/new processing every 15 streamed frames (tag AVF0/AVF1) */
  stream_on = getenv("AVLIVE_STREAM") != 0;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("mem"); return 1; }
  bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) return 1;
  if (dodraw) {
    fbfd = open("/dev/fb0", O_RDWR); struct fb_fix_screeninfo f; struct fb_var_screeninfo vi;
    if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &f) || ioctl(fbfd, FBIOGET_VSCREENINFO, &vi)) { perror("fb"); return 1; }
    fb_stride = f.line_length / 4;
    fb = mmap(0, f.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0); if (fb == MAP_FAILED) { perror("fbmap"); return 1; }
  }
  /* a just-restarted baseband must finish starting before its frame registers are touched (writing them about
   * 2 s after rtcmd start_bb hung the SoC twice): wait until the gain loop has been live for three 100 ms windows
   * in a row, at most 8 s */
  { int live = 0; uint64_t tlim = cntvct() + (uint64_t)(8 * TICK);
    while (live < 3 && cntvct() < tlim && !stop) {
      uint32_t last = bb[0x408 / 4], ch = 0; uint64_t te = cntvct() + (uint64_t)(0.1 * TICK);
      while (cntvct() < te) { uint32_t x = bb[0x408 / 4]; if (x != last) { ch++; last = x; } usleep(50); }
      live = ch > 50 ? live + 1 : 0;
    }
    if (live < 3) fprintf(stderr, "warning: the radio's gain loop is not running steadily; continuing\n"); }
  tlog("start\n");
  saved_d8 = bb[0xd8 / 4]; saved_a0 = bb[0xa0 / 4]; saved_a4 = bb[0xa4 / 4];
  if (frame_mod) {
    /* the goggles' own super frame: broadcast SEND 1137 us + RECV slot 5525 us. Shorten the broadcast to 81 us
     * (0x0a0 bits 0-15, x0.16 us) and stretch the receive slot to 20.97 ms (0x0a4 bits 16-31, x0.32 us):
     * receive 99 % of the time, ~40x less transmit time. Durations only: changing an entry's type/direction
     * (0x040..) halts the frame engine (recover with rtcmd stop_bb; rtcmd start_bb). Restored on exit. */
    /* tested on a clean boot: SLOT 0x8000 (10.5 ms) works; 0xf000 (19.7 ms) freezes the frame engine (power-cycle).
     * BR 0x0200 (81 us) works alone and with it: RX gain loop live 88 % vs 69 %, ~20x less TX time. */
    { const char *e0 = getenv("AVLIVE_A0LO"), *e4 = getenv("AVLIVE_A4HI");   /* override: broadcast slot (low16 of 0x0a0), receive slot (high16 of 0x0a4); "keep" = stock */
      uint32_t lo = 0x0200, hi = 0x8000;
      if (e0) lo = strcmp(e0, "keep") ? (uint32_t)strtoul(e0, 0, 0) : (saved_a0 & 0xffffu);
      if (e4) hi = strcmp(e4, "keep") ? (uint32_t)strtoul(e4, 0, 0) : (saved_a4 >> 16);
      bb[0xa0 / 4] = (saved_a0 & 0xffff0000u) | (lo & 0xffffu);
      bb[0xa4 / 4] = (saved_a4 & 0x0000ffffu) | (hi << 16); }
    fprintf(stderr, "frame: 0a0 %08x -> %08x, 0a4 %08x -> %08x\n", saved_a0, bb[0xa0 / 4], saved_a4, bb[0xa4 / 4]);
  }
  signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig); signal(SIGPIPE, SIG_IGN);
  /* tuning by channel/frequency: scan (auto) and calibrate the filter edge with the frame changes applied */
  if (scan_only || tune_auto) {
    int f = scan_bands(scan_only);
    if (scan_only) { bb[0xd8 / 4] = saved_d8; if (frame_mod) { bb[0xa0 / 4] = saved_a0; bb[0xa4 / 4] = saved_a4; } if (f) printf("%d\n", f); return f ? 0 : 1; }
    if (!f) { bb[0xd8 / 4] = saved_d8; if (frame_mod) { bb[0xa0 / 4] = saved_a0; bb[0xa4 / 4] = saved_a4; }
      fprintf(stderr, "auto: no VTX found on any table channel\n"); return 5; }
    tune_mhz = f;
  }
  if (tune_mhz) {
    vtx_mhz = tune_mhz; if (!chname[0]) chan_name(vtx_mhz, chname);
    double lo = getenv("AVLIVE_NOCAL") ? vtx_mhz + (sgn < 0 ? 11.0 : -10.0) : calibrate(vtx_mhz, sgn);
    pin = lo_word(lo);
  }
  tlog("tuned %08x\n", pin);
  fprintf(stderr, "tuned: %s%sLO %.2f MHz (word 0x%08x), sign %+.0f\n", chname, chname[0] ? " " : "", lo_mhz(pin), pin, sgn);
  if (stop) { bb[0xd8 / 4] = saved_d8; if (frame_mod) { bb[0xa0 / 4] = saved_a0; bb[0xa4 / 4] = saved_a4; } return 0; }
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(1, &cs); sched_setaffinity(0, sizeof cs, &cs);
  pthread_t th; pthread_create(&th, 0, capture, 0);

  /* CNTVCT has a per-core offset: all timing uses the capture thread's (core 2) stamps; t0 = its first event */
  /* no gain changes (no signal, or a stalled radio): keep honouring SIGTERM, and give up after 10 s,
   * restoring the registers either way (a plugin stop must never escalate to SIGKILL) */
  for (int i = 0; ev_w < 2; i++) {
    if (stop || i > 10000) {
      stop = 1; pthread_join(th, 0); bb[0xd8 / 4] = saved_d8;
      if (frame_mod) { bb[0xa0 / 4] = saved_a0; bb[0xa4 / 4] = saved_a4; }
      fprintf(stderr, "%s: no gain changes from the radio (no signal or stalled radio); registers restored\n", stop && i <= 10000 ? "stopped" : "gave up");
      return 3;
    }
    usleep(1000);
  }
  t0 = ev_t[0]; uint64_t tend;
  usleep(500000);
  uint32_t w = ev_w; uint32_t a = w > MAXA ? w - MAXA : 0;
  acquire_full(a, w);
  for (int k = 0; k < 4; k++) {                          /* converge the rate before the first picture */
    usleep(400000); uint32_t b2 = ev_w, a2 = b2 > MAXA ? b2 - MAXA : 0; track_pass(a2, b2);
    fprintf(stderr, "settle %d: line %.4f Hz, rate err %+.3f Hz, phase err %+.3f\n", k, fl_hz, last_df, last_e);
  }
  settling = 0;
  tlog("acquired %u events\n", w);
  fprintf(stderr, "acquired: line %.3f Hz, h0 %.3f, vsync row %d, %u events in 0.5 s\n", fl_hz, h0, vs, w);
  tend = cntvct() + (uint64_t)(secs * TICK); w = ev_w; uint64_t t0x = cntvct();

  knee_init(); draw_init(); hist_lo = sgn > 0 ? 0 : -1008; hist_hi = sgn > 0 ? 1008 : 0;
  P[1] = (struct prm){ t0, fl_hz / TICK, h0, vs, 1 }; __sync_synchronize(); pcur = 1;
  uint64_t tstat = cntvct(); int nframes = 0, nf_stat = 0; double dmax = 0;
  pthread_t tt; pthread_create(&tt, 0, tracker, 0);
  pthread_t wt; if (stream_on) pthread_create(&wt, 0, writer, 0);
  while (!stop && cntvct() < tend) {
    uint64_t d0 = cntvct();
    if (dodraw) draw(hist_lo, hist_hi); else usleep(16000);
    double dd = (double)(cntvct() - d0) / TICK; if (dd > dmax) dmax = dd;
    nframes++; nf_stat++;
    if (cntvct() - tstat > (uint64_t)(2 * TICK)) {
      double el = (double)(cntvct() - tstat) / TICK;
      tlog("stat %u events\n", ev_w);
      fprintf(stderr, "screen %.0f fps, worst draw %.1f ms, track %.0f ms, %.0f k cell writes/s\n", nf_stat / el, dmax * 1e3, track_ms, cellw / 1e3 / ((double)(cntvct() - t0x) / TICK));
      nf_stat = 0; dmax = 0; tstat = cntvct();
    }
  }
  stop = 1; pthread_join(tt, 0);   /* the stream writer may be blocked on a dead pipe: never wait for it */
  stop = 1; pthread_join(th, 0);
  bb[0xd8 / 4] = saved_d8;
  if (frame_mod) { bb[0xa0 / 4] = saved_a0; bb[0xa4 / 4] = saved_a4; }
  tlog("done\n");
  fprintf(stderr, "done: %d screen updates, %u events\n", nframes, ev_w);
  /* AVLIVE_DUMP=FILE: the last RING events for offline replay. Header "AVEV", u32 count, f64 line Hz, u64 t0,
   * f64 h0, i32 vsync row, f64 sign; then count x (u64 tick, u8 value). */
  const char *dp = getenv("AVLIVE_DUMP");
  if (dp) {
    FILE *f = fopen(dp, "wb");
    if (f) {
      uint32_t nw = ev_w, n = nw < RING ? nw : RING, a0 = nw - n; double h = h0, fl = fl_hz, sg = sgn; int vv = vs; uint64_t tt = t0;
      fwrite("AVEV", 1, 4, f); fwrite(&n, 4, 1, f); fwrite(&fl, 8, 1, f); fwrite(&tt, 8, 1, f); fwrite(&h, 8, 1, f); fwrite(&vv, 4, 1, f); fwrite(&sg, 8, 1, f);
      for (uint32_t i = 0; i < n; i++) { uint32_t k = (a0 + i) & (RING - 1); fwrite(&ev_t[k], 8, 1, f); fwrite(&ev_x[k], 1, 1, f); }
      fclose(f); fprintf(stderr, "dumped %u events to %s\n", n, dp);
    }
  }
  return 0;
}
