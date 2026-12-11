/* iqtest: host-side test bench for iqlib.h.
 *
 *   iqtest gen FILE.iq [fs_MHz] [lo_off_MHz] [dev_MHz] [snr_dB] [frames] [ppm]
 *       Synthesise NTSC colour bars, FM-modulate them, sample the complex baseband
 *       (8-bit I/Q, like the AR8030/AR9201 tap) and write the file.
 *
 *   iqtest dec FILE.iq [out.ppm]
 *       Run the decoder over the file and write the last complete frame.
 *
 *   iqtest test
 *       gen -> dec in memory, report the bar colours and the decoding error.
 *
 * IQ file: "IQ01", u32 fs, u32 flags, u32 samples, u32 reserved, then int8 I,Q pairs.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "iqlib.h"

#define IMG_W 640
#define IMG_H 480
#define FRAME_LINES 525
#define FRAME_FIELD0 262

static const double FSC = 3579545.0, FLINE = 15734.264;

/* ---------- test image ---------- */

static void make_image(uint8_t *im, int frame) {
  static const uint8_t bars[7][3] = {
    {191,191,191}, {191,191,0}, {0,191,191}, {0,191,0},
    {191,0,191}, {191,0,0}, {0,0,191}
  };
  for (int y = 0; y < IMG_H; y++)
    for (int x = 0; x < IMG_W; x++) {
      uint8_t *p = im + 3 * (y * IMG_W + x);
      if (y < 336) {
        int b = x * 7 / IMG_W; if (b > 6) b = 6;
        p[0] = bars[b][0]; p[1] = bars[b][1]; p[2] = bars[b][2];
      } else if (y < 400) {
        int g = (x - 20) * 190 / (IMG_W - 40);
        if (x < 20 || x >= IMG_W - 20) g = 0;
        if (g < 0) g = 0;
        if (g > 190) g = 190;
        p[0] = p[1] = p[2] = (uint8_t)g;
      } else {
        /* a white box that moves with the frame: checks temporal behaviour */
        int bx = 60 + (frame * 90) % (IMG_W - 140);
        int on = (x >= bx && x < bx + 80 && y >= 415 && y < 465);
        p[0] = p[1] = p[2] = on ? 235 : 30;
      }
    }
}

/* ---------- generator ---------- */

static int gen(const char *path, double fs, double lo_off, double dev, double snr_db,
               int frames, double ppm) {
  const int np = 768;
  uint8_t im[IMG_W * IMG_H * 3];
  double line = 1.0 / FLINE * (1.0 + ppm * 1e-6);
  int nlines = frames * FRAME_LINES;
  size_t nsamp = (size_t)nlines * (size_t)(line * fs + 1.0) + 64;
  int8_t *buf = malloc(nsamp * 2);
  if (!buf) return 0;

  uint32_t seed = 12345;
  double amp = 96.0;                 /* leave headroom before quantisation */
  double nz = amp * pow(10.0, -snr_db / 20.0);   /* noise sigma, in sample units */
  size_t o = 0;
  double phase = 0.0;
  double tg = 0.0;                    /* continuous time: the subcarrier never restarts */
  for (int n = 0; n < nlines; n++) {
    int fr = n / FRAME_LINES;
    int ln = n % FRAME_LINES;
    int field = ln >= FRAME_FIELD0;
    int lf = field ? ln - FRAME_FIELD0 : ln;
    make_image(im, fr);
    int sync_broad = (lf >= 4 && lf <= 9);
    double synclen = sync_broad ? 27.0e-6 : 4.7e-6;
    int active = (lf >= 21 && lf < 21 + 240);
    int row = field ? 240 + (lf - 21) : (lf - 21);
    int ns = (int)(line * fs + 0.5);
    for (int k = 0; k < ns; k++) {
      double t = (double)k / fs;
      double c;
      if (t < synclen) c = 0.0;
      else if (t < 9.4e-6) {
        c = 0.286;
        if (t >= 5.3e-6 && t < 7.8e-6) c += 0.20 * sin(2 * IQ_PI * FSC * tg);
      } else if (t < 9.4e-6 + 52.6e-6 && active) {
        int x = (int)((t - 9.4e-6) / 52.6e-6 * IMG_W);
        if (x < 0) x = 0;
        if (x >= IMG_W) x = IMG_W - 1;
        const uint8_t *p = im + 3 * (row * IMG_W + x);
        double R = p[0] / 255.0, G = p[1] / 255.0, B = p[2] / 255.0;
        double Y = 0.299 * R + 0.587 * G + 0.114 * B;
        double U = 0.492 * (B - Y), V = 0.877 * (R - Y);
        double th = 2 * IQ_PI * FSC * tg;
        c = 0.286 + 0.714 * Y + U * cos(th) + V * sin(th);
      } else c = 0.286;
      double f = dev * (2.0 * c - 1.0) - lo_off;    /* baseband offset, Hz */
      if (getenv("IQDUMP") && n == atoi(getenv("IQDUMP")) && k < 24) fprintf(stderr, "n=%d k=%d lf=%d act=%d c=%.3f f=%.2f\n", n, k, lf, active, c, f/1e6);
      phase += 2 * IQ_PI * f / fs;
      if (phase > 2 * IQ_PI) phase -= 2 * IQ_PI;
      double I = amp * cos(phase), Q = amp * sin(phase);
      if (nz > 0.01) {
        double u1 = (rand_r(&seed) + 1.0) / (RAND_MAX + 2.0), u2 = (rand_r(&seed) + 1.0) / (RAND_MAX + 2.0);
        double g = sqrt(-2 * log(u1)) * cos(2 * IQ_PI * u2) * nz;
        double u3 = (rand_r(&seed) + 1.0) / (RAND_MAX + 2.0), u4 = (rand_r(&seed) + 1.0) / (RAND_MAX + 2.0);
        double g2 = sqrt(-2 * log(u3)) * cos(2 * IQ_PI * u4) * nz;
        I += g; Q += g2;
      }
      /* a little I/Q imbalance and DC offset, like a real tap */
      I *= 1.036; Q *= 1.0; I += 2.5; Q -= 1.5;
      int ii = (int)lrint(I), qq = (int)lrint(Q);
      if (ii > 127) ii = 127;
      if (ii < -128) ii = -128;
      if (qq > 127) qq = 127;
      if (qq < -128) qq = -128;
      buf[2 * o] = (int8_t)ii; buf[2 * o + 1] = (int8_t)qq; o++;
      tg += 1.0 / fs;
    }
  }
  FILE *f = fopen(path, "wb");
  if (!f) { free(buf); return 0; }
  uint32_t hdr[4] = { 0x31305149u, (uint32_t)(fs + 0.5), 0, (uint32_t)o };
  fwrite(hdr, 4, 4, f);
  fwrite(buf, 2, o, f);
  fclose(f);
  free(buf);
  fprintf(stderr, "gen: %zu samples, %.2f s, fs %.3f MHz, LO %+.2f MHz, dev %.2f MHz, SNR %.0f dB\n",
          o, (double)o / fs, fs / 1e6, -lo_off / 1e6, dev / 1e6, snr_db);
  (void)np;
  return 1;
}

/* ---------- decoder driver ---------- */

static iq_dec dec;
static float *ring;

static int dec_init(double fs, int npx) {
  iq_cfg cfg;
  memset(&cfg, 0, sizeof cfg);
  cfg.fs = fs; cfg.std = 1; cfg.npx = npx; cfg.colour = 1; cfg.comb = 1; cfg.verbose = 0;
  if (iq_init(&dec, &cfg)) return 0;
  ring = malloc(sizeof(float) * dec.ring_n);
  if (!ring) return 0;
  dec.ring = ring;
  return 1;
}

static int write_ppm_to(const char *path, const iq_dec *d);

static int decode_file(const char *path, int npx, const char *outpat) {
  FILE *f = fopen(path, "rb");
  if (!f) { perror(path); return 0; }
  uint32_t h[4];
  if (fread(h, 4, 4, f) != 4 || h[0] != 0x31305149u) { fprintf(stderr, "bad header\n"); fclose(f); return 0; }
  double fs = h[1];
  if (!dec_init(fs, npx)) { fclose(f); return 0; }
  int8_t pr[2];
  uint32_t got = 0, seq = 0;
  char name[512];
  while (fread(pr, 2, 1, f) == 1 && got < h[3]) {
    iq_feed(&dec, pr[0], pr[1]); got++;
    if (outpat && strchr(outpat, '%') && dec.seq != seq) {
      seq = dec.seq; snprintf(name, sizeof name, outpat, (int)seq);
      write_ppm_to(name, &dec);
    }
  }
  fclose(f);
  fprintf(stderr, "dec: %u samples, %u fields, line %.4f Hz, h %.2f smp, burst %.3f ph %.3f, pol %d\n",
          got, dec.seq, dec.fs / dec.h, dec.h, dec.burst_amp, dec.burst_phase, dec.polarity);
  return 1;
}

static int write_ppm_to(const char *path, const iq_dec *d) {
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); return 0; }
  int w = d->actn, h = d->rows;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int y = 0; y < h; y++) fwrite(d->rgb[y], 1, w * 3, f);
  fclose(f);
  return 1;
}
static int write_ppm(const char *path) {
  int r = write_ppm_to(path, &dec);
  if (r) fprintf(stderr, "wrote %s (%dx%d)\n", path, dec.actn, dec.rows);
  return r;
}

/* ---------- self test ---------- */

static int selftest(void) {
  const char *tmp = "/tmp/iqtest.iq";
  if (!gen(tmp, 22.4e6, 3.0e6, 4.0e6, 34.0, 3, 0.0)) return 1;
  if (!decode_file(tmp, 768, 0)) return 1;
  if (dec.seq < 2) { fprintf(stderr, "FAIL: no fields decoded\n"); return 1; }
  /* colour bars: columns of the 640-wide active area */
  static const char *nm[7] = { "white", "yellow", "cyan", "green", "magenta", "red", "blue" };
  static const int ex[7][3] = {
    {191,191,191}, {191,191,0}, {0,191,191}, {0,191,0},
    {191,0,191}, {191,0,0}, {0,0,191}
  };
  double err = 0; int n = 0;
  for (int b = 0; b < 7; b++) {
    int x0 = b * dec.actn / 7 + 12, x1 = (b + 1) * dec.actn / 7 - 12;
    long s[3] = {0, 0, 0}; int c = 0;
    for (int y = 40; y < 300; y += 3)
      for (int x = x0; x < x1; x += 3) {
        s[0] += dec.rgb[y][x][0]; s[1] += dec.rgb[y][x][1]; s[2] += dec.rgb[y][x][2]; c++;
      }
    int got[3] = { (int)(s[0] / c), (int)(s[1] / c), (int)(s[2] / c) };
    printf("  %-8s got %3d %3d %3d   want %3d %3d %3d\n", nm[b], got[0], got[1], got[2], ex[b][0], ex[b][1], ex[b][2]);
    for (int k = 0; k < 3; k++) { double d = got[k] - ex[b][k]; err += d * d; n++; }
  }
  double rmse = sqrt(err / n);
  printf("  RMSE %.1f / 255\n", rmse);
  write_ppm("/tmp/iqtest.ppm");
  printf("%s\n", rmse < 22 ? "PASS" : "FAIL");
  return rmse < 22 ? 0 : 1;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: iqtest gen FILE.iq [fsMHz] [loMHz] [devMHz] [snr] [frames] [ppm]\n"
                    "       iqtest dec FILE.iq [out.ppm] [npx]\n"
                    "       iqtest test\n");
    return 2;
  }
  if (!strcmp(argv[1], "gen")) {
    if (argc < 3) return 2;
    double fs = argc > 3 ? atof(argv[3]) * 1e6 : 22.4e6;
    double lo = argc > 4 ? atof(argv[4]) * 1e6 : 3.0e6;
    double dev = argc > 5 ? atof(argv[5]) * 1e6 : 4.0e6;
    double snr = argc > 6 ? atof(argv[6]) : 34.0;
    int frames = argc > 7 ? atoi(argv[7]) : 3;
    double ppm = argc > 8 ? atof(argv[8]) : 0.0;
    return gen(argv[2], fs, lo, dev, snr, frames, ppm) ? 0 : 1;
  }
  if (!strcmp(argv[1], "dec")) {
    if (argc < 3) return 2;
    int npx = argc > 4 ? atoi(argv[4]) : 768;
    if (!decode_file(argv[2], npx, argc > 3 ? argv[3] : 0)) return 1;
    return write_ppm(argc > 3 ? argv[3] : "/tmp/out.ppm") ? 0 : 1;
  }
  if (!strcmp(argv[1], "test")) return selftest();
  return 2;
}
