#!/bin/sh
# Regenerate WW2's local verification inputs serially from the user's game.
set -eu
cd "$(dirname "$0")/../.."
export PYTHONDONTWRITEBYTECODE=1
for name in construction-hover building-hover building-roof-pulse world-fog; do
    python3 "checks/ww2/check-$name.py"
done
python3 checks/ww2/check-minimap-markers.py 1
