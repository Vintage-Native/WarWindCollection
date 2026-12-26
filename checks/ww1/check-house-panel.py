#!/usr/bin/env python3
"""Click visible buildings in Levels 22, 4 and 3."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[k] for k in ("loaded", "emit", "poke"))
call, tick = loaded["call"], loaded["timer_tick"]()
crc, output = loaded["install_crc"]()

# Level, first thing, click, second thing, click, house slots.
cases = (
    (22, 1, 144, 218, 7, 324, 155, 1, 2),
    (22, 7, 324, 155, 9, 15, 300, 2, 5),
    (4, 345, 57, 180, 349, 180, 121, 20, 24),
    (3, 21, 180, 370, 22, 444, 207, 1, 2),
)
# Log the arguments to 0x4111f8, then tail-call the displaced target.
# Compare the same replay without the call-site probe.
write = loaded["startup"]["poke_bytes"]
observer = overlay["probe"]
stub = observer.assemble("""
    mov %eax,0x38d600
    mov %edx,0x38d604
    mov %ebx,0x38d608
    incl 0x38d60c
    push $0x4111f8
    ret
""")
hook = write(0x386800, stub) + poke(0x41cab1, (0x386800 - 0x41cab5) & 0xffffffff, 4)
for variant in range(8):
    mission, first, x, y, other, x2, y2, slot, slot2 = cases[variant if variant < 4 else 0]
    t1, t2 = (0x5044a0 + 124 * n for n in (first, other))
    h1, h2 = (0x503f28 + 7 * n for n in (slot, slot2))
    body, archive, level, front = overlay["camera_setup"](mission, (156, 132), (mission - 1) // 7)
    body += call(0x412ea8, 0x80010002, 0, 0, 0) + tick * 4
    if variant == 4:
        body += poke(h1 + 2, 1, 2) + poke(h1 + 5, 2, 2)
    elif variant == 5:
        body += poke(h2 + 2, 200, 2) + poke(h2 + 5, 200, 2)
    elif variant >= 6:
        body += poke(t2 + 24, 2 if variant == 6 else 0, 1)
    mouse = loaded["click_message"]
    p, q, empty = x | (y << 16), x2 | (y2 << 16), 125 | (40 << 16)
    fields = ((0x4b2640, 2), (0x4b274c, 2), (0x4b2658, 1), (0x4b264c, 1), (0x4b60ec, 6),
              (0x4b2704, 4), (0x4b271c, 12), (0x542530, 4), (0x4b33c4, 8), (0x4b33f8, 4),
              (0x556980, 4), (t1, 38), (t2, 38), (t1+67, 4), (t2+67, 4), (h1, 7), (h2, 7))
    snap = "".join(emit(a, n) for a, n in fields)
    snap += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    for page in (front, loaded["FRAME_SCREEN"] + 0xc04):
        snap += f"mov $-1,%eax;mov {page},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
    snap += f"mov {front},%esi;add ${378*640+531},%esi;mov $95,%ecx;mov $0xe9,%dx;rep outsb\n"
    actions = ("", mouse(0x200, 0, p), mouse(0x201, 1, p), tick, mouse(0x202, 0, p), tick, tick,
               mouse(0x200, 0, q), mouse(0x201, 1, q), mouse(0x202, 0, q), tick, tick,
               mouse(0x200, 0, empty), mouse(0x204, 2, empty), mouse(0x205, 0, empty), tick, tick)
    size = sum(n for a, n in fields)
    record = struct.Struct(f"<{size}s3I95s")
    raw = overlay["present"](body + "".join(event + snap for event in actions), archive, level=level)
    trace = body + hook + "".join(write(0x38d600, bytes(16)) + event + snap + emit(0x38d600, 16)
                                  for event in actions)
    tagged = overlay["present"](trace, archive, level=level)
    assert len(raw) == 17 * record.size and len(tagged) == 17 * (record.size + 16)
    for index, (state, rng, a, b, gauge) in enumerate(record.iter_unpack(raw)):
        offset = index * (record.size + 16)
        assert tagged[offset:offset+record.size] == raw[index*record.size:(index+1)*record.size]
        sound, loop, volume, calls = struct.unpack_from("<IIiI", tagged, offset + record.size)
        head, focus = struct.unpack_from("<HH", state)
        width = len(gauge) - len(gauge.lstrip(b"\x5d"))
        assert head == focus == (first if 4 <= index < 9 else other if 9 <= index < 14 else 0)
        assert loop == volume == 0
        assert calls == bool(sound) == (index in (4, 9))
        if 5 <= index < 10:
            assert width == (1 if variant == 4 else 95)
        elif 10 <= index < 15:
            assert width == {5: 48, 7: 0}.get(variant, 95)
        else:
            assert not width
        print(f"    {{{variant}, {index}, 0x{sound:08x}, 0x{zlib.crc32(state):08x}, "
              f"0x{rng:08x}, 0x{a:08x}, 0x{b:08x}}},")
