/*
 * Pinned CPU-0 multi-arm benchmark for cglm vec4 lerp.
 *
 * Measures medians over ROUNDS (>= 20) after WARMUP rounds on identical deterministic
 * inputs across:
 *   - glmc_vec4_lerp (exported library call): L1-hot repeating (16 vec4s) & varied (4096 vec4s)
 *   - glm_vec4_lerp (inline header loop): L1-hot repeating (16 vec4s) & varied (4096 vec4s)
 *   - glmc_vec4_smoothinterp (exported library call): varied (4096 vec4s)
 *   - Rattle FFI batch_two_round_base, batch_base (FMA scalar), batch_opt (AVX2+FMA)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <cglm/cglm.h>
#include <cglm/call.h>

#ifdef WITH_RATTLE_FFI
#include "cglm_rattle.h"
#endif

#define N_SMALL     16
#define ITERS_SMALL 50000
#define N_LARGE     4096
#define ITERS_LARGE 400
#define WARMUP      5
#define ROUNDS      31

static volatile float g_sink = 0.0f;

static double
now_ns(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
  return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static int
cmp_double(const void *a, const void *b) {
  double da = *(const double *)a;
  double db = *(const double *)b;
  return (da > db) - (da < db);
}

static double
median_of(double *arr, int n) {
  qsort(arr, (size_t)n, sizeof(double), cmp_double);
  return arr[n / 2];
}

static uint32_t
xorshift32(uint32_t *state) {
  uint32_t x = *state;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *state = x;
  return x;
}

static void
fill_vecs(vec4 *arr, int n, uint32_t *rng) {
  int i, j;
  for (i = 0; i < n; i++) {
    for (j = 0; j < 4; j++) {
      int32_t s = (int32_t)(xorshift32(rng) & 0x00FFFFFFu) - 0x00800000;
      arr[i][j] = (float)s / 8388608.0f * 100.0f;
    }
  }
}

/* Prevent cross-call constant folding of t and pointer aliasing assumptions */
#if defined(__GNUC__) || defined(__clang__)
#  define NOINLINE __attribute__((noinline))
#else
#  define NOINLINE
#endif

static NOINLINE void
run_inline_lerp(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n) {
  int i;
  for (i = 0; i < n; i++) {
    glm_vec4_lerp(from[i], to[i], t, dest[i]);
  }
}

static NOINLINE void
run_call_lerp(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n) {
  int i;
  for (i = 0; i < n; i++) {
    glmc_vec4_lerp(from[i], to[i], t, dest[i]);
  }
}

static NOINLINE void
run_call_smoothinterp(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n) {
  int i;
  for (i = 0; i < n; i++) {
    glmc_vec4_smoothinterp(from[i], to[i], t, dest[i]);
  }
}

int
main(int argc, char **argv) {
  static CGLM_ALIGN_IF(16) vec4 from_s[N_SMALL], to_s[N_SMALL], dst_s[N_SMALL];
  static CGLM_ALIGN_IF(16) vec4 from_l[N_LARGE], to_l[N_LARGE], dst_l[N_LARGE];
  const char *label = (argc > 1) ? argv[1] : "arm";
  uint32_t rng = 0x12345678u;
  double samples[ROUNDS];
  int r, it;
  float t = 0.37125f;

  fill_vecs(from_s, N_SMALL, &rng);
  fill_vecs(to_s,   N_SMALL, &rng);
  fill_vecs(from_l, N_LARGE, &rng);
  fill_vecs(to_l,   N_LARGE, &rng);

  /* 1. glmc_vec4_lerp (call API, L1-hot small repeating 16 vec4s) */
  for (r = -WARMUP; r < ROUNDS; r++) {
    double t0 = now_ns();
    for (it = 0; it < ITERS_SMALL; it++) {
      run_call_lerp(from_s, to_s, t, dst_s, N_SMALL);
    }
    double dt = (now_ns() - t0) / (double)(ITERS_SMALL * N_SMALL);
    g_sink += dst_s[0][0];
    if (r >= 0) samples[r] = dt;
  }
  printf("%-18s | %-28s | %7.3f ns/vec4\n", label, "glmc_vec4_lerp (16 hot)", median_of(samples, ROUNDS));

  /* 2. glmc_vec4_lerp (call API, large varied 4096 vec4s) */
  for (r = -WARMUP; r < ROUNDS; r++) {
    double t0 = now_ns();
    for (it = 0; it < ITERS_LARGE; it++) {
      run_call_lerp(from_l, to_l, t, dst_l, N_LARGE);
    }
    double dt = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
    g_sink += dst_l[N_LARGE - 1][3];
    if (r >= 0) samples[r] = dt;
  }
  printf("%-18s | %-28s | %7.3f ns/vec4\n", label, "glmc_vec4_lerp (4096 varied)", median_of(samples, ROUNDS));

  /* 3. glm_vec4_lerp (inline loop, L1-hot small repeating 16 vec4s) */
  for (r = -WARMUP; r < ROUNDS; r++) {
    double t0 = now_ns();
    for (it = 0; it < ITERS_SMALL; it++) {
      run_inline_lerp(from_s, to_s, t, dst_s, N_SMALL);
    }
    double dt = (now_ns() - t0) / (double)(ITERS_SMALL * N_SMALL);
    g_sink += dst_s[0][1];
    if (r >= 0) samples[r] = dt;
  }
  printf("%-18s | %-28s | %7.3f ns/vec4\n", label, "glm_vec4_lerp  (16 hot)", median_of(samples, ROUNDS));

  /* 4. glm_vec4_lerp (inline loop, large varied 4096 vec4s) */
  for (r = -WARMUP; r < ROUNDS; r++) {
    double t0 = now_ns();
    for (it = 0; it < ITERS_LARGE; it++) {
      run_inline_lerp(from_l, to_l, t, dst_l, N_LARGE);
    }
    double dt = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
    g_sink += dst_l[N_LARGE - 1][2];
    if (r >= 0) samples[r] = dt;
  }
  printf("%-18s | %-28s | %7.3f ns/vec4\n", label, "glm_vec4_lerp  (4096 varied)", median_of(samples, ROUNDS));

  /* 5. glmc_vec4_smoothinterp (call API, large varied 4096 vec4s) */
  for (r = -WARMUP; r < ROUNDS; r++) {
    double t0 = now_ns();
    for (it = 0; it < ITERS_LARGE; it++) {
      run_call_smoothinterp(from_l, to_l, t, dst_l, N_LARGE);
    }
    double dt = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
    g_sink += dst_l[0][2];
    if (r >= 0) samples[r] = dt;
  }
  printf("%-18s | %-28s | %7.3f ns/vec4\n", label, "glmc_vec4_smoothinterp (4096)", median_of(samples, ROUNDS));

#ifdef WITH_RATTLE_FFI
  {
    const size_t n_floats = (size_t)N_LARGE * 4u;

    for (r = -WARMUP; r < ROUNDS; r++) {
      double t0 = now_ns();
      for (it = 0; it < ITERS_LARGE; it++) {
        cglm_rattle_vec4_lerp_batch_two_round_base(
          &from_l[0][0], n_floats, &to_l[0][0], n_floats,
          t, &dst_l[0][0], n_floats, n_floats);
      }
      double dt = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
      g_sink += dst_l[0][3];
      if (r >= 0) samples[r] = dt;
    }
    printf("%-18s | %-28s | %7.3f ns/vec4\n", "rattle-base-2rnd", "batch_two_round (4096)", median_of(samples, ROUNDS));

    for (r = -WARMUP; r < ROUNDS; r++) {
      double t0 = now_ns();
      for (it = 0; it < ITERS_LARGE; it++) {
        cglm_rattle_vec4_lerp_batch_base(
          &from_l[0][0], n_floats, &to_l[0][0], n_floats,
          t, &dst_l[0][0], n_floats, n_floats);
      }
      double dt = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
      g_sink += dst_l[0][3];
      if (r >= 0) samples[r] = dt;
    }
    printf("%-18s | %-28s | %7.3f ns/vec4\n", "rattle-base-fma", "batch_fma_scalar (4096)", median_of(samples, ROUNDS));

    for (r = -WARMUP; r < ROUNDS; r++) {
      double t0 = now_ns();
      for (it = 0; it < ITERS_LARGE; it++) {
        cglm_rattle_vec4_lerp_batch_opt(
          &from_l[0][0], n_floats, &to_l[0][0], n_floats,
          t, &dst_l[0][0], n_floats, n_floats);
      }
      double dt = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
      g_sink += dst_l[0][3];
      if (r >= 0) samples[r] = dt;
    }
    printf("%-18s | %-28s | %7.3f ns/vec4\n", "rattle-opt-avx2", "batch_avx2_fma (4096)", median_of(samples, ROUNDS));
  }
#endif

  return 0;
}
