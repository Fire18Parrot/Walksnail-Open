/* bbrate MS [PIN]: how fast does each baseband register change? Read-only except the RX LO slot 0x0d8, which is
 * pinned to PIN (if given) during the run and restored at exit.
 * Phase 1 (MS ms): sweeps all 512 words of 0x000-0x7fc repeatedly; per word prints change count, change rate and
 *   up to 4 distinct values seen, for every word that changed.
 * Phase 2 (MS ms): tight poll of the WATCH list (env, "off,off,..", default 0x460,0x464,0x468,0x46c) with change
 *   timestamps; prints per word the change count, median/min interval in us and the first values. */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static volatile uint32_t *bb; static uint32_t pin, orig_d8; static int pinned;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
static void on_sig(int s) { if (pinned) bb[0xd8 / 4] = orig_d8; _exit(128 + s); }
static int cmpd(const void *a, const void *b) { double x = *(double *)a, y = *(double *)b; return x < y ? -1 : x > y; }
int main(int c, char **v) {
  unsigned ms = c > 1 ? strtoul(v[1], 0, 0) : 200;
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) { perror("/dev/mem"); return 1; }
  bb = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (bb == MAP_FAILED) { perror("mmap"); return 1; }
  signal(SIGTERM, on_sig); signal(SIGINT, on_sig); signal(SIGHUP, on_sig);
  orig_d8 = bb[0xd8 / 4];
  if (c > 2) { pin = strtoul(v[2], 0, 0); pinned = 1; double e = now() + 300000; while (now() < e) bb[0xd8 / 4] = pin; }
  /* phase 1 */
  static uint32_t last[512], vals[512][4]; static unsigned nch[512], nv[512]; unsigned passes = 0;
  for (int i = 0; i < 512; i++) { last[i] = bb[i]; vals[i][0] = last[i]; nv[i] = 1; }
  double t0 = now(), end = t0 + ms * 1000.0;
  while (now() < end) {
    for (int i = 0; i < 512; i++) {
      if (pinned && i == 0xd8 / 4) { bb[i] = pin; continue; }
      uint32_t x = bb[i];
      if (x != last[i]) { nch[i]++; last[i] = x; int f = 0; for (unsigned k = 0; k < nv[i]; k++) f |= vals[i][k] == x; if (!f && nv[i] < 4) vals[i][nv[i]++] = x; }
    }
    passes++;
  }
  double dt = (now() - t0) / 1e6;
  printf("phase1: %u passes in %.3f s (%.1f us per pass)\n", passes, dt, dt * 1e6 / passes);
  for (int i = 0; i < 512; i++) if (nch[i] && i != 0xd8 / 4) {
    printf("%03x changes %6u  %8.1f /s ", i * 4, nch[i], nch[i] / dt);
    for (unsigned k = 0; k < nv[i]; k++) printf(" %08x", vals[i][k]); printf("%s\n", nch[i] >= passes / 2 ? "  (changes ~every pass: faster than sweep)" : "");
  }
  /* phase 2 */
  unsigned wl[16], nw = 0; char *w = getenv("WATCH"); if (!w) w = "0x460,0x464,0x468,0x46c";
  for (char *t = w; *t && nw < 16; ) { wl[nw++] = strtoul(t, &t, 0) & 0x7fc; while (*t == ',') t++; }
  enum { MAXC = 200000 }; static double ts[16][MAXC / 16]; static uint32_t fv[16][6]; unsigned cnt[16] = {0}, reads = 0; uint32_t lw[16];
  for (unsigned k = 0; k < nw; k++) lw[k] = bb[wl[k] / 4];
  t0 = now(); end = t0 + ms * 1000.0;
  while (1) {
    double t = now(); if (t > end) break;
    if (pinned) bb[0xd8 / 4] = pin;
    for (unsigned k = 0; k < nw; k++) { uint32_t x = bb[wl[k] / 4]; if (x != lw[k]) { lw[k] = x; if (cnt[k] < 6) fv[k][cnt[k]] = x; if (cnt[k] < MAXC / 16) ts[k][cnt[k]] = t; cnt[k]++; } }
    reads++;
  }
  dt = (now() - t0) / 1e6;
  printf("phase2: %u polls in %.3f s (%.2f us per poll of %u words)\n", reads, dt, dt * 1e6 / reads, nw);
  for (unsigned k = 0; k < nw; k++) {
    printf("%03x changes %u (%.1f /s)", wl[k], cnt[k], cnt[k] / dt);
    unsigned n = cnt[k] < MAXC / 16 ? cnt[k] : MAXC / 16;
    if (n > 2) { static double iv[MAXC / 16]; for (unsigned j = 1; j < n; j++) iv[j - 1] = ts[k][j] - ts[k][j - 1];
      qsort(iv, n - 1, sizeof *iv, cmpd); printf("  interval median %.1f us min %.1f us", iv[(n - 1) / 2], iv[0]); }
    printf("  now %08x first:", lw[k]); for (unsigned j = 0; j < cnt[k] && j < 6; j++) printf(" %08x", fv[k][j]); printf("\n");
  }
  if (pinned) bb[0xd8 / 4] = orig_d8;
  return 0;
}
