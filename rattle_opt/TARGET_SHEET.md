# Target Sheet: `recp/cglm` (`glm_vec4_lerp`)

## 1. Repository & Upstream Policy

- **Upstream URL:** `https://github.com/recp/cglm`
- **Fork URL:** `https://github.com/offlineartisan/cglm`
- **Base commit / branch:** `upstream/master` (`997e9c7`, "match neon mat3 stores")
- **Root license:** MIT (`LICENSE`)
- **Per-file license headers (touched & included headers):**
  - `include/cglm/vec4.h`: MIT License (Copyright Recep Aslantas)
  - `include/cglm/vec4-ext.h`: MIT License
  - `include/cglm/common.h`, `include/cglm/types.h`, `include/cglm/util.h`: MIT License
  - `include/cglm/simd/{intrin,x86,arm,wasm}.h`: MIT License
  - `src/vec4.c`, `test/src/test_vec4.h`: MIT License
  - **Copyleft boundary:** None — 100% permissive MIT across repo root and all touched files. `rattle-opt` remains local-only by default; zero Rattle files on PR topic branches.
- **PR base branch:** `master` (verified via `git branch -r` and `.github/workflows/ci.yml`).
- **PR template:** None (`.github/` contains only `FUNDING.yml` and `workflows/`).
- **AI policy:** None stated in `CONTRIBUTING.md`, `README.md`, or `.github/`.
- **Issue-first rule:** `CONTRIBUTING.md` under `# New Features` states:
  > "This library may not accept all new features, it is better to create an issue and get approval before coding"
  (Applies to new features; this change optimizes existing `glm_vec4_lerp` / `glm_vec4_smoothinterp` APIs without adding new public functions. Flagged in ledger for maintainer transparency.)
- **Coding conventions (`CONTRIBUTING.md` & `include/cglm/vec4.h`):**
  - Written in C99/C11 (compilable as C++17 too; CI checks `clang -x c -std=c99 -Werror -fsyntax-only` and `clang -x c++ -std=c++17 -Werror -fsyntax-only` on every public header).
  - Strict C89 style discipline: C89 `/* ... */` comments only (no `//`), top-of-scope variable declarations before any statements, 2-space indentation (no TABs), 80-column line wrap.
  - Return type and `CGLM_INLINE` / `CGLM_EXPORT` each on their own line.
  - Zero warnings under `-Wall -Wextra -Wpedantic -Wconversion` (CMakeLists.txt:47) and `-Werror`.
  - Sanitizer clean under ASan + UBSan.
- **Work in flight (checked 2026-12-25 via `gh pr list` & scout dossier):**
  - Open PRs (#446 `mat4_mul_mvp`, #170 `flt-epsilon`, #135 remove impl files, #128 `euler`, #64 avx `mat4 inv`): none touch `vec4.h` lerp/smoothinterp.
  - Recently merged PRs: #507 (`wasm: simplify SIMD128 matrix kernels and reductions`), #508 (`Add NEON mat3_mul/mat2_transp/vec4 ops`), #512 (`include missing headers`), #513 (`util: fix glm_sign for INT_MIN`). Our SIMD dispatch style matches `#507` and `#508` (`#if defined(__wasm__) && defined(__wasm_simd128__) ... #elif defined(__SSE__) || defined(__SSE2__) ... #elif defined(CGLM_NEON_FP) ... #else ...`).
  - Note: Bonus bug spotted in `include/cglm/simd/x86.h:356` (`glmm256_fnmsub` calls `_mm256_fmsub_ps`) is intentionally excluded from this performance branch (per `BACKPORT.md` §3).

## 2. Intended Execution Environments & Build Matrix

| Target / Preset | Hot-Path Backend | Compiler / Arch | Default FP Contraction | Stack Constraints | Verification Method |
|---|---|---|---|---|---|
| Linux x86-64 default (SSE2) | `CGLM_SIMD_x86` (`__SSE2__`, no FMA) | GCC 16.2.1 / Clang 23.1.5 `-O3` | `-ffp-contract=fast` (GCC) / `on` (Clang), no FMA ISA | Leaf fn, 8 B frame | **Run** (native x86-64 Linux) |
| Linux x86-64 AVX2+FMA | `CGLM_SIMD_x86` (`__AVX2__`, `__FMA__`) | GCC 16.2.1 / Clang 23.1.5 `-O3 -mavx2 -mfma` | Explicit `_mm_fmadd_ps` in `glmm_fmadd` | Leaf fn, must drop 32 B -> 8 B (no canary) | **Run** (native x86-64 Linux) |
| Linux x86-64 AVX (no FMA) | `CGLM_SIMD_x86` (`__AVX__`) | GCC 16.2.1 / Clang 23.1.5 `-O3 -mavx` | None (no FMA ISA) | Leaf fn, must drop 32 B -> 8 B | **Run** (native x86-64 Linux) |
| Linux x86-64 Unaligned | `CGLM_ALL_UNALIGNED` (`_mm_loadu_ps`/`_mm_storeu_ps`) | GCC 16.2.1 / Clang 23.1.5 `-O3 -DCGLM_ALL_UNALIGNED` | Same as ISA | Leaf fn, 8 B | **Run** (native x86-64 Linux) |
| Linux x86-64 Scalar fallback | Scalar `#else` (`-mno-sse` / no SIMD) | GCC 16.2.1 `-O3 -mno-sse` or `#undef` / scalar test | Standard FP32 | Leaf fn | **Run** (scalar path verified via `-mno-sse` / ARMv7 no-NEON or explicit scalar compile) |
| ARM64 Linux (NEON) | `CGLM_NEON_FP` (`vfmaq_f32` via `glmm_fmadd`) | `zig cc -target aarch64-linux-musl -O3` (default & `-ffp-contract=off`) | Explicit `vfmaq_f32` in `glmm_fmadd` | Leaf fn, 0 B stack | **Run** (emulated via `qemu-aarch64-static`; correctness only, no timing claims) |
| WebAssembly SIMD128 | `CGLM_SIMD_WASM` (`wasm_f32x4_*`) | `zig cc -target wasm32-wasi -msimd128 -O3` | None (separate mul+add) | Small WASM stack | **Compiled only** (plus codegen inspection) |
| WebAssembly Scalar | Scalar `#else` | `zig cc -target wasm32-wasi -O3` | None | Small WASM stack | **Compiled only** |
| Apple Silicon / Windows MSVC | `CGLM_NEON_FP` / `CGLM_SIMD_x86` | Apple Clang / MSVC | Explicit `glmm_fmadd` | Leaf fn | **Not tested** (no linked hardware in sub-agent scope) |

## 3. Configuration Options

| Option | Default | Effect on Output | Effect on Speed / Memory | Upstream Tests That Build It |
|---|---|---|---|---|
| `CGLM_SHARED` / `CGLM_STATIC` | `SHARED=ON`, `STATIC=OFF` | None | Exported `glmc_*` DSO calls vs static archive | CMake & CI build both |
| `CGLM_USE_C99` | `OFF` (C11 default) | None | None | CI tests `-std=c99` headers |
| `CGLM_ALL_UNALIGNED` | Unset (16-byte aligned `vec4`) | None | `_mm_loadu_ps`/`_mm_storeu_ps` vs aligned ops | Supported via `glmm_load`/`glmm_store` |
| `-msse` / `-msse2` / `-mavx` / `-mavx2` | Compiler default (`-msse2` on x86-64) | None without `-mfma` | Broadcast/load/FMA instruction selection | CI matrix tests `none`, `sse`, `sse2`, `sse3`, `sse4`, `avx`, `avx2` |
| `-mfma` (x86-64) / NEON (ARM64) | Off on x86-64 default; On on ARM64 | Single-rounding FMA `fma(t, to - from, from)` (`<= 1 ULP` vs separate mul+add, strictly closer to exact) | Eliminates 1 FP op & cuts latency; fixes GCC `-mavx`/`-mavx2` stack canary spill | Optional user flag on x86-64; default on ARM64 |
| `CGLM_FAST_MATH` (`-ffast-math`) | Off | Non-IEEE NaN/Inf assumptions | Allows algebraic reassociation | Guarded in `test_vec4.h` |

## 4. Shipped-Build Impact Truth Table

| Function / File | Reached By | Impact |
|---|---|---|
| `glm_vec4_lerp` (`include/cglm/vec4.h`) | Direct header-only callers, `glmc_vec4_lerp` (`src/vec4.c`), `glm_vec4_lerpc`, `glm_vec4_mix`, `glm_vec4_mixc`, `glms_vec4_lerp*`, `glms_vec4_mix*`, `glm_quat_lerp`, `glm_quat_lerpc`, `glm_quat_nlerp`, `glm_quat_slerp` (near-parallel fallback), `glm_frustum_corners_at`, `glm_perlin_vec4`, `glm_perlin_vec3` | **Direct**: eliminates `vec4 s, v;` temporaries & 4 helper calls; eliminates GCC `-mavx`/`-mavx2` 32 B stack frame + `__stack_chk_fail` canary caused by `glmm_set1(val)` taking `&val`; uses hardware FMA (`glmm_fmadd`) on x86 `__FMA__` (both GCC and Clang) and ARM64 NEON (`vfmaq_f32`). |
| `glm_vec4_smoothinterp` (`include/cglm/vec4.h`) | Direct callers, `glmc_vec4_smoothinterp`, `glm_vec4_smoothinterpc`, `glmc_vec4_smoothinterpc` | **Direct**: delegates to `glm_vec4_lerp(from, to, glm_smooth(t), dest)` instead of duplicating the 4-call `vec4 s, v;` sequence; inherits all SIMD/FMA/stack improvements. |

No target bypasses `include/cglm/vec4.h` for `glm_vec4_lerp` or `glmc_vec4_lerp` (`src/vec4.c` forwards directly to the inline header).

## 5. Numerical & Cross-Backend API Contract

- **Formula:** `dest[i] = from[i] + t * (to[i] - from[i])` for `i in {0, 1, 2, 3}`.
- **Two references (`BACKPORT.md` §3):**
  1. **Previous implementation (compatibility oracle):** unmodified upstream `glm_vec4_lerp` (`broadcast` -> `sub` -> `mul` -> `add`, two roundings on mul+add).
  2. **Independent reference (accuracy):** exact IEEE-754 binary64 arithmetic `(double)from[i] + (double)t * ((double)to[i] - (double)from[i])` (and exact rational `crossfade_q` over `ℚ` in Rattle).
- **Precision Regime:**
  - **Without hardware FMA** (x86-64 SSE2/AVX without `-mfma`, WASM SIMD128, scalar `-ffp-contract=off`): **Regime B (0 ULP bit-exact)** against upstream `glm_vec4_lerp` (identical `sub`, `mul`, `add` IEEE-754 operations in identical operand order).
  - **With hardware FMA** (x86-64 `-mfma`, ARM64 `vfmaq_f32`): **Regime C (Near/Estimate FP32 via single-FMA crossfade)**: matches `dsp_core::crossfade_fma32(from, to, t)` = `fma(t, to - from, from)` to **0 ULP**. Over `ℚ`, `CrossfadeAlgebra::crossfade_fma_equiv_q` proves `a + t * (b - a) == (1 - t) * a + t * b`, with proved endpoints (`t=0 -> a`, `t=1 -> b`, `a=b -> a`) and convex no-overshoot bounds (`min(a,b) <= y <= max(a,b)` for `0 <= t <= 1`). Compared to two-rounding `add(from, mul(t, sub(to, from)))`, single-FMA differs by at most `1 ULP` on finite inputs and has strictly smaller-or-equal rounding error relative to the exact reference.
- **Aliasing contract:** Must remain safe when `dest == from`, `dest == to`, or `from == to` (guaranteed because SIMD loads `vf`, `vt` into registers before `glmm_store`, and scalar evaluates lane-by-lane).

## 6. Stack Frame Budget

- Baseline (`gcc -O3 -fstack-usage -c src/vec4.c`):
  - Default SSE2: `glmc_vec4_lerp = 8 B`, `glmc_vec4_lerpc = 8 B`, `glmc_vec4_smoothinterp = 8 B`, `glmc_vec4_smoothinterpc = 8 B` (static).
  - AVX2+FMA (`-mavx2 -mfma`): `glmc_vec4_lerp = 32 B`, `glmc_vec4_lerpc = 32 B`, `glmc_vec4_smoothinterp = 32 B`, `glmc_vec4_smoothinterpc = 32 B` (static — caused by `glmm_set1` taking `&val` and triggering `-fstack-protector-strong`).
- **Budget:** Target `<= 8 B` static (0 B growth; expected `-24 B` reduction on AVX/AVX2+FMA).

## 7. Role of Rattle on Each Target

- **x86-64 Linux (`rattle_opt/` on branch `rattle-opt`):** Proved scalar (`cglm_base`) and 8-lane AVX2+FMA (`cglm_opt`) Rattle kernels reusing `@rattle_dsp_proofs//dsp_core` (`0` axioms, `0` duplicates), exported via `libcglm_rattle.so` as a direct C FFI oracle and vectorized batch ceiling.
- **All shipped targets (x86-64, ARM64, WASM, scalar):** Clean native C implementation in `include/cglm/vec4.h` on branch `perf/vec4-lerp-simd` with zero Rattle dependencies. Rattle proofs cover only the Rattle kernels in `rattle_opt/`, never the native C patch.
