/* tapsw: look for an undocumented sample path by flipping baseband control bits while
 * watching whether any register becomes live.
 *
 *   rtcmd sdk_tapsw [LO HI] [NOPIN]
 *
 * The earlier sweeps (analysis/rtos-iq-hunt.md) flipped these bits and timed the AGC, so a
 * bit that routed ADC samples to a register would have looked like "no change".  This one
 * flips one bit, waits, takes several whole-block passes and asks a different question:
 * did any word start changing *on every pass* (a sample-rate tap)?  The known-live AGC
 * words are ignored.  Everything is restored; the LO is pinned so the receiver sits on the
 * signal.  Aborts if the gain loop dies (a dead radio would make every trial meaningless).
 *
 * Results: SDK_OUT (struct tapsw_out) and the RTOS log.
 */
#include "rtos.h"
#include "bb.h"

#define NW 512
#define NPASS 3
#define MAXHIT 24

struct tapsw_out {
  uint32_t magic, seq, lo, hi, trials, hits, dead, err, pin, pad0;
  uint32_t t0[2], t1[2], tick_per_ms;
  struct { uint32_t off, bit, chg, first, last; } hit[MAXHIT];
  uint32_t s_chg[NW];        /* final-pass change counts, for context */
  uint32_t s_last[NW];
};
#define OUT ((struct tapsw_out *)SDK_OUT)

static uint32_t seq;
static const uint16_t known[] = { 0x408, 0x40c, 0x410, 0x608, 0x60c, 0x610, 0x464, 0x664 };

static int is_known(uint32_t off) {
  for (unsigned k = 0; k < sizeof known / sizeof known[0]; k++) if (known[k] == off) return 1;
  return 0;
}

/* one baseband word is not safe to touch at all */
static int refuse(uint32_t off, uint32_t bit) {
  if (off < 0x004 || off > 0x7fc || (off & 3)) return 1;
  if ((off & 0xff) == 0) return 1;                 /* 0x?00: page headers, alias the control register */
  if (off >= 0x040 && off <= 0x05f) return 1;      /* frame program: halts the engine */
  if (off == 0x1f8 || off == 0x0f8 || off == 0x0d8) return 1;
  if (off == 0x104 && bit == 0) return 1;          /* kills the gain loop until power-cycle */
  if (off == 0x100 && (bit == 0 || bit == 1 || bit == 2 || bit == 4 || bit == 19)) return 1;
  if (off == 0x150 && bit == 31) return 1;         /* freezes the radio if held */
  if (off == 0x370 && bit == 0) return 1;          /* freezes the SoC */
  return 0;
}

/* The gain loop only runs during the receive slot (~70 % of a 7 ms frame), so a watch must
 * span a whole frame: three block passes with a few ms between them.  A sample tap changes
 * on every pass; the AGC changes on most.  */
static void delay_us(uint32_t us) {
  uint64_t end = cntvct() + (uint64_t)us * 252u;      /* CNTVCT ~252 MHz */
  while (cntvct() < end) {}
}

static uint32_t passes(uint32_t last[NW], uint32_t chg[NW]) {
  uint32_t prev[NW];
  for (int i = 0; i < NW; i++) { prev[i] = mmio_rd(BB_BASE + 4u * i); chg[i] = 0; }
  for (int p = 0; p < NPASS; p++) {
    for (int i = 0; i < NW; i++) {
      uint32_t v = mmio_rd(BB_BASE + 4u * i);
      chg[i] += v != prev[i];
      prev[i] = v;
    }
    delay_us(3000);
  }
  for (int i = 0; i < NW; i++) last[i] = prev[i];
  uint32_t n = 0;
  for (int i = 0; i < NW; i++) n += chg[i] >= NPASS - 1;
  return n;
}

static int tapsw(char *out, size_t len, const char *cmd) {
  (void)out; (void)len;
  struct tapsw_out *o = OUT;
  uint32_t lo = cli_u32(cmd, 1, 0x100), hi = cli_u32(cmd, 2, 0x3fc);
  int nopin = 0;
  for (int i = 3; cli_arg(cmd, i, 0); i++) {
    const char *a = cli_arg(cmd, i, 0);
    if (a[0] == 'n' && a[1] == 'o') nopin = 1;
  }
  if (lo < 0x004 || hi > 0x7fc || lo > hi) { log_printf(3, "sdk_tapsw: bad range\n"); return 0; }
  const uint32_t tpm = 252000;
  o->magic = 0x57535054; o->seq = ++seq; o->lo = lo; o->hi = hi; o->tick_per_ms = tpm;
  o->dead = 0;

  uint32_t lo_saved = mmio_rd(BB(0x0d8));
  o->pin = lo_saved;
  static uint32_t chg[NW], last[NW];
  o->hits = 0; o->trials = 0; o->dead = 0;
  uint32_t deadrun = 0;

  for (uint32_t off = lo; off <= hi && !o->dead; off += 4) {
    for (uint32_t bit = 0; bit < 32; bit++) {
      if (refuse(off, bit)) continue;
      uint32_t f = irq_save();                        /* freeze the firmware for one trial */
      if (!nopin) mmio_wr(BB(0x0d8), 0x8888c862u);    /* hold the receiver on the analog VTX */
      uint32_t orig = mmio_rd(BB(off));
      mmio_wr(BB(off), orig ^ (1u << bit));
      delay_us(100);
      passes(last, chg);
      mmio_wr(BB(off), orig);
      if (!nopin) mmio_wr(BB(0x0d8), lo_saved);
      irq_restore(f);
      o->trials++;
      deadrun = (chg[0x408 / 4] == 0) ? deadrun + 1 : 0;   /* no AGC change over a whole frame */
      if (deadrun >= 3) { o->dead = 1; break; }
      for (int i = 0; i < NW; i++)
        if (chg[i] >= NPASS && !is_known(4u * i)) {          /* every pass: sample-rate or a counter */
          if (o->hits < MAXHIT) {
            o->hit[o->hits].off = 4u * i; o->hit[o->hits].bit = bit;
            o->hit[o->hits].chg = chg[i]; o->hit[o->hits].first = orig; o->hit[o->hits].last = last[i];
            o->hits++;
          }
          log_printf(3, "sdk_tapsw: %03x bit %u -> %03x live %u/%u\n", off, bit, 4u * i, chg[i], NPASS);
        }
    }
  }
  for (int i = 0; i < NW; i++) { o->s_chg[i] = chg[i]; o->s_last[i] = last[i]; }
  o->err = 0;
  dcache_clean(o, sizeof *o);
  log_printf(3, "sdk_tapsw #%u: %u trials over %03x-%03x, %u hits, dead %u\n",
             seq, o->trials, lo, hi, o->hits, o->dead);
  for (uint32_t i = 0; i < o->hits; i++)
    log_printf(3, "sdk_tapsw   %03x (after bit %u) changed %u/%u\n", o->hit[i].off, o->hit[i].bit, o->hit[i].chg, NPASS);
  return 0;
}

CLI_COMMAND("sdk_tapsw", "sdk_tapsw [LO HI] [nopin]: flip bits, find a new sample-rate word", tapsw);
