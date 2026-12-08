#!/usr/bin/env bash
# The renderer's CPU cost of a capture spec on QRhi's null backend (no GPU
# work: gather, culling, recording; docs/tasks/renderer/55-world-cells.md,
# "Measuring"), with a frame log and fixed settings, so runs compare.
#
# Usage: scripts/null-measure.sh <spec.json> <out-dir> [extra TSRE args...]
# Environment: TSRE_BINARY (default build/TSRE5vc), GAME_ROOT
# (default ~/ORTS/OR_PSK_NEW), ROUTE (default PRUDNIK).
#
# Writes <out-dir>/frames.csv (TSRE_FRAME_LOG), <out-dir>/log.txt (the run's
# log.txt, which each start rewrites), <out-dir>/settings.txt (the --set values) and <out-dir>/summary.txt
# (scripts/frame-log-stats.py).
set -euo pipefail

if [[ $# -lt 2 ]]; then
    echo "usage: $0 <spec.json> <out-dir> [extra TSRE args...]" >&2
    exit 2
fi

repo="$(cd "$(dirname "$0")/.." && pwd)"
spec="$(realpath "$1")"
out="$2"
shift 2
mkdir -p "$out"
out="$(realpath "$out")"
binary="${TSRE_BINARY:-$repo/build/TSRE5vc}"
game_root="${GAME_ROOT:-$HOME/ORTS/OR_PSK_NEW}"
route="${ROUTE:-PRUDNIK}"

# The rendering a heavy profile asks of the CPU: shadows, the environment
# cube at two faces a frame, the shaded water with its reflection, lamps;
# procedural track as the default (no superelevation).
settings=(
    core.system.soundEnabled=false
    core.rendering.tileRadius=2
    core.rendering.objectLodDistance=3000
    core.rendering.shadows.enabled=true
    core.rendering.environmentMap.enabled=true
    core.rendering.environmentMap.faceSize=256
    core.rendering.environmentMap.facesPerFrame=2
    core.rendering.environmentMap.objectDistance=300
    core.rendering.water.shaded=true
    core.rendering.water.reflection=true
    core.rendering.localLights.enabled=true
    core.track.proceduralMode=Enabled
    core.system.fpsLimit=0
)
set_args=()
for s in "${settings[@]}"; do set_args+=(--set "$s"); done
printf '%s\n' "${settings[@]}" "$@" > "$out/settings.txt"

cd "$repo"
unset WAYLAND_DISPLAY
TSRE_RHI_API=null QT_QPA_PLATFORM=offscreen TSRE_SOUND_DEVICE=none \
TSRE_FRAME_LOG="$out/frames.csv" \
    "$binary" --test --test-suite renderer-capture --test-cases "$spec" \
    --game-root "$game_root" --route "$route" "${set_args[@]}" "$@" \
    > "$out/stdout.txt" 2>&1 || echo "exit $?" >> "$out/stdout.txt"
cp log.txt "$out/log.txt" 2>/dev/null || true
python3 -I "$repo/scripts/frame-log-stats.py" "$out/frames.csv" "$out/log.txt" > "$out/summary.txt" || true
cat "$out/summary.txt"
