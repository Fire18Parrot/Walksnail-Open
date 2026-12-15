/* iqlib.h: analog FM video decoder for raw baseband I/Q samples. Platform independent C99.
 *
 * The AR8030 family (and, by the shared baseband IP, the AR9201) can present the newest
 * complex sample of each receive chain in a tap register: 8-bit I in the low byte, 8-bit Q
 * in the high byte.  This file turns such a stream into a picture: FM discriminator, sync
 * slicer, line/frame timing, NTSC (and PAL luma) decode.
 *
 * Feed one complex sample at a time with iq_feed(); the decoder fills dec->rgb[rows][npx][3]
 * in place and bumps dec->seq once per completed field.  No allocation, no OS.
 *
 * Geometry is expressed in pixels per whole line (npx), so sampling is line locked and does
 * not depend on the input rate: every line is sampled at fixed offsets from its own sync
 * edge.  Chroma is demodulated against a reference whose phase is taken from that line's
 * colour burst, so sample-clock offset does not turn the hue.
 */
#ifndef IQLIB_H
#define IQLIB_H
#include <stdint.h>
#include <string.h>
#include <math.h>

#define IQL_MAXPX   1024
#define IQL_MAXROWS 640
#define IQ_PI 3.14159265358979323846

/* ---- TV constants ---- */
#define IQ_FSC_NTSC  3579545.0
#define IQ_FSC_PAL   4433618.75
#define IQ_LINE_NTSC 15734.264
#define IQ_LINE_PAL  15625.0

typedef struct {
  double fs;          /* input sample rate, Hz */
  int    std;         /* 1 NTSC, 2 PAL, 0 auto */
  int    npx;         /* pixels per whole line */
  int    comb;        /* 1: 1H comb for luma/chroma separation */
  int    colour;      /* 1: decode chroma */
  int    noline;      /* 1: profile only (skip the per-line decode) */
  int    verbose;
} iq_cfg;

typedef struct {
  iq_cfg c;
  double fs;
  uint32_t ring_n;
  float   *ring;
  uint64_t n;
  /* dc + discriminator */
  float   dci, dcq;
  float   last_i, last_q;
  int     have_last;
  /* slice */
  float   sync_min, sync_max, thr;
  int     in_sync;
  double  t_low, t_rise;
  /* line timing */
  double  h;
  double  last_line;
  int     have_line, have_timing;
  int     line_no, field, have_vsync, vs_run;
  int     polarity, flips, accepted, rejected, dbg_broad, dbg_flip;
  double  dur_sum; int dur_n;
  /* per-line scratch */
  float   line[IQL_MAXPX];
  float   yline[IQL_MAXPX];
  float   uline[IQL_MAXPX];
  float   vline[IQL_MAXPX];
  float   prev_line[IQL_MAXPX];
  int     have_prev;
  /* frame buffer */
  uint8_t rgb[IQL_MAXROWS][IQL_MAXPX][3];
  int     fb_rows, fb_px, act0, actn, vfirst, vlines, rows;
  volatile uint32_t seq;
  uint32_t fields, lines;
  double  burst_amp, burst_phase;
  int     have_burst;
  /* sine table for the colour demodulator: sin/cos at 4096 points of a cycle */
  float   *ct, *st;
  int     tab_ok;
  double  dc_alpha;
  /* 4th-order Butterworth low-pass on the demodulated composite (anti-alias before the
   * line-locked pixel grid) */
  float   bq[2][5];
  float   bz[2][2];
  /* sync slicer runs on a 1.2 MHz low-pass: chroma must not look like sync */
  float   sq[2][5];
  float   sz[2][2];
} iq_dec;

/* ---------- helpers ---------- */

/* atan2 approximation, |error| < 2e-3 rad, no table. */
static inline float iq_atan2(float y, float x) {
  float ax = fabsf(x), ay = fabsf(y);
  float a = (ax > ay) ? ay / (ax + 1e-9f) : ax / (ay + 1e-9f);
  float s = a * a;
  float r = a * (0.9998660f + s * (-0.3302995f + s * (0.1801410f + s * (-0.0851330f + s * 0.0208351f))));
  if (ay > ax) r = 1.5707963f - r;
  if (x < 0) r = 3.1415927f - r;
  return (y < 0) ? -r : r;
}
static inline float iq_clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline double iq_line_hz(const iq_dec *d) { return d->c.std == 2 ? IQ_LINE_PAL : IQ_LINE_NTSC; }

static inline float iq_ring_at(const iq_dec *d, double t) {
  double f = floor(t);
  uint32_t i = (uint32_t)((uint64_t)(int64_t)f & (d->ring_n - 1));
  float fr = (float)(t - f);
  uint32_t j = (i + 1) & (d->ring_n - 1);
  return d->ring[i] * (1.0f - fr) + d->ring[j] * fr;
}

/* ---------- setup ---------- */

static inline void iq_use_std(iq_dec *d, int std) {
  iq_cfg *c = &d->c;
  c->std = std;
  if (std == 2) {
    d->rows = 625; d->vfirst = 23; d->vlines = 288;
  } else {
    d->rows = 525; d->vfirst = 21; d->vlines = 240;
  }
  {
    double T = 1.0 / (std == 2 ? IQ_LINE_PAL : IQ_LINE_NTSC);
    double start = (std == 2 ? 10.5e-6 : 9.4e-6);
    double len   = (std == 2 ? 51.95e-6 : 52.6e-6);
    d->act0 = (int)(start / T * c->npx + 0.5);
    d->actn = (int)(len / T * c->npx + 0.5);
    if (d->act0 + d->actn > c->npx) d->actn = c->npx - d->act0;
    if (d->actn < 32) d->actn = c->npx - d->act0;
  }
  d->fb_rows = d->rows; d->fb_px = c->npx;
}

static inline int iq_init(iq_dec *d, const iq_cfg *cfg) {
  memset(d, 0, sizeof *d);
  d->c = *cfg;
  if (d->c.npx < 128 || d->c.npx > IQL_MAXPX) return -1;
  if (d->c.std == 0) d->c.std = 1;
  d->fs = cfg->fs > 1000 ? cfg->fs : 22400000.0;
  d->c.fs = d->fs;
  {
    double want = d->fs / IQ_LINE_NTSC * 4.0 + 64;
    uint32_t n = 64; while (n < want) n <<= 1;
    d->ring_n = n;
  }
  d->ring = 0;                       /* the caller supplies it */
  d->dc_alpha = 1.0 / (d->fs * 0.0015);
  if (d->dc_alpha > 0.02) d->dc_alpha = 0.02;
  d->sync_min = 1e9f; d->sync_max = -1e9f;
  d->h = d->fs / IQ_LINE_NTSC;
  d->polarity = 1;
  d->ct = 0; d->st = 0; d->tab_ok = 0;
  d->field = 1;          /* the first vertical sync starts field 0 */
  d->burst_amp = 0.2;
  /* low-pass: 5 MHz, or 0.22 fs for a slow tap */
  {
    double fc = 5.2e6; if (fc > d->fs * 0.42) fc = d->fs * 0.42;
    double w0 = 2 * IQ_PI * fc / d->fs, cw = cos(w0), sw = sin(w0);
    double qs[2] = { 0.54119610, 1.30656296 };
    for (int k = 0; k < 2; k++) {
      double alpha = sw / (2 * qs[k]);
      double b0 = (1 - cw) / 2, b1 = 1 - cw, b2 = (1 - cw) / 2;
      double a0 = 1 + alpha, a1 = -2 * cw, a2 = 1 - alpha;
      d->bq[k][0] = (float)(b0 / a0); d->bq[k][1] = (float)(b1 / a0); d->bq[k][2] = (float)(b2 / a0);
      d->bq[k][3] = (float)(a1 / a0); d->bq[k][4] = (float)(a2 / a0);
      d->bz[k][0] = d->bz[k][1] = 0;
    }
    fc = 1.2e6; if (fc > d->fs * 0.10) fc = d->fs * 0.10;
    w0 = 2 * IQ_PI * fc / d->fs; cw = cos(w0); sw = sin(w0);
    for (int k = 0; k < 2; k++) {
      double alpha = sw / (2 * qs[k]);
      double b0 = (1 - cw) / 2, b1 = 1 - cw, b2 = (1 - cw) / 2;
      double a0 = 1 + alpha, a1 = -2 * cw, a2 = 1 - alpha;
      d->sq[k][0] = (float)(b0 / a0); d->sq[k][1] = (float)(b1 / a0); d->sq[k][2] = (float)(b2 / a0);
      d->sq[k][3] = (float)(a1 / a0); d->sq[k][4] = (float)(a2 / a0);
      d->sz[k][0] = d->sz[k][1] = 0;
    }
  }
  iq_use_std(d, d->c.std);
  return 0;
}

/* The colour demodulator needs sin/cos of a phase that advances by a fixed step per
 * pixel.  Worth a table: the naive version calls sin+cos once per tap per pixel, 169 M
 * calls a second at NTSC line rate, and that alone made the A7 30x too slow. */
static inline void iq_set_tables(iq_dec *d, float *ct, float *st) {
  d->ct = ct; d->st = st;
  for (int i = 0; i < 4096; i++) { double a = 2 * IQ_PI * i / 4096; ct[i] = (float)cos(a); st[i] = (float)sin(a); }
  d->tab_ok = 1;
}

/* ---------- per-line decode ---------- */

static inline void iq_line_decode(iq_dec *d) {
  const int np = d->c.npx;
  const double T = 1.0 / (d->c.std == 2 ? IQ_LINE_PAL : IQ_LINE_NTSC);
  const double fsc = d->c.std == 2 ? IQ_FSC_PAL : IQ_FSC_NTSC;
  const double dph = 2.0 * IQ_PI * fsc * T / np;
  int k;

  /* --- colour burst: 0.6 .. 1.6 us after the 4.7 us sync, blanking level removed --- */
  int b0 = (int)(0.078 * np), b1 = (int)(0.118 * np);   /* the burst, as seen from the detected sync edge */
  if (b1 > np) b1 = np;
  if (b1 > b0 + 2) {
    float m = 0; int nb = 0;
    for (k = b0; k < b1; k++) { m += d->line[k]; nb++; }
    m /= nb;
    double bs = 0, bc = 0;
    for (k = b0; k < b1; k++) {
      double ph = 2.0 * IQ_PI * fsc * (k * T / np);
      bs += (d->line[k] - m) * sin(ph);
      bc += (d->line[k] - m) * cos(ph);
    }
    double amp = 2.0 * sqrt(bs * bs + bc * bc) / nb;
    /* NTSC's subcarrier advances 227.5 cycles per line, so the burst phase flips by half a
     * cycle line to line: it must not be smoothed across lines (the flip is exactly on the
     * wrap boundary).  Use the measurement, smooth only the amplitude. */
    d->burst_phase = atan2(bc, bs);
    if (d->have_burst) d->burst_amp += 0.35 * (amp - d->burst_amp);
    else { d->burst_amp = amp; d->have_burst = 1; }
  }

  /* --- luma --- */
  if (d->c.comb && d->have_prev) {
    for (k = 0; k < np; k++) d->yline[k] = 0.5f * (d->line[k] + d->prev_line[k]);
  } else {
    memcpy(d->yline, d->line, sizeof(float) * np);
  }

  /* --- chroma --- */
  if (d->c.colour && d->have_burst && d->burst_amp > 0.015 && d->tab_ok) {
    double spc = np / (fsc * T);
    int half = (int)(spc + 0.5); if (half < 2) half = 2; if (half > 32) half = 32;
    double g = 0.40 / (d->burst_amp > 1e-3 ? d->burst_amp : 1e-3);
    const double sc = 4096.0 / (2 * IQ_PI);
    static float ch[IQL_MAXPX];
    for (k = 0; k < np; k++) ch[k] = d->line[k] - d->yline[k];
    long base = lrint((dph * 0.0 + d->burst_phase) * sc);
    long step = lrint(dph * sc);
    for (k = 0; k < np; k++) {
      long i0 = base + step * k;
      float u = 0, v = 0; int n = 0;
      for (int j = -half; j <= half; j++) {
        int kk = k + j; if (kk < 0 || kk >= np) continue;
        int idx = (int)((i0 + step * j) & 4095);
        float c = ch[kk];
        u += c * d->ct[idx]; v += c * d->st[idx]; n++;
      }
      if (n) { u /= n; v /= n; }
      d->uline[k] = u * (float)g;
      d->vline[k] = v * (float)g;
    }
  } else {
    memset(d->uline, 0, sizeof(float) * np);
    memset(d->vline, 0, sizeof(float) * np);
  }
  memcpy(d->prev_line, d->line, sizeof(float) * np);
  d->have_prev = 1;
}

static inline void iq_line_rgb(iq_dec *d, int row) {
  if (row < 0 || row >= d->fb_rows) return;
  for (int x = 0; x < d->actn; x++) {
    int k = d->act0 + x; if (k >= d->c.npx) break;
    float y = iq_clampf(d->yline[k], 0.0f, 1.0f);
    float u = d->uline[k], v = d->vline[k];
    float r = y + 1.140f * v;
    float g = y - 0.395f * u - 0.581f * v;
    float b = y + 2.032f * u;
    d->rgb[row][x][0] = (uint8_t)(iq_clampf(r, 0, 1) * 255.0f + 0.5f);
    d->rgb[row][x][1] = (uint8_t)(iq_clampf(g, 0, 1) * 255.0f + 0.5f);
    d->rgb[row][x][2] = (uint8_t)(iq_clampf(b, 0, 1) * 255.0f + 0.5f);
  }
}

/* ---------- input side ---------- */

/* Process one complete line: ring holds [last_line, t_low). */
static inline void iq_finish_line(iq_dec *d, double dt) {
  if (!d->have_vsync) return;
  if (d->c.noline) { d->lines++; return; }
  int row = d->line_no - d->vfirst;
  if (row < -1 || row > d->vlines) return;
  const int np = d->c.npx;
  const double e = d->last_line, step = dt / np;
  float smin = 1e9f;
  for (int k = 0; k < np; k++) {
    float v = iq_ring_at(d, e + k * step);
    d->line[k] = v;
    if (k * 16 < np && v < smin) smin = v;      /* sync tip: first ~6 % of the line */
  }
  float wmax = d->sync_max;
  float span = wmax - smin;
  if (span < 1e-3f) return;
  float blank = smin + 0.286f * span;
  float scale = 1.0f / (0.714f * span);
  for (int k = 0; k < np; k++) d->line[k] = (d->line[k] - blank) * scale;
  iq_line_decode(d);
  if (row >= 0) {
    int fr = d->field ? row + d->vlines : row;
    iq_line_rgb(d, fr);
    if (row == d->vlines - 1) { d->seq++; d->fields++; }
  }
  d->lines++;
}

static inline void iq_reset_timing(iq_dec *d) {
  d->have_line = 0; d->have_vsync = 0; d->have_prev = 0; d->vs_run = 0;
  d->line_no = 0; d->accepted = d->rejected = 0;
  d->have_burst = 0;
}

static inline void iq_feed(iq_dec *d, int8_t I, int8_t Q) {
  d->dci += (float)d->dc_alpha * ((float)I - d->dci);
  d->dcq += (float)d->dc_alpha * ((float)Q - d->dcq);
  float i = (float)I - d->dci, q = (float)Q - d->dcq;
  float v = 0;
  if (d->have_last) {
    float n = d->last_i * q - d->last_q * i;
    float p = d->last_i * i + d->last_q * q;
    v = iq_atan2(n, p) * (float)d->polarity;
  }
  d->last_i = i; d->last_q = q; d->have_last = 1;
  if (!d->ring) return;
  for (int k = 0; k < 2; k++) {          /* anti-alias low-pass */
    float y = d->bq[k][0] * v + d->bz[k][0];
    d->bz[k][0] = d->bq[k][1] * v - d->bq[k][3] * y + d->bz[k][1];
    d->bz[k][1] = d->bq[k][2] * v - d->bq[k][4] * y;
    v = y;
  }
  float vs = v;
  for (int k = 0; k < 2; k++) {          /* sync slicer low-pass */
    float y = d->sq[k][0] * vs + d->sz[k][0];
    d->sz[k][0] = d->sq[k][1] * vs - d->sq[k][3] * y + d->sz[k][1];
    d->sz[k][1] = d->sq[k][2] * vs - d->sq[k][4] * y;
    vs = y;
  }

  double t = (double)d->n;
  d->ring[d->n & (d->ring_n - 1)] = v;
  d->n++;

  if (vs < d->sync_min) d->sync_min = vs; else d->sync_min += 2e-7f * (vs - d->sync_min);
  if (vs > d->sync_max) d->sync_max = vs; else d->sync_max += 2e-7f * (vs - d->sync_max);
  float span = d->sync_max - d->sync_min;
  if (span < 1e-3f) span = 1e-3f;
  d->thr = d->sync_min + 0.15f * span;          /* between the sync tip and blanking */
  float thr_hi = d->sync_min + 0.22f * span;    /* hysteresis: re-arm above the sync, below blanking (0.286) */

  int low = vs < d->thr;
  if (!low && d->in_sync && vs < thr_hi) low = 1; /* stay in sync until clearly out of it */
  if (low && !d->in_sync) {
    double frac = 0;
    if (d->n >= 2) {
      float v0 = v, v1 = d->ring[(d->n - 2) & (d->ring_n - 1)];
      float den = v1 - v0;
      frac = den > 1e-6f ? (d->thr - v0) / den : 0.0;
      if (frac < 0) frac = 0;
      if (frac > 1) frac = 1;
    }
    d->t_low = t - frac;
    d->in_sync = 1;
  } else if (!low && d->in_sync) {
    d->in_sync = 0;
    d->t_rise = t;
    double dur = d->t_rise - d->t_low;
    if (d->have_line && dur > 0.35 * d->h) {          /* broad pulse: vertical sync */
      d->dbg_broad++;
      if (!d->vs_run) { d->field ^= 1; d->line_no = 0; d->have_prev = 0; d->vs_run = 1; }
      d->have_vsync = 1;
      /* fall through: the pulse's leading edge is still a line start */
    } else if (d->vs_run) {
      d->vs_run = 0;
    }
    /* sync pulses are short: on the wrong polarity the "low" stretches are the picture */
    d->dur_sum += dur; d->dur_n++;
    if (d->dur_n >= 200) {
      if (d->dur_sum / d->dur_n > 0.5 * d->h && d->flips < 3) {
        d->polarity = -d->polarity; d->flips++; d->dbg_flip++;
        d->sync_min = 1e9f; d->sync_max = -1e9f;
        iq_reset_timing(d);
      }
      d->dur_sum = 0; d->dur_n = 0;
    }
    if (!d->have_line) { d->have_line = 1; d->last_line = d->t_low; return; }
    double dt = d->t_low - d->last_line;
    if (dt < 0.70 * d->h || dt > 1.45 * d->h) {
      d->rejected++;
      if (dt > 1.45 * d->h) d->have_line = 0;   /* lost the grid: re-acquire on the next edge */
      return;
    }
    d->accepted++;
    d->h += 0.02 * (dt - d->h);
    if (d->h < 0.9 * d->fs / iq_line_hz(d) || d->h > 1.1 * d->fs / iq_line_hz(d))
      d->h = d->fs / iq_line_hz(d);
    iq_finish_line(d, dt);
    d->last_line = d->t_low;
    d->line_no++;
  }
}

#endif
