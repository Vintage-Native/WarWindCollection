#!/usr/bin/env python3
"""Confirm the source checks fail on small, deliberately broken title trees."""
from pathlib import Path
import runpy
import tempfile

ROOT = Path(__file__).resolve().parents[1]
verify = runpy.run_path(str(ROOT / "scripts/check-boundaries.py"))["verify"]


def test(title, source):
    tree = source / title
    (tree / "core").mkdir(parents=True)
    (tree / "sdl3").mkdir()
    (source / "shared").mkdir()
    shared = source / "shared/installations.hpp"
    shared.touch()
    cmake = tree / "CMakeLists.txt"
    cmake.write_bytes((ROOT / "source" / title / cmake.name).read_bytes())
    core = tree / "core/level.cpp"
    main = tree / "sdl3/main.cpp"
    core.touch()
    main.touch()
    try:
        list(verify(title, source))
    except SystemExit as exc:
        if "sdl3/run.cpp" not in str(exc):
            raise
    else:
        raise RuntimeError("Missing entry point was accepted")
    (tree / "sdl3/run.cpp").touch()
    if list(verify(title, source)):
        raise RuntimeError("Clean source fixture failed")
    other = "ww1" if title == "ww2" else "ww2"
    cases = [
        (core, "#include <SDL3/SDL.h>", "platform header"),
        (core, '#include "../sdl3/run.hpp"', "platform header"),
        (shared, "#include <AppKit/AppKit.h>", "platform header"),
        (core, f'#include "../../{other}/core/level.hpp"', "cross-title"),
        (main, '#include "sdl3/enhanced/test.hpp"', "Enhanced header"),
        (cmake, f"target_link_libraries({title}_core PRIVATE SDL3::SDL3)", "links SDL"),
        (cmake, f"target_link_libraries({title}_frontend PRIVATE {other}_core)", "cross-title"),
    ]
    if title == "ww2":
        cases.append((main, "g_canvas_observer = ptr;", "unexpected use"))
    for path, edit, message in cases:
        original = path.read_text()
        path.write_text(original + "\n" + edit + "\n")
        errors = list(verify(title, source))
        if not any(message in error for error in errors):
            raise RuntimeError(f"Undetected edit to {path}: {edit}")
        path.write_text(original)
    print(f"PASS {title} clean fixture, missing source and {len(cases)} invalid edits")


if __name__ == "__main__":
    for name in ("ww1", "ww2"):
        with tempfile.TemporaryDirectory() as temp:
            test(name, Path(temp))
