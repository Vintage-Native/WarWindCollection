#!/usr/bin/env python3
"""Compare the collection with the standalone ports, outside the source tree."""
import argparse
import filecmp
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from game_paths import installation


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def same(a, b):
    require(a.is_file() and a.stat().st_size > 0 and b.is_file()
            and filecmp.cmp(a, b, shallow=False), f"Missing or different output: {a} and {b}")


def verify(args, work):
    root = args.build.resolve()
    standalone1 = root / "WarWind-SDL3"
    standalone2 = root / "WarWindII-SDL3"
    program = args.app or root / ("WarWind.app" if sys.platform == "darwin" else "WarWind")
    relocated = program.is_dir()
    if relocated:
        if sys.platform == "darwin":
            subprocess.run(["codesign", "--verify", "--deep", "--strict", program], check=True)
        # A misplaced library or resource must not be rescued by a nearby source tree.
        bundle = work / "Relocated Collection.app"
        shutil.copytree(program, bundle, symlinks=True)
        contents = bundle / "Contents"
        executable = plistlib.loads((contents / "Info.plist").read_bytes())["CFBundleExecutable"]
        program = contents / "MacOS" / executable
        executables = [p for p in program.parent.iterdir() if p.is_file() and os.access(p, os.X_OK)]
        require(executable == "WarWind" and executables == [program],
                "Expected one collection executable")
        same(contents / "Resources/MidiRender.java", ROOT / "source/ww1/sdl3/MidiRender.java")
        same(contents / "Resources/fonts/Exo2[wght].ttf", ROOT / "assets/fonts/Exo2[wght].ttf")
        for catalog in (ROOT / "assets/ww2/lang").glob("*.po"):
            same(contents / "Resources/lang" / catalog.name, catalog)
    program = program.resolve(strict=True)
    ww1, ww2 = installation("ww1"), installation("ww2")
    references = Path(os.getenv("WW2_CHECKS") or ROOT / "checks/ww2").resolve()
    home = work / "home"
    home.mkdir()
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy",
               HOME=str(home), CFFIXED_USER_HOME=str(home), XDG_CONFIG_HOME=str(home),
               XDG_DATA_HOME=str(home), WW2_CHECKS=str(references),
               WW1_DATA=str(ww1), WARWIND2_DATA=str(ww2))

    def run(*command, cwd=work, settings=env, expected=0):
        result = subprocess.run(command, cwd=cwd, env=settings, capture_output=True,
                                text=True, timeout=120)
        require(result.returncode == expected,
                f"{command} exited {result.returncode}, expected {expected}\n"
                f"{result.stdout[-1500:]}\n{result.stderr[-1500:]}")
        return result.stdout

    first = [program, "--game", "ww1"]
    second = [program, "--game", "ww2"]
    frames = ["--smoke-frames", "32"]
    require("--game ww2" in run(program, "--help"), "Missing launcher help")
    for bad in (["--game"], ["--game", "unknown"], ["--game", "ww1", "--enhanced"],
                ["--game", "ww2", "--game", "ww1"], ["--game", "ww1", "--data"],
                ["--game", "ww2", "--data", ""], ["--verify-launcher", "out", "4"]):
        run(program, *bad, expected=64)
    run(*first, "--data", ww2, "--screenshot", "wrong.bmp", expected=1)
    run(*second, "--data", ww1, *frames, expected=1)
    require(not (work / "wrong.bmp").exists(), "WW1 rendered with a WW2 folder")
    empty = dict(env, WW1_DATA=str(work / "missing"), WARWIND2_DATA=str(work / "missing"))
    run(program, "--verify-launcher", "empty", settings=empty)
    same(work / "empty/3.png", work / "empty/missing.png")
    print("PASS invalid options, mismatched installations and missing-folder UI", flush=True)

    run(standalone1, "--screenshot", "expected.bmp")
    run(*first, "--data", ww1, "--screenshot", "cli.bmp", settings=empty)
    run(program, "--verify-launcher", "picker1", "1")
    same(work / "expected.bmp", work / "cli.bmp")
    same(work / "expected.bmp", work / "picker1/ww1.bmp")
    print("PASS WW1 menu pixels through direct startup and the picker", flush=True)

    for key, flags in (("2", []), ("3", ["--enhanced"])):
        expected = run(standalone2, *flags, *frames)
        direct = run(*second, *flags, "--data", ww2, *frames, settings=empty)
        picker = run(program, "--verify-launcher", "picker" + key, key)
        require("frames=32" in expected and direct == expected and picker.endswith(expected),
                f"WW2 startup differs for choice {key}")
    run(*second, "--enhanced", "--lang=zh_CN", *frames)
    print("PASS WW2 Classic and Enhanced startup, including both picker choices", flush=True)

    paired = work / "paired/gamedata"
    paired.mkdir(parents=True)
    for name, data in (("ww1", ww1), ("ww2", ww2)):
        (paired / name).symlink_to(data, target_is_directory=True)
    auto = {k: v for k, v in env.items() if k not in ("WW1_DATA", "WARWIND2_DATA")}
    run(program, "--verify-launcher", "found", cwd=paired.parent, settings=auto)
    for name in ("1.png", "2.png", "3.png"):
        same(work / "picker1" / name, paired.parent / "found" / name)
        require(not filecmp.cmp(work / "empty" / name, work / "picker1" / name, shallow=False),
                f"Missing installation was not distinguished for {name}")
    run(*first, "--screenshot", "auto.bmp", cwd=paired.parent, settings=auto)
    same(work / "expected.bmp", paired.parent / "auto.bmp")
    run(*second, *frames, cwd=paired.parent, settings=auto)
    print("PASS automatic discovery of gamedata/ww1 and gamedata/ww2", flush=True)

    # A relocated executable should find the other title when launched
    # from either of two adjacent installation folders.
    siblings = work / "adjacent installations"
    for name, data in (("ww1", ww1), ("ww2", ww2)):
        folder = siblings / name
        folder.mkdir(parents=True)
        (folder / "gamedata").symlink_to(data, target_is_directory=True)
    run(*second, *frames, cwd=siblings / "ww1", settings=auto)
    run(*first, "--screenshot", "sibling.bmp", cwd=siblings / "ww2", settings=auto)
    same(work / "expected.bmp", siblings / "ww2/sibling.bmp")
    print("PASS discovery from either adjacent installation folder", flush=True)

    # These settings are confined to the test home, even when invoking an
    # existing macOS app. Only the relocated bundle lacks nearby games.
    if relocated and sys.platform == "darwin":
        prefs = home / "Library/Application Support/Strategic Simulations/War Wind Collection"
        require(prefs.is_dir(), "Picker preferences escaped the temporary home")
        (prefs / "ww1-path").write_text(str(ww1) + "\n")
        (prefs / "ww2-path").write_text(str(ww2) + "\n")
        run(program, "--verify-launcher", "remembered", "1", settings=auto)
        same(work / "expected.bmp", work / "remembered/ww1.bmp")
        run(program, "--verify-launcher", "remembered", "3", settings=auto)
        for key in ("1.png", "2.png", "3.png"):
            same(work / "remembered" / key, work / "picker1" / key)
        run(program, "--verify-launcher", "overridden", settings=empty)
        same(work / "empty/3.png", work / "overridden/3.png")
        for title, path in (("ww1", ww1), ("ww2", ww2)):
            require((prefs / (title + "-path")).read_text() == str(path) + "\n",
                    "The environment override modified a saved installation")

    for key, hidden, selected in (("1", "WARWIND2_DATA", "first"), ("2", "WW1_DATA", "second")):
        one = dict(env)
        one[hidden] = empty[hidden]
        run(program, "--verify-launcher", selected, key, settings=one)
        for name in ("1.png", "2.png", "3.png"):
            installed = (name == "1.png") == (key == "1")
            same(work / selected / name, work / ("picker1" if installed else "empty") / name)
    print("PASS independent folders and single-title startup", flush=True)

    native, combined = work / "native", work / "combined"
    for folder in (native, combined):
        (folder / "build").mkdir(parents=True)
    run(*second, "--verify-diff", settings=dict(env, WW2_CHECKS=str(work / "absent")), expected=1)
    log = run(standalone2, "--verify-diff", cwd=native)
    require("Enhanced launch/menu" in log and log == run(*second, "--verify-diff", cwd=combined),
            "WW2 verifier reports differ")
    captures = {p.name for p in (native / "build").glob("*.bmp")}
    require({"classic-menu.bmp", "enhanced-menu.bmp", "enhanced-widescreen.bmp"} <= captures
            and captures == {p.name for p in (combined / "build").glob("*.bmp")},
            "Missing or different set of WW2 screen captures")
    for name in sorted(captures):
        same(native / "build" / name, combined / "build" / name)
    print(f"PASS WW2 verifier and all {len(captures)} screen captures", flush=True)

    baseline = args.reference_ww2.resolve(strict=True) if args.reference_ww2 else standalone2
    for level in range(1, 49):
        flags = ["--oracle-dump", "--level", str(level), "--frames", "120", "--data", ww2]
        original = run(baseline, *flags)
        require(f"LEVEL {level} FRAMES 120 " in original and original == run(*second, *flags),
                f"WW2 simulation report differs at level {level}")
    print(f"PASS WW2 reports for levels 1–48 at frame 120 against {baseline}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build", help="staged CLI directory")
    parser.add_argument("--app", type=Path, help="combined executable or macOS app bundle")
    parser.add_argument("--reference-ww2", type=Path, help="earlier WW2 executable for level reports")
    with tempfile.TemporaryDirectory(prefix="warwind-check-") as path:
        verify(parser.parse_args(), Path(path))
