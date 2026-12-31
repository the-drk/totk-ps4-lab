#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
: "${OPENORBIS:=/opt/pacbrew/ps4/openorbis}"
: "${PS4_SYSROOT:=$HOME/ps4kit-build/sysroot}"
export PS4_KIT OPENORBIS PS4_SYSROOT
build="${TOTK_LAB_BUILD:-$HOME/totk-ps4-lab-build/vulkan-probe}"

python3 "$root/tools/lab.py" doctor --kit "$PS4_KIT" --require-ps4
python3 "$root/tools/lab.py" provenance --kit "$PS4_KIT" --output "$build/provenance.json"
env -u CFLAGS -u CXXFLAGS -u CPPFLAGS -u LDFLAGS -u LIBS \
    cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$PS4_KIT/toolchain/ps4-kit-toolchain.cmake" -DTOTK_LAB_PS4=ON \
    -DPS4_KIT="$PS4_KIT" -DPS4_KIT_NETFS=OFF -DTOTK_LAB_PS4_VULKAN=ON "$@"
cmake --build "$build" --target vulkan_draw_probe_eboot vulkan_present_probe_eboot \
    --parallel "${TOTK_LAB_JOBS:-2}"
python3 "$root/tools/ps4_build_report.py" --build "$build" --targets vulkan_draw_probe vulkan_present_probe
printf 'Vulkan probe build directory: %s\n' "$build"
