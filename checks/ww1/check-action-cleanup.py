#!/usr/bin/env python3
"""Generate action_cleanup.inc from WW.EXE 0x427280, AX actor, DX state, RET."""
from pathlib import Path
import runpy
import struct
import zlib

probe = runpy.run_path(str(Path(__file__).with_name("qemu_probe.py")))
# Two copies of every event kind and a second actor between them.
events = b"".join(struct.pack("<HIBBB", actor, i, 0, i % 32, 0)
                  for i, actor in enumerate([1]*32 + [2]*32 + [1]*32))
probe["put"](0x5425b8 + 100*9, events)
# States 11..16 and 70..72 need construction data and a live site.
states = [s for s in range(256) if not (11 <= s <= 16 or 70 <= s <= 72)]
body = ""
for state in states:
    body += f"""
        movl $-1,0x504530
        movl $96,0x4b3ae4
        mov ${0x5425b8 + 900},%esi
        mov $0x5425c1,%edi
        mov ${len(events)},%ecx
        rep movsb
        mov $1,%eax
        mov ${state},%edx
        mov $0x427280,%esi
        call *%esi
        mov $0xe9,%dx
        mov $0x504530,%esi
        mov $4,%ecx
        rep outsb
        mov $0x4b3ae4,%esi
        mov $4,%ecx
        rep outsb
        mov $0x5425c1,%esi
        mov ${len(events)},%ecx
        rep outsb
    """
data = probe["run"](body)
row = struct.Struct(f"<II{len(events)}s")
assert len(data) == row.size * len(states)
for state, (flags, count, queue) in zip(states, row.iter_unpack(data)):
    assert count in (94, 96)
    print(f"    {{{state}, 0x{flags:08x}, {count}, 0x{zlib.crc32(queue):08x}}},")
