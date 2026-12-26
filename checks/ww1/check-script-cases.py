#!/usr/bin/env python3
"""Differential check of the cases of the scenario script 0x46060c (TASKS 2.1k6 part 7;
ww1::run_scenario_script with core/script_cases.cpp).

For each ported case (scenario id = LEVELS.DAT level), under the QEMU probe: the level loaded, 0x415f1c,
the state pokes of checks/ww1/check-ai-evaluate.py (lists linked, units on the map; seed = the id), the side
byte P[1].+0 and mission [0x4b66e8] that select the case, [0x4b66ec] = 0; the trigger slots, T.+0x51 and
T.+0x31 cleared and T.+0x29, +0x2d, +0x10 bit 0x800 seeded (as checks/ww1/check-triggers.py); 0x41051c stubbed
to log. Then the real 0x46060c, unpatched. Port: the same state and ww1::run_scenario_script.
Compared: what checks/ww1/check-triggers.py compares (warnings, slots with arguments walked, T.+0x51 walked,
T.+0x29/+0x2d/+0x10, all other memory byte for byte, now including the AI blocks and players), plus every
thing's group list T.+0x31 walked (masked in the byte compare).

    python3 -I checks/ww1/check-script-cases.py [ids...]   # compare (default: every ported case)
    python3 -I checks/ww1/check-script-cases.py --mutate [ids...]   # one deliberate break per case: must fail
                                                       # (every ported id has one)
    python3 -I checks/ww1/check-script-cases.py --move-orders  # survey action 2 on loaded maps
    python3 -I checks/ww1/check-script-cases.py --grid     # QEMU references for the headless suite
"""
import importlib.util
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import qemu_probe  # noqa: E402,F401

spec = importlib.util.spec_from_file_location("check_triggers", here / "check-triggers.py")
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)
ev, cp = ct.ev, ct.cp

root = here.parents[1]
REGIONS = ev.REGIONS[:-1] + [(0x5e1dd0, 0x612550 - 0x5e1dd0), (0x4604e0, 75 * 4)]
ct.REGIONS = REGIONS
SIDE_MISSION = {1: (0, 0), 2: (0, 1), 3: (0, 2), 4: (0, 3), 5: (0, 4), 6: (0, 5), 7: (0, 6), 55: (0, 7), 61: (0, 8),
                66: (0, 9), 8: (1, 0), 9: (1, 1), 10: (1, 2), 11: (1, 3), 12: (1, 4), 13: (1, 5), 14: (1, 6), 59: (1, 7),
                64: (1, 8), 75: (1, 9), 15: (2, 0), 16: (2, 1), 17: (2, 2), 18: (2, 3), 19: (2, 4), 20: (2, 5),
                21: (2, 6), 56: (2, 7), 70: (2, 8), 72: (2, 9), 22: (3, 0), 23: (3, 1), 24: (3, 2), 25: (3, 3),
                26: (3, 4), 27: (3, 5), 28: (3, 6), 52: (3, 7), 63: (3, 8), 73: (3, 9)}
PORTED = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
          28, 52, 56, 63, 70, 72, 73, 59, 64, 75, 55, 61, 66]


def setup_asm(side, mission):
    return (f"movl ${ct.SLOTS},%edi\nmovl $50,%ecx\nxorl %eax,%eax\nrep stosl\n"
            "movl $0x5044a0,%edi\nmovl $0x800,%ecx\n7: movl $0,0x51(%edi)\nmovl $0,0x31(%edi)\nmovl %ecx,0x29(%edi)\n"
            "movl $0x5a5a5a5a,0x2d(%edi)\norl $0x800,0x10(%edi)\naddl $0x7c,%edi\nloop 7b\n"
            f"movl $0,{ct.LOGN}\nmovl $0,0x4b66ec\nmovb ${side},0x544122\nmovl ${mission},0x4b66e8\n")


def original(level, grid=False, *, move_orders=False):
    side, mission = SIDE_MISSION[level]
    path = cp.data_dir / "SCENARIO/LEVELS.DAT"
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, False, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    # Keep the loaded map fields for the action 2 survey. setup_asm still
    # initializes the script slots, group links and side/mission selection.
    if move_orders:
        pokes = []
    else:
        pokes, _ = ev.grid(state) if grid else ev.plan(state, level)
    body = build
    for a, x, size in pokes:
        body += {1: f"movb ${x},{a}\n", 2: f"movw ${x},{a}\n", 4: f"movl ${x},{a}\n"}[size]
    body += ct.stub() + ct.patch(0x41051c, "log_stub") + setup_asm(side, mission)
    body += f"movl 0x2f0ff8,%eax\nmovl %eax,{ct.START}\n"
    body += "".join(cp.dump(a, s) for a, s in REGIONS)
    body += (f"movl 0x2f0ff8,%eax\nmovl %eax,{ct.SAVED if hasattr(ct, 'SAVED') else 0x3c00f8}\n"
             "pushal\nmovl $0x46060c,%eax\ncall *%eax\npopal\n")
    body += "".join(cp.dump(a, s) for a, s in REGIONS) + cp.dump(ct.LOGN, 4) + cp.dump(ct.LOG, 8 * 64)
    body += (f"movl 0x2f0ff8,%ecx\nsubl {ct.START},%ecx\nmovl %ecx,{ct.START + 4}\n" + cp.dump(ct.START, 8) +
             f"movl {ct.START},%esi\nmovl {ct.START + 4},%ecx\nmovw $0xe9,%dx\nrep outsb\n")
    data = cp.run_loader(path, level, False, body)
    size = sum(s for _, s in REGIONS)
    at = 2 * size
    n = struct.unpack_from("<I", data, at)[0]
    log = [struct.unpack_from("<II", data, at + 4 + 8 * i) for i in range(min(n, 64))]
    start, hsize = struct.unpack_from("<II", data, at + 4 + 8 * 64)
    heap = data[at + 12 + 8 * 64:][:hsize]
    return data[:size], (data[size:2 * size], start, heap, log)


# One deliberate break per ported case; each must make that case's comparison fail.
MUTANTS = {
    1: ("    f.flag_and_free({{0x400, 1}, {0x2000, 1}});", "    f.flag_and_free({{0x400, 2}, {0x2000, 1}});"),
    2: ("f.scan(2, 4, -1, 0x2a, 0x62, 0x2b, 0x63)", "f.scan(2, 0, -1, 0x2a, 0x62, 0x2b, 0x63)"),
    3: ("    f.ai(6, 2, 0x10, 0);", "    f.ai(6, 2, 0x10, 1);"),
    4: ("    f.arg(3, 2);", "    f.arg(3, 0);"),
    5: ("f.flag_and_free_skip(0xa, 0x4617ee, {{0x200, 1}})", "f.flag_and_free_skip(0xb, 0x4617ee, {{0x200, 1}})"),
    6: ("    f.arg(second, 4);\n    f.arg(first, 4);", "    f.arg(first, 4);\n    f.arg(second, 4);"),
    7: ("    f.trigger(7, 2, f.list, 1, 1);", "    f.trigger(7, 3, f.list, 1, 1);"),
    8: ("    f.arg(5, 0);", "    f.arg(6, 0);"),
    9: ("        f.arg(t, 0);", "        f.arg(t, 1);"),
    10: ("f.flag_and_free({{0x100, 1}});  // 0x4629ab", "f.flag_and_free({{0x100, 2}});  // 0x4629ab"),
    11: ("    f.trigger(3, 9, f.list, 1, 1);  // 0x462c82", "    f.trigger(3, 8, f.list, 1, 1);  // 0x462c82"),
    12: ("    f.trigger(3, 9, f.list, 1, 1);  // 0x462f9a", "    f.trigger(3, 8, f.list, 1, 1);  // 0x462f9a"),
    13: ("    f.ai(9, 3, 1, 1);", "    f.ai(9, 3, 1, 0);"),
    14: ("f.trigger(5, 4, f.list, 0, 0);  // 0x4633e8", "f.trigger(5, 3, f.list, 0, 0);  // 0x4633e8"),
    59: ("f.ai(2, 2, 1, 0);  // 0x465c35", "f.ai(2, 2, 1, 1);  // 0x465c35"),
    64: ("f.ai(2, 4, 1, 1);  // 0x465cf0", "f.ai(2, 4, 1, 0);  // 0x465cf0"),
    75: ("f.ai(2, 2, 1, 0);  // 0x465f50", "f.ai(2, 2, 1, 1);  // 0x465f50"),
    15: ("f.ai(2, 2, 1, 0);  // 0x4636e5", "f.ai(2, 2, 1, 1);  // 0x4636e5"),
    16: ("f.ai(3, 3, 1, 1);  // 0x463b6f", "f.ai(3, 3, 1, 0);  // 0x463b6f"),
    17: ("f.ai(5, 2, 1, 0);  // 0x463c2b", "f.ai(5, 2, 1, 1);  // 0x463c2b"),
    18: ("f.ai(3, 2, 1, 0);  // 0x463e78", "f.ai(3, 2, 1, 1);  // 0x463e78"),
    19: ("f.ai(2, 2, 1, 0);  // 0x46405d", "f.ai(2, 2, 1, 1);  // 0x46405d"),
    20: ("f.ai(3, 3, 1, 0);  // 0x46414b", "f.ai(3, 3, 1, 1);  // 0x46414b"),
    21: ("f.ai(2, 2, 1, 0);  // 0x464525", "f.ai(2, 2, 1, 1);  // 0x464525"),
    22: ("f.ai(2, 2, 1, 0);  // 0x46473b", "f.ai(2, 2, 1, 1);  // 0x46473b"),
    23: ("f.ai(3, 2, 1, 0);  // 0x4649e7", "f.ai(3, 2, 1, 1);  // 0x4649e7"),
    24: ("f.ai(4, 2, 1, 0);  // 0x464b17", "f.ai(4, 2, 1, 1);  // 0x464b17"),
    25: ("f.ai(3, 2, 1, 0);  // 0x464caf", "f.ai(3, 2, 1, 1);  // 0x464caf"),
    26: ("f.ai(2, 2, 1, 0);  // 0x464dc5", "f.ai(2, 2, 1, 1);  // 0x464dc5"),
    27: ("f.ai(2, 2, 1, 0);  // 0x4651e5", "f.ai(2, 2, 1, 1);  // 0x4651e5"),
    28: ("f.ai(2, 2, 1, 0);  // 0x4654d3", "f.ai(2, 2, 1, 1);  // 0x4654d3"),
    52: ("f.ai(3, 2, 0x11, 0);  // 0x467625", "f.ai(3, 2, 0x11, 1);  // 0x467625"),
    56: ("f.ai(2, 4, 1, 1);  // 0x466833", "f.ai(2, 4, 1, 0);  // 0x466833"),
    70: ("f.ai(2, 2, 1, 0);  // 0x466ac3", "f.ai(2, 2, 1, 1);  // 0x466ac3"),
    63: ("f.ai(2, 4, 1, 1);  // 0x467f19", "f.ai(2, 4, 1, 0);  // 0x467f19"),
    72: ("f.ai(3, 4, 0x10, 1);  // 0x467456", "f.ai(3, 4, 0x10, 0);  // 0x467456"),
    73: ("f.ai(4, 4, 1, 1);  // 0x4681b9", "f.ai(4, 4, 1, 0);  // 0x4681b9"),
    55: ("f.ai(2, 4, 1, 1);  // 0x465af7", "f.ai(2, 4, 1, 0);  // 0x465af7"),
    61: ("f.ai(2, 2, 1, 0);  // 0x465b60", "f.ai(2, 2, 1, 1);  // 0x465b60"),
    66: ("f.ai(2, 2, 1, 0);  // 0x465bcc", "f.ai(2, 2, 1, 1);  // 0x465bcc"),
}


def port(before, work, mutate=None):
    source = (root / "source/ww1/core/script_cases.cpp").read_text()
    if mutate is not None:
        assert MUTANTS[mutate][0] in source, f"mutant {mutate} does not apply"
        source = source.replace(MUTANTS[mutate][0], MUTANTS[mutate][1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    m.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    maps_at = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    driver = f"""#include "core/script.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory m;
{mapping}    ww1::Heap heap(m);
    std::vector<std::uint32_t> log;
    const ww1::MessageSink report = [&](int level, std::uint32_t message) {{
        log.push_back(static_cast<std::uint32_t>(level)); log.push_back(message); return false; }};
    const ww1::Passage p = ww1::run_scenario_script(m, heap, std::span(state).subspan({maps_at}, 0x4800), report);
    std::fprintf(stderr, "R %x\\n", p.unported);
    std::ofstream out(argv[2], std::ios::binary);
    out.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
    std::vector<std::uint8_t> arena({ct.HEAP_DUMP:#x});
    for (std::uint32_t i = 0; i < arena.size(); ++i) arena[i] = m.u8({ct.HEAP_BASE:#x} + i, 0);
    out.write(reinterpret_cast<const char*>(arena.data()), static_cast<std::streamsize>(arena.size()));
    for (std::uint32_t v : log) std::printf("%u\\n", v);
}}
"""
    files = ("exe", "passability", "pass_maps", "region_map", "cell_chains", "things", "resources", "mission_start",
             "walk_cost", "cars", "carry_over", "ai_block", "heap", "lists", "script", "script_frame", "script_cases")
    binary = work / ("driver" if mutate is None else f"driver-{mutate}")
    if not binary.exists():
        (work / "script_cases.cpp").write_text(source)
        (work / "driver.cpp").write_text(driver)
        # Include the real header tree. Shared source files also contain
        # mission routines unrelated to scenario initialization.
        strip = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2",
                        "-ffunction-sections", strip, "-I", root / "source/ww1", "-o", binary,
                        work / "driver.cpp", work / "script_cases.cpp"] +
                       [root / "source/ww1/core" / f"{n}.cpp" for n in files if n != "script_cases"], check=True)
    (work / "state.bin").write_bytes(before)
    result = subprocess.run([binary, work / "state.bin", work / "after.bin"], capture_output=True,
                            text=True, check=True, timeout=300)
    raw = (work / "after.bin").read_bytes()
    size = sum(s for _, s in REGIONS)
    nums = [int(x) for x in result.stdout.split()]
    log = [(nums[i], nums[i + 1]) for i in range(0, len(nums), 2)]
    unported = int(result.stderr.split("R ")[1].split()[0], 16)
    return (raw[:size], ct.HEAP_BASE, raw[size:], log), unported


def groups(dump):
    """T.+0x31 of every thing, walked; and the memory with T.+0x31 masked."""
    mem, hbase, heap, log = dump
    off = sum(s for a, s in REGIONS[:[a for a, _ in REGIONS].index(0x5044a0)])

    def u32(a):
        if hbase <= a < hbase + len(heap) - 3:
            return struct.unpack_from("<I", heap, a - hbase)[0]
        return None

    out = []
    for t in range(1, 0x800):
        p = struct.unpack_from("<I", mem, off + 0x7c * t + 0x31)[0]
        values, cap = [], 3000
        while p and cap:
            v = u32(p)
            if v is None:
                values.append(f"raw {p:#x}")
                break
            values.append(v)
            p = u32(p + 4)
            cap -= 1
        out.append(values)
    masked = bytearray(mem)
    for t in range(0x800):
        masked[off + 0x7c * t + 0x31:off + 0x7c * t + 0x35] = b"\0" * 4
    return out, (bytes(masked), hbase, heap, log)


def grid_reference(before, dump):
    after, _, _, warnings = dump
    start, end = {}, {}
    offset = 0
    for address, size in REGIONS:
        start[address] = before[offset:offset + size]
        end[address] = after[offset:offset + size]
        offset += size
    things = bytearray(end[0x5044a0])
    grouped = 0
    for offset in range(0, len(things), 0x7c):
        grouped += bool(struct.unpack_from("<I", things, offset + 0x31)[0])
        for field in (0x31, 0x51):
            things[offset + field:offset + field + 4] = bytes(4)
    ai = bytearray(a ^ b for a, b in zip(start[0x580a80], end[0x580a80]))
    slots = ct.SLOTS - 0x580a80
    triggers = sum(bool(ptr) for ptr in struct.unpack_from("<50I", end[0x580a80], slots))
    ai[slots:slots + 200] = bytes(200)
    return grouped, triggers, len(warnings), zlib.crc32(things), zlib.crc32(end[0x4ea7a0]), zlib.crc32(ai)


def main(work):
    mutate = "--mutate" in sys.argv
    ids = [int(a) for a in sys.argv[1:] if a.isdigit()] or PORTED
    if "--grid" in sys.argv:
        for level in ids:
            before, dump = original(level, grid=True)
            grouped, triggers, warnings, things_crc, units_crc, ai_crc = grid_reference(before, dump)
            print(f"id {level}: {grouped} grouped, {triggers} triggers, {warnings} warnings, "
                  f"things={things_crc:#010x} units={units_crc:#010x} AI changes={ai_crc:#010x}")
        return 0
    failures = 0
    move_orders = "--move-orders" in sys.argv
    shapes = {}
    row101 = []
    for level in ids:
        if mutate and level not in MUTANTS:
            print(f"SKIP id {level}: no break on record")
            continue
        before, dump = original(level, move_orders=move_orders)
        got, unported = port(before, work, level if mutate else None)
        want_groups, want_dump = groups(dump)
        have_groups, have_dump = groups(got)
        want, have = ct.describe(want_dump), ct.describe(got and have_dump)
        if move_orders:
            for number, slot in enumerate(want[1]):
                if not slot or slot[1] != 2:
                    continue
                args = slot[4]
                index = next(i for i, arg in enumerate(args) if arg[0] == 2)
                selector, tail = args[index][1], args[index + 1:]
                if slot[0] == 7:
                    # 0x45f5f8 synthesizes id, x, y. 0x45e784 appends 1,
                    # but 0x45fba3 takes the third scalar as the command.
                    assert selector == 1 and not tail
                    left, top = args[1][1]
                    right, bottom = args[2][1]
                    if top <= 101 <= bottom:
                        row101.append((level, number, left, top, right, bottom))
                    shape = "perimeter"
                elif selector == 1:
                    assert tail in ([], [(0, 0), (0, 0)]), (level, slot)
                    shape = "selector 1, other conditions"
                else:
                    assert selector == 2 and [k for k, _ in tail] == [0, 0, 0], (level, slot)
                    shape = f"scalar command {tail[2][1]}"
                shapes[shape] = shapes.get(shape, 0) + 1
        names = ("warnings", "slots", "things", "memory")
        diff = next((n for n, a, b in zip(names, want, have) if a != b), None)
        if diff is None and want_groups != have_groups:
            diff = "groups"
        if unported or diff:
            failures += 1
            detail = ""
            if diff == "memory":
                i = next(i for i, (a, b) in enumerate(zip(want[3], have[3])) if a != b)
                o = 0
                for a, s in REGIONS:
                    if i < o + s:
                        detail = f" at {a + i - o:#x}: {want[3][i]:#x} vs {have[3][i]:#x}"
                        break
                    o += s
            elif diff in ("slots", "things"):
                k = names.index(diff)
                i = next(i for i, (a, b) in enumerate(zip(want[k], have[k])) if a != b)
                detail = f" #{i}: {str(want[k][i])[:150]} vs {str(have[k][i])[:150]}"
            print(f"FAIL id {level}: {'unported at %#x' % unported if unported else ''} {diff or ''}{detail}")
        else:
            print(f"PASS id {level}: {sum(1 for s in want[1] if s)} triggers, "
                  f"{sum(1 for g in want_groups if g)} things grouped, {len(want[0])} warnings")
    if move_orders:
        print(f"Action 2 argument shapes {shapes}, perimeters spanning row 101 {row101}")
        if ids == PORTED:
            assert shapes == {"scalar command 0": 21, "selector 1, other conditions": 19, "perimeter": 6}
            assert row101 == [(75, 5, 11, 99, 15, 107)]
    print(f"{len(ids) - failures}/{len(ids)} cases match")
    return 1 if failures else 0


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        sys.exit(main(Path(directory)))
