"""Compile a temporary differential driver with the current portable core."""
from functools import lru_cache
from pathlib import Path
import subprocess
import os


root = Path(__file__).resolve().parents[2]
source = root / "source/ww1"
build = root / "build/ww1-check-drivers"


@lru_cache(maxsize=1)
def core_library():
    # A probe can launch dozens of drivers. Ask CMake for an incremental
    # build once per invocation of the probe, using the real dependency list.
    subprocess.run(["cmake", "-S", source, "-B", build, "-DWW1_CORE_ONLY=ON",
                    "-DCMAKE_BUILD_TYPE=Release"], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["cmake", "--build", build, "--target", "ww1_core", "--parallel", os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "1")],
                   check=True, stdout=subprocess.DEVNULL)
    cache = {}
    for line in (build / "CMakeCache.txt").read_text().splitlines():
        key, _, value = line.partition("=")
        cache[key.partition(":")[0]] = value
    compiler = [cache["CMAKE_CXX_COMPILER"]]
    if cache.get("CMAKE_OSX_SYSROOT"):
        compiler.extend(["-isysroot", cache["CMAKE_OSX_SYSROOT"]])
    if cache.get("CMAKE_OSX_DEPLOYMENT_TARGET"):
        compiler.append("-mmacosx-version-min=" + cache["CMAKE_OSX_DEPLOYMENT_TARGET"])
    return compiler, build / "libww1_core.a"


def build_driver(work, main, **overrides):
    """Link changed translation units before the archive for mutation tests."""
    compiler, archive = core_library()
    driver = work / "driver.cpp"
    driver.write_text(main)
    inputs = [driver]
    for name, text in overrides.items():
        original = source / "core" / (name + ".cpp")
        if text == original.read_text():
            continue
        path = work / original.name
        path.write_text(text)
        inputs.append(path)
    output = work / "driver"
    subprocess.run([*compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-I", source, "-I", source / "core", *inputs, archive, "-o", output], check=True)
    return output
