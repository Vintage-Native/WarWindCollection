#!/usr/bin/env python3
"""Differential check of the AI building-site search (TASKS 2.1k5b): 0x479a0c (ww1::find_site) with
0x4796e8 (site_flags), 0x44c208 (house_health) and 0x423520 (worker_on), against source/ww1/core/ai_block.

Original, under the QEMU probe after 0x446a20 loaded a level: pokes that give the search something
to find (house foundations at 0 HP, a unit at work on one through an event, 0xe800 cells, seeded
build records G and action records naming a worker for the cached path), then direct calls:
0x44c208 and 0x423520 on every house, 0x4796e8 over windows around workers (also with a = 0xffff),
and 0x479a0c for workers and house subtypes. Results: EAX (AL for 0x4796e8/0x44c208; the 4-byte
block's contents for 0x479a0c), then the build records G of every block.
Port: the same calls in the same order over a ww1::Memory of the state after the pokes.

    python3 -I checks/ww1/check-ai-site.py            # compare
    python3 -I checks/ww1/check-ai-site.py --mutate   # the fallback keeps the first candidate: must fail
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
REGIONS = [(0x4b2600, 0x4ba000 - 0x4b2600), (0x4d5b78, 0x4800), (0x4e9800, 0x28 * 100), (0x4ea7a0, 0x78 * 0xff),
           (0x4f1f28, 0x12000), (0x503f28, 7 * 200), (0x5044a0, 0x7c * 0x800), (0x5425b8, 0x1a67),
           (0x543f00, 0xf00), (0x57a990, 0x4800), (0x580a80, 0x7628 * 14)]
G_AREA = [(0x587cf8 + 0x7628 * o, 6 * 0x51) for o in range(14)]
ROUTINES = {"find_site": 0x479a0c, "site_flags": 0x4796e8, "house_health": 0x44c208, "worker_on": 0x423520}
MASKS = {"find_site": 0xffffffff, "site_flags": 0xff, "house_health": 0xff, "worker_on": 0xffffffff}


def T(i):
    return 0x5044a0 + 0x7c * i


def plan(state, seed):
    """(pokes, calls) for a level whose post-loader state is `state` (REGIONS order)."""
    rng = random.Random(seed)
    view = {}
    at = 0
    for a, s in REGIONS:
        view[a] = state[at:at + s]
        at += s
    things = view[0x5044a0]
    rec = lambda i: things[0x7c * i:0x7c * (i + 1)]  # noqa: E731
    u16 = lambda b, o: struct.unpack_from("<H", b, o)[0]  # noqa: E731
    workers = [i for i in range(1, 0x800) if rec(i)[1] == 2 and 1 <= rec(i)[0x18] <= 8]
    houses = [i for i in range(1, 0x800) if rec(i)[1] == 1]
    cars = [i for i in range(1, 0x800) if rec(i)[1] == 3]
    pos = lambda i: (struct.unpack_from("<h", rec(i), 4)[0], struct.unpack_from("<h", rec(i), 6)[0])  # noqa: E731
    pokes, calls = [], []
    # G records of every block: a pattern, so writes and the 0xc0 sentinel show
    for o in range(14):
        for g in range(6):
            base = 0x587cf8 + 0x7628 * o + 0x51 * g
            pokes += [(base + 2, rng.choice([0xc0, 0x11, 0x23]), 4), (base + 6, rng.choice([0xc0, 0x17]), 4),
                      (base + 0xa, 0x5a, 1)]
    # half the houses become foundations (house record +2 = 0); a unit at work on one of them
    for h in houses[::2]:
        pokes.append((0x503f28 + 7 * u16(rec(h), 2) + 2, 0, 2))
    # odd houses: HP 1, exactly half of HT.+1, half + 1 (0x44c208's 2 / 0 edge)
    ht = view[0x4b2600][0x4b5e4c - 0x4b2600:]
    for n, h in enumerate(houses[1::2][:6]):
        half = u16(ht, 0x18 * rec(h)[0] + 1) // 2
        pokes.append((0x503f28 + 7 * u16(rec(h), 2) + 2, (1, half, half + 1)[n % 3], 2))
    count = struct.unpack_from("<I", view[0x4b2600], 0x4b3ae4 - 0x4b2600)[0] & 0xff
    busy = []
    for n, h in enumerate(houses[1:2] + houses[::4][:2]):  # the first is not a foundation; the last entry matches
        w = workers[-1 - n]
        unit = 0x4ea7a0 + 0x78 * u16(rec(w), 2)
        pokes += [(unit + 2, h, 2), (unit + 0x15, (0xc, 0xb, 0x10)[n], 1)]
        busy.append(w)
    for n, w in enumerate(busy):
        e = 0x5425b8 + 9 * (count + 1 + n)
        pokes += [(e, w + 0x800 * n, 2), (e + 7, 3, 1)]
    pokes.append((0x4b3ae4, count + len(busy), 4))
    # 0xe800 ground near some workers
    thing_map = view[0x4f1f28]
    for w in workers[1:6:2]:
        x, y = pos(w)
        for dx, dy in ((2, 1), (-3, 0), (0, 3)):
            cx, cy = x + dx, y + dy
            if 0 <= cx < 0xc0 and 0 <= cy < 0xc0:
                word = u16(thing_map, 2 * (cx + 0xc0 * cy))
                pokes.append((0x4f1f28 + 2 * (cx + 0xc0 * cy), (word & 0x7ff) | 0xe800, 2))
    # open ground (code 0) under a whole window around two workers: every candidate gets bit 8, the
    # last one wins; 0xe800 under a window around two others: no site at all
    def ground(cx, cy, code):
        if 0 <= cx < 0xc0 and 0 <= cy < 0xc0:
            word = u16(thing_map, 2 * (cx + 0xc0 * cy))
            pokes.append((0x4f1f28 + 2 * (cx + 0xc0 * cy), (word & 0x7ff) | code, 2))
    open_workers, walled = workers[6:8], workers[8:10]
    for w, code, reach in [(w, 0, 6) for w in open_workers] + [(w, 0xe800, 26) for w in walled]:
        x, y = pos(w)
        for cy in range(y - reach, y + reach + 1):
            for cx in range(x - reach, x + reach + 1):
                ground(cx, cy, code)
    # house footprints on open ground: 0x4796e8 reaches the house tests
    for h in houses[:6]:
        hx, hy = pos(h)
        for cy in range(hy - 2, hy + 8):
            for cx in range(hx, hx + 6):
                ground(cx, cy, 0)
    # cached path: a record names the worker, and its G.+2 is not 0xc0 (or is)
    for n, w in enumerate(workers[:4]):
        o = rec(w)[0x18]
        s = n % 6
        m = s if 1 <= s <= 5 else 0
        pokes.append((0x587b4b + 0x7628 * o + 11 * m + 9, w, 2))
        pokes.append((0x587cf8 + 0x7628 * o + 0x51 * s + 2, 0xc0 if n == 3 else 0x31 + n, 4))
    w = workers[4]  # subtype 7 reads record 0 (table 0x4799f4)
    o = rec(w)[0x18]
    pokes += [(0x587b4b + 0x7628 * o + 9, w, 2), (0x587cf8 + 0x7628 * o + 0x51 * 7 + 2, 0x44, 4)]
    for h in houses:
        calls.append(("house_health", [h]))
        calls.append(("worker_on", [h]))
    for c in cars[:6]:
        calls.append(("worker_on", [c]))
    for w in rng.sample(workers, min(4, len(workers))) + houses[:1]:
        x, y = pos(w)
        a = w if rng.random() < 0.8 else 0xffff
        s = rng.choice([0, 1, 2, 3, 4, 5, rec(houses[0])[0] if houses else 0])
        for dy in range(-6, 4):
            for dx in range(-6, 4):
                calls.append(("site_flags", [a, s, (x + dx) & 0xffffffff, (y + dy) & 0xffffffff]))
    for h in houses[:6]:  # the house tests, at the house's own corner and next to it
        hx, hy = pos(h)
        for s, dx, dy in ((rec(h)[0], 0, 0), (rec(h)[0] + 1, 0, 0), (rec(h)[0], 1, 0), (rec(h)[0], 0, 1)):
            calls.append(("site_flags", [workers[-1], s, (hx + dx) & 0xffffffff, (hy + dy) & 0xffffffff]))
    for h in houses[:3]:  # windows around houses (door cells, flag 0 of 0x425568)
        x, y = pos(h)
        for dy in range(-3, 6):
            for dx in range(-3, 6):
                calls.append(("site_flags", [workers[0], 1, (x + dx) & 0xffffffff, (y + dy) & 0xffffffff]))
    for c in cars[:2]:  # cars with T.+0x10 bit 1: 0x425568's flag (0 here) decides
        pokes.append((T(c) + 0x10, rec(c)[0x10] | 2, 1))
        x, y = pos(c)
        for dy in range(-4, 3):
            for dx in range(-4, 3):
                calls.append(("site_flags", [workers[0], 0, (x + dx) & 0xffffffff, (y + dy) & 0xffffffff]))
    for x0 in (-2, -1, 0xbe):  # the column range test with the right edge inside the map
        for y0 in (3, 0x40):
            calls.append(("site_flags", [workers[0], 2, x0 & 0xffffffff, y0]))
    # the searches: the cached workers first, then workers near foundations, then others
    near = []
    for h in houses[::2][:8]:
        hx, hy = pos(h)
        w = min(workers, key=lambda i: max(abs(pos(i)[0] - hx), abs(pos(i)[1] - hy)))
        near.append((w, rec(h)[0]))
    for n, w in enumerate(workers[:4]):
        calls.append(("find_site", [w, n % 6]))
    calls.append(("find_site", [workers[4], 7]))
    for w in open_workers + walled:
        calls.append(("find_site", [w, 1]))
        calls.append(("find_site", [w, 4]))
    for w, s in near:
        calls.append(("find_site", [w, s]))
    for w in rng.sample(workers, min(12, len(workers))):
        calls.append(("find_site", [w, rng.choice([0, 1, 2, 3, 4, 5, 6, 9, 0x10])]))
    calls.append(("find_site", [workers[0], 0]))  # again: sees the record the first search wrote
    return pokes, calls


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp ai_site): no pokes; every house
    through 0x44c208 and 0x423520, 0x4796e8 over 8x8 windows around the first three units owned by
    players 1..8 (s 0, 1, 2), then 0x479a0c for the first eight such units with s 0, 1 and 4."""
    things = state[sum(s for a, s in REGIONS[:6]):][:0x7c * 0x800]
    rec = lambda i: things[0x7c * i:0x7c * (i + 1)]  # noqa: E731
    workers = [i for i in range(1, 0x800) if rec(i)[1] == 2 and 1 <= rec(i)[0x18] <= 8]
    houses = [i for i in range(1, 0x800) if rec(i)[1] == 1]
    calls = []
    for h in houses:
        calls += [("house_health", [h]), ("worker_on", [h])]
    for n, w in enumerate(workers[:3]):
        x, y = struct.unpack_from("<hh", rec(w), 4)
        for dy in range(-5, 3):
            for dx in range(-5, 3):
                calls.append(("site_flags", [w, n, (x + dx) & 0xffffffff, (y + dy) & 0xffffffff]))
    for w in workers[:8]:
        for s in (0, 1, 4):
            calls.append(("find_site", [w, s]))
    return [], calls


def original(path, level, network, seed):
    state = cp.run_loader(path, level, network, "".join(cp.dump(a, s) for a, s in REGIONS))
    pokes, calls = grid(state) if seed is None else plan(state, seed)
    body = ""
    for a, v, size in pokes:
        body += {1: f"movb ${v},{a}\n", 2: f"movw ${v},{a}\n", 4: f"movl ${v},{a}\n"}[size]
    body += "".join(cp.dump(a, s) for a, s in REGIONS)
    regs = ("eax", "edx", "ebx", "ecx")
    for n, (name, args) in enumerate(calls):
        body += "".join(f"movl ${v},%{regs[i]}\n" for i, v in enumerate(args))
        body += f"movl ${ROUTINES[name]},%esi\ncall *%esi\n"
        if name == "find_site":  # 0 or the block's contents (never 0: x0 = y0 = 0 is not a site here)
            body += f"testl %eax,%eax\njz 7f\nmovl (%eax),%eax\n7: movl %eax,{RESULTS + 4 * n}\n"
        else:
            body += f"movl %eax,{RESULTS + 4 * n}\n"
    body += cp.dump(RESULTS, 4 * len(calls)) + "".join(cp.dump(a, s) for a, s in G_AREA)
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    want = len(state) + 4 * len(calls) + sum(s for _, s in G_AREA)
    if len(data) != want:
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {want}")
    results = [v & MASKS[calls[n][0]] for n, v in enumerate(struct.unpack_from(f"<{len(calls)}I", data, size))]
    return data[:size], calls, results, data[size + 4 * len(calls):]


def port(state, calls, mutate=False):
    source = (root / "source/ww1/core/ai_block.cpp").read_text()
    if mutate:
        a = "            best_x = sx, best_y = sy, best_f = f;"
        assert a in source
        source = source.replace(a, "            if (static_cast<std::uint16_t>(best_x) == 0xc0) best_x = sx, best_y = sy, best_f = f;")
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    lines = []
    for name, args in calls:
        if name == "find_site":
            lines.append(f"    {{ auto r = ww1::find_site(memory, {args[0]}u, {args[1]}u); if (r.unported) std::printf(\"U %x\\n\", r.unported);"
                         f" else std::printf(\"%x\\n\", r.found ? (static_cast<std::uint32_t>(static_cast<std::uint16_t>(r.y)) << 16 | static_cast<std::uint16_t>(r.x)) : 0u); }}")
        else:
            a = ", ".join(f"{v}u" for v in args)
            lines.append(f"    show(ww1::{name}(memory, {a}), {MASKS[name]:#x}u);")
    g_dump = "".join(f"    for (std::uint32_t k = 0; k < {s:#x}; ++k) std::printf(\"%02x\", memory.u8({a:#x} + k, 0));\n"
                     f"    std::printf(\"\\n\");\n" for a, s in G_AREA)
    driver = f"""#include "core/ai_block.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
static void show(const ww1::Passage& p, std::uint32_t mask) {{
    if (p.unported) std::printf("U %x\\n", p.unported);
    else std::printf("%x\\n", p.value & mask);
}}
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory memory;
{mapping}{chr(10).join(lines)}
{g_dump}}}
"""
    names = ("exe", "passability", "cell_chains", "things", "pass_maps", "region_map", "resources", "mission_start", "walk_cost",
             "cars", "carry_over", "ai_block")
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
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in names], check=True)
        result = subprocess.run([work / "driver", work / "state.bin"], capture_output=True, text=True)
    out = result.stdout.split("\n")[:-1]
    return out[:len(calls)], bytes.fromhex("".join(out[len(calls):])), result.returncode


def main():
    if "--grid" in sys.argv:
        import zlib
        _, calls, results, g = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        blob = struct.pack(f"<{len(results)}I", *results) + g
        print(f"{len(calls)} calls, {sum(1 for (n, _), v in zip(calls, results) if n == 'find_site' and v)} sites;"
              f" CRC-32 of the results and G {zlib.crc32(blob):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    levels_dat = cp.data_dir / "SCENARIO/LEVELS.DAT"
    maps = sorted(m for m in (cp.data_dir / "NETWORK").glob("*.LVL") if not m.name.startswith("BLANK"))
    runs = [("LEVELS.DAT 11", levels_dat, 11, False, 11), ("LEVELS.DAT 21", levels_dat, 21, False, 21),
            ("LEVELS.DAT 56", levels_dat, 56, False, 56), (maps[0].name, maps[0], 0, True, 7)]
    failures = 0
    for label, path, level, network, seed in runs:
        state, calls, want, g_want = original(path, level, network, seed)
        got, g_got, code = port(state, calls, mutate)
        bad = [(n, calls[n], f"{want[n]:x}", got[n] if n < len(got) else None)
               for n in range(len(calls)) if n >= len(got) or got[n] != f"{want[n]:x}"]
        found = sum(1 for (name, _), v in zip(calls, want) if name == "find_site" and v)
        flags = sorted({v for (name, _), v in zip(calls, want) if name == "site_flags"})
        if bad or g_got != g_want or code:
            failures += 1
            first_g = next((i for i in range(min(len(g_got), len(g_want))) if g_got[i] != g_want[i]), None)
            print(f"FAIL {label}: {len(bad)} of {len(calls)} calls differ, G {'equal' if g_got == g_want else f'differs at byte {first_g}'}"
                  f" (exit {code}); first: {bad[:3]}")
        else:
            print(f"PASS {label}: {len(calls)} calls, {found} sites found, site flags seen {[hex(f) for f in flags]}")
    print(f"{len(runs) - failures}/{len(runs)} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
