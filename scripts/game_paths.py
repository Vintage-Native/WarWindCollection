"""Find local installations for the per-title command-line checks and tools."""
import os
from pathlib import Path
import sys

PROJECT = Path(__file__).resolve().parents[1]


def installation(game):
    variable, executable = {
        "ww1": ("WW1_DATA", "WW.EXE"),
        "ww2": ("WARWIND2_DATA", "WARWIND2.EXE"),
    }[game]
    override = os.environ.get(variable)
    if override:
        return Path(override).expanduser().resolve()
    for folder in (PROJECT / "gamedata" / game, PROJECT / "gamedata",
                   PROJECT.parent / game / "gamedata"):
        if (folder / executable).is_file():
            return folder
    return PROJECT / "gamedata" / game


if __name__ == "__main__":
    if len(sys.argv) != 2 or sys.argv[1] not in ("ww1", "ww2"):
        sys.exit("usage: python3 scripts/game_paths.py ww1|ww2")
    print(installation(sys.argv[1]))
