#!/usr/bin/env python3
"""Generate race3_abilities.inc for the level 22 state 51 response."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
# Self heal, self effect, two friendly targets, both abilities, low mana and equal deficits.
# Also grant research with no existing abilities at and below the heal cost.
for mode in (*range(27, 34), 66, 67, 68):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=51,
                  spell_walk=mode), end="", flush=True)
