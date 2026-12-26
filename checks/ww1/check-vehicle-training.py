#!/usr/bin/env python3
"""Generate vehicle_training.inc for order 11 with shared training and adjacent states."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for state in (25, 26, 27, 28, 18, 29, 48, 95):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state), end="", flush=True)
