#!/usr/bin/env python3
"""Generate spell_success.inc for successful level 22 casts at 100 mana."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
# Start with target zero. Then target Thing 84 with the same and different owners.
for state, mode in ((63, 22), (64, 22), (64, 23), (64, 24)):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                  spell_walk=mode), end="", flush=True)
