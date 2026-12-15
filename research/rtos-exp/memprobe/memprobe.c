/* memprobe START END STRIDE [NW]: for each address, print "@addr" (flushed) BEFORE touching it, then a child
 * pinned to CPU 2 maps the page and reads NW words (default 16) twice, ~1 ms apart. The parent waits up to 2 s.
 * Output per address: values, "abort sig N" (bus error in the child only), or "stall" (child never returned;
 * the core is probably wedged - stop). Read-only. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
int main(int c, char **v) {
  if (c < 4) return 2;
  uint64_t a = strtoull(v[1], 0, 0), e = strtoull(v[2], 0, 0), st = strtoull(v[3], 0, 0); int nw = c > 4 ? atoi(v[4]) : 16;
  setvbuf(stdout, 0, _IONBF, 0);
  for (; a < e; a += st) {
    printf("@%08llx ", (unsigned long long)a);
    int pf[2]; pipe(pf);
    pid_t p = fork();
    if (!p) {
      cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(2, &cs); sched_setaffinity(0, sizeof cs, &cs);
      int fd = open("/dev/mem", O_RDONLY | O_SYNC); if (fd < 0) _exit(3);
      uint64_t pg = a & ~0xfffull;
      volatile uint32_t *m = mmap(0, 0x1000, PROT_READ, MAP_SHARED, fd, pg); if (m == MAP_FAILED) _exit(4);
      volatile uint32_t *w = m + ((a & 0xfff) / 4);
      uint32_t r1[64], r2[64]; if (nw > 64) nw = 64; if ((a & 0xfff) + nw * 4 > 0x1000) nw = (0x1000 - (a & 0xfff)) / 4;
      for (int i = 0; i < nw; i++) r1[i] = w[i];
      usleep(1000);
      for (int i = 0; i < nw; i++) r2[i] = w[i];
      char buf[64 * 20]; int n = 0, nz = 0, ch = 0;
      for (int i = 0; i < nw; i++) { if (r1[i]) nz++; if (r1[i] != r2[i]) ch++; }
      n += sprintf(buf + n, "ok nz %d chg %d :", nz, ch);
      for (int i = 0; i < nw && i < 8; i++) n += sprintf(buf + n, " %08x", r1[i]);
      write(pf[1], buf, n); _exit(0);
    }
    close(pf[1]);
    int s = 0; struct timespec t0, t; clock_gettime(CLOCK_MONOTONIC, &t0); pid_t r = 0;
    for (;;) { r = waitpid(p, &s, WNOHANG); if (r) break; clock_gettime(CLOCK_MONOTONIC, &t); if (t.tv_sec - t0.tv_sec >= 2) break; usleep(2000); }
    char buf[2048]; int n = read(pf[0], buf, sizeof buf - 1); close(pf[0]);
    if (!r) { printf("stall\n"); kill(p, SIGKILL); return 1; }
    if (WIFSIGNALED(s)) printf("abort sig %d\n", WTERMSIG(s));
    else if (n > 0) { buf[n] = 0; printf("%s\n", buf); } else printf("exit %d\n", WEXITSTATUS(s));
  }
  return 0;
}
