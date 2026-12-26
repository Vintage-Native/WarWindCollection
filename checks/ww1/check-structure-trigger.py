#!/usr/bin/env python3
"""Compare Level 15 condition 3, the action target and the first three timers."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
here = Path(__file__).resolve().parent
overlay = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke, probe = (overlay[key] for key in ("loaded", "emit", "poke", "probe"))
tick = loaded["timer_tick"]()


def trace_setup():
    # Selector 4 strips the leading coordinate before passing on the masks.
    stub = probe.assemble("""
        pushfl
        cmpl $0x45f475,4(%esp)
        jne 1f
        pushal
        incl 0x388b00
        movw %si,0x388b04
        movl (%eax),%edx
        movl (%edx),%edx
        movl %edx,0x388b08
        popal
    1:  popfl
        push $0x45e850
        ret
    """)
    return loaded["startup"]["poke_bytes"](0x388a00, stub) + poke(0x4b6e14, 0x388a00, 4)


house = 0x503f2a + 7*4
kind5 = 0x5044a0 + 124*142 + 25
unit = 0x4ea7a0 + 120*16
other = 0x4ea7a0
ranges = [(house, 2), (kind5, 2), (unit+2, 2), (other+2, 2)]
for actor, slot in ((263, 4), (262, 1), (302, 5), (300, 3), (295, 2), (303, 6)):
    thing, u = 0x5044a0 + 124*actor, 0x4ea7a0 + 120*slot
    ranges += [(thing, 45), (u, 4), (u+12, 28)]

crc, output = loaded["install_crc"]()
sample = emit(0x388b00, 12) + emit(0x5e0ae0, 8)
sample += "".join(emit(at, size) for at, size in ranges)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
sample += f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx; mov ${crc},%ebx; call *%ebx\n" + output
row = struct.Struct(f"<5I{sum(n for _,n in ranges)}sII")
cases = ((400, 60, 299, 0), (399, 60, 299, 0), (401, 60, 299, 0), (399, 60, 0, 0),
         (400, 59, 142, 0), (400, 61, 142, 0), (399, 59, 299, 0), (399, 60, 299, 299))
records = []
for test, (hp, value, goal, early) in enumerate(cases):
    body, archive, level, _ = overlay["camera_setup"](15, (156, 132), 2)
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += trace_setup() + poke(house, hp, 2) + poke(kind5, value, 2)
    body += poke(unit+2, goal, 2) + poke(other+2, early, 2)
    raw = overlay["present"](body + (tick+sample)*3, archive, level=level)
    assert len(raw) == 3*row.size
    for timer, (calls, target, point, first, second, state, seed, frame) in enumerate(row.iter_unpack(raw), 1):
        slots = bool(first) + 2*bool(second)
        expected = (0, 304, 304, 0, 304, 304, 0, 1)[test]
        assert target == expected and calls == bool(expected)
        assert slots == (2 if expected else 3)
        assert point == {0: 0, 304: 66 | (99 << 16), 1: 67 | (73 << 16)}[target]
        flags = struct.unpack_from("<I", state, 8+72)[0]
        assert flags == (0x2400 if expected else 0x100)
        records.append(f"    {{{test}, {timer}, {hp}, {value}, {goal}, {early}, {calls}, {target}, "
                       f"0x{point:08x}u, {slots}, 0x{zlib.crc32(state):08x}u, 0x{seed:08x}u, 0x{frame:08x}u}},\n")
text = "".join(records)
if args.generate:
    args.generate.write_text(text)
elif text != (here.parents[1] / "source/ww1/core/structure_trigger_refs.inc").read_text():
    raise SystemExit("FAIL Level 15 condition 3 changed")
print(f"PASS {len(records)} Level 15 structure trigger samples")
