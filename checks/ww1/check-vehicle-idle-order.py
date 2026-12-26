#!/usr/bin/env python3
"""Generate vehicle_idle_order_refs.inc for the order 11 route retry."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for state in (0, 4, 6):
    print(preview((156, 348, 77, (88, 144)), arrival=63, order_state=state), end="", flush=True)
