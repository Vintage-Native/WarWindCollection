#!/usr/bin/env python3
"""Differential check of the network mission-start player setup (TASKS 2.1k5): 0x41f4e8
(ww1::start_network_players), over 0x455f38, 0x457920 and the strncpy 0x49a84d, against
source/ww1/core/mission_start.

Original, under the QEMU probe after 0x446a20 loaded a level: 0x415f1c builds the pass and region
maps; the state pokes of checks/ww1/check-ai-evaluate.py, then the seat records 0x61a150 (14 bytes: kind,
dword id), the profile index and flags bytes 0x6127cc/0x6127cd (stride 0x2a), the name records
0x612565 (8 x 0x3c: dword id, name), the local player [0x4b342c], [0x4b2661], P.+0x70 and P.+0x72 of
players 1..8; then one call 0x41f4e8 (EAX 1), with the malloc stand-in restored. EAX is what the last
callee left, so only memory after the call is compared. Profile bytes 4..11 take bytes of the frame's
other locals, so 0x47846c reads its table up to 0x4c193c: 0x4ba000..0x4c2000 is dumped too.
Port: the same call over a ww1::Memory of the state after the pokes.

    python3 -I checks/ww1/check-network-players.py            # compare
    python3 -I checks/ww1/check-network-players.py --mutate   # the local player test off by one: must fail
    python3 -I checks/ww1/check-network-players.py --grid     # the --verify-diff case's CRCs
"""
import importlib.util
import random
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import qemu_probe  # noqa: E402,F401

spec = importlib.util.spec_from_file_location("check_ai_evaluate", here / "check-ai-evaluate.py")
ev = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ev)
cp = ev.cp

root = here.parents[1]
SAVE = 0x3dffc0
REGIONS = [(0x415958, 4)] + ev.REGIONS[:2] + [(0x4ba000, 0x8000)] + ev.REGIONS[2:-2] + [(0x57f1ec, 0x400)] + ev.REGIONS[-2:-1] + \
    [(0x5e1dd0, 0x61a200 - 0x5e1dd0)]
ev.REGIONS = REGIONS  # ev.plan and ev.views read the state in this layout
P = ev.P


def seats(rng, ids):
    """Pokes for the name records (matches anywhere, a repeated id, bytes after the terminator) and the
    destination strings Q[k] + 0..0x13 (seeded, so the zero padding shows)."""
    pokes = []
    names = rng.sample(ids, 6) + [rng.getrandbits(32), rng.getrandbits(32)]
    names[rng.randrange(6, 8)] = rng.choice(ids)  # a later record with an id that may come first too
    rng.shuffle(names)
    for n, ident in enumerate(names):
        at = 0x612565 + 0x3c * n
        pokes.append((at, ident, 4))
        name = bytes(rng.randrange(0x41, 0x5b) for _ in range(rng.choice([0, 3, 8, 19, 20, 24])))
        for k, b in enumerate(name + b"\0" + bytes(rng.randrange(1, 256) for _ in range(6))):
            pokes.append((at + 4 + k, b, 1))
    for i in range(8):
        for k in range(0x14):
            pokes.append((0x5440f8 + 0x101 * i + k, rng.randrange(1, 256), 1))
    return pokes


def plan(state, seed):
    rng = random.Random(seed)
    pokes, _ = ev.plan(state, seed)
    ids = [rng.getrandbits(32) for _ in range(8)]
    for i in range(8):
        pokes += [(0x61a150 + 14 * i, rng.choice([0, 1, 1, 1, 8, 0x10, 2, 4]), 1),
                  (0x61a151 + 14 * i, rng.choice([ids[i], ids[i], rng.getrandbits(32)]), 4),
                  (0x6127cc + 0x2a * i, rng.choice([0, 1, 2, 3, 0, 1, 2, 3, 4, 7, 8, 11]), 1),
                  (0x6127cd + 0x2a * i, rng.getrandbits(8), 1),
                  (P(i + 1) + 0x72, rng.getrandbits(8), 1)]
        if rng.random() < 0.3:
            pokes.append((P(i + 1) + 0x70, 0, 2))
    pokes += seats(rng, ids)
    pokes += [(0x4b342c, rng.choice([1, 1, 2, 5, 8, 0]), 1), (0x4b2661, rng.choice([0, 1]), 1)]
    return pokes


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp network_players): the pokes of
    check-ai-evaluate.py's grid; seat i kind (1, 8, 0x10, 0, 1, 1, 2, 1)[i], id 0x1000 + i; profile byte
    i % 4, flags 0x11 i; name record n id 0x1000 + 7 - n, name "P" + n letters 'a'..; [0x4b342c] = 2."""
    pokes, _ = ev.grid(state)
    for i in range(8):
        pokes += [(0x61a150 + 14 * i, (1, 8, 0x10, 0, 1, 1, 2, 1)[i], 1), (0x61a151 + 14 * i, 0x1000 + i, 4),
                  (0x6127cc + 0x2a * i, i % 4, 1), (0x6127cd + 0x2a * i, 0x11 * i, 1)]
    for n in range(8):
        at = 0x612565 + 0x3c * n
        pokes.append((at, 0x1000 + 7 - n, 4))
        for k, b in enumerate(b"P" + bytes(range(0x61, 0x61 + n)) + b"\0"):
            pokes.append((at + 4 + k, b, 1))
    pokes.append((0x4b342c, 2, 1))
    return pokes


CALL = f"""movl 0x2f0ff8,%eax
movl %eax,{SAVE}
movl 0x2f0ffc,%eax
movl %eax,{SAVE + 4}
movl $1,%eax
movl $0x41f4e8,%ebp
call *%ebp
movl {SAVE},%eax
movl %eax,0x2f0ff8
movl {SAVE + 4},%eax
movl %eax,0x2f0ffc
"""


def original(path, level, network, seed):
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    pokes = grid(state) if seed is None else plan(state, seed)
    body = build
    for a, x, size in pokes:
        body += {1: f"movb ${x},{a}\n", 2: f"movw ${x},{a}\n", 4: f"movl ${x},{a}\n"}[size]
    body += "".join(cp.dump(a, s) for a, s in REGIONS) + CALL + "".join(cp.dump(a, s) for a, s in REGIONS)
    data = cp.run_loader(path, level, network, body)
    size = sum(s for _, s in REGIONS)
    if len(data) != 2 * size:
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {2 * size}")
    return data[:size], [], [], data[size:]


MUTANT = ("if (i != static_cast<std::uint32_t>(m.u8(0x4b342c, 0x41f548)) - 1)",
          "if (i != static_cast<std::uint32_t>(m.u8(0x4b342c, 0x41f548)))")


def port(state, calls=(), mutate=False, source=None):
    if source is None:
        source = (root / "source/ww1/core/mission_start.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    maps_at = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    driver = f"""#include "core/mission_start.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory memory;
{mapping}    const std::span<std::uint8_t> maps = std::span(state).subspan({maps_at}, 0x4800);
    const ww1::Passage p = ww1::start_network_players(memory, maps, [](int, std::uint32_t) {{ return false; }});
    if (p.unported) std::printf("U %x\\n", p.unported);
    std::ofstream after(argv[2], std::ios::binary);
    after.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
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
                source if name == "mission_start" else (root / f"source/ww1/core/{name}.cpp").read_text())
        (work / "driver.cpp").write_text(driver)
        (work / "state.bin").write_bytes(state)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-I", work, "-o",
                        work / "driver", work / "driver.cpp"] + [work / "core" / f"{n}.cpp" for n in files], check=True)
        result = subprocess.run([work / "driver", work / "state.bin", work / "after.bin"], capture_output=True, text=True)
        after = (work / "after.bin").read_bytes() if (work / "after.bin").exists() else b""
    return result.stdout.split("\n")[:-1], result.returncode, after


def runs():
    """The evaluator check's levels and seeds, and a third seed (n + 200) for each."""
    yield from ev.runs()
    for label, path, level, network, seed in list(ev.runs())[:len(ev.RUNS)]:
        yield label.replace(f"seed {seed}", f"seed {seed + 200}"), path, level, network, seed + 200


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
        _, _, _, after = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        v = ev.views(after)
        print(f"CRC-32 after: players area {zlib.crc32(v[0x543f00]):#010x}, blocks {zlib.crc32(v[0x580a80]):#010x},"
              f" things {zlib.crc32(v[0x5044a0]):#010x}, units {zlib.crc32(v[0x4ea7a0]):#010x},"
              f" queue {zlib.crc32(v[0x5425b8][:0x1a5e]):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = total = 0
    for label, path, level, network, seed in runs():
        total += 1
        state, _, _, after = original(path, level, network, seed)
        out, code, got_after = port(state, (), mutate)
        memory = first_difference(after, got_after)
        if out or code or memory:
            failures += 1
            print(f"FAIL {label}: port says {out[:2]} (exit {code}); memory: {memory}")
        else:
            print(f"PASS {label}: memory equal")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
