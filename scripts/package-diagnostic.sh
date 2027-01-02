#!/usr/bin/env bash
# Local asset-free package only. Never uploads, installs, or runs on a console.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${PS4_KIT:=$HOME/ps4-kit}"
: "${TOTK_LAB_BUILD:=$HOME/totk-ps4-lab-build/adapters}"
case "${1:-basic}" in
    basic) target=totk_lab_diagnostic; suffix=00001; title="Recomp Platform Lab" ;;
    native) target=totk_lab_native_diagnostic; suffix=00003; title="Recomp Native Lab" ;;
    media) target=totk_lab_media_diagnostic; suffix=00007; title="Recomp Media Lab" ;;
    *) echo "Expected basic, native or media" >&2; exit 2 ;;
esac
version=${TOTK_LAB_VERSION:-00.02}
[[ "$version" =~ ^[0-9]{2}\.[0-9]{2}$ ]] || { echo "Expected NN.NN version" >&2; exit 2; }
: "${TOTK_LAB_PACKAGE:=$HOME/totk-ps4-lab-build/diagnostic-package-$suffix}"
eboot="$TOTK_LAB_BUILD/${target}_eboot/eboot.bin"
test -f "$eboot"
# Refuse reuse: a staging tree must never pick up unrelated files or old output.
mkdir "$TOTK_LAB_PACKAGE"
mkdir -p "$TOTK_LAB_PACKAGE/stage/sce_sys" "$TOTK_LAB_PACKAGE/out"
cp "$eboot" "$TOTK_LAB_PACKAGE/stage/eboot.bin"
python3 "$ROOT/tools/diagnostic_icon.py" "$TOTK_LAB_PACKAGE/stage/sce_sys/icon0.png"
content="IV0001-RPLB${suffix}_00-PLATFORMLAB${suffix}"
CONTENT_ID="$content" SFO_STYLE=plain SFO_ATTRIBUTE=0x2 \
    bash "$PS4_KIT/scripts/make-pkg.sh" "$TOTK_LAB_PACKAGE/stage" "RPLB$suffix" \
    "$title" "$version" "PLATFORMLAB$suffix" "$TOTK_LAB_PACKAGE/out"
sha256sum "$TOTK_LAB_PACKAGE/out/$content.pkg" \
    > "$TOTK_LAB_PACKAGE/package.sha256"
printf 'Local diagnostic package only; no console validation: %s\n' "$TOTK_LAB_PACKAGE"
