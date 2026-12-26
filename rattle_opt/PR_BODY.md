> **AI disclosure:** AI agents wrote this patch, its tests and this description, working under my direction.

Callers of `glm_vec4_lerp`, `glmc_vec4_lerp`, and `glm_vec4_smoothinterp` on AVX, AVX2+FMA, and ARM64 NEON get direct register SIMD with FMA. On Linux x86-64 (AMD Ryzen 9 7900X3D) with GCC 16.2.1 `-O3 -mavx2 -mfma`, `glmc_vec4_lerp` speeds up by 1.48x on a 4096-vector sweep (1.779 to 1.203 ns/vec4). Its stack frame also drops from 32 to 8 bytes with no `__stack_chk_fail` canary.

## What users get

Benchmarks ran on Linux x86-64 (AMD Ryzen 9 7900X3D, pinned to CPU 0 via `taskset -c 0`). Each row reports the median of 31 interleaved paired rounds after 5 warm-up rounds against unmodified `master` (`997e9c7`):

| Compiler and flags | Workload | Before (ns/vec4) | After (ns/vec4) | Ratio |
|---|---|---:|---:|---:|
| GCC 16.2.1 `-O3` (default SSE2) | `glmc_vec4_lerp` (4096 varied) | 1.090 | 1.090 | 1.00x |
| GCC 16.2.1 `-O3` (default SSE2) | `glm_vec4_lerp` inline (4096 varied) | 0.378 | 0.378 | 1.00x |
| GCC 16.2.1 `-O3` (default SSE2) | `glmc_vec4_smoothinterp` (4096) | 1.252 | 1.052 | 1.19x |
| GCC 16.2.1 `-O3 -DCGLM_ALL_UNALIGNED` | `glmc_vec4_lerp` (4096 varied) | 1.262 | 1.315 | 1.00x |
| GCC 16.2.1 `-O3 -DCGLM_ALL_UNALIGNED` | `glmc_vec4_smoothinterp` (4096) | 1.711 | 1.431 | 1.19x |
| GCC 16.2.1 `-O3 -mavx` | `glmc_vec4_lerp` (4096 varied) | 1.628 | 1.086 | 1.48x |
| GCC 16.2.1 `-O3 -mavx` | `glm_vec4_lerp` inline (4096 varied) | 0.552 | 0.455 | 1.23x |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glmc_vec4_lerp` (16 hot) | 1.566 | 1.184 | 1.30x |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glmc_vec4_lerp` (4096 varied) | 1.779 | 1.203 | 1.48x |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` inline (4096 varied) | 0.718 | 0.549 | 1.30x |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glmc_vec4_smoothinterp` (4096) | 1.563 | 1.304 | 1.21x |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` latency chain | 1.919 | 1.468 | 1.31x |
| Clang 23.1.5 `-O3` (default SSE2) | `glmc_vec4_lerp` (4096 varied) | 1.371 | 1.370 | 1.00x |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glmc_vec4_lerp` (4096 varied) | 1.389 | 1.391 | 1.00x |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` inline (4096 varied) | 0.557 | 0.505 | 1.08x |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` latency chain | 1.777 | 1.383 | 1.29x |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glmc_vec4_smoothinterp` (4096) | 1.250 | 1.419 | 0.88x |

Why the gains happen: previously, `glm_vec4_broadcast(t, s)` expanded `glmm_set1(t)` to `_mm_broadcast_ss(&t)` under `__AVX__`. Taking `&t` forced GCC to spill `t` to the stack and emit a 32-byte frame with `__stack_chk_fail`. Using `glmm_set1_rval(t)` and `glmm_fmadd` removes that spill and canary on GCC `-mavx` and `-mavx2 -mfma`. It also emits `vfmadd213ps` on Clang `-mavx2 -mfma` (1.29x lower chain latency) and a single `fmla` on ARM64 NEON.

Trade-offs and unchanged builds:
- Default x86-64 SSE2 builds without `-mavx` or `-mfma` keep the same instructions for `glm_vec4_lerp` and `glmc_vec4_lerp` (1.00x speed, 0 ULP output change).
- On Clang 23.1.5 `-O3 -mavx2 -mfma`, non-inlined `glmc_vec4_smoothinterp` throughput drops to 0.88x (1.250 to 1.419 ns/vec4) on Zen 4. All four multiply and FMA ops share the two FP-mul pipes, whereas the old `vaddps` ran on the add pipes.
- Complete cost on a minimal linked binary calling `glmc_vec4_lerp` and `glmc_vec4_smoothinterp` (GCC 16.2.1 `-O3`):
  - Default SSE2: linked `.text` stays 8412 B, stack stays 8 B, and 0 new runtime helpers enter `nm -u`.
  - `-mavx` and `-mavx2 -mfma`: linked `.text` shrinks by 240 B (9523 to 9283 B on AVX2+FMA, with `glmc_vec4_lerp` down from 78 to 27 B). Stack drops from 32 to 8 B (`-fstack-usage`), with 0 new runtime helpers.
  - Maintenance: +18 net lines in `include/cglm/vec4.h`, +88 net lines of tests in `test/src/test_vec4.h`, and 0 new build options.

## What changed

- `include/cglm/vec4.h`:
  - `glm_vec4_lerp`: replaces `vec4 s, v` and four helper calls with direct WASM SIMD128, SSE/AVX/FMA, and ARM NEON paths using `glmm_load`, `glmm_set1_rval(t)`, `glmm_fmadd`, and `glmm_store`, plus a lane-wise scalar `#else` fallback. Loading both `from` and `to` before writing `dest` keeps aliasing safe when `dest == from` or `dest == to`.
  - `glm_vec4_smoothinterp`: delegates to `glm_vec4_lerp(from, to, glm_smooth(t), dest)` instead of duplicating the four-call sequence.
- `test/src/test_vec4.h`:
  - Expands `vec4_lerp` and `vec4_smoothinterp` tests for both `glm_*` and `glmc_*` APIs. New cases check `t=0`, `t=1`, `t=0.5`, `t=0.75`, extrapolation (`t=-0.5`, `t=1.5`), aliasing (`dest == from`, `dest == to`, `dest == from == to`), extreme magnitudes (`±1e20f`, `±1e-20f`), and binary64 reference agreement at `t=0.3f`.
- Callers that reach this code: `glm_vec4_lerp`, `glm_vec4_lerpc`, `glm_vec4_mix`, `glm_vec4_mixc`, `glmc_vec4_lerp`, `glmc_vec4_lerpc`, `glmc_vec4_mix`, `glmc_vec4_mixc`, `glms_vec4_lerp`, `glms_vec4_lerpc`, `glms_vec4_mix`, `glms_vec4_mixc`, `glm_vec4_smoothinterp`, `glm_vec4_smoothinterpc`, `glmc_vec4_smoothinterp`, `glmc_vec4_smoothinterpc`, `glm_quat_lerp`, `glm_quat_lerpc`, `glm_quat_nlerp`, `glm_quat_slerp` (near-parallel fallback), `glm_frustum_corners_at`, `glm_perlin_vec4`, and `glm_perlin_vec3`.

## Testing

> **Parity scope:** "bit-exact", "0 ULP", "0 LSB" and similar wording here means our tests found no differences on Linux x86-64 (AMD Ryzen 9 7900X3D) and QEMU-emulated Linux aarch64, with the compilers and flags we used. We have not tested other architectures.

Build and test commands:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCGLM_USE_TEST=ON
cmake --build build -j && ctest --test-dir build --output-on-failure
clang -x c -std=c99 -Werror -fsyntax-only include/cglm/*.h include/cglm/struct/*.h include/cglm/call/*.h
clang -x c++ -std=c++17 -Werror -fsyntax-only include/cglm/*.h include/cglm/struct/*.h include/cglm/call/*.h
```

Targets and configurations checked:
- **Run (Linux x86-64):** GCC 16.2.1 Release default, `-mavx2 -mfma`, `-DCGLM_ALL_UNALIGNED`, and `-DCGLM_USE_C99=ON`. Also Clang 23.1.5 Release default, `-mavx2 -mfma`, `-DCGLM_ALL_UNALIGNED`, and Debug ASan+UBSan with `-Wall -Wextra -Wpedantic -Wconversion -Werror`, plus standalone C99 and C++17 header checks. All passed with zero warnings.
- **Run (emulated via `zig cc -target aarch64-linux-musl` and `qemu-aarch64-static`):** ARM64 NEON (`-O3` default and `-ffp-contract=off`) and ARM64 scalar `#else` (`-mcpu=generic-neon -O3 -ffp-contract=off`). This checks correctness only, with no ARM speed claim.
- **Compiled only:** `zig cc -target wasm32-wasi -msimd128 -O3` and scalar `wasm32-wasi -O3`.
- **Not tested:** Apple Silicon macOS and Windows MSVC.

Output parity across 2060 deterministic `vec4` inputs (8240 lanes):
- Without FMA (x86-64 SSE2 default, `-DCGLM_ALL_UNALIGNED`, and scalar `-ffp-contract=off`): 0 of 8240 lanes differ (0 ULP vs previous code).
- With FMA (x86-64 `-mavx2 -mfma` on GCC and Clang, plus ARM64 NEON default and `-ffp-contract=off`): single-rounding `fma(t, to - from, from)` matches bit-for-bit across x86-64 AVX2+FMA and ARM64 NEON.
- Against the two-rounding previous code, 2206 of 8240 lanes differ. The largest difference is 1516 ULP (`1.103e-08` absolute) at `from=-0.370358348, to=-0.723596573, t=-1.04826546`. On that lane, previous code gives `-7.09295273e-05`, the FMA path gives `-7.09184969e-05`, and binary64 gives `-7.0918496703598066e-05`.
- Against exact binary64 arithmetic, 1794 differing lanes move closer to the reference and 412 move farther (by at most 1 ULP from `to - from` rounding cancellation). Worst-case error drops from 1516 ULP to 855 ULP.

## Proof

> **Proof scope:** the proofs cover our separate Rattle kernels, not this patch.

Our separate local Rattle kernels (kept off this branch and not yet published) check out with 0 axioms. They prove termination, memory safety, and exact lane agreement with `dsp_core::crossfade_fma32` for scalar and 8-lane AVX2+FMA batch lerp. They also prove `a + t * (b - a) = (1 - t) * a + t * b`, endpoint identities (`t=0`, `t=1`, constant), and convex bounds (`0 <= t <= 1`) over `Q`. Checked locally with:

```sh
bazel test @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...
```
