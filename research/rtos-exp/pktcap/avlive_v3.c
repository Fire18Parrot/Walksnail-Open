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
#define OUT_W 640
#define OUT_H 480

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
static volatile int16_t img16[H * W];  /* corrected gain sum x4 per cell, written by the capture thread */
static volatile uint32_t cellw;        /* cell writes (stats) */
static int inv_alpha = 465;            /* 256 / loop correction factor (0.55) */
static int persist = 256;              /* 256 = each new value replaces the cell; less blends with older fields */

static inline void put(const struct prm *p, double L, int v) {
  double fL = floor(L);
  long r = ((long)fL - p->vs - 10) % 525; if (r < 0) r += 525;
  int row = r < 262 ? (int)r : (int)r - 262;           /* field 2 starts half a line later: floor -> 262 */
  if (row >= H) return;
  int col = (int)((L - fL) * W); if (col >= W) col = W - 1;
  volatile int16_t *c = &img16[row * W + col];
  *c = persist >= 256 ? v : *c + (((v - *c) * persist) >> 8);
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
      uint32_t a = bb[0x408 / 4], b = bb[0x40c / 4];
      uint64_t t = cntvct();
      uint32_t x = (a >> 24 & 0x3f) + (b >> 24 & 0x3f) + (b >> 8 & 0x3f);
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
static double fold_var(int a, int b, double f, double *prof) {
  double s[NB] = { 0 }, n[NB] = { 0 };
  for (int i = a; i < b; i++) {
    double ph = fs_t[i] * f; ph -= floor(ph);
    int k = (int)(ph * NB); if (k >= NB) k = NB - 1; s[k] += fs_d[i] * fs_v[i]; n[k] += fs_d[i];
  }
  double m = 0, v = 0, c = 0;
  for (int k = 0; k < NB; k++) if (n[k] > 0) { double p = s[k] / n[k]; if (prof) prof[k] = p; m += p; v += p * p; c++; }
  if (!c) return 0;
  m /= c; return v / c - m * m;
}

static int cmpd(const void *a, const void *b) { double x = *(double *)a, y = *(double *)b; return x < y ? -1 : x > y; }

static void acquire(uint32_t a, uint32_t b, int full) {
  double best = fl_hz, bv = -1, prof[NB];
  prep(a, b);
  if (full) {                                              /* coarse over the whole window (frequency resolution
                                                            * needs time span, not event count) */
    for (double f = 15729; f < 15740; f += 0.1) { double v = fold_var(0, fs_n, f, 0); if (v > bv) { bv = v; best = f; } }
    double c = best; bv = -1;
    for (double f = c - 0.1; f < c + 0.1; f += 0.005) { double v = fold_var(0, fs_n, f, 0); if (v > bv) { bv = v; best = f; } }
    fl_hz = best;
  } else {                                                 /* tracking: refine the rate around the current one */
    double c = fl_hz; bv = -1;
    for (double f = c - 0.03; f <= c + 0.0301; f += 0.005) { double v = fold_var(0, fs_n, f, 0); if (v > bv) { bv = v; best = f; } }
    fl_hz = 0.7 * c + 0.3 * best;
  }
  /* horizontal phase: the blanking interval is the stretch of the line that is the same on every row
   * (sync + porches do not depend on the picture): lowest variance across rows over a 16/96 window */
  h0 = 0; fold_var(0, fs_n, fl_hz, prof);
  static double gs[525][NB], gn[525][NB];
  memset(gs, 0, sizeof gs); memset(gn, 0, sizeof gn);
  for (int i = 0; i < fs_n; i++) {
    double L = fs_t[i] * fl_hz; double fL = floor(L); int k = (int)((L - fL) * NB); if (k >= NB) k = NB - 1;
    int r = (int)(fL - 525.0 * floor(fL / 525.0)); if (r < 0 || r > 524) continue;
    gs[r][k] += fs_d[i] * fs_v[i]; gn[r][k] += fs_d[i];
  }
  double var[NB];
  for (int k = 0; k < NB; k++) {
    double m = 0, q = 0; int c = 0;
    for (int r = 0; r < 525; r++) if (gn[r][k] > 0) { double p = gs[r][k] / gn[r][k]; m += p; q += p * p; c++; }
    var[k] = c > 1 ? q / c - (m / c) * (m / c) : 1e9;
  }
  int kb = 0; double bvv = 1e30;
  for (int k = 0; k < NB; k++) { double sv = 0; for (int j = 0; j < 16; j++) sv += var[(k + j) % NB]; if (sv < bvv) { bvv = sv; kb = k; } }
  h0 = (double)kb / NB;                                    /* blanking now spans phase [0, 1/6) */
  double med[NB]; memcpy(med, prof, sizeof med); qsort(med, NB, sizeof med[0], cmpd);
  int ks = (kb + 8) % NB;                                  /* a bin inside the blanking, for the sync polarity below */
  /* vertical sync: row means over the window, high-passed; sharpest pair of rows 262 apart */
  double rs[525] = { 0 }, rn[525] = { 0 };
  for (int i = 0; i < fs_n; i++) {
    double L = floor(fs_t[i] * fl_hz - h0); int r = (int)(L - 525.0 * floor(L / 525.0));
    if (r < 0 || r > 524) continue;
    rs[r] += fs_d[i] * fs_v[i]; rn[r] += fs_d[i];
  }
  double rm[525], hp[525];
  for (int r = 0; r < 525; r++) rm[r] = rn[r] > 0 ? rs[r] / rn[r] : 0;
  for (int r = 0; r < 525; r++) { double s = 0; for (int k = -6; k <= 6; k++) s += rm[(r + k + 525) % 525]; hp[r] = rm[r] - s / 13; }
  /* the sync row is a sharp feature of the same sign as the line-blanking deviation */
  double sg = prof[ks] - med[NB / 2] > 0 ? 1 : -1, bs = -1e30; int bv2 = vs;
  for (int r = 0; r < 263; r++) { double v = sg * (hp[r] + hp[(r + 262) % 525]); if (v > bs) { bs = v; bv2 = r; } }
  if (full) vs = bv2;
  else { int d = bv2 - vs; if (d > 131) d -= 263; if (d < -131) d += 263; if (abs(d) <= 4) vs = bv2; }
}

static uint32_t *fb; static int fb_stride; static int fbfd;

static int xi[OUT_W], xf[OUT_W];
static void draw_init(void) {
  const int c0 = W / 6;                                  /* skip the horizontal blanking columns */
  for (int x = 0; x < OUT_W; x++) { double fx = c0 + (double)x * (W - c0 - 1) / OUT_W; xi[x] = (int)fx; xf[x] = (int)((fx - xi[x]) * 256); }
}
static void draw(double lo, double hi) {
  struct fb_var_screeninfo v; if (ioctl(fbfd, FBIOGET_VSCREENINFO, &v)) return;
  uint32_t *base = fb + (size_t)v.yoffset * fb_stride;
  int x0 = (1280 - OUT_W) / 2, y0 = (720 - OUT_H) / 2;
  int sc = (int)(255.0 * 65536 / (hi - lo > 1e-6 ? hi - lo : 1)), ilo = (int)lo, s = sgn > 0 ? 1 : -1;
  for (int r = 0; r < H; r++) {
    int g[W];
    for (int c = 0; c < W; c++) { int q = (int)(((int64_t)(s * img16[r * W + c] - ilo) * sc) >> 16); g[c] = q < 0 ? 0 : q > 255 ? 255 : q; }
    uint32_t *o = base + (size_t)(y0 + r * OUT_H / H) * fb_stride + x0;
    for (int x = 0; x < OUT_W; x++) {
      uint32_t q = (uint32_t)((g[xi[x]] * (256 - xf[x]) + g[xi[x] + 1] * xf[x]) >> 8);
      o[x] = 0xff000000u | q << 16 | q << 8 | q;
    }
    for (int d = 1; d < OUT_H / H; d++) memcpy(o + (size_t)d * fb_stride, o, OUT_W * 4);
  }
}

/* tracker thread (CPU 0): re-tracks phase, vsync and levels on the last ~80k events every 0.25 s */
static volatile double hist_lo, hist_hi, track_ms;
static void *tracker(void *arg) {
  (void)arg;
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(0, &cs); sched_setaffinity(0, sizeof cs, &cs);
  while (!stop) {
    usleep(750000);                                      /* ~0.5 s of work per pass on the UI core: keep it sparse */
    uint32_t b = ev_w, a2 = b > MAXA ? b - MAXA : 0; double oh = h0; int ov = vs;
    uint64_t a0 = cntvct();
    acquire(a2, b, 0);
    int np = pcur ^ 1; P[np] = (struct prm){ t0, fl_hz / TICK, h0, vs, 1 }; __sync_synchronize(); pcur = np;
    { static int hc[4096]; memset(hc, 0, sizeof hc); int n = 0, sg_ = sgn > 0 ? 1 : -1;
      for (int r = 0; r < H; r++) for (int c = W / 6; c < W; c++) { int q = sg_ * img16[r * W + c] + 2048; if (q < 0) q = 0; if (q > 4095) q = 4095; hc[q]++; n++; }
      int acc = 0, plo = 0, phi = 4095;
      for (int k = 0; k < 4096; k++) { acc += hc[k]; if (acc < n / 50) plo = k; if (acc < n - n / 50) phi = k; }
      if (phi - plo < 8) phi = plo + 8;
      hist_lo = plo - 2048; hist_hi = phi - 2048; }
    track_ms = (double)(cntvct() - a0) / TICK * 1e3;
    if (ov != vs) fprintf(stderr, "track: line %.3f Hz, h0 %.3f -> %.3f, vsync %d -> %d\n", fl_hz, oh, h0, ov, vs);
  }
  return 0;
}

int main(int c, char **v) {
  if (c < 4) { fprintf(stderr, "usage: avlive PIN SIGN SECONDS [DRAW [ALPHA [PERSIST [FRAME]]]]\n"); return 2; }
  pin = strtoul(v[1], 0, 0); sgn = atof(v[2]); double secs = atof(v[3]); int dodraw = c > 4 ? atoi(v[4]) : 1;
  if (c > 5) inv_alpha = (int)(256 / atof(v[5]));
  if (c > 6) persist = (int)(256 * atof(v[6]));
  if (c > 7) frame_mod = atoi(v[7]);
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
  signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig);
  cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(1, &cs); sched_setaffinity(0, sizeof cs, &cs);
  pthread_t th; pthread_create(&th, 0, capture, 0);

  /* CNTVCT has a per-core offset: all timing uses the capture thread's (core 2) stamps; t0 = its first event */
  while (ev_w < 2) usleep(1000);
  t0 = ev_t[0]; uint64_t tend;
  usleep(500000);
  uint32_t w = ev_w; uint32_t a = w > MAXA ? w - MAXA : 0;
  acquire(a, w, 1);
  fprintf(stderr, "acquired: line %.3f Hz, h0 %.3f, vsync row %d, %u events in 0.5 s\n", fl_hz, h0, vs, w);
  tend = cntvct() + (uint64_t)(secs * TICK); w = ev_w; uint64_t t0x = cntvct();

  draw_init(); hist_lo = sgn > 0 ? 0 : -760; hist_hi = sgn > 0 ? 760 : 0;
  P[1] = (struct prm){ t0, fl_hz / TICK, h0, vs, 1 }; __sync_synchronize(); pcur = 1;
  uint64_t tstat = cntvct(); int nframes = 0, nf_stat = 0; double dmax = 0;
  pthread_t tt; pthread_create(&tt, 0, tracker, 0);
  while (!stop && cntvct() < tend) {
    uint64_t d0 = cntvct();
    if (dodraw) draw(hist_lo, hist_hi); else usleep(16000);
    double dd = (double)(cntvct() - d0) / TICK; if (dd > dmax) dmax = dd;
    nframes++; nf_stat++;
    if (cntvct() - tstat > (uint64_t)(2 * TICK)) {
      double el = (double)(cntvct() - tstat) / TICK;
      fprintf(stderr, "screen %.0f fps, worst draw %.1f ms, track %.0f ms, %.0f k cell writes/s\n", nf_stat / el, dmax * 1e3, track_ms, cellw / 1e3 / ((double)(cntvct() - t0x) / TICK));
      nf_stat = 0; dmax = 0; tstat = cntvct();
    }
  }
  stop = 1; pthread_join(tt, 0);
  stop = 1; pthread_join(th, 0);
  bb[0xd8 / 4] = saved_d8;
  if (frame_mod) { bb[0xa0 / 4] = saved_a0; bb[0xa4 / 4] = saved_a4; }
  fprintf(stderr, "done: %d screen updates, %u events\n", nframes, ev_w);
  return 0;
}
