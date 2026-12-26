#!/usr/bin/env python3
"""Generate house_delivery.inc for the level 7 friendly house clicks and delivery retries."""
from pathlib import Path
import runpy
import struct
import zlib

heal = runpy.run_path(str(Path(__file__).with_name("check-heal-command.py")))
extra = [
    (0x4b265a, 4), (0x5424b8, 4), (0x4b33b8, 4), (0x544128, 4),
    (0x5044a0 + 124*36, 124), (0x4b26d0, 2)]
sample, row = heal["capture"]((21, 38), extra, live_front=True)
click, mouse, tick = (heal[k] for k in ("click", "mouse", "tick"))
poke = heal["overlay"]["poke"]
u = 0x4ea7a0 + 120*20
loads = ((0, 0), (0, 0), (1, 0), (0, 2), (6, 0), (3, 3), (4, 4),
         (5, 14), (14, 5), (6, 1), (2, 6), (3, 3), (3, 3))
for case, slots in enumerate(loads, 7):
    if case == 12:
        sample, row = heal["capture"]((21, 38), extra + [(0x5044a0 + 124*38, 124)], live_front=True)
    point = 615 | (175 << 16)
    body = heal["setup"] + (tick + sample)*2 + click(276, 132) + tick + sample
    body += heal["move"](9, 170, 85)
    body += mouse(0x200, 0, point) + mouse(0x204, 2, point) + mouse(0x205, 0, point)
    body += (tick + sample)*8
    body += poke(0x503f31, 0, 2) if case == 7 else poke(0x4b5eac, 0, 1)
    for slot, subtype in enumerate(slots):
        if not subtype:
            continue
        # Make a carried item as at 0x431743. Use distinct item words for the two slots.
        body += f"""
            mov ${subtype},%eax
            xor %edx,%edx
            xor %ebx,%ebx
            mov ${(37, 59)[slot] if case >= 12 else 0},%ecx
            mov $0x426cfc,%esi
            call *%esi
            mov %ax,{u + 22 + 2*slot}
            imul $124,%eax,%eax
            orb $32,0x5044b0(%eax)
        """
    body += click(252, 252) + sample
    if case >= 18:
        # After the original click, clear only the destination ID. For the
        # blocked approach move unit 10 onto the planned last waypoint.
        body += poke(u+2,0,2)
        if case == 19:
            body += heal["move"](10,170,81)
    body += "mov $60,%eax;8:push %eax\n" + tick + sample + "pop %eax;dec %eax;jnz 8b\n"
    data = heal["overlay"]["present"](body, heal["archive"], level=heal["level"])
    assert len(data) == row.size * 72
    for index, (state, rng, maps, pixels) in enumerate(row.iter_unpack(data)):
        delivery = case in (9, 10) or case >= 12
        if index == 11:
            assert (state[166], state[168]) == (170, 79 if case == 7 or delivery else 78)
            assert (state[103], state[92]) == ((9, 1) if delivery else (0, 0))
        if case >= 18 and index >= 12:
            assert (state[103],state[92]) == (9,0)
            assert struct.unpack_from("<HH",state,104) == (36,38)
            for address in (475,639):
                assert struct.unpack_from("<I",state,address)[0] == 13000
            retry = 27 if case == 19 else 30
            if index in (retry-2,retry-1):
                assert (state[37],state[39]) == (170,82 if case == 19 else 81)
                assert state[-4:-2] == bytes([int(index == retry-1)]*2)
            if index == retry+1:
                assert (state[37],state[39]) == ((169,82) if case == 19 else (170,82))
        elif delivery and index >= 29:
            assert struct.unpack_from("<HH", state, 104) == (36 if case == 16 else 0, 38 if case == 17 else 0)
            balance = (13200, 13100, None, 13096, 13600, 22600, 22600, 13200, 13200)[case-9]
            assert struct.unpack_from("<I", state, 475)[0] == balance
            assert struct.unpack_from("<I", state, 639)[0] == balance
        if delivery and case < 18 and index == 46:
            assert (state[37], state[39], state[103]) == (170, 85, 0)
        print(f"    {{{case}, {index}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{maps:08x}, 0x{pixels:08x}}},")
