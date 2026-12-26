#!/usr/bin/env python3
"""Level 4 vehicle 467 after boarding. Generate vehicle_release_refs.inc."""
from pathlib import Path
import runpy
import struct
import zlib

dispatch = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, poke, emit = (dispatch[k] for k in ("loaded", "poke", "emit"))
timer = loaded["timer_tick"]()
t = 0x5044a0 + 124 * 467
p = 0x5044a0 + 124 * 455
c = 0x4e9800 + 40 * 4
u = 0x4ea7a0 + 120 * 59
ranges = [(t, 40), (t + 55, 24), (c, 40), (p, 40), (p + 55, 24),
          (u, 4), (u + 16, 26), (u + 84, 17),
          (0x544199 + 514, 8), (0x54413b + 514, 1), (0x4b48ac, 2), (0x5568b0, 4),
          (0x5044a0 + 59, 2), (0x4b264c, 1)]
ranges += [(0x5044a0 + 124 * i + 55, 8) for i in (541, 464)]
ranges += [(0x4f1f28 + 2 * (192 * y + 50), 16) for y in range(55, 62)]
ranges += [(0x57a990, 0x4800), (0x5568b0, 200), (0x544190 + 514, 2), (0x544141 + 514 + 28, 1)]
# Unit 454 reaches the blocked cell on timer 49. Include the raw
# target-indexed seat words used by 0x437b30 and the walking state.
ranges += [(0x5044a0 + 124 * 454, 32), (0x4ec2d0, 4), (0x4ec2d0 + 16, 26), (0x4ee08c, 8)]
frame = "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
frame += "".join(emit(address, size) for address, size in ranges)
frame += emit(0x5425a8, 4) + emit(0x4b33ac, 12) + emit(0x4c2de8, 0x1400)
frame += emit(loaded["PRESENTED_PIXELS"], 307200)
record = struct.Struct(f"<I{sum(n for _, n in ranges)}s5136s307200s")
for case in range(9):
    start = 103 if case == 1 else 42
    setup, archive, scenario, _ = dispatch["camera_setup"](4, (320, 240), 0)
    setup += poke(0x4b6e84, 4, 4) + f"""
repeat_tick:
    {timer}
    cmpl ${start},0x542530
    jb repeat_tick
"""
    setup += poke(0x5440e2, 0x30281814, 4)
    for row in range(26, 32):
        setup += poke(0x545190 + 12 * row, 0, 4)
    after = timer + frame
    # Preserve the cell chains while blocking terrain. Cases 4 and 5
    # alter the unit slot selected by owner 3, not passenger slot 59.
    if case in (2, 3, 6, 7, 8):
        radius = 4 if case >= 6 else case - 1
        for y in range(58 - radius, 59 + radius):
            for x in range(52 - radius, 53 + radius):
                cell = 0x4f1f28 + 2 * (192 * y + x)
                after += f"andw $2047,{cell}; orw $0xe000,{cell}\n"
    if case in (4, 5):
        after += poke(0x4ea7a0 + 21, case - 2, 1)
    after += poke(c + 21, 0, 1) + loaded["call"](0x45a7f4, 467)
    after += frame + "mov $10,%eax\nnext_frame: push %eax\n"
    if case in (7, 8):
        after += "cmp $5,%eax; jne 1f\n"
        for seat in range(4):
            after += poke(0x4ee08c + 2 * seat, 0 if case == 8 and seat == 3 else 455, 2)
        after += "1:\n"
    after += timer + frame
    after += "pop %eax; dec %eax; jnz next_frame\n"
    setup += loaded["call"](0x41913c, 1)
    raw = dispatch["present"](setup + after, archive, level=scenario)
    assert len(raw) == 12 * record.size
    for step, (rng, state, hit, pixels) in enumerate(record.iter_unpack(raw)):
        if step == 0:
            assert state[24] == 3 and struct.unpack_from("<H", state, 76)[0] == 455
            assert struct.unpack_from("<I", state, 211)[0] == 22
        if step == 1:
            assert state[24] == 0 and state[76:84] == bytes(8) and state[211:215] == bytes(4)
            assert struct.unpack_from("<H", state, 224)[0] == (1, 1, 2, 5, 0, 0, 16, 16, 16)[case]
            if case < 4:
                assert struct.unpack_from("<4H", state, 215) == ((15, 0, 0, 0) if start == 42 else (15, 464, 464, 464))
                assert state[223] == int(start == 103)
                assert struct.unpack_from("<H", state, 245)[0] == (467 if start == 103 else 0)
                assert struct.unpack_from("<HH", state, 108) == ((52, 57), (52, 57), (52, 56), (55, 56))[case]
            else:
                assert state[104:215] == bytes(111)
        if case >= 6 and step == 7:
            assert struct.unpack_from("<H", state, len(state) - 36)[0] == 464
            assert state[-29] == (0 if case == 7 else 6)
            assert bool(state[-54] & 2) == (case != 7)
        print(f"    {{{case}, {step}, 0x{rng:08x}, 0x{zlib.crc32(state):08x}, "
              f"0x{zlib.crc32(hit):08x}, 0x{zlib.crc32(pixels):08x}}},")
