#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
export PS4_KIT
build="${TOTK_LAB_BUILD:-$HOME/totk-ps4-lab-build/vulkan-probe}"

python3 "$root/tools/lab.py" doctor --kit "$PS4_KIT" --require-ps4
source "$PS4_KIT/toolchain/env.sh"
python3 "$root/tools/lab.py" provenance --kit "$PS4_KIT" --output "$build/provenance.json"
ps4_cmake -S "$root" -B "$build" -G Ninja -DTOTK_LAB_PS4=ON \
    -DPS4_KIT="$PS4_KIT" -DPS4_KIT_NETFS=OFF -DTOTK_LAB_PS4_VULKAN=ON "$@"
cmake --build "$build" --target vulkan_draw_probe_eboot vulkan_present_probe_eboot \
    --parallel "${TOTK_LAB_JOBS:-2}"
printf 'Vulkan probe build directory: %s\n' "$build"
