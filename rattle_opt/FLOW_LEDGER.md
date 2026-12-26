# Flow Ledger: `recp/cglm` (`glm_vec4_lerp`)

## 1. Session & Policy Audit

- **Repo:** `recp/cglm` (MIT License; all touched headers and tests MIT). `rattle-opt` stays local-only; PR branch `perf/vec4-lerp-simd` has zero Rattle files.
- **Base commit:** `upstream/master` at `997e9c7` ("match neon mat3 stores").
- **AI policy:** None stated.
- **Issue-first rule:** `CONTRIBUTING.md` requests an issue before coding for *new features*; this patch optimizes existing `glm_vec4_lerp` (and `glm_vec4_smoothinterp`) with no API additions.
- **PR template:** None.
- **Overlapping open PRs:** None touch `vec4.h` lerp/smoothinterp.
- **Bonus defect noted (kept strictly separate):** `include/cglm/simd/x86.h:356` (`glmm256_fnmsub` calls `_mm256_fmsub_ps` instead of `_mm256_fnmsub_ps`). Not touched on `perf/vec4-lerp-simd`.
- **Host machine:** Linux x86-64, AMD Ryzen 9 7900X3D 12-Core Processor (AVX2, FMA, AVX-512), GCC 16.2.1, Clang 23.1.5, Zig 0.17.1 (`zig cc`), `qemu-aarch64-static`.

## 2. Step 1 — Baseline & Proof Match

- **Jev proof matcher:** `jev_proof_match.py` exited with parser notice (`failed to locate body for pub fn load_f64x4 in dsp_core/src/lib.rt`); inspected `@rattle_dsp_proofs//dsp_core` directly per `rattlecage` §2.2.
- **Matched `dsp_core` primitives (0 duplicates):**
  - Scalar: `dsp_core::{sub32, mul32, add32, crossfade_fma32}`
  - SIMD (8-lane f32x8): `dsp_core::{load_f32x8, store_f32x8, crossfade_fma_f32x8}`
  - Rational algebra lemmas (`0` axioms): `Rattle.dsp_core.specs.Lemmas.CrossfadeAlgebra::{crossfade_fma_equiv_q, crossfade_at_zero_q, crossfade_at_one_q, crossfade_constant_q, crossfade_convex_lower_q, crossfade_convex_upper_q}`
- **Baseline upstream test run (`cmake -DCMAKE_BUILD_TYPE=Release -DCGLM_USE_TEST=ON`):** `1/1 Test #1: cglm.tests Passed (0.10 sec)`.
- **Baseline codegen & stack audit (`gcc -O3 -fstack-usage -c src/vec4.c`):**
  - Default SSE2: `glmc_vec4_lerp` = `8 B` static (`shufps` + `subps` + `mulps` + `addps`).
  - GCC `-O3 -mavx2 -mfma`: `glmc_vec4_lerp`, `glmc_vec4_lerpc`, `glmc_vec4_smoothinterp`, `glmc_vec4_smoothinterpc` each = `32 B` static, emitting `subq $24, %rsp`, stack canary (`%fs:40`, `call __stack_chk_fail@PLT`), and `vmovss %xmm0, 4(%rsp)` because `glm_vec4_broadcast(t, s)` invokes `glmm_set1(val)` -> `_mm_broadcast_ss(&val)`.
  - Clang `-O3 -mavx2 -mfma`: emits separate `vmulps` + `vaddps` (no FMA) because Clang does not contract separate SSE intrinsics.
  - ARM64 `zig cc -target aarch64-linux-musl -O3`: emits separate `fmul` + `fadd` (no `fmla`).

## 3. Step 2 & 3 — Proved Rattle Crates & Direct C FFI

*(Pending Step 2/3 execution.)*

## 4. Step 4 — Native Backport, Multi-Target Verification & Benchmarks

*(Pending Step 4 execution.)*
