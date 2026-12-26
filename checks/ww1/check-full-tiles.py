#!/usr/bin/env python3
"""Regenerate full_tile_refs.inc for level 22 allocation failure and seated workers."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for case, key in enumerate("SORPS", 9):
    print(preview(extra=key, mixed=case), end="", flush=True)

for case, key in enumerate("SORP", 22):
    print(preview(extra=key, mixed=case), end="", flush=True)
