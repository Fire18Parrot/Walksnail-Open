/* erate: can the baseband's own detectors be made to update faster than the AGC?
 *
 *   rtcmd sdk_erate [WORD] [MS] [DUR] [NOCHG]
 *
 * The AGC gain words update every ~5.33 us (256 samples at 48 MHz) and no register changes
 * that.  The frequency sweep has its own detector: the energy word 0x528, with a programmable
 * step duration 0xb0 (low 16 bits, x0.16 us) and measurement time 0xb4.  The earlier work only
 * ever *stretched* those.  This shortens them and polls the detector at full rate to see
 * whether it becomes a fast scalar sample stream (a power/FM detector at >100 kS/s would be
 * several times the AGC's 12 samples per TV line).
 *
 * Records the poll stream (time, value) of the chosen word to SDK_OUT for the host to analyse.
 */
#include "rtos.h"
#include "bb.h"

#define NMAX 20000
struct erate_out {
  uint32_t magic, seq, word, ms, dur, n, changes, tick_per_ms;
  uint32_t v0, vmin, vmax, first_t, last_t, err, saved_b0, saved_b4;
  uint32_t t[NMAX];
  uint32_t v[NMAX];
};
#define OUT ((struct erate_out *)SDK_OUT)

static uint32_t seq;

static int erate(char *out, size_t len, const char *cmd) {
  (void)out; (void)len;
  struct erate_out *o = OUT;
  uint32_t word = cli_u32(cmd, 1, 0x528) & 0x7fc;
  uint32_t ms = cli_u32(cmd, 2, 20);
  uint32_t dur = cli_u32(cmd, 3, 0x10);
  int nochg = 0;
  for (int i = 4; cli_arg(cmd, i, 0); i++) {
    const char *a = cli_arg(cmd, i, 0);
    if (a[0] == 'n' && a[1] == 'o') nochg = 1;
  }
  if (ms < 1 || ms > 200) { log_printf(3, "sdk_erate: MS 1-200\n"); return 0; }
  const uint32_t tpm = 252000;
  o->magic = 0x45524154; o->seq = ++seq; o->word = word; o->ms = ms; o->dur = dur; o->tick_per_ms = tpm;

  uint32_t f = irq_save();
  uint32_t lo = mmio_rd(BB(0x0d8));
  o->saved_b0 = mmio_rd(BB(0x0b0));
  o->saved_b4 = mmio_rd(BB(0x0b4));
  mmio_wr(BB(0x0d8), 0x8888c862u);                 /* hold the receiver on the analog VTX */
  if (!nochg && dur) {
    mmio_wr(BB(0x0b0), (o->saved_b0 & 0xffff0000u) | (dur & 0xffffu));
    mmio_wr(BB(0x0b4), (o->saved_b4 & 0xffff0000u) | (dur & 0xffffu));
  }
  volatile uint32_t *w = (volatile uint32_t *)(uintptr_t)BB(word);
  uint32_t n = 0, ch = 0, v0 = 0, vmin = 0xffffffffu, vmax = 0, last = 0;
  uint64_t t0 = cntvct(), end = t0 + (uint64_t)ms * tpm;
  while (cntvct() < end && n < NMAX) {
    uint32_t v = *w;
    uint64_t t = cntvct();
    if (n == 0) { v0 = last = v; }
    else if (v != last) { ch++; last = v; }
    if (n < NMAX) { o->t[n] = (uint32_t)(t - t0); o->v[n] = v; }
    if (v < vmin) vmin = v;
    if (v > vmax) vmax = v;
    n++;
  }
  uint64_t t1 = cntvct();
  mmio_wr(BB(0x0b0), o->saved_b0);
  mmio_wr(BB(0x0b4), o->saved_b4);
  mmio_wr(BB(0x0d8), lo);
  irq_restore(f);
  o->n = n; o->changes = ch; o->v0 = v0; o->vmin = vmin; o->vmax = vmax;
  o->first_t = (uint32_t)(t0 - t0); o->last_t = (uint32_t)(t1 - t0);
  dcache_clean(o, 0x40 + 8 * n);
  log_printf(3, "sdk_erate #%u: %03x %u reads in %u ms, %u changes, min %08x max %08x, dur %03x\n",
             seq, word, n, ms, ch, vmin, vmax, dur);
  return 0;
}

CLI_COMMAND("sdk_erate", "sdk_erate [WORD] [MS] [DUR]: poll a detector while shortening the sweep", erate);
