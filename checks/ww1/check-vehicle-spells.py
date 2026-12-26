#!/usr/bin/env python3
"""Generate vehicle_spells.inc for the level 22 spell dispatch paths."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for state in range(50, 70):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state), end="", flush=True)
