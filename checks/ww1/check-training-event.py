#!/usr/bin/env python3
"""Generate training_event.inc for level 22 event 14, including owner-only sound."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
# Local, muted, unmatched state and nonlocal owner.
for state, mode in ((44, 34), (48, 35), (29, 34), (45, 36)):
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                  spell_walk=mode), end="", flush=True)
