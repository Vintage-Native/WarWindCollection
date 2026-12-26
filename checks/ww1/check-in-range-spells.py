#!/usr/bin/env python3
"""Generate in_range_spells.inc for level 22 casts aimed at nearby units."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for state in (52, 53, 54, 55, 56, 57, 61, 62, 63, 64, 66, 68):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                  spell_walk=3), end="", flush=True)
# Aiming southwest also reaches the construction worker.
print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=52,
              spell_walk=21), end="", flush=True)
