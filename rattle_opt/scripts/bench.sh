#!/usr/bin/env bash
set -euo pipefail

# Pinned CPU-0 interleaved paired benchmark comparing upstream/master vs perf/vec4-lerp-simd
# (plus proved Rattle FFI kernels from libcglm_rattle.so).
# Always runs out-of-tree in ~/scratch/cglm-bench to keep the repo working tree clean.

REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
BASE_REF="${1:-upstream/master}"
CAND_REF="${2:-perf/vec4-lerp-simd}"
WORK_DIR="${HOME}/scratch/cglm-bench"
DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR/base_tree/include/cglm" "$WORK_DIR/cand_tree/include/cglm"

git -C "$REPO_DIR" archive "$BASE_REF" include/cglm | tar -x -C "$WORK_DIR/base_tree"
git -C "$REPO_DIR" archive "$CAND_REF" include/cglm | tar -x -C "$WORK_DIR/cand_tree"

# Build libcglm_rattle.so if not already cached in $WORK_DIR
(
  cd "$REPO_DIR/rattle_opt"
  bazel build --disk_cache="$DISK_CACHE" //:cglm_bridge //:libcglm_rattle.so >/dev/null
  cp bazel-bin/libcglm_rattle.so "$WORK_DIR/libcglm_rattle.so"
  bazel shutdown >/dev/null
)

echo "Host: $(uname -srm)"
lscpu | grep -E "Model name" || true
echo "GCC:   $(gcc --version | head -n 1)"
echo "Clang: $(clang --version | head -n 1)"
echo "Base:  $(git -C "$REPO_DIR" rev-parse --short "$BASE_REF") ($BASE_REF)"
echo "Cand:  $(git -C "$REPO_DIR" rev-parse --short "$CAND_REF") ($CAND_REF)"
echo "Pinned CPU-0 (taskset -c 0), 31 rounds interleaved after 5 warm-up rounds:"
echo ""

for cc in gcc clang; do
  for cfg in "def:" "avx:-mavx" "avx2:-mavx2 -mfma" "unaligned:-DCGLM_ALL_UNALIGNED"; do
    tag="${cfg%%:*}"
    flags="${cfg#*:}"
    $cc -O3 $flags -std=c11 -fno-fast-math -DARM_PREFIX=base \
      -I"$WORK_DIR/base_tree/include" \
      -c "$REPO_DIR/rattle_opt/harness/arm_tu_abi.c" -o "$WORK_DIR/base_${cc}_${tag}.o"
    $cc -O3 $flags -std=c11 -fno-fast-math -DARM_PREFIX=cand \
      -I"$WORK_DIR/cand_tree/include" \
      -c "$REPO_DIR/rattle_opt/harness/arm_tu_abi.c" -o "$WORK_DIR/cand_${cc}_${tag}.o"
    extra=""
    if [ "$cc" = "gcc" ] && [ "$tag" = "avx2" ]; then
      extra="-DWITH_RATTLE_FFI -I$REPO_DIR/rattle_opt/include -L$WORK_DIR -Wl,-rpath,$WORK_DIR -lcglm_rattle"
    fi
    $cc -O3 $flags -std=c11 -fno-fast-math \
      "$REPO_DIR/rattle_opt/harness/paired_bench.c" \
      "$WORK_DIR/base_${cc}_${tag}.o" \
      "$WORK_DIR/cand_${cc}_${tag}.o" \
      $extra -lm -o "$WORK_DIR/paired_${cc}_${tag}"
    taskset -c 0 "$WORK_DIR/paired_${cc}_${tag}" "${cc}-${tag}"
  done
done

rm -rf "$WORK_DIR"
