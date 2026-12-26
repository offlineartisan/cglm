#include <cglm/cglm.h>
#include <cglm/call.h>

#define CAT2(a, b) a ## b
#define CAT(a, b) CAT2(a, b)
#define FN(name) CAT(ARM_PREFIX, name)

/* True exported glmc_vec4_lerp / glmc_vec4_smoothinterp SysV ABI (pointer args) */
__attribute__((noinline, visibility("default")))
void FN(_glmc_lerp)(const vec4 from, const vec4 to, float t, vec4 dest) {
  glm_vec4_lerp(from, to, t, dest);
}

__attribute__((noinline, visibility("default")))
void FN(_glmc_smooth)(const vec4 from, const vec4 to, float t, vec4 dest) {
  glm_vec4_smoothinterp(from, to, t, dest);
}

void FN(_call_lerp_loop)(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n) {
  int i;
  for (i = 0; i < n; i++) FN(_glmc_lerp)(from[i], to[i], t, dest[i]);
}

void FN(_inline_lerp_loop)(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n) {
  int i;
  for (i = 0; i < n; i++) glm_vec4_lerp(from[i], to[i], t, dest[i]);
}

void FN(_call_smooth_loop)(const vec4 *from, const vec4 *to, float t, vec4 *dest, int n) {
  int i;
  for (i = 0; i < n; i++) FN(_glmc_smooth)(from[i], to[i], t, dest[i]);
}

void FN(_latency_chain)(const vec4 *to, float t, vec4 *state, int iters) {
  int i;
  for (i = 0; i < iters; i++) glm_vec4_lerp(*state, *to, t, *state);
}
