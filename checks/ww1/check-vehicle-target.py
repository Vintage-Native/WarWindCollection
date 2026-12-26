#!/usr/bin/env python3
"""Level 64, vehicle 81 sees unit 83. Generate vehicle_target_refs.inc."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[key] for key in ("loaded", "emit", "poke"))
t = 0x5044a0 + 124 * 81
c = 0x4e9800 + 40 * 6
a = 0x5044a0 + 124 * 83
frame = poke(0x388600, 0, 4) + loaded["timer_tick"]()
frame += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
frame += emit(t, 40) + emit(c, 4) + emit(c + 12, 28) + emit(a, 32)
for link in (c + 4, c + 8):
    frame += f"mov {link},%eax; test %eax,%eax; jz 1f; mov (%eax),%eax\n"
    frame += "1: push %eax; mov %esp,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb; pop %eax\n"
frame += emit(0x4b3ae4, 4) + emit(0x5425b8 + 9, 32 * 9) + emit(0x4ea7a0 + 120 * 55 + 16, 2)
frame += emit(0x4ea7a0 + 120 * 6 + 35, 4) + emit(0x4ea7a0 + 120 * 55 + 20, 6)
frame += emit(0x54412c, 6) + emit(0x54412c + 257, 6) + emit(0x388600, 4)
frame += emit(t + 55, 8) + emit(0x544199 + 257, 8) + emit(0x4ea7a0 + 120 * 6 + 37, 1)
frame += emit(0x4ea7a0 + 120 * 6 + 2, 10)
frame += emit(0x57a990, 0x4800)
frame += emit(0x5425a8, 4) + emit(0x4b33ac, 12) + emit(0x4c2de8, 0x1400)
frame += emit(loaded["PRESENTED_PIXELS"], 307200)
record = struct.Struct("<I18891s5136s307200s")


def frame_loop(count, label):
    return (f"mov ${count},%eax\n{label}: push %eax\n" + frame +
            f"pop %eax; dec %eax; jnz {label}\n")


for case, count in enumerate((2, 125, 36, 16, 16, 16, 16, 16, 16, 40, 40, 40)):
    enabled = int(case != 0)
    body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += poke(t + 24, 2, 1) + poke(c + 32, 5, 4)
    body += poke(a + 24, 1, 1) + poke(a + 17, 16, 1)
    body += poke(t + 19, enabled * 128, 1) + poke(t + 18, 16, 1) + poke(t + 37, 7, 1)
    body += poke(0x5440e5, 124, 1) + poke(0x5440e4, 172, 1)
    body += poke(0x5440e3, 62, 1) + poke(0x5440e2, 86, 1) + poke(0x4b266d, 1, 1)
    for row in range(88, 96):
        body += poke(0x545190 + 12 * row + 8, 0, 4)
    body += "mov $1,%eax; mov $0x41913c,%esi; call *%esi\n"
    # Capture the stationary restart sound and preserve the original return address.
    body += loaded["startup"]["poke_bytes"](0x388500, overlay["probe"].assemble("""
        mov %ebx,0x388600
        push $0x47c264
        ret
    """))
    body += poke(0x43de97, (0x388500 - 0x43de9b) & 0xffffffff, 4)
    before = 0
    if case == 2:
        # Local order 0 for unit 83 to walk west to (116,188).
        before = 1
        body += frame
        body += "push $36212; mov $1,%eax; mov $83,%edx; xor %ebx,%ebx; xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi\n"
    if case == 3:
        # At the obstructed sight check give the car a distant saved destination.
        before = 8
        body += frame_loop(before, "initial") + poke(c + 28, 116 | (188 << 16), 4)
    if case >= 9:
        # Record AX at the particular call to remove_spell, retaining its return address.
        before, who, site = ((26, 81, 0x43e13e), (29, 83, 0x434a98), (31, 81, 0x45a973))[case-9]
        body += frame_loop(before, "initial")
        body += poke(0x388608, 0, 4)
        body += loaded["startup"]["poke_bytes"](0x388540, overlay["probe"].assemble("""
            mov %eax,0x388608
            push $0x451970
            ret
        """))
        body += poke(site + 1, (0x388540 - site - 5) & 0xffffffff, 4)
        obj = 0x5044a0 + 124*who
        body += poke(obj + 27, 1, 1) + poke(obj + 38, 1, 1)
        body += f"mov ${2048+who},%eax;mov $80,%edx;mov $22,%ebx;mov $0x426ef8,%esi;call *%esi\n"
        if case == 11:
            body += poke(c + 21, 0, 1) + "mov $81,%eax;mov $0x45a7f4,%esi;call *%esi\n"
        body += frame + emit(0x388608, 4)
        before += 1
    elif case >= 4:
        # Disconnect the target after acquisition. Seed the unrelated unit
        # slot to distinguish 0x4336f4 from the car write at 0x45d372.
        before = 2 if case % 2 == 0 else 8
        body += frame_loop(before, "initial")
        if case == 8:
            # Distant unit 124 at (57,184). Seed a stale unit route tail.
            body += poke(0x5044a0 + 124 * 124 + 24, 1, 1) + poke(c + 2, 124, 2)
            body += poke(0x4ea7a0 + 120 * 6 + 8, 0x1234, 4)
        else:
            body += poke(0x605dd0 + 192 * 188 + 130, 0, 1)
        body += poke(0x4ea7a0 + 120 * 6 + 2, 82, 2)
        if case >= 6:
            # Suppress reacquisition by order 5 and expose flag and trail writes.
            body += poke(c + 32, 0, 4) + poke(t + 16, 18, 1) + poke(t + 37, 3, 1)
    body += frame_loop(count - before, "again")
    raw = overlay["present"](body, archive, level=level, timeout=180)
    if case >= 9:
        offset = before * record.size
        assert struct.unpack_from("<I", raw, offset)[0] == who, (case, raw[offset:offset+4])
        raw = raw[:offset] + raw[offset+4:]
    assert len(raw) == count * record.size
    for tick, (rng, state, hit, pixels) in enumerate(record.iter_unpack(raw), 1):
        if case >= 9:
            if tick == before:
                assert state[27 if who == 81 else 99] == 0
                assert not any(state[123+9*i] == 22 for i in range(state[112]))
                if case == 11:
                    assert state[53] == 0
        elif case >= 4:
            if tick == before + 1:
                assert struct.unpack_from("<H", state, 449)[0] == (82 if case % 2 else 0)
                assert struct.unpack_from("<H", state, 42)[0] == (83, 83, 83, 0, 124)[case - 4]
                if case == 8:
                    assert state[451:459] == bytes(8)
                assert state[52] == state[56] == int(case < 6)
                assert state[16] == (2, 0, 0, 16, 0)[case - 4]
                assert state[37] == (4 if case == 7 else 0)
                assert struct.unpack_from("<4H", state, 104) == (129, 181, 131, 189)
        elif case == 2:
            if tick in (17, 19):
                assert struct.unpack_from("<HH", state, 76) == (129, 189)
                assert struct.unpack_from("<HH", state, 60) == ((130, 188) if tick == 17 else (129, 189))
        elif case == 3:
            if tick == 9:
                assert struct.unpack_from("<HH", state, 60) == (130, 188)
        else:
            active = enabled and tick < 91
            assert struct.unpack_from("<H", state, 42)[0] == 83 * active
            assert state[52] == state[56] == active
            if active:
                assert struct.unpack_from("<H", state, 25)[0] == 188 * 192 + 130
                assert struct.unpack_from("<HH", state, 60) == (130, 188)
            if tick == 26:
                assert struct.unpack_from("<HH", state, 4) == (126, 184)
                assert state[104:112] == bytes(8) and state[37] == 1 and state[55] == 3
            if tick == 32:
                assert state[53] == 95
            sound, = struct.unpack_from("<I", state, 428)
            assert sound == (0x800200b2 if tick in (58, 88) else 0)
            if tick in (58, 88):
                assert state[37] == 1
            if tick == 92:
                assert struct.unpack_from("<HH", state, 60) == (116, 184)
            if tick == 115:
                assert state[24] == 0 and not (state[16] & 2) and state[64:68] == bytes(4)
        print(f"    {{{case}, {tick}, 0x{rng:08x}, 0x{zlib.crc32(state):08x}, "
              f"0x{zlib.crc32(hit):08x}, 0x{zlib.crc32(pixels):08x}}},")

# Direct 0x4276d4 check. Normal death detaches the vehicle before this scan.
# Leave both pursuer targets set here and interleave unrelated events.
events = [(81, 0), (86, 1), (83, 1), (81 + 2048, 31), (82, 1), (86, 7)]
body = poke(c + 2, 82, 2) + poke(0x4ea7a0 + 120 * 55 + 2, 82, 2)
body += poke(0x4ea7a0 + 120 * 58 + 2, 0, 2)
for actor in (81, 82, 83, 86):
    body += poke(0x5044a0 + 124 * actor + 20, 3, 4)
body += poke(0x4b3ae4, len(events), 4)
for i, (actor, kind) in enumerate(events, 1):
    entry = 0x5425b8 + 9 * i
    body += poke(entry, actor, 2) + poke(entry + 7, kind, 1)
body += "mov $82,%eax; mov $1,%edx; mov $0x4276d4,%esi; call *%esi\n"
body += emit(0x4b3ae4, 4)
for actor in (81, 82, 83, 86):
    body += emit(0x5044a0 + 124 * actor + 20, 4)
for i in (1, 2):
    body += emit(0x5425b8 + 9 * i, 2) + emit(0x5425bf + 9 * i, 1)
setup, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
raw = overlay["present"](setup + body, archive, level=level, timeout=180)
assert struct.unpack("<5IHBHB", raw) == (2, 2, 1, 1, 3, 86, 1, 86, 7)
