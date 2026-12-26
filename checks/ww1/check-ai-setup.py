#!/usr/bin/env python3
"""Differential check of the AI block setup (TASKS 2.1k5f, docs/ww1/ai-block-457920.md sections 1-3):
0x457920 (ww1::setup_ai_block) with 0x47846c, the evaluator 0x4793c8, 0x42c75c, 0x4253ec, the network
retag and 0x4938c8, against source/ww1/core/ai_block.

Original, under the QEMU probe after 0x446a20 loaded a level: 0x415f1c builds the pass and region
maps; the state pokes of checks/ww1/check-ai-evaluate.py (lists linked, players, records, units) plus
block fields S3 resets, A.+5, P.+0x72, each player's unit list (P.+0x83, next T.+0x3d), and
players 9 and 11 without P.+0x70 at times and the network flag [0x4b66ec] = 1 in some runs; then a
guest loop runs a table {k, profile, flags, c}: first the 14 single-player mission-start calls
(k, 0, 1, 0) for k 0..12 and (0, 1, 1, 0), then random ones, restoring the malloc stand-in after each.
Results: EAX, and memory after the calls (the blocks B[0..12], players, things, units, maps).
Port: the same calls in the same order over a ww1::Memory of the state after the pokes.

    python3 -I checks/ww1/check-ai-setup.py            # compare
    python3 -I checks/ww1/check-ai-setup.py --mutate   # S4 sets P.+0x72 bit 3 for k 10 too: must fail
    python3 -I checks/ww1/check-ai-setup.py --grid     # the --verify-diff case's CRCs
"""
import importlib.util
import random
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import qemu_probe  # noqa: E402,F401
from core_driver import build_driver

spec = importlib.util.spec_from_file_location("check_ai_evaluate", here / "check-ai-evaluate.py")
ev = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ev)
cp = ev.cp

root = here.parents[1]
RESULTS, SAVE = 0x3e0000, 0x3dffc0
REGIONS = ev.REGIONS[:-1] + [(0x5e1dd0, 0x612550 - 0x5e1dd0)]  # 0x42c75c reads [0x61254c]
ev.REGIONS = REGIONS  # ev.plan and ev.views read the state in this layout
P = ev.P


def plan(state, seed):
    rng = random.Random(seed)
    pokes, _ = ev.plan(state, seed)
    v = ev.views(state)
    rec = ev.things_of(v)
    for k in range(13):  # fields S3 clears or sets, A.+5, P.+0x72, and the unit list S6 walks
        B = 0x580a80 + 0x7628 * k
        for off in (9, 0x100, 0x4808, 0x6c09, 0x7088, 0x7089, 0x70c7, 0x75f0, 0x75ef, 0x7093, 0x75f4):
            pokes.append((B + off, rng.getrandbits(8) | 1, 1))
        for j in rng.sample(range(39), 5):
            pokes.append((ev.A(k, j) + 5, rng.getrandbits(32), 4))
        if k:
            pokes.append((P(k) + 0x72, rng.getrandbits(8), 1))
            units = [i for i in range(1, 0x800) if rec(i)[1] == 2 and rec(i)[0x18] == k]
            if units:
                pokes += [(P(k) + 0x83, units[0], 2), (P(k) + 0x85, units[-1], 2)]
                for a, b in zip(units, units[1:] + [0]):
                    pokes += [(ev.T(a) + 0x3d, b, 2), (ev.T(b) + 0x3b, a, 2)] if b else [(ev.T(a) + 0x3d, 0, 2)]
    for k in (9, 11):  # S5: a new off-map thing when P.+0x70 is 0 and the side is 0..3
        if rng.random() < 0.7:
            pokes += [(P(k) + 0x70, 0, 2), (P(k), rng.choice([0, 1, 2, 3, 3, 4]), 1)]
    network = rng.random() < 0.5
    pokes.append((0x4b66ec, 1 if network else rng.choice([0, 2]), 4))
    pokes.append((0x61254c, rng.choice([0, 1]), 4))
    calls = [(k, 0, 1, 0) for k in range(13)] + [(0, 1, 1, 0)]
    for _ in range(40):
        calls.append((rng.choice(list(range(13)) + [1, 2, 9, 11]), rng.choice([0, 1, 1, 2, 3, 4, 5, 6, 7, 9]),
                      rng.getrandbits(8) & rng.choice([0xff, 0x11, 0x10, 1, 0]), rng.getrandbits(8)))
    return pokes, calls


def grid(state):
    """The fixed case --verify-diff repeats (source/ww1/core/verify.cpp ai_setup): the pokes of
    check-ai-evaluate.py's grid, P[9].+0x70 = 0 and P[9].+0 = 1; then the 14 mission-start calls and
    (k, 4 + k % 4, 0x11 k, k) for k 1..8."""
    pokes, _ = ev.grid(state)
    pokes += [(P(9) + 0x70, 0, 2), (P(9), 1, 1)]
    calls = [(k, 0, 1, 0) for k in range(13)] + [(0, 1, 1, 0)]
    calls += [(k, 4 + k % 4, (0x11 * k) & 0xff, k) for k in range(1, 9)]
    return pokes, calls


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
movl (%esi),%eax
movl 4(%esi),%edx
movl 8(%esi),%ebx
movl 12(%esi),%ecx
movl $0x457920,%ebp
call *%ebp
popl %edi
popl %esi
movl %eax,(%edi)
movl {SAVE},%eax
movl %eax,0x2f0ff8
movl {SAVE + 4},%eax
movl %eax,0x2f0ffc
addl $4,%edi
addl $16,%esi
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


MUTANT = ("    if ((sk >= 1 && sk <= 8) || sk == 9 || sk == 11) {  // S4",
          "    if ((sk >= 1 && sk <= 8) || sk == 9 || sk == 10 || sk == 11) {  // S4")


def port(state, calls, mutate=False, source=None):
    if source is None:
        source = (root / "source/ww1/core/ai_block.cpp").read_text()
    if mutate:
        assert MUTANT[0] in source
        source = source.replace(MUTANT[0], MUTANT[1])
    offsets = [sum(s for _, s in REGIONS[:k]) for k in range(len(REGIONS))]
    mapping = "".join(f"    memory.map({a:#x}, std::span(state).subspan({off}, {s:#x}));\n"
                      for (a, s), off in zip(REGIONS, offsets))
    maps_at = offsets[[a for a, _ in REGIONS].index(0x57a990)]
    table = ",\n".join("{" + ", ".join(f"{a:#x}u" for a in c) + "}" for c in calls)
    driver = f"""#include "core/ai_block.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
static const std::uint32_t calls[][4] = {{
{table}}};
int main(int, char** argv) {{
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> state((std::istreambuf_iterator<char>(in)), {{}});
    ww1::Memory memory;
{mapping}    const std::span<std::uint8_t> maps = std::span(state).subspan({maps_at}, 0x4800);
    for (const auto& c : calls) {{
        const ww1::Passage p = ww1::setup_ai_block(memory, maps, c[0], c[1], static_cast<std::uint8_t>(c[2]),
                                                   static_cast<std::uint8_t>(c[3]));
        if (p.unported) std::printf("U %x\\n", p.unported);
        else std::printf("%x\\n", p.value);
    }}
    std::ofstream after(argv[2], std::ios::binary);
    after.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
}}
"""
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        build_driver(work, driver, ai_block=source)
        (work / "state.bin").write_bytes(state)
        result = subprocess.run([work / "driver", work / "state.bin", work / "after.bin"], capture_output=True, text=True)
        after = (work / "after.bin").read_bytes() if (work / "after.bin").exists() else b""
    return result.stdout.split("\n")[:-1], result.returncode, after


def runs():
    return ev.runs()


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
        _, calls, results, after = original(cp.data_dir / "SCENARIO/LEVELS.DAT", 11, False, None)
        v = ev.views(after)
        print(f"{len(calls)} calls; CRC-32 of the results {zlib.crc32(struct.pack(f'<{len(results)}I', *results)):#010x},"
              f" of the blocks after {zlib.crc32(v[0x580a80]):#010x}, of the things after {zlib.crc32(v[0x5044a0]):#010x},"
              f" of the units after {zlib.crc32(v[0x4ea7a0]):#010x}")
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
            print(f"PASS {label}: {len(calls)} calls, memory equal")
    print(f"{total - failures}/{total} runs match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
