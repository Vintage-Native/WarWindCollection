#!/usr/bin/env python3
"""Generate vehicle_building_refs.inc for vehicle routes into a foundation."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for case in range(1, 11):
    print(preview((156, 348, 77, (88, 144)), arrival=43, building=case), end="", flush=True)
