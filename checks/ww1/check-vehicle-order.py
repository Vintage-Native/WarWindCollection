#!/usr/bin/env python3
"""Generate vehicle_order_refs.inc or vehicle_shared_refs.inc for Level 22 case 60."""
import argparse
from pathlib import Path
import runpy

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--shared", action="store_true", help="emit the 69 additional unit states")
args = parser.parse_args()
preview = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))["construction_preview"]
states = (0, 3, 4, 107, 1, 6, 7, 8, 9, 11, 19, 74, 85, 104, 111, 112, 114)
if args.shared:
    # State 2 uses the base case. Training and spells have their own probes.
    covered = {2, *states, 18, 25, 26, 27, 28, 29, 48, 95, *range(50, 70)}
    states = sorted(set(range(115)) - covered)
    assert len(states) == 69
for state in states:
    print(preview((156, 348, 77, (88, 144)), arrival=60, order_state=state), end="", flush=True)
