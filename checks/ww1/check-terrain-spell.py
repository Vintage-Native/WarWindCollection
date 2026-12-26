#!/usr/bin/env python3
"""Generate terrain_spell.inc for level 22 state 61."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
# Change the terrain around the caster, then move it near existing terrain.
for state, mode in ((61, 25), (61, 26)):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                  spell_walk=mode), end="", flush=True)
