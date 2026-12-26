#!/usr/bin/env python3
"""Generate spell_timers.inc for level 22 area effects and regeneration."""
from pathlib import Path
import runpy

preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
# 14 follows all 49 effects. 15 and 16 start Thing 84 at 47 and 50 HP.
# 17..20 exercise paid healing with state 53 taking the empty-target exit.
for mode in range(14, 21):
    state = 56 if mode == 14 else 62 if mode < 17 else 53
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state,
                  spell_walk=mode), end="", flush=True)
