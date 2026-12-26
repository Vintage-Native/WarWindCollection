#!/usr/bin/env python3
"""Differential check of the AI's reachable-house choice (TASKS 2.1k5c): 0x44b4ec
(ww1::reachable_house), over 0x423e58, 0x44c208, 0x48198c, 0x425568 and 0x4820a8, against
source/ww1/core/ai_block.

Original, under the QEMU probe after 0x446a20 loaded a level: 0x415f1c builds the pass and region
maps, then pokes vary what the choice sees (houses at 0 HP, entrances on closed ground, houses cut off
in a region of their own, walls of obstacle components), then a table {category, x, y, k, force} run
by a guest loop that pushes force (the callee pops it, ret 4) and restores the malloc stand-in after
each call. Results: EAX (the whole dword: its upper half is 0x7c times the house before the one
returned).
Port: the same calls in the same order over a ww1::Memory of the state after the pokes.

    python3 -I checks/ww1/check-ai-house.py            # compare
    python3 -I checks/ww1/check-ai-house.py --mutate   # ties go to the last house: must fail
    python3 -I checks/ww1/check-ai-house.py --grid     # the --verify-diff case's CRC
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
RESULTS, SAVE = 0x3e0000, 0x3dffc0
REGIONS = [(0x4b1940, 0x10), (0x4b2600, 0x4ba000 - 0x4b2600), (0x4e9800, 0x28 * 100), (0x4ea7a0, 0x78 * 0xff),
           (0x4f1f28, 0x12000), (0x503f28, 7 * 200), (0x5044a0, 0x7c * 0x800), (0x5425b8, 0x1a67),
           (0x543f00, 0xf00), (0x5e1dd0, 0x612490 - 0x5e1dd0)]
R, B, LAST = 0x605dd0, 0x5e1dd0, 0x61248c


def T(i):
    return 0x5044a0 + 0x7c * i


def views(state):
    out, at = {}, 0
    for a, s in REGIONS:
        out[a] = state[at:at + s]
        at += s
    return out


def houses_of(v):
    things = v[0x5044a0]
    rec = lambda i: things[0x7c * i:0x7c * (i + 1)]  # noqa: E731
    return [i for i in range(1, 0x800) if rec(i)[1] == 1], rec


def link_lists(v):
    """Pokes that chain each owner's houses (T.+0x18 in 1..13) in index order from P.+0x7f through
    T.+0x3d: the loader leaves the lists empty (mission start fills them)."""
    houses, rec = houses_of(v)
    pokes = []
    for k in range(1, 14):
        own = [h for h in houses if rec(h)[0x18] == k]
        pokes.append((0x5441a1 + 0x101 * (k - 1), own[0] if own else 0, 2))
        for a, b in zip(own, own[1:] + [0]):
            pokes.append((T(a) + 0x3d, b, 2))
    return pokes


def plan(state, seed):
    rng = random.Random(seed)
    v = views(state)
    houses, rec = houses_of(v)
    dgroup = v[0x4b2600]
    ht = lambda sub, f: dgroup[0x4b5e4c - 0x4b2600 + 0x18 * sub + f]  # noqa: E731
    pos = lambda i: struct.unpack_from("<hh", rec(i), 4)  # noqa: E731
    area = v[0x5e1dd0]
    n = area[LAST - 0x5e1dd0]
    pokes, calls = link_lists(v), []
    rng.shuffle(houses)
    for h in houses[:len(houses) // 6]:  # at 0 HP
        pokes.append((0x503f28 + 7 * struct.unpack_from("<H", rec(h), 2)[0] + 2, 0, 2))
    thing_map = v[0x4f1f28]
    for h in houses[len(houses) // 6:len(houses) // 3]:  # the entrance on closed ground
        x, y = pos(h)
        ex, ey = x + struct.unpack_from("<h", dgroup, 0x4b5e4f - 0x4b2600 + 0x18 * rec(h)[0])[0], \
            y + struct.unpack_from("<h", dgroup, 0x4b5e51 - 0x4b2600 + 0x18 * rec(h)[0])[0]
        if 0 <= ex < 0xc0 and 0 <= ey < 0xc0:
            word = struct.unpack_from("<H", thing_map, 2 * (ex + 0xc0 * ey))[0]
            pokes.append((0x4f1f28 + 2 * (ex + 0xc0 * ey), (word & 0x7ff) | rng.choice([0xe000, 0xf000]), 2))
    if n < 0xfe:  # houses cut off: a fresh label under the house's corner cell
        for k, h in enumerate(houses[len(houses) // 3:len(houses) // 2]):
            x, y = pos(h)
            if 0 <= x < 0xc0 and 0 <= y < 0xc0:
                pokes.append((R + 0xc0 * y + x, min(n + 1 + k % 2, 0xff), 1))
        pokes.append((LAST, min(n + 2, 0xff), 1))
    def entrance(h):
        x, y = pos(h)
        sub = rec(h)[0]
        return (x + struct.unpack_from("<h", dgroup, 0x4b5e4f - 0x4b2600 + 0x18 * sub)[0],
                y + struct.unpack_from("<h", dgroup, 0x4b5e51 - 0x4b2600 + 0x18 * sub)[0])
    for h in houses[len(houses) // 2:]:  # closed ground on some sides of the entrance: some walks fail
        ex, ey = entrance(h)
        for dx, dy in ((0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)):
            x, y = ex + dx, ey + dy
            if 0 <= x < 0xc0 and 0 <= y < 0xc0 and rng.random() < 0.5:
                word = struct.unpack_from("<H", thing_map, 2 * (x + 0xc0 * y))[0]
                pokes.append((0x4f1f28 + 2 * (x + 0xc0 * y), (word & 0x7ff) | 0xe000, 2))
    units = [i for i in range(1, 0x800) if rec(i)[1] == 2]
    for u, h in zip(rng.sample(units, min(8, len(units))), rng.sample(houses, min(8, len(houses)))):
        ex, ey = entrance(h)  # a unit on the entrance, at the head of its chain
        if 0 <= ex < 0xc0 and 0 <= ey < 0xc0:
            word = struct.unpack_from("<H", thing_map, 2 * (ex + 0xc0 * ey))[0]
            pokes += [(T(u) + 4, ex, 2), (T(u) + 6, ey, 2), (T(u) + 0xe, word & 0x7ff, 2),
                      (0x4f1f28 + 2 * (ex + 0xc0 * ey), (word & 0xf800) | u, 2)]
    for h in houses[len(houses) // 2:len(houses) // 2 + 4]:  # obstacles under the corner (the fallback's B test)
        x, y = pos(h)
        if 0 <= x < 0xc0 and 0 <= y < 0xc0:
            pokes.append((B + 4 * (0xc0 * y + x), 1, 4))
    categories = sorted({ht(rec(h)[0], 0) for h in houses}) + [rng.randrange(0x100), 0x100 + rng.randrange(7)]
    owners = sorted({rec(h)[0x18] for h in houses if 1 <= rec(h)[0x18] <= 13}) or [1]
    points = []
    for h in rng.sample(houses, min(10, len(houses))):
        x, y = pos(h)
        points += [(x, y), (x + rng.randrange(-6, 7), y + rng.randrange(-6, 7))]
    points += [(rng.randrange(0xc0), rng.randrange(0xc0)) for _ in range(10)] + [(-1, 5), (0xc0, 0xc0)]
    for k in owners + [rng.randrange(1, 14)]:
        for cat in categories:
            for x, y in rng.sample(points, 6):
                calls.append((cat & 0xffff, x & 0xffff, y & 0xffff, k, rng.choice([0, 1, 1])))
    standing = [pos(i) for i in range(1, 0x800) if (rec(i)[1] == 3 or rec(i)[:2] == b"\x05\x05")
                and 0 <= pos(i)[0] < 0xc0 and 0 <= pos(i)[1] < 0xc0]
    centre = lambda h: (pos(h)[0] + ht(rec(h)[0], 8) // 2, pos(h)[1] + ht(rec(h)[0], 7) // 2)  # noqa: E731
    for h in houses:  # around each owned house, for its own category
        k = rec(h)[0x18]
        if 1 <= k <= 13:
            cx, cy = centre(h)
            for _ in range(3):
                x, y = cx + rng.randrange(-8, 9), cy + rng.randrange(-8, 9)
                calls.append((ht(rec(h)[0], 0), x & 0xffff, y & 0xffff, k, rng.choice([0, 1])))
            for c in rng.sample(standing, min(2, len(standing))):  # from a car or a 5/5 thing: 0x48198c's P1
                calls.append((ht(rec(h)[0], 0), c[0] & 0xffff, c[1] & 0xffff, k, 1))
    for a in houses:  # points as far from two houses of one owner and category: the first wins the tie
        for b in houses:
            if a < b and rec(a)[0x18] == rec(b)[0x18] and 1 <= rec(a)[0x18] <= 13 and \
                    ht(rec(a)[0], 0) == ht(rec(b)[0], 0):
                (ax, ay), (bx, by) = centre(a), centre(b)
                ties = [(x, y) for x in range(min(ax, bx) - 4, max(ax, bx) + 5)
                        for y in range(min(ay, by) - 4, max(ay, by) + 5)
                        if max(abs(x - ax), abs(y - ay)) == max(abs(x - bx), abs(y - by))]
                for x, y in rng.sample(ties, min(2, len(ties))):
                    calls.append((ht(rec(a)[0], 0), x & 0xffff, y & 0xffff, rec(a)[0x18], 1))
    return pokes, calls


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp ai_house): the house lists linked
    (link_lists); from 3 cells left of the corner of each house owned by 1..8, categories 0..6,
    force 0; then for k 1..8 and categories 0..6, (x, y) = (24i + 11, 24j + 7), i, j < 8 in steps of
    3, with force (i + j) & 1."""
    v = views(state)
    houses, rec = houses_of(v)
    calls = []
    for h in houses:
        if 1 <= rec(h)[0x18] <= 8:
            x, y = struct.unpack_from("<hh", rec(h), 4)
            for cat in range(7):
                calls.append((cat, (x - 3) & 0xffff, y & 0xffff, rec(h)[0x18], 0))
    for k in range(1, 9):
        for cat in range(7):
            for i in range(0, 8, 3):
                for j in range(0, 8, 3):
                    calls.append((cat, 24 * i + 11, 24 * j + 7, k, (i + j) & 1))
    return link_lists(v), calls


def guest_calls(calls):
    table = "".join(".long " + ",".join(f"{a:#x}" for a in c) + "\n" for c in calls)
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
pushl 16(%esi)
movl (%esi),%eax
movl 4(%esi),%edx
movl 8(%esi),%ebx
movl 12(%esi),%ecx
movl $0x44b4ec,%ebp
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
    return data[:size], calls, list(struct.unpack_from(f"<{len(calls)}I", data, size))


MUTANT = ("            if (static_cast<std::uint16_t>(d) < static_cast<std::uint16_t>(best_d)) {",
          "            if (static_cast<std::uint16_t>(d) <= static_cast<std::uint16_t>(best_d)) {")


def port(state, calls, mutate=False, source=None):
    if source is None:
        source = (root / "source/ww1/core/ai_block.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    table = ",\n".join("{" + ", ".join(f"{a:#x}u" for a in c) + "}" for c in calls)
    driver = f"""#include "core/ai_block.hpp"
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
        const ww1::Passage p = ww1::reachable_house(memory, static_cast<std::uint16_t>(c[0]), static_cast<std::uint16_t>(c[1]),
                                                    static_cast<std::uint16_t>(c[2]), static_cast<std::uint8_t>(c[3]), c[4]);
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
                source if name == "ai_block" else (root / f"source/ww1/core/{name}.cpp").read_text())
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
        print(f"{len(calls)} calls, {sum(1 for v in results if v & 0xffff)} houses;"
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
            chosen = sum(1 for v in want if v & 0xffff)
            print(f"PASS {label}: {len(calls)} calls, {chosen} found a house, {len({v & 0xffff for v in want})} distinct")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
