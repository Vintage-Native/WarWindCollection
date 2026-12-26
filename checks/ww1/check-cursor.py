#!/usr/bin/env python3
"""Check the original window input, sprite hit lists and timed cursor resolver."""
from pathlib import Path
import runpy
import struct
import sys
import zlib


loaded = runpy.run_path(str(Path(__file__).with_name("check-loaded-move.py")))
probe, call, emit, poke, mouse = (loaded[k] for k in ("probe", "call", "emit", "poke", "click_message"))
FRAME = 0x542530
POSITION, CURSOR, ANIMATED = 0x4c2c25, 0x4c2c2d, 0x4c2d65
HIT_BANK, HIT_COUNTS, HIT_RECTS = 0x4b33ac, 0x4b33b0, 0x4c2de8
TRACE = 0x388600
CALL = struct.Struct("<5I")
SITES = ((0x41b8cb, 0x422598), (0x41b91e, 0x423e58), (0x41b978, 0x42a494), (0x41ba64, 0x44aea8),
         (0x41b9ea, 0x44c674))
MOUSE_STUB = f"movl 16(%esp),%eax\nmovl %eax,{TRACE}\nxorl %eax,%eax\nret $16"


def window_position(x, y):
    return mouse(0x200, 0, ((y & 0xffff) << 16) | (x & 0xffff))


def check_mouse_coordinates():
    cases = ((0, 601, 501, 601, 501), (1, 601, 501, 300, 250), (1, -3, -1, -1, 0),
             (1, -1, -3, 0, -1), (1, 1279, 959, 639, 479), (1, 1280, 960, 640, 480))
    for windowed, x, y, logical_x, logical_y in cases:
        client_rect = ((0x4c2bf4, windowed), (0x4c2bf0, 640), (0x4c2bec, 480),
                       (0x4c2110, 100), (0x4c2114, 200), (0x4c2118, 1380), (0x4c211c, 1160))
        body = "".join(poke(address, value, 4) for address, value in client_rect) + window_position(x, y)
        data = loaded["original"](0, ground_click=False, after_click=body,
                                  extra_snapshot=emit(POSITION, 4) + emit(TRACE, 4),
                                  extra_stubs={"DefWindowProcA": MOUSE_STUB})
        actual = struct.unpack_from("<4h", data, loaded["LAYOUT"].size)
        expected = (logical_x, logical_y, x, y)
        if actual != expected:
            raise SystemExit(f"FAIL mouse position ({x}, {y}) with windowed={windowed}: "
                             f"observed {actual!r}, expected {expected!r}")
    print("PASS fullscreen and scaled mouse coordinates, including negative and outer-edge values")


def check_window_cursor():
    stubs = {
        "DefWindowProcA": f"incl {TRACE + 8}\nmovl $73,%eax\nret $16",
        "SetCursor": f"incl {TRACE}\nmovl 4(%esp),%eax\nmovl %eax,{TRACE + 4}\nxorl %eax,%eax\nret $4",
    }
    for suppress, expected in ((0, (0, 0x1337, 1, 73)), (1, (1, 0, 0, 1))):
        setup = poke(0x4c2c0c, suppress, 4) + poke(TRACE, 0, 4) + poke(TRACE + 4, 0x1337, 4)
        setup += poke(TRACE + 8, 0, 4) + mouse(0x20, 0, 0) + f"movl %eax,{TRACE + 12}\n"
        data = loaded["original"](0, ground_click=False, after_click=setup, extra_snapshot=emit(TRACE, 16),
                                  extra_stubs=stubs)
        actual = struct.unpack_from("<4I", data, loaded["LAYOUT"].size)
        if actual != expected:
            raise SystemExit(f"FAIL native cursor suppression={suppress}: observed {actual!r}, expected {expected!r}")
    print("PASS WM_SETCURSOR default forwarding and null native cursor")


def check_hit_banks():
    # Records store y before x. Use real loaded things with owners 1 and 4.
    banks = (
        ((8, 20, 10, 40, 30),),
        ((8, 20, 10, 40, 30), (1, 20, 10, 40, 30), (5, 25, 15, 45, 35)),
    )
    body = ""
    for bank, records in enumerate(banks):
        body += poke(HIT_COUNTS + 4 * bank, len(records), 4)
        for entry, record in enumerate(records):
            address = HIT_RECTS + bank * 0xa00 + entry * 10
            body += "".join(poke(address + 2 * word, value, 2) for word, value in enumerate(record))
    cases = (
        (0, 10, 20, 0, 8), (0, 30, 40, 0, 8), (1, 10, 20, 0, 1), (1, 30, 40, 0, 5),
        (1, 35, 45, 0, 5), (1, 36, 45, 0, 0), (1, 35, 46, 0, 0), (1, 9, 20, 0, 0),
        (1, 15, 19, 0, 0), (1, 20, 30, 1, 8), (1, 20, 30, 4, 5), (0, 20, 30, 4, 0),
    )
    for bank, x, y, owner, _ in cases:
        body += (poke(HIT_BANK, bank, 4) + call(0x422598, x, y, owner) +
                 f"movw %ax,{TRACE}\n" + emit(TRACE, 2))
    out = loaded["original"](0, ground_click=False, extra_snapshot=body)
    start = loaded["LAYOUT"].size
    hits = struct.unpack_from(f"<{len(cases)}H", out, start)
    for (bank, x, y, owner, expected), actual in zip(cases, hits):
        if actual != expected:
            raise SystemExit(f"FAIL sprite hit bank {bank}, ({x}, {y}), owner filter {owner}: "
                             f"observed {actual}, expected {expected}")
    print("PASS sprite hit-bank selection, inclusive bounds, overlap order and owner filter")


def check_cell_hits(scenario):
    house = 0x5044a0 + 345 * 0x7c
    cases = ((171, 176, 1, 345), (173, 178, 1, 345), (174, 177, 1, 0), (173, 179, 1, 0),
             (171, 176, 2, 0), (192, 177, 1, 0), (173, 192, 1, 0))
    body = ""
    for x, y, kind, _ in cases:
        if (x, y) in ((174, 177), (173, 179)):
            # A cell linked to the house past its footprint still fails the geometry check.
            body += poke(loaded["MAP"] + 2 * (192 * y + x), 0x800 | 345, 2)
        body += call(0x423e58, kind, x, y) + f"movw %ax,{TRACE}\n" + emit(TRACE, 2)
    body += f"orb $0x20,{house + 0x10}\n" + call(0x423e58, 1, 171, 176) + f"movw %ax,{TRACE}\n" + emit(TRACE, 2)
    data = loaded["original"](0, scenario=scenario, ground_click=False, extra_snapshot=body)
    hits = struct.unpack_from(f"<{len(cases) + 1}H", data, loaded["LAYOUT"].size)
    for (x, y, kind, expected), actual in zip((*cases, (171, 176, 1, 0)), hits):
        if actual != expected:
            raise SystemExit(f"FAIL map-cell hit kind {kind} at ({x}, {y}): observed {actual}, expected {expected}")
    print("PASS map-cell house hit, footprint, map edges, type mismatch and off-map flag")


def install_cursor_trace():
    saved = {}
    for index, (site, target) in enumerate(SITES):
        thunk = 0x386000 + index * 0x100
        record = TRACE + index * CALL.size
        expected = b"\xe8" + struct.pack("<i", target - site - 5)
        assert probe.get(site, 5) == expected
        saved[site] = expected
        probe.put(thunk, probe.assemble(f"""
            pushfl
            incl {record}
            popfl
            movl %eax,{record + 4}
            movl %edx,{record + 8}
            movl %ebx,{record + 12}
            pushl ${thunk + 0x80}
            pushl ${target}
            ret
        """))
        probe.put(thunk + 0x80, probe.assemble(f"movl %eax,{record + 16}\npushl ${site + 5}\nret"))
        probe.jump(site, thunk)
    return saved


def capture_cursor(scenario, origin, x, y, mode, prepare_second, expected_cover=None):
    cam_x, cam_y = origin
    camera = (cam_x << 24) | (cam_y << 16) | ((cam_x // 2) << 8) | (cam_y // 2)
    body = poke(0x5440e2, camera, 4) + poke(0x4b60ee, mode, 2) + window_position(x, y)
    header = struct.Struct("<I2hIB")
    observe = emit(FRAME, 4) + emit(POSITION, 4) + emit(CURSOR, 4) + emit(ANIMATED, 1)
    observe += emit(TRACE, CALL.size * len(SITES))
    observe += "".join(poke(TRACE + offset, 0, 4) for offset in range(0, CALL.size * len(SITES), 4))
    site, thunk = 0x41a92f, 0x386500
    if prepare_second:
        # Sight updates before the resolver. Prepare this fixture at the call boundary.
        saved = probe.get(site, 5)
        assert saved == bytes.fromhex("e8340f0000")
        probe.put(thunk, probe.assemble(f"""
            pushfl
            cmpl $2,{FRAME}
            jne 1f
            {prepare_second}
        1:
            popfl
            pushl $0x41a934
            pushl $0x41b868
            ret
        """))
        probe.jump(site, thunk)
    try:
        data = loaded["original"](2, render="sequence", scenario=scenario, ground_click=False, after_click=body,
                                  reset_visibility=expected_cover is not None,
                                  extra_snapshot=observe, extra_stubs={"DefWindowProcA": "xorl %eax,%eax\nret $16"})
    finally:
        if prepare_second:
            probe.put(site, saved)
    prefix = loaded["LAYOUT"].size
    trace_size = CALL.size * len(SITES)
    stride = prefix + header.size + trace_size + 4 + loaded["TERRAIN_SIZE"]
    frames = []
    for offset in (prefix, prefix + stride):
        tick, client_x, client_y, resource, animated = header.unpack_from(data, offset)
        at = offset + header.size
        hit, house, fog, interior, cover = tuple(CALL.iter_unpack(data[at:at + trace_size]))
        if (client_x, client_y) != (x, y) or any(record[0] > 1 for record in (hit, house, fog, interior)):
            raise SystemExit(f"FAIL cursor trace at ({x}, {y}), tick {tick}: invalid position or call count")
        if hit[0] and (*hit[1:3], hit[3]) != (x, y, 0):
            raise SystemExit(f"FAIL cursor hit args at ({x}, {y}), tick {tick}: {hit!r}")
        if house[0] and (house[1], house[2] & 0xff, house[3] & 0xff) != (1, cam_x + x // 24, cam_y + y // 24):
            raise SystemExit(f"FAIL cursor house tile at ({x}, {y}), tick {tick}: {house!r}")
        if fog[0] and fog[1:3] != ((cam_x + x // 24) // 2, (cam_y + y // 24) // 2):
            raise SystemExit(f"FAIL cursor visibility tile at ({x}, {y}), tick {tick}: {fog!r}")
        if tick == 2 and expected_cover is not None:
            if (cover[0], cover[1] & 255, cover[2] & 255, cover[4] & 65535) != (
                    1, cam_x + x // 24, cam_y + y // 24, expected_cover):
                raise SystemExit(f"FAIL cursor roof at ({x}, {y}): {cover!r}")
        frames.append((tick, resource, animated, hit[4] & 0xffff if hit[0] else None,
                       house[4] & 0xffff if house[0] else None, fog[4] if fog[0] else None,
                       interior[4] if interior[0] else None))
    return frames


def check_cursor(scenarios):
    plain, panel, command = 0x800100be, 0x800100b9, 0x80010114
    # The second tick reads the hit rectangles produced during the first tick.
    cases = (
        (1, (12, 48), 80, 80, 0, "", (plain, 0, 0, 0, None, None)),
        (1, (12, 48), 516, 100, 0, "", (plain, 0, 0, 0, None, None)),
        (1, (12, 48), 517, 100, 0, "", (panel, 0, None, None, None, None)),
        (1, (0, 0), 80, 80, 2, "", (panel, 0, None, None, None, None)),
        (1, (12, 48), 80, 80, 3, "", (command, 1, 0, 0, None, None)),
        (1, (12, 48), 300, 240, 0, "", (plain, 1, 1, 0, 0, None)),
        (1, (12, 48), 300, 240, 0, "orl $0x80000,0x5452ec", (plain, 0, 1, 0, 0x80000, None)),
        (1, (12, 48), 300, 240, 0, "orb $1,0x4ea83d", (plain, 0, 1, 0, 0, None)),
        (4, (168, 174), 86, 90, 0, "", (plain, 1, 345, 345, 0, 0)),
        (4, (168, 174), 103, 90, 0, "", (plain, 0, 345, 345, 0, 1)),
        (8, (0, 0), 517, 100, 0, "", (panel + 1, 0, None, None, None, None)),
        (15, (0, 0), 517, 100, 0, "", (panel + 2, 0, None, None, None, None)),
        (22, (0, 0), 517, 100, 0, "", (panel + 3, 0, None, None, None, None)),
    )
    saved = install_cursor_trace()
    try:
        for level, origin, x, y, mode, prepare_second, second in cases:
            frames = capture_cursor(scenarios[level], origin, x, y, mode, prepare_second)
            resource, _, hit, house, _, _ = second
            before = (1, resource, int(mode == 3), 0 if hit is not None else None, house, None, None)
            expected = [before, (2, *second)]
            if frames != expected:
                raise SystemExit(f"FAIL cursor level {level} at ({x}, {y}), mode {mode}: "
                                 f"observed {frames!r}, expected {expected!r}")
        # Match the prepared bank and fifth visibility plane in verify.cpp.
        for x, y, plane, roof in ((86, 60, 0, 0), (86, 60, 0x200, 345), (103, 90, 0x200, 0)):
            prep = poke(HIT_BANK, 0, 4) + poke(HIT_COUNTS, 1, 4) + poke(0x546c38, plane, 4)
            prep += "".join(poke(HIT_RECTS + 2*i, v, 2) for i, v in enumerate((4, y, x, y, x)))
            frames = capture_cursor(scenarios[4], (168, 174), x, y, 0, prep, roof)
            if frames != [(1, plain, 0, 0, 345, None, None), (2, plain, int(not roof), 4, 345, 0, None)]:
                raise SystemExit(f"FAIL unit cursor over house 345, ({x}, {y}), plane {plane}: {frames!r}")
        print("PASS level 4 unit cursor at house origin with and without cover, and inside")
    finally:
        for site, original in saved.items():
            probe.put(site, original)
    print("PASS original timed cursor for terrain, panel, command mode, visible and hidden units, and house interior")


def check_generated_banks(scenario):
    # Query the active bank without changing the publication order.
    points = ((86, 90, 345), (103, 90, 345), (150, 294, 346), (462, 246, 347),
              (445, 1, 348), (212, 1, 349), (315, 125, 548), (350, 160, 0))
    queries = ""
    expected = []
    for x, y, thing in points:
        for owner in (0, 1, 2, 4):
            queries += call(0x422598, x, y, owner) + f"movw %ax,{TRACE + 2*len(expected)}\n"
            expected.append(0 if owner == 1 else thing)
    snapshot = (emit(HIT_BANK, 12) + emit(HIT_RECTS, 5120) + emit(CURSOR, 4) +
                emit(ANIMATED, 1) + queries + emit(TRACE, 64))
    crcs = (0x5bc5c985, 0xc30d9176, 0xd7915cad, 0xc30d9176, 0xd7915cad)
    prefix = loaded["LAYOUT"].size
    stride = prefix + 5132 + 5 + 64 + 4 + loaded["TERRAIN_SIZE"]
    for x in (86, 103):
        body = poke(0x5440e2, 0xa8ae5457, 4) + window_position(x, 90)
        data = loaded["original"](5, render="sequence", scenario=scenario, ground_click=False,
                                  after_click=body, reset_visibility=True, extra_snapshot=snapshot,
                                  extra_stubs={"DefWindowProcA": "xorl %eax,%eax\nret $16"})
        for i, crc in enumerate(crcs):
            offset = prefix + i * stride
            actual = zlib.crc32(data[offset:offset+5132])
            cursor, animated, *hits = struct.unpack_from("<IB32H", data, offset + 5132)
            if (actual != crc or cursor != 0x800100be or animated != int(i > 0 and x == 86) or
                    hits != (expected if i else [0] * 32)):
                raise SystemExit(f"FAIL level 4 bank x={x}, timer {i+1}: {actual:#x}, {cursor:#x}, {animated}, {hits}")
    print("PASS level 4 generated banks, owner filters and house cursor through five timers")


def main():
    mutations = {
        "--mutate-scaling": (0x4151e2, bytes.fromhex("66a3252c4c00"), b"\x90" * 6),
        "--mutate-hit-edge": (0x42261b, b"\x8f", b"\x8d"),
        "--mutate-footprint": (0x423f9a, b"\x7d", b"\x7f"),
        "--mutate-panel": (0x41b888, b"\x7d", b"\x7f"),
        "--mutate-fog": (0x41b97f, bytes.fromhex("0f85ed000000"), b"\x90" * 6),
        "--mutate-house": (0x41ba6b, b"\x75\x05", b"\x90\x90"),
    }
    if len(sys.argv) > 2 or len(sys.argv) == 2 and sys.argv[1] not in mutations:
        raise SystemExit(f"usage: {sys.argv[0]} [{' | '.join(mutations)}]")
    if len(sys.argv) == 2:
        address, original, changed = mutations[sys.argv[1]]
        assert probe.get(address, len(original)) == original
        probe.put(address, changed)
    check_mouse_coordinates()
    check_window_cursor()
    check_hit_banks()
    scenarios = {s[2]: s for s in loaded["startup"]["scenarios"](all_campaign=True) if not s[3]}
    check_cell_hits(scenarios[4])
    check_cursor(scenarios)
    check_generated_banks(scenarios[4])


if __name__ == "__main__":
    main()
