#!/usr/bin/env python3
"""Generate spell_response.inc for AI responses and healing a dying target."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for owner in (2, 3):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=51,
                  spell_walk=10+owner), end="", flush=True)

for status in (2, 3):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=66,
                  spell_walk=10+status), end="", flush=True)
