"""Generate formation_key_refs.inc for the Level 1 G command."""
from pathlib import Path
import runpy

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
for case in (1, 2, 3):
    print(overlay["group_orders"](control=True, keyboard=case), end="")
