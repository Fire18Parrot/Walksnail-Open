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
  if (iq_init(d, &cfg)) { free(d); return 0; }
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
      uint32_t v = bb[w];
      if (v != base[w]) { cnt[w]++; base[w] = v; }
    }
  double secs = (double)(cntvct() - t0) / TICK;
  fprintf(stderr, "  %.1f passes in %.3f s (%.1f us/pass)\n", (double)NREAD, secs, secs * 1e6 / NREAD);
  int order[NW]; for (int k = 0; k < NW; k++) order[k] = k;
  for (int a = 1; a < NW; a++) { int w = order[a], j = a; while (j > 0 && cnt[order[j - 1]] < cnt[w]) { order[j] = order[j - 1]; j--; } order[j] = w; }
  int tried = 0;
  for (int a = 0; a < NW && tried < 10 && !stop; a++) {
    int w = order[a];
    if (cnt[w] < NREAD * 0.5) break;         /* not a sample-rate word */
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
  const int SW = 954, SH = 720;                 /* 636*1.5, 480*1.5 */
  struct fb_var_screeninfo v; if (ioctl(fbfd, FBIOGET_VSCREENINFO, &v)) return;
  uint32_t *base = fb + (size_t)v.yoffset * fb_stride;
  int x0 = (int)(v.xres - SW) / 2, y0 = (int)(v.yres - SH) / 2;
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
    for (int k = 0; k < 2048; k++) { tap_read(addr, chain_b, width16, &i8, &q8); buf[2 * k] = i8; buf[2 * k + 1] = q8; }
    fwrite(buf, 2, 2048, f); n += 2048;
  }
  fseek(f, 12, SEEK_SET); fwrite(&n, 4, 1, f); fclose(f);
  fprintf(stderr, "rec: %u samples at %.2f M/s -> %s\n", n, fs / 1e6, path);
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
    fprintf(stderr, "usage: iqrecv probe|live|rec [options]\n"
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
  else if (!strcmp(cmd, "live")) rc = cmd_live(addr, chain_b, width16, seconds, use_fb);
  else if (!strcmp(cmd, "rec")) {
    if (!rec_path) { fprintf(stderr, "rec needs a file\n"); rc = 2; }
    else rc = cmd_rec(rec_path, addr, chain_b, width16, seconds);
  } else rc = 2;
  restore();
  fprintf(stderr, "iqrecv: registers restored\n");
  return rc;
}
