# Flow Ledger: `recp/cglm` (`glm_vec4_lerp`)

## 1. Session & Policy Audit

- **Repo:** `recp/cglm` (MIT License; all touched headers and tests MIT). `rattle-opt` stays local-only; PR branch `perf/vec4-lerp-simd` (`ca04119`) has zero Rattle files.
- **Base commit:** `upstream/master` at `997e9c7` ("match neon mat3 stores").
- **AI policy:** None stated.
- **Issue-first rule:** `CONTRIBUTING.md` requests an issue before coding for *new features*; this patch optimizes existing `glm_vec4_lerp` and `glm_vec4_smoothinterp` without adding new public APIs. Flagged for lead/user visibility.
- **PR template:** None.
- **Overlapping open PRs:** None touch `vec4.h` lerp/smoothinterp (#446, #170, #135, #128, #64).
- **Bonus defect noted (kept strictly separate):** `include/cglm/simd/x86.h:356` (`glmm256_fnmsub` calls `_mm256_fmsub_ps` instead of `_mm256_fnmsub_ps`). Untouched on `perf/vec4-lerp-simd`.
- **Host machine:** Linux x86-64, AMD Ryzen 9 7900X3D 12-Core Processor (AVX2, FMA, AVX-512), GCC 16.2.1 (`20260810`), Clang 23.1.5, Zig 0.17.1 (`zig cc`), `qemu-aarch64-static`.

## 2. Step 1 — Baseline, Frozen Oracle & Proof Match

- **Jev proof matcher:** `jev_proof_match.py` exited with a parser notice (`failed to locate body for pub fn load_f64x4 in dsp_core/src/lib.rt`); inspected `@rattle_dsp_proofs//dsp_core` directly per `rattlecage` §2.2.
- **Matched `dsp_core` primitives (0 duplicates):**
  - Scalar: `dsp_core::{sub32, mul32, add32, crossfade_fma32}`
  - SIMD (8-lane `f32x8`): `dsp_core::{load_f32x8, store_f32x8, crossfade_fma_f32x8}`
  - Rational algebra theorems (0 axioms): `Rattle.dsp_core.specs.Lemmas.CrossfadeAlgebra::{crossfade_fma_equiv_q, crossfade_at_zero_q, crossfade_at_one_q, crossfade_constant_q, crossfade_convex_lower_q, crossfade_convex_upper_q}`
- **Frozen oracle SHA-256 (8240 floats = 2060 deterministic vec4s: 12 edge cases + 2048 varied):**
  - `oracle_sse2.bin` (x86-64 GCC SSE2 `-ffp-contract=off`): `556a14e80465276714dca7aa6a5d1ef0934fa3a8acf5288aadab3f4152103e2a`
  - `oracle_arm64_def.bin` (ARM64 `zig cc -O3` unmodified): `556a14e80465276714dca7aa6a5d1ef0934fa3a8acf5288aadab3f4152103e2a` (identical to SSE2!)
  - `oracle_arm64_nc.bin` (ARM64 `zig cc -O3 -ffp-contract=off` unmodified): `556a14e80465276714dca7aa6a5d1ef0934fa3a8acf5288aadab3f4152103e2a`
- **Root causes identified in unmodified upstream `include/cglm/vec4.h`:**
  1. `glm_vec4_lerp` and `glm_vec4_smoothinterp` allocated two stack temporaries (`vec4 s, v;`) and called `glm_vec4_broadcast` -> `glm_vec4_sub` -> `glm_vec4_mul` -> `glm_vec4_add`.
  2. Under `-mavx` / `-mavx2 -mfma`, `glm_vec4_broadcast` invokes `glmm_set1(val)` which expands to `_mm_broadcast_ss(&val)`, taking the stack address of `val`. On GCC 16.2.1 with `-fstack-protector-strong`, this forces a **32 B** stack frame (`subq $24, %rsp`), spills `t` to `4(%rsp)`, and emits a stack canary (`%fs:40`, `call __stack_chk_fail@PLT`) on `glmc_vec4_lerp`, `glmc_vec4_lerpc`, `glmc_vec4_smoothinterp`, and `glmc_vec4_smoothinterpc`.
  3. On Clang `-mavx2 -mfma` and ARM64 NEON (`zig cc -target aarch64-linux-musl -O3`), separate `_mm_mul_ps`/`_mm_add_ps` and `vmulq_f32`/`vaddq_f32` intrinsics prevented FMA fusion (`vmulps + vaddps` instead of `vfmadd213ps`; `fmul + fadd` instead of `fmla`).

## 3. Step 2 & 3 — Proved Rattle Crates, Direct FFI & Planted-Bug Checks

- **Proved crates (`#![total]`, `proved = True`, 0 axioms, 0 `dsp_core` duplicates):**
  - `@rattle_dsp_proofs//dsp_core:dsp_core_test`: PASSED
  - `//base:cglm_base_test`: PASSED — proves termination, memory safety, exact elementwise `clane_f32 dest.new l ≡ crossfade_fma32 (lane_f32 from l) (lane_f32 to l) t` on `cglm_vec4_lerp_fma_base` and `cglm_vec4_lerp_batch_base`, plus two-rounding baseline (`sub32`/`mul32`/`add32`), and instantiates `CrossfadeAlgebra` theorems (`cglm_lerp_fma_equiv`, `cglm_lerp_at_zero`, `cglm_lerp_at_one`, `cglm_lerp_constant`, `cglm_lerp_convex_bounds`).
  - `//opt:cglm_opt_test`: PASSED — proves termination, memory safety, and exact elementwise equivalence (`0 ULP` up to NaN payload) of 2x-unrolled 8-lane AVX2+FMA `cglm_vec4_lerp_batch_opt` (and 4-lane `cglm_vec4_lerp_opt`) against `dsp_core::crossfade_fma32`, reusing `dsp_core::{load_f32x8, store_f32x8, crossfade_fma_f32x8, crossfade_fma32}`.
  - `//:cglm_bridge` & `//:libcglm_rattle.so`: BUILT; `objdump -d` confirms `0` `ud2` in all kernels (only runtime `_overflow`/`_panic` stubs) and expected `vsubps` + `vfmadd231ps` (128-bit and 256-bit AVX2+FMA) instructions.
  - `dup_scan.py --min 2 --extra .../rattle_opt`: **0 duplicates**.
- **Rattle planted-bug checks:**
  1. Swapped `from[i]`/`to[i]` in `cglm_vec4_lerp_fma_base` (`base/src/lib.rt`): **REJECTED** by Rattle theorem checker (`goal loop-i-preserved`).
  2. Swapped `from`/`to` in `cglm_vec4_lerp_batch_opt` (`opt/src/lib.rt`): **REJECTED** by Rattle theorem checker (`expected known.args.to.now, found known.args.from.now`).
- **Triage (`BACKPORT.md` §1):**
  - **Bucket A (backported to C on `perf/vec4-lerp-simd`):** Direct SIMD register path in `glm_vec4_lerp` using `glmm_load`, `glmm_set1_rval(t)`, `glmm_fmadd`, `glmm_store` (across WASM SIMD128, x86 SSE/AVX/FMA, ARM NEON, and clean scalar `#else` fallback), plus delegating `glm_vec4_smoothinterp` to `glm_vec4_lerp(from, to, glm_smooth(t), dest)`.
  - **Bucket B (Rattle-only):** 256-bit `f32x8` multi-vector batch kernel (`cglm_vec4_lerp_batch_opt`, which operates across multiple contiguous `vec4`s rather than single-`vec4` API signature) and formal proof verdicts.

## 4. Step 4 — Native Backport, Multi-Target Verification & Benchmarks

- **Topic branch:** `perf/vec4-lerp-simd` (`ca04119`) off `upstream/master` (`997e9c7`), touching only `include/cglm/vec4.h` (+31/-13) and `test/src/test_vec4.h` (+114/-26). Zero Rattle files.

### Verification Matrix

| Target / Config | Status | Result |
|---|---|---|
| GCC 16.2.1 Release default (SSE2) | **Run** | `1/1 ctest` PASS; 0/8240 diffs (0 ULP vs upstream oracle & Rattle two-round) |
| GCC 16.2.1 Release `-mavx2 -mfma` | **Run** | `1/1 ctest` PASS; 0 ULP vs Rattle FMA (`2206/8240` diffs vs 2-round oracle; `1794` closer to binary64, `412` farther `<= 1 ULP`; max error vs binary64 drops `1516 -> 855 ULP`) |
| GCC 16.2.1 Release `-DCGLM_ALL_UNALIGNED` | **Run** | `1/1 ctest` PASS; 0/8240 diffs (0 ULP vs upstream oracle) |
| GCC 16.2.1 Release `-DCGLM_USE_C99=ON` | **Run** | `1/1 ctest` PASS |
| Clang 23.1.5 Release default (SSE2) | **Run** | `1/1 ctest` PASS |
| Clang 23.1.5 Release `-mavx2 -mfma` | **Run** | `1/1 ctest` PASS; 0 ULP vs Rattle FMA (bit-identical to GCC `-mavx2 -mfma`) |
| Clang 23.1.5 Release `-DCGLM_ALL_UNALIGNED` | **Run** | `1/1 ctest` PASS |
| Clang 23.1.5 Debug ASan+UBSan `-Wall -Wextra -Wpedantic -Wconversion -Werror` | **Run** | `1/1 ctest` PASS (0 sanitizer findings, 0 warnings) |
| Standalone headers (`clang -x c -std=c99 -Werror` & `-x c++ -std=c++17 -Werror`) | **Run** | PASS |
| Strict C99 `-Wall -Wextra -Wpedantic -Wconversion -Werror` on `src/vec4.c` (GCC & Clang) | **Run** | PASS |
| ARM64 NEON (`zig cc -target aarch64-linux-musl -O3`, default & `-ffp-contract=off`) | **Run (QEMU)** | PASS (`qemu-aarch64-static`); emits `fmla v1.4s, v2.4s, v0.s[0]`; **0 ULP bit-exact** with x86-64 AVX2+FMA |
| ARM64 Scalar `#else` (`zig cc -target aarch64-linux-musl -mcpu=generic-neon -O3 -ffp-contract=off`) | **Run (QEMU)** | PASS (`qemu-aarch64-static`); **0/8240 diffs (0 ULP)** vs upstream oracle |
| WebAssembly SIMD128 (`zig cc -target wasm32-wasi -msimd128 -O3`) | **Compiled only** | PASS; emits `f32x4.splat` + `f32x4.sub` + `f32x4.mul` + `f32x4.add` |
| WebAssembly Scalar (`zig cc -target wasm32-wasi -O3`) | **Compiled only** | PASS |
| Apple Silicon macOS / Windows MSVC | **Not tested** | No linked hardware in sub-agent scope |

### Native Planted-Bug Checks (`ctest` on `gcc_avx2`)

1. Swap `_mm_sub_ps(vt, vf)` -> `_mm_sub_ps(vf, vt)`: **CAUGHT** (`test_frustum.h:125`, `vec4_lerp`).
2. Wrong `glmm_fmadd` addend (`vf` -> `vt`): **CAUGHT** (`test_frustum.h:125`, `vec4_lerp`).
3. Break aliasing by storing to `dest` before loading `to`: **CAUGHT** (`test_vec4.h:943 ASSERT(alias_to[0] == v3[0])` and `test_vec4.h:1241`).
4. Swap `from`/`to` in `glm_vec4_smoothinterp` delegation: **CAUGHT** (`test_vec4.h:1226`).

### Two-Reference Compatibility & Accuracy Summary (8240 lanes = 2060 vec4s)

- **Without FMA (x86-64 SSE2 default, `-DCGLM_ALL_UNALIGNED`, scalar `-ffp-contract=off`):** `0 / 8240` differing lanes (**0 ULP** vs previous implementation).
- **With FMA (x86-64 `-mavx2 -mfma` GCC & Clang, ARM64 NEON default & `-ffp-contract=off`):**
  - `2206 / 8240` lanes differ from two-rounding upstream (`max_ulp = 1516`, `max_abs = 1.10303517e-08`).
  - Worst-difference lane: `vec=840 lane=1`, `from=-0.370358348`, `to=-0.723596573`, `t=-1.04826546`:
    - `prev (2-round) = -7.09295273e-05` (1516 ULP from `f64_ref`)
    - `cand (FMA)     = -7.09184969e-05` (0.5 ULP from `f64_ref`)
    - `f64_ref        = -7.0918496703598066e-05`
  - Against exact binary64 `(double)from + (double)t * ((double)to - (double)from)`: **`1794` lanes closer, `412` lanes farther** (by `<= 1 ULP` where `to - from` float rounding happened to cancel with the second rounding); overall max ULP error vs binary64 drops from **`1516 ULP` -> `855 ULP`**.

### Complete Cost Audit (GCC 16.2.1 `-O3`, minimal linked program calling `glmc_vec4_lerp` + `glmc_vec4_smoothinterp`)

| Build | Linked `.text` (base -> cand) | `glmc_vec4_lerp` size | `glmc_vec4_lerp` stack (`-fstack-usage`) | New runtime helpers (`nm -u`) |
|---|---:|---:|---:|---|
| Default SSE2 (`-O3`) | `8412 -> 8412 B` (`0 B`) | `23 -> 23 B` | `8 -> 8 B` | `0` |
| AVX (`-O3 -mavx`) | `9539 -> 9299 B` (`-240 B`) | `81 -> 30 B` (`-63%`) | `32 -> 8 B` (`-24 B`, canary removed) | `0` |
| AVX2+FMA (`-O3 -mavx2 -mfma`) | `9523 -> 9283 B` (`-240 B`) | `78 -> 27 B` (`-65%`) | `32 -> 8 B` (`-24 B`, canary removed) | `0` |

Maintenance delta: `+18` net lines in `include/cglm/vec4.h` (reusing existing `glmm_load`/`glmm_store`/`glmm_set1_rval`/`glmm_fmadd` abstractions and removing duplicated body in `glm_vec4_smoothinterp`), `+88` net lines of unit tests in `test/src/test_vec4.h`. Zero new build options.

### Pinned CPU-0 Interleaved Multi-Arm Benchmarks
**Machine:** Linux x86-64, AMD Ryzen 9 7900X3D (`taskset -c 0`), 31 interleaved paired rounds after 5 warm-up rounds, true exported SysV ABI (`glmc_*`) + inline header (`glm_*`).

| Compiler & Flags | Workload | Upstream (`ns/vec4`) | Backport (`ns/vec4`) | Speedup (median per-round ratio) |
|---|---|---:|---:|---:|
| GCC 16.2.1 `-O3` (default SSE2) | `glmc_vec4_lerp` (16 hot) | `1.089` | `1.080` | `1.01x` |
| GCC 16.2.1 `-O3` (default SSE2) | `glmc_vec4_lerp` (4096 varied) | `1.090` | `1.090` | `1.00x` |
| GCC 16.2.1 `-O3` (default SSE2) | `glm_vec4_lerp` inline (4096 varied) | `0.378` | `0.378` | `1.00x` |
| GCC 16.2.1 `-O3` (default SSE2) | `glmc_vec4_smoothinterp` (4096) | `1.252` | `1.052` | **`1.19x`** |
| GCC 16.2.1 `-O3 -mavx` | `glmc_vec4_lerp` (16 hot) | `1.536` | `1.096` | **`1.39x`** |
| GCC 16.2.1 `-O3 -mavx` | `glmc_vec4_lerp` (4096 varied) | `1.628` | `1.086` | **`1.48x`** |
| GCC 16.2.1 `-O3 -mavx` | `glm_vec4_lerp` inline (4096 varied) | `0.552` | `0.455` | **`1.23x`** |
| GCC 16.2.1 `-O3 -mavx` | `glmc_vec4_smoothinterp` (4096) | `1.536` | `1.263` | **`1.22x`** |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glmc_vec4_lerp` (16 hot) | `1.566` | `1.184` | **`1.30x`** |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glmc_vec4_lerp` (4096 varied) | `1.779` | `1.203` | **`1.48x`** |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` inline (16 hot) | `0.699` | `0.545` | **`1.29x`** |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` inline (4096 varied) | `0.718` | `0.549` | **`1.30x`** |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glmc_vec4_smoothinterp` (4096) | `1.563` | `1.304` | **`1.21x`** |
| GCC 16.2.1 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` latency chain | `1.919` | `1.468` | **`1.31x`** |
| GCC 16.2.1 `-O3 -DCGLM_ALL_UNALIGNED` | `glmc_vec4_lerp` (4096 varied) | `1.262` | `1.315` | `1.00x` |
| GCC 16.2.1 `-O3 -DCGLM_ALL_UNALIGNED` | `glmc_vec4_smoothinterp` (4096) | `1.711` | `1.431` | **`1.19x`** |
| Clang 23.1.5 `-O3` (default SSE2) | `glmc_vec4_lerp` (4096 varied) | `1.371` | `1.370` | `1.00x` |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glmc_vec4_lerp` (4096 varied) | `1.389` | `1.391` | `1.00x` |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` inline (16 hot) | `0.463` | `0.435` | **`1.07x`** |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` inline (4096 varied) | `0.557` | `0.505` | **`1.08x`** |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glm_vec4_lerp` latency chain | `1.777` | `1.383` | **`1.29x`** |
| Clang 23.1.5 `-O3 -mavx2 -mfma` | `glmc_vec4_smoothinterp` (4096) | `1.250` | `1.419` | `0.88x` (loss: all 4 muls/FMAs share Zen 4 FP-mul ports 0/1 vs `vaddps` on ports 2/3) |
| Rattle FFI (`libcglm_rattle.so`, AVX2+FMA) | `batch_avx2_fma` (4096 varied) | — | `0.411` | ceiling (`74.9%` captured by native single-`vec4` GCC inline loop) |
