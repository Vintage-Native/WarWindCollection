#!/usr/bin/env python3
"""Regenerate mixed_tile_refs.inc for adjacent and blocked level 22 tile orders."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for case, key in enumerate("SORPRPRP", 1):
    print(preview(extra=key, mixed=case), end="", flush=True)

# Cases 9 through 13 belong to check-full-tiles.py.
for case, key in enumerate("SORPSORP", 14):
    print(preview(extra=key, mixed=case), end="", flush=True)
