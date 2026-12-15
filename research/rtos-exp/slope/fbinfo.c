#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <time.h>
static inline uint64_t cntvct(void) { uint32_t lo, hi; __asm__ volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi)); return (uint64_t)hi << 32 | lo; }
int main(void) {
  int fd = open("/dev/fb0", O_RDWR); struct fb_var_screeninfo v; struct fb_fix_screeninfo f;
  if (fd < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &f)) { perror("fb"); }
  else printf("xres %u yres %u vxres %u vyres %u yoff %u bpp %u line %u smem %u red %u/%u green %u/%u blue %u/%u transp %u/%u\n", v.xres, v.yres, v.xres_virtual, v.yres_virtual, v.yoffset, v.bits_per_pixel, f.line_length, f.smem_len, v.red.offset, v.red.length, v.green.offset, v.green.length, v.blue.offset, v.blue.length, v.transp.offset, v.transp.length);
  fflush(stdout);
  struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); uint64_t c0 = cntvct();
  for (volatile int i = 0; i < 10000000; i++) ;
  clock_gettime(CLOCK_MONOTONIC, &b); uint64_t c1 = cntvct();
  double dt = (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) * 1e-9;
  printf("cntvct ok: %.3f MHz\n", (c1 - c0) / dt / 1e6);
  return 0;
}
