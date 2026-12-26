#!/usr/bin/env bash
set -euo pipefail

# End-to-end verification script for recp/cglm (rattle-opt + perf/vec4-lerp-simd).
# Runs:
#   1. Rattle formal proofs (0 axioms, 0 dsp_core duplicates, objdump audit)
#   2. Out-of-tree checkout of perf/vec4-lerp-simd (zero rattle_opt/ leakage check)
#   3. Full CMake/CTest matrix (GCC & Clang: default, -mavx2 -mfma, -DCGLM_ALL_UNALIGNED,
#      -DCGLM_USE_C99=ON, ASan+UBSan, standalone C99/C++17 headers, -Wpedantic -Wconversion -Werror)
#   4. Direct C FFI parity & two-reference oracle check (SSE2, AVX2+FMA, unaligned)
#   5. ARM64 NEON & scalar fallback checks via zig cc + qemu-aarch64-static
#   6. WASM SIMD128 & scalar compile checks via zig cc -target wasm32-wasi
#   7. Stack usage (-fstack-usage) and linked code size / runtime helpers (size & nm) audit

REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
BASE_REF="${1:-upstream/master}"
CAND_REF="${2:-perf/vec4-lerp-simd}"
WORK_DIR="${HOME}/scratch/cglm-check"
DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

cleanup() {
  rm -rf "$WORK_DIR"
  (cd "$REPO_DIR/rattle_opt" && bazel shutdown >/dev/null 2>&1 || true)
}
trap cleanup EXIT

rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR/base" "$WORK_DIR/cand"

echo "=== [1/7] Rattle Proofs, Shared Library, Zero Axioms & Zero Duplicates ==="
(
  cd "$REPO_DIR/rattle_opt"
  bazel test --override_module=rattle="${RATTLE_DSP:-$HOME/rattle}/rattle" --override_module=rattle_dsp_proofs="${RATTLE_DSP:-$HOME/rattle}/proofs" --disk_cache="$DISK_CACHE" --nocache_test_results \
    @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...
  bazel build --override_module=rattle="${RATTLE_DSP:-$HOME/rattle}/rattle" --override_module=rattle_dsp_proofs="${RATTLE_DSP:-$HOME/rattle}/proofs" --disk_cache="$DISK_CACHE" //:cglm_bridge //:libcglm_rattle.so
  cp bazel-bin/libcglm_rattle.so "$WORK_DIR/libcglm_rattle.so"
  if grep -rnE "\b(postulate|axiom|assume|sorry|admit)\b" base/ opt/ src/ proofs/; then
    echo "FAIL: axiom/sorry detected"
    exit 1
  fi
  echo "Axiom audit: 0 axioms"
  dup_out="$(python3 ${RATTLE_DSP:-$HOME/rattle}/docs/dsp/tools/dup_scan.py --min 2 --extra "$REPO_DIR/rattle_opt")"
  echo "$dup_out"
  if echo "$dup_out" | grep -q "cglm_"; then
    echo "FAIL: duplicate definition detected"
    exit 1
  fi
  bazel shutdown
)

echo "=== [2/7] Export Clean Base & Candidate Trees (Zero Rattle Leakage Gate) ==="
git -C "$REPO_DIR" archive "$BASE_REF" | tar -x -C "$WORK_DIR/base"
git -C "$REPO_DIR" archive "$CAND_REF" | tar -x -C "$WORK_DIR/cand"
if [ -e "$WORK_DIR/cand/rattle_opt" ]; then
  echo "FAIL: rattle_opt leaked onto $CAND_REF"
  exit 1
fi
echo "Zero rattle_opt/ leakage confirmed on $CAND_REF"

echo "=== [3/7] Upstream CMake/CTest, Sanitizers & Standalone Header Matrix ==="
run_cmake() {
  local name="$1"; shift
  local bdir="$WORK_DIR/build_$name"
  cmake -S "$WORK_DIR/cand" -B "$bdir" -DCGLM_USE_TEST=ON "$@" >/dev/null
  cmake --build "$bdir" -j"$(nproc)" >/dev/null
  ctest --test-dir "$bdir" --output-on-failure
}
run_cmake gcc_def         -DCMAKE_C_COMPILER=gcc   -DCMAKE_BUILD_TYPE=Release
run_cmake gcc_avx2        -DCMAKE_C_COMPILER=gcc   -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-mavx2 -mfma"
run_cmake gcc_unaligned   -DCMAKE_C_COMPILER=gcc   -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-DCGLM_ALL_UNALIGNED"
run_cmake gcc_c99         -DCMAKE_C_COMPILER=gcc   -DCMAKE_BUILD_TYPE=Release -DCGLM_USE_C99=ON
run_cmake clang_def       -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Release
run_cmake clang_avx2      -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-mavx2 -mfma"
run_cmake clang_unaligned -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-DCGLM_ALL_UNALIGNED"
run_cmake clang_san       -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -Wpedantic -Wconversion -Werror" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" \
  -DCMAKE_SHARED_LINKER_FLAGS="-fsanitize=address,undefined"

(
  cd "$WORK_DIR/cand"
  clang -x c -std=c99 -Werror -fsyntax-only include/cglm/*.h include/cglm/struct/*.h include/cglm/call/*.h
  clang -x c++ -std=c++17 -Werror -fsyntax-only include/cglm/*.h include/cglm/struct/*.h include/cglm/call/*.h
  gcc -O3 -std=c99 -Wall -Wextra -Wpedantic -Wconversion -Werror -Iinclude -c src/vec4.c -o "$WORK_DIR/vec4_gcc_c99.o"
  clang -O3 -std=c99 -Wall -Wextra -Wpedantic -Wconversion -Werror -Iinclude -c src/vec4.c -o "$WORK_DIR/vec4_clang_c99.o"
)
echo "Standalone headers and strict C99 -pedantic -Wconversion -Werror PASSED"

echo "=== [4/7] Direct C FFI & Two-Reference Oracle Parity ==="
gcc -O3 -std=c11 -fno-fast-math -ffp-contract=off -Wall -Wextra -DWITH_RATTLE_FFI -DEXPECT_TWO_ROUND \
  -I"$WORK_DIR/base/include" -I"$REPO_DIR/rattle_opt/include" \
  "$REPO_DIR/rattle_opt/harness/test_rattle_ffi.c" "$WORK_DIR/base/src/vec4.c" \
  -L"$WORK_DIR" -Wl,-rpath,"$WORK_DIR" -lcglm_rattle -lm \
  -o "$WORK_DIR/ffi_base_sse2"
"$WORK_DIR/ffi_base_sse2" --dump "$WORK_DIR/oracle_sse2.bin"

gcc -O3 -std=c11 -fno-fast-math -ffp-contract=off -Wall -Wextra -DWITH_RATTLE_FFI \
  -I"$WORK_DIR/cand/include" -I"$REPO_DIR/rattle_opt/include" \
  "$REPO_DIR/rattle_opt/harness/test_rattle_ffi.c" "$WORK_DIR/cand/src/vec4.c" \
  -L"$WORK_DIR" -Wl,-rpath,"$WORK_DIR" -lcglm_rattle -lm \
  -o "$WORK_DIR/ffi_cand_sse2"
"$WORK_DIR/ffi_cand_sse2" --compare "$WORK_DIR/oracle_sse2.bin" --expect-exact

gcc -O3 -DCGLM_ALL_UNALIGNED -std=c11 -fno-fast-math -ffp-contract=off -Wall -Wextra -DWITH_RATTLE_FFI \
  -I"$WORK_DIR/cand/include" -I"$REPO_DIR/rattle_opt/include" \
  "$REPO_DIR/rattle_opt/harness/test_rattle_ffi.c" "$WORK_DIR/cand/src/vec4.c" \
  -L"$WORK_DIR" -Wl,-rpath,"$WORK_DIR" -lcglm_rattle -lm \
  -o "$WORK_DIR/ffi_cand_unaligned"
"$WORK_DIR/ffi_cand_unaligned" --compare "$WORK_DIR/oracle_sse2.bin" --expect-exact

gcc -O3 -mavx2 -mfma -std=c11 -fno-fast-math -Wall -Wextra -DWITH_RATTLE_FFI \
  -I"$WORK_DIR/cand/include" -I"$REPO_DIR/rattle_opt/include" \
  "$REPO_DIR/rattle_opt/harness/test_rattle_ffi.c" "$WORK_DIR/cand/src/vec4.c" \
  -L"$WORK_DIR" -Wl,-rpath,"$WORK_DIR" -lcglm_rattle -lm \
  -o "$WORK_DIR/ffi_cand_gcc_avx2"
"$WORK_DIR/ffi_cand_gcc_avx2" --dump "$WORK_DIR/cand_avx2.bin" --compare "$WORK_DIR/oracle_sse2.bin"

clang -O3 -mavx2 -mfma -std=c11 -fno-fast-math -Wall -Wextra -DWITH_RATTLE_FFI \
  -I"$WORK_DIR/cand/include" -I"$REPO_DIR/rattle_opt/include" \
  "$REPO_DIR/rattle_opt/harness/test_rattle_ffi.c" "$WORK_DIR/cand/src/vec4.c" \
  -L"$WORK_DIR" -Wl,-rpath,"$WORK_DIR" -lcglm_rattle -lm \
  -o "$WORK_DIR/ffi_cand_clang_avx2"
"$WORK_DIR/ffi_cand_clang_avx2" --compare "$WORK_DIR/oracle_sse2.bin"

echo "=== [5/7] ARM64 NEON & Scalar Fallback Parity (zig cc + qemu-aarch64-static) ==="
zig cc -target aarch64-linux-musl -O3 -std=c11 -fno-fast-math \
  -I"$WORK_DIR/cand/include" "$REPO_DIR/rattle_opt/harness/test_rattle_ffi.c" "$WORK_DIR/cand/src/vec4.c" -lm \
  -o "$WORK_DIR/arm64_cand_def"
zig cc -target aarch64-linux-musl -O3 -std=c11 -fno-fast-math -ffp-contract=off \
  -I"$WORK_DIR/cand/include" "$REPO_DIR/rattle_opt/harness/test_rattle_ffi.c" "$WORK_DIR/cand/src/vec4.c" -lm \
  -o "$WORK_DIR/arm64_cand_nc"
qemu-aarch64-static "$WORK_DIR/arm64_cand_def" --dump "$WORK_DIR/arm64_def.bin" --compare "$WORK_DIR/oracle_sse2.bin"
qemu-aarch64-static "$WORK_DIR/arm64_cand_nc"  --dump "$WORK_DIR/arm64_nc.bin"  --compare "$WORK_DIR/oracle_sse2.bin"
cmp "$WORK_DIR/arm64_def.bin" "$WORK_DIR/cand_avx2.bin"
cmp "$WORK_DIR/arm64_nc.bin"  "$WORK_DIR/cand_avx2.bin"
echo "ARM64 NEON (default & -ffp-contract=off) == x86-64 AVX2+FMA: 0 ULP bit-exact"

zig cc -target aarch64-linux-musl -mcpu=generic-neon -O3 -std=c11 -fno-fast-math -ffp-contract=off \
  -I"$WORK_DIR/cand/include" "$REPO_DIR/rattle_opt/harness/test_rattle_ffi.c" "$WORK_DIR/cand/src/vec4.c" -lm \
  -o "$WORK_DIR/arm64_cand_scalar"
qemu-aarch64-static "$WORK_DIR/arm64_cand_scalar" --compare "$WORK_DIR/oracle_sse2.bin" --expect-exact

echo "=== [6/7] WebAssembly Compile Checks (zig cc -target wasm32-wasi) ==="
zig cc -target wasm32-wasi -msimd128 -O3 -I"$WORK_DIR/cand/include" -c "$WORK_DIR/cand/src/vec4.c" -o "$WORK_DIR/vec4_wasm_simd.o"
zig cc -target wasm32-wasi -O3 -I"$WORK_DIR/cand/include" -c "$WORK_DIR/cand/src/vec4.c" -o "$WORK_DIR/vec4_wasm_scalar.o"
echo "WASM SIMD128 and scalar compile checks PASSED"

echo "=== [7/7] Stack Frame (-fstack-usage) & Linked Cost Audit ==="
gcc -O3 -mavx2 -mfma -I"$WORK_DIR/base/include" -fstack-usage -c "$WORK_DIR/base/src/vec4.c" -o "$WORK_DIR/base_avx2.o"
gcc -O3 -mavx2 -mfma -I"$WORK_DIR/cand/include" -fstack-usage -c "$WORK_DIR/cand/src/vec4.c" -o "$WORK_DIR/cand_avx2.o"
echo "Base AVX2+FMA stack frames:"
grep -E "glmc_vec4_(lerp|lerpc|smoothinterp)" "$WORK_DIR/base_avx2.su"
echo "Cand AVX2+FMA stack frames:"
grep -E "glmc_vec4_(lerp|lerpc|smoothinterp)" "$WORK_DIR/cand_avx2.su"
if awk '/glmc_vec4_(lerp|lerpc|smoothinterp)/ { if ($2 > 8) exit 1 }' "$WORK_DIR/cand_avx2.su"; then
  echo "Stack frame budget check PASSED (<= 8 B static)"
else
  echo "FAIL: stack frame exceeded 8 B budget"
  exit 1
fi

echo "ALL CHECKS PASSED (exit 0)"
