#!/usr/bin/env python3
"""Faction 1 index 8, explorer orders, worker assignment and kind 8 sprites."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

parser = argparse.ArgumentParser()
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--natural", action="store_true", help="continue without the four prepared views")
mode.add_argument("--routes", action="store_true", help="follow worker 61 after timer 12480")
mode.add_argument("--vehicles", action="store_true", help="follow explorer 124 and vehicle 81 after timer 15000")
args = parser.parse_args()
natural = args.natural or args.routes or args.vehicles

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[key] for key in ("loaded", "emit", "poke"))
body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
# Record the result of the search from 146 to 107 without shifting
# the original stack. Replace only this call's return address.
patch = loaded["startup"]["poke_bytes"]
body += patch(0x388500, overlay["probe"].assemble(f"""
    cmp ${0x5044a0 + 124 * 146},%eax
    jne 1f
    cmp ${0x5044a0 + 124 * 107},%edx
    jne 1f
    movl $0x388580,(%esp)
1:  push $0x45d39c
    ret
"""))
body += patch(0x388580, overlay["probe"].assemble("""
    mov %eax,0x388600
    push $0x472072
    ret
"""))
body += poke(0x47206e, (0x388500 - 0x472072) & 0xffffffff, 4)
frame = poke(0x388600, 0xffffffff, 4) + loaded["timer_tick"]() + emit(0x542530, 4)
frame += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
ai = 0x587b0a + 2 * 0x7628
frame += emit(ai, 8) + emit(ai + 0xef, 2) + emit(ai + 0x1d6, 2)
for entity, slot in [(24, 2), (27, 5), (246, 123), (278, 146)]:
    t, u = 0x5044a0 + 124 * entity, 0x4ea7a0 + 120 * slot
    frame += emit(t + 4, 6) + emit(t + 16, 8) + emit(u + 2, 2) + emit(u + 20, 2)
    frame += emit(u + 35, 4) + emit(u + 84, 4) + emit(u + 97, 8)
    # Copy up to three group ids without comparing allocator addresses.
    frame += f"mov {t + 49},%ebx\n"
    frame += ("xor %eax,%eax; test %ebx,%ebx; jz 1f; mov (%ebx),%eax; mov 4(%ebx),%ebx\n"
              "1: mov $0xe9,%dx; out %al,%dx; mov %ah,%al; out %al,%dx\n") * 3
for entity, slot in enumerate([16, 19, 20, 23, 30, 31, 35, 39, 41, 42, 54, 59, 60, 61, 68, 69], 253):
    frame += emit(0x5044a0 + 124 * entity, 14) + emit(0x4ea7a0 + 120 * slot + 16, 6)
frame += emit(0x5440f8 + 257 + 44, 4) + emit(0x4b3ae4, 4) + emit(0x5425b8 + 9, 9 * 32)
frame += emit(0x388600, 4)
view = emit(0x5425a8, 4) + emit(0x4b33ac, 12) + emit(0x4c2de8, 0x1400)
view += emit(loaded["PRESENTED_PIXELS"], 307200)
if natural:
    # At 0x493fbe record the last actor and returned mask per timer.
    body += patch(0x388700, overlay["probe"].assemble("""
        mov %dx,0x388800
        movl $0x388740,(%esp)
        push $0x455674
        ret
    """))
    body += patch(0x388740, overlay["probe"].assemble("""
        mov %eax,0x388802
        push $0x493fc3
        ret
    """))
    body += poke(0x493fbf, (0x388700 - 0x493fc3) & 0xffffffff, 4)
    frame = poke(0x388800, 0, 2) + poke(0x388802, 0, 4) + frame + emit(0x388800, 6)
    # 0x497915 jumps to the movement tail before the AI can reuse the slot.
    assignment = 0x587b54 + 2 * 0x7628 + 11 * 2
    site = 0x587cfa + 2 * 0x7628 + 81 * 2
    body += patch(0x388900, overlay["probe"].assemble("""
        push %eax
        mov 0x587b54(%eax),%ax
        mov %ax,0x388a00
        mov 0x587cfa(%esi),%eax
        mov %eax,0x388a02
        mov 0x587cfe(%esi),%eax
        mov %eax,0x388a06
        mov 0x587d02(%esi),%al
        mov %al,0x388a0a
        imul $124,%ebp,%eax
        movzwl 0x5044a2(%eax),%eax
        imul $120,%eax
        mov 0x4ea801(%eax),%eax
        mov %eax,0x388a0b
        pop %eax
        push $0x497bc5
        ret
    """))
    body += poke(0x497916, (0x388900 - 0x49791a) & 0xffffffff, 4)
    frame = "".join(poke(0x388a00 + i, 0, 4) for i in range(0, 16, 4)) + frame
    frame += emit(0x388a00, 15) + emit(assignment, 2) + emit(site, 9)
    for entity, slot in [(31, 9), (32, 10)]:
        t, u = 0x5044a0 + 124 * entity, 0x4ea7a0 + 120 * slot
        frame += emit(t + 4, 6) + emit(t + 16, 8) + emit(t + 25, 2)
        frame += emit(u + 2, 2) + emit(u + 20, 6) + emit(u + 35, 4)
        frame += emit(u + 84, 4) + emit(u + 97, 8)
    # Research mask after reservations, then the player's completed bits.
    body += patch(0x388b00, overlay["probe"].assemble("""
        movl $0x388b40,(%esp)
        push $0x4500b0
        ret
    """))
    body += patch(0x388b40, overlay["probe"].assemble("""
        mov %eax,0x388b80
        push $0x4507e3
        ret
    """))
    body += poke(0x4507df, (0x388b00 - 0x4507e3) & 0xffffffff, 4)
    frame = poke(0x388b80, 0, 4) + frame + emit(0x388b80, 4) + emit(0x544188 + 257, 4)
    # Worker 60 leaves the moving list while retaining order 7 and state 74.
    # Worker 245 requests a replacement route on timer 5920.
    for entity, slot in [(60, 33), (245, 122)]:
        t, u = 0x5044a0 + 124 * entity, 0x4ea7a0 + 120 * slot
        frame += emit(t + 4, 6) + emit(t + 16, 8) + emit(t + 71, 4)
        frame += emit(u + 20, 6) + emit(u + 35, 4) + emit(u + 97, 8)
        for link in (u + 4, u + 8):
            frame += f"cmpl $0,{link}; setne %al; movw $0xe9,%dx; out %al,%dx\n"
    frame += emit(u + 2, 2) + emit(u + 84, 4)
    for link in (u + 4, u + 8):
        frame += f"mov {link},%eax; test %eax,%eax; jz 1f; mov (%eax),%eax\n"
        frame += "1: push %eax; mov %esp,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb; pop %eax\n"
    # Last requests to the base edge and center, including queued routes.
    for index, pc in enumerate((0x43b734, 0x426a11)):
        stub = 0x388c00 + 96 * index
        record = 0x388d00 + 16 * index
        body += patch(stub, overlay["probe"].assemble(f"""
            mov %ax,{record}
            mov %edx,{record + 4}
            mov %ebx,{record + 8}
            movl ${stub + 64},(%esp)
            push $0x443b78
            ret
        """))
        body += patch(stub + 64, overlay["probe"].assemble(f"""
            mov %eax,{record + 12}
            push ${pc + 5}
            ret
        """))
        body += poke(pc + 1, (stub - pc - 5) & 0xffffffff, 4)
    frame = "".join(poke(0x388d00 + i, 0, 4) for i in range(0, 32, 4)) + frame
    t, u = 0x5044a0 + 124 * 110, 0x4ea7a0 + 120 * 75
    frame += emit(0x388d00, 32) + emit(t + 4, 6) + emit(t + 16, 8) + emit(t + 71, 4)
    frame += emit(u + 20, 6) + emit(u + 35, 4) + emit(u + 97, 8)
    for link in (u + 4, u + 8):
        frame += f"cmpl $0,{link}; setne %al; movw $0xe9,%dx; out %al,%dx\n"
    frame += emit(u + 2, 2) + emit(u + 12, 4) + emit(u + 84, 4)
    # 0x47917c counts all category 1 houses before the budget comparison.
    for index, (pc, target) in enumerate(((0x4791a2, 0x490f88), (0x479353, 0x47917c))):
        stub = 0x388e00 + 96 * index
        record = 0x388f00 + 8 * index
        body += patch(stub, overlay["probe"].assemble(f"""
            mov %eax,{record}
            movl ${stub + 64},(%esp)
            push ${target}
            ret
        """))
        body += patch(stub + 64, overlay["probe"].assemble(f"""
            mov %eax,{record + 4}
            push ${pc + 5}
            ret
        """))
        body += poke(pc + 1, (stub - pc - 5) & 0xffffffff, 4)
    frame = "".join(poke(0x388f00 + i, 0, 4) for i in range(0, 16, 4)) + frame + emit(0x388f00, 16)
stride = 1106 if natural else 800
# Keep per-timer state, sampling presentation less often after timer 6800.
intervals = [(680, 10), (71, 80)] if natural else [(59, 10)]
def worker_route(actor, slot):
    t, u = 0x5044a0 + 124 * actor, 0x4ea7a0 + 120 * slot
    frame = emit(t + 4, 6) + emit(t + 16, 8) + emit(t + 71, 4)
    frame += emit(u + 20, 6) + emit(u + 35, 4) + emit(u + 97, 8)
    frame += emit(u + 2, 2) + emit(u + 12, 4) + emit(u + 84, 4)
    for link in (u + 4, u + 8):
        frame += f"mov {link},%eax; test %eax,%eax; jz 1f; mov (%eax),%eax\n"
        frame += "1: push %eax; mov %esp,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb; pop %eax\n"
    return frame


first = 15000 if args.vehicles else 12480 if args.routes else 0
if first:
    body += f"mov ${first},%eax\nadvance: push %eax\n" + loaded["timer_tick"]()
    body += "pop %eax; dec %eax; jnz advance\n"
    intervals = [(12, 10), (30, 80)]
    frame += worker_route(61, 34)
    stride += 54
if args.vehicles:
    intervals = [(81, 80), (11, 10), (10, 1), (105, 80)]
    t, u = 0x5044a0 + 124 * 124, 0x4ea7a0 + 120 * 89
    frame += emit(t + 4, 6) + emit(t + 16, 8) + emit(t + 71, 4)
    frame += emit(u + 20, 6) + emit(u + 35, 4) + emit(u + 97, 8)
    frame += emit(u + 2, 2) + emit(u + 84, 4)
    frame += f"mov {t + 49},%ebx\n"
    frame += ("xor %eax,%eax; test %ebx,%ebx; jz 1f; mov (%ebx),%eax; mov 4(%ebx),%ebx\n"
              "1: mov $0xe9,%dx; out %al,%dx; mov %ah,%al; out %al,%dx\n") * 3
    t, c = 0x5044a0 + 124 * 81, 0x4e9800 + 40 * 6
    frame += emit(t + 4, 6) + emit(t + 16, 9) + emit(c + 12, 12) + emit(c + 32, 8)
    frame += worker_route(65, 37)
    frame += emit(c + 24, 8)
    for link in (c + 4, c + 8):
        frame += f"mov {link},%eax; test %eax,%eax; jz 1f; mov (%eax),%eax\n"
        frame += "1: push %eax; mov %esp,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb; pop %eax\n"
    stride += 153
sizes = []
for index, (blocks, interval) in enumerate(intervals):
    sizes.extend([interval] * blocks)
    body += f"mov ${blocks},%eax\nblocks{index}: push %eax; mov ${interval},%eax\nticks{index}: push %eax\n"
    body += frame + f"pop %eax; dec %eax; jnz ticks{index}\n" + view + f"pop %eax; dec %eax; jnz blocks{index}\n"
if not natural:
    sizes.extend([1] * 4)
    body += poke(0x5440e5, 82, 1) + poke(0x5440e4, 98, 1)
    body += frame + view + poke(0x4b266d, 1, 1)
    for row in range(53, 56):
        body += poke(0x545190 + 12 * row + 4, 0, 4)
    body += frame + view
    for hp in (39, 40):
        for slot in (16, 61):
            body += poke(0x4ea7a0 + 120 * slot + 16, hp, 2)
        body += frame + view
raw = memoryview(overlay["present"](body, archive, level=level, timeout=1200 if natural else 180,
                                    memory_mb=512 if args.vehicles else 256 if args.routes else 0))
expected = first
for count in sizes:
    expected += count
    size = stride * count
    block = struct.Struct(f"<{size}s5136s307200s")
    state, hit, pixels = block.unpack_from(raw)
    raw = raw[block.size:]
    tick, rng = struct.unpack_from("<II", state, size - stride)
    assert tick == expected, tick
    if args.vehicles and tick == 21480:
        pos = 38 * stride + 1243
        assert state[pos + 46:pos + 54] == bytes(8)
        assert struct.unpack_from("<HH", state, pos + stride + 38) == (159, 152)
    if args.vehicles and tick == 21520:
        pos = 7 * stride + 1160
        assert state[pos + 19] == 6 and struct.unpack_from("<H", state, pos + 36)[0] == 81
        assert state[pos + 42:pos + 48] == bytes(6)
    if args.vehicles and tick == 21591:
        assert state[1160 + 62] == 2 and struct.unpack_from("<H", state, 1160 + 63)[0] == 125
    if args.vehicles and tick == 21592:
        assert struct.unpack_from("<HH", state, stride - 12) == (148, 177)
        assert state[1160 + 54] & 2
    if args.routes and tick == 12490:
        off = 4 * stride + 1106
        assert struct.unpack_from("<I", state, off + 42)[0] == 0x650058
    if natural and tick == 6790:
        assert struct.unpack_from("<4I", state, 2 * stride + 1090) == (2, 3, 2, 0)
    if natural and tick == 6550:
        off = 9 * stride + 1010
        assert struct.unpack_from("<4I", state, off + 16) == (110, 0x56004c, 0x5a003c, 0)
        assert struct.unpack_from("<HII", state, off + 70) == (9, 0xc000c0, 0x5a003c)
    if natural and tick == 5920:
        off = 9 * stride + 958
        assert state[off + 36:off + 38] == b"\1\1"
        assert struct.unpack_from("<HI", state, off + 38) == (16, 0x000d008b)
    if natural and tick == 3190:
        before, after = 3 * stride + 920, 4 * stride + 920
        assert state[before + 6] & 2 and state[before + 36:before + 38] == b"\1\1"
        assert not state[after + 6] & 2 and state[after + 36:after + 38] == bytes(2)
        assert state[after + 19] == 74 and state[after + 14:after + 18] == bytes(4)
    if natural and tick == 800:
        off = 8 * stride + 806
        assert struct.unpack_from("<HIIBI", state, off) == (0, 192, 192, 128, 0)
        assert struct.unpack_from("<H", state, off + 15)[0] == 32
    if natural and tick == 1550:
        assert struct.unpack_from("<II", state, 6 * stride + 912) == (0x60, 0x20)
    if tick == 580:
        assert struct.unpack_from("<I", state, 3 * stride + 796)[0] == 0
    print(f"    {{{tick}, 0x{rng:08x}, 0x{zlib.crc32(state):08x}, "
          f"0x{zlib.crc32(hit):08x}, 0x{zlib.crc32(pixels):08x}}},")
assert not raw
