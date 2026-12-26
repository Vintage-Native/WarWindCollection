#!/usr/bin/env python3
"""Probe WW.EXE visibility, routes and simulation timing in headless fixtures."""
from pathlib import Path
import struct
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qemu_probe as probe


EXPLORED = 0x556410
FOG = 0x545190
TREE = 0x544d10
SPELL = 0x545610
SPELL_RESET = 0x4b3c2c
SIZE = 0x480
SPELL_SIZE = 0x10e00
SPELL_RESET_SIZE = 0xb400
RESULT = 0x3f0000
THING_MAP = 0x4f1f28
CELL_CACHE = 0x4b9c1c
SURFACE, VTABLE = 0x3f1000, 0x3f1100
PIXELS, PITCH = 0x3f2000, 0x80


def emit(address, size):
    return f"movl ${address},%esi\nmovl ${size},%ecx\nmovw $0xe9,%dx\nrep outsb\n"


def call(address, eax=0, edx=0, ebx=0, ecx=0):
    return f"""
        movl ${eax},%eax
        movl ${edx},%edx
        movl ${ebx},%ebx
        movl ${ecx},%ecx
        movl ${address},%esi
        call *%esi
    """


def result():
    return f"movl %eax,{RESULT}\n" + emit(RESULT, 4)


def check_coarse_maps():
    for address in (EXPLORED, FOG):
        probe.put(address - 1, b"\x5b" + b"\xa5" * SIZE + b"\xe7")
    body = call(0x42a1bc) + call(0x42a42c)
    body += emit(EXPLORED - 1, SIZE + 2) + emit(FOG - 1, SIZE + 2)
    body += call(0x42a170, 31, 0) + call(0x42a170, 32, 0) + call(0x42a170, 95, 95)
    # Record the queries before and after clearing the fog bit at (32, 0).
    body += call(0x42a4dc, 32, 0)
    queries = ((0x42a0d8, 31, 0, 1), (0x42a0d8, 32, 0, 0x80000000),
               (0x42a0d8, 95, 95, 1), (0x42a0d8, 95, 94, 0),
               (0x42a494, 31, 0, 1), (0x42a494, 32, 0, 0))
    for routine, x, y, _ in queries:
        body += call(routine, x, y) + result()
    body += call(0x42a120, 31, 0) + call(0x42a52c, 32, 0)
    body += call(0x42a0d8, 31, 0) + result() + call(0x42a494, 32, 0) + result()
    expected = (b"\x5b" + bytes(SIZE) + b"\xe7" +
                b"\x5b" + b"\xff" * SIZE + b"\xe7" +
                struct.pack("<8I", *(mask for _, _, _, mask in queries), 0, 0x80000000))
    if probe.run(body) != expected:
        raise SystemExit("FAIL explored and fog bitmap reference")
    print("PASS explored and fog resets, bounds, bit order and word masks")


def check_spell_maps():
    # The saved table has twelve slots. The periodic reset only covers the first eight.
    end = SPELL + SPELL_SIZE - 4
    probe.put(SPELL - 1, b"\x5b" + b"\xa5" * SPELL_SIZE + b"\xe7")
    probe.put(end, b"\xff" * 4)
    body = f"movb $0,{SPELL_RESET}\n" + call(0x42aa64)
    body += emit(SPELL - 1, SPELL_SIZE + 2) + emit(SPELL_RESET, 1)
    # Clear each plane at a separate x in slot 0 and one cell in slot 11.
    for plane, x in enumerate((31, 32, 33, 34, 35), 1):
        body += call(0x42ac58, 0, plane, x, 0)
    body += call(0x42ac58, 0, 1, 35, 0)
    body += call(0x42ac58, 7, 5, 95, 95)
    body += call(0x42ac58, 11, 5, 95, 95)
    body += emit(end, 4) + emit(SPELL_RESET, 1)
    for tier, x in enumerate((30, 31, 32, 33, 34, 35)):
        body += call(0x42aa9c, 0, tier, x, 0) + result()
        body += call(0x42aa9c, 0, tier + 1, x, 0) + result()
    for player, tier in ((11, 5), (7, 5), (10, 5), (11, 0), (-1, 0), (11, 32), (11, 16)):
        body += call(0x42aa9c, player, tier, 95, 95) + result()
    # Setting the flag skips a reset and preserves the marked bit.
    last_reset = SPELL + SPELL_RESET_SIZE - 4
    body += f"movb $1,{SPELL_RESET}\n" + call(0x42aa64) + emit(last_reset, 4)
    body += f"movb $0,{SPELL_RESET}\n" + call(0x42aa64) + emit(last_reset, 4) + emit(end, 4)
    body += emit(SPELL_RESET, 1)
    expected = (b"\x5b" + b"\xff" * SPELL_RESET_SIZE +
                b"\xa5" * (SPELL_SIZE - SPELL_RESET_SIZE - 4) + b"\xff" * 4 + b"\xe7\x01" +
                struct.pack("<IB", 0xfffffffe, 0) +
                struct.pack("<19I", 1, 0, 2, 0, 4, 0, 8, 0, 16, 0, 32, 0,
                            32, 32, 0, 1, 0, 1, 0) +
                struct.pack("<IIIB", 0xfffffffe, 0xffffffff, 0xfffffffe, 1))
    if probe.run(body) != expected:
        raise SystemExit("FAIL per-player spell bitmap reference")
    print("PASS spell reset latch, player stride, all five planes and query masks")


def install_minimap(trace=True):
    lock, unlock, redraw = 0x3f1200, 0x3f1240, 0x3f1280
    lock_marker = "movb $0x4c,%al\noutb %al,$0xe9" if trace else ""
    unlock_marker = "movb $0x55,%al\noutb %al,$0xe9" if trace else ""
    probe.put(SURFACE, struct.pack("<I", VTABLE))
    probe.put(VTABLE + 0x64, struct.pack("<I", lock))
    probe.put(VTABLE + 0x80, struct.pack("<I", unlock))
    probe.put(lock, probe.assemble(f"""
        movl 12(%esp),%eax
        movl ${PIXELS},0x24(%eax)
        movl ${PITCH},0x10(%eax)
        {lock_marker}
        xorl %eax,%eax
        ret $20
    """))
    probe.put(unlock, probe.assemble(f"""
        {unlock_marker}
        xorl %eax,%eax
        ret $8
    """))
    if not trace:
        return
    probe.put(redraw, probe.assemble(f"""
        pushal
        movl %eax,{RESULT}
        movl %edx,{RESULT + 4}
        imull $192,%edx,%edx
        addl %eax,%edx
        movzwl {THING_MAP}(,%edx,2),%eax
        movl %eax,{RESULT + 8}
        {emit(RESULT, 12)}
        popal
        ret
    """))
    probe.jump(0x4185f0, redraw)


def check_row_reveal():
    install_minimap()
    probe.put(CELL_CACHE, bytes(500 * 4))  # empty cell cache for 0x47bc68
    probe.put(EXPLORED, bytes(SIZE))
    probe.put(EXPLORED + 5 * 12 + 4, struct.pack("<I", 0x80000000))
    probe.put(0x4da4e0, b"\x02")  # terrain entry 0 selects palette lookup index 2
    probe.put(PIXELS, b"\xa5" * (PITCH * 96))
    top = THING_MAP + 2 * (10 * 192 + 62)
    bottom = top + 2 * 192
    probe.put(top, struct.pack("<6H", 0x1123, 0x19ff, 0x412a, 0x4955, 0x0033, 0x0044))
    probe.put(bottom, struct.pack("<6H", 0x4030, 0x4810, 0, 0x1001, 0xe001, 0x1802))
    pixels = emit(PIXELS + 5 * PITCH + 30, 5)
    row = call(0x42a578, 5, 31, 33, 0)
    body = f"movl ${SURFACE},0x54252c\n" + call(0x42a42c) + call(0x4216fc) + pixels
    body += row + pixels + emit(top, 12) + emit(bottom, 12)
    body += emit(EXPLORED + 5 * 12, 12) + emit(FOG + 5 * 12, 12)
    # The second reveal should produce no callbacks or changes to the sampled pixels.
    body += row + pixels + call(0x4216fc) + pixels
    def redraw(x, y, word):
        return struct.pack("<III", x, y, word)

    expected = (b"LU\x00\x00\xe2\x00\x00" + b"LU" +
                redraw(62, 10, 0x2123) + redraw(62, 11, 0x5030) +
                redraw(63, 10, 0x29ff) + redraw(63, 11, 0x5810) +
                redraw(64, 10, 0x512a) + redraw(65, 10, 0x5955) + redraw(65, 11, 0x2001) +
                b"LU" + redraw(67, 11, 0x2802) + b"\x00\xe2\xe2\x00\x00" +
                struct.pack("<12H", 0x2123, 0x29ff, 0x512a, 0x5955, 0x0033, 0x0044,
                            0x5030, 0x5810, 0, 0x2001, 0xe001, 0x2802) +
                struct.pack("<6I", 1, 0xc0000000, 0, 0xfffffffe, 0x3fffffff, 0xffffffff) +
                b"\x00\xe2\xe2\x00\x00" + b"LU\x00\xe2\xe2\x00\x00")
    actual = probe.run(body)
    if actual != expected:
        raise SystemExit(f"FAIL sight row reference\nexpected {expected.hex()}\nobserved {actual.hex()}")
    print("PASS sight row terrain writes, redraw order and minimap before, during and after reveal")


def check_fog_row_masks():
    # Pre-explored rows isolate the fog writes. Off-span words in the dump start set.
    probe.put(EXPLORED, b"\xff" * SIZE)
    row = 6
    probe.put(TREE + row * 12, struct.pack("<4I", 1, 0x40000000, 0, 0x01000000))
    all_set = 0xffffffff
    cases = ((30, 31, 0, (0xfffffffc, all_set, all_set, all_set)),
             (30, 31, 1, (0xfffffffe, all_set, all_set, all_set)),
             (30, 31, 2, (0xfffffffd, all_set, all_set, all_set)),
             (31, 33, 0, (0xfffffffe, 0x3fffffff, all_set, all_set)),
             (31, 33, 1, (0xfffffffe, 0xbfffffff, all_set, all_set)),
             (31, 33, 2, (all_set, 0x7fffffff, all_set, all_set)),
             (31, 95, 0, (0xfffffffe, 0, 0, all_set)),
             (0, 95, 0, (0, 0, 0, 0)),
             (0, 95, 1, (0xfffffffe, 0xbfffffff, all_set, 0xfeffffff)),
             (0, 95, 2, (1, 0x40000000, 0, 0x01000000)))
    body = "".join(call(0x42a42c) + call(0x42a578, row, left, right, mode) +
                   emit(FOG + row * 12, 16) for left, right, mode, _ in cases)
    expected = b"".join(struct.pack("<4I", *words) for _, _, _, words in cases)
    actual = probe.run(body)
    if actual != expected:
        raise SystemExit(f"FAIL fog span masks\nexpected {expected.hex()}\nobserved {actual.hex()}")
    print("PASS all three fog modes, word-boundary spans and the full-row spill")


def check_reveal_all_boundary():
    probe.put(EXPLORED, b"\xff" * SIZE)
    probe.put(THING_MAP, bytes(0x12000))
    probe.put(SPELL, struct.pack("<II", 0x12345678, 0x87654321))
    body = call(0x42a42c) + call(0x42a450) + emit(FOG, SIZE + 8) + emit(EXPLORED, SIZE)
    expected = bytes(SIZE + 4) + struct.pack("<I", 0x87654321) + b"\xff" * SIZE
    if probe.run(body) != expected:
        raise SystemExit("FAIL reveal-all fog and neighboring spell word")
    print("PASS reveal-all clears fog and the first spell word, preserving the next spell word")


def check_row_cache():
    # x 31–33 in coarse row 5 covers fine x 62–67 on rows 10 and 11.
    probe.put(EXPLORED, b"\xff" * SIZE)
    probe.put(THING_MAP, bytes(0x12000))
    probe.put(CELL_CACHE, bytes(500 * 4))
    nodes = [0x3f6000 + 0x20 * i for i in range(8)]
    head, after_head, before_mid, mid, after_mid, miss, left, right = nodes

    def record(address, key, successor=0):
        probe.put(address, struct.pack("<5I", key, 0x1234, 0x5678, 0x9abc, successor))

    record(head, 11914, after_head)  # (62, 10)
    record(after_head, 1674)         # same bucket, outside the span
    record(before_mid, 463, mid)     # collision ahead of (67, 11)
    record(mid, 12875, after_mid)    # (67, 11)
    record(after_mid, 587)
    record(miss, 10)                 # collides with (64, 10), no matching node
    record(left, 11722)              # (61, 10)
    record(right, 13067)             # (68, 11)
    buckets = ((373, head), (70, before_mid), (221, miss), (401, left), (494, right))
    for bucket, pointer in buckets:
        probe.put(CELL_CACHE + 4 * bucket, struct.pack("<I", pointer))

    # These nodes are fixture memory. Record each free without reclaiming it.
    release = 0x3f1300
    original_free = probe.get(0x49a486, 5)
    probe.put(release, probe.assemble(f"""
        pushal
        movl %eax,{RESULT}
        {emit(RESULT, 4)}
        popal
        ret
    """))
    probe.jump(0x49a486, release)
    row = call(0x42a578, 5, 31, 33, 0)
    body = row + row + "".join(emit(CELL_CACHE + 4 * bucket, 4) for bucket, _ in buckets)
    body += emit(before_mid + 0x10, 4)
    try:
        actual = probe.run(body)
    finally:
        probe.put(0x49a486, original_free)
        probe.put(CELL_CACHE, bytes(500 * 4))
    expected = struct.pack("<8I", head, mid, after_head, before_mid, miss, left, right, after_mid)
    if actual != expected:
        raise SystemExit(f"FAIL sight row cache\nexpected {expected.hex()}\nobserved {actual.hex()}")
    print("PASS sight row evicts cache head and interior nodes and preserves colliding entries")


def seed_walking_unit(destination_x, prepared=True, index=1, y=10):
    thing = 0x5044a0 + 0x7c * index
    unit = 0x4ea7a0 + 0x78 * index
    waypoint = 0x3f6400 + 12 * (index - 1)
    record = bytearray(0x7c)
    record[1] = 2
    record[9] = 3        # start one animation tick before a step
    record[0x10] = 2     # walking
    record[0x18] = 1
    struct.pack_into("<Hhh", record, 2, index, 64, y)
    probe.put(thing, record)
    data = bytearray(0x78)
    struct.pack_into("<H", data, 0, index)
    if prepared:
        struct.pack_into("<II", data, 4, waypoint, waypoint)
        probe.put(waypoint, struct.pack("<HHII", destination_x, y, 0, 0))
    data[0x14:0x16] = b"\x02\x01"  # east, state 1
    data[0x1c:0x1f] = b"\x04\x00\x03"  # sight radius 4, spell plane 3
    struct.pack_into("<HH", data, 0x54, destination_x, y)
    probe.put(unit, data)
    probe.put(0x4b26d0, b"\x01\x00")
    probe.put(0x4b342c, b"\x01")
    probe.put(0x4b3ae4, bytes(4))  # empty event queue
    return thing, unit, waypoint


def check_routes():
    probe.put(THING_MAP, bytes(0x12000))
    cells = THING_MAP + 2 * (192 * 10 + 63)
    fixtures = (
        (0x0800, 66, ((65, 1, 4, 2), (65, 2, 5, 2), (65, 3, 6, 2), (65, 4, 7, 2),
                      (65, 5, 0, 2), (65, 0, 1, 2), (65, 1, 2, 2), (65, 2, 3, 2),
                      (66, 3, 4, 2), (66, 4, 5, 2), (66, 5, 6, 2), (66, 0, 7, 2),
                      (66, 1, 0, 2), (66, 1, 0, 2), (66, 1, 0, 2), (66, 0, 0, 2))),
        (0xe000, 73, ((64, 0, 1, 6), (64, 1, 2, 6), (64, 2, 3, 6), (64, 3, 4, 6),
                      (63, 4, 5, 6), (63, 5, 6, 6), (63, 0, 7, 6), (63, 1, 0, 6),
                      (63, 2, 1, 2), (63, 3, 2, 2), (63, 4, 3, 2), (64, 5, 4, 2))),
    )
    layout = struct.Struct("<HHBBBBII6H")
    for ground, goal, frames in fixtures:
        straight = ground == 0x0800
        thing, unit, waypoint = seed_walking_unit(goal, prepared=not straight)
        step = call(0x437b7c, thing, 1)
        snapshot = (emit(thing + 4, 6) + emit(unit + 0x14, 2) + emit(unit + 4, 8) +
                    emit(unit + 0x54, 4) + emit(cells, 8))
        probe.put(cells, struct.pack("<4H", 0, 0x0801, ground, 0x0800))
        build = ""
        if straight:
            source = (10 << 16) | 64
            destination = (10 << 16) | goal
            build = (
                call(0x416098, source + 1) + call(0x416098, destination) +
                call(0x443b78, 1, source, destination, 0x42da38) + result() +
                emit(unit + 4, 8) + f"""
                    movl {unit + 4},%esi
                    testl %esi,%esi
                    jz 1f
                    movl $4,%ecx
                    movw $0xe9,%dx
                    rep outsb
                    addl $4,%esi
                    movl $4,%ecx
                    rep outsb
                1:
                """
            )
        actual = probe.run(build + (step + snapshot) * len(frames), timeout=10)
        if straight:
            header = struct.Struct("<IIIHHI")
            if len(actual) != header.size + layout.size * len(frames):
                raise SystemExit("FAIL straight route construction: incomplete waypoint or tick dump")
            status, head, tail, x, y, next_node = header.unpack_from(actual)
            if not head or (status, tail, x, y, next_node) != (1, head, goal, 10, 0):
                raise SystemExit(f"FAIL straight route construction: "
                                 f"{(status, head, tail, x, y, next_node)}")
            waypoint = head
            actual = actual[header.size:]
        if len(actual) != layout.size * len(frames):
            raise SystemExit(f"FAIL route ground {ground:#06x}: incomplete tick dump")
        for tick, (x, action_frame, walk_frame, direction) in enumerate(frames, 1):
            occupancy = [0, 0x0800, ground, 0x0800]
            occupancy[x - 63] |= 1
            route_active = tick < 14
            route = waypoint if route_active else 0
            goal_x, goal_y = (goal, 10) if route_active else (255, 255)
            expected = (x, 10, action_frame, walk_frame, direction, int(tick < 15),
                        route, route, goal_x, goal_y, *occupancy)
            observed = layout.unpack_from(actual, layout.size * (tick - 1))
            if observed != expected:
                raise SystemExit(f"FAIL route ground {ground:#06x}, tick {tick}: "
                                 f"expected {expected}, observed {observed}")
    print("PASS straight route construction, arrival cleanup, blocked-cell reversal and occupancy")


def seed_detour_ground():
    probe.put(THING_MAP, bytes(0x12000))
    for y in range(7, 14):
        probe.put(THING_MAP + 2 * (192 * y + 61), b"\x00\x08" * 9)
    cells = THING_MAP + 2 * (192 * 10 + 63)
    probe.put(cells, struct.pack("<4H", 0x0800, 0x0801, 0xe000, 0x0800))
    refresh = "".join(call(0x416098, (y << 16) | x)
                      for y in range(7, 14) for x in range(61, 70))
    return cells, refresh


def check_detour():
    thing, unit, _ = seed_walking_unit(66, prepared=False)
    probe.put(unit + 0x59, b"\x04\x04")  # current and next walking animation
    cells, refresh = seed_detour_ground()
    source = (10 << 16) | 64
    destination = (10 << 16) | 66
    queue = 0x5e1dc0
    probe.put(queue, bytes(4))
    snapshot = (emit(unit + 4, 8) + emit(unit + 0x54, 4) +
                emit(thing + 4, 4) + emit(unit + 0x14, 2) +
                emit(cells, 8) + emit(cells - 2 * 192 + 4, 2))
    idle_tick = 23
    actual = probe.run(
        refresh + call(0x443b78, 1, source, destination, 0x42da38) + result() +
        emit(unit + 4, 8) + emit(unit + 0x23, 4) + f"""
            movl {queue},%esi
            testl %esi,%esi
            jz 1f
            movl $30,%ecx
            movw $0xe9,%dx
            rep outsb
        1:
        """ + call(0x47e004) + emit(queue, 4) + emit(unit + 0x23, 4) +
        emit(unit + 4, 8) + f"""
            movl {unit + 4},%ebx
            movl $2,%edi
        1:
            testl %ebx,%ebx
            jz 2f
            movl %ebx,%esi
            movl $4,%ecx
            movw $0xe9,%dx
            rep outsb
            addl $4,%esi
            movl $4,%ecx
            rep outsb
            movl 8(%ebx),%ebx
            decl %edi
            jnz 1b
        2:
        """ + (call(0x437b7c, thing, 1) + snapshot) * idle_tick, timeout=10,
    )
    request = struct.Struct("<4IH7I")
    solved = struct.Struct("<4IHHIHHI")
    frame = struct.Struct("<II4H2B5H")
    if len(actual) != request.size + solved.size + idle_tick * frame.size:
        raise SystemExit(f"FAIL detour request or solution: incomplete dump ({len(actual)} bytes)")
    if request.unpack_from(actual) != (0, 0, 0, 0x200000, 1, 64, 10, 66, 10, 0, 262, 0):
        raise SystemExit(f"FAIL detour request: {request.unpack_from(actual)}")
    queued, flags, head, tail, x1, y1, link, x2, y2, end = solved.unpack_from(actual, request.size)
    if not head or not tail or head == tail or (
        queued, flags, x1, y1, link, x2, y2, end
    ) != (0, 0, 65, 9, tail, 66, 10, 0):
        raise SystemExit(f"FAIL detour solution: {solved.unpack_from(actual, request.size)}")

    positions = ((63, 10), (64, 10), (65, 10), (66, 10), (65, 9))
    moves = {9: (65, 9), 17: (66, 10)}
    turns = {1: 6, 5: 1, 14: 3}
    position = (64, 10)
    direction = 2
    for tick, observed in enumerate(frame.iter_unpack(actual[request.size + solved.size:]), 1):
        position = moves.get(tick, position)
        direction = turns.get(tick, direction)
        occupancy = [0x0800, 0x0800, 0xe000, 0x0800, 0x0800]
        occupancy[positions.index(position)] |= 1
        route = (head, tail) if tick < 13 else (tail, tail) if tick < 22 else (0, 0)
        goal = (66, 10) if tick < 22 else (255, 255)
        expected = (*route, *goal, *position, direction, int(tick < idle_tick), *occupancy)
        if observed != expected:
            raise SystemExit(f"FAIL detour tick {tick}: expected {expected}, observed {observed}")
    print("PASS detour request, two-waypoint solution, occupancy, arrival and idle")


def check_enclosed_mover(fixed=False, invalid=False, repeated=False):
    thing, unit, _ = seed_walking_unit(66, prepared=False)
    _, refresh = seed_detour_ground()
    for y in range(9, 12):
        for x in range(63, 66):
            if (x, y) != (64, 10):
                probe.put(THING_MAP + 2*(192*y + x), b"\x00\xe0")
    probe.put(unit + 2, struct.pack("<H", 9))
    probe.put(unit + 35, struct.pack("<I", 0x1000))
    probe.put(unit + 40, b"\x01")
    if fixed:
        probe.put(THING_MAP + 2*1985, struct.pack("<H", 0xe002))
        probe.put(0x5044a0 + 124*2, bytes([1, 5]) + bytes(122))
        probe.put(unit + 84, struct.pack("<HH", 192 if invalid else 68, 10))
        probe.put(unit + 97, struct.pack("<II", 11 if repeated else 7, 123))
        probe.put(unit + 105, bytes(15))
    queue = 0x5e1dc0
    probe.put(queue, bytes(4))
    probe.put(0x6124a0, bytes(1))
    snapshot = (emit(unit + 2, 2) + emit(unit + 21, 1) + emit(unit + 40, 1) +
                emit(thing + 8, 2) + emit(queue, 4) + emit(unit + 4, 8) + emit(unit + 35, 4) +
                emit(thing + 16, 4) + emit(0x6124a0, 1))
    route = call(0x443b78, 1, (10 << 16) | 64, (10 << 16) | 66, 0x42da38)
    order = emit(unit + 84, 4) + emit(unit + 97, 23)
    data = probe.run(refresh + route + snapshot + call(0x47e004) + snapshot + order, timeout=10)
    before, after = struct.iter_unpack("<HBBH5IB", data[:-27])
    assert before[4] and before[:4] == (9, 1, 1, 0x300), before
    assert before[5:] == (0, 0, 0x201000, 2, 0), before
    if fixed:
        assert after == (9, 1, 1, 0x300, 0, 0, 0, 0x1000, 2, 2), after
        saved = (0,)*5 if repeated else (1, 9, 7, 123, 0xc03f if invalid else 1988)
        assert struct.unpack("<HHIIBHIII", data[-27:]) == (66, 10, 11, 1985, *saved)
        print("PASS original fixed obstacle, saved order", saved)
        return
    assert after == (0, 0, 0, 0x300, 0, 0, 0, 0, 0x80000, 1), after
    print("PASS original enclosed mover, failed search and route cancellation")


def route_allocation_events(body, unit):
    saved = {site:probe.get(site, 5) for site in (0x410572, 0x4105a8, 0x443981)}
    probe.put(0x410572, b"\xe8" + struct.pack("<i", 0x386900 - 0x410577))
    probe.put(0x386900, probe.assemble("""
        pushl %edi
        movl $0x49a397,%edi
        call *%edi
        popl %edi
        pushal
        movl %eax,0x388b00
    """ + emit(0x388b00, 4) + "popal\nret"))
    probe.jump(0x4105a8, 0x386a00)
    # The building branch frees its point directly through the CRT.
    probe.put(0x443981, b"\xe8" + struct.pack("<i", 0x386a00 - 0x443986))
    probe.put(0x386a00, probe.assemble("""
        pushal
        negl %eax
        movl %eax,0x388b00
    """ + emit(0x388b00, 4) + "popal\npushl $0x49a486\nret"))
    events = probe.run(body + emit(unit + 4, 8), timeout=10)
    for site, code in saved.items():
        probe.put(site, code)
    return [p for p, in struct.iter_unpack("<i", events[:-8])], struct.unpack("<II", events[-8:])


def route_allocations(body, unit):
    events, waypoints = route_allocation_events(body, unit)
    live = set()
    for ptr in events:
        if ptr > 0:
            assert ptr not in live
            live.add(ptr)
        elif ptr:
            live.remove(-ptr)
    return live, waypoints


def check_closed_turn(row):
    thing, unit, _ = seed_walking_unit(67, prepared=False)
    _, refresh = seed_detour_ground()
    for y in range(row - 1, row + 2):
        for x in range(64, 67):
            if (x, y) != (65, row):
                word = 0xe001 if (x, y) == (64, 10) else 0xe000
                probe.put(THING_MAP + 2 * (192 * y + x), struct.pack("<H", word))
    probe.put(thing + 16, bytes(1))
    probe.put(unit + 2, struct.pack("<H", 9))
    probe.put(unit + 35, struct.pack("<I", 0x1000))
    probe.put(unit + 40, b"\x01")
    probe.put(0x5e1dc0, bytes(4))
    probe.put(0x6124a0, bytes(1))
    body = refresh + call(0x443b78, 1, 0xa0040, 0xa0043, 0x42da38) + call(0x47e004)
    result = (emit(0x612490, 4) + emit(0x6124a0, 1) + emit(unit + 2, 2) +
              emit(unit + 21, 1) + emit(unit + 35, 4) + emit(thing + 16, 4) + emit(0x5e1dc0, 4))
    assert struct.unpack("<IBHBIII", probe.run(body + result, timeout=10)) == (1, 1, 0, 0, 0, 0x80000, 0)
    events, waypoints = route_allocation_events(body, unit)
    # Request, left head and first turn, right head and first turn.
    # A closed right turn also has the second left step at index 5.
    count = 5 if row == 9 else 6
    nodes = events[:count]
    assert min(nodes) > 0 and len(set(nodes)) == count
    left = [nodes[1], nodes[2]] + nodes[5:]
    freed = [left[-1], *left, nodes[3], nodes[4]]
    assert events[count:-3] == [-p for p in freed], events
    assert events[-3] > 0 and events[-2:] == [-events[-3], -nodes[0]]
    assert waypoints == (0, 0)
    print("PASS original closed turn", row, "pursuit cancelled and both chains released")


def check_sealed_destination(limit=False):
    thing, unit, _ = seed_walking_unit(68, prepared=False)
    cells, refresh = seed_detour_ground()
    probe.put(cells + 4, b"\x00\x08")
    if limit:
        probe.put(THING_MAP, b"\x00\x08" * (192 * 192))
        probe.put(cells + 2, b"\x01\x08")
        for y in range(4, 171):
            for x in range(67, 176):
                if x in (67, 175) or y in (4, 170):
                    probe.put(THING_MAP + 2*(192*y + x), b"\x00\xe0")
    else:
        for y in range(9, 12):
            for x in range(67, 70):
                if (x, y) != (68, 10):
                    probe.put(THING_MAP + 2*(192*y + x), b"\x00\xe0")
    probe.put(unit + 2, struct.pack("<H", 9))
    probe.put(unit + 35, struct.pack("<I", 0x1000))
    probe.put(unit + 40, b"\x01")
    probe.put(0x5e1dc0, bytes(4))
    route = call(0x443b78, 1, (10 << 16) | 64, (10 << 16) | 68, 0x42da38)
    data = probe.run(refresh + route + call(0x47e004) + emit(0x612490, 4) +
                     emit(0x6124a0, 1) + emit(unit + 2, 10) + emit(unit + 21, 1) +
                     emit(unit + 35, 4) + emit(thing + 16, 4) + emit(0x5e1dc0, 4) + f"""
        movl {unit + 4},%esi
        movl $12,%ecx
        movw $0xe9,%dx
        rep outsb
    """, timeout=10)
    count, status, target, head, tail, state, *rest = struct.unpack("<IBHIIB6I", data)
    assert (count, status) == ((513, 1) if limit else (52, 3)), (count, status)
    assert (target, state) == (9, 1) and head and head == tail
    assert rest == [0x1000, 2, 0, 0xa0042, 0, 0], rest
    live, (head, tail) = route_allocations(refresh + route + call(0x47e004), unit)
    assert head == tail and head in live and len(live) == (2 if limit else 1), live
    print("PASS original search limit, fallback waypoint and retained point" if limit else
          "PASS original enclosed destination, two searches and shortened route")


def check_exhausted_destinations():
    """0x441ae8 returns the current cell when the vertical span reaches both edges."""
    seed_walking_unit(68, prepared=False)
    probe.put(0x57cd90, bytes(24*192))
    probe.put(0x57f1ae, bytes(1))
    # 0x441c34 -> 0x440778, AX column, DX row, plain RET.
    site = 0x441c34
    original = probe.get(site, 5)
    probe.put(site, b"\xe8" + struct.pack("<i", 0x386800 - site - 5))
    probe.put(0x386800, probe.assemble("""
        pushfl
        pushal
        movw %ax,0x388c00
        movw %dx,0x388c02
    """ + emit(0x388c00, 4) + """
        popal
        popfl
        pushl $0x440778
        ret
    """))
    cases = [
        (96, 96, 7, 37055, 0xfa042495, 0, 13576),
        (1, 1, 3, 72963, 0x03ec1c43, 0xbf00bf, 26870),
        (0, 0, 3, 72965, 0x97484fe3, 0xbf00bf, 27011),
        (191, 191, 7, 72965, 0xe7b8b7af, 0, 27011),
        (190, 1, 5, 72963, 0x0653442e, 0xbf0000, 26870),
        (0, 100, 1, 30013, 0x884b42c8, 100, 14142),
    ]
    try:
        for x, y, direction, count, crc, point, distance in cases:
            # EAX goal, DL direction, BX mover, ECX source x, stack y, RET 4.
            data = probe.run(f"""
                pushl $10
                movl $64,%ecx
                movl $1,%ebx
                movl ${direction},%edx
                movl ${x + (y << 16)},%eax
                movl $0x441ae8,%esi
                call *%esi
                movl (%eax),%eax
                movl %eax,0x388c00
            """ + emit(0x388c00, 4) + emit(0x57f1a4, 4), timeout=10)
            assert len(data) == 4*count + 8 and zlib.crc32(data[:-8]) == crc, (x, y)
            assert struct.unpack("<II", data[-8:]) == (point, distance), (x, y)
    finally:
        probe.put(site, original)
    print("PASS original exhausted destination search, six complete visit sequences")


def seed_building():
    """Subtype 2 at (66,8) with a three by three footprint and door at (67,10)."""
    thing, unit, _ = seed_walking_unit(66, prepared=False)
    cells, refresh = seed_detour_ground()
    probe.put(thing, bytes([12]))
    probe.put(cells + 4, b"\x00\x08")
    probe.put(0x5044a0 + 124*2, struct.pack("<BBHHH", 2, 1, 1, 66, 8) + bytes(116))
    for y in range(8, 11):
        for x in range(66, 69):
            probe.put(THING_MAP + 2*(192*y+x), b"\x02\xe0")
    probe.put(0x5e1dc0, bytes(4))
    probe.put(0x57f1a4, bytes(4))
    return unit, refresh


def check_blocked_entrance():
    unit, refresh = seed_building()
    for below_open, point, distance in [(True, 0xb0043, 0), (False, 0xc0044, 141)]:
        probe.put(THING_MAP + 2*(192*11+67), b"\x00\x08" if below_open else b"\x00\xe0")
        for caller in (0x443b78, 0x4433ac):
            body = refresh + call(caller, 1, 0xa0040, 0x80042, 0x42da38)
            data = probe.run(body + "movl %eax,0x388c00\n" + emit(0x388c00, 4) +
                             emit(0x5e1dc0, 4) + emit(unit + 4, 8) + emit(0x57f1a4, 4) +
                             emit(unit + 35, 4) + f"""
                movl {unit+4},%esi
                movl $12,%ecx
                movw $0xe9,%dx
                rep outsb
            """, timeout=10)
            ready, queue, head, tail, *rest = struct.unpack("<9I", data)
            assert ready == 1 and not queue and head and head == tail
            assert rest == [distance, 0, point, 0, 0], rest
            live, installed = route_allocations(body, unit)
            assert installed == (head, tail) and head in live
            assert len(live) == (2 if caller == 0x443b78 else 1), live
    print("PASS original blocked building entrance, south cell, ring fallback and point lifetime")


def check_building_exit():
    thing, unit, _ = seed_walking_unit(68, prepared=False)
    _, refresh = seed_detour_ground()
    probe.put(thing, bytes([12]))
    probe.put(thing + 14, struct.pack("<H", 2))
    probe.put(0x5044a0 + 248, struct.pack("<BBHHH", 2, 1, 1, 63, 9) + bytes(116))

    def cell(x, y, word):
        probe.put(THING_MAP + 2*(192*y+x), struct.pack("<H", word))

    for y in range(9, 12):
        for x in range(63, 66):
            cell(x, y, 0x801 if (x, y) == (64, 10) else 0xe002)
    for door, obstacle, expected in (
        (0x802, 0x800, [0xb0040, 0xc0044]),
        (0x802, 0xe000, [0xb0040, 0xc0041, 0xb0042, 0xc0044]),
        (0xe002, 0x800, []),
    ):
        cell(64, 11, door)
        cell(66, 12, obstacle)
        body = refresh + call(0x443b78, 1, 0xa0040, 0xc0044, 0x42da38)
        consume = call(0x47e004)
        data = probe.run(body + emit(0x5e1dc0, 4) + consume + emit(unit + 4, 8) +
                         emit(0x612498, 4) + emit(0x57f1a4, 4) + emit(unit + 35, 4) +
                         emit(thing + 16, 4) + f"""
            movl {unit+4},%ebx
        1:
            test %ebx,%ebx
            jz 2f
            movl %ebx,%esi
            movl $12,%ecx
            movw $0xe9,%dx
            rep outsb
            movl 8(%ebx),%ebx
            jmp 1b
        2:
        """, timeout=10)
        queue, head, tail, end, status, pending, flags = struct.unpack_from("<7I", data)
        assert queue and (end, status, pending, flags) == (0xc0044, 0, 0, 2 if expected else 0x80000)
        nodes = []
        addr = head
        for point, cost, after in struct.iter_unpack("<III", data[28:]):
            assert addr and not cost
            nodes.append((addr, point))
            addr = after
        assert not addr and tail == (nodes[-1][0] if nodes else 0)
        assert [p for _, p in nodes] == expected
        live, installed = route_allocations(body + consume, unit)
        assert installed == (head, tail) and live == {a for a, _ in nodes}
    print("PASS original building exits, straight route, detour and cancellation")


def check_open_entrance():
    unit, refresh = seed_building()
    probe.put(THING_MAP + 2*(192*10+67), b"\x02\x08")
    for interior in (False, True):
        probe.put(THING_MAP + 2*(192*9+67), b"\x02\x08" if interior else b"\x02\xe0")
        end = 0x90043 if interior else 0xa0043
        submit = refresh + call(0x443b78, 1, 0xa0040, 0x80042, 0x42da38)
        consume = call(0x47e004)
        data = probe.run(submit + emit(unit + 35, 4) + """
            movl 0x5e1dc0,%esi
            addl $10,%esi
            movl $8,%ecx
            movw $0xe9,%dx
            rep outsb
        """ + consume + emit(0x5e1dc0, 4) + emit(unit + 4, 8) + emit(0x612498, 4) +
            emit(0x57f1a4, 4) + emit(unit + 35, 4) + f"""
            movl {unit+4},%esi
            movl $12,%ecx
            movw $0xe9,%dx
            rep outsb
            movl {unit+8},%esi
            movl $12,%ecx
            rep outsb
        """, timeout=10)
        pending, x, y, queue, head, tail, *rest = struct.unpack("<15I", data)
        assert (pending, x, y, queue) == (0x200000, 67, end >> 16, 0)
        assert head and tail and head != tail
        assert rest == [end, 0, 0, 0xb0042, 0, tail, end, 0, 0], rest
        live, installed = route_allocations(submit + consume, unit)
        assert installed == (head, tail) and set(installed) <= live and len(live) == 3
    print("PASS original building entrance and interior, queued endpoints and installed routes")


def check_queued_destination(tie=False):
    goal = 66 if tie else 68
    destination = (10 << 16) | goal
    thing, unit, _ = seed_walking_unit(goal, prepared=False)
    _, refresh = seed_detour_ground()
    probe.put(0x5e1dc0, bytes(4))
    probe.put(0x612498, bytes(4))
    probe.put(unit + 84, struct.pack("<I", destination))
    submit = refresh + call(0x443b78, 1, 0xa0040, destination, 0x42da38)
    # Block the destination after submission, before the consumer runs.
    blocked = [(goal, 10)]
    if tie:
        blocked = [(x, y) for y in range(8, 13) for x in range(64, 69)
                   if (x, y) not in ((64, 10), (68, 10))]
    consume = "".join(f"movw $0xe000,{THING_MAP + 2*(192*y+x)}\n" +
                      call(0x416098, x + (y << 16)) for x, y in blocked) + call(0x47e004)
    data = probe.run(submit + emit(0x5e1dc0, 4) + consume + emit(0x5e1dc0, 4) +
                     emit(unit + 4, 8) + emit(unit + 84, 4) + emit(0x57f1a4, 4) +
                     emit(0x612498, 4) + emit(thing + 16, 4) + emit(unit + 35, 4) + f"""
        movl {unit + 4},%ebx
        movl $2,%edi
    1:
        testl %ebx,%ebx
        jz 2f
        movl %ebx,%esi
        movl $12,%ecx
        movw $0xe9,%dx
        rep outsb
        movl 8(%ebx),%ebx
        decl %edi
        jnz 1b
    2:
    """, timeout=10)
    if tie:
        request, *rest = struct.unpack("<9I", data)
        assert request and rest == [0, 0, 0, destination, 200, 0, 0x80000, 0], rest
        assert route_allocations(submit + consume, unit) == (set(), (0, 0))
        print("PASS original queued destination rejects equal distance")
        return
    request, pending, head, tail, *rest = struct.unpack("<15I", data)
    assert request and not pending and head and tail and head != tail
    assert rest == [0xa0044, 100, 0xa0043, 2, 0, 0x90041, 0, tail, 0xa0043, 0, 0], rest
    live, installed = route_allocations(submit + consume, unit)
    assert live == set(installed) == {head, tail}, live
    print("PASS original queued destination becomes blocked, shortened detour and cleanup")


def check_edge_detours():
    for y in (0, 1, 190, 191):
        _, unit, _ = seed_walking_unit(67, prepared=False, y=y)
        probe.put(THING_MAP, bytes(0x12000))
        rows = range(max(0, y-3), min(192, y+4))
        for row in rows:
            probe.put(THING_MAP + 2*(192*row+61), b"\x00\x08"*9)
        probe.put(THING_MAP + 2*(192*y+64), struct.pack("<HHH", 0x801, 0xe000, 0xe000))
        if y in (1, 190):
            rim = 0 if y == 1 else 191
            probe.put(THING_MAP + 2*(192*rim+66), b"\x00\xe0")
        refresh = "".join(call(0x416098, (row << 16) | x) for row in rows for x in range(61, 70))
        goal = (y << 16) | 67
        body = refresh + call(0x443b78, 1, (y << 16) | 64, goal, 0x42da38) + call(0x47e004)
        data = probe.run(body + emit(0x612490, 4) + emit(unit + 4, 8) + f"""
            movl {unit+4},%esi
            movl $12,%ecx
            movw $0xe9,%dx
            rep outsb
            movl {unit+8},%esi
            movl $12,%ecx
            rep outsb
        """, timeout=10)
        count, head, tail, first, cost, link, last, cost2, end = struct.unpack("<9I", data)
        turn = ((y + (1 if y < 2 else -1)) << 16) | 66
        assert count == 3 and head and tail and head != tail
        assert (first, cost, link, last, cost2, end) == (turn, 0, tail, goal, 0, 0)
        live, installed = route_allocations(body, unit)
        assert installed == (head, tail) and live == {head, tail}
    print("PASS original map edge detours, initial and later turns on both sides")


def check_successive_obstacles(label=0):
    _, unit, _ = seed_walking_unit(68, prepared=False)
    cells, refresh = seed_detour_ground()
    # Keep (66,10) open between two blocked cells at x=65 and x=67.
    probe.put(cells + 8, b"\x00\xe0")
    probe.put(0x5e1dc0, bytes(4))
    route = call(0x443b78, 1, (10 << 16) | 64, (10 << 16) | 68, 0x42da38)
    # 0x484150 calls 0x483920 with AX mover, EDX in/out cell,
    # EBX destination and ECX obstacle component. Sample both cell values.
    component_call = probe.get(0x484150, 5)
    for x, value in ((65, int(bool(label))), (67, label)):
        probe.put(0x5e1dd0 + 4*(192*10+x), struct.pack("<I", value))
    probe.put(0x484150, b"\xe8" + struct.pack("<i", 0x386700 - 0x484155))
    probe.put(0x386700, probe.assemble("""
        pushal
        movl %edx,%esi
        movl $4,%ecx
        movw $0xe9,%dx
        rep outsb
        popal
        pushl %edx
        pushl %edi
        movl $0x483920,%edi
        call *%edi
        popl %edi
        pushal
        movl 32(%esp),%esi
        movl $4,%ecx
        movw $0xe9,%dx
        rep outsb
        popal
        addl $4,%esp
        ret
    """))
    original = probe.get(0x484565, 5)
    # 0x484565 calls 0x4835a0 with AX mover, EDX and EBX pairs, plain RET.
    probe.put(0x484565, b"\xe8" + struct.pack("<i", 0x386800 - 0x48456a))
    probe.put(0x386800, probe.assemble("""
        pushl %edi
        movl $0x4835a0,%edi
        call *%edi
        popl %edi
        pushal
        movl %eax,%ebp
        movl $2,%edi
    1:
        movl (%ebp),%ebx
    2:
        testl %ebx,%ebx
        jz 3f
        movl %ebx,%esi
        movl $8,%ecx
        movw $0xe9,%dx
        rep outsb
        movl 8(%ebx),%ebx
        jmp 2b
    3:
        xorl %eax,%eax
        outb %al,$0xe9
        addl $8,%ebp
        decl %edi
        jnz 1b
        popal
        ret
    """))
    data = probe.run(refresh + route + call(0x47e004) + emit(0x612490, 4) + emit(unit + 4, 8) + f"""
        movl {unit + 4},%ebx
        movl $2,%edi
    1:
        testl %ebx,%ebx
        jz 2f
        movl %ebx,%esi
        movl $12,%ecx
        movw $0xe9,%dx
        rep outsb
        movl 8(%ebx),%ebx
        decl %edi
        jnz 1b
    2:
    """, timeout=10)
    probe.put(0x484565, original)
    probe.put(0x484150, component_call)
    # A repeated component leaves the second merged chain empty.
    shared = label == 1
    exits = struct.pack("<4I", 0xa0042, 0xa0044 if shared else 0xa0042,
                        0xa0044, 0xa0044) if label else b""
    chain = struct.pack("<6IB", 0xa0040, 0, 0x90043, 341, 0xa0044, 482, 0)
    assert data[:-36] == exits + chain + (b"\0" if shared else chain), data.hex()
    assert struct.unpack_from("<I", data, len(data)-36)[0] == (12 if shared else 4)
    head, tail, first, cost1, link, last, cost2, end = struct.unpack("<8I", data[-32:])
    assert head and tail and head != tail and link == tail and end == 0
    assert (first, cost1, last, cost2) == (0x90043, 0, 0xa0044, 0)
    # Repeat without the merge hook. Record the pointers returned by malloc
    # and passed to free, including reuse by the guest's CRT stand-in.
    live, installed = route_allocations(refresh + route + call(0x47e004), unit)
    assert live == set(installed) == {head, tail}, live
    for x in (65, 67):
        probe.put(0x5e1dd0 + 4*(192*10+x), bytes(4))
    print("PASS successive obstacles, component labels", (int(bool(label)), label),
          "exits, search count, merged chains, installed waypoints and cleanup")


def check_prepend():
    _, unit, _ = seed_walking_unit(67, prepared=False)
    # Allocate in WW.EXE so the callback can free duplicate waypoints.
    cases = (
        ((66,67), (66,67)),
        ((66,68), (66,67)),
        ((67,69), (66,67)),
        ((64,67), (66,67)),
        ((64,66), (64,66,67)),
        ((62,63), (62,63,64,66,67)),
        ((), (62,63,64,66,67)),
    )
    run = ""
    for incoming, expected in cases:
        run += f"movl $0,{RESULT}\n"
        for x in reversed(incoming):
            run += call(0x4403d0, (10 << 16) | x)
            run += f"movl {RESULT},%edx\nmovl %edx,8(%eax)\nmovl %eax,{RESULT}\n"
        # 0x42dacc, AX thing and EDX chain, plain RET.
        run += f"""
            movl $1,%eax
            movl {RESULT},%edx
            movl $0x42dacc,%esi
            call *%esi
            movl {unit+4},%eax
            movl ${RESULT},%edi
            movl ${len(expected)},%ecx
        1:
            movl (%eax),%ebx
            movl %eax,%edx
            movl 8(%eax),%eax
            movl %ebx,(%edi)
            addl $4,%edi
            loop 1b
            movl %eax,(%edi)
            xorl {unit+8},%edx
            movl %edx,4(%edi)
        """ + emit(RESULT, 4*len(expected) + 8)
    data = probe.run(run, timeout=10)
    expected = b"".join(struct.pack("<I", (10 << 16) | x) if x else bytes(4)
                        for _, chain in cases for x in (*chain,0,0))
    assert data == expected, data.hex()
    print("PASS waypoint prepend, duplicate endpoints, shared head and retained suffix")


def check_detour_queue():
    queue = 0x5e1dc0
    probe.put(queue, bytes(4))
    probe.put(THING_MAP, bytes(0x12000))
    refresh = ""
    units = []
    for index, y in enumerate((10, 20, 30), 1):
        _, unit, _ = seed_walking_unit(66, prepared=False, index=index, y=y)
        units.append(unit)
        for row in range(y - 2, y + 3):
            probe.put(THING_MAP + 2 * (192 * row + 61), b"\x00\x08" * 9)
            refresh += "".join(call(0x416098, (row << 16) | x) for x in range(61, 70))
        probe.put(THING_MAP + 2 * (192 * y + 64), struct.pack("<2H", 0x0800 | index, 0xe000))
    probe.put(units[0] + 0x15, b"\x00")  # idle, so this unit has lower priority

    queue_snapshot = f"""
        movl {queue},%ebx
        movl $3,%edi
    1:
        testl %ebx,%ebx
        jz 2f
        movl %ebx,{RESULT}
    """ + emit(RESULT, 4) + """
        movl %ebx,%esi
        movl $30,%ecx
        movw $0xe9,%dx
        rep outsb
        movl 0x1a(%ebx),%ebx
        decl %edi
        jnz 1b
    2:
        movl %ebx,%eax
    """ + result()
    unit_snapshot = ""
    for unit in units:
        unit_snapshot += emit(unit + 0x23, 4) + f"""
            xorl %eax,%eax
            movl {unit + 8},%ebx
            testl %ebx,%ebx
            jz 1f
            movl (%ebx),%eax
        1:
        """ + result()
    snapshot = queue_snapshot + unit_snapshot
    enqueue = "".join(call(0x443b78, index, (y << 16) | 64, (y << 16) | 66, 0x42da38)
                      for index, y in enumerate((10, 20, 30), 1))
    consume = call(0x47e004) + snapshot
    update = f"movw $67,{units[2] + 0x54}\n" + call(
        0x443b78, 3, (30 << 16) | 64, (30 << 16) | 67, 0x42da38)
    actual = probe.run(refresh + enqueue + snapshot + consume + update + snapshot +
                       consume + consume, timeout=10)

    pending = 0x200000
    tail1, tail2, tail3 = (10 << 16) | 66, (20 << 16) | 66, (30 << 16) | 67
    frames = (
        (((2, 66, 262), (3, 66, 262), (1, 66, 7)), (pending, 0, pending, 0, pending, 0)),
        (((3, 66, 312), (1, 66, 57)), (pending, 0, 0, tail2, pending, 0)),
        (((3, 67, 312), (1, 66, 57)), (pending, 0, 0, tail2, pending, 0)),
        (((1, 66, 107),), (pending, 0, 0, tail2, 0, tail3)),
        ((), (0, tail1, 0, tail2, 0, tail3)),
    )
    record = struct.Struct("<IH7I")
    state = struct.Struct("<7I")
    if len(actual) != sum(len(records) * record.size + state.size for records, _ in frames):
        raise SystemExit(f"FAIL detour queue: unexpected dump size {len(actual)}")
    addresses = {}
    offset = 0
    for step, (records, units_state) in enumerate(frames, 1):
        next_address = None
        for index, goal, priority in records:
            address, thing, x, y, dest_x, dest_y, mode, rank, link = record.unpack_from(actual, offset)
            expected = (index, 64, index * 10, goal, index * 10, 0, priority)
            if (thing, x, y, dest_x, dest_y, mode, rank) != expected:
                raise SystemExit(f"FAIL detour queue step {step}: "
                                 f"{(thing, x, y, dest_x, dest_y, mode, rank)} != {expected}")
            if not address or address != addresses.setdefault(index, address) or (
                next_address is not None and next_address != address
            ):
                raise SystemExit(f"FAIL detour queue step {step}: request {index} address or link")
            next_address = link
            offset += record.size
        observed_state = state.unpack_from(actual, offset)
        if next_address or observed_state != (0, *units_state):
            raise SystemExit(f"FAIL detour queue step {step}: unit or queue state {observed_state}")
        offset += state.size
    print("PASS detour queue priority, ties, aging, duplicate goals and one solution per call")


def check_unit_sight():
    install_minimap()
    probe.put(CELL_CACHE, bytes(500 * 4))
    probe.put(THING_MAP, bytes(0x12000))
    probe.put(TREE, b"\xff" * SIZE)
    probe.put(EXPLORED, bytes(SIZE))
    probe.put(PIXELS, bytes(PITCH * 96))
    probe.put(0x4da4e0, b"\x02")  # base set index for terrain word zero
    thing, _, _ = seed_walking_unit(66)
    start_cell = THING_MAP + 2 * (192 * 10 + 64)
    probe.put(start_cell, struct.pack("<3H", 0x0801, 0x0800, 0x0800))

    def sight_snapshot(slot):
        spell = SPELL + 0x1680 * slot + 0x900
        return (call(0x42a42c) + f"movb $0,{SPELL_RESET}\n" + call(0x42aa64) +
                call(0x4293ec) + emit(EXPLORED, SIZE) + emit(FOG, SIZE) +
                emit(spell, SIZE) + emit(PIXELS, PITCH * 96))

    body = f"movl ${SURFACE},0x54252c\n" + sight_snapshot(0)
    occupancy = emit(thing + 4, 4) + emit(start_cell, 6)
    step = call(0x437b7c, thing, 1)
    body += step + occupancy + sight_snapshot(0)
    body += step * 8 + occupancy + sight_snapshot(0)
    body += f"movw $68,{thing + 4}\nmovb $2,{thing + 0x18}\n" + sight_snapshot(1)
    body += f"movb $0x20,{thing + 0x10}\n" + sight_snapshot(1)

    def span(center):
        return {(x, y) for y, half_width in ((3, 1), (4, 2), (5, 2), (6, 2), (7, 1))
                for x in range(center - half_width, center + half_width + 1)}

    def bitmap(cells, active_low=False):
        words = [0xffffffff if active_low else 0] * (SIZE // 4)
        for x, y in cells:
            words[3 * y + x // 32] ^= 1 << (31 - x % 32)
        return struct.pack("<288I", *words)

    def expected_snapshot(explored, visible, spell, newly_explored):
        pixels = bytearray(PITCH * 96)
        for x, y in explored:
            pixels[y * PITCH + x] = 0xe2
        return (b"LU" * newly_explored + bitmap(explored) + bitmap(visible, active_low=True) +
                bitmap(spell, active_low=True) + pixels)

    first, second, other_player = (span(center) for center in (32, 33, 34))
    explored = first | second
    expected = (expected_snapshot(first, first, first, 21) +
                struct.pack("<5H", 65, 10, 0x0800, 0x0801, 0x0800) +
                expected_snapshot(first, first, first, 0) +
                struct.pack("<5H", 66, 10, 0x0800, 0x0800, 0x0801) +
                expected_snapshot(explored, second, second, 5) +
                expected_snapshot(explored, set(), other_player, 0) +
                expected_snapshot(explored, set(), set(), 0))
    actual = probe.run(body, timeout=10)
    if actual != expected:
        mismatch = next((i for i, (a, b) in enumerate(zip(actual, expected)) if a != b),
                        min(len(actual), len(expected)))
        raise SystemExit(f"FAIL unit sight dispatcher at byte {mismatch:#x}")
    print("PASS original cell commits and live-list sight, including opposing and off-map units")


def check_frame_detour(minimap_grid=False):
    thing, unit, _ = seed_walking_unit(66, prepared=False)
    cells, refresh = seed_detour_ground()
    probe.put(thing + 9, b"\x00")
    probe.put(thing + 0x10, b"\x81")  # selected and eligible for the ground order
    probe.put(unit + 0x15, b"\x00")  # idle
    probe.put(unit + 0x1d, b"\x07")  # unit update derives animation 4 at this speed
    probe.put(unit + 0x54, struct.pack("<2H", 255, 255))
    probe.put(unit + 0x59, b"\x04\x04")
    probe.put(EXPLORED, bytes(SIZE))
    probe.put(FOG, b"\xff" * SIZE)
    probe.put(SPELL, b"\xff" * SPELL_SIZE)
    probe.put(CELL_CACHE, bytes(500 * 4))
    probe.put(0x4d5b78, bytes(0x4800))
    probe.put(0x4da4e0, b"\x02")
    probe.put(PIXELS, b"\xa5" * (PITCH * 96))

    # Renderer queue pointers set at 0x41f39b–0x41f3b0. Keep queue creation and traversal.
    for address, value in (
        (0x54252c, SURFACE), (0x5425ac, 0x4e77e8), (0x5425b0, 0x4c4238),
        (0x5424b0, 0x4c2dc0), (0x5424b4, 0x4da4f8), (0x4b48c0, 0x4227fc),
        (0x4b66e8, 0xffffffff), (0x4b66ec, 0), (0x4b6e84, 0), (0x4b2648, 0),
        (0x4b2744, 0), (0x542530, 0), (0x4c29ec, 0), (0x5e1dc0, 0),
        (0x4ba4b4, 1),  # execute local commands immediately
        (0x4b25a4, 0x41fd58), (0x4c2bf4, 0),  # in-game handler, windowed input
    ):
        probe.put(address, struct.pack("<I", value))
    for address in (0x4b2663, 0x4b2666, 0x4b76b5, 0x5440dd):
        probe.put(address, bytes(1))
    probe.put(0x4b266f, b"\x01")  # run the world update
    probe.put(0x4b26ca, bytes(2))
    probe.put(0x4b60ee, bytes(2))
    probe.put(0x4b2640, struct.pack("<H", 1))  # head of selection list
    probe.put(0x4b274c, struct.pack("<H", 1))  # primary selection
    probe.put(0x5440e2, b"\x00\x1e\x00\x3c")  # coarse and fine camera origin
    probe.put(0x4c2c24, b"\x01")  # active window
    pixel = (156, 252)
    probe.put(0x4c2c25, struct.pack("<2H", *pixel))
    clicked = (pixel[1] << 16) | pixel[0]
    display_returns = {
        0x414a54: b"\xc2\x04\x00",  # clip region display call, pops one dword
        0x41468c: b"\xc2\x04\x00",  # fill region, pops one dword
        0x41af08: b"\xc3", 0x414588: b"\xc3",  # render, present
        0x41b868: b"\xc3", 0x4227fc: b"\xc3",  # hover notice, render callback
        0x4185f0: b"\xc3",  # terrain redraw
    }
    originals = {address: probe.get(address, len(code)) for address, code in display_returns.items()}
    queue = 0x5e1dc0
    snapshot = (emit(0x542530, 4) + emit(0x4b2744, 4) + emit(0x5440dd, 1) +
                emit(cells, 8) + emit(cells - 2 * 192 + 4, 2) +
                emit(EXPLORED + 5 * 12 + 4, 4) + emit(FOG + 5 * 12 + 4, 4) +
                emit(queue, 4) + emit(unit + 4, 8) + emit(unit + 0x23, 4) +
                emit(thing + 4, 6) + emit(unit + 0x14, 2) + emit(unit + 0x54, 4) +
                emit(PIXELS + 5 * PITCH + 31, 6))
    def window_message(message, wparam=0, lparam=0):
        return f"pushl ${lparam}\npushl ${wparam}\npushl ${message}\npushl $0\n" + call(0x414eec)

    frame = "addl $80,0x4c29ec\n" + call(0x41fd58, 0x1401) + snapshot
    click = (window_message(0x201, 1, clicked) + result() +
             emit(0x4b33c4, 4) + emit(queue, 4) + emit(unit + 0x54, 4) +
             window_message(0x202, 0, clicked) + result() + emit(0x4b33c4, 4) + f"""
                 movl {queue},%esi
                 testl %esi,%esi
                 jz 1f
                 movl $30,%ecx
                 movw $0xe9,%dx
                 rep outsb
             1:
             """)
    count = 32
    # Use the original full renderer on both sides of the frame that adds new sight.
    # Dump incremental pixels first, then the same surface after the full redraw.
    draw_frames = (14, 15)
    surface_bytes = PITCH * 96
    redraw = (emit(PIXELS, surface_bytes) + call(0x4216fc) + emit(PIXELS, surface_bytes) +
              emit(EXPLORED, SIZE))
    frames = "".join(frame + (redraw if tick in draw_frames else "")
                     for tick in range(1, count + 1))
    try:
        install_minimap(trace=False)
        for address, code in display_returns.items():
            probe.put(address, code)
        actual = probe.run(refresh + call(0x4216fc) + click + snapshot + frames, timeout=10, stubs={
            "timeGetTime": "movl 0x4c29ec,%eax\nret",
            "GetKeyState": "xorl %eax,%eax\nret $4",
        })
    finally:
        for address, code in originals.items():
            probe.put(address, code)

    input_state = struct.Struct("<3I2H2IH7I")
    layout = struct.Struct("<IIB5H6IHH4BHH6s")
    if len(actual) != input_state.size + layout.size * (count + 1) + len(draw_frames) * (
        2 * surface_bytes + SIZE
    ):
        raise SystemExit(f"FAIL frame detour: unexpected dump size {len(actual)}")
    input_expected = (0, 1, 0, 255, 255, 0, 0, 1, 64, 10, 66, 10, 0, 7, 0)
    if input_state.unpack_from(actual) != input_expected:
        raise SystemExit(f"FAIL frame detour input: {input_state.unpack_from(actual)}")
    actual = actual[input_state.size:]
    request = layout.unpack_from(actual)[10]
    head, tail = layout.unpack_from(actual, layout.size)[11:13]
    if not request or not head or not tail or head == tail:
        raise SystemExit("FAIL frame detour: request or installed route missing")
    animation = (
        (0, 0, 2, 0), (0, 0, 3, 0), (1, 1, 1, 0), (2, 2, 1, 0), (3, 3, 1, 0),
        (4, 4, 1, 0), (5, 5, 1, 0), (0, 6, 1, 0), (1, 7, 1, 0), (2, 0, 1, 0),
        (2, 0, 1, 0), (3, 1, 3, 0), (4, 2, 3, 0), (5, 3, 3, 0), (0, 4, 3, 0),
        (1, 5, 3, 0), (2, 6, 3, 0), (3, 7, 3, 0), (4, 0, 3, 0), (4, 0, 3, 0),
    )
    position = (64, 10)
    positions = ((63, 10), (64, 10), (65, 10), (66, 10), (65, 9))
    moves = {6: (65, 9), 14: (66, 10)}
    offset = 0
    for tick in range(count + 1):
        observed = layout.unpack_from(actual, offset)
        offset += layout.size
        position = moves.get(tick, position)
        occupancy = [0x0800, 0x0800, 0xe000, 0x0800, 0x0800]
        occupancy[positions.index(position)] |= 1
        if 1 <= tick < 10:
            route = (head, tail)
        elif 10 <= tick < 19:
            route = (tail, tail)
        else:
            route = (0, 0)
        explored = 0 if tick == 0 else 0xe0000000 if tick < 15 else 0xf0000000
        goal = (66, 10) if tick < 19 else (255, 255)
        anim = animation[tick] if tick < len(animation) else (0, 0, 3, 0)
        pixels = (bytes(6) if tick == 0 else b"\xe2\x00\xe2\xe2\x00\x00" if tick < 15
                  else b"\xe2\x00\xe2\xe2\xe2\x00")
        expected = (tick, 80 * tick + 62 if tick else 0, 0, *occupancy,
                    explored, explored ^ 0xffffffff, request if tick == 0 else 0,
                    *route, 0x200000 if tick == 0 else 0, *position, *anim, *goal, pixels)
        if observed != expected:
            raise SystemExit(f"FAIL frame detour at tick {tick}: expected {expected}, observed {observed}")
        if tick in draw_frames:
            incremental = actual[offset:offset + surface_bytes]
            offset += surface_bytes
            full = actual[offset:offset + surface_bytes]
            offset += surface_bytes
            explored_map = actual[offset:offset + SIZE]
            offset += SIZE
            if incremental != full:
                raise SystemExit(f"FAIL frame detour minimap at tick {tick}: incremental and full pixels differ")
            if minimap_grid:
                words = [(i, f"{word:#010x}") for i, (word,) in
                         enumerate(struct.iter_unpack("<I", explored_map)) if word]
                print(f"Frame {tick}, explored words {words}, minimap CRC32 {zlib.crc32(full):#010x}")
    print("PASS 32 ground-click frames, route, occupancy, sight and minimap pixels")


if __name__ == "__main__":
    if sys.argv[1:] == ["--minimap-grid"]:
        check_frame_detour(minimap_grid=True)
        sys.exit(0)
    check_coarse_maps()
    check_spell_maps()
    check_row_reveal()
    check_fog_row_masks()
    check_reveal_all_boundary()
    check_row_cache()
    check_routes()
    check_detour()
    check_detour_queue()
    check_prepend()
    check_edge_detours()
    for label in (0, 1, 2):
        check_successive_obstacles(label)
    check_queued_destination()
    check_queued_destination(tie=True)
    check_exhausted_destinations()
    check_blocked_entrance()
    check_open_entrance()
    check_building_exit()
    check_enclosed_mover()
    check_enclosed_mover(fixed=True)
    check_enclosed_mover(fixed=True, invalid=True)
    check_enclosed_mover(fixed=True, repeated=True)
    for row in (9, 11):
        check_closed_turn(row)
    check_sealed_destination()
    check_sealed_destination(limit=True)
    check_unit_sight()
    check_frame_detour()
