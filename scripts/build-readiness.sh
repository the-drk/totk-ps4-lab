#!/usr/bin/env bash
# Reviewed existing tools only. No SDK installation, package creation or deployment.
# Deliberately do not source external env.sh: it can modify host compatibility links.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
: "${OPENORBIS:=/opt/pacbrew/ps4/openorbis}"
: "${PS4_SYSROOT:=$HOME/ps4kit-build/sysroot}"
: "${TOTK_LAB_MANIFEST:?Set TOTK_LAB_MANIFEST to an explicitly captured and reviewed toolchain manifest}"
: "${TOTK_LAB_BUILD:=$HOME/totk-ps4-lab-build/readiness}"
export PS4_KIT OPENORBIS PS4_SYSROOT
verify() {
    python3 "$ROOT/tools/toolchain_manifest.py" verify --kit "$PS4_KIT" \
        --sdk "$OPENORBIS" --sysroot "$PS4_SYSROOT" --manifest "$TOTK_LAB_MANIFEST"
}
verify
python3 "$ROOT/tools/lab.py" doctor --kit "$PS4_KIT" --require-ps4
python3 "$ROOT/tools/lab.py" fetch pc-recomp
env -u CFLAGS -u CXXFLAGS -u CPPFLAGS -u LDFLAGS -u LIBS \
    cmake -S "$ROOT" -B "$TOTK_LAB_BUILD" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$PS4_KIT/toolchain/ps4-kit-toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DTOTK_LAB_PS4=ON -DPS4_KIT="$PS4_KIT" -DPS4_KIT_NETFS=OFF \
    -DTOTK_PC_SOURCE="$ROOT/refs/pc-recomp"
cmake --build "$TOTK_LAB_BUILD" --target totk_lab_probe_eboot \
    totk_lab_soak_probe_eboot totk_lab_diagnostic_eboot ps4_adapter_compile --parallel "${TOTK_LAB_JOBS:-2}"
targets=(totk_lab_probe totk_lab_soak_probe totk_lab_diagnostic)
if [[ "${TOTK_LAB_NATIVE_CANDIDATES:-0}" == 1 ]]; then
    cmake --build "$TOTK_LAB_BUILD" --target totk_lab_native_diagnostic_eboot --parallel "${TOTK_LAB_JOBS:-2}"
    targets+=(totk_lab_native_diagnostic)
fi
if [[ "${TOTK_LAB_MEDIA_DEVICE:-0}" == 1 ]]; then
    cmake --build "$TOTK_LAB_BUILD" --target totk_lab_media_diagnostic_eboot --parallel "${TOTK_LAB_JOBS:-2}"
    targets+=(totk_lab_media_diagnostic)
fi
verify
python3 "$ROOT/tools/lab.py" provenance --kit "$PS4_KIT" --output "$TOTK_LAB_BUILD/provenance.json"
cp "$TOTK_LAB_MANIFEST" "$TOTK_LAB_BUILD/toolchain-manifest.json"
python3 "$ROOT/tools/ps4_build_report.py" --build "$TOTK_LAB_BUILD" \
    --targets "${targets[@]}"
python3 "$ROOT/tools/check_readiness_build.py" --build "$TOTK_LAB_BUILD" --targets "${targets[@]}"
m2_args=(--build "$TOTK_LAB_BUILD")
if [[ -n "${TOTK_LAB_IMPORT_BASELINE:-}" ]]; then
    m2_args+=(--baseline "$TOTK_LAB_IMPORT_BASELINE")
fi
python3 "$ROOT/tools/check_m2_build.py" "${m2_args[@]}"
printf 'Asset-free EBOOTs only. No package or console validation: %s\n' "$TOTK_LAB_BUILD"
