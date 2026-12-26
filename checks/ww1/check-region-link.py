#!/usr/bin/env python3
"""Differential check of the region connectivity test (TASKS 2.1k5c): 0x48198c (ww1::cells_connected)
with 0x4804f4 + 0x48034c (regions_linked) and 0x47faa8 / 0x47fb14 (span_start_label /
span_end_label), against source/ww1/core/region_map.

Original, under the QEMU probe after 0x446a20 loaded a level: 0x481778 builds the region maps, then
pokes give the test something to decide (synthetic type-4 bridges, type-3 cars and type-5 subtype-5
things linked at the head of cell chains, extra bridge spans whose labels come from the cells around
them, span ends set to 0, obstacle components under some cells, the label count), then a table of
direct calls run by a guest loop that restores the malloc stand-in's state (0x2f0ff8, 0x2f0ffc)
after each call, so the heap never runs out. Results: EAX (AL for the span labels), then the region
area 0x5e1dd0..0x612490 after the last call (0x47faa8 writes [0x612484] back).
Port: the same calls in the same order over a ww1::Memory of the state after the pokes.

    python3 -I checks/ww1/check-region-link.py            # compare
    python3 -I checks/ww1/check-region-link.py --mutate   # label 0 is not a node: must fail
    python3 -I checks/ww1/check-region-link.py --grid     # the --verify-diff case's CRC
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
RESULTS, SAVE = 0x3e0000, 0x3dfff0
AREA = (0x5e1dd0, 0x612490 - 0x5e1dd0)  # B, R, S and the counts
REGIONS = [(0x4b2600, 0x4ba000 - 0x4b2600), (0x4e9800, 0x28 * 100), (0x4ea7a0, 0x78 * 0xff), (0x4f1f28, 0x12000),
           (0x503f28, 7 * 200), (0x5044a0, 0x7c * 0x800), AREA]
ROUTINES = {"cells_connected": 0x48198c, "regions_linked": 0x4804f4, "span_start_label": 0x47faa8,
            "span_end_label": 0x47fb14}
MASKS = {"cells_connected": 0xffffffff, "regions_linked": 0xffffffff, "span_start_label": 0xff,
         "span_end_label": 0xff}
R, B, S = 0x605dd0, 0x5e1dd0, 0x60edd0
SPANS, LAST = 0x612484, 0x61248c


def T(i):
    return 0x5044a0 + 0x7c * i


def views(state):
    out, at = {}, 0
    for a, s in REGIONS:
        out[a] = state[at:at + s]
        at += s
    return out


def plan(state, seed):
    """(pokes, calls) for a level whose region maps are `state` (REGIONS order)."""
    rng = random.Random(seed)
    v = views(state)
    area = v[AREA[0]]
    at = lambda a: a - AREA[0]  # noqa: E731
    label = lambda x, y: area[at(R) + 0xc0 * y + x]  # noqa: E731
    n = area[at(LAST)]
    count = struct.unpack_from("<I", area, at(SPANS))[0]
    things = v[0x5044a0]
    free = [i for i in range(0x7ff, 0x400, -1) if things[0x7c * i + 1] == 0][:40]
    thing_map = v[0x4f1f28]
    pokes, calls = [], []
    if n < 24:  # few regions: label more cells so the graph has something to join
        for k in range(n + 1, 25):
            for _ in range(30):
                pokes.append((R + 0xc0 * rng.randrange(0xc0) + rng.randrange(0xc0), k, 1))
        n = 24
        pokes.append((LAST, n, 1))
    near = lambda x, y: [label(min(max(x + dx, 0), 0xbf), min(max(y + dy, 0), 0xbf))  # noqa: E731
                         for dx in range(-3, 4) for dy in range(-3, 4)]
    def head(t, typ, sub, x, y, px, py):
        word = struct.unpack_from("<H", thing_map, 2 * (x + 0xc0 * y))[0]
        pokes.extend([(0x4f1f28 + 2 * (x + 0xc0 * y), (word & 0xf800) | t, 2), (T(t) + 0xe, word & 0x7ff, 2),
                      (T(t), sub, 1), (T(t) + 1, typ, 1), (T(t) + 4, px & 0xffff, 2), (T(t) + 6, py & 0xffff, 2),
                      (T(t) + 0x10, 0, 1)])
    small = list(range(2, min(n - 1, 30) + 1))  # 1 and N go through node 0 below
    rng.shuffle(small)
    chained, through0 = small[:len(small) // 3], [1] + small[len(small) // 3:len(small) // 3 + 5]
    alone = small[len(small) // 3 + 5:]
    pairs, alone = [(alone[0], alone[1]), (alone[3], alone[2])], alone[4:]  # two-label components

    def ends():  # a bridge span's labels: within the chain, an isolated label alone, or with node 0
        kind = rng.random()
        if kind < 0.4:
            return rng.choice(chained), rng.choice(chained)
        a = rng.choice(alone)
        return (a, a) if kind < 0.7 else rng.choice([(a, 0), (0, a)])

    bridges, cars, feet = [], [], []
    spans = []
    for k in range(12):  # bridges, each with a span over it (or not)
        x, y = rng.randrange(1, 0xbf), rng.randrange(1, 0xbf)
        head(free.pop(), 4, 0, x, y, x - rng.randrange(2), y - rng.randrange(2))
        bridges.append((x, y))
        if k != 11:  # labels from around the bridge, from the groups, or past N (never offered as an edge)
            labels = [l for l in near(x, y) if l] or [0]
            a = rng.choice(alone)
            pair = {0: (rng.choice(labels), rng.choice(labels + [0])), 1: (a, 0), 2: (0, a), 3: (0, n + 1),
                    7: (n + 1, 0), 9: pairs[0], 10: pairs[1]}.get(k) or ends()
            spans.append((x - rng.randrange(3), y - rng.randrange(3), x + rng.randrange(3), y + rng.randrange(3)) + pair)
    anchors = []
    for _ in range(6):  # cells labelled from the chain, to reach for
        x, y = rng.randrange(0xc0), rng.randrange(0xc0)
        pokes.append((R + 0xc0 * y + x, rng.choice(chained), 1))
        anchors.append((x, y))
    for k in range(4):  # cars (an isolated label inside, a chain label on one edge cell) and 5/5 things
        x, y = rng.randrange(2, 0xbd), rng.randrange(2, 0xbd)
        px, py = x - rng.randrange(2), y - rng.randrange(2)
        head(free.pop(), 3, 0, x, y, px, py)
        cars.append((x, y))
        for cx in range(px - 1, px + 3):
            for cy in range(py - 1, py + 3):
                pokes.append((R + 0xc0 * cy + cx, 0, 1))
        cx, cy = (px - 1, py + rng.randrange(-1, 3)) if k % 2 else (px + rng.randrange(-1, 3), py + 2)
        pokes.append((R + 0xc0 * cy + cx, rng.choice(chained), 1))
        pokes.append((R + 0xc0 * y + x, rng.choice(alone), 1))  # the car's own cell: r0 is not 0
        x, y = rng.randrange(0, 0xc0), rng.randrange(0, 0xc0)
        head(free.pop(), 5, rng.choice([5, 5, 4]), x, y, x - rng.randrange(2), y - rng.randrange(2))
        feet.append((x, y))
    head(free.pop(), 5, 5, 0, 0, -1, -1)  # a footprint off the map's corner: the 0 labels
    feet.append((0, 0))
    for _ in range(10):  # spans elsewhere: chains of labels
        x, y = rng.randrange(0xc0), rng.randrange(0xc0)
        spans.append((x, y, x + rng.randrange(4), y + rng.randrange(4), rng.choice(chained), rng.choice(chained)))
    for a, b in zip(chained, chained[1:]):  # a chain among a third of the labels the pair grid covers
        x, y = rng.randrange(0xc0), rng.randrange(0xc0)
        spans.append((x, y, x + 1, y + 1, a, b))
    for k, a in enumerate(through0):  # one end 0, either side: labels joined only through node 0
        x, y = rng.randrange(0xc0), rng.randrange(0xc0)
        spans.append((x, y, x, y) + ((a, 0) if k % 2 == 0 else (0, a)))
    spans.append((5, 5, 6, 6, 3, 3))  # a self-loop
    for p, q in pairs:
        spans.append((7, 9, 8, 9, p, q))
    x, y = rng.randrange(0xc0), rng.randrange(0xc0)
    spans.append((x, y, x, y, n, 0))  # label N, offered only from its own end
    for x, y in bridges[:6]:  # overlapping spans: the first one wins
        spans.append((x - 1, y - 1, x + 1, y + 1) + ends())
    spans.append((0, 0, 0xffff, 0xffff, alone[0], alone[0]))  # last: words zero-extended, points sign-extended
    for k, (x0, y0, x1, y1, a, b) in enumerate(spans):
        s = S + 0xe * (count + k)
        pokes += [(s, x0 & 0xffff, 2), (s + 2, y0 & 0xffff, 2), (s + 4, x1 & 0xffff, 2), (s + 6, y1 & 0xffff, 2),
                  (s + 8, a, 1), (s + 9, b, 1)]
    for k in rng.sample(range(count), min(count, 3)):
        pokes.append((S + 0xe * k + 9, 0, 1))  # an end of 0: joined through node 0
    pokes.append((SPANS, count + len(spans), 4))
    for x, y in rng.sample(bridges[4:7] + bridges[8:], 4) + rng.sample(cars, 2):  # not under 1, 2, 3 and 7
        pokes.append((B + 4 * (0xc0 * y + x), rng.choice([1, 7]), 4))
    walls = [(rng.randrange(0xc0), rng.randrange(0xc0)) for _ in range(40)]
    for x, y in walls:
        pokes.append((B + 4 * (0xc0 * y + x), 1, 4))
    blank = [(rng.randrange(0xc0), rng.randrange(0xc0)) for _ in range(8)]
    for x, y in blank:  # unlabelled cells
        pokes.append((R + 0xc0 * y + x, 0, 1))
    top = min(n + 1, 30)  # pairs[] and the labels past N are inside
    for a in range(top + 1):
        for b in range(top + 1):
            calls.append(("regions_linked", [a, b]))
    for a in (n, n + 1, 0xff):
        for b in rng.sample(range(n + 2), min(n + 2, 6)):
            calls.append(("regions_linked", [a & 0xff, b & 0xff]))
            calls.append(("regions_linked", [b & 0xff, a & 0xff]))
    points = bridges + [(x + 1, y + 1) for x, y in bridges] + [(x, y) for x0, y0, x1, y1, *_ in spans
                                                                for x, y in ((x0, y0), (x1, y1))]
    points += [(rng.randrange(-2, 0xc2), rng.randrange(-2, 0xc2)) for _ in range(150)]
    for x, y in points:
        p = (x & 0xffff) | ((y & 0xffff) << 16)
        calls.append(("span_start_label", [p]))
        calls.append(("span_end_label", [p]))
    cells = bridges + cars + feet + walls[:10] + blank + anchors + [(rng.randrange(0xc0), rng.randrange(0xc0)) for _ in range(30)]
    cells += [(-1, 5), (0xc0, 3), (4, -1), (7, 0xc0)]
    for _ in range(900):
        (x0, y0), (x1, y1) = rng.choice(cells), rng.choice(cells)
        if rng.random() < 0.3:
            x1, y1 = rng.randrange(0xc0), rng.randrange(0xc0)
        calls.append(("cells_connected", [x0 & 0xffffffff, y0 & 0xffffffff, x1 & 0xffffffff, y1 & 0xffffffff]))
    for x, y in bridges:  # every bridge pair: the A1 tests in each combination of span labels
        for x1, y1 in bridges:
            calls.append(("cells_connected", [x, y, x1, y1]))
    for x, y in bridges + cars + feet:
        for x1, y1 in rng.sample(bridges, 3) + rng.sample(blank, 2) + rng.sample(anchors, 2):
            calls.append(("cells_connected", [x & 0xffffffff, y & 0xffffffff, x1, y1]))
        for x1, y1 in rng.sample(cells, 4):
            calls.append(("cells_connected", [x1 & 0xffffffff, y1 & 0xffffffff, x, y]))
    return pokes, calls


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp region_link): no pokes; every
    label pair up to min(N + 1, 24), the span labels of every 7th cell, then 0x48198c between cells
    (7i, 5j) and (5i + 3, 7j + 2) for i, j < 24 in steps of 3."""
    v = views(state)
    n = v[AREA[0]][LAST - AREA[0]]
    calls = []
    top = min(n + 1, 24)
    for a in range(top + 1):
        for b in range(top + 1):
            calls.append(("regions_linked", [a, b]))
    for c in range(0, 0x9000, 7):
        p = (c % 0xc0) | ((c // 0xc0) << 16)
        calls += [("span_start_label", [p]), ("span_end_label", [p])]
    for i in range(0, 24, 3):
        for j in range(0, 24, 3):
            for di in range(3):
                calls.append(("cells_connected", [7 * (i + di), 5 * j, 5 * (i + di) + 3, 7 * j + 2]))
    return [], calls


def guest_calls(calls):
    """A guest loop over a table {routine, EAX, EDX, EBX, ECX} that stores EAX at RESULTS."""
    table = "".join(f".long {ROUTINES[name]:#x}," + ",".join(f"{a:#x}" for a in (args + [0, 0, 0, 0])[:4]) + "\n"
                    for name, args in calls)
    return f"""call 1f
1: popl %esi
addl $(2f-1b),%esi
movl ${RESULTS},%edi
movl ${len(calls)},{SAVE + 8}
3: movl 0x2f0ff8,%eax
movl %eax,{SAVE}
movl 0x2f0ffc,%eax
movl %eax,{SAVE + 4}
pushl %esi
pushl %edi
movl 4(%esi),%eax
movl 8(%esi),%edx
movl 12(%esi),%ebx
movl 16(%esi),%ecx
call *(%esi)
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
2:
{table}4:
"""


def original(path, level, network, seed):
    build = "movl $0x481778,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    pokes, calls = grid(state) if seed is None else plan(state, seed)
    body = build
    for a, v, size in pokes:
        body += {1: f"movb ${v},{a}\n", 2: f"movw ${v},{a}\n", 4: f"movl ${v},{a}\n"}[size]
    body += "".join(cp.dump(a, s) for a, s in REGIONS)
    body += guest_calls(calls)
    body += cp.dump(RESULTS, 4 * len(calls)) + cp.dump(*AREA)
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    want = size + 4 * len(calls) + AREA[1]
    if len(data) != want:
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {want}")
    results = [v & MASKS[calls[n][0]] for n, v in enumerate(struct.unpack_from(f"<{len(calls)}I", data, size))]
    return data[:size], calls, results, data[size + 4 * len(calls):]


MUTANT = ("                if (start == r) {",
          "                if (memory.u8(s + 9, 0x4805f6) == 0) continue;\n                if (start == r) {")


def port(state, calls, mutate=False, source=None):
    if source is None:
        source = (root / "source/ww1/core/region_map.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    table = ",\n".join("{" + f"{list(ROUTINES).index(name)}, " + ", ".join(f"{a:#x}u" for a in (args + [0] * 4)[:4]) + "}"
                       for name, args in calls)
    driver = f"""#include "core/region_map.hpp"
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
        case 0: p = ww1::cells_connected(memory, static_cast<std::int32_t>(c[1]), static_cast<std::int32_t>(c[2]),
                                         static_cast<std::int32_t>(c[3]), static_cast<std::int32_t>(c[4])); break;
        case 1: p = ww1::regions_linked(memory, static_cast<std::uint8_t>(c[1]), static_cast<std::uint8_t>(c[2])); break;
        case 2: p = ww1::span_start_label(memory, c[1]); break;
        default: p = ww1::span_end_label(memory, c[1]); break;
        }}
        if (p.unported) std::printf("U %x\\n", p.unported);
        else std::printf("%x\\n", p.value);
    }}
    for (std::uint32_t k = 0; k < {AREA[1]:#x}; ++k) std::printf("%02x", memory.u8({AREA[0]:#x} + k, 0));
    std::printf("\\n");
}}
"""
    names = ("passability", "region_map")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw", "exe"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "region_map" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        result = subprocess.run([work / "driver", work / "state.bin"], capture_output=True, text=True)
    out = result.stdout.split("\n")[:-1]
    return out[:len(calls)], bytes.fromhex("".join(out[len(calls):])), result.returncode


RUNS = [("LEVELS.DAT 11", "SCENARIO/LEVELS.DAT", 11, False, 11), ("LEVELS.DAT 21", "SCENARIO/LEVELS.DAT", 21, False, 21),
        ("LEVELS.DAT 56", "SCENARIO/LEVELS.DAT", 56, False, 56), ("network", None, 0, True, 7)]


def runs():
    maps = sorted(m for m in (cp.data_dir / "NETWORK").glob("*.LVL") if not m.name.startswith("BLANK"))
    for label, path, level, network, seed in RUNS:
        yield (maps[0].name if path is None else label), (maps[0] if path is None else cp.data_dir / path), level, network, seed


def main():
    if "--grid" in sys.argv:
        import zlib
        _, calls, results, after = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        blob = struct.pack(f"<{len(results)}I", *results)
        print(f"{len(calls)} calls, {sum(1 for (n, _), v in zip(calls, results) if n == 'cells_connected' and v)}"
              f" connected; CRC-32 of the results {zlib.crc32(blob):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = 0
    total = 0
    for label, path, level, network, seed in runs():
        total += 1
        state, calls, want, after = original(path, level, network, seed)
        got, got_after, code = port(state, calls, mutate)
        bad = [(n, calls[n], f"{want[n]:x}", got[n] if n < len(got) else None)
               for n in range(len(calls)) if n >= len(got) or got[n] != f"{want[n]:x}"]
        kinds = {}
        for (name, _), v in zip(calls, want):
            kinds.setdefault(name, set()).add(v)
        if bad or got_after != after or code:
            failures += 1
            print(f"FAIL {label}: {len(bad)} of {len(calls)} calls differ, region area "
                  f"{'equal' if got_after == after else 'differs'} (exit {code}); first: {bad[:4]}")
        else:
            connected = sum(1 for (name, _), v in zip(calls, want) if name == "cells_connected" and v)
            linked = sum(1 for (name, _), v in zip(calls, want) if name == "regions_linked" and v)
            print(f"PASS {label}: {len(calls)} calls, {linked} label pairs linked, {connected} cell pairs connected,"
                  f" {len(kinds['span_start_label'])} start labels seen")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
