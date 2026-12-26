#!/bin/sh
# Default to both standalone engines and one combined application.
# Each single-title mode accepts an optional executable output path.
set -eu
cd "$(dirname "$0")/.."
case "${1:-}" in
    --ww1) mode=ww1; shift ;;
    --ww2) mode=ww2; shift ;;
    "") mode=paired ;;
    -*) echo "usage: sh scripts/build-sdl3.sh [--ww1|--ww2 [OUTPUT]]" >&2; exit 2 ;;
    *) mode=ww1 ;; # original WW1 command with an output path
esac
[ "$#" -le 1 ] || { echo "Too many output paths" >&2; exit 2; }
cache=${BUILD_DIR:-build/$mode}
out=${1:-}
first=ON
second=ON
if [ "$mode" = ww1 ]; then second=OFF; fi
if [ "$mode" = ww2 ]; then first=OFF; fi
if [ "$first" = ON ]; then python3 -I scripts/check-boundaries.py ww1; fi
if [ "$second" = ON ]; then
    python3 -I scripts/check-boundaries.py ww2
    python3 -I scripts/ww2/i18n.py extract --check
fi

cmake -S . -B "$cache" -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DWW1_CORE_ONLY=OFF -DWW2_CORE_ONLY=OFF -DWARWIND_BUILD_LAUNCHER=ON \
    -DWARWIND_BUILD_WW1="$first" -DWARWIND_BUILD_WW2="$second"
cmake --build "$cache" --config Release --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-1}"
bin="$cache/bin"
if [ -d "$bin/Release" ]; then bin="$bin/Release"; fi

stage() {
    # Replacing the inode avoids stale ad-hoc signatures on macOS.
    mkdir -p "$(dirname "$2")"
    cp "$1" "$2.new.$$"
    mv -f "$2.new.$$" "$2"
}
package() {
    if [ "$(uname -s)" = Darwin ]; then
        python3 -I scripts/package-macos.py "$1" "$2"
    fi
}

if [ "$first" = ON ]; then
    ww1=${out:-build/WarWind-SDL3}
    stage "$bin/WarWind-SDL3" "$ww1"
    stage source/ww1/sdl3/MidiRender.java "$(dirname "$ww1")/MidiRender.java"
    if [ "$mode" = ww1 ]; then package "$ww1" WarWind-SDL3; fi
fi
if [ "$second" = ON ]; then
    ww2=${out:-build/WarWindII-SDL3}
    dest=$(dirname "$ww2")
    stage "$bin/WarWindII-SDL3" "$ww2"
    for file in assets/fonts/*; do stage "$file" "$dest/fonts/$(basename "$file")"; done
    # This also stages any locally generated, ignored game-text catalogs.
    for file in assets/ww2/lang/*.po assets/ww2/lang/*.pot; do
        if [ -f "$file" ]; then stage "$file" "$dest/lang/$(basename "$file")"; fi
    done
    for lib in libsmacker.dylib libsmacker.so; do
        if [ -f "$bin/$lib" ]; then stage "$bin/$lib" "$dest/$lib"; fi
    done
    if [ "$mode" = ww2 ]; then
        package "$ww2" WarWindII-SDL3
        package "$ww2" WarWindII-Enhanced
    fi
fi
if [ "$mode" = paired ]; then
    stage "$bin/WarWind" build/WarWind
    package build/WarWind WarWind
    echo "Built build/WarWind, build/WarWind-SDL3 and build/WarWindII-SDL3"
fi
