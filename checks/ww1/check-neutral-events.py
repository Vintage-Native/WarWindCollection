#!/usr/bin/env python3
"""Levels 7 and 23 from game entry through the initial event 8 expirations."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit = overlay["loaded"], overlay["emit"]
parser = argparse.ArgumentParser()
parser.add_argument("--level", type=int, choices=(7, 23), default=23)
mission = parser.parse_args().level
entities = ([(38, 37), (238, 70), (239, 71), (240, 72)] if mission == 23 else
            [(209, 188), (211, 190), (212, 191), (214, 193), (220, 199)])
body, archive, level, _ = overlay["camera_setup"](mission, (156, 132), 3 if mission == 23 else 0)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
# Record the event handler's sound arguments, then enter the original
# sound routine with the same stack and registers.
hook = 0x388500
poke_bytes = loaded["startup"]["poke_bytes"]
body += poke_bytes(hook, overlay["probe"].assemble("""
    push %ecx
    mov 0x388600,%ecx
    mov %eax,0x388604(%ecx)
    mov %edx,0x388608(%ecx)
    mov %ebx,0x38860c(%ecx)
    addl $12,0x388600
    pop %ecx
    push $0x47c264
    ret
"""))
body += overlay["poke"](0x45dcba, (hook - 0x45dcbe) & 0xffffffff, 4)
# Retain the mission's camera, queue, fog, headings and timer.
body += "mov $22,%eax\nblocks: push %eax; mov $80,%eax\nticks: push %eax\n"
body += overlay["poke"](0x388600, 0, 4) + loaded["timer_tick"]() + emit(0x542530, 4)
body += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
body += emit(0x4b3ae4, 4) + emit(0x5425b8 + 9, 32 * 9)
for entity, slot in entities:
    t, u = 0x5044a0 + 124 * entity, 0x4ea7a0 + 120 * slot
    body += emit(t + 4, 6) + emit(t + 16, 8) + emit(u + 20, 2) + emit(u + 35, 4) + emit(u + 84, 4)
body += emit(0x388600, 64)
body += "pop %eax; dec %eax; jnz ticks\n"
body += emit(loaded["PRESENTED_PIXELS"], 307200)
body += "pop %eax; dec %eax; jnz blocks\n"
if mission == 7:
    # Follow thing 212 with the camera. Keep the first frame in fog,
    # then expose the coarse cell and its neighbors for seven frames.
    t = 0x5044a0 + 124 * 212
    body += f"""
        movzbl {t + 4},%eax
        and $0xfe,%eax
        sub $10,%eax
        mov %al,0x5440e5
        movzbl {t + 6},%eax
        and $0xfe,%eax
        sub $10,%eax
        mov %al,0x5440e4
    """
    view = loaded["timer_tick"]() + emit(t + 4, 6) + emit(0x5425a8, 4) + emit(loaded["PRESENTED_PIXELS"], 307200)
    body += view + overlay["poke"](0x4b266d, 1, 1)
    body += f"""
        movzbl {t + 6},%eax
        shr $1,%eax
        imul $12,%eax
        lea 0x545178(%eax),%edi
        xor %eax,%eax
        mov $15,%ecx
        rep stosl
        mov $7,%eax
    views: push %eax
    """ + view + "pop %eax; dec %eax; jnz views\n"
raw = overlay["present"](body, archive, level=level)
sample = struct.Struct(f"<III288s{24 * len(entities)}s64s")
block = struct.Struct(f"<{80 * sample.size}s307200s")
first = {}
previous = {entity: 4 for entity, _ in entities}
observed = {}
views = raw[22 * block.size:]
raw = raw[:22 * block.size]
assert len(raw) == 22 * block.size
print(f"constexpr unsigned events_{mission}[][3] = {{")
for i, (state, pixels) in enumerate(block.iter_unpack(raw)):
    active = bytearray()
    for j, (tick, rng, count, queue, units, sounds) in enumerate(sample.iter_unpack(state)):
        assert tick == 80 * i + j + 1 and count <= 32, (tick, count)
        active += struct.pack("<III", tick, rng, count) + queue[:9 * count] + units
        size, = struct.unpack_from("<I", sounds)
        assert size <= 60 and size % 12 == 0
        active += sounds[4:4+size]
        events = {entity: (remaining, delay) for entity, remaining, delay, kind
                  in struct.iter_unpack("<HxHHBx", queue[:9 * count]) if kind == 8}
        if tick == 1:
            first = {entity: events[entity][1] for entity, _ in entities}
        for index, entity in enumerate(first):
            flags = units[24 * index + 18] & 4
            if tick == 1:
                assert events[entity] == (first[entity] - 1, first[entity])
            if flags != previous[entity]:
                observed.setdefault(entity, tick)
                remaining, delay = events[entity]
                assert remaining == delay and delay in range(16, 161, 16)
            previous[entity] = flags
    print(f"    {{0x{zlib.crc32(active):08x}, 0x{rng:08x}, 0x{zlib.crc32(pixels):08x}}},")
assert observed == first, observed
print("};")
if mission == 7:
    print("constexpr unsigned views_7[][4] = {")
    assert len(views) == 8 * 307210
    for position, phase, count, pixels in struct.iter_unpack("<IHI307200s", views):
        print(f"    {{0x{position:08x}, 0x{phase:04x}, {count}, 0x{zlib.crc32(pixels):08x}}},")
    print("};")
