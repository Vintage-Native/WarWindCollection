#!/usr/bin/env python3
"""Generate unit_frame_refs.inc for frame selection and advancement."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke, probe = (overlay[k] for k in ("loaded", "emit", "poke", "probe"))
body, archive, level, _ = overlay["camera_setup"](1, (156,132), 0)
t, u = 0x5044a0 + 124 * 287, 0x4ea7a0 + 120 * 50
# Subtype, owner, action, phase, thing +16, unit +37, reduced speed,
# counter, kind-zero event and direction. Only the two frame routines
# see these edits. Look up the sprite both before and after the advance.
cases = []


def add(subtype, action, phase, *, owner=0, flags=0, hold=0, slow=0, timer=2, delay=0, direction=None):
    if direction is None:
        direction = len(cases) % 8
    cases.append((subtype, owner, action, phase, flags, hold, slow, timer, delay, direction))


for action in (0, 1, 114):
    add(4, action, 3)
    add(4, action, 11)
    add(5, action, 1)
add(4, 1, 255, flags=2)
add(4, 114, 10, flags=2)
add(4, 2, 11, flags=2)
add(5, 19, 3)
add(8, 1, 3)
add(2, 0, 7)
add(2, 81, 7)
add(2, 81, 255)
for phase in (0, 1, 2, 3, 255):
    add(6, 2, phase)
    add(6, 3, phase, flags=2)
for subtype, action in ((7, 84), (10, 82)):
    add(subtype, action, 4)
    add(subtype, action, 4, hold=1)
    add(subtype, 3, 3)
    add(subtype, 0, 5, flags=2)
for subtype in (2, 4, 5, 7, 8, 10):
    add(subtype, 1, 5, owner=1, flags=2)
for subtype in (12, 60, 67, 69):
    add(subtype, 0, 1, owner=1, flags=2)
    add(subtype, 0, 3, owner=1)
for action in (18, 19, 48, 49):
    add(12, action, 3, owner=1)
add(4, 1, 11, slow=1, timer=3)
add(4, 1, 11, slow=1)
add(4, 1, 11, delay=1)

for phase in range(12):
    add(4, 1, phase, direction=6)
    add(4, 114, phase, direction=4)
for phase in range(4):
    add(4, 104, phase, direction=3)
    add(6, 0, phase)
    add(6, 3, phase)
for phase in (7, 8, 9, 255):
    add(2, 81, phase)
    add(8, 0, phase)
    add(9, 0, phase)
add(4, 1, 2, hold=2)
add(4, 2, 2, hold=2)

# 0x42d6d7..0x42d976. Hold direction and phase fixed while varying
# the entire state byte, including values with no special sprite.
for action in range(256):
    add(12, action, 3, owner=1, direction=6)
for action in (1, 5, 7, 8, 10, 11, 16, 17, 18, 19, 48, 49, 50, 80,
               81, 85, 105, 106, 107, 114, 115):
    add(12, action, 3, owner=1, hold=32, direction=6)
    add(12, action, 3, owner=1, flags=2, direction=6)
    add(12, action, 3, owner=1, delay=1, direction=6)

table = 0x38d700
probe.put(table, b"".join(bytes(case) for case in cases))
body += emit(t, 4) + emit(u, 2)
body += f"mov ${table},%edi\n7:\n"
for off, addr in enumerate((t, t + 24, u + 21, t + 8, t + 16, u + 37, 0x4b2672, 0x542530, None, u + 20)):
    if addr is None:
        continue
    body += f"mov {off}(%edi),%al; mov %al,{addr}\n"
body += poke(0x4b3ae4, 0, 4)
body += "cmpb $0,8(%edi);je 1f\n"
body += loaded["call"](0x426ef8, 287, 8, 0, 0)
selector = loaded["call"](0x42d344, t, 0, 0, 0) + "out %al,$0xe9\n"
body += "1:\n" + selector + loaded["call"](0x42cf20, t, 0, 0, 0) + selector
body += emit(t + 8, 1) + emit(t + 16, 1)
body += f"add $10,%edi;cmp ${table + 10 * len(cases)},%edi;jb 7b\n"
raw = overlay["present"](body, archive, level=level)
assert struct.unpack_from("<BBHH", raw) == (5, 2, 50, 287)
assert len(raw) == 6 + 4 * len(cases)
for case, result in zip(cases, struct.iter_unpack("<4B", raw[6:])):
    print("    {" + ", ".join(map(str, case + result)) + "},")
