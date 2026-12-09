/* rxcp in C: replaces the firmware's RX cyclic-prefix setter (BB+0x234[15:14]) so the
 * receiver always uses CP code 0, whatever the firmware asks for. Same effect as the
 * hand-patched rxcp0.img tested on 2026-12-08 (0x60680234 read 0x9551060c).
 * The requested value is counted in .bss, to show writable state working. */
#include "rtos.h"
#include "bb.h"

static uint32_t calls, last_req;

static void set_rx_cp(uint32_t code) {
    calls++; last_req = code;
    mmio_wr(BB_RXCP, mmio_rd(BB_RXCP) & ~0xc000u);       /* force code 0 */
}
REPLACE(0x8a079e14, set_rx_cp);

/* exposed for the test */
uint32_t *rxcp_stats(void) { static uint32_t s[2]; s[0] = calls; s[1] = last_req; return s; }
