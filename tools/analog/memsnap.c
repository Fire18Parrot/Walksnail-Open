/* memsnap ADDR LEN N GAP_MS: N snapshots of LEN bytes of physical memory at ADDR (read-only),
 * GAP_MS apart, to stdout. Each record: u64 CNTVCT tick, then LEN bytes. Used to look at the baseband's
 * decoder DMA buffers. 0x30xxxxxx is on-chip memory, NOT DDR: a 2 MiB read from 0x30100000 hung the whole SoC
 * (2026-12-10). Allowed: 0x30140000-0x301cffff only, the SRAM the RTOS itself assigns to the HARQ and
 * de-interleave buffers in its modes (phy_sys_config_init: harq 0x30140000, dtintlv 0x30170000 / 0x301b0000,
 * harq 0x301d0000 in another mode). */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
int main(int argc, char **argv) {
  if (argc != 5) { fprintf(stderr, "usage: memsnap ADDR LEN N GAP_MS\n"); return 2; }
  unsigned long a = strtoul(argv[1], 0, 0), len = strtoul(argv[2], 0, 0); int n = atoi(argv[3]), gap = atoi(argv[4]);
  int ok = len && a >= 0x30140000 && a + len <= 0x301d0000;
  if (!ok || (a & 0xfff)) { fprintf(stderr, "refused (only 0x30140000-0x301cffff)\n"); return 2; }
  int fd = open("/dev/mem", O_RDONLY | O_SYNC); if (fd < 0) { perror("/dev/mem"); return 1; }
  volatile uint32_t *p = mmap(0, len, PROT_READ, MAP_SHARED, fd, a); if (p == MAP_FAILED) { perror("mmap"); return 1; }
  uint32_t *buf = malloc(len);
  for (int i = 0; i < n; i++) {
    uint64_t t = cntvct();
    for (unsigned long k = 0; k < len / 4; k++) buf[k] = p[k];
    fwrite(&t, 8, 1, stdout); fwrite(buf, 1, len, stdout);
    if (gap > 0) { struct timespec ts = { gap / 1000, (gap % 1000) * 1000000L }; nanosleep(&ts, 0); }
  }
  return 0;
}
