#!/usr/bin/env bash
# Uses an already provisioned kit only. Never installs SDKs or creates packages.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
export PS4_KIT
python3 "$ROOT/tools/lab.py" doctor --kit "$PS4_KIT" --require-ps4
# Validates an existing checkout, or fetches only the pinned asset-free sources.
python3 "$ROOT/tools/lab.py" fetch pc-recomp
source "$PS4_KIT/toolchain/env.sh"
BUILD="${TOTK_LAB_BUILD:-$HOME/totk-ps4-lab-build/adapters}"
mkdir -p "$BUILD"
python3 "$ROOT/tools/lab.py" provenance --kit "$PS4_KIT" --output "$BUILD/provenance.json"
ps4_cmake -S "$ROOT" -B "$BUILD" -G Ninja -DTOTK_LAB_PS4=ON \
    -DTOTK_PC_SOURCE="$ROOT/refs/pc-recomp" -DPS4_KIT="$PS4_KIT" -DPS4_KIT_NETFS=OFF
cmake --build "$BUILD" --target ps4_adapter_compile --parallel "${TOTK_LAB_JOBS:-2}"
printf 'Compile-only adapter archive. No runtime link, package or deployment. Build: %s\n' "$BUILD"
if [[ "${TOTK_LAB_SCHED:-0}" == 1 ]]; then
    # Opt-in and separate: first compile of fibers and scheduling primitives against the kit.
    cmake --build "$BUILD" --target ps4_sched_compile fiber_contract_eboot sched_contract_eboot \
        --parallel "${TOTK_LAB_JOBS:-2}"
    python3 "$ROOT/tools/ps4_build_report.py" --build "$BUILD" --sched-only
    printf 'Scheduling EBOOTs built; NOT console-tested. See docs/PS4-BRINGUP-RUNBOOK.md before running.\n'
fi
if [[ "${TOTK_LAB_EBOOTS:-0}" == 1 ]]; then
    cmake --build "$BUILD" --target alloc_contract_eboot thread_contract_eboot \
        sync_contract_eboot event_contract_eboot platform_contract_eboot \
        vm_contract_eboot totk_lab_diagnostic_eboot lifecycle_contract_eboot guest_memory_contract_eboot \
        memory_tracking_contract_eboot rmutex_contract_eboot vector_atomic_contract_eboot \
        --parallel "${TOTK_LAB_JOBS:-2}"
    python3 "$ROOT/tools/ps4_build_report.py" --build "$BUILD"
    printf 'Synthetic contract EBOOTs only; not console-tested. No package or deployment.\n'
fi
