#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
: "${OPENORBIS:=/opt/pacbrew/ps4/openorbis}"
: "${PS4_SYSROOT:=$HOME/ps4kit-build/sysroot}"
export PS4_KIT OPENORBIS PS4_SYSROOT
python3 "$ROOT/tools/lab.py" doctor --kit "$PS4_KIT" --require-ps4
python3 "$ROOT/tools/lab.py" fetch pc-recomp
BUILD="${TOTK_LAB_BUILD:-$HOME/totk-ps4-lab-build/rename-probe}"
mkdir -p "$BUILD"
python3 "$ROOT/tools/lab.py" provenance --kit "$PS4_KIT" --output "$BUILD/provenance.json"
env -u CFLAGS -u CXXFLAGS -u CPPFLAGS -u LDFLAGS -u LIBS \
    cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$PS4_KIT/toolchain/ps4-kit-toolchain.cmake" -DTOTK_LAB_PS4=ON \
    -DPS4_KIT="$PS4_KIT" -DPS4_KIT_NETFS=OFF -DTOTK_PC_SOURCE="$ROOT/refs/pc-recomp"
cmake --build "$BUILD" --target totk_lab_rename_probe_eboot --parallel "${TOTK_LAB_JOBS:-2}"
python3 "$ROOT/tools/ps4_build_report.py" --build "$BUILD" --targets totk_lab_rename_probe
printf 'Rename probe only. No package or deployment performed. Build: %s\n' "$BUILD"
