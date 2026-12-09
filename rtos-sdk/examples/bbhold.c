/* bbhold in C: the held-receive probe from 2026-12-09 (bbhold.S), as an SDK example.
 * After rf8003s_init succeeds, a 2.5 s timer runs 6 passes with IRQ/FIQ masked:
 * watch all 512 BB words 128x, then 2048 back-to-back reads of 5 addresses.
 * Output layout matches work/rtos-exp/probe/bbhold.S, so the same analysis applies. */
#include "rtos.h"
#include "bb.h"

#define PASSES 6
struct pass {
    uint32_t t_start[2], t_watch[2], t_caps[2], t_spin[2];      /* cntvct lo/hi */
    uint32_t cap_addr[5], pad[51];
    struct { uint32_t first, last, changes, toggle; } w[512];   /* +0x100 */
    uint32_t pad2[(0x2400 - 0x100 - 512 * 16) / 4];
    uint32_t cap[5][2048];                                        /* +0x2400 */
};
struct out { uint32_t pad[16], magic, state; osTimerId_t timer; uint32_t passes, start_rc; };
#define OUT  ((volatile struct out *)SDK_OUT)
#define PASS(p) ((struct pass *)(SDK_OUT + 0x1000 + (p) * 0x10000))
_Static_assert(sizeof(struct pass) <= 0x10000, "pass too big");
_Static_assert(__builtin_offsetof(struct pass, w) == 0x100, "layout");
_Static_assert(__builtin_offsetof(struct pass, cap) == 0x2400, "layout");

static void stamp(uint32_t *t) { uint64_t v = cntvct(); t[0] = (uint32_t)v; t[1] = (uint32_t)(v >> 32); }

static void cb(void *arg) {
    (void)arg;
    uint32_t n = OUT->passes;
    if (n >= PASSES) return;
    struct pass *P = PASS(n);
    uint32_t f = irq_save();
    stamp(P->t_start);
    if (n >= 3) for (int i = 0; i < 200000; i++) (void)mmio_rd(BB(0));
    stamp(P->t_spin);
    unsigned best = 0;
    for (unsigned i = 0; i < 512; i++) {
        uint32_t a = BB(4 * i), first = mmio_rd(a), last = first, ch = 0, tg = 0;
        for (int k = 0; k < 127; k++) { uint32_t v = mmio_rd(a); ch += v != last; last = v; tg |= v ^ first; }
        P->w[i].first = first; P->w[i].last = last; P->w[i].changes = ch; P->w[i].toggle = tg;
        if (ch > P->w[best].changes) best = i;
    }
    stamp(P->t_watch);
    const uint32_t caps[5] = { BB(0x4a4), BB(0x4a8), BB(0x528), BB(0x408), BB(4 * best) };
    for (int k = 0; k < 5; k++) {
        P->cap_addr[k] = caps[k];
        for (int i = 0; i < 2048; i++) P->cap[k][i] = mmio_rd(caps[k]);
    }
    stamp(P->t_caps);
    irq_restore(f);
    OUT->passes = n + 1;
    dcache_clean(P, sizeof *P);
    dcache_clean((void *)OUT, sizeof *OUT);
}

/* rf8003s_init's success return (ldm sp,{r4-r7,fp,sp,pc}) */
static void on_rf_ready(struct sdk_regs *r) {
    (void)r;
    if (OUT->magic == 0x31484242u) return;          /* 'BBH1': armed already this boot */
    OUT->magic = 0x31484242u;
    OUT->passes = 0;
    OUT->timer = osTimerNew(cb, osTimerPeriodic, 0, 0);
    OUT->state = OUT->timer ? 1 : 0xee;
    if (OUT->timer) OUT->start_rc = osTimerStart(OUT->timer, 2500);
    dcache_clean((void *)OUT, sizeof *OUT);
}
CALL_BEFORE(0x8a096544, on_rf_ready);
