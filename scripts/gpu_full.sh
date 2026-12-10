#!/usr/bin/env bash
# Full run (moving phase, then placement) in the background. Safe to start
# again after an interruption: finished tables on disk are skipped.
# Needs about 60 GB free for the raw tables.
set -euo pipefail
cd "$(dirname "$0")/.."

mkdir -p data/full
nohup ./build/gpusolve --data data/full --max-total 18 --pieces 9 --verify >> data/full/run.out 2>&1 &
echo "started, pid $!"
echo "follow with: tail -f data/full/log.txt"
