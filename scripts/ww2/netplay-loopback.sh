#!/bin/sh
# Two port instances play a LAN match over UDP on this machine and must end
# with the same synchronisation hash.
#
#   sh scripts/ww2/netplay-loopback.sh [MAP.LVL] [FRAMES] [--net-computers]
set -eu
cd "$(dirname "$0")/../.."

BIN=${BIN:-./build/WarWindII-SDL3}
DATA=$(python3 -I scripts/game_paths.py ww2)
MAP=${1:-MELEE.LVL}
FRAMES=${2:-300}
EXTRA=${3:-}
PORT=${PORT:-47731}
OUT=$(mktemp -d "${TMPDIR:-/tmp}/ww2-netplay.XXXXXX")

"$BIN" --data "$DATA" --net-host "$PORT" --map "$MAP" $EXTRA --net-name Host --net-frames "$FRAMES" \
    >"$OUT/host.out" 2>"$OUT/host.err" &
HOST_PID=$!
sleep 0.5
"$BIN" --data "$DATA" --net-join "127.0.0.1:$PORT" --net-name Guest --net-frames "$FRAMES" \
    >"$OUT/guest.out" 2>"$OUT/guest.err" || true
wait "$HOST_PID" || true

cat "$OUT/host.out" "$OUT/guest.out"
H=$(sed -n 's/.*hash=\([0-9a-f]*\).*/\1/p' "$OUT/host.out")
G=$(sed -n 's/.*hash=\([0-9a-f]*\).*/\1/p' "$OUT/guest.out")
if [ -n "$H" ] && [ "$H" = "$G" ]; then
    echo "netplay loopback: PASS ($MAP, $FRAMES frames, hash $H)"
    rm -rf "$OUT"
    exit 0
fi
echo "netplay loopback: FAIL (host '$H', guest '$G'); logs in $OUT"
cat "$OUT/host.err" "$OUT/guest.err"
exit 1
