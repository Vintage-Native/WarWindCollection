#!/usr/bin/env python3
"""Check the original campaign's deferred health trigger and immediate timer trigger."""
from pathlib import Path
import runpy
import struct
import sys


loaded = runpy.run_path(str(Path(__file__).with_name("check-loaded-move.py")))
probe, emit, poke = (loaded[name] for name in ("probe", "emit", "poke"))
THING = 0x5044a0 + 102 * 0x7c
UNIT = 0x4ea7a0 + 37 * 0x78
TRACE_COUNT, ACTION_ARGS, TRACE = 0x388400, 0x388410, 0x389000
IMMEDIATE_STATE = 0x388420
LIMIT = 2048
RECORD = struct.Struct("<IBBH")
OUTCOME = struct.Struct("<124s120s3I")
MINIMAP_FOOTER = 0x3000 + 0x4800 + 16


def install_trace():
    condition, action, immediate = 0x388000, 0x388100, 0x388200
    immediate_return = 0x388300
    probe.put(TRACE_COUNT, bytes(4))
    probe.put(ACTION_ARGS, bytes(12))
    probe.put(IMMEDIATE_STATE, bytes(12))
    start = f"""
        pushfl
        pushal
        movl {TRACE_COUNT},%ebp
        cmpl ${LIMIT},%ebp
        jae 2f
        incl {TRACE_COUNT}
        leal {TRACE}(,%ebp,8),%ebp
    """
    end = """
        movl 0x542530,%eax
        movl %eax,(%ebp)
    2:
        popal
        popfl
    """
    # The condition call already ran. Reproduce its caller's test and branch.
    probe.put(condition, probe.assemble(start + """
        movb %al,4(%ebp)
        movl (%edi),%edx
        movb %dl,5(%ebp)
        movw %cx,6(%ebp)
    """ + end + """
        testb %al,%al
        jz 1f
        pushl $0x460205
        ret
    1:
        pushl $0x460324
        ret
    """))
    # Retain each call site's register arguments and original return address.
    for thunk, kind, resume in ((action, 2, 0x439398), (immediate, 3, immediate_return)):
        observe = ""
        if kind == 3:
            observe = f"movl {UNIT + 0x23},%ecx\nmovl %ecx,{IMMEDIATE_STATE}\nmovl %edx,{IMMEDIATE_STATE + 8}\n"
        probe.put(thunk, probe.assemble(start + f"""
        movb ${kind},4(%ebp)
        movb %bl,5(%ebp)
        movw %ax,6(%ebp)
        {observe}
        cmpl $2,%ebx
        jne 1f
        movl (%edx),%eax
        movl %eax,{ACTION_ARGS}
        movl 8(%edx),%edx
        movl (%edx),%eax
        movl %eax,{ACTION_ARGS + 4}
        movl 8(%edx),%edx
        movl (%edx),%eax
        movl %eax,{ACTION_ARGS + 8}
    1:
    """ + end + f"""
        pushl ${resume}
        jmp *0x4b6e44(,%ebx,4)
    """))
    probe.put(immediate_return, probe.assemble(f"""
        pushl %eax
        movl {UNIT + 0x23},%eax
        movl %eax,{IMMEDIATE_STATE + 4}
        popl %eax
        pushl $0x460239
        ret
    """))
    originals = {}
    for site, target, opcodes in (
        (0x4601fd, condition, bytes.fromhex("84c00f841f010000")),
        (0x439391, action, bytes.fromhex("ff149d446e4b00")),
        (0x460232, immediate, bytes.fromhex("ff149d446e4b00")),
    ):
        assert probe.get(site, len(opcodes)) == opcodes
        originals[site] = opcodes
        probe.put(site, b"\xe9" + struct.pack("<i", target - site - 5) + b"\x90" * (len(opcodes) - 5))
    return originals


def capture(frames, snapshot="", **fixture):
    trace = emit(TRACE_COUNT, 4) + emit(TRACE, LIMIT * RECORD.size) + snapshot
    prepared = bool(snapshot)
    data = loaded["original"](frames, capture_tables=prepared, extra_snapshot=trace, **fixture)
    end = len(data) - MINIMAP_FOOTER
    at = loaded["LAYOUT"].size + (loaded["TABLE_SNAPSHOT"].size if prepared else 0)
    count, = struct.unpack_from("<I", data, at)
    if count >= LIMIT:
        raise SystemExit("FAIL trigger dispatch: trace overflow")
    start = at + 4
    records = list(RECORD.iter_unpack(data[start:start + count * RECORD.size]))
    return records, data[start + LIMIT * RECORD.size:end]


def conditions(frame, accepted=()):
    return [(frame, int(slot in accepted), 4 if slot < 26 else 7, slot) for slot in range(39)]


def route(unit, snapshot):
    _, _, heap_base, heap_size, *_ = loaded["SCRIPT_HEADER"].unpack_from(snapshot, OUTCOME.size)
    heap = snapshot[-heap_size:]
    node, tail = struct.unpack_from("<II", unit, 4)
    result, seen = [], set()
    last = 0
    while node:
        if node in seen or not heap_base <= node <= heap_base + heap_size - 12:
            raise SystemExit(f"FAIL trigger dispatch: invalid waypoint {node:#x}")
        seen.add(node)
        x, y, extra, successor = struct.unpack_from("<HHII", heap, node - heap_base)
        result.append((x, y, extra))
        last, node = node, successor
    if last != tail:
        raise SystemExit("FAIL trigger dispatch: waypoint tail differs")
    return result


def check_action_selection():
    """Observe action 2's temporary selection and the actual order call."""
    sites = ((0x45fb12, 0x41cb5c), (0x45fb4a, 0x41c730), (0x45fcd9, 0x4287ec),
             (0x45fd76, 0x428004), (0x45fdb8, 0x41cb5c), (0x45fdfa, 0x41c730))
    base = 0x386600
    probe.put(base, bytes(32 * len(sites)))
    saved = {}
    try:
        for i, (site, target) in enumerate(sites):
            addr, buf = 0x386100 + 0x60*i, base + 32*i
            saved[site] = probe.get(site, 5)
            assert saved[site] == b"\xe8" + struct.pack("<i", target-site-5)
            probe.put(site, b"\xe8" + struct.pack("<i", addr-site-5))
            probe.put(addr, probe.assemble(f"""
                movl %eax,{buf}
                movl %edx,{buf+4}
                movl %ebx,{buf+8}
                movl %ecx,{buf+12}
                pushl %eax
                movl 8(%esp),%eax
                movl %eax,{buf+16}
                movl 12(%esp),%eax
                movl %eax,{buf+20}
                movzwl 0x4b2640,%eax
                movl %eax,{buf+24}
                incl {buf+28}
                popl %eax
                pushl ${target}
                ret
            """))
        _, data = capture(1, emit(base, 32 * len(sites)), after_click=poke(UNIT + 16, 20, 2))
        calls = list(struct.iter_unpack("<8I", data))
        assert [c[7] for c in calls] == [1, 1, 1, 0, 1, 1]
        assert (calls[0][0], calls[4][0]) == (1, 102)
        assert calls[1][:6] == (102, 0, 0, 1, 4, 0)
        assert calls[2][:4] == (191, 140, 4, 0x0d740c0c)
        assert calls[5][:6] == (1, 0, 0, 1, 1, 0)
        assert [c[6] for c in calls] == [1, 1, 102, 0, 102, 1]
    finally:
        for site, code in saved.items():
            probe.put(site, code)
    print("PASS original action 2 temporary selection, ground order and restoration")


def check_threshold(health):
    observe = emit(THING, 0x7c) + emit(UNIT, 0x78) + emit(ACTION_ARGS, 12) + loaded["script_snapshot"]()
    records, snapshot = capture(1, observe, after_click=poke(UNIT + 0x10, health, 2))
    fired = health <= 20
    expected = conditions(0, (0, 25) if fired else ())
    if fired:
        expected.append((1, 2, 2, 102))
    if records != expected:
        raise SystemExit(f"FAIL trigger dispatch at {health} HP: "
                         f"accepted calls {[r for r in records if r[1]]}")
    ((thing, unit, *args), (slots, lists)), = loaded["table_frames"](
        snapshot, OUTCOME, 1, 1, "trigger dispatch",
    )
    if (thing[0], *struct.unpack_from("<3H", thing, 2)) != (33, 37, 124, 151):
        raise SystemExit(f"FAIL trigger dispatch at {health} HP: unexpected thing")
    if struct.unpack_from("<H", unit, 0x10)[0] != health or probe.get(0x4b3c39 + 33 * 32, 2) != b"\x28\x00":
        raise SystemExit(f"FAIL trigger dispatch at {health} HP: unexpected health or maximum")

    flags, = struct.unpack_from("<I", thing, 0x10)
    action = struct.unpack_from("<2I", thing, 0x29)
    unit_flags, = struct.unpack_from("<I", unit, 0x23)
    goal = struct.unpack_from("<2H", unit, 0x54)
    actual = (flags, action, unit_flags, goal, args, route(unit, snapshot), slots[0], slots[25], lists[101])
    if fired:
        expected = (0x80000082, (0, 0), 0x1000, (140, 191), [140, 191, 0],
                    [(124, 152, 0), (128, 157, 0), (139, 163, 0), (142, 166, 0), (140, 191, 0)],
                    None, None, ([26], []))
    else:
        expected = (0x80000080, (8, 0), 0, (0, 0), [0, 0, 0], [],
                    (4, 9, 1, 1, [(2, 4), (0, 256), (0, 1)], [102]),
                    (4, 2, 1, 1, [(2, 2), (0, 140), (0, 191), (0, 0)], [102]),
                    ([26, 25, 0], [676, 674, 675, 104, 673, 680, 106, 266, 107, 283, 103, 101, 102]))
    if actual != expected:
        raise SystemExit(f"FAIL trigger dispatch at {health} HP: observed {actual!r}")
    print(f"PASS level 1 trigger dispatch at {health} HP")


def check_immediate():
    scenario = next(run for run in loaded["startup"]["scenarios"](all_campaign=True) if run[2] == 4)
    first, second = (0x5044a0 + i * 0x7c for i in (433, 432))
    layout = struct.Struct("<2H7I")
    observe = (emit(first + 2, 2) + emit(second + 2, 2) + emit(first + 0x29, 8) + emit(second + 0x29, 8) +
               emit(IMMEDIATE_STATE, 12) + loaded["script_snapshot"]())
    members = [433, 432, 434, 427, 426, 425, 445, 446, 430, 429, 448, 428, 447, 431, 451, 450,
               453, 449, 440, 452, 443, 441, 459, 436, 444, 435, 442, 455, 458, 439, 454, 456, 457]
    for ticks in (102, 203):
        if ticks == 102:
            # Let the loaded countdown run. Clear the target bit just before
            # the firing tick so the action's store can be observed directly.
            prelude = loaded["timer_tick"]() * 101 + f"andl $~0x400,{UNIT + 0x23}\n"
            records, snapshot = capture(1, observe, scenario=scenario, ground_click=False, after_click=prelude)
        else:
            records, snapshot = capture(ticks, observe, scenario=scenario, ground_click=False)
        expected = []
        for frame in range(ticks):
            fired = frame in (0, 101, 202)
            expected.extend(((frame, 0, 1, 0), (frame, int(fired), 5, 1)))
            if fired:
                expected.append((frame, 3, 4, 433))
        if records != expected:
            raise SystemExit(f"FAIL level 4 immediate trigger by tick {ticks}: "
                             f"accepted calls {[r for r in records if r[1]]}")
        ((first_unit, second_unit, first_action, first_args, second_action, second_args,
          before, after, action_args), (slots, lists)), = loaded["table_frames"](
            snapshot, layout, ticks, 1, "immediate trigger",
        )
        if (first_unit, second_unit, first_action, first_args, second_action, second_args, action_args) != (
            37, 36, 0, 0, 4, 0, 0,
        ):
            raise SystemExit("FAIL level 4 immediate trigger: thing or argument state differs")
        if (before & 0x400, after & 0x400) != (0 if ticks == 102 else 0x400, 0x400):
            raise SystemExit(f"FAIL level 4 immediate trigger by tick {ticks}: unit flags {before:#x} -> {after:#x}")
        if (slots[1], lists[432], lists[431]) != (
            (5, 4, 0, 0, [(0, 100), (0, 100), (2, 3)], members),
            ([1], [434, 432, 433]), ([1], [434, 432, 433]),
        ):
            raise SystemExit("FAIL level 4 immediate trigger: countdown, slot or group differs")
        print(f"PASS level 4 immediate trigger through tick {ticks}")


def main():
    if sys.argv[1:] not in ([], ["--mutate"], ["--mutate-immediate"]):
        raise SystemExit(f"usage: {sys.argv[0]} [--mutate | --mutate-immediate]")
    originals = install_trace()
    try:
        if sys.argv[1:] == ["--mutate-immediate"]:
            probe.put(0x460232, b"\x90" * 7)
            check_immediate()
            return
        if sys.argv[1:] == ["--mutate"]:
            originals[0x45f4ea] = probe.get(0x45f4ea, 1)
            assert originals[0x45f4ea] == b"\x7f"
            probe.put(0x45f4ea, b"\x7d")  # Reject equality instead of accepting it.
        records, remainder = capture(36)
        if remainder or records != [entry for frame in range(36) for entry in conditions(frame)]:
            raise SystemExit("FAIL level 1 trigger dispatch: original ground-click trace differs")
        print("PASS 1,404 rejected trigger conditions during the level 1 move")
        for health in (21, 20, 19):
            check_threshold(health)
        check_action_selection()
        check_immediate()
    finally:
        for address, code in originals.items():
            probe.put(address, code)


if __name__ == "__main__":
    main()
