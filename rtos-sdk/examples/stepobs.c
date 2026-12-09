/* stepobs: fenced, held baseband experiments from Linux, live (no reboot).
 *
 *   rtcmd sdk_obs MS [restart] [quiet] [@BASE] [OFF=VAL[/MASK] ...]
 *
 * With IRQ+FIQ masked on the RTOS core (its search cannot step or re-arm the receiver):
 *   1. apply up to 8 masked writes to baseband words OFF (0x004-0x7fc; BB_CTRL reset bits refused),
 *   2. with "restart": run the stock scan-step stop/start sequence at register level
 *      (slave_scan_step_ctl 0x8a06a420 without its board callbacks), so a new frame program is taken,
 *   3. (unless "quiet": then only spin, leaving the bus to Linux) watch 512 words for MS ms (the baseband block, or @BASE: one of the allowed radio-side
 *      windows below) (1-100), then read the most active word 4096x back to back,
 *   4. restore every restart register and written word to its value from before, unmask.
 * Summary goes to the RTOS log (ar_logcat); the full record to SDK_OUT (memtool dump 0x8e800000 0x6100).
 *
 * Experiments this is for (analysis/rtos-iq-hunt.md):
 *   - AnalogAscention-style single measurement step: rtcmd sdk_obs 50 restart 0x118=0x0080183e 0x11c=0
 *   - bit-flip search under hold:                   rtcmd sdk_obs 20 0x2a0=0x1/0x1                       */
#include "rtos.h"
#include "bb.h"

#define MAXW 8
/* Windows a watch may read: side-effect-free on reads as far as the firmware shows. Not the SPI
 * controller (0x60681000: reading its data register pops the FIFO) and not 0x606a0000 (stalls). */
static const uint32_t bases[] = { 0x60680000u, 0x60640000u, 0x60644000u, 0x60648000u, 0x6064c000u,
                                  0x60620000u };
#define CAPN 4096
struct obs_w { uint32_t off, val, mask, before, readback; };
struct obs_out {
  uint32_t magic, seq, ms, restart, nw, rounds, cap_off, err;      /* 0x00 */
  uint32_t t0[2], t1[2], t2[2], tick_per_ms, pad0;                 /* 0x20: hold start, watch end, capture end */
  struct obs_w w[MAXW];                                            /* 0x40 */
  uint32_t base, pad[7];                                           /* 0xe0 */
  struct { uint32_t first, last, changes, toggle; } s[512];        /* 0x100 */
  uint32_t cap[CAPN];                                              /* 0x2100 */
};
_Static_assert(__builtin_offsetof(struct obs_out, base) == 0xe0, "layout");
_Static_assert(__builtin_offsetof(struct obs_out, s) == 0x100, "layout");
_Static_assert(__builtin_offsetof(struct obs_out, cap) == 0x2100, "layout");
#define OUT ((struct obs_out *)SDK_OUT)
#define W(i) ((volatile uint32_t *)(uintptr_t)(base + 4 * (i)))
enum { E_OK, E_ARGS, E_OFF, E_RESET, E_BASE };

static uint32_t seq;
static const uint16_t restart_regs[] = { 0x070, 0x074, 0x150, 0x210, 0x224, 0x000 };  /* 0x000 restored last */

static void stamp(uint32_t *t) { uint64_t v = cntvct(); t[0] = (uint32_t)v; t[1] = (uint32_t)(v >> 32); }
static void rmw(uint32_t off, uint32_t clr, uint32_t set) { mmio_wr(BB(off), (mmio_rd(BB(off)) & ~clr) | set); }

/* "OFF=VAL[/MASK]" */
static int parse_w(const char *a, int len, struct obs_w *w) {
  char buf[40]; if (len >= (int)sizeof buf) return 0;
  for (int i = 0; i < len; i++) buf[i] = a[i] == '=' || a[i] == '/' ? ' ' : a[i];
  buf[len] = 0;
  if (!cli_arg(buf, 1, 0)) return 0;
  w->off = cli_u32(buf, 0, ~0u); w->val = cli_u32(buf, 1, 0); w->mask = cli_u32(buf, 2, ~0u);
  return cli_arg(buf, 3, 0) == 0;
}

static int obs(char *out, size_t len, const char *cmd) {
  (void)out; (void)len;
  struct obs_out *o = OUT;
  uint32_t ms = cli_u32(cmd, 1, 0), restart = 0, nw = 0, err = E_OK, base = 0x60680000u, quiet = 0;
  struct obs_w w[MAXW];
  int l;
  if (ms < 1 || ms > 1000) err = E_ARGS;
  for (int i = 2; !err && cli_arg(cmd, i, &l); i++) {
    const char *a = cli_arg(cmd, i, &l);
    if (l == 7 && a[0] == 'r' && a[1] == 'e' && a[2] == 's' && a[6] == 't') { restart = 1; continue; }
    if (l == 5 && a[0] == 'q' && a[1] == 'u' && a[4] == 't') { quiet = 1; continue; }
    if (a[0] == '@') {
      char b[16]; if (l > 15) { err = E_ARGS; break; }
      for (int k = 1; k < l; k++) b[k - 1] = a[k];
      b[l - 1] = 0; base = cli_u32(b, 0, 0); err = E_BASE;
      for (unsigned k = 0; k < sizeof bases / sizeof bases[0]; k++) if (base == bases[k]) err = E_OK;
      if (err) break;
      continue;
    }
    if (nw == MAXW || !parse_w(a, l, &w[nw])) { err = E_ARGS; break; }
    if (w[nw].off >= 0x800 || (w[nw].off & 3)) { err = E_OFF; break; }
    if (w[nw].off == 0 && (w[nw].mask & 0x00400003u)) { err = E_RESET; break; }
    nw++;
  }
  o->magic = 0x3153424f; o->seq = ++seq; o->ms = ms; o->restart = restart; o->nw = nw; o->err = err; o->base = base;
  if (err) {
    log_printf(3, "sdk_obs: error %u. usage: sdk_obs MS(1-1000) [restart] [quiet] [@BASE] [OFF=VAL[/MASK]] x<=8, OFF<0x800\n", err);
    dcache_clean(o, 0x40);
    return 0;
  }
  const uint32_t tpm = 252000;                         /* CNTVCT ~252 MHz (bbhold run) */
  o->tick_per_ms = tpm;
  uint32_t saved[6];

  uint32_t f = irq_save();
  stamp(o->t0);
  for (uint32_t i = 0; i < nw; i++) {
    w[i].before = mmio_rd(BB(w[i].off));
    mmio_wr(BB(w[i].off), (w[i].before & ~w[i].mask) | (w[i].val & w[i].mask));
    w[i].readback = mmio_rd(BB(w[i].off));
  }
  if (restart) {
    for (int i = 0; i < 6; i++) saved[i] = mmio_rd(BB(restart_regs[i]));
    rmw(0x000, 1u << 2, 0); rmw(0x070, 0xff000000u, 0); rmw(0x074, 0xff00, 0x8700); rmw(0x224, 0, 0x80);
    rmw(0x210, 0x40, 0); rmw(0x000, 1u << 23, 0); rmw(0x150, 1u << 31, 0); rmw(0x000, 1u << 27, 0);
    rmw(0x000, 1u << 31, 0);                           /* step stopped */
    rmw(0x224, 0x80, 0); rmw(0x000, 0, 1u << 2); rmw(0x000, 0, 1u << 23);   /* step started */
  }
  for (int i = 0; i < 512; i++) { uint32_t v = *W(i); o->s[i].first = o->s[i].last = v; o->s[i].changes = o->s[i].toggle = 0; }
  uint64_t end = cntvct() + (uint64_t)ms * tpm;
  uint32_t rounds = 0;
  if (quiet) while (cntvct() < end) rounds++;          /* hold only: leave the bus to Linux */
  else do {
    for (int i = 0; i < 512; i++) {
      uint32_t v = *W(i);
      o->s[i].changes += v != o->s[i].last; o->s[i].toggle |= v ^ o->s[i].first; o->s[i].last = v;
    }
    rounds++;
  } while (cntvct() < end);
  stamp(o->t1);
  uint32_t isbb = base == 0x60680000u, best = isbb ? 0x528 / 4 : 0;   /* AGC 0x408-0x410 (+0x200 mirror) are known */
  for (uint32_t i = 0; i < 512; i++) {
    uint32_t off = (4 * i) & 0x1ff;
    if ((isbb && 4 * i >= 0x400 && off >= 0x008 && off <= 0x010) || o->s[i].changes <= o->s[best].changes) continue;
    best = i;
  }
  if (!quiet) for (int k = 0; k < CAPN; k++) o->cap[k] = *W(best);
  stamp(o->t2);
  if (restart) for (int i = 0; i < 6; i++) mmio_wr(BB(restart_regs[i]), saved[i]);
  for (int i = (int)nw - 1; i >= 0; i--) mmio_wr(BB(w[i].off), w[i].before);
  irq_restore(f);

  o->rounds = rounds; o->cap_off = 4 * best;
  for (uint32_t i = 0; i < nw; i++) o->w[i] = w[i];
  uint32_t distinct = 0;                               /* adjacent-distinct values in the capture */
  for (int k = 1; k < CAPN; k++) distinct += o->cap[k] != o->cap[k - 1];
  log_printf(3, "sdk_obs #%u: %u ms held at %08x, %u rounds, restart %u, %u writes\n", seq, ms, base, rounds, restart, nw);
  for (uint32_t i = 0; i < nw; i++)
    log_printf(3, "sdk_obs   wrote %03x: %08x -> %08x (read back %08x), restored\n", w[i].off, w[i].before,
               (w[i].before & ~w[i].mask) | (w[i].val & w[i].mask), w[i].readback);
  int shown = 0;
  for (uint32_t i = 0; i < 512 && shown < 24; i++)
    if (o->s[i].changes) { shown++; log_printf(3, "sdk_obs   %03x changed %u/%u toggled %08x last %08x\n",
                                               4 * i, o->s[i].changes, rounds, o->s[i].toggle, o->s[i].last); }
  log_printf(3, "sdk_obs   capture %03x: %u/%u reads differ from the previous one\n", 4 * best, distinct, CAPN - 1);
  dcache_clean(o, sizeof *o);
  return 0;
}

CLI_COMMAND("sdk_obs", "sdk_obs MS [restart] [OFF=VAL[/MASK] ...]: held, fenced baseband experiment", obs);
