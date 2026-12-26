#!/usr/bin/env python3
"""Level 1 vehicle on the edge of a subtype 5 unit's effect."""
from pathlib import Path
import runpy
import struct
import zlib

base = runpy.run_path(str(Path(__file__).with_name("check-damage-sources.py")))
overlay, loaded, archive, tick, poke, call, emit = (base[k] for k in (
    "overlay", "loaded", "archive", "tick", "poke", "call", "emit"))
opening = base["opening"] + call(0x412ea8, 0x80010002, 0, 0, 0)
opening += poke(0x5440e5, 32, 1) + poke(0x5440e4, 28, 1) + poke(0x4b266d, 1, 1)
for line in range(15, 25):
    opening += poke(0x545190 + 12 * line, 0, 4)
vehicle, car, target = base["thing"](671), 0x4e9828, base["thing"](286)
ranges = [(vehicle, 38), (car, 4), (car + 12, 28), (target, 25), (base["unit"](49) + 16, 8),
          (0x4b4800, 2), (base["thing"](287) + 53, 2), (0x542530, 4), (0x4b3ae4, 4)]
size = sum(n for _, n in ranges)
# Take up to four vehicle sprites in queue order, with the priority and
# every initialized field. Do not include absolute next-node addresses.
snap = "".join(emit(a, n) for a, n in ranges)
snap += """
    mov $0x38d600,%edi
    xor %eax,%eax
    mov $27,%ecx
    rep stosl
    mov $0x38d600,%edi
    xor %ebx,%ebx
    mov 0x5425ac,%edx
1:  mov (%edx,%ebx,8),%esi
2:  test %esi,%esi
    jz 4f
    cmpw $1,4(%esi)
    jne 3f
    cmpw $671,26(%esi)
    jne 3f
    cmp $0x38d668,%edi
    jae 5f
    push %esi
    mov %bx,(%edi)
    add $2,%edi
    add $4,%esi
    mov $6,%ecx
    rep movsl
    pop %esi
3:  mov (%esi),%esi
    jmp 2b
4:  inc %ebx
    cmp 0x5425a0,%ebx
    jb 1b
5:
""" + emit(0x38d600, 104)
snap += call(0x43e7bc, 671, 0, 0, 0) + "out %al,$0xe9\n"
snap += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc, output = loaded["install_crc"]()
for a, n in ((0x57a990, 0x4800), (loaded["PRESENTED_PIXELS"], 307200)):
    snap += f"mov $-1,%eax;mov ${a},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output

for variant, offset in enumerate((2, 3, 5, 6, 2)):
    x = 42 + offset
    body = opening
    # Place subtype 1, then hand the original route setter one waypoint.
    body += (f"push ${36 * 192 + x};mov $1,%eax;mov $1,%edx;mov $101,%ebx;"
             "xor %ecx,%ecx;mov $0x48a684,%esi;call *%esi\n")
    body += call(0x41056c, 12, 0, 0, 0)
    body += (f"movl ${x | (48 << 16)},(%eax);mov %eax,%edx;mov $671,%eax;"
             "mov $0x43c838,%esi;call *%esi\n")
    body += call(0x43fb08, 671, 0, 0, 0) + tick + snap
    if variant != 4:
        body += call(0x45aa4c, 1, 286, 0xfc18, 0)
    body += "mov $32,%eax\n7:push %eax\n" + tick + snap + "pop %eax;dec %eax;jnz 7b\n"
    raw = overlay["present"](body, archive)
    record = struct.Struct(f"<{size}s104sBIII")
    assert len(raw) == 33 * record.size
    for index, (state, queue, distance, rng, maps, frame) in enumerate(record.iter_unpack(raw)):
        timer = index + 3
        assert tuple(state[:2]) == (1, 3)
        assert distance == (10 if timer >= 26 and variant != 4 else offset)
        effect = struct.unpack_from("<I", queue, 8)[0] == 0x80010111
        if effect:
            assert struct.unpack_from("<H", queue, 12)[0] == timer % 8 // 2
            assert struct.unpack_from("<I", queue, 34)[0] == 0x800100a9
        if variant == 0:
            assert bool(state[17] & 64) == (timer <= 26)
            assert effect == (4 <= timer <= 27)
        elif variant == 4:
            assert bool(state[17] & 64) and effect == (timer >= 4)
        else:
            assert effect == (offset <= 5 and 4 <= timer <= 8)
        print(f"    {{{variant}, {timer}, {distance}, 0x{zlib.crc32(state):08x}, "
              f"0x{zlib.crc32(queue):08x}, 0x{rng:08x}, 0x{maps:08x}, 0x{frame:08x}}},")
