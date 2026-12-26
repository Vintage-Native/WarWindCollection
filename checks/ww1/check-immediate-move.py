#!/usr/bin/env python3
"""Immediate action 2 on Levels 17 and 28, with controls one match below the trigger."""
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
loaded, emit, poke, probe = (overlay[k] for k in ("loaded","emit","poke","probe"))
tick = loaded["timer_tick"]()
crc, output = loaded["install_crc"]()
at = 0x388b00
# Observe the dispatcher at 0x460232. Leave any later unit callback untouched.
stub = probe.assemble("""
    pushfl
    cmpl $0x460239,4(%esp)
    jne 1f
    pushal
    incl 0x388b00
    mov %eax,0x388b04
    mov (%edx),%eax
    mov %eax,0x388b08
    mov 8(%edx),%edx
    mov (%edx),%eax
    mov %eax,0x388b0c
    mov 8(%edx),%edx
    mov (%edx),%eax
    mov %eax,0x388b10
    popal
1:  popfl
    push $0x45fad4
    ret
""")
records = []
for case in range(4):
    mission, side, actor, slot = (17, 2, 51, 30) if case < 2 else (28, 3, 116, 92)
    body, archive, level, _ = overlay["camera_setup"](mission,(156,132),side)
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += loaded["startup"]["poke_bytes"](0x388a00,stub)+poke(0x4b6e4c,0x388a00,4)
    # Keep the script unchanged. Only the owner or subtype bytes below differ.
    if mission == 17:
        for i in range(29, 31 + case):
            body += poke(0x5044a0+124*i+24, 1, 1)
    else:
        for i in (10,11,13,14,16,17,18,19,20)[:8 + (case%2)]:
            body += poke(0x5044a0+124*i,51,1)
    t, u = 0x5044a0+124*actor, 0x4ea7a0+120*slot
    second = 0x5044a0 + 124*(50 if mission==17 else 117)
    ranges = [(t,45),(t+67,8),(u,4),(u+12,28),(u+84,5),(u+97,8),
              (second,45),(0x4b2640,2),(0x4b2704,4)]
    links = [0x5e0ae0,t+45,t+81,second+45,second+81,u+4,u+8]
    sample = emit(at,20)+"".join(emit(a,n) for a,n in ranges)
    for p in links:
        sample += f"cmpl $0,{p}; setne %al; movw $0xe9,%dx; out %al,%dx\n"
    sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
    for p,n in [(0x57a990,0x4800),(loaded["PRESENTED_PIXELS"],307200)]:
        sample += f"mov $-1,%eax; mov ${p},%esi; mov ${n},%ecx; mov ${crc},%ebx; call *%ebx\n" + output
    row = struct.Struct(f"<5I{sum(n for _,n in ranges)+len(links)}sIII")
    raw = overlay["present"](body + (tick+sample)*5,archive,level=level)
    assert len(raw) == 5*row.size
    for timer, (calls, who, x, y, command, state, rng, maps, pixels) in enumerate(row.iter_unpack(raw),1):
        if case == 1:
            assert (calls, who, x, y, command) == (timer, 51, 124, 13, 1)
        elif case == 3:
            assert (calls, who, x, y, command) == (1, 116, 83, 49, 1)
        else:
            assert not any((calls, who, x, y, command))
        assert state[-7] == (case != 3)
        records.append(f"    {{{case}, {timer}, {actor}, {slot}, {calls}, {who}, {x}, {y}, {command}, "
                       f"0x{zlib.crc32(state):08x}u, 0x{rng:08x}u, 0x{maps:08x}u, 0x{pixels:08x}u}},\n")
text = "".join(records)
if args.generate:
    args.generate.write_text(text)
elif text != (here.parents[1] / "source/ww1/core/immediate_move_refs.inc").read_text():
    raise SystemExit("FAIL immediate action 2 differs")
print(f"PASS {len(records)} Level 17 and 28 immediate action samples")
