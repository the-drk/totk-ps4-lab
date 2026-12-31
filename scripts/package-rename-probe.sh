#!/usr/bin/env bash
# Local asset-free package only. Never uploads, installs, or runs on a console.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
: "${TOTK_LAB_BUILD:=$HOME/totk-ps4-lab-build/rename-probe}"
: "${TOTK_LAB_PACKAGE:=$HOME/totk-ps4-lab-build/rename-probe-package-0001}"
test -f "$TOTK_LAB_BUILD/totk_lab_rename_probe_eboot/eboot.bin"
# Refuse reuse: a staging tree must never pick up unrelated files or old output.
mkdir "$TOTK_LAB_PACKAGE"
mkdir -p "$TOTK_LAB_PACKAGE/stage/sce_sys" "$TOTK_LAB_PACKAGE/out"
cp "$TOTK_LAB_BUILD/totk_lab_rename_probe_eboot/eboot.bin" "$TOTK_LAB_PACKAGE/stage/eboot.bin"
python3 "$ROOT/tools/diagnostic_icon.py" "$TOTK_LAB_PACKAGE/stage/sce_sys/icon0.png"
CONTENT_ID=IV0001-RPLB00002_00-PLATFORMLAB00002 SFO_STYLE=plain SFO_ATTRIBUTE=0x2 \
    bash "$PS4_KIT/scripts/make-pkg.sh" "$TOTK_LAB_PACKAGE/stage" RPLB00002 \
    "Recomp Rename Probe" 00.03 PLATFORMLAB00002 "$TOTK_LAB_PACKAGE/out"
printf 'Local rename probe package only; no console validation: %s\n' "$TOTK_LAB_PACKAGE/out"
