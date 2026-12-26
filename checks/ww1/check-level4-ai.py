#!/usr/bin/env python3
"""Trace the opening level 4 AI decisions and orders through timer 50000 in WW.EXE."""
from pathlib import Path
import runpy
import struct
import zlib

dispatch = runpy.run_path(str(Path(__file__).with_name("check-trigger-dispatch.py")))
probe, emit = dispatch["probe"], dispatch["emit"]
COUNT, TRACE = 0x388fe0, 0x389000
ROW = struct.Struct("<6I")
LIMIT = 94
assert TRACE + LIMIT * ROW.size <= 0x389900

# The five profile calls enclose a unit count, task selection and command 13.
SITES = (0x4774fb, 0x477502, 0x493493, 0x477509, 0x477510, 0x47939d,
         0x479255, 0x479272, 0x479282, 0x479294, 0x47929b, 0x4793be,
         0x475a46, 0x475a5f, 0x475a6c, 0x475ac0, 0x475af1, 0x475b05,
         0x475b7c, 0x475bab, 0x475bb8, 0x477517)


TRAINING_SITES = (0x499923, 0x4999be, 0x499a58, 0x499af2, 0x499b8c)


# Compare call order and only the live argument registers at each site.
LATE_CALLS = {
    1644: ((0x43cf7a, 0xffffffff, 0x50001c, 0),
           (0x43d067, 0xffffffff, 0x50001d, 0),
           (0x43d085, 1, 28, 80), (0x43d0a3, 444, 29, 80),
           (0x47247e, 444, 0x50001d, 0x53001a, 0x42da38)),
    1704: ((0x42df2c, 441, 0x4e001c, 0x4d001c, 0x42df78),
           (0x42dda6, 0x4d001c), (0x42ddad, 0x4d001c),
           (0x42ddb4, 0x4d001c), (0x42ddbb, 0x4d001c)),
    1718: ((0x47247e, 442, 0x65001c, 0x65001f, 0x42da38),
           (0x48e8e3, 0x5442fa, 28, 0), (0x48e90d, 3, 0)),
    1727: ((0x4984aa, 388, 0), (0x4984e6, 388, 13), (0x4984ff, 0x5100a4, 0x2000, 2)),
    1960: ((0x4972d5, 435, 0), (0x4972de, 0x511754, 435), (0x4972ea, 435, 0)),
    1990: ((0x4967d7, 436, 0x3b0032, 0x380033, 0x42da38), (0x4967e6, 436), (0x496a08, 0x5117d0, 436)),
    1994: ((0x497189, 2, 41, 90, 3, 0), (0x49723e, 435, 0x5a0029, 0x520032, 0x42da38)),
    2183: ((0x496836, 0x380033, 6, 436, 51, 56), (0x496866, 436, 0x380033, 0x380032, 0x42da38)),
    2189: ((0x4968f4, 436, 5, 2, 0x4b62ba), (0x436cca, 436, 240, 29)),
    2244: ((0x4323b8, 388), (0x47247e, 388, 0x50001d, 0x530020, 0x42da38)),
    2556: ((0x431dd8, 436, 2), (0x431de3, 0x5117e4, 4, 2), (0x431e3e, 56, 45, 436, 1)),
    2688: ((0x4906fa, 3, 25),),
    2840: ((0x49071f, 3, 7), (0x474d5e, 3, 4), (0x474d6a, 553, 0), (0x474d80, 3, 0)),
    4097: ((0x472a36, 1, 186, 173), (0x472a36, 1, 186, 173), (0x495dd8, 425, 349, 0),
           (0x494aec, 425, 349, 4), (0x494d23, 425, 349, 0)),
    4117: ((0x494aac, 435), (0x44ea58, 0x9b3, 30), (0x44ea80, 0x511768, 0x40000000, 2),
           (0x44ea95, 0x9b3, 480, 30)),
    4118: ((0x434627, 426, 1), (0x434640, 0x511308, 16, 2),
           (0x434627, 427, 1), (0x434640, 0x511384, 16, 2),
           (0x434e47, 425, 349, 0xa900b8, 0xab00ba, 1), (0x433330, 425, 0xaa00b9, 0xad00b0, 0x42da38)),
    4145: ((0x45c3c4, 425, 548, 0), (0x45c3c4, 425, 549, 0), (0x45c3c4, 425, 552, 0)),
    4148: ((0x434190, 425, 1, 1), (0x43419c, 0x511290, 2, 1),
           (0x4341af, 425, 8, 1), (0x434218, 0x51128c, 64, 2)),
    4597: ((0x439b11, 0x511768, 0x40000000, 2),),
    4608: ((0x4568d8, 16, 1, 2), (0x456426, 52), (0x456426, 57), (0x456426, 59),
           (0x456359, 59), *((0x456426, sub) for sub in (58, 55, 60, 61, 56, 62, 65, 63, 64, 54, 53)),
           (0x4568f4, 16, 23, 3)),
    4644: ((0x47e131, 430, 0xb30091, 0xbd009b, 0x42da38), (0x484392, 0, 0, 0, 0),
           (0x484524, 0xbd009b)),
    5160: ((0x431d14, 59, 47, 436, 1), (0x4261fa, 436, 0x2f003b, 0x2f003a, 0x42da38),
           (0x426212, 436), (0x426225,), (0x42624d, 436), (0x426305, 436, 0x6f)),
    5169: ((0x4379e6, 58, 47, 436, 1), (0x4262c8, 436, 0x2f003a, 0x2f003b, 0x42da38),
           (0x4262fe, 436, 7)),
    9025: ((0x48f401, 3, 34, 0x1009b150), (0x4793be, 3, 34),
           (0x4761c5, 3, 2, 4), (0x4761de, 3, 3, 4)),
    9027: ((0x4761fc, 439), (0x476216, 4, 45, 66, 3, 1), (0x47622f, 166),
           (0x476b40, 1, 439, 135, 0, 0x39dc), (0x48b5cb, 439, 0),
           (0x48b5d9, 439, 0x42002d, 0x4d001c, 0x42da38)),
    9110: ((0x4986d5, 1, 28, 77), (0x49876f, 4, 28, 77, 3, 1),
           (0x498955, 1, 439, 99, 0, 0), (0x48c0ef, 1500, 2500, 3), (0x48c1ab, 439),
           (0x47247e, 439, 0x50001d, 0x53001a, 0x42da38), (0x4989b4, 439, 4)),
    21289: ((0x43b190, 1, 45, 66), (0x43b1a8, 0xffffffff, 0x42002d, 0),
            (0x43b1c8, 0x45002b, 0xffffffff, 0),
            (0x43ae65, 1, 45, 66), (0x43ae81, 0xffffffff, 0x42002d, 0),
            (0x43ae65, 1, 44, 66), (0x43ae81, 0xffffffff, 0x42002c, 0),
            (0x43b734, 436, 0x37003f, 0x42002c, 0x42da38)),
    23092: ((0x496533, 436, 74), (0x496572, 436, 5, 0, 0x4b62a6),
            (0x436c78, 600, 0, 3), (0x436ced, 436, 0), (0x436d25, 0x4eba83, 0x1000, 2)),
    24048: ((0x432475, 0x510090, 0x800201ef), (0x432487, 0x5100a4, 0x2000, 2),
            (0x4324d1, 0x4eaecb, 4, 1), (0x4324da, 388, 0), (0x43250a, 0x4eaecb, 0x1000, 2),
            (0x432516, 388, 13), (0x43255b, 388), (0x47247e, 388, 0x50001c, 0x4d0019, 0x42da38)),
    31196: ((0x4507de, 10, 3, 0x5442fa), (0x4507f5, 2, 9, 0),
            (0x47247e, 436, 0x50001d, 0x4d0020, 0x42da38)),
    31727: ((0x490ab0, 2, 46, 78), (0x490657, 3, 2), (0x49068b, 3, 23),
            (0x4906b0, 3, 6), (0x474cf1, 3, 2), (0x474cfd, 470, 0), (0x474d13, 3, 0)),
    32827: ((0x433377, 0x5115f0, 0x80000, 1), (0x433398, 432), (0x4333a1, 432, 0)),
    32828: ((0x43340c, 432), (0x433413, 0x5115f0, 64, 2)),
    32932: ((0x45b454, 345, 0xfffffff9), (0x45b47c, 0x51166c, 256, 1),
            (0x45b4a7, 0x50ebbc, 0, 0x800201e1), (0x45b61f, 345, 0, 0xffffffff),
            (0x45b638, 345), (0x45b668, 345, 10), (0x45b689, 0x50ebd0, 0x400, 2),
            (0x45b69a, 345, 480, 10), (0x494e10, 434, 346, 2)),
    33412: ((0x429664, 345), (0x44a81f, 345), (0x47ba98, 20), (0x44a8a4, 345),
            *((0x44a7ab, 345, x, y) for y in range(176, 179) for x in range(171, 174)),
            (0x44a8b2, 345), (0x47bf12, 2), (0x47bf35, 171, 176, 2),
            (0x47c0e4, 0x800100a4, 0, 0xffffff85, 56, 0)),
    # The tile hit bypasses 0x45aae0. The later attack by 434 refreshes contact.
    33696: ((0x4397ba,), (0x4397e1, 484, 429, 0xfffffffa, 0),
            (0x42374d, 0x9b2, 160, 31), (0x42374d, 0x95b, 160, 31),
            (0x45aad4, 93, 91), (0x45aae0, 434), (0x42374d, 0x9b2, 160, 31)),
    33822: ((0x499188, 439, 7), (0x49919a, 43, 69, 439, 1), (0x4991bf, 30, 79, 439, 1),
            (0x4991d5, 3, 439), (0x499206, 134, 187, 439, 1),
            (0x499245, 0x4ebbeb, 0x400000, 1), (0x499256, 439, 10, 6)),
    34075: ((0x4742af, 0x511958, 64, 2), (0x4742c3, 439), (0x4742d6, 92, 138, 439, 1),
            (0x474328, 439, 10, 6)),
    34309: ((0x474304, 0x4ebbeb, 0x400000, 2),),
}
LATE_SITES = {call[0]: tick for tick, calls in LATE_CALLS.items() for call in calls if call[0] not in (0x47247e, 0x4379e6, 0x431d14)}


REPLAY_STRIDE = 84


def instrument(site, address, limit=LIMIT, *, replay=False):
    original = probe.get(site, 5)
    assert original[0] == 0xe8
    target = site + 5 + struct.unpack_from("<i", original, 1)[0]
    # Preserve the original return address. After PUSHF and PUSHAD the
    # first stack argument is 40 bytes above ESP.
    prefix = snapshot() if site == 0x477517 else order_snapshot() if site == 0x490c19 else ""
    # Task selectors get pointers to the two local request words.
    words = "movl (%edx),%edx\nmovl (%ebx),%ebx" if site in SELECTORS else ""
    guard = "cmpl $610,0x542530\njne 1f" if site in (0x491a94, 0x491ceb) else ""
    if site in TRAINING_SITES:
        # EDI retains the worker at each 0x48e048 call. Save it in the EBX column.
        guard = "cmpl $1336,0x542530\njne 1f"
        words = "movl %edi,%ebx"
    if replay and site in LATE_SITES:
        guard = f"cmpl ${LATE_SITES[site]},0x542530\njne 1f"
        if site in (0x43cf7a, 0x43d067, 0x43b1a8, 0x43ae81):
            words = "movl (%edx),%edx"  # 0x425568 takes a pointer to a packed cell.
    code = probe.assemble(prefix + f"""
        pushfl
        pushal
        {guard}
        movl {COUNT},%ebp
        incl {COUNT}
        cmpl ${limit},%ebp
        jae 1f
        imull ${ROW.size},%ebp
        addl ${TRACE},%ebp
        movl ${site},(%ebp)
        movl %eax,4(%ebp)
        {words}
        movl %edx,8(%ebp)
        movl %ebx,12(%ebp)
        movl %ecx,16(%ebp)
        movl 40(%esp),%eax
        movl %eax,20(%ebp)
    1:  popal
        popfl
        pushl ${target}
        ret
    """)
    assert len(code) <= (STATE - address if prefix else REPLAY_STRIDE if replay else 96)
    probe.put(address, code)
    probe.put(site, b"\xe8" + struct.pack("<i", address - site - 5))
    return original


# Snapshot immediately before 0x499c70. The first route has been
# requested but the route consumer after the AI loop has not run.
STATE = 0x38a000
RANGES = [(0x587b0a + 3 * 0x7628, 8), (0x587b6a + 3 * 0x7628, 2),
          (0x5044a0 + 124 * 439, 124), (0x4ea7a0 + 120 * 43, 120),
          (0x4ea7a0 + 120 * 39, 120)]
RANGES += [(0x5044a0 + 124 * i, 124) for i in (464, 465, 466, 467, 542, 544)]
SIZE = 16 + sum(size for _, size in RANGES)


def snapshot():
    body = f"""
        pushfl
        pushal
        movl 0x61de10,%eax
        movl 12(%eax),%eax
        movl %eax,{STATE}
        movl ${STATE + 4},%edi
        cld
    """
    for address, size in RANGES:
        body += f"movl ${address},%esi\nmovl ${size},%ecx\nrep movsb\n"
    body += """
        movl 0x4ebbcc,%esi
        testl %esi,%esi
        jz 2f
        movl $12,%ecx
        rep movsb
    2:
    """
    return body + "popal\npopfl\n"


def check_state(data, mode):
    rng, low, high, worker = struct.unpack_from("<IIIH", data)
    records = bytearray(data[14:-12])
    head, tail = struct.unpack_from("<II", records, 128)
    if not head or head != tail or struct.unpack_from("<HHII", data, len(data) - 12) != (54, 50, 0, 0):
        raise SystemExit(f"FAIL first worker waypoint {data[-12:].hex()}")
    # Exclude heap addresses from thing and unit records.
    for start in [0] + [364 + i * 124 for i in range(6)]:
        for offset in (45, 49, 81):
            records[start + offset:start + offset + 4] = bytes(4)
    for start in (124, 244):
        records[start + 4:start + 12] = bytes(8)
    actual = (rng, low, high, worker, zlib.crc32(records))
    if actual != ({4: 0x37fab32d, 5: 0x3a243062}[mode], 0x9a0e0, 0x7808, 439, 0xa64899e2):
        raise SystemExit(f"FAIL level 4 AI state {actual}")


# After the snapshot, profile 3 sends two more units to the same target.
FOLLOW = (0x499ecb, 0x499f06, 0x499f3e, 0x499f49, 0x499f70)


def check_follow(rows):
    expected = []
    for unit, start, peers in ((454, 0x33003b, 2), (455, 0x38003b, 1)):
        expected += [(0x499ecb, unit, 467), (0x499f06, unit, 6, 467),
                     (0x499f3e, unit, start, 0x3a0034, 0x42da38), (0x499f49, unit)]
        expected += [(0x499f70, unit)] * peers
    actual = []
    for site, eax, edx, ebx, ecx, _ in rows:
        if site == 0x499ecb:
            actual.append((site, eax, ebx))
        elif site == 0x499f06:
            actual.append((site, eax, edx, ebx))
        elif site == 0x499f3e:
            actual.append((site, eax, edx, ebx, ecx))
        elif site == 0x499f49:
            actual.append((site, eax))
        elif site == 0x499f70:
            actual.append((site, edx))
        else:
            raise SystemExit(f"FAIL unexpected level 4 AI call {site:#x}")
    if actual != expected:
        raise SystemExit(f"FAIL level 4 AI follow-up orders {actual}")


THINGS = (388, 389, 390, 435, 439, 454, 455, 464, 465, 466, 467, 542, 544)
UNITS = (15, 16, 17, 39, 43, 58, 59)


def final_state():
    code = emit(0x588070 + 3 * 0x7628, 4)
    for i in THINGS:
        code += emit(0x5044a0 + 124 * i, 124)
    for i in UNITS:
        code += emit(0x4ea7a0 + 120 * i, 120)
    for pointer, size in ((0x5044d1 + 124 * 439, 8), (0x4ea7a4 + 120 * 58, 12),
                          (0x4ea7a4 + 120 * 59, 12)):
        code += f"""
            movl {pointer},%esi
            movl ${size},%ecx
            movw $0xe9,%dx
            rep outsb
        """
    return code


def check_final(data):
    count, = struct.unpack_from("<I", data)
    size = len(THINGS) * 124 + len(UNITS) * 120
    records = bytearray(data[4:4 + size])
    for index, thing in enumerate(THINGS):
        start = index * 124
        group, = struct.unpack_from("<I", records, start + 49)
        if (thing == 439 and not group) or (thing in (454, 455) and group):
            raise SystemExit(f"FAIL group for thing {thing}")
        for offset in (45, 49, 81):
            records[start + offset:start + offset + 4] = bytes(4)
    for index, unit in enumerate(UNITS):
        start = len(THINGS) * 124 + index * 120
        head, tail = struct.unpack_from("<II", records, start + 4)
        if unit in (58, 59) and (not head or head != tail):
            raise SystemExit(f"FAIL waypoint list for unit {unit}")
        records[start + 4:start + 12] = bytes(8)
    nodes = struct.unpack_from("<8I", data, 4 + size)
    if (count, zlib.crc32(records), nodes) != (3, 0xfbfc60e1, (439, 0, 0x390035, 0, 0, 0x390035, 0, 0)):
        raise SystemExit(f"FAIL level 4 final state {count} {zlib.crc32(records):#x} {nodes}")


def check(mode):
    scenario = next(run for run in dispatch["loaded"]["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    probe.put(COUNT, bytes(4))
    originals = {}
    try:
        for i, site in enumerate(SITES):
            originals[site] = instrument(site, 0x389900 if site == 0x477517 else 0x388500 + 96 * i)
        for i, site in enumerate(FOLLOW):
            originals[site] = instrument(site, 0x38b000 + 96 * i)
        _, data = dispatch["capture"](1, emit(COUNT, 4) + emit(TRACE, LIMIT * ROW.size) + emit(STATE, SIZE) + final_state(),
                                      scenario=scenario, ground_click=False,
                                      after_click=dispatch["poke"](0x4b6e84, mode, 4))
    finally:
        for site, original in originals.items():
            probe.put(site, original)
    count, = struct.unpack_from("<I", data)
    if count > LIMIT:
        raise SystemExit("FAIL level 4 AI trace overflow")
    rows = list(ROW.iter_unpack(data[4:4 + count * ROW.size]))
    check_follow(rows[len(SITES):])
    rows = rows[:len(SITES)]
    if tuple(row[0] for row in rows) != SITES:
        raise SystemExit(f"FAIL level 4 AI call order {list(map(lambda row: hex(row[0]), rows))}")
    args = {row[0]: row[1:] for row in rows}
    if (any(args[site][0] != 3 for site in (0x4774fb, 0x477502, 0x477509, 0x477510, 0x477517)) or
            args[0x493493][:2] != (3, 0) or args[0x4793be][:2] != (3, 2) or
            args[0x475b7c][:3] != (0x4ebbeb, 0x800000, 1) or
            args[0x475bab] != (1, 439, 13, 0, 0x25b6)):
        raise SystemExit(f"FAIL level 4 AI arguments {args}")
    start = 4 + LIMIT * ROW.size
    check_state(data[start:start + SIZE], mode)
    check_final(data[start + SIZE:])
    print(f"PASS original level 4 mode {mode} first AI decision, player 3, task 2, thing 439, command 13")
    print("PASS original level 4 orders for things 454 and 455 following target 467")


# At the profile 3 request check, capture records and first waypoints.
ORDER_UNITS = (*range(386, 391), *range(425, 435), 436, 439, 440, 441, 442, 454, 455)
ORDER_BYTES = 4 + len(ORDER_UNITS) * (124 + 120 + 12) + 0x4800


def order_snapshot(*, final=False, units=ORDER_UNITS):
    guard = "" if final else "cmpl $3,%eax\njne 3f"
    body = f"""
        pushfl
        pushal
        {guard}
        cld
        movl ${STATE},%edi
        movl 0x61de10,%esi
        addl $12,%esi
        movsl
    """
    for thing in units:
        address = 0x5044a0 + 124 * thing
        body += f"""
            movl ${address},%esi
            movl $124,%ecx
            rep movsb
            movzwl {address + 2},%esi
            imull $120,%esi
            addl $0x4ea7a0,%esi
            movl 4(%esi),%edx
            movl $120,%ecx
            rep movsb
            movl %edx,%esi
            movl $12,%ecx
            testl %esi,%esi
            jz 1f
            rep movsb
            jmp 2f
        1:  xorl %eax,%eax
            rep stosb
        2:
        """
    body += "movl $0x57a990,%esi\nmovl $0x4800,%ecx\nrep movsb\n"
    return body + "3: popal\npopfl\n"


def normalized_units(data):
    records = bytearray(data[4:-0x4800])
    for i in range(len(records) // 256):
        start = 256 * i
        for offset in (45, 49, 81):
            records[start + offset:start + offset + 4] = bytes(4)
        head, tail = struct.unpack_from("<II", records, start + 128)
        following, = struct.unpack_from("<I", records, start + 252)
        struct.pack_into("<II", records, start + 128, bool(head), head == tail)
        struct.pack_into("<I", records, start + 252, bool(following))
    return records


def check_order_snapshot(data, *, final=False):
    records = normalized_units(data)
    rng, = struct.unpack_from("<I", data)
    actual = (rng, zlib.crc32(records[:15 * 256]), zlib.crc32(records[15 * 256:20 * 256]), zlib.crc32(records[20 * 256:]),
              zlib.crc32(data[-0x4800:]))
    expected = ((0x32c73704, 0x73df1c09, 0xc61a4ac2, 0x2711f738, 0x053f0050) if final else
                (0x32c73704, 0x895c54ff, 0x2e7834a0, 0x2711f738, 0xaff97b10))
    if actual != expected:
        raise SystemExit(f"FAIL level 4 order state {tuple(map(hex, actual))}")


def check_second_timer():
    """Campaign mode 4. Include the first tick's order 15 as the baseline."""
    scenario = next(run for run in dispatch["loaded"]["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    sites = (0x499693, 0x499756, 0x49970b, 0x499783, 0x499738,
             0x495edc, 0x49843f, 0x49919a, 0x4991bf, 0x499206, 0x497d9a,
             0x426a73, 0x4262c8, 0x499490, 0x4994b0, 0x439dd7, 0x42e5af, 0x439e44, 0x490c19)
    probe.put(COUNT, bytes(4))
    originals = {}
    try:
        for i, site in enumerate(sites):
            originals[site] = instrument(site, 0x389900 if site == 0x490c19 else 0x388500 + 96 * i)
        _, data = dispatch["capture"](2, emit(COUNT, 4) + emit(TRACE, LIMIT * ROW.size) + emit(STATE, ORDER_BYTES),
                                      scenario=scenario, ground_click=False,
                                      after_click=dispatch["poke"](0x4b6e84, 4, 4))
    finally:
        for site, original in originals.items():
            probe.put(site, original)
    count, = struct.unpack_from("<I", data)
    if count > LIMIT:
        raise SystemExit("FAIL level 4 second timer trace overflow")
    rows = list(ROW.iter_unpack(data[4:4 + count * ROW.size]))
    orders = [(site, eax) for site, eax, *_ in rows if site in sites[:5]]
    expected = [(0x49970b, 435), (0x499693, 386), (0x499693, 387)]
    expected.extend((0x499756, i) for i in range(388, 391))
    expected.extend((0x499693, i) for i in range(425, 435))
    expected.extend(((0x49970b, 435), (0x499783, 436), (0x499738, 439)))
    expected.extend((0x499783, i) for i in range(440, 443))
    if orders != expected:
        raise SystemExit(f"FAIL level 4 order dispatch {orders}")
    routes = [(eax, edx, ebx, ecx) for site, eax, edx, ebx, ecx, _ in rows if site == 0x495edc]
    endpoints = (
        (386, 0xa30080, 0xa30076), (387, 0xa70081, 0xa70077),
        (425, 0x640037, 0x6e0037), (426, 0x64003b, 0x640045),
        (427, 0x660039, 0x66002f), (428, 0x580048, 0x4e0048),
        (429, 0x590047, 0x59003d), (430, 0x59004b, 0x4f0055),
        (431, 0x55004b, 0x4b0055), (432, 0x6c001d, 0x620013),
        (433, 0x6d0020, 0x77002a), (434, 0x6b0022, 0x750022),
    )
    if routes != [(*row, 0x42da38) for row in endpoints]:
        raise SystemExit(f"FAIL level 4 order 5 routes {routes}")
    start = 4 + LIMIT * ROW.size
    vehicle_calls = [(site, eax, edx, ebx if site == 0x42e5af else 0)
                     for site, eax, edx, ebx, *_ in rows if site in (0x42e5af, 0x439e44)]
    expected_vehicle = []
    for thing, cells in (
        (454, ((60, 51), (60, 52), (59, 52), (58, 52), (58, 51), (58, 50), (59, 50), (60, 50))),
        (455, ((60, 55), (60, 56), (60, 57), (59, 57), (58, 57), (58, 56), (58, 55), (59, 55))),
    ):
        expected_vehicle.extend((0x42e5af, 467, x, y) for x, y in cells)
        expected_vehicle.append((0x439e44, 0x5044a0 + 124 * thing, thing, 0))
    if vehicle_calls != expected_vehicle or rows[-1][:2] != (0x490c19, 3):
        raise SystemExit(f"FAIL level 4 state 6 vehicle calls {vehicle_calls}")
    check_order_snapshot(data[start:start + ORDER_BYTES])
    houses = [(eax, edx, ebx, ecx) for site, eax, edx, ebx, ecx, _ in rows if site == 0x49843f]
    if houses != [(388 + i, source, 0x4d001c, 0x42da38)
                  for i, source in enumerate((0x6a00bb, 0x4800b6, 0xa5007e))]:
        raise SystemExit(f"FAIL level 4 order 20 routes {houses}")
    # Order 40 calls 0x426344 with x, y, thing and 1. The order 18
    # walk call for 439 occurs between the first and second groups.
    calls = [row[:5] for row in rows if row[0] in sites[7:11]]
    expected_calls = []
    for thing, x, y, alternate in ((436, 68, 68, None), (440, 42, 73, (68, 68)),
                                   (441, 47, 69, (68, 68)), (442, 37, 67, (59, 51))):
        expected_calls.append((0x49919a, 43, 69, thing, 1))
        expected_calls.append((0x4991bf, x, y, thing, 1))
        if alternate:
            expected_calls.append((0x499206, *alternate, thing, 1))
        else:
            expected_calls.append((0x497d9a, 0x511944, 439, 439, 0x511944))
    if calls != expected_calls:
        raise SystemExit(f"FAIL level 4 orders 40 and 18 calls {calls}")
    # Exhausted searches call stow_unit. A route request
    # need not result in an immediate walk (441 and 442).
    effects = []
    for site, eax, edx, ebx, ecx, _ in rows:
        if site == 0x4262c8:
            effects.append((site, eax, edx, ebx, ecx))
        elif site in (0x426a73, 0x499490, 0x4994b0, 0x439dd7):
            effects.append((site, eax))
    expected_effects = []
    for thing, start, goal, walk in ((436, 0x440044, 0x410047, 0x5117d0),
                                     (440, 0x49002a, 0x410047, 0x5119c0),
                                     (441, 0x45002f, 0x3e0044, None),
                                     (442, 0x430025, 0x3a0042, None)):
        expected_effects.extend([(0x426a73, thing)] * (1 if thing == 436 else 2))
        expected_effects.append((0x4262c8, thing, start, goal, 0x42da38))
        expected_effects.append((0x499490, thing))
        if walk:
            expected_effects.append((0x4994b0, walk))
    expected_effects.extend(((0x439dd7, 454), (0x439dd7, 455)))
    if effects != expected_effects:
        raise SystemExit(f"FAIL level 4 order 40 effects {effects}")
    print("PASS original level 4 second timer dispatch, 19 routes, orders 40 and 18 and state 6")


SELECTORS = (0x49073e, 0x490812, 0x490925, 0x49097c)


def check_task_selection():
    scenario = next(run for run in dispatch["loaded"]["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    sites = (*SELECTORS, 0x490ab0, 0x48f5d8, 0x48f634, 0x48e79f, 0x4793be,
             0x474e3a, 0x474eaa, 0x474f14, 0x474f46, 0x474a24, 0x48b63e, 0x48b64b)
    originals = {}
    probe.put(COUNT, bytes(4))
    try:
        for i, site in enumerate(sites):
            originals[site] = instrument(site, 0x388500 + 96 * i)
        a = 0x587b0a + 3 * 0x7628
        end = order_snapshot(final=True) + emit(STATE, ORDER_BYTES) + emit(a, 8) + emit(a + 0xc3, 2)
        _, data = dispatch["capture"](2, emit(COUNT, 4) + emit(TRACE, LIMIT * ROW.size) + end,
                                      scenario=scenario, ground_click=False,
                                      after_click=dispatch["poke"](0x4b6e84, 4, 4))
    finally:
        for site, original in originals.items():
            probe.put(site, original)
    count, = struct.unpack_from("<I", data)
    if count > LIMIT:
        raise SystemExit("FAIL level 4 task trace overflow")
    rows = list(ROW.iter_unpack(data[4:4 + count * ROW.size]))
    expected = (
        (0x490812, 3, 0x980e1, 0x7800), (0x490925, 3, 0x9a0e1, 0x7808),
        (0x4793be, 3, 2),
        (0x490ab0, 2, 46, 78), (0x49073e, 3, 0x9a0e1, 0x7808),
        (0x48f5d8, 3, 36), (0x48f634, 5, 3),
        (0x490812, 3, 0x9a0f1, 0x7808), (0x490925, 3, 0x9a0f1, 0x7808),
        (0x49097c, 3, 0x1009a0f1, 0x780c), (0x48e79f, 3, 11),
        (0x4793be, 3, 11), (0x474e3a, 3, 2, 4),
        (0x474a24, 202, 81, 436), (0x474a24, 1261, 1225, 440),
        (0x474a24, 1000, 900, 441), (0x474a24, 1744, 1600, 442),
        (0x474eaa, 3, 4),
        (0x474f14, 0x4eba83, 0x800000, 1), (0x474f46, 1, 436, 0x81, 0, 0x39dc),
        (0x48b63e, 436, 25), (0x48b64b, 436, 0x440044, 0x4d001c, 0x42da38),
    )
    start = 4 + LIMIT * ROW.size
    check_order_snapshot(data[start:start + ORDER_BYTES], final=True)
    if struct.unpack_from("<IIH", data, start + ORDER_BYTES) != (0x1009a071, 0x780c, 436):
        raise SystemExit("FAIL level 4 final request words and task 11 worker")
    if len(rows) != len(expected) or any(row[:len(ref)] != ref for row, ref in zip(rows, expected)):
        raise SystemExit(f"FAIL level 4 task selection {rows}")
    print("PASS original level 4 requests, tasks 2 and 11 and command 129 for thing 436")


def check_campaign_replay():
    """Follow the mode 5 caller's RNG stream through the training route for worker 440."""
    loaded = dispatch["loaded"]
    scenario = next(r for r in loaded["startup"]["scenarios"](all_campaign=True) if r[2] == 4)
    # Timer, RNG, request words, thing 440 and the unit selected by T+2.
    thing = 0x5044a0 + 124 * 440
    setup = dispatch["poke"](0x4b6e84, 5, 4) + f"""
        movl $2500,0x388fe8
    campaign_timer:
        {loaded["timer_tick"]()}
        movl 0x61de10,%eax
        movl 12(%eax),%eax
        movl %eax,0x387000
        {emit(0x542530, 4)}
        {emit(0x387000, 4)}
        {emit(0x587b0a + 3 * 0x7628, 8)}
        {emit(thing, 124)}
        movzwl {thing+2},%esi
        imull $120,%esi
        addl $0x4ea7a0,%esi
        movl $0x387010,%edi
        movl $120,%ecx
        cld
        rep movsb
        {emit(0x387010, 120)}
        decl 0x388fe8
        jnz campaign_timer
    """
    raw = loaded["original"](0, scenario=scenario, ground_click=False, reset_visibility=True,
                             after_click=setup, timeout=180)
    records = bytearray(raw[:260 * 2500])
    for start in range(0, len(records), 260):
        # Exclude allocator pointers as in the opening level 4 record check.
        for offset in (16 + 45, 16 + 49, 16 + 81, 140 + 4, 140 + 8):
            records[start + offset:start + offset + 4] = bytes(4)
    assert len(records) == 260 * 2500
    assert zlib.crc32(records[1120 * 260:1121 * 260]) == 0xa0f22359
    assert zlib.crc32(records) == 0x4026394d
    print("PASS original level 4 mode 5 training route at 1121 and worker 440 through timer 2500")


def check_campaign_removal():
    """At 3893 the newly visible house is removed from the remembered tile cache."""
    loaded = dispatch["loaded"]
    scenario = next(r for r in loaded["startup"]["scenarios"](all_campaign=True) if r[2] == 4)
    timer = loaded["timer_tick"]()
    setup = dispatch["poke"](0x4b6e84, 5, 4) + f"""
    before_reveal:
        {timer}
        cmpl $3890,0x542530
        jb before_reveal
    """
    bucket = 0x4b9c1c + 4 * 247
    size = loaded["TERRAIN_SIZE"]
    after = (timer + emit(0x542530, 4) + emit(COUNT, 4) + emit(TRACE, 12) +
             emit(bucket, 4) + emit(loaded["PRESENTED_PIXELS"], size)) * 5
    probe.put(COUNT, bytes(4))
    original = instrument(0x47bf47, 0x388500)
    try:
        raw = loaded["original"](0, render="sequence", scenario=scenario, ground_click=False,
                                 reset_visibility=True, after_click=setup, after_presentation=after, timeout=250)
    finally:
        probe.put(0x47bf47, original)
    for i, expected in enumerate((0xd3a8525c, 0xd3a8525c, 0xd3a8525c, 0x028c24a3, 0xad05421a)):
        start = i * (size + 24)
        frame, count, site, x, y, head = struct.unpack_from("<6I", raw, start)
        assert (frame, count, head) == (3891 + i, int(i >= 2), 0)
        if count:
            assert (site, x, y) == (0x47bf47, 171, 176)
        rows = (start + 24 + 640 * y for y in range(352))
        pixels = b"".join(raw[row:row + 288] for row in rows)
        assert zlib.crc32(pixels) == expected, (frame, hex(zlib.crc32(pixels)))
    print("PASS original level 4 mode 5 remembered house removal and pixels at 3891-3895")


def check_replay(first=3, last=50000):
    # Bound both the capture size and the number of instrumented call sites.
    # Each batch still starts from the same original startup state.
    for end in (9250, 15500, 21300, 24500, 30360, 31200, 32000, 33200, 33800, 35000, 40000, 45000):
        if first <= end < last:
            check_replay(first, end)
            first = end + 1
    scenario = next(run for run in dispatch["loaded"]["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    refs = Path(__file__).resolve().parents[2] / "source/ww1/core/level4_ai_refs.inc"
    expected = [tuple(int(field, 16) for field in line.split("{")[1].split("}")[0].split(","))
                for line in refs.read_text().splitlines() if line.strip().startswith("{")]
    if len(expected) != 49998:
        raise SystemExit("Expected one reference per timer from 3 through 50000")
    expected = expected[:last - 2]
    changes = refs.with_name("level4_ai_requests.inc").read_text().splitlines()
    request_words = {}
    for line in changes:
        if line.strip().startswith("{"):
            tick, low, high = (int(field, 0) for field in line.split("{")[1].split("}")[0].split(","))
            request_words[tick] = (low, high)
    wanted_requests = request_words[3]
    replay_units = (*ORDER_UNITS, 392, 444)
    replay_bytes = ORDER_BYTES + 2 * 256
    code = order_snapshot(final=True, units=replay_units) + emit(STATE, replay_bytes) + emit(0x587b0a + 3 * 0x7628, 8)
    player = 0x544122 + 514
    code += emit(player + 2, 4) + emit(player + 129, 2)
    code += emit(0x5044a0 + 124 * 437, 124) + emit(0x503f28 + 7 * 25, 7)
    code += emit(0x4b3ae4, 4) + emit(0x5425b8, 9 * 30)
    code += emit(0x4b26d0, 2) + emit(0x5044dd + 124 * 166, 2)
    for x in range(53, 56):
        for y in range(49, 52):
            code += emit(0x4f1f28 + 2 * (192 * y + x), 2)
    code += emit(0x5044a0 + 124 * 467, 124) + emit(0x4e9800 + 40 * 4, 40)
    code += emit(0x5440f8 + 514 + 67, 1) + emit(0x5440f8 + 514 + 161, 8)
    # Hash the cell map in the guest and continue the same CRC over the
    # remaining records in Python. This saves 73,724 output bytes per timer.
    crc, output_crc = dispatch["loaded"]["install_crc"]()
    gathering = f"""
        pushal
        movl $0x4f1f28,%esi
        movl ${192 * 192 * 2},%ecx
        movl $-1,%eax
        movl ${crc},%edi
        call *%edi
        {output_crc}
        popal
    """ + emit(0x544d10, 0x480)
    for item in (438, 468, 469):
        gathering += emit(0x5044a0 + 124 * item, 124)
    # Player 3, house 166, exit-search state, AI assignments and worker 439's links.
    training = (emit(player, 257) + emit(0x5044a0 + 124 * 166, 124) + emit(0x4b48ac, 2) +
                emit(0x5568b0, 4) + emit(0x587b54 + 3 * 0x7628, 39 * 11) +
                emit(0x5044a0 + 124 * 439 + 63, 4))
    # Run continuously and emit the snapshot after each complete timer.
    loaded = dispatch["loaded"]
    timer = loaded["timer_tick"]()
    setup = dispatch["poke"](0x4b6e84, 4, 4) + timer * 2
    reset_calls = "".join(f"cmpl ${tick - 1},0x542530\nje reset_trace\n" for tick in LATE_CALLS)
    emit_calls = "".join(f"""
        cmpl ${tick},0x542530
        jne skip_{tick}
        {emit(COUNT, 4)}
        {emit(TRACE, len(calls) * ROW.size)}
    skip_{tick}:
    """ for tick, calls in LATE_CALLS.items())
    setup += f"""
        movl ${len(expected)},0x388fe8
    replay_timer:
        {reset_calls}
        cmpl $1335,0x542530
        je reset_trace
        cmpl $609,0x542530
        je reset_trace
        cmpl $947,0x542530
        je reset_trace
        cmpl $828,0x542530
        je reset_trace
        cmpl $775,0x542530
        je reset_trace
        cmpl $691,0x542530
        jne 7f
    reset_trace:
        movl $0,{COUNT}
    7:  {timer}
        cmpl ${first},0x542530
        jb skip_gathering
        {code}
        cmpl $610,0x542530
        jne 8f
        {emit(COUNT, 4)}
        {emit(TRACE, 128 * ROW.size)}
    8:  cmpl $948,0x542530
        je emit_search
        cmpl $692,0x542530
        jne skip_search
    emit_search:
        {emit(COUNT, 4)}
        {emit(TRACE, ROW.size)}
    skip_search:
        cmpl $776,0x542530
        jne skip_exit
        {emit(COUNT, 4)}
        {emit(TRACE, 2 * ROW.size)}
        {emit(0x587b54 + 3 * 0x7628 + 11 * 2, 2)}
    skip_exit:
        cmpl $829,0x542530
        jne skip_command
        {emit(COUNT, 4)}
        {emit(TRACE, ROW.size)}
    skip_command:
        cmpl $1336,0x542530
        jne skip_training_checks
        {emit(COUNT, 4)}
        {emit(TRACE, 14 * ROW.size)}
    skip_training_checks:
        {emit_calls}
        cmpl $4096,0x542530
        jb skip_house
        cmpl $4117,0x542530
        ja skip_house
        {emit(0x59e2f0, 4)}
        {emit(0x54412c + 514, 4)}
        {emit(0x544194 + 514, 1)}
    skip_house:
        cmpl $4138,0x542530
        jb skip_contact
        cmpl $4144,0x542530
        ja skip_contact
        {emit(0x503f28 + 7 * 24, 7)}
        {emit(0x5e0ad0, 4)}
        {emit(0x4b6d84, 1)}
        {''.join(emit(0x4ea7a0 + 120 * slot + 2, 2) + emit(0x4ea7a0 + 120 * slot + 21, 1) for slot in (42, 64, 83))}
    skip_contact:
        cmpl $4595,0x542530
        jb skip_leader
        cmpl $4600,0x542530
        ja skip_leader
        {emit(0x5044a0 + 124 * 435 + 20, 4)}
        {emit(0x4ea7a0 + 120 * 39 + 89, 2)}
    skip_leader:
        cmpl $13800,0x542530
        jne skip_collision_exit
        {emit(0x5044a0 + 124 * 447 + 4, 4)}
        {emit(0x5044a0 + 124 * 447 + 16, 1)}
        {emit(0x4ea7a0 + 120 * 51 + 20, 1)}
    skip_collision_exit:
        cmpl $30350,0x542530
        jb skip_refund
        cmpl $30352,0x542530
        ja skip_refund
        {emit(0x544124 + 514, 12)}
    skip_refund:
        cmpl $31195,0x542530
        jb skip_research
        cmpl $31197,0x542530
        ja skip_research
        {emit(0x5442fa + 0x90, 4)}
        {emit(0x4eba60 + 84, 4)}
        {emit(0x4eba60 + 97, 4)}
    skip_research:
        cmpl $32931,0x542530
        jb skip_house_loss
        cmpl $32933,0x542530
        ja skip_house_loss
        {emit(0x503f28 + 7 * 20 + 2, 2)}
        {emit(0x50ebbc + 24, 1)}
        {emit(0x50ebbc + 61, 2)}
        {emit(0x5441a1, 2)}
        {emit(0x5441e3, 2)}
        {emit(0x544136, 1)}
        {emit(0x54412c, 4)}
        {emit(0x54412c + 514, 4)}
        {emit(0x544132 + 514, 2)}
    skip_house_loss:
        cmpl $33411,0x542530
        jb skip_ruin
        cmpl $33413,0x542530
        ja skip_ruin
        {emit(0x50ebbc, 124)}
        {emit(0x503f28 + 7 * 20, 7)}
        {emit(0x5044ed + 124 * 343, 2)}
        {emit(0x5044eb + 124 * 346, 2)}
        {emit(0x4b9c1c + 4 * ((29 * 0x80f0 + 431) % 2048 % 500), 4)}
        movl {0x4b9c1c + 4 * ((29 * 0x80f0 + 431) % 2048 % 500)},%esi
        testl %esi,%esi
        jz skip_ruin
        movl $20,%ecx
        movw $0xe9,%dx
        rep outsb
    skip_ruin:
        cmpl $280,0x542530
        jb skip_gathering
        {gathering}
        cmpl $339,0x542530
        jb skip_gathering
        cmpl $340,0x542530
        ja construction_counts
        {training}
        jmp skip_gathering
    construction_counts:
        cmpl $375,0x542530
        jb skip_gathering
        {emit(player + 18, 6)}
        {emit(player + 191, 4)}
        cmpl $384,0x542530
        jb skip_gathering
        {emit(0x5044a0 + 124 * 470, 124)}
        {emit(0x4ea7a0 + 120 * 67, 120)}
        {emit(player + 131, 56)}
        {emit(0x57f1f0, 48)}
        cmpl $441,0x542530
        jb skip_gathering
        {emit(0x5044a0 + 124 * 543, 124)}
        {emit(0x5044a0 + 124 * 545, 124)}
        {emit(0x5044a0 + 124 * 547, 124)}
        {emit(player + 6, 4)}
        cmpl $569,0x542530
        jb skip_gathering
        {emit(0x587b54 + 3 * 0x7628 + 14 * 11, 11)}
        cmpl $829,0x542530
        jb skip_gathering
        {emit(0x588070 + 3 * 0x7628, 4)}
        {emit(0x587b54 + 3 * 0x7628, 39 * 11)}
        {emit(player + 73, 71)}
        {emit(0x5044a0 + 124 * 164, 124)}
        {emit(0x5044a0 + 124 * 166, 124)}
    skip_gathering:
        decl 0x388fe8
        jnz replay_timer
    """
    # Each of the two searches calls 0x424024 for every candidate cell.
    assert TRACE + 128 * ROW.size <= STATE
    # Save the shared trigger scratch space, including its trace counter.
    base = 0x387400
    scratch = probe.get(base, STATE - base)
    originals = {}
    try:
        sites = (0x491a94, 0x491ceb, 0x4379e6, 0x47247e, 0x48f122, 0x498217, 0x431d14,
                 *TRAINING_SITES, *(site for site, tick in LATE_SITES.items() if first <= tick <= last))
        capacity = (COUNT - base) // REPLAY_STRIDE
        overflow = TRACE + 128 * ROW.size
        for i, site in enumerate(sites):
            address = base + REPLAY_STRIDE * i if i < capacity else overflow + REPLAY_STRIDE * (i - capacity)
            assert address + REPLAY_STRIDE <= STATE
            originals[site] = instrument(site, address, 128, replay=True)
        # The guest CRT stand-in never reclaims freed allocations during a replay.
        raw = loaded["original"](0, scenario=scenario, ground_click=False, reset_visibility=True,
                                 after_click=setup, timeout=900, memory_mb=128 if last > 40000 else 0)
    finally:
        for site, original in originals.items():
            probe.put(site, original)
        probe.put(base, scratch)
    stride = replay_bytes + 8 + 141 + 270 + 22 + 173
    offset = 0
    for index, reference in enumerate(expected):
        frame = index + 3
        wanted_requests = request_words.get(frame, wanted_requests)
        if frame < first:
            continue
        data = raw[offset:offset + stride]
        offset += stride
        if frame in LATE_CALLS:
            checks = LATE_CALLS[frame]
            count, = struct.unpack_from("<I", raw, offset)
            offset += 4
            end = offset + len(checks) * ROW.size
            calls = tuple(row[:len(check)] for row, check in zip(ROW.iter_unpack(raw[offset:end]), checks))
            if count != len(checks) or calls != checks:
                raise SystemExit(f"FAIL timer {frame} calls {count} {calls}")
            offset = end
        if 4096 <= frame <= 4117:
            observed = struct.unpack_from("<IIB", raw, offset)
            offset += 9
            if observed != (0xffffffff if frame == 4096 else 0x827a,
                            5000 if frame < 4117 else 0, 8 if frame < 4117 else 10):
                raise SystemExit(f"FAIL timer {frame} house and leader {observed}")
        if frame == 1336:
            count, = struct.unpack_from("<I", raw, offset)
            offset += 4
            end = offset + 14 * ROW.size
            calls = [row[:4] for row in ROW.iter_unpack(raw[offset:end])]
            # Worker 392 leaves before the assignment scan and shares this trace buffer.
            checks = [(0x47247e, 392, 0x50001c, 0x500019)]
            checks.extend((site, 3, mask, worker)
                          for worker in (390, 435, 441, 443, 444)
                          for site, mask in zip(TRAINING_SITES, (8, 2, 4, 16, 1))
                          if mask == 8 or worker in (390, 443))
            if count != len(checks) or calls != checks:
                raise SystemExit(f"FAIL timer 1336 assignment checks {count} {calls}")
            offset = end
        if frame == 829:
            count, = struct.unpack_from("<I", raw, offset)
            command = ROW.unpack_from(raw, offset + 4)
            offset += 4 + ROW.size
            if count != 1 or command != (0x498217, 1, 441, 98, 27, 7):
                raise SystemExit(f"FAIL timer 829 command {count} {command}")
        if frame == 776:
            count, = struct.unpack_from("<I", raw, offset)
            route = ROW.unpack_from(raw, offset + 4)[:5]
            reasons = ROW.unpack_from(raw, offset + 4 + ROW.size)[:3]
            offset += 4 + 2 * ROW.size
            worker, = struct.unpack_from("<H", raw, offset)
            offset += 2
            if (count != 2 or route != (0x47247e, 439, 0x340036, 0x310039, 0x42da38)
                    or reasons != (0x48f122, 3, 0) or worker):
                raise SystemExit(f"FAIL timer 776 exit {count} {route} {reasons} {worker}")
        if frame in (692, 948):
            count, = struct.unpack_from("<I", raw, offset)
            search = ROW.unpack_from(raw, offset + 4)[:5]
            target = (0x4379e6, 58, 51, 442, 1) if frame == 692 else (0x431d14, 70, 65, 440, 1)
            if count != 1 or search != target:
                raise SystemExit(f"FAIL timer {frame} ground search {count} {search}")
            offset += 4 + ROW.size
        if frame == 610:
            count, = struct.unpack_from("<I", raw, offset)
            offset += 4
            end = offset + 128 * ROW.size
            cells = bytes(v & 255 for row in ROW.iter_unpack(raw[offset:end]) for v in row[2:5])
            if count != 128 or zlib.crc32(cells) != 0x4dabce0f:
                raise SystemExit(f"FAIL house edge searches: {count} cells, CRC {zlib.crc32(cells):#x}")
            offset = end
        if 4138 <= frame <= 4144:
            expected_contact = (bytes.fromhex("5d012002002602 b000ad00") + bytes([4146 - frame]) + bytes.fromhex("a90101") * 3
                                if frame >= 4142 else bytes.fromhex("5d012602000000") + bytes(14))
            if raw[offset:offset + 21] != expected_contact:
                raise SystemExit(f"FAIL timer {frame} house 349 and responders {raw[offset:offset+21].hex()}")
            offset += 21
        if 4595 <= frame <= 4600:
            if struct.unpack_from("<IBB", raw, offset) != (0, 5, 5):
                raise SystemExit(f"FAIL timer {frame} leader effects or speed")
            offset += 6
        if frame == 13800:
            if struct.unpack_from("<HHBB", raw, offset) != (28, 80, 0x80, 2):
                raise SystemExit("FAIL timer 13800 unit 447 house exit")
            offset += 6
        if 30350 <= frame <= 30352:
            balances = (400, 33000, 5000) if frame == 30350 else (1900, 34500, 5000)
            if struct.unpack_from("<III", raw, offset) != balances:
                raise SystemExit(f"FAIL player 3 research refund at timer {frame}")
            offset += 12
        if 31195 <= frame <= 31197:
            research = ((0x3800, 0xff00ff, 21), (0x3808, 0x4d0020, 43), (0x3808, 0x530020, 43))
            if struct.unpack_from("<III", raw, offset) != research[frame - 31195]:
                raise SystemExit(f"FAIL player 3 research or worker 436 at timer {frame}")
            offset += 12
        if 32931 <= frame <= 32933:
            house = struct.unpack_from("<HBHHHBIIH", raw, offset)
            before = (2, 1, 346, 345, 5, 4, 1750, 4750, 0)
            after = (0, 0, 0, 346, 4, 3, 0, 5000, 1)
            if house != (before if frame == 32931 else after):
                raise SystemExit(f"FAIL timer {frame} house 345 loss {house}")
            offset += 20
        if 33411 <= frame <= 33413:
            links = struct.unpack_from("<HH", raw, offset + 131)
            node, = struct.unpack_from("<I", raw, offset + 135)
            if bool(node) != (frame != 33411):
                raise SystemExit(f"FAIL timer {frame} house 345 cache presence")
            if frame == 33411:
                if links != (345, 345) or struct.unpack_from("<HHH", raw, offset + 75) != (343, 346, 5):
                    raise SystemExit(f"FAIL timer {frame} house 345 links {links}")
            else:
                if links != (346, 343) or any(raw[offset:offset + 131]):
                    raise SystemExit(f"FAIL timer {frame} house 345 removal {links}")
                record = struct.unpack_from("<IHHHHII", raw, offset + 139)
                if record != (0x80f0, 1, 2, 0, 4, 0x80010072, 0):
                    raise SystemExit(f"FAIL timer {frame} remembered house 345 {record}")
                offset += 20
            offset += 139
        harvest_crc = 0
        if frame >= 280:
            cell_crc, = struct.unpack_from("<I", raw, offset)
            offset += 4
            end = offset + 0x480 + 3 * 124 + (10 if frame >= 375 else 0)
            if frame >= 384:
                if frame in (31727, 31728):
                    slot = struct.unpack_from("<H", raw, end + 2)[0]
                    flags = raw[end + 124 + 37]
                    order = struct.unpack_from("<I", raw, end + 124 + 97)[0]
                    if slot != 67 or not flags & 128 or order != 0:
                        raise SystemExit(f"FAIL timer {frame} worker 470 slot {slot} flags {flags:#x} order {order}")
                end += 124 + 120 + 56 + 48
            if frame >= 441:
                end += 3 * 124 + 4
            if frame >= 569:
                end += 11
            if frame >= 829:
                end += 4 + 39 * 11 + 71 + 2 * 124
            harvest_crc = zlib.crc32(raw[offset:end], cell_crc)
            offset = end
        if frame in (339, 340):
            end = offset + 257 + 124 + 2 + 4 + 39 * 11 + 4
            training_crc = zlib.crc32(raw[offset:end])
            if training_crc != (0xe504fd73 if frame == 339 else 0x3c3b12b5):
                raise SystemExit(f"FAIL level 4 timer {frame} training records {training_crc:#x}")
            offset = end
        state = data[:replay_bytes]
        if 33695 <= frame <= 33697:
            actor = 4 + 256 * replay_units.index(429)
            position, = struct.unpack_from("<I", state, actor + 4)
            hp, = struct.unpack_from("<H", state, actor + 124 + 16)
            if (position != (0xb700a8 if frame == 33697 else 0xb600a7) or
                    hp != (50 if frame == 33695 else 44) or state[actor + 28] != frame - 33695):
                raise SystemExit(f"FAIL timer {frame} unit 429 tile hit")
        if 32931 <= frame <= 32933:
            for actor in (433, 434):
                unit = 4 + 256 * replay_units.index(actor) + 124
                target, = struct.unpack_from("<H", state, unit + 2)
                if target != (345 if frame == 32931 else 346) or state[unit + 21] != 1:
                    raise SystemExit(f"FAIL timer {frame} house response by {actor}")
        if 32826 <= frame <= 32828:
            actor = 4 + 256 * replay_units.index(432)
            unit = actor + 124
            flags, = struct.unpack_from("<I", state, actor + 16)
            target, = struct.unpack_from("<H", state, unit + 2)
            destination, = struct.unpack_from("<I", state, unit + 84)
            if (flags != (0x80000082, 0x80080080, 0x80000082)[frame - 32826] or
                    target != (345 if frame == 32826 else 549) or
                    destination != (0xb300b4 if frame == 32828 else 0xb000ab) or
                    bool(struct.unpack_from("<I", state, unit + 4)[0]) != (frame == 32828)):
                raise SystemExit(f"FAIL timer {frame} unit 432 pursuit")
        if 23091 <= frame <= 23093:
            worker = 4 + 256 * replay_units.index(436) + 124
            orders = (7, 40, 40)
            states = (0, 0, 7)
            if (state[worker + 21] != states[frame - 23091] or
                    struct.unpack_from("<I", state, worker + 97)[0] != orders[frame - 23091]):
                raise SystemExit(f"FAIL worker 436 payment and reassignment at timer {frame}")
        if frame in (24048, 24077):
            actor, y = (388, 80) if frame == 24048 else (389, 81)
            thing = 4 + 256 * replay_units.index(actor)
            unit = thing + 124
            if (struct.unpack_from("<HH", state, thing + 4) != (28, y) or
                    state[unit + 28] != 10 or state[unit + 35] != 31 or
                    struct.unpack_from("<I", state, unit + 97)[0] != 43):
                raise SystemExit(f"FAIL unit {actor} state 22 exit at timer {frame}")
        if frame in (18577, 18590):
            actor, x, speed = (389, 29, 7) if frame == 18577 else (442, 28, 6)
            thing = 4 + 256 * replay_units.index(actor)
            unit = thing + 124
            if (struct.unpack_from("<HH", state, thing + 4) != (x, 80) or
                    state[unit + 29] != speed or state[unit + 35] != 27 or
                    struct.unpack_from("<I", state, unit + 97)[0] != 43):
                raise SystemExit(f"FAIL unit {actor} state 23 exit at timer {frame}")
        if frame == 16197:
            unit = 4 + 256 * replay_units.index(439) + 124
            if (struct.unpack_from("<H", state, unit + 2)[0] != 166 or
                    struct.unpack_from("<HH", state, unit + 84) != (28, 77)):
                raise SystemExit("FAIL worker 439 research route at timer 16197")
        if 14815 <= frame <= 14817:
            unit = 4 + 256 * replay_units.index(436) + 124
            orders = ((21, 34), (40, 34), (7, 0x3c1b))
            if struct.unpack_from("<II", state, unit + 97) != orders[frame - 14815]:
                raise SystemExit(f"FAIL worker 436 research reassignment at timer {frame}")
        if frame in (12689, 12692):
            thing = 4 + 256 * replay_units.index(392)
            unit = thing + 124
            actual = (state[thing + 21], state[unit + 26], state[unit + 35],
                      struct.unpack_from("<I", state, unit + 97)[0])
            if actual != ((32, 0, 30, 20) if frame == 12689 else (0, 1, 31, 43)):
                raise SystemExit(f"FAIL unit 392 event 13 at timer {frame} {actual}")
        if frame == 10517:
            worker = 4 + 256 * replay_units.index(436)
            unit = worker + 124
            if (struct.unpack_from("<H", state, unit + 2)[0] != 29 or state[unit + 21] != 0 or
                    struct.unpack_from("<I", state, unit + 84)[0] != 0x42002d or
                    struct.unpack_from("<II", state, unit + 97) != (44, 0x2736)):
                raise SystemExit("FAIL loaded worker 436 return and reassignment at timer 10517")
        if frame == 7109:
            worker = 4 + 256 * replay_units.index(439)
            if state[worker + 144] != 2 or struct.unpack_from("<I", state, worker + 244)[0] != 0x36003e:
                raise SystemExit("FAIL occupied waypoint facing at timer 7109")
        rng, = struct.unpack_from("<I", state)
        requests = struct.unpack_from("<II", data, replay_bytes)
        records = normalized_units(state)
        if frame < 1381:
            del records[-2 * 256:]
        checksum = zlib.crc32(records + state[-0x4800:])
        extra = data[replay_bytes + 8:-173]
        # Vehicle 467 is claimed at 42, then 464 joins the same lists at 103.
        vehicle = 0x969b1f1c if frame == 41 else 0xf6b02bc5 if frame < 103 else 0x2ea8f82c
        # At 28095 the player count and links change, while vehicle 467 stays unchanged.
        if frame >= 28095:
            vehicle = 0xeb940e8b
        if frame >= 41 and zlib.crc32(data[-173:]) != vehicle:
            raise SystemExit(f"FAIL original level 4 timer {frame} vehicle 467")
        count, = struct.unpack_from("<I", extra, 137)
        if 33821 <= frame <= 33833 or 34074 <= frame <= 34086 or frame == 34309:
            actor = 4 + 256 * replay_units.index(439)
            unit = actor + 124
            timers = [(j, struct.unpack_from("<HxHHB", extra, 141 + 9 * j))
                      for j in range(1, count + 1)]
            active = [(j, e) for j, e in timers if e[0] == 439 and e[3] == 6]
            start, slot = (33822, 12) if frame < 34074 else (34075, 6)
            left = start + 10 - frame
            wanted = [(slot, (439, left, 10, 6))] if 1 <= left <= 10 else []
            ready = frame in (33832, 33833, 34074, 34085, 34086)
            flags = {33821: 0x20, 34074: 0x60, 34309: 0}.get(frame, 0x40)
            if (active != wanted or state[actor + 20] != (0x60 if ready else 0x20)
                    or state[unit + 37] != flags or state[unit + 21] != (8 if frame == 34309 else 0)
                    or state[unit + 97] != 40):
                raise SystemExit(f"FAIL timer {frame} worker 439 event {active}")
        if frame in (32932, 32933):
            event = struct.unpack_from("<HxHHB", extra, 141 + 9 * 11)
            if event != (345, 480 - (frame - 32932), 480, 10):
                raise SystemExit(f"FAIL timer {frame} house 345 event {event}")
        if 4595 <= frame <= 4600:
            leader = [struct.unpack_from("<HBHHBB", extra, 141 + 9 * i) for i in range(1, count + 1)
                      if struct.unpack_from("<H", extra, 141 + 9 * i)[0] == 0x9b3]
            pending = [(0x9b3, 0, 4608 - frame, 384, 15, 0)]
            if frame < 4597:
                pending.append((0x9b3, 0, 4597 - frame, 480, 30, 0))
            if leader != pending:
                raise SystemExit(f"FAIL timer {frame} leader events {leader}")
        foundation = zlib.crc32(extra[:141 + 9 * (count + 1)] + extra[-22:])
        if count >= 30 or (rng, checksum, foundation, harvest_crc) != reference or requests != wanted_requests:
            raise SystemExit(f"FAIL original level 4 timer {frame}: {rng:#x} {checksum:#x} {foundation:#x} {harvest_crc:#x} {requests}")
    print(f"PASS original level 4 timers {first}–{last}, gathering, boarding, foundation, events, RNG, requests, units, waypoints and pass maps")


def check_house_draw():
    """Present the normal hit, then isolate 0x429134 with controlled fog and animation phase."""
    loaded, poke = dispatch["loaded"], dispatch["poke"]
    scenario = next(run for run in loaded["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    timer = loaded["timer_tick"]()
    setup = poke(0x4b6e84, 4, 4) + f"""
    repeat_tick:
        {timer}
        cmpl $4141,0x542530
        jb repeat_tick
    """
    size = loaded["TERRAIN_SIZE"]
    house = 0x503f28 + 7 * 24
    after = (timer + emit(loaded["FLIP_COUNT"], 4) + emit(loaded["PRESENTED_PIXELS"], size) + emit(house, 7)) * 3
    cases = ((4146, 0), (4146, 1), (4147, 0))
    for tick, fog in cases:
        after += poke(0x542530, tick, 4) + poke(house + 4, 3, 1)
        after += poke(0x545190 + 12 * 86 + 8, fog << 7, 4)
        after += poke(0x5425a8, 0, 4) + loaded["call"](0x429134, 1, 0x5044a0 + 124 * 349, 349)
        after += emit(house + 4, 1) + emit(0x5425a8, 4) + """
            movl 0x5425b0,%esi
            movl $108,%ecx
            movw $0xe9,%dx
            rep outsb
        """
    raw = loaded["original"](0, render="sequence", scenario=scenario, ground_click=False, reset_visibility=True,
                             after_click=setup, after_presentation=after, timeout=180)
    offset = 0
    for flip, expected in enumerate((0xbac9058a, 0x922c745f, 0x2b566b99), 1):
        count, = struct.unpack_from("<I", raw, offset)
        offset += 4
        pixels = b"".join(raw[offset + y * 640:offset + y * 640 + 288] for y in range(192))
        offset += size
        if count != flip or zlib.crc32(pixels) != expected or raw[offset:offset+7] != bytes.fromhex("5d012002002602"):
            raise SystemExit(f"FAIL house presentation {flip} CRC {zlib.crc32(pixels):#x}")
        offset += 7
    for tick, fog in cases:
        phase, count = struct.unpack_from("<BI", raw, offset)
        offset += 5
        damage = struct.unpack_from("<HhhIHHHIHH", raw, offset + 72 + 4)
        if (phase != (3 if tick == 4147 else 0) or count != 3 - fog or
                (not fog and damage != (1, -3, -16, 0x80010107, 3, 0, 1, 0x84ad, 1, 349))):
            raise SystemExit(f"FAIL house queue {tick} fog {fog} phase {phase} count {count} {damage}")
        offset += 108
    print("PASS original level 4 house 349 pixels 4142–4144, damage queue, fog and phase wrap")


def check_house_loss_draw():
    """Compare the switch to rubble and the later remembered house under fog."""
    loaded = dispatch["loaded"]
    scenario = next(run for run in loaded["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    timer = loaded["timer_tick"]()
    size = loaded["TERRAIN_SIZE"]
    for first, actor, slot, left, top, width, height, checksums in (
        (32931, 345, 20, 0, 0, 288, 192, (0x70385bda, 0x70385bda, 0x77d06e34, 0x77d06e34, 0xc9ecaae7)),
        (33411, 345, 20, 0, 0, 288, 192, (0x173b2cac, 0xae3e31e6, 0x5bd768a6, 0x89e52dd7, 0x36404e2d)),
        (33182, 346, 21, 0, 320, 240, 128, (0xa8595d4f, 0x0897382e, 0x58658073, 0x58658073, 0x58658073)),
        (33726, 347, 22, 368, 310, 150, 138, (0x3646a724, 0x2a6755a9, 0xd08fa6fc, 0xd08fa6fc, 0xd08fa6fc)),
        (34205, 347, 22, 368, 310, 150, 138, (0xd08fa6fc,) * 5),
    ):
        setup = dispatch["poke"](0x4b6e84, 4, 4) + f"""
        before_loss:
            {timer}
            cmpl ${first - 1},0x542530
            jb before_loss
        """
        after = (timer + emit(loaded["FLIP_COUNT"], 4) + emit(0x5440e4, 2) +
                 emit(loaded["PRESENTED_PIXELS"], size) + emit(0x503f28 + 7 * slot + 2, 2) +
                 emit(0x5044a0 + 124 * actor + 79, 2) + emit(0x4b33ac, 12) + emit(0x4c2de8, 5120)) * len(checksums)
        raw = loaded["original"](0, render="sequence", scenario=scenario, ground_click=False,
                                 reset_visibility=True, after_click=setup, after_presentation=after, timeout=400)
        for i, expected in enumerate(checksums):
            frame = first + i
            start = i * (size + 5142)
            header = struct.unpack_from("<IBB", raw, start)
            hp, remembered, bank, count0, count1 = struct.unpack_from("<HHIII", raw, start + 6 + size)
            rows = (start + 6 + left + y * 640 for y in range(top, top + height))
            pixels = b"".join(raw[row:row + width] for row in rows)
            if header != (i + 1, 170, 170) or hp != {32931: 2, 33726: 9}.get(frame, 0) or zlib.crc32(pixels) != expected:
                raise SystemExit(f"FAIL house {actor} timer {frame} header {header} HP {hp} CRC {zlib.crc32(pixels):#x}")
            if actor == 347 and frame >= 33728 and remembered != (3 if frame < 34207 else 0):
                raise SystemExit(f"FAIL house 347 remembered frame {remembered} at timer {frame}")
            if actor == 346:
                banks = start + size + 22
                hits = [any(struct.unpack_from("<H", raw, banks + 2560 * k + 10 * j)[0] == actor
                            for j in range(count)) for k, count in enumerate((count0, count1))]
                if remembered != 5 or hits[bank ^ 1] != (frame < 33184):
                    raise SystemExit(f"FAIL house {actor} timer {frame} memory {remembered} hits {hits}")
        print(f"PASS original level 4 house {actor} pixels {first}–{first + len(checksums) - 1}")


def check_foundation():
    """State 13 finishes its walk, places the house and queues event 5."""
    scenario = next(run for run in dispatch["loaded"]["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    sites = (0x4372eb, 0x4361f4, 0x436247, 0x43626e, 0x4362ba, 0x44ba4d,
             0x44bb2c, 0x44bda0, 0x44bda8, 0x44bdb0, 0x44bdb8, 0x4362f3,
             0x436403, 0x436446, 0x436457, 0x436463, 0x4364ad)
    originals = {}
    probe.put(COUNT, bytes(4))
    player = 0x544122 + 2 * 257
    end = (emit(player + 2, 4) + emit(player + 0x81, 2) + emit(0x5044a0 + 124 * 437, 124) +
           emit(0x503f28 + 7 * 25, 7) + emit(0x4b3ae4, 4) + emit(0x5425b8, 9 * 751))
    try:
        for i, site in enumerate(sites):
            originals[site] = instrument(site, 0x388500 + 96 * i)
        _, data = dispatch["capture"](15, emit(COUNT, 4) + emit(TRACE, LIMIT * ROW.size) + end,
                                      scenario=scenario, ground_click=False,
                                      after_click=dispatch["poke"](0x4b6e84, 4, 4))
    finally:
        for site, original in originals.items():
            probe.put(site, original)
    count, = struct.unpack_from("<I", data)
    if count > LIMIT:
        raise SystemExit("FAIL level 4 foundation trace overflow")
    rows = list(ROW.iter_unpack(data[4:4 + count * ROW.size]))
    expected = [(0x4372eb, 439, 0x320036, 0x4ebbc8, 5, 2),
                (0x4361f4, 1, 54, 50), (0x436247, 439, 8, 53, 49),
                (0x43626e, 600, 0, 3), (0x4362ba, 8, 53, 49, 0, 3), (0x44ba4d, 1)]
    cells = [(x, y) for x in range(53, 56) for y in range(49, 52)]
    expected.extend((0x44bb2c, 437, x, y) for x, y in cells)
    expected.extend((site, x | (y << 16)) for x, y in cells for site in sites[7:11])
    expected.extend(((0x4362f3, 1, 54, 50), (0x436403, 439, 5), (0x436446, 0x511958, 32, 2),
                     (0x436457, 439, 10), (0x436463, 0x511958, 1024, 2), (0x4364ad, 439, 360, 5)))
    if len(rows) != len(expected) or any(row[:len(ref)] != ref for row, ref in zip(rows, expected)):
        raise SystemExit(f"FAIL level 4 foundation calls {rows}")
    state = data[4 + LIMIT * ROW.size:]
    balance, tail = struct.unpack_from("<IH", state)
    events, = struct.unpack_from("<I", state, 137)
    worker = [struct.unpack_from("<HBHHBB", state, 141 + 9 * i) for i in range(1, events + 1)
              if struct.unpack_from("<H", state, 141 + 9 * i)[0] == 439]
    house = bytearray(124)
    struct.pack_into("<BBHHH", house, 0, 8, 1, 25, 53, 49)
    struct.pack_into("<I", house, 10, 0x80010078)
    house[24] = 3
    struct.pack_into("<H", house, 59, 166)
    struct.pack_into("<H", house, 77, 391)
    if ((balance, tail) != (400, 437) or state[6:130] != house or
            state[130:137] != struct.pack("<H5x", 437) or worker != [(439, 0, 360, 360, 5, 0)]):
        raise SystemExit(f"FAIL level 4 foundation state {balance} {tail} {worker}")
    print("PASS original level 4 timer 15 foundation, nine cells, map refreshes and worker event")


def check_training():
    """Follow worker 436 from the order 19 payment through the change of subtype."""
    loaded = dispatch["loaded"]
    scenario = next(run for run in loaded["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    expected = [
        (0x497e65, 1, 28, 77), (0x497f38, 4, 28, 77, 3, 1),
        (0x4980e4, 436, 12), (0x498152, 0x4eba83, 0x800000, 1),
        (0x498217, 1, 436, 98, 25, 3), (0x48c77c, 2, 57, 3),
        (0x48c79f, 436, 12), (0x48c7d9, 175, 0, 3),
        (0x48c801, 436, 25), (0x48c82b, 436, 80, 12),
        (0x432942, 0x5117d0, 0x800201ef), (0x43295d, 436, 0),
        (0x432995, 436, 12), (0x4329a1, 436, 24), (0x42b62b, 436, 0x5442fa),
        (0x4329a8, 436), (0x4721f5, 1, 28, 77), (0x472232, 436, 28, 77),
        (0x47228d, 3, 0xffffffff, 436, 28, 80), (0x472301,), (0x472306,),
        (0x47239b, 436), (0x472438, 31, 77, 28, 80),
        (0x47247e, 436, 0x50001c, 0x4d001f, 0x42da38),
        (0x472523, 436, 166, 21), (0x47254b, 436, 4),
        (0x48e882, 3, 14), (0x4751b1, 3, 2, 3),
    ]
    timer = loaded["timer_tick"]()
    setup = dispatch["poke"](0x4b6e84, 4, 4) + f"""
        movl $258,0x388fe8
    before_training:
        {timer}
        decl 0x388fe8
        jnz before_training
        movl $0,{COUNT}
        movl $82,0x388fe8
    training:
        {timer}
        decl 0x388fe8
        jnz training
    """
    end = order_snapshot(final=True) + emit(STATE, ORDER_BYTES) + emit(0x587b0a + 3 * 0x7628, 8)
    originals = {}
    probe.put(COUNT, bytes(4))
    try:
        for i, (site, *_) in enumerate(expected):
            originals[site] = instrument(site, 0x388500 + 96 * i)
        data = loaded["original"](0, scenario=scenario, ground_click=False, reset_visibility=True,
                                  after_click=setup + emit(COUNT, 4) + emit(TRACE, LIMIT * ROW.size) + end)
    finally:
        for site, original in originals.items():
            probe.put(site, original)
    count, = struct.unpack_from("<I", data)
    rows = list(ROW.iter_unpack(data[4:4 + min(count, LIMIT) * ROW.size]))
    if count != len(expected) or any(row[:len(ref)] != ref for row, ref in zip(rows, expected)):
        raise SystemExit(f"FAIL level 4 training calls {rows}")
    start = 4 + LIMIT * ROW.size
    state = data[start:start + ORDER_BYTES]
    rng, = struct.unpack_from("<I", state)
    requests = struct.unpack_from("<II", data, start + ORDER_BYTES)
    crc = zlib.crc32(normalized_units(state) + state[-0x4800:])
    if (rng, crc, requests) != (0xe8d12266, 0x6bcb1c0f, (0x1009b071, 0x780c)):
        raise SystemExit(f"FAIL original level 4 training result {rng:#x} {crc:#x} {requests}")
    print("PASS original level 4 training, payment, subtype change and exit route through timer 340")


if __name__ == "__main__":
    for mode in (4, 5):
        check(mode)
    check_campaign_replay()
    check_campaign_removal()
    check_second_timer()
    check_task_selection()
    check_replay()
    check_foundation()
    check_training()
    check_house_draw()
    check_house_loss_draw()
