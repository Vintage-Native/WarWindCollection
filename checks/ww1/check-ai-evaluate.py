#!/usr/bin/env python3
"""Differential check of the AI action evaluator (TASKS 2.1k5d, docs/ww1/ai-block-457920.md section 4.2):
0x47a32c (ww1::evaluate_action) and 0x4793c8 (ww1::evaluate_actions), over the predicates, the group
pick, the site search 0x479a0c and the reachable house 0x44b4ec, against source/ww1/core/ai_block.

Original, under the QEMU probe after 0x446a20 loaded a level: 0x415f1c builds the pass and region
maps; pokes link each owner's houses (the loader leaves P.+0x7f empty), split each owner's units over
class lists 1..14 and vary what the evaluator reads: sides, money, upgrade bits, counts, P.+0x70,
action records, build records and their slots, unit states, unit-type ratios and the mode globals.
Then a guest loop runs a table {routine, k, j} (0x47a32c with EAX k, EDX j, or 0x4793c8 with EAX k),
restoring the malloc stand-in after each call. Results: EAX, and memory after the calls.
Port: the same calls in the same order over a ww1::Memory of the state after the pokes.

    python3 -I checks/ww1/check-ai-evaluate.py            # compare
    python3 -I checks/ww1/check-ai-evaluate.py --mutate   # the count test n <= (h+1) r made n < (h+1) r: must fail
    python3 -I checks/ww1/check-ai-evaluate.py --grid     # the --verify-diff case's CRC
"""
import importlib.util
from contextlib import contextmanager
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
REGIONS = [(0x4b1940, 0x10), (0x4b2600, 0x4ba000 - 0x4b2600), (0x4d5b78, 0x4800), (0x4e9800, 0x28 * 100),
           (0x4ea7a0, 0x78 * 0xff), (0x4f1f28, 0x12000), (0x503f28, 7 * 200), (0x5044a0, 0x7c * 0x800),
           (0x5425b8, 0x1a67), (0x543f00, 0xf00), (0x57a990, 0x4800), (0x580a80, 0x5e1dd0 - 0x580a80),
           (0x5e1dd0, 0x612490 - 0x5e1dd0)]  # B[1..12] end below 0x5e1dd0
ROUTINES = (0x47a32c, 0x4793c8)


def T(i):
    return 0x5044a0 + 0x7c * i


def P(k):
    return 0x544122 + 0x101 * (k - 1)


def A(k, i):
    return 0x587b4b + 0x7628 * k + 11 * i


def G(k, c):
    return 0x587cf8 + 0x7628 * k + 0x51 * c


def views(state):
    out, at = {}, 0
    for a, s in REGIONS:
        out[a] = state[at:at + s]
        at += s
    return out


def things_of(v):
    things = v[0x5044a0]
    rec = lambda i: things[0x7c * i:0x7c * (i + 1)]  # noqa: E731
    return rec


def link_lists(v, rng=None, chains=None):
    """Each owner's houses chained from P.+0x7f through T.+0x3d, in index order; each owner's units
    spread over class lists 1..14 (P.+0x87 + 4c, next T.+0x41), with the classes 2 and 3 the lists
    0x47a0bc reads (P.+0x8f, P.+0x93). Without rng: unit i of an owner goes to class (i % 4) + 1."""
    rec = things_of(v)
    houses = [i for i in range(1, 0x800) if rec(i)[1] == 1]
    units = [i for i in range(1, 0x800) if rec(i)[1] == 2]
    pokes = []
    for k in range(1, 14):
        own = [h for h in houses if rec(h)[0x18] == k]
        pokes.append((P(k) + 0x7f, own[0] if own else 0, 2))
        for a, b in zip(own, own[1:] + [0]):
            pokes.append((T(a) + 0x3d, b, 2))
        mine = [u for u in units if rec(u)[0x18] == k]
        lists = {c: [] for c in range(1, 15)}
        for n, u in enumerate(mine):
            c = (n % 4) + 1 if rng is None else rng.choice([1, 2, 2, 3, 3, 3, 4, 5, 6, 7, 8, 10, 12, 13,
                                                            rng.randrange(1, 15)])
            lists[c].append(u)
        if chains is not None:
            chains[k] = lists
        for c, chain in lists.items():
            pokes.append((P(k) + 0x87 + 4 * c, chain[0] if chain else 0, 2))
            for a, b in zip(chain, chain[1:] + [0]):
                pokes.append((T(a) + 0x41, b, 2))
    return pokes


def plan(state, seed):
    rng = random.Random(seed)
    v = views(state)
    rec = things_of(v)
    chains = {}
    pokes = link_lists(v, rng, chains)
    poke = lambda a, x, n: pokes.append((a, x & ((1 << 8 * n) - 1), n))  # noqa: E731
    # owners 0..12 only: 0x47945c reads the owner's action records, which for the level's owners 90+
    # lie outside the image
    live = [i for i in range(1, 0x800) if rec(i)[1] in (1, 2) and rec(i)[0x18] <= 12]
    units = [i for i in live if rec(i)[1] == 2]
    owners = sorted({rec(u)[0x18] for u in units if 1 <= rec(u)[0x18] <= 12}) or [1]
    dgroup = v[0x4b2600]
    word = lambda a: struct.unpack_from("<h", dgroup, a - 0x4b2600)[0]  # noqa: E731
    # prices the evaluator compares money with: the upgrade tables, the action costs, the unit types
    prices = [word(a) for a in range(0x4b61ac, 0x4b61ca, 2)] + [word(a) for a in range(0x4b61fc, 0x4b6300, 2)] + \
        [word(0x4b3c4f + 0x20 * ty) for ty in range(0x40)]
    prices = sorted({p for p in prices if p > 0})
    if rng.random() < 0.3:  # cost words with the sign bit (the tables are read as signed words)
        for a in rng.sample(range(0x4b61ac, 0x4b61ca, 2), 3):
            pokes.append((a, rng.choice([0x8000, 0xffff, 0x8001]), 2))
    by_category = {cat: [sub for sub in range(0x40) if dgroup[0x4b5e4c - 0x4b2600 + 0x18 * sub] == cat]
                   for cat in (3, 4, 5)}
    for h in [i for i in live if rec(i)[1] == 1]:  # houses of categories 3, 4, 5 (0x44b470, 0x44b4ec)
        if rng.random() < 0.5 and all(by_category.values()):
            poke(T(h), rng.choice(by_category[rng.choice([3, 4, 5])]), 1)
    masks = [0x1f838, 0x7819, 0x4e04, 0x3e50, 3, 2, 1, 5, 0x7c4, 0x1e4, 0x1fa, 0x4180]
    sides = {}
    for k in range(1, 13):
        mine = [i for i in live if rec(i)[0x18] == k] or live
        own_units = [u for u in units if rec(u)[0x18] == k] or units
        side = v[0x543f00][P(k) - 0x543f00]
        if rng.random() < 0.4:
            side = rng.choice([0, 1, 2, 3, 3, 4, 4])
            poke(P(k), side, 1)
        poke(P(k) + 2, rng.choice([0, 50, 100, 200, 300, 800, 1000, 1200, 1500, 2000, 2500, 5000, 0xfffffff0] +
                                  [p + rng.choice([-1, 0, 0, 0, 1]) for p in rng.sample(prices, 6)]), 4)
        upgrades = [0, 0, rng.getrandbits(32), 2, 8, 0xffffffff] + masks + \
            [m & ~(1 << rng.choice([b for b in range(17) if m >> b & 1])) for m in rng.sample(masks, 3)]
        if k in owners:  # every requirement bit, often (j 11..17 pass 0x42b958)
            upgrades += [0xffffffff] * 4 + [0xffffffff & ~(1 << rng.randrange(32))] * 3
        poke(P(k) + 0x66, rng.choice(upgrades), 4)
        for f in range(0x12, 0x18):  # Q.+0x3c..0x41, the houses 0x42b958 asks for
            poke(P(k) + f, rng.choice([0, 1, 1, 1]), 1)
        poke(P(k) + 0x51, rng.choice([0, 0, 1]), 1)
        poke(P(k) + 0x52, rng.choice([0, 0, 1]), 1)
        sides[k] = side
        base = 10 * min(side, 3) + 0xc
        for f in range(base + 0x1f, base + 0x2a):
            poke(P(k) + f, rng.choice([0, 0, 1, 1, 2, 3, 6]), 1)
        poke(P(k) + 0x70, rng.choice(mine + [rng.choice(live)]), 2)
        if rng.random() < 0.6:  # the ratio r of type base + 2 (j 11, 12, 14, 16)
            poke(0x4b3c38 + 0x20 * (base + 2) + 0x19, rng.choice([0, 1, 1, 2]), 1)
        special = chains[k][(6, 8, 3, 10)[side]] if side <= 3 else []
        if special and rng.random() < 0.9:  # j 37: ready special units (0x474b70, 0x4513bc)
            for t in special:
                unit = struct.unpack_from("<H", rec(t), 2)[0]
                poke(T(t), rng.choice([0x11, 0x1d, 0x22, 0x33]), 1)
                if unit < 0xff:
                    poke(0x4ea7a0 + 0x78 * unit + 0x23, rng.choice([0x1f, 0x1f, 0x3f, 0x1e]), 4)
                    poke(0x4ea7a0 + 0x78 * unit + 0x15, rng.choice([0, 0, 1, 0x72, 5]), 1)
            for f, choices in ((0x16, [1, 1, 1, 0]), (0x15, [0, 1, 1, 1]), (0x17, [0, 1, 1, 1]),
                               (0x67, [0, 0x40, 0x40, 0xff]), (0x68, [0, 1, 1, 1])):
                poke(P(k) + f, rng.choice(choices), 1)
        poke(0x580a80 + 0x7628 * k + 0x708a, rng.choice([0, 0xffffffff, rng.getrandbits(32)]), 4)
        for i in rng.sample(range(39), 8):
            poke(A(k, i), rng.choice([0, 1]), 1)
            named = rng.choice([0, 0, rng.choice(own_units)])
            poke(A(k, i) + 9, named, 2)
            unit = struct.unpack_from("<H", rec(named), 2)[0] if named else 0xff
            if unit < 0xff and rng.random() < 0.5:  # an action in progress: its cost is pending (0x479040)
                poke(0x4ea7a0 + 0x78 * unit + 0x15, 0x6d, 1)
        for c in range(6):
            if rng.random() < 0.5:
                poke(G(k, c), rng.choice([0, 0, rng.choice(own_units), rng.choice(live)]), 2)
                poke(G(k, c) + 0xa, rng.choice([0x80, 0, 0x5a]), 1)
                for slot in rng.sample(range(34), 3) + [34]:
                    poke(G(k, c) + 0xb + 2 * slot, rng.choice([0, rng.choice(units)]), 2)
    for u in rng.sample(units, len(units) // 3):
        unit = struct.unpack_from("<H", rec(u), 2)[0]
        if unit < 0xff:
            poke(0x4ea7a0 + 0x78 * unit + 0x15, rng.choice([0, 1, 2, 3, 0x6d, 0x6d, 0x19]), 1)
    for u in rng.sample(units, len(units) // 4):  # worker subtypes of each side, and others (0x44aacc's 0x10000)
        poke(T(u), rng.choice([0xd, 0xe, 0x17, 0x18, 0x22, 0x21, 0x2b, 0x2c, 0xc, rng.randrange(0x40)]), 1)
    for u in units:  # on the map (T.+0x10 bit 7): the loader leaves most units off it, mission start places them
        poke(T(u) + 0x10, rec(u)[0x10] | 0x80 if rng.random() < 0.75 else rec(u)[0x10] & 0x7f, 1)
    for k, side in sides.items():  # sides 0 and 2: a wrong first worker (0x44aacc gives 0x10000), then a free
        # class-3 worker of the right subtype (0xe, 0x22) for 0x47a54a's walk
        if side not in (0, 2) or not chains[k][3] or rng.random() < 0.3:
            continue
        # 0x47a0bc takes the stored worker G[k][c].+0, else the first free class-3 thing not in state 2 or 3,
        # else a class-2 one; the walk takes the first free class-3 thing whatever its state. So: a right
        # class-3 head in state 2 or 3, wrong ones after it and in class 2, or a wrong stored worker.
        right, wrong = (0xe, 0xd) if side == 0 else (0x22, 0x21)
        for u in chains[k][2]:
            poke(T(u), rng.choice([wrong, wrong, right]), 1)
        for n, u in enumerate(chains[k][3]):
            unit = struct.unpack_from("<H", rec(u), 2)[0]
            poke(T(u), right if n == 0 else rng.choice([wrong, wrong, right]), 1)
            poke(T(u) + 0x10, rec(u)[0x10] | 0x80, 1)
            if unit < 0xff:
                state = rng.choice([2, 3, 0]) if n == 0 else rng.choice([0, 0, 2])
                for f, x, size in ((0x15, state, 1), (0x26, 0, 1), (0x61, rng.choice([0, 7, 0x28]), 4)):
                    poke(0x4ea7a0 + 0x78 * unit + f, x, size)
        for c in (3, 5):
            if chains[k][2] and rng.random() < 0.4:
                poke(G(k, c), rng.choice(chains[k][2]), 2)
                poke(G(k, c) + 0xa, 0, 1)
        for f in (0x12, 0x2d, 0x41):  # Q.+0x3c, +0x57, +0x6b
            poke(P(k) + f, 1, 1)
        poke(P(k) + 2, 50000, 4)  # no other bit than 0x10000 from 0x44aacc
        for i in range(39):  # no record names the workers (0x47951c)
            poke(A(k, i) + 9, 0, 2)
    exact = []  # players whose money is a price (equal, or one off), with nothing pending, and their j
    rows = {j: [3, 5, 6, 7, 8, 9, 10][j - 11] for j in range(11, 18)}
    rows[37] = 13
    for k in rng.sample(sorted(sides), 6):
        side = sides[k]
        if side > 3:
            continue
        j = rng.choice(list(rows))
        price = word(0x4b61fc + 10 * (rows[j] - 1) + 2 * side)
        poke(P(k) + 2, price + rng.choice([0, 0, -1, 1]), 4)
        poke(P(k) + 0x66, 0xffffffff, 4)
        for f in range(0x12, 0x18):
            poke(P(k) + f, 1, 1)
        for i in range(39):
            poke(A(k, i) + 9, 0, 2)
        base = 10 * side + 0xc
        poke(P(k) + base + 0x21, rng.choice([0, 1, 1, 2]), 1)  # h, the count of type base + 2
        poke(0x4b3c38 + 0x20 * (base + 2) + 0x19, rng.choice([1, 1, 2, 3]), 1)  # r
        exact.append((k, j))
    for ty in rng.sample(range(0x40), 8):
        poke(0x4b3c38 + 0x20 * ty + 0x19, rng.choice([0, 1, 1, 2, 3]), 1)
    poke(0x4b66ec, rng.choice([0, 0, 1, 2]), 4)
    poke(0x4b66e8, rng.choice([0xffffffff, 0, 1, 2, 5]), 4)
    poke(0x4b342e, rng.choice([0, 0, 1]), 1)
    calls = []
    for _ in range(1000):
        k = rng.choice(list(range(1, 13)) + owners * 8 + [0, 0])  # mostly players with units
        if rng.random() < 0.03:
            calls.append((1, k, 0))
            continue
        j = rng.choice(list(range(39)) + list(range(6)) * 2 + list(range(11, 18)) + list(range(32, 38)) * 3 +
                       [39, 40, 0xffffffff])
        calls.append((0, k, j))
    for k, j in exact:
        calls += [(0, k, j), (0, k, j)]
    calls += [(0, 0, j) for j in range(40)]  # k = 0 returns before reading anything
    return pokes, calls


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp ai_evaluate): link_lists without
    rng; units with i % 4 != 0 on the map (T.+0x10 |= 0x80); for k 1..8: P.+2 = 700 k, P.+0x66 = 0,
    P.+0x12..0x17 = 1, and with base = 10 min(side, 3) + 0xc, P.+base+0x1f..base+0x29 = (k + f) % 3;
    then 0x47a32c(k, j) for j 0..39 and 0x4793c8(k), k 1..8 in order."""
    v = views(state)
    rec = things_of(v)
    pokes = link_lists(v)
    for i in range(1, 0x800):
        if rec(i)[1] == 2 and i % 4:
            pokes.append((T(i) + 0x10, rec(i)[0x10] | 0x80, 1))
    for k in range(1, 9):
        base = 10 * min(v[0x543f00][P(k) - 0x543f00], 3) + 0xc
        pokes += [(P(k) + 2, 700 * k, 4), (P(k) + 0x66, 0, 4)] + [(P(k) + f, 1, 1) for f in range(0x12, 0x18)]
        pokes += [(P(k) + f, (k + f) % 3, 1) for f in range(base + 0x1f, base + 0x2a)]
    calls = []
    for k in range(1, 9):
        calls += [(0, k, j) for j in range(40)] + [(1, k, 0)]
    return pokes, calls


def guest_calls(calls):
    table = "".join(f".long {r},{k:#x},{j:#x}\n" for r, k, j in calls)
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
movl $0x47a32c,%ebp
cmpl $0,(%esi)
je 5f
movl $0x4793c8,%ebp
5: movl 4(%esi),%eax
movl 8(%esi),%edx
call *%ebp
popl %edi
popl %esi
movl %eax,(%edi)
movl {SAVE},%eax
movl %eax,0x2f0ff8
movl {SAVE + 4},%eax
movl %eax,0x2f0ffc
addl $4,%edi
addl $12,%esi
decl {SAVE + 8}
jnz 3b
jmp 4f
2:
{table}4:
"""


def original(path, level, network, seed, *, plan_override=None):
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    if plan_override is None:
        pokes, calls = grid(state) if seed is None else plan(state, seed)
    else:
        pokes, calls = plan_override(state)
    body = build
    for a, x, size in pokes:
        body += {1: f"movb ${x},{a}\n", 2: f"movw ${x},{a}\n", 4: f"movl ${x},{a}\n"}[size]
    body += "".join(cp.dump(a, s) for a, s in REGIONS)
    body += guest_calls(calls)
    body += cp.dump(RESULTS, 4 * len(calls)) + "".join(cp.dump(a, s) for a, s in REGIONS)
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    if len(data) != 2 * size + 4 * len(calls):
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {2 * size + 4 * len(calls)}")
    return (data[:size], calls, list(struct.unpack_from(f"<{len(calls)}I", data, size)),
            data[size + 4 * len(calls):])


MUTANT = ("        if ((j == 11 || j == 12 || j == 14 || j == 16) && n <= (h + 1) * r) {",
          "        if ((j == 11 || j == 12 || j == 14 || j == 16) && n < (h + 1) * r) {")


@contextmanager
def build_port(mutate=False, source=None):
    source_root = root / "source/ww1"
    ai_file = source_root / "core/ai_block.cpp"
    if mutate:
        if source is None:
            source = ai_file.read_text()
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    driver = f"""#include "core/ai_block.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory memory;
{mapping}    std::ifstream calls(argv[2]);
    std::uint32_t all, player, action;
    while (calls >> all >> player >> action) {{
        const ww1::Passage p = all ? ww1::evaluate_actions(memory, player) : ww1::evaluate_action(memory, player, action);
        if (p.unported) std::printf("U %x\\n", p.unported);
        else std::printf("%x\\n", p.value);
    }}
    if (!calls.eof()) return 2;
    std::ofstream after(argv[3], std::ios::binary);
    after.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
    return after ? 0 : 2;
}}
"""
    files = ("exe", "passability", "cell_chains", "things", "pass_maps", "region_map", "resources", "mission_start",
             "walk_cost", "cars", "carry_over")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        if source is not None:
            ai_file = work / "ai_block.cpp"
            ai_file.write_text(source)
        (work / "driver.cpp").write_text(driver)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", source_root, "-o",
                        work / "driver", work / "driver.cpp", ai_file] +
                       [source_root / "core" / f"{name}.cpp" for name in files], check=True)

        def run(state, calls):
            state_file, calls_file, after_file = (work / name for name in ("state.bin", "calls.txt", "after.bin"))
            state_file.write_bytes(state)
            calls_file.write_text("".join(f"{all_actions} {player} {action & 0xffffffff}\n"
                                          for all_actions, player, action in calls))
            after_file.unlink(missing_ok=True)
            result = subprocess.run([work / "driver", state_file, calls_file, after_file], capture_output=True,
                                    text=True, timeout=120)
            after = after_file.read_bytes() if after_file.exists() else b""
            return result.stdout.splitlines(), result.returncode, after

        yield run


def port(state, calls, mutate=False, source=None):
    with build_port(mutate, source) as run:
        return run(state, calls)


RUNS = [("LEVELS.DAT 11", "SCENARIO/LEVELS.DAT", 11, False, 11), ("LEVELS.DAT 21", "SCENARIO/LEVELS.DAT", 21, False, 21),
        ("LEVELS.DAT 56", "SCENARIO/LEVELS.DAT", 56, False, 56), ("LEVELS.DAT 14", "SCENARIO/LEVELS.DAT", 14, False, 14),
        ("LEVELS.DAT 26", "SCENARIO/LEVELS.DAT", 26, False, 26), ("network", None, 0, True, 7)]


def runs():
    """Each level twice, with seeds n and n + 100: one seed's random state misses rare branches."""
    maps = sorted(m for m in (cp.data_dir / "NETWORK").glob("*.LVL") if not m.name.startswith("BLANK"))
    for extra in (0, 100):
        for label, path, level, network, seed in RUNS:
            yield ((maps[0].name if path is None else label) + f" seed {seed + extra}",
                   (maps[0] if path is None else cp.data_dir / path), level, network, seed + extra)


def training_without_workers(_state):
    """Action 12 reaches the n <= 0 branch with h = 3 and enough money."""
    player = P(1)
    type_table = 0x4b3c38
    base = 0xc
    trained = type_table + 0x20 * 0x10
    pokes = [
        (player, 0, 1),
        (player + 2, 50000, 4),
        (player + 0x8f, 0, 2),         # empty class-2 list, so n = 0
        (player + 0x72, 0, 1),
        (player + base + 0x21, 3, 1),  # count h
        (trained + 0x1a, 0, 2),
        (trained + 0x1c, 0, 4),       # clear the training prerequisites
        (0x4b3c91 + 0x20 * base, 1, 1),  # ratio r
    ]
    pokes += [(A(1, i) + 9, 0, 2) for i in range(39)]  # no pending action costs
    return pokes, [(0, 1, 12)]


def training_with_one_worker(state):
    """Actions 11 and 12 reach the same count threshold with n = 1 and h = 3."""
    pokes, _ = training_without_workers(state)
    thing = 3
    record = things_of(views(state))(thing)
    if record[1] != 2 or record[0x18] != 1:
        raise ValueError("LEVELS.DAT 11 training fixture expects thing 3 to be a player 1 unit")
    unit = 0x4ea7a0 + 0x78 * struct.unpack_from("<H", record, 2)[0]
    trained = 0x4b3c38 + 0x20 * 0xe
    pokes += [
        (P(1) + 0x8f, thing, 2),  # class 2 contains one unengaged worker
        (T(thing) + 0x41, 0, 2),
        (T(thing) + 0x10, record[0x10] | 0x80, 1),
        (unit + 0x15, 0, 1),
        (unit + 0x61, 0, 4),
        (trained + 0x1a, 0, 2),
        (trained + 0x1c, 0, 4),
        (0x4b66ec, 1, 4),         # bypass the campaign-only training restriction
    ]
    return pokes, [(0, 1, 11), (0, 1, 12)]


def special_unit_on_side_four(state):
    """Action 37 on side 4 uses the incoming class index k - 1."""
    player = P(1)
    thing = 3
    record = things_of(views(state))(thing)
    if record[1] != 2:
        raise ValueError("LEVELS.DAT 11 fixture expects thing 3 to be a unit")
    unit = 0x4ea7a0 + 0x78 * struct.unpack_from("<H", record, 2)[0]
    pokes = [
        (player, 4, 1),
        (player + 2, 0xffffffff, 4),
        (player + 0x16, 1, 1),
        (player + 0x67, 0x40, 1),
        (player + 0x87, thing, 2),  # class 0 has the ready unit
        (player + 0x8b, 0, 2),     # class 1 is empty
        (T(thing), 0x22, 1),
        (T(thing) + 0x41, 0, 2),
        (unit + 0x23, 0x1f, 4),
        (unit + 0x15, 0, 1),
        (0x4b66ec, 1, 4),
    ]
    pokes += [(A(1, i) + 9, 0, 2) for i in range(39)]
    return pokes, [(0, 1, 37)]


def fixtures():
    for label, path, level, network, seed in runs():
        yield label, original(path, level, network, seed)
    level = cp.data_dir / "SCENARIO/LEVELS.DAT"
    yield "LEVELS.DAT 11 action 12 with no workers", original(
        level, 11, False, None, plan_override=training_without_workers)
    yield "LEVELS.DAT 11 actions 11 and 12 with one worker", original(
        level, 11, False, None, plan_override=training_with_one_worker)
    yield "LEVELS.DAT 11 action 37 on side 4", original(
        level, 11, False, None, plan_override=special_unit_on_side_four)


def first_difference(want, got):
    at = 0
    for a, s in REGIONS:
        for n in range(s):
            if at + n >= len(got) or want[at + n] != got[at + n]:
                return f"{a + n:#x}: {want[at + n]:#x} vs {got[at + n] if at + n < len(got) else None}"
        at += s
    return None


def main():
    if "--grid" in sys.argv:
        import zlib
        _, calls, results, _ = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        blob = struct.pack(f"<{len(results)}I", *results)
        print(f"{len(calls)} calls, {sum(1 for x in results if x == 1)} possible;"
              f" CRC-32 of the results {zlib.crc32(blob):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = total = 0
    for label, (state, calls, want, after) in fixtures():
        total += 1
        got, code, got_after = port(state, calls, mutate)
        bad = [(n, calls[n], f"{want[n]:x}", got[n] if n < len(got) else None)
               for n in range(len(calls)) if n >= len(got) or got[n] != f"{want[n]:x}"]
        memory = first_difference(after, got_after)
        if bad or code or memory:
            failures += 1
            print(f"FAIL {label}: {len(bad)} of {len(calls)} calls differ (exit {code}); first: {bad[:4]};"
                  f" memory: {memory}")
        else:
            by_j = {}
            for (r, _, j), x in zip(calls, want):
                if r == 0 and x == 1:
                    by_j[j] = by_j.get(j, 0) + 1
            print(f"PASS {label}: {len(calls)} calls, {sum(by_j.values())} possible over j {sorted(by_j)}")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
