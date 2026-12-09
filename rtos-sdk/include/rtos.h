/* rtos-sdk: write C patches for the Walksnail V1 goggle A7 RTOS (FreeRTOS 9 + CMSIS-RTOS2).
 * Firmware functions are called at their real addresses: ld/symbols.ld defines them.
 * Code runs from the cave in the RTOS text (read-only, executable); .data/.bss live in RAM.
 * Only integer code: build with -mgeneral-regs-only (FreeRTOS tasks may not own an FPU context). */
#pragma once
#include <stdint.h>
#include <stddef.h>

/* ---- CMSIS-RTOS2 (addresses verified on stock 0x8a000000-based image) ---- */
typedef void *osTimerId_t;
typedef void (*osTimerFunc_t)(void *arg);
enum { osTimerOnce = 0, osTimerPeriodic = 1 };
osTimerId_t osTimerNew(osTimerFunc_t func, int type, void *arg, const void *attr);
int osTimerStart(osTimerId_t t, uint32_t ticks);   /* ticks are ms */
int osTimerStop(osTimerId_t t);

/* ---- firmware services ---- */
void *malloc(size_t n);
int log_printf(int level, const char *fmt, ...);   /* level 3 = always */
uint32_t bb_read32(uint32_t addr);
void bb_write32(uint32_t addr, uint32_t val);
int rf_read(int chip_select, int reg, uint8_t *out); /* RF8003S over SPI; selects 5 and 7 */

/* ---- hooks: the patch tool reads this section and wires them in ---- */
struct sdk_regs { uint32_t apsr, r[13], lr; };       /* as saved by a CALL_BEFORE trampoline */
struct sdk_hook { uint32_t addr, kind; void *fn; };
enum { SDK_CALL_BEFORE = 1, SDK_REPLACE = 2 };
#define SDK_HOOK_(n, a, k, f) \
  static const struct sdk_hook __attribute__((used, section(".sdk_hooks"))) n = { (a), (k), (void *)(f) }
#define SDK_CAT2(a,b) a##b
#define SDK_CAT(a,b) SDK_CAT2(a,b)
/* Run fn(struct sdk_regs *) before the instruction at addr (which must not use pc). */
#define CALL_BEFORE(addr, fn) SDK_HOOK_(SDK_CAT(sdk_hook_, __LINE__), addr, SDK_CALL_BEFORE, fn)
/* Replace the whole firmware function at addr with fn (same calling convention). */
#define REPLACE(addr, fn)     SDK_HOOK_(SDK_CAT(sdk_hook_, __LINE__), addr, SDK_REPLACE, fn)

/* ---- helpers ---- */
static inline uint32_t irq_save(void) { uint32_t f; __asm__ volatile("mrs %0, cpsr; cpsid if" : "=r"(f) :: "memory"); return f; }
static inline void irq_restore(uint32_t f) { __asm__ volatile("msr cpsr_c, %0" :: "r"(f) : "memory"); }
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; } /* ~252 MHz */
static inline void dcache_clean(const void *p, size_t n) {
  for (uintptr_t a = (uintptr_t)p & ~63u; a < (uintptr_t)p + n; a += 64) __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(a));
  __asm__ volatile("dsb sy" ::: "memory");
}
static inline uint32_t mmio_rd(uint32_t a) { return *(volatile uint32_t *)a; }
static inline void mmio_wr(uint32_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

/* Scratch output area Linux can read through /dev/mem (memtool): RTOS-reserved, unused DDR. */
#define SDK_OUT 0x8e800000u
