#!/usr/bin/env bash
# Local asset-free package only. Never uploads, installs, or runs on a console.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
: "${TOTK_LAB_BUILD:=$HOME/totk-ps4-lab-build/adapters}"
: "${TOTK_LAB_PACKAGE:=$HOME/totk-ps4-lab-build/diagnostic-package-0001}"
test -f "$TOTK_LAB_BUILD/totk_lab_diagnostic_eboot/eboot.bin"
# Refuse reuse: a staging tree must never pick up unrelated files or old output.
mkdir "$TOTK_LAB_PACKAGE"
mkdir -p "$TOTK_LAB_PACKAGE/stage/sce_sys" "$TOTK_LAB_PACKAGE/out"
cp "$TOTK_LAB_BUILD/totk_lab_diagnostic_eboot/eboot.bin" "$TOTK_LAB_PACKAGE/stage/eboot.bin"
python3 "$ROOT/tools/diagnostic_icon.py" "$TOTK_LAB_PACKAGE/stage/sce_sys/icon0.png"
CONTENT_ID=IV0001-RPLB00001_00-PLATFORMLAB00001 SFO_STYLE=plain SFO_ATTRIBUTE=0x2 \
    bash "$PS4_KIT/scripts/make-pkg.sh" "$TOTK_LAB_PACKAGE/stage" RPLB00001 \
    "Recomp Platform Lab" 00.01 PLATFORMLAB00001 "$TOTK_LAB_PACKAGE/out"
sha256sum "$TOTK_LAB_PACKAGE/out/IV0001-RPLB00001_00-PLATFORMLAB00001.pkg" \
    > "$TOTK_LAB_PACKAGE/package.sha256"
printf 'Local diagnostic package only; no console validation: %s\n' "$TOTK_LAB_PACKAGE"
