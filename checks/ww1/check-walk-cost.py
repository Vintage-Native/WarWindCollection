#!/usr/bin/env python3
"""Differential check of the straight-line walk cost (TASKS 2.1k5c): 0x4820a8 (ww1::walk_cost) with
0x427970 (direction_to), 0x482024 (passable_for), 0x47d4e8 (step_cost) and 0x424e94 (middle_ground),
against source/ww1/core/walk_cost.

Original, under the QEMU probe after 0x446a20 loaded a level: 0x415f1c builds the pass and region
maps, then pokes give the costs something to vary (ground codes 0 / 0x800 / 0x1000..0x2800 /
0x3000 / 0x4000..0x5800 / 0x6000.. / 0xe000 / 0xf000 in windows, type-5 things of subtypes 0, 2, 3 and 4
at chain heads, some owned by a mover's owner, units' U.+0x1d set 0..10, a subtype-4 unit), then a table
of direct calls run by a guest loop (0x427970 and 0x482024 through stubs that pass their points by
pointer). Results: EAX (AL for 0x427970).
Port: the same calls in the same order over a ww1::Memory of the state after the pokes.

    python3 -I checks/ww1/check-walk-cost.py            # compare
    python3 -I checks/ww1/check-walk-cost.py --mutate   # round instead of chop: must fail
    python3 -I checks/ww1/check-walk-cost.py --grid     # the --verify-diff case's CRC
"""
import importlib.util
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import qemu_probe  # noqa: E402,F401

spec = importlib.util.spec_from_file_location("check_passability", here / "check-passability.py")
cp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cp)

root = here.parents[1]
RESULTS, SAVE, POINTS = 0x3e0000, 0x3dffc0, 0x3dffa0  # SAVE .. SAVE + 0x13 below RESULTS
REGIONS = [(0x4b1940, 0x10), (0x4b2600, 0x4ba000 - 0x4b2600), (0x4e9800, 0x28 * 100), (0x4ea7a0, 0x78 * 0xff), (0x4f1f28, 0x12000),
           (0x503f28, 7 * 200), (0x5044a0, 0x7c * 0x800), (0x5425b8, 0x1a67), (0x57a990, 0x4800),
           (0x5e1dd0, 0x612490 - 0x5e1dd0)]
ROUTINES = {"walk_cost": 0x4820a8, "step_cost": 0x47d4e8, "middle_ground": 0x424e94, "passable_for": 1,
            "direction_to": 2}
MASKS = {"walk_cost": 0xffffffff, "step_cost": 0xffffffff, "middle_ground": 0xffffffff, "passable_for": 0xffffffff,
         "direction_to": 0xff}
CODES = [0, 0x800, 0x1000, 0x2000, 0x2800, 0x3000, 0x4000, 0x5000, 0x5800, 0x6000, 0x7000, 0xe000, 0xf000]


def T(i):
    return 0x5044a0 + 0x7c * i


def views(state):
    out, at = {}, 0
    for a, s in REGIONS:
        out[a] = state[at:at + s]
        at += s
    return out


def pack(x, y):
    return (x & 0xffff) | ((y & 0xffff) << 16)


def plan(state, seed):
    rng = random.Random(seed)
    v = views(state)
    things = v[0x5044a0]
    rec = lambda i: things[0x7c * i:0x7c * (i + 1)]  # noqa: E731
    pos = lambda i: struct.unpack_from("<hh", rec(i), 4)  # noqa: E731
    thing_map = v[0x4f1f28]
    units = [i for i in range(1, 0x800) if rec(i)[1] == 2 and 0 <= pos(i)[0] < 0xc0 and 0 <= pos(i)[1] < 0xc0]
    cars = [i for i in range(1, 0x800) if rec(i)[1] == 3]
    houses = [i for i in range(1, 0x800) if rec(i)[1] == 1]
    free = [i for i in range(0x7ff, 0x400, -1) if rec(i)[1] == 0][:60]
    pokes, calls = [], []
    movers = [0xffffffff, 0] + houses[:2] + cars[:3] + rng.sample(units, min(14, len(units))) + [0x7ff]
    sub4 = units[-1]
    pokes.append((T(sub4), 4, 1))  # a subtype-4 unit: 0x482024 asks 0x43cae4
    for n, u in enumerate(movers[7:20]):  # U.+0x1d 0..10 and beyond
        unit = 0x4ea7a0 + 0x78 * struct.unpack_from("<H", rec(u), 2)[0]
        pokes.append((unit + 0x1d, (n if n < 11 else rng.randrange(11, 256)), 1))
    centres = [pos(u) for u in movers[7:15]] + [(rng.randrange(8, 0xb8), rng.randrange(8, 0xb8)) for _ in range(8)]
    cells = {}  # the thing-map words as poked so far

    def word(x, y):
        return cells.get((x, y), struct.unpack_from("<H", thing_map, 2 * (x + 0xc0 * y))[0])

    def put(x, y, w):
        cells[(x, y)] = w
        pokes.append((0x4f1f28 + 2 * (x + 0xc0 * y), w, 2))
    for cx, cy in centres:  # a window of mixed ground codes around each centre
        for y in range(cy - 5, cy + 6):
            for x in range(cx - 5, cx + 6):
                if 0 <= x < 0xc0 and 0 <= y < 0xc0 and rng.random() < 0.6:
                    put(x, y, (word(x, y) & 0x7ff) | rng.choice(CODES))
    owners = [rec(m)[0x18] for m in movers if 0 < m < 0x800] or [1]
    fives = []
    for cx, cy in centres:  # type-5 things at chain heads, on ground that is neither open nor middle
        for _ in range(6):
            x, y = cx + rng.randrange(-4, 5), cy + rng.randrange(-4, 5)
            if not (1 <= x < 0xbf and 1 <= y < 0xbf) or not free:
                continue
            t = free.pop()
            w = word(x, y)
            if rng.random() < 0.7:
                w = (w & 0x7ff) | rng.choice([0x3000, 0x6000, 0xe000, 0xf000])
            put(x, y, (w & 0xf800) | t)
            pokes += [(T(t) + 0xe, w & 0x7ff, 2), (T(t), rng.choice([0, 0, 2, 3, 3, 4, 4, 1, 5]), 1), (T(t) + 1, 5, 1),
                      (T(t) + 4, x, 2), (T(t) + 6, y, 2), (T(t) + 0x10, 0, 1),
                      (T(t) + 0x18, rng.choice(owners + [0, 0, 9]), 1)]
            fives.append((x, y))
    for _ in range(60):
        a = pack(rng.randrange(-2, 3), rng.randrange(-2, 3))
        b = pack(rng.randrange(-2, 3), rng.randrange(-2, 3))
        calls.append(("direction_to", [a, b]))
    for cx, cy in centres:
        for y in range(cy - 5, cy + 6, 2):
            for x in range(cx - 5, cx + 6, 2):
                if 0 <= x < 0xc0 and 0 <= y < 0xc0:
                    calls.append(("middle_ground", [x, y]))
    for m in movers:
        cx, cy = rng.choice(centres)
        for _ in range(8):
            p = pack(cx + rng.randrange(-5, 6), cy + rng.randrange(-5, 6))
            calls.append(("passable_for", [m & 0xffff, p, rng.choice([0, 1, 1])]))
    calls.append(("passable_for", [sub4, pack(*centres[0]), 1]))
    occupied = [pos(u) for u in units[:12]] + [pos(c) for c in cars[:4] if 0 <= pos(c)[0] < 0xc0]
    for m in movers:  # cells with units and cars on them: the flag decides
        for x, y in rng.sample(occupied, min(4, len(occupied))):
            for flag in (0, 1):
                calls.append(("passable_for", [m & 0xffff, pack(x, y), flag]))
    for m in movers:
        for _ in range(3):
            cx, cy = rng.choice(centres)
            x0, y0 = min(max(cx + rng.randrange(-4, 5), 0), 0xbf), min(max(cy + rng.randrange(-4, 5), 0), 0xbf)
            for dx, dy in ((0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)):
                calls.append(("step_cost", [pack(x0, y0), pack(x0 + dx, y0 + dy), m]))
            for dx, dy in ((3, 4), (1, 2), (0, 0), (7, -5), (40000, 40000), (0x8000, 0x8000)):
                calls.append(("step_cost", [pack(x0, y0), pack(x0 + dx, y0 + dy), m]))
    for x, y in fives:  # steps onto and off the type-5 things
        for m in [0xffffffff, 0, rng.choice(movers), rng.choice(movers)]:
            dx, dy = rng.choice(((0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)))
            calls.append(("step_cost", [pack(x + dx, y + dy), pack(x, y), m]))
            calls.append(("step_cost", [pack(x, y), pack(x + dx, y + dy), m]))
    for m in movers:  # walks past units and cars
        for x, y in rng.sample(occupied, min(3, len(occupied))):
            calls.append(("walk_cost", [m, pack(max(x - 3, 0), max(y - 1, 0)), pack(x + 3, y + 1)]))
    for m in movers:
        for _ in range(5):
            cx, cy = rng.choice(centres)
            a = (min(max(cx + rng.randrange(-5, 6), 0), 0xbf), min(max(cy + rng.randrange(-5, 6), 0), 0xbf))
            b = (cx + rng.randrange(-5, 6), cy + rng.randrange(-5, 6))
            calls.append(("walk_cost", [m, pack(*a), pack(*b)]))
        calls.append(("walk_cost", [m, pack(*centres[1]), pack(*centres[1])]))  # from == to: north and back
        calls.append(("walk_cost", [m, pack(centres[2][0], 0), pack(centres[2][0], 0)]))  # y - 1 off the map
    return pokes, calls


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp walk_cost): no pokes; every 3rd
    cell through 0x424e94, then for movers -1, 0, the first unit of each U.+0x1d class and two cars:
    0x47d4e8 from (8i + 4, 8j + 4), i, j < 24 in steps of 5, to its eight neighbours and to (+1, +2),
    (+2, +1), (+3, +5), and 0x4820a8 from there to (8i + 4 + 6, 8j + 4 - 3) and to itself."""
    v = views(state)
    things, unit_table = v[0x5044a0], v[0x4ea7a0]
    units, classes = [], set()
    for i in range(1, 0x800):  # the first unit of each movement class U.+0x1d
        if things[0x7c * i + 1] == 2:
            move = unit_table[0x78 * struct.unpack_from("<H", things, 0x7c * i + 2)[0] + 0x1d]
            if move not in classes:
                classes.add(move)
                units.append(i)
    cars = [i for i in range(1, 0x800) if things[0x7c * i + 1] == 3][:2]
    calls = []
    for c in range(0, 0x9000, 3):
        calls.append(("middle_ground", [c % 0xc0, c // 0xc0]))
    for m in [0xffffffff, 0] + units + cars:
        for i in range(0, 24, 5):
            for j in range(0, 24, 5):
                x, y = 8 * i + 4, 8 * j + 4
                for dx, dy in ((0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1), (1, 2), (2, 1),
                               (3, 5)):
                    calls.append(("step_cost", [pack(x, y), pack(x + dx, y + dy), m]))
                calls.append(("walk_cost", [m, pack(x, y), pack(x + 6, y - 3)]))
                calls.append(("walk_cost", [m, pack(x, y), pack(x, y)]))
    return [], calls


def guest_calls(calls):
    """A guest loop over a table {routine, EAX, EDX, EBX, ECX} that stores EAX at RESULTS; routine 1
    is 0x482024 and 2 is 0x427970, called through stubs that put the points at POINTS."""
    table = "".join(f".long {ROUTINES[name]:#x}," + ",".join(f"{a:#x}" for a in (args + [0, 0, 0, 0])[:4]) + "\n"
                    for name, args in calls)
    return f"""call 1f
1: popl %esi
leal (5f-1b)(%esi),%eax
movl %eax,{SAVE + 12}
leal (6f-1b)(%esi),%eax
movl %eax,{SAVE + 16}
addl $(2f-1b),%esi
movl ${RESULTS},%edi
movl ${len(calls)},{SAVE + 8}
3: movl 0x2f0ff8,%eax
movl %eax,{SAVE}
movl 0x2f0ffc,%eax
movl %eax,{SAVE + 4}
pushl %esi
pushl %edi
movl (%esi),%ebp
cmpl $1,%ebp
jne 7f
movl {SAVE + 12},%ebp
7: cmpl $2,%ebp
jne 8f
movl {SAVE + 16},%ebp
8: movl 4(%esi),%eax
movl 8(%esi),%edx
movl 12(%esi),%ebx
movl 16(%esi),%ecx
call *%ebp
popl %edi
popl %esi
movl %eax,(%edi)
movl {SAVE},%eax
movl %eax,0x2f0ff8
movl {SAVE + 4},%eax
movl %eax,0x2f0ffc
addl $4,%edi
addl $20,%esi
decl {SAVE + 8}
jnz 3b
jmp 4f
5: movl %edx,{POINTS}
movl ${POINTS},%edx
movl $0x482024,%edi
jmp *%edi
6: movl %eax,{POINTS}
movl %edx,{POINTS + 4}
movl ${POINTS},%eax
movl ${POINTS + 4},%edx
movl $0x427970,%edi
call *%edi
movzbl %al,%eax
ret
2:
{table}4:
"""


def original(path, level, network, seed):
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    pokes, calls = grid(state) if seed is None else plan(state, seed)
    body = build
    for a, v, size in pokes:
        body += {1: f"movb ${v},{a}\n", 2: f"movw ${v},{a}\n", 4: f"movl ${v},{a}\n"}[size]
    body += "".join(cp.dump(a, s) for a, s in REGIONS)
    body += guest_calls(calls)
    body += cp.dump(RESULTS, 4 * len(calls))
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    if len(data) != size + 4 * len(calls):
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {size + 4 * len(calls)}")
    results = [v & MASKS[calls[n][0]] for n, v in enumerate(struct.unpack_from(f"<{len(calls)}I", data, size))]
    return data[:size], calls, results


MUTANT = ("    const double v = std::trunc(", "    const double v = std::round(")


def port(state, calls, mutate=False, source=None):
    if source is None:
        source = (root / "source/ww1/core/walk_cost.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    names = list(ROUTINES)
    table = ",\n".join("{" + f"{names.index(name)}, " + ", ".join(f"{a:#x}u" for a in (args + [0] * 4)[:4]) + "}"
                       for name, args in calls)
    driver = f"""#include "core/walk_cost.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
static const std::uint32_t calls[][5] = {{
{table}}};
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory memory;
{mapping}    for (const auto& c : calls) {{
        ww1::Passage p;
        switch (c[0]) {{
        case 0: p = ww1::walk_cost(memory, c[1], c[2], c[3]); break;
        case 1: p = ww1::step_cost(memory, c[1], c[2], c[3]); break;
        case 2: p = ww1::middle_ground(memory, static_cast<std::uint16_t>(c[1]), static_cast<std::uint16_t>(c[2])); break;
        case 3: p = ww1::passable_for(memory, static_cast<std::int16_t>(c[1]), c[2], static_cast<std::uint8_t>(c[3])); break;
        default: p = {{ww1::direction_to(c[1], c[2]), 0}}; break;
        }}
        if (p.unported) std::printf("U %x\\n", p.unported);
        else std::printf("%x\\n", p.value);
    }}
}}
"""
    files = ("exe", "passability", "cell_chains", "things", "pass_maps", "region_map", "resources", "mission_start",
             "walk_cost", "cars", "carry_over", "ai_block")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in files:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "walk_cost" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in files], check=True)
        result = subprocess.run([work / "driver", work / "state.bin"], capture_output=True, text=True)
    return result.stdout.split("\n")[:-1], result.returncode


RUNS = [("LEVELS.DAT 11", "SCENARIO/LEVELS.DAT", 11, False, 11), ("LEVELS.DAT 21", "SCENARIO/LEVELS.DAT", 21, False, 21),
        ("LEVELS.DAT 56", "SCENARIO/LEVELS.DAT", 56, False, 56), ("network", None, 0, True, 7)]


def runs():
    maps = sorted(m for m in (cp.data_dir / "NETWORK").glob("*.LVL") if not m.name.startswith("BLANK"))
    for label, path, level, network, seed in RUNS:
        yield (maps[0].name if path is None else label), (maps[0] if path is None else cp.data_dir / path), level, network, seed


def main():
    if "--grid" in sys.argv:
        import zlib
        _, calls, results = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        blob = struct.pack(f"<{len(results)}I", *results)
        print(f"{len(calls)} calls, {sum(1 for (n, _), v in zip(calls, results) if n == 'walk_cost' and v)} walks;"
              f" CRC-32 of the results {zlib.crc32(blob):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = total = 0
    for label, path, level, network, seed in runs():
        total += 1
        state, calls, want = original(path, level, network, seed)
        got, code = port(state, calls, mutate)
        bad = [(n, calls[n], f"{want[n]:x}", got[n] if n < len(got) else None)
               for n in range(len(calls)) if n >= len(got) or got[n] != f"{want[n]:x}"]
        if bad or code:
            failures += 1
            print(f"FAIL {label}: {len(bad)} of {len(calls)} calls differ (exit {code}); first: {bad[:4]}")
        else:
            costs = sorted({v for (name, _), v in zip(calls, want) if name == "step_cost"})
            walks = sum(1 for (name, _), v in zip(calls, want) if name == "walk_cost" and v)
            print(f"PASS {label}: {len(calls)} calls, {walks} walks with a cost, {len(costs)} distinct step costs")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
