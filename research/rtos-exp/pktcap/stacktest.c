/* stacktest IN OUT: host check of stack.h. IN: records (i32 field, i16 row, f32 x, f32 u) in time order.
 * OUT: per closed field: i32 field, i32 parity, f32 dy, f32 dx, f32 conf, f32 lost, f32 nreset, f32 sigma,
 * then 240x192 f32 estimate (SNONE = no data). Env: LAM CMAX K KEEP CMIN LAMBAD */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "stack.h"
static void envf(const char *n, float *v) { if (getenv(n)) *v = atof(getenv(n)); }
int main(int c, char **v) {
  if (c < 3) return 2;
  FILE *f = fopen(v[1], "rb"), *o = fopen(v[2], "wb"); if (!f || !o) return 1;
  envf("LAM", &st_lam); envf("CMAX", &st_cmax); envf("K", &st_k); envf("KEEP", &st_keep); envf("CMIN", &st_cmin); envf("LAMBAD", &st_lam_bad); envf("LOSTR", &st_lostr); if (getenv("EDGE")) st_edgelost = atoi(getenv("EDGE")); if (getenv("ADAPT")) st_adapt = atoi(getenv("ADAPT")); envf("CCEN", &st_cc); envf("CEDGE", &st_ce); envf("RISE", &st_rise); envf("VREF", &st_vref); envf("Z0", &st_z0); if (getenv("KAD")) st_kadapt = atoi(getenv("KAD"));
  st_reset(); int32_t g; int16_t row; float x, u; long nf = 0; struct timespec a, b; double tsum = 0;
  while (fread(&g, 4, 1, f) == 1 && fread(&row, 2, 1, f) == 1 && fread(&x, 4, 1, f) == 1 && fread(&u, 4, 1, f) == 1) {
    long pg = st_curg; int pp = st_curp;
    clock_gettime(CLOCK_MONOTONIC, &a);
    int closed = st_push(g, g & 1, row, x, u);
    clock_gettime(CLOCK_MONOTONIC, &b); tsum += (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) * 1e-9;
    if (closed) {
      int32_t hdr[2] = { (int32_t)pg, pp }; float ex[4] = { st_conf, (float)st_lost, (float)st_nres, st_ratio };
      fwrite(hdr, 4, 2, o); fwrite(st_d, 4, 2, o); fwrite(ex, 4, 4, o); fwrite(st_out[pp], 4, SHF * SWF, o); nf++;
    }
  }
  fprintf(stderr, "%ld fields, %.2f ms per field, wf %.3f sigma %.3f noise %.3f capmean %.1f\n", nf, tsum * 1e3 / (nf ? nf : 1), st_wf, st_sigma, st_noise, st_capmean);
  return 0;
}
