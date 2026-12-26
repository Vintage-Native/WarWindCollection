#!/usr/bin/env python3
"""Check an original ground click and 36 timed frames after campaign startup."""
import os
from pathlib import Path
import runpy
import struct
import sys
import zlib


HERE = Path(__file__).resolve().parent
startup = runpy.run_path(str(HERE / "check-startup-full.py"))
visibility = runpy.run_path(str(HERE / "check-visibility-reference.py"))
probe, poke = startup["qemu_probe"], startup["poke"]
call, emit = visibility["call"], visibility["emit"]
MAP, EXPLORED, FOG = (visibility[name] for name in ("THING_MAP", "EXPLORED", "FOG"))
MINIMAP = startup["MINIMAP"]
THING, UNIT = 0x5044a0 + 0x7c, 0x4ea7a0 + 0x78
RNG = 0x3f7040
COUNT = 36
LAYOUT = struct.Struct("<4I2H4B8H2IBI73728s1152s1152s12288s")
TERRAIN_SIZE = 640 * 480
SIGHT_CHECKPOINTS = (27, 28)
MINIMAP_SIZE = startup["MINIMAP_BYTES"]
FRAME_SCREEN = 0x380000
BACKBUFFER_PIXELS = 0x270000
PRESENTED_PIXELS = 0x220000
FLIP_COUNT = FRAME_SCREEN + 0xc90
TABLE_REGIONS = (
    ("things", 0x5044a0, 0x3e000),
    ("houses", 0x503f28, 0x578),
    ("cars", 0x4e9800, 0xfa0),
    ("players", 0x544122, 12 * 0x101),
    ("AI", 0x580a80, 13 * 0x7628),
    ("events", 0x5425b8, 0x1a5e),
)
UNIT_BASE, UNIT_COUNT, UNIT_SIZE = 0x4ea7a0, 255, 0x78
UNIT_BYTES = UNIT_COUNT * UNIT_SIZE
TABLE_SNAPSHOT = struct.Struct(f"<{len(TABLE_REGIONS)}I{UNIT_BYTES}s{2 * UNIT_COUNT}I")
HEAP_START = 0x382500
SCRIPT_SLOTS, THING_BASE = startup["SLOTS"], startup["THINGS"]
SCRIPT_FIELD_INDEX = {0x51: 0, 0x31: 4}
SCHEDULER_CALLS = ((0x41bcda, 0x4601c8), (0x41bcfb, 0x4578a0), (0x41bd08, 0x47e004))
SCHEDULER_COUNTS = 0x382900
SCRIPT_HEADER = struct.Struct(f"<200s{(0x800 - 1) * 8}s5I")


def click_message(message, buttons, pixel):
    return (f"pushl ${pixel}\npushl ${buttons}\npushl ${message}\npushl $0\n"
            + call(0x414eec))


def timer_tick():
    return "addl $80,0x4c29ec\n" + call(0x41fd58, 0x1401)


def install_presentation(terrain, originals):
    """Prepare the timer's surfaces and capture the pixels at each Flip."""
    backbuffer = FRAME_SCREEN + 0xc00
    flip_back, capture_flip = FRAME_SCREEN + 0xc80, FRAME_SCREEN + 0xd00
    terrain["install_color_fill_blt"](FRAME_SCREEN)
    probe.put(backbuffer, struct.pack("<3I", FRAME_SCREEN + 0x100, BACKBUFFER_PIXELS, terrain["WIDTH"]))
    probe.put(BACKBUFFER_PIXELS, b"\xa5" * TERRAIN_SIZE)
    probe.put(FLIP_COUNT, bytes(4))
    probe.put(FRAME_SCREEN + 0x568, struct.pack("<I", flip_back))
    probe.put(flip_back, probe.assemble("xorl %eax,%eax\nret $12"))
    probe.put(capture_flip, probe.assemble(f"""
        pushal
        incl {FLIP_COUNT}
        movl {backbuffer + 4},%esi
        movl ${PRESENTED_PIXELS},%edi
        movl ${TERRAIN_SIZE},%ecx
        rep movsb
        popal
        xorl %eax,%eax
        ret $12
    """))
    # Restore the display routines after the campaign setup.
    setup = "".join(startup["poke_bytes"](address, code)
                    for address, code in originals.items() if address != 0x41af08)
    setup += poke(startup["VT_C"] + 0x2c, capture_flip, 4)
    setup += poke(0x4c2b30, backbuffer, 4)
    setup += poke(startup["SURFACE"] + 4, MINIMAP, 4)
    setup += poke(startup["SURFACE"] + 8, startup["PITCH"], 4)
    setup += "pushl $0\n" + call(0x414a54, 0, terrain["HEIGHT"], 0, terrain["WIDTH"])
    return setup


def install_crc():
    """Install the guest CRC32 routine and return its address and output code."""
    crc, table = 0x382000, 0x382100
    lookup = []
    for byte in range(256):
        value = byte
        for _ in range(8):
            value = (value >> 1) ^ (0xedb88320 if value & 1 else 0)
        lookup.append(value)
    probe.put(table, struct.pack("<256I", *lookup))
    # EAX is the running CRC before the final XOR. ESI and ECX are consumed.
    probe.put(crc, probe.assemble(f"""
        pushl %ebx
    1:
        movzbl (%esi),%ebx
        xorb %al,%bl
        shrl $8,%eax
        xorl {table}(,%ebx,4),%eax
        incl %esi
        decl %ecx
        jnz 1b
        popl %ebx
        ret
    """))
    output_crc = """
        notl %eax
        movw $0xe9,%dx
        .rept 4
        outb %al,%dx
        shrl $8,%eax
        .endr
    """
    return crc, output_crc


def install_table_snapshot():
    """Hash whole tables and capture unit records and ordered waypoint chains."""
    crc, output_crc = install_crc()
    routes = 0x382600
    # U.+4 is the head and U.+8 is the tail (0x42da90, 0x42dac1).
    # Hash eight payload bytes per node and follow the link at node + 8.
    probe.put(routes, probe.assemble(f"""
        movl ${UNIT_BASE},%edi
    1:
        movl 4(%edi),%ebp
        xorl %ebx,%ebx
        xorl %edx,%edx
        movl $-1,%eax
    2:
        testl %ebp,%ebp
        jz 3f
        cmpl {HEAP_START},%ebp
        jb 5f
        leal 12(%ebp),%esi
        cmpl %ebp,%esi
        jb 5f
        cmpl 0x2f0ff8,%esi
        ja 5f
        incl %ebx
        cmpl $0x9000,%ebx
        ja 5f
        movl %ebp,%esi
        movl $8,%ecx
        movl ${crc},%edx
        call *%edx
        movl %ebp,%edx
        movl (%esi),%ebp
        jmp 2b
    3:
        cmpl 8(%edi),%edx
        jne 5f
    4:
        {output_crc}
        movl %ebx,%eax
        .rept 4
        outb %al,%dx
        shrl $8,%eax
        .endr
        addl ${UNIT_SIZE},%edi
        cmpl ${UNIT_BASE + UNIT_BYTES},%edi
        jb 1b
        ret
    5:
        movl $-1,%ebx
        jmp 4b
    """))
    regions = "".join(f"movl ${address},%esi\nmovl ${size},%ecx\nmovl $-1,%eax\n"
                      f"movl ${crc},%edi\ncall *%edi\n" + output_crc
                      for _, address, size in TABLE_REGIONS)
    return regions + emit(UNIT_BASE, UNIT_BYTES) + call(routes)


def script_snapshot():
    """Emit typed list roots followed by the heap up to its current allocation cursor."""
    emit_roots = f"""
        cld
        movl ${THING_BASE + 0x7c},%ebx
        movw $0xe9,%dx
    6:
        leal 0x51(%ebx),%esi
        movl $4,%ecx
        rep outsb
        leal 0x31(%ebx),%esi
        movl $4,%ecx
        rep outsb
        addl $0x7c,%ebx
        cmpl ${THING_BASE + 0x3e000},%ebx
        jb 6b
        movl 0x2f0ff8,%eax
        subl {HEAP_START},%eax
        movl %eax,{HEAP_START + 4}
    """
    emit_heap = f"""
        movl {HEAP_START},%esi
        movl {HEAP_START + 4},%ecx
        movw $0xe9,%dx
        rep outsb
    """
    return emit(SCRIPT_SLOTS, 200) + emit_roots + emit(HEAP_START, 8) + emit(SCHEDULER_COUNTS, 12) + emit_heap


def install_scheduler_counters():
    """Count the campaign step's trigger, AI and route-consumer calls."""
    originals = {}
    probe.put(SCHEDULER_COUNTS, bytes(12))
    for index, (site, target) in enumerate(SCHEDULER_CALLS):
        original = b"\xe8" + struct.pack("<i", target - site - 5)
        assert probe.get(site, 5) == original
        originals[site] = original
        thunk = 0x382800 + index * 0x20
        probe.put(thunk, probe.assemble(f"""
            pushfl
            incl {SCHEDULER_COUNTS + index * 4}
            popfl
            pushl ${target}
            ret
        """))
        probe.put(site, b"\xe8" + struct.pack("<i", thunk - site - 5))
    return originals


def original(frame=None, *, render=None, capture_tables=False, after_click="", extra_snapshot="",
             scenario=None, ground_click=True, extra_stubs=None, after_presentation="",
             extra_modules=(), reset_visibility=False, timeout=None, memory_mb=0, variable_pitch=False):
    if scenario is None:
        scenario = startup["scenarios"]()[0]
    _, path, level, network, pokes, notice_counter, windowed = scenario
    assert not network
    terrain_entries = {address: probe.get(address, 5) for address in (0x4138b0, 0x419880, 0x414a54)}
    display_returns = {
        0x41468c: b"\xc2\x04\x00",
        0x4184c8: b"\xc3", 0x4185f0: b"\xc3", 0x4193d4: b"\xc3",
        0x419fe0: b"\xc3", 0x41af08: b"\xc3", 0x41b868: b"\xc3",
        0x414588: b"\xc3", 0x4227fc: b"\xc3",
    }
    originals = {address: probe.get(address, len(code)) for address, code in display_returns.items()}
    body, stubs = startup["prepare_original"](
        path, network, [*pokes, (0x4b6e84, 5, 4)], notice_counter, windowed,
    )
    if capture_tables:
        body += f"movl 0x2f0ff8,%eax\nmovl %eax,{HEAP_START}\n"
    if reset_visibility:
        # 0x41ffbc..0x41ffc6, fresh mission with fog enabled.
        body += call(0x42a42c, 0) + call(0x42aa64, 0) + call(0x42a1bc, 0)
    body += poke(startup["LOGN"], 0, 4) + call(0x41f64c, level)
    body += "".join(poke(address, value, width) for address, value, width in (
        (0x4b25a4, 0x41fd58, 4), (0x4c2bf4, 0, 4), (0x4c2c24, 1, 1),
        (0x4b2648, 0, 4), (0x4ba4b4, 1, 4),
        (0x4b60ee, 0, 2),
        (0x4b266f, 1, 1), (0x4b26ca, 0, 2), (0x4b267c, 0, 1),
        (0x4b2730, 0, 4), (0x4b33c0, 0, 1), (0x5440dd, 0, 1), (0x4b2744, 0, 4),
        (0x5425ac, 0x4e77e8, 4), (0x5425b0, 0x4c4238, 4),
        (0x5424b0, 0x4c2dc0, 4), (0x5424b4, 0x4da4f8, 4), (0x4b48c0, 0x4227fc, 4),
    ))
    cells = MAP + 2 * (57 * 192 + 24)
    snapshot = (emit(0x542530, 4) + emit(0x5e1dc0, 4) + emit(UNIT + 4, 8) +
                emit(THING + 4, 6) + emit(UNIT + 0x14, 2) + emit(UNIT + 0x54, 4) +
                emit(cells, 12) + emit(0x4b3ae4, 4) + emit(0x4b2744, 4) + emit(0x5440dd, 1) +
                f"movl 0x61de10,%eax\nmovl 12(%eax),%eax\nmovl %eax,{RNG}\n" +
                emit(RNG, 4) + emit(MAP, 0x12000) + emit(EXPLORED, 0x480) + emit(FOG, 0x480) +
                emit(MINIMAP, MINIMAP_SIZE))
    scripts = ""
    if capture_tables:
        snapshot += install_table_snapshot()
        scripts = script_snapshot()
    snapshot += extra_snapshot
    click = ""
    if ground_click:
        client_x, client_y = (29 - 12) * 24 + 12, (57 - 48) * 24 + 12
        pixel = (client_y << 16) | client_x
        body += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
        body += poke(0x5440e2, 0x0c300618, 4)  # coarse (6, 24), fine (12, 48)
        body += poke(0x4c2c25, pixel, 4)
        click = click_message(0x201, 1, pixel) + click_message(0x202, 0, pixel)
    click += after_click
    tick = timer_tick()
    modules = [path]
    if render is not None or capture_tables:
        modules.append(path.parent.parent / "RES.001")
    modules.extend(extra_modules)
    if extra_modules or memory_mb:
        memory_mb = max(memory_mb, (sum(module.stat().st_size for module in modules) >> 20) + 64)
        os.environ["QEMU_MEMORY"] = str(max(memory_mb, int(os.environ["QEMU_MEMORY"])))
    if frame is None:
        snapshot += scripts
        body += snapshot + click + snapshot + (tick + snapshot) * COUNT
    elif render in ("timer", "sequence"):
        body += click
        if render == "timer":
            body += tick * (frame - 1)
    else:
        body += click + tick * frame + snapshot
    if render is not None:
        terrain = runpy.run_path(str(HERE / "check-terrain-reveal.py"))
        screen = FRAME_SCREEN  # separate from the startup logger and the minimap
        direct_draw = terrain["install_tile_decoder"](screen, variable_pitch=variable_pitch)
        terrain["install_mirror_blt"](screen)
        body += terrain["bind_second_module"]()
        body += poke(0x4c2b28, direct_draw, 4) + poke(0x542528, screen, 4)
        body += poke(0x4c2940, 0, 4) + poke(0x4c2948, 0, 4)
        for address, code in terrain_entries.items():
            body += startup["poke_bytes"](address, code)
        if render == "harvest":
            # Start the unused surface margins at zero as in Display::draw_view.
            probe.put(terrain["SCREEN_PIXELS"], bytes(TERRAIN_SIZE))
            body += startup["poke_bytes"](0x4185f0, originals[0x4185f0])
            body += poke(0x4c2c24, 0, 1) + poke(0x4c2c25, (240 << 16) | 320, 4)
            body += poke(0x5440e2, 0x3c3c1e1e, 4) + poke(0x545190 + 4 * 103, 0, 4)
        body += call(0x41913c, 1)
        if render == "harvest":
            shot = emit(terrain["SCREEN_PIXELS"], TERRAIN_SIZE) + emit(0x4f1f28 + 2 * 193 * 68, 2)
            presented = tick + emit(PRESENTED_PIXELS, TERRAIN_SIZE)
            # Change a distant tile to distinguish clipped and full redraws.
            body += shot + poke(0x4d5b78 + 2 * 97 * 31, 0x8001, 2)
            body += install_presentation(terrain, originals)
            body += presented + shot + after_presentation + presented + call(0x41913c, 1) + shot
        elif render in ("timer", "sequence"):
            body += install_presentation(terrain, originals)
            presented_tick = tick + snapshot + emit(FLIP_COUNT, 4) + emit(PRESENTED_PIXELS, TERRAIN_SIZE) + scripts
            body += presented_tick * (frame if render == "sequence" else 1)
            body += after_presentation
        else:
            body += emit(terrain["SCREEN_PIXELS"], TERRAIN_SIZE)
            # Give the queued sprites the terrain pixels as their starting backbuffer.
            body += poke(0x4c2b30, screen, 4) + startup["poke_bytes"](0x4227fc, originals[0x4227fc])
            body += "pushl $0\n" + call(0x414a54, 0, 453, 0, 518)
            body += call(0x44442c, 0x5425a0) + emit(terrain["SCREEN_PIXELS"], TERRAIN_SIZE)
    elif frame is not None:
        body += (call(0x4216fc) + emit(MINIMAP, MINIMAP_SIZE) +
                 emit(0x4d5b78, 0x4800) + emit(0x4da4e0, 16))
    stubs.update({
        "GetKeyState": "xorl %eax,%eax\nret $4",
        "timeGetTime": "movl 0x4c29ec,%eax\nret",
    })
    if extra_stubs:
        stubs.update(extra_stubs)
    scheduler_entries = {}
    try:
        if capture_tables:
            scheduler_entries = install_scheduler_counters()
        for address, code in display_returns.items():
            probe.put(address, code)
        if timeout is None:
            timeout = 60 if render == "sequence" else 30
        return probe.run(body, stubs=stubs, modules=modules, timeout=timeout)
    finally:
        for address, code in originals.items():
            probe.put(address, code)
        for address, code in terrain_entries.items():
            probe.put(address, code)
        for address, code in scheduler_entries.items():
            probe.put(address, code)


def check_loaded_move(minimap_grid=False, presentation_grid=False):
    # Reference CRCs at frames where a table changes. Retain the preceding value
    # on intervening frames. The occupancy map includes the rest of the live list.
    maps = (
        {-1: 0xdd65c437, 3: 0x53e2100a, 4: 0x95d5faf0, 5: 0xd91d50ab,
         6: 0xeb56188a, 7: 0x5a4afe37, 8: 0xd15f5b7c, 9: 0x51bada31,
         11: 0xa3856492, 13: 0x23ad02cf, 14: 0xb05d11a7, 15: 0xdc41528a,
         16: 0xc7a7982e, 19: 0xbb2a29ff, 21: 0x2356196c, 22: 0x2e582560,
         23: 0x01c0d392, 25: 0x1ae1c11e, 26: 0x2b98cc7b, 27: 0xb16cb00f,
         28: 0xbc08381d, 29: 0xa6fa23a9, 30: 0x49540dad, 31: 0x5ef48799,
         32: 0xdda04a40, 33: 0x627adc60, 34: 0xdadc1e03, 35: 0xa8ea502e, 36: 0x2b81c4fa},
        {-1: 0xa15c5830, 1: 0xfe7f14d7, 4: 0x3fed8d13, 16: 0x1f18b3a9, 28: 0x533bf3a5},
        {-1: 0xa15c5830, 16: 0x7328ff16, 28: 0xeea6c097, 32: 0x4194641c},
        {-1: 0x8a258aec, 1: 0xa4000a58, 4: 0x74736ab6, 16: 0xef9f99c0, 28: 0x0f3410a8},
    )
    data = original()
    if len(data) != (COUNT + 2) * LAYOUT.size:
        raise SystemExit(f"FAIL loaded move: incomplete frame capture ({len(data)} bytes)")
    node = LAYOUT.unpack_from(data, LAYOUT.size)[2]
    if not node:
        raise SystemExit("FAIL loaded move: release did not install the straight waypoint")
    rng = bytearray()
    x = 24
    steps = {3: 25, 9: 26, 15: 27, 21: 28, 27: 29}
    checksums = [0, 0, 0, 0]
    for frame, row in enumerate(LAYOUT.iter_unpack(data), -1):
        x = steps.get(frame, x)
        expected_node = node if 0 <= frame < 31 else 0
        goal = (0, 0) if frame < 0 else (29, 57) if frame < 31 else (255, 255)
        occupancy = [0xf800] * 6
        occupancy[x - 24] |= 1
        deadline = 80 * frame + 62 if frame > 0 else 0
        if frame <= 0 or frame >= 31:
            animation = (2, 0, 0 if frame <= 0 else 2, 0)
        elif frame < 4:
            animation = (frame + 2, frame, 2, 0)
        else:
            animation = ((frame - 4) % 6, frame % 6, 2, 0)
        expected = (max(frame, 0), 0, expected_node, expected_node, x, 57, *animation,
                    *goal, *occupancy, 5 if frame in (25, 26) else 3, deadline, 0)
        if row[:-5] != expected:
            raise SystemExit(f"FAIL loaded move frame {frame}: expected {expected}, observed {row[:-5]}")
        rng.extend(struct.pack("<I", row[-5]))
        for index, (label, observed) in enumerate(zip(
            ("occupancy", "explored", "fog", "minimap"), row[-4:],
        )):
            checksums[index] = maps[index].get(frame, checksums[index])
            actual = zlib.crc32(observed)
            if actual != checksums[index]:
                raise SystemExit(f"FAIL loaded move frame {frame} {label}: "
                                 f"expected {checksums[index]:#010x}, observed {actual:#010x}")
    if zlib.crc32(rng) != 0xc032cc28:
        raise SystemExit("FAIL loaded move: RNG sequence differs")
    print("PASS level 1 campaign startup and 36 ground-click frames, occupancy, sight, minimap and RNG")
    if presentation_grid:
        check_presented_sequence(data, grid=True)
    else:
        check_minimap_at_sight_update(data, minimap_grid)
    if not (minimap_grid or presentation_grid):
        check_view_at_sight_update(data)
        check_presented_frame(data)
        check_presented_sequence(data)


def check_minimap_at_sight_update(replay, grid):
    surfaces = []
    for frame in SIGHT_CHECKPOINTS:
        capture = original(frame)
        if len(capture) != LAYOUT.size + MINIMAP_SIZE + 0x4800 + 16:
            raise SystemExit(f"FAIL loaded minimap frame {frame}: incomplete capture")
        state = LAYOUT.unpack_from(capture)
        offset = (frame + 1) * LAYOUT.size
        if capture[:LAYOUT.size] != replay[offset:offset + LAYOUT.size]:
            raise SystemExit(f"FAIL loaded minimap frame {frame}: state differs from the full replay")
        pixels = capture[LAYOUT.size:LAYOUT.size + MINIMAP_SIZE]
        if state[-1] != pixels:
            raise SystemExit(f"FAIL loaded minimap frame {frame}: incremental and full pixels differ")
        surfaces.append(pixels)
        terrain_crc = zlib.crc32(capture[LAYOUT.size + MINIMAP_SIZE:-16])
        base = capture[-16:]
        if terrain_crc != 0xa21ce2fe or base != bytes.fromhex("00070609030800000000000000000000"):
            raise SystemExit(f"FAIL loaded minimap frame {frame}: terrain or base-set bytes differ")
        if any((word & 0xf800) == 0xe000 for word, in struct.iter_unpack("<H", state[-4])):
            raise SystemExit(f"FAIL loaded minimap frame {frame}: unexpected rock")
        if grid:
            words = [(i, f"{word:#010x}") for i, (word,) in
                     enumerate(struct.iter_unpack("<I", state[-3])) if word]
            print(f"Frame {frame}: explored words {words}, minimap CRC32 {zlib.crc32(pixels):#010x}")
    changes = [(i % startup["PITCH"], i // startup["PITCH"], before, after)
               for i, (before, after) in enumerate(zip(*surfaces)) if before != after]
    expected = [(17, 25, 0, 0xa8), (18, 26, 0, 0xa8), *[(18, y, 0, 0xa9) for y in range(27, 32)]]
    if changes != expected:
        raise SystemExit(f"FAIL loaded minimap: changed pixels {changes}")
    print("PASS level 1 minimap incremental and full pixels, seven changed at frame 28")


def check_checkpoint_state(replay, capture, frame):
    expected = LAYOUT.unpack_from(replay, (frame + 1) * LAYOUT.size)
    observed = LAYOUT.unpack_from(capture)
    # Module placement moves the heap. Check presence and aliasing of the one route.
    if bool(observed[2]) != bool(expected[2]) or observed[2] != observed[3] or (
        observed[:2] + observed[4:] != expected[:2] + expected[4:]
    ):
        raise SystemExit(f"FAIL loaded view frame {frame}: state differs from the full replay")


def check_view_at_sight_update(replay):
    # Each checkpoint replays from startup so drawing cannot alter the next tick.
    terrain_surfaces, foreground_surfaces = [], []
    checksums = {26: 0x9d032a08, 27: 0x38e7cec6, 28: 0xd6d0ce96}
    for frame, checksum in checksums.items():
        capture = original(frame, render="world")
        if len(capture) != LAYOUT.size + 2 * TERRAIN_SIZE:
            raise SystemExit(f"FAIL loaded view frame {frame}: incomplete capture")
        check_checkpoint_state(replay, capture, frame)
        terrain, foreground = capture[LAYOUT.size:-TERRAIN_SIZE], capture[-TERRAIN_SIZE:]
        for name, pixels, expected_crc in (("terrain", terrain, 0xb468800b),
                                           ("foreground over terrain", foreground, checksum)):
            actual_crc = zlib.crc32(pixels)
            if actual_crc != expected_crc:
                raise SystemExit(f"FAIL loaded {name} frame {frame}: surface CRC {actual_crc:#010x}")
        terrain_surfaces.append(terrain)
        foreground_surfaces.append(foreground)
    if any(pixels != terrain_surfaces[0] for pixels in terrain_surfaces[1:]):
        raise SystemExit("FAIL loaded terrain: pixels differ across the sight update")
    for frame, before, after, count, bounds in zip(
        (27, 28), foreground_surfaces, foreground_surfaces[1:],
        (994, 980), ((384, 202, 422, 246), (388, 202, 426, 246)),
    ):
        changed = [i for i, (a, b) in enumerate(zip(before, after)) if a != b]
        x = [i % 640 for i in changed]
        y = [i // 640 for i in changed]
        if len(changed) != count or (min(x), min(y), max(x), max(y)) != bounds:
            raise SystemExit(f"FAIL loaded foreground frame {frame}: unexpected pixel changes")
    print("PASS level 1 terrain and queued sprites at frames 26–28, including arrival and sight update")


def check_presented_frame(replay):
    surfaces = []
    for frame, checksum in ((27, 0xbd73524f), (28, 0x9993f62e)):
        capture = original(frame, render="timer")
        if len(capture) != LAYOUT.size + 4 + TERRAIN_SIZE:
            raise SystemExit(f"FAIL loaded presentation frame {frame}: incomplete capture")
        check_checkpoint_state(replay, capture, frame)
        flips, = struct.unpack_from("<I", capture, LAYOUT.size)
        pixels = capture[-TERRAIN_SIZE:]
        if flips != 1 or zlib.crc32(pixels) != checksum:
            raise SystemExit(f"FAIL loaded presentation frame {frame}: "
                             f"{flips} flips, surface CRC {zlib.crc32(pixels):#010x}")
        surfaces.append(pixels)

    check_presented_minimap(surfaces)
    print("PASS level 1 frames 27 and 28 at Flip, including six visible minimap changes")


def check_presented_minimap(surfaces):
    # The camera outline covers the change at minimap (17, 25).
    # The other six changes reach the displayed minimap at client (530, 136).
    hud_delta = [(x, y, surfaces[0][y * 640 + x], surfaces[1][y * 640 + x])
                 for y in range(136, 232) for x in range(530, 626)
                 if surfaces[0][y * 640 + x] != surfaces[1][y * 640 + x]]
    expected = [(548, 162, 0, 0xa8), *[(548, y, 0, 0xa9) for y in range(163, 168)]]
    if hud_delta != expected or any(pixels[161 * 640 + 547] != 0x4d for pixels in surfaces):
        raise SystemExit(f"FAIL loaded presentation: changed minimap pixels {hud_delta}")


def check_frame_tables(frame, expected, observed):
    expected_checks = TABLE_SNAPSHOT.unpack(expected)
    observed_checks = TABLE_SNAPSHOT.unpack(observed)
    for index, (name, address, _) in enumerate(TABLE_REGIONS):
        if observed_checks[index] != expected_checks[index]:
            raise SystemExit(f"FAIL frame {frame}: {name} table {address:#x} CRC "
                             f"{observed_checks[index]:#010x}, expected {expected_checks[index]:#010x}")
    unit_index = len(TABLE_REGIONS)
    expected_units, observed_units = expected_checks[unit_index], observed_checks[unit_index]
    for unit in range(UNIT_COUNT):
        start = UNIT_SIZE * unit
        # The route walker checks presence and tail and compares payloads below.
        expected_unit = expected_units[start:start + UNIT_SIZE]
        observed_unit = observed_units[start:start + UNIT_SIZE]
        if expected_unit[:4] != observed_unit[:4] or expected_unit[12:] != observed_unit[12:]:
            offset = next(i for i, (a, b) in enumerate(zip(expected_unit, observed_unit))
                          if a != b and (i < 4 or i >= 12))
            raise SystemExit(f"FAIL frame {frame}: unit {unit} at +{offset:#04x} "
                             f"observed {observed_unit[offset]:#04x}, expected {expected_unit[offset]:#04x}")
        route = unit_index + 1 + 2 * unit
        expected_route = expected_checks[route:route + 2]
        observed_route = observed_checks[route:route + 2]
        if 0xffffffff in (expected_route[1], observed_route[1]):
            raise SystemExit(f"FAIL frame {frame}: unit {unit} has an invalid waypoint chain or tail")
        if observed_route != expected_route:
            raise SystemExit(f"FAIL frame {frame}: unit {unit} waypoint CRC/count "
                             f"{observed_route}, expected {expected_route}")


def table_frames(data, layout, first, count, label):
    """Read fixed frame fields and the variable-size script heap that follows."""
    offset = 0
    view = memoryview(data)
    for frame in range(first, first + count):
        if len(view) - offset < layout.size + SCRIPT_HEADER.size:
            raise SystemExit(f"FAIL {label} frame {frame}: incomplete state")
        fields = layout.unpack_from(view, offset)
        slots, roots, heap_base, heap_size, *scheduler = SCRIPT_HEADER.unpack_from(view, offset + layout.size)
        expected_steps = max(frame, 0)
        if scheduler != [expected_steps, 13 * expected_steps, expected_steps]:
            raise SystemExit(f"FAIL {label} frame {frame}: trigger, AI and route call counts {scheduler}")
        heap_start = offset + layout.size + SCRIPT_HEADER.size
        offset = heap_start + heap_size
        if heap_size == 0 or offset > len(view):
            raise SystemExit(f"FAIL {label} frame {frame}: invalid script heap size {heap_size:#x}")
        heap = view[heap_start:offset]

        def u32(address):
            if SCRIPT_SLOTS <= address <= SCRIPT_SLOTS + len(slots) - 4:
                return struct.unpack_from("<I", slots, address - SCRIPT_SLOTS)[0]
            thing, field = divmod(address - THING_BASE, 0x7c)
            if 1 <= thing < 0x800 and field in SCRIPT_FIELD_INDEX:
                return struct.unpack_from("<I", roots, (thing - 1) * 8 + SCRIPT_FIELD_INDEX[field])[0]
            if heap_base <= address <= heap_base + heap_size - 4:
                return struct.unpack_from("<I", heap, address - heap_base)[0]
            raise ValueError(f"script pointer {address:#x} outside captured memory")

        try:
            scripts = startup["script_lists"](u32)
        except ValueError as error:
            raise SystemExit(f"FAIL {label} frame {frame}: {error}") from error
        yield fields, scripts
    if offset != len(view):
        raise SystemExit(f"FAIL {label}: {len(view) - offset} extra capture bytes")


def check_script_state(frame, expected, observed):
    if frame == 1:
        slots, things = expected
        counts = (sum(slot is not None for slot in slots),
                  sum(bool(triggers) for triggers, _ in things),
                  sum(bool(group) for _, group in things))
        if counts != (39, 13, 13):
            raise SystemExit(f"FAIL frame 1: unexpected script fixture counts {counts}")
    for label, first, expected_lists, observed_lists in (
        ("trigger slot", 0, expected[0], observed[0]),
        ("thing script lists", 1, expected[1], observed[1]),
    ):
        for index, (old, new) in enumerate(zip(expected_lists, observed_lists), first):
            if new != old:
                raise SystemExit(f"FAIL frame {frame}: {label} {index}, observed {new!r}, expected {old!r}")


def check_presented_sequence(replay, grid=False):
    # The pixels in the backbuffer outside the world copy can carry across ticks.
    checksums = (
        0xb55d78e1, 0x3e4af6c4, 0x9c93f3b4, 0xbd1cc41f, 0x30db1a3c, 0xb5033dc2,
        0x466a383f, 0xffb9e513, 0x6b4fc8ff, 0xee6595bd, 0xc4452a97, 0x154d0bcf,
        0x591cd92b, 0x24811b9d, 0x56a574c4, 0xcde6eff6, 0x4c2dc54e, 0xa8721a1f,
        0xdb76fc1b, 0x3aa86739, 0x63fbcd26, 0x1ea699e1, 0x2227b613, 0xe0d2a46f,
        0x184621bb, 0x6d414ba6, 0xc8a5af68, 0xec450b09, 0xbcb2f40e, 0x70deba9d,
        0xba1e33bf, 0xc9c40eb7, 0xc9c40eb7, 0xc9c40eb7, 0xf2b5d63c, 0xf2b5d63c,
    )
    baseline = original(capture_tables=True)
    baseline_layout = struct.Struct(f"<{LAYOUT.size}s{TABLE_SNAPSHOT.size}s")
    baseline_frames = table_frames(baseline, baseline_layout, -1, COUNT + 2, "loaded state baseline")
    next(baseline_frames)
    next(baseline_frames)
    layout = struct.Struct(f"<{LAYOUT.size}s{TABLE_SNAPSHOT.size}sI{TERRAIN_SIZE}s")
    data = original(COUNT, render="sequence", capture_tables=True)
    presented_frames = table_frames(data, layout, 1, COUNT, "loaded presentation sequence")
    checkpoints, measured = [], []
    for frame, (baseline_frame, presented_frame) in enumerate(zip(baseline_frames, presented_frames, strict=True), 1):
        (_, expected_tables), expected_scripts = baseline_frame
        (state, tables, flips, pixels), scripts = presented_frame
        check_checkpoint_state(replay, state, frame)
        check_frame_tables(frame, expected_tables, tables)
        check_script_state(frame, expected_scripts, scripts)
        actual = zlib.crc32(pixels)
        if flips != frame:
            raise SystemExit(f"FAIL loaded presentation sequence frame {frame}: {flips} cumulative flips")
        if grid:
            measured.append(f"{actual:#010x}")
        elif actual != checksums[frame - 1]:
            raise SystemExit(f"FAIL loaded presentation sequence frame {frame}: "
                             f"surface CRC {actual:#010x}, expected {checksums[frame - 1]:#010x}")
        if frame in SIGHT_CHECKPOINTS:
            checkpoints.append(pixels)
    check_presented_minimap(checkpoints)
    for start in range(0, len(measured), 6):
        print(", ".join(measured[start:start + 6]) + ",")
    print("PASS 36 level 1 frames at Flip, state tables, unit routes and script lists")


if __name__ == "__main__":
    if sys.argv[1:] not in ([], ["--minimap-grid"], ["--presentation-grid"]):
        raise SystemExit(f"usage: {sys.argv[0]} [--minimap-grid | --presentation-grid]")
    check_loaded_move(minimap_grid="--minimap-grid" in sys.argv,
                      presentation_grid="--presentation-grid" in sys.argv)
