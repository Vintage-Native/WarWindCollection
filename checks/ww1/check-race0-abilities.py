#!/usr/bin/env python3
"""Generate race0_abilities.inc for the level 22 state 51 response."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
# Individual research bits, insufficient mana and learned abilities.
for mode in range(50, 55):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=51,
                  spell_walk=mode), end="", flush=True)
