/*
 * Direct C FFI parity & two-reference verification harness for cglm vec4 lerp.
 *
 * Compares:
 *   1. Native cglm (glm_vec4_lerp / glmc_vec4_lerp)
 *   2. Proved Rattle FFI kernels in libcglm_rattle.so (when -DWITH_RATTLE_FFI)
 *   3. Independent binary64 reference: (double)from[i] + (double)t * ((double)to[i] - (double)from[i])
 *   4. Optional frozen binary oracle (--dump <file> / --compare <file>)
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cglm/cglm.h>
#include <cglm/call.h>

#ifdef WITH_RATTLE_FFI
#include "cglm_rattle.h"
#endif

static uint32_t
f32_to_u32(float x) {
  uint32_t u;
  memcpy(&u, &x, sizeof(u));
  return u;
}

static uint32_t
ulp_dist_f32(float a, float b) {
  int32_t ia, ib;
  uint32_t ua, ub;

  if (isnan(a) && isnan(b))
    return 0;
  if (isnan(a) || isnan(b))
    return UINT32_MAX;
  if (a == b)
    return 0; /* treats +0.0f and -0.0f as 0 ULP apart */

  ua = f32_to_u32(a);
  ub = f32_to_u32(b);
  ia = (ua & 0x80000000u) ? (int32_t)(0x80000000u - ua) : (int32_t)ua;
  ib = (ub & 0x80000000u) ? (int32_t)(0x80000000u - ub) : (int32_t)ub;
  return (ia > ib) ? (uint32_t)((int64_t)ia - (int64_t)ib)
                   : (uint32_t)((int64_t)ib - (int64_t)ia);
}

static uint32_t
xorshift32(uint32_t *state) {
  uint32_t x;
  x = *state;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *state = x;
  return x;
}

static float
rand_f32(uint32_t *state, float scale) {
  int32_t s;
  s = (int32_t)(xorshift32(state) & 0x00FFFFFFu) - 0x00800000;
  return ((float)s / 8388608.0f) * scale;
}

#define N_FIXED_CASES 12
#define N_RAND_VECS   2048
#define TOTAL_VECS    (N_FIXED_CASES + N_RAND_VECS)
#define TOTAL_FLOATS  (TOTAL_VECS * 4)

static void
build_dataset(vec4 *from_arr, vec4 *to_arr, float *t_arr) {
  static const float fixed_from[N_FIXED_CASES][4] = {
    {  0.0f,    0.0f,    0.0f,    0.0f },
    { -100.0f, -200.0f, -10.0f,  -10.0f },
    {  1.0f,    2.0f,    3.0f,    4.0f },
    {  1.0f,    2.0f,    3.0f,    4.0f },
    {  1.0f,    2.0f,    3.0f,    4.0f },
    { -1.5e6f,  2.5e6f, -3.5e-6f, 4.5e-6f },
    {  1e20f,  -1e20f,   1e-20f, -1e-20f },
    {  1.0000001f, -1.0000001f, 3.1415927f, -2.7182817f },
    {  16777216.0f, -16777216.0f, 0.33333334f, -0.6666667f },
    { -0.0f,    0.0f,   -1.0f,    1.0f },
    {  1e30f,  -1e30f,   1e-30f, -1e-30f },
    {  0.1f,    0.2f,    0.3f,    0.7f }
  };
  static const float fixed_to[N_FIXED_CASES][4] = {
    {  1.0f,    1.0f,    1.0f,    1.0f },
    {  100.0f,  200.0f,  10.0f,   10.0f },
    {  5.0f,    6.0f,    7.0f,    8.0f },
    {  5.0f,    6.0f,    7.0f,    8.0f },
    {  5.0f,    6.0f,    7.0f,    8.0f },
    {  1.5e6f, -2.5e6f,  3.5e-6f,-4.5e-6f },
    { -1e20f,   1e20f,  -1e-20f,  1e-20f },
    {  2.0000002f, -3.0000005f, -1.4142135f, 1.7320508f },
    {  16777215.0f, -16777215.0f, 0.6666667f, -0.33333334f },
    {  0.0f,   -0.0f,    1.0f,   -1.0f },
    {  2e30f,  -2e30f,   2e-30f, -2e-30f },
    {  0.9f,    0.8f,    0.7f,    0.1f }
  };
  static const float fixed_t[N_FIXED_CASES] = {
    0.0f, 0.5f, 0.0f, 1.0f, 0.5f, 0.37f, 0.73f, 0.33333334f,
    0.1f, 0.5f, 0.25f, 0.61803399f
  };
  uint32_t rng;
  int i, j;

  for (i = 0; i < N_FIXED_CASES; i++) {
    for (j = 0; j < 4; j++) {
      from_arr[i][j] = fixed_from[i][j];
      to_arr[i][j]   = fixed_to[i][j];
    }
    t_arr[i] = fixed_t[i];
  }

  rng = 0xC61A4E5Du;
  for (i = N_FIXED_CASES; i < TOTAL_VECS; i++) {
    float scale;
    switch (i % 4) {
      case 0:  scale = 1.0f;    break;
      case 1:  scale = 100.0f;  break;
      case 2:  scale = 1e6f;    break;
      default: scale = 1e-4f;   break;
    }
    for (j = 0; j < 4; j++) {
      from_arr[i][j] = rand_f32(&rng, scale);
      to_arr[i][j]   = rand_f32(&rng, scale);
    }
    t_arr[i] = rand_f32(&rng, 2.0f); /* includes [0, 1] and extrapolation */
  }
}

int
main(int argc, char **argv) {
  static CGLM_ALIGN_IF(16) vec4 from_arr[TOTAL_VECS];
  static CGLM_ALIGN_IF(16) vec4 to_arr[TOTAL_VECS];
  static CGLM_ALIGN_IF(16) vec4 out_inline[TOTAL_VECS];
  static CGLM_ALIGN_IF(16) vec4 out_call[TOTAL_VECS];
  static float t_arr[TOTAL_VECS];
  const char *dump_path;
  const char *compare_path;
  int expect_exact;
  int i, j;
  int expect_fma;

  dump_path    = NULL;
  compare_path = NULL;
  expect_exact = 0;
  for (i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--dump") == 0 && i + 1 < argc) {
      dump_path = argv[i + 1];
      i++;
    } else if (strcmp(argv[i], "--compare") == 0 && i + 1 < argc) {
      compare_path = argv[i + 1];
      i++;
    } else if (strcmp(argv[i], "--expect-exact") == 0) {
      expect_exact = 1;
    }
  }

  build_dataset(from_arr, to_arr, t_arr);

  /* Compute native cglm inline and call-API outputs */
  for (i = 0; i < TOTAL_VECS; i++) {
    glm_vec4_lerp(from_arr[i], to_arr[i], t_arr[i], out_inline[i]);
    glmc_vec4_lerp(from_arr[i], to_arr[i], t_arr[i], out_call[i]);
    for (j = 0; j < 4; j++) {
      if (f32_to_u32(out_inline[i][j]) != f32_to_u32(out_call[i][j])) {
        fprintf(stderr, "FAIL: inline vs call mismatch at vec=%d lane=%d\n", i, j);
        return 1;
      }
    }
  }

  /* Verify aliasing safety: dest == from, dest == to, from == to == dest */
  for (i = 0; i < 64; i++) {
    CGLM_ALIGN_IF(16) vec4 a, b, ref;
    glm_vec4_copy(from_arr[i], a);
    glm_vec4_copy(to_arr[i], b);
    glm_vec4_lerp(from_arr[i], to_arr[i], t_arr[i], ref);

    glm_vec4_lerp(a, to_arr[i], t_arr[i], a);
    glm_vec4_lerp(from_arr[i], b, t_arr[i], b);
    for (j = 0; j < 4; j++) {
      if (f32_to_u32(a[j]) != f32_to_u32(ref[j]) ||
          f32_to_u32(b[j]) != f32_to_u32(ref[j])) {
        fprintf(stderr, "FAIL: aliasing mismatch at vec=%d lane=%d\n", i, j);
        return 1;
      }
    }
  }

  /* Check lerpc, mix, mixc, smoothinterp consistency */
  for (i = 0; i < 64; i++) {
    CGLM_ALIGN_IF(16) vec4 r1, r2;
    glm_vec4_mix(from_arr[i], to_arr[i], t_arr[i], r1);
    for (j = 0; j < 4; j++) {
      if (f32_to_u32(r1[j]) != f32_to_u32(out_inline[i][j])) {
        fprintf(stderr, "FAIL: mix != lerp at vec=%d lane=%d\n", i, j);
        return 1;
      }
    }
    glm_vec4_lerpc(from_arr[i], to_arr[i], t_arr[i], r1);
    glm_vec4_mixc(from_arr[i], to_arr[i], t_arr[i], r2);
    for (j = 0; j < 4; j++) {
      if (f32_to_u32(r1[j]) != f32_to_u32(r2[j])) {
        fprintf(stderr, "FAIL: lerpc != mixc at vec=%d lane=%d\n", i, j);
        return 1;
      }
    }
    glm_vec4_smoothinterp(from_arr[i], to_arr[i], t_arr[i], r1);
    glm_vec4_lerp(from_arr[i], to_arr[i], glm_smooth(t_arr[i]), r2);
    for (j = 0; j < 4; j++) {
      if (f32_to_u32(r1[j]) != f32_to_u32(r2[j])) {
        fprintf(stderr, "FAIL: smoothinterp != lerp(smooth(t)) at vec=%d lane=%d\n", i, j);
        return 1;
      }
    }
  }

  if (dump_path != NULL) {
    FILE *fp = fopen(dump_path, "wb");
    if (!fp) {
      perror("fopen dump");
      return 1;
    }
    if (fwrite(out_inline, sizeof(float), TOTAL_FLOATS, fp) != TOTAL_FLOATS) {
      perror("fwrite dump");
      fclose(fp);
      return 1;
    }
    fclose(fp);
    printf("DUMPED %d floats to %s\n", TOTAL_FLOATS, dump_path);
  }

  if (compare_path != NULL) {
    static CGLM_ALIGN_IF(16) vec4 oracle[TOTAL_VECS];
    FILE *fp = fopen(compare_path, "rb");
    uint32_t diff_count = 0, max_ulp = 0;
    uint32_t closer_cnt = 0, farther_cnt = 0, tied_cnt = 0;
    double max_abs_diff = 0.0;
    int worst_i = -1, worst_j = -1;
    float worst_cand = 0.0f, worst_oracle = 0.0f;
    double worst_ref64 = 0.0;

    if (!fp) {
      perror("fopen compare");
      return 1;
    }
    if (fread(oracle, sizeof(float), TOTAL_FLOATS, fp) != TOTAL_FLOATS) {
      perror("fread compare");
      fclose(fp);
      return 1;
    }
    fclose(fp);

    for (i = 0; i < TOTAL_VECS; i++) {
      for (j = 0; j < 4; j++) {
        float cand = out_inline[i][j];
        float prev = oracle[i][j];
        uint32_t ulp = ulp_dist_f32(cand, prev);
        if (ulp > 0) {
          double ref64 = (double)from_arr[i][j]
                         + (double)t_arr[i] * ((double)to_arr[i][j] - (double)from_arr[i][j]);
          double ec = fabs((double)cand - ref64);
          double ep = fabs((double)prev - ref64);
          double ad = fabs((double)cand - (double)prev);
          diff_count++;
          if (ec < ep)
            closer_cnt++;
          else if (ec > ep)
            farther_cnt++;
          else
            tied_cnt++;
          if (ulp > max_ulp || (ulp == max_ulp && ad > max_abs_diff)) {
            max_ulp      = ulp;
            max_abs_diff = ad;
            worst_i      = i;
            worst_j      = j;
            worst_cand   = cand;
            worst_oracle = prev;
            worst_ref64  = ref64;
          }
        }
      }
    }

    printf("COMPARE vs %s: total=%d differing=%u max_ulp=%u max_abs=%.9g "
           "(closer_to_f64=%u farther=%u tied=%u)\n",
           compare_path, TOTAL_FLOATS, diff_count, max_ulp, max_abs_diff,
           closer_cnt, farther_cnt, tied_cnt);
    if (worst_i >= 0) {
      printf("  worst: vec=%d lane=%d from=%.9g to=%.9g t=%.9g "
             "prev=%.9g cand=%.9g f64_ref=%.17g\n",
             worst_i, worst_j,
             from_arr[worst_i][worst_j], to_arr[worst_i][worst_j], t_arr[worst_i],
             worst_oracle, worst_cand, worst_ref64);
    }
    if (expect_exact && diff_count > 0) {
      fprintf(stderr, "FAIL: expected 0 ULP exact parity, got %u diffs (max_ulp=%u)\n",
              diff_count, max_ulp);
      return 1;
    }
    {
      double max_err_prev = 0.0, max_err_cand = 0.0;
      uint32_t max_ulp_prev_f64 = 0, max_ulp_cand_f64 = 0;
      for (i = 0; i < TOTAL_VECS; i++) {
        for (j = 0; j < 4; j++) {
          double ref64 = (double)from_arr[i][j]
                         + (double)t_arr[i] * ((double)to_arr[i][j] - (double)from_arr[i][j]);
          float ref32  = (float)ref64;
          double ep = fabs((double)oracle[i][j] - ref64);
          double ec = fabs((double)out_inline[i][j] - ref64);
          uint32_t up = ulp_dist_f32(oracle[i][j], ref32);
          uint32_t uc = ulp_dist_f32(out_inline[i][j], ref32);
          if (ep > max_err_prev) max_err_prev = ep;
          if (ec > max_err_cand) max_err_cand = ec;
          if (up > max_ulp_prev_f64) max_ulp_prev_f64 = up;
          if (uc > max_ulp_cand_f64) max_ulp_cand_f64 = uc;
        }
      }
      printf("  vs f64_ref: prev_max_ulp=%u cand_max_ulp=%u prev_max_abs=%.9g cand_max_abs=%.9g\n",
             max_ulp_prev_f64, max_ulp_cand_f64, max_err_prev, max_err_cand);
    }
  }

#ifdef WITH_RATTLE_FFI
  {
    static CGLM_ALIGN_IF(16) vec4 r_tr[TOTAL_VECS];
    static CGLM_ALIGN_IF(16) vec4 r_fma[TOTAL_VECS];
    static CGLM_ALIGN_IF(16) vec4 r_opt[TOTAL_VECS];
    static float batch_base[TOTAL_FLOATS];
    static float batch_opt[TOTAL_FLOATS];
    static float batch_tr[TOTAL_FLOATS];
    static CGLM_ALIGN_IF(16) vec4 native_batch[TOTAL_VECS];
    const float t_batch = 0.37125f;
    uint32_t max_ulp_tr = 0, max_ulp_fma = 0, max_ulp_batch = 0;

    expect_fma = 0;
#if !defined(EXPECT_TWO_ROUND) && (defined(__FMA__) || (defined(CGLM_NEON_FP) && CGLM_ARM64))
    expect_fma = 1;
#endif

    for (i = 0; i < TOTAL_VECS; i++) {
      cglm_rattle_vec4_lerp_two_round_base(from_arr[i], 4, to_arr[i], 4, t_arr[i], r_tr[i], 4);
      cglm_rattle_vec4_lerp_fma_base(from_arr[i], 4, to_arr[i], 4, t_arr[i], r_fma[i], 4);
      cglm_rattle_vec4_lerp_opt(from_arr[i], 4, to_arr[i], 4, t_arr[i], r_opt[i], 4);
      for (j = 0; j < 4; j++) {
        uint32_t u_opt_fma = ulp_dist_f32(r_opt[i][j], r_fma[i][j]);
        uint32_t u_tr      = ulp_dist_f32(out_inline[i][j], r_tr[i][j]);
        uint32_t u_fma     = ulp_dist_f32(out_inline[i][j], r_fma[i][j]);
        if (u_opt_fma != 0) {
          fprintf(stderr, "FAIL: rattle opt != rattle fma_base at vec=%d lane=%d\n", i, j);
          return 1;
        }
        if (u_tr > max_ulp_tr)
          max_ulp_tr = u_tr;
        if (u_fma > max_ulp_fma)
          max_ulp_fma = u_fma;
      }
    }

    cglm_rattle_vec4_lerp_batch_two_round_base(
      &from_arr[0][0], TOTAL_FLOATS, &to_arr[0][0], TOTAL_FLOATS,
      t_batch, batch_tr, TOTAL_FLOATS, TOTAL_FLOATS);
    cglm_rattle_vec4_lerp_batch_base(
      &from_arr[0][0], TOTAL_FLOATS, &to_arr[0][0], TOTAL_FLOATS,
      t_batch, batch_base, TOTAL_FLOATS, TOTAL_FLOATS);
    cglm_rattle_vec4_lerp_batch_opt(
      &from_arr[0][0], TOTAL_FLOATS, &to_arr[0][0], TOTAL_FLOATS,
      t_batch, batch_opt, TOTAL_FLOATS, TOTAL_FLOATS);

    for (i = 0; i < TOTAL_VECS; i++) {
      glm_vec4_lerp(from_arr[i], to_arr[i], t_batch, native_batch[i]);
    }

    for (i = 0; i < TOTAL_FLOATS; i++) {
      uint32_t u_bo = ulp_dist_f32(batch_opt[i], batch_base[i]);
      uint32_t u_nat = expect_fma
        ? ulp_dist_f32((&native_batch[0][0])[i], batch_opt[i])
        : ulp_dist_f32((&native_batch[0][0])[i], batch_tr[i]);
      if (u_bo != 0) {
        fprintf(stderr, "FAIL: rattle batch_opt != batch_base at idx=%d\n", i);
        return 1;
      }
      if (u_nat > max_ulp_batch)
        max_ulp_batch = u_nat;
    }

    printf("RATTLE FFI PARITY (expect_fma=%d): native_vs_rattle_two_round_max_ulp=%u "
           "native_vs_rattle_fma_max_ulp=%u rattle_batch_opt_vs_base=0 ULP "
           "native_batch_vs_expected_rattle_max_ulp=%u\n",
           expect_fma, max_ulp_tr, max_ulp_fma, max_ulp_batch);

    if (expect_fma && (max_ulp_fma != 0 || max_ulp_batch != 0)) {
      fprintf(stderr, "FAIL: expected 0 ULP vs rattle FMA\n");
      return 1;
    }
    if (!expect_fma && (max_ulp_tr != 0 || max_ulp_batch != 0)) {
      fprintf(stderr, "FAIL: expected 0 ULP vs rattle two-round\n");
      return 1;
    }
  }
#else
  (void)expect_fma;
#endif

  printf("PASS: all %d vec4 lerp parity, aliasing, and API checks passed.\n", TOTAL_VECS);
  return 0;
}
