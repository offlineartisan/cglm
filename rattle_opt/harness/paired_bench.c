#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#ifdef WITH_RATTLE_FFI
#include "cglm_rattle.h"
#endif

typedef __attribute__((aligned(16))) float vec4[4];

void base_call_lerp_loop(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n);
void cand_call_lerp_loop(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n);
void base_inline_lerp_loop(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n);
void cand_inline_lerp_loop(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n);
void base_call_smooth_loop(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n);
void cand_call_smooth_loop(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n);

/* Latency-chain workload: dest feeds back into from, measuring instruction latency! */
void base_latency_chain(const vec4 *to, float t, vec4 *state, int iters);
void cand_latency_chain(const vec4 *to, float t, vec4 *state, int iters);

#define N_SMALL     16
#define ITERS_SMALL 40000
#define N_LARGE     4096
#define ITERS_LARGE 300
#define ITERS_LAT   400000
#define WARMUP      5
#define ROUNDS      31

static volatile float g_sink = 0.0f;

static double now_ns(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
  return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}
static int cmp_d(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}
static double med(double *a, int n) {
  qsort(a, (size_t)n, sizeof(double), cmp_d);
  return a[n / 2];
}
static uint32_t xorshift32(uint32_t *s) {
  uint32_t x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *s = x; return x;
}
static void fill(vec4 *arr, int n, uint32_t *rng) {
  int i, j;
  for (i = 0; i < n; i++)
    for (j = 0; j < 4; j++)
      arr[i][j] = ((float)((int32_t)(xorshift32(rng) & 0x00FFFFFFu) - 0x00800000) / 8388608.0f) * 10.0f;
}

typedef void (*loop_fn)(const vec4 *, const vec4 *, float, vec4 *, int);

static void bench_pair(const char *tag, const char *name,
                       loop_fn f_base, loop_fn f_cand,
                       const vec4 *from, const vec4 *to, vec4 *dst,
                       int n, int iters, float t) {
  double sb[ROUNDS], sc[ROUNDS], sr[ROUNDS];
  int r, it;
  for (r = -WARMUP; r < ROUNDS; r++) {
    double t0, db, dc;
    if ((r & 1) == 0) {
      t0 = now_ns();
      for (it = 0; it < iters; it++) f_base(from, to, t, dst, n);
      db = (now_ns() - t0) / (double)(iters * n);
      g_sink += dst[0][0];

      t0 = now_ns();
      for (it = 0; it < iters; it++) f_cand(from, to, t, dst, n);
      dc = (now_ns() - t0) / (double)(iters * n);
      g_sink += dst[0][1];
    } else {
      t0 = now_ns();
      for (it = 0; it < iters; it++) f_cand(from, to, t, dst, n);
      dc = (now_ns() - t0) / (double)(iters * n);
      g_sink += dst[0][1];

      t0 = now_ns();
      for (it = 0; it < iters; it++) f_base(from, to, t, dst, n);
      db = (now_ns() - t0) / (double)(iters * n);
      g_sink += dst[0][0];
    }
    if (r >= 0) { sb[r] = db; sc[r] = dc; sr[r] = db / dc; }
  }
  printf("%-14s | %-28s | base=%6.3f ns | cand=%6.3f ns | speedup=%.2fx\n",
         tag, name, med(sb, ROUNDS), med(sc, ROUNDS), med(sr, ROUNDS));
}

int main(int argc, char **argv) {
  static vec4 from_s[N_SMALL], to_s[N_SMALL], dst_s[N_SMALL];
  static vec4 from_l[N_LARGE], to_l[N_LARGE], dst_l[N_LARGE];
  const char *tag = (argc > 1) ? argv[1] : "cfg";
  uint32_t rng = 0x12345678u;
  float t = 0.37125f;
  double sb[ROUNDS], sc[ROUNDS], sr[ROUNDS];
  int r;

  fill(from_s, N_SMALL, &rng); fill(to_s, N_SMALL, &rng);
  fill(from_l, N_LARGE, &rng); fill(to_l, N_LARGE, &rng);

  bench_pair(tag, "glmc_vec4_lerp (16 hot)",       base_call_lerp_loop,   cand_call_lerp_loop,   from_s, to_s, dst_s, N_SMALL, ITERS_SMALL, t);
  bench_pair(tag, "glmc_vec4_lerp (4096 varied)",  base_call_lerp_loop,   cand_call_lerp_loop,   from_l, to_l, dst_l, N_LARGE, ITERS_LARGE, t);
  bench_pair(tag, "glm_vec4_lerp  (16 hot)",       base_inline_lerp_loop, cand_inline_lerp_loop, from_s, to_s, dst_s, N_SMALL, ITERS_SMALL, t);
  bench_pair(tag, "glm_vec4_lerp  (4096 varied)",  base_inline_lerp_loop, cand_inline_lerp_loop, from_l, to_l, dst_l, N_LARGE, ITERS_LARGE, t);
  bench_pair(tag, "glmc_vec4_smoothinterp (4096)", base_call_smooth_loop, cand_call_smooth_loop, from_l, to_l, dst_l, N_LARGE, ITERS_LARGE, t);

  /* Latency-bound dependent EMA/lerp chain (real animation/filter feedback pattern) */
  for (r = -WARMUP; r < ROUNDS; r++) {
    vec4 st_b = {1.0f, 2.0f, 3.0f, 4.0f};
    vec4 st_c = {1.0f, 2.0f, 3.0f, 4.0f};
    double t0, db, dc;
    if ((r & 1) == 0) {
      t0 = now_ns(); base_latency_chain(&to_s[0], t, &st_b, ITERS_LAT); db = (now_ns() - t0) / (double)ITERS_LAT; g_sink += st_b[0];
      t0 = now_ns(); cand_latency_chain(&to_s[0], t, &st_c, ITERS_LAT); dc = (now_ns() - t0) / (double)ITERS_LAT; g_sink += st_c[0];
    } else {
      t0 = now_ns(); cand_latency_chain(&to_s[0], t, &st_c, ITERS_LAT); dc = (now_ns() - t0) / (double)ITERS_LAT; g_sink += st_c[0];
      t0 = now_ns(); base_latency_chain(&to_s[0], t, &st_b, ITERS_LAT); db = (now_ns() - t0) / (double)ITERS_LAT; g_sink += st_b[0];
    }
    if (r >= 0) { sb[r] = db; sc[r] = dc; sr[r] = db / dc; }
  }
  printf("%-14s | %-28s | base=%6.3f ns | cand=%6.3f ns | speedup=%.2fx\n",
         tag, "glm_vec4_lerp latency chain", med(sb, ROUNDS), med(sc, ROUNDS), med(sr, ROUNDS));

#ifdef WITH_RATTLE_FFI
  {
    const size_t nf = (size_t)N_LARGE * 4u;
    double s1[ROUNDS], s2[ROUNDS], s3[ROUNDS];
    int it;
    for (r = -WARMUP; r < ROUNDS; r++) {
      double t0;
      t0 = now_ns();
      for (it = 0; it < ITERS_LARGE; it++)
        cglm_rattle_vec4_lerp_batch_two_round_base(&from_l[0][0], nf, &to_l[0][0], nf, t, &dst_l[0][0], nf, nf);
      if (r >= 0) s1[r] = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
      g_sink += dst_l[0][0];

      t0 = now_ns();
      for (it = 0; it < ITERS_LARGE; it++)
        cglm_rattle_vec4_lerp_batch_base(&from_l[0][0], nf, &to_l[0][0], nf, t, &dst_l[0][0], nf, nf);
      if (r >= 0) s2[r] = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
      g_sink += dst_l[0][1];

      t0 = now_ns();
      for (it = 0; it < ITERS_LARGE; it++)
        cglm_rattle_vec4_lerp_batch_opt(&from_l[0][0], nf, &to_l[0][0], nf, t, &dst_l[0][0], nf, nf);
      if (r >= 0) s3[r] = (now_ns() - t0) / (double)(ITERS_LARGE * N_LARGE);
      g_sink += dst_l[0][2];
    }
    printf("%-14s | %-28s | 2rnd=%6.3f ns | fma =%6.3f ns | avx2=%6.3f ns\n",
           "rattle-ffi", "batch (4096 varied)", med(s1, ROUNDS), med(s2, ROUNDS), med(s3, ROUNDS));
  }
#endif
  return 0;
}
