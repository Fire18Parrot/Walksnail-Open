/* stack.h: motion-compensated keyframe stacking for the analog picture (shared by avlive and the host test).
 *
 * The gain samples of one field are noisy (per-sample noise about equal to the picture signal) and sparse (~9
 * updates per line). Every field is registered against a running keyframe (accumulators S, C on a 240 x 192 grid);
 * the keyframe is moved by the measured camera motion, decayed by LAM per field, and the field's samples are
 * splatted in. The estimate S/C then averages ~30 fields of samples taken at different positions along the line.
 *
 * Registration: plain cross-correlation of the samples of the last three fields (moved by the predicted velocity)
 * against a horizontally blurred keyframe, over dy -6..6 lines and dx -12..12 fine columns around the prediction;
 * the blanking columns (stationary) are left out. Offline (saved test-card captures, synthetic pans up to 6 fine
 * columns per field) this tracks the motion to +-0.1 line / +-0.4 column and halves the error against an
 * independent capture (0.61 -> 0.33). Pure translation only: roll and zoom are not modelled. */
#include <math.h>
#include <stdint.h>
#include <string.h>

#define SWF 192                       /* fine columns per line */
#define SHF 240                       /* rows per field */
#define SMAX 4096                     /* samples per field (about 2300 in practice) */
#define SX0 0.14f                     /* samples before this line position (blanking) are not stacked */
#define SXR 0.18f                     /* ... nor used for registration */
#define SNONE (-1e30f)
#define SC0F (1.0f / 6.0f)                 /* the picture starts here (avlive draws from SWF / 6) */

struct ssamp { int16_t row; uint16_t x16; float u; };

static float st_lam = 0.97f, st_rad = 5.0f;
static float kS[SHF][SWF], kC[SHF][SWF], kT[SHF][SWF], kT2[SHF][SWF];
static float st_out[2][SHF][SWF];       /* newest estimate after a field of each parity (SNONE: no data) */
static struct ssamp st_f[3][SMAX]; static int st_fn[3]; static long st_fid[3] = { -1000, -1000, -1000 };
static float st_vel[2]; static long st_last = -1; static int st_have;
static float st_d[2];                   /* last measured motion (lines, fine columns per field) */
/* anti-smear limits (all in field-equivalents: wf = mean weight one field adds to a cell of the picture area)
 *  st_cmax  history cap per cell: the newest field is always at least 1/st_cmax of the estimate
 *  st_k     local change reset: where the field's local mean differs from the keyframe by more than st_k sigma
 *           (sigma = per-sample noise, measured every field), that cell's history is cut to st_keep fields
 *  st_cmin  registration confidence (peak height over the spread of the search scores) below which the field
 *           counts as lost tracking: the keyframe decays with st_lam_bad instead of st_lam (0 = start again) */
static float st_cmax = 6.0f, st_k = 4.0f, st_keep = 1.0f, st_cmin = 0.0f, st_lam_bad = 0.3f;
static float st_wf = 0.0f, st_sigma = 0.0f, st_conf = 0.0f, st_lostr = 1.6f, st_ratio = 1.0f; static int st_edgelost = 1, st_edge, st_nres, st_lost;
#define BR 8
#define BC 16
/* adaptive per-pixel history cap (st_adapt = 1, replaces st_cmax and the block reset):
 *  q[y][x]   running residual energy of new samples against the moved keyframe (smoothed over the kernel footprint,
 *            +-2 lines and a few fields; rises fast, falls slowly)
 *  st_noise  noise variance N, from the residual energy of trusted cells (cap near its ceiling, tracking good)
 *  capf      cap in fields: drops at once towards ~1.5 fields where q >> N, rises by st_rise fields per field
 *  ceiling   capm(y, x): st_cc fields at the picture centre rising (elliptically) to st_ce at the edges
 *  frame     lost tracking / search-window edge: every cap to 1.5 fields; camera speed |vel| lowers the ceiling */
static int st_adapt = 0, st_kadapt = 0;   /* st_kadapt: keep the block reset on top of the adaptive cap */
static float st_cc = 6.0f, st_ce = 16.0f, st_rise = 1.0f, st_vref = 8.0f, st_noise = 0.0f, st_z0 = 2.2f;
static float aq[SHF][SWF], acap[SHF][SWF], aT[SHF][SWF];
static float st_capmean;

static void st_reset(void) {
  memset(aq, 0, sizeof aq); for (int y = 0; y < SHF; y++) for (int x = 0; x < SWF; x++) acap[y][x] = 1.5f;
  memset(kS, 0, sizeof kS); memset(kC, 0, sizeof kC); st_vel[0] = st_vel[1] = 0; st_last = -1; st_have = 0;
  for (int k = 0; k < 3; k++) { st_fid[k] = -1000; st_fn[k] = 0; }
  for (int p = 0; p < 2; p++) for (int r = 0; r < SHF; r++) for (int c = 0; c < SWF; c++) st_out[p][r][c] = SNONE;
}

/* bilinear shift of S and C together: out[y][x] = in[y - dy][x - dx], zero outside */
static void st_shift2(float dy, float dx) {
  int iy = (int)floorf(dy), ix = (int)floorf(dx); float fy = dy - iy, fx = dx - ix;
  float w11 = (1 - fy) * (1 - fx), w10 = (1 - fy) * fx, w01 = fy * (1 - fx), w00 = fy * fx;
  memset(kT, 0, sizeof kT); memset(kT2, 0, sizeof kT2);
  /* out[y][x] = w11 a[y-iy][x-ix] + w10 a[y-iy][x-ix-1] + w01 a[y-iy-1][x-ix] + w00 a[y-iy-1][x-ix-1] */
  for (int y = 0; y < SHF; y++) {
    int y1 = y - iy, y0 = y1 - 1;
    int xa = ix + 1 > 0 ? ix + 1 : 0, xb = SWF + ix < SWF ? SWF + ix : SWF;   /* x-ix-1 >= 0 and x-ix < SWF */
    if (y1 >= 0 && y1 < SHF && y0 >= 0) {
      const float *s1 = kS[y1], *s0 = kS[y0], *c1 = kC[y1], *c0 = kC[y0];
      for (int x = xa; x < xb; x++) {
        int q = x - ix;
        kT[y][x] = w11 * s1[q] + w10 * s1[q - 1] + w01 * s0[q] + w00 * s0[q - 1];
        kT2[y][x] = w11 * c1[q] + w10 * c1[q - 1] + w01 * c0[q] + w00 * c0[q - 1];
      }
    }
    /* the one-cell border (partial taps): leave zero, it is refilled by new samples */
  }
  memcpy(kS, kT, sizeof kT); memcpy(kC, kT2, sizeof kT2);
}

/* median of v[0..n) (reorders v): quickselect */
static float st_median(float *v, int n) {
  int lo = 0, hi = n - 1, k = n / 2;
  while (lo < hi) {
    float p = v[(lo + hi) / 2]; int i = lo, j = hi;
    while (i <= j) { while (v[i] < p) i++; while (v[j] > p) j--; if (i <= j) { float t = v[i]; v[i] = v[j]; v[j] = t; i++; j--; } }
    if (k <= j) hi = j; else if (k >= i) lo = i; else break;
  }
  return v[k];
}

/* nearest-cell shift of a per-cell state grid, newly exposed cells set to fill */
static void st_shift1(float (*a)[SWF], float dy, float dx, float fill) {
  int iy = (int)lrintf(dy), ix = (int)lrintf(dx);
  if (!iy && !ix) return;
  for (int y = 0; y < SHF; y++) for (int x = 0; x < SWF; x++) {
    int sy = y - iy, sx = x - ix; aT[y][x] = (sy >= 0 && sy < SHF && sx >= 0 && sx < SWF) ? a[sy][sx] : fill;
  }
  memcpy(a, aT, sizeof aT);
}

/* registration: keyframe estimate blurred along the line, minus its mean, zero where invalid, on a grid padded so
 * that every candidate shift stays inside it (no bounds checks in the inner loop) */
#define PY 16
#define PX 32
#define RMAX 2400                       /* registration samples used (evenly thinned) */
static float kEz[SHF + 2 * PY][SWF + 2 * PX], kEn[SHF + 2 * PY][SWF + 2 * PX];
static int rg_o[3 * SMAX]; static float rg_v[3 * SMAX]; static int rg_n;

static float st_score(int dy, int dx) {
  const int off = dy * (SWF + 2 * PX) + dx; const float *ez = &kEz[0][0] - off, *en = &kEn[0][0] - off;
  float acc = 0, n = 0;
  for (int i = 0; i < rg_n; i++) { int o = rg_o[i]; acc += rg_v[i] * ez[o]; n += en[o]; }
  float nmin = 0.3f * rg_n; return acc / (n > nmin ? n : nmin > 1 ? nmin : 1);
}

static void st_register(long g, float *d) {
  long k = g - st_last; if (k < 1) k = 1;
  float py = st_vel[0] * k, px = st_vel[1] * k; int cy = (int)lrintf(py), cx = (int)lrintf(px);
  d[0] = py; d[1] = px;
  if (cy < -PY + 8 || cy > PY - 8 || cx < -PX + 14 || cx > PX - 14) return;   /* faster than we can search */
  /* keyframe estimate, triangle-blurred along the line (two running boxes of radius R/2) over valid cells */
  memset(kEz, 0, sizeof kEz); memset(kEn, 0, sizeof kEn);
  const int B = (int)(st_rad / 2 + 0.5f), x0 = (int)(SXR * SWF); double em = 0; int ne = 0;
  static float e[SWF], v[SWF], t1[SWF], t2[SWF], ps[SWF + 1], pv[SWF + 1];
  for (int y = 0; y < SHF; y++) {
    for (int x = 0; x < SWF; x++) { int ok = kC[y][x] > 0.5f; v[x] = (float)ok; e[x] = ok ? kS[y][x] / kC[y][x] : 0; }
    for (int pass = 0; pass < 2; pass++) {
      float *a = pass ? t1 : e, *b = pass ? t2 : v;
      ps[0] = pv[0] = 0; for (int x = 0; x < SWF; x++) { ps[x + 1] = ps[x] + a[x]; pv[x + 1] = pv[x] + b[x]; }
      for (int x = 0; x < SWF; x++) {
        int lo = x - B < 0 ? 0 : x - B, hi = x + B + 1 > SWF ? SWF : x + B + 1;
        (pass ? e : t1)[x] = ps[hi] - ps[lo]; (pass ? v : t2)[x] = pv[hi] - pv[lo];
      }
    }
    for (int x = x0; x < SWF; x++) if (v[x] > 0.5f) { float q = e[x] / v[x]; kEz[y + PY][x + PX] = q; kEn[y + PY][x + PX] = 1; em += q; ne++; }
  }
  if (ne < 1000) return;
  em /= ne;
  for (int y = 0; y < SHF; y++) for (int x = x0; x < SWF; x++) if (kEn[y + PY][x + PX] > 0) kEz[y + PY][x + PX] -= (float)em;
  /* samples of fields g, g-1, g-2, moved by the predicted velocity, thinned evenly to RMAX */
  int tot = 0;
  for (int j = 0; j < 3; j++) { long h = g - st_fid[j]; if (h >= 0 && h <= 2) tot += st_fn[j]; }
  int step = tot > RMAX ? (tot + RMAX - 1) / RMAX : 1, cnt = 0;
  rg_n = 0; double vm = 0;
  for (int j = 0; j < 3; j++) {
    long h = g - st_fid[j]; if (h < 0 || h > 2) continue;
    for (int i = 0; i < st_fn[j]; i++) {
      if (cnt++ % step) continue;
      float x = st_f[j][i].x16 / 65536.0f; if (x < SXR) continue;
      int r = (int)lrintf(st_f[j][i].row + st_vel[0] * h) - cy, c = (int)lrintf(x * SWF - 0.5f + st_vel[1] * h) - cx;
      if (r < -PY + 8 + 0 || r >= SHF + PY - 8 || c < -PX + 14 || c >= SWF + PX - 14) continue;
      rg_o[rg_n] = (r + PY) * (SWF + 2 * PX) + (c + PX); rg_v[rg_n] = st_f[j][i].u; vm += rg_v[rg_n]; rg_n++;
    }
  }
  st_conf = 0; st_edge = 0;
  if (rg_n < 200) return;
  vm /= rg_n; for (int i = 0; i < rg_n; i++) rg_v[i] -= (float)vm;
  /* candidates dy -6..6, dx -12..12 around the prediction: coarse 2x2 grid, then hill-climb on the fine grid */
  static float sc[13][25]; static uint8_t done[13][25]; memset(done, 0, sizeof done);
  int by = 0, bx = 0; float best = -1e30f;
  for (int j = 0; j < 13; j += 2) for (int i = 0; i < 25; i += 2) {
    sc[j][i] = st_score(j - 6, i - 12); done[j][i] = 1;
    if (sc[j][i] > best) { best = sc[j][i]; by = j; bx = i; }
  }
  {                                                     /* confidence: peak over the spread of the coarse scores */
    float v[91]; int nv = 0; for (int j = 0; j < 13; j += 2) for (int i = 0; i < 25; i += 2) v[nv++] = sc[j][i];
    for (int a = 1; a < nv; a++) { float x = v[a]; int b = a; while (b > 0 && v[b - 1] > x) { v[b] = v[b - 1]; b--; } v[b] = x; }
    float med = v[nv / 2]; for (int a = 0; a < nv; a++) v[a] = fabsf(v[a] - med);
    for (int a = 1; a < nv; a++) { float x = v[a]; int b = a; while (b > 0 && v[b - 1] > x) { v[b] = v[b - 1]; b--; } v[b] = x; }
    st_conf = (best - med) / (1.4826f * v[nv / 2] + 1e-12f);
  }
  for (int pass = 0; pass < 6; pass++) {
    int moved = 0, oy = by, ox = bx;
    for (int j = oy - 1; j <= oy + 1; j++) for (int i = ox - 1; i <= ox + 1; i++) {
      if (j < 0 || j > 12 || i < 0 || i > 24) continue;
      if (!done[j][i]) { sc[j][i] = st_score(j - 6, i - 12); done[j][i] = 1; }
      if (sc[j][i] > best) { best = sc[j][i]; by = j; bx = i; moved = 1; }
    }
    if (!moved) break;
  }
  st_edge = by == 0 || by == 12 || bx == 0 || bx == 24;
  float sy = 0, sx = 0;
  if (by > 0 && by < 12) {
    if (!done[by - 1][bx]) { sc[by - 1][bx] = st_score(by - 7, bx - 12); done[by - 1][bx] = 1; }
    if (!done[by + 1][bx]) { sc[by + 1][bx] = st_score(by - 5, bx - 12); done[by + 1][bx] = 1; }
    float a = sc[by - 1][bx], b = sc[by + 1][bx], den = a - 2 * best + b; if (den < 0) sy = 0.5f * (a - b) / den;
  }
  if (bx > 0 && bx < 24) {
    if (!done[by][bx - 1]) { sc[by][bx - 1] = st_score(by - 6, bx - 13); done[by][bx - 1] = 1; }
    if (!done[by][bx + 1]) { sc[by][bx + 1] = st_score(by - 6, bx - 11); done[by][bx + 1] = 1; }
    float a = sc[by][bx - 1], b = sc[by][bx + 1], den = a - 2 * best + b; if (den < 0) sx = 0.5f * (a - b) / den;
  }
  sy = sy > 0.5f ? 0.5f : sy < -0.5f ? -0.5f : sy;
  sx = sx > 0.5f ? 0.5f : sx < -0.5f ? -0.5f : sx;
  d[0] = cy + by - 6 + sy; d[1] = cx + bx - 12 + sx;
}

/* one complete field: g = field index (2 * frame + parity), samples s[0..n) */
static void st_field(long g, int parity, const struct ssamp *s, int n) {
  if (st_last >= 0 && (g <= st_last || g - st_last > 30)) st_reset();   /* timing jump: start again */
  int slot = (int)(g % 3);
  if (n > SMAX) n = SMAX;
  memcpy(st_f[slot], s, n * sizeof *s); st_fn[slot] = n; st_fid[slot] = g;
  long k = st_last >= 0 ? g - st_last : 1;
  float lam1 = st_lam; st_lost = 0;
  if (st_have) {
    float d[2]; st_conf = 1e9f; st_edge = 0; st_register(g, d);
    if (st_conf < st_cmin || (st_edgelost && st_edge)) { /* lost tracking (flip, cut, big jump): do not ghost */
      st_lost = 1; lam1 = st_lam_bad; d[0] = d[1] = 0;
      st_vel[0] *= 0.5f; st_vel[1] *= 0.5f;
    } else {
      st_vel[0] = 0.7f * st_vel[0] + 0.3f * d[0] / k; st_vel[1] = 0.7f * st_vel[1] + 0.3f * d[1] / k;
    }
    st_d[0] = d[0] / k; st_d[1] = d[1] / k;
    if (fabsf(d[0]) > 0.02f || fabsf(d[1]) > 0.02f) {
      st_shift2(d[0], d[1]);
      if (st_adapt) { st_shift1(aq, d[0], d[1], st_noise); st_shift1(acap, d[0], d[1], 1.5f); }
    }
  }
  float lam = powf(lam1, (float)k);
  for (int y = 0; y < SHF; y++) for (int x = 0; x < SWF; x++) { kS[y][x] *= lam; kC[y][x] *= lam; }
  /* this field alone, splatted into kT/kT2 */
  memset(kT, 0, sizeof kT); memset(kT2, 0, sizeof kT2);
  const int R = (int)ceilf(st_rad);
  static float res[SMAX]; int nres = 0;
  for (int i = 0; i < n; i++) {
    float x = s[i].x16 / 65536.0f; int r = s[i].row; if (x < SX0 || r < 0 || r >= SHF) continue;
    float c0 = x * SWF - 0.5f; int ci = (int)lrintf(c0);
    for (int dc = -R; dc <= R; dc++) {
      int c = ci + dc; if (c < 0 || c >= SWF) continue;
      float w = 1.0f - fabsf(c - c0) / st_rad; if (w <= 0) continue;
      kT[r][c] += w * s[i].u; kT2[r][c] += w;
    }
  }
  /* field weight (for the field-equivalent units) */
  { double wsum = 0; int x0 = (int)(SX0 * SWF) + R; for (int y = 0; y < SHF; y++) for (int x = x0; x < SWF - R; x++) wsum += kT2[y][x];
    float wf = (float)(wsum / (SHF * (SWF - R - x0))); if (wf > 0) st_wf = st_wf > 0 ? 0.9f * st_wf + 0.1f * wf : wf; }
  /* residuals of this field's samples against the (moved, decayed) keyframe, per block of BR lines x BC columns */
  static float bsum[SHF / BR][SWF / BC], bsq[SHF / BR][SWF / BC]; static int bn[SHF / BR][SWF / BC];
  memset(bsum, 0, sizeof bsum); memset(bsq, 0, sizeof bsq); memset(bn, 0, sizeof bn);
  for (int i = 0; i < n; i++) {
    float x = s[i].x16 / 65536.0f; int r = s[i].row; if (x < SX0 || r < 0 || r >= SHF) continue;
    int ci = (int)lrintf(x * SWF - 0.5f); if (ci < 0 || ci >= SWF || kC[r][ci] < 3 * st_wf) continue;
    float e = s[i].u - kS[r][ci] / kC[r][ci];
    if (nres < SMAX) res[nres++] = fabsf(e);
    bsum[r / BR][ci / BC] += e; bsq[r / BR][ci / BC] += e * e; bn[r / BR][ci / BC]++;
  }
  /* this field's residual level: 1.4826 x median |r|; the running level (noise) only follows fields that track */
  float sgf = 0;
  if (nres > 200) {
    static int hc[256]; memset(hc, 0, sizeof hc); float mx = 0; for (int i = 0; i < nres; i++) if (res[i] > mx) mx = res[i];
    if (mx > 0) {
      for (int i = 0; i < nres; i++) hc[(int)(res[i] / mx * 255)]++;
      int acc = 0, m = 0; while (m < 255 && (acc += hc[m]) < nres / 2) m++;
      sgf = 1.4826f * (m + 0.5f) / 255 * mx;
    }
  }
  st_ratio = st_sigma > 0 && sgf > 0 ? sgf / st_sigma : 1;
  if (st_have && st_lostr > 0 && st_ratio > st_lostr) {  /* the field does not match the keyframe at all: start over */
    st_lost = 1; memset(kS, 0, sizeof kS); memset(kC, 0, sizeof kC); st_vel[0] = st_vel[1] = 0;
  } else if (sgf > 0) st_sigma = st_sigma > 0 ? 0.95f * st_sigma + 0.05f * sgf : sgf;
  /* local change reset: a block whose residual mean or energy is far above the noise lost its history */
  st_nres = 0;
  if ((!st_adapt || st_kadapt) && st_k > 0 && st_wf > 0 && !st_lost) {
    /* reference energy: median over blocks of the mean squared residual (self-calibrating, robust to the few
     * blocks that really changed) */
    static float bm[(SHF / BR) * (SWF / BC)]; int nb = 0;
    for (int by = 0; by < SHF / BR; by++) for (int bx = 0; bx < SWF / BC; bx++) if (bn[by][bx] >= 6) bm[nb++] = bsq[by][bx] / bn[by][bx];
    if (nb >= 40) {
      for (int a2 = 1; a2 < nb; a2++) { float x = bm[a2]; int b2 = a2; while (b2 > 0 && bm[b2 - 1] > x) { bm[b2] = bm[b2 - 1]; b2--; } bm[b2] = x; }
      const float ref = bm[nb / 2] * 1.1f, keep = st_keep * st_wf;     /* the median of chi2/m sits a bit below 1 */
      for (int by = 0; by < SHF / BR; by++) for (int bx = 0; bx < SWF / BC; bx++) {
        int m = bn[by][bx]; if (m < 6) continue;
        float mean = bsum[by][bx] / m, msq = bsq[by][bx] / m;
        if (fabsf(mean) > st_k * sqrtf(ref / m) || msq > ref * (1 + st_k * sqrtf(2.0f / m))) {
          st_nres++;
          int x1 = bx * BC - R, x2 = (bx + 1) * BC + R; x1 = x1 < 0 ? 0 : x1; x2 = x2 > SWF ? SWF : x2;
          for (int y = by * BR; y < (by + 1) * BR; y++) for (int x = x1; x < x2; x++)
            if (kC[y][x] > keep) { float q = keep / kC[y][x]; kS[y][x] *= q; kC[y][x] *= q; }
        }
      }
    }
  }
  if (st_adapt) {
    /* residual energy of this field's samples against the moved keyframe, splatted like the samples (kernel
     * footprint) and smoothed over +-2 lines */
    static float eq[SHF][SWF], ew[SHF][SWF];
    memset(eq, 0, sizeof eq); memset(ew, 0, sizeof ew);
    for (int i = 0; i < n; i++) {
      float x = s[i].x16 / 65536.0f; int r = s[i].row; if (x < SX0 || r < 0 || r >= SHF) continue;
      float c0 = x * SWF - 0.5f; int ci = (int)lrintf(c0); if (ci < 0 || ci >= SWF || kC[r][ci] < 2 * st_wf) continue;
      float e = s[i].u - kS[r][ci] / kC[r][ci]; e *= e;
      for (int dc = -R; dc <= R; dc++) {
        int c = ci + dc; if (c < 0 || c >= SWF) continue;
        float w = 1.0f - fabsf(c - c0) / st_rad; if (w <= 0) continue;
        for (int dr = -2; dr <= 2; dr++) { int rr = r + dr; if (rr < 0 || rr >= SHF) continue; eq[rr][c] += w * e; ew[rr][c] += w; }
      }
    }
    /* per-cell residual energy q (rises fast, falls slowly) */
    for (int y = 0; y < SHF; y++) for (int x = 0; x < SWF; x++) if (ew[y][x] > 0.3f) {
      float e = eq[y][x] / ew[y][x]; aq[y][x] += (e > aq[y][x] ? 0.6f : 0.15f) * (e - aq[y][x]);
    }
    /* reference level N: median q over the picture, followed slowly and only while tracking holds (a change of the
     * whole picture is the lost-tracking rule's job) */
    const float xc = (SC0F + 1.0f) * 0.5f * SWF, hx = (1.0f - SC0F) * 0.5f * SWF, yc = SHF * 0.5f, hy = SHF * 0.5f;
    { static float tv[SHF * SWF / 4]; int nt = 0;
      for (int y = 0; y < SHF; y += 2) for (int x = (int)(SC0F * SWF); x < SWF; x += 2) if (aq[y][x] > 0) tv[nt++] = aq[y][x];
      if (nt > 200 && !st_lost && !st_edge) { float med = st_median(tv, nt); st_noise = st_noise > 0 ? 0.95f * st_noise + 0.05f * med : med; } }
    /* caps */
    float vabs = sqrtf(st_vel[0] * st_vel[0] * 4 + st_vel[1] * st_vel[1]);   /* lines count double (480-line frame) */
    float spd = 1.0f / (1.0f + vabs / st_vref);
    double csum = 0; int ccnt = 0;
    for (int y = 0; y < SHF; y++) for (int x = 0; x < SWF; x++) {
      float dxn = (x - xc) / hx, dyn = (y - yc) / hy, rr = dxn * dxn + dyn * dyn; if (rr > 1) rr = 1;
      float cm = (st_cc + (st_ce - st_cc) * rr) * spd; if (cm < 1.5f) cm = 1.5f;
      float z = st_noise > 0 ? aq[y][x] / st_noise : 1;
      /* z <= st_z0: full ceiling; above it the cap falls like 1 / (1 + 2 (z - st_z0)) towards 1.5 fields */
      float tgt = z <= st_z0 ? cm : cm / (1.0f + 2.0f * (z - st_z0)); if (tgt < 1.5f) tgt = 1.5f;
      if (st_lost || st_edge) tgt = 1.5f;
      float c = acap[y][x];
      c = tgt < c ? tgt : (c + st_rise < tgt ? c + st_rise : tgt);
      acap[y][x] = c;
      float cap = c * st_wf;
      if (kC[y][x] + kT2[y][x] > cap && kC[y][x] > 0) {          /* trim the history so history + this field <= cap */
        float h = cap - kT2[y][x]; if (h < 0) h = 0; float q = h / kC[y][x]; if (q < 1) { kS[y][x] *= q; kC[y][x] *= q; }
      }
      if (x >= (int)(SX0 * SWF)) { csum += c; ccnt++; }
    }
    st_capmean = ccnt ? (float)(csum / ccnt) : 0;
  }
  /* add the field, cap the history */
  const float cap = st_adapt ? 0 : st_cmax * st_wf;
  for (int y = 0; y < SHF; y++) for (int x = 0; x < SWF; x++) {
    kS[y][x] += kT[y][x]; kC[y][x] += kT2[y][x];
    if (cap > 0 && kC[y][x] > cap) { float q = cap / kC[y][x]; kS[y][x] *= q; kC[y][x] *= q; }
  }
  st_have = 1; st_last = g;
  for (int y = 0; y < SHF; y++) for (int x = 0; x < SWF; x++) st_out[parity][y][x] = kC[y][x] > 0.2f ? kS[y][x] / kC[y][x] : SNONE;
}

/* sample stream -> fields: feed samples in time order; a new field index closes the previous field */
static struct ssamp st_cur[SMAX]; static int st_curn; static long st_curg = -1; static int st_curp;
static int st_push(long g, int parity, int row, float x, float u) {
  int closed = 0;
  if (g != st_curg) {
    if (st_curg >= 0 && st_curn) { st_field(st_curg, st_curp, st_cur, st_curn); closed = 1; }
    st_curg = g; st_curp = parity; st_curn = 0;
  }
  if (st_curn < SMAX && row >= 0 && row < SHF) {
    st_cur[st_curn].row = (int16_t)row; st_cur[st_curn].x16 = (uint16_t)(x * 65535.0f); st_cur[st_curn].u = u; st_curn++;
  }
  return closed;
}
