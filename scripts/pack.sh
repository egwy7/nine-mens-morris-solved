#!/usr/bin/env bash
# Packs the finished tables into one compressed archive for download.
set -euo pipefail
cd "$(dirname "$0")/.."

command -v zstd >/dev/null || { apt-get update -qq && apt-get install -y -qq zstd; }
src="${1:-data/full}"
out="data/tables.tar.zst"
tar -cf - -C "$(dirname "$src")" "$(basename "$src")" | zstd -T0 -6 -o "$out" -f
ls -lh "$out"
sha256sum "$out" | tee "$out.sha256"
