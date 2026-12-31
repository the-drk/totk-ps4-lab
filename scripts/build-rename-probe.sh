#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
export PS4_KIT
python3 "$ROOT/tools/lab.py" doctor --kit "$PS4_KIT" --require-ps4
source "$PS4_KIT/toolchain/env.sh"
BUILD="${TOTK_LAB_BUILD:-$HOME/totk-ps4-lab-build/rename-probe}"
mkdir -p "$BUILD"
python3 "$ROOT/tools/lab.py" provenance --kit "$PS4_KIT" --output "$BUILD/provenance.json"
ps4_cmake -S "$ROOT" -B "$BUILD" -G Ninja -DTOTK_LAB_PS4=ON \
    -DPS4_KIT="$PS4_KIT" -DPS4_KIT_NETFS=OFF -DTOTK_PC_SOURCE="$ROOT/refs/pc-recomp"
cmake --build "$BUILD" --target totk_lab_rename_probe_eboot --parallel "${TOTK_LAB_JOBS:-2}"
printf 'Rename probe only. No package or deployment performed. Build: %s\n' "$BUILD"
