#!/usr/bin/env python3
"""Check original campaign AI dispatch and periodic world updates."""
from pathlib import Path
import runpy
import struct
import sys


loaded = runpy.run_path(str(Path(__file__).with_name("check-loaded-move.py")))
probe, emit, poke = (loaded[key] for key in ("probe", "emit", "poke"))
FRAME = 0x542530
AI_ENABLED = 0x4b2663
TRIGGERS_ENABLED = 0x4b2666
TRACE_COUNT, TRACE = 0x388400, 0x390000
LIMIT = 20000
RECORD = struct.Struct("<4I")
AI_TARGETS = (0x4774f4, 0x477e7c, 0x4775c0, *(0x4774f8,) * 5)
THING_8, UNIT_35 = 0x5044a0 + 8 * 0x7c, 0x4ea7a0 + 35 * 0x78

# Log the call site and any register argument used by the check.
CALLS = (
    (0x41bcda, 0x4601c8, False),
    (0x41a79f, 0x459d48, True),
    (0x41a8f3, 0x42a42c, False),
    (0x41a8f8, 0x42aa64, False),
    (0x41a925, 0x451768, True),
    (0x41a959, 0x4295a8, False),
    (0x41bcfb, 0x4578a0, True),
    (0x4775c3, 0x492c50, True),
    (0x4775ca, 0x4916e0, True),
    (0x4775d1, 0x499c70, True),
    (0x4774fb, 0x492c50, True),
    (0x477502, 0x493480, True),
    (0x477509, 0x4916e0, True),
    (0x477510, 0x4793ac, True),
    (0x477517, 0x499c70, True),
    (0x41bd08, 0x47e004, False),
)
INDIRECT = 0x4578b2


def install_trace():
    saved = {}
    for index, (site, target, argument) in enumerate((*CALLS, (INDIRECT, None, True))):
        hook = 0x386000 + index * 0x100
        if target is None:
            opcodes = bytes.fromhex("ff1495c4664b00")
            tail = f"pushl ${site + len(opcodes)}\njmp *0x4b66c4(,%edx,4)"
        else:
            opcodes = b"\xe8" + struct.pack("<i", target - site - 5)
            tail = f"pushl ${site + len(opcodes)}\npushl ${target}\nret"
        assert probe.get(site, len(opcodes)) == opcodes
        saved[site] = opcodes
        if site == 0x41a79f:
            # The call's AX contains the player number.
            first = "movzwl %ax,%eax\nmovl %eax,8(%ebp)"
        elif argument:
            first = "movl %eax,8(%ebp)"
        else:
            first = "movl $0,8(%ebp)"
        last = "movl %edx,12(%ebp)" if site == INDIRECT else "movl $0,12(%ebp)"
        probe.put(hook, probe.assemble(f"""
            pushfl
            pushal
            movl {TRACE_COUNT},%ebp
            cmpl ${LIMIT},%ebp
            jae 1f
            incl {TRACE_COUNT}
            shll $4,%ebp
            addl ${TRACE},%ebp
            {first}
            {last}
            movl {FRAME},%eax
            movl %eax,(%ebp)
            movl ${site},4(%ebp)
        1:
            popal
            popfl
            {tail}
        """))
        probe.put(site, b"\xe9" + struct.pack("<i", hook - site - 5) + b"\x90" * (len(opcodes) - 5))
    return saved


def capture(scenario, frames, setup=""):
    observe = emit(TRACE_COUNT, 4) + emit(TRACE, LIMIT * RECORD.size)
    data = loaded["original"](frames, scenario=scenario, ground_click=False,
                              after_click=poke(TRACE_COUNT, 0, 4) + setup, extra_snapshot=observe)
    size = loaded["LAYOUT"].size
    count, = struct.unpack_from("<I", data, size)
    if count >= LIMIT:
        raise SystemExit("FAIL AI scheduler trace overflow")
    return list(RECORD.iter_unpack(data[size + 4:size + 4 + count * RECORD.size]))


def expected_calls(frames, profiles, *, ai=True, triggers=True, fog=True, start=0):
    records = []
    for previous in range(start, start + frames):
        tick = previous + 1
        if triggers:
            records.append((previous, 0x41bcda, 0, 0))
        if tick % 160 == 0:
            records.append((tick, 0x41a79f, 1, 0))
        if tick % 16 == 0:
            if fog:
                records.append((tick, 0x41a8f3, 0, 0))
            records.append((tick, 0x41a8f8, 0, 0))
        if tick % 28 == 0:
            records.append((tick, 0x41a925, tick % 420, 0))
        records.append((tick, 0x41a959, 0, 0))
        if ai:
            for player, profile in enumerate(profiles):
                records.extend(((tick, 0x41bcfb, player, 0), (tick, INDIRECT, player, profile)))
                if profile == 2:
                    records.extend((tick, site, player, 0) for site in (0x4775c3, 0x4775ca, 0x4775d1))
                if profile >= 3:
                    records.extend((tick, site, player, 0) for site in
                                   (0x4774fb, 0x477502, 0x477509, 0x477510, 0x477517))
        records.append((tick, 0x41bd08, 0, 0))
    return records


def check_trace(label, actual, expected):
    for index, (got, want) in enumerate(zip(actual, expected)):
        if got != want:
            raise SystemExit(f"FAIL {label} call {index}: observed {got!r}, expected {want!r}")
    if len(actual) != len(expected):
        raise SystemExit(f"FAIL {label}: observed {len(actual)} calls, expected {len(expected)}")
    print(f"PASS {label} ({len(actual)} calls)")


def check_scheduler(level_one, level_four):
    initial = (1, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0)
    check_trace("level 1 periodic scheduler through tick 448", capture(level_one, 448), expected_calls(448, initial))
    other = (1, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    check_trace("level 4 AI profile 3", capture(level_four, 4), expected_calls(4, other))
    # Exercise independent gates on tick 112, a multiple of both 16 and 28.
    setup = poke(FRAME, 111, 4) + poke(AI_ENABLED, 0, 1)
    check_trace("AI disabled", capture(level_one, 1, setup), expected_calls(1, initial, ai=False, start=111))
    setup = poke(FRAME, 111, 4) + poke(TRIGGERS_ENABLED, 0, 1) + poke(0x4b266d, 1, 1)
    check_trace("triggers disabled and visibility clear suppressed", capture(level_one, 1, setup),
                expected_calls(1, initial, triggers=False, fog=False, start=111))


def check_periodic_state(scenario):
    sentinels = ((0x545190, 0x61), (0x54560f, 0x72), (0x545610, 0x2e), (0x550a0f, 0x3f))
    for tick, visibility, cache in ((15, 0, 0), (16, 0, 0), (17, 0, 0), (16, 1, 0), (16, 0, 1), (16, 1, 1)):
        setup = poke(FRAME, tick - 1, 4) + poke(0x4b266d, visibility, 1) + poke(0x4b3c2c, cache, 1)
        setup += "".join(poke(address, value, 1) for address, value in sentinels)
        observe = emit(FRAME, 4) + emit(0x4b266d, 1) + emit(0x4b3c2c, 1)
        observe += "".join(emit(address, 1) for address, _ in sentinels)
        data = loaded["original"](1, scenario=scenario, ground_click=False, after_click=setup,
                                  extra_snapshot=observe)
        actual = struct.unpack_from("<I6B", data, loaded["LAYOUT"].size)
        values = tuple(255 if tick == 16 and not flag else value
                       for flag, (_, value) in zip((visibility, visibility, cache, cache), sentinels))
        expected = (tick, visibility, 0, *values)
        if actual != expected:
            raise SystemExit(f"FAIL periodic visibility state at tick {tick}: observed {actual!r}, expected {expected!r}")
    print("PASS level 1 visibility and cache gates around tick 16")

    units = tuple(0x4ea7a0 + 0x78 * i for i in (1, 40, 85))
    prepared_units = ((99, 59), (69, 0), (59, 118))
    updated_units = (99, 60, 70, 0, 59, 119)
    balances = (37, *range(101, 112))
    flags = (4, 8, 8, 8, 8, 8, 8, 8, 8, 0, 8, 0)
    observe = emit(FRAME, 4) + "".join(emit(unit + 0x10, 3) for unit in units)
    observe += "".join(emit(0x54412c + i * 0x101, 4) + emit(0x544194 + i * 0x101, 1) for i in range(12))
    setup = "".join(poke(unit + 0x10, hp, 2) + poke(unit + 0x12, charge, 1)
                    for unit, (hp, charge) in zip(units, prepared_units))
    setup += "".join(poke(0x54412c + i * 0x101, balance, 4) for i, balance in enumerate(balances))
    for tick in (27, 28, 29, 419, 420, 421):
        data = loaded["original"](1, scenario=scenario, ground_click=False,
                                  after_click=setup + poke(FRAME, tick - 1, 4), extra_snapshot=observe)
        actual = struct.unpack_from("<I" + "HB" * 3 + "IB" * 12, data, loaded["LAYOUT"].size)
        stats = updated_units if tick in (28, 420) else tuple(value for pair in prepared_units for value in pair)
        players = tuple(value for balance, flag in zip(balances, flags)
                        for value in (5000 if tick == 420 and flag & 8 else balance, flag))
        expected = (tick, *stats, *players)
        if actual != expected:
            raise SystemExit(f"FAIL periodic state at tick {tick}: observed {actual!r}, expected {expected!r}")
    print("PASS level 1 periodic unit state and player balances around ticks 28 and 420")


def check_first_ai_routes(scenario):
    site, hook, orders = 0x4746c2, 0x387200, 0x388800
    route_count = TRACE_COUNT + 4
    saved = probe.get(site, 5)
    assert saved == bytes.fromhex("e8b1f4fcff")
    probe.put(hook, probe.assemble(f"""
        pushfl
        pushal
        movl {route_count},%ebp
        cmpl $16,%ebp
        jae 1f
        imull $24,%ebp
        addl ${orders},%ebp
        movl %eax,0(%ebp)
        movl %edx,4(%ebp)
        movl %ebx,8(%ebp)
        movl %ecx,12(%ebp)
        movl {FRAME},%eax
        movl %eax,16(%ebp)
        movl 0x61de10,%eax
        movl 12(%eax),%eax
        movl %eax,20(%ebp)
        incl {route_count}
    1:
        popal
        popfl
        pushl $0x4746c7
        pushl $0x443b78
        ret
    """))
    probe.jump(site, hook)
    unit, thing = UNIT_35, THING_8
    route_calls = (
        (8, 56, 109, 55, 110, 0x309e0bb9),
        (218, 24, 85, 23, 85, 0x736878f1),
        (219, 23, 84, 24, 83, 0x37fab32d),
        (220, 54, 109, 55, 108, 0x7987ae4f),
        (263, 50, 111, 49, 110, 0xbfbae06b),
        (677, 18, 160, 19, 159, 0xce1bc19d),
        (678, 22, 155, 23, 154, 0xcaf7da99),
    )
    expected_calls = [(thing_id, sx, sy, dx, dy, 0x42da38, 1, rng)
                      for thing_id, sx, sy, dx, dy, rng in route_calls]
    capacity = 16 * 24
    observe = (emit(route_count, 4) + emit(orders, capacity) + emit(thing + 0x10, 1) +
               emit(unit + 2, 10) + emit(unit + 0x15, 1) + emit(unit + 0x54, 4) + f"""
        movl {unit + 4},%esi
        testl %esi,%esi
        jz 1f
        movw $0xe9,%dx
        movl $12,%ecx
        rep outsb
        jmp 2f
    1:
    """ + emit(orders + capacity, 12) + "2:\n")
    try:
        for enabled in (True, False):
            setup = poke(route_count, 0, 4) + poke(AI_ENABLED, int(enabled), 1)
            data = loaded["original"](1, scenario=scenario, ground_click=False, after_click=setup,
                                      extra_snapshot=observe)
            size = loaded["LAYOUT"].size
            count, = struct.unpack_from("<I", data, size)
            if count >= 16:
                raise SystemExit("FAIL first AI routes: trace overflow")
            records = list(struct.iter_unpack("<I4H3I", data[size + 4:size + 4 + count * 24]))
            want = expected_calls if enabled else []
            if records != want:
                raise SystemExit(f"FAIL first AI routes with AI enabled={enabled}: observed {records!r}, expected {want!r}")
            flags, target, head, tail, mode, gx, gy, wx, wy, parameter, successor = struct.unpack_from(
                "<BHIIB4H2I", data, size + 4 + capacity,
            )
            actual = (flags, target, bool(head), head == tail, mode, gx, gy, wx, wy, parameter, successor)
            want = (0x82, 0, True, True, 0, 55, 110, 55, 110, 0, 0) if enabled else (
                0x80, 0, False, True, 0, 0, 0, 0, 0, 0, 0,
            )
            if actual != want:
                raise SystemExit(f"FAIL thing 8 after first AI tick: observed {actual!r}, expected {want!r}")
    finally:
        probe.put(site, saved)
    print("PASS level 1 first-tick AI routes, RNG states and thing 8 waypoint")


def check_route_execution(scenario):
    map_base = loaded["MAP"]
    source, dest = (map_base + 2 * (y * 192 + x) for x, y in ((56, 109), (55, 110)))
    observe = (emit(FRAME, 4) + emit(THING_8 + 4, 4) + emit(THING_8 + 0x10, 1) +
               emit(UNIT_35 + 4, 8) + emit(source, 2) + emit(dest, 2))
    layout = struct.Struct("<I2HB2I2H")
    for enabled in (True, False):
        setup = poke(AI_ENABLED, int(enabled), 1) + (loaded["timer_tick"]() + observe) * 8
        out = loaded["original"](0, scenario=scenario, ground_click=False, after_click=setup)
        for tick, x, y, flags, head, tail, origin, destination in layout.iter_unpack(out[:8 * layout.size]):
            arrived = enabled and tick >= 5
            location = (55, 110) if arrived else (56, 109)
            actual = (x, y, flags, bool(head), head == tail, origin & 0x7ff, destination & 0x7ff)
            expected = (*location, 0x82 if enabled else 0x80,
                        enabled and tick < 8, True, 0 if arrived else 8, 8 if arrived else 0)
            if actual != expected:
                raise SystemExit(f"FAIL thing 8 occupancy at tick {tick} with AI enabled={enabled}: "
                                 f"observed {actual!r}, expected {expected!r}")
    print("PASS level 1 AI route arrival at tick 5 and waypoint cleanup at tick 8")


def check_ai_house(scenario):
    site, hook, construction = 0x4362ba, 0x387400, 0x388a00
    saved = probe.get(site, 5)
    assert saved == bytes.fromhex("e875570100")
    player, house, previous = 0x544122 + 2 * 0x101, 0x5044a0 + 437 * 0x7c, 0x5044a0 + 166 * 0x7c
    probe.put(hook, probe.assemble(f"""
        pushfl
        pushal
        incl {construction}
        movl %eax,{construction + 4}
        movl %edx,{construction + 8}
        movl %ebx,{construction + 12}
        movl %ecx,{construction + 16}
        movl 36(%esp),%eax
        movl %eax,{construction + 20}
        movl {FRAME},%eax
        movl %eax,{construction + 24}
        movl {player + 2},%eax
        movl %eax,{construction + 28}
        popal
        popfl
        pushl $0x4362bf
        pushl $0x44ba34
        ret
    """))
    probe.jump(site, hook)
    cell = loaded["MAP"] + 2 * (49 * 192 + 53)
    snapshot = (emit(FRAME, 4) + emit(player + 2, 4) + emit(player + 0x81, 2) + emit(house, 8) +
                emit(house + 0x18, 1) + emit(previous + 0x3d, 2) + emit(cell, 2))
    layout = struct.Struct("<2IHBB3HB2H")
    frames = 16
    try:
        for enabled in (True, False):
            setup = poke(AI_ENABLED, int(enabled), 1) + (loaded["timer_tick"]() + snapshot) * frames
            setup += emit(construction, 32)
            data = loaded["original"](0, scenario=scenario, ground_click=False, after_click=setup)
            for fields in layout.iter_unpack(data[:frames * layout.size]):
                tick, *values, occupancy = fields
                actual = (*values, occupancy & 0x7ff)
                expected = (400, 437, 8, 1, 25, 53, 49, 3, 437, 437) if enabled and tick >= 15 else (
                    1000, 166, 0, 0, 0, 0, 0, 0, 0, 0,
                )
                if actual != expected:
                    raise SystemExit(f"FAIL level 4 AI construction at tick {tick} with AI enabled={enabled}: "
                                     f"observed {actual!r}, expected {expected!r}")
            trace = struct.unpack_from("<8I", data, frames * layout.size)
            expected = (1, 8, 53, 49, 0, 3, 15, 400) if enabled else (0,) * 8
            if trace != expected:
                raise SystemExit(f"FAIL level 4 house creation call: observed {trace!r}, expected {expected!r}")
    finally:
        probe.put(site, saved)
    print("PASS level 4 AI house construction, cost, occupancy and house list at tick 15")


def main():
    mutations = {"--mutate-dispatch": (0x4b66cc, struct.pack("<I", AI_TARGETS[2]), struct.pack("<I", AI_TARGETS[3])),
                 "--mutate-period": (0x41a905, b"\x1c", b"\x1d"),
                 "--mutate-balance": (0x4518ed, b"\x75", b"\xeb"),
                 "--mutate-route": (0x4774e5, bytes.fromhex("e87acaffff"), b"\x90" * 5),
                 "--mutate-arrival": (0x4389f5, bytes.fromhex("e84657ffff"), b"\x90" * 5),
                 "--mutate-house-tail": (0x44bc7e, bytes.fromhex("6689b0a3415400"), b"\x90" * 7)}
    if len(sys.argv) > 2 or (len(sys.argv) == 2 and sys.argv[1] not in mutations):
        raise SystemExit(f"usage: {sys.argv[0]} [{' | '.join(mutations)}]")
    assert struct.unpack("<8I", probe.get(0x4b66c4, 32)) == AI_TARGETS
    saved = install_trace()
    try:
        if len(sys.argv) == 2:
            address, original, changed = mutations[sys.argv[1]]
            assert probe.get(address, len(original)) == original
            probe.put(address, changed)
            saved[address] = original
        scenarios = [s for s in loaded["startup"]["scenarios"](all_campaign=True) if not s[3]]
        one, four = (next(s for s in scenarios if s[2] == level) for level in (1, 4))
        check_scheduler(one, four)
        check_periodic_state(one)
        check_first_ai_routes(one)
        check_route_execution(one)
        check_ai_house(four)
    finally:
        for address, original in saved.items():
            probe.put(address, original)


if __name__ == "__main__":
    main()
