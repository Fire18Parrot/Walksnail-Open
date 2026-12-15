/* iqrecv: raw-I/Q analog FPV receiver for the AR9201 goggles, after the AR8030 design.
 *
 *   iqrecv probe  [--pin WORD] [--slot ms] [--ms N]
 *       Find the receive-chain sample tap (read-only apart from the LO pin and the RX-slot
 *       stretch, both restored).  Tries the AR8030-derived candidates first (0x4a8 chain A,
 *       0x4a4 high half chain B, then the shift-0x850 pair 0x628/0x624), then sweeps the whole
 *       2 KiB baseband block for words that change at sample rate, and finally runs the FM
 *       decoder on the best candidate: a line lock proves the tap.
 *
 *   iqrecv live  [--tap ADDR:CHAIN] [--pin WORD] [--slot ms] [--seconds N] [--fb]
 *       Poll the tap, decode NTSC and draw 640x480 on /dev/fb0.
 *
 *   iqrecv rec FILE [--tap ...] [--seconds N]
 *       Capture raw I/Q to FILE in the iqtest format ("IQ01", fs, flags, n) for the PC.
 *
 * Register safety: writes only the receive LO slot 0x0d8 and the two frame durations
 * 0x0a0/0x0a4, all in RAM, and restores them on exit (SIGINT/TERM/HUP).  A read-only probe
 * writes only 0x0d8.  A power cycle restores everything.
 *
 * Build (ARM, static): see the Makefile.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "iqlib.h"

#define BB_BASE 0x60680000u
#define TICK 250e6

static volatile uint32_t *bb;
static uint32_t saved_d8, saved_a0, saved_a4, pin, have_pin;
static int slot_ms = 0, frame_mod;
static volatile int stop;

#if defined(__arm__)
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
#else
static inline uint64_t cntvct(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 250000000u + (uint64_t)t.tv_nsec * 250000000u / 1000000000u; }
#endif
static double now_s(void) { return (double)cntvct() / TICK; }
static void on_sig(int s) { (void)s; stop = 1; }

static void restore(void) {
  if (!bb) return;
  if (have_pin) bb[0xd8 / 4] = saved_d8;
  if (frame_mod) { bb[0xa0 / 4] = saved_a0; bb[0xa4 / 4] = saved_a4; }
}

static int setup(const char *name) {
  int fd = open("/dev/mem", O_RDWR | O_SYNC);
  if (fd < 0) { perror("/dev/mem"); return 0; }
  bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, BB_BASE);
  close(fd);
  if (bb == MAP_FAILED) { perror("mmap"); bb = 0; return 0; }
  saved_d8 = bb[0xd8 / 4]; saved_a0 = bb[0xa0 / 4]; saved_a4 = bb[0xa4 / 4];
  signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig);
  if (have_pin) { bb[0xd8 / 4] = pin; fprintf(stderr, "%s: LO pinned to %08x (was %08x)\n", name, pin, saved_d8); }
  if (slot_ms) {
    /* The stock super frame transmits for 1137 us of every 7.16 ms, which blanks the
     * receiver.  Shorten the broadcast and stretch the receive slot (10.5 ms is the tested
     * safe value; above 0x8000 freezes the frame engine until a power cycle). */
    uint32_t br = (saved_a0 & 0xffff0000u) | 0x0200;            /* 81 us */
    uint32_t sl = (saved_a4 & 0x0000ffffu) | 0x80000000u;       /* 10.49 ms */
    bb[0xa0 / 4] = br; bb[0xa4 / 4] = sl; frame_mod = 1;
    fprintf(stderr, "%s: frame 0a0 %08x->%08x 0a4 %08x->%08x\n", name, saved_a0, br, saved_a4, sl);
  }
  return 1;
}

/* One tap read -> one complex sample, 8-bit I/Q. */
static inline void tap_read(uint32_t addr, int chain_b, int width16, int8_t *I, int8_t *Q) {
  uint32_t v;
  if (width16) v = *(volatile uint16_t *)((volatile uint8_t *)bb + addr);
  else v = bb[addr / 4];
  if (chain_b) v >>= 16;
  *I = (int8_t)(v & 0xff);
  *Q = (int8_t)((v >> 8) & 0xff);
}

/* Measure how fast the CPU can read a tap, in samples per second. */
static double measure_rate(uint32_t addr, int chain_b, int width16) {
  int8_t i, q;
  for (int k = 0; k < 20000; k++) tap_read(addr, chain_b, width16, &i, &q);
  double t0 = now_s();
  for (int k = 0; k < 200000; k++) tap_read(addr, chain_b, width16, &i, &q);
  double dt = now_s() - t0;
  return dt > 0 ? 200000.0 / dt : 0;
}

static iq_dec *new_dec(double fs) {
  iq_dec *d = calloc(1, sizeof(iq_dec));
  if (!d) return 0;
  iq_cfg cfg; memset(&cfg, 0, sizeof cfg);
  cfg.fs = fs; cfg.std = 1; cfg.npx = 768; cfg.colour = 1; cfg.comb = 1;
  if (getenv("IQ_NOCOLOUR")) cfg.colour = 0;
  if (getenv("IQ_NOLINE")) cfg.noline = 1;
  if (iq_init(d, &cfg)) { free(d); return 0; }
  static float ct[4096], st[4096];
  iq_set_tables(d, ct, st);
  d->ring = calloc(d->ring_n, sizeof(float));
  if (!d->ring) { free(d); return 0; }
  return d;
}

/* ---------------------------------------------------------------- probe */

struct cand { uint32_t addr; int b, w16; };

static void probe_one(struct cand c, int ms, int quiet) {
  double fs = measure_rate(c.addr, c.b, c.w16);
  if (fs < 500000) { fprintf(stderr, "  %03x %s: reads too slow (%.2f M/s)\n", c.addr, c.b ? "B" : "A", fs / 1e6); return; }
  iq_dec *d = new_dec(fs);
  if (!d) return;
  uint32_t changes = 0, last = 0xffffffff; uint8_t li = 0;
  uint64_t t0 = cntvct();
  uint64_t end = t0 + (uint64_t)(ms * 1e-3 * TICK);
  int8_t i8, q8;
  while (!stop && cntvct() < end) {
    if (have_pin && !(changes & 31)) bb[0xd8 / 4] = pin;
    tap_read(c.addr, c.b, c.w16, &i8, &q8);
    if ((uint8_t)i8 != li) { changes++; li = (uint8_t)i8; }
    iq_feed(d, i8, q8);
    (void)last;
  }
  double secs = (double)(cntvct() - t0) / TICK;
  double line = d->fs / d->h;
  int ok = (d->seq >= 2) && (line > 15400 && line < 16000) && d->burst_amp > 0.02;
  if (!quiet || ok)
    fprintf(stderr, "  %03x %s: %5.2f M/s, %.0f%% change, %u fields, line %.1f Hz, burst %.3f%s\n",
            c.addr, c.b ? "B" : "A", fs / 1e6, 100.0 * changes / (secs * fs),
            (unsigned)d->seq, line, d->burst_amp, ok ? "   <== TAP" : "");
  free(d->ring); free(d);
}

static int cmd_probe(int ms) {
  struct cand first[] = {
    { 0x4a8, 0, 0 },   /* AR8030 0xe78 - 0x9d0: chain A */
    { 0x4a4, 1, 0 },   /* AR8030 0xe74 - 0x9d0: chain B, high half */
    { 0x628, 0, 0 },   /* the other candidate shift (0x850) */
    { 0x624, 1, 0 },
  };
  fprintf(stderr, "probe: AR8030-derived candidates\n");
  for (unsigned k = 0; k < sizeof first / sizeof first[0] && !stop; k++) probe_one(first[k], ms, 0);
  if (stop) return 0;

  /* Sweep the whole block for words that change at (near) sample rate, then decode the
   * most active ones.  This is the fallback when the layout differs from the AR8030. */
  fprintf(stderr, "probe: scanning baseband 0x000-0x7fc for a live sample tap\n");
  enum { NW = 512, NREAD = 4096 };
  static uint32_t cnt[NW], base[NW];
  /* 0x000 and 0x344 are read-to-clear on this baseband (analysis/rtos-iq-hunt.md),
   * so they are never read by the scan. */
  for (int w = 0; w < NW; w++) base[w] = (w == 0 || w == 0x344 / 4) ? 0 : bb[w];
  uint64_t t0 = cntvct();
  for (int r = 0; r < NREAD; r++)
    for (int w = 0; w < NW; w++) {
      if (w == 0 || w == 0x344 / 4) continue;
      if (have_pin && !(w & 31)) bb[0xd8 / 4] = pin;
      uint32_t v = bb[w];
      if (v != base[w]) { cnt[w]++; base[w] = v; }
    }
  double secs = (double)(cntvct() - t0) / TICK;
  fprintf(stderr, "  %.1f passes in %.3f s (%.1f us/pass)\n", (double)NREAD, secs, secs * 1e6 / NREAD);
  int order[NW]; for (int k = 0; k < NW; k++) order[k] = k;
  for (int a = 1; a < NW; a++) { int w = order[a], j = a; while (j > 0 && cnt[order[j - 1]] < cnt[w]) { order[j] = order[j - 1]; j--; } order[j] = w; }
  fprintf(stderr, "  most active words:");
  for (int a = 0; a < 8; a++) fprintf(stderr, " %03x(%.0f%%)", order[a] * 4, 100.0 * cnt[order[a]] / NREAD);
  fprintf(stderr, "\n");
  int tried = 0;
  for (int a = 0; a < NW && tried < 10 && !stop; a++) {
    int w = order[a];
    if (cnt[w] < NREAD * 0.10) break;        /* not a sample-rate word */
    if (w == 0x0d8 / 4 || w == 0 || w == 0x344 / 4) continue;
    struct cand c = { (uint32_t)(w * 4), 0, 0 };
    probe_one(c, ms, 1);
    if (c.addr != 0x4a8 && c.addr != 0x4a4) {
      c.b = 1;                                 /* try the high half too */
      probe_one(c, ms, 1);
    }
    tried++;
  }
  if (!tried) fprintf(stderr, "  no word changes at sample rate: no CPU-visible tap in this block\n");
  return 0;
}

/* ---------------------------------------------------------------- energy */

/* 0x528: receive energy.  0x8a083788 reads it, byte-swaps, 10*log10, -144 dBm
 * (analysis/rtos-iq-hunt.md).  Used to see whether a transmitter is on the channel. */
static double energy_dbm(uint32_t raw) {
  uint32_t v = ((raw & 0xff) << 24) | ((raw & 0xff00) << 8) | ((raw >> 8) & 0xff00) | (raw >> 24);
  if (!v) return -200;
  double db = 10.0 * log10((double)v);
  return db - (db <= 30 ? 146.0 : 144.0);
}

static int cmd_energy(int ms) {
  static uint32_t v[20000]; int n = 0;
  uint64_t end = cntvct() + (uint64_t)(ms * 1e-3 * TICK);
  while (cntvct() < end && n < 20000) { if (have_pin && !(n & 31)) bb[0xd8 / 4] = pin; v[n++] = bb[0x528 / 4]; }
  if (!n) { fprintf(stderr, "energy: no reads\n"); return 1; }
  int cmp(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
  qsort(v, n, 4, cmp);
  uint32_t med = v[n / 2];
  fprintf(stderr, "energy: %d reads, raw p10 %08x med %08x p90 %08x  =>  %.0f / %.0f / %.0f dBm\n",
          n, v[n / 10], med, v[n * 9 / 10], energy_dbm(v[n / 10]), energy_dbm(med), energy_dbm(v[n * 9 / 10]));
  return 0;
}

/* ---------------------------------------------------------------- watch */

struct watch_ok { uint32_t base, size; };
static const struct watch_ok watch_ok[] = {
  { 0x60680000u, 0x1000 },   /* baseband */
  { 0x60600000u, 0x1000 },   /* the only other live block (analysis/rtos-iq-hunt.md) */
  { 0x60608000u, 0x1000 },
  { 0x60609000u, 0x1000 },
  { 0x60632000u, 0x1000 },   /* the loader's "ADC block" (analysis/rtos-iq-hunt.md) */
};

static int cmd_watch(uint32_t addr, int ms, int width) {
  const struct watch_ok *ok = 0;
  for (unsigned k = 0; k < sizeof watch_ok / sizeof watch_ok[0]; k++)
    if (addr >= watch_ok[k].base && addr < watch_ok[k].base + watch_ok[k].size) ok = &watch_ok[k];
  if (!ok) { fprintf(stderr, "watch: %08x is not in a block known to read safely\n", addr); return 2; }
  int fd = open("/dev/mem", O_RDWR | O_SYNC);
  if (fd < 0) { perror("/dev/mem"); return 1; }
  volatile uint8_t *m = mmap(0, ok->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, ok->base);
  close(fd);
  if (m == MAP_FAILED) { perror("mmap"); return 1; }
  volatile uint8_t *p = m + (addr - ok->base);
  uint32_t last = 0, first = 0, changes = 0, n = 0;
  uint32_t vals[16]; int nv = 0;
  uint64_t end = cntvct() + (uint64_t)(ms * 1e-3 * TICK);
  while (cntvct() < end) {
    uint32_t v;
    if (width == 8) v = *(volatile uint8_t *)p;
    else if (width == 16) v = *(volatile uint16_t *)p;
    else v = *(volatile uint32_t *)p;
    if (!n) { first = last = v; }
    else if (v != last) { changes++; last = v;
      int seen = 0; for (int k = 0; k < nv; k++) if (vals[k] == v) seen = 1;
      if (!seen && nv < 16) vals[nv++] = v; }
    n++;
  }
  fprintf(stderr, "watch %08x w%d: %u reads, %u changes (%.0f%%), distinct<=16: ", addr, width, n, changes, n ? 100.0 * changes / n : 0);
  for (int k = 0; k < nv; k++) fprintf(stderr, "%08x ", vals[k]);
  fprintf(stderr, "\n  first %08x last %08x\n", first, last);
  return 0;
}

/* ---------------------------------------------------------------- gatesweep */

/* The AR8030 tap has no enable bit, but the AR9201 is a different integration: the sample
 * path may be gated by a receive-configuration field.  Flip one bit of the per-user receive
 * words at a time and watch the dead registers for any sign of life (a sample-rate tap
 * changes between two back-to-back reads).  Everything is restored after each trial. */
static int cmd_gatesweep(int ms) {
  (void)ms;
  static const uint32_t words[] = { 0x150, 0x158, 0x160, 0x168, 0x170, 0x178, 0x180, 0x188, 0x190, 0x198, 0x1a0, 0x1a8 };
  static const uint32_t watch[] = { 0x460, 0x464, 0x468, 0x46c, 0x470, 0x474, 0x49c, 0x4a0,
                                    0x4a4, 0x4a8, 0x4ac, 0x4b0, 0x4c0, 0x4d0, 0x4e0, 0x4f0 };
  int fd = open("/dev/mem", O_RDWR | O_SYNC);
  if (fd < 0) { perror("/dev/mem"); return 1; }
  volatile uint8_t *m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, BB_BASE);
  close(fd);
  if (m == MAP_FAILED) { perror("mmap"); return 1; }
  int hits = 0, trials = 0;
  for (unsigned w = 0; w < sizeof words / sizeof words[0] && !stop; w++) {
    uint32_t addr = words[w];
    for (int b = 0; b < 32 && !stop; b++) {
      if (addr == 0x150 && b == 31) continue;          /* documented: freezes the radio if held */
      uint32_t orig = bb[addr / 4];
      bb[addr / 4] = orig ^ (1u << b);
      usleep(2000);
      int ch = 0;
      for (unsigned k = 0; k < sizeof watch / sizeof watch[0]; k++) {
        uint32_t v1 = bb[watch[k] / 4];
        uint32_t v2 = bb[watch[k] / 4];
        if (v1 != v2) ch |= 1 << k;
      }
      bb[addr / 4] = orig;
      trials++;
      if (ch) {
        hits++;
        fprintf(stderr, "  %03x bit %2d: watch words changed: ", addr, b);
        for (unsigned k = 0; k < sizeof watch / sizeof watch[0]; k++) if (ch & (1 << k)) fprintf(stderr, "%03x ", watch[k]);
        fprintf(stderr, "\n");
      }
    }
  }
  fprintf(stderr, "gatesweep: %d trials, %d hits\n", trials, hits);
  return 0;
}

/* ---------------------------------------------------------------- tone */

/* Does a register carry the analog video?  Read it at max rate with cycle stamps and
 * measure the coherence (normalised DFT magnitude) at the TV line rates.  Works for any
 * word, scalar or complex, at any read rate: the stamps carry the timing. */
static int cmd_tone(uint32_t addr, int chain_b, int width, int ms) {
  const struct watch_ok *ok = 0;
  for (unsigned k = 0; k < sizeof watch_ok / sizeof watch_ok[0]; k++)
    if (addr >= watch_ok[k].base && addr < watch_ok[k].base + watch_ok[k].size) ok = &watch_ok[k];
  if (!ok) { fprintf(stderr, "tone: %08x is not in a block known to read safely\n", addr); return 2; }
  int fd = open("/dev/mem", O_RDWR | O_SYNC);
  if (fd < 0) { perror("/dev/mem"); return 1; }
  volatile uint8_t *m = mmap(0, ok->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, ok->base);
  close(fd);
  if (m == MAP_FAILED) { perror("mmap"); return 1; }
  volatile uint8_t *p = m + (addr - ok->base);
  enum { N = 1 << 20 };
  static uint64_t *ts; static uint32_t *val;
  if (!ts) { ts = malloc(sizeof(uint64_t) * N); val = malloc(4 * N); }
  if (!ts || !val) { fprintf(stderr, "tone: out of memory\n"); return 1; }
  int n = 0;
  uint64_t end = cntvct() + (uint64_t)(ms * 1e-3 * TICK);
  while (n < N && cntvct() < end) {
    if (have_pin && !(n & 31)) bb[0xd8 / 4] = pin;
    uint32_t v;
    if (width == 8) v = *(volatile uint8_t *)p;
    else if (width == 16) v = *(volatile uint16_t *)p;
    else v = *(volatile uint32_t *)p;
    if (chain_b) v >>= 16;
    ts[n] = cntvct(); val[n] = v; n++;
  }
  if (n < 1000) { fprintf(stderr, "tone: %d reads only\n", n); return 1; }
  double dt = (double)(ts[n - 1] - ts[0]) / TICK;
  double mean = 0, var = 0;
  for (int k = 0; k < n; k++) mean += val[k];
  mean /= n;
  for (int k = 0; k < n; k++) { double d = val[k] - mean; var += d * d; }
  double sd = sqrt(var / n);
  fprintf(stderr, "tone %08x w%d%s: %d reads in %.3f s (%.2f M/s), mean %.0f sd %.0f\n",
          addr, width, chain_b ? ":B" : "", n, dt, n / dt / 1e6, mean, sd);
  static const double f[4] = { 15734.264, 15625.0, 31468.528, 7867.132 };
  for (int k = 0; k < 4; k++) {
    double re = 0, im = 0, mag = 0;
    for (int i = 0; i < n; i++) {
      double t = (double)(int64_t)(ts[i] - ts[0]) / TICK;
      double d = val[i] - mean, ph = 2 * IQ_PI * f[k] * t;
      re += d * cos(ph); im += d * sin(ph); mag += fabs(d);
    }
    double coh = (mag > 1e-9) ? 2.0 * sqrt(re * re + im * im) / mag : 0;
    fprintf(stderr, "   %7.1f Hz  coherence %.4f%s\n", f[k], coh, coh > 0.10 ? "   <== line tone" : "");
  }
  return 0;
}

/* ---------------------------------------------------------------- live / rec */

static uint32_t *fb; static int fb_stride, fbfd;

static int fb_open(void) {
  fbfd = open("/dev/fb0", O_RDWR);
  struct fb_fix_screeninfo f; struct fb_var_screeninfo v;
  if (fbfd < 0 || ioctl(fbfd, FBIOGET_FSCREENINFO, &f) || ioctl(fbfd, FBIOGET_VSCREENINFO, &v)) return 0;
  fb_stride = f.line_length / 4;
  fb = mmap(0, f.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
  return fb != MAP_FAILED;
}

/* 636x480 picture at 1.5x in the middle of a 1920x1080 panel. */
static void draw_frame(const iq_dec *d) {
  if (!fb) return;
  /* The panel's fb is 1280x2160 virtual (three 720-line pages) with a 1920-px stride;
   * the visible area is the current page (v.yoffset), 1280x720.  Same geometry as avlive. */
  const int SW = 954, SH = 720;
  struct fb_var_screeninfo v; if (ioctl(fbfd, FBIOGET_VSCREENINFO, &v)) return;
  uint32_t *base = fb + (size_t)v.yoffset * fb_stride;
  int x0 = (1280 - SW) / 2, y0 = (720 - SH) / 2;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  for (int y = 0; y < SH; y++) {
    int sy = y * 480 / SH;
    const uint8_t *src = &d->rgb[sy][0][0];
    uint32_t *out = base + (size_t)(y0 + y) * fb_stride + x0;
    for (int x = 0; x < SW; x++) {
      const uint8_t *p = src + (x * 636 / SW) * 3;
      out[x] = 0xff000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
    }
  }
}

static int cmd_live(uint32_t addr, int chain_b, int width16, double seconds, int use_fb) {
  double fs = measure_rate(addr, chain_b, width16);
  fprintf(stderr, "live: tap %03x chain %c at %.2f M/s%s\n", addr, chain_b ? 'B' : 'A', fs / 1e6,
          fs < 9e6 ? " (below 9 M/s: colour will alias)" : "");
  iq_dec *d = new_dec(fs);
  if (!d) return 1;
  if (use_fb && !fb_open()) { perror("fb"); free(d->ring); free(d); return 1; }
  uint64_t end = cntvct() + (uint64_t)(seconds * TICK);
  uint32_t seen = 0; double t_stat = now_s();
  int8_t i8, q8;
  while (!stop && cntvct() < end) {
    bb[0xd8 / 4] = have_pin ? pin : bb[0xd8 / 4];      /* the firmware would hop the LO */
    for (int k = 0; k < 256; k++) { tap_read(addr, chain_b, width16, &i8, &q8); iq_feed(d, i8, q8); }
    if (d->seq != seen) { seen = d->seq; if (use_fb) draw_frame(d); }
    if (now_s() - t_stat > 2.0) {
      fprintf(stderr, "  %u fields, line %.2f Hz, burst %.3f, pol %d\n",
              (unsigned)d->seq, d->fs / d->h, d->burst_amp, d->polarity);
      t_stat = now_s();
    }
  }
  free(d->ring); free(d);
  return 0;
}

static int cmd_rec(const char *path, uint32_t addr, int chain_b, int width16, double seconds) {
  double fs = measure_rate(addr, chain_b, width16);
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); return 1; }
  uint32_t hdr[4] = { 0x31305149u, (uint32_t)(fs + 0.5), 0, 0 };
  fwrite(hdr, 4, 4, f);
  uint64_t end = cntvct() + (uint64_t)(seconds * TICK);
  uint32_t n = 0; int8_t i8, q8;
  int8_t buf[2 * 4096];
  while (!stop && cntvct() < end) {
    if (have_pin) bb[0xd8 / 4] = pin;
    for (int k = 0; k < 2048; k++) { tap_read(addr, chain_b, width16, &i8, &q8); buf[2 * k] = i8; buf[2 * k + 1] = q8; }
    fwrite(buf, 2, 2048, f); n += 2048;
  }
  fseek(f, 12, SEEK_SET); fwrite(&n, 4, 1, f); fclose(f);
  fprintf(stderr, "rec: %u samples at %.2f M/s -> %s\n", n, fs / 1e6, path);
  return 0;
}

/* ---------------------------------------------------------------- net */

/* Raw I/Q from the network: the goggles' own radio has no sample path, but any external
 * receiver (an SDR on a PC, an AR8030 module behind a USB bridge, a phone) can send 8-bit
 * I/Q here and the goggles decode and display it.  Stream format is iqtest's:
 *   "IQ01", u32 fs, u32 flags, u32 nsamples (0 = until EOF), u32 reserved, then I,Q pairs.
 * Then a live stream continues until the peer closes. */
static int cmd_net(int port, double seconds, int use_fb) {
  int ls = socket(AF_INET, SOCK_STREAM, 0);
  if (ls < 0) { perror("socket"); return 1; }
  int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  struct sockaddr_in a; memset(&a, 0, sizeof a);
  a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_ANY); a.sin_port = htons(port);
  if (bind(ls, (struct sockaddr *)&a, sizeof a) || listen(ls, 1)) { perror("bind/listen"); return 1; }
  fprintf(stderr, "net: waiting for I/Q on tcp/%d (%s)\n", port, use_fb ? "fb0" : "stats only");
  uint64_t end = seconds > 0 ? cntvct() + (uint64_t)(seconds * TICK) : 0;
  while (!stop && (!end || cntvct() < end)) {
    int c = accept(ls, 0, 0);
    if (c < 0) { if (stop) break; continue; }
    uint32_t h[4]; int got = 0;
    while (got < 16 && !stop) { int r = recv(c, (char *)h + got, 16 - got, 0); if (r <= 0) break; got += r; }
    if (got < 16 || h[0] != 0x31305149u) { fprintf(stderr, "net: bad header\n"); close(c); continue; }
    double fs = h[1] ? h[1] : 22400000.0;
    iq_dec *d = new_dec(fs);
    if (!d) { close(c); continue; }
    if (use_fb && !fb) { if (!fb_open()) { perror("fb"); use_fb = 0; } }
    fprintf(stderr, "net: stream %.2f MS/s\n", fs / 1e6);
    uint8_t buf[65536]; int n; uint32_t seen = 0, tot = 0;
    double t0 = now_s(), tstat = t0, tfirst = 0;
    while (!stop && (n = recv(c, buf, sizeof buf, 0)) > 0) {
      if (!tfirst) tfirst = now_s();
      for (int k = 0; k + 1 < n; k += 2) { iq_feed(d, (int8_t)buf[k], (int8_t)buf[k + 1]); tot++; }
      if (d->seq != seen) { seen = d->seq; if (use_fb) draw_frame(d); }
      if (now_s() - tstat > 2.0) {
        double el = now_s() - tstat;
        fprintf(stderr, "  %u fields, line %.2f Hz, burst %.3f, %.1f MS/s decode\n",
                (unsigned)d->seq, d->fs / d->h, d->burst_amp, tot / (now_s() - t0) / 1e6);
        tstat = now_s();
      }
      if (stop) break;
    }
    double el = (tfirst && now_s() > tfirst) ? now_s() - tfirst : 0;
    fprintf(stderr, "net: stream ended, %u samples in %.2f s = %.2f MS/s decode, %u fields, line %.2f Hz\n",
            tot, el, el > 0 ? tot / el / 1e6 : 0, (unsigned)d->seq, d->fs / d->h);
    free(d->ring); free(d); close(c);
  }
  close(ls);
  return 0;
}

/* ---------------------------------------------------------------- slot */

/* The receive-slot readout ISR reads a buffer pointer from BB 0x4e4 (rx_slot_rdout_isr).
 * slave_capture() also sets 0xc0[1:0] = 2, a "capture" mode bit (FUN_8a079cf4).  Try that
 * bit alone, watch 0x4e4 for pointer writes, and dump whatever buffer they point at, so we
 * can see whether the slot buffer holds samples or demodulated bits. */
static uint32_t peek32(uint32_t addr) {
  int fd = open("/dev/mem", O_RDWR | O_SYNC);
  if (fd < 0) return 0;
  uint32_t page = addr & ~0xfffu, off = addr - page;
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ, MAP_SHARED, fd, page);
  close(fd);
  if (m == MAP_FAILED) return 0;
  uint32_t v = m[off / 4];
  munmap((void *)m, 0x1000);
  return v;
}

static void dump_region(uint32_t addr, uint32_t len, const char *path) {
  if (addr < 0x30000000u || (addr & 3)) return;
  int fd = open("/dev/mem", O_RDWR | O_SYNC);
  if (fd < 0) return;
  uint32_t page = addr & ~0xfffu, off = addr - page;
  volatile uint8_t *m = mmap(0, len + off, PROT_READ, MAP_SHARED, fd, page);
  close(fd);
  if (m == MAP_FAILED) return;
  FILE *f = fopen(path, "wb");
  if (f) { fwrite((const void *)(m + off), 1, len, f); fclose(f); }
  munmap((void *)m, len + off);
}

static int cmd_slot(int ms, const char *dir) {
  uint32_t c0 = bb[0xc0 / 4];
  fprintf(stderr, "slot: 0xc0 = %08x; setting bits 1:0 = 2\n", c0);
  bb[0xc0 / 4] = (c0 & ~3u) | 2u;
  uint32_t last = 0, seen = 0, ndump = 0;
  uint64_t end = cntvct() + (uint64_t)(ms * 1e-3 * TICK);
  char path[256];
  while (!stop && cntvct() < end) {
    uint32_t p = peek32(BB_BASE + 0x4e4);
    if (p && p != last) {
      last = p; seen++;
      fprintf(stderr, "  0x4e4 -> %08x (write %u)\n", p, seen);
      if (ndump < 6) {
        snprintf(path, sizeof path, "%s/slot%u.bin", dir ? dir : "/record", ndump);
        dump_region(p, 65536, path);
        ndump++;
      }
    }
    usleep(1000);
  }
  bb[0xc0 / 4] = c0;
  fprintf(stderr, "slot: %u pointer writes, %u dumps; 0xc0 restored to %08x\n", seen, ndump, c0);
  return 0;
}

/* ---------------------------------------------------------------- dump */

/* Raw physical memory to a file (DDR buffers the baseband DMAs into). */
static int cmd_dump(uint32_t addr, uint32_t len, const char *path) {
  int fd = open("/dev/mem", O_RDWR | O_SYNC);
  if (fd < 0) { perror("/dev/mem"); return 1; }
  uint32_t page = addr & ~0xfffu, off = addr - page;
  volatile uint8_t *m = mmap(0, len + off, PROT_READ, MAP_SHARED, fd, page);
  close(fd);
  if (m == MAP_FAILED) { perror("mmap"); return 1; }
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); return 1; }
  fwrite((const void *)(m + off), 1, len, f);
  fclose(f);
  fprintf(stderr, "dump: %08x + %u -> %s\n", addr, len, path);
  return 0;
}

/* ---------------------------------------------------------------- main */

static uint32_t encode_lo(double mhz) {
  double step = mhz > 4000 ? 60.0 : 30.0;
  uint32_t N = (uint32_t)(mhz / step);
  uint32_t frac = (uint32_t)((mhz / step - N) * 16777216.0 + 0.5);
  return (N & 0xff) | ((frac >> 16 & 0xff) << 8) | ((frac >> 8 & 0xff) << 16) | ((frac & 0xff) << 24);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: iqrecv probe|live|rec|energy|watch|tone|gatesweep|net|dump|slot [options]\n"
                    "  --pin WORD | --freq MHz   pin the receive LO (0x0d8)\n"
                    "  --slot ms                 stretch the receive slot (10.5 is the safe max)\n"
                    "  --tap ADDR[:A|B]          tap register (default 0x4a8)\n"
                    "  --ms N                    probe time per candidate (default 1500)\n"
                    "  --seconds N               live/rec duration (default 30)\n"
                    "  --fb                      draw on /dev/fb0 (live)\n"
                    "  --rate MHz                override the measured tap rate\n");
    return 2;
  }
  const char *cmd = argv[1];
  uint32_t addr = 0x4a8; int chain_b = 0, width16 = 0, ms = 1500, use_fb = 0;
  double seconds = 30, rate_override = 0;
  const char *rec_path = 0;
  for (int k = 2; k < argc; k++) {
    if (!strcmp(argv[k], "--pin") && k + 1 < argc) { pin = strtoul(argv[++k], 0, 0); have_pin = 1; }
    else if (!strcmp(argv[k], "--freq") && k + 1 < argc) { pin = encode_lo(atof(argv[++k])); have_pin = 1; }
    else if (!strcmp(argv[k], "--slot") && k + 1 < argc) slot_ms = atoi(argv[++k]);
    else if (!strcmp(argv[k], "--tap") && k + 1 < argc) {
      char *s = argv[++k]; char *c = strchr(s, ':');
      if (c) { chain_b = (c[1] == 'B' || c[1] == 'b'); *c = 0; }
      addr = strtoul(s, 0, 0) & 0x7fc;
    }
    else if (!strcmp(argv[k], "--ms") && k + 1 < argc) ms = atoi(argv[++k]);
    else if (!strcmp(argv[k], "--seconds") && k + 1 < argc) seconds = atof(argv[++k]);
    else if (!strcmp(argv[k], "--fb")) use_fb = 1;
    else if (!strcmp(argv[k], "--rate") && k + 1 < argc) rate_override = atof(argv[++k]) * 1e6;
    else if (argv[k][0] != '-') rec_path = argv[k];
  }
  (void)rate_override;
  if (!setup("iqrecv")) return 1;
  int rc = 0;
  if (!strcmp(cmd, "probe")) rc = cmd_probe(ms);
  else if (!strcmp(cmd, "energy")) rc = cmd_energy(ms);
  else if (!strcmp(cmd, "gatesweep")) rc = cmd_gatesweep(ms);
  else if (!strcmp(cmd, "slot")) rc = cmd_slot(ms, rec_path);
  else if (!strcmp(cmd, "dump")) {
    uint32_t a2 = argc > 2 ? strtoul(argv[2], 0, 0) : 0x82000000u;
    uint32_t len = argc > 3 ? strtoul(argv[3], 0, 0) : 0x40000u;
    rc = cmd_dump(a2, len, argc > 4 ? argv[4] : "/tmp/dump.bin");
  }
  else if (!strcmp(cmd, "net")) rc = cmd_net(rec_path ? atoi(rec_path) : 6223, seconds, use_fb);
  else if (!strcmp(cmd, "tone")) {
    if (!rec_path) { fprintf(stderr, "tone needs an address\n"); rc = 2; }
    else { int width = 32; for (int k = 2; k < argc; k++) if (!strcmp(argv[k], "--width") && k + 1 < argc) width = atoi(argv[++k]);
           rc = cmd_tone(strtoul(rec_path, 0, 0), chain_b, width, ms); }
  }
  else if (!strcmp(cmd, "watch")) {
    if (!rec_path) { fprintf(stderr, "watch needs an address\n"); rc = 2; }
    else { int width = 32; for (int k = 2; k < argc; k++) if (!strcmp(argv[k], "--width") && k + 1 < argc) width = atoi(argv[++k]);
           rc = cmd_watch(strtoul(rec_path, 0, 0), ms, width); }
  }
  else if (!strcmp(cmd, "live")) rc = cmd_live(addr, chain_b, width16, seconds, use_fb);
  else if (!strcmp(cmd, "rec")) {
    if (!rec_path) { fprintf(stderr, "rec needs a file\n"); rc = 2; }
    else rc = cmd_rec(rec_path, addr, chain_b, width16, seconds);
  } else rc = 2;
  restore();
  fprintf(stderr, "iqrecv: registers restored\n");
  return rc;
}
