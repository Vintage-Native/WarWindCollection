#!/usr/bin/env python3
"""Generate vehicle_removal_refs.inc for occupied relocation and vehicle cleanup."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for case in range(1, 13):
    print(preview((156, 348, 77, (88, 144)), arrival=67, removal=case), end="", flush=True)
