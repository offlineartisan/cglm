/*
 * C ABI header for proved cglm Rattle kernels (libcglm_rattle.so).
 *
 * Strictly scratchpad-only (rattle-opt branch). Never include from upstream PRs.
 */

#ifndef CGLM_RATTLE_H
#define CGLM_RATTLE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Single-vec4 two-rounding scalar lerp: dest[i] = from[i] + t * (to[i] - from[i]).
 * Preconditions:
 *   - from_ptr, to_ptr, dest_ptr non-NULL; dest_ptr must not alias from_ptr or to_ptr.
 *   - from_len >= 4, to_len >= 4, dest_len >= 4.
 */
void cglm_rattle_vec4_lerp_two_round_base(const float *from_ptr, size_t from_len,
                                          const float *to_ptr,   size_t to_len,
                                          float t,
                                          float *dest_ptr,       size_t dest_len);

/*
 * Single-vec4 single-FMA scalar lerp: dest[i] = fma(t, to[i] - from[i], from[i]).
 * Preconditions:
 *   - from_ptr, to_ptr, dest_ptr non-NULL; dest_ptr must not alias from_ptr or to_ptr.
 *   - from_len >= 4, to_len >= 4, dest_len >= 4.
 */
void cglm_rattle_vec4_lerp_fma_base(const float *from_ptr, size_t from_len,
                                    const float *to_ptr,   size_t to_len,
                                    float t,
                                    float *dest_ptr,       size_t dest_len);

/*
 * Single-vec4 unrolled single-FMA lerp (dest[0..4]).
 * Preconditions:
 *   - from_ptr, to_ptr, dest_ptr non-NULL; dest_ptr must not alias from_ptr or to_ptr.
 *   - from_len >= 4, to_len >= 4, dest_len >= 4.
 */
void cglm_rattle_vec4_lerp_opt(const float *from_ptr, size_t from_len,
                               const float *to_ptr,   size_t to_len,
                               float t,
                               float *dest_ptr,       size_t dest_len);

/*
 * Batch two-rounding scalar lerp over n floats (4 * n_vecs components).
 * Preconditions:
 *   - from_ptr, to_ptr, dest_ptr non-NULL; dest_ptr must not alias from_ptr or to_ptr.
 *   - from_len >= n, to_len >= n, dest_len >= n.
 */
void cglm_rattle_vec4_lerp_batch_two_round_base(const float *from_ptr, size_t from_len,
                                                const float *to_ptr,   size_t to_len,
                                                float t,
                                                float *dest_ptr,       size_t dest_len,
                                                size_t n);

/*
 * Batch single-FMA scalar lerp over n floats (4 * n_vecs components).
 * Preconditions:
 *   - from_ptr, to_ptr, dest_ptr non-NULL; dest_ptr must not alias from_ptr or to_ptr.
 *   - from_len >= n, to_len >= n, dest_len >= n.
 */
void cglm_rattle_vec4_lerp_batch_base(const float *from_ptr, size_t from_len,
                                      const float *to_ptr,   size_t to_len,
                                      float t,
                                      float *dest_ptr,       size_t dest_len,
                                      size_t n);

/*
 * Batch 2x-unrolled AVX2+FMA lerp over n floats (4 * n_vecs components).
 * Matches cglm_rattle_vec4_lerp_batch_base to 0 ULP across every lane.
 * Preconditions:
 *   - from_ptr, to_ptr, dest_ptr non-NULL; dest_ptr must not alias from_ptr or to_ptr.
 *   - from_len >= n, to_len >= n, dest_len >= n.
 */
void cglm_rattle_vec4_lerp_batch_opt(const float *from_ptr, size_t from_len,
                                     const float *to_ptr,   size_t to_len,
                                     float t,
                                     float *dest_ptr,       size_t dest_len,
                                     size_t n);

#ifdef __cplusplus
}
#endif

#endif /* CGLM_RATTLE_H */
