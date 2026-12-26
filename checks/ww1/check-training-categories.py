#!/usr/bin/env python3
"""Generate training_categories.inc for level 22 state 25 event recovery."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for mode in range(37, 41):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=25,
                  spell_walk=mode), end="", flush=True)
