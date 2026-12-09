/* bbw OFF [VALUE]: read (and optionally write) one 32-bit word of the baseband block at 0x60680000. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
int main(int c, char **v) {
  if (c < 2) { fprintf(stderr, "usage: bbw OFF [VALUE]\n"); return 2; }
  uint32_t off = strtoul(v[1], 0, 0) & 0xffc;
  /* 0x040-0x05f (frame program) halts the frame engine until a power-cycle; 0x1f8 is never touched */
  if (off >= 0x800 || off == 0x1f8 || (c > 2 && off >= 0x040 && off < 0x060)) { fprintf(stderr, "refused offset %03x\n", off); return 1; }
  int fd = open("/dev/mem", O_RDWR | O_SYNC); if (fd < 0) return 1;
  volatile uint32_t *m = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x60680000); if (m == MAP_FAILED) return 1;
  uint32_t before = m[off / 4];
  if (c > 2) { m[off / 4] = strtoul(v[2], 0, 0); printf("%03x %08x -> %08x\n", off, before, m[off / 4]); }
  else printf("%03x %08x\n", off, before);
  return 0;
}
