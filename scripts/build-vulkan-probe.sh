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
graphics_manifest() {
    python3 "$root/tools/toolchain_manifest.py" "$1" --kit "$PS4_KIT" --sdk "$OPENORBIS" \
        --sysroot "$PS4_SYSROOT" --graphics "$build/graphics-inputs.txt" \
        --manifest "$TOTK_LAB_GRAPHICS_MANIFEST"
}
if [[ -n "${TOTK_LAB_GRAPHICS_MANIFEST:-}" ]]; then
    if [[ -e "$TOTK_LAB_GRAPHICS_MANIFEST" ]]; then graphics_manifest verify
    else graphics_manifest capture
    fi
fi
cmake --build "$build" --target vulkan_draw_probe_eboot vulkan_present_probe_eboot \
    --parallel "${TOTK_LAB_JOBS:-2}"
if [[ -n "${TOTK_LAB_GRAPHICS_MANIFEST:-}" ]]; then graphics_manifest verify; fi
python3 "$root/tools/ps4_build_report.py" --build "$build" --targets vulkan_draw_probe vulkan_present_probe
m2_args=(--build "$build" --graphics)
if [[ -n "${TOTK_LAB_IMPORT_BASELINE:-}" ]]; then
    m2_args+=(--baseline "$TOTK_LAB_IMPORT_BASELINE")
fi
python3 "$root/tools/check_m2_build.py" "${m2_args[@]}"
printf 'Vulkan probe build directory: %s\n' "$build"
