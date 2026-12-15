/* avlive: live analog (NTSC) video from the goggles' own radio by slope detection, drawn on /dev/fb0.
 *
 *   avlive PIN SIGN SECONDS [DRAW]
 *     PIN   PLL word for the receive LO slot 0x0d8 (tools/lo_word.py encode MHz; VTX +10 MHz -> SIGN -1,
 *           VTX -12 MHz -> SIGN +1)
 *     SIGN  +1 / -1: polarity of the filter slope
 *     DRAW  0: no drawing (stats only); default 1
 *
 * Capture thread (CPU 2): pins 0x0d8 and reads the AGC gain words 0x408 / 0x40c; every change of the
 * three chain fields' sum becomes an event (CNTVCT tick, value). The receiver only updates while a firmware
 * receive step runs (~70 % of the time); an event value is used for at most HOLD_US after it.
 * Render thread: acquires line rate, horizontal phase and vertical sync from 0.5 s of events, re-tracks
 * them every 0.5 s, fills a W x H field from each field's own events (cells a field misses keep the last
 * value) and draws it 640x480 in the middle of the screen. Restores 0x0d8 on exit. Read-only otherwise.  */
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
#define W 48
#define H 240
#define RING (1u << 21)
#define OUT_W 960
#define OUT_H 720

#include "stack.h"

/* AVLIVE_STACK=1: motion-compensated keyframe stacking (stack.h) drawn at 192 columns instead of the 48-cell picture.
 * The capture thread hands every gain update (field, row, line position, value) to the render thread via sring. */
static int stack_on, stack_filt = 1;
struct srec { int32_t g; int16_t row; uint16_t x16; float u; };
#define SRING (1u << 15)
static struct srec sring[SRING];
static volatile uint32_t s_w; static uint32_t s_r;

static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }

static volatile uint32_t *bb;
static uint32_t pin, saved_d8, saved_a0, saved_a4;
static int frame_mod = 1;
static volatile int stop;
static uint64_t ev_t[RING];
static uint8_t ev_x[RING];
static volatile uint32_t ev_w;     /* events written (monotonic) */

static void on_sig(int s) { (void)s; stop = 1; }

/* timing published by the render thread for the capture thread (double-buffered) */
struct prm { uint64_t t0; double k, h0; int vs, on; };
static struct prm P[2];
static volatile int pcur;
static volatile int16_t img16[2][H * W];  /* per field: corrected gain sum x4 per cell (capture thread) */
static volatile int forder;               /* 0: field 0 on even output rows, 1: field 1 on even rows */
static volatile uint32_t cellw;        /* cell writes (stats) */
static volatile uint16_t rowfr[2][H];  /* frame number in which each field row was last written */
static volatile uint16_t curfr;        /* newest frame number seen by the capture thread */
static int clamp_on = 1, fill_on = 1, ab_mode, vrad = 1;
static volatile int ab_tag;
static int inv_alpha = 465;            /* 256 / loop correction factor (0.55) */
static int persist = 96;               /* motion-adaptive blend: a small change moves the cell by persist/256 of it */
static int tnr_on = 1;
static int thr = 40;                   /* a change larger than this (x4 units) is motion: the cell takes it at once */

static inline void put(const struct prm *p, double L, int v) {
  double fL = floor(L);
  long a = (long)fL - p->vs - 10, fr = a >= 0 ? a / 525 : (a - 524) / 525, r = a - fr * 525;
  int fld = r < 262 ? 0 : 1, row = fld ? (int)r - 262 : (int)r;   /* field 2 starts half a line later */
  if (row >= H) return;
  rowfr[fld][row] = (uint16_t)fr; curfr = (uint16_t)fr;
  int col = (int)((L - fL) * W); if (col >= W) col = W - 1;
  volatile int16_t *c = &img16[fld][row * W + col];
  int d = v - *c;
  if (tnr_on) {
    /* noise-adaptive blend: the gain loop dithers a step or two on every update (about 7 % of the picture
     * range), so a small change is mostly noise and is averaged over ~8 frames; the weight rises with the
     * square of the change and reaches 1 at thr, so real motion still comes through at once */
    int ad = d < 0 ? -d : d;
    int w = ad >= thr ? 256 : 24 + (ad * ad * 232) / (thr * thr);
    *c = *c + ((d * w) >> 8);
  } else
    *c = (persist >= 256 || d > thr || d < -thr) ? v : *c + ((d * persist) >> 8);
}

static void *capture(void *arg) {
  (void)arg;
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
  uint32_t last = 0xffff, w = 0, cw = 0; uint64_t lastchg = 0, pend_t = 0; int pend = 0;
  int prevg = -1, prevu = 0; uint64_t prev_t = 0; double prevL = 0;
  const uint64_t hold = (uint64_t)(HOLD_US * 1e-6 * TICK), grp = (uint64_t)(1.5e-6 * TICK);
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
          if (stack_on) {
            double fL = floor(L); long a_ = (long)fL - p->vs - 10, fr_ = a_ >= 0 ? a_ / 525 : (a_ - 524) / 525, r_ = a_ - fr_ * 525;
            int fld_ = r_ < 262 ? 0 : 1, row_ = fld_ ? (int)r_ - 262 : (int)r_;
            if (row_ < H) { struct srec *q = &sring[s_w & (SRING - 1)]; q->g = (int32_t)(fr_ * 2 + fld_); q->row = (int16_t)row_; q->x16 = (uint16_t)((L - fL) * 65535.0); q->u = (float)u; __sync_synchronize(); s_w++; }
          }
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
static int vs;                     /* first active line of a field = vs + 10 (mod 525) */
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
  static double gs[525][NB], gn[525][NB];
  memset(gs, 0, sizeof gs); memset(gn, 0, sizeof gn);
  for (int i = i0; i < i1; i++) {
    double L = fs_t[i] * fl_hz - h0; double fL = floor(L); int k = (int)((L - fL) * NB); if (k >= NB) k = NB - 1;
    int r = (int)(fL - 525.0 * floor(fL / 525.0)); if (r < 0 || r > 524) continue;
    gs[r][k] += fs_d[i] * fs_v[i]; gn[r][k] += fs_d[i];
  }
  double var[NB], mean[NB];
  for (int k = 0; k < NB; k++) {
    double m = 0, q = 0; int c = 0;
    for (int r = 0; r < 525; r++) if (gn[r][k] > 0) { double p = gs[r][k] / gn[r][k]; m += p; q += p * p; c++; }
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
  double rs[525] = { 0 }, rn[525] = { 0 };
  for (int i = 0; i < fs_n; i++) {
    double L = floor(fs_t[i] * fl_hz - h0); int r = (int)(L - 525.0 * floor(L / 525.0));
    if (r < 0 || r > 524) continue;
    rs[r] += fs_d[i] * fs_v[i]; rn[r] += fs_d[i];
  }
  double rm[525], hp[525];
  for (int r = 0; r < 525; r++) rm[r] = rn[r] > 0 ? rs[r] / rn[r] : 0;
  for (int r = 0; r < 525; r++) { double s = 0; for (int k = -6; k <= 6; k++) s += rm[(r + k + 525) % 525]; hp[r] = rm[r] - s / 13; }
  double bs = -1e30; int best = 0;
  for (int r = 0; r < 263; r++) { double v = sg * (hp[r] + hp[(r + 262) % 525]); if (v > bs) { bs = v; best = r; } }
  return best;
}

/* move the model's anchor to tick tn without changing L(t); keep L small (mod 525 keeps rows and phase) */
static void reanchor(uint64_t tn) {
  double L = (double)(int64_t)(tn - t0) / TICK * fl_hz - h0;
  L -= 525.0 * floor(L / 525.0);
  t0 = tn; h0 = -L;
}

static void acquire_full(uint32_t a, uint32_t b) {
  double best = fl_hz, bv = -1;
  reanchor(ev_t[(b - 1) & (RING - 1)]);
  prep(a, b);
  for (double f = 15729; f < 15740; f += 0.1) { double v = fold_var(0, fs_n, f, 0); if (v > bv) { bv = v; best = f; } }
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
    if (fl_hz < 15725) fl_hz = 15725;
    if (fl_hz > 15745) fl_hz = 15745;
  }
  double e = blank_phase(&sg); last_e = e;
  h0 += KP * e;
  int v2 = find_vsync(sg), d = v2 - vs;
  if (d > 131) d -= 263;
  if (d < -131) d += 263;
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
#define SWMAX (SWF - SWF / 6)
static uint8_t sbuf[2 * H * SWMAX];
static int sw_run = SW;
static volatile int sfull;
static uint64_t slast;
static void *writer(void *arg) {
  (void)arg;
  static uint8_t out[8 + 2 * H * SWMAX];
  while (!stop) {
    if (!sfull) { usleep(2000); continue; }
    memcpy(out, "AVF0", 4); out[3] = (uint8_t)('0' + (ab_mode ? ab_tag : 0)); out[4] = sw_run & 255; out[5] = sw_run >> 8; out[6] = (2 * H) & 255; out[7] = (2 * H) >> 8;
    size_t len = 8 + (size_t)2 * H * sw_run;
    memcpy(out + 8, sbuf, len - 8); __sync_synchronize(); sfull = 0;
    size_t n = 0;
    while (n < len) { ssize_t k = write(1, out + n, len - n); if (k <= 0) { stop = 1; return 0; } n += (size_t)k; }
  }
  return 0;
}
#define H2 (2 * H)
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
  static int g[H2][W];
  /* per-line clamp: the gain index is in dB, so a change of signal strength (fading, antenna angle) shifts a
   * whole line by a constant. Each line's blanking (porches + sync, the same on every line) is measured,
   * smoothed over +-4 lines of its field, and the line is shifted to the picture-wide blanking level. */
  static int boff[2][H]; static uint8_t fresh[2][H];
  uint16_t cf = curfr;
  for (int f = 0; f < 2; f++) {
    int bl[H], med[H], n = 0;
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
  static int m[H2][W];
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
    static int d[H2]; int nd = 0;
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
    static int off[H2];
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
    for (int c = 0; c < W; c++) {
      int l = t[c > 0 ? c - 1 : c], rr = t[c < W - 1 ? c + 1 : c];
      g[r][c] = t[c] + (((2 * t[c] - l - rr) * sharp) >> 9);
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

/* stacked picture: 480 interleaved lines x 160 columns (the 192-column keyframe without the blanking) */
#define SC0 (SWF / 6)
#define SWV (SWF - SC0)
static int sxi[OUT_W], sxf[OUT_W];
static void draw_stack(void) {
  struct fb_var_screeninfo v; if (ioctl(fbfd, FBIOGET_VSCREENINFO, &v)) return;
  static int init; if (!init) { init = 1; for (int x = 0; x < OUT_W; x++) { double fx = (double)x * (SWV - 1) / OUT_W; sxi[x] = (int)fx; sxf[x] = (int)((fx - sxi[x]) * 256); } }
  static float pic[H2][SWV];
  int s = sgn > 0 ? 1 : -1, fo = forder;
  for (int r = 0; r < H2; r++) {
    int f = (r & 1) ^ fo, fr_ = r >> 1;
    for (int c = 0; c < SWV; c++) {
      float q = st_out[f][fr_][c + SC0];
      if (q < -1e29f) q = img16[f][fr_ * W + (c + SC0) * W / SWF];     /* no stacked data yet: the live cell */
      pic[r][c] = s * q;
    }
  }
  static int lvl_n;
  if (lvl_n++ % 3 == 0) {                               /* 2/98 % levels of the picture area, followed half-way */
    static int hc[4096]; memset(hc, 0, sizeof hc); int n = 0;
    for (int r = 8; r < H2 - 28; r += 2) for (int c = 0; c < SWV; c += 2) { int q = (int)pic[r][c] + 2048; q = q < 0 ? 0 : q > 4095 ? 4095 : q; hc[q]++; n++; }
    int acc = 0, plo = 0, phi = 4095;
    for (int k = 0; k < 4096; k++) { acc += hc[k]; if (acc < n / 50) plo = k; if (acc < n - n / 50) phi = k; }
    if (phi - plo < 8) phi = plo + 8;
    double l = plo - 2048, h = phi - 2048, pad = 0.06 * (h - l); l -= pad; h += pad;
    if (lvl_lo < -1e8) { lvl_lo = l; lvl_hi = h; } else { lvl_lo += 0.5 * (l - lvl_lo); lvl_hi += 0.5 * (h - lvl_hi); }
  }
  float lo = (float)lvl_lo, sc = 65280.0f / (float)(lvl_hi - lvl_lo > 1e-6 ? lvl_hi - lvl_lo : 1);
  static int g2[H2][SWV];
  if (stack_filt) {
    /* least-squares restoration filter, fitted on the simulated whoop flight (slope/simsharp.py): the per-sample
     * noise dominates, so the optimum is a denoiser: mean of the line and its two same-field neighbours, then a
     * 25-tap filter along the line (sum 1). Offline: error vs the sharp render 0.80 -> 0.75. */
    static const float hf[25] = { -0.2185f, -0.1294f, -0.0613f, 0.0031f, 0.0375f, 0.0511f, 0.0639f, 0.0847f, 0.0975f, 0.1023f, 0.1007f, 0.0927f, 0.0774f, 0.0850f, 0.0972f, 0.1104f, 0.1238f, 0.1310f, 0.1301f, 0.1159f, 0.0927f, 0.0523f, -0.0050f, -0.0762f, -0.1589f };
    static float vb[SWV];
    for (int r = 0; r < H2; r++) {
      int ra = r - 2 >= 0 ? r - 2 : r, rb = r + 2 < H2 ? r + 2 : r;
      for (int c = 0; c < SWV; c++) vb[c] = (pic[ra][c] + pic[r][c] + pic[rb][c]) * (1.0f / 3);
      for (int c = 0; c < SWV; c++) {
        float q = 0;
        for (int k = 0; k < 25; k++) { int cc = c + k - 12; cc = cc < 0 ? 0 : cc >= SWV ? SWV - 1 : cc; q += hf[k] * vb[cc]; }
        g2[r][c] = (int)((q - lo) * sc);
      }
    }
  } else
    for (int r = 0; r < H2; r++) for (int c = 0; c < SWV; c++) g2[r][c] = (int)((pic[r][c] - lo) * sc);
  if (stream_on && !sfull && cntvct() - slast > (uint64_t)(TICK / 30)) {
    sw_run = SWV;
    for (int r = 0; r < H2; r++) for (int c = 0; c < SWV; c++) { int q = g2[r][c]; q = knee[((q < -32768 ? -32768 : q > 98303 ? 98303 : q) + 32768) >> 6] >> 8; sbuf[r * SWV + c] = q < 0 ? 0 : q > 255 ? 255 : (uint8_t)q; }
    __sync_synchronize(); sfull = 1; slast = cntvct();
  }
  uint32_t *base = fb + (size_t)v.yoffset * fb_stride;
  int x0 = (1280 - OUT_W) / 2, y0 = (720 - OUT_H) / 2;
  for (int y = 0; y < OUT_H; y++) {
    int sy = y * (H2 - 1) * 256 / (OUT_H - 1), r0 = sy >> 8, fy = sy & 255, r1 = r0 + 1 < H2 ? r0 + 1 : r0;
    int row[SWV + 1];
    for (int c = 0; c < SWV; c++) { int q = (g2[r0][c] * (256 - fy) + g2[r1][c] * fy) >> 8; row[c] = knee[((q < -32768 ? -32768 : q > 98303 ? 98303 : q) + 32768) >> 6]; }
    row[SWV] = row[SWV - 1];
    static uint32_t line[OUT_W] __attribute__((aligned(16)));
    for (int x = 0; x < OUT_W; x++) { uint32_t q = (uint32_t)(row[sxi[x]] + (((row[sxi[x] + 1] - row[sxi[x]]) * sxf[x]) >> 8)) >> 8; line[x] = 0xff000000u | q * 0x010101u; }
    memcpy(base + (size_t)(y0 + y) * fb_stride + x0, line, sizeof line);
  }
}

/* drain the capture thread's updates into the stacker; returns fields completed */
static double stack_ms_sum; static int stack_fields;
static int stack_drain(void) {
  int nf = 0; uint32_t w = s_w; __sync_synchronize();
  if (w - s_r > SRING) s_r = w - SRING;                 /* fell behind: drop the oldest */
  uint64_t a = cntvct();
  while (s_r != w) { struct srec *q = &sring[s_r & (SRING - 1)]; nf += st_push(q->g, q->g & 1, q->row, q->x16 / 65535.0f, q->u); s_r++; }
  stack_ms_sum += (double)(cntvct() - a) / TICK * 1e3; stack_fields += nf;
  return nf;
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
  if (c < 4) { fprintf(stderr, "usage: avlive PIN SIGN SECONDS [DRAW [ALPHA [PERSIST [FRAME [THR [SHARP]]]]]]\n"); return 2; }
  pin = strtoul(v[1], 0, 0); sgn = atof(v[2]); double secs = atof(v[3]); int dodraw = c > 4 ? atoi(v[4]) : 1;
  if (c > 5) inv_alpha = (int)(256 / atof(v[5]));
  if (c > 6) persist = (int)(256 * atof(v[6]));
  if (c > 7) frame_mod = atoi(v[7]);
  if (c > 8) thr = atoi(v[8]);
  if (getenv("AVLIVE_NOTNR")) tnr_on = 0;
  if (c > 9) sharp = (int)(256 * atof(v[9]));
  if (getenv("AVLIVE_NOCLAMP")) clamp_on = 0;
  if (getenv("AVLIVE_NOFILL")) fill_on = 0;
  if (getenv("AVLIVE_VRAD")) vrad = atoi(getenv("AVLIVE_VRAD"));
  if (vrad > 15) vrad = 15;
  ab_mode = getenv("AVLIVE_AB") != 0;   /* alternate old/new processing every 15 streamed frames (tag AVF0/AVF1) */
  stream_on = getenv("AVLIVE_STREAM") != 0;
  stack_on = getenv("AVLIVE_STACK") != 0;
  if (getenv("AVLIVE_STACK_FILT")) stack_filt = atoi(getenv("AVLIVE_STACK_FILT"));
  if (getenv("AVLIVE_LAM")) st_lam = atof(getenv("AVLIVE_LAM"));
  /* anti-smear limits (stack.h): history cap in fields, local reset threshold (0 = off), lost-tracking ratio (0 = off) */
  if (getenv("AVLIVE_STACK_MAX")) st_cmax = atof(getenv("AVLIVE_STACK_MAX"));
  if (getenv("AVLIVE_STACK_K")) st_k = atof(getenv("AVLIVE_STACK_K"));
  if (getenv("AVLIVE_STACK_LOST")) st_lostr = atof(getenv("AVLIVE_STACK_LOST"));
  /* adaptive per-pixel cap instead of the fixed one (offline: better when hovering, slightly worse when moving) */
  if (getenv("AVLIVE_STACK_ADAPT")) st_adapt = atoi(getenv("AVLIVE_STACK_ADAPT"));
  if (getenv("AVLIVE_STACK_CMIN_CENTER")) st_cc = atof(getenv("AVLIVE_STACK_CMIN_CENTER"));
  if (getenv("AVLIVE_STACK_CMAX_EDGE")) st_ce = atof(getenv("AVLIVE_STACK_CMAX_EDGE"));
  if (stack_on) { st_reset(); if (!getenv("AVLIVE_VRAD")) vrad = 0; }
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("mem"); return 1; }
  bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) return 1;
  if (dodraw) {
    fbfd = open("/dev/fb0", O_RDWR); struct fb_fix_screeninfo f; struct fb_var_screeninfo vi;
    if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &f) || ioctl(fbfd, FBIOGET_VSCREENINFO, &vi)) { perror("fb"); return 1; }
    fb_stride = f.line_length / 4;
    fb = mmap(0, f.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0); if (fb == MAP_FAILED) { perror("fbmap"); return 1; }
  }
  saved_d8 = bb[0xd8 / 4]; saved_a0 = bb[0xa0 / 4]; saved_a4 = bb[0xa4 / 4];
  if (frame_mod) {
    /* the goggles' own super frame: broadcast SEND 1137 us + RECV slot 5525 us. Shorten the broadcast to 81 us
     * (0x0a0 bits 0-15, x0.16 us) and stretch the receive slot to 20.97 ms (0x0a4 bits 16-31, x0.32 us):
     * receive 99 % of the time, ~40x less transmit time. Durations only: changing an entry's type/direction
     * (0x040..) halts the frame engine (recover with rtcmd stop_bb; rtcmd start_bb). Restored on exit. */
    /* tested on a clean boot: SLOT 0x8000 (10.5 ms) works; 0xf000 (19.7 ms) freezes the frame engine (power-cycle).
     * BR 0x0200 (81 us) works alone and with it: RX gain loop live 88 % vs 69 %, ~20x less TX time. */
    bb[0xa0 / 4] = (saved_a0 & 0xffff0000u) | 0x0200;
    bb[0xa4 / 4] = (saved_a4 & 0x0000ffffu) | 0x80000000u;
    fprintf(stderr, "frame: 0a0 %08x -> %08x, 0a4 %08x -> %08x\n", saved_a0, bb[0xa0 / 4], saved_a4, bb[0xa4 / 4]);
  }
  signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig); signal(SIGPIPE, SIG_IGN);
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
  fprintf(stderr, "acquired: line %.3f Hz, h0 %.3f, vsync row %d, %u events in 0.5 s\n", fl_hz, h0, vs, w);
  tend = cntvct() + (uint64_t)(secs * TICK); w = ev_w; uint64_t t0x = cntvct();

  knee_init(); draw_init(); hist_lo = sgn > 0 ? 0 : -1008; hist_hi = sgn > 0 ? 1008 : 0;
  P[1] = (struct prm){ t0, fl_hz / TICK, h0, vs, 1 }; __sync_synchronize(); pcur = 1;
  uint64_t tstat = cntvct(); int nframes = 0, nf_stat = 0; double dmax = 0;
  pthread_t tt; pthread_create(&tt, 0, tracker, 0);
  pthread_t wt; if (stream_on) pthread_create(&wt, 0, writer, 0);
  while (!stop && cntvct() < tend) {
    uint64_t d0 = cntvct();
    if (stack_on) { stack_drain(); if (dodraw) draw_stack(); else usleep(8000); }
    else if (dodraw) draw(hist_lo, hist_hi); else usleep(16000);
    double dd = (double)(cntvct() - d0) / TICK; if (dd > dmax) dmax = dd;
    nframes++; nf_stat++;
    if (cntvct() - tstat > (uint64_t)(2 * TICK)) {
      double el = (double)(cntvct() - tstat) / TICK;
      fprintf(stderr, "screen %.0f fps, worst draw %.1f ms, track %.0f ms, %.0f k cell writes/s\n", nf_stat / el, dmax * 1e3, track_ms, cellw / 1e3 / ((double)(cntvct() - t0x) / TICK));
      if (stack_on) { fprintf(stderr, "stack: %.1f fields/s, %.1f ms per field, motion %+.2f lines %+.2f cols per field, %d block resets, mismatch %.2f%s\n", stack_fields / el, stack_fields ? stack_ms_sum / stack_fields : 0, st_d[0], st_d[1], st_nres, st_ratio, st_lost ? " (lost)" : ""); stack_ms_sum = 0; stack_fields = 0; }
      nf_stat = 0; dmax = 0; tstat = cntvct();
    }
  }
  stop = 1; pthread_join(tt, 0);   /* the stream writer may be blocked on a dead pipe: never wait for it */
  stop = 1; pthread_join(th, 0);
  bb[0xd8 / 4] = saved_d8;
  if (frame_mod) { bb[0xa0 / 4] = saved_a0; bb[0xa4 / 4] = saved_a4; }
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
