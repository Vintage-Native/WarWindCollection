#!/usr/bin/env python3
"""Differential check of the network AI start (TASKS 2.1k5): 0x41f64c's instructions 0x41fbf1-0x41fc83
(ww1::start_network_ai): 0x4578bc for blocks 0..12, 0x4270d0 for P[1..12].+0x70, 0x457920(0, 1, 1, 0),
0x41f4e8(1), then the missing-unit error 0x41051c(2, 0x8000044c, player) for players 1..8.

Original, under the QEMU probe: the state of checks/ww1/check-network-players.py (seats, profile bytes,
name records, players), plus [0x4b2663] on in about two thirds of the runs, bytes in blocks 0..12, release
events (kind 0xf) queued for player 12's and others' things, and two P.+0x70 of 0x100..0x300; then a jump into 0x41fbf1 with 0x41fc83 patched back to the
test, and 0x41051c replaced by a stub that logs (level, player) and returns.
Port: the same, with a sink that logs the same pairs.
Compared: the log, and memory after.

    python3 -I checks/ww1/check-network-ai.py            # compare
    python3 -I checks/ww1/check-network-ai.py --mutate   # the missing-unit test reads bit 4: must fail
    python3 -I checks/ww1/check-network-ai.py --grid     # the --verify-diff case's errors and CRCs
"""
import importlib.util
import random
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import qemu_probe  # noqa: E402,F401

spec = importlib.util.spec_from_file_location("check_network_players", here / "check-network-players.py")
nw = importlib.util.module_from_spec(spec)
spec.loader.exec_module(nw)
cp, ev = nw.cp, nw.ev

root = here.parents[1]
REGIONS = nw.REGIONS
LOG, COUNT = 0x3e0000, 0x3dffd0
P = ev.P


def plan(state, seed):
    rng = random.Random(seed ^ 0x5a5a)
    pokes = nw.plan(state, seed)
    v = ev.views(state)
    rec = ev.things_of(v)
    count = int.from_bytes(v[0x4b2600][0x4b3ae4 - 0x4b2600:][:4], "little") & 0xff
    queued = []
    for k in range(13):  # blocks 0..12 (block 0 too) carry bytes the resets must clear
        for off in rng.sample(range(8, 0x7628), 12):
            pokes.append((0x580a80 + 0x7628 * k + off, rng.randrange(1, 256), 1))
    for k in [12] + rng.sample(range(1, 12), 4):  # P.+0x70 things with release events (some with + 0x800)
        units = [i for i in range(1, 0x800) if rec(i)[1] == 2 and rec(i)[0x18] == k] or \
            [i for i in range(1, 0x800) if rec(i)[1] == 2 and rec(i)[0x18] <= 12]  # any unit when k has none
        if units:
            t = rng.choice(units)
            pokes.append((P(k) + 0x70, t, 2))
            queued += [t, t + 0x800, t]
    for n, word in enumerate(queued):
        e = 0x5425b8 + 9 * (count + 1 + n)
        pokes += [(e, word, 2), (e + 3, 0x40 + n, 2), (e + 5, 0x40 + n, 2), (e + 7, 0xf, 1), (e + 8, 0x99, 1)]
    pokes.append((0x4b3ae4, count + len(queued), 4))
    pokes.append((0x4b2663, rng.choice([1, 1, 0]), 1))
    for k in rng.sample(range(1, 9), 2):  # +0x70 with a zero low byte: the missing-unit test reads a word
        pokes.append((P(k) + 0x70, rng.choice([0x100, 0x200, 0x300]), 2))
    return pokes


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp network_ai): check-network-players.py's
    grid, [0x4b2663] = 1, P[1].+0x70 = 0 and P[6].+0x70 = 0x100 (seats of kind 1), block 0 byte +0x20 = 0x5a."""
    return nw.grid(state) + [(0x4b2663, 1, 1), (P(1) + 0x70, 0, 2), (P(6) + 0x70, 0x100, 2), (0x580a80 + 0x20, 0x5a, 1)]


def original(path, level, network, seed):
    build = "movl $0x415f1c,%esi\ncall *%esi\n"
    state = cp.run_loader(path, level, network, build + "".join(cp.dump(a, s) for a, s in REGIONS))
    body = build
    for a, x, size in (grid(state) if seed is None else plan(state, seed)):
        body += {1: f"movb ${x},{a}\n", 2: f"movw ${x},{a}\n", 4: f"movl ${x},{a}\n"}[size]
    dumps = "".join(cp.dump(a, s) for a, s in REGIONS)
    body += dumps + f"movl $0,{COUNT}\n"
    body += (f"movl 0x2f0ff8,%eax\nmovl %eax,{nw.SAVE}\nmovl 0x2f0ffc,%eax\nmovl %eax,{nw.SAVE + 4}\n"
             "pushal\nmovl $0x41fbf1,%ecx\njmp *%ecx\nnet_done:\npopal\n"
             f"movl {nw.SAVE},%eax\nmovl %eax,0x2f0ff8\nmovl {nw.SAVE + 4},%eax\nmovl %eax,0x2f0ffc\n")
    body += dumps + cp.dump(COUNT, 4) + cp.dump(LOG, 8 * 8) + "jmp 9f\n"
    body += (f"log_stub:\npushl %ecx\nmovl {COUNT},%ecx\nmovl 8(%esp),%eax\nmovl %eax,{LOG}(,%ecx,8)\n"
             f"movl 16(%esp),%eax\nmovl %eax,{LOG + 4}(,%ecx,8)\nincl %ecx\nmovl %ecx,{COUNT}\npopl %ecx\nret\n9:\n")
    patches = qemu_patch(0x41fc83, "net_done") + qemu_patch(0x41051c, "log_stub")
    data = cp.run_loader(path, level, network, patches + body)
    size = sum(s for _, s in REGIONS)
    if len(data) != 2 * size + 4 + 64:
        raise RuntimeError(f"the guest wrote {len(data)} bytes, not {2 * size + 68}")
    n = int.from_bytes(data[2 * size:2 * size + 4], "little")
    log = data[2 * size + 4:]
    pairs = [f"M {int.from_bytes(log[8 * i:8 * i + 4], 'little')} {int.from_bytes(log[8 * i + 4:8 * i + 8], 'little')}"
             for i in range(min(n, 8))]
    return data[:size], pairs, data[size:2 * size]


def qemu_patch(at, label):
    """Guest code: overwrite the instruction at `at` with mov eax, label; jmp eax."""
    return (f"call 8f\n8: popl %eax\naddl $({label} - 8b),%eax\n"
            f"movb $0xb8,{at}\nmovl %eax,{at + 1}\nmovw $0xe0ff,{at + 5}\n")


MUTANT = ("if ((memory.u32(0x544194 + at, 0x41fc52) & 8) != 0",
          "if ((memory.u32(0x544194 + at, 0x41fc52) & 4) != 0")


def port(state, mutate=False):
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
    const ww1::Passage p = ww1::start_network_ai(memory, maps, [](int, std::uint32_t) {{ return false; }},
        [](int level, std::uint32_t, std::uint32_t player) {{ std::printf("M %d %u\\n", level, player); return false; }});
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


def main():
    if "--grid" in sys.argv:
        import zlib
        _, pairs, after = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        v = ev.views(after)
        print(f"errors {pairs}; CRC-32 after: players area {zlib.crc32(v[0x543f00]):#010x},"
              f" blocks {zlib.crc32(v[0x580a80]):#010x}, things {zlib.crc32(v[0x5044a0]):#010x},"
              f" units {zlib.crc32(v[0x4ea7a0]):#010x}, queue {zlib.crc32(v[0x5425b8][:0x1a5e]):#010x}")
        return 0
    mutate = "--mutate" in sys.argv
    failures = total = errors = 0
    for label, path, level, network, seed in nw.runs():
        total += 1
        state, pairs, after = original(path, level, network, seed)
        out, code, got_after = port(state, mutate)
        memory = nw.first_difference(after, got_after)
        errors += len(pairs)
        if out != pairs or code or memory:
            failures += 1
            print(f"FAIL {label}: errors {pairs} vs {out} (exit {code}); memory: {memory}")
        else:
            print(f"PASS {label}: {len(pairs)} missing-unit errors, memory equal")
    print(f"{total - failures}/{total} runs match ({errors} errors)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
