#!/usr/bin/env python3
"""Generate race12_abilities.inc for the level 22 state 51 response."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
# Race 1 and 2 unit targets at and below the spell costs.
for mode in range(55, 66):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=51,
                  spell_walk=mode), end="", flush=True)
