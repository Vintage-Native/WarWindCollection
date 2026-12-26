#!/bin/sh
# Builds libsmacker 1.2.0 (LGPL-2.1, Greg Kennedy) as a separate shared library for the SDL front end's
# .SMK cinematic playback (docs/ww2/README.md). It is not vendored into the repository or into Core:
# the source is downloaded (or taken from SRC_DIR) into build/libsmacker/src, and the output is
#   build/libsmacker/lib/libsmacker.dylib (.so on Linux) and build/libsmacker/include/smacker.h.
# scripts/build-sdl3.sh links it when present and copies it next to the binary, so it stays replaceable.
#
# Usage: sh scripts/ww2/build-libsmacker.sh [SRC_DIR]
#   SRC_DIR: an extracted libsmacker-1.2.0 directory (holding smacker.c, smacker.h, smk_malloc.h).
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${SMACKER_DIR:-$ROOT/build/libsmacker}
URL="https://sourceforge.net/projects/libsmacker/files/libsmacker-1.2/libsmacker-1.2.0r43.tar.gz/download"
SHA256="e259b0ea31d205f490d840c5612ab8fb9c8f6f738cbafd0cbb8ddb2e89ad42ab"

if [ $# -ge 1 ]; then
    SRC=$1
else
    mkdir -p "$OUT/src"
    TARBALL="$OUT/src/libsmacker-1.2.0r43.tar.gz"
    if [ ! -f "$TARBALL" ]; then
        curl -sSL -m 120 -o "$TARBALL" "$URL"
    fi
    GOT=$(shasum -a 256 "$TARBALL" | cut -d' ' -f1)
    if [ "$GOT" != "$SHA256" ]; then
        echo "libsmacker tarball checksum mismatch: $GOT" >&2
        rm -f "$TARBALL"
        exit 1
    fi
    tar xzf "$TARBALL" -C "$OUT/src"
    SRC="$OUT/src/libsmacker-1.2.0"
fi

for f in smacker.c smacker.h smk_malloc.h COPYING; do
    [ -f "$SRC/$f" ] || { echo "missing $SRC/$f" >&2; exit 1; }
done

mkdir -p "$OUT/lib" "$OUT/include"
cp "$SRC/smacker.h" "$OUT/include/smacker.h"
cp "$SRC/COPYING" "$OUT/COPYING"
if [ "$(uname -s)" = "Darwin" ]; then
    cc -O2 -dynamiclib -fPIC -o "$OUT/lib/libsmacker.dylib" \
        -install_name @rpath/libsmacker.dylib "$SRC/smacker.c"
    echo "built $OUT/lib/libsmacker.dylib"
else
    cc -O2 -shared -fPIC -o "$OUT/lib/libsmacker.so" -Wl,-soname,libsmacker.so "$SRC/smacker.c"
    echo "built $OUT/lib/libsmacker.so"
fi
