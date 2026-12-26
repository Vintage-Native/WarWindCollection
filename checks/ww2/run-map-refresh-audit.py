"""Run the renderer audit against the normal CMake targets. Exit 1 means findings."""
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[2]
build = root / os.environ.get("BUILD_DIR", "build/paired")
subprocess.run(["cmake", "-S", root, "-B", build, "-DCMAKE_BUILD_TYPE=Release"], check=True)
subprocess.run(["cmake", "--build", build, "--config", "Release", "--target", "ww2-map-refresh-audit",
                "--parallel", os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "1")], check=True)
exe = build / "bin/ww2-map-refresh-audit"
if not exe.is_file():
    exe = build / "bin/Release/ww2-map-refresh-audit"
env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
raise SystemExit(subprocess.run([exe], cwd=root, env=env).returncode)
