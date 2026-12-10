#!/usr/bin/env bash
# Full moving phase run in the background. Safe to start again after an
# interruption: finished tables on disk are skipped.
set -euo pipefail
cd "$(dirname "$0")/.."

mkdir -p data/gpu
nohup ./build/gpusolve --data data/gpu --max-total "${1:-18}" --verify >> data/gpu/run.out 2>&1 &
echo "started, pid $!"
echo "follow with: tail -f data/gpu/log.txt"
