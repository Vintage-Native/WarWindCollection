#!/usr/bin/env python3
"""Differential check of thing creation (TASKS 2.1k5e, docs/ww1/ai-block-457920.md section 5.2): 0x42c75c
(ww1::create_thing), over 0x424264, 0x425210, 0x426da4, 0x42b344 and 0x424204, against
source/ww1/core/carry_over.

Original, under the QEMU probe after 0x446a20 loaded a level: 0x415f1c builds the pass maps; pokes set
U.+2 of some units, the local player byte [0x4b342c], the dword [0x61254c], P.+0x72 bits 3 and 5 of each player, and seed
some unit lists (P.+0x83/+0x85) and class lists (P.+0x87/+0x89 + 4c) with a thing of the player; then
a guest loop runs a table {subtype, kind, word, x, y, b14, owner}: AL, DL, BX, CL, and y, b14, owner
pushed (the callee pops them, ret 0xc). Results: EAX of each call, and memory after the calls.
Port: the same calls in the same order over a ww1::Memory of the state after the pokes.

    python3 -I checks/ww1/check-create-thing.py            # compare
    python3 -I checks/ww1/check-create-thing.py --mutate   # bit 31 of T.+0x10 set by P.+0x72 bit 3 alone: must fail
    python3 -I checks/ww1/check-create-thing.py --grid     # the --verify-diff case's CRC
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
REGIONS = [(0x4b1940, 0x10), (0x4b2600, 0x4ba000 - 0x4b2600), (0x4d5b78, 0x4800), (0x4e9800, 0x28 * 100),
           (0x4ea7a0, 0x78 * 0xff), (0x4f1f28, 0x12000), (0x503f28, 7 * 200), (0x5044a0, 0x7c * 0x800),
           (0x5425b8, 0x1a67), (0x543f00, 0xf00), (0x57a990, 0x4800), (0x5e1dd0, 0x612550 - 0x5e1dd0)]
SUBTYPES = [0xc, 0x16, 0x20, 0x2a]  # the four 0x457920 creates


def T(i):
    return 0x5044a0 + 0x7c * i


def P(k):
    return 0x544122 + 0x101 * (k - 1)


def views(state):
    out, at = {}, 0
    for a, s in REGIONS:
        out[a] = state[at:at + s]
        at += s
    return out


def plan(state, seed):
    rng = random.Random(seed)
    v = views(state)
    things = v[0x5044a0]
    rec = lambda i: things[0x7c * i:0x7c * (i + 1)]  # noqa: E731
    ut = lambda sub: v[0x4b2600][0x4b3c38 - 0x4b2600 + 0x20 * sub:]  # noqa: E731
    pokes = [(0x4b342c, rng.choice([1, 1, 2, 5, 0]), 1), (0x61254c, rng.choice([0, 1, 0x100]), 4)]
    for k in range(1, 14):
        pokes.append((P(k) + 0x72, rng.choice([0, 8, 0x20, 0x28, 4, 0xff]), 1))
        mine = [i for i in range(1, 0x800) if rec(i)[1] in (1, 2) and rec(i)[0x18] == k]
        if mine and rng.random() < 0.5:  # a list that already holds one of the player's things
            a = rng.choice(mine)
            pokes += [(P(k) + 0x83, a, 2), (P(k) + 0x85, a, 2)]
        for c in rng.sample(range(1, 15), 3):
            if mine and rng.random() < 0.5:
                a = rng.choice(mine)
                pokes += [(P(k) + 0x87 + 4 * c, a, 2), (P(k) + 0x89 + 4 * c, a, 2)]
    for u in rng.sample(range(0xff), 60):  # U.+2 words not 0 (houses, cars and unit 0 share the index)
        pokes.append((0x4ea7a0 + 0x78 * u + 2, rng.getrandbits(16), 2))
    classes = [s for s in range(0x40) if ut(s)[0] < 15]  # class lists 0..14
    calls = []
    for _ in range(300):
        kind = rng.choice([2] * 8 + [1, 3, 4, 5, 6, 8])
        subtype = rng.choice(SUBTYPES * 3 + classes)
        x, y = rng.choice([(rng.randrange(0xc0), rng.randrange(0xc0)), (rng.randrange(0xc0), rng.randrange(0xc0)),
                           (0xbf, rng.randrange(0xc0)), (0, 0)])
        owner = rng.choice(list(range(1, 9)) * 3 + [0, 9, 11, 12, 13])
        calls.append((subtype, kind, rng.choice([0, rng.getrandbits(16)]), x, y, rng.getrandbits(8), owner))
    return pokes, calls


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp create_thing): [0x4b342c] = 1 and
    P[k].+0x72 = 8 (k = 3) or 0x20 (k = 5); for n < 96: subtype (0xc, 0x16, 0x20, 0x2a)[n % 4], or
    n % 0x40 when n % 3 == 2; kind 2, or (1, 3, 6)[n % 3] when n % 8 == 7; word 0x111 n; x (37 n) % 0xc0,
    y (53 n + 7) % 0xc0; b14 n; owner n % 9."""
    pokes = [(0x4b342c, 1, 1), (P(3) + 0x72, 8, 1), (P(5) + 0x72, 0x20, 1)]
    calls = []
    for n in range(96):
        subtype = n % 0x40 if n % 3 == 2 else SUBTYPES[n % 4]
        kind = (1, 3, 6)[n % 3] if n % 8 == 7 else 2
        calls.append((subtype, kind, (0x111 * n) & 0xffff, (37 * n) % 0xc0, (53 * n + 7) % 0xc0, n, n % 9))
    return pokes, calls


def guest_calls(calls):
    table = "".join(".long " + ",".join(f"{a:#x}" for a in c) + "\n" for c in calls)
    return f"""call 1f
1: popl %esi
addl $(2f-1b),%esi
movl ${RESULTS},%edi
movl ${len(calls)},{SAVE + 8}
3: pushl %esi
pushl %edi
pushl 24(%esi)
pushl 20(%esi)
pushl 16(%esi)
movl (%esi),%eax
movl 4(%esi),%edx
movl 8(%esi),%ebx
movl 12(%esi),%ecx
movl $0x42c75c,%ebp
call *%ebp
popl %edi
popl %esi
movl %eax,(%edi)
addl $4,%edi
addl $28,%esi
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


MUTANT = ("((memory.u8(0x544194 + player, 0x42c8fe) & 8) && memory.u32(0x61254c, 0x42c908) != 0);",
          "((memory.u8(0x544194 + player, 0x42c8fe) & 8));")


def port(state, calls, mutate=False, source=None):
    if source is None:
        source = (root / "source/ww1/core/carry_over.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    maps_at = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    table = ",\n".join("{" + ", ".join(f"{a:#x}u" for a in c) + "}" for c in calls)
    driver = f"""#include "core/carry_over.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
static const std::uint32_t calls[][7] = {{
{table}}};
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory memory;
{mapping}    const std::span<std::uint8_t> maps = std::span(state).subspan({maps_at}, 0x4800);
    for (const auto& c : calls) {{
        const ww1::Passage p = ww1::create_thing(memory, maps, static_cast<std::uint8_t>(c[0]), static_cast<std::uint8_t>(c[1]),
                                                 static_cast<std::uint16_t>(c[2]), static_cast<std::uint8_t>(c[3]),
                                                 static_cast<std::uint8_t>(c[4]), static_cast<std::uint8_t>(c[5]),
                                                 static_cast<std::uint8_t>(c[6]));
        if (p.unported) std::printf("U %x\\n", p.unported);
        else std::printf("%x\\n", p.value);
    }}
    std::ofstream after(argv[2], std::ios::binary);
    after.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
}}
"""
    files = ("exe", "passability", "cell_chains", "things", "pass_maps", "region_map", "resources", "cars",
             "carry_over")
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "core").mkdir()
        for header in ("crt", "draw"):
            (work / "core" / f"{header}.hpp").write_text((root / f"source/ww1/core/{header}.hpp").read_text())
        for name in files:
            (work / "core" / f"{name}.hpp").write_text((root / f"source/ww1/core/{name}.hpp").read_text())
            (work / "core" / f"{name}.cpp").write_text(
                source if name == "carry_over" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in files], check=True)
        result = subprocess.run([work / "driver", work / "state.bin", work / "after.bin"], capture_output=True, text=True)
        after = (work / "after.bin").read_bytes() if (work / "after.bin").exists() else b""
    return result.stdout.split("\n")[:-1], result.returncode, after


RUNS = [("LEVELS.DAT 11", "SCENARIO/LEVELS.DAT", 11, False, 11), ("LEVELS.DAT 21", "SCENARIO/LEVELS.DAT", 21, False, 21),
        ("LEVELS.DAT 56", "SCENARIO/LEVELS.DAT", 56, False, 56), ("network", None, 0, True, 7)]


def runs():
    maps = sorted(m for m in (cp.data_dir / "NETWORK").glob("*.LVL") if not m.name.startswith("BLANK"))
    for label, path, level, network, seed in RUNS:
        yield (maps[0].name if path is None else label), (maps[0] if path is None else cp.data_dir / path), level, network, seed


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
        _, calls, results, after = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        blob = struct.pack(f"<{len(results)}I", *results)
        print(f"{len(calls)} calls; CRC-32 of the results {zlib.crc32(blob):#010x},"
              f" of the things after {zlib.crc32(views(after)[0x5044a0]):#010x},"
              f" of the units after {zlib.crc32(views(after)[0x4ea7a0]):#010x},"
              f" of the players after {zlib.crc32(views(after)[0x543f00]):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = total = 0
    for label, path, level, network, seed in runs():
        total += 1
        state, calls, want, after = original(path, level, network, seed)
        got, code, got_after = port(state, calls, mutate)
        bad = [(n, calls[n], f"{want[n]:x}", got[n] if n < len(got) else None)
               for n in range(len(calls)) if n >= len(got) or got[n] != f"{want[n]:x}"]
        memory = first_difference(after, got_after)
        if bad or code or memory:
            failures += 1
            print(f"FAIL {label}: {len(bad)} of {len(calls)} calls differ (exit {code}); first: {bad[:4]};"
                  f" memory: {memory}")
        else:
            print(f"PASS {label}: {len(calls)} calls, {len(set(want))} distinct things, memory equal")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
