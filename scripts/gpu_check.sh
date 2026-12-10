#!/usr/bin/env bash
# Build on a CUDA box, run the CPU tests, then solve up to 8 pieces on both
# CPU and GPU and make sure the tables are byte-identical.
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
ctest --test-dir build --output-on-failure

rm -rf data/cpu data/gpu
./build/solve 8 --out data/cpu
time ./build/gpusolve --data data/gpu --max-total 8 --verify

for f in data/cpu/*.bin; do
  cmp "$f" "data/gpu/$(basename "$f")"
done
echo "GPU tables match CPU tables"
