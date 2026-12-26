#!/usr/bin/env python3
"""Generate live_spells.inc for level 22, Thing 2 targeting Thing 84."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for state, old in [(51, 0), (57, 0), (62, 0), (66, 0), (68, 0), *((60, i) for i in range(7))]:
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                  spell_walk=4+old), end="", flush=True)

for state in (57, 60, 62, 68):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                  spell_walk=11), end="", flush=True)
