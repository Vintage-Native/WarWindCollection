#!/usr/bin/env python3
"""Level 4, block the door before two house exits. Generate house_exit_refs.inc."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, poke, emit = (overlay[key] for key in ("loaded", "poke", "emit"))
timer = loaded["timer_tick"]()
for case, (at, actor, slot) in enumerate(((1644, 444, 48), (1644, 444, 48), (13800, 447, 51))):
    t = 0x5044a0 + 124 * actor
    u = 0x4ea7a0 + 120 * slot
    ranges = [(t, 40), (t + 55, 24), (u, 4), (u + 16, 26), (u + 84, 17),
              (0x4b48ac, 2), (0x5568b0, 200)]
    ranges += [(0x4f1f28 + 2 * (192 * y + 18), 42) for y in range(70, 90)]
    ranges += [(0x57a990, 0x4800), (0x587b0a + 3 * 0x7628, 4), (0x4b3ae4, 4)]
    frame = emit(0x542530, 4) + emit(0x388800, 4)
    frame += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
    frame += "".join(emit(address, size) for address, size in ranges)
    for address in (u + 4, u + 8):
        frame += f"mov {address},%eax; test %eax,%eax; jz 1f; mov (%eax),%eax\n"
        frame += "1: push %eax; mov %esp,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb; pop %eax\n"
    frame += emit(0x5425a8, 4) + emit(0x4b33ac, 12) + emit(0x4c2de8, 0x1400)
    frame += emit(loaded["PRESENTED_PIXELS"], 307200)
    record = struct.Struct(f"<III{sum(n for _, n in ranges) + 8}s5136s307200s")
    body, archive, level, _ = overlay["camera_setup"](4, (320, 240), 0)
    # The loaded-map harness skips the game-entry blend table for translucent units.
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += poke(0x4b6e84, 4, 4) + f"again: {timer}\ncmpl ${at - 2},0x542530; jb again\n"
    body += poke(0x5440e2, 0x10420821, 4)
    for row in range(36, 44):
        body += poke(0x545190 + 12 * row, 0, 4)
    # Record the actual fallback link call, preserving the return address.
    site = 0x47267e if case == 2 else 0x47229e
    body += loaded["startup"]["poke_bytes"](0x388700, overlay["probe"].assemble("""
        mov %ax,0x388800
        mov %dl,0x388802
        mov %bl,0x388803
        push $0x425210
        ret
    """))
    body += poke(site + 1, (0x388700 - site - 5) & 0xffffffff, 4)
    body += poke(0x388800, 0, 4) + loaded["call"](0x41913c, 1) + timer + frame
    left, top, width, height = (18, 70, 21, 20) if case == 1 else (26, 79, 5, 4)
    body += f"""
        mov ${0x4f1f28 + 2 * (192 * top + left)},%edi
        mov ${height},%edx
    row:
        mov ${width},%ecx
    cell:
        andw $2047,(%edi)
        orw $0xe000,(%edi)
        add $2,%edi
        loop cell
        add ${2 * (192 - width)},%edi
        dec %edx
        jnz row
    """
    body += "mov $12,%eax\nmore: push %eax\n" + timer + frame + "pop %eax; dec %eax; jnz more\n"
    raw = overlay["present"](body, archive, level=level, timeout=900)
    assert len(raw) == 13 * record.size
    for tick, relink, rng, state, hit, pixels in record.iter_unpack(raw):
        if tick == at:
            assert relink == (0, 444 | (28 << 16) | (77 << 24), 447 | (28 << 16) | (78 << 24))[case], hex(relink)
            assert struct.unpack_from("<HH", state, 4) == ((31, 79), (28, 77), (28, 78))[case]
            assert struct.unpack_from("<H", state, 111)[0] == (10, 33, 1)[case]
            assert struct.unpack_from("<I", state, 107)[0] == (43, 43, 20)[case]
        print(f"    {{{case}, {tick}, 0x{rng:08x}, 0x{zlib.crc32(state):08x}, "
              f"0x{zlib.crc32(hit):08x}, 0x{zlib.crc32(pixels):08x}}},", flush=True)
