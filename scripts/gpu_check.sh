#!/usr/bin/env bash
# Build on a CUDA box, run the CPU tests, then solve a 4-pieces-a-side game
# (moving phase up to 8 pieces + placement) on both CPU and GPU and make sure
# every table is byte-identical.
set -euo pipefail
cd "$(dirname "$0")/.."

nvidia-smi --query-gpu=name,memory.total,driver_version --format=csv,noheader
nvcc --version | tail -n 1

cmake_ok() {
  command -v cmake >/dev/null || return 1
  local v
  v=$(cmake --version | head -n 1 | awk '{print $3}')
  [ "$(printf '%s\n3.24\n' "$v" | sort -V | head -n 1)" = "3.24" ]
}
if ! cmake_ok; then
  pip install -q --upgrade cmake
  hash -r
fi

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j "$(nproc)"
test -x build/gpusolve || { echo "gpusolve was not built"; exit 1; }
ctest --test-dir build --output-on-failure -j "$(nproc)"

rm -rf data/cpu data/gpu
time ./build/solve 8 --pieces 4 --out data/cpu
time ./build/gpusolve --data data/gpu --max-total 8 --pieces 4 --verify

cpu_count=$(ls data/cpu/*.bin | wc -l)
gpu_count=$(ls data/gpu/*.bin | wc -l)
[ "$cpu_count" = "$gpu_count" ] || { echo "file count differs: cpu $cpu_count, gpu $gpu_count"; exit 1; }
for f in data/cpu/*.bin; do
  cmp "$f" "data/gpu/$(basename "$f")"
done
echo "all $cpu_count GPU tables match the CPU tables"
