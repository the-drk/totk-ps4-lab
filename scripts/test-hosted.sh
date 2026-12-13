#!/usr/bin/env bash
# Existing host tools only. No provisioning, reference fetching or console use.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TOTK_HOST_BUILD:-$HOME/totk-ps4-lab-build/hosted-contracts}"
python3 "$ROOT/tools/check_host_cpu.py"
cmake -S "$ROOT" -B "$OUT" -G Ninja \
    -DCMAKE_C_COMPILER="${CC:-clang}" -DCMAKE_CXX_COMPILER="${CXX:-clang++}" \
    -DTOTK_PC_SOURCE="$ROOT/refs/pc-recomp" \
    '-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer' \
    '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer'
cmake --build "$OUT" --parallel 2
ctest --test-dir "$OUT" --output-on-failure
