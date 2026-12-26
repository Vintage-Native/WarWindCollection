#!/usr/bin/env python3
"""Differential check of the AI evaluator's read-only predicates and costs (TASKS 2.1k5a,
docs/ww1/ai-block-457920.md section 4.3) against source/ww1/core/ai_block.cpp.

Original, under the QEMU probe after 0x446a20 loaded a level: a sequence of cases, each a set of
pokes (players, things, units, unit types, action records, the mode globals; class lists built
as acyclic chains) followed by one direct call with every register argument set, its EAX stored.
Port: the same pokes, in the same order, on a ww1::Memory of the state after the loader, and the
same calls. The pokes accumulate within a chunk of 250 cases, so later cases see earlier ones' state,
in both; each chunk starts from a fresh load (the guest stops in MessageBoxA past about 300 cases,
with about 0x4a000 bytes of probe code, for a reason not yet found).

    python3 -I checks/ww1/check-ai-predicates.py            # compare
    python3 -I checks/ww1/check-ai-predicates.py --mutate   # 0x42b958's count test off by one: must fail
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
RESULTS = 0x3e0000
CHUNK = 250
REGIONS = [(0x4b2600, 0x4ba000 - 0x4b2600), (0x4ea7a0, 0x78 * 0xff), (0x503f28, 7 * 200), (0x5044a0, 0x7c * 0x800),
           (0x543f00, 0xf00), (0x580a80, 0x7628 * 14)]
ROUTINES = [  # name, address, argument count
    ("action_cost", 0x478ed0, 4), ("type_requirements", 0x42b958, 3), ("type_blocked", 0x42bc5c, 2),
    ("thing_engaged", 0x47945c, 1), ("free_worker", 0x47951c, 1), ("count_free_workers", 0x4795f0, 1),
    ("count_unengaged", 0x47966c, 1), ("first_off_map", 0x474ad8, 2), ("special_unit", 0x474b70, 2),
    ("special_ready", 0x4513bc, 2), ("action_done", 0x478b00, 2), ("action_depth", 0x478cf0, 2),
    ("action_score", 0x478d70, 2), ("pending_cost", 0x479040, 1),
    ("pick_worker", 0x47a0bc, 2), ("house_of_category", 0x44b470, 2), ("build_blocked", 0x44aacc, 3),
]
WRITES = {"pick_worker"}
THINGS = list(range(1, 0x40)) + [0x2a0, 0x3c0, 0x5f0, 0x7f0]  # the things the cases rewrite; high ones
# make 0x47a0bc's EAX carry the upper half of 0x7c x
UNITS = range(1, 0x60)


def P(k):
    return 0x544122 + 0x101 * (k - 1)


def A(k, i):
    return 0x587b4b + 0x7628 * k + 11 * i


def case(rng):
    """(pokes, routine index, args)"""
    pokes = []
    poke = lambda a, v, n: pokes.append((a, v & ((1 << 8 * n) - 1), n))  # noqa: E731
    k = rng.choice([1, 2, 3, 5, 8, 9, 11, 12] * 4 + [0, 13])
    side = rng.choice([0, 1, 2, 3, 0, 1, 2, 3, 4])
    if 1 <= k <= 13:
        poke(P(k), side, 1)
        poke(P(k) + 2, rng.choice([0, 50, 100, 150, 175, 250, 1000, 1500, 5000, 0xfffffff0]), 4)
        for f in range(0x12, 0x18):
            poke(P(k) + f, rng.choice([0, 0, 1, 2]), 1)
        base = 10 * min(side, 3) + 0xc
        for f in range(0x1f + base, 0x29 + base + 1):
            poke(P(k) + f, rng.choice([0, 0, 1, 2, 3, 5]), 1)
        for f in (0x62, 0x63, 0x64, 0x65):
            poke(P(k) + f, rng.choice([0, 1]), 1)
        poke(P(k) + 0x66, rng.getrandbits(32) & rng.choice([0, 0xff, 0xffffffff, 0x1f838]), 4)
        poke(P(k) + 0x6c, rng.choice([0, 3, 8, 12, 16, 25, 40, 0x7fff, 0x8000]) << 16, 4)
        poke(P(k) + 0x72, rng.choice([0, 4, 8, 0xc, 0xff]), 1)
        # class lists 1..14: acyclic chains over THINGS
        for c in rng.sample(range(0, 15), 4):
            head = rng.choice([0] + list(THINGS))
            poke(P(k) + 0x87 + 4 * c, head, 2)
        for i in rng.sample(range(39), 6):
            poke(A(k, i), rng.choice([0, 1]), 1)
            poke(A(k, i) + 1, rng.choice([0, 1, 7, 100, 0xffffffff]), 4)
            poke(A(k, i) + 5, rng.choice([0, 2, 30]), 4)
            poke(A(k, i) + 9, rng.choice([0, 0, rng.choice(THINGS)]), 2)
    for t in rng.sample(list(THINGS), 6):
        T = 0x5044a0 + 0x7c * t
        poke(T, rng.choice([0x11, 0x1d, 0x22, 0x33, 5, 0x40]), 1)
        poke(T + 2, rng.choice(UNITS), 2)
        poke(T + 0x10, rng.choice([0, 0x80, 0xff]), 1)
        poke(T + 0x18, rng.choice([0, 1, 2, 5, 8, 12]), 1)
        poke(T + 0x41, rng.choice([0, 0] + [x for x in THINGS if x > t]), 2)
    for u in rng.sample(list(UNITS), 6):
        U = 0x4ea7a0 + 0x78 * u
        poke(U + 0x15, rng.choice([0, 1, 2, 3, 0x19, 0x1c, 0x1d, 0x6d, 0x72]), 1)
        poke(U + 0x23, rng.choice([0, 0x1f, 0x3f, 0x1e, 0xffffffff]), 4)
        poke(U + 0x26, rng.choice([0, 2, 0xfd]), 1)
        poke(U + 0x61, rng.choice([0, 7, 0x28, 0x13, 5]), 4)
    for ty in rng.sample(range(0x40), 3):
        UT = 0x4b3c38 + 0x20 * ty
        poke(UT + 0x17, rng.choice([0, 100, 250, 0x8000, 0xffff]), 2)
        poke(UT + 0x19, rng.choice([0, 1, 1, 2, 3]), 1)
        poke(UT + 0x1a, rng.getrandbits(16), 2)
        poke(UT + 0x1c, rng.getrandbits(16) & rng.choice([0xffff, 0x80f6, 0x7f00]), 4)
    if rng.random() < 0.2:  # the cost tables (values the file does not have: signed, unsigned edges)
        table = rng.choice([0x4b480c, 0x4b61ac, 0x4b61fc, 0x4b629c, 0x4b62a6, 0x4b62d8, 0x4b5e5a])
        value = rng.choice([0x7fff, 0x8000, 0xffff, 1])
        words = 40 if table in (0x4b480c, 0x4b61fc, 0x4b5e5a) else 5  # one side table each: no overlap
        for n in range(0, 2 * words if rng.random() < 0.5 else 2, 2):
            poke(table + n + (0 if n else 2 * rng.randrange(words)), value, 2)
    if 1 <= k <= 13:  # build records G[k][c] and house lists (P.+0x7f, next T.+0x3d; acyclic)
        for c in rng.sample(range(6), 2):
            g = 0x587cf8 + 0x7628 * k + 0x51 * c
            poke(g, rng.choice([0, 0, rng.choice(THINGS)]), 2)
            poke(g + 0xa, rng.choice([0x80, 0, 0x5a]), 1)
            for slot in rng.sample(range(35), 3):
                poke(g + 0xb + 2 * slot, rng.choice([0, rng.choice(THINGS)]), 2)
        poke(P(k) + 0x7f, rng.choice([0] + list(THINGS)), 2)
        poke(P(k) + 0x93, rng.choice([0] + list(THINGS)), 2)
        poke(P(k) + 0x8f, rng.choice([0] + list(THINGS)), 2)
        poke(P(k) + 0x70, rng.choice(list(THINGS)), 2)
        for f in (0x57, 0x61, 0x6b, 0x74, 0x7b, 0x7c):
            poke(P(k) + f, rng.choice([0, 1]), 1)
    for t in rng.sample(list(THINGS), 3):
        poke(0x5044a0 + 0x7c * t + 0x3d, rng.choice([0, 0] + [x for x in THINGS if x > t]), 2)
        poke(0x5044a0 + 0x7c * t, rng.choice([0xc, 0xd, 0xe, 0x17, 0x18, 0x22, 0x2b, 0x2c, 0x33, rng.randrange(0x18)]), 1)
        house = rng.randrange(1, 200)
        poke(0x5044a0 + 0x7c * t + 2, house, 2)
        poke(0x503f28 + 7 * house + 2, rng.choice([0, 0, 5, 200]), 2)
    poke(0x4b66ec, rng.choice([0, 1, 2]), 4)
    poke(0x4b66e8, rng.choice([0xffffffff, 0, 1, 2, 5]), 4)
    poke(0x4b342e, rng.choice([0, 1, 2, 3]), 1)
    r = rng.choice(list(range(len(ROUTINES))) + [len(ROUTINES) - 3, len(ROUTINES) - 2, len(ROUTINES) - 1] * 2)
    name = ROUTINES[r][0]
    thing = rng.choice(list(THINGS))
    if rng.random() < 0.5:  # the thing's owner block names it in a record (0..38, often 11..17)
        owner = rng.choice([1, 2, 5, 8, 12])
        poke(0x5044a0 + 0x7c * thing + 0x18, owner, 1)
        i = rng.choice([0, 11, 12, 14, 17, 18, 38, rng.randrange(39)])
        poke(A(owner, i) + 9, thing, 2)
        if rng.random() < 0.5:
            poke(0x4ea7a0 + 0x78 * rng.choice(UNITS) + 0x15, 0x6d, 1)
    if name == "special_ready" and 1 <= k <= 13:  # the ability tests: a ready unit, the player's bits
        T = 0x5044a0 + 0x7c * thing
        poke(T, rng.choice([0x11, 0x1d, 0x22, 0x33]), 1)
        unit = rng.choice(UNITS)
        poke(T + 2, unit, 2)
        poke(0x4ea7a0 + 0x78 * unit + 0x23, rng.choice([0x1f, 0x1f, 0x3f, 0x1e]), 4)
        for f, choices in ((0x16, [1, 1, 0]), (0x15, [0, 1]), (0x17, [0, 1]), (0x67, [0, 0x40, 0xff]), (0x68, [0, 1])):
            poke(P(k) + f, rng.choice(choices), 1)
        poke(0x4b66ec, rng.choice([1, 1, 0, 2]), 4)  # the mode pair: campaign 1 passes with 0x4b66e8 = 0
        poke(0x4b66e8, rng.choice([0, 0, 1]), 4)
    if name == "action_done" and 1 <= k <= 13:  # the side's flag bytes Q + 10 side + 0x56 .. 0x5e, each 0 or 1
        side = rng.randrange(4)
        poke(P(k), side, 1)
        for f in range(0x56, 0x5f):
            poke(P(k) - 0x2a + 10 * side + f, rng.choice([0, 1]), 1)
    if name == "action_score" and 1 <= k <= 13 and rng.random() < 0.3:  # cap 0 against Q.+0x98 = 0
        poke(P(k) + 0x14, 1, 1)
        poke(P(k) + 0x6e, rng.choice([0, 0, 1]), 2)
    if name == "build_blocked" and 1 <= k <= 13:  # campaign locks and each side's subtype rules
        poke(0x4b66ec, rng.choice([0, 0, 2, 1]), 4)
        poke(0x4b66e8, rng.choice([0, 0, 2, 5, 1, 3]), 4)
        side = rng.randrange(4)
        poke(P(k), side, 1)
        for f in (0x12, 0x13, 0x17, 0x2d, 0x37, 0x41, 0x4a, 0x51, 0x52, 0x61, 0x66):
            poke(P(k) + f, rng.choice([0, 1]), 1)
    if name == "type_requirements" and rng.random() < 0.5:  # the human-campaign exceptions
        poke(P(k) + 0x72, 4, 1)
        poke(0x4b342e, rng.choice([0, 1]), 1)
        poke(0x4b66e8, rng.choice([1, 2]), 4)
    q = P(k) - 0x2a
    args = {
        "action_cost": [rng.choice([0, 1, 2]), rng.choice([2, 2, 5, 5, rng.randrange(10)]), side,
                        rng.choice(list(range(-1, 14)) + [0, 1, 2, 3, 4] * 2)],
        "type_requirements": [q, rng.choice([0xe, 0x1f, 0x1000e, rng.randrange(0x40)]), rng.choice([0, 1, 8, 9, 0x30000])],
        "type_blocked": [k, rng.randrange(0x40)],
        "thing_engaged": [thing], "free_worker": [thing],
        "count_free_workers": [k], "count_unengaged": [k],
        "first_off_map": [k, rng.randrange(15)],
        "special_unit": [k, rng.randrange(15)],
        "special_ready": [thing, q],
        "action_done": [rng.choice([rng.randrange(6, 18), 37, 8, rng.randrange(41)]), k],
        "action_depth": [rng.randrange(39), k],
        "action_score": [rng.choice([2, 2, 0xb, 0xb, rng.randrange(6), rng.randrange(40)]), k],
        "pending_cost": [k],
        "pick_worker": [k, rng.randrange(6)],
        "house_of_category": [rng.randrange(7) | rng.choice([0, 0, 0x100]), k | rng.choice([0, 0x100])],
        "build_blocked": [k, rng.choice([1, 3, 3, 4, 4, 5, 5, 0, 2]),
                          rng.choice([(0xd, 0xe), (0x17, 0x18), (0x22, 0x21), (0x2b, 0x2c)][side % 4] +
                                     (0xc, rng.randrange(0x40)))],
    }[name]
    if name in ("action_depth", "action_score", "pending_cost", "count_free_workers", "count_unengaged",
                "first_off_map", "special_unit", "type_blocked", "pick_worker", "build_blocked") and not 1 <= k <= 13:
        args = [a if a != k else 1 for a in args]
    return pokes, r, [a & 0xffffffff for a in args]


def cases(seed, n):
    rng = random.Random(seed)
    return [case(rng) for _ in range(n)]


def original(path, level, network, script):
    body = "".join(cp.dump(a, s) for a, s in REGIONS)
    for n, (pokes, r, args) in enumerate(script):
        for a, v, size in pokes:
            body += {1: f"movb ${v},{a}\n", 2: f"movw ${v},{a}\n", 4: f"movl ${v},{a}\n"}[size]
        regs = ("eax", "edx", "ebx", "ecx")
        body += "".join(f"movl ${a},%{regs[i]}\n" for i, a in enumerate(args))
        body += f"movl ${ROUTINES[r][1]},%esi\ncall *%esi\nmovl %eax,{RESULTS + 4 * n}\n"
    body += cp.dump(RESULTS, 4 * len(script)) + "".join(cp.dump(a, s) for a, s in REGIONS)
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    if len(data) != 2 * size + 4 * len(script):
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {2 * size + 4 * len(script)}")
    ORIGINAL_AFTER.append(data[size + 4 * len(script):])
    return data[:size], list(struct.unpack(f"<{len(script)}I", data[size:size + 4 * len(script)]))


ORIGINAL_AFTER = []  # the regions after each chunk, in the order original() ran


def port(state, script, mutate=False):
    source = (root / "source/ww1/core/ai_block.cpp").read_text()
    if mutate:
        a = "if ((dl & 0x80) && m.u8(q + bs + 0x4a, 0x42ba4e) == 0) ebx = with80;"
        assert a in source
        source = source.replace(a, "if ((dl & 0x80) && m.u8(q + bs + 0x4a, 0x42ba4e) <= 1) ebx = with80;")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    names = [n for n, _, _ in ROUTINES]
    calls = "\n".join(
        f"        case {i}: p = ww1::{n}(memory{''.join(f', a[{j}]' for j in range(c))}); break;"
        for i, (n, _, c) in enumerate(ROUTINES))
    blob = bytearray()
    for pokes, r, args in script:
        for a, v, size in pokes:
            blob += struct.pack("<BII", size, a, v)
        blob += struct.pack("<BI4I", 0, r, *(args + [0] * (4 - len(args))))
    driver = f"""#include "core/ai_block.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
static std::vector<std::uint8_t> load(const char* path) {{
    std::ifstream in(path, std::ios::binary);
    return {{std::istreambuf_iterator<char>(in), {{}}}};
}}
int main(int, char** argv) {{
    std::vector<std::uint8_t> state = load(argv[1]), script = load(argv[2]);
    ww1::Memory memory;
{mapping}    std::size_t at = 0;
    auto take = [&] {{ std::uint32_t v; std::memcpy(&v, &script[at], 4); at += 4; return v; }};
    while (at < script.size()) {{
        const std::uint8_t size = script[at++];
        if (size) {{
            const std::uint32_t a = take(), v = take();
            if (size == 1) memory.w8(a, static_cast<std::uint8_t>(v), 0);
            else if (size == 2) memory.w16(a, static_cast<std::uint16_t>(v), 0);
            else memory.w32(a, v, 0);
            continue;
        }}
        const std::uint32_t r = take();
        std::uint32_t a[4];
        for (auto& x : a) x = take();
        ww1::Passage p;
        switch (r) {{
{calls}
        default: return 2;
        }}
        if (p.unported) std::printf("U %x\\n", p.unported);
        else std::printf("%x\\n", p.value);
    }}
    std::ofstream after(argv[3], std::ios::binary);
    after.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
}}
"""
    names = ("exe", "passability", "cell_chains", "things", "pass_maps", "region_map", "resources", "mission_start",
             "walk_cost", "cars", "carry_over", "ai_block")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in names:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "ai_block" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        (work / "script.bin").write_bytes(bytes(blob))
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        result = subprocess.run([work / "driver", work / "state.bin", work / "script.bin", work / "after.bin"],
                                capture_output=True, text=True)
        after = (work / "after.bin").read_bytes() if (work / "after.bin").exists() else b""
    PORT_AFTER.append(after)
    return result.stdout.split("\n")[:-1], result.returncode


PORT_AFTER = []


def grid():
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp ai_predicates): pokes, then every
    routine over a grid of arguments, in this order."""
    pokes = []
    for k in range(1, 13):
        pokes += [(P(k), k % 5, 1), (P(k) + 2, k * 137, 4), (P(k) + 0x66, 0x1f838 * k, 4),
                  (P(k) + 0x6c, (k * 5) << 16, 4), (P(k) + 0x72, 4 if k % 3 == 0 else 8, 1)]
        pokes += [(P(k) + f, 1 if (k + f) % 3 == 0 else 0, 1) for f in range(0x12, 0x18)]
        pokes += [(P(k) + f, (k * f) % 4, 1) for f in range(0x1f, 0x66)]
        pokes += [(P(k) + 0x87 + 4 * c, (k * 7 + c * 3) % 0x40, 2) for c in range(15)]
        for i in range(39):
            pokes += [(A(k, i), (k + i) % 2, 1), (A(k, i) + 1, (k * i) % 7, 4), (A(k, i) + 5, i % 3, 4),
                      (A(k, i) + 9, (k * 3 + i) % 0x40 if i % 4 == 0 else 0, 2)]
    for t in range(1, 0x40):
        T = 0x5044a0 + 0x7c * t
        pokes += [(T, (0x11, 0x1d, 0x22, 0x33, 5)[t % 5], 1), (T + 2, t, 2), (T + 0x10, 0x80 if t % 3 else 0, 1),
                  (T + 0x18, t % 13, 1), (T + 0x41, t + 5 if t + 5 < 0x40 else 0, 2)]
        U = 0x4ea7a0 + 0x78 * t
        pokes += [(U + 0x15, (0, 1, 2, 3, 0x19, 0x1c, 0x6d, 0x72)[t % 8], 1), (U + 0x23, (0x1f, 0x3f, 0x1e)[t % 3], 4),
                  (U + 0x26, 2 if t % 4 == 0 else 0, 1), (U + 0x61, (0, 7, 0x28, 0x13, 5)[t % 5], 4)]
    pokes += [(0x4b66ec, 0, 4), (0x4b66e8, 1, 4), (0x4b342e, 0, 1)]
    index = {n: i for i, (n, _, _) in enumerate(ROUTINES)}
    calls = []
    add = lambda n, *a: calls.append((index[n], [x & 0xffffffff for x in a]))  # noqa: E731
    for a in range(2):
        for b in range(9):
            for side in range(5):
                for c1 in range(-1, 13):
                    add("action_cost", a, b, side, c1)
    for k in range(1, 13):
        for ty in range(0, 0x40, 3):
            add("type_requirements", P(k) - 0x2a, ty, 0)
        for ty in range(0, 0x40, 5):
            add("type_blocked", k, ty)
    for t in range(1, 0x40):
        add("thing_engaged", t)
        add("free_worker", t)
        add("special_ready", t, P(1) - 0x2a)
        add("special_ready", t, P(6) - 0x2a)
    for k in range(1, 13):
        add("count_free_workers", k)
        add("count_unengaged", k)
        add("pending_cost", k)
        add("special_unit", k, 0)
        add("special_unit", k, 5)
        for c in range(15):
            add("first_off_map", k, c)
        for j in range(41):
            add("action_done", j, k)
            if j < 39:
                add("action_depth", j, k)
            if j < 40:
                add("action_score", j, k)
    for k in range(1, 13):  # the group pick (2.1k5c): 0x47a0bc writes, so these come last
        for c in range(6):
            add("build_blocked", k, c, (0xd, 0xe, 0x17, 0x18, 0x22, 0x2b, 0x2c)[(k + c) % 7])
        for cat in range(7):
            add("house_of_category", cat, k)
        for c in range(6):
            add("pick_worker", k, c)
    return pokes, calls


def main():
    if "--grid" in sys.argv:
        import zlib
        pokes, calls = grid()
        results = []
        for first in range(0, len(calls), 1000):  # each chunk from a fresh load, the pokes first
            chunk = [(pokes if n == 0 else [], r, args) for n, (r, args) in enumerate(calls[first:first + 1000])]
            results += original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, chunk)[1]
        print(f"{len(results)} calls, CRC-32 of the results {zlib.crc32(struct.pack(f'<{len(results)}I', *results)):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    maps = sorted(m for m in (cp.data_dir / "NETWORK").glob("*.LVL") if not m.name.startswith("BLANK"))
    runs = [("LEVELS.DAT 11", levels_dat, 11, False, 11), ("LEVELS.DAT 21", levels_dat, 21, False, 21),
            (maps[0].name, maps[0], 0, True, 7)]
    count = int(next((a.split("=")[1] for a in sys.argv if a.startswith("--cases=")), "2400"))
    failures = 0
    for label, path, level, network, seed in runs:
        script = cases(seed, count)
        want, got, code = [], [], 0
        for first in range(0, len(script), CHUNK):
            state, w = original(path, level, network, script[first:first + CHUNK])
            g, c = port(state, script[first:first + CHUNK], mutate)
            want += w
            got += g + [None] * (len(w) - len(g))
            code |= c
            if ORIGINAL_AFTER[-1] != PORT_AFTER[-1]:
                code |= 0x100  # the memory after the chunk differs
        bad = [(n, ROUTINES[script[n][1]][0], script[n][2], f"{want[n]:x}", got[n] if n < len(got) else None)
               for n in range(len(script)) if n >= len(got) or got[n] != f"{want[n]:x}"]
        per = {}
        for _, r, _ in script:
            per[ROUTINES[r][0]] = per.get(ROUTINES[r][0], 0) + 1
        if bad or code:
            failures += 1
            print(f"FAIL {label}: {len(bad)} of {len(script)} calls differ (exit {code}); first: {bad[:3]}")
        else:
            print(f"PASS {label}: {len(script)} calls, {len(set(want))} distinct results")
    print(f"{len(runs) - failures}/{len(runs)} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
