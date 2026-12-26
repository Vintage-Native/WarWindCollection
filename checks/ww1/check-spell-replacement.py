#!/usr/bin/env python3
"""Generate spell_replacement.inc for spell replacement and vehicle event 22."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
for mode, state in [*((i, 53) for i in range(41, 49)), *((49, i) for i in (57, 59, 62, 68))]:
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                  spell_walk=mode), end="", flush=True)
