#!/usr/bin/env python3
"""Shared Level 15 opening inputs through G on timer 5210."""
from pathlib import Path
import runpy

h = runpy.run_path(str(Path(__file__).with_name("check-heal-command.py")))
overlay, tick, click, mouse = (h[k] for k in ("overlay", "tick", "click", "mouse"))
body, archive, level, _ = overlay["camera_setup"](15, (156, 132), 2)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"


def point(x, y):
    return (x - 54)*24 + 12, (y - 88)*24 + 12


def key(letter):
    return mouse(0x100, ord(letter), 1)


events = {3: click(300, 276), 5209: key('B'), 5210: key('G')}
for start, letter, cell in [(4, 'C', (63, 94)), (3105, 'T', (59, 95))]:
    x, y = point(*cell)
    site = x | (y << 16)
    events[start] = key('B')
    events[start+1] = key(letter)
    events[start+2] = mouse(0x200, 0, site)
    events[start+4] = mouse(0x201, 1, site) + mouse(0x202, 0, site)
cancel = 348 | (348 << 16)
for i, (origin, goal) in enumerate([((55, 100), (57, 101)), ((55, 99), (55, 90)),
                                     ((56, 100), (67, 101)), ((63, 94), (67, 89))]):
    events[1001 + 3*i] = mouse(0x204, 2, cancel) + mouse(0x205, 0, cancel)
    events[1002 + 3*i] = click(*point(*origin))
    events[1003 + 3*i] = click(*point(*goal))
