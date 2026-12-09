/* Smallest live patch: proves the live-load path end to end.
 *   rtcmd sdk_ping              -> log: build id and the CPU counter
 *   rtcmd sdk_peek ADDR [N]     -> log N words (default 4, max 64) and copy them to SDK_OUT
 * Load with `make EX=peek live`, copy build/peek.live.sh to the goggles, run it, watch ar_logcat. */
#include "rtos.h"

extern const uint32_t sdk_build_id;
static uint32_t pings;            /* .bss: proves sdk_runtime_init ran */

static int ping(char *out, size_t len, const char *cmd) {
  (void)out; (void)len; (void)cmd;
  uint64_t t = cntvct();
  log_printf(3, "sdk_ping %u build %x cntvct %x%08x\n", ++pings, sdk_build_id, (uint32_t)(t >> 32), (uint32_t)t);
  return 0;
}

static int peek(char *out, size_t len, const char *cmd) {
  (void)out; (void)len;
  uint32_t a = cli_u32(cmd, 1, 0) & ~3u, n = cli_u32(cmd, 2, 4);
  if (!a) { log_printf(3, "usage: sdk_peek ADDR [N]\n"); return 0; }
  if (n > 64) n = 64;
  volatile uint32_t *o = (volatile uint32_t *)SDK_OUT;
  o[0] = 0x4b454550; o[1] = a; o[2] = n;              /* 'PEEK' */
  for (uint32_t i = 0; i < n; i++) {
    uint32_t v = mmio_rd(a + 4 * i);
    o[3 + i] = v;
    log_printf(3, "sdk_peek %08x: %08x\n", a + 4 * i, v);
  }
  dcache_clean((const void *)SDK_OUT, 12 + 4 * n);    /* so Linux memtool sees it */
  return 0;
}

CLI_COMMAND("sdk_ping", "sdk_ping: live patch alive check", ping);
CLI_COMMAND("sdk_peek", "sdk_peek ADDR [N]: log N words at ADDR", peek);
