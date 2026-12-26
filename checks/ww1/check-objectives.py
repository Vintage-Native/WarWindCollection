#!/usr/bin/env python3
"""Check original campaign objective polling, results and acknowledgement."""
from pathlib import Path
import runpy
import struct
import sys
import zlib


loaded = runpy.run_path(str(Path(__file__).with_name("check-loaded-move.py")))
startup = loaded["startup"]
probe, call, emit, poke = (loaded[key] for key in ("probe", "call", "emit", "poke"))
FRAME_STATE = loaded["LAYOUT"]
LOG, LOG_COUNT = startup["LOG"], startup["LOGN"]
RESULT_FLAGS = 0x4b274e
RESULT_SCREEN = 0x4b26ca
MISSION = 0x4b66e8
LEADER = 0x544192
VICTORY_KEY = 0x4b0558
REGISTRY = 0x38d100
REGISTRY_INITIAL = 0xa5200020
RESULT_MOVIE = 0x4787c0
BUILDING_COUNTS = 0x544134
RACE_UNIT_COUNTS = 0x54414d
OUTCOME = struct.Struct("<I5H2I200sI320s")
ACK = struct.Struct("<H7I320s")
RACE2_THINGS = (
    7, 8, 101, 102, 103, 104, 105, 106, 107, 117, 218, 219, 220, 221,
    263, 266, 275, 283, 650, 651, 669, 670, 673, 674, 675, 676, 677, 678, 680,
)
LEVEL7_RACE2 = (
    19, 42, 44, 45, 47, 104, 173, 174, 175, 177, 179, 180, 181, 183,
    185, 186, 187, 188, 190, 191, 192, 196, 197, 198, 199, 200, 221, 232,
)
LEVEL7_RACE3 = (
    34, 35, 37, 39, 40, 41, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80,
    81, 82, 83, 84, 85, 86, 87, 88, 105, 112, 113, 114, 115, 116, 117,
    118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131,
    132, 133, 193, 201, 233, 234, 235,
)
# Level archive ID, followed by the initial leader, remaining events and
# trigger slots with one survivor, and the qualifying counts by race.
ELIMINATION_CASES = {
    3: (17, 3, 2, ((3, 46),)),
    5: (8, 10, 1, ((1, 61),)),
    9: (11, 3, 3, ((2, 31),)),
    10: (1, 20, 1, ((1, 28),)),
    13: (1, 18, 0, ((2, 83),)),
    14: (6, 6, 1, ((0, 74),)),
    21: (6, 11, 0, ((0, 57),)),
    22: (2, 3, 0, ((0, 6),)),
    23: (1, 7, 0, ((1, 29),)),
    52: (1236, 3, 2, ((0, 41), (1, 37))),
    55: (15, 3, 0, ((2, 9), (3, 25), (1, 19))),
    63: (1, 3, 0, ((1, 32),)),
    64: (72, 3, 0, ((1, 63),)),
    70: (1041, 3, 0, ((0, 137),)),
    72: (19, 14, 0, ((0, 69),)),
}


def registry_stubs():
    probe.put(REGISTRY, bytes(20))
    return {
        "RegOpenKeyExA": "movl 20(%esp),%eax\nmovl $1,(%eax)\nxorl %eax,%eax\nret $20",
        "RegQueryValueExA": f"""
            incl {REGISTRY}
            movl 8(%esp),%eax
            movl %eax,{REGISTRY + 8}
            movl 20(%esp),%eax
            movl ${REGISTRY_INITIAL},(%eax)
            xorl %eax,%eax
            ret $24
        """,
        "RegCreateKeyExA": "movl 32(%esp),%eax\nmovl $1,(%eax)\nxorl %eax,%eax\nret $36",
        "RegSetValueExA": f"""
            incl {REGISTRY + 4}
            movl 8(%esp),%eax
            movl %eax,{REGISTRY + 12}
            movl 20(%esp),%eax
            movl (%eax),%eax
            movl %eax,{REGISTRY + 16}
            xorl %eax,%eax
            ret $24
        """,
        "RegCloseKey": "xorl %eax,%eax\nret $4",
    }


def log_records(count, data):
    if count > len(data) // 20:
        raise SystemExit("FAIL objective capture: display log overflow")
    return list(struct.iter_unpack("<5I", data[:count * 20]))


def sample_poll(scenario, frame, casualties, acknowledge):
    setup = "".join(call(0x42bfb4, thing, 0) for thing in casualties)
    setup += poke(0x542530, frame - 1, 4) + poke(LOG_COUNT, 0, 4)
    observe = (emit(0x542530, 4) + emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) + emit(LEADER, 2) +
               emit(MISSION, 4) + emit(0x4b3ae4, 4) + emit(startup["SLOTS"], 200) +
               emit(LOG_COUNT, 4) + emit(LOG, 320))
    if acknowledge:
        observe += (poke(LOG_COUNT, 0, 4) + loaded["click_message"](0x202, 0, (240 << 16) | 280) +
                    emit(RESULT_SCREEN, 2) + emit(MISSION, 4) + emit(REGISTRY, 20) +
                    emit(LOG_COUNT, 4) + emit(LOG, 320) + emit(0x4c2c2d, 4) + emit(0x4c2d6a, 4))
    data = loaded["original"](1, ground_click=False, scenario=scenario, after_click=setup,
                              extra_snapshot=observe, extra_stubs=registry_stubs() if acknowledge else None)
    *state, slots, count, log = OUTCOME.unpack_from(data, FRAME_STATE.size)
    live_slots = sum(value != 0 for value, in struct.iter_unpack("<I", slots))
    return (*state, live_slots, log_records(count, log)), data


def install_movie_stub():
    movie = 0x38d200
    probe.put(movie, probe.assemble(startup["stub"](
        31, "movl %ebx,%esi\nmovl %eax,%ebx\nxchgl %ebx,%edx\nxchgl %ebx,%ecx",
    )))
    probe.jump(RESULT_MOVIE, movie)


def check_level_one(scenario):
    cases = (
        ("fresh", 160, (), False, (0, 0, 0), 39),
        ("one race-2 unit remains", 160, RACE2_THINGS[:-1], False, (0, 0, 0), 3),
        ("objective met before poll", 159, RACE2_THINGS, False, (0, 0, 0), 0),
        ("victory", 160, RACE2_THINGS, False, (1, 0, 0), 0),
        ("leader removed", 160, (), True, (0, 1, 0), 0),
        ("leader removed and objective met", 160, RACE2_THINGS, True, (0, 1, 0), 0),
    )
    for label, frame, removed, lose, flags, live_slots in cases:
        casualties = (*removed, 1) if lose else removed
        terminal = any(flags)
        actual, data = sample_poll(scenario, frame, casualties, terminal)
        palette = 0x80040017 if lose else 0x8004000f
        expected_log = [(9, startup["OBJ_C"], 1, 0, 0), (7, palette, 0, 0, 0)] if terminal else []
        expected = (frame, *flags, int(terminal), 0 if lose else 1, 0, 0 if terminal else 3,
                    live_slots, expected_log)
        if actual != expected:
            raise SystemExit(f"FAIL level 1 {label}: observed {actual!r}, expected {expected!r}")
        if terminal:
            movie = (31, 3, 0x468bf0, 480, 640) if lose else (31, 2, 0x46c06c, 1, 640)
            check_acknowledgement(data, f"level 1 {label}", 0 if lose else 1, 0x80 if lose else 1, [movie])
        print(f"PASS level 1 {label} at tick {frame}")


def check_acknowledgement(data, label, destination, victory_bit, display_calls):
    phase, mission, reads, writes, read_key, write_key, value, count, log = ACK.unpack_from(
        data, FRAME_STATE.size + OUTCOME.size,
    )
    actual = (phase, mission, reads, writes, read_key, write_key, value, log_records(count, log))
    expected = (0, destination, 1, 1, VICTORY_KEY, VICTORY_KEY, REGISTRY_INITIAL | victory_bit,
                [*display_calls, (11, startup["OBJ_C"], 1, 0, 0)])
    if actual != expected:
        raise SystemExit(f"FAIL {label} acknowledgement: observed {actual!r}, expected {expected!r}")


def check_level_seven_spawn(scenario):
    # Leave the loaded lists intact while excluding the two target races.
    prepare = "".join(f"andb $0x7f,{0x5044b0 + 124*t}\n" for t in LEVEL7_RACE2 + LEVEL7_RACE3)
    cell, target = 0x4fd8ae, 0x596767
    capture = emit(cell, 2) + emit(0x544190, 2) + emit(LEADER, 2)
    # A nonzero leader coordinate distinguishes the target store from clearing it.
    capture += poke(0x5044a0 + 2*124 + 4, 12 | (34 << 16), 4)
    for counter in (39, 40, 0):
        capture += poke(0x544130, counter, 2) + call(0x459d48, 1)
        capture += "movl %eax,0x387000\n" + emit(0x387000, 4) + emit(cell, 2) + emit(target, 4)
    capture += emit(0x5044a0 + 36*124, 124) + emit(0x4ea7a0 + 4*120, 120)
    capture += emit(0x57a990, 0x4800) + emit(0x4f1f28, 0x12000)
    data = loaded["original"](0, render="sequence", ground_click=False, scenario=scenario,
                              after_click=prepare, after_presentation=capture)
    assert struct.unpack_from("<3H", data) == (0xf800, 30, 2)
    results = list(struct.iter_unpack("<IHI", data[6:36]))
    assert results == [(1, 0xf800, 0xffffffff), (0, 0xf824, 6540), (0, 0xf824, 6540)], results
    records = struct.unpack("<124s120s18432s73728s", data[36:])
    sums = tuple(map(zlib.crc32, records))
    assert sums == (0xc9761537, 0x977668b5, 0x6cad4409, 0x49d67330), sums
    print("PASS level 7 subtype 54 creation at equality and repeat evaluation")


def check_level_seven_occupants(scenario):
    # Keep the loaded list and make both race tests pass as in check_level_seven_spawn.
    prepare = "".join(f"andb $0x7f,{0x5044b0 + 124*t}\n" for t in LEVEL7_RACE2 + LEVEL7_RACE3)
    regions = ((0x5044a0 + 124*36, 124), (0x5044a0 + 124*38, 124),
               (0x4ea7a0 + 4*120, 240), (0x57a990, 0x4800), (0x4f1f28, 0x12000),
               (0x544122, 2*257), (0x503f28, 0x578), (0x4e9800, 0xfa0))
    for kinds in ((), (1,), (2,), (3,), (4,), (5,), (6,), (8,), (6, 6)):
        setup = prepare
        for kind, thing in zip(kinds, (36, 38)):
            if kind == 2:
                setup += "pushl $1;pushl $0;pushl $123;\n" + call(0x42c75c, 12, 2, 0, 131)
            else:
                setup += call(0x424264, kind) + poke(0x5044a4 + 124*thing, 131 | 123 << 16, 4)
                setup += call({1: 0x44b99c, 3: 0x43b77c}.get(kind, 0x425210), thing, 131, 123)
        setup += "movw 0x4fd8ae,%ax;movw %ax,0x38d040;\n"
        setup += poke(0x544130, 40, 2) + poke(0x542530, 159, 4)
        observe = (emit(0x38d040, 2) + emit(0x4fd8ae, 2) + emit(0x596767, 4) +
                   emit(RESULT_FLAGS, 6) + emit(0x4b3ae4, 4) + emit(0x542530, 4))
        observe += "".join(emit(a, size) for a, size in regions)
        # Heap addresses differ. Emit each node payload and check the last
        # node against U+8 in the guest before discarding the pointers.
        unit = 0x4ea7a0 + 120 * (5 if kinds == (8,) else 4)
        observe += f"""
            movl {unit+4},%edi
            xorl %ebx,%ebx
            movw $0xe9,%dx
        1:  testl %edi,%edi
            jz 2f
            movb $1,%al
            outb %al,%dx
            movl %edi,%ebx
            movl %edi,%esi
            movl $8,%ecx
            rep outsb
            movl 8(%edi),%edi
            jmp 1b
        2:  xorl %eax,%eax
            outb %al,%dx
            cmpl {unit+8},%ebx
            sete %al
            outb %al,%dx
        """
        data = loaded["original"](1, ground_click=False, scenario=scenario,
                                  after_click=setup, extra_snapshot=observe)[FRAME_STATE.size:]
        head = 38 if len(kinds) == 2 else 36
        expected = (0xf800 + (head if kinds else 0), 0xf800 + head, 0, 0, 0, 0, 10, 160)
        actual = struct.unpack_from("<HHI3HII", data)
        assert actual == expected, (kinds, actual)
        records = struct.unpack_from("".join(f"{n}s" for _, n in regions), data, 22)
        actor = records[int(head == 38)]
        assert struct.unpack_from("<BBHHH", actor) == (54, 2, 5 if kinds == (8,) else 4, 131, 123)
        assert struct.unpack_from("<H", actor, 14)[0] == (36 if head == 38 else 0)
        offset = 22 + sum(n for _, n in regions)
        route = bytearray()
        while data[offset] == 1:
            route.extend(data[offset+1:offset+9])
            offset += 9
        assert data[offset:offset+2] == b"\x00\x01"
        units = bytearray(records[2])
        start = unit - (0x4ea7a0 + 4*120)
        units[start+4:start+12] = bytes(8)
        sums = tuple(map(zlib.crc32, (*records[:2], units, *records[3:], route)))
        expected = (0x9e929206, 0x15d70e0c, 0x4e134cd9, 0xb99d4ae3, 0x49d67330,
                    0x5a35e7bf, 0x3f89d636, 0x3a8b93be, 0xe6446ed8)
        if kinds == (8,):
            expected = (0x0bc12a78, expected[1], 0x2813bc80, *expected[3:])
        if head == 38:
            expected = (0x44e87a3b, 0xbac675c2, 0x4efcacc3, expected[3], 0x131467b7,
                        0x820d55bd, *expected[6:])
        assert len(route) == 16 and sums == expected, (kinds, sums)
    print("PASS level 7 reinforcement and route with empty, occupied and stacked cells")


def check_level_seven(scenario):
    all_targets = LEVEL7_RACE2 + LEVEL7_RACE3
    cases = (
        ("race 2 removed", LEVEL7_RACE2, 160, 9, False),
        ("race 3 removed", LEVEL7_RACE3, 160, 9, False),
        ("one target remains", all_targets[:-1], 160, 8, False),
        ("objective met before poll", all_targets, 159, 8, False),
        ("all targets removed", all_targets, 160, 0, True),
    )
    for label, casualties, frame, event_count, victory in cases:
        actual, data = sample_poll(scenario, frame, casualties, victory)
        display = [(9, startup["OBJ_C"], 1, 0, 0), (7, 0x8004000f, 0, 0, 0)] if victory else []
        expected = (frame, 0, 0, int(victory), int(victory), 2, 6, event_count, int(not victory), display)
        if actual != expected:
            raise SystemExit(f"FAIL level 7 {label}: observed {actual!r}, expected {expected!r}")
        if victory:
            check_acknowledgement(data, f"level 7 {label}", 6, 0x40,
                                  [(31, 5, 0x468bf0, 0xffffffff, 640), (10, 0, 0, 0, 0)])
            notice = struct.unpack_from("<2I", data, FRAME_STATE.size + OUTCOME.size + ACK.size)
            if notice != (0x800100bd, 100):
                raise SystemExit(f"FAIL level 7 closing notice: observed {notice!r}")
        print(f"PASS level 7 {label} at tick {frame}")


def capture_elimination_targets(scenario, races):
    # The original scan reaches this instruction with EBX holding a unit it counted.
    matched, hook, target = 0x45885a, 0x38d300, 0x38d000
    saved = probe.get(matched, 5)
    assert saved == b"\xb9\x01\x00\x00\x00"
    probe.put(hook, probe.assemble(f"movl %ebx,{target}\nmovl $1,%ecx\npushl $0x45885f\nret"))
    body = ""
    for race, expected_count in races:
        body += (poke(target + 4, expected_count + 1, 4) + "1:\n" + call(0x4587a8, race, 1) +
                 "testl %eax,%eax\njnz 2f\n" + emit(target, 4) +
                 f"movl {target},%eax\nxorl %edx,%edx\nmovl $0x42bfb4,%edi\ncall *%edi\n" +
                 f"decl {target + 4}\njnz 1b\n2:\n" + poke(target, 0, 4) + emit(target, 4))
    probe.jump(matched, hook)
    try:
        data = loaded["original"](0, ground_click=False, scenario=scenario, extra_snapshot=body)
    finally:
        probe.put(matched, saved)
    # The loaded replay emits a final minimap and two redraw tables after the snapshot.
    trailer = loaded["MINIMAP_SIZE"] + 0x4800 + 16
    groups = [[]]
    for thing, in struct.iter_unpack("<I", data[FRAME_STATE.size:-trailer]):
        if thing:
            groups[-1].append(thing)
        else:
            groups.append([])
    counts = tuple(len(group) for group in groups[:-1])
    targets = [thing for group in groups[:-1] for thing in group]
    if groups[-1] or counts != tuple(count for _, count in races) or len(set(targets)) != len(targets):
        raise SystemExit(f"FAIL {scenario[0]} elimination target capture: observed counts {counts}, expected {races}")
    return targets


def check_elimination_campaign(scenarios):
    for index, scenario in enumerate(scenarios):
        level = scenario[2]
        if level not in ELIMINATION_CASES:
            continue
        leader, events, live_slots, races = ELIMINATION_CASES[level]
        side, mission = divmod(index, 10)
        targets = capture_elimination_targets(scenario, races)
        partial, _ = sample_poll(scenario, 160, targets[:-1], False)
        complete, _ = sample_poll(scenario, 160, targets, False)
        expected_partial = (160, 0, 0, 0, 0, leader, mission, events, live_slots, [])
        final = mission == 6
        display = [(9, startup["OBJ_C"], 1, 0, 0), (7, 0x8004000f + side, 0, 0, 0)]
        expected_complete = (160, int(not final), 0, int(final), 1, leader, mission, 0, 0, display)
        for label, actual, expected in (("one target remains", partial, expected_partial),
                                        ("all targets removed", complete, expected_complete)):
            if actual != expected:
                raise SystemExit(f"FAIL level {level} {label}: observed {actual!r}, expected {expected!r}")
        print(f"PASS level {level} elimination with one of {len(targets)} targets remaining and with all removed")


def rendered_visibility(scenario, setup, snapshot, timers, tag=0):
    # The last edge in 0x414888 passes a clipping scratch pair at EBP-32.
    # Tag only that edge. Compare the exact address with both profile 2 reads.
    writer, compare = 0x414841, 0x45d548
    saved = probe.get(writer, 6), probe.get(compare, 5)
    assert saved == (bytes.fromhex("8955e48955e0"), bytes.fromhex("31c06689d8"))
    mark = f"movl ${tag},-32(%ebp)" if tag else ""
    probe.put(0x389a00, probe.assemble(f"""
        mov %edx,-28(%ebp)
        mov %edx,-32(%ebp)
        cmpl $0x4149dd,8(%ebp)
        jne 1f
        mov %eax,0x389114
        {mark}
    1:  pushl $0x414847
        ret
    """))
    probe.put(0x389300, probe.assemble("""
        xor %eax,%eax
        mov %bx,%ax
        cmp $5,%eax
        jne 1f
        push %edx
        push %ecx
        mov 0x389110,%edx
        cmp $64,%edx
        jae 2f
        imul $24,%edx
        mov 0x389114,%ecx
        mov %ecx,0x389400(%edx)
        lea 28(%esp),%ecx
        mov %ecx,0x389404(%edx)
        mov 28(%esp),%ecx
        mov %ecx,0x389408(%edx)
        mov 40(%esp),%ecx
        mov %ecx,0x38940c(%edx)
        mov %ebp,0x389410(%edx)
        mov 0x542530,%ecx
        mov %ecx,0x389414(%edx)
    2:  incl 0x389110
        pop %ecx
        pop %edx
    1:  pushl $0x45d54d
        ret
    """))
    probe.jump(writer, 0x389a00)
    probe.jump(compare, 0x389300)
    try:
        data = loaded["original"](0, render="sequence", ground_click=False, scenario=scenario,
                                  reset_visibility=True, after_click=setup + poke(0x389110, 0, 4),
                                  after_presentation=snapshot + emit(0x389110, 4) + emit(0x389400, 64*24))
    finally:
        probe.put(writer, saved[0])
        probe.put(compare, saved[1])
    count = struct.unpack_from("<I", data, len(data) - 1540)[0]
    reads = list(struct.iter_unpack("<6I", data[-1536:]))[:count]
    expected = [(0x1fee3c, 0x1fee3c, tag, actor, 0x513e90, tick)
                for tick in timers for actor in (0x50587c, 0x513d1c)]
    if count != len(expected) or reads != expected:
        raise SystemExit(f"FAIL level 66 visibility: {count} reads, first {reads[:2]}, last {reads[-2:]}")
    return data[:-1540]


def check_special_hits(scenarios):
    # Campaign index, victim, attacker, unit record, removal timer,
    # then the sound resource and CRCs of the recruit table and timer samples.
    cases = (
        (3, 350, 548, 20, 118, (0x80020084, 0xc99e4fe1, 0x29e5786c)),
        (4, 48, 9, 28, 120, (0x80020084, 0xc99e4fe1, 0x19fa37e1)),
        (6, 36, 3, 4, 120, (0x80020032, 0x76fd8bef, 0xc9229313)),
        (9, 5, 17, 2, 117, (0x80020032, 0xe1413f15, 0x3e54277)),
        (16, 469, 15, 191, 117, (0x80020032, 0x789f6caa, 0x1b1433a5)),
        (19, 36, 825, 3, 120, (0x8002003c, 0x6076effc, 0x9a22c12c)),
        (32, 21, 2, 16, 117, (0x8002003c, 0xd35c7fdf, 0xcabcd6f5)),
        (33, 72, 77, 5, 120, (0x8002003d, 0x624eb0d2, 0xd168c895)),
        (37, 264, 1201, 10, 120, (0x8002003c, 0xe519838a, 0x4163412b)),
        (37, 808, 1201, 74, 120, (0x80020032, 0x6ab9774f, 0x293e1a9d)),
    )
    sound, hook, entry = 0x38d040, 0x38d300, 0x47c264
    saved = probe.get(entry, 5)
    assert saved == b"\x51\x56\x57\x31\xc9"
    probe.put(hook, probe.assemble(f"movl %ebx,{sound}; pushl %ecx; pushl %esi; pushl %edi; "
                                   "xorl %ecx,%ecx; pushl $0x47c269; ret"))
    probe.jump(entry, hook)
    try:
        for index, victim, actor, unit, removal, expected in cases:
            setup = poke(0x542530, 96, 4)
            if (index, victim) in ((6, 36), (37, 264)):
                setup += "pushl $2;pushl $0;pushl $123;\n" + call(0x42c75c, 54 if index == 6 else 64, 2, 0, 131)
            setup += poke(sound, 0, 4) + call(0x45aa4c, actor, victim, 0xfc18, 0)
            t, u = 0x5044a0 + 124 * victim, 0x4ea7a0 + 120 * unit
            sample = (emit(0x542530, 4) + emit(t, 4) + emit(t + 8, 1) + emit(u + 16, 2) +
                      emit(u + 21, 1) + emit(u + 37, 1) + emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) +
                      emit(0x54412c, 6))
            snapshot = emit(sound, 4) + emit(0x4b6594, 140) + sample + (loaded["timer_tick"]() + sample) * (removal - 95)
            if index == 9:
                data = rendered_visibility(scenarios[index], setup, snapshot, range(97, 118))
            else:
                data = loaded["original"](0, ground_click=False, scenario=scenarios[index],
                                          reset_visibility=True, after_click=setup,
                                          extra_snapshot=snapshot)[FRAME_STATE.size:]
            frames = data[144:144 + 27 * (removal - 94)]
            actual = (struct.unpack_from("<I", data)[0], zlib.crc32(data[4:144]), zlib.crc32(frames))
            if actual != expected:
                raise SystemExit(f"FAIL special hit {index}/{victim}: {actual} vs {expected}")
    finally:
        probe.put(entry, saved)
    for tag in (0, 0x17654321):
        rendered_visibility(scenarios[9], "", loaded["timer_tick"]() * 22, range(1, 23), tag)
    print("PASS level 66 rendered minimap and profile 2 visibility on timers 1 through 22")
    print("PASS special unit death sounds, recruit records and every timer through result processing")


def check_special_casualties(scenarios):
    # level, thing, subtype, leader, loss, completion, events after timer 159
    cases = ((4, 350, 7, 344, 1, 0, 0), (5, 48, 7, 8, 0, 0, 11),
             (7, 36, 54, 2, 0, 2, 0), (66, 5, 54, 4, 1, 0, 0),
             (14, 469, 54, 6, 0, 0, 12), (75, 36, 64, 823, 1, 0, 0),
             (24, 21, 64, 1, 1, 0, 0), (25, 72, 65, 4, 1, 0, 0),
             (52, 264, 64, 1236, 1, 0, 0), (52, 808, 54, 1236, 0, 0, 4))
    observe = emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) + emit(LEADER, 2)
    for level, thing, subtype, leader, loss, final, events in cases:
        scenario = next(s for s in scenarios if s[2] == level)
        setup = poke(0x542530, 158, 4)
        if level == 7 or (level == 52 and subtype == 64):
            setup += "pushl $2;pushl $0;pushl $123;\n" + call(0x42c75c, subtype, 2, 0, 131)
        actor = 0x5044a0 + 124 * thing
        snapshot = (emit(actor, 2) + call(0x42bfb4, thing, 0) + emit(actor, 2) + observe +
                    loaded["timer_tick"]() + observe + emit(0x542530, 4) + emit(0x4b3ae4, 4))
        data = loaded["original"](0, ground_click=False, scenario=scenario,
                                  after_click=setup, extra_snapshot=snapshot)
        actual = struct.unpack_from("<BB11HII", data, FRAME_STATE.size)
        expected = (subtype, 2, 0, 0, loss, final, 0, leader,
                    0, loss, final, int(bool(loss or final)), leader, 159, events)
        if actual != expected:
            raise SystemExit(f"FAIL level {level} casualty {thing}: {actual} vs {expected}")
    print("PASS campaign casualty results before the objective poll and after timer 159")


def check_lethal_leader_hit(scenario):
    # Level 1, attacker 7 (seat 4), leader 1. Compare every timer through defeat.
    sample = struct.Struct("<I6HBBBHIIH")
    unit = 0x4ea7a0 + 120
    observe = (emit(0x542530, 4) + emit(LEADER, 2) + emit(RESULT_FLAGS, 6) +
               emit(RESULT_SCREEN, 2) + emit(unit + 16, 2) + emit(unit + 21, 1) +
               emit(0x5044a0 + 124, 4) + emit(0x54412c, 4) + emit(0x54412c + 3 * 257, 6))
    for start, fallen, removed, defeat in ((136, 145, 157, 160), (159, 169, 181, 320)):
        setup = poke(0x542530, start, 4) + call(0x45aa4c, 7, 1, 0xfc18, 0)
        snapshot = observe + (loaded["timer_tick"]() + observe) * (defeat - start)
        data = loaded["original"](0, ground_click=False, scenario=scenario,
                                  after_click=setup, extra_snapshot=snapshot)
        for tick in range(start, defeat + 1):
            actual = sample.unpack_from(data, FRAME_STATE.size + sample.size * (tick - start))
            leader, lost = int(tick < removed), int(tick == defeat)
            state = 2 if tick < fallen else 3 if leader else 0
            # The freed thing slot is reused at 311, without restoring the leader.
            thing = (12, 2, 1) if leader else (5, 6, 0) if tick >= 311 else (0, 0, 0)
            scores = (4885, 2425) if tick >= 311 else (4500, 2700)
            expected = (tick, leader, 0, lost, 0, lost, 0, state, *thing, *scores, 1)
            if actual != expected:
                raise SystemExit(f"FAIL lethal hit at {start}, timer {tick}: {actual} vs {expected}")
        print(f"PASS level 1 lethal hit at {start}, removal {removed}, defeat {defeat}")


def check_campaign_leaders(scenarios):
    result = 0x38d000
    fresh = struct.Struct("<I4H")
    tick = 0x542530
    direct = struct.Struct("<I4H")
    defeat = struct.Struct("<I5HI")
    snapshot = (call(0x459d48, 1) + f"movl %eax,{result}\n" + emit(result, 4) + emit(RESULT_FLAGS, 6) +
                emit(LEADER, 2) +
                f"movzwl {LEADER},%eax\nmovl %eax,{result + 4}\n" + poke(LEADER, 0, 2) +
                call(0x459d48, 1) + f"movl %eax,{result}\n" + emit(result, 4) +
                emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) +
                f"movl {result + 4},%eax\nmovw %ax,{LEADER}\n" + poke(RESULT_FLAGS + 2, 0, 2) +
                f"movzwl {LEADER},%eax\nxorl %edx,%edx\nmovl $0x42bfb4,%edi\ncall *%edi\n" +
                poke(tick, 159, 4) + loaded["timer_tick"]() + emit(tick, 4) + emit(RESULT_FLAGS, 6) +
                emit(RESULT_SCREEN, 2) + emit(LEADER, 2) + emit(0x4b3ae4, 4))
    assert len(scenarios) == 40
    for scenario in scenarios:
        data = loaded["original"](0, ground_click=False, scenario=scenario, extra_snapshot=snapshot)
        won, win, loss, final, leader = fresh.unpack_from(data, FRAME_STATE.size)
        if (won, win, loss, final) != (0, 0, 0, 0) or not leader:
            raise SystemExit(f"FAIL fresh {scenario[0]}: result {won}, flags {(win, loss, final)}, leader {leader}")
        immediate = direct.unpack_from(data, FRAME_STATE.size + fresh.size)
        if immediate != (0, 0, 1, 0, 0):
            raise SystemExit(f"FAIL {scenario[0]} missing leader before timer: {immediate!r}")
        actual = defeat.unpack_from(data, FRAME_STATE.size + fresh.size + direct.size)
        if actual != (160, 0, 1, 0, 1, 0, 0):
            raise SystemExit(f"FAIL {scenario[0]} leader removed at tick 160: observed {actual!r}")
    print("PASS all 40 campaign objective records fresh and after leader removal")


def check_level_seventeen(scenario):
    observe = emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) + emit(0x544124, 4)
    for balance, victory in ((9999, 0), (10000, 1)):
        setup = poke(0x542530, 159, 4) + poke(0x544124, balance, 4)
        data = loaded["original"](1, ground_click=False, scenario=scenario, after_click=setup, extra_snapshot=observe)
        actual = struct.unpack_from("<4HI", data, FRAME_STATE.size)
        if actual != (victory, 0, 0, victory, balance):
            raise SystemExit(f"FAIL level 17 with balance {balance}: observed {actual!r}")
    print("PASS level 17 balance threshold at 9,999 and 10,000")


def check_player_counts(scenarios):
    levels = (
        (2, (1, 1, 5, 0, 1, 0), 3),
        (8, (1, 1, 7, 0, 0, 0), 4),
        (15, (1, 0, 5, 0, 1, 0), 3),
    )
    for level, minimum, events in levels:
        scenario = next(s for s in scenarios if s[2] == level)
        targets = capture_elimination_targets(scenario, ((0, 4), (1, 6))) if level == 15 else []
        cases = []
        for slot, count in enumerate(minimum):
            if count:
                below = (*minimum[:slot], count - 1, *minimum[slot + 1:])
                cases.append((f"building class {slot} below threshold", below, 2, targets, 0))
        if level == 8:
            cases.append(("only wrong race meets unit threshold", minimum, 1, targets, 0))
        if level == 15:
            cases.append(("one enemy remains", minimum, 2, targets[:-1], 0))
        cases.append(("all thresholds met", minimum, 2, targets, 1))
        for label, counts, unit_count, casualties, victory in cases:
            setup = "".join(call(0x42bfb4, thing, 0) for thing in casualties)
            setup += poke(0x542530, 159, 4)
            setup += "".join(poke(BUILDING_COUNTS + slot, count, 1) for slot, count in enumerate(counts))
            observe = emit(0x542530, 4) + emit(BUILDING_COUNTS, 6)
            expected_counts = counts
            if level == 8:
                # Put a qualifying count in race 0 even when the leader's race 1 is below its minimum.
                setup += poke(RACE_UNIT_COUNTS + 6, 2, 1) + poke(RACE_UNIT_COUNTS + 16, unit_count, 1)
                observe += emit(RACE_UNIT_COUNTS + 6, 1) + emit(RACE_UNIT_COUNTS + 16, 1)
                expected_counts = (*counts, 2, unit_count)
            observe += emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) + emit(0x4b3ae4, 4)
            data = loaded["original"](1, ground_click=False, scenario=scenario, after_click=setup,
                                      extra_snapshot=observe)
            actual = struct.unpack_from(f"<I{len(expected_counts)}B4HI", data, FRAME_STATE.size)
            expected = (160, *expected_counts, victory, 0, 0, victory, 0 if victory else events)
            if actual != expected:
                raise SystemExit(f"FAIL level {level} {label}: observed {actual!r}, expected {expected!r}")
        print(f"PASS level {level} player count thresholds at tick 160")


def check_leader_location(scenarios):
    levels = (
        (61, 1, (68, 86), 12, ((2, 2, 1), (3, 2, 0), (-2, -2, 1), (-3, -2, 0), (2, 3, 0), (-2, -3, 0))),
        (59, 1, (89, 82), 7, ((-2, -2, 1), (-3, -2, 0), (2, 0, 1), (2, 3, 0))),
        (26, 2, (159, 10), 14, ((2, 0, 1), (3, 0, 0), (2, 3, 0))),
    )
    for level, leader, target, events, positions in levels:
        scenario = next(s for s in scenarios if s[2] == level)
        for dx, dy, victory in positions:
            x, y = target[0] + dx, target[1] + dy
            point, passable = 0x38d000, 0x38d004
            setup = poke(point, x | (y << 16), 4) + f"""
                movzwl {LEADER},%eax
                xorl %ebx,%ebx
                movl ${point},%edx
                movl $0x425568,%edi
                call *%edi
                movl %eax,{passable}
                testl %eax,%eax
                jz 1f
                movzwl {LEADER},%eax
                imull $0x7c,%eax,%edx
                addl $0x5044a4,%edx
                movl ${point},%ebx
                movl $0x42e140,%edi
                call *%edi
            1:
            """ + poke(0x542530, 159, 4)
            cell = loaded["MAP"] + 2 * (y * 192 + x)
            observe = (emit(0x542530, 4) + emit(passable, 4) + emit(0x5440f4, 4) +
                       emit(0x5044a4 + leader * 0x7c, 4) + emit(cell, 2) +
                       emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) + emit(0x4b3ae4, 4))
            data = loaded["original"](1, ground_click=False, scenario=scenario, after_click=setup,
                                      extra_snapshot=observe)
            tick, allowed, tx, ty, lx, ly, occupants, win, loss, final, phase, remaining = struct.unpack_from(
                "<2I4h5HI", data, FRAME_STATE.size,
            )
            actual = (tick, allowed, tx, ty, lx, ly, occupants & 0x7ff, win, loss, final, phase, remaining)
            expected = (160, 1, *target, x, y, leader, victory, 0, 0, victory, 0 if victory else events)
            if actual != expected:
                raise SystemExit(f"FAIL level {level} leader offset ({dx}, {dy}): observed {actual!r}, expected {expected!r}")
        print(f"PASS level {level} leader location thresholds at tick 160")


def check_level_twenty(scenario):
    targets = (282, 283, 284)
    partial, _ = sample_poll(scenario, 160, targets[:-1], False)
    complete, _ = sample_poll(scenario, 160, targets, False)
    display = [(9, startup["OBJ_C"], 1, 0, 0), (7, 0x80040011, 0, 0, 0)]
    cases = (
        ("one matching subtype remains", partial, (160, 0, 0, 0, 0, 1, 5, 4, 1, [])),
        ("all matching subtypes removed", complete, (160, 1, 0, 0, 1, 1, 5, 0, 0, display)),
    )
    for label, actual, expected in cases:
        if actual != expected:
            raise SystemExit(f"FAIL level 20 {label}: observed {actual!r}, expected {expected!r}")
        print(f"PASS level 20 {label} at tick 160")


def prepare_cell_move(thing, x, y):
    point = 0x38d010
    coordinates = 0x5044a4 + 0x7c * thing
    return poke(point, x | (y << 16), 4) + call(0x42e140, thing, coordinates, point)


def check_level_one_edges(scenario):
    # Isolate record +40 after the elimination test has succeeded.
    base = "".join(f"andb $0x7f,{0x5044b0 + 124*t}\n" for t in RACE2_THINGS)
    base += poke(0x542530, 159, 4) + poke(0x54412c, 500, 4)
    unit = 0x5044a0 + 124 * 7
    observe = (emit(0x542530, 4) + emit(RESULT_FLAGS, 6) + emit(0x54412c, 4) +
               emit(unit + 1, 1) + emit(unit + 4, 4) + emit(unit + 16, 1))
    for x, y in ((80, 191), (80, 0), (0, 80), (191, 80)):
        for hidden in (0, 32):
            setup = base + prepare_cell_move(7, x, y) + poke(unit + 16, hidden, 1)
            data = loaded["original"](1, ground_click=False, scenario=scenario,
                                      after_click=setup, extra_snapshot=observe)
            actual = struct.unpack_from("<I3HIBHHB", data, FRAME_STATE.size)
            expected = (160, int(bool(hidden)), 0, 0, 500, 2, x, y, hidden)
            assert actual == expected, (x, y, hidden, actual, expected)
    print("PASS level 1 visible and hidden units on all four edges")


def check_loss_limit(scenario):
    # Record 13 tests signed word counters before counting the delivery.
    observe = (emit(0x542530, 4) + emit(0x54418e, 6) + emit(RESULT_FLAGS, 6) +
               emit(RESULT_SCREEN, 2) + emit(0x4b3ae4, 4))
    for initial, remaining, x, won in ((10, 7, 174, 0), (10, 7, 178, 1),
                                        (10, 6, 174, 0), (10, 6, 178, 0),
                                        (0xffff, 0, 178, 1), (3, 0xffff, 178, 0),
                                        (32767, 0xffff, 178, 0)):
        setup = (prepare_cell_move(8, x, 8) + poke(0x54418e, initial, 2) +
                 poke(0x544190, remaining, 2) + poke(0x542530, 159, 4))
        out = loaded["original"](1, ground_click=False, scenario=scenario,
                                 after_click=setup, extra_snapshot=observe)
        actual = struct.unpack_from("<I7HI", out, FRAME_STATE.size)
        expected = (160, initial, remaining, 3, won, 0, 0, won, 0 if won else 5)
        if actual != expected:
            raise SystemExit(f"FAIL level 11 counters {initial}/{remaining} x={x}: {actual} expected {expected}")
    print("PASS level 11 signed loss limit and delivery at tick 160")


def check_region_poll(scenario, label, marker, moves, casualties, victory, pending_events):
    setup = "".join(call(0x42bfb4, thing, 0) for thing in casualties)
    observe = (emit(0x542530, 4) + emit(0x5440f4, 4) + emit(RESULT_FLAGS, 6) +
               emit(RESULT_SCREEN, 2) + emit(0x4b3ae4, 4))
    expected = (160, *marker, victory, 0, 0, victory, 0 if victory else pending_events)
    heads = {}
    for thing, (x, y) in moves:
        coordinates = 0x5044a4 + 0x7c * thing
        setup += prepare_cell_move(thing, x, y)
        observe += emit(coordinates, 4)
        expected += (x, y)
        heads[(x, y)] = thing
    for x, y in heads:
        observe += emit(loaded["MAP"] + 2 * (y * 192 + x), 2)
    setup += poke(0x542530, 159, 4)
    out = loaded["original"](1, ground_click=False, scenario=scenario, after_click=setup, extra_snapshot=observe)
    state = struct.Struct("<I2h4HI" + "2h" * len(moves))
    actual = state.unpack_from(out, FRAME_STATE.size)
    cell_words = struct.unpack_from(f"<{len(heads)}H", out, FRAME_STATE.size + state.size)
    actual += tuple(word & 0x7ff for word in cell_words)
    expected += tuple(heads.values())
    if actual != expected:
        raise SystemExit(f"FAIL level {scenario[2]} {label}: observed {actual!r}, expected {expected!r}")


def check_region_objectives(scenarios):
    # Each fixture lists the original object, map marker, boundary cells, and pending event count.
    cases = (
        (4, 350, (165, 184), (163, 183), (167, 183), 3),
        (6, 264, (174, 21), (51, 183), (55, 180), 4),
        (11, 8, (176, 9), (174, 8), (178, 8), 5),
        (12, 595, (5, 187), (16, 4), (22, 4), 3),
        (19, 41, (61, 37), (59, 36), (63, 36), 4),
        (24, 21, (156, 177), (154, 176), (158, 176), 5),
        (25, 72, (47, 5), (45, 4), (48, 5), 12),
        (27, 10, (190, 190), (188, 189), (191, 189), 6),
        (56, 2, (1, 1), (4, 0), (3, 0), 5),
        (66, 5, (138, 62), (141, 62), (139, 61), 4),
    )
    for level, thing, marker, outside, inside, events in cases:
        scenario = next(s for s in scenarios if s[2] == level)
        leader = {6: 3, 12: 34}.get(level)
        required_moves = [(leader, marker)] if leader else []
        casualties = {4: (435,), 12: (389,)}.get(level, ())
        check_region_poll(scenario, "object outside area", marker, [*required_moves, (thing, outside)],
                          casualties, 0, events)
        check_region_poll(scenario, "object inside area", marker, [*required_moves, (thing, inside)],
                          casualties, 1, events)
        if leader:
            check_region_poll(scenario, "leader short of marker", marker, [(thing, inside)], casualties, 0, events)
        print(f"PASS level {level} objective area boundaries at tick 160")

    scenario = next(s for s in scenarios if s[2] == 16)
    objects = (39, 94, 95, 100, 104, 108, 109, 112, 117, 118)
    packed = [(thing, (11, 5)) for thing in objects]
    check_region_poll(scenario, "nine objects inside area", (8, 7), packed[:-1], (), 0, 3)
    check_region_poll(scenario, "ten objects inside area", (8, 7), packed, (), 1, 3)
    print("PASS level 16 nine and ten stacked objects at tick 160")


def check_level_eighteen(scenario):
    race = capture_elimination_targets(scenario, ((1, 47),))
    neutral = (*range(364, 424), 861, 862, 863, 865, 866, 867)
    cases = (
        ("one neutral remains", (*race, *neutral[:-1]), 0),
        ("one race target remains", (*race[:-1], *neutral), 0),
        ("both groups removed", (*race, *neutral), 1),
    )
    for label, casualties, victory in cases:
        actual, _ = sample_poll(scenario, 160, casualties, False)
        display = [(9, startup["OBJ_C"], 1, 0, 0), (7, 0x80040011, 0, 0, 0)] if victory else []
        expected = (160, victory, 0, 0, victory, 1, 3, 0 if victory else 3, 0, display)
        if actual != expected:
            raise SystemExit(f"FAIL level 18 {label}: observed {actual!r}, expected {expected!r}")
    print("PASS level 18 race and neutral groups at tick 160")


def check_level_twenty_eight(scenario):
    positions = [(63 + x, 30 + y) for y in range(3) for x in range(3)] + [(67, 33)]
    animate, created = 0x41aee6, 0x41ae89
    clock_hook, creation_hook = 0x38d700, 0x38d780
    count_at, spawned, results = 0x38d040, 0x38d044, 0x38d100
    saved = {address: probe.get(address, 5) for address in (animate, created)}
    # Supply the missing asynchronous time update around each original nested pump.
    viewports = (
        0x4a3ef299, 0x6cf67000, 0x6cf67000, 0x6cf67000, 0x6cf67000,
        0x48144e2e, 0x48144e2e, 0x48144e2e, 0x48144e2e, 0xb59c5e50,
        0xb59c5e50, 0xb59c5e50, 0xb59c5e50, 0x1652399e, 0x1652399e,
        0x1652399e, 0x1652399e, 0x3ef3b013, 0x3ef3b013, 0x3ef3b013,
        0x3ef3b013, 0x18d44503, 0x18d44503, 0x18d44503, 0x18d44503,
    )
    # Log the visible 518 by 453 region, sprite phase and state after
    # each nested 0x41bb84 returns. Keep the caller's registers intact.
    crc, _ = loaded["install_crc"]()
    probe.put(clock_hook, probe.assemble(f"""
        pushfl
        addl $80,0x4c29ec
        incl {count_at}
        popfl
        movl $0x41bb84,%eax
        call *%eax
        pushal
        movl {count_at},%edi
        shll $4,%edi
        addl $0x38d900,%edi
        movl 0x542530,%eax
        stosl
        movl {spawned},%eax
        imull $124,%eax
        movzbl 0x5044a8(%eax),%ecx
        movzwl 0x5044a2(%eax),%eax
        imull $120,%eax
        movb 0x4ea7b5(%eax),%ch
        movl %ecx,%eax
        stosl
        movl 0x5440e2,%eax
        stosl
        movl $-1,%eax
        movl ${loaded['PRESENTED_PIXELS']},%esi
        movl $453,%ebx
        movl ${crc},%edx
    1:  movl $518,%ecx
        call *%edx
        addl $122,%esi
        decl %ebx
        jnz 1b
        notl %eax
        stosl
        popal
        pushl $0x41aeeb
        ret
    """))
    probe.put(creation_hook, probe.assemble(f"""
        movl %eax,{spawned}
        xorl %ebx,%ebx
        movw %ax,%bx
        pushl $0x41ae8e
        ret
    """))
    probe.jump(animate, clock_hook)
    probe.jump(created, creation_hook)
    try:
        for count in (8, 10, 9):
            setup = (prepare_cell_move(1, 66, 32) + prepare_cell_move(40, 68, 31) +
                     poke(count_at, 0, 4) + poke(spawned, 0, 4))
            for index, (x, y) in enumerate(positions[:count]):
                setup += f"pushl $1\npushl $0\npushl ${y}\n" + call(0x42c75c, 0x33, 2, 0, x)
                setup += f"movl %eax,{results + 4 * index}\n"
            setup += poke(0x542530, 159, 4)
            observe = (emit(0x542530, 4) + emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) + emit(0x4b3ae4, 4) +
                       emit(count_at, 8) + emit(0x5440e2, 4) + emit(loaded["MAP"] + 2 * (32 * 192 + 66), 2) + f"""
                movl {spawned},%edi
                imull $0x7c,%edi
                leal 0x5044a0(%edi),%esi
                movw $0xe9,%dx
                movl $8,%ecx
                rep outsb
                movzwl 0x5044a2(%edi),%esi
                imull $0x78,%esi
                addl $0x4ea7b5,%esi
                movl $1,%ecx
                rep outsb
            """ + emit(results, 4 * count))
            for x, y in positions[:count]:
                observe += emit(loaded["MAP"] + 2 * (y * 192 + x), 2)
            data = loaded["original"](1, ground_click=False, scenario=scenario, after_click=setup,
                                      extra_snapshot=observe, render="sequence", reset_visibility=True,
                                      after_presentation=emit(0x5044a0 + 142*124, 10) +
                                      emit(0x4ea7a0 + 118*120 + 97, 8) + emit(0x38d910, 25 * 16))
            response = struct.unpack_from("<BBHHHBBII", data, len(data) - 418)
            motion = (92, 67, 5, 5) if count == 9 else (94, 69, 2, 0)
            assert response == (12, 2, 118, *motion, 16, 72 * 192 + 97), response
            fields = struct.unpack_from(f"<I4H4IHBBH2hB{count}I{count}H", data, FRAME_STATE.size)
            tick, win, loss, final, phase, events, pumps, actor, camera, head, subtype, kind, _, x, y, animation, *things = fields
            victory = int(count == 9)
            actual = (tick, win, loss, final, phase, events, pumps)
            expected = (185, 0, 0, 1, 1, 0, 25) if victory else (160, 0, 0, 0, 0, 29, 0)
            ids = things[:count]
            occupants = [word & 0x7ff for word in things[count:]]
            if actual != expected or ids != occupants or 0 in ids or len(set(ids)) != count:
                raise SystemExit(f"FAIL level 28 with {count} of subtype 0x33: {actual!r}, expected {expected!r}; "
                                 f"created {ids!r}, occupants {occupants!r}")
            if victory:
                for i, sample in enumerate(struct.iter_unpack("<4I", data[-400:])):
                    phase_state = (i // 4 + 1) | (0x5100 if i < 24 else 0)
                    assert sample == (161 + i, phase_state, 0x37161b0b, viewports[i]), (i, sample)
                sequence = (head & 0x7ff, subtype, kind, x, y, animation, camera)
                if not actor or sequence != (actor, 0x3c, 2, 66, 32, 0, 0x37161b0b):
                    raise SystemExit(f"FAIL level 28 completed sequence: thing {actor}, state {sequence!r}")
            elif actor:
                raise SystemExit(f"FAIL level 28 unexpected sequence unit {actor} with {count} of subtype 0x33")
    finally:
        for address, original in saved.items():
            probe.put(address, original)
    print("PASS level 28 exact count of nine units and nested sequence through tick 185")


def check_level_seventy_three(scenario):
    targets = capture_elimination_targets(scenario, ((2, 20), (0, 10), (1, 5)))
    cases = (
        (191, 191, targets, 0),
        (197, 198, targets, 0),
        (198, 198, targets[:-1], 0),
        (198, 198, targets, 1),
    )
    point = 0x38d010
    for x, y, casualties, victory in cases:
        setup = "".join(call(0x42bfb4, thing, 0) for thing in casualties)
        # The source marker is off the map. Write coordinates without linking a map cell.
        setup += poke(point, x | (y << 16), 4) + call(0x426da4, 2, point) + poke(0x542530, 159, 4)
        observe = (emit(0x542530, 4) + emit(0x5440f4, 4) + emit(0x5044a4 + 2 * 0x7c, 4) +
                   emit(RESULT_FLAGS, 6) + emit(RESULT_SCREEN, 2) + emit(0x4b3ae4, 4))
        data = loaded["original"](1, ground_click=False, scenario=scenario, after_click=setup,
                                  extra_snapshot=observe)
        actual = struct.unpack_from("<I4h4HI", data, FRAME_STATE.size)
        expected = (160, 200, 200, x, y, victory, 0, 0, victory, 0 if victory else 3)
        if actual != expected:
            raise SystemExit(f"FAIL level 73 at ({x}, {y}) with {len(casualties)} removals: "
                             f"observed {actual!r}, expected {expected!r}")
    # Sweep the full byte coordinate domain in one guest run. The low bytes
    # wrap independently. Test both passability flags at each winning point.
    count = point + 4
    setup = "".join(call(0x42bfb4, thing, 0) for thing in targets)
    setup += poke(point, 0, 4) + poke(count, 0, 4) + "scan73:\n"
    setup += call(0x426da4, 2, point) + call(0x459d48, 1)
    setup += f"testl %eax,%eax; jz next73; cmpl $1,%eax; jne bad73; incl {count}\n"
    for flag in (0, 1):
        setup += call(0x425568, 2, point, flag) + "testl %eax,%eax; jnz bad73\n"
    for axis in (point, point + 2):
        setup += f"cmpw $198,{axis}; jb bad73; cmpw $202,{axis}; ja bad73\n"
    setup += (f"next73: incb {point}; jnz scan73; incb {point + 2}; jnz scan73; jmp done73\n"
              f"bad73: movl $-1,{count}\ndone73:\n")
    data = loaded["original"](1, ground_click=False, scenario=scenario, after_click=setup,
                              extra_snapshot=emit(point, 8))
    result = struct.unpack_from("<hhI", data, FRAME_STATE.size)
    if result != (0, 0, 25):
        raise SystemExit(f"FAIL level 73 coordinate sweep (x, y, wins): {result}")
    print("PASS level 73 all 25 winning positions fail both passability checks")
    print("PASS level 73 elimination and off-map marker with prepared coordinates at tick 160")


def check_level_seventy_five(scenario):
    targets = capture_elimination_targets(scenario, ((3, 114),))
    marker = (186, 175)
    check_region_poll(scenario, "unit outside area", marker, [(36, (184, 174))], targets, 0, 3)
    check_region_poll(scenario, "race target remains", marker, [(36, (188, 174))], targets[:-1], 0, 3)
    check_region_poll(scenario, "both requirements met", marker, [(36, (188, 174))], targets, 1, 3)
    print("PASS level 75 unit delivery and race elimination at tick 160")


def main():
    mutations = {"--mutate": (0x41a78f, b"\x75", b"\x74"),
                 "--mutate-final": (0x41a7b5, b"\x52", b"\x4e"),
                 "--mutate-third-race": (0x4589df, b"\x03", b"\x02"),
                 "--mutate-building-counts": (0x4589b2, b"\x06", b"\x04"),
                 "--mutate-leader-location": (0x458b68, b"\x7f", b"\x7d"),
                 "--mutate-subtype": (0x458a46, b"\x75", b"\xeb"),
                 "--mutate-area-count": (0x458fc2, b"\x7d", b"\x7f"),
                 "--mutate-exact-nine": (0x45958d, b"\x09", b"\x08")}
    if len(sys.argv) > 2 or (len(sys.argv) == 2 and sys.argv[1] not in mutations):
        raise SystemExit(f"usage: {sys.argv[0]} [{' | '.join(mutations)}]")
    saved_movie = probe.get(RESULT_MOVIE, 5)
    mutation = mutations.get(sys.argv[1]) if len(sys.argv) == 2 else None
    if mutation:
        address, original, changed = mutation
        assert probe.get(address, 1) == original
        probe.put(address, changed)
    try:
        install_movie_stub()
        scenarios = [s for s in startup["scenarios"](all_campaign=True) if not s[3]]
        check_level_one_edges(next(s for s in scenarios if s[2] == 1))
        check_level_one(next(s for s in scenarios if s[2] == 1))
        check_level_seven_spawn(next(s for s in scenarios if s[2] == 7))
        check_level_seven_occupants(next(s for s in scenarios if s[2] == 7))
        check_level_seven(next(s for s in scenarios if s[2] == 7))
        check_level_seventeen(next(s for s in scenarios if s[2] == 17))
        check_level_twenty(next(s for s in scenarios if s[2] == 20))
        check_player_counts(scenarios)
        check_leader_location(scenarios)
        check_loss_limit(next(s for s in scenarios if s[2] == 11))
        check_region_objectives(scenarios)
        check_level_eighteen(next(s for s in scenarios if s[2] == 18))
        check_level_twenty_eight(next(s for s in scenarios if s[2] == 28))
        check_level_seventy_three(next(s for s in scenarios if s[2] == 73))
        check_level_seventy_five(next(s for s in scenarios if s[2] == 75))
        check_elimination_campaign(scenarios)
        check_special_hits(scenarios)
        check_special_casualties(scenarios)
        check_lethal_leader_hit(next(s for s in scenarios if s[2] == 1))
        check_campaign_leaders(scenarios)
    finally:
        probe.put(RESULT_MOVIE, saved_movie)
        if mutation:
            probe.put(address, original)


if __name__ == "__main__":
    main()
