#!/usr/bin/env python3
"""Generate walking_spells.inc from two variants of level 22 order 11."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for mode, states in ((1, (53, 54, 51, 60)), (2, (50, 51, 52, 58, 59, 65, 69, 67))):
    for state in states:
        print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                      spell_walk=mode), end="", flush=True)
